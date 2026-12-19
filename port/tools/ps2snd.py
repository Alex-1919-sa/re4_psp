#!/usr/bin/env python3
"""PS2 sound banks (BIO4DAT.AFS NAME.snd) -> GC-shaped nested sound banks (TRANS_NEST) in the form the --snd run
writes them (sndconv.nest_in_place): type 1 block little-endian with VAG offsets, type 2 = the VAG bytes. PS2 data
only (maintainer, 2026-12-04). The PS2 SPU ADPCM is the PSP VAG format: the sample bytes are kept as they are.

PS2 .snd: a 1 KB part header (DvdHeader records, little-endian; sndType / sndArg as on the GC) with, per bank:
  dest 0xFFF4 (type 1)  SIT: n x 0x1C = SND_SIT (snd_drv.h, 0x18) + u32 (PS2 only, dropped)
  dest 0xFFF2 (type 1)  HD: "Head" {u32 0x20, 1, hd size, bd size, prog ofs, smpl ofs, vagi ofs} (from Head)
        "Prog" {size, max, -1, u32 ofs[max + 1] (from Prog; -1 = none)}; program {u8 ntone, ff, vol, pan, u16 0,
               u16 -1}; tone x 14 {u8 0, ff, key lo, key hi, u16 x2, vol, pan, u16 0, u16 smpl}
        "Smpl" {size, max, -1}; x 12 {u16 adsr1, adsr2, u8 ff, unity note, vol, pan, u16 0, u16 vagi} (all ff: empty)
        "Vagi" {size, max, -1}; x 16 {u32 bd offset, bytes, loop (0 / 1), rate}
  dest 0xFFF3 (type 2)  BD: the VAG frames
Banks with a MIDI sequence (dest 0xFFF5 / 0xFFF1, music) and GC-format leftovers (dest 0) are left out.

GC block (snd_sub3 Snd_iss_blk_init, snd_iss3 iss_ax_set_wt_ptr): u32 iss ofs, u32 random-SE table ofs (snd.cpp
seRandomCheck), ISS {sit_num, wt, sit, seq} (from the ISS), SIT x 0x18, WTFILEHEADER {perc, melodic, regions, arts,
samples, adpcm} (from wt), WTINST x program (keyRegion[128]), WTREGION per tone, WTART per tone, WTSAMPLE per Vagi
(offset = VAG byte offset * 2, length = samples: what snd.c expects), one WTADPCM (unused by VAG)."""
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ps2swap

ROOT = os.path.dirname(os.path.dirname(HERE))
SIT_PS2, SIT_GC = 0x1C, 0x18
NONE = 0xFFFFFFFF
STATS = {"banks": 0, "samples": 0, "skipped": {}}


def _dls_vol():
    t = open(os.path.join(ROOT, "decomp", "src", "game", "snd_sub0.cpp")).read()
    m = re.search(r"Snd_dls_vol_tbl\[128\] = \{([^}]*)\}", t)
    v = [int(x) for x in m.group(1).replace("\n", " ").split(",") if x.strip()]
    assert len(v) == 128
    return v


DLS_VOL = _dls_vol()


def records(b):
    """[(type, size, dest, ofs, sndType, sndArg)] of the 1 KB header"""
    out = []
    for o in range(0x20, 0x400, 32):
        r = struct.unpack_from("<8I", b, o)
        if r[0] == NONE:
            break
        out.append(r[:6])
    return out


def _spu_time(rate, step0, exp, up):
    """seconds for an SPU envelope phase at 48 kHz (PSX/PS2 ADSR rules: shift = rate >> 2, step = step0 (- rate & 3))"""
    shift = rate >> 2
    step = (7 - (rate & 3)) if up else -8
    lvl, n = (0 if up else 0x7FFF), 0
    while (lvl < 0x7FFF if up else lvl > 0) and n < 48000 * 30:
        cyc, st = 1 << max(0, shift - 11), step << max(0, 11 - shift)
        if exp and up and lvl > 0x6000:
            cyc *= 4
        if exp and not up:
            st = st * lvl >> 15
            if st == 0:
                st = -1
        lvl += st
        n += cyc
    return n / 48000.0


def art(adsr1, adsr2, pan):
    """WTART: attack (timecents << 16, 0x80000000 = none) and release (iss_ax_set_adsr: 5 ms frames = -0x3C00000 /
    eg1Release) from the SPU ADSR; pan 0..127 (get_dls_vol_pan reads it as is)"""
    a = [0] * 20
    ar = adsr1 >> 8 & 0x7F
    at = _spu_time(ar, 0, adsr1 >> 15, True) if ar < 0x7F else 0
    a[6] = -0x80000000 if at < 0.005 else int(78643200 * math.log2(at))
    rr = adsr2 & 0x1F
    frames = max(1, round(_spu_time(rr << 2, 0, adsr2 >> 5 & 1, False) / 0.005))
    a[9] = -0x3C00000 // frames
    a[19] = pan
    return struct.pack("<20i", *a)


