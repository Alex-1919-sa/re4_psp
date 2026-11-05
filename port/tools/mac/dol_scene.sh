#!/bin/bash
# dol_scene.sh ROOMSTEPS NAME [WAIT]: Dolphin, debug menu -> stage 1, room (default 0x20) + ROOMSTEPS (negative: left),
# ENEMY SET off, SCENARIO off, DEBUG GAME; after WAIT seconds (default 45) a screenshot build/cmp/NAME.png.
# Keys are posted at the HID level (hidkey); GCPad1 keyboard mapping: stick = arrows, A = X, Start = Return.
cd "$(dirname "$0")/../../.."
K=build/bin/hidkey
key() { osascript -e 'tell application "Dolphin" to activate' >/dev/null 2>&1; $K $1 0.15; sleep 0.25; }
rep() { for i in $(seq $2); do key $1; done; }
pkill -f "Dolphin.app/Contents/MacOS/Dolphin"; sleep 2
(/Applications/Dolphin.app/Contents/MacOS/Dolphin -e ~/Downloads/re4_g4be08/disc1.gcm > /dev/null 2>&1 &)
sleep 36

key 126; key 7; sleep 6               # title: START (up), A -> the debug menu
rep 125 4                             # ROOM
s=$1; if [ $s -lt 0 ]; then rep 123 $((-s)); else rep 124 $s; fi
rep 125 4; key 124                    # ENEMY SET off
rep 125 3; key 124                    # SCENARIO off
W=$(build/bin/winid Dolphin Resident); screencapture -x -o -l$W build/cmp/$2_menu.png
rep 126 11; key 7                     # DEBUG GAME, A
sleep ${3:-45}
W=$(build/bin/winid Dolphin Resident); screencapture -x -o -l$W build/cmp/$2.png
echo build/cmp/$2.png
