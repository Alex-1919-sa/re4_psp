#!/bin/bash
# setup.sh: developer helpers for a Mac (PPSSPP, screenshots); build.sh builds the game. Safe to run again.
#  - checks the pspdev toolchain (~/pspdev or $PSPDEV), PPSSPP (PPSSPPSDL.app)
#  - builds the macOS helpers (port/tools/mac/*.swift) into build/bin: winid, sheet, tile
#  - points PPSSPP's memory stick folder GAME/RE4PSP at this checkout: disc -> build/disc_act (PS2 assets)
#  - says what is missing: the decomp sources, the converted data (conv.py)
# RE4_PS2_ISO: your PS2 disc image (SLUS-21134), default ../Resident Evil 4 (USA).iso next to the checkout. The only
# game data input (maintainer 2026-12-17: no GameCube disc).
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
ISO=${RE4_PS2_ISO:-$(dirname "$ROOT")/Resident Evil 4 (USA).iso}
PSPDEV=${PSPDEV:-$HOME/pspdev}
ok() { printf '  ok    %s\n' "$1"; }
no() { printf '  MISSING %s\n' "$1"; }
echo "toolchain / apps:"
[ -x "$PSPDEV/bin/psp-gcc" ] && ok "pspdev $($PSPDEV/bin/psp-gcc -dumpversion)" || no "pspdev at $PSPDEV (psp-gcc)"
[ -x /Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL ] && ok PPSSPPSDL || no "/Applications/PPSSPPSDL.app"
command -v swiftc >/dev/null && ok swiftc || no "swiftc (Xcode command line tools)"
echo "sources / data:"
[ -f decomp/configure.py ] && ok "decomp sources" || no "decomp/ missing: this checkout is incomplete"
[ -f "$ISO" ] && ok "PS2 disc image $ISO" || no "PS2 disc image $ISO (set RE4_PS2_ISO)"
[ -f build/disc_act/etc/core.das ] && ok "converted data build/disc_act" || no "converted data build/disc_act: run ./build.sh DISC.iso (long)"
echo "helpers:"
mkdir -p build/bin
for t in winid sheet tile; do
  if [ ! -x build/bin/$t ] || [ port/tools/mac/$t.swift -nt build/bin/$t ]; then
    swiftc -O port/tools/mac/$t.swift -o build/bin/$t 2>/dev/null && ok "build/bin/$t (built)" || no "build/bin/$t (swiftc failed)"
  else ok "build/bin/$t"; fi
done
echo "PPSSPP memory stick:"
G=$HOME/.config/ppsspp/PSP/GAME/RE4PSP
mkdir -p "$G"
ln -sfn "$ROOT/build/disc_act" "$G/disc" && ok "$G/disc -> build/disc_act"
for old in re4.gcm re4_2.gcm; do [ -L "$G/$old" ] && rm "$G/$old" && ok "$G/$old removed (GameCube image, no longer used)"; done
[ -f "$G/gxdbg.txt" ] && echo "  note  $G/gxdbg.txt is set: $(cat "$G/gxdbg.txt")"
[ -f "$G/input.txt" ] && echo "  note  $G/input.txt scripts the pad (delete it to play by hand)"
exit 0
