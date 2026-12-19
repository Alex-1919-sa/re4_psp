#!/bin/bash
# multishot.sh NAME TOTAL_SECONDS FIRST_SHOT INTERVAL: run the EBOOT already installed in PPSSPP (run.sh -l or a
# previous run.sh copies it), screenshot every INTERVAL s into build/run/NAME/sNN.png; then: build/bin/sheet build/run/NAME OUT.jpg
cd "$(dirname "$0")/../../.."
G=~/.config/ppsspp/PSP/GAME/RE4PSP
pkill -9 -f "PPSSPPSDL.*--log=build/run"; sleep 1
LOG=build/run/$1.log; rm -f $LOG; mkdir -p build/run/$1
sed -i "" -e "s/^DumpFrames = True/DumpFrames = False/" -e "s/^DumpAudio = True/DumpAudio = False/" -e "s/^GameVolume = .*/GameVolume = 0/" ~/.config/ppsspp/PSP/SYSTEM/ppsspp.ini  # frame/audio dumps filled the disk (51 GB of AVI, 2026-11-11)
(/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --loglevel=4 --windowed --log=$LOG $G/EBOOT.PBP > /dev/null 2>&1 &)
t=0
sleep $3; t=$3
i=0
while [ $t -lt $2 ]; do
  W=$(build/bin/winid); [ -n "$W" ] && screencapture -x -o -l$W build/run/$1/s$(printf %02d $i).png
  i=$((i+1)); sleep $4; t=$((t+$4))
done
pkill -f "PPSSPPSDL.*--log=build/run"; sleep 3; pkill -9 -f "PPSSPPSDL.*--log=build/run"
