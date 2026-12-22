#!/usr/bin/env python3
"""Occlusion bake (2026-11-20): per room, which floor columns can be seen from which camera cell -> disc/pvs/rNNN.pvs.

usage: pvs.py ROOM [ROOM...] [--disc DIR]     e.g. pvs.py r101     (default disc: build/disc_act)

1. Occluders: the room's placed models (SMD works, viewpaths.load) with the mesh export of lod_export.py (meshes/NAME.json),
   placed by pos * Rz Ry Rx (low_RotMatrix) * scale. Parts whose texture has transparent texels (foliage, fences,
   cards) are left out; triangles under MIN_AREA too (both only make the bake see more: conservative).
2. Targets: COL x COL floor columns (the scenario collision's walkable cells, viewpaths.floor_graph), from the lowest
   floor - 500 mm to the highest + 2500 mm: where a character stands.
3. Camera cells: the same grid, the floor columns and their 8 neighbours; samples on a 3 x 3 grid in the cell at
   each floor level + CAM_H. pvsrast.c renders the occluders into a cube map per sample and marks every target
   whose box can show a pixel (pvsrast.c says why that is conservative).
The runtime (port/glue/pvs.c) skips a character only when the camera is inside a baked cell, within its camera
height range, and every column under the character's box is a target the cell does not see.

File (little-endian): u32 'PVS1', u16 nx, u16 nz, f32 x0, f32 z0, f32 cell, u16 nbits, u16 nsets, u32 0, u32 0;
cells[nz][nx] {s16 bit (-1: not a target), s16 set (-1: camera cell not baked), f32 ymin, ymax (target band),
f32 cy0, cy1 (camera heights the bake covers)}; sets[nsets][(nbits + 31) / 32] u32 (bit b: target b visible)."""
import json
import math
import os
import pickle
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
import viewpaths  # noqa: E402

MESH_ROOTS = (os.path.join(ROOT, "build", "lod_ps2"),)   # PS2 mesh export (lod_export.py ps2; 2026-12-17)
COL = 4000.0            # mm: target column and camera cell size
CAM_H = (700.0, 1700.0, 2700.0)   # mm above the floor: baked camera heights (runtime range: first - 200 .. last + 200)
BAND = (-500.0, 2500.0)  # mm: target column height around its floors
MIN_AREA = 1.0e5        # mm^2: smaller occluder triangles are dropped
RES = 256               # cube face resolution
CUT_FRAC = 0.02        # a cutout part whose alpha test cuts more of its mask than this is not an occluder
ALPHA_FRAC = 0.01       # a part with more transparent texels than this is not an occluder
BIN = os.path.join(ROOT, "build", "bin", "pvsrast")


def rast_bin():
    src = os.path.join(HERE, "pvsrast.c")
    if not os.path.isfile(BIN) or os.path.getmtime(BIN) < os.path.getmtime(src):
        os.makedirs(os.path.dirname(BIN), exist_ok=True)
        subprocess.check_call(["cc", "-O3", "-o", BIN, src, "-lpthread", "-lm"])
    return BIN


_alpha = {}


def transparent(root, tex):
    p = os.path.join(root, tex)
    if p not in _alpha:
        _alpha[p] = False
        if os.path.isfile(p):
            import billboards
            w, h, data = billboards.png_rgba(p)
            a = np.frombuffer(bytes(data), np.uint8).reshape(-1, 4)[:, 3]
            _alpha[p] = (a < 128).mean() > ALPHA_FRAC
    return _alpha[p]


def rot(ang):
    """low_RotMatrix: Rz * Ry * Rx"""
    sx, cx = math.sin(ang[0]), math.cos(ang[0])
    sy, cy = math.sin(ang[1]), math.cos(ang[1])
    sz, cz = math.sin(ang[2]), math.cos(ang[2])
    return np.array([[cz * cy, cz * sx * sy - sz * cx, cz * cx * sy + sz * sx],
                     [sz * cy, sz * sx * sy + cz * cx, sz * cx * sy - cz * sx],
                     [-sy, cy * sx, cy * cx]])


