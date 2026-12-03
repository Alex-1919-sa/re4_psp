#!/usr/bin/env python3
"""PS2 (SLUS-21134) models and textures in place of the GameCube ones, offline (docs/ps2_assets.md).

conv.py --ps2 calls hakase() for every .das / .drs before converting it: when the PS2 BIO4DAT.AFS has the same file
(em/pl00.drs <-> pl00.dat) with the same entry count and tags, every BIN (model) and TPL entry of the container body is
rebuilt in GameCube layout from the PS2 data, and the normal converters (conv.model_bin -> gemodel sidecar,
conv.tpl -> GE textures) run on it unchanged. All or nothing per file: BIN <-> TPL pairing is code-defined (several
BINs share one TPL), so a file whose models do not all convert keeps its GameCube data.

Models (meshbin.Mesh): the GameCube header, heads, blend and flip tables stay; vertices, normals, texcoords, skin
weights and display lists come from the PS2 VIF batches (strips with ADC restart flags -> triangle lists; winding by
the vertex normals, GameCube rule: (b - a) x (c - a) along the normals). PS2 part header: u8 ?, u8 ?, u8 ?, u8 nBones,
u8 bone[nBones] (the parts each palette slot / 4 names), padded to 16. Batch weight palette: {u32 slot x3, count}
{f32 w x3, ?} pairs; vertex V0.w = 2 x palette entry. A batch without a palette uses the previous one (VU memory).
Shape (face morph) tables are dropped: they index GameCube vertices (no PS2 morph data found).

Textures: the PS2 CLUT4 / CLUT8 / 32-bit data decoded (CSM1 CLUT order, alpha x2), written as single-level GX CMPR
entries. T4-eligible entries also register their native palette and swizzled GE T4 payload against the CMPR bytes;
conv.tpl uses that optional entry when unchanged, while the container remains valid CMPR if T4 is disabled or resized.

  ps2swap.py check [NAME ...]   convert in memory, print triangle counts PS2 / GC per model (default pl00 em10 wep00)
"""
import os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "decomp", "tools", "motion"))
import meshbin

AFS_PATH = os.path.join(ROOT, "build/ps2/iso/DATA/BIO4DAT.AFS")
T4 = {}                      # valid CMPR bytes -> (GE palette, T4 texels, width, height)
T4_BAD = set()               # payloads ambiguous across palettes/dimensions; keep these as ordinary CMPR
STATS = {"files": 0, "kept": 0, "models": 0, "textures": 0, "t4": 0}
LOG = []


class Afs:
    """BIO4DAT.AFS: u32 'AFS\\0', count, {ofs, size}[count], {name table ofs, size}; names 0x30 each (0x20 chars).
    Names repeat (language sets, size-0 placeholders): the first non-empty entry of a name wins."""
    def __init__(self, path=AFS_PATH):
        self.f = open(path, "rb")
        n = struct.unpack("<4xI", self.f.read(8))[0]
        t = struct.unpack("<%dI" % (2 * n), self.f.read(8 * n))
        self.ents = [(t[2 * i], t[2 * i + 1]) for i in range(n)]
        no, ns = struct.unpack("<II", self.f.read(8))
        self.f.seek(no)
        nb = self.f.read(ns)
        self.index = {}
        for i in range(n):
            name = nb[0x30 * i:0x30 * i + 0x20].split(b"\0")[0].decode("latin-1").lower()
            if self.ents[i][1] and name not in self.index:
                self.index[name] = i

    def get(self, name):
        i = self.index.get(name.lower())
        if i is None:
            return None
        o, s = self.ents[i]
        self.f.seek(o)
        return self.f.read(s)


_AFS = []


def afs():
    if not _AFS:
        _AFS.append(Afs())
    return _AFS[0]


# ------------------------------------------------------------------ containers
def parse_body(d, be):
    """container body -> (count, rel, [(tag, ofs)])"""
    e = ">" if be else "<"
    n, rel = struct.unpack_from(e + "II", d, 0)
    ofs = struct.unpack_from(e + "%dI" % n, d, 16)
    tags = [bytes(d[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i]).rstrip(b"\0").decode("latin-1") for i in range(n)]
    return n, rel, list(zip(tags, ofs))