def vag_info(bd, off, size):
    """(samples, loop start, loop length) of the VAG frames at bd[off:off + size] (frame flags: 4 loop start, 1 end,
    2 repeat)"""
    nfr = size // 16
    ls, end = None, nfr
    for f in range(nfr):
        fl = bd[off + 16 * f + 1] if off + 16 * f + 1 < len(bd) else 1
        if fl & 4 and ls is None:
            ls = f
        if fl & 1:
            end = f + 1
            if fl & 2 and ls is not None:
                return end * 28, ls * 28, (end - ls) * 28
            break
    return end * 28, 0, 0


def block(sit, hd, bd):
    """GC type 1 block (little-endian) of one PS2 bank"""
    if len(sit) % SIT_PS2:
        raise ValueError("SIT size %#x" % len(sit))
    nsit = len(sit) // SIT_PS2
    magic, _, _, _, _, po, so, vo = struct.unpack_from("<4s7I", hd, 0)
    if magic != b"Head":
        raise ValueError("no Head")

    def chunk(o, tag):
        if hd[o:o + 4] != tag:
            raise ValueError("no %s" % tag)
        return struct.unpack_from("<I", hd, o + 8)[0] + 1

    nv = chunk(vo, b"Vagi")
    vag = [struct.unpack_from("<4I", hd, vo + 16 + 16 * k) for k in range(nv)]
    ns = chunk(so, b"Smpl")
    smpl = [hd[so + 16 + 12 * k:so + 28 + 12 * k] for k in range(ns)]
    np_ = chunk(po, b"Prog")
    progs = []
    for k in range(np_):
        o = struct.unpack_from("<I", hd, po + 0x10 + 4 * k)[0]
        if o == NONE:
            progs.append([])
            continue
        q = po + o
        progs.append([hd[q + 8 + 14 * t:q + 22 + 14 * t] for t in range(hd[q])])
    # samples: one per Vagi (+ an empty one for the empty Smpl entries)
    samples = []
    for off, size, _loop, rate in vag:
        n, ls, ll = vag_info(bd, off, size)
        samples.append((rate, off * 2, n, ls, ll))
    empty = len(samples)
    samples.append((48000, 0, 0, 0, 0))
    regions, arts, insts = [], [], []
    for tones in progs:
        kr = [0] * 128
        first = None
        for t in tones:
            lo, hi, svol, span, si = t[2], t[3], t[8], t[9], struct.unpack_from("<H", t, 12)[0]
            s = smpl[si] if si < ns else b"\xff" * 12
            if s[8:10] == b"\xff\xff" or s == b"\xff" * 12:
                adsr1, adsr2, unity, vol, pan, vi = 0x80FF, 0x5FC0, lo, 0x7F, 0x40, empty
            else:
                adsr1, adsr2 = struct.unpack_from("<HH", s, 0)
                unity, vol, pan, vi = s[5], s[6], s[7], struct.unpack_from("<H", s, 10)[0]
                if vi >= nv:
                    vi = empty
            rate, voff, n, ls, ll = samples[vi]
            v = max(0, min(127, round(svol * vol / 127)))
            ri = len(regions)
            regions.append(struct.pack("<BBhiIIII", unity, 0, 0, DLS_VOL[v] * 0x10000, ls, ll, len(arts), vi))
            arts.append(art(adsr1, adsr2, span if span != 0x40 else pan))
            first = ri if first is None else first
            for key in range(lo, min(hi, 127) + 1):
                kr[key] = ri
        if first is not None:
            kr = [r if r or any(t[2] <= 0 <= t[3] for t in tones) else first for r in kr]
        insts.append(struct.pack("<128H", *kr))
    if not regions:
        raise ValueError("no tones")
    # layout
    rnd_max = max([sit[SIT_PS2 * i + 0x13] for i in range(nsit)] + [0])
    iss = 0x20
    sit_o = 0x10
    wt_o = (sit_o + SIT_GC * nsit + 31) & ~31
    fh = 0x18
    inst_o = (fh + 31) & ~31
    reg_o = inst_o + 0x100 * len(insts)
    art_o = reg_o + 0x18 * len(regions)
    smp_o = art_o + 0x50 * len(arts)
    ctx_o = smp_o + 0x10 * len(samples)
    end = (ctx_o + 0x2E + 31) & ~31
    rnd = iss + wt_o + end                           # random-SE table: every group "none" (PS2 tables not found yet)
    out = bytearray(rnd + 4 * (rnd_max + 1) + 4)
    struct.pack_into("<II", out, 0, iss, rnd)
    struct.pack_into("<4I", out, iss, nsit, wt_o, sit_o, 0)
    for i in range(nsit):
        out[iss + sit_o + SIT_GC * i:iss + sit_o + SIT_GC * (i + 1)] = sit[SIT_PS2 * i:SIT_PS2 * i + SIT_GC]
    w = iss + wt_o
    struct.pack_into("<6I", out, w, 0, inst_o, reg_o, art_o, smp_o, ctx_o)
    for k, b in enumerate(insts):
        out[w + inst_o + 0x100 * k:w + inst_o + 0x100 * (k + 1)] = b
    for k, b in enumerate(regions):
        out[w + reg_o + 0x18 * k:w + reg_o + 0x18 * (k + 1)] = b
    for k, b in enumerate(arts):
        out[w + art_o + 0x50 * k:w + art_o + 0x50 * (k + 1)] = b
    for k, (rate, voff, n, _ls, _ll) in enumerate(samples):
        struct.pack_into("<HHIIH", out, w + smp_o + 0x10 * k, 0, min(rate, 0xFFFF), voff, n, 0)
    STATS["samples"] += len(samples) - 1
    return bytes(out + bytes(-len(out) & 31))


