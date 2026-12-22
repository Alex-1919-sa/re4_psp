#!/usr/bin/env python3
"""Checks port/glue/occl_box.h against a plain per-pixel calculation. usage: occl_box_test.py [N=3000]
Random rooms (boxes as walls, ray cast), random boxes to test. A box may count as visible too often (slack), never as hidden when a sampled line of sight
reaches it before the wall."""
import ctypes, os, subprocess, sys, tempfile
import numpy as np
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../..")
T = tempfile.mkdtemp()
open(T + "/t.c", "w").write('#include "%s"\n' % os.path.abspath(R + "/port/glue/occl_box.h") + '''
int run(const unsigned char *a,const unsigned char *b,const unsigned char *c,const unsigned char *d,const unsigned char *e,const float *r,float tx,float ty,const float *inv,const float *lo,const float *hi,const int *q){
 OcclView v; float R[3][3]; const unsigned char *lv[5]={a,b,c,d,e}; for(int i=0;i<5;i++)v.level[i]=lv[i]; v.w=128;v.h=64;v.inv=inv;
 for(int i=0;i<9;i++)R[i/3][i%3]=r[i]; occl_view_set(&v,R,tx,ty); return occl_box_hidden(&v,lo,hi,q[0],q[1],q[2],q[3],0);}
''')
subprocess.check_call(["cc", "-O2", "-Wall", "-shared", "-fPIC", "-o", T + "/t.so", T + "/t.c"]); lib = ctypes.CDLL(T + "/t.so")
F, B = ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_ubyte)
rng = np.random.default_rng(1); W, H, FAR, ty = 128, 64, 24000., .6062; tx = 2 * ty; SS = 3
inv = np.array([255 / (FAR * (m + 2)) for m in range(255)] + [0], np.float32)
def enter(d, lo, hi):
    with np.errstate(all="ignore"): a, b = lo / d, hi / d
    n, f = np.nanmax(np.minimum(a, b), -1), np.nanmin(np.maximum(a, b), -1); return np.where((f >= n) & (f > 0), np.maximum(n, 0), np.inf)
bad = hid = exact = 0; N = int(sys.argv[1]) if len(sys.argv) > 1 else 3000
for room in range(N // 100):
    yaw, pit = rng.uniform(0, 6.28), rng.uniform(-.5, .4); f = np.array([np.sin(yaw) * np.cos(pit), np.sin(pit), np.cos(yaw) * np.cos(pit)])
    x = np.cross(f, (0, 1, 0)); x /= np.linalg.norm(x); y = np.cross(x, f); r = np.array([x, y, -f], np.float32)
    def dirs(n): J, I = np.mgrid[0:H * n, 0:W * n]; return f + x * (((I + .5) / n - 64) / 64 * tx)[..., None] - y * (((J + .5) / n - 32) / 32 * ty)[..., None]
    d1, dn = dirs(1), dirs(SS); D = np.full((H, W), np.inf); Dn = np.full((H * SS, W * SS), np.inf)
    for _ in range(12):
        c = f * rng.uniform(2000, 14000) + rng.uniform(-6000, 6000, 3); h = rng.uniform(100, 3500, 3); h[rng.integers(3)] = 50
        if (abs(c) <= h + 300).all(): continue
        D = np.minimum(D, enter(d1, c - h, c + h)); Dn = np.minimum(Dn, enter(dn, c - h, c + h))
    P = [np.minimum(255, np.nan_to_num(D * 255 / FAR, posinf=255)).astype(np.uint8)]
    for _ in range(4): q = P[-1]; P.append(np.ascontiguousarray(np.maximum(np.maximum(q[::2, ::2], q[1::2, ::2]), np.maximum(q[::2, 1::2], q[1::2, 1::2]))))
    for _ in range(100):
        c = f * rng.uniform(-2000, 20000) + rng.uniform(-8000, 8000, 3); h = rng.uniform(100, 5000, 3); lo, hi = (c - h).astype(np.float32), (c + h).astype(np.float32)
        if (abs(c) <= h).all(): continue
        q = np.array([0, W - 1, 0, H - 1], np.int32); C = np.array([c + h * np.array(s) for s in np.ndindex(2, 2, 2) for s in [[2 * k - 1 for k in s]]]); z = C @ f
        if z.min() > 200:   # the box's own rectangle, as the game passes it
            X, Y = (C @ x / z / tx + 1) * 64, (1 - C @ y / z / ty) * 32; q = np.array([max(0, np.floor(X.min())), min(W - 1, np.floor(X.max())), max(0, np.floor(Y.min())), min(H - 1, np.floor(Y.max()))], np.int32)
            if q[0] > q[1] or q[2] > q[3]: continue
        got = lib.run(*[p.ctypes.data_as(B) for p in P], r.ctypes.data_as(F), ctypes.c_float(tx), ctypes.c_float(ty), inv.ctypes.data_as(F), lo.ctypes.data_as(F), hi.ctypes.data_as(F), q.ctypes.data_as(ctypes.POINTER(ctypes.c_int)))
        t = enter(dn, lo, hi); wall = np.repeat(np.repeat(P[0], SS, 0), SS, 1); lim = np.where(wall == 255, np.inf, (wall.astype(float) + 2) * FAR / 255)
        seen = np.isfinite(t) & (t < lim * .999); hid += got; exact += not seen.any(); bad += bool(got and seen.any())
print("%d boxes: hidden exactly %d, found hidden %d, WRONGLY hidden %d" % (N, exact, hid, bad)); sys.exit(bad > 0)