def entry_bytes(d, ents, rel, i):
    o = ents[i][1]
    if not o:
        return b""
    end = min([x for _, x in ents if x > o] + ([rel] if rel else []) + [len(d)])
    return bytes(d[o:end])


def ps2_smd_tpl_bytes(container, smd_i, tpl_i=0):
    """Extract a native little-endian PS2 TPL referenced by an SMD table.

    SMD TplTblOfs points at an offset directory (not a count prefix); each
    nonzero offset is relative to that directory. This is used by r100's
    shared 55-entry room texture bank.
    """
    _n, rel, ents = parse_body(container, False)
    smd = entry_bytes(container, ents, rel, smd_i)
    table = struct.unpack_from("<I", smd, 8)[0]
    off = struct.unpack_from("<I", smd, table + 4 * tpl_i)[0]
    if not off:
        raise ValueError("SMD TPL directory entry %d is empty" % tpl_i)
    start = table + off
    return smd[start:]


def build_body(d, n, rel, ents, new):
    """big-endian body with entries `new` {index: bytes} replaced; untouched entries keep their bytes (shared data
    stays shared), the module (rel) moves to the end"""
    a32 = lambda x: (x + 31) & ~31
    out = bytearray(a32(16 + 8 * n))
    where = {}
    offs = []
    for i, (tag, o) in enumerate(ents):
        if i in new:
            out += bytes(a32(len(out)) - len(out))
            offs.append(len(out)); out += new[i]
        elif not o:
            offs.append(0)
        else:
            if o not in where:
                out += bytes(a32(len(out)) - len(out))
                where[o] = len(out); out += entry_bytes(d, ents, rel, i)
            offs.append(where[o])
    nrel = 0
    if rel:
        out += bytes(a32(len(out)) - len(out))
        nrel = len(out); out += d[rel:]
    out += bytes(a32(len(out)) - len(out))
    struct.pack_into(">IIII", out, 0, n, nrel, 0, 0)
    struct.pack_into(">%dI" % n, out, 16, *offs)
    for i, (tag, _o) in enumerate(ents):
        out[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i] = tag.encode("latin-1").ljust(4, b"\0")
    return bytes(out)


