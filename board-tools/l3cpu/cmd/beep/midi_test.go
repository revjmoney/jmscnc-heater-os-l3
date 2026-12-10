package main

import (
	"math"
	"testing"
)

func smf(div uint16, tracks ...[]byte) []byte {
	b := []byte("MThd\x00\x00\x00\x06\x00\x01")
	b = append(b, byte(len(tracks)>>8), byte(len(tracks)), byte(div>>8), byte(div))
	for _, t := range tracks {
		n := len(t)
		b = append(b, 'M', 'T', 'r', 'k', byte(n>>24), byte(n>>16), byte(n>>8), byte(n))
		b = append(b, t...)
	}
	return b
}

func near(a, b float64) bool { return math.Abs(a-b) < 1e-6 }

func TestMelodyTimingAndRunningStatus(t *testing.T) {
	// 96 ticks/quarter, tempo 500000 (120 bpm): one quarter = 0.5 s.
	tr := []byte{
		0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20, // tempo
		0x00, 0x90, 60, 100, // C4 on
		0x60, 60, 0, // running status: C4 off (vel 0) at 96
		0x00, 64, 100, // E4 on
		0x60, 0x80, 64, 0, // E4 off at 192
		0x00, 0xFF, 0x2F, 0x00,
	}
	got, e := parseMIDI(smf(96, tr))
	if e != nil {
		t.Fatal(e)
	}
	if len(got) != 2 || !near(got[0].Start, 0) || !near(got[0].Dur, 0.5) || !near(got[1].Start, 0.5) || !near(got[1].Dur, 0.5) {
		t.Fatalf("tones %+v", got)
	}
	if !near(got[0].Hz, 261.6255653005986) || !near(got[1].Hz, 329.6275569128699) {
		t.Fatalf("pitches %v %v", got[0].Hz, got[1].Hz)
	}
}

func TestChordPlaysTopNoteAndDrumsSkipped(t *testing.T) {
	melody := []byte{0x00, 0x90, 60, 90, 0x00, 0x90, 67, 90, 0x60, 0x80, 67, 0, 0x00, 0x80, 60, 0, 0x00, 0xFF, 0x2F, 0x00}
	drums := []byte{0x00, 0x99, 80, 127, 0x60, 0x89, 80, 0, 0x00, 0xFF, 0x2F, 0x00}
	got, e := parseMIDI(smf(96, melody, drums))
	if e != nil {
		t.Fatal(e)
	}
	if len(got) != 1 || !near(got[0].Hz, noteHz(67)) {
		t.Fatalf("want one G4, got %+v", got)
	}
}

func TestRepeatedNoteIsRetriggered(t *testing.T) {
	tr := []byte{0x00, 0x90, 72, 90, 0x30, 0x90, 72, 90, 0x30, 0x80, 72, 0, 0x00, 0x80, 72, 0, 0x00, 0xFF, 0x2F, 0x00}
	got, e := parseMIDI(smf(96, tr))
	if e != nil || len(got) != 2 {
		t.Fatalf("want two notes, got %+v %v", got, e)
	}
}

func TestHostileInputRejected(t *testing.T) {
	for _, b := range [][]byte{
		nil,
		[]byte("RIFF0000"),
		[]byte("MThd\x00\x00\x00\x06\x00\x01\x00\x01\x00\x60MTrk\x7f\xff\xff\xff"),
		smf(96, []byte{0x00, 0x40, 0x10}),           // data byte without status
		smf(96, []byte{0x00, 0xFF, 0x01, 0x7f, 'x'}), // meta longer than track
		smf(96, []byte{0xFF, 0xFF, 0xFF, 0xFF, 0x7f}), // over-long delta
	} {
		if _, e := parseMIDI(b); e == nil {
			t.Fatalf("accepted %q", b)
		}
	}
}

func TestShortAccompanimentBlipsDropped(t *testing.T) {
	// melody E4 then D4 with a 4-tick (~21 ms) gap, a held low C3 underneath
	mel := []byte{0x00, 0x90, 64, 90, 0x5C, 0x80, 64, 0, 0x04, 0x90, 62, 90, 0x60, 0x80, 62, 0, 0x00, 0xFF, 0x2F, 0x00}
	bass := []byte{0x00, 0x91, 48, 70, 0x81, 0x40, 0x81, 48, 0, 0x00, 0xFF, 0x2F, 0x00}
	got, e := parseMIDI(smf(96, mel, bass))
	if e != nil {
		t.Fatal(e)
	}
	if len(got) != 2 || !near(got[0].Hz, noteHz(64)) || !near(got[1].Hz, noteHz(62)) {
		t.Fatalf("want E4, D4 only, got %+v", got)
	}
}
