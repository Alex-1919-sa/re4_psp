#!/usr/bin/env python3
"""Import the uniquely transform-matched r100 SMD4/work2 PS2 mesh into a staged PSP room.

The source GC disc remains read-only. The output room is rebuilt by the normal offline
converter, so model/texture GE sidecars and runtime byte order follow the production path.
"""
import argparse
import glob
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path[:0] = [HERE, os.path.join(ROOT, "decomp", "tools", "motion")]
import conv
import gemodel
import meshbin
import ps2swap
import room_work_matches as matches
import yz2
import texconv


def patch_mesh_parser():
    """Accept the known 32-byte empty rigid-weight sentinel in this room BIN only."""
    original = meshbin._zero_pad
    def checked(d, start, end, what):
        if (what == "weights" and end - start == 32 and
                bytes(d[start:end]) == b"\0\0\0\1" + bytes(28)):
            return
        return original(d, start, end, what)
    meshbin._zero_pad = checked


def raw_room(disc, path):
    return yz2.decode(bytes(disc.file(path)), 0x400)[0]


def find_pair(disc, ps2raw):
    gcraw = raw_room(disc, "st1/r100.das")
    gc = matches.placements(gcraw, False, ">", "st1/r100.das")
    ps = matches.placements(ps2raw, True, "<", "r100.dat")
    def selector(rows, needle):
        found = [(t, p) for t, p in rows if needle in p.name]
        if len(found) != 1:
            raise ValueError(f"selector {needle} resolved to {len(found)} placements")
        return found[0]
    gt, gp = selector(gc, "SMD4/work2/BIN0")
    pt, pp = selector(ps, "SMD4/work2/BIN127")
    if gt != pt:
        raise ValueError("selected meshes do not share the same placement transform")
    left, right = {}, {}
    for t, p in gc: left.setdefault(t, []).append(p)
    for t, p in ps: right.setdefault(t, []).append(p)
    if len(left[gt]) != 1 or len(right[pt]) != 1:
        raise ValueError("transform match is ambiguous")
    return gcraw, gp, pp


def extract_ps2_bank(ps2raw):
    """Build the GC-format bank directly from r100.dat's embedded SMD4 TPL."""
    return ps2swap.gc_tpl(ps2swap.ps2_smd_tpl_bytes(ps2raw, 4, 0))


def one_texture_tpl(bank, tex_id):
    """Trim a GC-format TPL to one valid texture descriptor and its level-0 bytes."""
    count, desc = struct.unpack_from(">II", bank, 4)
    if tex_id >= count:
        raise ValueError(f"texture index {tex_id} outside {count}-slot bank")
    header = struct.unpack_from(">I", bank, desc + 8 * tex_id)[0]
    if not header:
        raise ValueError("selected TPL slot has no texture header")
    h, w, fmt, data = struct.unpack_from(">HHII", bank, header)
    size = texconv.level_size(w, h, fmt)
    if not data or data + size > len(bank):
        raise ValueError("selected TPL slot data is incomplete")
    head_at, data_at = 20, 64
    out = bytearray(data_at)
    struct.pack_into(">III", out, 0, 0x0020AF30, 1, 12)
    struct.pack_into(">II", out, 12, head_at, 0)
    out[head_at:head_at + 0x24] = bank[header:header + 0x24]
    struct.pack_into(">I", out, head_at + 8, data_at)
    out.extend(bank[data:data + size])
    return bytes(out)


