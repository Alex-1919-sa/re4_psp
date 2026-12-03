#!/usr/bin/env python3
"""Billboard bake (2026-11-20): the view directions of viewpaths.py -> one GE billboard blob per room model.

usage: bbbake.py [ROOM...]        (default: every build/viewpaths/rNNN.json)  ->  build/billboards/K2.bin
                                  (+ crown_K2.bin for twiggy models, hybrid.py: the far mesh's thin triangles, same blob layout)

The LOD tool (../LOD-tool, lod/billboards.py) bakes one quad + one atlas cell per view direction from its mesh
export (meshes/NAME.json, tex/). Here: the atlas quantised to 16 colours (T4 + 8888 CLUT, colour 0 transparent) and
packed for nr.h (nr_bb_*); gemodel.py puts each blob into the sidecar under (BB_K1, k2 of the model).

Blob (little-endian, sections 16-byte aligned):
  0  u32 'BBD1', u16 n, u16 w, u16 h, u16 0, f32 size_mm, f32 centre[3] (model mm), u32 0
  32 f32 dir[n][3]                 unit vectors from the model centre to the camera, model frame
     f32 vert[n][4][5]             u, v, x, y, z (model mm; nr.h scales by the position shift); a fan per billboard
     u32 clut[16]                  ABGR
     u8  texels[w * h / 2]         T4, low nibble first, linear (not swizzled)"""
import glob
import json
import os
import struct
import sys
from multiprocessing import Pool

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
LOD = os.path.abspath(os.path.join(ROOT, "..", "LOD-tool"))
OUT = os.path.join(ROOT, "build", "billboards")
os.environ.setdefault("LOD_LIB", os.path.join(ROOT, "build", "bin", "liblod.dylib"))   # own build: the checked-in one is refused by the code-signing policy
DISC2_MESHES = os.path.join(ROOT, "build", "lod_disc2")   # lod_export.py of the disc 2 rooms (the LOD tool's export is disc 1)
CELL = 64               # texels per billboard side (T4: 2 KB; user 2026-11-21: 32 was too low)
MAGIC = 0x31444242


def quant16(rgba):
    """(h, w, 4) uint8 -> (palette [16][4], indices (h, w)); index 0 transparent, k-means on the opaque texels"""
    px = rgba.reshape(-1, 4).astype(float)
    on = px[:, 3] >= 128
    idx = np.zeros(len(px), int)
    pal = np.zeros((16, 4))
    if on.any():
        c = px[on, :3]
        k = min(15, len(np.unique(c, axis=0)))
        cent =c[np.argsort(c.sum(1))[np.linspace(0, len(c) - 1, k).astype(int)]]   # spread along brightness
        for _ in range(8):
            a = ((c[:, None, :] - cent[None]) ** 2).sum(2).argmin(1)
            for j in range(k):
                if (a == j).any():
                    cent[j] = c[a == j].mean(0)
        a = ((c[:, None, :] - cent[None]) ** 2).sum(2).argmin(1)
        idx[on] = a + 1
        pal[1:k + 1, :3] = cent
        pal[1:k + 1, 3] = 255
        pal[0, :3] = c.mean(0)                   # transparent texel: the mean colour (filtered edges stay in tone)
    return np.clip(np.round(pal), 0, 255).astype(int), idx.reshape(rgba.shape[:2])


def pack(res, atlas, size_mm, centre):
    views = res["views"]
    part = res["parts"][0]
    n = len(views)
    h, w = atlas.shape[:2]
    pal, ix = quant16(atlas)
    b = struct.pack("<IHHHHf3fI", MAGIC, n, w, h, 0, size_mm, *centre, 0)
    d = b"".join(struct.pack("<3f", *v["dir"]) for v in views)
    b += d + b"\0" * (-len(d) % 16)
    pos, uv = part["pos"], part["uv"]
    for k in range(4 * n):
        b += struct.pack("<5f", uv[2 * k], uv[2 * k + 1], pos[3 * k], pos[3 * k + 1], pos[3 * k + 2])
    b += b"".join(struct.pack("<4B", *c) for c in pal)
    flat = ix.reshape(-1)
    b += bytes((flat[0::2] | flat[1::2] << 4).astype(np.uint8))
    return b


def bake(job):
    name, g = job
    sys.path.insert(0, os.path.join(LOD, "lod"))
    import billboards
    root = next((r for r in (LOD, DISC2_MESHES) if os.path.isfile(os.path.join(r, "meshes", name + ".json"))), None)
    if not root:
        return name, None, "no mesh"
    path = os.path.join(root, "meshes", name + ".json")
    try:
        model = json.load(open(path))
        res, atlas = billboards.build(model, g["views"], merge_deg=1.0 if g["rooms"] == 1 else 15.0, cell=CELL, tex_root=root)   # one room: its cover as is
    except Exception as ex:                      # a model the baker cannot take: drawn as meshes
        return name, None, str(ex)
    blob = pack(res, atlas, float(g["size_mm"]), g["centre"])
    open(os.path.join(OUT, "%08x.bin" % g["k2"]), "wb").write(blob)
    cr = os.path.join(OUT, "crown_%08x.bin" % g["k2"])
    if os.path.isfile(cr):
        os.remove(cr)
    try:                                         # hybrid far level (hybrid.py): the twigs as a crown billboard, gemodel keeps the rest as far mesh
        import hybrid
        thin = hybrid.thin_parts(model)
        cb = hybrid.crown(model, thin, g["views"], g["size_mm"], g["centre"], cell=CELL, tex_root=root) if thin else None
        if cb:
            open(cr, "wb").write(cb)
            blob += cb
    except Exception as ex:
        return name, len(blob), "crown: %s" % ex
    return name, len(blob), None


def main():
    rooms = sys.argv[1:]
    files = [os.path.join(ROOT, "build", "viewpaths", r + ".json") for r in rooms] if rooms else sorted(glob.glob(os.path.join(ROOT, "build", "viewpaths", "r*.json")))
    jobs = {}                                    # per model content (k2): one bake, the views of every room it stands in
    for f in files:
        for name, g in json.load(open(f)).get("models", {}).items():
            if not g["views"]:
                continue
            j = jobs.get(g["k2"])
            if j:
                j[1]["views"] = j[1]["views"] + g["views"]
                j[1]["size_mm"] = max(j[1]["size_mm"], g["size_mm"])
                j[1]["rooms"] += 1
            else:
                jobs[g["k2"]] = (name, dict(g, rooms=1))
    os.makedirs(OUT, exist_ok=True)
    total, bad = 0, []
    with Pool() as p:
        for name, n, err in p.imap_unordered(bake, sorted(jobs.values())):
            if err:
                bad.append((name, err))
            else:
                total += n
    print("bbbake: %d models -> %s, %d KB, %d failed %s" % (len(jobs) - len(bad), OUT, total // 1024, len(bad), bad[:5]))


if __name__ == "__main__":
    main()
