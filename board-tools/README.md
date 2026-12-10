# ORPHAN/L3+ board tools

The programs and scripts that turn an Antminer L3+ control board into **ORPHAN/L3+**: a board that
mines on its own CPU, runs an OLED status screen and demo show, and still switches back to stock
hashboard mining. They all live in `/config` on the board (the one partition that survives reboots
and firmware updates) and are started by `boot.sh`, which JMSCNC Heater OS 0.1.5 and newer runs at
the end of every boot.

The dashboard's **Board menu** page drives all of this from the browser, and its terminal opens the
same login menu as SSH.

| On the board | Source | What it does |
|---|---|---|
| `/config/boot.sh` | `scripts/boot.sh` | Picks the mode from `/config/mode`, starts everything below, keeps l3cpu running |
| `/config/menu` | `scripts/menu.in.sh` → `menu.sh` | The ORPHAN/L3+ login menu (every SSH login and the dashboard terminal) |
| `/config/mine` | `scripts/mine.sh` | `mine on` / `mine off`: pause or resume mining in either mode, kept across reboots |
| `/config/l3cpu` | `l3cpu/` | The CPU miner: yespowerr16 (Yenten) or scrypt, stratum v1 |
| `/config/beep` | `l3cpu/cmd/beep` | Plays a MIDI file on the board's piezo (the share sound) |
| `/config/dixie` | `l3cpu/cmd/dixie` | A short horn call on the piezo (pin test, public-domain 1859 tune) |
| `/config/mpuclk` | `l3cpu/cmd/mpuclk` | Sets the AM335x CPU clock at runtime (`/config/mpu.mhz`, checked after boot) |
| `/config/hbcheck` | `cmd/hbcheck.c` | Hashboard health check on one connector: power, chip count, idle clock, no mining |
| `/config/ledd` | `cmd/ledd.c` | Blue LED breathes while the miner is connected |
| `/config/oled` | `../board-demo/oled/` | SSD1306 status screen and the 42-effect demo show |
| `/config/lofi` | `../board-demo/lofi/` | 1-bit music on the piezo by DMA |

## Modes

- **cpu** (default when `boot.sh` and `l3cpu` are present): cgminer and the vendor extras are off;
  l3cpu mines on the control board's Cortex-A8. The OLED shows status, or the demo show when paused.
- **hashboards**: stock Bitmain cgminer mines on the L3+ hashboards exactly as before; the
  dashboard shows the hashboards. The OLED can stay on a spare header (it shares the bus safely).

Switch from the dashboard (Board menu, type YES) or the login menu (option 2). The board reboots
into the new mode. `rm /config/boot.sh` and a reboot gives plain stock Heater OS.

## Files in `/config` the tools read

| File | Meaning |
|---|---|
| `mode` | `cpu` or `hashboards` |
| `mine.off` | present: mining paused (either mode) |
| `l3cpu.args` | the CPU miner login, written by the dashboard's Pools page: `POOL`, `WORKER`, `PASS`, `ALGO`, `EXTRA` |
| `l3lab-devsupport.json` | Dev support setting (shared with the hashboard miner) |
| `mpu.mhz` | CPU clock to set 2 minutes after boot (850 is fine on most boards; 1000 hangs) |
| `fan.pct` | fan duty in CPU mode (hashboard mode: cgminer runs the fans) |
| `oled.khz` | OLED I2C clock (default about 1500) |

## Developer support (on by default, opt-out)

l3cpu mines for its developer (Rev. J. Money, Mining-Dutch account `revjmoney.l3heater`) for a
small slice of every hour: **1% by default** (36 seconds an hour), the same setting as the
dashboard's hashboard dev support. Change it (0 to 5%) or turn it off on the dashboard's
**Dev support** page; l3cpu reads `/config/l3lab-devsupport.json` every few seconds. The slice
time is spread across boards by hostname. While it runs, the log says so and the dashboard shows
**DEV SUPPORT SLICE**. The rest of the hour mines to your own login.

l3cpu has **no built-in pool login**: until you set yours on the Pools page it waits and says so.

## Building

Everything here is plain static Linux ARM (`GOOS=linux GOARCH=arm GOARM=7`, or
`arm-linux-gnueabihf-gcc -static`).

```sh
# l3cpu with the fast C yespower (needs a Linux box with arm-linux-gnueabihf-gcc and Go):
cd l3cpu && BUILD_HOST=me@buildbox sh build-arm.sh
# pure-Go l3cpu (slower, no C compiler needed), and the small Go tools:
cd l3cpu && CGO_ENABLED=0 GOOS=linux GOARCH=arm GOARM=7 go build -trimpath -ldflags='-s -w' -o l3cpu .
cd l3cpu && CGO_ENABLED=0 GOOS=linux GOARCH=arm GOARM=7 go build -trimpath -ldflags='-s -w' -o beep ./cmd/beep
# C tools:
arm-linux-gnueabihf-gcc -static -O2 -o hbcheck cmd/hbcheck.c
arm-linux-gnueabihf-gcc -static -O2 -o ledd cmd/ledd.c -lm
# the menu (adds the banner and version to menu.in.sh):
python scripts/mkmenu.py
```

Copy the binaries and scripts to `/config` with their `/config` names, `chmod +x` them, and reboot.
`l3cpu -selftest -algo yespowerr16 -verify 100` must print the digest `9c085d423876282e7a7ef7c4`.

## Safety notes

- `hbcheck` powers one hashboard for under 40 seconds at the chips' idle clock. Unplug everything
  else from the J headers first; the hashboard needs its 12 V supply and both fans.
- `mpuclk` and `dixie` poke SoC registers through `/dev/mem`. They are written for the AM3352 on
  this board only.
- Overclocking is checked: after setting `mpu.mhz`, `boot.sh` hashes 100 known inputs and drops
  back to 550 MHz if the answer is wrong. SSH is always up before the clock changes.

## Licence

MIT (see `../LICENSE`), except `l3cpu/ypopt/` (2-clause BSD, Colin Percival and Alexander Peslyak;
notices in each file). The OLED demo is GPL-3.0 because of its Acidwarp port (see `../NOTICE.md`).

By Rev. J. Money · [jmscnc.com](https://jmscnc.com) · [☕ Buy me a coffee](https://buymeacoffee.com/revjmoney)
