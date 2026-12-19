#!/usr/bin/env python3
"""Offline sound-bank conversion for the PSP port (conv.py --snd): GameCube DSP-ADPCM banks -> PSP VAG, and the
wavetable tables -> little-endian, pointing at the VAG files.

Input: the nested sound banks (TRANS_NEST type 4 parts of .das / .drs). A nest holds pairs of records: type 1 (the
block: ISS header, WTFILEHEADER, SIT, WT tables, big-endian) and type 2 (the sample PCM, raw DSP-ADPCM frames). A nest
can hold several pairs (room nests: sndType 6 = ROOM, then sndType 5 = FOOT). Pair j of the nest at header slot n of
PATH.das (n = record index in the file's 1 KB header; j = pair index in the nest) gives:
  build/disc_act/snd/PATH.nN.pJ.vag  VAG frames of all samples of the pair, back to back (16 bytes per 28 samples)
  build/disc_act/snd/PATH.nN.pJ.idx  one 32-byte little-endian record per WTSAMPLE, in table order:
                                 u32 sample_index, u32 vag_offset, u32 vag_bytes (0 = not converted),
                                 u32 rate_hz, u32 length_samples, u32 loop_start_frame, u32 loop_end_frame
                                 (0xFFFFFFFF = no loop), u32 gain
  build/disc_act/snd/alias.tsv       every converted pair -> its file (identical pairs are converted once)
The converted .das / .drs (--snd only) keep the kept nests: type 1 blocks little-endian, each WTSAMPLE offset =
VAG byte offset * 2 (nibbles, so the game's pcm_adrs * 2 + offset still gives the VAG byte address), length = samples
or 0 when not converted. Pairs that cannot be converted are cut (TRANS_NONE), as in the default output.
Formats: build/run/audio_formats.md.

usage: sndconv.py IMAGE.gcm [IMAGE.gcm ...] [--out DIR]   (conv.py --snd calls conv.snd_run with its open Discs)"""
import argparse
import hashlib
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
ROOT = os.path.dirname(os.path.dirname(HERE))
SNDCONV_SRC = os.path.join(HERE, "sndconv.c")
SNDCONV_BIN = os.path.join(ROOT, "build", "bin", "sndconv")
ATRACDENC = os.environ.get("ATRACDENC") or os.path.expanduser("~/tools/atracdenc/build/src/atracdenc")
NONE = 0xFFFFFFFF
TRANS_NONE = 0xFFFFFFFE
CTX_STRIDE = 0x2E                                 # sizeof WTADPCM
REGION_STRIDE = 0x18                              # sizeof WTREGION
SAMPLE_STRIDE = 0x10                              # sizeof WTSAMPLE
ART_STRIDE = 0x50                                 # sizeof WTART
SIT_STRIDE = 0x18                                 # sizeof SND_SIT
INST_STRIDE = 0x100                               # sizeof WTINST (keyRegion[128])


def be32(d, o):
    return struct.unpack(">I", d[o:o + 4])[0]


def _records(disc, base):
    """1 KB part header at base: [(type, size, ofs)] (ofs relative to base); stops at type -1. Entry i of the list is
    header slot i (the record at base + 0x20 + 32 * i)."""
    hdr = disc.read(base, 0x400)
    out, o = [], 0x20
    while o + 32 <= 0x400:
        t, sz, ofs = be32(hdr, o), be32(hdr, o + 4), be32(hdr, o + 12)
        if t == NONE:
            break
        out.append((t, sz, ofs))
        o += 32
    return out


def nested_banks(disc):
    """Yield (path, n, j, blob, pcm_abs, pcm_size) for every (type 1, type 2) pair of every TRANS_NEST type 4 part of
    .das/.drs (n = header slot of the nest, j = pair number in the nest), and for the sound-only files bgm/*.dat and
    ss/*/*.snd (n = 0, j = 0: the file itself holds the types 1 and 2)."""
    for path in sorted(disc.files):
        if path.endswith((".dat", ".snd")) and (path.startswith("bgm/") or path.startswith("ss/")):
            a, _ = disc.files[path]
            parts = {t2: (sz2, ofs2) for t2, sz2, ofs2 in _records(disc, a)}
            if 1 in parts and 2 in parts:
                bsz, bofs = parts[1]
                psz, pofs = parts[2]
                yield path, 0, 0, bytes(disc.read(a + bofs, bsz)), a + pofs, psz
            continue
        if not path.endswith((".das", ".drs")):
            continue
        a, _ = disc.files[path]
        for n, (t, sz, ofs) in enumerate(_records(disc, a)):
            if t != 4:
                continue
            nest = a + ofs
            recs = _records(disc, nest)
            if len(recs) % 2 or any((recs[k][0], recs[k + 1][0]) != (1, 2) for k in range(0, len(recs), 2)):
                print("sndconv: %s nest %d: records %s not (1, 2) pairs: left out" % (path, n, [r[0] for r in recs]))
                continue
            for j, k in enumerate(range(0, len(recs), 2)):
                (_, sz1, o1), (_, sz2, o2) = recs[k], recs[k + 1]
                yield path, n, j, bytes(disc.read(nest + o1, sz1)), nest + o2, sz2


