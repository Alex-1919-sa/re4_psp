#!/bin/bash
# One boot, one place, 8 view directions: which view is slow, and in which phase. usage: yawsweep.sh SNAPSHOT TAG "ROOM X Y Z" [switch.txt=value ...]
cd "$(dirname "$0")/../../.." || exit 1
S=$1; T=$2; read -r RM X Y Z <<< "$3"; shift 3
L="ROOM $RM $X $Y $Z 0.00"; f=960
for k in 0 1 2 3 4 5 6 7; do
    L="$L
$f TP $X $Y $Z $(echo "$k * 0.785" | bc -l)
$((f+20)) SU 4"; f=$((f+360))
done
SPOT="$L" END=$((f/120*120)) port/tools/device/spot.sh "$S" "$T" "$@" || exit
python3 - "build/run/spot_$T.log" <<'PY'
import re, sys
rows, cur = [], {}
for l in open(sys.argv[1], errors="replace"):
    if m := re.match(r"gx: frame (\d+):", l): cur["f"] = int(m[1])
    elif m := re.match(r"osd: +([\d.]+) fps +(\d+) tri CPU +([\d.]+) GE wait +([\d.]+).*x +(-?\d+) .*z +(-?\d+) yaw +(-?\d+)", l): cur.update(fps=m[1], tri=m[2], cpu=m[3], ge=m[4], x=m[5], z=m[6], yaw=m[7])
    elif m := re.match(r"nr: per 120 frames: (\d+) instances \((\d+) culled, \d+ small, (\d+) skinned", l): cur.update(inst=int(m[1])//120, sk=int(m[3])//120)
    elif m := re.match(r"imm: per frame (\d+) draws \d+ verts \d+ us, fill 3D (\d+)", l): cur.update(imm=m[1], fill=m[2])
    elif l.startswith("prof (0.1"):
        p = dict(re.findall(r"([A-Za-z][\w.() ]*?) (\d+)(?= |$)", l.split("):", 1)[1].split("|")[0]))
        cur.update(RS=p.get(" RENDER SETUP".strip()), Em=p.get("EmMgr.move"), Pl=p.get("Player"), obj=p.get("objTrans")); rows.append(cur); cur = {}
K = "f yaw fps cpu ge tri inst sk imm fill RS Em Pl obj x z".split()
print(*["%7s" % k for k in K])
for r in rows:
    if r.get("f", 0) >= 960: print(*["%7s" % r.get(k, "-") for k in K])
PY
