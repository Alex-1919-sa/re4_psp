/* gx.c - GameCube GX on the PSP GE (sceGu), first version: enough to see the game.
 *
 * Vertices: prep.py turns the game's FIFO stores (GXPosition3f32 & co) into appends to a capture buffer in big-endian
 * order, so GXBegin batches and the disc's display lists (GXCallDisplayList) go through one decoder that follows the
 * GX vertex descriptor / attribute formats / arrays. Positions are transformed by the GX position matrix on the CPU;
 * the GE does the projection (the GX one, z remapped). Textures: the GameCube formats (big-endian texels and TLUTs,
 * as the disc has them) are decoded to RGBA8888 once and cached. TEV: the stages are reduced to "texture or not,
 * times raster colour or not, times a constant" (most of RE4's 2D and model stages fit that). Not done: lighting, fog,
 * indirect textures, EFB copies (GXCopyTex), culling. */
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspge.h>
#include <pspsysmem.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include "glue.h"
#include <stdio.h>
/* #define GX_DL_DUMP 900 */   /* debug: the big cached parts of one frame */
/* #define GX_DUMP_FRAME 480 */   /* debug: per-draw log of one frame */

typedef struct { u8 r, g, b, a; } GXColor;
typedef struct { s16 r, g, b, a; } GXColorS10;

#define SCR_W 480
#define SCR_H 272

/* ------------------------------------------------------------------ state */
static u32 __attribute__((aligned(64))) gelist[2][128 * 1024];   /* commands (vertices: vpool) */
static int cur_list, frame_open, swap_pending, clear_pending = 1, gu_ready;
static u32 clear_rgba = 0xFF000000, clear_z;
static int efb_w = 640, efb_h = 448;

static u8 vcd[26];                              /* GX_VA_* -> GX_NONE / DIRECT / INDEX8 / INDEX16 */
typedef struct { u8 cnt, type, frac; } Vat;
static Vat vat[8][26];
static const u8 *arr_base[26];
static u8 arr_stride[26];

static f32 posmtx[10][3][4];
static f32 texmtx[10][3][4];
static int cur_pnmtx;
static f32 proj[4][4];
static int proj_type;                           /* 0 perspective, 1 orthographic */
static f32 vp[6] = {0, 0, 640, 448, 0, 1};
static u32 sc[4] = {0, 0, 640, 448};

typedef struct { u8 func, src; u8 mtx; } TexGen;
static TexGen texgen[8];
static int ntexgen = 1, nchans = 1, ntev = 1;
static GXColor matc[2] = {{255, 255, 255, 255}, {255, 255, 255, 255}}, ambc[2];
static u8 chan_matsrc[4] = {1, 1, 1, 1}, chan_light[4], chan_ambsrc[4], chan_mask[4];
typedef struct { u8 coord, map, chan; u8 ca, cb, cc, cd, aa, ab, ac, ad; u8 kcsel, kasel; u8 cscale, cbias; } Tev;
static Tev tev[16];
static GXColor tevreg[4], kreg[4];

typedef struct { const u8 *img; u16 w, h; u8 fmt, ws, wt, ci; u32 tlut; } TexObj;   /* fits GXTexObj (0x20) */
typedef struct { const u8 *lut; u8 fmt; u16 n; } TlutObj;                          /* fits GXTlutObj (0x0C) */
static TexObj bound[8];
static int bound_ok[8];
static TlutObj tluts[32];

static int blend_type, blend_src = 4, blend_dst = 5, blend_op;
static int ac_comp0 = 7, ac_ref0, ac_op, ac_comp1 = 7, ac_ref1;
static int z_en = 1, z_func = 3, z_upd = 1;
static int col_upd = 1, alp_upd;

static void (*drawsync_cb)(u16);
static u16 drawsync_token;
static int drawsync_pending;

/* vertex capture */
static u8 cap[256 * 1024];
u8 *re4_gxw = cap;
static int pend, pend_prim, pend_fmt, pend_n;
static u8 *dl_start, *dl_cur;                   /* GXBeginDisplayList: GXBegin writes into the list */
static u32 dl_max;

/* ------------------------------------------------------------------ frame */
static u32 ge_bytes, gx_us, gx_wait_us;
static u32 gx_t_dyn, gx_t_build, gx_t_imm, gx_n_imm, gx_v_imm, gx_v_dyn;   /* gx_us split (profiling) */
static u32 tc_bytes;
static int stats_bad;
static u32 st_draws, st_verts, st_tex, st_dl, st_frames, st_dlhit, st_dlbuild, st_dlfall, st_culled, st_cull_tris, st_lod_draws, st_lod_saved, st_dlmiss, st_dlload, st_dlcol;
static int proj_dirty = 1, vp_dirty = 1;
static int model_dirty;
static int dl_mode = -1;                        /* 1 static arrays, 0 dynamic positions, -1 not a model part */
static u32 dl_mem;
#define DL_BUDGET (5u << 20)
static void dl_free_all(void);
/* shadows of what the GE was last sent (apply_state, bind_texture, dl_draw's model matrix): a draw sends only what
 * changed. Invalid (0) at a frame's start and after a list restart. */
static int st_shadow_ok, tex_shadow_ok, model_shadow_ok, texsc_shadow_ok;
/* GE kicks: in GU_DIRECT mode libpspgu calls sceGeListUpdateStallAddr after every draw (~1000 kernel calls a frame,
 * and in PPSSPP the GE runs inside each). While a frame is built the library's object depth is held above zero (it then
 * skips the call) and the stall address moves every KICK_EVERY draws instead, after a cache write-back of the new
 * commands: the GE still works while the CPU builds the frame. */
extern int gu_object_stack_depth;
extern int ge_list_executed[];
extern struct { u32 *start, *current; int parent; } *gu_list;
#define KICK_EVERY 24
static int kick_hold, kick_n;
static u32 *kick_last;
/* per-frame vertices (immediate draws, skinned parts): a pool per GE list instead of sceGuGetMemory (which kicks the
 * GE in GU_DIRECT mode); written back from the cache at each kick, before the GE may read them */
#define VPOOL (384 * 1024)
static u8 __attribute__((aligned(64))) vpool[2][VPOOL];
static u32 vp_used, vp_wb;
static void *ge_vmem(u32 n)
{
    n = (n + 15) & ~15u;
    if (vp_used + n <= VPOOL) { void *p = vpool[cur_list] + vp_used; vp_used += n; return p; }
    static int warned;
    if (!warned++) glue_log("gx: vertex pool full (%u bytes), using the GE list\n", vp_used);
    return sceGuGetMemory(n);                    /* pool full: in the list (ge_vdone writes it back) */
}
/* after filling vertices from ge_vmem: list memory is written back now, the pool at the next kick */
static void ge_vdone(void *p, u32 n)
{
    if ((u8 *)p < vpool[0] || (u8 *)p >= vpool[2]) sceKernelDcacheWritebackRange(p, n);
}
static void vpool_writeback(void)
{
    if (vp_used > vp_wb) sceKernelDcacheWritebackRange(vpool[cur_list] + vp_wb, vp_used - vp_wb);
    vp_wb = vp_used;
}
static void kick_begin(void) { vp_used = vp_wb = 0; gu_object_stack_depth++; kick_hold = 1; kick_n = 0; kick_last = gu_list->current; }
static void kick_end(void) { if (kick_hold) { gu_object_stack_depth--; kick_hold = 0; } }
static void kick(void)
{
    if (!kick_hold || ++kick_n < KICK_EVERY) return;
    kick_n = 0;
    u32 *cur = gu_list->current;
    vpool_writeback();
    if (cur > kick_last) sceKernelDcacheWritebackRange(kick_last, (u32)((u8 *)cur - (u8 *)kick_last));
    kick_last = cur;
    sceGeListUpdateStallAddr(ge_list_executed[0], cur);
}
static void shadows_reset(void) { st_shadow_ok = tex_shadow_ok = model_shadow_ok = texsc_shadow_ok = 0; }
/* debug toggles from ms0:/PSP/GAME/RE4PSP/gxdbg.txt (a hex number, optional): 1 alpha test off, 2 blending off,
 * 4 depth test off, 8 face culling off, 0x10 model parts only (no immediate draws), 0x40 no texture on model parts,
 * 0x80 log each sidecar load, 0x200 each model part a flat colour by draw order (logged at frame 1200, with its key),
 * 0x400 no box culling */
int gx_dbg;                                     /* also read by dvd.c / thread.c / os.c (stress 0x1000) */
/* the debug toggles: <root>gxdbg.txt holds one hex number (README); read once, on first use */
static u32 gx_dbg_frame = 1200;
int glue_dbg_flags(void)
{
    static int loaded;
    if (loaded) return gx_dbg;
    loaded = 1;
    char path[160];
    snprintf(path, sizeof path, "%sgxdbg.txt", glue_root);
    SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (f >= 0) {
        char b[16] = {0};
        sceIoRead(f, b, sizeof b - 1);
        sceIoClose(f);
        char *e;
        gx_dbg = (int)strtol(b, &e, 16);
        gx_dbg_frame = (u32)strtol(e, 0, 10);      /* optional second number: the frame of the 0x200 paint log */
        if (!gx_dbg_frame) gx_dbg_frame = 1200;
        glue_log("gx: debug toggles %x (paint log at frame %u)\n", gx_dbg, gx_dbg_frame);
    }
    return gx_dbg;
}
static void gu_init(void)
{
    if (gu_ready) return;
    gu_ready = 1;
    glue_dbg_flags();
    sceGuInit();
    sceGuStart(GU_DIRECT, gelist[0]);
    sceGuDrawBuffer(GU_PSM_5650, (void *)0, 512);        /* 16-bit colour: half the fill bandwidth of 8888 */
    sceGuDispBuffer(SCR_W, SCR_H, (void *)0x44000, 512);
    sceGuDepthBuffer((void *)0x88000, 512);
    sceGuEnable(GU_DITHER);
    sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuShadeModel(GU_SMOOTH);
    sceGuClearColor(0xFF000000);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(1);
}

static void frame_begin(void)
{
    if (frame_open) return;
    gu_init();
    frame_open = 1;
    cur_list ^= 1;
    sceGuStart(GU_DIRECT, gelist[cur_list]);
    kick_begin();
    ge_bytes = 0;
    proj_dirty = vp_dirty = 1;
    if (clear_pending) {
        clear_pending = 0;
        sceGuDisable(GU_SCISSOR_TEST);
        sceGuPixelMask(0);
        sceGuClearColor(clear_rgba);
        sceGuClearDepth(clear_z);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
        sceGuEnable(GU_SCISSOR_TEST);
    }
    ScePspFMatrix4 id;
    gumLoadIdentity(&id);
    sceGuSetMatrix(GU_VIEW, &id);
    sceGuSetMatrix(GU_MODEL, &id);
    sceGuSetMatrix(GU_TEXTURE, &id);
    model_dirty = 0;
    shadows_reset();
    if (dl_mem > DL_BUDGET) dl_free_all();        /* the previous frame is done with them (frame_end synced) */
}

static void flush(void);
#define FLUSH() do { if (pend) flush(); } while (0)

static void frame_end(void)
{
    FLUSH();
    if (!frame_open) return;
    frame_open = 0;
    u32 t0 = sceKernelGetSystemTimeLow();
    sceKernelDcacheWritebackAll();
    kick_end();
    sceGuFinish();
    sceGuSync(0, 0);
    gx_wait_us += sceKernelGetSystemTimeLow() - t0;
}

void GXDrawDone(void)
{
    frame_end();
    if (drawsync_pending && drawsync_cb) { drawsync_pending = 0; drawsync_cb(drawsync_token); }
}
void GXSetDrawSync(u16 token) { FLUSH(); drawsync_token = token; drawsync_pending = 1; }
void *GXSetDrawSyncCallback(void (*cb)(u16)) { void *o = (void *)drawsync_cb; drawsync_cb = cb; return o; }
void GXSetDrawDone(void) { GXDrawDone(); }
void GXWaitDrawDone(void) {}
void GXFlush(void) { FLUSH(); }
void GXPixModeSync(void) { FLUSH(); }
void *GXSetCurrentGXThread(void) { return 0; }
void *GXGetCurrentGXThread(void) { return 0; }

