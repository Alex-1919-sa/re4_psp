#!/bin/bash
# Boots a snapshot N times and checks that the ME worker answers. Stops at the first failure. usage: boottest.sh SNAPSHOT [N=12]
cd "$(dirname "$0")/../../.." || exit 1
D=build/link/dev_$1; psp() { perl -e 'alarm 8; exec @ARGV' ~/pspdev/bin/pspsh "$@" 2>/dev/null; }
for n in $(seq "${2:-12}"); do
    psp -n -e reset >/dev/null; up=; s=$SECONDS
    while [ $((SECONDS - s)) -lt 40 ]; do psp -n -e modlist | grep -q USBHostFS && { up=1; break; }; sleep 1; done
    [ -n "$up" ] || { echo "boot $n: PSP does not answer (before the start)"; exit 2; }
    rm -f "$D/log.txt"; psp -n -e "ldstart host0:/link/dev_$1/re4stub.prx" >/dev/null; s=$SECONDS
    until grep -aqE "me: worker (loop|ping timeout|boot -)" "$D/log.txt" 2>/dev/null || [ $((SECONDS - s)) -gt 20 ]; do sleep 0.5; done
    r=$(grep -aE "me: worker" "$D/log.txt" | tr '\n' ' ' | cut -c1-150)
    echo "boot $n: ${r:-HUNG after: $(tail -1 "$D/log.txt" | cut -c1-100)}"
    grep -aq "me: worker loop" "$D/log.txt" || exit 3
done
echo "all boots fine"
