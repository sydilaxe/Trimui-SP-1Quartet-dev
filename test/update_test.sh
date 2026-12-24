#!/bin/sh
# The self-update end to end, without the internet (make update-test), as in TrimFX: a stand-in for GitHub serves a
# v9.9.9 release; build/quartet_update installs it over an older folder, as the app does. A damaged one must change nothing.
set -eu
T=build/update-test
PORT=${PORT:-8767}
rm -rf $T
R=$T/rel/Quartet A=$T/app Z=Quartet-mustardos.muxapp
mkdir -p $R/glyph $R/data/sounds $T/bad $A/data/sounds
cp mustardos/*.sh mustardos/cacert.pem LICENSE $R/
cp mustardos/glyph.svg $R/glyph/quartet.svg
cp build/quartet_update $R/quartet
echo theirs > $R/data/quartet.txt
echo theirs > $R/data/sounds/MINE.txt
echo theirs > $R/log.txt
(cd $T/rel && zip -qr $Z Quartet)
for f in quartet launch.sh mux_launch.sh; do echo old > $A/$f; done
cp mustardos/cacert.pem $A/
for f in data/quartet.txt data/sounds/MINE.txt log.txt no_keep_awake; do echo mine > $A/$f; done
cp $T/rel/$Z $T/bad/
off=$(python3 -c '
import sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); i = z.getinfo("Quartet/quartet")
print(i.header_offset + 30 + len(i.filename) + len(i.extra) + i.compress_size // 2)' $T/bad/$Z)
printf XXXXXXXX | dd of=$T/bad/$Z bs=1 seek="$off" conv=notrunc 2>/dev/null
python3 lib/brickio/tools/fake_github.py $T/rel --port $PORT --tag v9.9.9 --asset $Z & good=$!
python3 lib/brickio/tools/fake_github.py $T/bad --port $((PORT + 1)) --tag v9.9.9 --asset $Z & bad=$!
trap 'kill $good $bad 2>/dev/null || true' EXIT
for i in $(seq 1 50); do
    curl -s -o /dev/null http://127.0.0.1:$PORT/latest.json && curl -s -o /dev/null http://127.0.0.1:$((PORT + 1))/latest.json && break
    sleep 0.1
done
fail() { echo "update test: $*" >&2; exit 1; }
cp -r $A $T/before
mkdir -p $T/nocert
if out=$(QUARTET_UPDATE_API=https://127.0.0.1:$PORT/latest.json build/quartet_update $T/nocert 2>&1); then fail "HTTPS with no certificates"; fi
echo "$out" | grep -q "no CA certificates" || fail "no certificates: $out"
if QUARTET_UPDATE_API=http://127.0.0.1:$((PORT + 1))/latest.json build/quartet_update $A; then fail "a damaged package went in"; fi
diff -r $T/before $A >/dev/null || fail "a failed update changed something"
QUARTET_UPDATE_API=http://127.0.0.1:$PORT/latest.json build/quartet_update $A
for f in quartet launch.sh mux_launch.sh wake_screen.sh glyph/quartet.svg; do cmp -s $A/$f $R/$f || fail "$f was not replaced"; done
for f in quartet launch.sh mux_launch.sh; do test -x $A/$f || fail "$f can't be run"; done
for f in data/quartet.txt data/sounds/MINE.txt log.txt no_keep_awake; do test "$(cat $A/$f)" = mine || fail "the player's $f was written over"; done
test -z "$(find $A -name '*.new')" || fail "left something behind"
# launch.sh: 75 starts the app again, anything else ends it
L=$T/launch; mkdir -p $L; cp mustardos/launch.sh $L/
printf '#!/bin/sh\necho x >> runs\n[ $(wc -l < runs) -ge 2 ] && exit 0\nexit 75\n' > $L/quartet; chmod +x $L/quartet
sed -i 's|^CPU=.*|CPU=/nonexistent|' $L/launch.sh
(SYSINFO=0 sh $L/launch.sh) 2>/dev/null || true
test "$(wc -l < $L/runs)" -eq 2 || fail "launch.sh did not start the new version once"
echo "update test: a damaged one refused, v9.9.9 installed and started, sounds and settings kept"
