// l3cpu: a small Scrypt (Litecoin/Dogecoin) stratum CPU miner for the Antminer L3+ control board's AM335x.
// Earns very little; mainly shows the board can do it. Part of ORPHAN/L3+ by Rev. J. Money (JMSCNC).
package main

import (
	"bufio"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"math"
	"math/big"
	"net"
	"os"
	"os/exec"
	"runtime"
	"sync"
	"sync/atomic"
	"time"
)

// A job is fully decoded and checked when it arrives, and carries its session's extranonce,
// so a malformed or hostile pool message can never crash the miner or mix two sessions.
type job struct {
	id, ntime                  string
	cb1, cb2, en1              []byte
	en2size                    int
	prev, version, nbits, time []byte
	branches                   [][]byte
	session                    uint64
}

type miner struct {
	algo       string
	login      atomic.Pointer[login] // who this session mines for (own login or the dev slice)
	conn       net.Conn
	wmu        sync.Mutex
	nextID     int64
	session    atomic.Uint64 // bumps on every (re)connect
	diff       atomic.Value  // float64
	cur        atomic.Pointer[job]
	gen        atomic.Uint64 // bumps on every new job: workers restart
	hashes     atomic.Uint64
	accepted   atomic.Uint64
	rejected   atomic.Uint64
	submitted  atomic.Uint64
	pending    sync.Map // id -> time sent
	jmu        sync.Mutex
	validJobs  []string // jobs the pool still takes shares for (cleared on clean_jobs)
}

func (m *miner) jobValid(id string) bool {
	m.jmu.Lock()
	defer m.jmu.Unlock()
	for _, v := range m.validJobs {
		if v == id {
			return true
		}
	}
	return false
}

func (m *miner) addJob(id string, clean bool) {
	m.jmu.Lock()
	defer m.jmu.Unlock()
	if clean {
		m.validJobs = m.validJobs[:0]
	}
	m.validJobs = append(m.validJobs, id)
	if len(m.validJobs) > 16 {
		m.validJobs = m.validJobs[len(m.validJobs)-16:]
	}
}

// topWord: the target's top 64 bits (of 256), for a fast first check.
func topWord(t *big.Int) uint64 {
	if t.BitLen() > 256 {
		return ^uint64(0)
	}
	var b [32]byte
	t.FillBytes(b[:])
	return binary.BigEndian.Uint64(b[:8])
}

// meetsTarget: hash (little-endian, as the hash function returns it) <= target.
// Compares the top 64 bits first; only a tie needs the big-number compare.
func meetsTarget(out *[32]byte, t *big.Int, top uint64) bool {
	h := binary.LittleEndian.Uint64(out[24:32])
	if h != top {
		return h < top
	}
	return new(big.Int).SetBytes(rev(out[:])).Cmp(t) <= 0
}

const (
	maxLine     = 64 << 10 // longest stratum line accepted
	maxBranches = 32
	maxCoinbase = 16 << 10
	maxPending  = 256
)

func sha256d(b []byte) []byte { a := sha256.Sum256(b); c := sha256.Sum256(a[:]); return c[:] }

// hexN decodes s and checks its length (n < 0: any length up to max).
func hexN(s string, n, max int) ([]byte, error) {
	if len(s) > 2*max {
		return nil, fmt.Errorf("field too long")
	}
	b, e := hex.DecodeString(s)
	if e != nil || (n >= 0 && len(b) != n) {
		return nil, fmt.Errorf("bad hex field %.20q", s)
	}
	return b, nil
}

func rev(b []byte) []byte {
	o := make([]byte, len(b))
	for i := range b {
		o[i] = b[len(b)-1-i]
	}
	return o
}

// header80 builds the 80-byte block header (nonce left zero) for one extranonce2.
func header80(j *job, en2 []byte) []byte {
	cb := make([]byte, 0, len(j.cb1)+len(j.en1)+len(en2)+len(j.cb2))
	cb = append(append(append(append(cb, j.cb1...), j.en1...), en2...), j.cb2...)
	root := sha256d(cb)
	for _, br := range j.branches {
		root = sha256d(append(root, br...))
	}
	h := make([]byte, 0, 80)
	h = append(h, rev(j.version)...)
	for i := 0; i < 32; i += 4 { // stratum sends prevhash as 8 words, each byte swapped
		h = append(h, j.prev[i+3], j.prev[i+2], j.prev[i+1], j.prev[i])
	}
	h = append(h, root...)
	h = append(h, rev(j.time)...)
	h = append(h, rev(j.nbits)...)
	return append(h, 0, 0, 0, 0)
}

