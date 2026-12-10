//go:build linux

// dixie: play the "Dixie" horn call (public-domain 1859 tune) on the L3+ control board beeper.
// The beeper is GPIO0_20 (Bitmain cgminer.sh: "BEEP: GPIO0_20"). Tones are made by toggling the
// pin at the note frequency through the GPIO0 registers (/dev/mem), timed with nanosleep.
// Usage: dixie            play the call (spin-timed: clean pitch, uses the CPU for ~2 s)
//        dixie -sleep     sleep-timed (rough pitch), dixie -jitter measures sleep lateness
//
//	dixie -steady    hold the pin high 0.4 s (an "active" buzzer beeps, a passive one clicks)
package main

import (
	"fmt"
	"os"
	"runtime"
	"syscall"
	"time"
	"unsafe"
)

const (
	gpio0     = 0x44E07000
	oe        = 0x134
	clearData = 0x190
	setData   = 0x194
	pin       = 1 << 20
)

type note struct {
	hz float64 // 0 = rest
	ms int
}

// C5 523, D5 587, E5 659, F5 698, G5 784 (the horn call, in C)
var call = []note{
	{784, 170}, {659, 110}, {523, 300}, {523, 140}, {523, 110}, {587, 110},
	{659, 110}, {698, 110}, {784, 300}, {784, 140}, {784, 140}, {659, 480},
}

func main() {
	runtime.LockOSThread()
	syscall.Setpriority(syscall.PRIO_PROCESS, 0, -15) // stay on time next to the miner
	// Real-time FIFO priority for this thread: the miner can no longer preempt a note mid-wave.
	// The gaps between notes sleep, so the kernel's RT limit (95% per second) is never hit.
	prio := int32(50)
	syscall.RawSyscall(156 /* sched_setscheduler, ARM EABI */, 0, 1 /* SCHED_FIFO */, uintptr(unsafe.Pointer(&prio)))
	f, err := os.OpenFile("/dev/mem", os.O_RDWR|syscall.O_SYNC, 0)
	if err != nil {
		panic(err)
	}
	m, err := syscall.Mmap(int(f.Fd()), gpio0, 4096, syscall.PROT_READ|syscall.PROT_WRITE, syscall.MAP_SHARED)
	if err != nil {
		panic(err)
	}
	reg := func(off uintptr) *uint32 { return (*uint32)(unsafe.Pointer(&m[off])) }
	*reg(oe) &^= pin // output
	on := func() { *reg(setData) = pin }
	off := func() { *reg(clearData) = pin }
	defer off()
	if len(os.Args) > 1 && os.Args[1] == "-steady" {
		on()
		time.Sleep(400 * time.Millisecond)
		return
	}
	mode := ""
	if len(os.Args) > 1 {
		mode = os.Args[1]
	}
	if mode == "-jitter" { // 1 s of E5 with sleeps: how late does each half period land?
		half := time.Second / 659 / 2
		ts := syscall.NsecToTimespec(int64(half))
		var worst, sum time.Duration
		late := 0
		n := 0
		for t0 := time.Now(); time.Since(t0) < time.Second; n++ {
			a := time.Now()
			on()
			syscall.Nanosleep(&ts, nil)
			off()
			d := time.Since(a) - half
			sum += d
			if d > worst {
				worst = d
			}
			if d > half/10 {
				late++
			}
			syscall.Nanosleep(&ts, nil)
		}
		fmt.Printf("half period %v: avg late %v, worst %v, %d of %d more than 10%% off\n", half, sum/time.Duration(n), worst, late, n)
		return
	}
	for _, n := range call {
		end := time.Now().Add(time.Duration(n.ms) * time.Millisecond * 85 / 100)
		if n.hz > 0 {
			half := time.Duration(float64(time.Second) / n.hz / 2)
			ts := syscall.NsecToTimespec(int64(half))
			for t := time.Now(); t.Before(end); {
				if mode != "-sleep" { // spin to exact edges: precise pitch (default; the sleeps land 0.2 to 4 ms late on this kernel)
					on()
					t = t.Add(half)
					for time.Now().Before(t) {
					}
					off()
					t = t.Add(half)
					for time.Now().Before(t) {
					}
					continue
				}
				on()
				syscall.Nanosleep(&ts, nil)
				off()
				syscall.Nanosleep(&ts, nil)
				t = time.Now()
			}
		}
		off()
		time.Sleep(time.Duration(n.ms) * time.Millisecond * 15 / 100) // gap between notes
	}
}
