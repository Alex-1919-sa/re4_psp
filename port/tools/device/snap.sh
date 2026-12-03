#!/bin/bash
# usage: port/tools/device/snap.sh N  -> build/link/dev_N (prx, stub, elf, EBOOT) + the input / disc links from build/run/snap_tpl
# build/run/snap_tpl: input.txt (copy of port/tools/device/input_village.txt), disc -> ../../disc_snd (converted effects + sound), re4.gcm / re4_2.gcm -> the disc images
set -euo pipefail
cd "$(dirname "$0")/../../.."
N=${1:?pass a new snapshot name}
[[ "$N" =~ ^[a-zA-Z0-9_-]+$ ]] || { echo "invalid snapshot name: $N" >&2; exit 1; }
D="build/link/dev_$N"
mkdir "$D"
cp build/edram4.prx build/link/re4.prx build/link/re4.elf build/link/stub/re4stub.prx build/link/stub/EBOOT.PBP build/link/stub/PARAM.SFO "$D/"
cp -P build/run/snap_tpl/disc build/run/snap_tpl/re4.gcm build/run/snap_tpl/re4_2.gcm "$D/"
if [[ ${FAST:-0} == 1 ]]; then
    cp "${FAST_INPUT:-port/tools/device/input_village_fast.txt}" "$D/input.txt"
else
    cp build/run/snap_tpl/input.txt "$D/input.txt"
fi
echo "$D"
