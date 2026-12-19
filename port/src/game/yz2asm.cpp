// PSP port: C version of Capcom's yz2 decoder (the original game/yz2asm.cpp is PowerPC assembly). Ported from the
// decomp's verified Python port, tools/motion/yz2.py (its docstring documents the range coder, the adaptive models and
// the dictionary); same entry point as the assembly, called by Yz2DecodeExec (game/yz2code.cpp) after its set-up.
// The game's models in the context are not used: this keeps its own (same initial state as MODEL_SETUP + FREQ_RESET);
// the dictionary is the 0x100 x 0x1004-byte block Yz2DecodeExec allocated and zeroed ({u32 cnt; u32 ptr[0x200];
// u32 len[0x200]} per context byte, ptr = output offset + 1 so that 0 = never written).
#include "types.h"

namespace
{

enum { N_MAIN = 0x500, N_SIDE = 0x100, CUM_TOTAL = 0x8000, RING = 0x200 };

struct Model {
    int n, bits;
    u32 total, range;
    u16 freq[N_MAIN];
    u32 cum_f[N_MAIN], cum_s[N_MAIN];

    void init(int nsym)
    {
        n = nsym;
        u32 s = 0;
        for (int i = 0; i < n; i++) {  // MODEL_SETUP: 0x8000 counts dealt round-robin
            u32 f = CUM_TOTAL / n + ((u32)i < CUM_TOTAL % (u32)n ? 1u : 0u);
            cum_f[i] = f;
            cum_s[i] = s;
            s += f;
        }
        for (int i = 0; i < n; i++) {
            freq[i] = 1;  // FREQ_RESET
        }
        total = n;
        bits = 0;
        do {
            bits++;
            if (bits > 14) {
                break;
            }
        } while ((u32)n >= (1u << bits));
        range = 1u << bits;
    }
};

struct Coder {
    u32 R, C;
    const u8 *src;

    int sym(Model &m)
    {
        if (R <= 0x800000) {  // renormalise
            if (R > 0x8000) {
                C = (C << 8) | src[0];
                R <<= 8;
                src += 1;
            } else if (R > 0x80) {
                C = (C << 16) | (src[0] << 8) | src[1];
                R <<= 16;
                src += 2;
            } else {
                C = (C << 24) | (src[0] << 16) | (src[1] << 8) | src[2];
                R <<= 24;
                src += 3;
            }
        }
        u32 step = R >> 14;
        u32 value = C / step;
        int lo = 0, hi = m.n - 1;  // the last cumulative start <= value
        while (lo < hi) {
            int mid = (lo + hi + 1) >> 1;
            if (m.cum_s[mid] <= value) {
                lo = mid;
            } else {
                hi = mid - 1;
            }
        }
        int s = lo;
        C -= step * m.cum_s[s];
        R = (step * m.cum_f[s]) >> 1;
        m.freq[s]++;  // model update
        m.total++;
        if (m.bits <= 14) {
            if (m.total == m.range) {
                int sh = 15 - m.bits;
                u32 run = 0;
                for (int i = 0; i < m.n; i++) {
                    u32 v = (u32)m.freq[i] << sh;
                    m.cum_s[i] = run;
                    run += v;
                    m.cum_f[i] = v;
                }
                m.bits++;
                m.range = 1u << m.bits;
            }
        } else if (m.total > 0x7FFF) {
            u32 run = 0, tot = 0;
            for (int i = 0; i < m.n; i++) {
                u32 v = m.freq[i];
                m.cum_f[i] = v;
                m.cum_s[i] = run;
                run += v;
                if (v > 1) {
                    v >>= 1;
                    m.freq[i] = (u16)v;
                }
                tot += v;
            }
            m.total = tot;
        }
        return s;
    }
};

struct DicEnt {
    u32 cnt;
    u32 ptr[RING];
    u32 len[RING];
};
struct InEv {
    u8 *src;
    u8 *heap;
    u8 *free;
    u32 size0, size1;
};  // game/yz2code.cpp Yz2InEv

Model g_main, g_side;

}  // namespace

extern "C" void yz2Decode_Decode(void *ctx, void *dstv, u32 size, void *evp)
{
    InEv *ev = (InEv *)evp;
    DicEnt *dic = *(DicEnt **)ctx;  // Yz2Ctx::dic (offset 0)
    u8 *out = (u8 *)dstv;
    g_main.init(N_MAIN);
    g_side.init(N_SIDE);
    Coder c;
    c.R = 0x80;
    c.C = ev->src[-1];  // Yz2DecodeExec consumed the first coded byte
    c.src = ev->src;
    u32 o = 0, scan = 0;
    while (o < size) {
        u32 length;
        int s = c.sym(g_main);
        if (s > 0x3FF) {  // a literal
            out[o++] = (u8)s;
            length = 1;
        } else {  // a dictionary run under the context byte
            DicEnt *e = &dic[out[scan]];
            u32 slot = ((u32)s + e->cnt) & (RING - 1);
            u32 src = e->ptr[slot];  // output offset + 1 (0: never written)
            if (s > 0x1FF) {
                length = e->len[slot];
            } else {
                u32 t = (u32)c.sym(g_side);
                if (t > 2) {
                    length = t;
                } else if (t == 2) {
                    length = c.sym(g_side) << 8;
                    length |= c.sym(g_side);
                } else if (t == 1) {
                    length = c.sym(g_side) << 16;
                    length |= c.sym(g_side) << 8;
                    length |= c.sym(g_side);
                } else {
                    length = (u32)c.sym(g_side) << 24;
                    length |= c.sym(g_side) << 16;
                    length |= c.sym(g_side) << 8;
                    length |= c.sym(g_side);
                }
                length -= 1;
            }
            if (!src || !length || o + length > size) {
                break;  // a corrupt stream: stop rather than run wild
            }
            src -= 1;
            for (u32 k = 0; k < length; k++) {
                out[o + k] = out[src + k];  // may overlap, byte by byte
            }
            o += length;
        }
        u32 last = o - 1;  // yz2Decode_dic_set
        if (scan < last) {
            DicEnt *e = &dic[out[scan]];
            e->ptr[e->cnt] = scan + 1 + 1;
            e->len[e->cnt] = length;
            e->cnt = (e->cnt + 1) & (RING - 1);
            scan = last;
        }
    }
    ev->src = (u8 *)c.src;
}
