package main

// Board menu: everything the SSH login menu (/config/menu) does, as dashboard actions. The tools are
// the ORPHAN/L3+ board tools in /config (see board-tools/); on a board without them the actions say so.
// Every action keeps the menu's guards server-side: no demo show or manual fan in hashboard mode,
// no hashboard health check while cgminer runs, typed confirmation for the mode switch.

import (
	"bufio"
	"errors"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
)

var (
	boardConfig = "/config"   // where the board tools and their flags live
	boardJobDir = "/tmp/l3lab" // root-only
)

func boardFile(name string) string { return filepath.Join(boardConfig, name) }
func exists(p string) bool          { _, e := os.Stat(p); return e == nil }

// boardMode is "cpu" or "hashboards". /config/mode decides; with no file, a board that has the CPU
// miner installed defaults to cpu (like boot.sh), and a plain Heater OS board mines on hashboards.
func boardMode() string {
	b, _ := os.ReadFile(boardFile("mode"))
	switch strings.TrimSpace(string(b)) {
	case "hashboards":
		return "hashboards"
	case "cpu":
		return "cpu"
	}
	if exists(boardFile("boot.sh")) && exists(boardFile("l3cpu")) {
		return "cpu"
	}
	return "hashboards"
}

func minePaused() bool { return exists(boardFile("mine.off")) }

func cgminerRunning() bool {
	out, _ := run(2*time.Second, "pidof", "cgminer")
	return len(strings.TrimSpace(string(out))) > 0
}

func readTrim(p string) string { b, _ := os.ReadFile(p); return strings.TrimSpace(string(b)) }

// demoEffects asks the OLED program for its effect names.
func demoEffects() []string {
	if !exists(boardFile("oled")) {
		return nil
	}
	out, e := run(3*time.Second, boardFile("oled"), "-list")
	if e != nil {
		return nil
	}
	var names []string
	sc := bufio.NewScanner(strings.NewReader(string(out)))
	for sc.Scan() {
		if n := strings.TrimSpace(sc.Text()); n != "" {
			names = append(names, n)
		}
	}
	return names
}

func (a *App) boardInfo() (any, error) {
	mode := boardMode()
	tools := map[string]bool{}
	for _, t := range []string{"menu", "mine", "oled", "beep", "hbcheck", "l3cpu", "boot.sh", "mpuclk", "lofi"} {
		tools[t] = exists(boardFile(t))
	}
	connectors := []map[string]any{}
	for i, g := range []int{51, 48, 47, 44} { // hashboard PLUG0-3
		v := readTrim("/sys/class/gpio/gpio" + strconv.Itoa(g) + "/value")
		connectors = append(connectors, map[string]any{"j": i + 1, "present": v == "1", "known": v != ""})
	}
	demo := ""
	demoOn := exists("/tmp/oled.demo")
	if demoOn {
		demo = readTrim("/tmp/oled.demo")
	}
	up := 0.0
	if f := strings.Fields(readTrim("/proc/uptime")); len(f) > 0 {
		up, _ = strconv.ParseFloat(f[0], 64)
	}
	load := ""
	if f := strings.Fields(readTrim("/proc/loadavg")); len(f) > 0 {
		load = f[0]
	}
	mhz := readTrim(boardFile("mpu.mhz"))
	if mhz == "" {
		mhz = "550"
	}
	effects := demoEffects()
	if a.Preview && effects == nil { // the Windows preview cannot run the board's oled; show the stock list
		effects = previewEffects
	}
	job := a.jobState()
	return map[string]any{
		"mode": mode, "paused": minePaused(), "cgminer_running": cgminerRunning(), "tools": tools,
		"connectors": connectors, "demo_running": demoOn, "demo_effect": demo, "effects": effects,
		"mhz": mhz, "load": load, "uptime": up, "fan_pct": readTrim(boardFile("fan.pct")),
		"oled_khz": readTrim(boardFile("oled.khz")), "job": job, "preview": a.Preview,
	}, nil
}