void GXSetCopyClear(GXColor c, u32 z)
{
    clear_rgba = (u32)c.a << 24 | (u32)c.b << 16 | (u32)c.g << 8 | c.r;
    clear_z = (u32)(65535 - (z >> 8));          /* GX 0xFFFFFF far -> GE 0 far */
    if (clear_z > 65535) clear_z = 0;
}
void GXCopyDisp(void *dst, u8 clear)
{
    (void)dst;
    frame_end();
    if (clear) clear_pending = 1;
    swap_pending = 1;
}
/* ------------------------------------------------------------------ frame profile (debug.cpp ProcessTickGet marks) */
#define NPROF 12
static const char *prof_name[NPROF];
static u32 prof_us[NPROF], prof_last;
void glue_prof_mark(int no, const char *name)
{
    u32 now = sceKernelGetSystemTimeLow();
    if (no >= 0) {
        int k;
        for (k = 0; k < NPROF && prof_name[k] && prof_name[k] != name; k++) {}
        if (k < NPROF) { prof_name[k] = name; prof_us[k] += now - prof_last; }
    }
    prof_last = now;
}
static void prof_report(int frames)
{
    char b[400]; int o = 0;
    for (int k = 0; k < NPROF && prof_name[k]; k++) {
        o += snprintf(b + o, sizeof b - o, " %s %u", prof_name[k], prof_us[k] / frames / 100);
        prof_us[k] = 0;
    }
    glue_log("prof (0.1 ms/frame):%s | gx %u, ge wait %u | gx: dyn %u (%u verts) build %u imm %u (%u draws %u verts)\n", b, gx_us / frames / 100,
             gx_wait_us / frames / 100, gx_t_dyn / frames / 100, gx_v_dyn / frames, gx_t_build / frames / 100, gx_t_imm / frames / 100,
             gx_n_imm / frames, gx_v_imm / frames);
    gx_us = gx_wait_us = gx_t_dyn = gx_t_build = gx_t_imm = gx_n_imm = gx_v_imm = gx_v_dyn = 0;
}

/* VIFlush (io.c): show the finished frame */
void glue_gx_present(void)
{
    if (!swap_pending) return;
    swap_pending = 0;
    if (++st_frames % 120 == 0) {
        static u32 t_last;                       /* game frames per second of PSP time */
        u32 now = sceKernelGetSystemTimeLow();
        u32 fps10 = t_last ? (u32)(1200000000ull / (u32)(now - t_last)) : 0;
        t_last = now;
        struct mallinfo mi = mallinfo();
        prof_report(120);
        glue_log("gx: lists %u hit / %u loaded / %u missing / %u general, %u culled (%u tris), %u far (%u tris saved) per frame, cache %u KB\n",
                 st_dlhit / 120, st_dlload, st_dlmiss, st_dlfall / 120, st_culled / 120, st_cull_tris / 120, st_lod_draws / 120, st_lod_saved / 120, dl_mem >> 10);
        st_dlhit = st_dlfall = st_culled = st_cull_tris = st_lod_draws = st_lod_saved = 0;
        glue_log("gx: frame %u: %u.%u fps, %u draws, %u verts, %u textured, %u lists, %u bad; tex %u KB, heap used %u KB of %u KB, free mem %u KB\n",
                 st_frames, fps10 / 10, fps10 % 10, st_draws / 120, st_verts / 120, st_tex / 120, st_dl / 120, stats_bad,
                 tc_bytes >> 10, (u32)mi.uordblks >> 10, (u32)mi.arena >> 10, (u32)sceKernelMaxFreeMemSize() >> 10);
        st_draws = st_verts = st_tex = st_dl = 0;
        {   /* the game's heaps (main_mem.cpp): size and highest allocated end of each live one */
            extern unsigned MemCheckHeapEnd(int) __asm__("_Z15MemCheckHeapEndi");
            extern void *MemGetHeapStartAddr(int) __asm__("_Z19MemGetHeapStartAddri");
            extern void *MemGetHeapEndAddr(int) __asm__("_Z17MemGetHeapEndAddri");
            static u32 peak[13];
            extern unsigned char re4_gcram[];
            extern unsigned char MemGetCurrentHeap(void) __asm__("_Z17MemGetCurrentHeapv");
            char b[768]; int n = 0; b[0] = 0;
            for (int h = 0; h < 13; h++) {
                u32 s0 = (u32)MemGetHeapStartAddr(h), e0 = (u32)MemGetHeapEndAddr(h), t = MemCheckHeapEnd(h);
                if (!s0 || e0 <= s0) continue;
                if (t < s0 || t > e0) {                 /* destroyed (-1) or suspended: walk the saved descriptor */
                    extern int Heap[];
                    extern u32 heap_backup[];            /* OSHeapDescriptor {size, free, allocated} */
                    int hd = Heap[h * 4];
                    u32 hops = 0;
                    t = 0;
                    if (hd >= 0 && (Heap[h * 4 + 3] & 0xFF) == 1)
                        for (const u32 *c = (const u32 *)heap_backup[hd * 3 + 2]; c && (u32)c >= s0 && (u32)c < e0 && t != ~0u;
                             c = (const u32 *)c[1]) {
                            if ((u32)c + c[2] > t) t = (u32)c + c[2];
                            if (++hops > 20000) t = ~0u;    /* a stale or circular list: give up */
                        }
                    if (t < s0 || t > e0) {             /* suspended: its free cells */
                        u32 fr = 0;
                        if (hd < 0) continue;
                        for (const u32 *c = (const u32 *)heap_backup[hd * 3 + 1]; c && hops < 40000; c = (const u32 *)c[1], hops++) fr += c[2];
                        n += snprintf(b + n, sizeof b - n, " h%d(suspended) %u KB free of %u", h, fr >> 10, (e0 - s0) >> 10);
                        continue;
                    }
                }
                if (t - s0 > peak[h]) peak[h] = t - s0;
                n += snprintf(b + n, sizeof b - n, " h%d %u/%u/%u", h, (t - s0) >> 10, peak[h] >> 10, (e0 - s0) >> 10);
                if (n > 640) break;
            }
            extern void glue_dvd_stats(u32 *, u32 *);
            u32 fo, fr;
            glue_dvd_stats(&fo, &fr);
            glue_log("mem: current heap %d; heaps (top/peak/size KB)%s; partition free %u KB total, %u KB largest; files %u opens, %u retries\n",
                     MemGetCurrentHeap(), b, (u32)sceKernelTotalFreeMemSize() >> 10, (u32)sceKernelMaxFreeMemSize() >> 10, fo, fr);
        }
        if ((st_frames / 120) % 2 == 0) glue_log_flush();   /* the memory-stick log (os.c), every 8 s */
        extern unsigned char *pG;                 /* game state (global.h GLOBAL_WK), for the test log */
        { extern int re4_test_player_pos(float *); f32 pp[3];
          if (re4_test_player_pos(pp)) glue_log("gx: player at %.0f %.0f %.0f\n", pp[0], pp[1], pp[2]); }
        if (pG) glue_log("gx: game Rno %d.%d.%d sys %08x sta %08x %08x stop %08x disp %08x\n", pG[0x20], pG[0x21], pG[0x22],
                         *(u32 *)(pG + 0x54), *(u32 *)(pG + 0x500C), *(u32 *)(pG + 0x5010), *(u32 *)(pG + 0x170), *(u32 *)(pG + 0x58));
    }
    sceGuSwapBuffers();
}
void GXSetDispCopySrc(u16 l, u16 t, u16 w, u16 h) { (void)l; (void)t; if (w) efb_w = w; if (h) efb_h = h; }
void GXSetDispCopyDst(u16 w, u16 h) { (void)w; (void)h; }
u32 GXSetDispCopyYScale(f32 y) { return (u32)(efb_h * y); }
void GXSetDispCopyGamma(int g) { (void)g; }
void GXSetCopyFilter(u8 aa, const u8 sp[12][2], u8 vf, const u8 vfil[7]) { (void)aa; (void)sp; (void)vf; (void)vfil; }
void GXSetPixelFmt(int p, int z) { (void)p; (void)z; }
void GXSetDither(u8 d) { (void)d; }
void GXSetDstAlpha(u8 e, u8 a) { (void)e; (void)a; }
void GXSetTexCopySrc(u16 l, u16 t, u16 w, u16 h) { (void)l; (void)t; (void)w; (void)h; }
void GXSetTexCopyDst(u16 w, u16 h, int f, u8 m) { (void)w; (void)h; (void)f; (void)m; }
void GXCopyTex(void *dst, u8 clear) { (void)dst; (void)clear; }
void GXClearBoundingBox(void) {}
void GXInvalidateVtxCache(void) {}
void GXInvalidateTexAll(void) {}

static u8 fifo_obj[0x80];
void *GXInit(void *base, u32 size) { (void)base; (void)size; gu_init(); return fifo_obj; }

/* ------------------------------------------------------------------ vertex format state */
void GXClearVtxDesc(void) { FLUSH(); memset(vcd, 0, sizeof vcd); dl_mode = -1; }   /* a model part sets it again (trans.cpp) */
void GXSetVtxDesc(int attr, int type)
{
    FLUSH();
    if (attr == 25) {                           /* GX_VA_NBT: the normal with binormal / tangent */
        vcd[10] = (u8)type;
        return;
    }
    if (attr >= 0 && attr < 26) vcd[attr] = (u8)type;
}
void GXSetVtxAttrFmt(int fmt, int attr, int cnt, int type, u8 frac)
{
    FLUSH();
    if (attr == 25) { attr = 10; cnt = 1; }
    if (fmt >= 0 && fmt < 8 && attr >= 0 && attr < 26) { vat[fmt][attr].cnt = (u8)cnt; vat[fmt][attr].type = (u8)type; vat[fmt][attr].frac = frac; }
}
void GXSetArray(int attr, void *base, u8 stride)
{
    FLUSH();
    if (attr == 25) attr = 10;
    if (attr >= 0 && attr < 26) { arr_base[attr] = base; arr_stride[attr] = stride; }
    if (attr == 9) dl_mode = -1;                /* a model part says which kind after (glue_gx_model_arrays) */
}

/* ------------------------------------------------------------------ matrices, viewport */
void GXLoadPosMtxImm(const f32 m[3][4], u32 id) { FLUSH(); if (id / 3 < 10) memcpy(posmtx[id / 3], m, sizeof posmtx[0]); }
void GXLoadNrmMtxImm(const f32 m[3][4], u32 id) { (void)m; (void)id; }
void GXLoadTexMtxImm(const f32 m[][4], u32 id, int type)
{
    FLUSH();
    if (id >= 30 && id < 60) {
        int k = (id - 30) / 3;
        memset(texmtx[k], 0, sizeof texmtx[k]);
        memcpy(texmtx[k], m, (type == 1 ? 2 : 3) * 4 * sizeof(f32));
        if (type == 1) texmtx[k][2][2] = 1;
    }
}
void GXSetCurrentMtx(u32 id) { FLUSH(); cur_pnmtx = id / 3 < 10 ? (int)(id / 3) : 0; }

void GXSetProjection(const f32 m[4][4], int type)
{
    FLUSH(); memcpy(proj, m, sizeof proj); proj_type = type; proj_dirty = 1;
}
void GXGetProjectionv(f32 *p)
{
    p[0] = (f32)proj_type;
    p[1] = proj[0][0];
    p[3] = proj[1][1];
    p[5] = proj[2][2];
    p[6] = proj[2][3];
    if (proj_type == 0) { p[2] = proj[0][2]; p[4] = proj[1][2]; }
    else { p[2] = proj[0][3]; p[4] = proj[1][3]; }
}
void GXSetViewport(f32 l, f32 t, f32 w, f32 h, f32 n, f32 f) { FLUSH(); vp[0] = l; vp[1] = t; vp[2] = w; vp[3] = h; vp[4] = n; vp[5] = f; vp_dirty = 1; }
void GXSetViewportJitter(f32 l, f32 t, f32 w, f32 h, f32 n, f32 f, u32 field) { (void)field; GXSetViewport(l, t, w, h, n, f); }
void GXGetViewportv(f32 *v) { memcpy(v, vp, sizeof vp); }
void GXSetScissor(u32 l, u32 t, u32 w, u32 h) { FLUSH(); sc[0] = l; sc[1] = t; sc[2] = w; sc[3] = h; vp_dirty = 1; }
void GXProject(f32 x, f32 y, f32 z, const f32 m[3][4], const f32 *pm, const f32 *v, f32 *sx, f32 *sy, f32 *sz)
{
    f32 ex = m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3];
    f32 ey = m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3];
    f32 ez = m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3];
    f32 xc, yc, zc, wc;
    if (pm[0] == 0.0f) { xc = ex * pm[1] + ez * pm[2]; yc = ey * pm[3] + ez * pm[4]; zc = pm[6] + ez * pm[5]; wc = 1.0f / -ez; }
    else { xc = ex * pm[1] + pm[2]; yc = ey * pm[3] + pm[4]; zc = ez * pm[5] + pm[6]; wc = 1.0f; }
    *sx = v[2] / 2 + v[0] + wc * xc * v[2] / 2;
    *sy = v[3] / 2 + v[1] - wc * yc * v[3] / 2;
    *sz = v[5] + wc * zc * (v[5] - v[4]);
}
void GXPeekZ(u16 x, u16 y, u32 *z) { (void)x; (void)y; *z = 0xFFFFFF; }

