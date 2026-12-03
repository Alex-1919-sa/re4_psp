#!/usr/bin/env python3
"""Focused regression for PS2 T4 payloads through the real conv.tpl path."""
import struct
import sys

sys.path.insert(0, __import__('os').path.dirname(__file__))
import conv
import gemodel
import ps2swap
import texconv


def tpl_blob(w, h, cmpr):
    b = bytearray(56 + len(cmpr))
    struct.pack_into('>III', b, 0, 0x0020AF30, 1, 12)
    struct.pack_into('>II', b, 12, 20, 0)
    struct.pack_into('>HHIIIIIIfBBBB', b, 20, h, w, 14, 56, 1, 1, 1, 1, 0.0, 0, 0, 0, 0)
    b[56:] = cmpr
    return b


def run_half_t4():
    w = h = 128
    # Stable but varied source pixels, held as indices + palette just like gc_tpl's PS2 decoder.
    pal = [[(i * 17) & 255, (i * 37) & 255, (i * 61) & 255, 255] for i in range(16)]
    idx = bytes(((x * 3 + y * 5 + (x * y) % 7) & 15) for y in range(h) for x in range(w))
    image = [pal[i] for i in idx]
    cmpr = texconv._cmpr_encode(image, w, h)
    t4 = bytes(texconv._swizzle(bytes(idx[k] | idx[k + 1] << 4 for k in range(0, len(idx), 2)), w // 2, h))
    ps2swap.T4.clear(); ps2swap.T4_BAD.clear()
    ps2swap.T4[cmpr] = (pal, t4, pal, idx, w, h)
    captured = []
    old = gemodel.texture_clut
    gemodel.texture_clut = lambda data, tw, th, p, *args: captured.append((bytes(data), tw, th, p))
    old_path, old_t4, old_swap = conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0]
    try:
        conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0] = 'em/regression', True, True
        conv.DONE.clear()
        b = tpl_blob(w, h, cmpr)
        conv.tpl(b)
    finally:
        gemodel.texture_clut = old
        conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0] = old_path, old_t4, old_swap
    assert len(captured) == 1, 'half-size T4 did not reach GE CLUT sidecar'
    # Independent reference follows the valid CMPR fallback through fit512,
    # then decodes and requantizes that image exactly as conv.tpl does.
    nw, nh, fitted_cmpr = texconv.fit512(cmpr, w, h, 14, (64, 64))
    epal, expected = texconv.cmpr_t4(fitted_cmpr, nw, nh)
    got, gw, gh, gpal = captured[0]
    assert (gw, gh) == (64, 64)
    assert got == expected, 'final GE T4 texels differ from fitted CMPR source decode'
    assert gpal == epal, 'final GE palette differs from decoded source quantization'


def run_disabled_t4():
    w = h = 128
    pal = [[(i * 13) & 255, (i * 29) & 255, (i * 47) & 255, 255] for i in range(16)]
    idx = bytes(((x + 3 * y) & 15) for y in range(h) for x in range(w))
    image = [pal[i] for i in idx]
    cmpr = texconv._cmpr_encode(image, w, h)
    t4 = bytes(texconv._swizzle(bytes(idx[k] | idx[k + 1] << 4 for k in range(0, len(idx), 2)), w // 2, h))
    ps2swap.T4.clear(); ps2swap.T4[cmpr] = (pal, t4, pal, idx, w, h)
    old_path, old_t4, old_swap = conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0]
    try:
        conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0] = 'st1/regression', False, True
        conv.DONE.clear()
        b = tpl_blob(w, h, cmpr)
        conv.tpl(b)
    finally:
        conv.CUR_PATH, conv.TEX_T4, conv.PS2_SWAP[0] = old_path, old_t4, old_swap
    expected = texconv.level(cmpr, w, h, 14)
    assert bytes(b[56:56 + len(expected)]) == expected, 'disabled-T4 fallback did not produce valid GE CMPR'


def run_gc_mask_branch():
    # This uses the real gc_tpl/gcmask code with a minimal two-slot GC TPL;
    # slot 1 is an indexed intensity mask, as detected by swap_body.
    w, h = 32, 8
    gc = bytearray(100)
    struct.pack_into('>III', gc, 0, 0x0020AF30, 2, 12)
    struct.pack_into('>IIII', gc, 12, 28, 0, 64, 0)
    struct.pack_into('>HHI', gc, 28, h, w, 14)
    struct.pack_into('>HHI', gc, 64, h, w, 1)
    texs = []
    for bias in (0, 1):
        img = [[(x * 7 + bias * 9) & 255, (y * 19 + bias * 3) & 255,
                (x * 11 + y * 5) & 255, 255] for y in range(h) for x in range(w)]
        texs.append((w, h, img, None, None))
    old = ps2swap.ps2_textures
    try:
        ps2swap.ps2_textures = lambda _d: texs
        out = ps2swap.gc_tpl(b'fixture', gc, frozenset({1}))
    finally:
        ps2swap.ps2_textures = old
    desc = struct.unpack_from('>I', out, 8)[0]
    mask_th = struct.unpack_from('>I', out, desc + 8)[0]
    assert struct.unpack_from('>I', out, mask_th + 4)[0] == 1, 'GC I8 mask was not preserved in emitted TPL'


if __name__ == '__main__':
    run_half_t4()
    run_disabled_t4()
    run_gc_mask_branch()
    print('PS2 T4 half-size, disabled-format, and GC mask paths: OK')
