#!/bin/bash
# Compare two existing PSP snapshots with identical binaries, inputs and assets.
# FAST=1 uses the short route. For the original route set SAMP0 and SAMP1.
# --allow-render-changes measures visual ablations with matched player checkpoints.
set -euo pipefail
cd "$(dirname "$0")/../../.."
match=--require-matched
if [[ ${1:-} == --allow-render-changes ]]; then
    match=--require-player-match
    shift
fi
control=${1:?pass the control snapshot}
trial=${2:?pass the candidate snapshot}
[[ "$control" != "$trial" && "${control%/*}" == build/link && "${trial%/*}" == build/link ]] || exit 2
for file in re4.prx re4stub.prx edram4.prx input.txt; do
    cmp "$control/$file" "$trial/$file"
done
for asset in disc re4.gcm re4_2.gcm; do
    [[ "$control/$asset" -ef "$trial/$asset" ]] || { echo "devpair: asset differs: $asset" >&2; exit 1; }
done

if [[ ${FAST:-0} == 1 ]]; then
    start=${SAMP0:-1440}
    end=${SAMP1:-1800}
    audio=--require-audio
else
    start=${SAMP0:?set the first full-route frame}
    end=${SAMP1:?set the last full-route frame}
    audio=--require-sfx
fi
checks=("$match" "$audio")
if [[ ${PROFMOD:-cpusamp} == cpusamp ]]; then checks+=(--require-counters); fi
for snapshot in "$control" "$trial"; do
    RUN_LABEL="${snapshot##*/}" SAMP0="$start" SAMP1="$end" \
        port/tools/device/devrun.sh "$snapshot" > "build/run/${snapshot##*/}.out" 2>&1
done
python3 port/tools/device/compare_cpu.py --start "$start" --end "$end" "${checks[@]}" \
    "build/run/${control##*/}.log" "build/run/${trial##*/}.log"