/* ------------------------------------------------------------------ pixel state */
void GXSetBlendMode(int type, int s, int d, int op) { FLUSH(); blend_type = type; blend_src = s; blend_dst = d; blend_op = op; }
void GXSetAlphaCompare(int c0, u8 r0, int op, int c1, u8 r1) { FLUSH(); ac_comp0 = c0; ac_ref0 = r0; ac_op = op; ac_comp1 = c1; ac_ref1 = r1; }
void GXSetZMode(u8 en, int func, u8 upd) { FLUSH(); z_en = en; z_func = func; z_upd = upd; }
void GXSetZCompLoc(u8 b) { (void)b; }
void GXSetColorUpdate(u8 e) { FLUSH(); col_upd = e; }
void GXSetAlphaUpdate(u8 e) { FLUSH(); alp_upd = e; }
/* face culling: GX_CULL_FRONT 1 / BACK 2 with clockwise (on screen) as the GX front; the GE keeps the faces of the
 * sceGuFrontFace order. cull_flip swaps it if the winding through the projection turns out reversed. */
static int cull_mode, cull_flip;
void GXSetCullMode(int m) { FLUSH(); cull_mode = m & 3; }
void GXSetLineWidth(u8 w, int t) { (void)w; (void)t; }
void GXSetPointSize(u8 w, int t) { (void)w; (void)t; }
void GXEnableTexOffsets(int c, u8 l, u8 p) { (void)c; (void)l; (void)p; }
/* fog: the GE fogs by view depth, like the GX's perspective fog types (start / end in eye units) */
static int fog_on;
static f32 fog_s, fog_e;
static u32 fog_col;
void GXSetFog(int type, f32 s, f32 e, f32 n, f32 f, GXColor c)
{
    FLUSH();
    (void)n; (void)f;
    fog_on = type != 0 && e > s;
    fog_s = s; fog_e = e; fog_col = (u32)c.b << 16 | (u32)c.g << 8 | c.r;
    if ((type & 7) >= 4) {                       /* exponential types (1 - 2^(-8x^2) for EXP2): linear over 10..80 % */
        fog_s = s + (e - s) * 0.1f;
        fog_e = s + (e - s) * 0.8f;
    }
}
void GXSetFogRangeAdj(u8 e, u16 c, void *t) { (void)e; (void)c; (void)t; }

/* ------------------------------------------------------------------ channels, TEV */
void GXSetNumChans(u8 n) { FLUSH(); nchans = n; }
/* channels: COLOR0 0, COLOR1 1, ALPHA0 2, ALPHA1 3, COLOR0A0 4, COLOR1A1 5 */
void GXSetChanMatColor(int ch, GXColor c)
{
    FLUSH();
    GXColor *m = &matc[ch == 1 || ch == 3 || ch == 5];
    if (ch == 2 || ch == 3) m->a = c.a;
    else if (ch == 0 || ch == 1) { m->r = c.r; m->g = c.g; m->b = c.b; }
    else *m = c;
}
void GXSetChanAmbColor(int ch, GXColor c) { FLUSH(); if (ch == 4 || ch == 0) ambc[0] = c; if (ch == 5 || ch == 1) ambc[1] = c; }
void GXSetChanCtrl(int ch, u8 en, int amb, int mat, u32 mask, int diff, int attn)
{
    FLUSH();
    (void)diff; (void)attn;
    int k = ch == 4 ? 0 : ch == 5 ? 1 : ch;
    if (k >= 0 && k < 4) { chan_matsrc[k] = (u8)mat; chan_light[k] = en; chan_ambsrc[k] = (u8)amb; chan_mask[k] = (u8)mask; }
    if (ch == 4) { chan_matsrc[2] = (u8)mat; chan_light[2] = en; chan_ambsrc[2] = (u8)amb; chan_mask[2] = (u8)mask; }
    if (ch == 5) { chan_matsrc[3] = (u8)mat; chan_light[3] = en; chan_ambsrc[3] = (u8)amb; chan_mask[3] = (u8)mask; }
}
void GXSetNumTexGens(u8 n) { FLUSH(); ntexgen = n; }
void GXSetTexCoordGen2(int dst, int func, int src, u32 mtx, u8 norm, u32 pt)
{
    FLUSH();
    (void)norm; (void)pt;
    if (dst >= 0 && dst < 8) { texgen[dst].func = (u8)func; texgen[dst].src = (u8)src; texgen[dst].mtx = (u8)mtx; }
}
void GXSetNumTevStages(u8 n) { FLUSH(); ntev = n ? n : 1; }
void GXSetTevOrder(int s, int coord, int map, int chan)
{
    FLUSH();
    if (s < 0 || s >= 16) return;
    tev[s].coord = (u8)coord; tev[s].map = (u8)map; tev[s].chan = (u8)chan;
}
void GXSetTevColorIn(int s, int a, int b, int c, int d) { FLUSH(); if (s >= 0 && s < 16) { tev[s].ca = a; tev[s].cb = b; tev[s].cc = c; tev[s].cd = d; } }
void GXSetTevAlphaIn(int s, int a, int b, int c, int d) { FLUSH(); if (s >= 0 && s < 16) { tev[s].aa = a; tev[s].ab = b; tev[s].ac = c; tev[s].ad = d; } }
void GXSetTevColorOp(int s, int op, int bias, int scale, u8 clamp, int out)
{
    (void)op; (void)clamp; (void)out;
    FLUSH();
    if (s >= 0 && s < 16) { tev[s].cscale = (u8)scale; tev[s].cbias = (u8)bias; }
}
void GXSetTevAlphaOp(int s, int op, int bias, int scale, u8 clamp, int out) { (void)s; (void)op; (void)bias; (void)scale; (void)clamp; (void)out; }
/* GXSetTevOp modes: MODULATE 0, DECAL 1, BLEND 2, REPLACE 3, PASSCLR 4 (stage 0 takes the raster colour, later CPREV) */
void GXSetTevOp(int s, int mode)
{
    int prev = s == 0 ? 10 : 0, preva = s == 0 ? 5 : 0;
    switch (mode) {
    case 0: GXSetTevColorIn(s, 15, 8, prev, 15); GXSetTevAlphaIn(s, 7, 4, preva, 7); break;
    case 1: GXSetTevColorIn(s, prev, 8, 9, 15); GXSetTevAlphaIn(s, 7, 7, 7, preva); break;
    case 2: GXSetTevColorIn(s, prev, 12, 8, 15); GXSetTevAlphaIn(s, 7, 4, preva, 7); break;
    case 3: GXSetTevColorIn(s, 15, 15, 15, 8); GXSetTevAlphaIn(s, 7, 7, 7, 4); break;
    default: GXSetTevColorIn(s, 15, 15, 15, prev); GXSetTevAlphaIn(s, 7, 7, 7, preva); break;
    }
}
void GXSetTevColor(int id, GXColor c) { FLUSH(); if (id >= 0 && id < 4) tevreg[id] = c; }
void GXSetTevColorS10(int id, GXColorS10 c)
{
    FLUSH();
#define CL(v) (u8)((v) < 0 ? 0 : (v) > 255 ? 255 : (v))
    if (id >= 0 && id < 4) tevreg[id] = (GXColor){CL(c.r), CL(c.g), CL(c.b), CL(c.a)};
#undef CL
}
void GXSetTevKColor(int id, GXColor c) { FLUSH(); if (id >= 0 && id < 4) kreg[id] = c; }
void GXSetTevKColorSel(int s, int sel) { FLUSH(); if (s >= 0 && s < 16) tev[s].kcsel = sel; }
void GXSetTevKAlphaSel(int s, int sel) { FLUSH(); if (s >= 0 && s < 16) tev[s].kasel = sel; }
void GXSetTevSwapMode(int s, int r, int t) { (void)s; (void)r; (void)t; }
void GXSetTevSwapModeTable(int t, int r, int g, int b, int a) { (void)t; (void)r; (void)g; (void)b; (void)a; }
void GXSetTevDirect(int s) { (void)s; }
void GXSetNumIndStages(u8 n) { (void)n; }
void GXSetIndTexOrder(int s, int c, int m) { (void)s; (void)c; (void)m; }
void GXSetIndTexCoordScale(int s, int a, int b) { (void)s; (void)a; (void)b; }
void GXSetIndTexMtx(int id, const f32 o[2][3], s8 e) { (void)id; (void)o; (void)e; }
void GXSetTevIndWarp(int s, int i, u8 so, u8 rm, int m) { (void)s; (void)i; (void)so; (void)rm; (void)m; }
void GXSetTevIndBumpXYZ(int s, int i, int m) { (void)s; (void)i; (void)m; }
void __GXSetIndirectMask(u32 m) { (void)m; }

/* ------------------------------------------------------------------ lights (not used yet) */
void GXInitLightAttn(void *l, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2) { (void)l; (void)a0; (void)a1; (void)a2; (void)k0; (void)k1; (void)k2; }
void GXInitLightAttnK(void *l, f32 k0, f32 k1, f32 k2) { (void)l; (void)k0; (void)k1; (void)k2; }
void GXInitLightSpot(void *l, f32 c, int f) { (void)l; (void)c; (void)f; }
void GXInitLightDistAttn(void *l, f32 r, f32 b, int f) { (void)l; (void)r; (void)b; (void)f; }
void GXInitLightPos(void *l, f32 x, f32 y, f32 z) { (void)l; (void)x; (void)y; (void)z; }
void GXInitLightDir(void *l, f32 x, f32 y, f32 z) { (void)l; (void)x; (void)y; (void)z; }
/* lights: only their colours are kept (no normals on the GE path: a light adds LIGHT_K x its colour, see material) */
void GXInitLightColor(void *l, GXColor c) { if (l) *(GXColor *)((u8 *)l + 0x0C) = c; }
static GXColor light_col[8];
void GXLoadLightObjImm(void *l, u32 id)
{
    FLUSH();
    for (int n = 0; n < 8; n++) if (id & (1u << n)) light_col[n] = *(const GXColor *)((const u8 *)l + 0x0C);
}
void GXDrawTorus(f32 rc, u8 a, u8 b) { (void)rc; (void)a; (void)b; }

/* ------------------------------------------------------------------ textures */
u32 GXGetTexBufferSize(u16 w, u16 h, u32 fmt, u8 mip, u8 maxlod)
{
    (void)mip; (void)maxlod;
    u32 bw = 4, bh = 4, bpp = 16;
    if (fmt == 0 || fmt == 8 || fmt == 14) { bw = 8; bh = 8; bpp = 4; }
    else if (fmt == 1 || fmt == 2 || fmt == 9) { bw = 8; bh = 4; bpp = 8; }
    else if (fmt == 6) bpp = 32;
    u32 ww = (w + bw - 1) / bw * bw, hh = (h + bh - 1) / bh * bh;
    return (ww * hh * bpp / 8 + 31) & ~31u;
}
void GXInitTexObj(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip)
{
    (void)mip;
    TexObj *t = obj;
    memset(obj, 0, 0x20);
    t->img = image; t->w = w; t->h = h; t->fmt = (u8)fmt; t->ws = (u8)ws; t->wt = (u8)wt;
}
void GXInitTexObjCI(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip, u32 tlut)
{
    GXInitTexObj(obj, image, w, h, fmt, ws, wt, mip);
    TexObj *t = obj;
    t->ci = 1; t->tlut = tlut;
}
void GXInitTexObjLOD(void *o, int a, int b, f32 c, f32 d, f32 e, u8 f, u8 g, int h) { (void)o; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; }
void GXInitTexObjWrapMode(void *obj, int ws, int wt) { TexObj *t = obj; t->ws = (u8)ws; t->wt = (u8)wt; }
void *GXGetTexObjData(void *obj) { return (void *)((TexObj *)obj)->img; }
u16 GXGetTexObjWidth(void *obj) { return ((TexObj *)obj)->w; }
u16 GXGetTexObjHeight(void *obj) { return ((TexObj *)obj)->h; }
u32 GXGetTexObjFmt(void *obj) { return ((TexObj *)obj)->fmt; }
void GXInitTlutObj(void *obj, void *lut, int fmt, u16 n) { TlutObj *t = obj; memset(obj, 0, 12); t->lut = lut; t->fmt = (u8)fmt; t->n = n; }
void GXLoadTlut(void *obj, u32 name) { FLUSH(); if (name < 32) tluts[name] = *(TlutObj *)obj; }
void GXLoadTexObj(void *obj, int id) { FLUSH(); if (id >= 0 && id < 8) { bound[id] = *(TexObj *)obj; bound_ok[id] = 1; } }

