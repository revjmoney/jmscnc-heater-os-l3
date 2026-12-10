package main

import (
	"bufio"
	"encoding/json"
	"math/big"
	"strings"
	"testing"
)

func notify(fields ...any) []json.RawMessage {
	out := []json.RawMessage{}
	for _, f := range fields {
		b, _ := json.Marshal(f)
		out = append(out, b)
	}
	return out
}

var h32 = strings.Repeat("ab", 32)

func TestParseJobRejectsHostileInput(t *testing.T) {
	good := notify("j1", h32, "01", "02", []string{h32}, "20000000", "1d00ffff", "65000000", true)
	if _, e := parseJob(good, []byte{1}, 4, 1); e != nil {
		t.Fatalf("good job refused: %v", e)
	}
	many := make([]string, maxBranches+1)
	for i := range many {
		many[i] = h32
	}
	for name, p := range map[string][]json.RawMessage{
		"short":         good[:5],
		"bad hex":       notify("j1", "zz", "01", "02", []string{}, "20000000", "1d00ffff", "65000000", true),
		"short prev":    notify("j1", "abcd", "01", "02", []string{}, "20000000", "1d00ffff", "65000000", true),
		"huge coinbase": notify("j1", h32, strings.Repeat("00", maxCoinbase+1), "02", []string{}, "20000000", "1d00ffff", "65000000", true),
		"many branches": notify("j1", h32, "01", "02", many, "20000000", "1d00ffff", "65000000", true),
		"bad branch":    notify("j1", h32, "01", "02", []string{"00"}, "20000000", "1d00ffff", "65000000", true),
		"bad ntime":     notify("j1", h32, "01", "02", []string{}, "20000000", "1d00ffff", "650000", true),
		"empty id":      notify("", h32, "01", "02", []string{}, "20000000", "1d00ffff", "65000000", true),
	} {
		if _, e := parseJob(p, []byte{1}, 4, 1); e == nil {
			t.Errorf("%s: accepted", name)
		}
	}
}

func TestReadLineCapsLength(t *testing.T) {
	r := bufio.NewReaderSize(strings.NewReader(strings.Repeat("x", maxLine+10)+"\n"), maxLine)
	if _, e := readLine(r); e == nil {
		t.Fatal("over-long line accepted")
	}
	r = bufio.NewReaderSize(strings.NewReader("{\"id\":1}\n"), maxLine)
	if l, e := readLine(r); e != nil || string(l) != "{\"id\":1}\n" {
		t.Fatalf("normal line: %q %v", l, e)
	}
}

func TestHeaderFromParsedJob(t *testing.T) {
	j, _ := parseJob(notify("j1", h32, "01", "02", []string{}, "20000000", "1d00ffff", "65000000", true), []byte{9}, 2, 1)
	h := header80(j, []byte{7, 7})
	if len(h) != 80 || h[0] != 0 || h[3] != 0x20 || h[68] != 0 || h[71] != 0x65 {
		t.Fatalf("header %x", h)
	}
}

func TestMeetsTargetMatchesBigCompare(t *testing.T) {
	for _, diff := range []float64{0.001, 0.00025, 1, 1024} {
		tg := target(diff)
		top := topWord(tg)
		for i := 0; i < 20000; i++ {
			var out [32]byte
			for k := range out {
				out[k] = byte(uint32(i*131+k*29+int(diff*7)) * 2654435761 >> 13)
			}
			out[31] = byte(i % 7) // top byte 0..6: around the diff 0.001 target (top byte 0x03)
			want := new(big.Int).SetBytes(rev(out[:])).Cmp(tg) <= 0
			if meetsTarget(&out, tg, top) != want {
				t.Fatalf("diff %g hash %x: got %v want %v", diff, rev(out[:]), !want, want)
			}
		}
	}
	// diff 0.001: a hash with top byte 0x02 is a valid share (the old check threw these away)
	var out [32]byte
	out[31] = 0x02
	if !meetsTarget(&out, target(0.001), topWord(target(0.001))) {
		t.Fatal("top byte 0x02 must pass at diff 0.001")
	}
}

func TestJobValidUntilClean(t *testing.T) {
	m := &miner{}
	m.addJob("a", true)
	m.addJob("b", false)
	if !m.jobValid("a") || !m.jobValid("b") {
		t.Fatal("non-clean job must keep older jobs valid")
	}
	m.addJob("c", true)
	if m.jobValid("a") || m.jobValid("b") || !m.jobValid("c") {
		t.Fatal("clean job must drop older jobs")
	}
}
