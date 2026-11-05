/* psp_prelude.h - forced into every unit of the PSP build (-include). The original compiler (GCC 2.95) accepted calls
 * to C library functions the decomp's libc headers do not declare; GCC 15 does not. */
#ifndef PSP_PRELUDE_H
#define PSP_PRELUDE_H
#ifdef __cplusplus
extern "C" {
#endif
float atan2f(float, float);
double atan2(double, double);
float asinf(float);
double tan(double);
char *strcat(char *, const char *);
char *strstr(const char *, const char *);
char *strrchr(const char *, int);
long strtol(const char *, char **, int);
unsigned long strtoul(const char *, char **, int);
double strtod(const char *, char **);
__SIZE_TYPE__ strcspn(const char *, const char *);
char *strpbrk(const char *, const char *);
double log10(double);
int printf(const char *, ...);
int sscanf(const char *, const char *, ...);
extern unsigned char re4_lc[];
extern int re4_sound_off;
extern unsigned char re4_snd_sub_buf[];   /* port/src/psp/gcram.c: etc/memcard.das (SndMem.sub_adr) */        /* port/src/psp/compat.cpp: RE4 Lite cut, 1 = sound off */   /* port/src/psp/lc.cpp: the locked-cache stand-in */
void qsort(void *, __SIZE_TYPE__, __SIZE_TYPE__, int (*)(const void *, const void *));
#ifdef __cplusplus
}
#endif

/* GameCube memory map on the PSP (port/src/psp/gcram.cpp; prep.py rewrites the game's fixed addresses) */
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned char re4_gcram[];
extern unsigned char re4_gc_lowmem[];
#ifdef __cplusplus
}
#endif
#define RE4_GC_BASE 0x80350000u
#define RE4_GC(a) ((unsigned long)re4_gcram + ((unsigned long)(a) - RE4_GC_BASE))
/* a real address on the PSP (user RAM incl. the uncached alias is not needed: the game never makes those) */
#define RE4_PTR_LO 0x08000000u
#define RE4_PTR_HI 0x0BFFFFFFu
/* a u16 that may sit at an odd address (motion data: MOTION_INFO.pJoint_kind): byte loads on the PSP */
typedef unsigned short re4_u16u __attribute__((aligned(1)));
#ifdef __cplusplus
/* `(s32) x < 0` on a pointer meant "a real address" on the GameCube (bit 31 set); on numbers it keeps its meaning */
template <class T> inline signed long re4_s32(T *p)
{
    return ((unsigned long)p >= RE4_PTR_LO && (unsigned long)p <= RE4_PTR_HI) ? -1 : 0;
}
template <class T> inline signed long re4_s32(T v) { return (signed long)v; }
/* a u32 that holds either a pointer or a small number (ordering-table tags, relocated offsets): "a real address?" */
inline signed long re4_s32p(unsigned long v) { return (v >= RE4_PTR_LO && v <= RE4_PTR_HI) ? -1 : (signed long)v; }
#endif
/* GX vertex capture (port/glue/gx.c): prep.py turns `GXWGFifo->f32 = v` into `re4_wg.f32 = v`, which appends v in
 * big-endian byte order like the GameCube FIFO, so immediate vertices and the disc's display lists decode alike. */
#ifdef __cplusplus
extern "C" unsigned char *re4_gxw;
#else
extern unsigned char *re4_gxw;
#endif
#ifdef __cplusplus
template <class T, int N> struct Re4WgPort {
    void operator=(T v) volatile
    {
        union { T t; unsigned char b[N]; } u;
        u.t = v;
        unsigned char *p = re4_gxw;
        for (int i = 0; i < N; i++) p[i] = u.b[N - 1 - i];
        re4_gxw = p + N;
    }
};
struct Re4Wg {
    Re4WgPort<unsigned char, 1> u8; Re4WgPort<signed char, 1> s8;
    Re4WgPort<unsigned short, 2> u16; Re4WgPort<short, 2> s16;
    Re4WgPort<unsigned int, 4> u32; Re4WgPort<int, 4> s32; Re4WgPort<float, 4> f32;
};
static volatile Re4Wg re4_wg;
#endif
#endif
