/* io.c - VI (vblank), PAD (PSP controls), ARAM (a RAM buffer), memory card (none), audio / movies (silent), debugger
 * host files (none). GX is in gx.c. */
#include <pspkernel.h>
#include <pspsuspend.h>
#include <psppower.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <string.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include "glue.h"

/* ------------------------------------------------------------------ VI */
typedef void (*VIRetraceCallback)(u32 retraceCount);
static VIRetraceCallback post_cb, pre_cb;
static volatile u32 retrace;
static void *next_fb;
static int vi_started;

static int vi_thread(SceSize a, void *p)
{
    (void)a; (void)p;
    for (;;) {
        sceDisplayWaitVblankStart();
        retrace++;
        { void glue_lock_vi(void); glue_lock_vi(); }
        if (pre_cb) pre_cb(retrace);
        if (post_cb) post_cb(retrace);
        glue_unlock();
    }
    return 0;
}
void VIInit(void)
{
    if (vi_started) return;
    vi_started = 1;
    SceUID t = sceKernelCreateThread("re4_vi", vi_thread, 0x11, 16 * 1024, PSP_THREAD_ATTR_USER, 0);
    sceKernelStartThread(t, 0, 0);
}
void VIConfigure(const void *rm) { (void)rm; }
void glue_gx_present(void);
void VIFlush(void) { glue_gx_present(); }
void VISetBlack(BOOL black) { (void)black; }
void VISetNextFrameBuffer(void *fb) { next_fb = fb; }
void *glue_vi_next_fb(void) { return next_fb; }
void VIWaitForRetrace(void) { u32 r = retrace; while (retrace == r) sceDisplayWaitVblankStart(); }
VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb) { VIRetraceCallback o = post_cb; post_cb = cb; return o; }
VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback cb) { VIRetraceCallback o = pre_cb; pre_cb = cb; return o; }
u32 VIGetTvFormat(void) { return 0; }                          /* VI_NTSC */
u32 VIGetNextField(void) { return retrace & 1; }
u32 VIGetDTVStatus(void) { return 0; }
u32 VIGetRetraceCount(void) { return retrace; }

/* ------------------------------------------------------------------ PAD: PSP buttons -> GameCube pad 0 */
enum { GC_LEFT = 0x0001, GC_RIGHT = 0x0002, GC_DOWN = 0x0004, GC_UP = 0x0008, GC_Z = 0x0010, GC_R = 0x0020, GC_L = 0x0040,
       GC_A = 0x0100, GC_B = 0x0200, GC_X = 0x0400, GC_Y = 0x0800, GC_START = 0x1000 };
BOOL PADInit(void) { sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG); return 1; }
/* test input script (ms0:/PSP/GAME/RE4PSP/input.txt, optional): lines "<read no> <buttons> [frames]", buttons
 * joined with '+' from A B X Y Z L R START UP DOWN LEFT RIGHT and SU SD SL SR (the stick); held for [frames] reads (default 6), OR-ed with the
 * real controls. For unattended test runs (title prompts, a route into the village). */
typedef struct { u32 at, hold; u32 b; f32 tp[4]; } PadEvt;   /* b: GC buttons, bits 16-19 stick up / down / left / right; bit 31 teleport */
void re4_test_teleport(float x, float y, float z, float ry);
static PadEvt pad_evt[256];
static int npad_evt = -1;
static u32 pad_reads;
static void pad_script_load(void)
{
    npad_evt = 0;
    char path[160];
    snprintf(path, sizeof path, "%sinput.txt", glue_root);
    SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (f < 0) { glue_log("pad: no input script (%08x)\n", f); return; }
    static char buf[8192];
    int n = sceIoRead(f, buf, sizeof buf - 1);
    sceIoClose(f);
    if (n <= 0) return;
    buf[n] = 0;
    static const struct { const char *name; u32 b; } bn[] = {
        {"SU", 0x10000}, {"SD", 0x20000}, {"SL", 0x40000}, {"SR", 0x80000},
        {"A", GC_A}, {"B", GC_B}, {"X", GC_X}, {"Y", GC_Y}, {"Z", GC_Z}, {"L", GC_L}, {"R", GC_R}, {"START", GC_START},
        {"UP", GC_UP}, {"DOWN", GC_DOWN}, {"LEFT", GC_LEFT}, {"RIGHT", GC_RIGHT}, {0, 0}};
    for (char *line = strtok(buf, "\n"); line && npad_evt < 256; line = strtok(0, "\n")) {
        if (*line == '#') continue;
        char btn[64] = {0};
        unsigned at = 0, hold = 6;
        f32 tx, ty, tz, tr = 0;                 /* "<read no> TP x y z [rot y]": move the player there (test) */
        if (sscanf(line, "%u TP %f %f %f %f", &at, &tx, &ty, &tz, &tr) >= 4) {
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x80000000u; e->tp[0] = tx; e->tp[1] = ty; e->tp[2] = tz; e->tp[3] = tr;
            continue;
        }
        if (sscanf(line, "%u %63s %u", &at, btn, &hold) < 2) continue;
        u32 b = 0;
        for (char *t = btn; *t;) {
            char *e = strchr(t, '+');
            size_t l = e ? (size_t)(e - t) : strlen(t);
            for (int k = 0; bn[k].name; k++)
                if (strlen(bn[k].name) == l && !strncmp(bn[k].name, t, l)) b |= bn[k].b;
            t += l + (e ? 1 : 0);
        }
        pad_evt[npad_evt].at = at; pad_evt[npad_evt].hold = hold; pad_evt[npad_evt].b = b;
        npad_evt++;
    }
    glue_log("pad: %d scripted inputs\n", npad_evt);
}