static inline u32 rgba(u32 r, u32 g, u32 b, u32 a) { return a << 24 | b << 16 | g << 8 | r; }
static inline u16 rd16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }
static u32 c565(u16 v) { u32 r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31; return rgba(r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2, 255); }
static u32 c5a3(u16 v)
{
    if (v & 0x8000) { u32 r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; return rgba(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2, 255); }
    u32 a = v >> 12 & 7, r = v >> 8 & 15, g = v >> 4 & 15, b = v & 15;
    return rgba(r * 17, g * 17, b * 17, a << 5 | a << 2 | a >> 1);
}
static u32 tlut_col(const TlutObj *t, u32 i)
{
    if (!t || !t->lut) return rgba(i, i, i, 255);
    if (t->fmt >= 0x10) {                       /* converted CLUT: GE 5650 / 5551 / 4444, little-endian */
        u16 v = *(const u16 *)(t->lut + 2 * i);
        if (t->fmt == 0x10) return rgba((v & 31) << 3, (v >> 5 & 63) << 2, (v >> 11) << 3, 255);
        if (t->fmt == 0x11) return rgba((v & 31) << 3, (v >> 5 & 31) << 3, (v >> 10 & 31) << 3, v >> 15 ? 255 : 0);
        return rgba((v & 15) * 17, (v >> 4 & 15) * 17, (v >> 8 & 15) * 17, (v >> 12) * 17);
    }
    u16 v = rd16(t->lut + 2 * i);
    if (t->fmt == 0) return rgba(v & 255, v & 255, v & 255, v >> 8);
    return t->fmt == 1 ? c565(v) : c5a3(v);
}

/* decode a GX texture (big-endian, tiled) into dst (pitch pw, RGBA8888) */
static void decode(u32 *dst, int pw, const u8 *s, int w, int h, int fmt, const TlutObj *tl)
{
    int bw = 4, bh = 4;
    if (fmt == 0 || fmt == 8 || fmt == 14) { bw = 8; bh = 8; }
    else if (fmt == 1 || fmt == 2 || fmt == 9) { bw = 8; bh = 4; }
    for (int by = 0; by < h; by += bh)
        for (int bx = 0; bx < w; bx += bw) {
            if (fmt == 14) {                    /* CMPR: 2x2 DXT1 sub-blocks */
                for (int sb = 0; sb < 4; sb++, s += 8) {
                    u16 c0 = rd16(s), c1 = rd16(s + 2);
                    u32 pal[4];
                    pal[0] = c565(c0); pal[1] = c565(c1);
                    u32 r0 = pal[0] & 255, g0 = pal[0] >> 8 & 255, b0 = pal[0] >> 16 & 255;
                    u32 r1 = pal[1] & 255, g1 = pal[1] >> 8 & 255, b1 = pal[1] >> 16 & 255;
                    if (c0 > c1) {
                        pal[2] = rgba((2 * r0 + r1) / 3, (2 * g0 + g1) / 3, (2 * b0 + b1) / 3, 255);
                        pal[3] = rgba((r0 + 2 * r1) / 3, (g0 + 2 * g1) / 3, (b0 + 2 * b1) / 3, 255);
                    } else {
                        pal[2] = rgba((r0 + r1) / 2, (g0 + g1) / 2, (b0 + b1) / 2, 255);
                        pal[3] = 0;
                    }
                    int ox = bx + (sb & 1) * 4, oy = by + (sb >> 1) * 4;
                    for (int y = 0; y < 4; y++) {
                        u8 bits = s[4 + y];
                        for (int x = 0; x < 4; x++)
                            if (ox + x < w && oy + y < h) dst[(oy + y) * pw + ox + x] = pal[bits >> (6 - 2 * x) & 3];
                    }
                }
                continue;
            }
            if (fmt == 6) {                     /* RGBA8: AR plane then GB plane */
                for (int i = 0; i < 16; i++) {
                    int x = bx + (i & 3), y = by + (i >> 2);
                    if (x < w && y < h) dst[y * pw + x] = rgba(s[2 * i + 1], s[32 + 2 * i], s[32 + 2 * i + 1], s[2 * i]);
                }
                s += 64;
                continue;
            }
            for (int y = 0; y < bh; y++)
                for (int x = 0; x < bw; x++) {
                    int i = y * bw + x;
                    u32 c;
                    switch (fmt) {
                    case 0: { u32 v = s[i >> 1] >> ((i & 1) ? 0 : 4) & 15; v *= 17; c = rgba(v, v, v, v); break; }
                    case 1: { u32 v = s[i]; c = rgba(v, v, v, v); break; }
                    case 2: { u32 a = s[i] >> 4, v = s[i] & 15; c = rgba(v * 17, v * 17, v * 17, a * 17); break; }
                    case 3: c = rgba(s[2 * i + 1], s[2 * i + 1], s[2 * i + 1], s[2 * i]); break;
                    case 4: c = c565(rd16(s + 2 * i)); break;
                    case 5: c = c5a3(rd16(s + 2 * i)); break;
                    case 8: c = tlut_col(tl, s[i >> 1] >> ((i & 1) ? 0 : 4) & 15); break;
                    case 9: c = tlut_col(tl, s[i]); break;
                    case 10: c = tlut_col(tl, rd16(s + 2 * i) & 0x3FFF); break;
                    default: c = 0xFFFF00FF; break;
                    }
                    if (bx + x < w && by + y < h) dst[(by + y) * pw + bx + x] = c;
                }
            s += fmt == 0 || fmt == 8 ? 32 : fmt == 6 ? 64 : 32;
        }
}

static int pow2(int v) { int p = 8; while (p < v) p <<= 1; return p; }
/* ------------------------------------------------------------------ native textures (conv.py / texconv.py)
 * TPL texels on the disc are converted to GE layout in place; the rule (texconv.native_ok) decides per level:
 * GX format -> GE format, padded size (whole GX tiles), linear rows of pw texels (a multiple of 16 bytes) or DXT1,
 * swizzled when ph is a multiple of 8. CLUTs: header format 0x10 + GE format. */
static const u8 gx_tile[15][4] = {          /* tw, th, bpp, GE format; bpp 0 = not converted */
    {8, 8, 4, GU_PSM_T4}, {8, 4, 8, GU_PSM_T8}, {8, 4, 8, GU_PSM_T8}, {4, 4, 16, GU_PSM_4444}, {4, 4, 16, GU_PSM_5650},
    {4, 4, 16, GU_PSM_4444}, {4, 4, 32, GU_PSM_8888}, {0}, {8, 8, 4, GU_PSM_T4}, {8, 4, 8, GU_PSM_T8}, {0}, {0}, {0}, {0},
    {8, 8, 4, GU_PSM_DXT1}};
typedef struct { int psm, pw, ph, swz; } NatTex;
static int tex_native(const TexObj *t, NatTex *n)
{
    if (t->fmt > 14 || !gx_tile[t->fmt][2]) return 0;
    const u8 *g = gx_tile[t->fmt];
    n->pw = (t->w + g[0] - 1) / g[0] * g[0];
    n->ph = (t->h + g[1] - 1) / g[1] * g[1];
    n->psm = g[3];
    if (t->fmt == 14) { n->swz = 0; return 1; }
    if (n->pw * g[2] / 8 % 16) return 0;
    n->swz = n->ph % 8 == 0;
    return 1;
}
static u32 __attribute__((aligned(16))) clut_grey16[16], clut_grey256[256], clut_ia4[256];
static void cluts_init(void)
{
    for (int i = 0; i < 16; i++) clut_grey16[i] = (u32)(i * 17) * 0x01010101u;
    for (int i = 0; i < 256; i++) {
        clut_grey256[i] = (u32)i * 0x01010101u;
        u32 v = (i & 15) * 17, a = (i >> 4) * 17;
        clut_ia4[i] = a << 24 | v << 16 | v << 8 | v;
    }
    sceKernelDcacheWritebackRange(clut_grey16, sizeof clut_grey16);
    sceKernelDcacheWritebackRange(clut_grey256, sizeof clut_grey256);
    sceKernelDcacheWritebackRange(clut_ia4, sizeof clut_ia4);
}
/* binds a native texture: 1, or 0 when it is not native (the caller decodes it) */
/* the CLUT a T4 / T8 texture samples: the TPL's (converted offline) or a fixed one for I4 / I8 / IA4; 0 = none usable */
static int clut_bind(const TexObj *t, int psm)
{
    if (t->fmt == 8 || t->fmt == 9) {
        const TlutObj *tl = &tluts[t->tlut & 31];
        if (!tl->lut || tl->fmt < 0x10) return 0;           /* a CLUT the converter did not see */
        sceGuClutMode(tl->fmt - 0x10, 0, 0xFF, 0);
        int nb = (tl->n + 15) / 16;
        sceGuClutLoad(nb > 32 ? 32 : nb, tl->lut);
    } else if (psm == GU_PSM_T4 || psm == GU_PSM_T8) {
        static int cl;
        if (!cl) { cl = 1; cluts_init(); }
        sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
        sceGuClutLoad(t->fmt == 0 ? 2 : 32, t->fmt == 0 ? clut_grey16 : t->fmt == 1 ? clut_grey256 : clut_ia4);
    }
    return 1;
}
static int tex_bind_native(const TexObj *t)
{
    NatTex n;
    if (!tex_native(t, &n)) return 0;
    if (!clut_bind(t, n.psm)) return 0;
    sceGuTexMode(n.psm, 0, 0, n.swz);
    sceGuTexImage(0, pow2(t->w), pow2(t->h), n.pw, t->img);
    return 1;
}
/* textures whose level 0 the converter could not convert in place (rows not a multiple of 16 bytes): a padded GE copy
 * from the sidecars (gemodel.py texture), found by the hash of the GX texels; remembered per address */
int glue_ge_find(u32 k1, u32 k2, void **out, u32 *size);
typedef struct { const u8 *img; u16 w, h; u8 fmt; const u32 *blob; } SideTex;   /* blob 0: none */
#define NSIDE 512
static SideTex side_tex[NSIDE];
/* colour from one texture, alpha from a mask (tev_alphamap): the converter's DXT3 copy of both (gemodel.texture_pair) */
#define PAIR_SALT 0x5A17F00Du
typedef struct { const u8 *img, *mimg; const u32 *blob; } PairTex;
static PairTex pair_tex[64];
static u32 tex_hash(const TexObj *t)
{
    const u8 *g = gx_tile[t->fmt];
    u32 pw = (t->w + g[0] - 1) / g[0] * g[0], ph = (t->h + g[1] - 1) / g[1] * g[1], n = pw * ph * g[2] / 8, h = 0x811C9DC5u;
    for (u32 i = 0; i < n; i++) h = (h ^ t->img[i]) * 0x01000193u;
    return h;
}
static int tex_bind_pair(const TexObj *t, const TexObj *m)
{
    if (t->fmt != 14 || (m->fmt != 0 && m->fmt != 1) || t->w != m->w || t->h != m->h) return 0;
    PairTex *e = &pair_tex[((u32)t->img >> 5 ^ (u32)m->img >> 7) % 64];
    if (e->img != t->img || e->mimg != m->img) {
        void *b = 0; u32 sz;
        if (e->blob) free((void *)e->blob);
        if (!glue_ge_find(tex_hash(t), tex_hash(m) ^ PAIR_SALT, &b, &sz)) b = 0;
        else sceKernelDcacheWritebackRange(b, sz);
        e->img = t->img; e->mimg = m->img; e->blob = b;
    }
    if (!e->blob) return 0;
    sceGuTexMode(GU_PSM_DXT3, 0, 0, 0);
    sceGuTexImage(0, pow2(t->w), pow2(t->h), (int)e->blob[1], e->blob + 4);
    return 1;
}
static int tex_bind_side(const TexObj *t)
{
    if (t->fmt > 9 || !gx_tile[t->fmt][2] || (u32)t->img < 0x08000000u || (u32)t->img >= 0x0C000000u) return 0;
    u32 hs = ((u32)t->img >> 5 ^ t->fmt * 31 ^ t->w * 7) % NSIDE;
    SideTex *e = &side_tex[hs];
    if (e->img != t->img || e->w != t->w || e->h != t->h || e->fmt != t->fmt) {
        const u8 *g = gx_tile[t->fmt];
        u32 pw = (t->w + g[0] - 1) / g[0] * g[0], ph = (t->h + g[1] - 1) / g[1] * g[1], n = pw * ph * g[2] / 8, h = 0x811C9DC5u;
        for (u32 i = 0; i < n; i++) h = (h ^ t->img[i]) * 0x01000193u;
        void *b = 0;
        u32 sz;
        if (e->blob) free((void *)e->blob);
        if (!glue_ge_find(h, t->w | t->h << 12 | (u32)t->fmt << 24, &b, &sz)) b = 0;
        else sceKernelDcacheWritebackRange(b, sz);
        e->img = t->img; e->w = t->w; e->h = t->h; e->fmt = t->fmt; e->blob = b;
    }
    if (!e->blob) return 0;
    int psm = (int)e->blob[0];
    if (!clut_bind(t, psm)) return 0;
    sceGuTexMode(psm, 0, 0, (int)e->blob[3]);
    sceGuTexImage(0, pow2(t->w), pow2(t->h), (int)e->blob[1], e->blob + 4);
    return 1;
}

typedef struct { const u8 *img; const u8 *lut; u32 sig; u16 w, h; u8 fmt; u32 *pix; int pw, ph; } TexCache;
#define NTC 1024
static TexCache tc[NTC];

