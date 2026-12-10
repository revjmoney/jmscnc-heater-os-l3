package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func fakeBoard(t *testing.T) (*App, string) {
	t.Helper()
	dir := t.TempDir()
	pwmDir, gpioDir, procDir = filepath.Join(dir, "pwm1"), filepath.Join(dir, "gpio"), filepath.Join(dir, "proc")
	minerLog = filepath.Join(dir, "l3cpu.log")
	for _, d := range []string{pwmDir, filepath.Join(gpioDir, "gpio23"), filepath.Join(gpioDir, "gpio45"), procDir, filepath.Join(dir, "cfg"), filepath.Join(dir, "state")} {
		os.MkdirAll(d, 0o755)
	}
	boardConfig = filepath.Join(dir, "cfg")
	os.WriteFile(filepath.Join(boardConfig, "mode"), []byte("cpu\n"), 0o644)
	os.WriteFile(filepath.Join(pwmDir, "period_ns"), []byte("100000\n"), 0o644)
	os.WriteFile(filepath.Join(pwmDir, "duty_ns"), []byte("100000\n"), 0o644)
	return &App{ConfigDir: filepath.Join(dir, "cfg"), StateDir: filepath.Join(dir, "state")}, dir
}

func TestSaveFanSetsDutyAndRemembersIt(t *testing.T) {
	a, _ := fakeBoard(t)
	if _, e := a.saveFan(strings.NewReader(`{"percent":10}`)); e != nil {
		t.Fatal(e)
	}
	if d, _ := os.ReadFile(filepath.Join(pwmDir, "duty_ns")); string(d) != "10000" {
		t.Fatalf("duty_ns = %q, want 10000", d)
	}
	if p, _ := os.ReadFile(filepath.Join(a.ConfigDir, "fan.pct")); strings.TrimSpace(string(p)) != "10" {
		t.Fatalf("fan.pct = %q", p)
	}
	if v := fanDuty(); v != 10.0 {
		t.Fatalf("fanDuty = %v", v)
	}
	for _, bad := range []string{`{"percent":101}`, `{"percent":-1}`, `{}`, `nope`} {
		if _, e := a.saveFan(strings.NewReader(bad)); e == nil {
			t.Fatalf("accepted %s", bad)
		}
	}
}

func TestCPUUsageFromProcStat(t *testing.T) {
	a, _ := fakeBoard(t)
	os.MkdirAll(filepath.Join(procDir, "433"), 0o755)
	os.WriteFile(filepath.Join(procDir, "433", "comm"), []byte("l3cpu\n"), 0o644)
	write := func(user, idle, minerU int) {
		os.WriteFile(filepath.Join(procDir, "stat"), []byte("cpu  "+itoa(int64(user))+" 0 0 "+itoa(int64(idle))+" 0 0 0 0 0 0\ncpu0 ...\n"), 0o644)
		os.WriteFile(filepath.Join(procDir, "433", "stat"), []byte("433 (l3cpu) R 1 2 3 4 5 6 7 8 9 10 "+itoa(int64(minerU))+" 0 0 0\n"), 0o644)
	}
	write(1000, 1000, 800)
	if u := a.cpuUsage(); u["busy"] != nil {
		t.Fatalf("first sample has no rate: %v", u)
	}
	write(1900, 1100, 1650) // +900 busy, +100 idle, miner +850 of 1000
	u := a.cpuUsage()
	if u["busy"] != 90.0 || u["miner"] != 85.0 {
		t.Fatalf("got %v, want busy 90 miner 85", u)
	}
}

func TestHWStateLEDsAndLog(t *testing.T) {
	a, _ := fakeBoard(t)
	os.WriteFile(filepath.Join(gpioDir, "gpio23", "value"), []byte("1\n"), 0o644)
	os.WriteFile(filepath.Join(gpioDir, "gpio45", "value"), []byte("0\n"), 0o644)
	leds := a.hwState()["leds"].(map[string]any)
	if leds["green"] != true || leds["red"] != false || leds["blue_breathing"] != false {
		t.Fatalf("leds = %v", leds)
	}
	if !strings.Contains(minerLogTail()["text"].(string), "No miner log") {
		t.Fatal("missing log should say so")
	}
	os.WriteFile(minerLog, []byte(strings.Repeat("old line\n", 5000)+"share ACCEPTED\n"), 0o644)
	txt := minerLogTail()["text"].(string)
	if len(txt) > 24*1024 || !strings.HasSuffix(txt, "share ACCEPTED\n") || !strings.HasPrefix(txt, "old line") {
		t.Fatalf("tail wrong: %d bytes", len(txt))
	}
}
