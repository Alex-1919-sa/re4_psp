#ifndef VEC_H
#define VEC_H

// Dolphin SDK vector/matrix types and the PS* routines used by game code. The SDK headers in
// include/dolphin/ pull in the CodeWarrior libc and cannot be compiled by ProDG/GCC, so game
// units include this instead. Shares the dolphin/mtx.h guard so both can coexist.

#include "types.h"

#ifndef _DOLPHIN_MTX_H_
#define _DOLPHIN_MTX_H_

typedef struct {
    f32 x, y, z;
} Vec;

typedef f32 Mtx[3][4];
typedef f32 (*MtxPtr)[4];
typedef f32 Mtx44[4][4];

#ifdef __cplusplus
extern "C" {
#endif

void PSMTXIdentity(Mtx m);
void PSMTXCopy(const Mtx src, Mtx dst);
void PSMTXConcat(const Mtx lhs, const Mtx rhs, Mtx ab);
void PSMTXTranspose(const Mtx src, Mtx xPose);
u32 PSMTXInverse(const Mtx src, Mtx inv);
void PSMTXReorder(Mtx src, f32 dst[4][3]);
void PSMTXRotRad(Mtx m, char axis, f32 rad);
void PSMTXRotTrig(Mtx m, char axis, f32 sinA, f32 cosA);
void PSMTXRotAxisRad(Mtx m, const Vec* axis, f32 rad);
void PSMTXTrans(Mtx m, f32 xT, f32 yT, f32 zT);
void PSMTXScale(Mtx m, f32 xS, f32 yS, f32 zS);
void PSMTXMultVec(const Mtx m, const Vec* src, Vec* dst);
void PSMTXMultVecArray(const Mtx m, const Vec* srcBase, Vec* dstBase, u32 count);
void PSMTXMultVecSR(const Mtx m, const Vec* src, Vec* dst);
void PSMTXTransApply(const Mtx src, Mtx dst, f32 xT, f32 yT, f32 zT);

void C_MTXOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);
void C_MTXPerspective(Mtx44 m, f32 fovY, f32 aspect, f32 n, f32 f);
void C_MTXFrustum(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);
void C_MTXLookAt(Mtx m, const Vec* camPos, const Vec* camUp, const Vec* target);
void PSMTX44MultVec(const Mtx44 m, const Vec* src, Vec* dst);
void C_MTXLightPerspective(Mtx m, f32 fovY, f32 aspect, f32 scaleS, f32 scaleT, f32 transS, f32 transT);

void PSVECAdd(const Vec* a, const Vec* b, Vec* ab);
void PSVECSubtract(const Vec* a, const Vec* b, Vec* a_b);
void PSVECScale(const Vec* src, Vec* dst, f32 scale);
void PSVECNormalize(const Vec* src, Vec* unit);
f32 PSVECSquareMag(const Vec* v);
f32 PSVECMag(const Vec* v);
f32 PSVECDotProduct(const Vec* a, const Vec* b);
void PSVECCrossProduct(const Vec* a, const Vec* b, Vec* axb);
f32 PSVECSquareDistance(const Vec* a, const Vec* b);
f32 PSVECDistance(const Vec* a, const Vec* b);
void C_VECReflect(const Vec* src, const Vec* normal, Vec* dst);

typedef struct {
    f32 x, y, z, w;
} Quaternion;

void C_QUATMtx(Quaternion* r, const Mtx m);
void C_QUATSlerp(const Quaternion* p, const Quaternion* q, Quaternion* r, f32 t);
void PSMTXQuat(Mtx m, const Quaternion* q);

#ifdef __cplusplus
}
#endif

#ifdef __psp__
/* PSP (2026-11-20): the small Vec ops inline, same expressions as sdkmath.c's C_ versions (bit-identical results).
 * Each call cost two jumps (PSVEC wrapper -> C_VEC). Function-like macros after the declarations: the extern ones
 * stay for code that takes an address. */
static inline void re4_vadd(const Vec* a, const Vec* b, Vec* o) { f32 x = a->x + b->x, y = a->y + b->y, z = a->z + b->z; o->x = x; o->y = y; o->z = z; }
static inline void re4_vsub(const Vec* a, const Vec* b, Vec* o) { f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z; o->x = x; o->y = y; o->z = z; }
static inline void re4_vscale(const Vec* s, Vec* o, f32 k) { f32 x = s->x * k, y = s->y * k, z = s->z * k; o->x = x; o->y = y; o->z = z; }
static inline f32 re4_vdot(const Vec* a, const Vec* b) { return (a->z * b->z) + ((a->x * b->x) + (a->y * b->y)); }
static inline f32 re4_vsqmag(const Vec* v) { return v->z * v->z + ((v->x * v->x) + (v->y * v->y)); }
static inline f32 re4_vsqdist(const Vec* a, const Vec* b)
{
    f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z;
    return (z * z) + ((x * x) + (y * y));
}
static inline void re4_vcross(const Vec* a, const Vec* b, Vec* o)
{
    f32 x = (a->y * b->z) - (a->z * b->y), y = (a->z * b->x) - (a->x * b->z), z = (a->x * b->y) - (a->y * b->x);
    o->x = x; o->y = y; o->z = z;
}
#define PSVECAdd(a, b, o) re4_vadd(a, b, o)
#define PSVECSubtract(a, b, o) re4_vsub(a, b, o)
#define PSVECScale(s, o, k) re4_vscale(s, o, k)
#define PSVECDotProduct(a, b) re4_vdot(a, b)
#define PSVECSquareMag(v) re4_vsqmag(v)
#define PSVECSquareDistance(a, b) re4_vsqdist(a, b)
#define PSVECCrossProduct(a, b, o) re4_vcross(a, b, o)
#endif

#endif

// Mtx copy as the original's inlined word loop (three rows of four f32 through row pointers); a plain
// block. The loop shape is a register-allocation lever: units whose bytes need another one keep a
// local variant (motion.cpp MTX_COPY_DOWN, at_mod.cpp / ss_pzzl.cpp MTX_COPY_DO, sce_at.cpp
// MTX_COPY_LATE_DST), see docs/matching.md "Mtx copy loops".
#define MTX_COPY(src, dst)               \
    {                                    \
        MtxPtr d_ = (dst);               \
        MtxPtr s_ = (src);               \
        int i_ = 3;                      \
        int j_;                          \
        f32* sp_;                        \
        f32* dp_;                        \
        while (i_--) {                   \
            dp_ = *d_;                   \
            sp_ = *s_;                   \
            for (j_ = 0; j_ < 4; j_++) { \
                *dp_++ = *sp_++;         \
            }                            \
            d_++;                        \
            s_++;                        \
        }                                \
    }

#endif
