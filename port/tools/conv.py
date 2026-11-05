#!/usr/bin/env python3
"""Offline big-endian -> little-endian converter for the RE4 PSP port.

Reads files out of a GameCube disc image through its FST and writes converted copies to build/disc/<path in lower
case>; the PSP glue (port/glue/dvd.c) reads a file from that tree when it exists, else from the image. Only what the
game's C++ code reads is converted (headers, tables, offsets, numbers); GPU payloads (texels, palettes, vertex arrays,
display lists) stay big-endian for the GX -> GE layer. Conversions are in place: sizes and offsets do not change.

usage: conv.py IMAGE.gcm [--out DIR] [--only GLOB]"""
import argparse
import array
import fnmatch
import os
import struct
import sys

import gemodel
import texconv

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


# ------------------------------------------------------------------ disc
class Disc:
    def __init__(self, path):
        self.f = open(path, "rb")
        hdr = self.read(0, 0x440)
        self.id = hdr[:6].decode("latin-1")
        fst_off, fst_size = struct.unpack(">II", hdr[0x424:0x42C])
        fst = self.read(fst_off, fst_size)
        n = struct.unpack(">I", fst[8:12])[0]
        strt = n * 12
        self.files = {}

        def name(o):
            e = fst.index(b"\0", strt + o)
            return fst[strt + o:e].decode("latin-1")

        def walk(i, end, prefix):
            while i < end:
                w0, a, b = struct.unpack(">III", fst[i * 12:i * 12 + 12])
                nm = name(w0 & 0xFFFFFF)
                if w0 >> 24:
                    walk(i + 1, b, prefix + nm + "/")
                    i = b
                else:
                    self.files[(prefix + nm).lower()] = (a, b)
                    i += 1
        walk(1, n, "")

    def read(self, off, size):
        self.f.seek(off)
        return self.f.read(size)

    def file(self, path):
        a, b = self.files[path]
        return bytearray(self.read(a, b))


# ------------------------------------------------------------------ swaps (in place)
def _swap(d, o, n, code):
    if n <= 0:
        return
    a = array.array(code, bytes(d[o:o + n * a_size(code)]))
    a.byteswap()
    d[o:o + len(a) * a.itemsize] = a.tobytes()


def a_size(code):
    return array.array(code).itemsize


def sw32(d, o, n=1):
    _swap(d, o, n, "I")


def sw16(d, o, n=1):
    _swap(d, o, n, "H")


def be32(d, o):
    return struct.unpack_from(">I", d, o)[0]


def be16(d, o):
    return struct.unpack_from(">H", d, o)[0]


# ------------------------------------------------------------------ formats
def tpl(d, base=0):
    """include/tpl.h: TEXPalette {version, count, descriptor offset}, descriptors {texture header, CLUT header}
    (offsets from the palette), TEXHeader (u16 h, w; u32 format, data, wrapS, wrapT, minFilter, magFilter;
    f32 LODBias; u8 x4), CLUTHeader (u16 entries; u8 unpacked, pad; u32 format, data). Texels / CLUT data stay."""
    count, desc = be32(d, base + 4), be32(d, base + 8)
    if count > 4096 or desc >= len(d):
        raise ValueError("not a TPL at %#x (count %d, descriptors %#x)" % (base, count, desc))
    heads, cluts = set(), set()
    for i in range(count):
        th, ch = be32(d, base + desc + 8 * i), be32(d, base + desc + 8 * i + 4)
        if th:
            heads.add(th)
        if ch:
            cluts.add(ch)
    # colour + mask pairs (a CMPR texture followed by an I4 / I8 one of its size, e.g. the terrain's darkening layers:
    # TEV colour from the first, alpha from the second): the GE samples one texture, so a DXT3 copy of both goes into
    # the sidecar (gemodel.texture_pair). The mask's GX texels are kept before the in-place conversion.
    order = [be32(d, base + desc + 8 * i) for i in range(count)]
    hinfo = {}
    for th in heads:
        o = base + th
        hinfo[th] = (be16(d, o + 2), be16(d, o), be32(d, o + 4), be32(d, o + 8))
    pairs, masks = [], {}
    for i in range(count - 1):
        a, b = order[i], order[i + 1]
        if a in hinfo and b in hinfo:
            wa, ha, fa, da = hinfo[a]
            wb, hb, fb, db = hinfo[b]
            if fa == 14 and fb in (0, 1) and (wa, ha) == (wb, hb) and da and db:
                pairs.append((a, b))
                masks[b] = bytes(d[base + db:base + db + texconv.level_size(wb, hb, fb)])
    for th in heads:                         # texels -> GE layout (texconv.py), each data block once
        o = base + th
        h, w, fmt, data = be16(d, o), be16(d, o + 2), be32(d, o + 4), be32(d, o + 8)
        if TEXELS and data and base + data < len(d) and once(d, base + data):
            size0 = texconv.level_size(w, h, fmt) if fmt in texconv.TILE else 0
            gx0 = bytes(d[base + data:base + data + size0])
            if not texconv.texture(d, base + data, w, h, fmt, min(d[o + 0x22] + 1, 11), len(d)) and size0 and len(gx0) == size0:
                gemodel.texture(gx0, w, h, fmt)   # level 0 stays GX here: a padded GE copy in the sidecar
    for a, b in pairs:
        wa, ha, fa, da = hinfo[a]
        wb, hb, fb, db = hinfo[b]
        col = bytes(d[base + da:base + da + texconv.level_size(wa, ha, 14)])
        msk = bytes(d[base + db:base + db + texconv.level_size(wb, hb, fb)])
        if len(masks[b]) == len(msk) and len(col) == texconv.level_size(wa, ha, 14):
            gemodel.texture_pair(col, msk, texconv.dxt3(col, texconv.gx_intensity(masks[b], wb, hb, fb), wa, ha), wa, ha)
    clut_fmt = {}
    for ch in cluts:
        o = base + ch
        n, fmt, data = be16(d, o), be32(d, o + 4), be32(d, o + 8)
        if TEXELS and fmt <= 2 and data and base + data + 2 * n <= len(d):
            if once(d, base + data):
                CLUT_DONE[(id(d), base + data)] = texconv.clut(d, base + data, n, fmt)
            clut_fmt[ch] = CLUT_DONE.get((id(d), base + data), fmt)
    sw32(d, base, 3)
    sw32(d, base + desc, 2 * count)
    for th in heads:
        o = base + th
        sw16(d, o, 2)
        sw32(d, o + 4, 7)                    # format, data, wrapS, wrapT, minFilter, magFilter, LODBias
    for ch in cluts:
        o = base + ch
        sw16(d, o)
        sw32(d, o + 4, 2)                    # format, data
        if ch in clut_fmt:
            struct.pack_into("<I", d, o + 4, clut_fmt[ch])
    return d


