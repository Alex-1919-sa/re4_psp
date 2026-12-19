#!/usr/bin/env python3
"""LOD handover export (2026-11-20): the static models of some disc files as neutral JSON meshes + PNG textures, for
LOD_handover/ (an outside LOD converter is written against these; no disc access needed there).

usage: lod_export.py ps2 OUTDIR GLOB [GLOB...]   ->  OUTDIR/meshes/*.json, OUTDIR/tex/*.png
       lod_export.py ps2 OUTDIR all    every room, 16 rooms (rXY?) a process

One JSON per model: parts with their own vertex arrays (position in model units, uv, rgb, bone, the source attribute
ids) and the triangle index list as the runtime draws it. Vertices with the same pos_id are one position split by a
texture / colour / normal seam."""
import json
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import meshview  # noqa: E402


def part_json(triples, idx, shift, vtx, clr, tex, s16):
    s = 1.0 / (1 << shift)
    pos, uv, rgb, bone, key = [], [], [], [], []
    for ip, ic, it, inn in triples:
        x, y, z, b = struct.unpack_from("<hhhh", vtx, ip * 8)
        pos += [round(x * s, 3), round(y * s, 3), round(z * s, 3)]
        bone.append(b)
        rgb += list(clr[ic * 4:ic * 4 + 3]) if clr and ic * 4 + 4 <= len(clr) else [255, 255, 255]
        if it * 4 + 4 <= len(tex):
            a, c = struct.unpack_from("<hh" if s16 else "<HH", tex, it * 4)
            uv += [round(a / (256.0 if s16 else 32768.0), 5), round(c / (256.0 if s16 else 32768.0), 5)]
        else:
            uv += [0, 0]
        key.append([ip, ic, it, inn])
    return {"pos": pos, "uv": uv, "rgb": rgb, "bone": bone, "pos_id": [k[0] for k in key], "attr_id": key, "idx": list(idx)}


def export_all(img, out):
    import ps2body
    from concurrent.futures import ThreadPoolExecutor
    for d in ("tex", "meshes"):
        shutil.rmtree(os.path.join(out, d), ignore_errors=True)
    groups = sorted({p[:7] for p in ps2body.Ps2Disc().files if p.startswith("st")})      # st1/r10
    def run(g):
        r = subprocess.run([sys.executable, os.path.abspath(__file__), img, out, g + "?.das"], env=dict(os.environ, LOD_EXPORT_PART=g[4:]), capture_output=True, text=True)
        print(r.stdout + r.stderr if r.returncode else r.stdout.strip().split("\n")[-1], flush=True)
        return r.returncode
    with ThreadPoolExecutor(os.cpu_count()) as ex:
        return max(ex.map(run, groups))


def main():
    img, out, globs = sys.argv[1], sys.argv[2], sys.argv[3:]
    if globs == ["all"]:
        return export_all(img, out)
    part = os.environ.get("LOD_EXPORT_PART", "")         # one process of export_all: it has cleared OUTDIR
    meshview.TEXPRE = part and part + "_"
    meshview.OUT = out
    meshview.PSP = False                         # textures as authored (full colour)
    tmp = os.path.join(out, "conv_tmp" + part)
    meshview.gemodel.model = meshview.grab
    import conv
    conv.ENTRY["SMD"] = meshview.smd_hook(conv.ENTRY["SMD"])
    conv.ENTRY["TPL"] = meshview.tpl_hook(conv.ENTRY["TPL"])
    if not part:
        shutil.rmtree(os.path.join(out, "tex"), ignore_errors=True)
    for g in globs:
        sys.argv = ["conv.py", img, "--out", tmp, "--only", g]
        try:
            conv.main()
        except SystemExit:
            pass
    shutil.rmtree(tmp, ignore_errors=True)
    md = os.path.join(out, "meshes")
    if not part:
        shutil.rmtree(md, ignore_errors=True)
    os.makedirs(md, exist_ok=True)
    n, taken = 0, {}
    for f, no, tris, shift, vtx, clr, parts, tex, s16, (wf, wb, ntex), _k2 in meshview.models:
        src = meshview.WORKS.get((wf, wb))
        if not src:
            c = [(abs(o - wb), o, snap) for o, k, snap in meshview.TPLS.get(wf, ()) if k == ntex]
            src = (min(c)[2], 0) if c else None
        ps = []
        for triples, idx, tid in parts:
            p = part_json(triples, idx, shift, vtx, clr, tex, s16)
            p["texture"] = meshview.texture(src[0], src[1], tid) if src else None
            p["wrap"] = list(meshview.WRAP.get((id(src[0]), src[1], tid), (1, 1))) if src else [1, 1]
            ps.append(p)
        name = "%s_%d" % (os.path.splitext(os.path.basename(f))[0], no)
        if name in taken and taken[name] != f:   # same file name in another folder: prefix the folder
            name = "%s_%s" % (os.path.dirname(f).replace("/", "_"), name)
        taken[name] = f
        json.dump({"name": name, "triangles": tris, "parts": ps}, open(os.path.join(md, name + ".json"), "w"), separators=(",", ":"))
        n += 1
    print("lod_export: %d models -> %s" % (n, md))


if __name__ == "__main__":
    sys.exit(main())
