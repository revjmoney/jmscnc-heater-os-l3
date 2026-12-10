//go:build linux

// mpuclk: set the AM335x MPU DPLL to a new frequency (MHz) at runtime, from Linux.
// Bypass -> new M -> relock. Nothing persists: a reboot returns the bootloader clock.
// Usage: mpuclk           (print current)
//        mpuclk 600       (set 600 MHz, 24 MHz ref, N kept, M2 kept)
package main

import (
	"fmt"
	"os"
	"runtime"
	"strconv"
	"syscall"
	"time"
	"unsafe"
)

const (
	cmBase    = 0x44E00000
	idlestMPU = 0x420
	clkselMPU = 0x42C
	clkmode   = 0x488
	divM2     = 0x4A8
)

func main() {
	runtime.LockOSThread()
	f, err := os.OpenFile("/dev/mem", os.O_RDWR|syscall.O_SYNC, 0)
	if err != nil {
		panic(err)
	}
	m, err := syscall.Mmap(int(f.Fd()), cmBase, 4096, syscall.PROT_READ|syscall.PROT_WRITE, syscall.MAP_SHARED)
	if err != nil {
		panic(err)
	}
	reg := func(off uintptr) *uint32 { return (*uint32)(unsafe.Pointer(&m[off])) }
	mhz := func() float64 {
		s, d := *reg(clkselMPU), *reg(divM2)&0x1f
		if d == 0 {
			d = 1
		}
		return 24.0 * float64((s>>8)&0x7ff) / float64(s&0x7f+1) / float64(d)
	}
	if len(os.Args) < 2 {
		fmt.Printf("MPU %.0f MHz\n", mhz())
		return
	}
	want, err := strconv.Atoi(os.Args[1])
	if err != nil || want < 300 || want > 1000 {
		fmt.Println("MHz must be 300..1000")
		os.Exit(2)
	}
	s := *reg(clkselMPU)
	n, m2 := s&0x7f, *reg(divM2)&0x1f
	if m2 == 0 {
		m2 = 1
	}
	newM := uint32(want) * (n + 1) * m2 / 24
	if newM < 2 || newM > 2047 {
		fmt.Println("M out of range")
		os.Exit(2)
	}
	restore := func(why string) {
		*reg(clkmode) = (*reg(clkmode) &^ 7) | 4
		*reg(clkselMPU) = s
		*reg(clkmode) = (*reg(clkmode) &^ 7) | 7
		fmt.Printf("%s: restored, MPU %.0f MHz\n", why, mhz())
		os.Exit(1)
	}
	// bypass
	*reg(clkmode) = (*reg(clkmode) &^ 7) | 4
	for i := 0; *reg(idlestMPU)&0x100 == 0; i++ {
		if i > 1000000 {
			restore("no bypass")
		}
	}
	*reg(clkselMPU) = (s &^ (0x7ff << 8)) | newM<<8
	*reg(clkmode) = (*reg(clkmode) &^ 7) | 7
	t := time.Now()
	for *reg(idlestMPU)&1 == 0 {
		if time.Since(t) > time.Second {
			restore("no lock")
		}
	}
	fmt.Printf("MPU now %.0f MHz\n", mhz())
}
