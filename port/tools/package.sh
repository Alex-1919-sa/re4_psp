#!/bin/bash
# package.sh: the memory-stick package for a device run. OUT=build/psp_x writes there instead of build/psp.
#   build/psp/PSP/GAME/RE4PSP/{EBOOT.PBP, title.txt, README.txt, disc/}  (disc/ = APFS clones of build/disc_snd: no extra space)
#   build/psp/files.sha1        (check the stick copy: cd <stick root>; shasum -c <repo>/build/psp/files.sha1 | grep -v OK$)
# EBOOT.PBP is the boot stub (build/link/stub): it loads re4.prx (the game) and shows/logs why it could not (boot.txt).
# The installed asset index allows the package to boot directly from disc/.
cd "$(dirname "$0")/../.."
set -e
O=${OUT:-build/psp}
[ -f build/link/stub/EBOOT.PBP ] && [ -f build/link/stub/re4.prx ] || { echo "no build/link/stub/{EBOOT.PBP,re4.prx}: build and link first"; exit 1; }
P=$O/PSP/GAME/RE4PSP
rm -rf $O/PSP; mkdir -p $P
cp build/link/stub/EBOOT.PBP build/link/stub/re4.prx build/edram4.prx $P/   # edram4.prx: 4 MB eDRAM (stub loads it)
echo 1 > $P/title.txt      # the device boots to the title screen (logos, New Game / Load Game); without it: the developer room menu
cp -cR build/disc_snd $P/disc
find $P/disc/bgm -name '*.at3' -delete   # music is .vgs in every mode (mist.txt too); .at3 only served atrac.txt (2026-11-27)
python3 port/tools/asset_index.py "$P/disc" --rel-table build/gen/rel_table.c
find $O -name .DS_Store -delete
cat > $P/README.txt <<'TXT'
RE4 PSP - test build

Needs:
- PSP-2000, PSP-3000 or PSP Go with custom firmware (extra memory / 64 MB mode on). PSP-1000 is not supported.
- The converted assets and files.idx in the supplied disc folder.

Controls: Cross = A, Circle = B, Square = X, Triangle = Y, L/R = L/R, Select = Z, Start = Start, stick = move.
D-pad = C stick (look around in the scope / first-person look); the d-pad buttons still work in menus.
Start the game: the title screen opens (title.txt next to the EBOOT; delete it for the developer room menu): New Game or Load Game.
Saving: at a typewriter, the game's slot screen, then the PSP save data dialog (PSP/SAVEDATA/RE4PSP00CARD0000).

Files written here: boot.txt (the boot stub: memory, firmware, what failed), log.txt (the game's log; the previous run's is log_prev.txt).
If the screen shows a stop message, photograph it and bring boot.txt and log.txt.
Optional: gxdbg.txt with "100" shows the game's developer text and timing bars.
TXT
(cd $O && find PSP -type f | sort | xargs shasum > files.sha1)
echo "package: $(wc -l < $O/files.sha1 | tr -d ' ') files, $(du -sh $O/PSP | cut -f1), EBOOT sha1 $(shasum $P/EBOOT.PBP | cut -c1-40), re4.prx sha1 $(shasum $P/re4.prx | cut -c1-40)"
