#!/usr/bin/env python3
"""Two walks (device/walk.sh), picture against picture. usage: walk_diff.py DIR_REFERENCE DIR_TEST [OUT_DIR]
The camera sways, so each pixel is compared with the best match within 3 pixels, on pictures averaged over 3 x 3. Prints, per stop, the share of the
picture that differs and its biggest connected area (12 x 12 pixel blocks); writes reference | test | marked differences."""
import os, struct, subprocess, sys, tempfile, zlib
import numpy as np
A, B = sys.argv[1:3]; OUT = sys.argv[3] if len(sys.argv) > 3 else None; T = tempfile.mkdtemp()
def load(p):
    b = T + "/x.bmp"; subprocess.run(["sips", "-s", "format", "bmp", p, "--out", b], capture_output=True, check=True)
    d = open(b, "rb").read(); o = struct.unpack_from("<I", d, 10)[0]; w, h = struct.unpack_from("<ii", d, 18); n = struct.unpack_from("<H", d, 28)[0] // 8; st = (w * n + 3) & ~3
    a = np.frombuffer(d, np.uint8, st * abs(h), o).reshape(abs(h), st)[:, :w * n].reshape(abs(h), w, n)[:, :, :3][:, :, ::-1].astype(float); return a if h < 0 else a[::-1]
def save(p, a):
    a = a.clip(0, 255).astype(np.uint8); h, w, _ = a.shape; c = lambda t, b: struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    open(p, "wb").write(b"\x89PNG\r\n\x1a\n" + c(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + c(b"IDAT", zlib.compress(b"".join(b"\0" + r.tobytes() for r in a))) + c(b"IEND", b""))
def blur(a): return sum(np.roll(np.roll(a, i, 0), j, 1) for i in (-1, 0, 1) for j in (-1, 0, 1)) / 9
if OUT: os.makedirs(OUT, exist_ok=True)
for f in sorted(os.listdir(A)):
    if not f.endswith(".png") or not os.path.exists(B + "/" + f): continue
    a0, b0 = load(A + "/" + f), load(B + "/" + f); a, b = blur(a0), blur(b0); best = np.full(a.shape[:2], 1e9)
    for i in range(-3, 4):
        for j in range(-3, 4): best = np.minimum(best, abs(a - np.roll(np.roll(b, i, 0), j, 1)).max(2))
    bad = best > 22; bad[:26] = False; bad[195:, 360:] = False   # the text line, the weapon display
    blk = bad[:264, :480].reshape(22, 12, 40, 12).mean((1, 3)) > .5; seen = set(); big = []
    for s in zip(*np.where(blk)):
        if s in seen: continue
        st, n = [s], []; seen.add(s)
        while st:
            q = st.pop(); n.append(q)
            for d in ((0, 1), (1, 0), (0, -1), (-1, 0)):
                r = (q[0] + d[0], q[1] + d[1])
                if 0 <= r[0] < 22 and 0 <= r[1] < 40 and blk[r] and r not in seen: seen.add(r); st.append(r)
        big.append(n)
    big.sort(key=len, reverse=True); g = big[0] if big else []
    print("%s differs %4.1f %% | biggest area %3d blocks%s" % (f[:-4], bad.mean() * 100, len(g), " around x %d y %d" % (np.mean([q[1] for q in g]) * 12 + 6, np.mean([q[0] for q in g]) * 12 + 6) if g else ""))
    if OUT: m = b0.copy(); m[bad] = m[bad] * .3 + np.array([255, 0, 0]) * .7; save(OUT + "/" + f, np.concatenate([a0, b0, m], 1))
