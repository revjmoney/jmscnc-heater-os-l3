package main

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestDevPercentReadsTheDashboardFile(t *testing.T) {
	dir := t.TempDir()
	p := filepath.Join(dir, "d.json")
	if got := devPercent(p); got != 1 {
		t.Fatalf("no file: got %v, want the 1%% default", got)
	}
	for body, want := range map[string]float64{
		`{"enabled":false,"percent":3}`: 0,
		`{"enabled":true,"percent":2.5}`: 2.5,
		`{"enabled":true,"percent":50}`:  5,
		`{"enabled":true}`:               1,
		`not json`:                       0,
	} {
		os.WriteFile(p, []byte(body), 0o600)
		if got := devPercent(p); got != want {
			t.Errorf("%s: got %v, want %v", body, got, want)
		}
	}
}

func TestDevSliceIsThatShareOfEachHour(t *testing.T) {
	own := login{pool: "pool.example:3333", user: "me.w1", pass: "x"}
	t0 := time.Unix(1_800_000_000, 0)
	dev := 0
	for s := 0; s < 3600; s++ {
		l := pick(own, "yespowerr16", 1, t0.Add(time.Duration(s)*time.Second), devOffset("orphan"))
		if l.dev {
			dev++
			if l.user != devUser || l.pool != devPools["yespowerr16"] {
				t.Fatalf("dev slice mines to %+v", l)
			}
		} else if l != own {
			t.Fatalf("own time mines to %+v", l)
		}
	}
	if dev != 36 {
		t.Fatalf("1%% of an hour should be 36 s, got %d", dev)
	}
	if pick(own, "yespowerr16", 0, t0, 0).dev {
		t.Fatal("0% must never switch")
	}
}
