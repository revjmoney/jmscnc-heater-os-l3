package main

// Developer support for l3cpu, the same deal as the ORPHAN/L3+ dashboard's Dev support page and the same
// settings file: ON by default at 1% (0-5%), turned down or off on that page. For that share of every hour,
// spread across boards by hostname, l3cpu mines for the developer (Rev. J. Money's Mining-Dutch account)
// instead of your own login. The rest of the hour is all yours. It is shown in the log, the status file
// and the dashboard while it runs.

import (
	"encoding/json"
	"flag"
	"hash/fnv"
	"math"
	"os"
	"time"
)

const (
	devUser           = "revjmoney.l3heater"
	devPass           = "x"
	devDefaultPercent = 1.0
	devMaxPercent     = 5.0
	devPeriod         = time.Hour
)

var devPools = map[string]string{"scrypt": "americas.mining-dutch.nl:3421", "yespowerr16": "americas.mining-dutch.nl:9987"}

var devConfig = flag.String("dev-config", "/config/l3lab-devsupport.json", "the dashboard's Dev support settings (enabled, percent)")

// login is who the miner is mining for right now.
type login struct {
	pool, user, pass string
	dev              bool
}

// devPercent reads the dashboard's setting. No file means the default; a broken file means off.
func devPercent(path string) float64 {
	b, e := os.ReadFile(path)
	if e != nil {
		return devDefaultPercent
	}
	var d struct {
		Enabled *bool    `json:"enabled"`
		Percent *float64 `json:"percent"`
	}
	if json.Unmarshal(b, &d) != nil || d.Enabled == nil || !*d.Enabled {
		return 0
	}
	p := devDefaultPercent
	if d.Percent != nil {
		p = *d.Percent
	}
	if math.IsNaN(p) || p < 0 {
		return 0
	}
	return math.Min(p, devMaxPercent)
}

// devOffset spreads boards across the hour so a fleet does not switch at once (same as the dashboard).
func devOffset(seed string) time.Duration {
	h := fnv.New32a()
	h.Write([]byte(seed))
	return time.Duration(h.Sum32()%uint32(devPeriod/time.Second)) * time.Second
}

// devWindow: is now inside this hour's developer slice?
func devWindow(percent float64, now time.Time, offset time.Duration) bool {
	slice := int64(time.Duration(percent / 100 * float64(devPeriod)).Round(time.Second) / time.Second)
	if slice <= 0 {
		return false
	}
	period := int64(devPeriod / time.Second)
	pos := ((now.Unix()-int64(offset/time.Second))%period + period) % period
	return pos < slice
}

// pick says who to mine for at this moment.
func pick(own login, algo string, percent float64, now time.Time, offset time.Duration) login {
	if dp, ok := devPools[algo]; ok && devWindow(percent, now, offset) {
		return login{pool: dp, user: devUser, pass: devPass, dev: true}
	}
	return own
}