# ------------------------------------------------------------------ PS2 models
def ps2_parts(b):
    """[(record 12 bytes, bones, batches)]; batch = (palette [((bone ids), (weights), count)] or None, verts)
    vert = (V0 x y z w, V1 nx ny nz adc, V2 s t q flag) s16 lanes"""
    if struct.unpack_from("<I", b, 0x18)[0] not in (meshbin.VERSION_NEW, meshbin.VERSION_OLD):
        raise ValueError("PS2 model version %#x (big-endian entry?)" % struct.unpack_from("<I", b, 0x18)[0])
    nparts, pparts = b[0xA], struct.unpack_from("<I", b, 0xC)[0]
    recs = [(bytes(b[pparts + 16 * k:pparts + 16 * k + 12]), struct.unpack_from("<I", b, pparts + 16 * k + 12)[0])
            for k in range(nparts)]
    out = []
    for k, (rec, off) in enumerate(recs):
        end = min([o for _, o in recs if o > off] + [len(b)])
        nb = b[off + 3]
        bones = list(b[off + 4:off + 4 + nb])
        p = off + ((4 + nb + 15) & ~15)
        batches, pal, cur = [], None, None
        while p + 16 <= end:
            w0, _w1, v0, v1 = struct.unpack_from("<4I", b, p)
            qwc, pay = w0 & 0xFFFF, p + 16
            for v in (v0, v1):
                cmd, imm = v >> 24, v & 0xFFFF
                if cmd == 0x6C and imm == 0x8000:            # V4-32 at 0: weight palette
                    pal = []
                    for j in range(qwc // 2):
                        sa, sb, sc, cnt = struct.unpack_from("<4I", b, pay + 32 * j)
                        wa, wb, wc = struct.unpack_from("<3f", b, pay + 32 * j + 16)
                        pal.append(((sa >> 2, sb >> 2, sc >> 2), (wa, wb, wc), cnt))
                elif cmd == 0x6D and imm == 0x8021:          # V4-16 at 0x21: the vertices
                    n = (v >> 16) & 0xFF
                    verts = [tuple(struct.unpack_from("<4h", b, pay + 8 * (3 * i + j)) for j in range(3)) for i in range(n // 3)]
                    batches.append((pal, verts))
            p = pay + qwc * 16
            if (w0 >> 28) & 7 == 7:                          # DMA end
                break
        out.append((rec, bones, batches))
    return out


def ps2_mesh(b, g):
    """PS2 model bytes + the GameCube meshbin.Mesh of the same object -> a GameCube Mesh with the PS2 geometry"""
    shift = b[8]
    parts = ps2_parts(b)
    rigid = g.weight_palette_num <= 1
    vtx, nrm, tex, wts = {}, {}, {}, {}
    if rigid:
        wts = {i: i for i in range(len(g.weights))}
    m_parts = []
    for rec, bones, batches in parts:
        tris = []
        for pal, verts in batches:
            idx = []
            for v0, v1, v2 in verts:
                wi = 0
                if not rigid:
                    if pal is None:
                        raise ValueError("skinned batch without a weight palette")
                    ids, ws, cnt = pal[v0[3] >> 1]
                    inf = [(s, w) for s, w in zip(ids[:cnt], ws[:cnt]) if w > 0.0] or [(ids[0], 1.0)]   # weight-0 slots hold junk (em34: 30 of 12)
                    ids, ws, cnt = [s for s, _ in inf], [w for _, w in inf], len(inf)
                    bid = [bones[s] for s in ids[:cnt]] + [0] * (3 - cnt)
                    pct = [int(round(w * 100)) for w in ws[:cnt]] + [0] * (4 - cnt)
                    key = (tuple(bid), cnt, tuple(pct))
                    wi = wts.setdefault(key, len(wts))
                n8 = tuple(max(-127, min(127, int(round(c * 126 / 127)))) for c in v1[:3])   # GameCube normals are length 2 (|n| ~126 at 64 = 1), and the lighting expects that: length 1 halved the diffuse light (dark Leon, 2026-11-20)
                pi = vtx.setdefault((v0[0], v0[1], v0[2], wi), len(vtx))
                ni = nrm.setdefault(n8 + (wi,), len(nrm))
                ti = tex.setdefault((v2[0], v2[1]), len(tex))
                idx.append(((pi, ni, 0, ti), v0, v1[3]))
            for i in range(2, len(idx)):
                if idx[i][2]:                                # ADC: strip restart, no triangle
                    continue
                a, bb, c = idx[i - 2], idx[i - 1], idx[i]
                pa, pb, pc = a[1], bb[1], c[1]
                u = (pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]); w = (pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2])
                fn = (u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0])
                if fn == (0, 0, 0):
                    continue                                 # degenerate (strip joins)
                vn = [sum(nrm_of[k] for nrm_of in (verts[i - 2][1], verts[i - 1][1], verts[i][1])) for k in range(3)]
                if fn[0] * vn[0] + fn[1] * vn[1] + fn[2] * vn[2] < 0:
                    a, bb = bb, a
                tris.append((a[0], bb[0], c[0]))
        prims = [meshbin.Prim(meshbin.OP_TRIANGLES, [v for t in tris[k:k + 21000] for v in t]) for k in range(0, len(tris), 21000)]
        f = rec
        part = meshbin.Part(f[0], f[1], f[2], f[3], f[4], (f[5], f[6], f[7]), f[8], f[9], f[10], 0, f[11], len(tris), 0, prims)
        part.size = (part.stream_len() + 31) & ~31
        m_parts.append(part)
    if rigid:
        weights = list(g.weights)
    else:
        if len(wts) > 0xFF:
            raise ValueError("%d weight entries (> 255)" % len(wts))
        weights = [None] * len(wts)
        for (bid, cnt, pct), i in wts.items():
            weights[i] = meshbin.Weight(bid, cnt, pct)
    if len(vtx) > 0xFFFF or len(nrm) > 0xFFFF or len(tex) > 0xFFFF:
        raise ValueError("over 65535 vertices")
    inv = lambda dct: [k for k, _ in sorted(dct.items(), key=lambda kv: kv[1])]
    m = meshbin.Mesh(version=g.version, flags=g.flags | meshbin.FLAG_NRM_S8 | meshbin.FLAG_TEX_S16_CLR, shift=shift,
                     n_tex=struct.unpack_from("<H", b, 2)[0], weight_palette_num=len(weights) if not rigid else g.weight_palette_num,
                     weight_ext_num=0, x8=g.x8, heads=g.heads, vtx=inv(vtx), nrm=inv(nrm), clr=[0xFFFFFFFF],
                     tex=inv(tex), weights=weights, parts=m_parts, blend_table=g.blend_table, flip_table=g.flip_table,
                     shapes=None, fill=g.fill)
    return m


