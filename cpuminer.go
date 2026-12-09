package main

// CPU-miner mode: when the owner boot hook (/config/boot.sh) turns cgminer off and runs a CPU miner
// on the control board, the dashboard reads the miner's JSON status file instead of the cgminer API.

import (
	"encoding/json"
	"errors"
	"os"
	"strings"
	"time"
)

var (
	cgminerOffFlag = "/tmp/l3lab/cgminer.off"
	cpuStatusPath  = "/tmp/l3lab/l3cpu.json" // root-only directory
)

func cpuMode() bool { _, e := os.Stat(cgminerOffFlag); return e == nil }

func (a *App) cpuStatus() (any, error) {
	b, e := os.ReadFile(cpuStatusPath)
	if e != nil {
		return nil, errors.New("CPU miner mode is on, but the miner has not reported yet (starts within 10 s)")
	}
	var s map[string]any
	if e = json.Unmarshal(b, &s); e != nil {
		return nil, errors.New("CPU miner status file is unreadable")
	}
	warnings := []string{}
	if t := number(s["time"]); t > 0 && time.Since(time.Unix(int64(t), 0)) > time.Minute {
		warnings = append(warnings, "CPU miner status is over a minute old; the miner may have stopped")
	}
	connected, _ := s["connected"].(bool)
	status := "Dead"
	if connected {
		status = "Alive"
	}
	boards := []map[string]any{}
	for i := 1; i <= 4; i++ {
		boards = append(boards, map[string]any{"id": i, "chips": 0, "expected_chips": 72, "temperature": nil, "chip_temperature": nil, "state": "absent", "hashrate": nil, "hardware_errors": 0, "chip_status": ""})
	}
	accepted, rejected := number(s["accepted"]), number(s["rejected"])
	pct := 0.0
	if accepted+rejected > 0 {
		pct = rejected * 100 / (accepted + rejected)
	}
	pool := map[string]any{"id": 0, "status": status, "priority": 0, "url": "stratum+tcp://" + text(s["pool"]), "worker": text(s["worker"]), "active": connected, "accepted": accepted, "rejected": rejected, "last_share": 0, "difficulty": number(s["difficulty"])}
	algo := text(s["algo"])
	return map[string]any{"time": time.Now().Unix(), "mode": "cpu", "algo": algo,
		"version": map[string]any{"Type": "Antminer L3+", "Miner": "l3cpu (control board CPU, " + strings.ToUpper(algo) + ")"},
		"hashrate": number(s["hashrate"]), "average_hashrate": number(s["average_hashrate"]), "unit": "H/s",
		"elapsed": number(s["elapsed"]), "accepted": accepted, "rejected": rejected, "stale": 0, "hardware_errors": 0, "rejected_percent": pct,
		"frequency": nil, "fans": []any{nil, nil}, "boards": boards, "pools": []map[string]any{pool}, "warnings": warnings,
		"raw": map[string]any{"cpu_miner": s}, "preview": a.Preview,
		"cpu": map[string]any{"hashes": number(s["hashes"]), "submitted": number(s["submitted"]), "difficulty": number(s["difficulty"]), "connected": connected, "earnings": s["earnings"], "system": boardStats()}}, nil
}

// boardStats: a few cheap numbers from /proc for the CPU-miner page.
func boardStats() map[string]any {
	out := map[string]any{}
	if b, e := os.ReadFile("/proc/loadavg"); e == nil {
		if f := strings.Fields(string(b)); len(f) >= 3 {
			out["load"] = []float64{number(f[0]), number(f[1]), number(f[2])}
		}
	}
	if b, e := os.ReadFile("/proc/uptime"); e == nil {
		if f := strings.Fields(string(b)); len(f) >= 1 {
			out["uptime"] = number(f[0])
		}
	}
	if b, e := os.ReadFile("/proc/meminfo"); e == nil {
		kb := map[string]float64{}
		for _, l := range strings.Split(string(b), "\n") {
			if f := strings.Fields(l); len(f) >= 2 {
				kb[strings.TrimSuffix(f[0], ":")] = number(f[1])
			}
		}
		if kb["MemTotal"] > 0 {
			free := kb["MemFree"] + kb["Buffers"] + kb["Cached"]
			out["mem_total_mb"] = kb["MemTotal"] / 1024
			out["mem_used_mb"] = (kb["MemTotal"] - free) / 1024
		}
	}
	return out
}
