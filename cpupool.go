package main

// CPU miner pool login: /config/l3cpu.args, a small shell file that boot.sh sources before it starts
// l3cpu. Every value is checked against a tight character set before it is written, so the file can
// never carry shell syntax. Saving restarts l3cpu (boot.sh's loop brings it back with the new login).

import (
	"bufio"
	"bytes"
	"fmt"
	"net/http"
	"os"
	"regexp"
	"strconv"
	"strings"
	"syscall"
	"time"
)

var (
	cpuPoolRe   = regexp.MustCompile(`^[A-Za-z0-9.-]{1,120}:[0-9]{1,5}$`)
	cpuWorkerRe = regexp.MustCompile(`^[A-Za-z0-9._@+-]{1,128}$`)
	cpuPassRe   = regexp.MustCompile(`^[A-Za-z0-9._=,:+-]{0,64}$`)
	cpuExtraRe  = regexp.MustCompile(`^[A-Za-z0-9 ./_=:-]{0,200}$`)
	argsLineRe  = regexp.MustCompile(`^([A-Z]+)=(?:'([^']*)'|"([^"]*)"|(\S*))\s*$`)
)

type cpuPool struct {
	Pool   string `json:"pool"`
	Worker string `json:"worker"`
	Pass   string `json:"pass"`
	Algo   string `json:"algo"`
	Extra  string `json:"extra,omitempty"`
}

func cpuArgsFile() string { return boardFile("l3cpu.args") }

// readCPUPool parses the args file (only plain NAME=value lines; anything else is ignored).
func readCPUPool() cpuPool {
	p := cpuPool{Pass: "x", Algo: "yespowerr16"}
	b, e := os.ReadFile(cpuArgsFile())
	if e != nil {
		return p
	}
	sc := bufio.NewScanner(bytes.NewReader(b))
	for sc.Scan() {
		m := argsLineRe.FindStringSubmatch(strings.TrimSpace(sc.Text()))
		if m == nil {
			continue
		}
		v := m[2] + m[3] + m[4]
		switch m[1] {
		case "POOL":
			p.Pool = v
		case "WORKER":
			p.Worker = v
		case "PASS":
			p.Pass = v
		case "ALGO":
			p.Algo = v
		case "EXTRA":
			p.Extra = v
		}
	}
	return p
}

func (a *App) cpuPoolSettings() (any, error) {
	p := readCPUPool()
	return map[string]any{"pool": p.Pool, "worker": p.Worker, "pass": p.Pass, "algo": p.Algo,
		"default_pool": map[string]string{"yespowerr16": "americas.mining-dutch.nl:9987", "scrypt": "americas.mining-dutch.nl:8888"},
		"dev_support":  a.devSupport()}, nil
}

func (a *App) saveCPUPool(r *http.Request) (any, error) {
	var in cpuPool
	if e := decodeJSON(r, &in); e != nil {
		return nil, e
	}
	in.Pool = strings.TrimPrefix(strings.TrimSpace(in.Pool), "stratum+tcp://")
	in.Worker, in.Pass = strings.TrimSpace(in.Worker), strings.TrimSpace(in.Pass)
	if in.Pass == "" {
		in.Pass = "x"
	}
	switch {
	case in.Algo != "yespowerr16" && in.Algo != "scrypt":
		return nil, fmt.Errorf("Algorithm must be yespowerr16 or scrypt")
	case in.Pool != "" && !cpuPoolRe.MatchString(in.Pool):
		return nil, fmt.Errorf("Pool must be host:port, for example americas.mining-dutch.nl:9987 (or leave it empty for that default)")
	case !cpuWorkerRe.MatchString(in.Worker):
		return nil, fmt.Errorf("Worker must be your pool login, account.worker (letters, digits and . _ @ + -)")
	case !cpuPassRe.MatchString(in.Pass):
		return nil, fmt.Errorf("Password may use letters, digits and . _ = , : + - (up to 64)")
	}
	if port, _ := strconv.Atoi(in.Pool[strings.LastIndex(in.Pool, ":")+1:]); in.Pool != "" && (port < 1 || port > 65535) {
		return nil, fmt.Errorf("Pool port must be 1-65535")
	}
	old := readCPUPool() // keep the hand-set EXTRA flags (for example -on-accept /config/beep)
	if !cpuExtraRe.MatchString(old.Extra) {
		old.Extra = ""
	}
	var b strings.Builder
	b.WriteString("# l3cpu login, written by the ORPHAN/L3+ dashboard (Pools page); boot.sh reads it\n")
	fmt.Fprintf(&b, "POOL='%s'\nWORKER='%s'\nPASS='%s'\nALGO='%s'\n", in.Pool, in.Worker, in.Pass, in.Algo)
	if old.Extra != "" {
		fmt.Fprintf(&b, "EXTRA='%s'\n", old.Extra)
	}
	if e := writeFileAtomic(cpuArgsFile(), []byte(b.String()), 0o600); e != nil {
		return nil, e
	}
	msg := "Saved. The CPU miner uses it the next time it starts."
	if boardMode() == "cpu" && !minePaused() {
		restartL3cpu()
		msg = "Saved. The CPU miner restarts with the new login in about 10 seconds."
	}
	return map[string]any{"message": msg}, nil
}

// restartL3cpu stops the running miner by PID; boot.sh's loop starts it again with the new args.
func restartL3cpu() {
	out, _ := run(2*time.Second, "pidof", "l3cpu")
	for _, f := range strings.Fields(string(out)) {
		if pid, e := strconv.Atoi(f); e == nil && pid > 1 {
			if p, e := os.FindProcess(pid); e == nil {
				p.Signal(syscall.SIGTERM)
			}
		}
	}
}

func writeFileAtomic(path string, b []byte, mode os.FileMode) error {
	tmp := path + ".new"
	if e := os.WriteFile(tmp, b, mode); e != nil {
		return e
	}
	return replaceFile(tmp, path)
}
