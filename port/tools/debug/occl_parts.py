#!/usr/bin/env python3
"""Which drawn scenery parts are really behind the occluders? usage: occl_parts.py LOG [OCC]   (LOG: a run with trisdump.txt, `tpart` lines)
Renders the .occ file from the logged camera (256 x 128, screen field of view) and tests each part's box against it."""
import re, struct, sys
import numpy as np
from collections import defaultdict
L = [l.strip() for l in open(sys.argv[1], errors="replace")]
b = open(sys.argv[2] if len(sys.argv) > 2 else "build/disc_r2/occl/r101.occ", "rb").read()
_, nv, nc = struct.unpack_from("<3I", b, 0); org = np.array(struct.unpack_from("<3f", b, 12)); sc = struct.unpack_from("<f", b, 24)[0]
K = (np.frombuffer(b, np.int16, nv * 4, 32 + 24 * nc).reshape(-1, 4)[:, 1:] * sc + org).reshape(-1, 3, 3)
v = [float(x) for x in next(l for l in L if l.startswith("tcam")).replace("fwd", "").split()[1:7]]
e, f = np.array(v[:3]), np.array(v[3:]) / np.linalg.norm(v[3:])
x = np.cross(f, (0, 1, 0)); x /= np.linalg.norm(x); y = np.cross(x, f); ty = .6062 / 1.3; tx = ty * 480 / 272
W, H = 160, 90
K = K[np.linalg.norm(K.mean(1) - e, axis=1) < 40000]
e1 = K[:, 1] - K[:, 0]; e2 = K[:, 2] - K[:, 0]; s = e - K[:, 0]; qv = np.cross(s, e1); D = np.full((H, W), 1e9)
for j in range(H):
    for i in range(W):
        d = f + x * (i + .5 - W / 2) / (W / 2) * tx - y * (j + .5 - H / 2) / (H / 2) * ty
        h = np.cross(d, e2); a = (e1 * h).sum(1); ok = abs(a) > 1e-6; g = np.where(ok, 1 / np.where(ok, a, 1), 0)
        u = g * (s * h).sum(1); w = g * (qv @ d); t = g * (e2 * qv).sum(1); m = ok & (u >= 0) & (w >= 0) & (u + w <= 1) & (t > 200)
        if m.any(): D[j, i] = t[m].min()
R = defaultdict(lambda: [0, 0]); rows = []
for l in L:
    m = re.match(r"tpart (\w+) (\d+) lv (\d) tris (\d+) cells (\d+) occ (\d) blend (\d+) guard (-?\d+) c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)", l)
    if not m: continue
    c = np.array([float(q) for q in m.groups()[8:11]]); hh = np.array([float(q) for q in m.groups()[11:14]]); tr = int(m[4])
    P = [c + hh * np.array(q) - e for q in [(a, b_, c_) for a in (-1, 1) for b_ in (-1, 1) for c_ in (-1, 1)]]; z = [p @ f for p in P]
    if min(z) < 200: k = "around the camera (box reaches behind it)"
    else:
        X = [(p @ x / q / tx + 1) * W / 2 for p, q in zip(P, z)]; Y = [(1 - p @ y / q / ty) * H / 2 for p, q in zip(P, z)]
        a, b_, c_, d = max(0, int(min(X))), min(W - 1, int(max(X))), max(0, int(min(Y))), min(H - 1, int(max(Y)))
        q = D[c_:d + 1, a:b_ + 1]; vis = (q > min(z) - 200).mean() if q.size else 0
        k = "BEHIND THE WALL" if vis == 0 else "box mostly hidden (<10 %)" if vis < .1 else "seen"
        if min(z) > 18000 and vis: k = "seen, but in solid fog"
    R[k][0] += 1; R[k][1] += tr; rows.append((k, tr, m[1], m[2], "lv" + m[3], "cells " + m[5], "occ " + m[6], "blend " + m[7], "near %.1f m" % (min(z) / 1000), "half %.1f %.1f %.1f" % tuple(hh / 1000)))
for k, n in sorted(R.items(), key=lambda q: -q[1][1]): print("%-44s %3d pieces %5d tris (whole pieces)" % (k, *n))
for r in sorted(rows, key=lambda r: (r[0], -r[1]))[:int(sys.argv[3]) if len(sys.argv) > 3 else 60]: print(" ", *r)
