#!/usr/bin/env python3
"""Runtime occluders (2026-11-20): per room the big opaque triangles of the placed models -> disc/occl/rNNN.occ.
port/glue/occl.c draws them on the GE each frame from the predicted next camera (fog-encoded depth, 128 x 64) and
skips characters behind them.

usage: occl.py ROOM [ROOM...] [--disc DIR] [--min-area M2]     e.g. occl.py r101     (default disc: build/disc_act)

Ground: the scenario collision's floor triangles, GROUND_DROP lower. Occluders as pvs.occluders(): the room's SMD works with the LOD tool's mesh export, cutout parts (colour + mask pair,
alpha tested) left out except their floor triangles (blended ground layers), parts with transparent texels left out (conservative: less occlusion). PS2 walls are cut into small triangles, so the size is
judged by surface (2026-12-22; single triangles under 1 m2 were dropped before and whole walls with them): each part is
simplified (HMAX), triangles that share an edge and a direction form a patch, patches under MIN_AREA are dropped. Vertices welded on a QUANT mm grid, so the file stays small.

Triangles more than SKY above the highest walkable floor are dropped, the rest is sorted into chunks of up to CHUNK
triangles the runtime can skip when they are off screen. Unindexed: the GE reads a sequential vertex ~5 x faster than an
indexed one from main RAM (docs/performance.md, December 19).

File (little-endian): u32 'OCC2', u32 nv, u32 nchunks, f32 origin[3], f32 scale (mm per unit), f32 far (mm, fog end);
chunks[nchunks] {f32 centre[3], f32 radius (mm, world), u32 first vertex, u32 vertex count};
vertices[nv] {u16 colour 0 (5650 black), s16 x, y, z}: world = origin + v * scale, three a triangle."""
import os
import struct
import sys

import numpy as np
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gemodel  # noqa: E402
import pvs  # noqa: E402
import viewpaths  # noqa: E402

MIN_AREA = 2.0e6        # mm^2: smallest flat patch kept
HMAX = 60               # mm: how far the simplified surface may leave the original
FLAT = 0.97             # cosine: neighbours within it belong to one patch
QUANT = 4.0             # mm: weld grid (and the s16 step when the room fits)
GROUND_DROP = 300.0     # mm: the collision floor is drawn this much lower (ramps over stairs, ground bumps: conservative)
CHUNK = 48              # triangles
SKY = 15000.0           # mm
FAR = 24000.0           # mm: depth range (step far / 255); scenery ends in fog at 18 m (gx fog far), past FAR = "no occluder"
EDGE = 4000.0           # mm: longer triangle edges are halved. The GE clips at the near plane but drops a triangle whose clipped corner is
                        # past 2048 pixels (7.7 m sideways at 200 mm): with 4 m edges a triangle in view cannot reach that
EDGE_FAR = 16000.0      # mm: the same for triangles more than REACH from the walkable floor
REACH = 6000.0          # mm: the camera stays this near to the walkable floor


def simplified(tris):
    """one part: welded on a 1 mm grid, flat areas folded together"""
    uq, inv = np.unique(np.round(tris.reshape(-1, 3)).astype(int), axis=0, return_inverse=True)
    t = inv.reshape(-1, 3)
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    if len(t) > 2:
        pos = [tuple(int(c) for c in p) for p in uq]
        idx = [int(i) for i in t.reshape(-1)]
        t = np.array(gemodel._decimate(idx, pos, list(range(len(pos))), [0] * len(pos), 0.001, hmax=float(HMAX), comp=0), int).reshape(-1, 3)
    return uq[t].astype(np.float64)


