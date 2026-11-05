"""GameCube texture data -> PSP GE native layout, in place (same size), for conv.py's TPL converter.

The GE then samples the game's own copy: no decode, no cache (port/glue/gx.c). The rules below are shared with gx.c
(tex_native): which formats convert, the PSP pixel format, the row pitch and whether the data is swizzled.

  GX format          -> GE format      notes
  0  I4              -> T4             fixed grey CLUT in gx.c
  1  I8              -> T8             fixed grey CLUT
  2  IA4             -> T8             fixed IA4 CLUT (index = a << 4 | i)
  3  IA8             -> 4444
  4  RGB565          -> 5650
  5  RGB5A3          -> 4444
  6  RGBA8           -> 8888
  8  CI4             -> T4             the TPL's CLUT, converted below
  9  CI8             -> T8
  14 CMPR            -> DXT1           GC 2x2 sub-block order -> row-major blocks, LSB-first indices
  (10 C14X2 stays: gx.c decodes it)

Pitch: the GX data is padded to whole tiles (TILE), so a level is pw x ph texels with pw / ph rounded up to the tile;
linear rows of pw texels. A non-DXT level converts only when a row is a multiple of 16 bytes (the GE's texture buffer
granularity); it is swizzled (16-byte x 8-row blocks) when ph is a multiple of 8. Levels convert from 0 while the rule
holds; the rest stay GX.

CLUT (TLUT) data: 16-bit entries -> GE 5650 / 5551 / 4444; the CLUT header's format becomes 0x10 + the GE format
(GX TLUT formats are 0..2, so gx.c can tell)."""
import struct


TILE = {0: (8, 8, 4), 1: (8, 4, 8), 2: (8, 4, 8), 3: (4, 4, 16), 4: (4, 4, 16), 5: (4, 4, 16), 6: (4, 4, 32),
        8: (8, 8, 4), 9: (8, 4, 8), 14: (8, 8, 4)}

REV2 = bytes(((b & 3) << 6) | ((b >> 2 & 3) << 4) | ((b >> 4 & 3) << 2) | (b >> 6) for b in range(256))
NIB = bytes(((b & 15) << 4) | (b >> 4) for b in range(256))


def level_dims(w, h, fmt):
    tw, th, bpp = TILE[fmt]
    pw, ph = (w + tw - 1) // tw * tw, (h + th - 1) // th * th
    return pw, ph, bpp


def native_ok(w, h, fmt):
    """the shared rule: does this level convert (and how): None or (pw, ph, bpp, swizzled)"""
    if fmt not in TILE:
        return None
    pw, ph, bpp = level_dims(w, h, fmt)
    if fmt == 14:
        return pw, ph, bpp, False
    if pw * bpp // 8 % 16:
        return None
    return pw, ph, bpp, ph % 8 == 0


