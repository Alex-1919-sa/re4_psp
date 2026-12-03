#!/bin/bash
# setup.sh: prepare this checkout on a Mac. Safe to run again.
#  - checks the pspdev toolchain (~/pspdev or $PSPDEV), PPSSPP (PPSSPPSDL.app), Dolphin (optional)
#  - builds the macOS helpers (port/tools/mac/*.swift) into build/bin: winid, hidkey, sbs, sheet
#  - points PPSSPP's memory stick folder GAME/RE4PSP at this checkout: disc -> build/disc_snd, re4.gcm -> $RE4_GCM
#  - says what is missing: the decomp submodule, the converted data (conv.py)
# RE4_GCM: your GameCube disc 1 image (G4BE08), default ~/Downloads/re4_g4be08/disc1.gcm
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
GCM=${RE4_GCM:-$HOME/Downloads/re4_g4be08/disc1.gcm}
PSPDEV=${PSPDEV:-$HOME/pspdev}
ok() { printf '  ok    %s\n' "$1"; }
no() { printf '  MISSING %s\n' "$1"; }
echo "toolchain / apps:"
[ -x "$PSPDEV/bin/psp-gcc" ] && ok "pspdev $($PSPDEV/bin/psp-gcc -dumpversion)" || no "pspdev at $PSPDEV (psp-gcc)"
[ -x /Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL ] && ok PPSSPPSDL || no "/Applications/PPSSPPSDL.app"
[ -d /Applications/Dolphin.app ] && ok "Dolphin (reference screenshots)" || no "Dolphin (optional)"
command -v swiftc >/dev/null && ok swiftc || no "swiftc (Xcode command line tools)"
echo "sources / data:"
[ -f decomp/configure.py ] && ok "decomp submodule" || no "decomp: git submodule update --init (downloads github.com/adonis-singh/re4)"
[ -f "$GCM" ] && ok "disc image $GCM" || no "disc image $GCM (set RE4_GCM)"
[ -f build/disc_snd/etc/core.das ] && ok "converted data build/disc_snd" || no "converted data: python3 port/tools/conv.py \"$GCM\" (long)"
echo "helpers:"
mkdir -p build/bin
for t in winid hidkey sbs sheet tile; do
  if [ ! -x build/bin/$t ] || [ port/tools/mac/$t.swift -nt build/bin/$t ]; then
    swiftc -O port/tools/mac/$t.swift -o build/bin/$t 2>/dev/null && ok "build/bin/$t (built)" || no "build/bin/$t (swiftc failed)"
  else ok "build/bin/$t"; fi
done
echo "PPSSPP memory stick:"
G=$HOME/.config/ppsspp/PSP/GAME/RE4PSP
mkdir -p "$G"
ln -sfn "$ROOT/build/disc_snd" "$G/disc" && ok "$G/disc -> build/disc_snd"
[ -f "$GCM" ] && ln -sfn "$GCM" "$G/re4.gcm" && ok "$G/re4.gcm -> $GCM"
GCM2=${RE4_GCM2:-$HOME/Downloads/re4_g4be08/disc2.gcm}
[ -f "$GCM2" ] && ln -sfn "$GCM2" "$G/re4_2.gcm" && ok "$G/re4_2.gcm -> $GCM2"
[ -f "$G/gxdbg.txt" ] && echo "  note  $G/gxdbg.txt is set: $(cat "$G/gxdbg.txt")"
[ -f "$G/input.txt" ] && echo "  note  $G/input.txt scripts the pad (delete it to play by hand)"
exit 0
