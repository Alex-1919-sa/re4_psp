#!/bin/bash
# Samples the CPU of the running game (10 s) -> build/run/samp_TAG.bin + .base. usage: samp.sh SNAPSHOT TAG
cd "$(dirname "$0")/../../.." || exit 1
D=build/link/dev_$1; psp() { perl -e 'alarm 10; exec @ARGV' ~/pspdev/bin/pspsh "$@" 2>/dev/null; }
rm -f build/cpusamp.bin; psp -n -e "ldstart host0:/cpusamp.prx" >/dev/null
for _ in $(seq 40); do [ "$(stat -f %z build/cpusamp.bin 2>/dev/null || echo 0)" -ge 262144 ] && break; sleep 1; done
U=$(awk '/LoadModule.*re4\.prx/ {print $NF}' "$D/boot.txt")
psp -n -e "modinfo $((0x$U))" | tr -d '\r' | awk 'tolower($0) ~ /textaddr/ {print $NF}' > "build/run/samp_$2.base"
cp build/cpusamp.bin "build/run/samp_$2.bin"; echo "$2: $(stat -f %z "build/run/samp_$2.bin") bytes, text $(cat "build/run/samp_$2.base"), $(grep -a '^osd:' "$D/log.txt" | tail -1 | cut -c6-110)"
