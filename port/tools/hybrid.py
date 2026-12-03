#!/usr/bin/env python3
"""Hybrid far level (2026-11-21, user: "merge a trunk mesh with billboard branches"; prototype, meshview only so far).

Edge-collapse decimation cannot thin a twiggy tree: removing a twig shortens it (r103 #59 keeps 553 triangles even at
8 px of error). But most of those triangles are twigs thinner than a pixel at the far switch distance. So:
  thick (local thickness >= THIN_PX at the switch depth): kept as mesh, decimated with gemodel._decimate(hmax);
  thin: baked into one billboard per view direction (the LOD tool's billboards.build on the thin triangles only).
Local thickness of a triangle: a ray from its centroid along the inward normal to the first other triangle (the far
wall of the branch); no hit (open sheets, cards) counts as thick, so walls and foliage cards stay mesh."""
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
THIN_PX = 2.0          # thinner than this many pixels at the switch depth -> billboard
LOD_DIST = 8000.0      # mm, the far switch (gemodel.LOD_DIST, nr.h dl_lod_dist)
MIN_THIN = 0.25        # a crown only when at least this share of the triangles (and MIN_TRIS of them) are thin
MIN_TRIS = 100


def thickness(P, idx):
    """P (n, 3) float positions, idx triangle list -> local thickness per triangle (inf: no wall behind it)"""
    T = P[np.asarray(idx, dtype=np.int64).reshape(-1, 3)]
    a, b, c = T[:, 0], T[:, 1], T[:, 2]
    e1, e2 = b - a, c - a
    n = np.cross(e1, e2)
    ln = np.linalg.norm(n, axis=1, keepdims=True)
    n = n / np.maximum(ln, 1e-12)
    cen = T.mean(1)
    eps = 1e-3 * float(np.abs(P).max() or 1)
    th = np.full(len(T), np.inf)
    for i in range(len(T)):
        if ln[i, 0] < 1e-12:
            continue
        o, d = cen[i] - n[i] * eps, -n[i]
        pv = np.cross(d, e2)
        det = (e1 * pv).sum(1)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
        tv = o - a
        u = (tv * pv).sum(1) * inv
        qv = np.cross(tv, e1)
        v = (d * qv).sum(1) * inv
        t = (e2 * qv).sum(1) * inv
        hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0)
        hit[i] = False
        if hit.any():
            th[i] = t[hit].min()
    return th


def thin_mask(P, idx, dist, px_per_unit=235.0):
    """triangles thinner than THIN_PX pixels at view depth dist (P and dist in the same units)"""
    return thickness(P, idx) < THIN_PX * dist / px_per_unit


def crown(model, thin, views, size_mm, centre, cell=64, tex_root=None):
    """model: the LOD tool mesh JSON (dict); thin: per part a bool array over its triangles -> billboard blob (bbbake.pack)
    of the thin triangles only, or None"""
    lod = os.path.join(ROOT, "..", "LOD-tool")
    sys.path.insert(0, os.path.join(lod, "lod"))
    sys.path.insert(0, HERE)
    os.environ.setdefault("LOD_LIB", os.path.join(ROOT, "build", "bin", "liblod.dylib"))
    import billboards
    import bbbake
    sub = dict(model, parts=[])
    for p, m in zip(model["parts"], thin):
        ix = np.asarray(p["idx"], dtype=np.int64).reshape(-1, 3)[np.asarray(m, bool)]
        sub["parts"].append(dict(p, idx=ix.reshape(-1).tolist()))
    if not any(p["idx"] for p in sub["parts"]):
        return None
    res, atlas = billboards.build(sub, views, merge_deg=15.0, cell=cell, tex_root=tex_root or lod)
    return bbbake.pack(res, atlas, float(size_mm), centre)


def thin_parts(model):
    """the LOD tool mesh JSON (mm) -> per part the thin mask at LOD_DIST, or None when the model is not twiggy enough"""
    th = [thin_mask(np.asarray(p["pos"], dtype=np.float64).reshape(-1, 3), p["idx"], LOD_DIST) if p["idx"] else np.zeros(0, bool)
          for p in model["parts"]]
    n, t = sum(len(m) for m in th), sum(int(m.sum()) for m in th)
    return th if t >= MIN_TRIS and t >= MIN_THIN * n else None
