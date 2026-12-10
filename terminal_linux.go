//go:build linux

package main

import (
	"encoding/json"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"sync"
	"syscall"
	"time"
	"unicode/utf8"
	"unsafe"
)

// ---- helper process ----

type termState struct {
	mu     sync.Mutex
	cond   *sync.Cond
	buf    []byte // last termRing bytes of output
	total  int64  // bytes ever produced
	exited bool
	seen   time.Time
	pty    *os.File
	proc   *os.Process
}

func (t *termState) add(p []byte) {
	t.mu.Lock()
	t.buf = append(t.buf, p...)
	if len(t.buf) > termRing {
		t.buf = append([]byte(nil), t.buf[len(t.buf)-termRing:]...)
	}
	t.total += int64(len(p))
	t.mu.Unlock()
	t.cond.Broadcast()
}

func (t *termState) read(off int64) termResp {
	deadline := time.Now().Add(termPollWait)
	t.mu.Lock()
	defer t.mu.Unlock()
	for t.total <= off && !t.exited && time.Now().Before(deadline) {
		go func() { time.Sleep(100 * time.Millisecond); t.cond.Broadcast() }()
		t.cond.Wait()
	}
	start := t.total - int64(len(t.buf))
	if off < start || off > t.total {
		off = start // browser fell behind or is new: replay what we still have
	}
	data := t.buf[off-start:]
	// never end inside a UTF-8 character: the rest comes with the next read
	for i := 1; i <= 3 && i <= len(data); i++ {
		c := data[len(data)-i]
		if c&0x80 == 0 {
			break
		}
		if c&0xC0 == 0xC0 {
			if !utf8.FullRune(data[len(data)-i:]) {
				data = data[:len(data)-i]
			}
			break
		}
	}
	return termResp{Data: string(data), Off: off + int64(len(data)), Exited: t.exited}
}

func runTermDaemon(stateDir string) error {
	sock := termSock(stateDir)
	os.Remove(sock)
	old := syscall.Umask(0077)
	l, e := net.Listen("unix", sock)
	syscall.Umask(old)
	if e != nil {
		return e
	}
	defer os.Remove(sock)
	os.Chmod(sock, 0600)
	t := &termState{seen: time.Now()}
	t.cond = sync.NewCond(&t.mu)
	t.pty, t.proc, e = startShell(24, 80)
	if e != nil {
		return e
	}
	os.WriteFile(filepath.Join(stateDir, "term.pid"), []byte(strconv.Itoa(os.Getpid())+"\n"), 0600)
	defer os.Remove(filepath.Join(stateDir, "term.pid"))
	go func() {
		b := make([]byte, 8192)
		for {
			n, e := t.pty.Read(b)
			if n > 0 {
				t.add(b[:n])
			}
			if e != nil {
				break
			}
		}
		t.proc.Wait()
		t.mu.Lock()
		t.exited = true
		t.mu.Unlock()
		t.cond.Broadcast()
	}()
	go func() { // idle and end-of-session reaper
		for {
			time.Sleep(10 * time.Second)
			t.mu.Lock()
			idle, done := time.Since(t.seen), t.exited
			t.mu.Unlock()
			if idle > termIdle || (done && idle > 30*time.Second) {
				t.proc.Signal(syscall.SIGHUP)
				l.Close()
				return
			}
		}
	}()
	for {
		c, e := l.Accept()
		if e != nil {
			return nil
		}
		go t.serve(c, l)
	}
}

func (t *termState) serve(c net.Conn, l net.Listener) {
	defer c.Close()
	c.SetDeadline(time.Now().Add(termPollWait + 5*time.Second))
	var q termReq
	if json.NewDecoder(c).Decode(&q) != nil {
		return
	}
	t.mu.Lock()
	t.seen = time.Now()
	t.mu.Unlock()
	var res termResp
	switch q.Op {
	case "ping":
	case "read":
		res = t.read(q.Off)
	case "write":
		if _, e := t.pty.Write([]byte(q.Data)); e != nil {
			res.Error = "the shell has ended"
		}
	case "resize":
		if q.Rows >= 5 && q.Rows <= 200 && q.Cols >= 20 && q.Cols <= 400 {
			setWinsize(t.pty, q.Rows, q.Cols)
		}
	case "close":
		t.proc.Signal(syscall.SIGHUP)
		time.AfterFunc(300*time.Millisecond, func() { t.proc.Kill(); l.Close() })
	default:
		res.Error = "unknown terminal request"
	}
	json.NewEncoder(c).Encode(res)
}

func detachedAttr() *syscall.SysProcAttr { return &syscall.SysProcAttr{Setsid: true} }

func ioctl(fd uintptr, req uintptr, arg uintptr) error {
	if _, _, e := syscall.Syscall(syscall.SYS_IOCTL, fd, req, arg); e != 0 {
		return e
	}
	return nil
}

func setWinsize(f *os.File, rows, cols int) {
	ws := [4]uint16{uint16(rows), uint16(cols), 0, 0}
	ioctl(f.Fd(), syscall.TIOCSWINSZ, uintptr(unsafe.Pointer(&ws)))
}

// startShell runs a login shell on a new pseudo-terminal. As a login shell it reads /etc/profile,
// which opens the ORPHAN/L3+ menu exactly like an SSH login does.
func startShell(rows, cols int) (*os.File, *os.Process, error) {
	m, e := os.OpenFile("/dev/ptmx", os.O_RDWR|syscall.O_NOCTTY, 0)
	if e != nil {
		return nil, nil, e
	}
	var n uint32
	if e = ioctl(m.Fd(), syscall.TIOCGPTN, uintptr(unsafe.Pointer(&n))); e != nil {
		m.Close()
		return nil, nil, e
	}
	var unlock int32
	if e = ioctl(m.Fd(), syscall.TIOCSPTLCK, uintptr(unsafe.Pointer(&unlock))); e != nil {
		m.Close()
		return nil, nil, e
	}
	s, e := os.OpenFile("/dev/pts/"+strconv.Itoa(int(n)), os.O_RDWR|syscall.O_NOCTTY, 0)
	if e != nil {
		m.Close()
		return nil, nil, e
	}
	defer s.Close()
	setWinsize(m, rows, cols)
	cmd := exec.Command("/bin/sh")
	cmd.Args = []string{"-sh"} // leading dash: login shell
	cmd.Dir = "/root"
	if _, e := os.Stat("/root"); e != nil {
		cmd.Dir = "/"
	}
	cmd.Env = []string{"HOME=/root", "USER=root", "LOGNAME=root", "SHELL=/bin/sh", "TERM=xterm",
		"PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin"}
	cmd.Stdin, cmd.Stdout, cmd.Stderr = s, s, s
	cmd.SysProcAttr = &syscall.SysProcAttr{Setsid: true, Setctty: true, Ctty: 0}
	if e = cmd.Start(); e != nil {
		m.Close()
		return nil, nil, e
	}
	return m, cmd.Process, nil
}
