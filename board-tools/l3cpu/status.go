package main

// Status file for the Heater OS dashboard: rewritten every 10 s, atomically (write temp, rename).
// Keep it in a root-only directory (default /tmp/l3lab): a fixed name in world-writable /tmp
// could be pre-created as a symlink by another user.

import (
	"encoding/json"
	"flag"
	"os"
	"path/filepath"
	"sync/atomic"
	"time"
)

var (
	connected atomic.Bool
	// Earnings estimate inputs (Mining-Dutch yespowerr16 / Yenten, 2026-12-09). The whole network
	// (about 452 kH/s) earns about 690 blocks x $0.035 = $24/day, so $24 / 452000 H/s per H/s.
	usdPerHsDay = flag.Float64("usd-per-hs-day", 24.0/452000, "estimated pool payout in USD per H/s per day")
	dogeUSD     = flag.Float64("doge-usd", 0.048, "DOGE price in USD for the earnings estimate")
	ratesDate   = flag.String("rates-date", "2026-12-09", "date the two rates above were taken")
)

func (m *miner) writeStatus(path, pool, user string) {
	if path == "" {
		return
	}
	os.MkdirAll(filepath.Dir(path), 0o700)
	t0 := time.Now()
	type sample struct {
		t time.Time
		h uint64
	}
	ring := []sample{{t0, 0}}
	for now := range time.Tick(10 * time.Second) {
		h := m.hashes.Load()
		ring = append(ring, sample{now, h})
		if len(ring) > 31 { // 5 minutes of 10 s samples
			ring = ring[1:]
		}
		rate := float64(h-ring[0].h) / now.Sub(ring[0].t).Seconds()
		avg := float64(h) / now.Sub(t0).Seconds()
		diff, _ := m.diff.Load().(float64)
		dogeDay := 0.0
		if *dogeUSD > 0 {
			dogeDay = avg * *usdPerHsDay / *dogeUSD
		}
		// What the accepted shares are worth: each share stands for diff x 65536 hashes on average.
		earnedHashes := float64(m.accepted.Load()) * diff * 65536
		b, _ := json.Marshal(map[string]any{
			"miner": "l3cpu", "algo": m.algo, "pool": pool, "worker": user, "dev_slice": m.login.Load().dev, "needs_login": user == "",
			"connected": connected.Load(), "difficulty": diff,
			"hashrate": rate, "average_hashrate": avg, "unit": "H/s",
			"hashes": h, "submitted": m.submitted.Load(), "accepted": m.accepted.Load(), "rejected": m.rejected.Load(),
			"elapsed": int64(now.Sub(t0).Seconds()), "time": now.Unix(),
			"earnings": map[string]any{
				"doge_per_day": dogeDay, "usd_per_day": avg * *usdPerHsDay,
				"doge_earned":    earnedHashes / 86400 * *usdPerHsDay / max(*dogeUSD, 1e-9),
				"usd_per_hs_day": *usdPerHsDay, "doge_usd": *dogeUSD, "rates_date": *ratesDate,
				"note": "Estimate from pool network hashrate, block value and DOGE price; the pool pays what it pays.",
			},
		})
		tmp := path + ".tmp"
		os.Remove(tmp)
		if f, e := os.OpenFile(tmp, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o644); e == nil {
			_, werr := f.Write(b)
			if f.Close() == nil && werr == nil {
				os.Rename(tmp, path)
			}
		}
	}
}
