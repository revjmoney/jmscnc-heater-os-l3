package main

// Live hardware panel for CPU-miner mode: LEDs, fan RPM and duty, CPU use, manual fan speed and
// the miner log. Polled every few seconds by the dashboard, so everything here is a cheap file read.

import (
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

var (
	pwmDir      = "/sys/class/pwm/pwm1"
	gpioDir     = "/sys/class/gpio"
	procDir     = "/proc"
	minerLog    = "/tmp/l3lab/l3cpu.log"
	greenLEDNum = 23
	redLEDNum   = 45
)

func readInt(path string) (int64, bool) {
	b, e := os.ReadFile(path)
	if e != nil {
		return 0, false
	}
	n, e := strconv.ParseInt(strings.TrimSpace(string(b)), 10, 64)
	return n, e == nil
}

// fanDuty is the fan PWM duty in percent, or nil when the PWM is not set up.
func fanDuty() any {
	p, ok1 := readInt(filepath.Join(pwmDir, "period_ns"))
	d, ok2 := readInt(filepath.Join(pwmDir, "duty_ns"))
	if !ok1 || !ok2 || p <= 0 {
		return nil
	}
	return float64(d) * 100 / float64(p)
}

func setFanDuty(pct int) error {
	p, ok := readInt(filepath.Join(pwmDir, "period_ns"))
	if !ok || p <= 0 {
		return errors.New("the fan PWM is not available on this board")
	}
	return os.WriteFile(filepath.Join(pwmDir, "duty_ns"), []byte(strconv.FormatInt(p*int64(pct)/100, 10)), 0644)
}

func (a *App) saveFan(body io.Reader) (any, error) {
	var in struct {
		Percent *int `json:"percent"`
	}
	if e := json.NewDecoder(io.LimitReader(body, 4096)).Decode(&in); e != nil || in.Percent == nil {
		return nil, errors.New("send {\"percent\": 0-100}")
	}
	if boardMode() == "hashboards" {
		return nil, errors.New("hashboard mode: cgminer sets the fans from the board temperatures")
	}
	if *in.Percent < 0 || *in.Percent > 100 {
		return nil, errors.New("fan speed must be 0 to 100 percent")
	}
	if e := setFanDuty(*in.Percent); e != nil {
		return nil, e
	}
	if e := atomicFile(filepath.Join(a.ConfigDir, "fan.pct"), []byte(strconv.Itoa(*in.Percent)+"\n"), 0644); e != nil {
		return nil, e
	}
	return map[string]any{"fan_percent": *in.Percent}, nil
}

func ledOn(n int) any {
	v, ok := readInt(filepath.Join(gpioDir, "gpio"+strconv.Itoa(n), "value"))
	if !ok {
		return nil
	}
	return v == 1
}

// processRunning reports whether a process with this command name exists.
func processRunning(name string) (int, bool) {
	ents, _ := os.ReadDir(procDir)
	for _, d := range ents {
		pid, e := strconv.Atoi(d.Name())
		if e != nil {
			continue
		}
		if b, e := os.ReadFile(filepath.Join(procDir, d.Name(), "comm")); e == nil && strings.TrimSpace(string(b)) == name {
			return pid, true
		}
	}
	return 0, false
}

// cpuTimes returns total and idle jiffies from /proc/stat, and the miner's own jiffies.
func cpuTimes() (total, idle, miner float64) {
	if b, e := os.ReadFile(filepath.Join(procDir, "stat")); e == nil {
		f := strings.Fields(strings.SplitN(string(b), "\n", 2)[0])
		for i := 1; i < len(f); i++ {
			v, _ := strconv.ParseFloat(f[i], 64)
			total += v
			if i == 4 || i == 5 { // idle, iowait
				idle += v
			}
		}
	}
	if pid, ok := processRunning("l3cpu"); ok {
		if b, e := os.ReadFile(filepath.Join(procDir, strconv.Itoa(pid), "stat")); e == nil {
			s := string(b)
			if i := strings.LastIndexByte(s, ')'); i > 0 {
				f := strings.Fields(s[i+1:])
				if len(f) > 12 { // fields after ")": state is [0], utime [11], stime [12]
					u, _ := strconv.ParseFloat(f[11], 64)
					st, _ := strconv.ParseFloat(f[12], 64)
					miner = u + st
				}
			}
		}
	}
	return
}

// cpuUsage compares /proc/stat with the previous poll: whole-board busy % and the miner's share.
func (a *App) cpuUsage() map[string]any {
	out := map[string]any{"busy": nil, "miner": nil}
	if a.StateDir == "" {
		return out
	}
	t, i, m := cpuTimes()
	path := filepath.Join(a.StateDir, "cpu-sample.json")
	var prev struct{ T, I, M float64 }
	if b, e := os.ReadFile(path); e == nil {
		json.Unmarshal(b, &prev)
	}
	if b, e := json.Marshal(struct{ T, I, M float64 }{t, i, m}); e == nil {
		atomicFile(path, b, 0600)
	}
	if dt := t - prev.T; dt > 0 && prev.T > 0 {
		out["busy"] = clampPct(100 * (dt - (i - prev.I)) / dt)
		if m >= prev.M && prev.M > 0 {
			out["miner"] = clampPct(100 * (m - prev.M) / dt)
		}
	}
	return out
}

func clampPct(v float64) float64 {
	if v < 0 {
		return 0
	}
	if v > 100 {
		return 100
	}
	return v
}

// hwState is the live panel: LEDs, fans, CPU.
func (a *App) hwState() map[string]any {
	_, ledd := processRunning("ledd")
	connected := false
	if b, e := os.ReadFile(cpuStatusPath); e == nil {
		var s struct {
			Connected bool    `json:"connected"`
			Time      float64 `json:"time"`
		}
		if json.Unmarshal(b, &s) == nil {
			connected = s.Connected && time.Since(time.Unix(int64(s.Time), 0)) < time.Minute
		}
	}
	return map[string]any{
		"time":        time.Now().Unix(),
		"leds":        map[string]any{"green": ledOn(greenLEDNum), "red": ledOn(redLEDNum), "blue_breathing": ledd && connected, "ledd": ledd},
		"fans":        a.fanRPM(),
		"fan_percent": fanDuty(),
		"cpu":         a.cpuUsage(),
	}
}

// minerLogTail returns the end of the CPU miner's log.
func minerLogTail() map[string]any {
	b, e := os.ReadFile(minerLog)
	if e != nil {
		return map[string]any{"text": "No miner log yet (" + minerLog + ")."}
	}
	if len(b) > 24*1024 {
		b = b[len(b)-24*1024:]
		if i := strings.IndexByte(string(b), '\n'); i >= 0 {
			b = b[i+1:]
		}
	}
	return map[string]any{"text": string(b)}
}
