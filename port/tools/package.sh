#!/bin/bash
# package.sh: the memory-stick package. OUT=build/psp_x writes there instead of build/psp; DISC=build/disc_x packs that data.
#   build/psp/PSP/GAME/RE4PSP/{EBOOT.PBP, title.txt, README.txt, disc/}  (disc/ = build/disc_act; on APFS / btrfs clones: no extra space)
#   build/psp/files.sha1        (check the stick copy: cd <stick root>; shasum -c <repo>/build/psp/files.sha1 | grep -v OK$)
# EBOOT.PBP is the boot stub (build/link/stub): it loads re4.prx (the game) and shows/logs why it could not (boot.txt).
# The installed asset index allows the package to boot directly from disc/.
cd "$(dirname "$0")/../.."
set -e
O=${OUT:-build/psp}
[ -f build/link/stub/EBOOT.PBP ] && [ -f build/link/stub/re4.prx ] || { echo "no build/link/stub/{EBOOT.PBP,re4.prx}: build and link first"; exit 1; }
P=$O/PSP/GAME/RE4PSP
rm -rf $O/PSP; mkdir -p $P
cp build/link/stub/EBOOT.PBP build/link/stub/re4.prx build/{edram4,mefw,p11mem}.prx $P/   # 4 MB eDRAM (stub loads it), movie decoder (me.c)
echo 1 > $P/title.txt      # the device boots to the title screen (logos, New Game / Load Game); without it: the developer room menu
D=${DISC:-build/disc_act}
if [ "$(uname -s)" = Darwin ]; then cp -cR "$D/" $P/disc; else cp -RL --reflink=auto "$D" $P/disc; fi
rm -f $P/disc/.done_*
for m in ${SKIPMOV:-}; do rm -f $P/disc/movie/$m.pmf $P/disc/movie/$m.vgs; done   # SKIPMOV="r333s20 ...": a full stick; the game skips a missing movie
find $P/disc/bgm -name '*.at3' -delete   # music is .vgs in every mode (mist.txt too); .at3 only served atrac.txt (2026-11-27)
python3 port/tools/asset_index.py "$P/disc" --rel-table build/gen/rel_table.c
find $O -name .DS_Store -delete
cat > $P/README.txt <<'TXT'
Resident Evil 4 for the PSP - alpha

Needs:
- PSP-2000, PSP-3000 or PSP Go with custom firmware. A PSP-1000 does not have enough memory.
- The whole RE4PSP folder in PSP/GAME on the memory stick.

Controls:
- Stick: walk and turn, aim. D-pad: look around.
- Cross: fire, action, confirm. Square: run, back. Circle: Ashley. Triangle: inventory.
- L: knife. R: aim. SELECT: map. START: options.
Saving: at a typewriter. All saves are in the file save.bin in this folder: copy it for a backup, keep it when you update.

Files written here: boot.txt and log.txt (the previous run: log_prev.txt).

Reporting a problem:
- The text at the top shows frame rate, triangles, CPU and GPU time, room number (r101) and position. Please include the room number.
- Hold SELECT and press Circle: screenshot, saved here as shot_ROOM_NUMBER.png.
- After an error, send boot.txt and log.txt with a photo of the screen.
- A file named noosd.txt in this folder hides the text.
TXT
(cd $O && find PSP -type f | sort | xargs shasum > files.sha1)
echo "package: $(wc -l < $O/files.sha1 | tr -d ' ') files, $(du -sh $O/PSP | cut -f1), EBOOT sha1 $(shasum $P/EBOOT.PBP | cut -c1-40), re4.prx sha1 $(shasum $P/re4.prx | cut -c1-40)"
