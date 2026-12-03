#!/usr/bin/env python3
"""PSNR of the colour + mask pairs as T8 (texconv.pair_t8) vs their source RGBA (CMPR colour, mask alpha), level 0.
usage: PAIR_T8=1 t8q.py DISC.gcm GLOB OUTDIR   (converts GLOB into OUTDIR, prints one row per pair and a summary)"""
import os, sys
os.environ["PAIR_T8"] = "1"
import numpy as np
import conv, texconv
rows, orig = [], texconv.pair_t8
def hook(colgx, alpha, w, h, nmax=5):
    r = orig(colgx, alpha, w, h, nmax)
    if r:
        pw, ph, _ = texconv.level_dims(w, h, 14)
        full = texconv._cmpr_rgba(colgx, pw, ph)
        src = np.array([full[y * pw + x][:3] + [alpha[y * w + x]] for y in range(h) for x in range(w)], float)
        pal = np.frombuffer(r[0], np.uint8).reshape(256, 4).astype(float)
        sw = np.frombuffer(r[2][:w * h], np.uint8)
        lin = np.zeros(w * h, np.uint8); o = 0
        for by in range(h // 8):
            for bx in range(w // 16):
                for rr in range(8):
                    i = (by * 8 + rr) * w + bx * 16; lin[i:i + 16] = sw[o:o + 16]; o += 16
        rec = pal[lin]
        mse = ((src - rec) ** 2).mean()
        ncol = len(np.unique(src.astype(np.uint8), axis=0))
        rows.append((w, h, 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse), ncol, int(((src[:, 3] > 0) != (rec[:, 3] > 0)).sum()), conv.CUR_PATH))
    return r
texconv.pair_t8 = hook
sys.argv = [sys.argv[0], sys.argv[1], "--only", sys.argv[2], "--out", sys.argv[3]]
conv.main()
for r in rows: print("t8q: %dx%d psnr %.1f colours %d alpha-class errors %d %s" % r)
p = [r[2] for r in rows]
if p: print("t8q: %d pairs, mean %.1f dB, min %.1f, under 30: %d, exact %d, class errors %d" % (len(p), np.mean(p), min(p), sum(x < 30 for x in p), sum(x >= 99 for x in p), sum(r[4] for r in rows)))