u32 PADRead(PADStatus *st)
{
    SceCtrlData d;
    sceCtrlPeekBufferPositive(&d, 1);
    memset(st, 0, 4 * sizeof *st);
    u16 b = 0;
    if (d.Buttons & PSP_CTRL_LEFT) b |= GC_LEFT;
    if (d.Buttons & PSP_CTRL_RIGHT) b |= GC_RIGHT;
    if (d.Buttons & PSP_CTRL_DOWN) b |= GC_DOWN;
    if (d.Buttons & PSP_CTRL_UP) b |= GC_UP;
    if (d.Buttons & PSP_CTRL_CROSS) b |= GC_A;
    if (d.Buttons & PSP_CTRL_CIRCLE) b |= GC_B;
    if (d.Buttons & PSP_CTRL_SQUARE) b |= GC_X;
    if (d.Buttons & PSP_CTRL_TRIANGLE) b |= GC_Y;
    if (d.Buttons & PSP_CTRL_START) b |= GC_START;
    if (d.Buttons & PSP_CTRL_SELECT) b |= GC_Z;
    if (d.Buttons & PSP_CTRL_LTRIGGER) { b |= GC_L; st[0].triggerLeft = 255; }
    if (d.Buttons & PSP_CTRL_RTRIGGER) { b |= GC_R; st[0].triggerRight = 255; }
    if (npad_evt < 0) pad_script_load();
    u32 sb = 0;
    for (int k = 0; k < npad_evt; k++)
        if (pad_reads >= pad_evt[k].at && pad_reads < pad_evt[k].at + pad_evt[k].hold) {
            if (pad_evt[k].b & 0x80000000u) {
                if (pad_reads == pad_evt[k].at) {
                    glue_log("pad: teleport to %.0f %.0f %.0f\n", pad_evt[k].tp[0], pad_evt[k].tp[1], pad_evt[k].tp[2]);
                    re4_test_teleport(pad_evt[k].tp[0], pad_evt[k].tp[1], pad_evt[k].tp[2], pad_evt[k].tp[3]);
                }
            } else sb |= pad_evt[k].b;
        }
    b |= (u16)sb;
    pad_reads++;
    st[0].button = b;
    int x = (int)d.Lx - 128, y = 127 - (int)d.Ly;
    if (x > -24 && x < 24) x = 0;
    if (y > -24 && y < 24) y = 0;
    if (sb & 0x10000) y = 127;                  /* scripted stick */
    if (sb & 0x20000) y = -128;
    if (sb & 0x40000) x = -128;
    if (sb & 0x80000) x = 127;
    st[0].stickX = (s8)(x > 127 ? 127 : x < -128 ? -128 : x);
    st[0].stickY = (s8)(y > 127 ? 127 : y < -128 ? -128 : y);
    st[0].analogA = (b & GC_A) ? 255 : 0;
    st[0].analogB = (b & GC_B) ? 255 : 0;
    for (int i = 1; i < 4; i++) st[i].err = -1;                /* PAD_ERR_NO_CONTROLLER */
    return 0;
}
void PADClamp(PADStatus *st) { (void)st; }
BOOL PADReset(u32 mask) { (void)mask; return 1; }
BOOL PADRecalibrate(u32 mask) { (void)mask; return 1; }
void PADSetAnalogMode(u32 mode) { (void)mode; }
void PADControlMotor(s32 chan, u32 cmd) { (void)chan; (void)cmd; }

