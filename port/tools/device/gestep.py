#!/usr/bin/env python3
"""gestep.py LOG: walk the GE commands a gestep.txt run logged (gx.c gs_before), draw by draw.
Prints each kick (pad read, prims, vertices, textures) and everything the GE should never be given."""
import re, sys
kicks, mem, cur = [], {}, None
for l in open(sys.argv[1], errors="replace"):
    if m := re.search(r"gs: pad (\d+) phase (\d+) kick (\w+)\.\.(\w+)(.*)", l):
        cur = dict(pad=int(m[1]), phase=int(m[2]), a=int(m[3], 16), b=int(m[4], 16), words={}, state="NONE", back=m[5]); kicks.append(cur)
    elif m := re.search(r"gs(c?) ([0-9a-f]{8}):((?: [0-9a-f]{8})+)", l):
        a = int(m[2], 16)
        for i, w in enumerate(m[3].split()): (mem if m[1] else cur["words"])[(a + i * 4) & 0x1FFFFFFF] = int(w, 16)
    elif cur and (m := re.search(r"gs: state (\S+) after (\d+)", l)): cur["state"] = f"{m[1]} {m[2]} us"
ok = lambda a: 0x04000000 <= a < 0x04400000 or 0x08800000 <= a < 0x0C000000
R, base = [0] * 256, 0
def walk(k, words, a, b, depth=0):
    global base
    pc = a & 0x1FFFFFFF
    while b is None or pc < b & 0x1FFFFFFF:
        w = words.get(pc)
        if w is None: k["bad"].append(f"no word at {pc:08x}"); return
        op, v = w >> 24, w & 0xFFFFFF; pc += 4
        if op == 0x10: base = (w << 8) & 0x0F000000
        elif op == 0x01: R[1] = base | v
        elif op == 0x02: R[2] = base | v
        elif op == 0x0A:
            t = base | v
            if t in mem or not depth: walk(k, mem, t, None, depth + 1)   # nested ones: checked on the PSP (gsbad lines)
        elif op == 0x08: pc = base | v          # libgu jumps over vertices in the list
        elif op == 0x0B: return
        elif op == 0x04:
            n, vt = v & 0xFFFF, R[0x12]; k["prims"] += 1; k["verts"] += n
            if not n: k["bad"].append("prim of 0 vertices")
            if not ok(R[1]): k["bad"].append(f"vertex address {R[1]:08x}")
            if vt >> 11 & 3 and not ok(R[2]): k["bad"].append(f"index address {R[2]:08x}")
            k["vt"].add(vt)
            if R[0x1E] & 1:
                t = (R[0xA8] << 8 & 0x0F000000) | R[0xA0]; bw = R[0xA8] & 0xFFFF; s = R[0xB8]
                k["tex"].add(f"{t:08x}/{bw}w/{1 << (s & 15)}x{1 << (s >> 8 & 15)}/f{R[0xC3] & 15}")
                if not ok(t): k["bad"].append(f"texture address {t:08x}")
                if not bw or (s & 15) > 9 or (s >> 8 & 15) > 9: k["bad"].append(f"texture size {s:06x} width {bw}")
                for lv in range(1, (R[0xC2] >> 16 & 7) + 1):
                    t = (R[0xA8 + lv] << 8 & 0x0F000000) | R[0xA0 + lv]
                    if not ok(t) or not R[0xA8 + lv] & 0xFFFF: k["bad"].append(f"mip {lv} address {t:08x} width {R[0xA8 + lv] & 0xFFFF}")
        elif op == 0xC4 and not ok((R[0xB1] << 8 & 0x0F000000) | R[0xB0]): k["bad"].append(f"CLUT address {R[0xB1]:06x} {R[0xB0]:06x}")
        elif op == 0xEA: k["bad"].append(f"block transfer {R[0xB2]:06x} {R[0xB3]:06x} -> {R[0xB4]:06x} {R[0xB5]:06x} size {R[0xEE]:06x}")
        elif op in (0x2B, 0x3B, 0x3D, 0x3F, 0x41, *range(0x42, 0x4C), *range(0x63, 0x87), 0xCD, 0xCE) and v >> 15 & 0xFF == 0xFF: k["bad"].append(f"NaN/inf in register {op:02x}")
        if op not in (1, 2): R[op] = v
for k in kicks:
    k.update(bad=[], prims=0, verts=0, tex=set(), vt=set())
    walk(k, k["words"], k["a"], k["b"])
for i, k in enumerate(kicks):
    last = i >= len(kicks) - 2
    if k["bad"] or k["back"] or last or "-v" in sys.argv:
        print(f"#{i} pad {k['pad']} phase {k['phase']} {k['a']:08x}..{k['b']:08x}{k['back']} state {k['state']} prims {k['prims']} verts {k['verts']} vt {[hex(v) for v in k['vt']]} tex {sorted(k['tex'])[:6]}")
        for b in sorted(set(k["bad"])): print("    BAD", b)
print(len(kicks), "kicks, pads", sorted({k["pad"] for k in kicks}))
