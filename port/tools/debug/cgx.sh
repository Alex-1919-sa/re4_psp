#!/bin/bash
# usage: port/tools/debug/cgx.sh [N]  -> compile only port/glue/gx.c (+ gx/*.inl, glue.h) in build/link, print the first N
# errors / warnings (default 60). Seconds instead of a full build; run build.py + link.py before any PPSSPP run.
cd "$(dirname "$0")/../../.." && cp port/glue/gx.c port/glue/*.h build/link/ && cp -R port/glue/gx build/link/ && cd build/link && rm -f gx.o && PATH=$HOME/pspdev/bin:$PATH make gx.o 2>&1 | grep -E "error|warning" | grep -v "Wformat" | sed 's/.*gx.c:/gx.c:/;s/.*gx\//gx\//' | head -${1:-60}