def occluders(data, parts=False):
    tris, used, skipped = [], 0, 0
    for w in data["works"]:
        if w["binofs"] is None:
            continue
        key = viewpaths.NAMES.get((w["id"], w["binofs"]))
        if not key:
            continue
        root = next((r for r in MESH_ROOTS if os.path.isfile(os.path.join(r, "meshes", key[0] + ".json"))), None)
        if not root:
            continue
        mesh = json.load(open(os.path.join(root, "meshes", key[0] + ".json")))
        M = rot(w["ang"]) * np.array(w["scale"])[None, :]
        T = np.array(w["pos"])
        cut = viewpaths.CUTOUT.get(key[0], [])
        for n, p in enumerate(mesh["parts"]):
            masked = n < len(cut) and cut[n] > CUT_FRAC
            if p.get("texture") and transparent(root, p["texture"]):
                skipped += 1
                continue
            pos = np.array(p["pos"], float).reshape(-1, 3) @ M.T + T
            idx = np.array(p["idx"], int).reshape(-1, 3)
            t = pos[idx]                         # (n, 3, 3)
            cr = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            area = 0.5 * np.linalg.norm(cr, axis=1)
            keep = area >= MIN_AREA
            if masked:   # ground layers blend through their masks over each other: keep only their floor triangles
                # shortcut: assumes every masked floor has another layer (or nothing a character could stand in) below
                # its holes; a see-through grate over a lower floor would hide that floor wrongly. Upgrade: union the layers.
                keep &= np.abs(cr[:, 1]) > 0.7 * 2 * area
                if not keep.any():
                    skipped += 1
                    continue
            tris.append(t[keep])
            used += 1
    if parts:      # occl.py: one array a part
        return tris, used, skipped
    t = np.concatenate(tris) if tris else np.zeros((0, 3, 3))
    return t.astype(np.float32), used, skipped


def columns(data):
    nodes, _adj, _tris = viewpaths.floor_graph(data["sat"])
    cols = {}
    for x, y, z in nodes:
        c = (math.floor(x / COL), math.floor(z / COL))
        cols.setdefault(c, []).append(y)
    return cols


def room_data(room):
    """the room's .das data (viewpaths.load, cached in build/pvs_cache) or None; fills viewpaths.NAMES / CUTOUT"""
    viewpaths.ROOMDATA.clear(); viewpaths.NAMES.clear(); viewpaths.COUNT.clear(); viewpaths.CUTOUT.clear(); viewpaths.CUTSRC.clear()
    cache = os.path.join(ROOT, "build", "pvs_cache", room + ".pkl")   # the room's conversion (minutes) once
    if os.path.isfile(cache):
        data, names, cut = pickle.load(open(cache, "rb"))
        viewpaths.NAMES.update(names)
        viewpaths.CUTOUT.update(cut)
    else:
        out = sys.stdout
        sys.stdout = open(os.devnull, "w")
        try:
            viewpaths.load([room])
            viewpaths.cut_fractions()
        finally:
            sys.stdout.close()
            sys.stdout = out
        data = next((v for k, v in viewpaths.ROOMDATA.items() if k.endswith(room + ".das")), None)
        if data:
            os.makedirs(os.path.dirname(cache), exist_ok=True)
            pickle.dump((data, dict(viewpaths.NAMES), dict(viewpaths.CUTOUT)), open(cache, "wb"))
    return data


