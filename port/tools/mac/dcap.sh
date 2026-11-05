#!/bin/bash
# dcap.sh SECONDS NAME: after SECONDS, screenshot Dolphin's game window to build/cmp/NAME.png
cd "$(dirname "$0")/../../.."
sleep "$1"
W=$(build/bin/winid Dolphin Resident)
[ -n "$W" ] && screencapture -x -o -l$W build/cmp/$2.png && echo "build/cmp/$2.png"
