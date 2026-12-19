#!/bin/bash
# Usage: devrun.sh build/link/dev_N
# SAMP0/SAMP1: presented frames (multiples of 120). PROFMOD=none: cadence only.
# FAST=1: use the short village route in the snapshot, sample frames 1440–1800.
# RUN_LABEL: name the captured files independently of the snapshot.
# FNPROF=1: use fnprof.txt and stop when the function profile has been written.
set -euo pipefail
cd "$(dirname "$0")/../../.."
D=${1:?pass a snapshot directory under build/link}
N=${D##*/}
R=${RUN_LABEL:-$N}
PSP_BIN="${PSPDEV:-$HOME/pspdev}/bin"
P="$PSP_BIN/pspsh"
profmod=${PROFMOD:-cpusamp}
if [[ ${FAST:-0} == 1 ]]; then
    start=${SAMP0:-1440}
    end=${SAMP1:-1800}
    timeout=${RUN_TIMEOUT:-240}
else
    start=${SAMP0:-4440}
    end=${SAMP1:-5040}
    timeout=${RUN_TIMEOUT:-1000}
fi
die() { echo "devrun: $*" >&2; exit 1; }
[[ "$D" == "build/link/$N" && -f "$D/re4stub.prx" && -f "$D/re4.prx" ]] || die "invalid snapshot: $D"
if [[ "$profmod" == cpusamp || -n ${FNPROF:-} ]]; then
    [[ -f "$D/re4.elf" ]] || die "missing re4.elf for profiling: $D"
fi
[[ "$R" =~ ^[a-zA-Z0-9_-]+$ ]] || die "invalid run label: $R"
[[ "$start" =~ ^[1-9][0-9]*$ && "$end" =~ ^[1-9][0-9]*$ ]] || die "invalid frame window"
(( start % 120 == 0 && end % 120 == 0 && start < end )) || die "expected increasing frame multiples of 120"
[[ -z ${FNPROF:-} || -s "$D/fnprof.txt" ]] || die "missing fnprof.txt"
if [[ ${FAST:-0} == 1 ]]; then
    cmp -s "$D/input.txt" "${FAST_INPUT:-port/tools/device/input_village_fast.txt}" || die "fast route input differs from the snapshot"
fi
mkdir build/.device-run.lock 2>/dev/null || die "a device run owns build/.device-run.lock"
started=0
cleanup() {
    if (( started )); then
        # psplink parks a faulting thread (sleep wait) and prints only to its own shell: a crash looks like a hang
        "$P" -n -e exprint 2>/dev/null | grep -A30 '^Exception' > "build/run/$R.exception.txt" || rm -f "build/run/$R.exception.txt"
        [[ ! -s "build/run/$R.exception.txt" ]] || echo "devrun: game exception, see build/run/$R.exception.txt" >&2
        # a GE hang: gx.c glue_ge_hang_dump writes the list states and the last GE signal into the log ("hang:" lines;
        # pspsh peekw cannot read the GE registers at 0xBD400000, 2026-11-27)
        ! grep -aq '^hang: no frame' "$D/log.txt" 2>/dev/null || echo "devrun: hang, see the hang: lines in build/run/$R.log" >&2
        "$P" -n -e reset >/dev/null 2>&1 || true
        [[ ! -f "$D/log.txt" ]] || cp "$D/log.txt" "build/run/$R.log"
    fi
    rmdir build/.device-run.lock
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

wait_for() {
    local limit=$((SECONDS + $1))
    shift
    until "$@" 2>/dev/null; do
        if grep -aqE 'HALT |re4 FATAL:|Exception -' "$D/log.txt" 2>/dev/null; then
            die "game stopped while waiting for $*"
        fi
        (( SECONDS < limit )) || die "timed out waiting for $*"
        sleep 0.25
    done
}
ready() { "$P" -n -e modlist 2>/dev/null | grep -F 'Name: USBHostFS' >/dev/null; }
rm -f "$D/log.txt" "$D/boot.txt" build/cpusamp.bin build/cpuperf.txt
"$P" -n -e reset
started=1
wait_for 25 ready
if [[ -n ${PREMOD:-} ]]; then "$P" -n -e "ldstart host0:/$PREMOD.prx"; fi
"$P" -n -e "ldstart host0:/link/$N/re4stub.prx"
wait_for 60 grep -aq 'StartModule =' "$D/boot.txt"

if [[ -n ${FNPROF:-} ]]; then
    rm -f "$D/fnprof.bin"
    "$P" -n -e "ldstart host0:/cpusamp.prx"
    wait_for "$timeout" test -s "$D/fnprof.bin"
    # The file appears before the PSP finishes writing it.
    wait_for 10 grep -aq 'fnprof: wrote ' "$D/log.txt"
    python3 port/tools/debug/fnprof.py "$D/fnprof.bin" --elf "$D/re4.elf" --top 60 --callers 25
    exit 0
fi

wait_for "$timeout" grep -aq "^gx: frame $start:" "$D/log.txt"
if [[ "$profmod" != none ]]; then
    "$P" -n -e "ldstart host0:/$profmod.prx"
fi
wait_for "$timeout" grep -aq "^cadence: frame $((end + 1)) " "$D/log.txt"
if [[ "$profmod" == cpusamp ]]; then
    wait_for 30 test -s build/cpusamp.bin
    U=$(awk '/LoadModule.*re4\.prx/ {print $NF}' "$D/boot.txt")
    [[ "$U" =~ ^[0-9A-Fa-f]+$ ]] || die "invalid game module UID: $U"
    # PSPLink prints Entry and TextAddr on the same line, in that order.
    info=$("$P" -n -e "modinfo $((0x$U))")
    base=$(printf '%s\n' "$info" | tr -d '\r' | awk 'tolower($0) ~ /textaddr/ {print $NF}')
    [[ "$base" =~ ^0x[0-9A-Fa-f]+$ ]] || die "cannot resolve TextAddr: $base"
    echo "uid $U text $base"
    cp build/cpusamp.bin "build/run/${R}_cpusamp.bin"
    cp build/cpuperf.txt "build/run/${R}_cpuperf.txt"
    python3 port/tools/debug/cpusamp.py "$base" --bin "build/run/${R}_cpusamp.bin" --elf "$D/re4.elf" --tags --top 40
fi
echo "devrun: measured frame $end after ${SECONDS}s"
awk -v start="$start" -v end="$end" '
    /^cadence: frame/ && $3 > start && $3 <= end + 1
' "$D/log.txt"