def bake(room, disc):
    data = room_data(room)
    if not data:
        return "pvs: %s: no data" % room
    tris, used, skipped = occluders(data)
    cols = columns(data)
    if not cols:
        return "pvs: %s: no floor" % room
    ci = sorted(cols)
    i0, i1 = min(c[0] for c in ci) - 1, max(c[0] for c in ci) + 1
    k0, k1 = min(c[1] for c in ci) - 1, max(c[1] for c in ci) + 1
    nx, nz = i1 - i0 + 1, k1 - k0 + 1
    bit = {c: n for n, c in enumerate(ci)}
    band = {c: (min(cols[c]) + BAND[0], max(cols[c]) + BAND[1]) for c in ci}
    boxes = [(c[0] * COL, band[c][0], c[1] * COL, (c[0] + 1) * COL, band[c][1], (c[1] + 1) * COL) for c in ci]
    views, vrange = [], {}
    for i in range(i0, i1 + 1):
        for k in range(k0, k1 + 1):
            near = [cols[(i + a, k + b)] for a in (-1, 0, 1) for b in (-1, 0, 1) if (i + a, k + b) in cols]
            if not near:
                continue
            ys = cols.get((i, k)) or [y for n in near for y in n]
            lv = [min(ys), max(ys)] if max(ys) - min(ys) > 300 else [min(ys)]   # sloped or two floors: both ends
            samp = [((i + fx) * COL, y + h, (k + fz) * COL) for fx in (0.1, 0.5, 0.9) for fz in (0.1, 0.5, 0.9) for y in lv for h in CAM_H]
            vrange[(i, k)] = (len(views), min(ys) + CAM_H[0] - 200, max(ys) + CAM_H[-1] + 200)
            views.append(samp)
    tmp = os.path.join(ROOT, "build", "pvs_tmp_%s" % room)
    with open(tmp + ".in", "wb") as f:
        f.write(struct.pack("<4I", 0x31525650, RES, len(tris), 0)[:12])
        f.write(tris.reshape(-1).tobytes())
        f.write(struct.pack("<I", len(boxes)))
        f.write(np.array(boxes, np.float32).reshape(-1).tobytes())
        f.write(struct.pack("<I", len(views)))
        for s in views:
            f.write(struct.pack("<I", len(s)))
            f.write(np.array(s, np.float32).reshape(-1).tobytes())
    subprocess.check_call([rast_bin(), tmp + ".in", tmp + ".out"])
    nb = (len(boxes) + 7) // 8
    raw = open(tmp + ".out", "rb").read()
    os.remove(tmp + ".in")
    os.remove(tmp + ".out")
    words = (len(boxes) + 31) // 32
    sets, setno, vis = [], {}, []
    for v in range(len(views)):
        b = raw[v * nb:(v + 1) * nb] + b"\0" * (words * 4 - nb)
        vis.append(bin(int.from_bytes(raw[v * nb:(v + 1) * nb], "little")).count("1"))
        if b not in setno:
            setno[b] = len(sets)
            sets.append(b)
        views[v] = setno[b]
    if len(sets) > 0x7FFF or len(boxes) > 0x7FFF:
        return "pvs: %s: too many sets / targets" % room
    o = struct.pack("<IHHfffHHII", 0x31535650, nx, nz, i0 * COL, k0 * COL, COL, len(boxes), len(sets), 0, 0)
    for k in range(k0, k1 + 1):
        for i in range(i0, i1 + 1):
            c = (i, k)
            b = bit.get(c, -1)
            y0, y1 = band.get(c, (0.0, 0.0))
            vr = vrange.get(c)
            o += struct.pack("<hhffff", b, views[vr[0]] if vr else -1, y0, y1, vr[1] if vr else 0.0, vr[2] if vr else 0.0)
    o += b"".join(sets)
    d = os.path.join(disc, "pvs")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, room + ".pvs"), "w+b").write(o)
    return "pvs: %s: %d occluder tris (%d parts, %d transparent left out), %d targets, %d camera cells, %d sets, %d KB, targets seen per cell avg %.0f%%" % (
        room, len(tris), used, skipped, len(boxes), len(views), len(sets), len(o) // 1024, 100.0 * sum(vis) / max(1, len(vis) * len(boxes)))


def main():
    args = sys.argv[1:]
    disc = os.path.join(ROOT, "build", "disc_act")
    if "--disc" in args:
        i = args.index("--disc")
        disc = args[i + 1]
        del args[i:i + 2]
    if not args:
        print(__doc__)
        return 1
    for r in args:
        print(bake(r, disc), flush=True)


if __name__ == "__main__":
    sys.exit(main())