/* ------------------------------------------------------------------ ARAM: 16 MB like the GameCube, DMA = memcpy */
/* The game uses fixed ARAM windows near the top (the sub screen at 0xD00000..0x1000000) as well as ARAlloc'd ones,
 * so the address space is the full 16 MB; it is backed by 1 MB pages taken from the user partition on first write
 * (reads of a page never written give zeros). */
static int vol_held;
/* at exit: give the volatile partition and the power lock back (psp_main.c exit callback) */
void glue_volatile_release(void)
{
    if (!vol_held) return;
    vol_held = 0;
    sceKernelVolatileMemUnlock(0);
    scePowerUnlock(0);
}
#define ARAM_SIZE (16u << 20)
#define ARAM_BASE 0x4000u
#define ARAM_PAGE (1u << 20)
static u8 *aram_page[ARAM_SIZE / ARAM_PAGE];
static u32 aram_top = ARAM_BASE;
static u8 *aram_get(u32 a, int alloc)
{
    u32 pg = a / ARAM_PAGE;
    if (pg >= ARAM_SIZE / ARAM_PAGE) return 0;
    if (!aram_page[pg] && alloc) {
        static u8 *vol; static int vol_left = -1;  /* the 4 MB volatile partition first (outside the user partition) */
        if (vol_left < 0) {
            void *p = 0; int sz = 0;
            int r = sceKernelVolatileMemTryLock(0, &p, &sz);
            vol = r == 0 ? (u8 *)p : 0; vol_left = r == 0 ? sz : 0;
            int pl = r == 0 ? scePowerLock(0) : 0;   /* sleep / power-off wait while it is ours (it is not kept over sleep) */
            glue_log("ARAM: volatile memory lock %08x: %p, %d KB; power lock %08x\n", (unsigned)r, p, sz >> 10, (unsigned)pl);
            vol_held = r == 0;
        }
        if (vol && vol_left >= (int)ARAM_PAGE) { aram_page[pg] = vol; vol += ARAM_PAGE; vol_left -= ARAM_PAGE; }
        SceUID id = aram_page[pg] ? 0 : sceKernelAllocPartitionMemory(2, "re4_aram", PSP_SMEM_High, ARAM_PAGE, 0);
        if (aram_page[pg]) ;
        else if (id >= 0) aram_page[pg] = sceKernelGetBlockHeadAddr(id);
        else if (!(aram_page[pg] = memalign(64, ARAM_PAGE)))      /* then the C heap */
            glue_fatal("ARAM: no memory for page %u (%u KB free)\n", pg, (unsigned)(sceKernelMaxFreeMemSize() >> 10));
        memset(aram_page[pg], 0, ARAM_PAGE);
        glue_log("ARAM: page %u at %p\n", pg, aram_page[pg]);
    }
    return aram_page[pg] ? aram_page[pg] + a % ARAM_PAGE : 0;
}
static void aram_copy(u32 a, u8 *m, u32 len, int to_aram)
{
    while (len) {
        u32 n = ARAM_PAGE - a % ARAM_PAGE;
        if (n > len) n = len;
        u8 *p = aram_get(a, to_aram);
        if (to_aram) memcpy(p, m, n);
        else if (p) memcpy(m, p, n);
        else memset(m, 0, n);
        a += n; m += n; len -= n;
    }
}
u32 ARInit(u32 *stack, u32 n)
{
    (void)stack; (void)n;
    return ARAM_BASE;
}
u32 ARGetBaseAddress(void) { return ARAM_BASE; }
u32 ARAlloc(u32 len)
{
    u32 a = aram_top;
    aram_top += (len + 31) & ~31u;
    if (aram_top > ARAM_SIZE) glue_fatal("ARAM: %u KB requested, %u KB available\n", aram_top >> 10, ARAM_SIZE >> 10);
    return a;
}
typedef void (*ARQCallback)(u32 request);
void ARQInit(void) {}
void ARQFlushQueue(void) {}
void ARQPostRequest(void *req, u32 owner, u32 type, u32 prio, u32 src, u32 dst, u32 len, ARQCallback cb)
{
    /* the SDK records the request (ARQRequest: next, owner, type, priority, source, dest, length, callback); the
     * game's callbacks read owner / length back from it */
    u32 *r = req;
    if (r) { r[0] = 0; r[1] = owner; r[2] = type; r[3] = prio; r[4] = src; r[5] = dst; r[6] = len; r[7] = (u32)cb; }
    if (type == 0) {                                          /* ARQ_TYPE_MRAM_TO_ARAM */
        if (dst + len <= ARAM_SIZE) aram_copy(dst, (u8 *)src, len, 1);
        else glue_log("ARAM: write %08x+%x past the end\n", dst, len);
    } else {
        if (src + len <= ARAM_SIZE) aram_copy(src, (u8 *)dst, len, 0);
        else glue_log("ARAM: read %08x+%x past the end\n", src, len);
    }
    if (cb) { glue_lock(); cb((u32)req); glue_unlock(); }
}

