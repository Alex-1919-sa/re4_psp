"""Whole-function replacements for prep.py: decomp functions written in PowerPC assembly, re-done in C for the PSP.
FUNCS[path] = [(signature line, new function text)]; prep.py replaces from the signature line to the function's
closing brace (the first line that is exactly "}")."""

SINCOS = '''
{
    f32 r;

    x = LIMIT_ANGLE(x%s);
    // PSP port: the paired-single Taylor series, sum of Coeff[k] * x^(k+1) for k = 0..9
    {
        f32 p = x, x2 = x * x, s0 = 0.0f, s1 = 0.0f;
        for (int k = 0; k < 10; k += 2) {
            s0 += Coeff[k] * p;
            s1 += Coeff[k + 1] * p * x;
            p *= x2;
        }
        r = s0 + s1;
    }
    return r;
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
        ("f32 SINF(f32 x)", "f32 SINF(f32 x)" + SINCOS % ""),
        ("f32 COSF(f32 x)", "f32 COSF(f32 x)" + SINCOS % " + 1.5707964f"),
        ("f32 LIMIT_ANGLE(f32 x)", '''f32 LIMIT_ANGLE(f32 x)
{
    // PSP port: the fcmpu loops of the original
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
        for (u32 i = 0; i < n; i++, v += 4, o += 3) {
            const f32* a = (const f32*)(re4_lc + (u32)(s32)v[3] * 0x30);
            f32 x = v[0], y = v[1], z = v[2];
            f32 r0 = a[0] * x + a[3] * y + a[6] * z + a[9] * k;
            f32 r1 = a[1] * x + a[4] * y + a[7] * z + a[10] * k;
            f32 r2 = a[2] * x + a[5] * y + a[8] * z + a[11] * k;
            r0 = r0 < -32768.0f ? -32768.0f : r0 > 32767.0f ? 32767.0f : r0;
            r1 = r1 < -32768.0f ? -32768.0f : r1 > 32767.0f ? 32767.0f : r1;
            r2 = r2 < -32768.0f ? -32768.0f : r2 > 32767.0f ? 32767.0f : r2;
            o[0] = (s16)(int)r0; o[1] = (s16)(int)r1; o[2] = (s16)(int)r2;
        }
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