static TexCache *tex_get(const TexObj *t)
{
    if (!t->img || !t->w || !t->h || (u32)t->img < 0x08000000u || (u32)t->img >= 0x0C000000u) return 0;
    const TlutObj *tl = t->ci ? &tluts[t->tlut & 31] : 0;
    u32 sig = *(const u32 *)((u32)t->img & ~3u);
    u32 hsh = ((u32)t->img >> 5 ^ t->fmt * 31 ^ t->w * 7) % NTC;
    for (int k = 0; k < 8; k++) {
        TexCache *e = &tc[(hsh + k) % NTC];
        if (e->pix && e->img == t->img && e->fmt == t->fmt && e->w == t->w && e->h == t->h && e->sig == sig &&
            e->lut == (tl ? tl->lut : 0))
            return e;
    }
    if (tc_bytes > 16u << 20) {                 /* full: drop everything (a room change) */
        for (int i = 0; i < NTC; i++) { free(tc[i].pix); tc[i].pix = 0; }
        tc_bytes = 0;
    }
    TexCache *e = 0;
    for (int k = 0; k < 8 && !e; k++) if (!tc[(hsh + k) % NTC].pix) e = &tc[(hsh + k) % NTC];
    if (!e) { e = &tc[hsh]; free(e->pix); tc_bytes -= e->pw * e->ph * 4; e->pix = 0; }
    int pw = pow2(t->w), ph = pow2(t->h);
    {   /* not converted offline (texconv.py): which ones still get here */
        static int nlog;
        if (nlog++ < 24) glue_log("gx: texture decoded at runtime: fmt %d %dx%d at %p%s\n", t->fmt, t->w, t->h, t->img, tl ? " (CLUT)" : "");
    }
    u32 *full = memalign(16, pw * ph * 4);
    if (!full) return 0;
    memset(full, 0, pw * ph * 4);
    decode(full, pw, t->img, t->w, t->h, t->fmt, tl);
    while (pw > 512 || ph > 512) {              /* the GE takes 512 at most: halve */
        int nw = pw > 512 ? pw / 2 : pw, nh = ph > 512 ? ph / 2 : ph;
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++) full[y * nw + x] = full[(y * ph / nh) * pw + x * pw / nw];
        pw = nw; ph = nh;
    }
    e->img = t->img; e->lut = tl ? tl->lut : 0; e->sig = sig; e->w = t->w; e->h = t->h; e->fmt = t->fmt;
    e->pix = full; e->pw = pw; e->ph = ph;
    tc_bytes += pw * ph * 4;
    return e;
}

/* ------------------------------------------------------------------ TEV reduction */
typedef struct { int tex, ras; f32 c[4]; } Term;       /* texture? x raster? x constant */
static const Term T_ZERO = {0, 0, {0, 0, 0, 0}}, T_ONE = {0, 0, {1, 1, 1, 1}};
static Term term_mul(Term a, Term b) { Term r = {a.tex | b.tex, a.ras | b.ras, {a.c[0] * b.c[0], a.c[1] * b.c[1], a.c[2] * b.c[2], a.c[3] * b.c[3]}}; return r; }
static int term_zero(Term t) { return !t.tex && !t.ras && t.c[0] == 0 && t.c[1] == 0 && t.c[2] == 0; }
static Term term_col(GXColor c) { Term t = {0, 0, {c.r / 255.f, c.g / 255.f, c.b / 255.f, c.a / 255.f}}; return t; }
static Term ksel(int sel, int alpha)
{
    if (sel < 8) { f32 f = (8 - sel) / 8.f; Term t = {0, 0, {f, f, f, f}}; return t; }
    if (!alpha && sel >= 0x0C && sel <= 0x0F) return term_col(kreg[sel - 0x0C]);
    if (sel >= 0x10) {
        int k = (sel - 0x10) & 3, comp = (sel - 0x10) >> 2;
        const u8 *p = &kreg[k].r;
        f32 f = p[comp] / 255.f;
        Term t = {0, 0, {f, f, f, f}};
        return t;
    }
    return T_ONE;
}
/* one input of the colour combiner */
static Term cin(int in, const Tev *s, Term prev)
{
    switch (in) {
    case 0: case 1: return prev;
    case 2: case 3: return term_col(tevreg[1]);
    case 4: case 5: return term_col(tevreg[2]);
    case 6: case 7: return term_col(tevreg[3]);
    case 8: case 9: { Term t = T_ONE; t.tex = 1; return t; }
    case 10: case 11: { Term t = T_ONE; t.ras = 1; return t; }
    case 12: return T_ONE;
    case 13: { Term t = {0, 0, {.5f, .5f, .5f, .5f}}; return t; }
    case 14: return ksel(s->kcsel, 0);
    default: return T_ZERO;
    }
}
static Term ain(int in, const Tev *s, Term prev)
{
    switch (in) {
    case 0: return prev;
    case 1: return term_col(tevreg[1]);
    case 2: return term_col(tevreg[2]);
    case 3: return term_col(tevreg[3]);
    case 4: { Term t = T_ONE; t.tex = 1; return t; }
    case 5: { Term t = T_ONE; t.ras = 1; return t; }
    case 6: return ksel(s->kasel, 1);
    default: return T_ZERO;
    }
}
/* d + lerp(a, b, c), kept as one product */
static Term comb(Term a, Term b, Term c, Term d)
{
    Term l;                                     /* lerp(a, b, c), kept as one product */
    if (term_zero(a) && term_zero(b)) return d;
    if (term_zero(c)) l = a;
    else if (!c.tex && !c.ras && c.c[0] == 1 && c.c[1] == 1 && c.c[2] == 1) l = b;
    else if (term_zero(a)) l = term_mul(b, c);
    else l = term_zero(b) ? a : term_mul(b, c);
    if (term_zero(l)) return d;
    if (term_zero(d)) return l;
    if (!l.tex && !l.ras && (d.tex || d.ras)) return d;   /* textured + a constant (a highlight, a tint): the textured part */
    return l;
}
static int tev_texmap;                          /* the GX texture map the GE samples, -1 none */
static int tev_alphamap = -1;                   /* the map the alpha takes TEXA from, when another one (a mask) */
static int tev_texcoord;
static void tev_eval(Term *col, Term *alp)
{
    Term pc = T_ONE, pa = T_ONE;
    pc.ras = pa.ras = 1;
    tev_texmap = -1;
    tev_alphamap = -1;
    tev_texcoord = 0;
    int colmap = -1, alpmap = -1;
    for (int i = 0; i < ntev && i < 16; i++) {
        const Tev *s = &tev[i];
        if (s->map != 0xFF) {
            if (colmap < 0 && (s->ca == 8 || s->ca == 9 || s->cb == 8 || s->cb == 9 || s->cc == 8 || s->cc == 9 || s->cd == 8 || s->cd == 9)) colmap = s->map & 7;
            if (alpmap < 0 && (s->aa == 4 || s->ab == 4 || s->ac == 4 || s->ad == 4)) alpmap = s->map & 7;
        }
        Term c = comb(cin(s->ca, s, pc), cin(s->cb, s, pc), cin(s->cc, s, pc), cin(s->cd, s, pc));
        Term a = comb(ain(s->aa, s, pa), ain(s->ab, s, pa), ain(s->ac, s, pa), ain(s->ad, s, pa));
        if ((c.tex || a.tex) && tev_texmap < 0 && s->map != 0xFF) { tev_texmap = s->map & 7; tev_texcoord = s->coord & 7; }
        pc = c; pa = a;
    }
    if (tev_texmap < 0) pc.tex = pa.tex = 0;
    if (colmap >= 0 && alpmap >= 0 && alpmap != colmap && pa.tex) { tev_texmap = colmap; tev_alphamap = alpmap; }
    *col = pc; *alp = pa;
}

/* ------------------------------------------------------------------ vertex decode */
typedef struct { f32 u, v; u32 c; f32 x, y, z; } GeVtx;
static inline u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline f32 bef(const u8 *p) { union { u32 u; f32 f; } x; x.u = be32(p); return x.f; }
static const u8 csize[5] = {1, 1, 2, 2, 4};
static const u8 colsize[6] = {2, 3, 4, 2, 3, 4};

/* one vertex component: `le` = native little-endian (array data, converted by conv.py / written by the CPU),
 * else big-endian (the command stream: display lists, captured immediate vertices) */
