#!/usr/bin/env python3
"""Fail-closed raw-format check for the r100 PS2 room mesh pilot.

This intentionally avoids meshbin.parse: rigid room BINs can have an empty
weight section at a layout position that the strict character-mesh parser
rejects. It compares the raw GC/PS2 placement records and reports if the
material texture slot has an actual same-work TPL mapping. It never rewrites
the source disc or emits a candidate when any gate fails.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "decomp", "tools", "motion"))
import conv
import ps2swap
import room_work_matches as matches
import yz2


def gc_rooms(disc, stem):
    out = []
    for path in sorted(disc.files):
        if Path(path).stem != stem or not path.endswith(".das"):
            continue
        raw, _, _ = yz2.decode(bytes(disc.file(path)), 0x400)
        out.extend(matches.placements(raw, False, ">", path))
    return out


def ps_rooms(stem):
    out = []
    afs = ps2swap.afs()
    for name in sorted(afs.index):
        if Path(name).stem == stem and name.endswith(".dat"):
            raw = afs.get(name)
            endian = "<" if int.from_bytes(raw[:4], "little") <= (len(raw) - 16) // 8 else ">"
            out.extend(matches.placements(raw, True, endian, name))
    return out


def gc_mesh(mesh):
    d = mesh
    if struct.unpack_from(">I", d, 0x3C)[0] not in (0x20010801, 0x20030818):
        raise ValueError("GC placement BIN has an unsupported version")
    shift = d[0x28]
    ntex = struct.unpack_from(">H", d, 0x26)[0]
    n_dl = struct.unpack_from(">H", d, 0x1A)[0]
    p_vtx, p_clr, p_tex, p_parts = (struct.unpack_from(">I", d, o)[0] for o in (0x30, 0x0C, 0x10, 0x1C))
    n_vtx = struct.unpack_from(">H", d, 0x38)[0]
    positions = [struct.unpack_from(">3h", d, p_vtx + 8 * i) for i in range(n_vtx)]
    bounds = tuple((min(p[a] for p in positions) / (1 << shift), max(p[a] for p in positions) / (1 << shift)) for a in range(3))
    part_materials, uv_indices, colour_indices, triangles = [], set(), set(), 0
    off = p_parts
    for _ in range(n_dl):
        h = d[off:off + 0x20]
        size = struct.unpack_from(">I", h, 0x18)[0]
        part_materials.append(tuple(h[0x0B:0x18]))
        p, end = off + 0x20, off + 0x20 + size
        while p < end and d[p]:
            op, n = d[p], struct.unpack_from(">H", d, p + 1)[0]
            p += 3
            if p + n * 8 > end:
                raise ValueError("GC display list exceeds part")
            for i in range(n):
                pos, nrm, clr, tex = struct.unpack_from(">4H", d, p + i * 8)
                if pos >= n_vtx:
                    raise ValueError("GC position index is out of range")
                uv_indices.add(tex); colour_indices.add(clr)
            p += n * 8
        triangles += struct.unpack_from(">I", h, 0x1C)[0]
        off = end
    uv = [struct.unpack_from(">2h", d, p_tex + 4 * i) for i in sorted(uv_indices)]
    uv_box = ((min(q[0] for q in uv) / 256, max(q[0] for q in uv) / 256),
              (min(q[1] for q in uv) / 256, max(q[1] for q in uv) / 256)) if uv else None
    colours = [struct.unpack_from(">I", d, p_clr + 4 * i)[0] for i in sorted(colour_indices)]
    ntex_ids = [m[1] for m in part_materials]
    return {"bounds": bounds, "materials": part_materials, "texture_ids": ntex_ids,
            "texture_count": ntex, "uv_box": uv_box, "colours": colours, "triangles": triangles}


def ps_mesh(mesh):
    parts = ps2swap.ps2_parts(mesh)
    shift = mesh[8]
    verts = [v for _, _, batches in parts for _, batch in batches for v in batch]
    if not verts:
        raise ValueError("PS2 BIN has no decoded vertices")
    pts = [(v[0][0], v[0][1], v[0][2]) for v in verts]
    bounds = tuple((min(p[a] for p in pts) / (1 << shift), max(p[a] for p in pts) / (1 << shift)) for a in range(3))
    uv = [(v[2][0] / 256, v[2][1] / 256) for v in verts]
    uv_box = ((min(q[0] for q in uv), max(q[0] for q in uv)),
              (min(q[1] for q in uv), max(q[1] for q in uv)))
    ids = [r[1] for r, _, _ in parts]
    flags = [r[0] for r, _, _ in parts]
    triangles = sum(sum(1 for _, normal, _ in batch[2:] if not normal[3])
                    for _, _, batches in parts for _, batch in batches)
    return {"bounds": bounds, "texture_ids": ids, "flags": flags, "uv_box": uv_box,
            "materials": [r for r, _, _ in parts], "triangles": triangles,
            "parts": len(parts), "textures": struct.unpack_from("<H", mesh, 2)[0]}


def work_tpl_reference(disc, placement, ps2):
    """Return (work TPL id, bank offset) from the SMD's offset directory."""
    smd_i, work_i = map(int, re.search(r"SMD(\d+)/work(\d+)/", placement.name).groups())
    if ps2:
        raw = ps2swap.afs().get("r100.dat")
        endian = "<"
    else:
        path = placement.name.split(":", 1)[0]
        raw, _, _ = yz2.decode(bytes(disc.file(path)), 0x400)
        endian = ">"
    _, rel, entries = ps2swap.parse_body(raw, endian == ">")
    smd = ps2swap.entry_bytes(raw, entries, rel, smd_i)
    start = 16
    if smd[1] & 1:
        groups = struct.unpack_from(endian + "I", smd, start)[0]
        start += 4 * (groups + 1)
    stride, texoff = (64, 49) if ps2 else (72, 0x25)
    tid = smd[start + stride * work_i + texoff]
    table = struct.unpack_from(endian + "I", smd, 8)[0]
    # SMD's TplTblOfs names a direct relative-offset directory. The first
    # word is the offset (GC 0x20; PS2 0x10), not a count prefix.
    offset = struct.unpack_from(endian + "I", smd, table + 4 * tid)[0]
    return tid, offset


