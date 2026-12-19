#!/bin/bash
# Compare the standalone EBOOT with one marker file enabled.
# Usage: pppair.sh LABEL MARKER [VALUE]
set -euo pipefail
cd "$(dirname "$0")/../../.."
label=${1:?provide a run label}
marker=${2:?provide a marker filename}
[[ "$label" =~ ^[a-zA-Z0-9_-]+$ && "$marker" =~ ^[a-zA-Z0-9_-]+\.txt$ ]] || exit 2
input=${FAST_INPUT:-port/tools/device/input_village_fast.txt}
start=${SAMP0:-1440}
end=${SAMP1:-1800}
capture=${PP_SHOT:-1600}
for frame in "$start" "$end" "$capture"; do
    [[ "$frame" =~ ^[1-9][0-9]*$ ]] || exit 2
done
(( start % 120 == 0 && end % 120 == 0 && start < capture && capture < end )) || exit 2
printf -v shot 'shot_%05d.tga' "$capture"

sed -i "" -e "s/^DumpFrames = True/DumpFrames = False/" -e "s/^DumpAudio = True/DumpAudio = False/" -e "s/^GameVolume = .*/GameVolume = 0/" ~/.config/ppsspp/PSP/SYSTEM/ppsspp.ini   # runs are silent, no dumps (as run.sh)
app=${PPSSPP_BIN:-/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL}
game=$(mktemp -d "$HOME/.config/ppsspp/PSP/GAME/RE4Perf.XXXXXX")
pp=
stop() {
    if [[ -n "$pp" ]]; then
        kill "$pp" 2>/dev/null || true
        wait "$pp" 2>/dev/null || true
        pp=
    fi
}
cleanup() {
    stop
    rm -f "$game"/{EBOOT.PBP,disc,input.txt,log.txt,re4.gcm,re4_2.gcm} "$game/$marker" "$game/$shot"
    rmdir "$game"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

cp build/link/EBOOT.PBP "$game/"
cp "$input" "$game/input.txt"
printf '\n%s SHOT\n' "$capture" >> "$game/input.txt"
ln -s "${PP_DISC:-$PWD/build/disc_act}" "$game/disc"
for mode in control trial; do
    output="build/run/${label}_${mode}_pp"
    if [[ "$mode" == trial ]]; then
        if [[ -n "${PP_TRIAL_EBOOT:-}" ]]; then cp "$PP_TRIAL_EBOOT" "$game/EBOOT.PBP"; fi
        printf '%s\n' "${3:-}" > "$game/$marker"
    fi
    rm -f "$game/log.txt" "$game/$shot"
    "$app" --windowed "$game/EBOOT.PBP" > "$output.out" 2>&1 &
    pp=$!
    deadline=$((SECONDS + 120))
    until rg -aq "^cadence: frame $((end + 1)) " "$game/log.txt" 2>/dev/null; do
        if ! kill -0 "$pp" 2>/dev/null || (( SECONDS >= deadline )) ||
            rg -aq 'HALT |re4 FATAL:' "$game/log.txt" 2>/dev/null; then
            [[ ! -f "$game/log.txt" ]] || cp "$game/log.txt" "$output.log"
            echo "pppair: $mode failed to reach frame $end" >&2
            exit 1
        fi
        sleep 0.25
    done
    stop
    cp "$game/log.txt" "$output.log"
    cp "$game/$shot" "$output.tga"
done
python3 port/tools/device/compare_cpu.py --start "$start" --end "$end" --require-matched \
    "build/run/${label}_control_pp.log" "build/run/${label}_trial_pp.log"
python3 - "$label" <<'PY_COMPARE'
import sys
from PIL import Image, ImageChops

label = sys.argv[1]
scenes = []
for run in ("control", "trial"):
    with Image.open(f"build/run/{label}_{run}_pp.tga") as frame:
        scenes.append(frame.convert("RGB").crop((0, 16, 480, 272)))
if ImageChops.difference(*scenes).getbbox():
    raise SystemExit("pppair: combat screenshot differs below the timing overlay")
print("Combat screenshot matched below the timing overlay")
PY_COMPARE