/* ------------------------------------------------------------------ memory card: none (CARD_RESULT_NOCARD) */
#define NOCARD (-3)
s32 CARDInit(void) { return 0; }
s32 CARDProbeEx(s32 chan, s32 *memSize, s32 *sectorSize) { (void)chan; (void)memSize; (void)sectorSize; return NOCARD; }
s32 CARDMountAsync(s32 chan, void *work, void *detach, void *attach) { (void)chan; (void)work; (void)detach; (void)attach; return NOCARD; }
s32 CARDUnmount(s32 chan) { (void)chan; return NOCARD; }
s32 CARDGetResultCode(s32 chan) { (void)chan; return NOCARD; }
s32 CARDFreeBlocks(s32 chan, s32 *b, s32 *f) { (void)chan; (void)b; (void)f; return NOCARD; }
s32 CARDCheckAsync(s32 chan, void *cb) { (void)chan; (void)cb; return NOCARD; }
s32 CARDCreateAsync(s32 c, const char *n, u32 s, void *f, void *cb) { (void)c; (void)n; (void)s; (void)f; (void)cb; return NOCARD; }
s32 CARDDeleteAsync(s32 c, const char *n, void *cb) { (void)c; (void)n; (void)cb; return NOCARD; }
s32 CARDFormatAsync(s32 c, void *cb) { (void)c; (void)cb; return NOCARD; }
s32 CARDOpen(s32 c, const char *n, void *f) { (void)c; (void)n; (void)f; return NOCARD; }
s32 CARDClose(void *f) { (void)f; return NOCARD; }
s32 CARDReadAsync(void *f, void *b, s32 l, s32 o, void *cb) { (void)f; (void)b; (void)l; (void)o; (void)cb; return NOCARD; }
s32 CARDWriteAsync(void *f, const void *b, s32 l, s32 o, void *cb) { (void)f; (void)b; (void)l; (void)o; (void)cb; return NOCARD; }
s32 CARDGetStatus(s32 c, s32 n, void *s) { (void)c; (void)n; (void)s; return NOCARD; }
s32 CARDSetStatusAsync(s32 c, s32 n, void *s, void *cb) { (void)c; (void)n; (void)s; (void)cb; return NOCARD; }
s32 CARDGetSerialNo(s32 c, u64 *s) { (void)c; if (s) *s = 0; return NOCARD; }

/* ------------------------------------------------------------------ audio: silent (AXAcquireVoice NULL: the game skips the sound) */
void *AXAcquireVoice(u32 prio, void *cb, u32 user) { (void)prio; (void)cb; (void)user; return 0; }
u32 AXGetDspCycles(void) { return 0; }
u32 AXGetMaxDspCycles(void) { return 1; }

/* ------------------------------------------------------------------ debugger host files: none */
int PCinit(void) { return -1; }
int PCopen(const char *n, int m, int p) { (void)n; (void)m; (void)p; return -1; }
int PCcreat(const char *n, int p) { (void)n; (void)p; return -1; }
int PCread(int fd, void *b, int n) { (void)fd; (void)b; (void)n; return -1; }
int PCwrite(int fd, const void *b, int n) { (void)fd; (void)b; (void)n; return -1; }
int PClseek(int fd, int o, int w) { (void)fd; (void)o; (void)w; return -1; }
int PCclose(int fd) { (void)fd; return -1; }

/* TPL: the descriptor of texture `id` (TEXPalette: version, count, descriptor array of {TEXHeader*, CLUTHeader*}) */
void *TEXGet(void *pal, u32 id) { u8 *arr = *(u8 **)((u8 *)pal + 8); return arr + id * 8; }

/* movies (CRI Sofdec): none */
void *mwPlyCreateSofdec(void *cprm, void *work, s32 worksize) { (void)cprm; (void)work; (void)worksize; return 0; }
