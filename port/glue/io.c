/* io.c - VI (vblank), PAD (PSP controls), ARAM (a RAM buffer), memory card (card.c), audio / movies (silent), debugger
 * host files (none). GX is in gx.c. */
#include <pspkernel.h>
#include <pspsuspend.h>
#include <pspiofilemgr.h>
#include <psprtc.h>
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

void re4_fpu_noexc(void);
static int vi_thread(SceSize a, void *p)
{
    (void)a; (void)p;
    re4_fpu_noexc();
    u32 seen = 0, still = 0;
    for (;;) {
        sceDisplayWaitVblankStart();
        retrace++;
        {   /* watchdog: 8 s without a presented frame -> dump the threads once (hangs on the device) */
            extern u32 glue_frames_presented;
            void glue_thread_dump(void);
            if (glue_frames_presented != seen) { seen = glue_frames_presented; still = 0; }
            else if (++still == 480) glue_thread_dump();
        }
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
extern u32 glue_vsync_us;
void VIWaitForRetrace(void) { u32 t0 = sceKernelGetSystemTimeLow(), r = retrace; while (retrace == r) sceDisplayWaitVblankStart(); glue_vsync_us += sceKernelGetSystemTimeLow() - t0; }
VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback cb) { VIRetraceCallback o = post_cb; post_cb = cb; return o; }
u32 VIGetTvFormat(void) { return 0; }                          /* VI_NTSC */
u32 VIGetNextField(void) { return retrace & 1; }
u32 VIGetDTVStatus(void) { return 0; }

/* ------------------------------------------------------------------ PAD: PSP buttons -> GameCube pad 0 */
enum { GC_LEFT = 0x0001, GC_RIGHT = 0x0002, GC_DOWN = 0x0004, GC_UP = 0x0008, GC_Z = 0x0010, GC_R = 0x0020, GC_L = 0x0040,
       GC_A = 0x0100, GC_B = 0x0200, GC_X = 0x0400, GC_Y = 0x0800, GC_START = 0x1000 };
BOOL PADInit(void) { sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG); return 1; }
/* test input script (ms0:/PSP/GAME/RE4PSP/input.txt, optional): lines "<read no> <buttons> [frames]", buttons
 * joined with '+' from A B X Y Z L R START UP DOWN LEFT RIGHT and SU SD SL SR (the stick); held for [frames] reads (default 6), OR-ed with the
 * real controls. For unattended test runs (title prompts, a route into the village). */
