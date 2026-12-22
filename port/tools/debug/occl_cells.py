#!/usr/bin/env python3
"""Why is each scenery cell drawn? usage: occl_cells.py LOG   (LOG: a run with trisdump.txt, `tcell` lines; uses occl_parts.py's view)"""
import contextlib, io, os, re, runpy, sys
import numpy as np
from collections import defaultdict
with contextlib.redirect_stdout(io.StringIO()):
    g = runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), "occl_parts.py"))
e, f, x, y, tx, ty, W, H, D, L = [g[k] for k in "e f x y tx ty W H D L".split()]
R = defaultdict(lambda: [0, 0]); rows = []; cells = set(); inside = 0
def judge(c, h):
    P = np.array([c + h * np.array(q) - e for q in [(a, b, k) for a in (-1, 1) for b in (-1, 1) for k in (-1, 1)]]); z = P @ f
    if (abs(e - c) <= h + 1).all(): return "camera inside the cell", z
    if min((P @ (x + f * tx)).max(), (P @ (f * tx - x)).max(), (P @ (y + f * ty)).max(), (P @ (f * ty - y)).max()) < 0: return "OFF SCREEN", z
    # sample the box: any point in the picture that is nearer than the wall there?
    n = 9; G = np.stack(np.meshgrid(*[np.linspace(-1, 1, n)] * 3), -1).reshape(-1, 3) * h + c - e; gz = G @ f; k = gz > 100
    X = ((G[k] @ x / gz[k] / tx + 1) * W / 2).astype(int); Y = ((1 - G[k] @ y / gz[k] / ty) * H / 2).astype(int); on = (X >= 0) & (X < W) & (Y >= 0) & (Y < H)
    if not on.any(): return "touches the screen's edge only", z
    fr = (gz[k][on] < D[Y[on], X[on]] + 250).mean()
    return ("BEHIND THE WALL" if fr == 0 else "under 10 % of its box in view" if fr < .1 else "in view"), z
for l in L:
    m = re.match(r"tcell (\w+) (\d+) (\d+) (\w) tris (\d+) c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)", l)
    if m:
        cells.add((m[1], m[2]))
        if m[4] not in "CI": continue
        v = [float(q) for q in m.groups()[5:]]; what = "cell"; t = int(m[5]); lv = "lv0"
    else:
        m = re.match(r"tpart (\w+) (\d+) lv (\d) tris (\d+) cells (\d+) .* c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)$", l)
        if not m or (m[3] == "0" and int(m[5]) > 1): continue
        v = [float(q) for q in m.groups()[5:]]; what = "whole piece"; t = int(m[4]); lv = "lv" + m[3]
    c, h = np.array(v[:3]), np.array(v[3:]); k, z = judge(c, h)
    why = "" if k in ("in view",) else ("box reaches behind the camera" if z.min() < 200 else "in front")
    R[k, what, why][0] += 1; R[k, what, why][1] += t; rows.append((k, t, what, lv, m[1], m[2], "near %.1f" % (z.min() / 1000), "size %.1f x %.1f x %.1f m" % tuple(h / 500)))
print("drawn: %d triangles" % sum(r[1] for r in rows))
for k, n in sorted(R.items(), key=lambda q: -q[1][1]): print("%5d tris %3d  %-32s %-12s %s" % (n[1], n[0], *k))
for r in sorted(rows, key=lambda r: -r[1])[:28]: print("  ", *r)
