#!/bin/bash
# ps2build.sh: the whole converted disc from the PS2 disc image alone. Normally run by build.sh in the repo root.
# usage: port/tools/ps2build.sh [OUT]   (default build/disc_act; RE4_PS2_ISO = the image, see ps2iso.py)
# Needs: the game built once (build/manifest.json: module ids; build/gen/rel_table.c), ffmpeg (music, movies), cc.
# A finished step leaves OUT/.done_STEP and is skipped the next time: after a change to a converter use a new OUT.
cd "$(dirname "$0")/../.." || exit 1
set -o pipefail
export RE4_NO_GC=1                      # conv.Disc raises: nothing may read a GameCube image
OUT=${1:-build/disc_act}
T=port/tools
[ -s build/manifest.json ] && [ -s build/gen/rel_table.c ] || { echo "ps2build: build the game first (port/tools/build.py)"; exit 1; }
mkdir -p "$OUT"
step() {                                # step STAMP TEXT COMMAND...
  local stamp=$1 text=$2; shift 2
  if [ -e "$stamp" ]; then echo "== $(LC_ALL=C date) $text: done before"; return; fi
  echo "== $(LC_ALL=C date) $text"
  "$@" || { echo "FAILED: $text"; exit 1; }
  touch "$stamp"
}
occluders() { python3 $T/lod_export.py ps2 build/lod_ps2 "st1/r101*" && python3 $T/pvs.py r101 --disc "$OUT" && python3 $T/occl.py r101 --disc "$OUT"; }   # baked rooms (runtime: pvs.c, occl.c)
N=$(python3 -c "import sys; sys.path.insert(0,'$T'); import ps2body; print(len(ps2body.Ps2Disc().files))") || exit 1
step "$OUT/.done_occl"     "pvs + occl r101" occluders &   # one core, needs only the disc image: beside the other steps
occl=$!
step "$OUT/.done_conv"     "conv ps2: $N files" python3 $T/conv.py ps2 --out "$OUT" --strip   # --strip: without the original geometry beside the converted one
step "$OUT/.done_bgm"      "bgm"      python3 $T/ps2bgm.py --out "$OUT"
step "$OUT/.done_events"   "events"   python3 $T/ps2iso.py events --out "$OUT"
step "$OUT/.done_movies"   "movies"   python3 $T/ps2iso.py movies --out "$OUT"
step "$OUT/.done_roominfo" "roominfo" python3 $T/ps2roominfo.py "$OUT"
wait $occl || exit 1
step "$OUT/.done_gedup"    "gedup"    python3 $T/gedup.py "$OUT"
step "$OUT/.done_cliptab"  "cliptab"  python3 $T/cliptab.py "$OUT"
step "$OUT/.done_shadows"  "shadows"  python3 $T/shadowmesh.py "$OUT"
echo "== $(LC_ALL=C date) index"; python3 $T/asset_index.py "$OUT" --rel-table build/gen/rel_table.c || exit 1
echo "== $(LC_ALL=C date) DONE"
