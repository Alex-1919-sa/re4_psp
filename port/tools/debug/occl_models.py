#!/usr/bin/env python3
"""Every model drawn in the dump frame: in sight or behind the occluders? usage: occl_models.py LOG"""
import contextlib, io, os, re, runpy, sys
import numpy as np
with contextlib.redirect_stdout(io.StringIO()): g = runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), "occl_cells.py"))
L, judge, e = g["L"], g["judge"], g["e"]; R = []
for i, l in enumerate(L):
    m = re.match(r"tdump id \d+ (\w+) (\S+) (\S+) (\S+) tris (\d+) skin (\d)", l)
    if not m: continue
    v = [float(q) for q in re.match(r"tbox \w+ np \d+ c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)", L[i + 1]).groups()]
    placed = any(abs(float(m[k])) > 1 for k in (2, 3, 4)); c, h = np.array(v[:3]), np.array(v[3:])
    R.append(("person" if m[6] == "1" else "object" if placed else "room", judge(c, h)[0], int(m[5]), m[1], np.linalg.norm(c - e) / 1000, h.max() / 500))
from collections import defaultdict
T = defaultdict(lambda: [0, 0])
for r in R: T[r[0], r[1]][0] += 1; T[r[0], r[1]][1] += r[2]
print("drawn", sum(r[2] for r in R))
for k, n in sorted(T.items(), key=lambda q: -q[1][1]): print("%-7s %-32s %3d models %5d tris" % (*k, *n))
for r in sorted(R, key=lambda r: -r[2]):
    if r[0] != "room" and r[4] > 2.5: print("  %-7s %-30s %4d tris %s at %.0f m, size %.1f m" % r)