// target for a pool share difficulty (diff 1 = 0xffff << 224 / 65536 style, as cpuminer does for scrypt/yespower).
func target(diff float64) *big.Int {
	t := new(big.Int).Lsh(big.NewInt(0xffff), 224)
	f := new(big.Float).Quo(new(big.Float).SetInt(t), big.NewFloat(diff))
	r, _ := f.Int(nil)
	return r
}

func (m *miner) send(method string, params ...any) (int64, error) {
	m.wmu.Lock()
	defer m.wmu.Unlock()
	if m.conn == nil {
		return 0, fmt.Errorf("not connected")
	}
	m.nextID++
	b, _ := json.Marshal(map[string]any{"id": m.nextID, "method": method, "params": params})
	m.conn.SetWriteDeadline(time.Now().Add(20 * time.Second))
	if _, e := m.conn.Write(append(b, '\n')); e != nil {
		log.Printf("send %s: %v", method, e)
		return 0, e
	}
	return m.nextID, nil
}

func (m *miner) work(worker int) {
	hashFn := newHasher(m.algo)
	var out [32]byte
	var seq uint64
	for {
		j := m.cur.Load()
		if j == nil {
			time.Sleep(200 * time.Millisecond)
			continue
		}
		g := m.gen.Load()
		seq++
		// extranonce2: worker number in the top byte, a counter below, so threads never overlap
		en2 := make([]byte, j.en2size)
		v := seq
		for i := 0; i < len(en2); i++ {
			en2[len(en2)-1-i] = byte(v >> (8 * i))
		}
		en2[0] = byte(worker)
		h := header80(j, en2)
		tg := target(m.diff.Load().(float64))
		tgTop := topWord(tg)
		for nonce := uint32(0); ; nonce++ {
			if m.gen.Load() != g { // checked every hash: a hash takes about half a second here
				break
			}
			binary.LittleEndian.PutUint32(h[76:], nonce)
			hashFn(h, &out)
			m.hashes.Add(1)
			if meetsTarget(&out, tg, tgTop) {
				if j.session != m.session.Load() || !m.jobValid(j.id) {
					log.Printf("share found on an old job, dropped (pool already moved on)")
				} else if id, e := m.send("mining.submit", m.login.Load().user, j.id, hex.EncodeToString(en2), j.ntime, fmt.Sprintf("%08x", nonce)); e == nil {
					m.pending.Store(id, time.Now())
					m.submitted.Add(1)
					log.Printf("share found: job %s nonce %08x hash %x", j.id, nonce, rev(out[:])[:8])
				}
			}
			if nonce == 0xffffffff {
				break
			}
		}
	}
}

// readLine reads one line, refusing lines longer than maxLine (a pool cannot exhaust memory).
func readLine(r *bufio.Reader) ([]byte, error) {
	line, e := r.ReadSlice('\n')
	if e == bufio.ErrBufferFull {
		return nil, fmt.Errorf("pool sent a line over %d bytes", maxLine)
	}
	return line, e
}

func parseJob(p []json.RawMessage, en1 []byte, en2size int, session uint64) (*job, error) {
	if len(p) < 9 {
		return nil, fmt.Errorf("short notify")
	}
	str := func(i int) string { var v string; json.Unmarshal(p[i], &v); return v }
	j := &job{id: str(0), ntime: str(7), en1: en1, en2size: en2size, session: session}
	if j.id == "" || len(j.id) > 64 {
		return nil, fmt.Errorf("bad job id")
	}
	var e error
	if j.prev, e = hexN(str(1), 32, 32); e != nil {
		return nil, e
	}
	if j.cb1, e = hexN(str(2), -1, maxCoinbase); e != nil {
		return nil, e
	}
	if j.cb2, e = hexN(str(3), -1, maxCoinbase); e != nil {
		return nil, e
	}
	var br []string
	if json.Unmarshal(p[4], &br) != nil || len(br) > maxBranches {
		return nil, fmt.Errorf("bad merkle branches")
	}
	for _, s := range br {
		b, e := hexN(s, 32, 32)
		if e != nil {
			return nil, e
		}
		j.branches = append(j.branches, b)
	}
	if j.version, e = hexN(str(5), 4, 4); e != nil {
		return nil, e
	}
	if j.nbits, e = hexN(str(6), 4, 4); e != nil {
		return nil, e
	}
	if j.time, e = hexN(j.ntime, 4, 4); e != nil {
		return nil, e
	}
	return j, nil
}

