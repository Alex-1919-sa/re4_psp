#!/usr/bin/env python3
"""PS2 music -> PSP (2026-12-04, PS2 assets only): BIO4DAT.AFS ADX streams -> bgm/bio4{bgm,evt}_sNNN.vgs + bgm/bio4str.hed + bgm/bgmtbl.dat.

The PS2 game plays every music request as one ADX file of BIO4DAT.AFS (SLUS_211.34: fn_0016eb40 stream request ->
fn_00172bc8 -> fn_0016c210 file number = RIT number + 1 for block 0, + 82 for block 1; datinfo.dat lists the same order:
st000.adx, st001.adx, st001a.adx, ...). PS2 bio4str.hed is still the GC layout (big-endian, DSP SHDs), where several RITs
share one SHD (GC st001 serves RIT 1 and 2); the PS2 has one ADX per RIT (st001 / st001a). So the hed written here gives RIT i
its own SHD i (copy of its old SHD with rate / samples / loop from the ADX header), and mus.c opens bio4{bgm,evt}_s{i}.vgs.
RITs whose AFS entry is size0.dat have no music on the PS2 either (no .vgs; mus.c logs and drops the request).
Decode: ffmpeg (adpcm_adx) at 44.1 kHz stereo, then sndconv --vgs (VAG, loop in 44.1 kHz samples).

usage: ps2bgm.py [--out build/disc_ps2] [-j 8] [--only blk:rit,...]"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import ps2swap   # noqa: E402
import sndconv   # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
AFS_BASE = {0: 1, 1: 82}                  # fn_0016c210
BLK_NAME = {0: "bgm", 1: "evt"}
RIT_END = {0: 81, 1: 281}                 # the hed of the disc stops before the music only the PS2 has: bgm 63..66 The Mercenaries, the rest Separate Ways
RIT_LIKE = {0: 61, 1: 239}                # the RIT whose settings the added ones take
be32 = lambda b, o: struct.unpack_from(">I", b, o)[0]


def adx_info(h):
    """ADX header: channels, rate, samples, loop (start, end) in samples or None (v3 loop at 0x18, v4 at 0x24, flag 1)."""
    if h[:2] != b"\x80\x00":
        raise ValueError("not ADX")
    hdr = struct.unpack_from(">H", h, 2)[0] + 4           # data start; loop fields must lie before it
    ch, (rate, n), ver = h[7], struct.unpack_from(">II", h, 8), h[18]
    lo = 0x24 if ver == 4 else 0x18
    loop = None
    if lo + 0x14 <= hdr - 6:
        lf, ls, _, le, _ = struct.unpack_from(">5I", h, lo)
        if lf == 1 and ls < le <= n:
            loop = (ls, le)
    return ch, rate, n, loop


def sample_to_nbl(s):
    """inverse of sndconv.nbl_to_sample (14 samples per 8-byte DSP frame, sample 0 at nibble 2)"""
    f, p = divmod(s, 14)
    return f * 16 + p + 2


def rits(hed):
    """per block: number of RITs, SHD offset and bytes of each, from the big-endian hed; with the added ones (RIT_END)"""
    out = {}
    for blk in (0, 1):
        base = be32(hed, 4 * blk)
        num, sbh, rit = be32(hed, base), base + be32(hed, base + 4), base + be32(hed, base + 8)
        out[blk] = (num, [sbh + be32(hed, sbh + 4 * struct.unpack_from(">h", hed, rit + 0x10 * i)[0]) for i in range(num)],
                    [hed[rit + 0x10 * i:rit + 0x10 * i + 0x10] for i in range(num)])
        shds, ritb = out[blk][1:]
        more = max(0, RIT_END[blk] - num)
        out[blk] = (num + more, shds + [shds[RIT_LIKE[blk]]] * more, ritb + [ritb[RIT_LIKE[blk]]] * more)
    return out


def new_hed(hed, info):
    """big-endian hed with one SHD per RIT (RIT i -> SHD i); info[(blk, i)] = adx_info or None"""
    tab = rits(hed)
    out = bytearray(8 + 8)
    for blk in (0, 1):
        num, shds, ritb = tab[blk]
        base = len(out)
        struct.pack_into(">I", out, 4 * blk, base)
        sbh_rel = 0x10
        rit_rel = sbh_rel + 4 * num + 0x80 * num
        blkb = bytearray(rit_rel + 0x10 * num)
        struct.pack_into(">III", blkb, 0, num, sbh_rel, rit_rel)
        for i in range(num):
            struct.pack_into(">I", blkb, sbh_rel + 4 * i, 4 * num + 0x80 * i)
            shd = bytearray(hed[shds[i]:shds[i] + 0x80])
            a = info.get((blk, i))
            if a:
                ch, rate, n, loop = a
                flag = be32(shd, 0) & ~4 | (4 if loop else 0)
                struct.pack_into(">IIII", shd, 0, flag, n, sample_to_nbl(n), rate)
                if loop:
                    struct.pack_into(">II", shd, 0x14, sample_to_nbl(loop[0]), sample_to_nbl(loop[1] - 1))
                elif i >= be32(hed, be32(hed, 4 * blk)):      # an added one: not the loop of the RIT it was copied from
                    struct.pack_into(">II", shd, 0x14, 0, 0)
            blkb[sbh_rel + 4 * num + 0x80 * i:sbh_rel + 4 * num + 0x80 * i + 0x80] = shd
            r = bytearray(ritb[i])
            struct.pack_into(">h", r, 0, i)
            blkb[rit_rel + 0x10 * i:rit_rel + 0x10 * i + 0x10] = r
        out += blkb
        while len(out) % 0x20:
            out += b"\0"
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "disc_ps2"))
    ap.add_argument("-j", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--only", default="", help="blk:rit,... (tests)")
    a = ap.parse_args()
    afs = ps2swap.afs()
    hed = afs.get("bio4str.hed")
    out_dir = os.path.join(a.out, "bgm")
    os.makedirs(out_dir, exist_ok=True)
    sndconv.ensure_bin()
    tab = rits(hed)
    jobs, info = [], {}
    for blk in (0, 1):
        for i in range(tab[blk][0]):
            o, sz = afs.ents[AFS_BASE[blk] + i]
            if not sz:
                continue
            afs.f.seek(afs.base + o)
            info[(blk, i)] = adx_info(afs.f.read(0x80))
            jobs.append((blk, i, afs.base + o, sz))
    only = {tuple(int(x) for x in s.split(":")) for s in a.only.split(",") if s}
    if only:
        jobs = [j for j in jobs if j[:2] in only]
    with open(os.path.join(out_dir, "bio4str.hed"), "wb") as f:
        f.write(sndconv.le_str_hed(new_hed(hed, info)))
    with open(os.path.join(out_dir, "bgmtbl.dat"), "wb") as f:
        f.write(afs.get("bgmtbl.dat"))           # PS2 bgmtbl.dat is little-endian already (unlike its hed)
    for blk in (0, 1):   # Snd_str_req needs a disc entry for the stream file; mus.c does the reads (files.idx has no GC FST to supply it)
        with open(os.path.join(out_dir, "bio4%s.sbb" % BLK_NAME[blk]), "wb") as f:
            f.write(bytes(2048))
    rate44 = sndconv.BGM_RATE

    def one(j):
        blk, i, o, sz = j
        with open(afs.path, "rb") as f:
            f.seek(o)
            adx = f.read(sz)
        ch, rate, n, loop = info[(blk, i)]
        to44 = lambda s: (s * rate44 + rate // 2) // rate
        ls, le = (to44(loop[0]), to44(loop[1])) if loop else (0xFFFFFFFF, 0)
        name = "bio4%s_s%03d" % (BLK_NAME[blk], i)
        tmp = tempfile.mkdtemp(prefix="ps2bgm_", dir=out_dir)
        try:
            src, raw = os.path.join(tmp, "s.adx"), os.path.join(tmp, "pcm44.raw")
            open(src, "wb").write(adx)
            subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", src, "-ar", str(rate44), "-ac", "2",
                            "-f", "s16le", raw], check=True)
            r = subprocess.run([sndconv.SNDCONV_BIN, "--vgs", os.path.join(out_dir, name + ".vgs"), str(ls), str(le), raw],
                               check=True, capture_output=True)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        return name, n / rate, loop is not None, r.stdout.decode().split()

    total = 0
    with ThreadPoolExecutor(a.j) as ex:
        for k, (name, secs, lp, snr) in enumerate(ex.map(one, jobs)):
            total += secs
            print("ps2bgm: %d/%d %s %.1f s%s" % (k + 1, len(jobs), name, secs, " loop" if lp else ""), flush=True)
    print("ps2bgm: %d streams, %.1f min, %d RITs without ADX" % (len(jobs), total / 60,
          sum(tab[b][0] for b in (0, 1)) - len(info)))


if __name__ == "__main__":
    main()