def replace_smd_mesh_and_bank(body, gc_mesh, bank):
    n, rel, entries = ps2swap.parse_body(body, True)
    smd_ids = [i for i, (tag, off) in enumerate(entries) if tag == "SMD" and off]
    if 4 not in smd_ids:
        raise ValueError("room container has no SMD4")
    smd_id = 4
    smd = bytearray(ps2swap.entry_bytes(body, entries, rel, smd_id))
    nwork = struct.unpack_from(">H", smd, 2)[0]
    start = 0x10
    if smd[1] & 1:
        groups = struct.unpack_from(">I", smd, start)[0]
        start += 4 * (groups + 1)
    work = 2
    if work >= nwork:
        raise ValueError("SMD4/work2 absent")
    w = start + 0x48 * work
    bid, tid = smd[w + 0x24], smd[w + 0x25]
    if bid != 0:
        raise ValueError(f"expected SMD4/work2 source BIN0, got BIN{bid}")
    bt, tt = struct.unpack_from(">II", smd, 4)
    btable_words = struct.unpack_from(">I", smd, bt)[0] // 4
    boffs = struct.unpack_from(f">{btable_words}I", smd, bt)
    work_ids = [(smd[start + 0x48 * i + 0x24], smd[start + 0x48 * i + 0x25]) for i in range(nwork)]
    free_bins = [i for i in range(btable_words) if boffs[i] == 0 and all(j != i for j, _ in work_ids)]
    if not free_bins:
        raise ValueError("SMD4 has no physically available, unreferenced BIN slot")
    new_bid = free_bins[0]
    if new_bid in [j for k, (j, _t) in enumerate(work_ids) if k != work]:
        raise ValueError(f"new BIN{new_bid} is already shared by another work")
    used_tids = [t for k, (_j, t) in enumerate(work_ids) if k != work]
    free_tids = [i for i in range(struct.unpack_from(">I", smd, tt)[0] // 4)
                 if struct.unpack_from(">I", smd, tt + 4 * i)[0] == 0 and i not in used_tids]
    if not free_tids:
        raise ValueError("SMD4 has no unused physical TPL slot")
    new_tid = free_tids[0]
    model_at = (len(smd) + 31) & ~31
    smd.extend(bytes(model_at - len(smd)))
    struct.pack_into(">I", smd, bt + 4 * new_bid, model_at - bt)
    smd.extend(gc_mesh)
    if not bank or len(bank) < 12:
        raise ValueError("empty/invalid converted TPL bank")
    compact = one_texture_tpl(bank, 52)
    bank_at = (len(smd) + 31) & ~31
    smd.extend(bytes(bank_at - len(smd)))
    smd.extend(compact)
    # BIN0/TPL0 are shared by the room's other works. New free slots are bound
    # only to work2 so all other placements and their texture bytes remain intact.
    struct.pack_into(">I", smd, tt + 4 * new_tid, bank_at - tt)
    smd[w + 0x24] = new_bid
    smd[w + 0x25] = new_tid
    return ps2swap.build_body(body, n, rel, entries, {smd_id: bytes(smd)}), new_bid, new_tid, len(compact)


def target_model_offset(patched_body, bid):
    n, rel, entries = ps2swap.parse_body(patched_body, True)
    smd_id = 4
    smd_base = entries[smd_id][1]
    smd = ps2swap.entry_bytes(patched_body, entries, rel, smd_id)
    bt = struct.unpack_from(">I", smd, 4)[0]
    bo = struct.unpack_from(">I", smd, bt + 4 * bid)[0]
    return smd_base + bt + bo


def merge_new_ge(stage, path, new_ge):
    """Merge normal converter GESC entries with the staged sidecar as a temporary v3 blob."""
    dst = os.path.join(stage, path + ".ge")
    pak = os.path.join(stage, "ge.pak")
    magic, ver, n, _ = struct.unpack_from("<4I", new_ge)
    if magic != 0x43534547 or ver != 3:
        raise ValueError("fresh converter sidecar is not GESC v3")
    blobs = {}
    if os.path.exists(dst):
        old = open(dst, "rb").read()
        omagic, over, on, _ = struct.unpack_from("<4I", old)
        if omagic != 0x43534547 or over not in (3, 4):
            raise ValueError("staged sidecar is not a GESC v3/v4 index")
        source = open(pak, "rb") if over == 4 and os.path.exists(pak) else None
        if over == 4 and source is None:
            raise ValueError("staged v4 sidecar has no ge.pak")
        for i in range(on):
            k1, k2, off, size = struct.unpack_from("<4I", old, 16 + 16 * i)
            if source:
                source.seek(off); item = source.read(size)
            else:
                item = old[off:off + size]
            if len(item) != size: raise ValueError("staged GE entry is truncated")
            blobs[(k1, k2)] = item
        if source: source.close()
    for i in range(n):
        k1, k2, off, size = struct.unpack_from("<4I", new_ge, 16 + 16 * i)
        data = new_ge[off:off + size]
        if len(data) != size: raise ValueError("generated sidecar entry is truncated")
        key = (k1, k2)
        if key in blobs and blobs[key] != data:
            raise ValueError(f"GE key collision with different bytes: {k1:08x}/{k2:08x}")
        blobs[key] = data
    rows, data = [], bytearray()
    for key in sorted(blobs):
        item = blobs[key]
        data.extend(bytes((-len(data)) & 15))
        rows.append((*key, 16 + 16 * len(blobs) + len(data), len(item)))
        data.extend(item)
    out = bytearray(struct.pack("<4I", 0x43534547, 3, len(rows), 0))
    out.extend(b"".join(struct.pack("<4I", *r) for r in rows))
    out.extend(data)
    return bytes(out)


def raw_body_offset(data):
    m = re.match(rb"RAW\t([0-9a-fA-F]+)\n", data[0x400:0x420])
    if not m:
        raise ValueError("converted room has no RAW body tag")
    return 0x420, int(m.group(1), 16)


def build_le_body(data, replacement):
    n, rel, entries = ps2swap.parse_body(data, False)
    align = lambda x: (x + 31) & ~31
    out = bytearray(align(16 + 8 * n))
    where, offsets = {}, []
    for i, (tag, offset) in enumerate(entries):
        if i in replacement:
            out.extend(bytes(align(len(out)) - len(out)))
            offsets.append(len(out)); out.extend(replacement[i])
        elif not offset:
            offsets.append(0)
        else:
            if offset not in where:
                out.extend(bytes(align(len(out)) - len(out)))
                where[offset] = len(out)
                out.extend(ps2swap.entry_bytes(data, entries, rel, i))
            offsets.append(where[offset])
    new_rel = 0
    if rel:
        out.extend(bytes(align(len(out)) - len(out)))
        new_rel = len(out); out.extend(data[rel:])
    out.extend(bytes(align(len(out)) - len(out)))
    struct.pack_into("<IIII", out, 0, n, new_rel, 0, 0)
    struct.pack_into(f"<{n}I", out, 16, *offsets)
    for i, (tag, _offset) in enumerate(entries):
        out[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i] = tag.encode("latin-1").ljust(4, b"\0")
    return bytes(out)


def transplant_room(candidate, baseline, new_bid, new_tid):
    """Keep the already-converted baseline room and transplant only SMD4's new slots."""
    base_at, base_size = raw_body_offset(baseline)
    cand_at, cand_size = raw_body_offset(candidate)
    base_body = baseline[base_at:base_at + base_size]
    cand_body = candidate[cand_at:cand_at + cand_size]
    bn, br, be = ps2swap.parse_body(base_body, False)
    cn, cr, ce = ps2swap.parse_body(cand_body, False)
    if bn != cn or [x[0] for x in be] != [x[0] for x in ce]:
        raise ValueError("candidate room container layout differs from baseline")
    base_smd = bytearray(ps2swap.entry_bytes(base_body, be, br, 4))
    cand_smd = ps2swap.entry_bytes(cand_body, ce, cr, 4)
    if len(cand_smd) <= len(base_smd):
        raise ValueError("candidate SMD4 has no appended mesh/TPL payload")
    bt, tt = struct.unpack_from("<II", base_smd, 4)
    cbt, ctt = struct.unpack_from("<II", cand_smd, 4)
    if (bt, tt) != (cbt, ctt):
        raise ValueError("candidate SMD4 table offsets differ from baseline")
    nwork = struct.unpack_from("<H", base_smd, 2)[0]
    start = 16 + (4 * (1 + struct.unpack_from("<I", base_smd, 16)[0]) if base_smd[1] & 1 else 0)
    work = 2
    if nwork <= work:
        raise ValueError("baseline SMD4/work2 missing")
    work_ids = [(base_smd[start + 0x48 * i + 0x24], base_smd[start + 0x48 * i + 0x25]) for i in range(nwork)]
    if any(bid == new_bid or tid == new_tid for i, (bid, tid) in enumerate(work_ids) if i != work):
        raise ValueError("allocated BIN/TPL slot is shared by another baseline work")
    if (struct.unpack_from("<I", base_smd, bt + 4 * new_bid)[0] or
            struct.unpack_from("<I", base_smd, tt + 4 * new_tid)[0]):
        raise ValueError("allocated BIN/TPL slot is not physically empty in baseline")
    tail = cand_smd[len(base_smd):]
    base_smd.extend(tail)
    for table, slot in ((bt, new_bid), (tt, new_tid)):
        value = struct.unpack_from("<I", cand_smd, table + 4 * slot)[0]
        if not value:
            raise ValueError("candidate target table offset is null")
        struct.pack_into("<I", base_smd, table + 4 * slot, value)
    base_smd[start + 0x48 * work + 0x24:start + 0x48 * work + 0x26] = bytes((new_bid, new_tid))
    out_body = build_le_body(base_body, {4: bytes(base_smd)})
    if len(out_body) != cand_size:
        raise ValueError(f"transplant container size {len(out_body)} differs from converted candidate {cand_size}")
    out = bytearray(candidate)
    out[cand_at:cand_at + cand_size] = out_body
    return bytes(out)


def convert_staged(disc, path, packed_input, patched_body, out, baseline_root, target_base, bid, tid):
    old_decode = yz2.decode
    old_model = gemodel.model
    old_ps2 = conv.PS2_SWAP[0]
    import sndconv
    if not os.path.isdir(out) or not os.path.isfile(os.path.join(out, path)):
        raise ValueError(f"staging disc is incomplete: missing {os.path.join(out, path)}")
    if not os.path.isdir(os.path.join(out, "snd")):
        raise ValueError(f"staging disc is incomplete: missing {os.path.join(out, 'snd')}")
    baseline_file = os.path.join(baseline_root, path)
    if not os.path.isfile(baseline_file) or not os.path.isfile(baseline_file + ".ge"):
        raise ValueError("converted baseline DAS and GE sidecar are required")
    if os.path.realpath(out) == os.path.realpath(baseline_root):
        raise ValueError("staging path must be separate from the protected baseline")
    sound_map = sndconv.load_map([disc], out, {})
    required_sound = [k for p, n, j, *_ in sndconv.nested_banks(disc) if p == path for k in [(p, n, j)]]
    missing_sound = [k for k in required_sound if k not in sound_map]
    if missing_sound:
        raise ValueError(f"staging sound bank is incomplete: missing {missing_sound}")
    def decode(data, base=0):
        if bytes(data) == packed_input:
            return patched_body, 0, len(patched_body)
        return old_decode(data, base)
    yz2.decode = decode
    def model(d, base, size):
        return old_model(d, base, size) if base == target_base else True
    gemodel.model = model
    # Enable only the PS2-derived T4 sidecar registry in conv.tpl; room body
    # conversion is called directly and does not invoke ps2swap.hakase().
    conv.PS2_SWAP[0] = True
    conv.KEEP_SND[0] = True
    conv.NEST_HOOK[0] = lambda buf, nofs, n: sndconv.nest_in_place(buf, nofs, n, path, sound_map)
    try:
        conv.DONE.clear(); gemodel.begin_file(); gemodel.SCALE.clear(); conv.SKIPPED.clear()
        conv.CUTS.clear(); conv.FIELDS.clear(); conv.RAWTAG.clear(); conv.STRIPPED.clear()
        conv.CUR_FILE[0] = path; conv.CUR_PATH = path; gemodel.FILE = path
        data = conv.room(bytearray(packed_input))
        ge = gemodel.sidecar()
    finally:
        yz2.decode = old_decode
        gemodel.model = old_model
        conv.PS2_SWAP[0] = old_ps2
        conv.KEEP_SND[0] = False
        conv.NEST_HOOK[0] = None
    dst = os.path.join(out, path)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    baseline = open(baseline_file, "rb").read()
    data = transplant_room(data, baseline, bid, tid)
    ge = merge_new_ge(baseline_root, path, ge)
    for name, blob in ((dst, data), (dst + ".ge", ge)):
        tmp = name + ".tmp"
        with open(tmp, "wb") as f: f.write(blob)
        os.replace(tmp, name)
    return len(data), len(ge)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("gc_disc", help="read-only GameCube GCM/ISO")
    ap.add_argument("bank", nargs="?", help="optional pre-extracted big-endian GC TPL bank")
    ap.add_argument("--stage", default=os.path.join(ROOT, "build", "disc_ps2room"),
                    help="staged copy of build/disc_snd that receives the imported room")
    ap.add_argument("--baseline", default=os.path.join(ROOT, "build", "disc_snd"),
                    help="complete converted disc used as byte-preserving room scaffold")
    ap.add_argument("--ps2-afs", default=ps2swap.AFS_PATH)
    args = ap.parse_args()
    disc = conv.Disc(args.gc_disc)
    packed = bytes(disc.file("st1/r100.das"))
    source_ps2 = ps2swap.Afs(args.ps2_afs).get("r100.dat")
    if source_ps2 is None: raise SystemExit("PS2 AFS has no r100.dat")
    _, gcplacement, psplacement = find_pair(disc, source_ps2)
    patch_mesh_parser()
    source_mesh = meshbin.parse(bytes(gcplacement.model))
    imported = ps2swap.ps2_mesh(bytes(psplacement.model), source_mesh)
    if len(source_mesh.clr) != 1:
        raise ValueError("source mesh has nonuniform vertex colors; material preservation is not safe")
    imported.clr = list(source_mesh.clr)
    imported.parts[0].tex_id = 0
    imported.n_tex = 1
    mesh = meshbin.serialise(imported)
    body = raw_room(disc, "st1/r100.das")
    generated_bank = extract_ps2_bank(source_ps2)  # also populates ps2swap.T4 for slot-52 GE T4 output
    bank = open(args.bank, "rb").read() if args.bank else generated_bank
    patched, new_bid, new_tid, bank_size = replace_smd_mesh_and_bank(body, mesh, bank)
    target_base = target_model_offset(patched, new_bid)
    room_bytes, ge_bytes = convert_staged(disc, "st1/r100.das", packed, patched, args.stage,
                                          args.baseline, target_base, new_bid, new_tid)
    print(f"Imported {psplacement.name} as SMD4/work2 BIN{new_bid}/TPL{new_tid}; compact TPL {bank_size} bytes")
    print(f"Updated only {os.path.join(args.stage, 'st1/r100.das')} and its GE sidecar ({room_bytes} / {ge_bytes} bytes)")
    print("Placements preserved; only work2 points at the appended mesh and one-texture PS2-derived bank.")


if __name__ == "__main__": main()
