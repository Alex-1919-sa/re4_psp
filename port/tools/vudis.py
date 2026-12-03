#!/usr/bin/env python3
"""Minimal PS2 VU micro-mode disassembler. usage: vudis.py ELF PACKET_VADDR [start_instr end_instr]"""
import struct, sys

F = 'xyzw'
def dest(w): return ''.join(F[i] for i in range(4) if w >> (24 - i) & 1)
def bc(w): return F[w & 3]

UP = {0x1c: 'mulq', 0x1d: 'maxi', 0x1e: 'muli', 0x1f: 'minii', 0x20: 'addq', 0x21: 'maddq', 0x22: 'addi', 0x23: 'maddi',
      0x24: 'subq', 0x25: 'msubq', 0x26: 'subi', 0x27: 'msubi', 0x28: 'add', 0x29: 'madd', 0x2a: 'mul', 0x2b: 'max',
      0x2c: 'sub', 0x2d: 'msub', 0x2e: 'opmsub', 0x2f: 'mini'}
UPBC = ['add', 'sub', 'madd', 'msub', 'max', 'mini', 'mul']
SP = {0x10: 'itof0', 0x11: 'itof4', 0x12: 'itof12', 0x13: 'itof15', 0x14: 'ftoi0', 0x15: 'ftoi4', 0x16: 'ftoi12',
      0x17: 'ftoi15', 0x1c: 'mulaq', 0x1d: 'abs', 0x1e: 'mulai', 0x1f: 'clip', 0x20: 'addaq', 0x21: 'maddaq',
      0x22: 'addai', 0x23: 'maddai', 0x24: 'subaq', 0x25: 'msubaq', 0x26: 'subai', 0x27: 'msubai', 0x28: 'adda',
      0x29: 'madda', 0x2a: 'mula', 0x2c: 'suba', 0x2d: 'msuba', 0x2e: 'opmula', 0x2f: 'nop'}
SPBC = ['adda', 'suba', 'madda', 'msuba']

def upper(w):
    d, ft, fs, fd, op = dest(w), w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, w & 63
    fl = ''.join(c for b, c in ((31, '[I]'), (30, '[E]'), (28, '[D]'), (27, '[T]')) if w >> b & 1)
    if op < 0x1c:
        return f'{UPBC[op >> 2]}{bc(w)}.{d} vf{fd},vf{fs},vf{ft}{bc(w)}' + fl
    if op in UP:
        return f'{UP[op]}.{d} vf{fd},vf{fs},vf{ft}' + fl
    if op >= 0x3c:
        o2 = (w >> 6 & 31) << 2 | (w & 3)
        if o2 < 0x10: return f'{SPBC[o2 >> 2]}{bc(w)}.{d} ACC,vf{fs},vf{ft}{bc(w)}' + fl
        if 0x18 <= o2 < 0x1c: return f'mula{bc(w)}.{d} ACC,vf{fs},vf{ft}{bc(w)}' + fl
        if o2 == 0x2f: return 'nop' + fl
        if o2 == 0x1f: return f'clipw.xyz vf{fs},vf{ft}' + fl
        if o2 in SP:
            n = SP[o2]
            if n.startswith(('itof', 'ftoi', 'abs')): return f'{n}.{d} vf{ft},vf{fs}' + fl
            return f'{n}.{d} ACC,vf{fs},vf{ft}' + fl
    return f'up?{w:08x}'

LO40 = {0x30: 'iadd', 0x31: 'isub', 0x32: 'iaddi', 0x34: 'iand', 0x35: 'ior'}
LOSP = {0x30: 'move', 0x31: 'mr32', 0x34: 'lqi', 0x35: 'sqi', 0x36: 'lqd', 0x37: 'sqd', 0x38: 'div', 0x39: 'sqrt',
        0x3a: 'rsqrt', 0x3b: 'waitq', 0x3c: 'mtir', 0x3d: 'mfir', 0x3e: 'ilwr', 0x3f: 'iswr', 0x40: 'rnext',
        0x41: 'rget', 0x42: 'rinit', 0x43: 'rxor', 0x64: 'mfp', 0x68: 'xtop', 0x69: 'xitop', 0x6c: 'xgkick',
        0x70: 'esadd', 0x71: 'ersadd', 0x72: 'eleng', 0x73: 'erleng', 0x76: 'esum', 0x78: 'esqrt', 0x79: 'ersqrt',
        0x7a: 'ercpr', 0x7b: 'waitp', 0x7c: 'esin', 0x7d: 'eatan', 0x7e: 'eexp'}