func needTool(name string) error {
	if !exists(boardFile(name)) {
		return fail(404, "This board does not have the ORPHAN/L3+ board tools installed ("+boardFile(name)+" is missing). See board-tools/ in the repository.")
	}
	return nil
}

func (a *App) boardMine(r *http.Request) (any, error) {
	var in struct {
		On bool `json:"on"`
	}
	if e := decodeJSON(r, &in); e != nil {
		return nil, e
	}
	if e := needTool("mine"); e != nil {
		return nil, e
	}
	arg := "off"
	if in.On {
		arg = "on"
	}
	out, e := run(30*time.Second, boardFile("mine"), arg)
	return map[string]any{"paused": minePaused(), "message": strings.TrimSpace(string(out))}, e
}

func (a *App) boardSwitchMode(r *http.Request) (any, error) {
	var in struct {
		Mode    string `json:"mode"`
		Confirm string `json:"confirm"`
	}
	if e := decodeJSON(r, &in); e != nil {
		return nil, e
	}
	if in.Mode != "cpu" && in.Mode != "hashboards" {
		return nil, fail(400, "Mode must be cpu or hashboards")
	}
	if in.Confirm != "YES" {
		return nil, fail(400, "Type YES to switch modes; the board reboots")
	}
	if in.Mode == "cpu" {
		if e := needTool("l3cpu"); e != nil {
			return nil, e
		}
	}
	if e := needTool("boot.sh"); e != nil {
		return nil, e
	}
	if boardMode() == in.Mode {
		return nil, fail(409, "The board is already in "+in.Mode+" mode")
	}
	if e := atomicFile(boardFile("mode"), []byte(in.Mode+"\n"), 0644); e != nil {
		return nil, e
	}
	run(5*time.Second, "sync")
	if e := deferredReboot(); e != nil {
		return nil, e
	}
	return map[string]any{"mode": in.Mode, "rebooting": true, "message": "Switching to " + in.Mode + " mode. The board reboots; back in about a minute."}, nil
}

var effectName = regexp.MustCompile(`^[A-Z0-9 ]{1,20}$`)

func (a *App) boardDemo(r *http.Request) (any, error) {
	var in struct {
		Op     string `json:"op"` // all, effect, stop
		Effect string `json:"effect"`
		Pause  bool   `json:"pause"` // pause mining first (the show is smoother)
	}
	if e := decodeJSON(r, &in); e != nil {
		return nil, e
	}
	if in.Op == "stop" {
		os.Remove("/tmp/oled.demo")
		return map[string]any{"demo_running": false, "message": "Back to the status screen (with mining paused the show returns in about 15 s)."}, nil
	}
	if boardMode() == "hashboards" {
		return nil, fail(409, "Hashboard mode: the demo show is off so the hashboards keep the I2C bus. Switch to CPU mode for it.")
	}
	if e := needTool("oled"); e != nil {
		return nil, e
	}
	body := ""
	if in.Op == "effect" {
		ok := false
		for _, n := range demoEffects() {
			if n == in.Effect {
				ok = true
			}
		}
		if !ok || !effectName.MatchString(in.Effect) {
			return nil, fail(400, "Unknown demo effect")
		}
		body = in.Effect + "\n"
	} else if in.Op != "all" {
		return nil, fail(400, "Unknown demo request")
	}
	if in.Pause && !minePaused() && exists(boardFile("mine")) {
		run(30*time.Second, boardFile("mine"), "off")
	}
	if e := os.WriteFile("/tmp/oled.demo", []byte(body), 0644); e != nil {
		return nil, e
	}
	msg := "The full demo show is starting on the OLED."
	if body != "" {
		msg = "Now looping " + in.Effect + " on the OLED."
	}
	return map[string]any{"demo_running": true, "message": msg}, nil
}

func (a *App) boardBeep() (any, error) {
	if e := needTool("beep"); e != nil {
		return nil, e
	}
	_, e := run(20*time.Second, boardFile("beep"))
	return map[string]any{"played": e == nil}, e
}

// ---- long jobs (hashboard check, speed test): run detached, output to a log the page polls ----