func (m *miner) read(r *bufio.Reader, en1 []byte, en2size int, session uint64) error {
	for {
		m.conn.SetReadDeadline(time.Now().Add(10 * time.Minute))
		line, e := readLine(r)
		if e != nil {
			return e
		}
		var msg struct {
			ID     any             `json:"id"`
			Method string          `json:"method"`
			Params json.RawMessage `json:"params"`
			Result json.RawMessage `json:"result"`
			Error  json.RawMessage `json:"error"`
		}
		if json.Unmarshal(line, &msg) != nil {
			continue
		}
		switch msg.Method {
		case "mining.set_difficulty":
			var p []float64
			if json.Unmarshal(msg.Params, &p) == nil && len(p) > 0 {
				if d := p[0]; d > 0 && !math.IsInf(d, 0) && !math.IsNaN(d) {
					m.diff.Store(d)
					log.Printf("difficulty %g", d)
				} else {
					log.Printf("ignored bad difficulty %v", d)
				}
			}
		case "mining.notify":
			var p []json.RawMessage
			if json.Unmarshal(msg.Params, &p) != nil {
				continue
			}
			j, e := parseJob(p, en1, en2size, session)
			if e != nil {
				log.Printf("ignored bad job: %v", e)
				continue
			}
			var clean bool
			json.Unmarshal(p[8], &clean)
			m.addJob(j.id, clean)
			m.cur.Store(j)
			m.gen.Add(1)
		case "":
			if id, ok := msg.ID.(float64); ok {
				if _, was := m.pending.LoadAndDelete(int64(id)); was {
					if string(msg.Result) == "true" {
						m.accepted.Add(1)
						log.Printf("share ACCEPTED (%d accepted, %d rejected)", m.accepted.Load(), m.rejected.Load())
						onAccepted()
					} else {
						m.rejected.Add(1)
						log.Printf("share REJECTED: %.200s", msg.Error)
					}
				}
			}
		}
	}
}

func (m *miner) session1(l login) error {
	addr := l.pool
	m.login.Store(&l)
	d := net.Dialer{Timeout: 20 * time.Second, KeepAlive: 30 * time.Second}
	c, e := d.Dial("tcp", addr)
	if e != nil {
		return e
	}
	defer c.Close()
	sid := m.session.Add(1)
	m.wmu.Lock()
	m.conn = c
	m.wmu.Unlock()
	defer func() { m.wmu.Lock(); m.conn = nil; m.wmu.Unlock() }()
	r := bufio.NewReaderSize(c, maxLine)
	m.send("mining.subscribe", "l3cpu/0.2")
	c.SetReadDeadline(time.Now().Add(30 * time.Second))
	line, e := readLine(r)
	if e != nil {
		return e
	}
	var sub struct{ Result []json.RawMessage }
	if json.Unmarshal(line, &sub) != nil || len(sub.Result) < 3 {
		return fmt.Errorf("bad subscribe reply: %.200s", line)
	}
	var en1s string
	var en2size int
	json.Unmarshal(sub.Result[1], &en1s)
	json.Unmarshal(sub.Result[2], &en2size)
	en1, e := hexN(en1s, -1, 32)
	if e != nil {
		return e
	}
	if en2size < 1 || en2size > 16 {
		return fmt.Errorf("bad extranonce2 size %d", en2size)
	}
	m.send("mining.suggest_difficulty", 0.0001) // the pool clamps this to its floor
	m.send("mining.authorize", l.user, l.pass)
	if l.dev {
		log.Printf("dev support slice: mining for the developer at %s as %s (Dev support page: turn down or off)", addr, l.user)
	} else {
		log.Printf("connected to %s as %s (extranonce2 %d bytes)", addr, l.user, en2size)
	}
	connected.Store(true)
	defer connected.Store(false)
	return m.read(r, en1, en2size, sid)
}

// dropStale forgets share answers the pool never sent, so the pending list cannot grow forever.
func (m *miner) dropStale() {
	n := 0
	m.pending.Range(func(k, v any) bool {
		n++
		if time.Since(v.(time.Time)) > 5*time.Minute || n > maxPending {
			m.pending.Delete(k)
		}
		return true
	})
}