def fnt_split(d, base):
    """The font sheets are 1024 texels wide; the GE takes 512 at most. A sheet whose doubled height still fits
    (h <= 256, single level, C4 / C8) is laid out again as 512 x 2h: the right half goes under the left half, by
    whole GX tiles, and the header says 512 x 2h (game/mes.cpp patches map the glyph cells: prep.py)."""
    count, desc = be32(d, base + 4), be32(d, base + 8)
    for i in range(count):
        th = be32(d, base + desc + 8 * i)
        if not th:
            continue
        o = base + th
        h, w, fmt, data = be16(d, o), be16(d, o + 2), be32(d, o + 4), be32(d, o + 8)
        if w != 1024 or fmt not in (8, 9) or 2 * h > 512 or d[o + 0x22] != 0:
            continue
        tw, tth, bpp = texconv.TILE[fmt]
        if h % tth:
            continue
        tb = tw * tth * bpp // 8                      # bytes per GX tile
        nx, rows = w // tw, h // tth
        src = bytes(d[base + data:base + data + nx * rows * tb])
        out = bytearray()
        for half in (0, 1):
            for r in range(rows):
                a = (r * nx + half * nx // 2) * tb
                out += src[a:a + nx // 2 * tb]
        d[base + data:base + data + len(out)] = out
        struct.pack_into(">HH", d, o, 2 * h, 512)


def fnt(d):
    """Font/*.fnt (game/mes.cpp setupFont): u32 offset of a TPL, u32 offset of the glyph width table (bytes)."""
    t = be32(d, 0)
    sw32(d, 0, 2)
    fnt_split(d, t)
    tpl(d, t)
    return d


# ------------------------------------------------------------------ once per file
CUR_FILE = [""]         # the disc path being converted (SLOT_CONV)
TEXELS = True          # texture data -> PSP GE layout (texconv.py; gx.c samples it as is)
CLUT_DONE = {}         # (buffer, offset) -> converted CLUT format (CLUTs shared by several headers)
SKIPPED = []           # entries left as they are (unknown layout), reported per file
DONE = set()             # absolute offsets of the current file already converted (data reached from two places)


def once(d, base):
    key = (id(d), base)
    if key in DONE:
        return False
    DONE.add(key)
    return True


# ------------------------------------------------------------------ containers (game/dvd.cpp, tools/drs.py)
TRANS_NONE, TRANS_EOF, TRANS_NEST = 0xFFFFFFFE, 0xFFFFFFFF, 4
ENTRY = {}                                   # entry tag -> converter(d, base, size); filled below
NEUTRAL = set()                              # tags whose data reads the same in either byte order (kept as is)
TAGS = {}                                    # tag -> entries seen (--tags)


def body(d, base, size):
    """Container body: u32 count, rel_offset, 0, 0; u32 ofs[count]; char tag[count][4]. Entries run to the next
    offset (or rel_offset / the body end); each known tag is converted in place."""
    n, rel = be32(d, base), be32(d, base + 4)
    if not 1 <= n <= 0x1000 or be32(d, base + 8) or be32(d, base + 12):
        raise ValueError("not a container body at %#x" % base)
    ofs = [be32(d, base + 16 + 4 * i) for i in range(n)]
    tags = [bytes(d[base + 16 + 4 * n + 4 * i:base + 20 + 4 * n + 4 * i]).rstrip(b"\0").decode("latin-1")
            for i in range(n)]
    end = rel or size
    for i in range(n):
        e = min((o for o in ofs if o > ofs[i]), default=end)
        fn = SLOT_CONV.get((CUR_FILE[0], i)) or ENTRY.get(tags[i])
        TAGS[tags[i]] = TAGS.get(tags[i], 0) + 1
        if fn and ofs[i] and e > ofs[i] and once(d, base + ofs[i]):   # entries can share data: convert once
            try:
                fn(d, base + ofs[i], e - ofs[i])
            except ValueError as ex:             # checked before any byte is swapped: report, blank the tag
                SKIPPED.append("%s@%#x (%s)" % (tags[i], base + ofs[i], ex))
                d[base + 16 + 4 * n + 4 * i:base + 20 + 4 * n + 4 * i] = bytes(4)
        elif not fn and tags[i] and tags[i] not in NEUTRAL and (CUR_FILE[0], i) not in SLOT_CONV:
            # no converter yet: blank the tag, GetDataExt then reports the entry missing (the loaders skip it)
            # instead of the game parsing big-endian data. Entries read by slot number are not affected.
            d[base + 16 + 4 * n + 4 * i:base + 20 + 4 * n + 4 * i] = bytes(4)
    if rel and rel + 0x40 <= size and once(d, base + rel):
        module_header(d, base + rel)
    sw32(d, base, 2)
    sw32(d, base + 16, n)
    return d


def module_header(d, o):
    """The REL module after a container's entries (player, weapon, enemy and room code): the game reads its header
    (bssSize before DLL_Link; port/src/psp/rel.cpp the id). Only the header is swapped: the code is linked natively."""
    ver = be32(d, o + 0x1C)
    sw32(d, o, 12)                           # info (id .. version), bssSize, relOffset, impOffset, impSize
    sw32(d, o + 0x34, 3)                     # prolog, epilog, unresolved (the four u8 section numbers stay)
    if ver >= 2:
        sw32(d, o + 0x40, 2)                 # align, bssAlign
    if ver >= 3:
        sw32(d, o + 0x48)                    # fixSize


def hakase_records(d):
    """Swap the 1 KB part header's records (sound parts -> TRANS_NONE); returns [(type, size, ofs)] (pre-swap)."""
    o = 0x20
    parts = []
    while True:
        t = be32(d, o)
        if t in (TRANS_NEST, 1, 2):          # nested sound bank, sound block, sound PCM: sound is cut
            struct.pack_into(">I", d, o, TRANS_NONE)
            t = TRANS_NONE
        parts.append((t, be32(d, o + 4), be32(d, o + 12)))
        sw32(d, o, 8)
        o += 32
        if t == TRANS_EOF or o >= 0x400:
            break
    return parts


def hakase(d):
    """1 KB part header (DvdHeader records of 8 u32 from 0x20 to type -1) + parts. Type 0 parts holding a container
    body are converted; the nested sound bank (TRANS_NEST) becomes TRANS_NONE (sound is cut on the PSP)."""
    parts = hakase_records(d)
    for t, size, ofs in parts:
        if t == 0 and size >= 0x20 and not d[ofs:ofs + 1].isdigit() and be32(d, ofs + 8) == 0:
            if d[ofs:ofs + 16].split(b"\t")[0].isalnum() and b"\t" in d[ofs:ofs + 16]:
                raise ValueError("yz2-compressed body (rooms: not converted yet)")
            body(d, ofs, size)
    return d


def sizetbl(d):
    """etc/sizetbl.dat (cDvd::FileExistCheck): u32 count, {char name[8]; u32 size; u32 0}[count]."""
    n = be32(d, 0)
    sw32(d, 0)
    for i in range(n):
        sw32(d, 4 + 16 * i + 8, 2)
    return d


def esl(d):
    """etc/*.esl enemy lists (stage.cpp readEmList -> pG->Em_list, global.h EM_LIST): 0x20-byte entries, no header:
    u8 be_flag, id, type, set; u32 flag; u16 hp; u8 x2; s16 pos[3], rot[3]; u16 room; s16 Guard_r; 4 pad."""
    if len(d) % 0x20:
        raise ValueError("ESL size %#x" % len(d))
    for o in range(0, len(d), 0x20):
        sw32(d, o + 4)
        sw16(d, o + 8)
        sw16(d, o + 0xC, 8)
    return d


def sound(d):
    """Sound-only containers (*.snd, bgm/*.dat): the header with every part skipped; the data is dropped."""
    return hakase(d)[:0x400]


def roominfo(d):
    """debug/roomInfo.dat (room_jmp.h): u32 nstage, u32 ofs[nstage] (0 = none); per stage u32 count +
    CRoomInfo[count] {u16 flag, u16 roomNo (stage << 8 | room); f32 pos[3], angle; u32 name, person, person2}.
    The header's u8 stage / room view of roomNo is reordered for little-endian (prep.py)."""
    n = be32(d, 0)
    ofs = [be32(d, 4 + 4 * i) for i in range(n)]
    sw32(d, 0, 1 + n)
    for o in ofs:
        if not o:
            continue
        cnt = be32(d, o)
        sw32(d, o)
        for k in range(cnt):
            e = o + 4 + 0x20 * k
            sw16(d, e, 2)
            sw32(d, e + 4, 7)
    return d


def room(d):
    """St*/rNNN.das: the yz2-compressed room body decompressed (decomp tools/motion/yz2.py) and converted, stored as
    "RAW\\t<size>\\n" + the body at +0x20 (the patched Yz2DecodeSet / Yz2DecodeExec copy it); sound part skipped."""
    sys.path.insert(0, os.path.join(ROOT, "decomp", "tools", "motion"))
    import yz2
    size = be32(d, 0x24)
    raw, packed, used = yz2.decode(bytes(d), 0x400)
    b = bytearray(raw) + bytearray(-len(raw) & 0x1F)
    body(b, 0, len(raw))
    hdr = bytearray(d[:0x400])
    tag = b"RAW\t%x\n" % len(raw)
    blob = tag + bytes(0x20 - len(tag)) + b
    struct.pack_into(">I", hdr, 0x24, len(blob))
    out = hdr + blob
    hakase_records(out)
    return out


def bare(d):
    """ss/*.dat, st*/rNNN_NN.dat: a container body alone."""
    return body(d, 0, len(d))


def mdt(d, base, size):
    """Message data (mes.cpp MessageData::getAddr): u32 nlang, u32 ofs[nlang] -> per language MesTblBlock
    {u32 x0; u32 count; u32 ofs[count]} then the messages as u16 codes up to the next block."""
    n = be32(d, base)
    if not 1 <= n <= 16:
        raise ValueError("MDT at %#x: %d languages" % (base, n))
    blocks = sorted(set(be32(d, base + 4 + 4 * i) for i in range(n)))
    ends = blocks[1:] + [size]
    for b, e in zip(blocks, ends):
        o = base + b                            # MesTblBlock {u32 x0; u32 count; u32 ofs[count]}
        cnt = be32(d, o + 4)
        if e - b < 8 or cnt > 0x4000 or 8 + 4 * cnt > e - b:
            print("conv: MDT at %#x: block %#x (%#x bytes) skipped" % (base, b, e - b))
            continue
        sw32(d, o, 2 + cnt)
        text = 8 + 4 * cnt
        sw16(d, o + text, (e - b - text) // 2)
    sw32(d, base, 1 + n)


def smd(d, base, size):
    """Scroll (room model) data, scroll.h cSmd: u8 Version, Flag; u16 nModel; u32 Bin / Tpl / Mot table offsets;
    Flag bit0: u32 nGroup, u32 num[nGroup] first; then cSmdWork[nModel] of 0x48 (f32 x9, u8 x4, u32 x8).
    The tables (u32 offsets from the table) are as long as the highest id a work uses; their TPLs are converted, the
    bins (models) and motions by their own converters."""
    flag, nmodel = d[base + 1], be16(d, base + 2)
    bt, tt, mt = be32(d, base + 4), be32(d, base + 8), be32(d, base + 12)
    sw16(d, base + 2)
    sw32(d, base + 4, 3)
    w = base + 0x10
    n = nmodel
    if flag & 1:
        ng = be32(d, w)
        nums = [be32(d, w + 4 + 4 * i) for i in range(ng)]
        sw32(d, w, 1 + ng)
        w += 4 + 4 * ng                         # the group counts are the block files' works (r100_NN.dat)
    nbin = ntpl = nmot = 0
    bscale = {}                                  # model -> the largest scale it is placed with (GE sidecar splitting)
    for k in range(n):
        e = w + 0x48 * k
        bid, tid, mid, wno = d[e + 0x24], d[e + 0x25], d[e + 0x26], d[e + 0x27]
        sc = max(abs(v) for v in struct.unpack_from(">3f", d, e + 0x18))
        if bid != 0xFF and sc == sc and sc < 1e4:
            bscale[bid] = max(bscale.get(bid, 0), sc)
        fl = be32(d, e + 0x44)
        if wno != 0xFF and not fl & 0x10:
            if bid != 0xFF:
                nbin = max(nbin, bid + 1)
            if tid != 0xFF:
                ntpl = max(ntpl, tid + 1)
            if mid != 0xFF and not fl & 0x40:
                nmot = max(nmot, mid + 1)
        sw32(d, e, 9)
        sw32(d, e + 0x28, 8)
    for tbl, cnt, fn in ((bt, nbin, "BIN"), (tt, ntpl, "TPL"), (mt, nmot, "FCV")):
        if not tbl or tbl >= size:
            continue
        first = be32(d, base + tbl)
        if first and first % 4 == 0:
            cnt = min(cnt, first // 4)          # the table ends where its first entry starts
        offs = [be32(d, base + tbl + 4 * i) for i in range(cnt)]
        sw32(d, base + tbl, cnt)
        conv = ENTRY.get(fn)
        if fn == "BIN":
            for i, o in enumerate(offs):
                if o and i in bscale:
                    k = (id(d), base + tbl + o)
                    gemodel.SCALE[k] = max(gemodel.SCALE.get(k, 0), bscale[i])
        for o in sorted(set(offs)):
            if conv and o and once(d, base + tbl + o):
                nxt = min([x for x in offs if x > o] + [size - tbl])
                conv(d, base + tbl + o, nxt - o)


MODEL_V_NEW, MODEL_V_OLD = 0x20030818, 0x20010801


def model_bin(d, base, size):
    """Model .bin (model.h cModelData; layout in decomp tools/motion/meshbin.py). Little-endian: the header, the
    parts records (ModelDataHead: u32 byte view + Vec), the vertex / normal / texcoord arrays (the CPU skins and
    shapes them; gx.c reads indexed array data natively), extended weights, blend / flip / shape tables and the part
    headers' size words. Big-endian: the display lists (GX command stream: opcode, u16 count, u16 indices)."""
    ver = be32(d, base + 0x3C)
    if ver not in (MODEL_V_NEW, MODEL_V_OLD):
        SKIPPED.append("BIN@%#x" % base)            # "BIN" is a generic tag: not every one is a model
        return
    ph, pclr, ptex, pw = (be32(d, base + o) for o in (0x00, 0x0C, 0x10, 0x14))
    nparts, ndl, pparts, flags = d[base + 0x19], be16(d, base + 0x1A), be32(d, base + 0x1C), be32(d, base + 0x20)
    wext, shape, vtx, nrm = be16(d, base + 0x2A), be32(d, base + 0x2C), be32(d, base + 0x30), be32(d, base + 0x34)
    nvtx, nnrm = be16(d, base + 0x38), be16(d, base + 0x3A)
    blend = flip = 0
    if ver == MODEL_V_NEW:
        blend, flip = be32(d, base + 0x40), be32(d, base + 0x44)
    sections = sorted(o for o in (ph, pclr, ptex, pw, pparts, shape, vtx, nrm, blend, flip) if o) + [size]
    nxt = lambda o: min(x for x in sections if x > o)
    # header
    sw32(d, base, 6)
    sw16(d, base + 0x1A)
    sw32(d, base + 0x1C, 3)
    sw16(d, base + 0x2A)
    sw32(d, base + 0x2C, 3)
    sw16(d, base + 0x38, 2)
    sw32(d, base + 0x3C, 3 if ver == MODEL_V_NEW else 1)
    if ph:
        sw32(d, base + ph, 4 * nparts)
    if vtx:
        sw16(d, base + vtx, 4 * nvtx)
    if nrm and not flags & 0x20000000:
        sw16(d, base + nrm, 4 * nnrm)
    if ptex:
        sw16(d, base + ptex, (nxt(ptex) - ptex) // 2)
    if pw and wext > 0xFF:
        for k in range(wext):
            sw16(d, base + pw + 12 * k, 4)
    p = pparts
    for _ in range(ndl if pparts else 0):
        n = be32(d, base + p + 0x18)
        sw32(d, base + p + 0x18, 2)
        p += 0x20 + ((n + 31) & ~31)
    if blend:
        cnt = be32(d, base + blend)
        sw32(d, base + blend)
        sw16(d, base + blend + 4, 4 * cnt)
    if flip:
        cnt = be32(d, base + flip)
        sw32(d, base + flip)
        sw16(d, base + flip + 4, cnt)
    if shape:                                   # u32 count; tbl = +4: {u32 ofs from tbl, s32 num}[count]; deltas
        cnt = be32(d, base + shape)
        tbl = base + shape + 4
        ents = [(be32(d, tbl + 8 * i), be32(d, tbl + 4 + 8 * i)) for i in range(cnt)]
        sw32(d, base + shape, 1 + 2 * cnt)
        for o, num in ents:
            sw16(d, tbl + o, 4 * num)
    gemodel.model(d, base, size)                 # GE-ready geometry for the sidecar (port/tools/gemodel.py)


ENTRY["TPL"] = lambda d, base, size: tpl(d, base)
ENTRY["BIN"] = model_bin
ENTRY["SMD"] = smd
ENTRY["MDT"] = mdt


# Fcc key layouts (decomp tools/motion/fcv.py): type -> field sizes (value, in-tangent, out-tangent)
FCC = {0: (4, 4, 4), 1: (4, 2, 2), 2: (4, 1, 1), 4: (2, 4, 4), 5: (2, 2, 2), 6: (2, 1, 1),
       8: (1, 4, 4), 9: (1, 2, 2), 10: (1, 1, 1), 15: (4,)}


def motion(d, base, size):
    """FCV (MotionData, layout in decomp tools/motion/fcv.py): u16 maxFrame, u8 n, u16 kind[n], u8 parts[n], pad,
    u32 size, u32 keyOfs[n]; per joint 3 axes of {u16 k, u16 frame[k], key[k]}. Swapped in place, field by field
    (motion.cpp's byte-wise key readers then read native order). A few motions on the disc have joints whose key
    block runs past the entry: those blocks are left alone (the game reads the same bytes either way)."""
    nj = d[base + 2]
    kinds = struct.unpack_from(">%dH" % nj, d, base + 3)
    sw16(d, base)
    sw16(d, base + 3, nj)                    # odd offset: _swap handles any alignment
    o = base + ((3 + 3 * nj + 3) & ~3)
    if not nj:
        sw32(d, base + 4)
        return
    sw32(d, o)
    ofs = struct.unpack_from(">%dI" % nj, d, o + 4)
    sw32(d, o + 4, nj)
    end = base + size
    for i in range(nj):
        fields = FCC.get(kinds[i] >> 12)
        p = base + ofs[i]
        if fields is None or not once(d, p):
            continue
        ks = sum(fields)
        for _ in range(3):
            if p + 2 > end:
                break
            k = struct.unpack_from(">H", d, p)[0]
            if p + 2 + 2 * k + ks * k > end:
                break
            sw16(d, p, 1 + k)
            p += 2 + 2 * k
            for _ in range(k):
                for fs in fields:
                    if fs == 4:
                        sw32(d, p)
                    elif fs == 2:
                        sw16(d, p)
                    p += fs


def seq(d, base, size):
    """SEQ (motion sequence table): u16 count, u8 flags, u8 pad, {u16 frame, u8 se, u8 free}[count]."""
    n = be32(d, base) >> 16
    if 4 + 4 * n > size:
        raise ValueError("SEQ at %#x: %d keys" % (base, n))
    sw16(d, base)
    for i in range(n):
        sw16(d, base + 4 + 4 * i)


def shd(d, base, size):
    """SHD (shadow.h ShdHeader, shadow receiver placements): u8 version, u8, u16 num, u32 tblOfs, pad to 0x10;
    ShdEntry[num] of 0x48 (Vec pos, rot, scale; u8 model, x25, shdCol; pad); at tblOfs u32 offsets (from the table)
    of model bins, as many as the highest model index used (bounded by the first entry)."""
    if d[base] > 0x41:
        raise ValueError("SHD at %#x: version %#x" % (base, d[base]))
    num, tbl = be16(d, base + 2), be32(d, base + 4)
    sw16(d, base + 2)
    sw32(d, base + 4)
    nmod = 0
    for i in range(num):
        e = base + 0x10 + 0x48 * i
        nmod = max(nmod, d[e + 0x24] + 1)
        sw32(d, e, 9)
    if not num or not tbl or tbl >= size:
        return
    first = be32(d, base + tbl)
    if first and first % 4 == 0:
        nmod = min(nmod, first // 4)
    offs = [be32(d, base + tbl + 4 * i) for i in range(nmod)]
    sw32(d, base + tbl, nmod)
    for o in sorted(set(offs)):
        if o and once(d, base + tbl + o):
            nxt = min([x for x in offs if x > o] + [size - tbl])
            model_bin(d, base + tbl + o, nxt - o)


def sat_file(d, o, end):
    """One collision file (atari.h cSatFile): u8 version (0xFF), u8, u16 nVertex, nNormal, nEdge, x8, nPolygon,
    nFloor, nSlope, nWall, nBlock; Vec vtx[nVertex], nrm[nNormal], edge[nEdge]; SAT_POLY[nPolygon] (u16 x8, u32
    status); then the cSatBlock tree: {Vec min, size; u16 nFloor, nSlope, nWall, flag; u32 next (relative, 0 =
    last); flag bit0 ? a child block : u16 idx[nFloor + nSlope + nWall]}."""
    nv, nn, ne, _, npoly = struct.unpack_from(">5H", d, o + 2)
    if o + 0x14 + 12 * (nv + nn + ne) + 0x14 * npoly > end:
        raise ValueError("SAT file at %#x: tables run past the entry" % o)
    sw16(d, o + 2, 9)
    v = o + 0x14
    nvec = nv + nn + ne
    sw32(d, v, 3 * nvec)
    p = v + 12 * nvec
    for _ in range(npoly):
        sw16(d, p, 8)
        sw32(d, p + 0x10)
        p += 0x14
    todo = [p]
    while todo:
        b = todo.pop()
        while b + 0x24 <= end and once(d, b):
            nf, ns, nw, fl = struct.unpack_from(">4H", d, b + 0x18)
            nxt = be32(d, b + 0x20)
            sw32(d, b, 6)
            sw16(d, b + 0x18, 4)
            sw32(d, b + 0x20)
            if fl & 1:
                todo.append(b + 0x24)
            else:
                sw16(d, b + 0x24, nf + ns + nw)
            if not nxt:
                break
            b += nxt


def sat(d, base, size):
    """SAT / EAT (scenario / effect collision): one cSatFile (version 0xFF or 0x20), or a cSatHeader (0x80: u8 x4,
    u32 ofs[] from the header, as many as fit before the first file) of several."""
    end = base + size
    if d[base] in (0xFF, 0x20):              # a file (version 0x20 in the newer rooms)
        sat_file(d, base, end)
        return
    if d[base] != 0x80:
        raise ValueError("SAT at %#x: version %#x" % (base, d[base]))
    first = be32(d, base + 4)
    n = (first - 4) // 4 if 4 < first < size else 0
    offs = [be32(d, base + 4 + 4 * i) for i in range(n)]
    offs = [x for x in offs if 0 < x < size]
    sw32(d, base + 4, n)
    for x in sorted(set(offs)):
        if once(d, base + x):
            sat_file(d, base + x, end)


def cns(d, base, size):
    """CNS (cons.cpp ConsRoom, room pool sizes): u32 num, u32 bits[(num >> 5) + 1], u32 values[num]."""
    n = be32(d, base)
    words = 1 + (n >> 5) + 1 + n
    if 4 * words > size:
        raise ValueError("CNS at %#x: %d entries" % (base, n))
    sw32(d, base, words)


def itm(d, base, size):
    """ITM (item_model.cpp ItemModelPack): u32 x0, ofsId, ofsBin, ofsTpl; at ofsId {u32 num; {u16 id, pad; u32}
    [num]}; at ofsBin / ofsTpl {u32 num; u32 ofs[num]} (offsets from that table) of model bins / TPLs."""
    oid, obin, otpl = be32(d, base + 4), be32(d, base + 8), be32(d, base + 12)
    sw32(d, base, 4)
    n = be32(d, base + oid)
    sw32(d, base + oid)
    for i in range(n):
        sw16(d, base + oid + 4 + 8 * i, 2)
        sw32(d, base + oid + 8 + 8 * i)
    for tbl, fn in ((obin, model_bin), (otpl, lambda d, b, sz: tpl(d, b))):
        t = base + tbl
        k = be32(d, t)
        offs = [be32(d, t + 4 + 4 * i) for i in range(k)]
        sw32(d, t, 1 + k)
        for o in sorted(set(offs)):
            if o and once(d, t + o):
                nxt = min([x for x in offs if x > o] + [size - tbl])
                fn(d, t + o, nxt - o)


def uwf(d, base, size):
    """UWF (id_sys.h screen id table, IDSystem::set): char version[4] ("1.00" / "2.00"), u8 group, u8 nUnit, u8 x2;
    units of 0x88 (v1) / 0x8C (v2): bytes, Vec pos, vtx[4], f32 sizeX, sizeY (17 words from 0x14), colours, Vec
    rot, bytes, u32 ofs[6] (from the table: path0 = FUNC_PATH_PTR {s8 order, pad, s8 n; Vec[n]}, path1 = a work
    buffer FuncPathParametrize fills, curve[4] = HERMITE_1_PTR {s32 n; {f32 T, Q, dQ[2]}[n]})."""
    v2 = d[base] != ord("1")
    n, es = d[base + 5], 0x8C if v2 else 0x88
    rot, ofs = (0x60, 0x74) if v2 else (0x5C, 0x70)
    for i in range(n):
        u = base + 8 + es * i
        if u + es > base + size:
            raise ValueError("UWF at %#x: %d units" % (base, n))
        sw32(d, u + 0x14, 17)
        sw32(d, u + rot, 3)
        offs = struct.unpack_from(">6I", d, u + ofs)
        sw32(d, u + ofs, 6)
        p0 = offs[0]
        if p0 and p0 + 8 <= size and once(d, base + p0):
            sw32(d, base + p0 + 8, 3 * max(0, struct.unpack_from("b", d, base + p0 + 7)[0]))
        for c in offs[2:]:
            if c and c + 4 <= size and once(d, base + c):
                k = be32(d, base + c)
                if 0 <= k and c + 4 + 16 * k <= size:
                    sw32(d, base + c, 1 + 4 * k)


# cLightWork.sub (light.h LIT0X_MOVE_FREE, by the light's Id): (offset, size, count) of the multi-byte fields
LIT_SUB = {2: ((0, 4, 4),), 3: ((0, 4, 3),), 4: ((0, 2, 1), (4, 2, 2), (0xC, 4, 3)), 5: ((0, 4, 2),),
           6: ((0, 4, 3),), 7: ((0, 4, 6),)}


def lit(d, base, size):
    """LIT (light.h cLit): u16 nCut, u8 version, u8 nMaxLight, u32 ofs[nCut] (from the file, 0 = none); each cut a
    cLightEnv (0x104: colours, u32 nLight, 2 FOG {u32 type, f32 start, end, colour}, s32 focusZ, bytes, f32 far
    rate, bytes, f32 lod bias, colours) and nLight cLightWork (0x12C: bytes, Vec pos, f32 radius, colour, f32
    intensity, bytes, u32 parent, u16 x2, u32, a 0x40 spot block of 32-bit words, the 0x80 move block by Id, the
    0x40 path block). cLit::versionUp then upgrades old versions in place."""
    ncut = be16(d, base)
    if 4 + 4 * ncut > size:
        raise ValueError("LIT at %#x: %d cuts" % (base, ncut))
    offs = struct.unpack_from(">%dI" % ncut, d, base + 4)
    sw16(d, base)
    sw32(d, base + 4, ncut)
    for o in sorted(set(offs)):
        c = base + o
        if not o or o + 0x104 > size or not once(d, c):
            continue
        nl = be32(d, c + 4)
        if o + 0x104 + 0x12C * nl > size:
            raise ValueError("LIT cut at %#x: %d lights" % (c, nl))
        for f in (0x04, 0x08, 0x0C, 0x10, 0x18, 0x1C, 0x20, 0x28, 0x44, 0xF8):
            sw32(d, c + f)
        for j in range(nl):
            w = c + 0x104 + 0x12C * j
            sw32(d, w + 0x04, 4)                 # pos, radius
            sw32(d, w + 0x18)                    # intensity
            sw32(d, w + 0x20)                    # parent
            sw16(d, w + 0x24, 2)
            sw32(d, w + 0x28, 1 + 16)            # dummy word, the spot block
            for fo, fs, cnt in LIT_SUB.get(d[w + 2], ()):
                (sw32 if fs == 4 else sw16)(d, w + 0x6C + fo, cnt)


def cam(d, base, size):
    """CAM (cam_ctrl.h, CameraControl::calcAddr): char version[4] ("B4xx"; "EMPT" = none), u8 nCdat, nAdat, nLdat,
    pad to 0x10; CUT_INFO[nAdat] (0x10: u8 attr, pad, u32 area ofs, cut ofs); AREA_DATA[nAdat] (0x30: bytes, f32 dir,
    bytes, f32 height, y, s32 nVer, u32 vertex ofs -> Vec[nVer]); CAMERA_DATA[nCdat] (0x34: bytes, Vec offset, u32
    frame ofs -> u16[n], f32 floor ratio, pad, s32 n, u32 ofs -> Vec campos[n], Vec target[n], f32 roll[n], fovy[n]);
    LERP_DATA[nLdat] (0x10: bytes, s32 frames). Offsets are from the file."""
    if bytes(d[base:base + 2]) != b"B4":
        return                                   # "EMPT": no camera data
    nc, na, nl = d[base + 4], d[base + 5], d[base + 6]
    o = base + 0x10
    if 0x10 + 0x10 * na + 0x30 * na + 0x34 * nc + 0x10 * nl > size:
        raise ValueError("CAM at %#x: %d/%d/%d records" % (base, nc, na, nl))
    for i in range(na):
        sw32(d, o + 0x10 * i + 8, 2)
    o += 0x10 * na
    for i in range(na):
        a = o + 0x30 * i
        nv, pv = struct.unpack_from(">iI", d, a + 0x28)
        sw32(d, a + 4)
        sw32(d, a + 0x20, 4)
        if pv and once(d, base + pv) and 0 <= nv and pv + 12 * nv <= size:
            sw32(d, base + pv, 3 * nv)
    o += 0x30 * na
    for i in range(nc):
        c = o + 0x34 * i
        n = struct.unpack_from(">i", d, c + 0x20)[0]
        pf = be32(d, c + 0x10)
        arrs = struct.unpack_from(">4I", d, c + 0x24)
        sw32(d, c + 4, 5)                        # offset, frame ofs, floor ratio
        sw32(d, c + 0x20, 5)                     # n, the four array offsets
        if n <= 0:
            continue
        if pf and once(d, base + pf) and pf + 2 * n <= size:
            sw16(d, base + pf, n)
        for a, words in zip(arrs, (3, 3, 1, 1)):
            if a and once(d, base + a) and a + 4 * words * n <= size:
                sw32(d, base + a, words * n)
    o += 0x34 * nc
    for i in range(nl):
        sw32(d, o + 0x10 * i + 8)


def efm_tables(d, base, size, oid, oobj):
    """EFF effect models (eff_sys.cpp): EffIdTbl at oid ({u32 n; {u16 id, x2; u32}[n]}), EffOfsTbl at oobj
    ({u32 n; u32 ofs[n]} from the table) of EffEfmEnt {u32 x0, ofsModel, ofsTpl, ofsMot, ofsX} (from the entry):
    model .bin, TPL, motion; the extra block stays."""
    if oid and oid + 4 <= size and once(d, base + oid):
        n = be32(d, base + oid)
        sw32(d, base + oid)
        for i in range(n):
            sw16(d, base + oid + 4 + 8 * i, 2)
            sw32(d, base + oid + 8 + 8 * i)
    t = base + oobj
    if not oobj or oobj + 4 > size or not once(d, t):
        return
    k = be32(d, t)
    offs = [be32(d, t + 4 + 4 * i) for i in range(k)]
    sw32(d, t, 1 + k)
    ents = sorted(set(o for o in offs if o))
    for j, o in enumerate(ents):
        e = t + o
        if not once(d, e):
            continue
        parts = struct.unpack_from(">5I", d, e)
        sw32(d, e, 5)
        end = (t + ents[j + 1]) if j + 1 < len(ents) else base + size
        subs = sorted(x for x in parts[1:] if x)
        bound = lambda x: min([e + y for y in subs if y > x] + [end])
        om, ot, omot = parts[1], parts[2], parts[3]
        try:
            if om and once(d, e + om):
                model_bin(d, e + om, bound(om) - (e + om))
            if ot and once(d, e + ot):
                tpl(d, e + ot)
            if omot and once(d, e + omot):
                motion(d, e + omot, bound(omot) - (e + omot))
        except (ValueError, struct.error) as ex:
            SKIPPED.append("EFM@%#x (%s)" % (e, ex))


def tex_pack(d, base, size):
    """TEX (texture.h TexData, version 3: ofsId, ofsTpl, ofsAnm at 4/8/0xC) and EFF (version 0xB, id_tex.cpp
    IdTexData: ofsId at 4, ofsTpl / ofsAnm at 0x18 / 0x1C; the effect tables between stay as they are: effects are
    cut, EspDataLoad refuses every pack). TexIdTbl {u32 n; {u16 id, x2; u32}[n]}, TexOfsTbl {u32 n; u32 ofs[n]}
    (from the table) of TPLs / TexAnms (u32 x2, u16 numTex)."""
    ver = be32(d, base)
    if ver == 3:
        oid, otpl, oanm = struct.unpack_from(">3I", d, base + 4)
        sw32(d, base, 4)
    elif ver == 0xB:
        oid = be32(d, base + 4)
        otpl, oanm = struct.unpack_from(">2I", d, base + 0x18)
        oobjid, oobj = be32(d, base + 0x14), be32(d, base + 0x2C)
        sw32(d, base, 12)                    # the effect script tables (est / sst / path) stay: scripts are cut
        efm_tables(d, base, size, oobjid, oobj)
    else:
        raise ValueError("texture pack at %#x: version %#x" % (base, ver))
    if oid and oid + 4 <= size and once(d, base + oid):
        n = be32(d, base + oid)
        sw32(d, base + oid)
        for i in range(n):
            sw16(d, base + oid + 4 + 8 * i, 2)
            sw32(d, base + oid + 8 + 8 * i)
    for tbl, fn in ((otpl, lambda d, b, sz: tpl(d, b)), (oanm, None)):
        t = base + tbl
        if not tbl or tbl + 4 > size or not once(d, t):
            continue
        k = be32(d, t)
        offs = [be32(d, t + 4 + 4 * i) for i in range(k)]
        sw32(d, t, 1 + k)
        for o in sorted(set(offs)):
            if not o or not once(d, t + o):
                continue
            if fn:
                fn(d, t + o, 0)
            else:
                sw32(d, t + o, 2)
                sw16(d, t + o + 8)


def area_hit(d, o):
    """AREA_HIT_DATA (area.h, 0x30): u8 be_flag, type; u16 pad; f32 x 11 (xz4 / cylinder / eye trigger)."""
    sw16(d, o + 2)
    sw32(d, o + 4, 11)


def blk(d, base, size):
    """BLK (block.h): "BLK", u16 version 0x100, u8, u8 nBlock, u16 nArea, u16 nConnect, u32 ofsLink / ofsArea /
    ofsConnect; BlockLink[nBlock] (0xC, bytes); BlockArea[nArea] (0x38: u32 OT tag, AREA_HIT_DATA, bytes);
    BlockConnect[nConnect] (0x14, bytes)."""
    if bytes(d[base:base + 4]) != b"BLK\0" or be16(d, base + 4) != 0x100:
        raise ValueError("BLK header")
    narea, oarea = be16(d, base + 8), be32(d, base + 0x10)
    if oarea + 0x38 * narea > size:
        raise ValueError("BLK areas past the end")
    sw16(d, base + 4)
    sw16(d, base + 8, 2)
    sw32(d, base + 0xC, 3)
    for i in range(narea):
        o = base + oarea + 0x38 * i
        sw32(d, o)
        area_hit(d, o + 4)


def smx(d, base, size):
    """SMX (scroll.h cSmxData): 0x10 header (u8 version, nData, 2 pad; u32 x 3), cSmxWork[nData] (0x90): u8 ModelNo,
    Id, OtType, CullMode; u32 LitSelectMask, Flag; u32 MaterialColor (a GXColor: bytes stay); Free[0x74] (the type's
    mover work: f32 words, type 1 = Vec + u8 flag); u32 SpecularColor (GXColor, stays); f32 TexU, TexV."""
    n = d[base + 1]
    if 0x10 + 0x90 * n > size:
        raise ValueError("SMX entries past the end")
    sw32(d, base + 4, 3)
    for i in range(n):
        o = base + 0x10 + 0x90 * i
        sw32(d, o + 4, 2)
        sw32(d, o + 0x10, 3 if d[o + 1] == 1 else 0x74 // 4)
        sw32(d, o + 0x88, 2)


# SCE_AT payloads (sce_at.h, at +0x5C, 0x40 bytes) by area type: (offset, size, count) runs to swap
AT_PAYLOAD = {
    0: ((0, 4, 16),),                                   # normal: model pointers
    1: ((0, 4, 4), (0x14, 4, 1), (0x1C, 4, 1)),         # door: pos, ang, exit func / param
    3: ((0, 4, 7), (0x1C, 2, 4), (0x2A, 2, 1), (0x2C, 4, 4)),   # item
    4: ((2, 2, 1),),                                    # flag
    5: ((0, 2, 2), (6, 2, 1)),                          # message
    8: ((0, 4, 1),),                                    # save
    9: ((0, 2, 1),),                                    # shadow display
    10: ((0, 4, 1), (8, 4, 2)),                         # damage
    11: ((0, 4, 2), (0xC, 4, 4)),                       # scenario collision
    12: ((0, 4, 4), (0x14, 4, 2)),                      # camera control
    13: ((0, 4, 12),),                                  # field info
    15: ((0, 4, 2),),                                   # special key
    16: ((0, 4, 4),),                                   # ladder
    17: ((0, 2, 2),),                                   # item use
    18: ((4, 4, 12),),                                  # hide
    19: ((0, 4, 4),),                                   # position jump
}


def aev(d, base, size):
    """AEV / ITA (sce_at.h): "AEV"/"ITA", u16 version, u16 num, 8 pad; SCE_AT_DATA / SCE_AT_ITEM[num] (0x9C): u32 OT
    tag, AREA_HIT_DATA, bytes 0x34-0x3B, u32 pParam / pFunc, bytes 0x44-0x4B, u32 pParent, s16 parts_no, bytes;
    the payload at 0x5C by area type (ITA: always the item payload)."""
    magic = bytes(d[base:base + 4])
    n = be16(d, base + 6)
    if magic not in (b"AEV\0", b"ITA\0") or 0x10 + 0x9C * n > size:
        raise ValueError("AEV/ITA header")
    sw16(d, base + 4, 2)
    for i in range(n):
        o = base + 0x10 + 0x9C * i
        typ = 3 if magic == b"ITA\0" else d[o + 0x35]
        sw32(d, o)
        area_hit(d, o + 4)
        sw32(d, o + 0x3C, 2)
        sw32(d, o + 0x4C)
        sw16(d, o + 0x50)
        for off, sz, cnt in AT_PAYLOAD.get(typ, ((0, 4, 16),)):
            (sw32 if sz == 4 else sw16)(d, o + 0x5C + off, cnt)


ENTRY["AEV"] = aev
ENTRY["ITA"] = aev
ETM_EXT = {"bin": model_bin, "tpl": lambda d, b, sz: tpl(d, b), "fcv": motion, "seq": seq, "eff": tex_pack}


def etm(d, base, size):
    """ETM (EtcModel.cpp EtcArc): u32 num, pad to 0x20; files {u32 size, u32 kind, pad, char name[0x20] at 0x20, data at
    0x40}, each `size` bytes; the data converted by the name's extension (model, TPL, motion, sequence, effect pack)."""
    n = be32(d, base)
    o = base + 0x20
    files = []
    for _ in range(n):
        sz = be32(d, o)
        if sz < 0x40 or o + sz > base + size:
            raise ValueError("ETM file past the end")
        files.append((o, sz, bytes(d[o + 0x20:o + 0x40]).split(b"\0")[0].decode("latin-1")))
        o += sz
    sw32(d, base)
    for o, sz, name in files:
        sw32(d, o, 2)
        fn = ETM_EXT.get(name.rsplit(".", 1)[-1].lower())
        if fn and once(d, o + 0x40):
            try:
                fn(d, o + 0x40, sz - 0x40)
            except ValueError as ex:
                SKIPPED.append("ETM:%s (%s)" % (name, ex))
        elif not fn:
            SKIPPED.append("ETM:%s" % name)


def ets(d, base, size):
    """ETS (etc_model.h EtcList): u16 num, pad to 0x10; ETS_DATA[num] (0x28): u16 id, u16 no, Vec scale, Vec ang,
    Vec pos."""
    n = be16(d, base)
    if 0x10 + 0x28 * n > size:
        raise ValueError("ETS past the end")
    sw16(d, base)
    for i in range(n):
        o = base + 0x10 + 0x28 * i
        sw16(d, o, 2)
        sw32(d, o + 4, 9)


ENTRY["ETM"] = etm
ENTRY["ETS"] = ets
def rtp(d, base, size):
    """RTP (route_ck.h): u32 "2RTP", u16 mapped, nPoint, nLine, nNext; u32 point / line / next offsets;
    RTP_POINT[nPoint] (Vec, u16 offLine, nLine); RTP_LINE[nLine] (s16, u16); next table (s8, stays)."""
    if be32(d, base) != 0x32525450:
        raise ValueError("RTP id")
    npt, nln, opt, oln = be16(d, base + 6), be16(d, base + 8), be32(d, base + 0xC), be32(d, base + 0x10)
    if opt + 16 * npt > size or oln + 4 * nln > size:
        raise ValueError("RTP tables past the end")
    sw32(d, base)
    sw16(d, base + 4, 4)
    sw32(d, base + 0xC, 3)
    for i in range(npt):
        sw32(d, base + opt + 16 * i, 3)
        sw16(d, base + opt + 16 * i + 12, 2)
    sw16(d, base + oln, 2 * nln)


def sar(d, base, size):
    """SAR (light_area.cpp LightAreaHed): u32 num, pad to 0x10; LightAreaData[num] (0xD8): 4 bytes, AREA_HIT_DATA,
    u32 flag, bytes."""
    n = be32(d, base)
    if 0x10 + 0xD8 * n > size:
        raise ValueError("SAR past the end")
    sw32(d, base)
    for i in range(n):
        o = base + 0x10 + 0xD8 * i
        area_hit(d, o + 4)
        sw32(d, o + 0x34)


def emi(d, base, size):
    """EMI (embarrel.h EmiData): int n, pad; EmiEntry[n] (0x40) from 8: 4 bytes, Vec pos, f32 rotY."""
    n = be32(d, base)
    if 8 + 0x40 * n > size:
        raise ValueError("EMI past the end")
    sw32(d, base)
    for i in range(n):
        sw32(d, base + 8 + 0x40 * i + 4, 4)


def fse(d, base, size):
    """FSE (flr_at.h): "FSE", u16 version 0x103, u16 num, u8, u8, u16, u32; FLR_AT_DATA[num] (0x84) from 0x10:
    bytes, AREA_HIT_DATA at 0x14, the sound payload at 0x44 (sound is cut: stays)."""
    n = be16(d, base + 6)
    if bytes(d[base:base + 4]) != b"FSE\0" or 0x10 + 0x84 * n > size:
        raise ValueError("FSE header")
    sw16(d, base + 4, 2)
    sw16(d, base + 0xA)
    sw32(d, base + 0xC)
    for i in range(n):
        area_hit(d, base + 0x10 + 0x84 * i + 0x14)


ENTRY["RTP"] = rtp
ENTRY["SAR"] = sar
ENTRY["EMI"] = emi
ENTRY["FSE"] = fse
NEUTRAL.add("OSD")      # only stored (pG->pOsd), never read
def vib(d, base, size):
    """VIB (pad.h VibDataTbl): u32 num, u32 ofs[num] (from the table) -> VIB_INFO {u32 num; VIB_DATA[num]
    (u16 flag, delay, time; u8 start, end level)}."""
    n = be32(d, base)
    if 4 + 4 * n > size:
        raise ValueError("VIB table past the end")
    offs = [be32(d, base + 4 + 4 * i) for i in range(n)]
    sw32(d, base, 1 + n)
    for o in sorted(set(x for x in offs if x)):
        if o + 4 > size or not once(d, base + o):
            continue
        k = be32(d, base + o)
        sw32(d, base + o)
        for j in range(min(k, (size - o - 4) // 8)):
            sw16(d, base + o + 4 + 8 * j, 3)


ENTRY["VIB"] = vib
def light_path(d, base, size):
    """lightPath.h cLightPathHeader: u8 nPath, pad; u32 ofs[nPath] (from the header); the paths are bytes."""
    n = d[base]
    if 4 + 4 * n > size:
        raise ValueError("light path header past the end")
    sw32(d, base + 4, n)


# entries read by slot number whose tag says something else: (file, entry index) -> converter
SLOT_CONV = {("etc/core.das", 11): light_path}     # CORE_LIGHT_PATH (slot 0x0F), tagged "BIN"
ENTRY["BLK"] = blk
ENTRY["SMX"] = smx
ENTRY["TEX"] = tex_pack
ENTRY["EFF"] = tex_pack
ENTRY["CAM"] = cam
ENTRY["LIT"] = lit
ENTRY["UWF"] = uwf
ENTRY["CNS"] = cns
ENTRY["ITM"] = itm
ENTRY["SHD"] = shd
ENTRY["SAT"] = sat
ENTRY["EAT"] = sat
ENTRY["FCV"] = motion
ENTRY["SEQ"] = seq


CONVERTERS = [
    ("*.tpl", tpl),
    ("font/*.fnt", fnt),
    ("etc/sizetbl.dat", sizetbl),
    ("etc/*.esl", esl),
    ("debug/roominfo.dat", roominfo),
    ("*.snd", sound),
    ("bgm/bio4midi.dat", sound),
    ("bgm/doorse.dat", sound),
    ("st*/r*.das", room),
    ("*.das", hakase),
    ("*.drs", hakase),
    ("ss/*/*.dat", bare),
    ("st*/r*_*.dat", bare),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "disc"))
    ap.add_argument("--only")
    ap.add_argument("--tags", action="store_true", help="list the container entry tags seen and their converters")
    a = ap.parse_args()
    disc = Disc(a.image)
    done = 0
    for path in sorted(disc.files):
        if a.only and not fnmatch.fnmatch(path, a.only):
            continue
        for pat, fn in CONVERTERS:
            if fnmatch.fnmatch(path, pat):
                DONE.clear()
                gemodel.ENTRIES.clear()
                gemodel.SCALE.clear()
                SKIPPED.clear()
                CUR_FILE[0] = path
                try:
                    out = fn(disc.file(path))
                except Exception as e:     # report and go on: one bad file must not stop the rest
                    print("conv: %s: %s" % (path, e))
                    break
                if SKIPPED:
                    print("conv: %s: left as is: %s" % (path, " ".join(SKIPPED[:8]) + (" ..." if len(SKIPPED) > 8 else "")))
                dst = os.path.join(a.out, path)
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                with open(dst, "wb") as f:
                    f.write(out)
                ge = gemodel.sidecar()
                if ge:
                    with open(dst + ".ge", "wb") as f:
                        f.write(ge)
                elif os.path.exists(dst + ".ge"):
                    os.remove(dst + ".ge")
                done += 1
                break
    print("conv: %s, %d files converted -> %s" % (disc.id, done, a.out))
    print("conv: GE sidecars: %(lists)d display lists (%(lod)d with a far-view list), %(skipped)d not plain indexed lists; %(tex)d padded textures, %(tex_left)d left to the runtime decode; %(split_verts)d vertices added by splitting, %(tex_pairs)d colour + mask pairs" % gemodel.STATS)
    if a.tags:
        for t in sorted(TAGS, key=lambda t: -TAGS[t]):
            print("  %-4s %5d  %s" % (t or "''", TAGS[t], "converted" if t in ENTRY else "kept" if t in NEUTRAL or not t else "BLANKED"))


if __name__ == "__main__":
    sys.exit(main())
