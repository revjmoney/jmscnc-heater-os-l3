#!/bin/sh
# /config/menu: the ORPHAN/L3+ login menu (JMSCNC, by Rev. J. Money), on JMSCNC Heater OS firmware.
# Runs at every interactive SSH login (hooked into /etc/profile by boot.sh). Type "menu" to come back.
# Exit code 0 = drop to the shell, 9 = log out.
PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin
V="1.1"
E=$(printf '\033')
R="$E[0m"; B="$E[1m"; D="$E[2m"
Y1="$E[38;5;226m"; Y2="$E[38;5;220m"; O1="$E[38;5;214m"; O2="$E[38;5;208m"; R1="$E[38;5;202m"; R2="$E[38;5;196m"
GR="$E[38;5;244m"; WH="$E[38;5;231m"; GN="$E[38;5;46m"; CY="$E[38;5;51m"
trap 'echo' INT   # Ctrl+C stops what is running (a log, a test) and comes back here

banner() {
    printf '\033[2J\033[H'
    printf '\n  %s%sJ M S C N C%s                                                           %sv%s%s\n' "$B" "$WH" "$R" "$GR" "$V" "$R"
    printf '  %s%s%s\n' "$B$Y1" ' ███   ████   ████   █   █   ███   █   █      █  █      ████        ' "$R"
    printf '  %s%s%s\n' "$B$O1" '█   █  █   █  █   █  █   █  █   █  ██  █     █   █          █    █  ' "$R"
    printf '  %s%s%s\n' "$B$O2" '█   █  ████   ████   █████  █████  █ █ █    █    █       ███   █████' "$R"
    printf '  %s%s%s\n' "$B$R1" '█   █  █  █   █      █   █  █   █  █  ██   █     █          █    █  ' "$R"
    printf '  %s%s%s\n' "$B$R2" ' ███   █   █  █      █   █  █   █  █   █  █      █████  ████        ' "$R"
    printf '  %s%sby REV. J. MONEY%s   %sL3+ control board / AM3352 / SSD1306%s\n' "$B" "$WH" "$R" "$GR" "$R"
    printf '  %s%s%s\n' "$O2" "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" "$R"
}

jget() { # jget KEY: a number or bare value from the miner's status JSON
    sed -n "s/.*\"$1\":\([^,}]*\).*/\1/p" /tmp/l3lab/l3cpu.json 2>/dev/null | tr -d '"'
}

hbmode() { [ "$(cat /config/mode 2>/dev/null)" = hashboards ]; }
cgget() { # cgget KEY: one field of cgminer's API summary ("MHS 5s", "Accepted", ...)
    echo -n summary | nc 127.0.0.1 4028 2>/dev/null | tr ',|' '\n\n' | sed -n "s/^$1=//p" | sed -n 1p
}

