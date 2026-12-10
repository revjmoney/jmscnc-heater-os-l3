#!/bin/sh
# /config/mine: pause or resume mining (ORPHAN/L3+). Works in both modes of /config/mode:
#   cpu         the CPU miner l3cpu (boot.sh's loop waits while /config/mine.off exists)
#   hashboards  stock cgminer on the hashboards
#   mine off   stop mining; stays off across reboots (CPU mode: the OLED starts its demo show about 15 s later)
#   mine on    resume mining
#   mine       show the current state
PATH=/usr/local/sbin:/usr/local/bin:/sbin:/bin:/usr/sbin:/usr/bin
MODE=cpu
[ "$(cat /config/mode 2>/dev/null)" = hashboards ] && MODE=hashboards
case "$1" in
    off) touch /config/mine.off
         if [ $MODE = hashboards ]; then
             touch /tmp/l3lab/cgminer.off          # the watchdog must not restart it
             /etc/init.d/cgminer.sh stop >/dev/null 2>&1; killall cgminer 2>/dev/null
             echo "mining paused: cgminer stopped, hashboards off"
         else
             for p in $(pidof l3cpu); do kill "$p"; done
             echo "mining paused: demo show in about 15 s"
         fi ;;
    on)  rm -f /config/mine.off
         if [ $MODE = hashboards ]; then
             rm -f /tmp/l3lab/cgminer.off
             /etc/init.d/cgminer.sh start >/dev/null 2>&1
             echo "cgminer starting: the hashboards take about a minute to come up"
         else
             echo "mining resumes within 3 s"
         fi ;;
    *)   if [ -f /config/mine.off ]; then echo "mining: off (paused, $MODE mode)"; else echo "mining: on ($MODE mode)"; fi ;;
esac
