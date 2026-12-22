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
extern int re4_snd_nomus;
extern int re4_snd_str;                    /* port/src/psp/compat.cpp: 1 = streamed music on (snd.c music player) */
void re4_mus_prep(int slot, int blk, int str_no, unsigned rate, unsigned flag, unsigned samples, unsigned lptop_nbl, unsigned lpend_nbl);
void *re4_mus_voice(int slot, int ch);
int re4_mus_ready(int slot);
void re4_mus_seek(int slot, unsigned native_sample);
extern unsigned char *re4_snd_sub_buf;   /* port/src/psp/gcram.c: etc/memcard.das (SndMem.sub_adr) */        /* port/src/psp/compat.cpp: RE4 Lite cut, 1 = sound off */   /* port/src/psp/lc.cpp: the locked-cache stand-in */
void qsort(void *, __SIZE_TYPE__, __SIZE_TYPE__, int (*)(const void *, const void *));
#ifdef __cplusplus
}
#endif

/* GameCube memory map on the PSP (port/src/psp/gcram.cpp; prep.py rewrites the game's fixed addresses) */
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned char *re4_m_low, *re4_m_main;   /* port/glue/os.c re4_bufs_init */
extern unsigned char re4_gc_lowmem[];
#ifdef __cplusplus
}
#endif
/* PSP memory: no GameCube RAM image. Two blocks taken at start: re4_m_low = DVD buffers + sound data (0x80350000..),
 * re4_m_main = option / player / weapon archives + the game heap (0x807AC000..0x817F4000, heap end + RE4_HEAP_EXTRA).
 * The GX FIFO, the XFBs and the GC core window (0x803F0000..0x807AC000) do not exist: they map to re4_m_low. */
#define RE4_HEAP_EXTRA 0x1A0000u
/* etc/core.das, loaded once at start (os.c re4_bufs_init) */
#define RE4_CORE_BYTES 0x240000u
/* the option archive's slot is this much bigger than the GameCube's 0x40000 and starts below re4_m_main (2026-12-19: the PS2 option.dat is
 * 602 KB, the player archive overwrote its end and START in a room crashed) */
#define RE4_OPT_EXTRA 0x60000u
#define RE4_GC(a) ((unsigned long)(a) == 0x807AC000u ? (unsigned long)re4_m_main - RE4_OPT_EXTRA : (unsigned long)(a) >= 0x807AC000u \
    ? (unsigned long)re4_m_main + ((unsigned long)(a) - 0x807AC000u) + ((unsigned long)(a) == 0x817F4000u ? RE4_HEAP_EXTRA : 0) \
    : (unsigned long)re4_m_low + ((unsigned long)(a) < 0x803F0000u ? (unsigned long)(a) - 0x80350000u : 0))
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
/* GX write-gather stores (prep.py: `GXWGFifo->f32 = v` -> `re4_wg.f32 = v`): only dead or debug code still has them
 * (dbmodule, sofdec, filter00/02/04); live draws emit GE vertices (port/glue/ge_imm.h, 2026-11-26). A plain sink. */
#ifdef __cplusplus
struct Re4Wg { unsigned char u8; signed char s8; unsigned short u16; short s16; unsigned int u32; int s32; float f32; };
static volatile Re4Wg re4_wg;
#endif
#endif
