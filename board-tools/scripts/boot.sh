#!/bin/sh
# /config/boot.sh: run by Heater OS 0.1.5+ at the end of boot (S98l3lab-boothook).
# ORPHAN/L3+ (JMSCNC, Rev. J. Money). Two modes, picked by /config/mode (the login menu switches it):
#   cpu (default)  cgminer and the extras off, our CPU miner l3cpu runs; network, SSH, web dashboard stay on.
#   hashboards     Heater OS as stock: cgminer mines on the L3+ hashboards, the dashboard shows it.
# Both: login menu, OLED, overclock. /config/mine.off pauses mining in either mode.
# To go back to plain stock: rm /config/boot.sh and reboot.
PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin
mkdir -p /tmp/l3lab && chmod 700 /tmp/l3lab
MODE=cpu
[ "$(cat /config/mode 2>/dev/null)" = hashboards ] && MODE=hashboards
echo "$(date) boot.sh: mode $MODE" >> /tmp/l3lab/boot-hook.log
if [ $MODE = cpu ] || [ -f /config/mine.off ]; then
    touch /tmp/l3lab/cgminer.off          # watchdog stands down (dashboard shows the CPU miner in cpu mode)
    sleep 5
    /etc/init.d/cgminer.sh stop >/dev/null 2>&1; killall screen cgminer 2>/dev/null
fi
if [ $MODE = cpu ]; then
    /etc/init.d/l3lab-scheduler stop >/dev/null 2>&1   # schedule and dev slice drive cgminer only
    /etc/init.d/avahi stop >/dev/null 2>&1; killall avahi-daemon 2>/dev/null
    /etc/init.d/ntpd stop >/dev/null 2>&1; killall ntpd 2>/dev/null
    killall monitor-ipsig monitor-recobtn syslogd klogd 2>/dev/null
fi

# CPU overclock: the bootloader leaves the AM335x at 550 MHz. /config/mpu.mhz (e.g. 850) raises it
# 2 minutes after boot (so SSH is always reachable first to undo it: rm /config/mpu.mhz), then checks
# 100 known hashes and drops back to 550 if the digest is wrong. 1000 MHz hangs this board.
if [ -f /config/mpu.mhz ] && [ -x /config/mpuclk ]; then
    ( sleep 120
      /config/mpuclk "$(cat /config/mpu.mhz)" >> /tmp/l3lab/l3cpu.log 2>&1
      o=$(/config/l3cpu -selftest -algo yespowerr16 -verify 100 2>&1 | grep verify)
      echo "$(date) overclock check: $o" >> /tmp/l3lab/l3cpu.log
      case "$o" in
        *9c085d423876282e7a7ef7c4*) ;;
        *) /config/mpuclk 550 >> /tmp/l3lab/l3cpu.log 2>&1; echo "$(date) overclock check FAILED, back to 550" >> /tmp/l3lab/l3cpu.log ;;
      esac ) &
fi

# Manual fan speed from the dashboard (/config/fan.pct, 0-100); fan PWM is ehrpwm pwm1, 100 us period.
if [ $MODE = cpu ] && [ -f /config/fan.pct ]; then   # hashboard mode: cgminer runs the fans
    [ -d /sys/class/pwm/pwm1 ] || { echo 1 > /sys/class/pwm/export; echo 100000 > /sys/class/pwm/pwm1/period_ns; echo 1 > /sys/class/pwm/pwm1/run; }
    pct=$(cat /config/fan.pct)
    case "$pct" in ''|*[!0-9]*) pct=100 ;; esac
    [ "$pct" -gt 100 ] && pct=100
    echo $(( $(cat /sys/class/pwm/pwm1/period_ns) * pct / 100 )) > /sys/class/pwm/pwm1/duty_ns
fi

# ORPHAN/L3+ login menu (/config/menu): every interactive SSH login opens it; "menu" brings it back.
# The root filesystem lives in RAM, so the hook goes back into /etc/profile at every boot.
if [ -x /config/menu ]; then
    ln -sf /config/menu /usr/bin/menu
    grep -q HEATER_MENU /etc/profile || cat >> /etc/profile <<'HOOK'
PS1='\[\033[38;5;208m\]orphan\[\033[0m\]:\w\$ '
if [ -t 0 ] && [ -z "$HEATER_MENU" ] && [ -x /config/menu ]; then
    export HEATER_MENU=1
    /config/menu; [ $? = 9 ] && exit
fi
HOOK
fi

# Blue LED (gpio53-55) breathes while the miner is connected; dark otherwise.
[ $MODE = cpu ] && [ -x /config/ledd ] && /config/ledd > /dev/null 2>&1 &
# 0.96" SSD1306 OLED at 0x3C on the hashboard I2C bus; waits quietly until one is plugged in.
[ -x /config/oled ] && /config/oled > /dev/null 2>&1 &

[ $MODE = hashboards ] && exit 0   # cgminer (started by Heater OS itself) does the mining

# /config/l3cpu.args (written by the dashboard's Pools page, CPU miner card): POOL=host:port WORKER=account.worker
# PASS=x ALGO=yespowerr16|scrypt EXTRA="more l3cpu flags". No WORKER: l3cpu waits and says so in its log.
ALGO=yespowerr16; POOL=; WORKER=; PASS=x; EXTRA=
[ -f /config/l3cpu.args ] && . /config/l3cpu.args
while true; do
    while [ -f /config/mine.off ]; do sleep 3; done   # /config/mine off: miner paused, the OLED plays the demo show
    [ -f /tmp/l3lab/l3cpu.log ] && [ "$(wc -c < /tmp/l3lab/l3cpu.log)" -gt 1048576 ] && mv /tmp/l3lab/l3cpu.log /tmp/l3lab/l3cpu.log.old
    /config/l3cpu -algo "$ALGO" ${POOL:+-pool "$POOL"} -user "$WORKER" -pass "$PASS" -t 1 -status /tmp/l3lab/l3cpu.json $EXTRA >> /tmp/l3lab/l3cpu.log 2>&1 < /dev/null &
    pid=$!
    sleep 2
    renice -10 -p $pid >/dev/null 2>&1
    wait $pid
    echo "$(date) l3cpu exited, restarting in 10 s" >> /tmp/l3lab/l3cpu.log
    sleep 10
done
