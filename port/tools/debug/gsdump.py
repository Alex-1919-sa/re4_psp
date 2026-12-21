#!/usr/bin/env python3
"""PCSX2 GS dump reader (2026-12-17; the 2026-12-05 parser was not kept): a single-frame .gs.zst -> the draws of the
frame with their GS state, for comparing the PS2's rendering with the port's (colours, blending, post passes).
usage: gsdump.py DUMP.gs[.zst] [--draws] [--big]
Format (PCSX2 2.x GSDump): u32 0xFFFFFFFF, u32 header size, header (u32 state version, state size, serial offset /
size, crc, screenshot w, h, offset, size; then serial + screenshot RGBA), GS state (state size bytes), 8 KB privileged
registers, then packets: u8 id; 0 transfer (u8 path, u32 size, GIF data), 1 vsync (u8 field), 2 FIFO read (u32 size),
3 registers (8 KB).
GIF: 128-bit tags (NLOOP 15 bits, EOP, PRE bit 46, PRIM 47..57, FLG 58..59 (0 packed, 1 reglist, 2 image), NREG
60..63, REGS 64..127); A+D writes the general registers (ALPHA_1 0x42, TEST_1 0x47, FRAME_1 0x4C, TEX0 via 0x06)."""
import collections
import os
import struct
import subprocess
import sys


def load(path):
    if path.endswith(".zst"):
        return subprocess.run(["zstd", "-dc", path], capture_output=True, check=True).stdout
    return open(path, "rb").read()


class Draw:
    __slots__ = ("prim", "tex0", "alpha", "test", "frame", "zbuf", "tex1", "clamp", "fba", "verts", "rgba", "st")

    def key(self):
        p = self.prim
        return (p & 7, (p >> 4) & 1, (p >> 6) & 1, self.alpha if (p >> 6) & 1 else None,
                (self.tex0 >> 20) & 0x3F if (p >> 4) & 1 else None, (self.tex0 >> 35) & 3 if (p >> 4) & 1 else None,
                self.frame & 0x1FF)


def parse(b):
    assert struct.unpack_from("<I", b, 0)[0] == 0xFFFFFFFF, "old dump format"
    hs = struct.unpack_from("<I", b, 4)[0]
    sv, ss = struct.unpack_from("<II", b, 8)
    o = 8 + hs + ss + 8192
    regs = {0x06: 0, 0x42: 0, 0x47: 0, 0x4C: 0, 0x4E: 0, 0x14: 0, 0x08: 0, 0x4A: 0, 0x00: 0}
    prim, rgba, draws, cur, nv = 0, (128, 128, 128, 128), [], None, 0
    st = (0.0, 0.0, 1.0)   # per-vertex S, T, Q (packed ST) or U, V (UV, texels x 16)
    vsyncs = 0
    q_reg = 1.0
    need = {0: 1, 1: 2, 2: 2, 3: 3, 4: 3, 5: 3, 6: 2}

    def kick():
        nonlocal cur
        if cur is None:
            cur = Draw()
            cur.prim, cur.tex0, cur.alpha, cur.test, cur.frame = prim, regs[0x06], regs[0x42], regs[0x47], regs[0x4C]
            cur.zbuf, cur.tex1, cur.clamp, cur.fba = regs[0x4E], regs[0x14], regs[0x08], regs[0x4A]
            cur.verts, cur.rgba, cur.st = [], [], []
            draws.append(cur)
        cur.rgba.append(rgba)
        cur.st.append(st)

    def setreg(r, v):
        nonlocal prim, cur, rgba, st
        if r == 0x00:
            prim = v & 0x7FF
            cur = None
        elif r == 0x01:
            rgba = (v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF)
            if v >> 32:   # A+D RGBAQ: Q in the high word
                st = (st[0], st[1], struct.unpack("<f", struct.pack("<I", v >> 32))[0])
        elif r == 0x02:   # A+D ST (floats); Q from RGBAQ
            st = (struct.unpack("<f", struct.pack("<I", v & 0xFFFFFFFF))[0], struct.unpack("<f", struct.pack("<I", v >> 32))[0], st[2])
        elif r == 0x03:   # A+D UV (texels x 16)
            st = ((v & 0x3FFF) / 16.0, ((v >> 16) & 0x3FFF) / 16.0, 0.0)
        elif r in (0x04, 0x05, 0x0C, 0x0D):
            x, y = (v & 0xFFFF) / 16.0, ((v >> 16) & 0xFFFF) / 16.0
            kick()
            cur.verts.append((x, y))
        elif r in regs:
            if regs[r] != v:
                cur = None
            regs[r] = v

    while o < len(b):
        pid = b[o]
        o += 1
        if pid == 0:
            path, size = b[o], struct.unpack_from("<I", b, o + 1)[0]
            o += 5
            end, q = o + size, o
            while q + 16 <= end:
                lo, hi = struct.unpack_from("<QQ", b, q)
                q += 16
                nloop, flg, nreg = lo & 0x7FFF, (lo >> 58) & 3, (lo >> 60) & 0xF or 16
                if (lo >> 46) & 1:
                    setreg(0x00, (lo >> 47) & 0x7FF)
                rl = [(hi >> (4 * i)) & 0xF for i in range(nreg)]
                if flg == 0:
                    for _ in range(nloop):
                        for r in rl:
                            if q + 16 > end:
                                break
                            a, c = struct.unpack_from("<QQ", b, q)
                            q += 16
                            if r == 0xE:
                                setreg(c & 0xFF, a)
                            elif r == 0x1:
                                setreg(0x01, (a & 0xFF) | ((a >> 32) & 0xFF) << 8 | (c & 0xFF) << 16 | ((c >> 32) & 0xFF) << 24)
                            elif r in (0x4, 0x5):
                                setreg(0x05, (a & 0xFFFF) | ((a >> 32) & 0xFFFF) << 16)
                            elif r == 0x0:
                                setreg(0x00, a & 0x7FF)
                            elif r == 0x2:
                                st = (struct.unpack("<f", struct.pack("<I", a & 0xFFFFFFFF))[0], struct.unpack("<f", struct.pack("<I", a >> 32))[0],
                                      struct.unpack("<f", struct.pack("<I", c & 0xFFFFFFFF))[0])
                            elif r == 0x3:
                                st = ((a & 0x3FFF) / 16.0, ((a >> 32) & 0x3FFF) / 16.0, 0.0)
                            elif r == 0xF:
                                pass
                            else:
                                setreg(r, a)
                elif flg == 1:
                    n = nloop * nreg
                    for k in range(n):
                        v = struct.unpack_from("<Q", b, q + 8 * k)[0]
                        r = rl[k % nreg]
                        if r == 0x2:   # reglist ST: S low 32, T high 32 (floats); Q comes with RGBAQ
                            st = (struct.unpack("<f", struct.pack("<I", v & 0xFFFFFFFF))[0],
                                  struct.unpack("<f", struct.pack("<I", v >> 32))[0], q_reg)
                        elif r == 0x1:   # reglist RGBAQ: RGBA low 32, Q high 32
                            q_reg = struct.unpack("<f", struct.pack("<I", v >> 32))[0]
                            st = (st[0], st[1], q_reg)
                            setreg(0x01, v & 0xFFFFFFFF)
                        elif r == 0x3:
                            st = ((v & 0x3FFF) / 16.0, ((v >> 16) & 0x3FFF) / 16.0, 0.0)
                        elif r != 0xE and r != 0xF:
                            setreg(r, v)
                    q += 8 * n + (8 if n & 1 else 0)
                else:
                    q += 16 * nloop
            o = end
        elif pid == 1:
            vsyncs += 1
            o += 1
        elif pid == 2:
            o += 4
        elif pid == 3:
            o += 8192
        else:
            raise ValueError("packet id %d at %#x" % (pid, o - 1))
    return draws, vsyncs


