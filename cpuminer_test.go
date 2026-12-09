package main

import (
	"net/http/httptest"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestCPUModeStatusReadsMinerFile(t *testing.T) {
	dir := t.TempDir()
	cgminerOffFlag, cpuStatusPath = filepath.Join(dir, "cgminer.off"), filepath.Join(dir, "l3cpu.json")
	if cpuMode() {
		t.Fatal("cpu mode on without the flag")
	}
	os.WriteFile(cgminerOffFlag, nil, 0o644)
	a := &App{}
	if _, e := a.status(); e == nil {
		t.Fatal("want an error before the miner has reported")
	}
	os.WriteFile(cpuStatusPath, []byte(`{"algo":"yespowerr16","pool":"pool.example:9987","worker":"me.w1","connected":true,"hashrate":1.8,"average_hashrate":1.7,"accepted":3,"rejected":1,"elapsed":600,"time":`+itoa(time.Now().Unix())+`}`), 0o644)
	v, e := a.status()
	if e != nil {
		t.Fatal(e)
	}
	s := v.(map[string]any)
	if c := s["cpu"].(map[string]any); c["connected"] != true || c["system"] == nil {
		t.Fatalf("bad cpu block %v", c)
	}
	if s["mode"] != "cpu" || s["unit"] != "H/s" || s["hashrate"] != 1.8 || s["accepted"] != 3.0 || s["rejected_percent"] != 25.0 {
		t.Fatalf("bad status %v", s)
	}
	p := s["pools"].([]map[string]any)[0]
	if p["status"] != "Alive" || p["url"] != "stratum+tcp://pool.example:9987" || p["worker"] != "me.w1" {
		t.Fatalf("bad pool %v", p)
	}
	if len(s["warnings"].([]string)) != 0 {
		t.Fatalf("unexpected warnings %v", s["warnings"])
	}
}

func itoa(n int64) string {
	b := []byte{}
	for ; n > 0; n /= 10 {
		b = append([]byte{byte('0' + n%10)}, b...)
	}
	return string(b)
}

func TestCPUModeAllowsWritesWithoutCGMiner(t *testing.T) {
	dir := t.TempDir()
	cgminerOffFlag = filepath.Join(dir, "cgminer.off")
	a := &App{StateDir: dir, Host: "127.0.0.1:1"} // nothing listens: the cgminer API is down
	tok, e := a.token()
	if e != nil {
		t.Fatal(e)
	}
	req := httptest.NewRequest("POST", "/cgi-bin/l3lab.cgi?action=ssh", nil)
	req.Header.Set("X-L3-CSRF", tok)
	if a.writable(req) == nil {
		t.Fatal("writes must still need cgminer outside CPU mode")
	}
	os.WriteFile(cgminerOffFlag, nil, 0o644)
	if e := a.writable(req); e != nil {
		t.Fatalf("CPU mode write refused: %v", e)
	}
	req.Header.Set("X-L3-CSRF", "wrong")
	if a.writable(req) == nil {
		t.Fatal("CPU mode must still check the CSRF token")
	}
}
