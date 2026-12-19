#!/usr/bin/env python3
"""Host checks of the billboard blobs (bbbake.py -> build/billboards/K2.bin) against what gx/billboards.inl nr_billboard_* reads (2026-11-21).

Per blob: magic, the size nr_bb_load requires, view directions unit length, each view's quad a planar fan of 4 corners
around the model centre no bigger than the model (size_mm), UVs inside the atlas, CLUT colour 0 transparent.
Plus the GE scaling identity nr_bb_load relies on: float corner x 2^frac / 32768, through GU_MODEL = M x 32768 / 2^frac
(dl_matrices), lands where M puts the corner in model mm. Exit 1 on any failure.

usage: check_billboards.py [DIR]      (default build/billboards)"""
import glob
import os
import struct
import sys

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))


def bb_voff(n):                          # gx/billboards.inl billboard_vertex_offset
    return 32 + ((12 * n + 15) & ~15)


def check(b):
    """list of problems of one blob"""
    bad = []
    magic, n, w, h, _, size = struct.unpack_from("<IHHHHf", b)
    centre = np.array(struct.unpack_from("<3f", b, 16))
    if magic != 0x31444242:
        return ["magic %08x" % magic]
    need = bb_voff(n) + 80 * n + 64 + w * h // 2          # nr_bb_load's size test
    if not n or len(b) < need:
        return ["n %d size %d < %d" % (n, len(b), need)]
    if not (size > 0 and np.isfinite(size)):
        bad.append("size_mm %r" % size)
    dirs = np.frombuffer(b, "<f4", 3 * n, 32).reshape(n, 3)
    if np.abs(np.linalg.norm(dirs, axis=1) - 1).max() > 1e-3:
        bad.append("view directions not unit")
    v = np.frombuffer(b, "<f4", 20 * n, bb_voff(n)).reshape(n, 4, 5)
    uv, pos = v[:, :, :2], v[:, :, 2:]
    if uv.min() < -1e-4 or uv.max() > 1 + 1e-4:
        bad.append("uv outside 0..1: %.3f..%.3f" % (uv.min(), uv.max()))
    rad = np.linalg.norm(pos - centre, axis=2).max()
    if rad > size * 1.01 or rad < size * 0.05:        # corners within the model's size of its centre, not a speck
        bad.append("quad radius %.0f mm vs model size %.0f" % (rad, size))
    for k in range(n):                                 # planar: the 4th corner on the plane of the first three
        a, c1, c2, c3 = pos[k]
        nr = np.cross(c1 - a, c2 - a)
        l = np.linalg.norm(nr)
        if l == 0 or abs(np.dot(c3 - a, nr / l)) > 1e-3 * size + 1:
            bad.append("view %d quad not planar" % k)
            break
    clut = np.frombuffer(b, "<u4", 16, bb_voff(n) + 80 * n)
    if clut[0] >> 24:
        bad.append("CLUT colour 0 not transparent (%08x)" % clut[0])
    return bad


def scale_identity():
    """nr_bb_load: float mm x 2^frac / 32768; dl_matrices: GU_MODEL = M x 32768 / 2^frac. The product must be M."""
    rng = np.random.default_rng(1)
    for frac in range(0, 16):
        M = rng.normal(size=(3, 3)) * 3
        p = rng.normal(size=3) * 5000
        stored = np.float32(p * (1 << frac) / 32768.0)          # what nr_bb_load leaves in the blob
        ge = (M * (32768.0 / (1 << frac))) @ stored.astype(np.float64)
        want = M @ p
        if np.abs(ge - want).max() > 1e-3 * np.abs(want).max() + 1e-3:
            return "frac %d: GE %s vs model %s" % (frac, ge, want)
    return None


def main():
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "billboards")
    files = sorted(glob.glob(os.path.join(d, "*.bin")))
    fails = 0
    e = scale_identity()
    if e:
        print("FAIL scale identity:", e)
        fails += 1
    if not files:
        print("FAIL no blobs in", d)
        return 1
    for f in files:
        bad = check(open(f, "rb").read())
        if bad:
            fails += 1
            if fails <= 20:
                print("FAIL %s: %s" % (os.path.basename(f), "; ".join(bad)))
    print("billboards: %d blobs, %d bad" % (len(files), fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
