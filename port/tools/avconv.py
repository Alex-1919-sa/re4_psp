#!/usr/bin/env python3
"""Offline movie conversion for the PSP port: Sofdec movie/*.sfd -> build/disc_act/movie/. Each movie becomes two files:
  NAME.pmf  H.264, 480x272, 29.97 fps, no sound (pmf.py): the PSP's firmware decodes it (port/glue/mov.c)
  NAME.vgs  the sound as VAG, 44.1 kHz stereo, no loop (sndconv.c): the game's mixer plays it (mus.c)

Source: the .sfd is MPEG-PS with mpeg1video 512x336 (SAR 200:219) and ADX audio 32 kHz stereo; ffmpeg demuxes it.
Run by ps2iso.py movies."""
import os
import subprocess
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor, as_completed

import pmf
import sndconv

# Full screen: the 512x336 picture is the game's 16:9 view (the PS2 shows it letterboxed on a 4:3 screen, like the game itself);
# the stream's pixel aspect (200:219) says otherwise and squashed people (2026-12-19).
VIDEO_FILTER = "fps=30000/1001,scale=480:272:flags=lanczos,setsar=1"
# What the PSP decodes: main profile 2.1, one reference picture, one slice, no B pictures, an IDR at least every 59 pictures.
# threads=1: the same bytes on every computer. crf 16, weaker deblocking, bits for dark and grainy areas: closest to the disc's
# picture on r100s03, demo1 and r120s99 (SSIM 0.969 -> 0.986 for r100s03 against crf 22, 2026-12-22).
X264 = ["-c:v", "libx264", "-preset", "slow", "-profile:v", "main", "-level:v", "2.1", "-pix_fmt", "yuv420p", "-crf", "16",
        "-maxrate", "2000k", "-bufsize", "1875k", "-x264-params",
        "ref=1:bframes=0:weightp=0:cabac=1:8x8dct=0:slices=1:keyint=59:min-keyint=12:aud=1:repeat-headers=1:nal-hrd=vbr"
        ":pic-struct=1:force-cfr=1:threads=1:deblock=-2,-2:aq-mode=3:psy-rd=1.0,0.1"]


def convert_one(name, sfd, out_dir, tmp):
    src, raw, es = (os.path.join(tmp, name + e) for e in (".sfd", ".raw", ".264"))
    with open(src, "wb") as f:
        f.write(sfd)
    ff = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y", "-i", src]
    subprocess.run(ff + ["-map", "0:a:0", "-ar", "44100", "-ac", "2", "-f", "s16le", raw], check=True)
    subprocess.run([sndconv.SNDCONV_BIN, "--vgs", os.path.join(out_dir, name + ".vgs"), "4294967295", "0", raw],
                   check=True, stdout=subprocess.DEVNULL)
    subprocess.run(ff + ["-map", "0:v:0", "-vf", VIDEO_FILTER] + X264 + ["-f", "h264", es], check=True)
    with open(es, "rb") as f:
        movie = pmf.mux(f.read())
    with open(os.path.join(out_dir, name + ".pmf"), "wb") as f:
        f.write(movie)
    for f in (src, raw, es):
        os.remove(f)
    return "%.1f MB" % (len(movie) / 1e6)


def convert(disc, names, out_root):
    """out_root/movie/NAME.{pmf,vgs} for each name; disc: ps2iso.MovDisc"""
    if b"libx264" not in subprocess.run(["ffmpeg", "-hide_banner", "-encoders"], capture_output=True).stdout:
        raise SystemExit("avconv: needs ffmpeg with the libx264 encoder")
    out_dir = os.path.join(out_root, "movie")
    os.makedirs(out_dir, exist_ok=True)
    sndconv.ensure_bin()
    names = sorted(names, key=lambda n: -disc.files["movie/%s.sfd" % n][1])   # largest first: no long movie left alone at the end
    reading = threading.Lock()                   # the disc image is one open file

    def job(name):
        with reading:
            sfd = disc.file("movie/%s.sfd" % name)
        return name, convert_one(name, sfd, out_dir, tmp)

    with tempfile.TemporaryDirectory(prefix="avconv_") as tmp, ThreadPoolExecutor(os.cpu_count()) as pool:
        size_of = {n: disc.files["movie/%s.sfd" % n][1] for n in names}
        ready = 0
        for j in as_completed([pool.submit(job, n) for n in names]):
            name, size = j.result()
            ready += size_of[name]
            print("avconv: %d%% %s: %s" % (100 * ready // sum(size_of.values()), name, size), flush=True)