def area(d):
    if not d.verts:
        return 0
    xs, ys = [v[0] for v in d.verts], [v[1] for v in d.verts]
    return (max(xs) - min(xs)) * (max(ys) - min(ys))


_C, _A = ("Cs", "Cd", "0", "?"), ("As", "Ad", "FIX", "?")
ALPHA_NAME = lambda a: "(%s-%s)*%s+%s fix %d" % (_C[a & 3], _C[(a >> 2) & 3], _A[(a >> 4) & 3], _C[(a >> 6) & 3],
                                                 (a >> 32) & 0xFF)


def main():
    a = sys.argv[1:]
    draws, vs = parse(load(a[0]))
    print("%d draws, %d vsyncs" % (len(draws), vs))
    grp = collections.OrderedDict()
    for d in draws:
        grp.setdefault(d.key(), []).append(d)
    print("prim tme abe blend                         psm tfx fbp   draws  verts  med RGB  area")
    for k, ds in grp.items():
        cols = sorted(sum(c[:3]) // 3 for d in ds for c in d.rgba)
        print("%-4d %-3d %-3d %-30s %-4s %-3s %-5x %5d %6d  %4d  %8.0f" % (
            k[0], k[1], k[2], ALPHA_NAME(k[3]) if k[3] is not None else "-", "%x" % k[4] if k[4] is not None else "-",
            k[5] if k[5] is not None else "-", k[6], len(ds), sum(len(d.verts) for d in ds),
            cols[len(cols) // 2] if cols else -1, sum(area(d) for d in ds)))
    if "--big" in a:
        print("draws covering >= 40% of the screen (post passes):")
        for i, d in enumerate(draws):
            if area(d) >= 0.4 * 640 * 448 * 16 / 16:
                print(" #%d prim %d tme %d abe %d %s tbp %#x psm %#x tfx %d fbp %#x rgba %s" % (
                    i, d.prim & 7, (d.prim >> 4) & 1, (d.prim >> 6) & 1, ALPHA_NAME(d.alpha), d.tex0 & 0x3FFF,
                    (d.tex0 >> 20) & 0x3F, (d.tex0 >> 35) & 3, d.frame & 0x1FF, d.rgba[:2]))


if __name__ == "__main__":
    main()
