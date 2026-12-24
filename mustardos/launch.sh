#!/bin/sh
# The app's launcher, run by MustardOS through mux_launch.sh. It asks for no more than the system's own
# speed: the app makes no sound itself.
APP=quartet
cd "$(dirname "$0")"

# MustardOS's SETUP_APP has already put its own SDL2 first
export LD_LIBRARY_PATH="$LD_LIBRARY_PATH:/usr/lib"

# export QUARTET_JOYMAP=A=1,B=0     # another firmware's button numbers

[ "${SYSINFO:-1}" != 0 ] && [ -x ./sysinfo.sh ] && ./sysinfo.sh start "$APP"

./"$APP" > log.txt 2>&1

[ -x ./sysinfo.sh ] && ./sysinfo.sh stop "$APP"
