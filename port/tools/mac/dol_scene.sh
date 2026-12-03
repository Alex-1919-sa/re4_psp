#!/bin/bash
# dol_scene.sh ROOMSTEPS NAME [WAIT] [STAGESTEPS] [DISC 1|2]: (STAGESTEPS from stage 1, negative: left; DISC default 1)
# older form: Dolphin, debug menu -> stage 1, room (default 0x00) + ROOMSTEPS (negative: left),
# ENEMY SET off, SCENARIO off, DEBUG GAME; after WAIT seconds (default 45) a screenshot build/cmp/NAME.png.
# Keys are posted at the HID level (hidkey); GCPad1 keyboard mapping: stick = arrows, A = X, Start = Return.
cd "$(dirname "$0")/../../.."
K=build/bin/hidkey
key() { osascript -e 'tell application "Dolphin" to activate' >/dev/null 2>&1; $K $1 0.15; sleep 0.25; }
rep() { for i in $(seq $2); do key $1; done; }
pkill -f "Dolphin.app/Contents/MacOS/Dolphin"; sleep 2
(/Applications/Dolphin.app/Contents/MacOS/Dolphin -e ~/Downloads/re4_g4be08/disc${5:-1}.gcm > /dev/null 2>&1 &)
sleep 36

key 126; key 7; sleep 6               # title: START (up), A -> the debug menu
ss=${4:-0}
if [ $ss -ne 0 ]; then
  rep 125 3; if [ $ss -lt 0 ]; then rep 123 $((-ss)); else rep 124 $ss; fi   # STAGE
  rep 125 1                           # ROOM
else rep 125 4; fi                    # ROOM
s=$1
# 0 steps: no press. Room 00 is only the initial value: right,left and left,right both land on 01 (2026-11-20)
if [ $s -lt 0 ]; then rep 123 $((-s)); else rep 124 $s; fi
rep 125 4; key 124                    # ENEMY SET off
rep 125 3; key 124                    # SCENARIO off
W=$(build/bin/winid Dolphin Resident); screencapture -x -o -l$W build/cmp/$2_menu.png
rep 126 11; key 7                     # DEBUG GAME, A
sleep ${3:-45}
W=$(build/bin/winid Dolphin Resident)
if [ -n "$WALK_SHOTS" ]; then         # WALK_SHOTS="1 4": hold stick up (forward) 5 s, a shot at each second mark (NAME_a, NAME_b, ...)
  osascript -e 'tell application "Dolphin" to activate' >/dev/null 2>&1
  ($K 126 5 &)
  t=0; i=0
  for s in $WALK_SHOTS; do
    sleep $(echo "$s - $t" | bc); t=$s
    l=$(printf "\\x$(printf %x $((97 + i)))"); screencapture -x -o -l$W build/cmp/$2_$(printf "$l").png; i=$((i + 1))
  done
  sleep 2
else
  screencapture -x -o -l$W build/cmp/$2.png
fi
echo build/cmp/$2.png