# ------------------------------------------------------------------ PS2 textures
# GS memory layouts (PS2 GS manual / PCSX2 GSTables). RE4 PS2 uploads PSMT4 / PSMT8 textures as PSMCT32 rectangles
# (TPL header +8 = CT32 width, +0xC = qwords), so the file holds GS-swizzled bytes (2026-11-20, coat / hair stripes).
_BLK32 = [[0, 1, 4, 5, 16, 17, 20, 21], [2, 3, 6, 7, 18, 19, 22, 23], [8, 9, 12, 13, 24, 25, 28, 29], [10, 11, 14, 15, 26, 27, 30, 31]]
_COL32 = [[0, 1, 4, 5, 8, 9, 12, 13], [2, 3, 6, 7, 10, 11, 14, 15]]
_BLK8 = _BLK32
_COL8 = [[0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54], [8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62],
         [33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23], [41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31]]
_BLK4 = [[0, 2, 8, 10], [1, 3, 9, 11], [4, 6, 12, 14], [5, 7, 13, 15], [16, 18, 24, 26], [17, 19, 25, 27], [20, 22, 28, 30], [21, 23, 29, 31]]
_COL4 = [[0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110],
         [16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126],
         [65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47],
         [81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63]]


def _ct32(x, y, bw):
    """PSMCT32 word address"""
    page = (y >> 5) * bw + (x >> 6)
    return page * 2048 + _BLK32[(y >> 3) & 3][(x >> 3) & 7] * 64 + ((y >> 1) & 3) * 16 + _COL32[y & 1][x & 7]


def _t8(x, y, tbw):
    """PSMT8 byte address (page 128 x 64, blocks 16 x 16, columns 16 x 4; odd columns: 4-texel halves swapped)"""
    page = (y >> 6) * max(tbw >> 1, 1) + (x >> 7)
    c = (y >> 2) & 3
    return page * 8192 + _BLK8[(y >> 4) & 3][(x >> 4) & 7] * 256 + c * 64 + _COL8[y & 3][(x ^ 4 if c & 1 else x) & 15]


def _t4(x, y, tbw):
    """PSMT4 nibble address (page 128 x 128, blocks 32 x 16, columns 32 x 4; odd columns: 4-texel halves swapped, checked on pl00)"""
    page = (y >> 7) * max(tbw >> 1, 1) + (x >> 7)
    c = (y >> 2) & 3
    return page * 16384 + _BLK4[(y >> 4) & 7][(x >> 5) & 3] * 512 + c * 128 + _COL4[y & 3][(x ^ 4 if c & 1 else x) & 31]


def gs_unswizzle(raw, w, h, psm, cw, tbw):
    """file bytes uploaded as a PSMCT32 rectangle cw wide -> linear PSMT4 / PSMT8 indices, w x h"""
    ch = len(raw) // 4 // cw
    mem = bytearray(max(len(raw) * 4, 1 << 16))
    bw = max(cw >> 6, 1)
    for y in range(ch):
        for x in range(cw):
            a = _ct32(x, y, bw) * 4
            if a + 4 > len(mem):
                mem.extend(bytes(a + 4 - len(mem)))
            mem[a:a + 4] = raw[4 * (y * cw + x):4 * (y * cw + x) + 4]
    if psm == 0x14:
        out = []
        for y in range(h):
            for x in range(w):
                n = _t4(x, y, tbw)
                out.append((mem[n >> 1] >> 4) if n & 1 else mem[n >> 1] & 15)
        return out
    return [mem[_t8(x, y, tbw)] for y in range(h) for x in range(w)]


