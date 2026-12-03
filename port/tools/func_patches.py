"""Whole-function replacements for prep.py: decomp functions written in PowerPC assembly, re-done in C for the PSP.
FUNCS[path] = [(signature line, new function text)]; prep.py replaces from the signature line to the function's
closing brace (the first line that is exactly "}")."""

SINCOS = '''
{
    x = x%s;
    if (!(x < 12.0f && x > -12.0f) || (re4_r2off & 0x20)) {   // 2026-11-27: the VFPU sine is exact to 1e-6 over -12..12 rad: no wrap there
        x = LIMIT_ANGLE(x);
    }
    // PSP port (2026-11-19): VFPU sine of the wrapped angle (was the paired-single Taylor series in C, ~0.45 ms a
    // frame; the VFPU result is within 1e-6 of libm over -12..12 rad, gx.c self-check)
    union { f32 f; u32 u; } a, b;
    a.f = x;
    __asm__ volatile("mtv %%1, S000\\n" "vcst.s S001, VFPU_2_PI\\n" "vmul.s S000, S000, S001\\n" "vsin.s S000, S000\\n" "mfv %%0, S000\\n"
                     : "=r"(b.u) : "r"(a.u));
    return b.f;
}
'''

GQR = '''
// PSP port: GQR6 (paired-single quantisation) as a value: bits 0-2 store type, 8-13 store scale, 16-18 load type,
// 24-29 load scale (types 4 u8, 5 u16, 6 s8, 7 s16; scales signed 6-bit, value = q * 2^-scale on load, f * 2^scale
// on store, saturating).
static u32 psp_gqr6;
static inline f32 gqr_ld(const void* p, int i)
{
    u32 t = (psp_gqr6 >> 16) & 7;
    int sc = (int)((psp_gqr6 >> 24) & 63);
    if (sc >= 32) sc -= 64;
    f32 v;
    switch (t) {
    case 4: v = (f32)((const u8*)p)[i]; break;
    case 5: v = (f32)((const u16*)p)[i]; break;
    case 6: v = (f32)((const s8*)p)[i]; break;
    case 7: v = (f32)((const s16*)p)[i]; break;
    default: return ((const f32*)p)[i];
    }
    return sc ? __builtin_ldexpf(v, -sc) : v;
}
static inline void gqr_st(void* p, int i, f32 f)
{
    u32 t = psp_gqr6 & 7;
    int sc = (int)((psp_gqr6 >> 8) & 63);
    if (sc >= 32) sc -= 64;
    if (sc) f = __builtin_ldexpf(f, sc);
    int lo = t == 4 || t == 5 ? 0 : t == 6 ? -128 : -32768, hi = t == 4 ? 255 : t == 5 ? 65535 : t == 6 ? 127 : 32767;
    int q = f < (f32)lo ? lo : f > (f32)hi ? hi : (int)f;
    switch (t) {
    case 4: ((u8*)p)[i] = (u8)q; break;
    case 5: ((u16*)p)[i] = (u16)q; break;
    case 6: ((s8*)p)[i] = (s8)q; break;
    case 7: ((s16*)p)[i] = (s16)q; break;
    default: ((f32*)p)[i] = f; break;
    }
}
// one vertex through the ROMtx (columns a0-2, a3-5, a6-8, translation a9-11) at re4_lc + index * 0x30
static inline void sk1(void* d, const void* s, u32 idx)
{
    const f32* a = (const f32*)(re4_lc + idx * 0x30);
    f32 x = gqr_ld(s, 0), y = gqr_ld(s, 1), z = gqr_ld(s, 2);
    gqr_st(d, 0, a[0] * x + a[3] * y + a[6] * z + a[9]);
    gqr_st(d, 1, a[1] * x + a[4] * y + a[7] * z + a[10]);
    gqr_st(d, 2, a[2] * x + a[5] * y + a[8] * z + a[11]);
}
'''