status() {
    if hbmode; then modetxt="${WH}hashboards${R}  ${GR}(stock cgminer, web dashboard)${R}"
    else modetxt="${WH}CPU${R}  ${GR}(l3cpu, yespowerr16)${R}"
    fi
    if [ -f /config/mine.off ]; then
        if hbmode; then mine="${O1}PAUSED${R}"; else mine="${O1}PAUSED${R}  ${GR}(demo show on the OLED)${R}"; fi
    elif hbmode; then
        mh=$(cgget "MHS 5s"); [ -z "$mh" ] && mh=$(cgget "GHS 5s"); acc=$(cgget Accepted)   # L3+ cgminer: MH/s in the GHS fields
        if [ -n "$mh" ]; then mine="${GN}MINING${R}  ${WH}${mh} MH/s${R}  ${GR}${acc:-0} shares accepted${R}"
        elif pidof cgminer >/dev/null; then mine="${Y2}STARTING${R}  ${GR}cgminer is bringing up the boards${R}"
        else mine="${Y2}STARTING${R}  ${GR}waiting for cgminer${R}"
        fi
    elif pidof l3cpu >/dev/null; then
        hr=$(jget hashrate); acc=$(jget accepted); t=$(jget time); now=$(date +%s)
        hr=$(printf '%.2f' "${hr:-0}" 2>/dev/null)
        if [ -n "$t" ] && [ $((now - t)) -lt 40 ] && [ "$(jget connected)" = "true" ]; then
            mine="${GN}MINING${R}  ${WH}${hr} H/s${R}  ${GR}${acc:-0} shares accepted${R}"
        else
            mine="${Y2}STARTING${R}  ${GR}connecting to the pool${R}"
        fi
    else
        mine="${Y2}STARTING${R}"
    fi
    if [ -f /tmp/oled.demo ]; then
        n=$(cat /tmp/oled.demo); oled="demo: ${n:-full show}"
    elif hbmode; then oled="hashboard status"
    elif [ -f /config/mine.off ]; then oled="demo show"
    else oled="status screen"
    fi
    pidof oled >/dev/null || oled="not running"
    up=$(awk '{d=int($1/86400); h=int($1%86400/3600); m=int($1%3600/60); if(d) printf "%dd ",d; printf "%dh %dm",h,m}' /proc/uptime)
    load=$(cut -d' ' -f1 /proc/loadavg)
    ip=$(ifconfig eth0 2>/dev/null | sed -n 's/.*inet addr:\([0-9.]*\).*/\1/p')
    mhz=$(cat /config/mpu.mhz 2>/dev/null); grep -q "overclock check FAILED" /tmp/l3lab/l3cpu.log 2>/dev/null && mhz=550
    fan=$(cat /config/fan.pct 2>/dev/null)
    printf '  %sMode%s    %s\n' "$GR" "$R" "$modetxt"
    printf '  %sMiner%s   %s\n' "$GR" "$R" "$mine"
    printf '  %sOLED%s    %s%s%s\n' "$GR" "$R" "$CY" "$oled" "$R"
    printf '  %sBoard%s   %s MHz   load %s   fan %s%%   up %s\n' "$GR" "$R" "${mhz:-550}" "$load" "${fan:-100}" "$up"
    printf '  %sWeb%s     http://%s/\n' "$GR" "$R" "${ip:-?}"
    printf '  %s%s%s\n' "$O2" "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━" "$R"
}

item() { printf '   %s%s%2s%s  %s\n' "$B" "$O1" "$1" "$R" "$2"; }

pause() { printf '\n  %spress Enter%s ' "$GR" "$R"; read -r _; }
ask() { printf '  %s%s%s ' "$WH" "$1" "$R"; read -r ans; }
say() { printf '  %s%s%s\n' "$Y2" "$1" "$R"; }

mining_toggle() {
    if [ -f /config/mine.off ]; then /config/mine on; else /config/mine off; fi | sed 's/^/  /'
    sleep 1
}

offer_pause() { # the show is smoother with the miner stopped
    [ -f /config/mine.off ] && return
    ask "Pause mining while it plays? [Y/n]"
    case "$ans" in n|N) ;; *) /config/mine off >/dev/null ;; esac
}

demo_all() {
    offer_pause
    : > /tmp/oled.demo
    say "The full demo show is starting on the OLED (42 effects, about 13 minutes, then it loops)."
    sleep 2
}

demo_pick() {
    banner
    printf '  %sPick an effect to loop on the OLED:%s\n\n' "$WH" "$R"
    /config/oled -list | awk -v o="$O1" -v r="$R" '{printf "  %s%3d%s %-14s", o, NR, r, $0; if (NR % 4 == 0) printf "\n"} END {printf "\n"}'
    echo
    ask "Number (Enter = back):"
    case "$ans" in ''|*[!0-9]*) return ;; esac
    n=$(/config/oled -list | sed -n "${ans}p")
    [ -z "$n" ] && { say "No effect $ans."; sleep 1; return; }
    offer_pause
    echo "$n" > /tmp/oled.demo
    say "Now looping $n on the OLED. Menu option 6 goes back to normal."
    sleep 2
}

