"""Model display lists -> GE-ready geometry, offline (conv.py model_bin), written as sidecar files next to the converted
disc files: <file>.ge. The glue (port/glue/gx.c dl_draw) looks a part up there the first time it is drawn and builds
nothing at runtime.

The vertex setup is the one trans.cpp commonModelTrans gives every model part: all attributes indexed (u16), in
GX attribute order position (9), normal (10), colour (11, only with model flag bit 31), texcoord 0 (13); positions s16
at fraction `shift`; texcoords u16 frac 15, or s16 frac 8 with flag bit 31; colours RGBA8. Each list becomes one
indexed triangle list over its distinct (position, colour, texcoord) triples, in the same order gx.c used to build it.

The PSP GE drops a whole triangle when a vertex lands outside its 4096-pixel window (it clips only at the near
plane), so near the camera big triangles vanish (the ground of r101). Triangles with an edge over SPLIT world units
are split at edge midpoints here; the added vertices (nv0..nv) record their two parents so the glue can average the
per-frame data (skinned positions, the game's lit colours). The far-view list keeps the original triangles.

Per entry (little-endian, sections 16-aligned):
  u32 nv, ni, ni_lod; u8 col, frac, small, 0; s16 bmin[3], bmax[3]; u32 nv0
  vb[nv]       GE vertices: f32 u, v; [u32 abgr]; s16 x, y, z, 0   (the static positions)
  pidx[nv]     u16 position index per vertex (skinned parts gather their per-frame positions with it)
  idx[ni]      u16 triangle indices
  idx_lod[ni_lod]  RE4 Lite: a coarser list for far views (vertex clustering on a grid), 0 when not worth it
  vb_plain[nv] coloured models only (col): the same vertices without the colour (f32 u, v; s16 x, y, z, 0), for
               draws whose colour combiner does not use the vertex colour
  par[nv-nv0]  u16 parent pair per added vertex (when nv > nv0)
  cidx[nv]     coloured models only: u16 colour index per vertex. The game lights the colour array at runtime (the file
               holds unlit colours), so the glue copies the live colours in (game data, not a format conversion)
Sidecar: "GESC", u32 version, u32 count, u32 0; {u32 k1, k2, offset, size}[count] sorted; the entries.
k1: FNV-1a of the display list bytes; k2: FNV-1a of the first min(4, nVtx) vertices (8 bytes each) and the first
texcoord (4 bytes) of the model, as the glue sees them in memory (converted, little-endian)."""
import struct

VERSION = 1
LOD_GRID = 10
LOD_MIN_TRIS = 300
SMALL = 12000.0
SPLIT = float(__import__("os").environ.get("GEMODEL_SPLIT", "1e9"))   # off: the far-view fix brought the ground back   # world units (~mm): the longest edge kept
SCALE = {}              # (id(data), model offset) -> the scale the room places it with (conv.py smd)

ENTRIES = {}            # (k1, k2) -> entry bytes, for the file being converted
STATS = {"lists": 0, "skipped": 0, "lod": 0, "tex": 0, "tex_left": 0, "split_verts": 0, "tex_pairs": 0}


def fnv(data, h=0x811C9DC5):
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def _pad(b):
    return b + bytes(-len(b) % 16)