def _untile(src, pw, ph, tw, th, bpp):
    """GX tiles (tw x th texels, row-major tiles) -> linear rows"""
    tb = tw * bpp // 8                       # bytes per tile row
    tsize = tb * th
    row = pw * bpp // 8
    out = bytearray(len(src))
    ntx = pw // tw
    for ty in range(ph // th):
        for tx in range(ntx):
            t = (ty * ntx + tx) * tsize
            for r in range(th):
                o = (ty * th + r) * row + tx * tb
                out[o:o + tb] = src[t + r * tb:t + r * tb + tb]
    return out


def _swizzle(lin, row, ph):
    out = bytearray(len(lin))
    o = 0
    for by in range(ph // 8):
        for bx in range(row // 16):
            for r in range(8):
                i = (by * 8 + r) * row + bx * 16
                out[o:o + 16] = lin[i:i + 16]
                o += 16
    return out


def _px16(lin, fn):
    """map every big-endian 16-bit texel to a little-endian GE value"""
    out = bytearray(len(lin))
    for i in range(0, len(lin), 2):
        v = fn(lin[i] << 8 | lin[i + 1])
        out[i] = v & 255
        out[i + 1] = v >> 8
    return out


def c565(v):
    return (v >> 11) | (v >> 5 & 63) << 5 | (v & 31) << 11


def c5a3_4444(v):
    if v & 0x8000:
        r, g, b, a = v >> 10 & 31, v >> 5 & 31, v & 31, 15      # 555 -> 444 (top bits)
        r, g, b = r >> 1, g >> 1, b >> 1
    else:
        a3 = v >> 12 & 7
        r, g, b, a = v >> 8 & 15, v >> 4 & 15, v & 15, a3 << 1 | a3 >> 2
    return r | g << 4 | b << 8 | a << 12


def c5a3_5551(v):
    return (v >> 10 & 31) | (v >> 5 & 31) << 5 | (v & 31) << 10 | 0x8000


def ia8_4444(v):
    a, i = v >> 8, v & 255
    i >>= 4
    return i | i << 4 | i << 8 | (a >> 4) << 12


C16 = {3: ia8_4444, 4: c565, 5: c5a3_4444}


def level(src, w, h, fmt):
    """one level's GX bytes -> GE bytes (same length), or None when it stays GX"""
    rule = native_ok(w, h, fmt)
    if rule is None:
        return None
    pw, ph, bpp, swz = rule
    if fmt == 14:                                # CMPR -> DXT1
        nbx, nby = pw // 4, ph // 4
        blocks = bytearray(len(src))
        k = 0
        for my in range(ph // 8):
            for mx in range(pw // 8):
                for sb in range(4):
                    bx, by = mx * 2 + (sb & 1), my * 2 + (sb >> 1)
                    o = (by * nbx + bx) * 8
                    blocks[o:o + 8] = src[k:k + 8]
                    k += 8
        out = bytearray(len(blocks))
        out[0::8] = bytes(blocks[4::8]).translate(REV2)      # index rows first, leftmost texel in the low bits
        out[1::8] = bytes(blocks[5::8]).translate(REV2)
        out[2::8] = bytes(blocks[6::8]).translate(REV2)
        out[3::8] = bytes(blocks[7::8]).translate(REV2)
        out[4::8] = blocks[1::8]                             # colour 0, little-endian (RGB565, red high in both)
        out[5::8] = blocks[0::8]
        out[6::8] = blocks[3::8]
        out[7::8] = blocks[2::8]
        return out
    lin = _linear(src, pw, ph, bpp, fmt)
    return _swizzle(lin, pw * bpp // 8, ph) if swz else lin


def _linear(src, pw, ph, bpp, fmt):
    """non-CMPR level: GX tiles -> linear GE rows of pw texels (GE texel order and pixel formats)"""
    tw, th, _ = TILE[fmt]
    if fmt == 6:                                 # RGBA8: per 4x4 tile 32 bytes AR, 32 bytes GB -> RGBA bytes
        lin = bytearray(len(src))
        for ty in range(ph // 4):
            for tx in range(pw // 4):
                t = (ty * (pw // 4) + tx) * 64
                for i in range(16):
                    o = ((ty * 4 + (i >> 2)) * pw + tx * 4 + (i & 3)) * 4
                    lin[o] = src[t + 2 * i + 1]
                    lin[o + 1] = src[t + 32 + 2 * i]
                    lin[o + 2] = src[t + 32 + 2 * i + 1]
                    lin[o + 3] = src[t + 2 * i]
    else:
        lin = _untile(src, pw, ph, tw, th, bpp)
        if bpp == 4:
            lin = bytearray(bytes(lin).translate(NIB))       # GE T4: left texel in the low nibble
        elif bpp == 16:
            lin = _px16(lin, C16[fmt])
    return lin


GE_PSM = {0: 4, 1: 5, 2: 5, 3: 2, 4: 0, 5: 2, 6: 3, 8: 4, 9: 5}   # GE pixel formats (T4 4, T8 5, 4444 2, 5650 0, 8888 3)


def padded(src, w, h, fmt):
    """level 0 of a texture the in-place rule leaves as GX (rows not a multiple of 16 bytes): the GE layout with each
    row padded to 16 bytes, swizzled when the height allows. Returns (psm, pitch in texels, height, swizzled, bytes) or
    None. For the GE sidecars (gemodel.py): the glue binds it instead of decoding at runtime."""
    if fmt not in GE_PSM:
        return None
    pw, ph, bpp = level_dims(w, h, fmt)
    lin = _linear(bytes(src[:pw * ph * bpp // 8]), pw, ph, bpp, fmt)
    row = pw * bpp // 8
    pitch = (row + 15) // 16 * 16
    out = bytearray()
    for y in range(ph):
        out += lin[y * row:(y + 1) * row] + bytes(pitch - row)
    swz = ph % 8 == 0
    return GE_PSM[fmt], pitch * 8 // bpp, ph, swz, bytes(_swizzle(out, pitch, ph) if swz else out)


def level_size(w, h, fmt):
    pw, ph, bpp = level_dims(w, h, fmt)
    return pw * ph * bpp // 8


def texture(d, off, w, h, fmt, levels, end):
    """convert levels [0, levels) in place while the rule holds; returns how many converted"""
    n = 0
    for lv in range(levels):
        lw, lh = max(1, w >> lv), max(1, h >> lv)
        if fmt not in TILE:
            break
        size = level_size(lw, lh, fmt)
        if off + size > end:
            break
        out = level(bytes(d[off:off + size]), lw, lh, fmt)
        if out is None:
            break
        d[off:off + size] = out
        off += size
        n += 1
    return n


def clut(d, off, n, fmt):
    """TLUT entries (big-endian 16-bit) -> GE CLUT in place; returns the new header format (0x10 + GE format)"""
    vals = [d[off + 2 * i] << 8 | d[off + 2 * i + 1] for i in range(n)]
    if fmt == 1:
        fn, ge = c565, 0
    elif fmt == 2 and all(v & 0x8000 for v in vals):
        fn, ge = c5a3_5551, 1
    elif fmt == 2:
        fn, ge = c5a3_4444, 2
    else:
        fn, ge = ia8_4444, 2
    for i, v in enumerate(vals):
        x = fn(v)
        d[off + 2 * i] = x & 255
        d[off + 2 * i + 1] = x >> 8
    return 0x10 + ge


def gx_intensity(src, w, h, fmt):
    """GX I4 / I8 level 0 (tiled, big-endian nibble order) -> w*h intensities 0..255"""
    tw, th, bpp = TILE[fmt]
    pw, ph, _ = level_dims(w, h, fmt)
    out = bytearray(w * h)
    tile = tw * th * bpp // 8
    ntx = pw // tw
    for y in range(h):
        for x in range(w):
            t = (y // th * ntx + x // tw) * tile
            i = (y % th) * tw + x % tw
            if bpp == 4:
                b = src[t + i // 2]
                v = (b >> 4) if i % 2 == 0 else (b & 15)
                out[y * w + x] = v * 17
            else:
                out[y * w + x] = src[t + i]
    return out


def dxt3(dxt1_ge, alpha, w, h):
    """GE DXT1 level (row-major 4x4 blocks: u32 indices, u16 c0, c1) + w*h alpha (0..255) -> GE DXT3: per block the
    DXT1 colour block, then four u16 alpha rows (4 bits per texel, leftmost texel in the low nibble)"""
    pw, ph = (w + 3) // 4 * 4, (h + 3) // 4 * 4
    nbx = pw // 4
    out = bytearray()
    for by in range(ph // 4):
        for bx in range(nbx):
            k = by * nbx + bx
            out += dxt1_ge[k * 8:k * 8 + 8]
            for r in range(4):
                v = 0
                for c in range(4):
                    x, y = bx * 4 + c, by * 4 + r
                    a = alpha[y * w + x] if x < w and y < h else 255
                    v |= (a >> 4) << (4 * c)
                out += struct.pack("<H", v)
    return bytes(out)
