package main

// Web terminal. The dashboard runs as a short-lived CGI, so it cannot hold a shell itself. The first
// "term-open" starts a detached helper (this same binary with -term-daemon) that owns one login shell
// on a pseudo-terminal and keeps its recent output. Every later request (read, write, resize, close)
// talks to the helper over a unix socket that only root can open. All term-* actions are POST with the
// dashboard's CSRF token and Origin check (App.writable), and none of them run in the Windows preview.

import (
	"bufio"
	"encoding/json"
	"errors"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"time"
)

const (
	termRing     = 256 * 1024       // output kept for a reconnecting browser
	termIdle     = 20 * time.Minute // helper exits when no browser has asked for this long
	termPollWait = 1500 * time.Millisecond
)

type termReq struct {
	Op   string `json:"op"` // read, write, resize, close, ping
	Off  int64  `json:"off"`
	Data string `json:"data"`
	Rows int    `json:"rows"`
	Cols int    `json:"cols"`
}

type termResp struct {
	Data   string `json:"data"`
	Off    int64  `json:"off"`
	Exited bool   `json:"exited"`
	Error  string `json:"error,omitempty"`
}

func termSock(stateDir string) string { return filepath.Join(stateDir, "term.sock") }

// termCall sends one request to the helper.
func termCall(stateDir string, q termReq, wait time.Duration) (termResp, error) {
	var out termResp
	c, e := net.DialTimeout("unix", termSock(stateDir), time.Second)
	if e != nil {
		return out, e
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(wait + 3*time.Second))
	if e = json.NewEncoder(c).Encode(q); e != nil {
		return out, e
	}
	e = json.NewDecoder(bufio.NewReader(c)).Decode(&out)
	if e == nil && out.Error != "" {
		e = errors.New(out.Error)
	}
	return out, e
}

// termOpen makes sure a helper is running, starting one if needed.
func (a *App) termOpen() (any, error) {
	if _, e := termCall(a.StateDir, termReq{Op: "ping"}, 0); e == nil {
		return map[string]any{"open": true, "reused": true}, nil
	}
	if e := os.MkdirAll(a.StateDir, 0700); e != nil {
		return nil, e
	}
	self, e := os.Executable()
	if e != nil {
		return nil, e
	}
	os.Remove(termSock(a.StateDir))
	cmd := exec.Command(self, "-term-daemon", a.StateDir)
	cmd.SysProcAttr = detachedAttr()
	if e = cmd.Start(); e != nil {
		return nil, e
	}
	cmd.Process.Release()
	for i := 0; i < 40; i++ {
		if _, e = termCall(a.StateDir, termReq{Op: "ping"}, 0); e == nil {
			return map[string]any{"open": true, "reused": false}, nil
		}
		time.Sleep(50 * time.Millisecond)
	}
	return nil, fail(500, "The terminal helper did not start")
}

func (a *App) termOp(r *http.Request, op string) (any, error) {
	var q termReq
	if e := decodeJSON(r, &q); e != nil {
		return nil, e
	}
	q.Op = op
	if len(q.Data) > 64*1024 {
		return nil, fail(413, "Too much input at once")
	}
	wait := time.Duration(0)
	if op == "read" {
		wait = termPollWait
	}
	res, e := termCall(a.StateDir, q, wait)
	if e != nil {
		if op == "close" {
			return map[string]any{"closed": true}, nil
		}
		return nil, fail(410, "No terminal session; open a new one")
	}
	return res, nil
}
