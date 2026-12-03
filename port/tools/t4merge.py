# usage: t4merge.py BASE_DIR NEW_DIR SND_DIR OUT_DIR  (dirs hold st1/<files>)
# data files: OUT = SND with the bytes where NEW differs from BASE; sidecars: OUT = v3 of SND's rows (via SND/../ge.pak) + NEW-only keys
import sys, os, struct, glob
MAGIC = 0x43534547
base, new, snd, out = sys.argv[1:5]
pak = open(os.path.join(snd, "..", "ge.pak"), "rb")
def rows(p):
    b = open(p, "rb").read()
    m, ver, n, _ = struct.unpack_from("<4I", b)
    assert m == MAGIC and ver in (3, 4), p
    r = [struct.unpack_from("<4I", b, 16 + 16 * i) for i in range(n)]
    if ver == 3:
        return {(k1, k2): b[o:o + s] for k1, k2, o, s in r}
    d = {}
    for k1, k2, o, s in r:
        pak.seek(o); d[(k1, k2)] = pak.read(s)
    return d
os.makedirs(out, exist_ok=True)
for fb in sorted(glob.glob(os.path.join(base, "*"))):
    name = os.path.basename(fb); fn = os.path.join(new, name); fs = os.path.join(snd, name)
    if name.endswith(".ge"):
        a, b, s = rows(fb), rows(fn), rows(fs)
        add = {k: v for k, v in b.items() if k not in a}
        gone = [k for k in a if k not in b]
        m = dict(s); m.update(add)
        keys = sorted(m)
        off = 16 + 16 * len(keys); hdr = [struct.pack("<4I", MAGIC, 3, len(keys), 0)]; body = []
        for k in keys:
            v = m[k]; hdr.append(struct.pack("<4I", k[0], k[1], off, len(v))); body.append(v + b"\0" * (-len(v) % 16)); off += len(v) + (-len(v) % 16)
        open(os.path.join(out, name), "wb").write(b"".join(hdr + body))
        print("%s: snd %d rows, +%d new, %d base-only" % (name, len(s), len(add), len(gone)))
    else:
        A, B, S = open(fb, "rb").read(), open(fn, "rb").read(), bytearray(open(fs, "rb").read())
        assert len(A) == len(B), name
        diff = [i for i in range(len(A)) if A[i] != B[i]]
        bad = sum(1 for i in diff if i >= len(S) or S[i] != A[i])
        for i in diff:
            S[i] = B[i]
        open(os.path.join(out, name), "wb").write(S)
        print("%s: %d bytes changed, %d where SND != BASE" % (name, len(diff), bad))
