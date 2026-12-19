#!/bin/bash
# Rebuild (link only with -l), install the EBOOT in PPSSPP's memstick, run it for N seconds, print the game log.
# usage: run.sh [-l] [seconds] [log name]   (LOGLVL=5: PPSSPP debug log, every system call; default 4 = info)
cd "$(dirname "$0")/../.."
if [ "$1" = "-l" ]; then shift; else python3 port/tools/build.py -j 10 > build/run_build.txt 2>&1 || { tail -20 build/run_build.txt; exit 1; }; fi
python3 port/tools/link.py > build/run_link.txt 2>&1 || { grep -a "error" build/run_link.txt | head -20; exit 1; }
tail -1 build/run_link.txt
G=~/.config/ppsspp/PSP/GAME/RE4PSP
pkill -9 -f "PPSSPPSDL.*--log=build/run"; cp build/link/EBOOT.PBP $G/
INI=~/.config/ppsspp/PSP/SYSTEM/ppsspp.ini
if [ -n "$CORE" ]; then cp $INI $INI.re4bak; sed -i '' "s/^CPUCore = .*/CPUCore = $CORE/" $INI; fi   # CORE=2: IR interpreter (catches bad accesses)
LOG=build/run/${2:-pp}.log; mkdir -p build/run; rm -f $LOG
sed -i "" -e "s/^DumpFrames = True/DumpFrames = False/" -e "s/^DumpAudio = True/DumpAudio = False/" -e "s/^GameVolume = .*/GameVolume = 0/" ~/.config/ppsspp/PSP/SYSTEM/ppsspp.ini  # frame/audio dumps filled the disk (51 GB of AVI, 2026-11-11)
(/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --loglevel=${LOGLVL:-4} --windowed --log=$LOG $G/EBOOT.PBP > /dev/null 2>&1 &)
sleep ${1:-30}
W=$(build/bin/winid);  # the emulator window (not a dialog)
 [ -n "$W" ] && screencapture -x -o -l$W build/run/shot.png
OUT=$(grep -a "stdout: \|E\[\|Crash\|Unimpl\|Bad \(read\|write\)" $LOG | sed "s/.*stdout: //" | tr -d "\r" | uniq -c | tail -${LINES_OUT:-80})
osascript -e 'quit app "PPSSPPSDL"' >/dev/null 2>&1
for i in 1 2 3 4 5 6 7 8; do pgrep -f PPSSPPSDL >/dev/null || break; sleep 1; done
pkill -f "PPSSPPSDL.*--log=build/run"; sleep 1; pkill -9 -f "PPSSPPSDL.*--log=build/run"
[ -f $INI.re4bak ] && mv $INI.re4bak $INI
echo "$OUT"
