# PSNR of cmpr_t4 vs the DXT1 decode, split by GX-mipmapped / single-level headers (T4_GCMIP quality gate)
import sys, os, math, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import conv, texconv
from conv import be16, be32
mipped, rows = set(), []
orig_tex, orig_t4 = texconv.texture, texconv.cmpr_t4
def tex(d, off, w, h, fmt, levels, end):
    if fmt == 14 and levels > 1:
        mipped.add(hashlib.md5(bytes(d[off:off + texconv.level_size(w, h, 14)])).hexdigest()[:8])
    return orig_tex(d, off, w, h, fmt, levels, end)
def cmpr_t4(gx0, w, h):
    r = orig_t4(gx0, w, h)
    if r:
        pw, ph, _ = texconv.level_dims(w, h, 14)
        full = texconv._cmpr_rgba(gx0, pw, ph)
        pal, t4 = r
        row = w // 2; lin = bytearray(len(t4)); o = 0
        for by in range(h // 8):
            for bx in range(row // 16):
                for rr in range(8):
                    i = (by * 8 + rr) * row + bx * 16; lin[i:i + 16] = t4[o:o + 16]; o += 16
        se = n = 0
        for y in range(h):
            for x in range(w):
                k = y * w + x; c = pal[lin[k >> 1] >> 4 if k & 1 else lin[k >> 1] & 15]; s = full[y * pw + x]
                if s[3] == 0 and c[3] == 0: continue
                se += sum((c[m] - s[m]) ** 2 for m in range(3)); n += 3
        rows.append((w, h, 99.0 if se == 0 else 10 * math.log10(255 ** 2 * n / se), hashlib.md5(gx0).hexdigest()[:8], conv.CUR_PATH))
    return r
texconv.texture = tex; texconv.cmpr_t4 = cmpr_t4
sys.argv = ["conv.py", os.path.expanduser("~/Downloads/re4_g4be08/disc1.gcm"), "--only", sys.argv[1], "--out", sys.argv[2]]
conv.main()
with open(sys.argv[2] + ".psnr", "w") as f:
    for r in rows: f.write("%d %d %.2f %s %s %d\n" % (r + (r[3] in mipped,)))
print("t4q rows", len(rows), "mipped headers", len(mipped))