demo_stop() {
    rm -f /tmp/oled.demo
    if [ -f /config/mine.off ]; then
        ask "Resume mining too? [Y/n]"
        case "$ans" in n|N) say "Mining stays paused, so the full show comes back in about 15 s." ;;
            *) /config/mine on | sed 's/^/  /' ;; esac
    else
        say "Back to the status screen."
    fi
    sleep 2
}

fan_set() {
    hbmode && { say "Hashboard mode: cgminer sets the fans from the board temperatures."; sleep 3; return; }
    ask "Fan speed 0-100 % (now ${fan:-100}):"
    case "$ans" in ''|*[!0-9]*) return ;; esac
    [ "$ans" -gt 100 ] && ans=100
    [ -d /sys/class/pwm/pwm1 ] || { echo 1 > /sys/class/pwm/export; echo 100000 > /sys/class/pwm/pwm1/period_ns; echo 1 > /sys/class/pwm/pwm1/run; }
    echo $(( $(cat /sys/class/pwm/pwm1/period_ns) * ans / 100 )) > /sys/class/pwm/pwm1/duty_ns
    echo "$ans" > /config/fan.pct
    say "Fan at $ans % (kept across reboots)."
    sleep 1
}

selftest() {
    say "Checking the hash code and measuring speed (about 10 s)..."
    /config/l3cpu -selftest -algo yespowerr16 -bench 5s -verify 100 2>&1 | sed 's/^/  /'
    pause
}

info() {
    banner
    cat <<EOF
  ${WH}What this is${R}
  ORPHAN/L3+: an Antminer L3+ control board that mines DOGE on its own CPU (yespowerr16)
  or, in hashboard mode, on L3+ hashboards with stock cgminer. A 0.96" OLED shows status,
  and a 42-effect demo show plays when CPU mining is paused.

  ${WH}Hardware${R}
  CPU      TI AM3352 Cortex-A8, 550 MHz stock, run at ${mhz:-550} MHz
  Screen   SSD1306 128x64 on I2C2, pushed at 1500 kHz by direct register access
  LEDs     blue breathes while connected, green flashes with every share
  Sound    piezo beeper plays the share sound

  ${WH}Commands${R}
  menu                 this menu
  /config/mine on|off  resume or pause mining (stays across reboots)
  /config/oled -list   demo effect names
  /config/beep         play the share sound
  /config/hbcheck J    hashboard health check on connector J (1-4)
  /config/mode         "cpu" or "hashboards" (takes effect at the next boot)
EOF
    pause
}


reboot_ask() {
    ask "Type YES to reboot the board:"
    [ "$ans" = "YES" ] && { say "Rebooting. Back in about a minute."; sync; reboot; exit 9; }
}

cpu_only() { # the demo show uses the fast I2C path, which must not run beside cgminer's PIC traffic
    hbmode || return 0
    say "Hashboard mode: the demo show is off so the hashboards keep the I2C bus. Switch to CPU mode (option 2) for it."
    sleep 3
    return 1
}

mode_switch() {
    if hbmode; then
        ask "Switch to CPU mining (l3cpu)? cgminer stops and the board reboots. Type YES:"
        [ "$ans" = "YES" ] || return
        echo cpu > /config/mode
    else
        echo
        say "Hashboard mining runs Bitmain's stock cgminer on the L3+ hashboards."
        say "Pools and workers are on the dashboard's Pools page. Fans and the 86 C cut are cgminer's."
        say "Before you switch: 12 V supply on the hashboards, both fans connected, nothing else on the J headers"
        say "except the hashboards (the OLED may stay on a spare header; it shares the bus safely)."
        ask "Switch to hashboard mining? The board reboots. Type YES:"
        [ "$ans" = "YES" ] || return
        echo hashboards > /config/mode
    fi
    say "Rebooting into the new mode. Back in about a minute."
    sync; reboot; exit 9
}

