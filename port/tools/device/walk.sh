#!/bin/bash
# The village walk (input_village_walk.txt, 16 stops): a dump and a picture at each stop. usage: walk.sh SNAPSHOT TAG [switch.txt=value ...]
# Then: port/tools/debug/occl_verify.py build/run/spot_TAG.log
cd "$(dirname "$0")/../../.." || exit 1
S=$1; T=$2; shift 2; D=build/link/dev_$S
printf '1000 240' > "$D/trisdump.txt"; rm -rf "build/run/walk_$T"; mkdir -p "build/run/walk_$T"
( n=0; sleep 25; while [ $n -lt 16 ] && [ $SECONDS -lt 260 ]; do
    [ "$(cat "$D/log.txt" 2>/dev/null | grep -ac '^tcam')" -gt $n ] && { sleep 0.35; perl -e 'alarm 10; exec @ARGV' ~/pspdev/bin/pspsh -n -e "scrshot host0:/run/walk_$T/s$(printf %02d $n).bmp" >/dev/null 2>&1; n=$((n+1)); }; sleep 0.3; done ) &
SPOT="$(sed -n '2,$p' port/tools/device/input_village_walk.txt | sed '1s/^450 //')" END=4680 port/tools/device/spot.sh "$S" "$T" "$@"; wait
rm -f "$D/trisdump.txt"; cd "build/run/walk_$T" && for f in s*.bmp; do sips -s format png "$f" --out "${f%.bmp}.png" >/dev/null 2>&1; rm -f "$f"; done
cd ../../.. && build/bin/sheet "build/run/walk_$T" "build/run/walk_$T.jpg" 4
