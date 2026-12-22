#!/usr/bin/env python3
"""Was anything visible hidden? usage: occl_verify.py LOG   (LOG: a run with trisdump.txt "FRAME STEP", e.g. device/walk.sh)

For every dump: rays from the logged camera into the whole r101 model (every triangle, none left out). What a ray meets first is visible, so
its point must not lie only inside boxes the game hid (`thide`, `tcell ... H`). Characters and objects (`tchar HIDDEN`): no clear line of sight to the middle
part of their box. Cutout triangles (fences, leaves) count as seen but do not block."""
import os, re, sys
import numpy as np
from scipy.spatial import cKDTree
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../.."); sys.path.insert(0, R + "/port/tools")
import json, pvs, viewpaths
data = pvs.room_data("r101"); T, C, N = [], [], []
for w in data["works"]:
    if w["binofs"] is None: continue
    key = viewpaths.NAMES.get((w["id"], w["binofs"])); root = key and next((r for r in pvs.MESH_ROOTS if os.path.isfile(os.path.join(r, "meshes", key[0] + ".json"))), None)
    if not root: continue
    mesh = json.load(open(os.path.join(root, "meshes", key[0] + ".json"))); M = pvs.rot(w["ang"]) * np.array(w["scale"])[None, :]; O = np.array(w["pos"]); cut = viewpaths.CUTOUT.get(key[0], [])
    for n, p in enumerate(mesh["parts"]):
        t = (np.array(p["pos"], float).reshape(-1, 3) @ M.T + O)[np.array(p["idx"], int).reshape(-1, 3)]
        if not len(t): continue
        see = bool((n < len(cut) and cut[n] > .02) or (p.get("texture") and pvs.transparent(root, p["texture"])))
        T.append(t); C.append(np.full(len(t), see)); N.append(np.full(len(t), len(N)));
        N[-1] = np.array(["%s part %d" % (key[0], n)] * len(t))
T, C, N = np.concatenate(T), np.concatenate(C), np.concatenate(N)
W, H, ty = 96, 54, .6062 / 1.3; tx = ty * 480 / 272
def first(e, d, idx, tmax=np.inf):
    t = T[idx]; a_, b_, s = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0], e - t[:, 0]; h = np.cross(d, b_); a = (a_ * h).sum(1); ok = abs(a) > 1e-6; g = np.where(ok, 1 / np.where(ok, a, 1), 0)
    u = g * (s * h).sum(1); q = np.cross(s, a_); v = g * (q @ d); k = g * (b_ * q).sum(1); m = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (k > 150) & (k < tmax); return k, m
dumps, cur = [], None
for l in open(sys.argv[1], errors="replace"):
    if l.startswith("tcam"): v = [float(q) for q in l.replace("fwd", "").split()[1:7]]; cur = {"e": np.array(v[:3]), "f": np.array(v[3:]), "hid": [], "drawn": [], "ch": []}; dumps.append(cur); continue
    if cur is None: early = l; continue
    m = re.match(r"(thide|tcell \w+ \d+ \d+ \w|tpart .*?) (?:tris \d+ )?c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)", l)
    if m:
        v = [float(q) for q in m.groups()[1:]]; b = v[:3], v[3:]
        if m[1] == "thide" or m[1].endswith(" H"): cur["hid"].append(b)
        elif m[1].endswith((" C", " I")) or (m[1].startswith("tpart") and re.search(r"cells [01] ", l)) or (m[1].startswith("tpart") and " lv 0 " not in l): cur["drawn"].append(b)
        continue
    m = re.match(r"tchar (\w+) kind (\d+) bones (\d+) c (\S+) (\S+) (\S+) h (\S+) (\S+) (\S+)", l)
    if m: cur["ch"].append((m[1], int(m[2]), int(m[3]), np.array([float(q) for q in m.groups()[3:6]]), np.array([float(q) for q in m.groups()[6:]])))
bad = 0; cen = T.mean(1); rad = np.linalg.norm(T - cen[:, None], axis=2).max(1)
for n, d in enumerate(dumps):
    e, f = d["e"], d["f"] / np.linalg.norm(d["f"]); x = np.cross(f, (0, 1, 0)); x /= np.linalg.norm(x); y = np.cross(x, f)
    c = cen - e; z = c @ f; nx, ny = np.hypot(1, tx), np.hypot(1, ty)
    idx = np.where((z > -rad) & (z < 17500 + rad) & (abs(c @ x) - z * tx < rad * nx) & (abs(c @ y) - z * ty < rad * ny))[0]
    hid = np.array(d["hid"]).reshape(-1, 2, 3); dr = np.array(d["drawn"]).reshape(-1, 2, 3); wrong = {}; rays = 0
    for j in range(H):
        for i in range(W):
            r = f + x * (i + .5 - W / 2) / (W / 2) * tx - y * (j + .5 - H / 2) / (H / 2) * ty
            k, m = first(e, r, idx);
            if not m.any(): continue
            op = m & ~C[idx]; end = k[op].min() if op.any() else np.inf
            for q in np.where(m & (k <= end) & (k < 17500))[0]:
                p = e + r * k[q]; rays += 1
                if len(hid) and (abs(p - hid[:, 0]) <= hid[:, 1] + 5).all(1).any() and not (len(dr) and (abs(p - dr[:, 0]) <= dr[:, 1] + 60).all(1).any()): wrong[N[idx[q]]] = wrong.get(N[idx[q]], 0) + 1
    ch = []
    for how, kind, bones, cc, hh in d["ch"]:
        if how != "HIDDEN" or (cc - e) @ f > 17500: continue
        seen = 0; s = np.maximum(hh - 200, 50) * .6; near = np.where(~C)[0]
        for o in np.ndindex(3, 3, 3):
            p = cc + s * (np.array(o) - 1) - e; zz = p @ f
            if zz < 200 or abs(p @ x / zz) > tx or abs(p @ y / zz) > ty: continue
            seen += not first(e, p / zz, near, zz - 60)[1].any()
        if seen: ch.append("%s at %.0f m: %d of 27 points in sight" % ("character" if bones else "object", np.linalg.norm(cc - e) / 1000, seen))
    px = sum(wrong.values()); bad += bool(ch) + (px > 0)
    print("stop %2d eye %6.0f %5.0f %6.0f | %4d surfaces seen, hidden boxes %3d, drawn %3d | wrongly hidden: %d%s%s" % (n, *e, rays, len(hid), len(dr), px, " " + str(sorted(wrong.items(), key=lambda q: -q[1])[:3]) if px else "", " | " + "; ".join(ch) if ch else ""))
print("stops with a fault:", bad)
