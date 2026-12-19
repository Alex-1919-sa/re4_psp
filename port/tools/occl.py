#!/usr/bin/env python3
"""Runtime occluders (2026-11-20): per room the big opaque triangles of the placed models -> disc/occl/rNNN.occ.
port/glue/occl.c draws them on the GE each frame from the predicted next camera (fog-encoded depth, 128 x 64) and
skips characters behind them.

usage: occl.py ROOM [ROOM...] [--disc DIR] [--min-area M2]     e.g. occl.py r101     (default disc: build/disc_act)

Ground: the scenario collision's floor triangles, GROUND_DROP lower. Occluders as pvs.occluders(): the room's SMD works with the LOD tool's mesh export, cutout parts (colour + mask pair,
alpha tested) left out except their floor triangles (blended ground layers), parts with transparent texels left out, triangles under MIN_AREA dropped (both conservative: less
occlusion). Vertices welded on a QUANT mm grid, so the file stays small.

File (little-endian): u32 'OCC1', u32 nv, u32 ni, f32 origin[3], f32 scale (mm per unit), f32 far (mm, fog end);
vertices[nv] {u16 colour 0 (5650 black), s16 x, y, z}: world = origin + v * scale; u16 idx[ni]."""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pvs  # noqa: E402
import viewpaths  # noqa: E402

MIN_AREA = 1.0e6        # mm^2 (1 m^2): 5.4k triangles in r101
QUANT = 4.0             # mm: weld grid (and the s16 step when the room fits)
GROUND_DROP = 300.0     # mm: the collision floor is drawn this much lower (ramps over stairs, ground bumps: conservative)
FAR = 64000.0           # mm: fog end at most (depth step far / 255 = 25 cm; past it the map says "no occluder")


def export(room, disc, min_area):
    data = pvs.room_data(room)
    if not data:
        return "occl: %s: no data" % room
    pvs.MIN_AREA = min_area
    tris, used, skipped = pvs.occluders(data)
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
    p = tris.reshape(-1, 3).astype(np.float64)
    lo, hi = p.min(0), p.max(0)
    origin = (lo + hi) / 2
    scale = max(QUANT, float((hi - lo).max()) / 2 / 32000)
    q = np.round((p - origin) / scale).astype(np.int32)
    uq, inv = np.unique(q, axis=0, return_inverse=True)
    idx = inv.reshape(-1, 3)
    idx = idx[(idx[:, 0] != idx[:, 1]) & (idx[:, 1] != idx[:, 2]) & (idx[:, 0] != idx[:, 2])]   # welded to a line
    if len(uq) > 0xFFFF:
        return "occl: %s: %d vertices, more than 16-bit indices reach" % (room, len(uq))
    far = min(FAR, float(np.linalg.norm(hi - lo)))   # fog end (depth resolution far / 255)
    o = struct.pack("<4I", 0x3143434F, len(uq), idx.size, 0)[:12]
    o += struct.pack("<5f", origin[0], origin[1], origin[2], scale, far)
    v = np.zeros((len(uq), 4), np.int16)
    v[:, 1:] = uq
    o += v.tobytes() + idx.astype(np.uint16).tobytes()
    d = os.path.join(disc, "occl")
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, room + ".occ"), "wb").write(o)
    return "occl: %s: %d tris (%d collision floor), %d verts (%d parts, %d cutout / transparent left out), scale %.1f mm, far %.0f m, %d KB" % (
        room, len(idx), len(ground), len(uq), used, skipped, scale, far / 1000, len(o) // 1024)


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
