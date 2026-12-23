#!/bin/bash
# Builds the PSP game from your own PS2 disc image of Resident Evil 4 (USA, SLUS-21134).
# usage: ./build.sh "path/to/disc.iso"      result: build/psp/PSP (copy it to the memory stick)
# In a release download the game itself is finished (prebuilt/): only the data is made, no PSP toolchain needed.
# Run it again after an interruption or an update: only what is missing or changed is made. Start from zero: delete the build folder.
set -eo pipefail
[ $# = 1 ] || { sed -n '2,5s/^# //p' "$0"; exit 2; }
[ -f "$1" ] || { echo "No such file: $1"; exit 1; }
export RE4_PS2_ISO="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
cd "$(dirname "$0")"

bad=0
need() { echo "missing: $1"; bad=1; }
if [ ! -d prebuilt ]; then
if [ -z "$PSPDEV" ]; then
  if command -v psp-gcc >/dev/null; then PSPDEV=$(cd "$(dirname "$(command -v psp-gcc)")/.." && pwd); else PSPDEV=$HOME/pspdev; fi
fi
export PSPDEV PATH="$PSPDEV/bin:$PATH"
command -v psp-gcc >/dev/null || need "PSP toolchain in $PSPDEV (https://pspdev.github.io; or set PSPDEV)"
fi
[ -d prebuilt ] || command -v make >/dev/null || need make
for t in cc ffmpeg shasum; do command -v $t >/dev/null || need "$t"; done
# not grep -q: it stops at the first match, ffmpeg then fails on the closed pipe and pipefail reports libx264 as missing
! command -v ffmpeg >/dev/null || ffmpeg -hide_banner -encoders 2>/dev/null | grep libx264 >/dev/null || need "ffmpeg with the libx264 encoder"
if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 13))' 2>/dev/null; then need "Python 3.13 or newer"
elif ! python3 -c 'import numpy, scipy' 2>/dev/null; then need "Python packages numpy and scipy"; fi
[ $bad = 0 ] || exit 1
python3 - <<'PY'
import sys
sys.path.insert(0, "port/tools")
import ps2iso
for f in ("SLUS_211.34", "DATA/BIO4DAT.AFS", "DATA/BIO4MOV.AFS", "DATA/BIO4MOV2.AFS"):
    try:
        ps2iso.find(f)
    except SystemExit as e:
        sys.exit("%s\nThis is not the USA PS2 disc of Resident Evil 4 (SLUS-21134)." % e)
PY
[ -e build/disc_act/.done_conv ] || [ "$(df -Pk . | awk 'NR==2 {print $4}')" -gt 12000000 ] || { echo "Not enough disk space: 12 GB needed."; exit 1; }

mkdir -p build
echo "== 1/3 game code"
if [ -d prebuilt ]; then                # release download (port/tools/release.sh)
  cp -R prebuilt/. build/
else
  python3 port/tools/build.py -j "$(getconf _NPROCESSORS_ONLN)"
  for m in edram4 mefw p11mem; do make -s -C port/devtest/$m; cp port/devtest/$m/$m.prx build/; done
  python3 port/tools/link.py
fi
echo "== 2/3 game data (this takes long)"
port/tools/ps2build.sh build/disc_act 2>&1 | tee -a build/data.log | python3 port/tools/buildbar.py
echo "== 3/3 package"
port/tools/package.sh
echo "Done. Copy build/psp/PSP to the root of the memory stick (the folders merge with what is there)."