FUNCS = {
    "src/game/main_sub.cpp": [
        ("void DLL_Unlink(OSModuleHeader* pModule)", '''extern "C" int re4_rel_unlink(OSModuleHeader* m);
void DLL_Unlink(OSModuleHeader* pModule)
{
    // PSP port: modules are linked into the program (port/src/psp/rel.cpp)
    if (pModule->epilog) {
        DLL_EPILOG(pModule)();
    }
    re4_rel_unlink(pModule);
    OSReport("The unlink of DLL was completed.\\n");
}'''),
        ("void DLL_Link(OSModuleHeader* pModule, void* pBss)", '''extern "C" int re4_rel_link(OSModuleHeader* m, void* bss);
void DLL_Link(OSModuleHeader* pModule, void* pBss)
{
    // PSP port: find the statically linked module by id and point the header at it (port/src/psp/rel.cpp)
    if (re4_rel_link(pModule, pBss) != 1) {
        pLog->err(0, 0, "OSLink failed : 0x%08x", pModule);
        TaskSleep(60);
        HALT();
    }
    OSReport("The link of DLL was completed.\\n");
}'''),
    ],
    "src/game/math_sub.cpp": [
        ("f32 SQRTF(f32 x)", '''f32 SQRTF(f32 x)
{
    // PSP port: the frsqrte + Newton step of the original, as an exact square root
    if (x <= 0.00001f) {
        return 0.0f;
    }
    return __builtin_sqrtf(x);
}
'''),
        ("f32 SINF(f32 x)", 'extern "C" u32 re4_r2off;   // r2off.txt bit 0x20: SINF / COSF wrap every angle again\nf32 SINF(f32 x)' + SINCOS % ""),
        ("f32 COSF(f32 x)", "f32 COSF(f32 x)" + SINCOS % " + 1.5707964f"),
        ("f32 LIMIT_ANGLE(f32 x)", '''f32 LIMIT_ANGLE(f32 x)
{
    // PSP port: retain ordinary reduction but bound exceptional/huge inputs.
    if (!__builtin_isfinite(x)) return 0.0f;
    if (x > 1000.0f || x < -1000.0f) x = __builtin_fmodf(x, PI2);
    const f32 min = -PI, max = PI, step = PI2;
    if (x >= max) {
        do {
            x -= step;
        } while (x >= max);
    } else {
        while (x < min) {
            x += step;
        }
    }
    return x;
}
'''),
    ],
    "src/game/trans.cpp": [
        ("void CalcSk1_x(void* dst, void* src, u32 n)", GQR + '''
extern "C" u32 sceKernelGetSystemTimeLow(void);
extern "C" int glue_dbg_flags(void);
extern "C" void glue_log(const char*, ...);
extern "C" u32 re4_sk_us, re4_sk_n;   // gx.c: skinning time / vertices, shown in the prof line

// PSP port: the skinning case, s16 x/y/z + s16 bone index (8 bytes) -> s16 x/y/z, C version (gxdbg 0x8000 selects it)
static void sk_c(s16* o, const s16* v, u32 n, f32 k)
{
    u32 last = 0xFFFFFFFFu;
    f32 a0 = 0, a1 = 0, a2 = 0, a3 = 0, a4 = 0, a5 = 0, a6 = 0, a7 = 0, a8 = 0, t0 = 0, t1 = 0, t2 = 0;
    for (u32 i = 0; i < n; i++, v += 4, o += 3) {
        u32 ix = (u32)(s32)v[3];
        if (ix != last) {   // vertices of one bone come in runs: keep its matrix in registers
            const f32* a = (const f32*)(re4_lc + ix * 0x30);
            a0 = a[0]; a1 = a[1]; a2 = a[2]; a3 = a[3]; a4 = a[4]; a5 = a[5]; a6 = a[6]; a7 = a[7]; a8 = a[8];
            t0 = a[9] * k; t1 = a[10] * k; t2 = a[11] * k;
            last = ix;
        }
        f32 x = v[0], y = v[1], z = v[2];
        int i0 = (int)(a0 * x + a3 * y + a6 * z + t0);
        int i1 = (int)(a1 * x + a4 * y + a7 * z + t1);
        int i2 = (int)(a2 * x + a5 * y + a8 * z + t2);
        if (((u32)(i0 + 32768) | (u32)(i1 + 32768) | (u32)(i2 + 32768)) > 65535u) {   // saturate like the GQR store
            i0 = i0 < -32768 ? -32768 : i0 > 32767 ? 32767 : i0;
            i1 = i1 < -32768 ? -32768 : i1 > 32767 ? 32767 : i1;
            i2 = i2 < -32768 ? -32768 : i2 > 32767 ? 32767 : i2;
        }
        o[0] = (s16)i0; o[1] = (s16)i1; o[2] = (s16)i2;
    }
}

// the same on the VFPU: M000 = the bone's 3x4 matrix (used transposed, E000, because rs[4i+j] is column i), C100 = (x, y, z, k) so the translation is scaled by k, clamped
// to the s16 range (C120 / C130) and truncated like (int). Needs the VFPU thread attribute (the game thread has it).

static void sk_vfpu(s16* o, const s16* v, u32 n, f32 k)
{
    f32 hi = 32767.0f, lo = -32768.0f;
    asm volatile(
        "mtv %0, S103\\n\\t"
        "mtv %1, S120\\n\\tmtv %1, S121\\n\\tmtv %1, S122\\n\\t"
        "mtv %2, S130\\n\\tmtv %2, S131\\n\\tmtv %2, S132\\n\\t"
        :: "r"(k), "r"(hi), "r"(lo));
    u32 last = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++, v += 4, o += 3) {
        u32 ix = (u32)(s32)v[3];
        if (ix != last) {
            const f32* a = (const f32*)(re4_lc + ix * 0x30);
            asm volatile(
                "lv.s S000, 0(%0)\\n\\tlv.s S001, 4(%0)\\n\\tlv.s S002, 8(%0)\\n\\t"
                "lv.s S010, 12(%0)\\n\\tlv.s S011, 16(%0)\\n\\tlv.s S012, 20(%0)\\n\\t"
                "lv.s S020, 24(%0)\\n\\tlv.s S021, 28(%0)\\n\\tlv.s S022, 32(%0)\\n\\t"
                "lv.s S030, 36(%0)\\n\\tlv.s S031, 40(%0)\\n\\tlv.s S032, 44(%0)\\n\\t"
                :: "r"(a) : "memory");
            last = ix;
        }
        int i0, i1, i2;
        asm volatile(
            "mtv %3, S100\\n\\tmtv %4, S101\\n\\tmtv %5, S102\\n\\t"
            "vi2f.t C100, C100, 0\\n\\t"
            "vtfm4.q C110, E000, C100\\n\\t"
            "vmin.t C110, C110, C120\\n\\tvmax.t C110, C110, C130\\n\\t"
            "vf2iz.t C110, C110, 0\\n\\t"
            "mfv %0, S110\\n\\tmfv %1, S111\\n\\tmfv %2, S112\\n\\t"
            : "=r"(i0), "=r"(i1), "=r"(i2) : "r"((int)v[0]), "r"((int)v[1]), "r"((int)v[2]));
        o[0] = (s16)i0; o[1] = (s16)i1; o[2] = (s16)i2;
    }
}

void CalcSk1_x(void* dst, void* src, u32 n)
{
    // PSP port: s16 x/y/z + s16 matrix index (8 bytes) -> s16 x/y/z (6 bytes), loads / stores through GQR6
    u8* d = (u8*)dst;
    const u8* s = (const u8*)src;
    u32 g = psp_gqr6;
    if ((g & 7) == 7 && ((g >> 16) & 7) == 7 && ((g >> 8) & 63) == ((g >> 24) & 63)) {
        // the skinning case: s16 in and out with one scale: x * 2^-sc through the matrix * 2^sc = the matrix on the
        // raw values, the translation * 2^sc
        int sc = (int)((g >> 8) & 63);
        if (sc >= 32) sc -= 64;
        f32 k = __builtin_ldexpf(1.0f, sc);
        s16* o = (s16*)dst;
        const s16* v = (const s16*)src;
        static int mode = -1;   // 0 C, 1 VFPU, 2 VFPU + compare against C (gxdbg 0x1000000)
        static u32 cmp_n, cmp_bad, cmp_max, cmp_big;
        if (mode < 0) {
            int f = glue_dbg_flags();
            mode = (f & 0x8000) ? 0 : (f & 0x1000000) ? 2 : 1;
        }
        u32 t0 = sceKernelGetSystemTimeLow();
        if (mode == 0) {
            sk_c(o, v, n, k);
        } else if (mode == 1) {
            sk_vfpu(o, v, n, k);
        } else {
            s16 ref[64 * 3], in[64 * 4];
            for (u32 c = 0; c < n; c += 64, o += 64 * 3, v += 64 * 4) {
                u32 m = n - c < 64 ? n - c : 64;
                for (u32 j = 0; j < m * 4; j++) in[j] = v[j];   // the source may be the destination (shape blend case)
                sk_vfpu(o, v, m, k);
                sk_c(ref, in, m, k);
                for (u32 j = 0; j < m * 3; j++) {
                    u32 df = (u32)(o[j] > ref[j] ? o[j] - ref[j] : ref[j] - o[j]);
                    if (df) { cmp_bad++; if (df > cmp_max) cmp_max = df; }
                    if (df > 1) cmp_big++;
                }
                cmp_n += m * 3;
            }
            if (cmp_n >= 300000) {
                glue_log("sk compare: %u components, %u differ, %u differ by more than 1, max abs diff %u\\n", cmp_n, cmp_bad, cmp_big, cmp_max);
                cmp_n = cmp_bad = cmp_big = 0;
            }
        }
        re4_sk_us += sceKernelGetSystemTimeLow() - t0;
        re4_sk_n += n;
        return;
    }
    for (u32 k = 0; k < n; k++, s += 8, d += 6) {
        sk1(d, s, (u32)(s32) * (const s16*)(s + 6));
    }
}
'''),
        ("void CalcSk1_x2(void* dst, void* src, u32 n)", '''void CalcSk1_x2(void* dst, void* src, u32 n)
{
    // PSP port: s8 x/y/z + u8 matrix index (4 bytes) -> s8 x/y/z (3 bytes)
    u8* d = (u8*)dst;
    const u8* s = (const u8*)src;
    u32 g = psp_gqr6;
    if ((g & 7) == 6 && ((g >> 16) & 7) == 6 && ((g >> 8) & 63) == ((g >> 24) & 63)) {
        // s8 in and out with one scale (the skinned-normal case): the matrix on the raw values, the translation
        // x 2^scale, no per-component ldexpf (gqr_ld / gqr_st were ~9 % of a G2.2 frame)
        int sc = (int)((g >> 8) & 63);
        if (sc >= 32) sc -= 64;
        f32 kt = __builtin_ldexpf(1.0f, sc);
        for (u32 k = 0; k < n; k++, s += 4, d += 3) {
            const f32* a = (const f32*)(re4_lc + s[3] * 0x30);
            f32 x = (f32)(s8)s[0], y = (f32)(s8)s[1], z = (f32)(s8)s[2];
            int i0 = (int)(a[0] * x + a[3] * y + a[6] * z + a[9] * kt);
            int i1 = (int)(a[1] * x + a[4] * y + a[7] * z + a[10] * kt);
            int i2 = (int)(a[2] * x + a[5] * y + a[8] * z + a[11] * kt);
            d[0] = (u8)(s8)(i0 < -128 ? -128 : i0 > 127 ? 127 : i0);
            d[1] = (u8)(s8)(i1 < -128 ? -128 : i1 > 127 ? 127 : i1);
            d[2] = (u8)(s8)(i2 < -128 ? -128 : i2 > 127 ? 127 : i2);
        }
        return;
    }
    for (u32 k = 0; k < n; k++, s += 4, d += 3) {
        sk1(d, s, s[3]);
    }
}
'''),
        ("void setupGQR6(u32 v)", '''void setupGQR6(u32 v)
{
    psp_gqr6 = v;   // PSP port: the quantisation the skinning loops above use
}
'''),
    ],
}