func main() {
	onAcceptCmd = flag.String("on-accept", "", "run this program after each accepted share (one at a time, e.g. /config/dixie)")
	statusPath := flag.String("status", "", "write a JSON status file here every 10 s (for the Heater OS dashboard)")
	algo := flag.String("algo", "scrypt", "scrypt or yespowerr16")
	pool := flag.String("pool", "", "stratum host:port (default: Mining-Dutch's port for -algo)")
	user := flag.String("user", "", "pool login (account.worker); required, set it on the dashboard's Pools page")
	pass := flag.String("pass", "x", "pool password field")
	threads := flag.Int("t", runtime.NumCPU(), "mining threads")
	test := flag.Bool("selftest", false, "check scrypt against known answers and print the speed")
	flag.Parse()
	if *test {
		selftest(*algo)
		return
	}
	if *pool == "" {
		*pool = map[string]string{"scrypt": "americas.mining-dutch.nl:8888", "yespowerr16": "americas.mining-dutch.nl:9987"}[*algo]
	}
	own := login{pool: *pool, user: *user, pass: *pass}
	m := &miner{algo: *algo}
	m.login.Store(&own)
	m.diff.Store(65536.0)
	go m.writeStatus(*statusPath, *pool, *user)
	if *user == "" {
		log.Printf("no pool login set: open the dashboard's Pools page (CPU miner) and enter your pool and worker")
		for {
			time.Sleep(time.Hour)
		}
	}
	host, _ := os.Hostname()
	offset := devOffset(host)
	want := func() login { return pick(own, *algo, devPercent(*devConfig), time.Now(), offset) }
	go func() { // end the session at a dev-slice edge so the main loop reconnects to the other login
		for range time.Tick(5 * time.Second) {
			if cur := m.login.Load(); cur != nil && want().dev != cur.dev {
				switching.Store(true)
				m.wmu.Lock()
				if m.conn != nil {
					m.conn.Close()
				}
				m.wmu.Unlock()
			}
		}
	}()
	for i := 0; i < *threads; i++ {
		go m.work(i)
	}
	go func() {
		last, t0 := uint64(0), time.Now()
		for range time.Tick(60 * time.Second) {
			h := m.hashes.Load()
			log.Printf("%.0f H/s, shares %d sent, %d accepted, %d rejected, up %s", float64(h-last)/60, m.submitted.Load(),
				m.accepted.Load(), m.rejected.Load(), time.Since(t0).Round(time.Minute))
			last = h
		}
	}()
	go func() {
		for range time.Tick(time.Minute) {
			m.dropStale()
		}
	}()
	backoff := []time.Duration{0, 2 * time.Second, 5 * time.Second, 15 * time.Second, 30 * time.Second}
	for fails := 0; ; {
		t0 := time.Now()
		e := m.session1(want())
		m.cur.Store(nil) // stop hashing the old session's job right away
		m.gen.Add(1)
		if time.Since(t0) > 2*time.Minute {
			fails = 0 // it was a working session: reconnect at once
		}
		wait := backoff[min(fails, len(backoff)-1)]
		fails++
		if switching.Swap(false) {
			wait, fails = 0, 0
		}
		log.Printf("pool connection lost: %v; reconnecting in %s", e, wait)
		time.Sleep(wait)
	}
}

var switching atomic.Bool

// newHasher gives each mining thread its own hash function with its own scratch memory.
func newHasher(algo string) func([]byte, *[32]byte) {
	switch algo {
	case "scrypt":
		s := new(scratch)
		return func(h []byte, o *[32]byte) { powHash(s, h, o) }
	case "yespowerr16":
		switch {
		case haveFast && *impl == "opt":
			return newOptYespower(4096, 16)
		case haveFast && *impl == "c":
			return newFastYespower(4096, 16)
		}
		c := newYespower(ypV10, 4096, 16, nil)
		return c.hash
	}
	log.Fatalf("unknown -algo %q", algo)
	return nil
}

var impl = flag.String("impl", "opt", "yespower code: opt (official optimized C), c (my C port) or go")

var verifyN = flag.Int("verify", 0, "with -selftest: hash this many nonces and print one digest over all outputs")

var benchDur = flag.Duration("bench", 10*time.Second, "how long -selftest measures the speed")