LO = {0x00: 'lq', 0x01: 'sq', 0x04: 'ilw', 0x05: 'isw', 0x08: 'iaddiu', 0x09: 'isubiu', 0x10: 'fceq', 0x11: 'fcset',
      0x12: 'fcand', 0x13: 'fcor', 0x14: 'fseq', 0x15: 'fsset', 0x16: 'fsand', 0x17: 'fsor', 0x18: 'fmeq',
      0x1a: 'fmand', 0x1b: 'fmor', 0x1c: 'fcget', 0x20: 'b', 0x21: 'bal', 0x24: 'jr', 0x25: 'jalr', 0x28: 'ibeq',
      0x29: 'ibne', 0x2c: 'ibltz', 0x2d: 'ibgtz', 0x2e: 'iblez', 0x2f: 'ibgez'}

def s11(v): return v - 0x800 if v & 0x400 else v

def lower(w, pc):
    op, d, t, s = w >> 25, dest(w), w >> 16 & 31, w >> 11 & 31
    if op == 0x40:
        sub = w & 63
        if sub in LO40:
            if sub == 0x32: return f'iaddi vi{t},vi{s},{(w >> 6 & 31) - (32 if w >> 10 & 1 else 0)}'
            return f'{LO40[sub]} vi{w >> 6 & 31},vi{s},vi{t}'
        if sub >= 0x3c:
            o2 = (w >> 6 & 31) << 2 | (w & 3)
            n = LOSP.get(o2, f'lo?{o2:x}')
            if n in ('lqi', 'lqd'): return f'{n}.{d} vf{t},(vi{s}{"++" if n=="lqi" else "--"})'
            if n in ('sqi', 'sqd'): return f'{n}.{d} vf{s},(vi{t}{"++" if n=="sqi" else "--"})'
            if n in ('div', 'rsqrt'): return f'{n} Q,vf{s}{F[w >> 21 & 3]},vf{t}{F[w >> 23 & 3]}'
            if n == 'sqrt': return f'sqrt Q,vf{t}{F[w >> 23 & 3]}'
            if n in ('mtir',): return f'mtir vi{t},vf{s}{F[w >> 21 & 3]}'
            if n in ('mfir',): return f'mfir.{d} vf{t},vi{s}'
            if n in ('ilwr', 'iswr'): return f'{n}.{d} vi{t},(vi{s})'
            if n in ('move', 'mr32'): return f'{n}.{d} vf{t},vf{s}'
            if n == 'xgkick': return f'xgkick vi{s}'
            if n in ('xtop', 'xitop'): return f'{n} vi{t}'
            if n in ('mfp',): return f'mfp.{d} vf{t},P'
            if n.startswith('e') or n == 'waitp': return f'{n} P,vf{s}'
            return n
        return f'lo40?{sub:x}'
    n = LO.get(op)
    if n is None: return f'lo?{w:08x}'
    imm = s11(w & 0x7ff)
    if n in ('lq',): return f'lq.{d} vf{t},{imm}(vi{s})'
    if n in ('sq',): return f'sq.{d} vf{s},{imm}(vi{t})'
    if n in ('ilw', 'isw'): return f'{n}.{d} vi{t},{imm}(vi{s})'
    if n in ('iaddiu', 'isubiu'): return f'{n} vi{t},vi{s},{(w >> 10 & 0x7800) | (w & 0x7ff)}'
    if n in ('b', 'bal'): return f'{n} {"vi%d," % t if n == "bal" else ""}{pc + 1 + imm:#x}'
    if n.startswith('ib'):
        return f'{n} vi{t},vi{s},{pc + 1 + imm:#x}' if n in ('ibeq', 'ibne') else f'{n} vi{s},{pc + 1 + imm:#x}'
    if n in ('jr', 'jalr'): return f'{n} vi{s}'
    if n.startswith('fc') or n.startswith('fs') or n.startswith('fm'): return f'{n} vi1,{w & 0xffffff:#x}'
    return n

def load(elf, vaddr):
    d = open(elf, 'rb').read()
    o = vaddr - 0x100000 + 0x1000
    qwc = struct.unpack_from('<I', d, o)[0] & 0xffff
    end, o, mem = o + 16 + qwc * 16, o + 8, {}
    while o < end:
        w = struct.unpack_from('<I', d, o)[0]; o += 4
        cmd = w >> 24 & 0x7f
        if cmd == 0x4a:
            n, a = (w >> 16 & 0xff) or 256, w & 0xffff
            for i in range(n): mem[a + i] = struct.unpack_from('<II', d, o + i * 8)
            o += n * 8
    return mem

if __name__ == '__main__':
    mem = load(sys.argv[1], int(sys.argv[2], 16))
    a0, a1 = (int(sys.argv[3], 0), int(sys.argv[4], 0)) if len(sys.argv) > 4 else (0, max(mem) + 1)
    for pc in range(a0, a1):
        if pc not in mem: continue
        lo, up = mem[pc]
        u = upper(up)
        l = f'loi {struct.unpack("<f", struct.pack("<I", lo))[0]:g}' if up >> 31 & 1 else lower(lo, pc)
        print(f'{pc:04x}  {u:<38} {l}')