def banks(b):
    """[(sndType, sndArg, block, bd)] of a PS2 .snd"""
    recs = records(b)
    out = []
    for k in range(len(recs) - 2):
        (t0, s0, d0, o0, st, sa), (t1, s1, d1, o1, _, _), (t2, s2, d2, o2, _, _) = recs[k:k + 3]
        if (t0, d0, t1, d1, t2, d2) != (1, 0xFFF4, 1, 0xFFF2, 2, 0xFFF3):
            continue
        bd = b[o2:o2 + s2]
        try:
            out.append((st, sa, block(b[o0:o0 + s0], b[o1:o1 + s1], bd), bd))
            STATS["banks"] += 1
        except (ValueError, struct.error, IndexError) as ex:
            STATS["skipped"][str(ex)] = STATS["skipped"].get(str(ex), 0) + 1
    return out


def nest(name):
    """BE-headed GC nest (1 KB header + blocks + VAG) for NAME (em12, r100, ...), None without a usable PS2 bank"""
    b = ps2swap.afs().get(name + ".snd")
    if b is None or len(b) < 0x400:
        return None
    bk = banks(bytes(b))
    if not bk:
        return None
    hdr = bytearray(b"\xca\xb6\xbe\x20" * 8) + bytearray(0x3E0)
    body = bytearray()
    for i, (st, sa, blk, bd) in enumerate(bk):
        for j, (t, data) in enumerate(((1, blk), (2, bd))):
            ofs = 0x400 + len(body)
            body += data + bytes(-len(data) & 31)
            struct.pack_into(">8I", hdr, 0x20 + 32 * (2 * i + j), t, len(data), 0, ofs, st, sa, 0, 0)
    struct.pack_into(">I", hdr, 0x20 + 32 * 2 * len(bk), NONE)
    return bytes(hdr + body)


def nest_hook(buf, nofs, n):
    """conv.NEST_HOOK for PS2 nests: blocks are final, only the nest's header goes little-endian"""
    o = 0x20
    while o + 32 <= 0x400:
        r = struct.unpack_from(">8I", buf, nofs + o)
        struct.pack_into("<8I", buf, nofs + o, *r)
        if r[0] == NONE:
            break
        o += 32
    return True


def add_nest(out, name):
    """append NAME's nest to a GC-shaped 1 KB-header file image (bytearray) and its TRANS_NEST record before EOF"""
    nb = nest(name)
    if nb is None:
        return out
    o = 0x20
    while struct.unpack_from(">I", out, o)[0] != NONE:
        o += 32
    if o + 64 > 0x400:
        return out
    out += bytes(-len(out) & 31)
    struct.pack_into(">8I", out, o, 4, len(nb), 0, len(out), 0, 0, 0, 0)
    struct.pack_into(">I", out, o + 32, NONE)
    out += nb
    return out


if __name__ == "__main__":
    for nm in sys.argv[1:] or ["pl00", "em12", "wep01", "r10a"]:
        nb = nest(nm)
        print(nm, len(nb) if nb else None, STATS)
