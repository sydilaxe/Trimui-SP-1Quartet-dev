#!/bin/sh
# The app's launcher, run by MustardOS through mux_launch.sh. Keeps all four cores online at full speed while it runs
# (keys and sticks go through it), and puts the governor back after. (The same in TrimFX and Jaffedrone.)
APP=quartet
cd "$(dirname "$0")"

CPU=/sys/devices/system/cpu
gov_was=$(cat $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null)
for c in 0 1 2 3; do
    [ -f $CPU/cpu$c/online ] && echo 1 > $CPU/cpu$c/online 2>/dev/null
done
echo performance > $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null

# MustardOS's SETUP_APP has already put its own SDL2 first
export LD_LIBRARY_PATH="$LD_LIBRARY_PATH:/usr/lib"

# export QUARTET_JOYMAP=A=1,B=0     # another firmware's button numbers
# export QUARTET_UPDATE=0           # don't look on GitHub for a new version (an update replaces this file)

[ "${SYSINFO:-1}" != 0 ] && [ -x ./sysinfo.sh ] && ./sysinfo.sh start "$APP"

# exit status 75: the app has just updated itself, so start the new version
while :; do
    ./"$APP" > log.txt 2>&1
    [ $? -eq 75 ] || break
done
sync

[ -x ./sysinfo.sh ] && ./sysinfo.sh stop "$APP"

[ -n "$gov_was" ] && echo "$gov_was" > $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null