static f32 comp(const u8 *p, int type, f32 scale, int le)
{
    switch (type) {
    case 0: return p[0] * scale;
    case 1: return (s8)p[0] * scale;
    case 2: return (le ? *(const u16 *)p : rd16(p)) * scale;
    case 3: return (le ? *(const s16 *)p : (s16)rd16(p)) * scale;
    default: return le ? *(const f32 *)p : bef(p);
    }
}
static u32 color(const u8 *p, int type)
{
    switch (type) {
    case 0: return c565(rd16(p));
    case 1: return rgba(p[0], p[1], p[2], 255);
    case 2: return rgba(p[0], p[1], p[2], 255);
    case 3: { u16 v = rd16(p); return rgba((v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17); }
    case 4: { u32 v = (u32)p[0] << 16 | p[1] << 8 | p[2];
              u32 r = v >> 18 & 63, g = v >> 12 & 63, b = v >> 6 & 63, a = v & 63;
              return rgba(r << 2 | r >> 4, g << 2 | g >> 4, b << 2 | b >> 4, a << 2 | a >> 4); }
    default: return rgba(p[0], p[1], p[2], p[3]);
    }
}
/* the size of one attribute's data, at the source (array element / direct data) */
static int attr_size(int fmt, int a)
{
    const Vat *v = &vat[fmt][a];
    if (a == 9) return (v->cnt ? 3 : 2) * csize[v->type > 4 ? 4 : v->type];
    if (a == 10) return (v->cnt ? 9 : 3) * csize[v->type > 4 ? 4 : v->type];
    if (a == 11 || a == 12) return colsize[v->type > 5 ? 5 : v->type];
    if (a >= 13) return (v->cnt ? 2 : 1) * csize[v->type > 4 ? 4 : v->type];
    return 1;
}

/* decode n vertices of format fmt from the big-endian stream p; returns the bytes used, or -1 on bad state */
static int decode_verts(const u8 *p, int n, int fmt, GeVtx *out, u32 tint_rgba, int use_vtx_col)
{
    const u8 *p0 = p;
    for (int i = 0; i < n; i++) {
        int mtx = cur_pnmtx;
        f32 pos[3] = {0, 0, 0}, uv[8][2];
        u32 col = 0xFFFFFFFF;
        int have_col = 0;
        memset(uv, 0, sizeof uv);
        for (int a = 0; a <= 20; a++) {
            int d = vcd[a];
            if (!d) continue;
            if (a <= 8) {                       /* matrix indices: direct u8 */
                if (a == 0) mtx = *p / 3 < 10 ? *p / 3 : 0;
                p++;
                continue;
            }
            const u8 *src;
            int le = d != 1;
            if (d == 1) { src = p; p += attr_size(fmt, a); }
            else {
                u32 idx = d == 2 ? *p++ : (p += 2, rd16(p - 2));
                if (!arr_base[a]) return -1;
                src = arr_base[a] + idx * arr_stride[a];
            }
            const Vat *v = &vat[fmt][a];
            f32 sc = v->type < 4 ? 1.0f / (1 << v->frac) : 1.0f;
            int cs = csize[v->type > 4 ? 4 : v->type];
            if (a == 9) {
                pos[0] = comp(src, v->type, sc, le);
                pos[1] = comp(src + cs, v->type, sc, le);
                if (v->cnt) pos[2] = comp(src + 2 * cs, v->type, sc, le);
            } else if (a == 11) {
                col = color(src, v->type);
                have_col = 1;
            } else if (a >= 13) {
                uv[a - 13][0] = comp(src, v->type, sc, le);
                if (v->cnt) uv[a - 13][1] = comp(src + cs, v->type, sc, le);
            }
        }
        f32 (*m)[4] = posmtx[mtx];
        GeVtx *o = &out[i];
        o->x = m[0][0] * pos[0] + m[0][1] * pos[1] + m[0][2] * pos[2] + m[0][3];
        o->y = m[1][0] * pos[0] + m[1][1] * pos[1] + m[1][2] * pos[2] + m[1][3];
        o->z = m[2][0] * pos[0] + m[2][1] * pos[1] + m[2][2] * pos[2] + m[2][3];
        /* texture coordinate: the texgen of the sampled coordinate */
        const TexGen *tg = &texgen[tev_texcoord];
        f32 s = 0, t = 0;
        if (tg->src >= 4 && tg->src <= 11) { s = uv[tg->src - 4][0]; t = uv[tg->src - 4][1]; }
        else if (tg->src == 0) { s = pos[0]; t = pos[1]; }
        if (tg->mtx >= 30 && tg->mtx < 60) {
            f32 (*tm)[4] = texmtx[(tg->mtx - 30) / 3];
            f32 ns = tm[0][0] * s + tm[0][1] * t + tm[0][3] + tm[0][2] * (tg->src == 0 ? pos[2] : 1.0f) - (tg->src == 0 ? 0 : tm[0][2]);
            f32 nt = tm[1][0] * s + tm[1][1] * t + tm[1][3] + tm[1][2] * (tg->src == 0 ? pos[2] : 1.0f) - (tg->src == 0 ? 0 : tm[1][2]);
            s = ns; t = nt;
        }
        o->u = s; o->v = t;
        u32 c = use_vtx_col && have_col ? col : 0xFFFFFFFF;
        if (tint_rgba != 0xFFFFFFFF) {
            u32 r = (c & 255) * (tint_rgba & 255) / 255, g = (c >> 8 & 255) * (tint_rgba >> 8 & 255) / 255;
            u32 b = (c >> 16 & 255) * (tint_rgba >> 16 & 255) / 255, al = (c >> 24) * (tint_rgba >> 24) / 255;
            c = rgba(r, g, b, al);
        }
        o->c = c;
    }
    return (int)(p - p0);
}

static int vtx_size(int fmt)
{
    int s = 0;
    for (int a = 0; a <= 20; a++) {
        int d = vcd[a];
        if (!d) continue;
        if (a <= 8) s += 1;
        else s += d == 1 ? attr_size(fmt, a) : d == 2 ? 1 : 2;
    }
    return s;
}

/* ------------------------------------------------------------------ GE state for a draw */
static const int zf[8] = {GU_NEVER, GU_GREATER, GU_EQUAL, GU_GEQUAL, GU_LESS, GU_NOTEQUAL, GU_LEQUAL, GU_ALWAYS};
static const int af[8] = {GU_NEVER, GU_LESS, GU_EQUAL, GU_LEQUAL, GU_GREATER, GU_NOTEQUAL, GU_GEQUAL, GU_ALWAYS};
static void blend_factor(int f, int is_src, int *gf, u32 *fix)
{
    *fix = 0;
    switch (f) {
    case 0: *gf = GU_FIX; *fix = 0; break;
    case 1: *gf = GU_FIX; *fix = 0xFFFFFF; break;
    case 2: *gf = GU_SRC_COLOR; break;              /* src: dst colour / dst: src colour (same GE code) */
    case 3: *gf = GU_ONE_MINUS_SRC_COLOR; break;
    case 4: *gf = GU_SRC_ALPHA; break;
    case 5: *gf = GU_ONE_MINUS_SRC_ALPHA; break;
    case 6: *gf = GU_DST_ALPHA; break;
    default: *gf = GU_ONE_MINUS_DST_ALPHA; break;
    }
    (void)is_src;
}

static void apply_state(void)
{
    if (proj_dirty) {
        proj_dirty = 0;
        ScePspFMatrix4 m;
        f32 r2[4], p2[4] = {proj[2][0], proj[2][1], proj[2][2], proj[2][3]};
        for (int k = 0; k < 4; k++) r2[k] = 2 * p2[k] + proj[3][k];   /* GX z [-w, 0] -> GE [-w, w] */
        m.x.x = proj[0][0]; m.x.y = proj[1][0]; m.x.z = r2[0]; m.x.w = proj[3][0];
        m.y.x = proj[0][1]; m.y.y = proj[1][1]; m.y.z = r2[1]; m.y.w = proj[3][1];
        m.z.x = proj[0][2]; m.z.y = proj[1][2]; m.z.z = r2[2]; m.z.w = proj[3][2];
        m.w.x = proj[0][3]; m.w.y = proj[1][3]; m.w.z = r2[3]; m.w.w = proj[3][3];
        sceGuSetMatrix(GU_PROJECTION, &m);
    }
    if (vp_dirty) {
        vp_dirty = 0;
        f32 sx = (f32)SCR_W / efb_w, sy = (f32)SCR_H / efb_h;
        sceGuViewport(2048 - SCR_W / 2 + (int)((vp[0] + vp[2] / 2) * sx), 2048 - SCR_H / 2 + (int)((vp[1] + vp[3] / 2) * sy),
                      (int)(vp[2] * sx), (int)(vp[3] * sy));
        int x0 = (int)(sc[0] * sx), y0 = (int)(sc[1] * sy), x1 = (int)((sc[0] + sc[2]) * sx), y1 = (int)((sc[1] + sc[3]) * sy);
        sceGuScissor(x0 < 0 ? 0 : x0, y0 < 0 ? 0 : y0, x1 > SCR_W ? SCR_W : x1, y1 > SCR_H ? SCR_H : y1);
    }
    struct { int z_en, z_func, z_upd, col_upd, bt, bs, bd, cull, flip, fog, ac0, ar0, aop, ac1, ar1; f32 fs, fe; u32 fc; } k;
    static __typeof__(k) last;
    memset(&k, 0, sizeof k);
    k.z_en = z_en; k.z_func = z_func; k.z_upd = z_upd; k.col_upd = col_upd; k.bt = blend_type; k.bs = blend_src; k.bd = blend_dst;
    k.cull = cull_mode; k.flip = cull_flip; k.fog = fog_on && proj_type == 0;
    k.ac0 = ac_comp0; k.ar0 = ac_ref0; k.aop = ac_op; k.ac1 = ac_comp1; k.ar1 = ac_ref1;
    if (k.fog) { k.fs = fog_s; k.fe = fog_e; k.fc = fog_col; }
    if (st_shadow_ok && !memcmp(&k, &last, sizeof k)) return;
    last = k;
    st_shadow_ok = 1;
    if (z_en && !(gx_dbg & 4)) { sceGuEnable(GU_DEPTH_TEST); sceGuDepthFunc(zf[z_func & 7]); }
    else sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(z_en && z_upd ? GU_FALSE : GU_TRUE);
    u32 mask = (col_upd ? 0 : 0x00FFFFFF) | 0xFF000000;
    (void)alp_upd;
    sceGuPixelMask(mask);
    if ((blend_type == 1 || blend_type == 3) && !(gx_dbg & 2)) {
        int s, d;
        u32 fs, fd;
        blend_factor(blend_src, 1, &s, &fs);
        blend_factor(blend_dst, 0, &d, &fd);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(blend_type == 3 ? GU_REVERSE_SUBTRACT : GU_ADD, s, d, fs, fd);
    } else sceGuDisable(GU_BLEND);
    if ((cull_mode == 1 || cull_mode == 2) && !(gx_dbg & 8)) {
        sceGuEnable(GU_CULL_FACE);
        sceGuFrontFace((cull_mode == 1) ^ cull_flip ? GU_CCW : GU_CW);
    } else sceGuDisable(GU_CULL_FACE);
    if (fog_on && proj_type == 0) { sceGuEnable(GU_FOG); sceGuFog(fog_s, fog_e, fog_col); }
    else sceGuDisable(GU_FOG);
    int c0 = ac_comp0 & 7, c1 = ac_comp1 & 7;
    int fn = c0, ref = ac_ref0;
    if (c0 == 7 && ac_op == 0) { fn = c1; ref = ac_ref1; }
    if (fn == 7 || (ac_op == 1 && (c0 == 7 || c1 == 7)) || (gx_dbg & 1)) sceGuDisable(GU_ALPHA_TEST);
    else { sceGuEnable(GU_ALPHA_TEST); sceGuAlphaFunc(af[fn], ref, 0xFF); }
}

static int ge_prim(int p)
{
    switch (p & 0xF8) {
    case 0x90: return GU_TRIANGLES;
    case 0x98: return GU_TRIANGLE_STRIP;
    case 0xA0: return GU_TRIANGLE_FAN;
    case 0xA8: return GU_LINES;
    case 0xB0: return GU_LINE_STRIP;
    case 0xB8: return GU_POINTS;
    default: return -1;                         /* quads: converted */
    }
}

static int warned_mem, warned_list;
static void model_identity(void)
{
    ScePspFMatrix4 id;
    gumLoadIdentity(&id);
    sceGuSetMatrix(GU_MODEL, &id);
    model_dirty = 0;
}
/* decode one batch from `p` and draw it; returns the stream bytes it used (-1: bad) */
/* the TEV reduction as one colour: tint (constant x material colour) and whether the vertex colour takes part */
#define LIGHT_K 0.7f
static void material(Term *tc_, Term *ta, u32 *tint_out, int *use_vtx)
{
    struct { Tev tev[16]; GXColor tevreg[4], kreg[4], matc, ambc, lights[8]; int ntev, nchans, matsrc, vc, mask; } k;
    static __typeof__(k) last;
    static int last_ok, l_map, l_coord, l_vtx, l_amap;
    static Term l_tc, l_ta;
    static u32 l_tint;
    memset(&k, 0, sizeof k);
    int nt = ntev < 16 ? ntev : 16;
    memcpy(k.tev, tev, nt * sizeof(Tev));
    memcpy(k.tevreg, tevreg, sizeof tevreg); memcpy(k.kreg, kreg, sizeof kreg);
    k.ambc = ambc[0]; memcpy(k.lights, light_col, sizeof light_col); k.mask = chan_mask[0];
    k.matc = matc[0]; k.ntev = ntev; k.nchans = nchans; k.matsrc = chan_matsrc[0] | chan_light[0] << 2 | chan_ambsrc[0] << 4; k.vc = vcd[11] != 0;
    if (last_ok && !memcmp(&k, &last, sizeof k)) {
        *tc_ = l_tc; *ta = l_ta; *tint_out = l_tint; *use_vtx = l_vtx; tev_texmap = l_map; tev_texcoord = l_coord; tev_alphamap = l_amap;
        return;
    }
    last = k;
    tev_eval(tc_, ta);
    /* the raster colour: vertex colour (material source = vertex) or the material register */
    /* the raster colour comes from the vertex colour as the material, or (lighting on) as the ambient: the room
     * scenery's baked light. The lights themselves are not evaluated (RE4 Lite). */
    int vcol = (chan_matsrc[0] == 1 || (chan_light[0] && chan_ambsrc[0] == 1)) && vcd[11];
    f32 r = tc_->c[0], g = tc_->c[1], b = tc_->c[2], a = ta->c[3];
    if (!vcol && (tc_->ras || ta->ras) && chan_matsrc[0] == 0) {
        if (tc_->ras) { r *= matc[0].r / 255.f; g *= matc[0].g / 255.f; b *= matc[0].b / 255.f; }
        if (ta->ras) a *= matc[0].a / 255.f;
    }
    /* lit, ambient from the register: x (ambient + LIGHT_K x the channel's lights), the lights' directions ignored */
    if (chan_light[0] && chan_ambsrc[0] == 0 && tc_->ras && !vcol) {
        f32 lr = ambc[0].r / 255.f, lg = ambc[0].g / 255.f, lb = ambc[0].b / 255.f;
        for (int n = 0; n < 8; n++)
            if (chan_mask[0] & (1 << n)) { lr += LIGHT_K * light_col[n].r / 255.f; lg += LIGHT_K * light_col[n].g / 255.f; lb += LIGHT_K * light_col[n].b / 255.f; }
        r *= lr > 1 ? 1 : lr; g *= lg > 1 ? 1 : lg; b *= lb > 1 ? 1 : lb;
    }
    if (nchans == 0 && (tc_->ras || ta->ras)) { if (tc_->ras) r = g = b = 0; }
    if (r > 1) r = 1;
    if (g > 1) g = 1;
    if (b > 1) b = 1;
    if (a > 1) a = 1;
    *tint_out = rgba((u32)(r * 255), (u32)(g * 255), (u32)(b * 255), (u32)(a * 255));
    *use_vtx = vcol && (tc_->ras || ta->ras);
    l_tc = *tc_; l_ta = *ta; l_tint = *tint_out; l_vtx = *use_vtx; l_map = tev_texmap; l_coord = tev_texcoord; l_amap = tev_alphamap;
    last_ok = 1;
}

static void tex_scale_offset(f32 su, f32 sv, f32 ou, f32 ov)
{
    static f32 l[4];
    if (texsc_shadow_ok && l[0] == su && l[1] == sv && l[2] == ou && l[3] == ov) return;
    l[0] = su; l[1] = sv; l[2] = ou; l[3] = ov;
    texsc_shadow_ok = 1;
    sceGuTexScale(su, sv);
    sceGuTexOffset(ou, ov);
}
/* the GE texture for the TEV's texture map (native or decoded); 0 = untextured */
static const TexObj *bind_texture(const Term *tc_, const Term *ta)
{
    static struct { TexObj o; const u8 *lut, *mimg; u8 lfmt; int tcc, on; } last;
    if (tc_->tex || ta->tex) {
        const TexObj *t = bound_ok[tev_texmap] ? &bound[tev_texmap] : 0;
        const TexObj *mk = tev_alphamap >= 0 && bound_ok[tev_alphamap] ? &bound[tev_alphamap] : 0;
        const u8 *mimg = mk ? mk->img : 0;
        if (t && t->img && tex_shadow_ok && last.on) {         /* the same texture as the last draw: nothing to send */
            const TlutObj *tl = &tluts[t->tlut & 31];
            int ci = t->fmt == 8 || t->fmt == 9;
            if (!memcmp(&last.o, t, sizeof *t) && last.mimg == mimg && last.tcc == (ta->tex != 0) && (!ci || (last.lut == tl->lut && last.lfmt == tl->fmt))) {
                st_tex++;
                tex_scale_offset((f32)t->w / pow2(t->w), (f32)t->h / pow2(t->h), 0, 0);
                return t;
            }
        }
        TexCache *e = 0;
        int pair = t && t->img && mk && mk->img && tex_bind_pair(t, mk);
        int nat = pair || (t && t->img && (tex_bind_native(t) || tex_bind_side(t)));
        if (!nat && t) e = tex_get(t);
        if (nat || e) {
            st_tex++;
            sceGuEnable(GU_TEXTURE_2D);
            if (!nat) {
                sceGuTexMode(GU_PSM_8888, 0, 0, 0);
                sceGuTexImage(0, e->pw, e->ph, e->pw, e->pix);
            }
            sceGuTexFunc(GU_TFX_MODULATE, ta->tex ? GU_TCC_RGBA : GU_TCC_RGB);
            sceGuTexFilter(GU_LINEAR, GU_LINEAR);
            sceGuTexWrap(t->ws == 0 ? GU_CLAMP : GU_REPEAT, t->wt == 0 ? GU_CLAMP : GU_REPEAT);
            tex_scale_offset((f32)t->w / pow2(t->w), (f32)t->h / pow2(t->h), 0, 0);   /* the padding to a power of two */
            if (nat) {
                const TlutObj *tl = &tluts[t->tlut & 31];
                last.o = *t; last.lut = tl->lut; last.lfmt = tl->fmt; last.tcc = ta->tex != 0; last.on = 1; last.mimg = mimg;
                tex_shadow_ok = 1;
            } else tex_shadow_ok = 0;
            return t;
        }
    }
    if (!tex_shadow_ok || last.on) sceGuDisable(GU_TEXTURE_2D);
    last.on = 0;
    tex_shadow_ok = 1;
    return 0;
}

/* GE list memory for `need` bytes of vertices: near the end of the list, run it and start it again (the GE keeps
 * its state across lists; the list holds the commands as well as the vertices). 0 when it can never fit. */
static int ge_room(u32 need)
{
    if ((u32)sceGuCheckList() + need + 64 * 1024 <= sizeof gelist[0]) return 1;
    if (need + 128 * 1024 > sizeof gelist[0]) {
        if (!warned_mem++) glue_log("gx: draw of %u bytes larger than the GE list, dropped\n", need);
        return 0;
    }
    sceKernelDcacheWritebackAll();
    kick_end();
    sceGuFinish();
    sceGuSync(0, 0);
    sceGuStart(GU_DIRECT, gelist[cur_list]);
    kick_begin();
    ge_bytes = 0;
    proj_dirty = vp_dirty = model_dirty = 1;
    shadows_reset();
    if (!warned_list++) glue_log("gx: GE list full, restarted mid-frame\n");
    return 1;
}

static int draw(int prim, int fmt, int n, const u8 *p)
{
    if (n <= 0) return 0;
    frame_begin();
    st_draws++; st_verts += n;
    Term tc_, ta;
    u32 tint;
    int use_vtx;
    material(&tc_, &ta, &tint, &use_vtx);
    if (model_dirty) { model_identity(); }
    int np = (prim & 0xF8) == 0x80 ? n / 4 * 6 : n;
    u32 need = (u32)(n + np) * sizeof(GeVtx);
    if (!ge_room(need)) return vtx_size(fmt) * n;
    GeVtx *v = ge_vmem(n * sizeof(GeVtx));
    ge_bytes += n * sizeof(GeVtx);
    int used = decode_verts(p, n, fmt, v, tint, use_vtx);
    if (used < 0) { stats_bad++; return vtx_size(fmt) * n; }
    ge_vdone(v, n * sizeof(GeVtx));
#ifdef GX_DUMP_FRAME
    if (st_frames == GX_DUMP_FRAME) {               /* debug: one frame's draws */
        static int nd;
        if (nd++ < 3000) {
            const TexObj *t = tev_texmap >= 0 && bound_ok[tev_texmap] ? &bound[tev_texmap] : 0;
            char stg[160]; int o = 0;
            for (int i = 0; i < ntev && i < 6; i++)
                o += snprintf(stg + o, sizeof stg - o, " [%d/%d c%x%x%x%x a%x%x%x%x]", tev[i].coord, tev[i].map == 0xFF ? -1 : tev[i].map,
                              tev[i].ca, tev[i].cb, tev[i].cc, tev[i].cd, tev[i].aa, tev[i].ab, tev[i].ac, tev[i].ad);
            { f32 (*m)[4] = posmtx[cur_pnmtx]; const Vat *pv = &vat[fmt][9];
              glue_log("gxm %d mtx%d T %.0f %.0f %.0f R %.3f %.3f %.3f vcd9 %d pos t%d f%d cnt%d arr %08x/%d\n", nd, cur_pnmtx, m[0][3], m[1][3], m[2][3],
                       m[0][0], m[1][1], m[2][2], vcd[9], pv->type, pv->frac, pv->cnt, (u32)arr_base[9], arr_stride[9]); }
            glue_log("gxd %d p%02x n%d f%d tev%d%s map%d tc%d tex%d/%d ras%d tint%08x vc%d/%d tg%d/%d tx%dx%d f%d img%08x uv %.3f,%.3f c%08x z%.0f\n",
                     nd, prim, n, fmt, ntev, stg, tev_texmap, tev_texcoord, tc_.tex, ta.tex, tc_.ras, tint, vcd[11], vcd[13],
                     texgen[tev_texcoord].src, texgen[tev_texcoord].mtx, t ? t->w : 0, t ? t->h : 0, t ? t->fmt : -1,
                     t ? (u32)t->img : 0, v[0].u, v[0].v, v[0].c, v[0].z);
        }
    }
#endif
    apply_state();
    bind_texture(&tc_, &ta);
    const int vt = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D;
    int gp = ge_prim(prim);
    if (gp >= 0) { sceGuDrawArray(gp, vt, n, 0, v); kick(); }
    else {
        GeVtx *q = ge_vmem(np * sizeof(GeVtx));
        ge_bytes += np * sizeof(GeVtx);
        for (int i = 0; i + 3 < n; i += 4) {
            GeVtx *o = &q[i / 4 * 6];
            o[0] = v[i]; o[1] = v[i + 1]; o[2] = v[i + 2]; o[3] = v[i]; o[4] = v[i + 2]; o[5] = v[i + 3];
        }
        ge_vdone(q, np * sizeof(GeVtx));
        sceGuDrawArray(GU_TRIANGLES, vt, np, 0, q);
        kick();
    }
    return used;
}

/* ------------------------------------------------------------------ model display lists: GE geometry, offline
 * A model part's display list (trans.cpp commonModelTrans) is drawn from GE-ready geometry the converter made
 * (port/tools/gemodel.py, the <file>.ge sidecars, dvd.c glue_ge_find): one indexed triangle list over a GE vertex
 * buffer with the static positions, a position index per vertex for skinned parts (they gather their per-frame
 * positions), the bounds and a far-view index list. Nothing is built here. The GE transforms: GU_MODEL is the GX
 * position matrix with the s16 position scale folded in. trans.cpp tells which kind of positions and the model
 * (glue_gx_model_arrays): the sidecar keys are the list bytes and the model's first vertices / texcoord. */
typedef struct { f32 u, v; u32 c; s16 x, y, z, pad; } MVtxC;
typedef struct { f32 u, v; s16 x, y, z, pad; } MVtx;
typedef struct { u32 nv, ni, ni_lod; u8 col, frac, small, pad; s16 bmin[3], bmax[3]; u32 nv0; } GeHead;   /* gemodel.py */
typedef struct DlEnt {
    struct DlEnt *next;
    const u8 *dl;
    u32 nbytes, chk, k2, bytes;
    const GeHead *h;                            /* the sidecar entry (one block, freed with the entry) */
    const void *vb, *vb_plain;                  /* vb_plain: coloured models, the vertices without the colour */
    const u16 *pidx, *idx, *idx_lod, *cidx;     /* cidx: coloured models, the colour index per vertex */
    const u16 *par;                             /* vertices nv0..nv (split triangles): their two parents */
    int lit;                                    /* static coloured parts: the live colours copied in (once) */
} DlEnt;
#define DL_HASH 2048
static DlEnt *dl_tab[DL_HASH];
static u32 dl_k2;

int glue_ge_find(u32 k1, u32 k2, void **out, u32 *size);
static u32 fnv(const u8 *p, u32 n, u32 h) { for (u32 i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u; return h; }
/* trans.cpp: mode 1 static positions (the model's), 0 skinned (per-frame buffers); model = its cModelData */
void glue_gx_model_arrays(int mode, const void *model)
{
    FLUSH();
    dl_mode = mode;
    const u8 *m = model;
    const u8 *vtx = *(const u8 *const *)(m + 0x30), *tex = *(const u8 *const *)(m + 0x10);
    u32 nv = *(const u16 *)(m + 0x38);
    dl_k2 = fnv(tex, 4, fnv(vtx, (nv < 4 ? nv : 4) * 8, 0x811C9DC5u));
}

static void dl_free_all(void)
{
    for (int i = 0; i < DL_HASH; i++) {
        DlEnt *e = dl_tab[i];
        while (e) { DlEnt *n = e->next; free((void *)e->h); free(e); e = n; }
        dl_tab[i] = 0;
    }
    dl_mem = 0;
}

static u32 dl_check(const u8 *dl, u32 n)
{
    return *(const u32 *)dl ^ *(const u32 *)(dl + (n / 2 & ~3)) * 3 ^ *(const u32 *)(dl + n - 4) * 7;
}

static inline u32 avg_rgba(u32 a, u32 b) { return ((a >> 1) & 0x7F7F7F7Fu) + ((b >> 1) & 0x7F7F7F7Fu) + (a & b & 0x01010101u); }
static DlEnt *dl_load(const u8 *list, u32 nbytes)
{
    u32 k1 = fnv(list, nbytes, 0x811C9DC5u);
    void *blob;
    u32 size;
    if (gx_dbg & 0x80) glue_log("gx: load list %p %u bytes k1 %08x\n", list, nbytes, k1);   /* debug */
    if (!glue_ge_find(k1, dl_k2, &blob, &size)) {
        if (st_dlmiss++ < 16) glue_log("gx: no GE sidecar entry for list %p (%u bytes, keys %08x %08x)\n", list, nbytes, k1, dl_k2);
        return 0;
    }
    DlEnt *e = calloc(1, sizeof *e);
    if (!e) { free(blob); return 0; }
    const GeHead *h = blob;
    int vs = h->col ? sizeof(MVtxC) : sizeof(MVtx);
    const u8 *p = (const u8 *)blob + 32;
    e->vb = p;            p += (h->nv * vs + 15) & ~15u;
    e->pidx = (const u16 *)p; p += (h->nv * 2 + 15) & ~15u;
    e->idx = (const u16 *)p;  p += (h->ni * 2 + 15) & ~15u;
    e->idx_lod = h->ni_lod ? (const u16 *)p : 0;
    p += (h->ni_lod * 2 + 15) & ~15u;
    if (h->nv > h->nv0) { e->par = (const u16 *)p; p += ((h->nv - h->nv0) * 4 + 15) & ~15u; }
    e->vb_plain = h->col ? p : 0;
    if (h->col) { p += (h->nv * sizeof(MVtx) + 15) & ~15u; e->cidx = (const u16 *)p; }
    e->h = h; e->dl = list; e->nbytes = nbytes; e->k2 = dl_k2; e->chk = dl_check(list, nbytes); e->bytes = size + sizeof *e;
    sceKernelDcacheWritebackRange(blob, size);
    dl_mem += e->bytes;
    st_dlload++;
    return e;
}

/* frustum + distance test of a static part's box (view space through the GX position matrix, the GX projection):
 * 1 = all eight corners outside one plane. The GE clips only at the near plane and drops a triangle with a vertex
 * outside its 4096-pixel window, so parts out of view are not sent at all. */
static f32 dl_far = 60000.0f;                   /* draw distance (game units, view depth) */
static f32 dl_far_prop = 26000.0f;              /* RE4 Lite: shorter for parts under 12000 units (trees, rocks, props) */
static f32 dl_lod_dist = 14000.0f;              /* RE4 Lite: past this view depth (nearest box corner) big static parts use idx_lod */
static int dl_offscreen(const GeHead *e, f32 *depth)
{
    f32 (*m)[4] = posmtx[cur_pnmtx];
    f32 k = 1.0f / (f32)(1 << e->frac);
    /* the far-view list is used by the box's nearest corner: a big part (terrain) spans from under the camera to the
     * horizon, and its centre is far away while its near ground is not */
    f32 dmin = 3.4e38f;
    for (int c = 0; c < 8; c++) {
        f32 x = (c & 1 ? e->bmax[0] : e->bmin[0]) * k, y = (c & 2 ? e->bmax[1] : e->bmin[1]) * k, z = (c & 4 ? e->bmax[2] : e->bmin[2]) * k;
        f32 d = -(m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3]);
        if (d < dmin) dmin = d;
    }
    *depth = dmin;
    if (proj_type != 0 || (gx_dbg & 0x400)) return 0;   /* orthographic (or debug): no test */
    int out[6] = {0};
    for (int c = 0; c < 8; c++) {
        f32 x = (c & 1 ? e->bmax[0] : e->bmin[0]) * k, y = (c & 2 ? e->bmax[1] : e->bmin[1]) * k, z = (c & 4 ? e->bmax[2] : e->bmin[2]) * k;
        f32 vx = m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3];
        f32 vy = m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3];
        f32 vz = m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3];
        f32 cx = proj[0][0] * vx + proj[0][2] * vz, cy = proj[1][1] * vy + proj[1][2] * vz, w = -vz;
        out[0] += cx < -w; out[1] += cx > w; out[2] += cy < -w; out[3] += cy > w;
        out[4] += vz > -1.0f;                       /* behind the camera */
        out[5] += -vz > (e->small ? dl_far_prop : dl_far);
    }
    for (int i = 0; i < 6; i++) if (out[i] == 8) return 1;
    return 0;
}

