#!/usr/bin/env python3
"""refsweep pairs by numbers (2026-12-17): per room mean / p10 / p50 / p90 luma and a 3x3 grid of luma means, PS2 vs
port (480x272 PNG each; the port HUD strip and the PS2 picture as they are). Sorted by grid difference.
usage: refstats.py [DIR]   (default build/refsweep)"""
import glob
import os
import struct
import subprocess
import sys

D = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "..", "build", "refsweep")


def luma(png):
    bmp = png + ".bmp"
    subprocess.run(["sips", "-s", "format", "bmp", "-z", "136", "240", png, "--out", bmp], stdout=subprocess.DEVNULL, check=True)
    b = open(bmp, "rb").read()
    os.remove(bmp)
    off = struct.unpack_from("<I", b, 10)[0]
    w, h = struct.unpack_from("<ii", b, 18)
    bpp = struct.unpack_from("<H", b, 28)[0] // 8
    row = (w * bpp + 3) & ~3
    H = abs(h)
    img = []
    for y in range(H):
        yy = H - 1 - y if h > 0 else y
        o = off + yy * row
        img.append([(299 * b[o + bpp * x + 2] + 587 * b[o + bpp * x + 1] + 114 * b[o + bpp * x]) // 1000 for x in range(w)])
    return w, H, img


def stats(png):
    w, h, img = luma(png)
    flat = sorted(v for r in img for v in r)
    n = len(flat)
    grid = [sum(img[y][x] for y in range(gy * h // 3, (gy + 1) * h // 3) for x in range(gx * w // 3, (gx + 1) * w // 3)) /
            ((h // 3) * (w // 3)) for gy in range(3) for gx in range(3)]
    return sum(flat) / n, flat[n // 10], flat[n // 2], flat[9 * n // 10], grid


def main():
    rows = []
    for f in sorted(glob.glob(os.path.join(D, "ps2", "r*.png"))):
        name = os.path.basename(f)[:-4]
        q = os.path.join(D, "port", name + ".png")
        if not os.path.exists(q):
            continue
        a, b = stats(f), stats(q)
        gd = sum(abs(x - y) for x, y in zip(a[4], b[4])) / 9
        rows.append((gd, name, a, b))
    print("room  grid|d|  mean ps2/port   p10        p50        p90")
    for gd, name, a, b in sorted(rows, reverse=True):
        print("%s  %5.1f   %5.1f/%5.1f  %3d/%3d   %3d/%3d   %3d/%3d" % (name, gd, a[0], b[0], a[1], b[1], a[2], b[2], a[3], b[3]))
    m = [r[2][0] - r[3][0] for r in rows]
    print("rooms %d, mean luma PS2 - port: %.1f (port darker in %d)" % (len(rows), sum(m) / len(m), sum(1 for x in m if x > 0)))


if __name__ == "__main__":
    main()