def _lod(nv, idx, pos, bmin, bmax):
    """gx.c's old dl_lod: grid clustering, the vertex nearest each cell's centre of mass represents it"""
    if len(idx) // 3 < LOD_MIN_TRIS:
        return []
    ext = max(1, max(bmax[k] - bmin[k] for k in range(3)))
    cell = ext // LOD_GRID + 1
    keys, cl, acc = {}, [0] * nv, []
    for i in range(nv):
        x, y, z = pos[i]
        key = ((x - bmin[0]) // cell, (y - bmin[1]) // cell, (z - bmin[2]) // cell)
        c = keys.get(key)
        if c is None:
            c = keys[key] = len(acc)
            acc.append([0.0, 0.0, 0.0, 0])
        cl[i] = c
        a = acc[c]
        a[0] += x; a[1] += y; a[2] += z; a[3] += 1
    best, bd = [0] * len(acc), [3.4e38] * len(acc)
    for i in range(nv):
        c = cl[i]
        a = acc[c]
        n = a[3]
        x, y, z = pos[i]
        dx, dy, dz = x - a[0] / n, y - a[1] / n, z - a[2] / n
        d = dx * dx + dy * dy + dz * dz
        if d < bd[c]:
            bd[c], best[c] = d, i
    out = []
    for t in range(0, len(idx) - 2, 3):
        a, b, c = cl[idx[t]], cl[idx[t + 1]], cl[idx[t + 2]]
        if a == b or b == c or a == c:
            continue
        out += (best[a], best[b], best[c])
    return out if out and len(out) < len(idx) * 7 // 10 else []


def _split(idx, verts, limit):
    """split triangles until no edge is longer than limit (raw s16 units); verts: list of [x, y, z, u, v, c, pa, pb]
    (appended to). Returns the new index list."""
    mid = {}
    def midpoint(a, b):
        k = (a, b) if a < b else (b, a)
        m = mid.get(k)
        if m is None:
            if len(verts) >= 65000:
                return None
            va, vb = verts[a], verts[b]
            c = tuple((ca + cb + 1) // 2 for ca, cb in zip(va[5], vb[5])) if va[5] else ()
            verts.append([(va[0] + vb[0]) // 2, (va[1] + vb[1]) // 2, (va[2] + vb[2]) // 2,
                          (va[3] + vb[3]) * .5, (va[4] + vb[4]) * .5, c, a, b])
            m = mid[k] = len(verts) - 1
        return m
    def d2(a, b):
        va, vb = verts[a], verts[b]
        return (va[0] - vb[0]) ** 2 + (va[1] - vb[1]) ** 2 + (va[2] - vb[2]) ** 2
    lim2 = limit * limit
    out, stack = [], [tuple(idx[t:t + 3]) for t in range(0, len(idx) - 2, 3)][::-1]
    while stack:
        a, b, c = stack.pop()
        e = [(d2(a, b), 0), (d2(b, c), 1), (d2(c, a), 2)]
        L, which = max(e)
        if L <= lim2:
            out += (a, b, c)
            continue
        if which == 0:
            m = midpoint(a, b); t1, t2 = (a, m, c), (m, b, c)
        elif which == 1:
            m = midpoint(b, c); t1, t2 = (a, b, m), (a, m, c)
        else:
            m = midpoint(c, a); t1, t2 = (a, b, m), (m, b, c)
        if m is None:                            # vertex budget: keep it whole
            out += (a, b, c)
            continue
        stack.append(t2); stack.append(t1)
    return out


def build(dl, col, frac, vtx, tex, clr, tex_s16, limit):
    """one display list (big-endian GX stream) -> entry bytes, or None when it is not a plain indexed list"""
    stride = 8 if col else 6                     # position, normal, [colour], texcoord: u16 indices
    p, end = 0, len(dl)
    triples, tmap, idx = [], {}, []
    while p < end:
        op = dl[p]
        p += 1
        if op in (0x00, 0x48):
            continue
        if op & 7 or (op & 0xF8) not in (0x80, 0x90, 0x98, 0xA0):
            return None
        n = dl[p] << 8 | dl[p + 1]
        p += 2
        if p + n * stride > end:
            return None
        tri = []
        for i in range(n):
            q = p + i * stride
            ip = dl[q] << 8 | dl[q + 1]
            ic = (dl[q + 4] << 8 | dl[q + 5]) if col else 0
            it = dl[q + stride - 2] << 8 | dl[q + stride - 1]
            k = (ip, ic, it)
            v = tmap.get(k)
            if v is None:
                v = tmap[k] = len(triples)
                triples.append(k)
            tri.append(v)
        p += n * stride
        kind = op & 0xF8
        if kind == 0x90:
            for i in range(0, n - 2, 3):
                idx += tri[i:i + 3]
        elif kind == 0x98:
            for i in range(n - 2):
                idx += (tri[i + 1], tri[i]) if i & 1 else (tri[i], tri[i + 1])
                idx.append(tri[i + 2])
        elif kind == 0xA0:
            for i in range(1, n - 1):
                idx += (tri[0], tri[i], tri[i + 1])
        else:
            for i in range(0, n - 3, 4):
                idx += (tri[i], tri[i + 1], tri[i + 2], tri[i], tri[i + 2], tri[i + 3])
    nv = len(triples)
    if not idx or nv > 60000 or len(idx) > 0x7FFFFFFF:
        return None
    tsc = 1.0 / 256 if tex_s16 else 1.0 / 32768
    tfmt = "<hh" if tex_s16 else "<HH"
    verts, pos = [], []
    for ip, ic, it in triples:
        if ip * 8 + 6 > len(vtx) or it * 4 + 4 > len(tex) or (col and ic * 4 + 4 > len(clr)):
            return None
        x, y, z = struct.unpack_from("<hhh", vtx, ip * 8)
        pos.append((x, y, z))
        u, v = struct.unpack_from(tfmt, tex, it * 4)
        verts.append([x, y, z, u * tsc, v * tsc, tuple(clr[ic * 4:ic * 4 + 4]) if col else (), -1, -1])
    bmin = [min(q[k] for q in pos) for k in range(3)]
    bmax = [max(q[k] for q in pos) for k in range(3)]
    small = int(all((bmax[k] - bmin[k]) / float(1 << frac) <= SMALL for k in range(3)))
    lod = _lod(nv, idx, pos, bmin, bmax)        # from the original triangles
    if lod:
        STATS["lod"] += 1
    idx = _split(idx, verts, limit)
    STATS["split_verts"] += len(verts) - nv
    nv0, nv = nv, len(verts)
    vb, vbp = bytearray(), bytearray()
    for x, y, z, u, v, c, pa, pb in verts:
        vb += struct.pack("<ff", u, v)
        vbp += struct.pack("<ffhhhh", u, v, x, y, z, 0)
        if col:
            r, g, b, a = c
            vb += struct.pack("<I", r | g << 8 | b << 16 | a << 24)
        vb += struct.pack("<hhhh", x, y, z, 0)
    head = struct.pack("<IIIBBBB3h3hI", nv, len(idx), len(lod), int(bool(col)), frac, small, 0, *bmin, *bmax, nv0)
    pidx = [t[0] for t in triples] + [0] * (nv - nv0)
    out = _pad(head) + _pad(bytes(vb)) + _pad(struct.pack("<%dH" % nv, *pidx))
    out += _pad(struct.pack("<%dH" % len(idx), *idx))
    if lod:
        out += _pad(struct.pack("<%dH" % len(lod), *lod))
    if nv > nv0:
        out += _pad(struct.pack("<%dH" % (2 * (nv - nv0)), *[q for w in verts[nv0:] for q in w[6:8]]))
    if col:
        out += _pad(bytes(vbp))
        out += _pad(struct.pack("<%dH" % nv, *([t[1] for t in triples] + [0] * (nv - nv0))))
    return out


def model(d, base, size):
    """a converted (little-endian) model .bin at d[base:base+size]: every part's display list -> ENTRIES"""
    rd = lambda o: struct.unpack_from("<I", d, base + o)[0]
    pclr, ptex, ndl, pparts, flags = rd(0x0C), rd(0x10), struct.unpack_from("<H", d, base + 0x1A)[0], rd(0x1C), rd(0x20)
    shift, vtxo, nvtx = d[base + 0x28], rd(0x30), struct.unpack_from("<H", d, base + 0x38)[0]
    if not pparts or not vtxo or not ptex or not nvtx:
        return
    col = bool(flags & 0x80000000) and pclr
    vtx = bytes(d[base + vtxo:base + vtxo + nvtx * 8])
    tex = bytes(d[base + ptex:base + size])
    clr = bytes(d[base + pclr:base + size]) if col else b""
    k2 = fnv(tex[:4], fnv(vtx[:min(4, nvtx) * 8]))
    limit = SPLIT / SCALE.get((id(d), base), 1.0) * (1 << shift)   # raw position units
    p = pparts
    for _ in range(ndl):
        if p + 0x20 > size:
            break
        n = struct.unpack_from("<I", d, base + p + 0x18)[0]
        dl = bytes(d[base + p + 0x20:base + p + 0x20 + n])
        if len(dl) == n and n >= 8:
            e = build(dl, col, shift, vtx, tex, clr, bool(flags & 0x80000000), limit)
            if e is None:
                STATS["skipped"] += 1
            else:
                ENTRIES[(fnv(dl), k2)] = e
                STATS["lists"] += 1
        p += 0x20 + ((n + 31) & ~31)


def texture(gx0, w, h, fmt):
    """a texture whose level 0 stays GX in the converted file (texconv rule): its padded GE layout, keyed by
    k1 = FNV-1a of the GX level bytes (as the glue sees them at the texture's address), k2 = w | h << 12 | fmt << 24.
    Entry: u32 psm, pitch (texels), height, swizzled; the texels (16-aligned)."""
    import texconv
    r = texconv.padded(gx0, w, h, fmt)
    if r is None:
        STATS["tex_left"] += 1
        return
    psm, pitch, ph, swz, data = r
    ENTRIES[(fnv(gx0), w | h << 12 | fmt << 24)] = struct.pack("<IIII", psm, pitch, ph, int(swz)) + data
    STATS["tex"] += 1


PAIR_SALT = 0x5A17F00D


def texture_pair(col, mask, data, w, h):
    """a DXT3 copy of a colour texture (converted DXT1 level 0 `col`) with the alpha of a mask texture (converted level 0
    `mask`), keyed k1 = FNV-1a of col, k2 = FNV-1a of mask ^ PAIR_SALT (as the glue sees both in memory).
    Entry: as a padded texture (u32 psm = 9 DXT3, pitch, height, 0) + the blocks."""
    ENTRIES[(fnv(col), fnv(mask) ^ PAIR_SALT)] = struct.pack("<IIII", 9, (w + 3) // 4 * 4, (h + 3) // 4 * 4, 0) + data
    STATS["tex_pairs"] += 1


def sidecar():
    """the sidecar bytes for ENTRIES (then cleared), or None when there are none"""
    if not ENTRIES:
        return None
    keys = sorted(ENTRIES)
    off = 16 + 16 * len(keys)
    index, data = bytearray(), bytearray()
    for k in keys:
        e = ENTRIES[k]
        index += struct.pack("<IIII", k[0], k[1], off + len(data), len(e))
        data += e
    ENTRIES.clear()
    return b"GESC" + struct.pack("<III", VERSION, len(keys), 0) + bytes(index) + bytes(data)