func (a *App) jobPaths() (log, pid, name string) {
	return filepath.Join(boardJobDir, "job.log"), filepath.Join(boardJobDir, "job.pid"), filepath.Join(boardJobDir, "job.name")
}

func (a *App) jobState() map[string]any {
	logp, pidp, namep := a.jobPaths()
	running := false
	if p, e := strconv.Atoi(readTrim(pidp)); e == nil && p > 1 && exists("/proc/"+strconv.Itoa(p)) {
		running = true
	}
	return map[string]any{"running": running, "name": readTrim(namep), "has_log": exists(logp)}
}

func (a *App) boardJob(r *http.Request) (any, error) {
	var in struct {
		Job       string `json:"job"` // hbcheck, selftest
		Connector int    `json:"connector"`
		Confirm   string `json:"confirm"`
	}
	if e := decodeJSON(r, &in); e != nil {
		return nil, e
	}
	if st := a.jobState(); st["running"] == true {
		return nil, fail(409, "Another board job is still running")
	}
	var cmd *exec.Cmd
	name := ""
	switch in.Job {
	case "hbcheck":
		if e := needTool("hbcheck"); e != nil {
			return nil, e
		}
		if in.Connector < 1 || in.Connector > 4 {
			return nil, fail(400, "Connector must be 1 to 4")
		}
		if strings.ToUpper(in.Confirm) != "GO" {
			return nil, fail(400, "Type GO to power the hashboard for the test")
		}
		if cgminerRunning() {
			return nil, fail(409, "cgminer is running the hashboards. Pause mining first, then run the check.")
		}
		cmd = exec.Command(boardFile("hbcheck"), strconv.Itoa(in.Connector))
		name = "Hashboard health check J" + strconv.Itoa(in.Connector)
	case "selftest":
		if e := needTool("l3cpu"); e != nil {
			return nil, e
		}
		cmd = exec.Command(boardFile("l3cpu"), "-selftest", "-algo", "yespowerr16", "-bench", "5s", "-verify", "100")
		name = "Speed test and self check"
	default:
		return nil, fail(400, "Unknown board job")
	}
	logp, pidp, namep := a.jobPaths()
	os.MkdirAll(boardJobDir, 0700)
	f, e := os.OpenFile(logp, os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0600)
	if e != nil {
		return nil, e
	}
	defer f.Close()
	cmd.Stdout, cmd.Stderr = f, f
	cmd.SysProcAttr = detachedAttr()
	if e = cmd.Start(); e != nil {
		return nil, e
	}
	os.WriteFile(pidp, []byte(strconv.Itoa(cmd.Process.Pid)+"\n"), 0600)
	os.WriteFile(namep, []byte(name+"\n"), 0600)
	cmd.Process.Release()
	return map[string]any{"started": true, "name": name}, nil
}

func (a *App) jobLog() (any, error) {
	logp, _, _ := a.jobPaths()
	b, e := os.ReadFile(logp)
	if e != nil && !errors.Is(e, os.ErrNotExist) {
		return nil, e
	}
	if len(b) > 64*1024 {
		b = b[len(b)-64*1024:]
	}
	st := a.jobState()
	st["text"] = string(b)
	return st, nil
}

// previewEffects is the demo show's playlist as /config/oled -list prints it (preview only).
var previewEffects = strings.Fields("STARFIELD PLASMA SOLIDS FIRE TUNNEL DONUT METABALLS ROTOZOOM BOUNCER SCROLLER GLENZ MANDELBROT TWISTER VOXEL LIFE ACIDWARP VECTOR_BALLS MOIRE RAIN DOT_MORPH RIPPLES OUTRUN JULIA RAYCASTER SHADEBOBS FOUNTAIN LORENZ KALEIDOSCOPE DOT_TUNNEL SCOPE IFS_MORPH SPIROGRAPH MAZE TREE ANTS RULES SNOWFALL FLOW BOBS FIREWORKS ROTATOCAM JMSCNC")

func init() {
	for i, n := range previewEffects {
		previewEffects[i] = strings.ReplaceAll(n, "_", " ")
	}
}
