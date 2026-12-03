#!/usr/bin/env python3
"""Offline movie conversion for the PSP port (conv.py --av): Sofdec movie/*.sfd -> build/disc_snd/movie/.

Each unique movie becomes three files (formats in build/run/audio_formats.md):
  NAME.h264  H.264 Annex B elementary stream, baseline, 480x272, 29.97 fps, access units split by AUD NALs
             (SPS/PPS repeated on every IDR). Not a PMF: no open-source PMF muxer is used.
  NAME.at3   ATRAC3 (LP2, 132 kbps, 44.1 kHz stereo) in a RIFF WAVE container (fmt tag 0x0270), from atracdenc.
  NAME.idx   one 16-byte little-endian record per access unit: u32 offset, u32 size (into NAME.h264),
             u32 pts (90 kHz ticks, frame n = n * 3003), u32 flags (bit 0 = IDR).

Source: the .sfd is MPEG-PS with mpeg1video 512x336 (SAR 200:219) and ADX audio 32 kHz stereo; ffmpeg demuxes
it. Picture: the display aspect is kept (scale by SAR, then fit into 480x272 and pad with black bars).

Movies are identical across the two discs (same bytes); a name present on both discs is converted once, and a
name with different bytes on the two discs is an error.

usage: avconv.py IMAGE.gcm [IMAGE.gcm ...] [--out DIR]   (conv.py --av calls convert() with its open Disc)"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sndconv

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PTS_STEP = 3003                                   # 90 kHz ticks per frame at 30000/1001
ATRACDENC = os.environ.get("ATRACDENC") or os.path.expanduser("~/tools/atracdenc/build/src/atracdenc")
VIDEO_FILTER = ("setsar=200/219,scale=iw*sar:ih,"              # square pixels: 512x336 -> 467x336 (DAR kept)
                "scale=480:272:force_original_aspect_ratio=decrease,"
                "pad=512:272:(480-iw)/2:(oh-ih)/2:black,setsar=1")        # 512 wide (GE rows), picture in the left 480


def _annexb_units(data):
    """(start, end) of every NAL unit in an Annex B stream (start includes the start code)."""
    starts = []
    i = data.find(b"\x00\x00\x01")
    while i >= 0:
        starts.append(i)
        i = data.find(b"\x00\x00\x01", i + 3)
    units = []
    for k, s in enumerate(starts):
        e = starts[k + 1] if k + 1 < len(starts) else len(data)
        if e - s > 3 and data[e - 1:e] == b"\x00" and k + 1 < len(starts):
            e -= 1                               # the zero before a 4-byte start code belongs to the next unit
        units.append((s, e))
    return units


def build_index(h264_path):
    """Access units from the stream: a new AU starts at each AUD (NAL type 9). Returns the 16-byte records."""
    with open(h264_path, "rb") as f:
        data = f.read()
    aus = []                                     # [start, flags]
    for s, e in _annexb_units(data):
        t = data[s + 3] & 0x1F
        if t == 9:
            aus.append([s, 0])
        elif not aus:
            raise ValueError("stream does not start with an AUD")
        if t == 5:
            aus[-1][1] |= 1
    recs = []
    for n, (s, flags) in enumerate(aus):
        e = aus[n + 1][0] if n + 1 < len(aus) else len(data)
        recs.append(struct.pack("<IIII", s, e - s, n * PTS_STEP, flags))
    return b"".join(recs), len(aus)


def _run(args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


MVCONV_SRC = os.path.join(os.path.dirname(os.path.abspath(__file__)), "mvconv.c")
MVCONV_BIN = os.path.join(ROOT, "build", "bin", "mvconv")
MV_W, MV_H = 512, 272                             # GE texture rows of 512 texels; the picture is the left 480


def ensure_mvconv():
    if not os.path.exists(MVCONV_BIN) or os.path.getmtime(MVCONV_BIN) < os.path.getmtime(MVCONV_SRC):
        os.makedirs(os.path.dirname(MVCONV_BIN), exist_ok=True)
        subprocess.run(["cc", "-O2", "-Wall", "-o", MVCONV_BIN, MVCONV_SRC, "-lz", "-lm"], check=True)


def convert_one(name, sfd, out_dir, tmp):
    """NAME.mvd (mvconv.c: GE DXT1 frames, XOR delta + zlib) and NAME.vgs (sndconv.c VAG at 44.1 kHz, no loop) for
    port/glue/mov.c (2026-11-27: the ME worker leaves no firmware ME, so no H.264 / ATRAC decoding on the PSP)."""
    src = os.path.join(tmp, name + ".sfd")
    with open(src, "wb") as f:
        f.write(sfd)
    raw = os.path.join(tmp, name + ".raw")
    _run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", src, "-map", "0:a:0",
          "-ar", "44100", "-ac", "2", "-f", "s16le", raw])
    sndconv.ensure_bin()
    subprocess.run([sndconv.SNDCONV_BIN, "--vgs", os.path.join(out_dir, name + ".vgs"), "4294967295", "0", raw],
                   check=True, stdout=subprocess.DEVNULL)
    ensure_mvconv()
    ff = subprocess.Popen(["ffmpeg", "-hide_banner", "-loglevel", "error", "-i", src, "-map", "0:v:0",
                           "-r", "30000/1001", "-vf", VIDEO_FILTER, "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
                          stdout=subprocess.PIPE)
    r = subprocess.run([MVCONV_BIN, os.path.join(out_dir, name + ".mvd"), str(MV_W), str(MV_H), "30000", "1001"],
                       stdin=ff.stdout, check=True, capture_output=True)
    ff.stdout.close()
    if ff.wait():
        raise SystemExit("avconv: ffmpeg failed on %s" % name)
    os.remove(raw)
    os.remove(src)
    return r.stdout.decode().strip()


def convert(discs, out_root=os.path.join(ROOT, "build", "disc_snd"), only=None):
    """discs: open conv.Disc objects (both discs). Writes out_root/movie/NAME.{mvd,vgs} for every movie/*.sfd."""
    if not shutil.which("ffmpeg"):
        raise SystemExit("avconv: needs ffmpeg on PATH")
    out_dir = os.path.join(out_root, "movie")
    os.makedirs(out_dir, exist_ok=True)
    seen = {}                                    # name -> sha256 of the bytes already converted
    tmp = tempfile.mkdtemp(prefix="avconv_")
    try:
        for disc in discs:
            for path in sorted(disc.files):
                if not (path.startswith("movie/") and path.endswith(".sfd")):
                    continue
                name = os.path.basename(path)[:-4]
                if only and name not in only:
                    continue
                sfd = bytes(disc.file(path))
                digest = hashlib.sha256(sfd).hexdigest()
                if name in seen:
                    if seen[name] != digest:
                        raise SystemExit("avconv: movie %s differs between discs" % name)
                    print("avconv: %s same bytes as an earlier disc, skipped" % path)
                    continue
                seen[name] = digest
                print("avconv: %s -> movie/%s.{mvd,vgs}: %s" % (path, name, convert_one(name, sfd, out_dir, tmp)))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return seen


def main():
    import conv
    ap = argparse.ArgumentParser()
    ap.add_argument("images", nargs="+", help="one or more disc images (the movies are merged)")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "disc_snd"))
    ap.add_argument("--only", nargs="*", help="movie names (default: all)")
    a = ap.parse_args()
    convert([conv.Disc(i) for i in a.images], a.out, a.only)


if __name__ == "__main__":
    sys.exit(main())