/* draws a model part's list from its sidecar geometry: 1, or 0 for the general path (counted: st_dlfall) */
static int dl_draw(const u8 *list, u32 nbytes)
{
    if (dl_mode < 0 || nbytes < 8) return 0;
    frame_begin();
    Term tc_, ta;
    u32 tint;
    int use_vtx;
    material(&tc_, &ta, &tint, &use_vtx);
    if (use_vtx && tint != 0xFFFFFFFF) { st_dlfall++; return 0; }
    int textured = tc_.tex || ta.tex;
    const TexGen *tg = &texgen[tev_texcoord];
    f32 (*tm)[4] = 0;
    if (textured) {
        if (tg->src != 4) { st_dlfall++; return 0; }           /* texcoord 0: the one the sidecar has */
        if (tg->mtx >= 30 && tg->mtx < 60) {
            tm = texmtx[(tg->mtx - 30) / 3];
            if (tm[0][1] != 0 || tm[1][0] != 0) { st_dlfall++; return 0; }
        }
    }
    int dyn = dl_mode == 0;
    u32 hh = ((u32)list >> 5) % DL_HASH;
    DlEnt *e = dl_tab[hh];
    for (; e; e = e->next)
        if (e->dl == list && e->nbytes == nbytes && e->k2 == dl_k2 && e->chk == dl_check(list, nbytes)) break;
    if (!e) {
        u32 tb = sceKernelGetSystemTimeLow();
        e = dl_load(list, nbytes);
        gx_t_build += sceKernelGetSystemTimeLow() - tb;
        if (!e) { st_dlfall++; return 0; }
        e->next = dl_tab[hh];
        dl_tab[hh] = e;
    } else st_dlhit++;
    const GeHead *h = e->h;
    if (use_vtx && !h->col) {                   /* cannot happen: no colour array without the model flag */
        if (st_dlcol++ < 4) glue_log("gx: list %p: vertex colours wanted, the entry has none\n", list);
        st_dlfall++;
        return 0;
    }
    int col = use_vtx;                          /* the coloured buffer, or the plain one (constant colour) */
    if (gx_dbg & 0x200) {                       /* debug: each part a flat colour from its key (k1 low bits) */
        static u32 pf, pi;
        if (pf != st_frames) { pf = st_frames; pi = 0; }
        u32 k1 = fnv(list, nbytes, 0x811C9DC5u), i = ++pi;
        u32 c = (i * 37 % 7 + 1) * 32 | ((i / 7 * 53) % 8 + 1) * 28 << 8 | ((i / 56) * 61 % 8 + 1) * 28 << 16;
        tc_.tex = ta.tex = 0; col = 0; tint = 0xFF000000u | c;
        if (st_frames == gx_dbg_frame) glue_log("paint %06x idx %u k1 %08x tris %u dyn %d\n", c, i, k1, h->ni / 3, dyn);
    }
    f32 depth = 0;
    if (!dyn && dl_offscreen(h, &depth)) { st_culled++; st_cull_tris += h->ni / 3; return 1; }
    const u16 *draw_idx = e->idx;
    u32 draw_ni = h->ni;
    if (e->idx_lod && !dyn && depth > dl_lod_dist && proj_type == 0) {
        draw_idx = e->idx_lod; draw_ni = h->ni_lod;
        st_lod_draws++; st_lod_saved += (h->ni - h->ni_lod) / 3;
    }
    /* the game's colours (it lights the colour array at runtime): static parts once, skinned ones every draw below */
    if (col && !dyn && !e->lit) {
        const u8 *ac = arr_base[11];
        int sc = arr_stride[11];
        MVtxC *o = (MVtxC *)e->vb;
        for (u32 i = 0; i < h->nv0; i++) o[i].c = *(const u32 *)(ac + e->cidx[i] * sc);   /* RGBA bytes = GE ABGR */
        for (u32 i = h->nv0; i < h->nv; i++) o[i].c = avg_rgba(o[e->par[(i - h->nv0) * 2]].c, o[e->par[(i - h->nv0) * 2 + 1]].c);
        sceKernelDcacheWritebackRange((void *)e->vb, h->nv * sizeof(MVtxC));
        e->lit = 1;
    }
    /* vertices: static parts draw the entry's buffer, skinned ones a copy with this frame's positions */
    int vs = col ? sizeof(MVtxC) : sizeof(MVtx);
    const void *vbs = col || !h->col ? e->vb : e->vb_plain;
    const void *vb = vbs;
    if (dyn) {
        u32 td = sceKernelGetSystemTimeLow();
        gx_v_dyn += h->nv;
        if (!ge_room(h->nv * vs)) return 1;
        u8 *v = ge_vmem(h->nv * vs);
        ge_bytes += h->nv * vs;
        memcpy(v, vbs, h->nv * vs);
        const u8 *ap = arr_base[9];
        int sp = arr_stride[9];
        const u16 *pi = e->pidx;
        s16 *o = (s16 *)(v + vs - 8);           /* x, y, z, pad at the end of each vertex */
        for (u32 i = 0; i < h->nv0; i++, o = (s16 *)((u8 *)o + vs)) {
            const s16 *ps = (const s16 *)(ap + pi[i] * sp);
            o[0] = ps[0]; o[1] = ps[1]; o[2] = ps[2];
        }
        for (u32 i = h->nv0; i < h->nv; i++, o = (s16 *)((u8 *)o + vs)) {   /* split vertices: the parents' middle */
            const s16 *a = (const s16 *)(v + e->par[(i - h->nv0) * 2] * vs + vs - 8), *b = (const s16 *)(v + e->par[(i - h->nv0) * 2 + 1] * vs + vs - 8);
            o[0] = (s16)((a[0] + b[0]) >> 1); o[1] = (s16)((a[1] + b[1]) >> 1); o[2] = (s16)((a[2] + b[2]) >> 1);
        }
        if (col) {
            const u8 *ac = arr_base[11];
            int sc = arr_stride[11];
            MVtxC *oc = (MVtxC *)v;
            for (u32 i = 0; i < h->nv0; i++) oc[i].c = *(const u32 *)(ac + e->cidx[i] * sc);
            for (u32 i = h->nv0; i < h->nv; i++) oc[i].c = avg_rgba(oc[e->par[(i - h->nv0) * 2]].c, oc[e->par[(i - h->nv0) * 2 + 1]].c);
        }
        ge_vdone(v, h->nv * vs);
        vb = v;
        gx_t_dyn += sceKernelGetSystemTimeLow() - td;
    }
    st_draws++; st_verts += draw_ni;
    apply_state();
    if (gx_dbg & 0x40) { tc_.tex = ta.tex = 0; }   /* debug: model parts untextured */
    const TexObj *t = bind_texture(&tc_, &ta);
    if (t && tm) {
        f32 sx = (f32)t->w / pow2(t->w), sy = (f32)t->h / pow2(t->h);
        tex_scale_offset(tm[0][0] * sx, tm[1][1] * sy, tm[0][3] * sx, tm[1][3] * sy);
    }
    if (!col) sceGuColor(tint);
    /* GU_MODEL: the position matrix, s16 / 2^frac read by the GE as s16 / 32768 */
    {
        f32 (*m)[4] = posmtx[cur_pnmtx];
        f32 k = 32768.0f / (f32)(1 << h->frac);
        ScePspFMatrix4 g;
        g.x.x = m[0][0] * k; g.x.y = m[1][0] * k; g.x.z = m[2][0] * k; g.x.w = 0;
        g.y.x = m[0][1] * k; g.y.y = m[1][1] * k; g.y.z = m[2][1] * k; g.y.w = 0;
        g.z.x = m[0][2] * k; g.z.y = m[1][2] * k; g.z.z = m[2][2] * k; g.z.w = 0;
        g.w.x = m[0][3]; g.w.y = m[1][3]; g.w.z = m[2][3]; g.w.w = 1;
        static ScePspFMatrix4 lastm;
        if (!(model_shadow_ok && model_dirty && !memcmp(&g, &lastm, sizeof g))) {
            sceGuSetMatrix(GU_MODEL, &g);
            lastm = g;
            model_shadow_ok = 1;
        }
        model_dirty = 1;
    }
    int vt = GU_TEXTURE_32BITF | GU_VERTEX_16BIT | GU_INDEX_16BIT | GU_TRANSFORM_3D | (col ? GU_COLOR_8888 : 0);
    sceGuDrawArray(GU_TRIANGLES, vt, draw_ni, draw_idx, vb);
    kick();
    return 1;
}