hb_check() {
    banner
    printf '  %sHashboard health check%s\n\n' "$WH" "$R"
    if pidof cgminer >/dev/null; then
        say "cgminer is running the hashboards. Pause mining (option 1) first, then come back."
        pause; return
    fi
    i=1
    for g in 51 48 47 44; do
        if [ "$(cat /sys/class/gpio/gpio$g/value 2>/dev/null)" = 1 ]; then st="${GN}hashboard detected${R}"; else st="${GR}empty${R}"; fi
        printf '   %s%sJ%d%s  %s\n' "$B" "$O1" "$i" "$R" "$st"
        i=$((i + 1))
    done
    echo
    printf '  %s%sBefore you start:%s\n' "$B" "$R1" "$R"
    printf '  %s- unhook everything else from the J headers (other boards, adapters, test leads)%s\n' "$WH" "$R"
    printf '  %s- the OLED can stay plugged in: it shares the bus and shows the progress%s\n' "$WH" "$R"
    printf '  %s- the hashboard needs its 12 V supply on and both fans connected%s\n' "$WH" "$R"
    printf '  %s- the board is powered for under 40 s, chips at their idle clock, no mining%s\n\n' "$GR" "$R"
    ask "Connector to test (1-4, Enter = back):"
    case "$ans" in 1|2|3|4) ;; *) return ;; esac
    j=$ans
    ask "Test J$j now? Type GO:"
    case "$ans" in go|GO|Go) ;; *) return ;; esac
    echo
    /config/hbcheck "$j"
    pause
}

miner_log() {
    if hbmode; then
        say "cgminer summary every 3 s (Ctrl+C to come back). Full details: the web dashboard."
        while :; do
            printf '  %s  %s MH/s  accepted %s  rejected %s  hw errors %s\n' "$(date +%T)" "$(cgget 'GHS 5s')" "$(cgget Accepted)" "$(cgget Rejected)" "$(cgget 'Hardware Errors')"
            sleep 3 || break
        done
    else
        tail -n 30 -f /tmp/l3lab/l3cpu.log
    fi
}

while :; do
    banner
    status
    if [ -f /config/mine.off ]; then m="Resume mining"; else m="Pause mining"; fi
    if hbmode; then mm="Mining mode: switch to CPU mining   ${GR}(reboots)${R}"; dm="$GR"; else mm="Mining mode: switch to hashboards   ${GR}(reboots)${R}"; dm=""; fi
    item 1 "$m"
    item 2 "$mm"
    item 3 "Hashboard health check   ${GR}(pick a connector)${R}"
    echo
    item 4 "${dm}Demo show on the OLED (all effects)${R}"
    item 5 "${dm}Pick one demo effect${R}"
    item 6 "${dm}Stop the demo${R}"
    item 7 "Play the share sound"
    item 8 "Fan speed"
    item 9 "Miner log   ${GR}(live, Ctrl+C to come back)${R}"
    item T "Speed test and self check"
    item A "About this board"
    echo
    item S "Drop to the shell   ${GR}(type menu to come back)${R}"
    item R "Reboot"
    item Q "Log out"
    echo
    ask "Choose:"
    case "$ans" in
        1) mining_toggle ;;
        2) mode_switch ;;
        3) hb_check ;;
        4) cpu_only && demo_all ;;
        5) cpu_only && demo_pick ;;
        6) demo_stop ;;
        7) /config/beep >/dev/null 2>&1 ;;
        8) fan_set ;;
        9) miner_log ;;
        t|T) selftest ;;
        a|A) info ;;
        s|S) printf '\n  %sORPHAN/L3+ shell. Type %smenu%s to come back.%s\n\n' "$GR" "$WH" "$GR" "$R"; exit 0 ;;
        r|R) reboot_ask ;;
        q|Q) exit 9 ;;
    esac
done