typedef struct { u32 at, hold; u32 b; f32 tp[4]; u32 room; } PadEvt;   /* b: GC buttons, bits 16-19 stick up / down / left / right; bit 31 teleport */
void re4_test_teleport(float x, float y, float z, float ry);
void re4_test_room(unsigned room, float x, float y, float z, float ry);
void re4_test_save(void);
void re4_test_aim(void);
void re4_test_goitem(void);
static PadEvt pad_evt[512];
static int npad_evt = -1;
static u32 pad_reads;
u32 glue_shot_req;                             /* gx.c swap_now writes the finished frame */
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
    for (char *line = strtok(buf, "\n"); line && npad_evt < 512; line = strtok(0, "\n")) {
        if (*line == '#') continue;
        char btn[64] = {0};
        unsigned at = 0, hold = 6;
        f32 tx, ty, tz, tr = 0;                 /* "<read no> TP x y z [rot y]": move the player there (test) */
        if (sscanf(line, "%u %63s", &at, btn) == 2 && !strcmp(btn, "SAVE")) {   /* "<read no> SAVE": the typewriter's save screen (test) */
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x40000000u;
            continue;
        }
        if (sscanf(line, "%u %63s", &at, btn) == 2 && !strcmp(btn, "SHOT")) {  /* "<read no> SHOT": framebuffer to shot_<no>.tga (test) */
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x08000000u;
            continue;
        }
        if (sscanf(line, "%u %63s", &at, btn) == 2 && !strcmp(btn, "AIM")) {   /* "<read no> AIM": face the nearest enemy (test) */
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x20000000u;
            continue;
        }
        if (sscanf(line, "%u %63s", &at, btn) == 2 && !strcmp(btn, "GOITEM")) {   /* "<read no> GOITEM": stand on the last dropped item (test) */
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x10000000u;
            continue;
        }
        unsigned rm;
        if (sscanf(line, "%u ROOM %x %f %f %f %f", &at, &rm, &tx, &ty, &tz, &tr) == 6) {   /* "<read no> ROOM 101 x y z rot": door jump (room tour) */
            PadEvt *e = &pad_evt[npad_evt++];
            e->at = at; e->hold = 1; e->b = 0x04000000u; e->room = rm; e->tp[0] = tx; e->tp[1] = ty; e->tp[2] = tz; e->tp[3] = tr;
            continue;
        }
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
            if (pad_evt[k].b == 0x08000000u) {
                if (pad_reads == pad_evt[k].at) glue_shot_req = pad_reads;
            } else if (pad_evt[k].b == 0x10000000u) {
                if (pad_reads == pad_evt[k].at) re4_test_goitem();
            } else if (pad_evt[k].b == 0x20000000u) {
                if (pad_reads == pad_evt[k].at) re4_test_aim();
            } else if (pad_evt[k].b == 0x40000000u) {
                if (pad_reads == pad_evt[k].at) re4_test_save();
            } else if (pad_evt[k].b == 0x04000000u) {
                if (pad_reads == pad_evt[k].at) {
                    glue_log("pad: room jump r%03x\n", pad_evt[k].room);
                    re4_test_room(pad_evt[k].room, pad_evt[k].tp[0], pad_evt[k].tp[1], pad_evt[k].tp[2], pad_evt[k].tp[3]);
                }
            } else if (pad_evt[k].b & 0x80000000u) {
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
    x = x < 0 ? -( (-x <= 24) ? 0 : ((-x - 24) * 128 / 104) )
              : (x <= 24 ? 0 : (x - 24) * 127 / 103);
    y = y < 0 ? -( (-y <= 24) ? 0 : ((-y - 24) * 128 / 104) )
              : (y <= 24 ? 0 : (y - 24) * 127 / 103);
    if (sb & 0x10000) y = 127;                  /* scripted stick */
    if (sb & 0x20000) y = -128;
    if (sb & 0x40000) x = -128;
    if (sb & 0x80000) x = 127;
    st[0].stickX = (s8)(x > 127 ? 127 : x < -128 ? -128 : x);
    st[0].stickY = (s8)(y > 127 ? 127 : y < -128 ? -128 : y);
    /* PSP has one stick: the d-pad also drives the C stick (look / scope zoom); 59 = the game's C_RANGE (full GC deflection) */
    st[0].substickX = (b & GC_RIGHT) ? 59 : (b & GC_LEFT) ? -59 : 0;
    st[0].substickY = (b & GC_UP) ? 59 : (b & GC_DOWN) ? -59 : 0;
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
static u8 *vol_base;                           /* the volatile partition's first byte, 0 until locked */
static u32 vol_used[4];                        /* glue_volatile_suspend: bytes of each page that went to vol.tmp (0 = page not held there) */
#define VOL_CHUNK (64u << 10)
static int zero4k(const u8 *b) { const u32 *w = (const u32 *)b; for (int i = 0; i < 1024; i++) if (w[i]) return 0; return 1; }
/* memmap.c: how much of each ARAM page holds data (non-zero 4 KB blocks) */
void glue_aram_usage(void)
{
    u32 tot = 0, pages = 0;
    for (u32 pg = 0; pg < ARAM_SIZE / ARAM_PAGE; pg++) {
        if (!aram_page[pg]) continue;
        u32 nz = 0, last = 0;
        for (u32 o = 0; o < ARAM_PAGE; o += 4096) if (!zero4k(aram_page[pg] + o)) { nz++; last = o + 4096; }
        glue_log("  ARAM page %2u at %p: %4u KB non-zero, last at %4u KB\n", pg, aram_page[pg], nz * 4, last >> 10);
        tot += nz * 4; pages++;
    }
    glue_log("  ARAM: %u pages held, %u KB non-zero\n", pages, tot);
}
static void vol_path(char *p, int n) { snprintf(p, n, "%svol.tmp", glue_root); }
/* The system save data dialog (card.c) stays in its INIT state while the volatile partition is locked (it needs it
 * itself). The user partition has ~3 MB free on a PSP, too little for copies, so the ARAM pages held in the volatile
 * partition go to ms0:/PSP/GAME/RE4PSP/vol.tmp (each up to its last non-zero 4 KB block, written straight from the page
 * in 64 KB chunks, no buffer), then it is unlocked; glue_volatile_resume locks it again, reads them back and deletes
 * the file. 0 = done, -1 = a write failed (nothing changed, the partition stays locked). */
int glue_volatile_suspend(void)
{
    char path[160];
    u32 t0 = (u32)(sceKernelGetSystemTimeWide() / 1000), tot = 0;
    SceUID fd;
    if (!vol_held) return 0;
    vol_path(path, sizeof path);
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) { glue_log("ARAM: %s: open failed %08x\n", path, (unsigned)fd); return -1; }
    for (int i = 0; i < 4; i++) vol_used[i] = 0;
    for (u32 pg = 0; pg < ARAM_SIZE / ARAM_PAGE; pg++) {
        u8 *m = aram_page[pg];
        if (!m || m < vol_base || m >= vol_base + (4u << 20)) continue;
        u32 slot = (m - vol_base) / ARAM_PAGE, n = ARAM_PAGE;
        while (n && zero4k(m + n - 4096)) n -= 4096;       /* trailing all-zero 4 KB blocks */
        for (u32 o = 0; o < n; o += VOL_CHUNK) {
            u32 c = n - o < VOL_CHUNK ? n - o : VOL_CHUNK;
            if (sceIoWrite(fd, m + o, c) != (int)c) goto fail;
        }
        vol_used[slot] = n; tot += n;
    }
    if (sceIoClose(fd) < 0) { sceIoRemove(path); return -1; }
    glue_log("ARAM: volatile pages out: %u KB to vol.tmp in %u ms\n", tot >> 10, (u32)(sceKernelGetSystemTimeWide() / 1000) - t0);
    sceKernelVolatileMemUnlock(0);
    return 0;
fail:
    glue_log("ARAM: vol.tmp write failed, save skipped\n");
    sceIoClose(fd); sceIoRemove(path);
    return -1;
}
void glue_volatile_resume(void)
{
    void *p = 0; int sz = 0;
    char path[160];
    u32 t0 = (u32)(sceKernelGetSystemTimeWide() / 1000);
    if (!vol_held) return;
    if (sceKernelVolatileMemLock(0, &p, &sz) < 0) glue_fatal("ARAM: the volatile partition cannot be locked again\n");
    vol_path(path, sizeof path);
    SceUID fd = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (fd < 0) glue_fatal("ARAM: vol.tmp cannot be opened to restore the pages (%08x)\n", (unsigned)fd);
    for (u32 pg = 0; pg < ARAM_SIZE / ARAM_PAGE; pg++) {
        u8 *old = aram_page[pg];
        if (!old || old < vol_base || old >= vol_base + (4u << 20)) continue;
        u32 slot = (old - vol_base) / ARAM_PAGE, n = vol_used[slot];
        u8 *m = (u8 *)p + (old - vol_base);                          /* the partition has been at the same place so far */
        aram_page[pg] = m;
        for (u32 o = 0; o < n; o += VOL_CHUNK) {
            u32 c = n - o < VOL_CHUNK ? n - o : VOL_CHUNK;
            if (sceIoRead(fd, m + o, c) != (int)c) glue_fatal("ARAM: vol.tmp read failed, the pages are lost\n");
        }
        memset(m + n, 0, ARAM_PAGE - n);
    }
    sceIoClose(fd); sceIoRemove(path);
    vol_base = p;
    glue_log("ARAM: volatile pages back in %u ms\n", (u32)(sceKernelGetSystemTimeWide() / 1000) - t0);
}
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
            vol = r == 0 ? (u8 *)p : 0; vol_base = vol; vol_left = r == 0 ? sz : 0;
            int pl = r == 0 ? scePowerLock(0) : 0;   /* sleep / power-off wait while it is ours (it is not kept over sleep) */
            glue_log("ARAM: volatile memory lock %08x: %p, %d KB; power lock %08x\n", (unsigned)r, p, sz >> 10, (unsigned)pl);
            vol_held = r == 0;
        }
        if (vol && vol_left >= (int)ARAM_PAGE) { aram_page[pg] = vol; vol += ARAM_PAGE; vol_left -= ARAM_PAGE; }
        SceUID id = aram_page[pg] ? 0 : sceKernelAllocPartitionMemory(2, "re4_aram", PSP_SMEM_High, ARAM_PAGE, 0);
        if (aram_page[pg]) ;
        else if (id >= 0) { aram_page[pg] = sceKernelGetBlockHeadAddr(id); glue_mm_note("re4_aram page", aram_page[pg], ARAM_PAGE); }
        else if (!(aram_page[pg] = memalign(64, ARAM_PAGE)))      /* then the C heap */
            glue_fatal("ARAM: no memory for page %u (%u KB free)\n", pg, (unsigned)(sceKernelMaxFreeMemSize() >> 10));
        memset(aram_page[pg], 0, ARAM_PAGE);
        sceKernelDcacheWritebackInvalidateAll();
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
        if (to_aram) { memcpy(p, m, n); sceKernelDcacheWritebackRange(p, n); }   /* the ME mixer reads RAM (snd.c) */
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
        if (dst <= ARAM_SIZE && len <= ARAM_SIZE - dst) aram_copy(dst, (u8 *)src, len, 1);
        else glue_log("ARAM: write %08x+%x past the end\n", dst, len);
    } else {
        if (src <= ARAM_SIZE && len <= ARAM_SIZE - src) aram_copy(src, (u8 *)dst, len, 0);
        else glue_log("ARAM: read %08x+%x past the end\n", src, len);
    }
    if (cb) { glue_lock(); cb((u32)req); glue_unlock(); }
}


/* ------------------------------------------------------------------ audio: snd.c (AX / MIX on sceSasCore) */
/* the sound driver's ARAM samples: a host pointer when the range lies in one page (a page never written: 0) */
u8 *glue_aram_ptr(u32 a, u32 len)
{
    if (!len || a > ARAM_SIZE || len > ARAM_SIZE - a || a / ARAM_PAGE != (a + len - 1) / ARAM_PAGE) return 0;
    return aram_get(a, 0);
}
void glue_aram_read(u32 a, u8 *dst, u32 len) { if (a <= ARAM_SIZE && len <= ARAM_SIZE - a) aram_copy(a, dst, len, 0); }
int glue_aram_valid(u32 a, u32 len) { return a <= ARAM_SIZE && len <= ARAM_SIZE - a; }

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


/* title.txt next to the EBOOT: boot through the logos / title / New Game instead of the developer room menu */
int glue_title_flag(void)
{
    static int v = -1;
    if (v < 0) {
        char p[160];
        snprintf(p, sizeof p, "%stitle.txt", glue_root);
        SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
        v = f >= 0;
        if (f >= 0) sceIoClose(f);
    }
    return v;
}