def parse_bank(blob, iss=None):
    """WT tables of one block: sample records and the loop regions. Raises ValueError on a non-bank block.
    iss: offset of the ISS header in the block (nested type 1 blocks: word 0 holds it; the BGM blocks of the
    .dat / .snd files have the header at 0)."""
    if iss is None:
        iss = be32(blob, 0)
    wt = iss + be32(blob, iss + 4)                # ISS header: sit_num, wt offset, sit offset, seq offset
    fh = struct.unpack(">6I", blob[wt:wt + 24])   # WTFILEHEADER (relative to wt)
    off_reg, off_art, off_smp, off_ctx = fh[2], fh[3], fh[4], fh[5]
    if not (0 < off_smp <= off_ctx <= len(blob) and off_reg <= off_art):
        raise ValueError("no sample table")
    samples = []
    for i in range((off_ctx - off_smp) // SAMPLE_STRIDE):
        o = wt + off_smp + SAMPLE_STRIDE * i
        fmt, rate = struct.unpack(">HH", blob[o:o + 4])
        off, ln = struct.unpack(">II", blob[o + 4:o + 12])
        ai = struct.unpack(">H", blob[o + 12:o + 14])[0]
        ctx_o = wt + off_ctx + CTX_STRIDE * ai
        if ctx_o + CTX_STRIDE > len(blob):
            raise ValueError("ADPCM context out of block")
        coef = struct.unpack(">16h", blob[ctx_o:ctx_o + 32])
        gain, _, yn1, yn2 = struct.unpack(">HHhh", blob[ctx_o + 32:ctx_o + 40])
        samples.append(dict(fmt=fmt, rate=rate, off=off, len=ln, coef=coef, gain=gain, yn1=yn1, yn2=yn2))
    loops = {}
    for i in range((off_art - off_reg) // REGION_STRIDE):
        o = wt + off_reg + REGION_STRIDE * i
        ls, ll = struct.unpack(">II", blob[o + 8:o + 16])
        si = be32(blob, o + 0x14)
        if ll and si not in loops:
            loops[si] = (ls, ll)
    return samples, loops


def _build_pack(bank_blob, pcm, samples, loops):
    recs, meta = [], []
    for i, s in enumerate(samples):
        if s["fmt"] != 0 or s["len"] == 0:
            meta.append(None)
            continue
        if s["off"] % 16:                        # every sample seen starts on a DSP frame; a bank that does not is an error
            raise ValueError("sample %d not on a DSP frame (offset %#x)" % (i, s["off"]))
        byte = s["off"] // 2
        nbytes = (s["len"] + 13) // 14 * 8
        if byte + nbytes > len(pcm):             # past the PCM part: not a playable sample, left out
            meta.append(None)
            continue
        loop = loops.get(i)
        ls, ll = loop if loop else (NONE, 0)
        recs.append((i, s, pcm[byte:byte + nbytes], ls, ll))
        meta.append(len(recs) - 1)
    return recs, meta


def ensure_bin():
    if not os.path.exists(SNDCONV_BIN) or os.path.getmtime(SNDCONV_BIN) < os.path.getmtime(SNDCONV_SRC):
        os.makedirs(os.path.dirname(SNDCONV_BIN), exist_ok=True)
        subprocess.run(["cc", "-O2", "-Wall", "-o", SNDCONV_BIN, SNDCONV_SRC, "-lm"], check=True)


def run_sndconv(recs, out_vag):
    ensure_bin()
    pack = [struct.pack("<I", len(recs))]
    for i, s, data, ls, ll in recs:
        pack.append(struct.pack("<IIIII", s["rate"], s["len"], len(data), ls, ll))
        pack.append(struct.pack("<16h", *s["coef"]))
        pack.append(struct.pack("<hh", s["yn1"], s["yn2"]))
        pack.append(bytes(data))
    p = subprocess.run([SNDCONV_BIN, out_vag], input=b"".join(pack), capture_output=True, check=True)
    lines = [tuple(int(x) for x in ln.split()) for ln in p.stdout.decode().splitlines()]
    return lines


# ------------------------------------------------------------------ little-endian block (conv.py --snd)
def le_random(out, src):
    """Word 1 of a nested type 1 block = offset of the random-SE table (snd.cpp seRandomCheck): u32 tbl[] of offsets (from
    the table start; 0 = none), each pointing at {u16 num, u16 last, u16 e[num]}. src is the big-endian view, out gets the
    little-endian values (they may be the same bytes, read first)."""
    rnd = be32(src, 4)
    struct.pack_into("<I", out, 4, rnd)
    if not rnd:
        return
    lim, k, offs = 1 << 30, 0, []
    while k < lim // 4 and rnd + 4 * k + 4 <= len(src):
        v = be32(src, rnd + 4 * k)
        if v:
            lim = min(lim, v)
        offs.append(v)
        k += 1
    for k, v in enumerate(offs):
        struct.pack_into("<I", out, rnd + 4 * k, v)
        if v:
            num = struct.unpack_from(">H", src, rnd + v)[0]
            for i in range(num + 2):
                struct.pack_into("<H", out, rnd + v + 2 * i, struct.unpack_from(">H", src, rnd + v + 2 * i)[0])


def le_block(blob, newoffs):
    """Nested type 1 block -> little-endian copy of the same size. Swapped: word 0 (ISS offset), the ISS header, the
    SIT entries (u16 at 0x00, 0x0A, 0x0C, 0x16), WTFILEHEADER, the instrument keyRegion u16s, WTREGION (fineTune s16,
    the five u32 after it), WTART (20 x s32), WTSAMPLE (format, rate, offset, length, adpcmIndex) and the WTADPCM u16s
    of the contexts used. WTSAMPLE offset / length become newoffs[i] = (VAG nibble offset, samples); (0, 0) = not
    converted. Sequence bytes are not swapped: a block with a sequence table raises ValueError (the pair is cut)."""
    out = bytearray(blob)

    def w16(o):
        struct.pack_into("<H", out, o, struct.unpack_from(">H", blob, o)[0])

    def w32(o):
        struct.pack_into("<I", out, o, be32(blob, o))

    iss = be32(blob, 0)
    if be32(blob, iss + 12):
        raise ValueError("sequence table in block")
    sit_num = be32(blob, iss)
    wt = iss + be32(blob, iss + 4)
    sit = iss + be32(blob, iss + 8)
    for k in range(4):
        w32(iss + 4 * k)
    w32(0)
    le_random(out, blob)
    for i in range(sit_num):
        for o in (0x00, 0x0A, 0x0C, 0x16):
            w16(sit + SIT_STRIDE * i + o)
    off_perc, off_mel, off_reg, off_art, off_smp, off_ctx = (be32(blob, wt + 4 * k) for k in range(6))
    for k in range(6):
        w32(wt + 4 * k)
    inst = [x for x in (off_perc, off_mel) if x]
    for o in range(wt + min(inst or [off_reg]), wt + off_reg, 2):
        w16(o)
    if not (off_reg <= off_art <= off_smp <= off_ctx):
        raise ValueError("WT table order")
    for i in range((off_art - off_reg) // REGION_STRIDE):
        r = wt + off_reg + REGION_STRIDE * i
        w16(r + 2)
        for k in (4, 8, 0xC, 0x10, 0x14):
            w32(r + k)
    for i in range((off_smp - off_art) // ART_STRIDE):
        for k in range(0, ART_STRIDE, 4):
            w32(wt + off_art + ART_STRIDE * i + k)
    nsmp = (off_ctx - off_smp) // SAMPLE_STRIDE
    if len(newoffs) != nsmp:
        raise ValueError("sample count %d != %d" % (len(newoffs), nsmp))
    top_ai = -1
    for i in range(nsmp):
        b = wt + off_smp + SAMPLE_STRIDE * i
        fmt, rate, _, _, ai = struct.unpack_from(">HHIIH", blob, b)
        off, ln = newoffs[i]
        struct.pack_into("<HHIIH", out, b, fmt, rate, off, ln, ai)
        top_ai = max(top_ai, ai)
    for i in range(top_ai + 1):
        for k in range(0, CTX_STRIDE, 2):
            w16(wt + off_ctx + CTX_STRIDE * i + k)
    return bytes(out)


def _le_records(buf, base):
    out, o = [], 0x20
    while o + 32 <= 0x400:
        t = struct.unpack_from("<I", buf, base + o)[0]
        if t == NONE:
            break
        out.append((t, struct.unpack_from("<I", buf, base + o + 4)[0], struct.unpack_from("<I", buf, base + o + 12)[0]))
        o += 32
    return out


_OUT = [None]                                 # output root of the .vag files (set by convert)


def nest_in_place(buf, nofs, n, path, MAP):
    """conv.py --snd hook for the nest at nofs of the file image buf (header still big-endian): each kept pair gets its
    little-endian block in place (same size), each cut pair becomes TRANS_NONE, the header is swapped to little-endian.
    Returns False when no pair is kept (the caller cuts the nest record)."""
    slots = []
    o = 0x20
    while o + 32 <= 0x400:
        t = be32(buf, nofs + o)
        if t == NONE:
            break
        slots.append((t, be32(buf, nofs + o + 4), be32(buf, nofs + o + 12)))
        o += 32
    if len(slots) % 2 or any((slots[k][0], slots[k + 1][0]) != (1, 2) for k in range(0, len(slots), 2)):
        return False
    cut, kept = set(), False
    for j, k in enumerate(range(0, len(slots), 2)):
        ent = MAP.get((path, n, j))
        if ent is None or len(ent[1]) != slots[k][1]:
            cut.update((k, k + 1))
            continue
        vag = open(os.path.join(_OUT[0], "snd", ent[0] + ".vag"), "rb").read() if _OUT[0] else b""
        if not vag:
            cut.update((k, k + 1))
            continue
        buf[nofs + slots[k][2]: nofs + slots[k][2] + slots[k][1]] = ent[1]
        # the PCM part (record k + 1) now holds the VAG bytes, appended to the file (the runtime loads them as is)
        buf += bytes(-len(buf) & 63)
        pos = len(buf)
        buf += vag
        struct.pack_into(">II", buf, nofs + 0x20 + 32 * (k + 1) + 4, len(vag), 0)
        struct.pack_into(">I", buf, nofs + 0x20 + 32 * (k + 1) + 12, pos - nofs)
        kept = True
    for k in range(len(slots) + 1):
        base = nofs + 0x20 + 32 * k
        struct.pack_into("<8I", buf, base, *struct.unpack_from(">8I", buf, base))
        if k in cut:
            struct.pack_into("<I", buf, base, TRANS_NONE)
    return kept


# ------------------------------------------------------------------ conversion (conv.py --snd)
def convert(discs, out_root, MAP):
    """Converts the sound banks of discs (dedupe by content across them). MAP[(path, n, j)] = (canonical name, LE block)
    for every nest pair that is kept; the canonical name is the one of the first pair with the same content."""
    out_dir = os.path.join(out_root, "snd")
    os.makedirs(out_dir, exist_ok=True)
    _OUT[0] = out_root
    seen = {}
    stats = dict(banks=0, samples=0, samples_skipped=0, pcm_bytes=0, vag_bytes=0, snr=[])
    for disc in discs:
        for path, n, j, blob, pcm_abs, psz in nested_banks(disc):
            pcm = bytes(disc.read(pcm_abs, psz))
            key = hashlib.sha256(blob + pcm).hexdigest()
            if key in seen:
                if seen[key] is not None and n:
                    MAP[(path, n, j)] = seen[key]
                continue
            seen[key] = None
            name = os.path.splitext(path)[0] + ".n%d.p%d" % (n, j)
            cands = [be32(blob, 0), 0] if not n else [be32(blob, 0)]
            err = None
            for iss in cands:
                try:
                    samples, loops = parse_bank(blob, iss)
                    recs, meta = _build_pack(blob, pcm, samples, loops)
                    for _, s, data, _, _ in recs:      # every frame: coefficient index 0..7
                        if any((data[f * 8] >> 4) > 7 for f in range(len(data) // 8)):
                            raise ValueError("frame header out of range")
                    err = None
                    break
                except (ValueError, struct.error, IndexError) as e:
                    err = e
            if err is not None:
                print("sndconv: %s part %d pair %d: left out (%s)" % (path, n, j, err))
                continue
            vag_path = os.path.join(out_dir, name + ".vag")
            os.makedirs(os.path.dirname(vag_path), exist_ok=True)
            if recs:
                lines = run_sndconv(recs, vag_path)
            else:
                open(vag_path, "wb").close()
                lines = []
            idx = bytearray()
            newoffs = []
            k = 0
            for i, s in enumerate(samples):
                if meta[i] is None:
                    idx += struct.pack("<8I", i, 0, 0, s["rate"], s["len"], NONE, NONE, s["gain"])
                    newoffs.append((0, 0))
                    stats["samples_skipped"] += 1
                    continue
                vo, vb, lsf, lef, snr100 = lines[k]
                k += 1
                idx += struct.pack("<8I", i, vo, vb, s["rate"], s["len"],
                                   NONE if lsf < 0 else lsf, NONE if lef < 0 else lef, s["gain"])
                newoffs.append((vo * 2, s["len"]))
                stats["snr"].append(snr100 / 100.0)
                stats["samples"] += 1
                stats["pcm_bytes"] += len(recs[k - 1][2])
            with open(os.path.join(out_dir, name + ".idx"), "wb") as f:
                f.write(bytes(idx))
            stats["vag_bytes"] += os.path.getsize(vag_path)
            stats["banks"] += 1
            le = None
            if n:
                try:
                    le = le_block(blob, newoffs)
                except (ValueError, struct.error, IndexError) as e:
                    print("sndconv: %s part %d pair %d: block not kept (%s)" % (path, n, j, e))
            seen[key] = (name, le) if le is not None and recs else None   # a bank with no playable sample is cut
            if seen[key] is not None:
                MAP[(path, n, j)] = seen[key]
            print("sndconv: %s part %d pair %d -> snd/%s.{vag,idx} (%d samples)" % (path, n, j, name, len(recs)))
    snr = stats["snr"]
    print("sndconv: %d banks, %d samples (%d skipped), DSP %.1f MB -> VAG %.1f MB; VAG-vs-DSP SNR min %.1f median %.1f dB"
          % (stats["banks"], stats["samples"], stats["samples_skipped"], stats["pcm_bytes"] / 1e6,
             stats["vag_bytes"] / 1e6, min(snr) if snr else 0,
             sorted(snr)[len(snr) // 2] if snr else 0))
    return stats


def load_map(discs, out_root, MAP):
    """MAP as convert() builds it, from the .idx / .vag files a convert() run left in out_root/snd (no re-encoding):
    conv.py --ps2 rewrites .das / .drs with their nests kept. Banks without an .idx (left out) stay out."""
    out_dir = os.path.join(out_root, "snd")
    _OUT[0] = out_root
    seen = {}
    for disc in discs:
        for path, n, j, blob, pcm_abs, psz in nested_banks(disc):
            key = hashlib.sha256(blob + bytes(disc.read(pcm_abs, psz))).hexdigest()
            if key not in seen:
                name = os.path.splitext(path)[0] + ".n%d.p%d" % (n, j)
                ip, vp = os.path.join(out_dir, name + ".idx"), os.path.join(out_dir, name + ".vag")
                seen[key] = None
                if n and os.path.exists(ip) and os.path.exists(vp) and os.path.getsize(vp):
                    idx = open(ip, "rb").read()
                    recs = [struct.unpack_from("<8I", idx, o) for o in range(0, len(idx), 32)]
                    try:
                        seen[key] = (name, le_block(blob, [(r[1] * 2, r[4]) if r[2] else (0, 0) for r in recs]))
                    except (ValueError, struct.error, IndexError):
                        pass
            if seen[key] is not None and n:
                MAP[(path, n, j)] = seen[key]
    return MAP


def write_alias(out_root, MAP):
    with open(os.path.join(out_root, "snd", "alias.tsv"), "w") as f:
        f.write("# path\tnest_slot\tpair\tcanonical (snd/NAME.vag, snd/NAME.idx)\n")
        for (path, n, j), (name, _) in sorted(MAP.items()):
            f.write("%s\t%d\t%d\t%s\n" % (path, n, j, name))


def check(out_root, MAP, count=20, seed=1):
    """Self-test on the converted files: count random sound numbers (SIT entries of random pairs) resolved the game's
    way on the little-endian tables read back from the converted .das / .drs: SIT note -> melodic WTINST (bank * 0x100)
    -> keyRegion[program] -> WTREGION sampleIndex -> WTSAMPLE. Each checked sample: offset / 2 is 16-byte aligned, the
    VAG range lies inside the pair's .vag, and the .idx record agrees (vag offset, bytes, length). Samples with length
    0 (not converted) and SITs with the sequence (0x4) or dummy (0x8000) flag are skipped. Returns the count checked."""
    rnd = random.Random(seed)
    keys = sorted(MAP)
    done = tries = 0
    while done < count:
        tries += 1
        if tries > 100000:
            raise AssertionError("no convertible sound found")
        path, n, j = rnd.choice(keys)
        name = MAP[(path, n, j)][0]
        buf = open(os.path.join(out_root, path), "rb").read()
        top = _le_records(buf, 0)
        if top[n][0] != 4:                      # the nest was cut (no VAG data): nothing to check
            continue
        slots_ = _le_records(buf, top[n][2])
        if j * 2 + 1 >= len(slots_) or slots_[2 * j][0] != 1:
            continue
        nofs = top[n][2]
        slots = _le_records(buf, nofs)
        (t1, sz1, o1), (t2, sz2, o2) = slots[2 * j], slots[2 * j + 1]
        assert (t1, t2) == (1, 2), (path, n, j)
        assert buf[nofs + o2: nofs + o2 + sz2] == open(os.path.join(out_root, "snd", name + ".vag"), "rb").read(), (path, n, j)
        blk = buf[nofs + o1: nofs + o1 + sz1]
        u32 = lambda o: struct.unpack_from("<I", blk, o)[0]
        u16 = lambda o: struct.unpack_from("<H", blk, o)[0]
        iss = u32(0)
        sit_num, wt, sit = u32(iss), iss + u32(iss + 4), iss + u32(iss + 8)
        off_mel, off_reg, off_art, off_smp = u32(wt + 4), u32(wt + 8), u32(wt + 12), u32(wt + 16)
        nreg = (off_art - off_reg) // REGION_STRIDE
        if not sit_num:
            continue
        si = rnd.randrange(sit_num)
        flag = u16(sit + SIT_STRIDE * si + 0x16)
        if flag & 0x4 or flag & 0x8000:
            continue
        note = u16(sit + SIT_STRIDE * si)
        isp = wt + off_mel + INST_STRIDE * (note >> 8)
        ridx = u16(isp + 2 * (note & 0xFF))
        assert ridx < nreg, (path, n, j, si, ridx, nreg)
        sidx = u32(wt + off_reg + REGION_STRIDE * ridx + 0x14)
        smp = wt + off_smp + SAMPLE_STRIDE * sidx
        off, ln = u32(smp + 4), u32(smp + 8)
        if ln == 0:
            continue
        vb_off = off // 2
        assert off % 2 == 0 and vb_off % 16 == 0, (path, n, j, si, off)
        rec = struct.unpack("<8I", open(os.path.join(out_root, "snd", name + ".idx"), "rb").read()[32 * sidx:32 * sidx + 32])
        assert rec[0] == sidx and rec[1] == vb_off and rec[4] == ln, (name, sidx, rec, vb_off, ln)
        vb = rec[2]
        frames = -(-ln // 28)
        assert 16 <= vb <= frames * 16 and vb % 16 == 0, (name, sidx, vb, frames)
        assert vb_off + vb <= os.path.getsize(os.path.join(out_root, "snd", name + ".vag")), (name, sidx)
        done += 1
    print("sndconv: self-test %d sounds OK (seed %d, %d tries)" % (done, seed, tries))
    return done


# ------------------------------------------------------------------ music streams (conv.py --bgm)
# bgm/bio4str.hed holds two stream blocks (word 0 and word 1 = block offsets; snd.cpp SndInit, snd_sub3.cpp).
# Block: u32 rit_num, u32 sbh (offset of the SHD offset table, relative to the block), u32 rit (RIT table, relative).
# SHD offset table: one u32 per stream header, relative to the table start (index = RIT str_no).
# RIT entry 0x10 B: s16 str_no, ... (game request no = RIT index). SND_SHD 0x80 B (snd_drv.h).
# Block 0 plays bgm/bio4bgm.sbb, block 1 bgm/bio4evt.sbb (snd.cpp StrFileTbl = {1, 0x5F} -> dvd.cpp FileTbl).
# A stream's data is at file offset SHD.offset of its sbb; stereo: 0x8000-byte chunks, left 0x4000 then right 0x4000.
BGM_SBB = {0: "bgm/bio4bgm.sbb", 1: "bgm/bio4evt.sbb"}
BGM_CHUNK = 0x8000
BGM_RATE = 44100                                  # ATRAC3 rate (atracdenc takes 44.1 kHz only)


def nbl_to_sample(n):
    """SHD nibble offset (header nibbles counted, sample 0 at nibble 2) -> sample index in the channel."""
    f, p = divmod(n, 16)
    return f * 14 + max(p - 2, 0)


def _pairs(planar):
    """SHD coef[16] is planar (snd_str3.cpp: a[i][0] = coef[i], a[i][1] = coef[i + 8]); DSP pairs (c0, c1) per index."""
    return tuple(v for i in range(8) for v in (planar[i], planar[i + 8]))


def bgm_streams(disc):
    """Yield one dict per unique stream header of both blocks (unused RIT duplicates are merged by str_no)."""
    hed = bytes(disc.file("bgm/bio4str.hed"))
    for blk, sbb in sorted(BGM_SBB.items()):
        base = be32(hed, 4 * blk)
        num = be32(hed, base)
        sbh = base + be32(hed, base + 4)
        rit = base + be32(hed, base + 8)
        users = {}
        for i in range(num):
            users.setdefault(struct.unpack_from(">h", hed, rit + 0x10 * i)[0], []).append(i)
        for str_no in sorted(users):
            s = sbh + be32(hed, sbh + 4 * str_no)
            flag = be32(hed, s)
            if not flag & 1:
                raise ValueError("block %d stream %d: mono (not handled)" % (blk, str_no))
            # shd_flag 0x4 = loop (snd_str2.cpp; was inverted before 2026-11-27, index.tsv only)
            loop = (nbl_to_sample(be32(hed, s + 0x14)), nbl_to_sample(be32(hed, s + 0x18)) + 1) if flag & 4 else None
            yield dict(blk=blk, sbb=sbb, str_no=str_no, rits=users[str_no], flag=flag,
                       samples=be32(hed, s + 4), nibbles=be32(hed, s + 8), rate=be32(hed, s + 12),
                       loop=loop, offset=be32(hed, s + 0x1C),
                       coef=[_pairs(struct.unpack_from(">16h", hed, s + 0x20)),
                             _pairs(struct.unpack_from(">16h", hed, s + 0x40))],
                       yn1=struct.unpack_from(">2h", hed, s + 0x68), yn2=struct.unpack_from(">2h", hed, s + 0x6C))


def _sw32(b, o, n=1):
    for i in range(n):
        b[o + 4 * i:o + 4 * i + 4] = b[o + 4 * i:o + 4 * i + 4][::-1]


def _sw16(b, o, n=1):
    for i in range(n):
        b[o + 2 * i:o + 2 * i + 2] = b[o + 2 * i:o + 2 * i + 2][::-1]


def le_str_hed(hed):
    """bgm/bio4str.hed little-endian for the PSP (snd_sub3.cpp Snd_str_blk_init, snd_drv.h SND_RIT / SND_SHD): the two block
    offsets; per block three u32, the SHD offset table (u32 each), RIT entries (s16 at 0, u16 at 0x0C) and the SHDs
    (8 u32, then 46 u16 up to 0x7C)."""
    b = bytearray(hed)
    blocks = [be32(hed, 4 * i) for i in range(2)]
    _sw32(b, 0, 2)
    for base in blocks:
        num, sbh, rit = (be32(hed, base + 4 * i) for i in range(3))
        sbh += base
        rit += base
        nshd = be32(hed, sbh) // 4                        # the first header starts right after the offset table
        _sw32(b, base, 3)
        for i in range(nshd):
            _sw32(b, sbh + 4 * i)
        for i in range(num):
            _sw16(b, rit + 0x10 * i)
            _sw16(b, rit + 0x10 * i + 0x0C)
            if not 0 <= struct.unpack_from(">h", hed, rit + 0x10 * i)[0] < nshd:
                raise ValueError("RIT %d: stream number outside the header table" % i)
        for i in range(nshd):
            s = sbh + be32(hed, sbh + 4 * i)
            _sw32(b, s, 8)
            _sw16(b, s + 0x20, 46)
    return b


def le_bgmtbl(tb):
    """bgm/bgmtbl.dat little-endian (snd.h SndBgmTbl): u32 room_ofs, list_ofs; u16 room ids ending 0xFFFF at list_ofs; one u32
    offset per room at room_ofs; per room u32 num and num entries of 13 u32 (id, bgm[6], str[6])."""
    b = bytearray(tb)
    ro, lo = be32(tb, 0), be32(tb, 4)
    _sw32(b, 0, 2)
    n, o = 0, lo
    while struct.unpack_from(">H", tb, o)[0] != 0xFFFF:
        n, o = n + 1, o + 2
    _sw16(b, lo, n + 1)
    for i in range(n):
        _sw32(b, ro + 4 * i)
        r = ro + be32(tb, ro + 4 * i)
        _sw32(b, r, 1 + 13 * be32(tb, r))
    return b


def fix_at3_fact(path):
    """atracdenc writes fact samples = frames * 1024; the PSP's sceAtrac (and PPSSPP) refuse a count above
    frames * 1024 - 1105 (1105 = decoder delay) with 0x80630008. Patch the 4 bytes in place; True when changed."""
    with open(path, "r+b") as f:
        h = f.read(0x4C)
        if h[0x34:0x38] != b"fact" or h[0x44:0x48] != b"data":
            raise ValueError("%s: unexpected at3 header" % path)
        frames = (os.path.getsize(path) - 0x4C) // 384
        cur = struct.unpack_from("<I", h, 0x3C)[0]
        fix = frames * 1024 - 1105
        if cur <= fix:
            return False
        f.seek(0x3C)
        f.write(struct.pack("<I", fix))
    return True


def write_bgm_tables(disc, out_dir):
    """The game's stream table and room BGM table, little-endian, next to the .at3 files (the runtime reads them)."""
    os.makedirs(out_dir, exist_ok=True)
    for name, fn in (("bio4str.hed", le_str_hed), ("bgmtbl.dat", le_bgmtbl)):
        with open(os.path.join(out_dir, name), "wb") as f:
            f.write(fn(bytes(disc.file("bgm/" + name))))


def bgm_pack(disc, st):
    """SPACK for sndconv --stream (format in sndconv.c): the stream's raw bytes read from its sbb, zero padded."""
    a, _ = disc.files[st["sbb"]]
    nb = ((st["nibbles"] // 2) * 2 + BGM_CHUNK - 1) // BGM_CHUNK * BGM_CHUNK      # game's file_size (snd_str0.cpp)
    raw = bytes(disc.read(a + st["offset"], nb))
    raw += b"\0" * (nb - len(raw))
    pack =struct.pack("<4I", st["rate"], 2, st["samples"], nb)
    pack += b"".join(struct.pack("<16h", *c) for c in st["coef"])
    pack += struct.pack("<2h", *st["yn1"]) + struct.pack("<2h", *st["yn2"]) + raw
    return pack, raw


def convert_bgm(discs, out_root=os.path.join(ROOT, "build", "disc_act")):
    """Every music stream -> bgm/NAME_sNNN.at3 (ATRAC3 LP2 132 kbps, 44.1 kHz, RIFF) plus bgm/index.tsv.
    Per stream: DSP -> PCM (sndconv --stream), ffmpeg resample to 44.1 kHz, atracdenc; the PCM is deleted at once."""
    out_dir = os.path.join(out_root, "bgm")
    os.makedirs(out_dir, exist_ok=True)
    disc = discs[0]
    rows = []
    total_at3 = total_secs = 0.0
    ensure_bin()
    for st in bgm_streams(disc):
        flag_bad = 0
        pack, raw = bgm_pack(disc, st)
        if st["nibbles"] // 2 * 2 > len(raw):
            raise ValueError("stream data past the sbb end")
        for c in range(2):
            ch = b"".join(raw[k * BGM_CHUNK + c * 0x4000:k * BGM_CHUNK + c * 0x4000 + 0x4000]
                          for k in range(len(raw) // BGM_CHUNK))
            flag_bad += sum(1 for f in range(0, len(ch), 8) if (ch[f] >> 4) > 7)
        if flag_bad:
            raise ValueError("%s stream %d: %d DSP frames with coefficient index > 7" % (st["sbb"], st["str_no"], flag_bad))
        name = "%s_s%03d" % (os.path.splitext(os.path.basename(st["sbb"]))[0], st["str_no"])
        at3 = os.path.join(out_dir, name + ".at3")
        tmp = tempfile.mkdtemp(prefix="bgm_", dir=out_dir)
        try:
            wav = os.path.join(tmp, "pcm.wav")
            subprocess.run([SNDCONV_BIN, "--stream", wav], input=pack, check=True)
            if st["rate"] != BGM_RATE:
                wav44 = os.path.join(tmp, "pcm44.wav")
                subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", wav,
                                "-ar", str(BGM_RATE), "-ac", "2", wav44], check=True)
                wav = wav44
            subprocess.run([ATRACDENC, "-e", "atrac3", "--container", "riff", "-i", wav, "-o", at3],
                           check=True, capture_output=True)
            fix_at3_fact(at3)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        size = os.path.getsize(at3)
        secs = st["samples"] / st["rate"]
        total_at3 += size
        total_secs += secs
        lp = "-1\t-1" if st["loop"] is None else "%d\t%d" % st["loop"]
        rows.append("%d\t%d\t%s\t%d\t2\t%d\t%s\t%d\t%s\t%d\t%.2f" % (
            st["blk"], st["str_no"], ",".join(str(r) for r in st["rits"]), st["rate"], st["samples"], lp,
            BGM_RATE, os.path.relpath(at3, out_root), size, secs))
        print("sndconv bgm: %s blk %d str %d: %.1f s -> %d KB" % (st["sbb"], st["blk"], st["str_no"], secs, size // 1024))
    write_bgm_tables(disc, out_dir)
    with open(os.path.join(out_dir, "index.tsv"), "w") as f:
        f.write("# blk str_no rit_nos rate_hz channels samples loop_start loop_end(exclusive) at3_rate at3_file at3_bytes seconds\n")
        f.write("\n".join(rows) + "\n")
    print("sndconv bgm: %d streams, %.1f h, ATRAC3 %.1f MB" % (len(rows), total_secs / 3600, total_at3 / 1e6))
    return rows


def convert_bgm_vgs(discs, out_root=os.path.join(ROOT, "build", "disc_act"), jobs=8):
    """Every music stream -> bgm/NAME_sNNN.vgs (VAG at 44.1 kHz, resampled here by ffmpeg as for ATRAC; sndconv.c vgs_main) for mus.c's ATRAC-free
    path (the ME worker leaves no firmware ME program, so sceAtrac cannot run; 2026-11-27). Encodes in parallel."""
    from concurrent.futures import ThreadPoolExecutor
    out_dir = os.path.join(out_root, "bgm")
    os.makedirs(out_dir, exist_ok=True)
    disc = discs[0]
    ensure_bin()
    sts = list(bgm_streams(disc))

    def one(st):
        name = "%s_s%03d" % (os.path.splitext(os.path.basename(st["sbb"]))[0], st["str_no"])
        out = os.path.join(out_dir, name + ".vgs")
        to44 = lambda n: (n * BGM_RATE + st["rate"] // 2) // st["rate"]      # mus.c's to44: the PSP plays 44.1 kHz as is
        ls, le = (to44(st["loop"][0]), to44(st["loop"][1])) if st["loop"] else (0xFFFFFFFF, 0)
        pack, _ = bgm_pack(disc, st)
        tmp = tempfile.mkdtemp(prefix="vgs_", dir=out_dir)
        try:
            wav, raw = os.path.join(tmp, "pcm.wav"), os.path.join(tmp, "pcm44.raw")
            subprocess.run([SNDCONV_BIN, "--stream", wav], input=pack, check=True)
            subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", wav, "-ar", str(BGM_RATE), "-ac", "2",
                            "-f", "s16le", raw], check=True)
            r = subprocess.run([SNDCONV_BIN, "--vgs", out, str(ls), str(le), raw], check=True, capture_output=True)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
        snr = r.stdout.decode().split()
        return name, os.path.getsize(out), int(snr[3]) / 100, int(snr[4]) / 100

    total, worst = 0, 99.0
    with ThreadPoolExecutor(jobs) as ex:
        for name, size, l, r in ex.map(one, sts):
            total += size
            worst = min(worst, l, r)
            print("sndconv vgs: %s %d KB, SNR %.1f / %.1f dB" % (name, size // 1024, l, r))
    write_bgm_tables(disc, out_dir)
    print("sndconv vgs: %d streams, %.1f MB, worst SNR %.1f dB" % (len(sts), total / 1e6, worst))


def main():
    import conv
    ap = argparse.ArgumentParser()
    ap.add_argument("images", nargs="+")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "disc_act"))
    ap.add_argument("--fixfact", action="store_true", help="patch the fact chunk of every bgm/*.at3 in --out (see fix_at3_fact)")
    ap.add_argument("--vgs", action="store_true", help="only the music as VAG (bgm/*.vgs, see convert_bgm_vgs)")
    ap.add_argument("--tables", action="store_true", help="only bgm/bio4str.hed and bgm/bgmtbl.dat (little-endian)")
    a = ap.parse_args()
    if a.fixfact:
        n = [fix_at3_fact(os.path.join(a.out, "bgm", f)) for f in sorted(os.listdir(os.path.join(a.out, "bgm"))) if f.endswith(".at3")]
        return print("fact fixed in %d of %d files" % (sum(n), len(n)))
    if a.vgs:
        return convert_bgm_vgs([conv.Disc(i) for i in a.images], a.out)
    if a.tables:
        return write_bgm_tables(conv.Disc(a.images[0]), os.path.join(a.out, "bgm"))
    conv.snd_run([conv.Disc(i) for i in a.images], a.out)


if __name__ == "__main__":
    sys.exit(main())