def work_tpl_bank(disc, placement, ps2):
    """Return the referenced embedded TPL bank bytes and its source byte order."""
    smd_i, _work_i = map(int, re.search(r"SMD(\d+)/work(\d+)/", placement.name).groups())
    if ps2:
        raw, endian = ps2swap.afs().get("r100.dat"), "<"
    else:
        path = placement.name.split(":", 1)[0]
        raw, _, _ = yz2.decode(bytes(disc.file(path)), 0x400)
        endian = ">"
    _, rel, entries = ps2swap.parse_body(raw, endian == ">")
    smd = ps2swap.entry_bytes(raw, entries, rel, smd_i)
    tid, offset = work_tpl_reference(disc, placement, ps2)
    if not offset:
        return tid, None
    table = struct.unpack_from(endian + "I", smd, 8)[0]
    return tid, smd[table + offset:]


def tpl_header(bank, ps2):
    """Return embedded texture count and a slot -> (width,height,format) map."""
    if not bank:
        return 0, {}
    if ps2:
        count = struct.unpack_from("<I", bank, 4)[0]
        out = {}
        for i in range(count):
            o = 0x10 + 0x30 * i
            w, h, flags = struct.unpack_from("<HHI", bank, o)
            out[i] = (w, h, flags)
    else:
        count, desc = struct.unpack_from(">II", bank, 4)
        out = {}
        for i in range(count):
            th = struct.unpack_from(">I", bank, desc + 8 * i)[0]
            if th:
                h, w, fmt = struct.unpack_from(">HHI", bank, th)
                out[i] = (w, h, fmt)
    return count, out


def root_tpl_counts(disc, ps2):
    if ps2:
        raw = ps2swap.afs().get("r100.dat")
        endian = "<"
    else:
        path = next(p for p in sorted(disc.files) if Path(p).stem == "r100" and p.endswith(".das"))
        raw, _, _ = yz2.decode(bytes(disc.file(path)), 0x400)
        endian = ">"
    _, rel, entries = ps2swap.parse_body(raw, endian == ">")
    prefix = endian
    return [(i, struct.unpack_from(prefix + "I", ps2swap.entry_bytes(raw, entries, rel, i), 4)[0])
            for i, (tag, offset) in enumerate(entries) if tag == "TPL" and offset]