def patches(tris, min_area):
    """the triangles of flat patches of min_area or more"""
    cr = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    ln = np.linalg.norm(cr, axis=1)
    tris, cr, ln = tris[ln > 1.0], cr[ln > 1.0], ln[ln > 1.0]
    nrm = cr / ln[:, None]
    parent = list(range(len(tris)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    edges = {}
    for i, q in enumerate(np.round(tris / 8).astype(int)):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            edges.setdefault(tuple(sorted((tuple(q[a]), tuple(q[b])))), []).append(i)
    for same in edges.values():
        for j in same[1:]:
            if abs(nrm[same[0]] @ nrm[j]) > FLAT:
                parent[find(j)] = find(same[0])
    root = np.array([find(i) for i in range(len(tris))], int)
    return tris[np.bincount(root, ln / 2, len(tris))[root] >= min_area] if len(tris) else tris


def export(room, disc, min_area):
    data = pvs.room_data(room)
    if not data:
        return "occl: %s: no data" % room
    pvs.MIN_AREA = 1.0
    parts, used, skipped = pvs.occluders(data, parts=True)
    tris = [simplified(t) for t in parts]
    tris = patches(np.concatenate(tris), min_area) if tris else np.zeros((0, 3, 3))
    ground = []      # the scenario collision's floor: the ground in a few big triangles (render terrain is fine meshes)
    for verts, polys in data["sat"]:
        for a, b, c, n in polys:
            t = np.array((verts[a], verts[b], verts[c]), np.float32)
            if n[1] > viewpaths.FLOOR_NY and (t.max(0) - t.min(0))[[0, 2]].max() <= viewpaths.MAX_TRI:
                t[:, 1] -= GROUND_DROP
                ground.append(t)
    if ground:
        tris = np.concatenate([tris.reshape(-1, 3, 3), np.array(ground)])
    if not len(tris):
        return "occl: %s: no occluders" % room
    if ground:
        tris = tris[tris[:, :, 1].min(1) < np.array(ground)[:, :, 1].max() + SKY]
    g = np.arange(5) / 4                # sample points of a floor triangle (barycentric)
    w = np.array([(a, b, 1 - a - b) for a in g for b in g if a + b <= 1])
    # distance to the walkable floor: past FAR of every camera nothing is drawn
    floor = np.concatenate([(t[None] * w[:, :, None]).sum(1) for t in np.array(ground)]) if ground else None
    tree = cKDTree(floor) if ground else None

    def away(t):
        c = t.mean(1)
        return tree.query(c)[0] - np.linalg.norm(t - c[:, None], axis=2).max(1) if ground else np.zeros(len(t))
    tris = tris[away(tris) < FAR + REACH]
    while True:                         # halve the longest edge
        e = np.linalg.norm(tris - np.roll(tris, -1, 1), axis=2)
        long = e.max(1) > np.where(away(tris) < REACH, EDGE, EDGE_FAR)
        if not long.any():
            break
        t = tris[long]
        k = e[long].argmax(1)
        n = np.arange(len(t))
        a, b, c = t[n, k], t[n, (k + 1) % 3], t[n, (k + 2) % 3]
        m = (a + b) / 2
        tris = np.concatenate([tris[~long], np.stack([a, m, c], 1), np.stack([m, b, c], 1)])
    p = tris.reshape(-1, 3).astype(np.float64)
    lo, hi = p.min(0), p.max(0)
    origin = (lo + hi) / 2
    scale = max(QUANT, float((hi - lo).max()) / 2 / 32000)
    q = np.round((p - origin) / scale).astype(np.int32)
    uq, inv = np.unique(q, axis=0, return_inverse=True)
    idx = inv.reshape(-1, 3)
    idx = idx[(idx[:, 0] != idx[:, 1]) & (idx[:, 1] != idx[:, 2]) & (idx[:, 0] != idx[:, 2])]   # welded to a line
    far = min(FAR, float(np.linalg.norm(hi - lo)))   # fog end (depth resolution far / 255)
    tq = uq[idx]                        # (n, 3, 3)
    runs = []

    def split(sel):
        if len(sel) <= CHUNK:
            runs.append(sel)
            return
        c = tq[sel].mean(1)
        order = sel[np.argsort(c[:, np.ptp(c, axis=0).argmax()], kind="stable")]
        split(order[:len(order) // 2])
        split(order[len(order) // 2:])
    split(np.arange(len(tq)))
    table, first = b"", 0
    for r in runs:
        w = tq[r].reshape(-1, 3) * scale + origin
        c = (w.min(0) + w.max(0)) / 2
        table += struct.pack("<4f2I", *c, float(np.linalg.norm(w - c, axis=1).max()) + scale, first, 3 * len(r))
        first += 3 * len(r)
    o = struct.pack("<3I5f", 0x3243434F, first, len(runs), *origin, scale, far) + table
    v = np.zeros((first, 4), np.int16)
    v[:, 1:] = tq[np.concatenate(runs)].reshape(-1, 3)
    o += v.tobytes()
    d = os.path.join(disc, "occl")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, room + ".occ"), "wb").write(o)
    return "occl: %s: %d tris (%d collision floor), %d chunks (%d parts, %d cutout / transparent left out), scale %.1f mm, far %.0f m, %d KB" % (
        room, len(idx), len(ground), len(runs), used, skipped, scale, far / 1000, len(o) // 1024)


def main():
    args = sys.argv[1:]
    disc = os.path.join(pvs.ROOT, "build", "disc_act")
    min_area = MIN_AREA
    if "--disc" in args:
        i = args.index("--disc")
        disc = args[i + 1]
        del args[i:i + 2]
    if "--min-area" in args:
        i = args.index("--min-area")
        min_area = float(args[i + 1]) * 1e6
        del args[i:i + 2]
    if not args:
        print(__doc__)
        return 1
    for r in args:
        print(export(r, disc, min_area), flush=True)


if __name__ == "__main__":
    sys.exit(main())
