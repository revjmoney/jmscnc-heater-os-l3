//go:build linux

// beep: play a MIDI file on the L3+ control board beeper (GPIO0_20), one note at a time.
//
//	beep             share sound: obeys /config/share-sound.json: "sound" woop (default chirp),
//	                 dixie (the retired horn call) or midi (/config/share.mid, falls back to woop)
//	beep -test       same, but plays even when the share sound is switched off
//	beep FILE.mid    play a given file
//	beep -check FILE parse only; print note count and length (used by the dashboard upload)
//
// Tones are made by toggling the pin with spin-timed edges at real-time priority (sleep-timed
// edges land 0.2 to 4 ms late on this kernel and sound rough). Each note ends with a short sleep,
// so the kernel's real-time budget (95% per second) is never used up and the miner keeps running.
package main

import (
	"encoding/json"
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
	pin       = 1 << 20 // beeper, GPIO0_20
	greenLED  = 1 << 23 // green LED, GPIO0_23: flashes with every tone

	settingsPath = "/config/share-sound.json"
	songPath     = "/config/share.mid"
)

type settings struct {
	Enabled    bool    `json:"enabled"`
	MaxSeconds float64 `json:"max_seconds"`
	Name       string  `json:"name"`
	Sound      string  `json:"sound"` // woop (default), dixie, midi
}

func loadSettings() settings {
	s := settings{Enabled: true, MaxSeconds: 10}
	if b, e := os.ReadFile(settingsPath); e == nil {
		json.Unmarshal(b, &s)
	}
	if s.MaxSeconds <= 0 || s.MaxSeconds > 120 {
		s.MaxSeconds = 10
	}
	return s
}

// woop: the default share sound, two quick rising chirps (about a quarter second).
func woop() []tone {
	return []tone{
		{Hz: 700, HzEnd: 1800, Start: 0, Dur: 0.09},
		{Hz: 700, HzEnd: 1800, Start: 0.13, Dur: 0.09},
	}
}

// The Dixie horn call (public-domain 1859 tune): the retired first share sound, still selectable.
func dixie() []tone {
	notes := []struct {
		hz float64
		ms int
	}{{784, 170}, {659, 110}, {523, 300}, {523, 140}, {523, 110}, {587, 110},
		{659, 110}, {698, 110}, {784, 300}, {784, 140}, {784, 140}, {659, 480}}
	var out []tone
	t := 0.0
	for _, n := range notes {
		out = append(out, tone{Hz: n.hz, Start: t, Dur: float64(n.ms) / 1000})
		t += float64(n.ms) / 1000
	}
	return out
}

func main() {
	args := os.Args[1:]
	if len(args) == 2 && args[0] == "-check" {
		b, e := os.ReadFile(args[1])
		if e != nil {
			fail(e)
		}
		t, e := parseMIDI(b)
		if e != nil {
			fail(e)
		}
		if len(t) == 0 {
			fail(fmt.Errorf("no playable notes (drums only?)"))
		}
		last := t[len(t)-1]
		fmt.Printf("{\"notes\":%d,\"seconds\":%.1f}\n", len(t), last.Start+last.Dur)
		return
	}
	s := loadSettings()
	var song []tone
	switch {
	case len(args) == 1 && args[0] != "-test":
		b, e := os.ReadFile(args[0])
		if e != nil {
			fail(e)
		}
		if song, e = parseMIDI(b); e != nil {
			fail(e)
		}
	default:
		if !s.Enabled && !(len(args) == 1 && args[0] == "-test") {
			return
		}
		song = woop()
		switch s.Sound {
		case "dixie":
			song = dixie()
		case "midi":
			if b, e := os.ReadFile(songPath); e == nil {
				if t, e := parseMIDI(b); e == nil && len(t) > 0 {
					song = t
				}
			}
		}
	}
	play(song, s.MaxSeconds)
}

func fail(e error) {
	fmt.Fprintln(os.Stderr, "beep:", e)
	os.Exit(1)
}

func play(song []tone, maxSec float64) {
	// One player at a time: a test play and a share landing together would fight over the pin.
	os.MkdirAll("/tmp/l3lab", 0700)
	if lk, e := os.OpenFile("/tmp/l3lab/beep.lock", os.O_CREATE|os.O_RDWR, 0600); e == nil {
		if syscall.Flock(int(lk.Fd()), syscall.LOCK_EX|syscall.LOCK_NB) != nil {
			return
		}
		defer lk.Close()
	}
	runtime.LockOSThread()
	syscall.Setpriority(syscall.PRIO_PROCESS, 0, -15)
	prio := int32(50)
	syscall.RawSyscall(156 /* sched_setscheduler, ARM EABI */, 0, 1 /* SCHED_FIFO */, uintptr(unsafe.Pointer(&prio)))
	f, err := os.OpenFile("/dev/mem", os.O_RDWR|syscall.O_SYNC, 0)
	if err != nil {
		fail(err)
	}
	m, err := syscall.Mmap(int(f.Fd()), gpio0, 4096, syscall.PROT_READ|syscall.PROT_WRITE, syscall.MAP_SHARED)
	if err != nil {
		fail(err)
	}
	reg := func(off uintptr) *uint32 { return (*uint32)(unsafe.Pointer(&m[off])) }
	*reg(oe) &^= pin | greenLED
	on := func() { *reg(setData) = pin | greenLED }
	off := func() { *reg(clearData) = pin | greenLED }
	defer off()
	t0 := time.Now()
	at := func(s float64) time.Time { return t0.Add(time.Duration(s * float64(time.Second))) }
	for _, n := range song {
		if n.Start >= maxSec {
			break
		}
		end := n.Start + n.Dur
		if end > maxSec {
			end = maxSec
		}
		if d := time.Until(at(n.Start)); d > 0 {
			time.Sleep(d) // rest
		}
		gap := n.Dur * 0.08 // articulation, and the sleep that keeps the RT budget
		if gap < 0.006 {
			gap = 0.006
		}
		stop := at(end - gap)
		half := time.Duration(float64(time.Second) / n.Hz / 2)
		noteStart, noteLen := time.Now(), at(end-gap).Sub(time.Now())
		chunk := time.Now().Add(800 * time.Millisecond)
		for t := time.Now(); t.Before(stop); {
			on()
			t = t.Add(half)
			for time.Now().Before(t) {
			}
			off()
			t = t.Add(half)
			for time.Now().Before(t) {
			}
			if n.HzEnd > 0 && noteLen > 0 { // glide: retune each cycle
				f := float64(t.Sub(noteStart)) / float64(noteLen)
				half = time.Duration(float64(time.Second) / (n.Hz + (n.HzEnd-n.Hz)*f) / 2)
			}
			if t.After(chunk) { // long note: breathe briefly so the RT limit never cuts in
				time.Sleep(15 * time.Millisecond)
				t = time.Now()
				chunk = t.Add(800 * time.Millisecond)
			}
		}
		off()
	}
}