static void flush(void)
{
    pend = 0;
    if (dl_start) return;
    if (gx_dbg & 0x10) return;                  /* debug: no immediate draws */
    u32 t0 = sceKernelGetSystemTimeLow();
    draw(pend_prim, pend_fmt, pend_n, cap);
    u32 dt = sceKernelGetSystemTimeLow() - t0;
    gx_us += dt; gx_t_imm += dt; gx_n_imm++; gx_v_imm += pend_n;
    re4_gxw = cap;
}

void GXBegin(int type, int fmt, u16 n)
{
    FLUSH();
    if (dl_start) {                             /* recording: the draw command goes into the list as GX has it */
        u8 *p = re4_gxw;
        p[0] = (u8)(type | (fmt & 7)); p[1] = (u8)(n >> 8); p[2] = (u8)n;
        re4_gxw = p + 3;
        return;
    }
    re4_gxw = cap;
    pend = 1; pend_prim = type; pend_fmt = fmt & 7; pend_n = n;
}
void GXEnd(void) { FLUSH(); }

void GXBeginDisplayList(void *list, u32 size) { FLUSH(); dl_start = dl_cur = list; dl_max = size; re4_gxw = list; }
u32 GXEndDisplayList(void)
{
    u8 *e = re4_gxw;
    u32 n = (u32)(e - dl_start);
    while (n & 31) { *e++ = 0; n++; }            /* GX_NOP padding */
    sceKernelDcacheWritebackRange(dl_start, n);
    dl_start = 0;
    re4_gxw = cap;
    (void)dl_cur; (void)dl_max;
    return n;
}

static int dl_warn;
static void call_list(void *list, u32 nbytes);
void GXCallDisplayList(void *list, u32 nbytes)
{
    u32 t0 = sceKernelGetSystemTimeLow();
    call_list(list, nbytes);
    gx_us += sceKernelGetSystemTimeLow() - t0;
}
static void call_list(void *list, u32 nbytes)
{
    FLUSH();
    if (dl_draw(list, nbytes)) { st_dl++; return; }
    st_dl++;
    const u8 *p = list, *end = p + nbytes;
    while (p < end) {
        u8 op = *p++;
        if (op == 0x00 || op == 0x48) continue;
        if (op == 0x08) {                       /* CP register: VCD / VAT (rare in RE4's lists) */
            p += 5;
            continue;
        }
        if (op == 0x10) { u32 w = be32(p); p += 4 + 4 * ((w >> 16) + 1); continue; }
        if (op == 0x20 || op == 0x28 || op == 0x30 || op == 0x38 || op == 0x61) { p += 4; continue; }
        if (op == 0x40) { p += 8; continue; }
        if (op >= 0x80 && op < 0xC0) {
            int n = rd16(p);
            p += 2;
            int used = draw(op & 0xF8, op & 7, n, p);
            if (used <= 0) used = vtx_size(op & 7) * n;
            p += used;
            continue;
        }
        if (!dl_warn++) glue_log("gx: display list %p: unknown command %02x at +%x\n", list, op, (u32)(p - 1 - (const u8 *)list));
        return;
    }
}
