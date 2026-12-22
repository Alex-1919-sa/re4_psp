#!/usr/bin/env python3
"""Do the occluders face the way the game draws them? usage: occl_sides.py LOG   (LOG: a walk with trisdump.txt)
sign = side of the first triangle a ray meets; what the player sees must have one and the same sign."""
import re, struct, sys, os, json
import numpy as np
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../.."); sys.path.insert(0, R + "/port/tools")
import pvs
data = pvs.room_data("r101"); pvs.MIN_AREA = 1.0; A = pvs.occluders(data)[0].astype(float)
b = open(R + "/build/disc_r2/occl/r101.occ", "rb").read(); _, nv, nc = struct.unpack_from("<3I", b, 0); org = np.array(struct.unpack_from("<3f", b, 12)); sc = struct.unpack_from("<f", b, 24)[0]
O = (np.frombuffer(b, np.int16, nv * 4, 32 + 24 * nc).reshape(-1, 4)[:, 1:] * sc + org).reshape(-1, 3, 3)
def hit(e, d, t):
    e1, e2, s = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0], e - t[:, 0]; h = np.cross(d, e2); a = (e1 * h).sum(1); ok = abs(a) > 1e-6; g = np.where(ok, 1 / np.where(ok, a, 1), 0)
    u = g * (s * h).sum(1); q = np.cross(s, e1); v = g * (q @ d); k = np.where(ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (g * (e2 * q).sum(1) > 150), g * (e2 * q).sum(1), 1e9); i = k.argmin(); return k[i], int(a[i] > 0)
C = [("house, all of it seen", np.array([-7174., 1765, -12823]), np.array([.461, -.155, .874]))]
for l in open(sys.argv[1], errors="replace"):
    if l.startswith("tcam"): v = [float(q) for q in l.replace("fwd", "").split()[1:7]]; C.append(("stop %d" % (len(C) - 1), np.array(v[:3]), np.array(v[3:])))
for name, e, f in C:
    f = f / np.linalg.norm(f); x = np.cross(f, (0, 1, 0)); x /= np.linalg.norm(x); y = np.cross(x, f); ty = .6062 / 1.3; tx = ty * 480 / 272; c = [[0, 0], [0, 0]]
    for X in range(12, 480, 34):
        for Y in range(12, 272, 34):
            d = f + x * ((X - 240) / 240 * tx) - y * ((Y - 136) / 136 * ty)
            for n, t in enumerate((A, O)):
                k, s = hit(e, d, t)
                if k < 1e8: c[n][s] += 1
    print("%-22s room: %3d / %3d | occluders: %3d / %3d   (sign - / +)" % (name, *c[0], *c[1]))
up = np.cross(O[:, 1] - O[:, 0], O[:, 2] - O[:, 0]); fl = (abs(up[:, 1]) > .9 * np.linalg.norm(up, axis=1)) & (O[:, :, 1].max(1) < -250) & (O[:, :, 1].min(1) > -400)
print("collision floor: %d triangles, %d with the normal up" % (fl.sum(), (up[fl, 1] > 0).sum()))
