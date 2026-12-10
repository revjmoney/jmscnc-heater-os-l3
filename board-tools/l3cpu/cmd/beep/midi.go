package main

// Standard MIDI File -> one-voice tone list for a buzzer.
// Every track is merged, drums (channel 10) are skipped, and where notes overlap the highest
// one plays (the "skyline", usually the melody). Hostile input is bounded: size, events, tracks.

import (
	"encoding/binary"
	"errors"
	"math"
	"sort"
)

type tone struct {
	Hz    float64 // 0 = rest
	HzEnd float64 // glide target (0 = steady pitch)
	Start float64 // seconds
	Dur   float64 // seconds
}

type mevent struct {
	tick  uint64
	order int // offs before ons at the same tick
	kind  int // 0 note off, 1 note on, 2 tempo
	note  int
	tempo uint32 // microseconds per quarter note
}

const (
	maxMidiBytes  = 256 * 1024
	maxMidiEvents = 200000
	minNote       = 0.025 // seconds
)

func vlq(b []byte, p *int) (uint32, error) {
	var v uint32
	for i := 0; i < 4; i++ {
		if *p >= len(b) {
			return 0, errors.New("truncated number")
		}
		c := b[*p]
		*p++
		v = v<<7 | uint32(c&0x7f)
		if c&0x80 == 0 {
			return v, nil
		}
	}
	return 0, errors.New("bad variable-length number")
}

// parseMIDI returns the one-voice tone list (rests left implicit by Start gaps).
func parseMIDI(b []byte) ([]tone, error) {
	if len(b) > maxMidiBytes {
		return nil, errors.New("MIDI file too large")
	}
	if len(b) < 14 || string(b[:4]) != "MThd" {
		return nil, errors.New("not a MIDI file (no MThd header)")
	}
	hlen := int(binary.BigEndian.Uint32(b[4:8]))
	if hlen < 6 || 8+hlen > len(b) {
		return nil, errors.New("bad MIDI header")
	}
	ntrks := int(binary.BigEndian.Uint16(b[10:12]))
	div := binary.BigEndian.Uint16(b[12:14])
	if ntrks == 0 || ntrks > 256 || div == 0 {
		return nil, errors.New("unsupported MIDI header")
	}
	var events []mevent
	p := 8 + hlen
	for t := 0; t < ntrks && p+8 <= len(b); t++ {
		if string(b[p:p+4]) != "MTrk" {
			// skip unknown chunk
			n := int(binary.BigEndian.Uint32(b[p+4 : p+8]))
			if n < 0 || p+8+n > len(b) {
				break
			}
			p += 8 + n
			t--
			continue
		}
		n := int(binary.BigEndian.Uint32(b[p+4 : p+8]))
		if n < 0 || p+8+n > len(b) {
			return nil, errors.New("truncated track")
		}
		tr := b[p+8 : p+8+n]
		p += 8 + n
		var tick uint64
		var status byte
		q := 0
		for q < len(tr) {
			d, e := vlq(tr, &q)
			if e != nil {
				return nil, e
			}
			tick += uint64(d)
			if q >= len(tr) {
				break
			}
			c := tr[q]
			if c&0x80 != 0 {
				status = c
				q++
			} else if status == 0 {
				return nil, errors.New("data byte with no status")
			}
			switch {
			case status == 0xFF: // meta
				if q >= len(tr) {
					return nil, errors.New("truncated meta event")
				}
				typ := tr[q]
				q++
				l, e := vlq(tr, &q)
				if e != nil || q+int(l) > len(tr) {
					return nil, errors.New("truncated meta event")
				}
				if typ == 0x51 && l == 3 {
					tempo := uint32(tr[q])<<16 | uint32(tr[q+1])<<8 | uint32(tr[q+2])
					if tempo > 0 {
						events = append(events, mevent{tick: tick, order: 0, kind: 2, tempo: tempo})
					}
				}
				q += int(l)
				status = 0 // meta and sysex cancel running status
				if typ == 0x2F {
					q = len(tr)
				}
			case status == 0xF0 || status == 0xF7: // sysex
				l, e := vlq(tr, &q)
				if e != nil || q+int(l) > len(tr) {
					return nil, errors.New("truncated sysex")
				}
				q += int(l)
				status = 0
			default:
				hi := status & 0xF0
				nd := 2
				if hi == 0xC0 || hi == 0xD0 {
					nd = 1
				}
				if q+nd > len(tr) {
					return nil, errors.New("truncated channel event")
				}
				if (hi == 0x80 || hi == 0x90) && status&0x0F != 9 {
					note, vel := int(tr[q]&0x7f), tr[q+1]
					if hi == 0x90 && vel > 0 {
						events = append(events, mevent{tick: tick, order: 2, kind: 1, note: note})
					} else {
						events = append(events, mevent{tick: tick, order: 1, kind: 0, note: note})
					}
				}
				q += nd
			}
			if len(events) > maxMidiEvents {
				return nil, errors.New("too many MIDI events")
			}
		}
	}
	sort.SliceStable(events, func(i, j int) bool {
		if events[i].tick != events[j].tick {
			return events[i].tick < events[j].tick
		}
		return events[i].order < events[j].order
	})
	// ticks -> seconds
	secPerTick := 0.5 / float64(div) // default 120 bpm
	if div&0x8000 != 0 {             // SMPTE: -frames/sec, ticks/frame
		fps := float64(256 - int(div>>8))
		secPerTick = 1 / (fps * float64(div&0xff))
	}
	var now float64
	var last uint64
	var active [128]int
	var out []tone
	cur, curStart := -1, 0.0
	top := func() int {
		for n := 127; n >= 0; n-- {
			if active[n] > 0 {
				return n
			}
		}
		return -1
	}
	emit := func(end float64) {
		if cur >= 0 && end-curStart >= minNote { // shorter blips are accompaniment peeking through melody gaps
			out = append(out, tone{Hz: noteHz(cur), Start: curStart, Dur: end - curStart})
		}
	}
	for i := 0; i < len(events); {
		now += float64(events[i].tick-last) * secPerTick
		last = events[i].tick
		retrig := false
		for j := i; j < len(events) && events[j].tick == last; j++ {
			ev := events[j]
			switch ev.kind {
			case 2:
				if div&0x8000 == 0 {
					secPerTick = float64(ev.tempo) / 1e6 / float64(div)
				}
			case 1:
				active[ev.note]++
				if ev.note == cur {
					retrig = true
				}
			case 0:
				if active[ev.note] > 0 {
					active[ev.note]--
				}
			}
			i = j + 1
		}
		if t := top(); t != cur || retrig {
			emit(now)
			cur, curStart = t, now
		}
		if now > 3600 {
			break
		}
	}
	emit(now)
	return out, nil
}

// noteHz: equal temperament, folded by octaves into the range a small buzzer can make.
func noteHz(n int) float64 {
	hz := 440 * math.Pow(2, float64(n-69)/12)
	for hz < 220 {
		hz *= 2
	}
	for hz > 4000 {
		hz /= 2
	}
	return hz
}