func selftest(algo string) {
	src := make([]byte, 80)
	if algo != "scrypt" && *verifyN > 0 {
		for i := range src {
			src[i] = byte(i * 3)
		}
		// Fixed work, one digest over every output: must match across clock settings.
		hf := newHasher(algo)
		var o [32]byte
		d := sha256.New()
		t0 := time.Now()
		for n := 0; n < *verifyN; n++ {
			binary.LittleEndian.PutUint32(src[76:], uint32(n))
			hf(src, &o)
			d.Write(o[:])
		}
		fmt.Printf("verify %d hashes digest %x  %.3f H/s\n", *verifyN, d.Sum(nil)[:12], float64(*verifyN)/time.Since(t0).Seconds())
		return
	}
	if haveFast {
		for i := range src {
			src[i] = byte(i * 13)
		}
		var a, b [32]byte
		newYespower(ypV10, 4096, 16, nil).hash(src, &a)
		newFastYespower(4096, 16)(src, &b)
		fmt.Printf("C and Go yespowerR16 agree: %v (%x)\n", a == b, a[:8])
	}
	// Official answers from yespower 1.0.1 TESTS-OK (input bytes i*3).
	for i := range src {
		src[i] = byte(i * 3)
	}
	for _, t := range []struct {
		v, n, r int
		pers    string
		want    string
	}{
		{ypV05, 2048, 8, "Client Key", "a59fec4c4fdda16e"},
		{ypV05, 2048, 8, "", "5ecbd8e8d7c90bae"},
		{ypV10, 2048, 8, "", "69e0e895b3df7aee"},
		{ypV10, 4096, 16, "", "33fb8f063824a4a0"},
		{ypV10, 1024, 32, "personality test", "1f0269acf565c49a"},
	} {
		var pers []byte
		if t.pers != "" {
			pers = []byte(t.pers)
		}
		var o [32]byte
		newYespower(t.v, t.n, t.r, pers).hash(src, &o)
		got := fmt.Sprintf("%x", o[:8])
		fmt.Printf("yespower(%d,%d,%d,%q) %s want %s ok=%v\n", t.v, t.n, t.r, t.pers, got, t.want, got == t.want)
	}
	if haveFast {
		var o [32]byte
		newOptYespower(4096, 16)(src, &o)
		fmt.Printf("opt yespowerR16 official test ok=%v", fmt.Sprintf("%x", o[:8]) == "33fb8f063824a4a0")
		fmt.Println()
		newFastYespower(4096, 16)(src, &o)
		fmt.Printf("C yespowerR16 official test ok=%v\n", fmt.Sprintf("%x", o[:8]) == "33fb8f063824a4a0")
	}
	if algo != "scrypt" {
		hf := newHasher(algo)
		var o [32]byte
		t0, n := time.Now(), 0
		for time.Since(t0) < *benchDur {
			binary.LittleEndian.PutUint32(src[76:], uint32(n))
			hf(src, &o)
			n++
		}
		fmt.Printf("%s speed: %.2f H/s on one thread\n", algo, float64(n)/time.Since(t0).Seconds())
		return
	}
	var s scratch
	out := make([]byte, 64)
	scryptN(&s, []byte{}, []byte{}, 16, out)
	want := "77d6576238657b203b19ca42c18a0497f16b4844e3074ae8dfdffa3fede21442fcd0069ded0948f8326a753a0fc81f17e8d3e0fb2e0d3628cf35e20c38d18906"
	fmt.Println("RFC 7914 vector 1:", hex.EncodeToString(out) == want)
	h := make([]byte, 80)
	for i := range h {
		h[i] = byte(i * 7)
	}
	var o [32]byte
	powHash(&s, h, &o)
	fmt.Println("header hash:", hex.EncodeToString(o[:]))
	t0, n := time.Now(), 0
	for time.Since(t0) < 5*time.Second {
		binary.LittleEndian.PutUint32(h[76:], uint32(n))
		powHash(&s, h, &o)
		n++
	}
	fmt.Printf("speed: %.0f H/s on one thread\n", float64(n)/time.Since(t0).Seconds())
	os.Exit(0)
}

var (
	onAcceptCmd  *string
	onAcceptBusy atomic.Bool
)

// onAccepted runs the -on-accept program in the background; a share that lands while it is still
// running is skipped, so calls never pile up.
func onAccepted() {
	if onAcceptCmd == nil || *onAcceptCmd == "" || !onAcceptBusy.CompareAndSwap(false, true) {
		return
	}
	go func() {
		defer onAcceptBusy.Store(false)
		if err := exec.Command(*onAcceptCmd).Run(); err != nil {
			log.Printf("on-accept: %v", err)
		}
	}()
}
