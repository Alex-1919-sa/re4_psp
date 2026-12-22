#!/bin/bash
# One boot of a snapshot straight to the r101 house slow spot (CULLING.md), averages of the lines at the spot.
# usage: spot.sh SNAPSHOT TAG [switch=value ...]     e.g. spot.sh occ11 off kick.txt=24 nooccl.txt=
# SPOT="ROOM 101 x y z rot" overrides the place; SHOT=1 takes a screenshot after the measured window.
cd "$(dirname "$0")/../../.." || exit 1
D=build/link/dev_$1; T=$2; shift 2
P=psp; psp() { perl -e 'alarm 8; exec @ARGV' ~/pspdev/bin/pspsh "$@"; }   # a hung PSP must not hang the script
S=()
for kv in "$@"; do printf '%s' "${kv#*=}" > "$D/${kv%%=*}"; S+=("$D/${kv%%=*}"); done
printf '240 START\n450 %s\n' "${SPOT:-ROOM 101 -6416 0 -12026 0.68}" > "$D/input.txt"
$P -n -e reset >/dev/null 2>&1
up=; for _ in $(seq 20); do [ $SECONDS -gt 45 ] && break; $P -n -e modlist 2>/dev/null | grep -q USBHostFS && { up=1; break; }; sleep 1; done
[ -n "$up" ] || { rm -f "$D/input.txt" "${S[@]}"; echo "$T: PSP does not answer: power-cycle it and start psplink"; exit 2; }
rm -f "$D/log.txt"
$P -n -e "ldstart host0:/link/$(basename "$D")/re4stub.prx" >/dev/null
sleep 12
for _ in $(seq 10); do grep -aqE "me: worker (loop|ping|boot -)" "$D/log.txt" 2>/dev/null && break; sleep 1; done
grep -aqE "me: worker (loop|ping|boot -)" "$D/log.txt" 2>/dev/null || { rm -f "$D/input.txt" "${S[@]}"; echo "$T: hung at Starting...: $(tail -1 "$D/log.txt" | cut -c1-120)"; exit 3; }
for _ in $(seq ${WAIT:-100}); do grep -aq "^gx: frame ${END:-1560}:" "$D/log.txt" 2>/dev/null && break; sleep 1; done
L=build/run/spot_$T.log; cp "$D/log.txt" "$L"
[ -n "$SHOT" ] && { $P -n -e "scrshot host0:/run/spot_$T.bmp" >/dev/null 2>&1; sips -s format png "build/run/spot_$T.bmp" --out "build/run/spot_$T.png" >/dev/null; rm -f "build/run/spot_$T.bmp"; }
rm -f "$D/input.txt" "${S[@]}"
grep -aq 'worker ping timeout' "$L" && echo "INVALID ($T): the ME did not start, its jobs ran on the CPU"
printf '%-8s ' "$T"
grep -a '^osd:' "$L" | tail -5 | awk '{f+=$2; t+=$4; c+=$7; g+=$10; k++} END {printf "fps %.2f CPU %.2f GE %.2f tris %.0f (n %d) ", f/k, c/k, g/k, t/k, k}'
grep -a '^osd:' "$L" | tail -1 | grep -o ' x .* yaw *[-0-9]*' 
grep -aE "${LINES_RE:-^kicks}" "$L" | tail -1 | cut -c1-200