def ps2_textures(d):
    """PS2 TPL -> [(w, h, [[r, g, b, a]] texels, palette or None, indices or None)]"""
    out = []
    for i in range(struct.unpack_from("<I", d, 4)[0]):
        o = 0x10 + 0x30 * i
        w, h = struct.unpack_from("<HH", d, o)
        po, co = struct.unpack_from("<II", d, o + 0x20)
        psm = (struct.unpack_from("<Q", d, o + 0x28)[0] >> 20) & 0x3F
        if psm in (0x13, 0x14):
            n = 16 if psm == 0x14 else 256
            raw = [list(struct.unpack_from("<4B", d, co + 4 * k)) for k in range(max(n, 32))]
            pal = [raw[(k & 0xE7) | ((k & 8) << 1) | ((k & 16) >> 1)] for k in range(n)]
            pal = [[r, g, b, min(255, a * 2)] for r, g, b, a in pal]
            qwc = struct.unpack_from("<I", d, o + 0xC)[0]
            raw = d[po:po + qwc * 16]
            if qwc * 16 >= 8192:   # one GS page or more: uploaded as a PSMCT32 rect w / 2 wide (GS swizzled)
                tbw = (struct.unpack_from("<Q", d, o + 0x28)[0] >> 14) & 0x3F
                idx = gs_unswizzle(raw, w, h, psm, w // 2, tbw)
            elif psm == 0x14:      # under a page: stored linear (pl00 gloves, 2026-11-20)
                idx = [(raw[i >> 1] >> 4) if i & 1 else raw[i >> 1] & 15 for i in range(w * h)]
            else:
                idx = list(raw[:w * h])
            out.append((w, h, [pal[v] for v in idx], pal if n == 16 else None, idx if n == 16 else None))
        elif psm == 0:
            img = [[d[po + 4 * k], d[po + 4 * k + 1], d[po + 4 * k + 2], min(255, d[po + 4 * k + 3] * 2)] for k in range(w * h)]
            out.append((w, h, img, None, None))
        else:
            raise ValueError("PS2 texture psm %#x" % psm)
    return out


def gc_tpl(d, gc=None, masks=frozenset()):
    """PS2 TPL bytes -> GameCube TPL (big-endian, CMPR entries; T4 data + T4 registry where eligible).
    gc: the GameCube TPL of the same slot (wrap modes by texture index)"""
    sys.path.insert(0, HERE)
    import texconv
    from quant import quantize
    texs = ps2_textures(d)
    n = len(texs)
    gcn = struct.unpack_from(">I", gc, 4)[0] if gc else 0
    def gcmask(k):
        """Whether the GC slot is already an indexed intensity/alpha texture."""
        if gc is None or k >= gcn:
            return False
        desc = struct.unpack_from(">I", gc, 8)[0]
        th = struct.unpack_from(">I", gc, desc + 8 * k)[0]
        return th != 0 and struct.unpack_from(">I", gc, th + 4)[0] in (0, 1, 2, 3)
    a32 = lambda x: (x + 31) & ~31
    hdr = bytearray(a32(12 + 8 * n + 0x24 * n))
    data = bytearray()
    struct.pack_into(">III", hdr, 0, 0x0020AF30, n, 12)
    for i, (w, h, img, pal, idx) in enumerate(texs):
        ws = wt = 1
        if i < gcn:
            th = struct.unpack_from(">I", gc, struct.unpack_from(">I", gc, 8)[0] + 8 * i)[0]
            ws, wt = struct.unpack_from(">II", gc, th + 0x10)
        cap = int(os.environ.get("TEX_CAP", "128"))     # conv.TEX_CAP: conv.tpl would resample the slot as CMPR
        if w > cap or h > cap:
            nw, nh = w, h
            while nw > cap or nh > cap:
                nw, nh = max(1, nw // 2), max(1, nh // 2)
            img, w, h, pal, idx = texconv._resize_rgba(img, w, h, nw, nh), nw, nh, None, None
        fmt = 14
        if i in masks and i > 0 and texs[i - 1][:2] == texs[i][:2] and w % 8 == 0 and h % 4 == 0 and gcmask(i):
            # an alpha_tex mask: GX I8 after its colour, so conv.tpl pairs them into one DXT3 (Leon's hair cards, 2026-11-20)
            # the mask is its RGB: pl00 hair has the soft strand gradient in RGB, only a hard cut-out in alpha (2026-11-20)
            lum = [(q[0] * 77 + q[1] * 150 + q[2] * 29) >> 8 for q in img]
            blob = bytes(lum[(by + y) * w + bx + x] for by in range(0, h, 4) for bx in range(0, w, 8) for y in range(4) for x in range(8))
            fmt = 1
        elif i + 1 in masks and i + 1 < n and texs[i + 1][:2] == texs[i][:2] and gcmask(i + 1):
            blob = texconv._cmpr_encode(img, w, h)   # a pair colour: real CMPR (conv.tpl reads it as the DXT3 source), no T4
        elif not (w & (w - 1) or h & (h - 1) or w < 32 or h < 8):
            if pal is None:
                pal, idx = quantize([list(p) for p in img], 16)
            lin = bytes(idx[k] | idx[k + 1] << 4 for k in range(0, w * h, 2))
            t4blob = bytes(texconv._swizzle(lin, w // 2, h))
            # Keep the container valid GX CMPR even if the optional T4 registry
            # is disabled, resized away, or ambiguous across source textures.
            blob = texconv._cmpr_encode(img, w, h)
            entry = ([list(c) for c in pal], t4blob, w, h)
            old = T4.get(blob)
            # Registry keys are exact CMPR bytes; ambiguous palettes or dimensions
            # cannot be represented by the sidecar hash, so keep ordinary CMPR.
            if blob in T4_BAD or (old and old != entry):
                T4_BAD.add(blob)
                T4.pop(blob, None)
                blob = texconv._cmpr_encode(img, w, h)
            else:
                T4[blob] = entry
            STATS["t4"] += 1
        else:
            blob = texconv._cmpr_encode(img, w, h)
        STATS["textures"] += 1
        th = 12 + 8 * n + 0x24 * i
        struct.pack_into(">II", hdr, 12 + 8 * i, th, 0)
        dofs = len(hdr) + len(data)
        struct.pack_into(">HHIIIIIIfBBBB", hdr, th, h, w, fmt, dofs, ws, wt, 1, 1, 0.0, 0, 0, 0, 0)
        data += blob + bytes(a32(len(blob)) - len(blob))
    return bytes(hdr + data)


# ------------------------------------------------------------------ files
def _bone_world(tab):
    """{parts_no: (parent, local offset)} -> {parts_no: model-space position} (heads hold offsets from the parent)"""
    out = {}
    def w(b, depth=0):
        if b not in out:
            par, c = tab[b]
            pw = w(par, depth + 1) if par in tab and par != b and depth < 128 else (0.0, 0.0, 0.0)
            out[b] = tuple(x + y for x, y in zip(pw, c))
        return out[b]
    for b in tab:
        w(b)
    return out


def rebind(m, gm, p):
    """PS2 skeletons differ from the GameCube one in places (pl00: hair and jacket cloth bones 64.. have other parents
    and positions). The GameCube heads and cloth tables (pl_cloth.cpp) stay, so every weight on a PS2 bone that does not
    match its GameCube bone moves to the GameCube bone whose segment (joint to child joint) is nearest the vertex
    (2026-11-20, Leon hair / jacket)."""
    if m.weight_palette_num <= 1:
        return m, 0
    ho = struct.unpack_from("<I", p, 4)[0]
    gt = {h.parts_no: (h.parent_no, tuple(h.center)) for h in gm.heads}
    pt = {}
    for k in range(len(gm.heads)):
        r = p[ho + 16 * k:ho + 16 * k + 16]
        pt.setdefault(r[0], (r[1], struct.unpack("<3f", r[4:16])))
    gw, pw = _bone_world(gt), _bone_world(pt)
    bad = {b for b in pt if b not in gt or pt[b][0] != gt[b][0] or max(abs(x - y) for x, y in zip(gw[b], pw[b])) > 0.5}
    if not bad:
        return m, 0
    gbad = {b for b in gt if b in bad}
    cand = gbad | {gt[b][0] for b in gbad if gt[b][0] in gt}
    segs = []
    for c in cand:
        kids = [k for k in gt if gt[k][0] == c and k != c]
        segs += [(c, gw[c], gw[k]) for k in kids] or [(c, gw[c], gw[c])]

    def near(v):
        best = None
        for c, a, b in segs:
            ab = [y - x for x, y in zip(a, b)]; av = [y - x for x, y in zip(a, v)]
            l2 = sum(t * t for t in ab)
            t = max(0.0, min(1.0, sum(x * y for x, y in zip(ab, av)) / l2)) if l2 else 0.0
            d = sum((a[i] + t * ab[i] - v[i]) ** 2 for i in range(3))
            if best is None or d < best[0]:
                best = (d, c)
        return best[1]

    s = 1.0 / (1 << m.shift)
    wts, vtx, moved = {}, [], 0
    for W in m.weights:
        wts.setdefault((tuple(W.ids), W.num, tuple(W.wht)), len(wts))
    for x, y, z, wi in m.vtx:
        W = m.weights[wi]
        if any(W.ids[j] in bad for j in range(W.num)):
            acc = {}
            for b, r in W.pairs():
                b = near((x * s, y * s, z * s)) if b in bad else b
                acc[b] = acc.get(b, 0.0) + r
            top = sorted(acc.items(), key=lambda kv: -kv[1])[:3]
            tot = sum(r for _, r in top)
            ids = tuple(b for b, _ in top) + (0,) * (3 - len(top))
            wht = tuple(int(round(100 * r / tot)) for _, r in top) + (0,) * (4 - len(top))
            wi = wts.setdefault((ids, len(top), wht), len(wts)); moved += 1
        vtx.append((x, y, z, wi))
    if len(wts) > 0xFF:
        raise ValueError("%d weight entries after the rebind (> 255)" % len(wts))
    weights = [None] * len(wts)
    for (ids, n, wht), i in wts.items():
        weights[i] = meshbin.Weight(ids, n, wht)
    m.vtx, m.weights, m.weight_palette_num = vtx, weights, len(weights)
    return m, moved


# GameCube entries kept per file (shortcut: hand-picked; upgrade when the PS2 hair can be drawn without blending).
# pl00: Leon's PS2 hair is one soft-masked shell made for blending (a solid dome under the PSP's alpha test); the GC hair
# TPL 3 and every BIN that uses it (2, 4, 5, 7, 8) stay GC (user, 2026-11-20: no GE blending for hair)
KEEP_GC = {"pl00": {2, 3, 4, 5, 7, 8}}
NAME = [""]


def swap_body(gc_body, ps2):
    """GameCube container body (big-endian) + PS2 .dat -> the body with PS2 models / textures, or None"""
    n, rel, ge = parse_body(gc_body, True)
    pn, _prel, pe = parse_body(ps2, False)
    # entries are indexed by number in game code: every GameCube BIN / TPL needs the same tag at the same PS2 index and
    # the same part / texture count (BIN-TPL pairs are code-defined, so all or nothing); other tags may differ (2026-11-20)
    for i, (tag, o) in enumerate(ge):
        if tag in ("BIN", "TPL") and o and (i >= pn or pe[i][0] != tag or not pe[i][1]):
            raise ValueError("entry %d %s has no PS2 counterpart (%d / %d entries)" % (i, tag, n, pn))
    new, masks = {}, set()   # shortcut: one alpha_tex set per file, not per BIN-TPL pair; the same-size rule in gc_tpl guards it
    for i, (tag, o) in enumerate(pe):                 # alpha_tex ids of every PS2 model part: those textures become I8 masks
        if tag == "BIN" and o:
            try:
                masks |= {r[0][3] for r in ps2_parts(entry_bytes(ps2, pe, 0, i)) if r[0][3] != 255 and r[0][3] == r[0][1] + 1}   # gc_tpl pairs a mask with the colour right before it
            except Exception:
                pass
    keep = KEEP_GC.get(NAME[0], ())
    for i, (tag, o) in enumerate(ge):
        if tag not in ("BIN", "TPL") or not o or i in keep:
            continue
        g, p = entry_bytes(gc_body, ge, rel, i), entry_bytes(ps2, pe, 0, i)
        if tag == "BIN":
            try:
                gm = meshbin.parse(g)
            except Exception:
                continue                                     # not a model (BIN is a generic tag)
            m, moved = rebind(ps2_mesh(p, gm), gm, p)
            STATS["rebound"] = STATS.get("rebound", 0) + moved
            miss = {b for w in m.weights for b in w.ids[:w.num]} - {h.parts_no for h in gm.heads} if gm.weight_palette_num > 1 else set()
            if miss:                                          # weight ids are bone numbers (Head.parts_no); a shifted index pairs another skeleton
                raise ValueError("entry %d: PS2 bones %s not in the GameCube skeleton" % (i, sorted(miss)))
            new[i] = meshbin.serialise(m)
            STATS["models"] += 1
        else:
            new[i] = gc_tpl(p, g, masks)
    return build_body(gc_body, n, rel, ge, new) if new else None


def hakase(path, d):
    """conv.py hook: a .das / .drs (1 KB header + parts) with its container body rebuilt from the PS2 file of the same
    name; the other parts (sound nests) are copied. Returns d unchanged when there is no PS2 file or it does not fit."""
    # Payload mappings are only needed while conv.py converts this container's
    # TPLs. Clearing here bounds memory across full --ps2 disc runs.
    T4.clear(); T4_BAD.clear()
    name = os.path.splitext(os.path.basename(path))[0] + ".dat"
    NAME[0] = name[:-4]
    ps2 = afs().get(name)
    if ps2 is None:
        return d
    recs, o = [], 0x20
    while o + 32 <= 0x400:
        t, size, _x, ofs = struct.unpack_from(">4I", d, o)
        recs.append((o, t, size, ofs))
        o += 32
        if t == 0xFFFFFFFF:
            break
    out = bytearray(d[:0x400])
    try:
        done = False
        for ro, t, size, ofs in recs:
            if t == 0xFFFFFFFF:
                break
            blob = bytes(d[ofs:ofs + size]) if size else b""
            if t == 0 and size >= 0x20 and not done and struct.unpack_from(">I", d, ofs + 8)[0] == 0:
                nb = swap_body(blob, ps2)
                if nb is not None:
                    blob, done = nb, True
            out += bytes(-len(out) & 31)
            if size:
                struct.pack_into(">I", out, ro + 4, len(blob))
                struct.pack_into(">I", out, ro + 12, len(out))
                out += blob
    except Exception as ex:
        STATS["kept"] += 1
        LOG.append("%s: kept GameCube data (%s)" % (path, ex))
        print("ps2swap: %s: kept GameCube data (%s)" % (path, ex))
        return d
    if not done:
        return d
    STATS["files"] += 1
    return out


def main():
    sys.path.insert(0, HERE)
    import conv, rooms
    names = sys.argv[2:] or ["pl00", "em10", "wep00"]
    disc = conv.Disc(rooms.DISC1)
    for nm in names:
        path = next((f for f in sorted(disc.files) if f.startswith("em/") and os.path.basename(f).split(".")[0] == nm), None)
        ps2 = afs().get(nm + ".dat")
        if not path or ps2 is None:
            print(nm, "missing", path, ps2 is not None); continue
        d = bytes(disc.file(path))
        o, body = 0x20, None
        while o < 0x400:
            t, size, _x, ofs = struct.unpack_from(">4I", d, o); o += 32
            if t == 0 and size >= 0x20:
                body = d[ofs:ofs + size]; break
        n, rel, ge = parse_body(body, True)
        _pn, _r, pe = parse_body(ps2, False)
        tot = [0, 0]
        for i, (tag, of) in enumerate(ge):
            if tag != "BIN" or not of:
                continue
            try:
                gm = meshbin.parse(entry_bytes(body, ge, rel, i))
            except Exception:
                continue
            try:
                pm = ps2_mesh(entry_bytes(ps2, pe, 0, i), gm)
                rt = meshbin.parse(meshbin.serialise(pm))
                tot[0] += rt.n_triangles(); tot[1] += gm.n_triangles()
                print("%s[%d] PS2 %d tris %d verts %d weights | GC %d tris %d verts %d weights%s" % (
                    path, i, rt.n_triangles(), len(rt.vtx), len(rt.weights), gm.n_triangles(), len(gm.vtx), len(gm.weights),
                    " (shapes dropped)" if gm.shapes else ""))
            except Exception as ex:
                print("%s[%d] FAILED %s" % (path, i, ex))
        print("%s: PS2 %d / GC %d triangles" % (path, tot[0], tot[1]))


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "check":
        main()
    else:
        print(__doc__)
