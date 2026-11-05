#!/bin/bash
# package.sh: the memory-stick package for a device run.
#   build/psp/PSP/GAME/RE4PSP/{EBOOT.PBP, README.txt, disc/}  (disc/ = APFS clones of build/disc: no extra space)
#   build/psp/files.sha1        (check the stick copy: cd <stick root>; shasum -c <repo>/build/psp/files.sha1 | grep -v OK$)
# The user adds their own disc image as PSP/GAME/RE4PSP/re4.gcm; it is never part of the package.
cd "$(dirname "$0")/../.."
set -e
[ -f build/link/EBOOT.PBP ] || { echo "no build/link/EBOOT.PBP: build and link first"; exit 1; }
P=build/psp/PSP/GAME/RE4PSP
rm -rf build/psp/PSP; mkdir -p $P
cp build/link/EBOOT.PBP $P/
cp -cR build/disc $P/disc
find build/psp -name .DS_Store -delete
cat > $P/README.txt <<'TXT'
RE4 PSP (RE4 Lite) - test build

Needs:
- PSP-2000, PSP-3000 or PSP Go with custom firmware (extra memory / 64 MB mode on). PSP-1000 is not supported.
- Your own Resident Evil 4 GameCube disc 1 image (G4BE08), copied into this folder as re4.gcm.

Controls: Cross = A, Circle = B, Square = X, Triangle = Y, L/R = L/R, Select = Z, Start = Start, stick = move.
Start the game: at the room menu press START.

Files written here: log.txt (the game's log; the previous run's is log_prev.txt).
Optional: gxdbg.txt with "100" shows the game's developer text and timing bars.
TXT
(cd build/psp && find PSP -type f | sort | xargs shasum > files.sha1)
echo "package: $(wc -l < build/psp/files.sha1 | tr -d ' ') files, $(du -sh build/psp/PSP | cut -f1), EBOOT sha1 $(shasum build/link/EBOOT.PBP | cut -c1-40)"