def exact_box(a, b, tol=1 / 256):
    return all(abs(x - y) <= tol for aa, bb in zip(a, b) for x, y in zip(aa, bb))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", help="pinned GameCube disc image")
    ap.add_argument("--gc", default="SMD4/work2/BIN0")
    ap.add_argument("--ps2", default="SMD4/work2/BIN127")
    args = ap.parse_args()
    disc = conv.Disc(args.image)
    gc, ps = gc_rooms(disc, "r100"), ps_rooms("r100")
    left, right = {}, {}
    for transform, placement in gc:
        left.setdefault(transform, []).append(placement)
    for transform, placement in ps:
        right.setdefault(transform, []).append(placement)
    candidates = [(a[0], right[t][0]) for t, a in left.items() if len(a) == 1 and len(right.get(t, [])) == 1
                  and args.gc in a[0].name and args.ps2 in right[t][0].name]
    if len(candidates) != 1:
        raise SystemExit(f"FAIL CLOSED: selector resolves to {len(candidates)} unique transform pairs")
    g, p = candidates[0]
    a, b = gc_mesh(g.model), ps_mesh(p.model)
    gtref = work_tpl_reference(disc, g, False)
    ptref = work_tpl_reference(None, p, True)
    _gtid, gtbank = work_tpl_bank(disc, g, False)
    _ptid, ptbank = work_tpl_bank(None, p, True)
    gcount, gslots = tpl_header(gtbank, False)
    pcount, pslots = tpl_header(ptbank, True)
    gtpls, ptpls = root_tpl_counts(disc, False), root_tpl_counts(None, True)
    print(f"pair: {g.name} -> {p.name}")
    print(f"placements: GC {len(gc)}, PS2 {len(ps)}; unique transform matches {sum(1 for t,v in left.items() if len(v)==1 and len(right.get(t,[]))==1)}")
    print(f"geometry: GC {a['triangles']} triangles / PS2 {b['triangles']}; parts {len(a['materials'])}/{b['parts']}")
    print(f"bounds mm: GC {a['bounds']}; PS2 {b['bounds']}; match={exact_box(a['bounds'], b['bounds'])}")
    mat_rest = all((m[0], *m[2:11], m[12]) == (q[0], *q[2:11], q[11])
                   for m, q in zip(a["materials"], b["materials"]))
    print(f"material: GC ids={a['texture_ids']} (nTex={a['texture_count']}); PS2 ids={b['texture_ids']} (nTex={b['textures']}); non-texture fields match={mat_rest}")
    print(f"SMD embedded TPL: GC id {gtref[0]}, offset {gtref[1]:#x}, {gcount} textures; PS2 id {ptref[0]}, offset {ptref[1]:#x}, {pcount} textures")
    for tex in sorted(set(a["texture_ids"] + b["texture_ids"])):
        gv, pv = gslots.get(tex), pslots.get(tex)
        if pv:
            fmt = "PSMT4" if pv[2] & 0xFF == 8 else "PSMT8" if pv[2] & 0xFF == 9 else f"flags {pv[2]:#x}"
            pv = f"{pv[0]}x{pv[1]} {fmt}"
        print(f"  slot {tex}: GC {gv if gv else 'absent from this empty SMD bank'}; PS2 {pv if pv else 'absent'}")
    print(f"outer container TPL tag counts (index,count): GC {gtpls}; PS2 {ptpls}")
    print(f"GC vertex colors={[f'{c:08x}' for c in sorted(set(a['colours']))]}; PS2 conversion emits white colors")
    print(f"UV box: GC {a['uv_box']}; PS2 {b['uv_box']}")
    reasons = []
    if not exact_box(a["bounds"], b["bounds"]): reasons.append("local bounds differ")
    if len(a["materials"]) != b["parts"]: reasons.append("part/material count differs")
    if [m[0] for m in a["materials"]] != b["flags"]: reasons.append("material flags differ")
    # This pilot replaces the geometry with the PS2 mesh and binds its own
    # PS2 TPL slot; differing GC/PS2 numeric slots and UV ranges are expected,
    # and do not need a cross-platform UV crosswalk.
    if any(tex not in pslots for tex in b["texture_ids"]):
        reasons.append("PS2 mesh texture slot is absent from the work's referenced embedded TPL")
    if reasons:
        print("FAIL CLOSED: " + "; ".join(reasons))
        raise SystemExit(1)
    print("ELIGIBLE: bounds, parts, flags, and PS2 mesh-to-PS2 TPL slot are verified; no replacement emitted")
    if any(c != 0xFFFFFFFF for c in a["colours"]):
        print("APPEARANCE NOTE: GC vertex colour is not white; PS2 rigid conversion emits white vertex colour.")


if __name__ == "__main__":
    main()
