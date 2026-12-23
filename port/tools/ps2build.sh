#!/bin/bash
# ps2build.sh: the whole converted disc from the PS2 disc image alone. Normally run by build.sh in the repo root.
# usage: port/tools/ps2build.sh [OUT]   (default build/disc_act; RE4_PS2_ISO = the image, see ps2iso.py)
# Needs: the game built once (build/manifest.json: module ids; build/gen/rel_table.c), ffmpeg (music, movies), cc.
# Run it again after an update or an interruption: only the files and steps whose converter changed are made again (dataver.py;
# OUT/.converted and OUT/.done_STEP hold the version of each file and step).
cd "$(dirname "$0")/../.." || exit 1
set -o pipefail
export RE4_NO_GC=1                      # conv.Disc raises: nothing may read a GameCube image
OUT=${1:-build/disc_act}
T=port/tools
[ -s build/manifest.json ] && [ -s build/gen/rel_table.c ] || { echo "ps2build: build the game first (port/tools/build.py)"; exit 1; }
mkdir -p "$OUT"
step() {                                # step NAME TEXT COMMAND...
  local name=$1 text=$2; shift 2
  if python3 $T/dataver.py step "$OUT" "$name"; then echo "== $(LC_ALL=C date) $text: done before"; return; fi
  echo "== $(LC_ALL=C date) $text"
  "$@" || { echo "FAILED: $text"; exit 1; }
  python3 $T/dataver.py done "$OUT" "$name" || exit 1
}
occluders() { python3 $T/lod_export.py ps2 build/lod_ps2 "st1/r101*" && python3 $T/pvs.py r101 --disc "$OUT" && python3 $T/occl.py r101 --disc "$OUT"; }   # baked rooms (runtime: pvs.c, occl.c)
[ ! -e "$OUT/.pak_writing" ] || rm -f "$OUT"/.converted "$OUT"/.done_{conv,shadows,hair} "$OUT/.pak_writing"   # stopped while ge.pak was exchanged
python3 $T/dataver.py check             # a developer's reminder only
N=$(python3 $T/dataver.py todo "$OUT") || exit 1
[ "$N" = 0 ] || rm -f "$OUT"/.done_{conv,gedup,cliptab,shadows,hair}   # these four work on every converted file
step occl     "pvs + occl r101" occluders &   # one core, needs only the disc image: beside the other steps
occl=$!
step conv     "conv ps2: $N files" python3 $T/conv.py ps2 --out "$OUT" --strip --update   # --strip: without the original geometry beside the converted one
step bgm      "bgm"      python3 $T/ps2bgm.py --out "$OUT"
step events   "events"   python3 $T/ps2iso.py events --out "$OUT"
step movies   "movies"   python3 $T/ps2iso.py movies --out "$OUT"
step roominfo "roominfo" python3 $T/ps2roominfo.py "$OUT"
wait $occl || exit 1
step gedup    "gedup"    python3 $T/gedup.py "$OUT"
step cliptab  "cliptab"  python3 $T/cliptab.py "$OUT"
step shadows  "shadows"  python3 $T/shadowmesh.py "$OUT"
step hair     "hair"     python3 $T/hairorder.py "$OUT"
echo "== $(LC_ALL=C date) index"; python3 $T/asset_index.py "$OUT" --rel-table build/gen/rel_table.c || exit 1
echo "== $(LC_ALL=C date) DONE"
