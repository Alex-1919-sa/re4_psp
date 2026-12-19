#!/bin/bash
# record a village run (input_village.txt) of the PPSSPP window: frames ~2400 on, SECS seconds -> $1
cd "$(dirname "$0")/../../.."
OUT=$1; SECS=${2:-75}
G=~/.config/ppsspp/PSP/GAME/RE4PSP
cp build/link/EBOOT.PBP $G/; cp port/tools/device/input_village.txt $G/input.txt
sed -i "" -e "s/^DumpFrames = True/DumpFrames = False/" -e "s/^DumpAudio = True/DumpAudio = False/" -e "s/^GameVolume = .*/GameVolume = 0/" ~/.config/ppsspp/PSP/SYSTEM/ppsspp.ini
LOG=build/run/rec.log; rm -f $LOG
(/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL --loglevel=4 --windowed --log=$LOG $G/EBOOT.PBP > /dev/null 2>&1 &)
for i in $(seq 1 300); do
  f=$(grep -aoE "gx: frame [0-9]+" $LOG 2>/dev/null | tail -1 | grep -oE "[0-9]+$")
  [ -n "$f" ] && [ "$f" -ge 2400 ] && break; sleep 1
done
osascript -e 'tell application "System Events" to set frontmost of process "PPSSPPSDL" to true'; sleep 1
B=$(osascript -e 'tell application "System Events" to tell process "PPSSPPSDL" to get {position, size} of window 1' | tr -d ' ')
echo "frame $f bounds $B"
screencapture -x -v -V $SECS -R $B build/run/rec_raw.mov
osascript -e 'quit app "PPSSPPSDL"' >/dev/null 2>&1; sleep 3; pkill -9 -f "PPSSPPSDL.*--log=build/run"
rm -f $G/input.txt $G/gxdbg.txt
ffmpeg -y -v error -i build/run/rec_raw.mov -vf "scale=960:-2" -c:v libx264 -crf 23 -preset fast -an "$OUT" && rm build/run/rec_raw.mov
ls -la "$OUT"
