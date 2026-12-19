/* gx.c - GameCube GX on the PSP GE (sceGu), first version: enough to see the game.
 *
 * Vertices: prep.py turns the game's FIFO stores (GXPosition3f32 & co) into appends to a capture buffer in big-endian
 * order, so GXBegin batches and the disc's display lists (GXCallDisplayList) go through one decoder that follows the
 * GX vertex descriptor / attribute formats / arrays. Positions are transformed by the GX position matrix on the CPU;
 * the GE does the projection (the GX one, z remapped). Textures: the GameCube formats (big-endian texels and TLUTs,
 * as the disc has them) are decoded to RGBA8888 once and cached. TEV: the stages are reduced to "texture or not,
 * times raster colour or not, times a constant" (most of RE4's 2D and model stages fit that). Not done: lighting, fog,
 * indirect textures, EFB copies (GXCopyTex), culling. */
#include <zlib.h> /* crc32, adler32: shot_png */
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
#include "frame_stats.h"
#include "framebuffer.h"
#include "me.h"
static u32 gxc_n; /* GX calls per frame (target 0) */
static int imm_pend;
static int fog_ramp_on(void);
static int fog_cut_on(void);
/* a GXBegin batch waits for its vertices (GXEnd is inline: the next GX call draws it) */
static u32 fog_col_now(void);
static void imm_flush(void);
static void imm_report(void);
/* the GE holds the immediate path's state (identity VIEW/MODEL, its texture) */
static int imm_state_ok, imm_tex_ok;
static void imm_forget(void);
/* bumped by every GE depth / fog / blend writer but nr_model_state (its skip test) */
u32 ge_ext_gen;
/* nr.h billboard queue: drawn before immediate draws and at the frame end */
static int nr_bbq_n;
static void nr_bb_flush(void);
/* a native draw follows immediate draws */
static inline void imm_leave(void)
{
    if (imm_state_ok) {
        imm_forget();
    }
}
/* rare paths out of line: hot loops stay small in the 16 KB I-cache (docs/profile.md P1) */
#define NR_COLD __attribute__((cold, noinline))
/* gxcall.txt (native audit): histogram of the game's GX call sites (return addresses), logged every 120 frames */
static int gxcall_on;
static struct {
    u32 ra, n;
} gxcall[512];
static __attribute__((noinline)) void gxcall_hit(u32 ra)
{
    u32 h = (ra >> 2) * 2654435761u >> 23;
    for (int k = 0; k < 512; k++, h = (h + 1) & 511) {
        if (gxcall[h].ra == ra || !gxcall[h].ra) {
            gxcall[h].ra = ra;
            gxcall[h].n++;
            return;
        }
    }
}
#define GXC()                                             \
    do {                                                  \
        if (imm_pend)                                     \
            imm_flush();                                  \
        gxc_n++;                                          \
        if (__builtin_expect(gxcall_on, 0))               \
            gxcall_hit((u32)__builtin_return_address(0)); \
    } while (0)
#include <stdio.h>
#include <math.h>
/* calls per frame (the 'prof calls' line): the kernel entries the glue makes */
static u32 n_wb, n_stall, n_time;
/* gxdbg 0x100 diagnostic: each list / immediate draw run twice, the second time with every glue cache reset (warm
 * instruction cache, cold glue state); hit counters for the glue caches */
/* model-part material cache (dl_draw): hits, misses, self-check mismatches */
static u32 pc_hit, pc_miss, pc_mis;
/* per 120 frames: immediate draw() calls, sceGuDrawArray batches emitted for them */
static u32 n_imm_draw, n_batch;
static u32 hc_mgen, hc_mcmp, hc_mfull, hc_st, hc_tex, hc_imm_same, dd_n1, dd_us1, dd_us2, di_n1, di_us1, di_us2;
/* bytes given to the counted range writebacks (prof calls line) */
static u32 n_wb_bytes;
/* glue.h: > 16 KB = WritebackAll */
#define sceKernelDcacheWritebackRange(p, n) (n_wb++, n_wb_bytes += (n), glue_wb(p, n))
#define sceGeListUpdateStallAddr(q, a) (n_stall++, sceGeListUpdateStallAddr(q, a))
#define sceKernelGetSystemTimeLow() (n_time++, sceKernelGetSystemTimeLow())
/* #define GX_DL_DUMP 900 */    /* debug: the big cached parts of one frame */
/* #define GX_DUMP_FRAME 480 */ /* debug: per-draw log of one frame */

typedef struct {
    u8 r, g, b, a;
} GXColor;
typedef struct {
    s16 r, g, b, a;
} GXColorS10;

#define SCR_W RE4_FB_WIDTH
#define SCR_H RE4_FB_HEIGHT
static u32 sk_packet_bytes, sk_packet_hits, sk_packet_builds, sk_packet_fallback;

/* ------------------------------------------------------------------ state */
static u32 __attribute__((aligned(64))) gelist[2][128 * 1024]; /* commands (vertices: vpool) */
static int cur_list, frame_open, swap_pending, clear_pending = 1, gu_ready;
static int efb_copies; /* copy_make */
/* id_sys.cpp IdShimmerTrans: the copy over the codec's portraits */
int glue_codec_copy;
/* the draw buffer (VRAM offset): sceGuSwapBuffers' return, gu_init's 0 first */
static void *gx_draw_fb;
void occl_pass(void *draw_fb); /* occl.c: occluder depth pass at the list head */
void occl_frame_end(void);
void occl_log(u32 frames);
static u32 clear_rgba = 0xFF000000, clear_z;
static int efb_w = 640, efb_h = 448;

static f32 posmtx[10][3][4];
static int cur_pnmtx;
static u32 box_epoch = 1;
static f32 proj[4][4];
static f32 vp_hw = 240, vp_hh = 136; /* debug (dl_probe): the GE viewport's half size */
static int proj_type;                /* 0 perspective, 1 orthographic */
static f32 vp[6] = {0, 0, 640, 448, 0, 1};
static u32 sc[4] = {0, 0, 640, 448};

static GXColor matc[2] = {{255, 255, 255, 255}, {255, 255, 255, 255}}, ambc[2];
static u8 chan_matsrc[4] = {1, 1, 1, 1}, chan_light[4], chan_ambsrc[4], chan_mask[4], chan_diff[4], chan_attn[4];
/* state generations: bumped (only when a value really changes) by the setters of what material() / apply_state() read,
 * so a draw with unchanged state skips the 340-byte key compare (device: ~35 us a call, the PSP is slow on memcmp) */
static u32 mat_gen = 1, st_gen = 1;
/* equal? n bytes, both 4-aligned, n a multiple of 4: newlib's memcmp goes byte by byte on the PSP (dev_176: 0.8 % of
 * the game thread) */
static inline int eqw(const void *a, const void *b, u32 n)
{
    const u32 *x = (const u32 *)a, *y = (const u32 *)b;
    for (n >>= 2; n; n--) {
        if (*x++ != *y++) {
            return 0;
        }
    }
    return 1;
}
#define SETM(lv, val)              \
    do {                           \
        __typeof__(lv) v_ = (val); \
        if ((lv) != v_) {          \
            (lv) = v_;             \
            mat_gen++;             \
        }                          \
    } while (0)
#define SETS(lv, val)              \
    do {                           \
        __typeof__(lv) v_ = (val); \
        if ((lv) != v_) {          \
            (lv) = v_;             \
            st_gen++;              \
        }                          \
    } while (0)
static inline void setm_col(GXColor *d, GXColor c)
{
    if (d->r != c.r || d->g != c.g || d->b != c.b || d->a != c.a) {
        *d = c;
        mat_gen++;
    }
}

/* conv.py tex_stamp: TPL image header words 0x14..0x1F = stamp, key, GE descriptor */
#define TEX_STAMP 0x58455447u
/* fits GXTexObj (0x20); key / desc: the converter's stamp (conv.py tpl, gx_tex.h TEX_STAMP), 0 = none */
typedef struct {
    const u8 *img;
    u16 w, h;
    u8 fmt, ws, wt, ci, lv;
    u32 tlut, key, desc;
} TexObj;
typedef struct {
    const u8 *lut;
    u8 fmt;
    u16 n;
} TlutObj; /* fits GXTlutObj (0x0C) */
static TlutObj tluts[32];

static int blend_type, blend_src = 4, blend_dst = 5, blend_op;
static int ac_comp0 = 7, ac_ref0, ac_op, ac_comp1 = 7, ac_ref1;
static int z_en = 1, z_func = 3, z_upd = 1;
static int col_upd = 1, alp_upd;

static void (*drawsync_cb)(u16);
static u16 drawsync_token;
static int drawsync_pending;

/* ------------------------------------------------------------------ frame */
static u32 ge_bytes, gx_us, gx_wait_us;
u32 re4_sk_us, re4_sk_n; /* CalcSk1_x time (func_patches.py) */
static u32 tex_tick;
static u32 dls_us[10];
static u32 ims_us[8]; /* immediate draw() section times (the 'prof imm' line) */
#ifndef GX_SECT_PROF
/* 1: the 'prof dl' / 'prof imm' section timers (~3000 syscalls per frame) */
#define GX_SECT_PROF 0
#endif
#if GX_SECT_PROF
#define IMS(i)                                \
    do {                                      \
        u32 n_ = sceKernelGetSystemTimeLow(); \
        ims_us[i] += n_ - ims_last;           \
        ims_last = n_;                        \
    } while (0)
#else
#define IMS(i) \
    do {       \
    } while (0)
#endif /* dl_draw section times (profiling: the 'prof dl' line) */
/* Part setup classes (README R1/R2 v1): commonModelTrans (decomp trans.cpp re4PartFill) classifies a model part as
 * plain / alpha texture, with or without global illumination, by colour scale. The first part of a class runs the
 * game's shaderSetup with recording on; the mirror state it leaves (TEV stages, texgens, texture loads by role, alpha
 * compare) is kept as the class snapshot. Later parts of the class copy the snapshot (glue_part_fill) instead of ~15 GX
 * setter calls. gx.c sets fp_guard (build flag) to compare every replay with the real shaderSetup. */
struct DlEnt;
extern int glue_tm_on;
static int ge_diff_bad;
static int wire_on;    /* wire.txt: wireframe (GEDRAWC) */
static int osd_on = 1; /* on-screen stats (osd_draw); noosd.txt: off */
int glue_mesh_level = 2;
/* T4 palettes found without levels: VRAM full / none offline (cumulative) */
static u32 vt_copies, vt_bytes, vt_hits, vt_head, vt_full, t4_nomip_vram, t4_nomip_none;
/* 8888: texture arena 200 KB smaller than with 5650 (peak ~1075 of 1544 KB), geometry 1320 KB (village needs 1266; 1120
 * spilled to RAM: +1 ms CPU, dev_fb32) */
#define VT_EXTRA \
    (384u * 1024u + (RE4_FB_BPP - 2u) * 2u * RE4_FB_STRIDE * RE4_FB_HEIGHT - (RE4_FB_BPP - 2u) * 100u * 1024u)
/* 4 MB eDRAM: texture arena growth past 2 MB (gu_init). was 1 MB; the village used
    1075 of 2064 KB resident while geometry (1 MB) overflowed to main RAM: geometry now 1664 KB */
static u32 vt_size = 0x200000u - RE4_FB_END; /* texture arena bytes from RE4_FB_END */
/* EFB colour copies (GXCopyTex): one 240 x 136 5650 target (half the PSP screen, as the GameCube's
 * copies are half its 640 x 448 EFB), stride 256, 68 KB taken from the texture arena's end */
#define CP_W 240
#define CP_H 136
#define CP_STRIDE 256
#define CP_BYTES 0x12000u
/* VRAM offset of the target; 0: no copies (VRAM textures off) */
static u32 cp_off;
/* the immediate path's VRAM ring (vram_imm) */ /* VRAM texture cache (vram_tex) */
static u32 vi_copies, vi_miss;
static u32 vg_head, vg_capacity, vg_base = 0x200000u;
/* tex_probe (texprobe.txt, TEMP): every texture reads VRAM garbage: bounds the texel traffic */
static int vram_on = 1, tex_probe;
/* mipf_on (default on, nomipf.txt = off): mip filter for textures with levels; bound_mf: T4 levels always take it */
static int mip_on, mipf_on, bound_mf;
/* room change: the VRAM textures and native fragments are dropped at the next synced swap */
static int mb_flush_req;
static u32 bone_used;
/* fpguard.txt next to the EBOOT: every replay is checked against the real shaderSetup */
int glue_fp_guard;
static int fp_off; /* nofast.txt: the game's setup for every part (A/B) */
/* world light positions rounded to 1/8 (noround.txt turns it off, test) */
static int light_round = 1;
extern f32 glue_dl_far, glue_dl_far_prop;
static f32 dl_lod_dist;
/* fog_ramp (fogramp.txt): fog fitted to end at the cull distance (fog_fit); off: it also fogs the sky dome solid */
/* ge_busy (gebusy.txt): no kicks before the frame end, so ge wait = the GE's busy time (combines with any probe) */ /* gecycle.txt: GE cost probe, mode per 120-frame log window: 0 normal 1 no skinned draws 2 no static draws 3 no immediate draws 4 no draws 5 GE kicked after every draw (mesh blocks follow 1/2/4), 7 (fixed only) static blocks drawn with a 1-pixel scissor (vertex fetch + transform, no fill), 6 (fixed) static blocks at half viewport scale (1/4 pixels), 8 (fixed) DXT1 textures sampled as swizzled T4 (format probe), 9 (fixed) no kicks before the frame end (ge wait = GE busy time). gecycle.txt with one digit: that mode for the whole run */
static int ge_cycle, gem, ge_fixed, ge_busy, ge_sync_probe, fdelay_us, fog_ramp;
/* st_tris: lists n/3, fans n-2; strip draws add their list's count themselves (the strip's degenerate joins are not
 * triangles). wire.txt: everything but the immediate draws (HUD, text) as line strips through the same indices */
#define GEDRAWC(c_, p_, v_, n_, i_, b_)                                                                            \
    do {                                                                                                           \
        if (gem != 4 && gem != (c_)) {                                                                             \
            gsig_kind((c_) == 3 ? 4 : (c_) == 1 ? 3 : 5);                                                          \
            sceGuDrawArray(wire_on && (c_) != 3 && (p_) <= GU_TRIANGLE_FAN && (p_) >= GU_TRIANGLES ? GU_LINE_STRIP \
                                                                                                   : (p_),         \
                           v_, n_, i_, b_);                                                                        \
            u32 tn_ = (p_) == GU_TRIANGLES ? (n_) / 3 : (p_) == GU_TRIANGLE_FAN ? (n_) - 2 : 0;                    \
            st_tris += tn_;                                                                                        \
            st_tk[c_] += tn_;                                                                                      \
            st_bk[c_] += (u32)(n_) * ge_fetch_bytes(v_);                                                           \
        }                                                                                                          \
    } while (0) /* probe: c_ 1 skinned, 2 static, 3 immediate */
#define GEDRAW(...) GEDRAWC(2, __VA_ARGS__)
/* gecycle 6: 1 pixel, no fill (GE split probe); 3: 6 + 7 */
#define sceGuScissor(a_, b_, c_, d_)                                           \
    sceGuScissor(a_, b_, (gem == 6 || gem == 3) && ge_fixed ? (a_) + 1 : (c_), \
                 (gem == 6 || gem == 3) && ge_fixed ? (b_) + 1 : (d_))
/* enemyoff.txt (hex), docs/devlog.md: bit0 = no Ganado cap (old path), bit1 = test: kill a Ganado every 5 s */
u32 re4_enemyoff;
/* trans.cpp Render: this room and moment may use the W1 cut */
int re4_w1_on;
/* W1 draw distance with fog (worldoff.txt second number, game units = mm) */
f32 re4_w1_far = 18000.0f;
/* worldoff.txt (hex): world-render lever items off, bit per item (W0 1, W1 2, W2 4, W3 8; docs/devlog.md) */
u32 re4_worldoff;
u32 re4_r2off =
    0x91; /* r2off.txt (hex): round-2 speedups turned off, bit per item (docs/perf-steps.md round 2; A/B control =
           * ffffffff). Default 0x91: lights cap 4 (1), ChannelCol cache (0x10) and cloth one-sqrt (0x80) measured no
           * gain on the device (leave-one-out: -0.01, -0.02, -0.03 ms), so they stay off */
/* kernoff.txt (hex): kernel-time cuts off, bit per item, set = old path (docs/devlog.md) */
u32 re4_kernoff;
/* baked room colours: this cut's PS2 colour factor / the one baked in (light.cpp setEnv, ps2body PS2_FACTOR; 0 = old
 * data) */
f32 re4_bake_l;
u32 re4_staticoff;       /* staticoff.txt (hex): the code-read items off, bit per item, set = old path (README):
                          * 1 light registers kept between draws (L1), 2 matrix words written inline (M1),
                          * 4 IK pre-pass over the IK chains only (motion.cpp / model.cpp, P1),
                          * 8 no T8 reset between a DXT and a CLUT texture (ge_tex_mode). */
u32 re4_smalloff = 0x69; /* smalloff.txt (hex): small speedups turned off, bit per item, set = old path
                          * (docs/devlog.md). Default 0x69: P1 (+0.16 ms) and P4 (+0.07 ms) measured no gain on the
                          * device, K1 not built: 1 P1 cloth 15 Hz, 2 unused, 4 P2 music on the ME, 8 P4 enemy areas 15
                          * Hz, 0x10 P5 no occl box, 0x20 K1 fibers (off by default), 0x40 P4 area link lookup table */
/* ltabv.txt: light.cpp setModel2 checks its per-frame table against the full scan (log: ltab) */
int glue_ltab_verify;
/* nobake.txt: the game's per-model lights instead of ps2body.bake_cut's */
int glue_baked_off;
/* litfast.txt: lights_select_nat for native lights (device: 0.17 ms a frame SLOWER than the general path, so off) */
static int light_slow = 1;
/* world-space lighting (VIEW = camera, WORLD = model); nolight.txt next to the EBOOT turns it off (A/B) */
static int world_light = 1;
/* GU_VIEW holds the identity (1) or a split model's camera (0) */
static int ge_view_id = 1;
/* ge_lit_set calls / the ones that wrote the GE light registers */
static u32 ge_lit_calls, ge_lit_sent;
/* GE light slots sent as point / spot vs as directional (lit_bound) */
static u32 ge_l_point, ge_l_dir;
/* a point light far from the draw's bounding sphere (radius / distance under lit_dir_thr) goes to the GE as a
 * directional light (the direction and the distance falloff at the sphere's centre): a GE point light costs ~60 ns per
 * vertex, a directional one next to nothing (port/devtest/gebench, PSP-2000). lit_r < 0: no bound (the next ge_lit_set
 * lights by points). */
static f32 nr_far_pin; /* farscale.txt (nr.h nr_budget_frame) */
/* point only with the light inside the bound (r40b / r307 door: a lamp 0.5 m in front lit all of it as its centre,
 * white frame): 1e9 = every non-spot light directional */
static f32 lit_dir_thr = 1.0f, lit_c[3], lit_r = -1.0f;
/* GE skinned entries expanded again for a CPU draw / bytes the compact entries save */
static u32 sk_reload, sk_compact_saved;
/* bone matrices sent / skipped (the GE slot already holds that palette matrix this frame) */
static u32 sk_bone_up, sk_bone_skip;
#ifndef GX_SK_PROF
/* 1: the GE skinning timers in the 'prof skin' line (~1500 timer syscalls per frame on the device) */
#define GX_SK_PROF 0
#endif
#if GX_SK_PROF
#define SKT(x) x
#else
#define SKT(x)
#endif
/* us: whole dl_draw of GE skinned parts / up to the draw / sk_draw / the bone matrices in it */
static u32 sk_t_total, sk_t_pre, sk_t_draw, sk_t_bone;
/* GE skinning (dl_draw): parts drawn, batches (sceGuDrawArray calls), dyn parts that could not (vertex colours / no
 * skin data) */
static u32 sk_parts, sk_batches, sk_fall;
static u32 gx_t_dyn, gx_t_build, gx_t_imm, gx_n_imm, gx_v_imm, gx_v_dyn; /* gx_us split (profiling) */
static u32 tc_bytes;
static int stats_bad;
/* bytes the GE reads per GEDRAWC kind (vertex per index, no vertex cache, + index), blocks (0), per 120 frames */
static u32 st_bk[4];
/* bytes one vertex fetch reads: GE vertex size + index size */
static inline u32 ge_fetch_bytes(u32 vt)
{
    static const u8 tcs[4] = {0, 1, 2, 4}, co[8] = {0, 0, 0, 0, 2, 2, 2, 4}, nr[4] = {0, 1, 2, 4}, wt[4] = {0, 1, 2, 4};
    /* GE vertex order: weights, texcoord (x2), colour, normal (x3), position (x3); each aligned to its component size
     */
    u32 cs[5] = {wt[vt >> 9 & 3], tcs[vt & 3], co[vt >> 2 & 7], nr[vt >> 5 & 3], nr[vt >> 7 & 3]};
    u32 cn[5] = {(vt >> 14 & 7) + 1, 2, 1, 3, 3}, off = 0, al = 1;
    for (int i = 0; i < 5; i++) {
        if (cs[i]) {
            off = (off + cs[i] - 1) / cs[i] * cs[i] + cs[i] * cn[i];
            if (cs[i] > al) {
                al = cs[i];
            }
        }
    }
    off = (off + al - 1) / al * al;
    return off + ((vt >> 11 & 3) == 1 ? 1 : (vt >> 11 & 3) == 2 ? 2 : 0);
}
/* triangles per GEDRAWC kind (1 skinned, 2 static, 3 immediate) and mesh blocks (0), per 120 frames */
static u32 st_tk[4];
/* osd_*: OSD tri breakdown (12-06 device OSD 178k vs nr 32k) */ /* triangles sent to the GE (strips: n - 2), for the
                                                                    on-screen stats (osd_draw) */
static u32 st_tris, osd_me_tris, osd_nr_tris;
/* st_texhash: texture keys hashed (unstamped TexObj, gx_tex.h tex_hash); st_dlhash: list keys hashed (unstamped data,
 * gx_dl.h dl_key) */
static u32 st_clipped, st_draws, st_verts, st_tex, st_dl, st_frames, st_dlhit, st_dlfall, st_culled, st_cull_tris,
    st_lod_draws, st_lod_saved, st_dlmiss, st_dlload, st_dlhash, st_texhash;
static int proj_dirty = 1, vp_dirty = 1;
/* apply_state: this / the last frame had the gameplay letterbox */
static int band_now, band_prev;
/* RE4 Lite: the smallest near plane in gameplay frames (apply_state). One value for all draws: the depth mapping must
 * match */
static f32 dl_near_min = 400.0f;
/* characters nearer than dl_near_min (a cramped camera: Leon's head cut open in r30b / r307). In a frame with one
 * (near_on, decided by the frame before) the world's depth takes 0..NEAR_X (same curve, its near clip stays
 * dl_near_min) and NEAR_X..65535 is for what lies between the game's near plane and dl_near_min: nr_draw draws a close
 * model a second time (near_draw) with that projection, MINZ = NEAR_X drops its pixels beyond dl_near_min. (One finer
 * depth curve for all, near 100: r307's coplanar wall layers speckled on the device.) nearoff.txt: off */
#define NEAR_X 57344
#define NEAR_Z 100.0f /* the game's ZNEAR */
static int near_on, near_want, near_draw, near_off = -1;
static u32 st_near_frames, st_near_draws;
/* depth range on the GE: 0 full, 1 world 0..NEAR_X, 2 the close part */
static int ge_zmode;
static int model_dirty;
static u32 dl_mem;
/* was 5 MB; the sidecars carry normals now (+33%), the village needs ~6.4 MB. The C heap is a fixed 8 MB block, so this
 * costs no partition memory */
#define DL_BUDGET (11u << 20)
static void dl_free_all(void);
static int dl_flush;
static void vram_tex_reset(void);
/* gameDoordemo: the old room's entries would fill the 8 MB C heap; blocks and VRAM textures go too (an address can hold
 * new data) */
void glue_gx_room_change(void)
{
    dl_flush = 1;
    mb_flush_req = 1;
}
/* shadows of what the GE was last sent (apply_state, bind_texture, dl_draw's model matrix): a draw sends only what
 * changed. Invalid (0) at a frame's start and after a list restart. */
static int st_shadow_ok, tex_shadow_ok, model_shadow_ok, texsc_shadow_ok;
static int gx_state_groups;
static u32 gx_state_groups_frame = ~0u;
#ifdef RE4_SCRATCH_CONCAT
static u32 gx_scratch_concat_frame = ~0u;
#endif
static int st_cull_dirty, st_alpha_dirty;
/* apply_state left the alpha test on (nr fragments change it)*/
static int st_at_on;
/* GE kicks: in GU_DIRECT mode libpspgu calls sceGeListUpdateStallAddr after every draw (~1000 kernel calls a frame,
 * and in PPSSPP the GE runs inside each). While a frame is built the library's object depth is held above zero (it then
 * skips the call) and the stall address moves every KICK_EVERY draws instead, after a cache write-back of the new
 * commands: the GE still works while the CPU builds the frame. */
extern int gu_object_stack_depth;
extern int ge_list_executed[];
extern struct {
    u32 *start, *current;
    int parent;
} *gu_list;
/* libgu's sceGuGetMemory moves the stall address past its block at once, also while the kicks are held. It let the GE
 * run into unfinished ME sublists, commands still in the cache and vertices not written yet; the next kick then moved
 * the stall BACK behind the GE, which ran on past it (r102 console freeze, gestep trace; the filter and the screen
 * copies call it). Same block and JUMP, no stall update: the next kick releases it. */
void *list_mem(int size)
{
    u32 *p = gu_list->current, *q = p + 2 + ((size + 3) >> 2);
    p[0] = 0x10000000u | (((u32)q >> 8) & 0xF0000u);
    p[1] = 0x08000000u | ((u32)q & 0xFFFFFFu);
    gu_list->current = q;
    return p + 2;
}
#define sceGuGetMemory list_mem
/* sceGuEnable/Disable with a constant state: the one GE word inline. libgu's are 1 KB jump-table functions called
 * ~100 times a frame from the render pass (I-cache). Its gu_states bitmask is not kept: nothing here reads it
 * (sceGuGetStatus). Scissor (2) and fragment 2x (21) write more than one word: still libgu. Register numbers decoded
 * from libgu's jump table. */
static const u8 ge_onoff_reg[22] = {0x22, 0x23, 0,    0x24, 0x21, 0x1D, 0x20, 0x1F, 0x1C, 0x1E, 0x17,
                                    0x18, 0x19, 0x1A, 0x1B, 0x25, 0x26, 0x27, 0x28, 0x51, 0x38, 0};
#define GE_ONOFF(s, on, fn)                                            \
    do {                                                               \
        if (__builtin_constant_p(s) && (s) < 22 && ge_onoff_reg[(s)])  \
            *gu_list->current++ = (u32)ge_onoff_reg[(s)] << 24 | (on); \
        else                                                           \
            (fn)(s);                                                   \
    } while (0)
#define sceGuEnable(s) GE_ONOFF(s, 1, sceGuEnable)
#define sceGuDisable(s) GE_ONOFF(s, 0, sceGuDisable)
/* The first draw always kicks. Submission A/Bs can vary the following batches. */
static int kick_every = 6;
/* immtime.txt: the imm: line's us (off by default, ~330 timer syscalls a frame) */
static int imm_timing;
static int gx_view_epoch_mode = 1, gx_light_recip;
static int gx_cpu_baseline;
static u32 gx_perf_combo_frame = ~0u;
static unsigned gx_perf_combo_me = 1;
int glue_scope_profile;
int glue_pose_nonuniform = 1;
u32 glue_pose_nonuniform_checks, glue_pose_nonuniform_bad;
int glue_rot_vfpu = 1;
u32 glue_rot_vfpu_checks, glue_rot_vfpu_bad;
static u32 gx_rot_vfpu_frame = ~0u;
static int gx_rot_vfpu_mode;
static u32 gx_pose_nonuniform_frame = ~0u;
static int gx_pose_nonuniform_mode;
int glue_sat_reuse;
int glue_sat_cache;
int glue_at_body_batch;
int glue_at_vfpu; /* atvfpu.txt: 1 selects the PSP collision VFPU candidate, 2 compares and returns scalar */
int glue_hokan_scale_only;
u32 glue_hokan_skipped;
static int light_per_part; /* lightpart.txt: light selection per part box */
int glue_pose_skip = 1;    // PS2 off-screen pose skip (motion.cpp); noposeskip.txt turns it off
int glue_motion_hermite;   // HermiteInterpolation format-5 compact-key A/B; hermite.txt enables it
u32 glue_pose_skipped, glue_pose_full, glue_pose_stale_drawn, glue_pose_late;
int glue_hokan_verify;
int glue_pose_fused;
u32 glue_pose_fused_frame, glue_pose_fused_count;
u32 glue_hokan_hash = 2166136261u, glue_hokan_poses;
static int kick_hold, kick_n;
static u32 *kick_last;
/* per-frame vertices (immediate draws, skinned parts): a pool per GE list instead of sceGuGetMemory (which kicks the
 * GE in GU_DIRECT mode); written back from the cache at each kick, before the GE may read them */
#define VPOOL (384 * 1024)
static u8 __attribute__((aligned(64))) vpool[2][VPOOL];
/* vp_peak: largest CPU use per 120 frames (VP_CAP = VPOOL - ME_ARENA) */
static u32 vp_used, vp_wb, vp_peak;
#define VP_CAP (VPOOL - ME_ARENA) /* the tail of each pool is the ME's output arena (me.h) */
u8 *gx_vpool_tail(int list) { return vpool[list] + VP_CAP; }
static void *ge_vmem(u32 n)
{
    n = (n + 15) & ~15u;
    if (vp_used + n <= VP_CAP) {
        void *p = vpool[cur_list] + vp_used;
        vp_used += n;
        return p;
    }
    static int warned;
    if (!warned++) {
        glue_log("gx: vertex pool full (%u bytes), using the GE list\n", vp_used);
    }
    return sceGuGetMemory(n); /* pool full: in the list (ge_vdone writes it back) */
}
/* after filling vertices from ge_vmem: list memory is written back now, the pool at the next kick */
static void ge_vdone(void *p, u32 n)
{
    if ((u8 *)p < vpool[0] || (u8 *)p >= vpool[2]) {
        sceKernelDcacheWritebackRange(p, n);
    }
}
static void vpool_writeback(void)
{
    if (vp_used > vp_wb) {
        sceKernelDcacheWritebackRange(vpool[cur_list] + vp_wb, vp_used - vp_wb);
    }
    vp_wb = vp_used;
}
static int cached_list;
/* cached command writer from frame 0 (device: RENDER SETUP -0.25 ms, 7.5k uncached stores a frame gone); cachedlist.txt
 * sets the frame */
static u32 cached_list_frame = 0;
static u8 *list_wb;
static void list_writeback(void)
{
    u8 *end = (u8 *)gu_list->current;
    if (cached_list && end > list_wb) {
        sceKernelDcacheWritebackRange(list_wb, end - list_wb);
    }
    list_wb = end;
}
static void kick_begin(void)
{
    if (vp_used > vp_peak) {
        vp_peak = vp_used;
    }
    vp_used = vp_wb = 0;
    gu_object_stack_depth++;
    kick_hold = 1;
    kick_n = kick_every - 1;
    cached_list = st_frames >= cached_list_frame;
    if (cached_list) {
        /* sceGuStart emits its prologue uncached. Discard clean aliases left from
         * this buffer's previous use before switching the writer to cached RAM. */
        u32 *start = (u32 *)((u32)gu_list->start & ~0x40000000u);
        u32 *cur = (u32 *)((u32)gu_list->current & ~0x40000000u);
        sceKernelDcacheInvalidateRange(start, (cur - start) * 4 + 64);
        gu_list->start = start;
        gu_list->current = cur;
    }
    list_wb = (u8 *)gu_list->current;
    kick_last = gu_list->current;
    me_list_begin(cur_list);
}
static void kick_end(void)
{
    if (nr_bbq_n) {
        nr_bb_flush();
    }
    if (kick_hold) {
        me_drain(); /* ME sublists complete before the GE may pass their CALLs */
        st_tris += me_st_tris;
        osd_me_tris += me_st_tris;
        me_st_tris = 0;
        list_writeback();
        if (cached_list) {
            /* Finish emits FINISH/END and publishes immediately: return to the
             * uncached writer only after all preceding commands are visible. */
            gu_list->start = (u32 *)((u32)gu_list->start | 0x40000000u);
            gu_list->current = (u32 *)((u32)gu_list->current | 0x40000000u);
        }
        gu_object_stack_depth--;
        kick_hold = 0;
    }
}
/* gestep.txt (r102 console freeze): from pad read N ("N" in the file) for 12 reads every draw goes to the GE alone;
 * its commands are logged before it starts and the GE must reach the stall address before the next. Needs logsync.txt.
 */
/* "N t": one line per kick / phase with the GE's own position instead, no waits (the timing stays close) */
static int gs_from = -1, gs_trace;
static void gs_line(const char *w, const void *to)
{
    const volatile u32 *glue_ge_hw(void), *h = glue_ge_hw();
    extern u32 pad_reads;
    glue_log("gt: %u %s to %08x last %08x | GE pc %08x stall %08x ctrl %08x\n", pad_reads, w, (unsigned)to,
             (unsigned)kick_last, h ? (unsigned)h[0] : 0, h ? (unsigned)h[1] : 0, h ? (unsigned)h[4] : 0);
}
static void gs_words(const char *w, const u32 *a, const u32 *b)
{
    char l[128];
    for (; a < b; a += 8) {
        int o = snprintf(l, sizeof l, "gs%s %08x:", w, (unsigned)a);
        for (int i = 0; i < 8 && a + i < b; i++) {
            o += snprintf(l + o, sizeof l - o, " %08x", (unsigned)a[i]);
        }
        glue_log("%s\n", l);
    }
}
static int gs_armed(void)
{
    extern u32 pad_reads;
    if (gs_from < 0) {
        SceUID f = glue_switch_open("gestep.txt");
        gs_from = 0;
        if (f >= 0) {
            char v[12] = {0};
            sceIoRead(f, v, sizeof v - 1);
            sceIoClose(f);
            gs_from = atoi(v);
            gs_trace = strchr(v, 't') != 0;
            glue_log("gx: gestep from pad read %d\n", gs_from);
        }
    }
    return gs_from && pad_reads >= (u32)gs_from && pad_reads < (u32)gs_from + 12;
}
static void gs_before(const u32 *cur)
{
    extern u32 pad_reads;
    static u32 seen[512];
    static int nseen;
    const u32 *a = (const u32 *)((u32)kick_last & ~0x40000000u), *b = (const u32 *)((u32)cur & ~0x40000000u);
    glue_log("gs: pad %u phase %u kick %08x..%08x%s\n", pad_reads, *(volatile unsigned *)0x00013FFCu, (unsigned)a,
             (unsigned)b, b < a ? " BACKWARD" : "");
    gs_words("", a, b);
    u32 base = 0;
    for (; a < b; a++) {
        if (*a >> 24 == 0x10) {
            base = (*a << 8) & 0x0F000000u;
        }
        if (*a >> 24 != 0x0A) {
            continue;
        }
        const u32 *c = (const u32 *)(0x40000000u | base | (*a & 0xFFFFFFu)), *e = c;
        int k;
        for (k = 0; k < nseen && seen[k] != (u32)c; k++) {
        }
        if (k < nseen) {
            continue;
        }
        if (nseen < 512) {
            seen[nseen++] = (u32)c;
        }
        while (e < c + 512 && *e >> 24 != 0x0B) {
            e++;
        }
        gs_words("c", c, e + 1);
    }
    /* sublists inside sublists (bone palettes, rebuilt every frame): only the broken ones are logged */
    a = (const u32 *)((u32)kick_last & ~0x40000000u);
    base = 0;
    for (; a < b; a++) {
        if (*a >> 24 == 0x10) {
            base = (*a << 8) & 0x0F000000u;
        }
        if (*a >> 24 != 0x0A) {
            continue;
        }
        const u32 *c = (const u32 *)(0x40000000u | base | (*a & 0xFFFFFFu));
        u32 b2 = base;
        for (int i = 0; i < 512 && c[i] >> 24 != 0x0B; i++) {
            if (c[i] >> 24 == 0x10) {
                b2 = (c[i] << 8) & 0x0F000000u;
            }
            if (c[i] >> 24 != 0x0A) {
                continue;
            }
            u32 t = b2 | (c[i] & 0xFFFFFFu);
            if (t < 0x08800000u || t >= 0x0C000000u) {
                glue_log("gs: nested CALL to %08x from %08x\n", (unsigned)t, (unsigned)&c[i]);
                continue;
            }
            const u32 *n = (const u32 *)(0x40000000u | t);
            int j, bad = 0;
            for (j = 0; j < 512 && n[j] >> 24 != 0x0B; j++) {
                if (n[j] >> 24 >= 0x2A && n[j] >> 24 <= 0x41 && (n[j] >> 15 & 0xFF) == 0xFF) {
                    bad = 1;
                }
            }
            if (bad || j == 512) {
                gs_words("bad", n, n + (j < 64 ? j + 1 : 64));
            }
        }
    }
}
static void gs_after(void)
{
    u32 t0 = sceKernelGetSystemTimeLow();
    int st;
    while ((st = sceGeListSync(ge_list_executed[0], 1)) == 2 && sceKernelGetSystemTimeLow() - t0 < 500000) {
        sceKernelDelayThread(100);
    }
    glue_log("gs: state %d after %u us\n", st, (unsigned)(sceKernelGetSystemTimeLow() - t0));
}
static void kick(void)
{
    int gs = gs_armed() && !gs_trace;
    /* gecycle 9: the GE starts at the frame end, so ge wait = its busy time */
    if (!kick_hold || ge_busy || (gem == 9 && ge_fixed) || (++kick_n < (gem == 5 ? 1 : kick_every) && !gs)) {
        return;
    }
    kick_n = 0;
    u32 *cur = gu_list->current;
    vpool_writeback();
    list_writeback();
    cur = me_stall_limit(cur); /* not past the first unfinished ME job's CALL */
    if (gs_armed()) {
        if (gs_trace) {
            gs_line("kick", cur);
        } else {
            gs_before(cur);
        }
    }
    kick_last = cur;
    sceGeListUpdateStallAddr(ge_list_executed[0], cur);
    if (gs_armed() && !gs_trace) {
        gs_after();
    }
}
/* r3b: Render() emits the frame at the loop start, but the list closes only at Render_done after the move
 * phase; draws after the last kick (and past an ME job unfinished at that kick) reached the GE only at the close, so
 * the next frame's first draw waited for that tail (device r103: tail 6.3 ms, swap wait 6.2 ms). glue_prof_mark hands
 * the GE everything emitted so far at each phase mark (non-blocking). r2off 0x2000000: off. */
static void kick_flush(void)
{
    if (!frame_open || !kick_hold || ge_busy || (gem == 9 && ge_fixed) || (re4_r2off & 0x2000000)) {
        return;
    }
    u32 *cur = me_stall_limit(gu_list->current);
    if (cur == kick_last) {
        return;
    }
    vpool_writeback();
    list_writeback();
    if (gs_armed()) {
        if (gs_trace) {
            gs_line("kick", cur);
        } else {
            gs_before(cur);
        }
    }
    kick_last = cur;
    sceGeListUpdateStallAddr(ge_list_executed[0], cur);
    if (gs_armed() && !gs_trace) {
        gs_after();
    }
}
static int ge_lit_on, ge_nl, ge_2x;
static void ge_lit_off(void);
/* the GE list id last started in each buffer (device GE hang: a third list per presented frame reused a buffer
 * the GE was still running; frame_begin syncs only when a present came between) */
static int list_qid[2] = {-1, -1};
static u32 list_reuse_waits;
/* hang dump (thread.c, device GE hang): where the GE list stands. List state 3 = stalled at the stall address. */
void glue_ge_hang_dump(void)
{
    int ls = sceGeListSync(ge_list_executed[0], 1), ds = sceGeDrawSync(1);
    glue_log("hang: buffer lists %d state %d, %d state %d, reuse waits %u\n", list_qid[0],
             list_qid[0] >= 0 ? sceGeListSync(list_qid[0], 1) : -1, list_qid[1],
             list_qid[1] >= 0 ? sceGeListSync(list_qid[1], 1) : -1, list_reuse_waits);
    glue_log("hang: ge list %d state %d drawsync %d | depth %d hold %d frame_open %d cur_list %d | start %p current %p "
             "kick_last %p gelist %p %p | me stall %p\n",
             ge_list_executed[0], ls, ds, gu_object_stack_depth, kick_hold, frame_open, cur_list, gu_list->start,
             gu_list->current, kick_last, gelist[0], gelist[1], me_stall_limit(gu_list->current));
    /* where the GE itself stands and its registers (codec / map hang) */
    static int full;
    if (full) {
        return;
    }
    full = 1;
    const volatile u32 *glue_ge_hw(void), *h = glue_ge_hw();
    if (h) {
        glue_log("hang: GE pc %08x stall %08x ret %08x %08x ctrl %08x\n", h[0], h[1], h[2], h[3], h[4]);
    }
    PspGeStack sk;
    int nsk = sceGeGetStack(-1, 0);
    for (int i = 0; i < nsk && i < 8; i++) {
        if (sceGeGetStack(i, &sk) >= 0) {
            glue_log("hang: GE call %d of %d: %08x %08x %08x %08x %08x %08x %08x %08x\n", i, nsk, sk.stack[0],
                     sk.stack[1], sk.stack[2], sk.stack[3], sk.stack[4], sk.stack[5], sk.stack[6], sk.stack[7]);
        }
    }
    for (int i = 0; i < 256; i += 8) {
        glue_log("hang: GE reg %02x: %08x %08x %08x %08x %08x %08x %08x %08x\n", i, sceGeGetCmd(i), sceGeGetCmd(i + 1),
                 sceGeGetCmd(i + 2), sceGeGetCmd(i + 3), sceGeGetCmd(i + 4), sceGeGetCmd(i + 5), sceGeGetCmd(i + 6),
                 sceGeGetCmd(i + 7));
    }
}

/* on the PSP (not PPSSPP) a CLUT loaded after a DXT texture was bound is sampled as entry (index | 2) by the
 * next T4 / T8 draws: the codec glow band. Reloading the CLUT does not clear it, binds of other formats (5650) in
 * between do not either; a T8 texture set (mode, image, flush, sync) before the CLUT load does (device runs cb_t8mode,
 * README). ge_clut_pre runs before every CLUT load. staticoff 8: off (old path). */
static int ge_tex_dxt;
/* (defined below) the CLUT the GE holds; a DXT bind makes the next CLUT texture load it again */
static const void *ge_clut;
static void ge_tex_mode(int psm, int mm, int swz)
{
    if (psm >= GU_PSM_DXT1 && psm <= GU_PSM_DXT5) {
        ge_tex_dxt = 1;
        if (!(re4_staticoff & 8)) {
            ge_clut = 0;
        }
    }
    sceGuTexMode(psm, mm, 0, swz);
}
static void ge_clut_pre(void)
{
    if (!ge_tex_dxt || (re4_staticoff & 8)) {
        return;
    }
    static u32 __attribute__((aligned(16))) dummy[16];
    ge_tex_dxt = 0;
    sceGuTexMode(GU_PSM_T8, 0, 0, 0);
    sceGuTexImage(0, 8, 8, 16, dummy);
    sceGuTexFlush();
    sceGuTexSync();
}

/* Bounded GE waits (after two device hard freezes): every wait polls the list state for at most GE_WAIT_US
 * instead of blocking in sceGeDrawSync / sceGeListSync(.., 0). No sceGeBreak as the fallback: its kernel code spins on
 * HW_GE_EXEC / HW_GE_RESET without a timeout (uOFW src/kd/ge/ge.c), so a wedged GE would freeze the whole PSP. On a
 * timeout: an error line and one hang dump, then the caller goes on (the picture may break, the PSP stays up and logs).
 * getimeout.txt (frame number): the first wait at or after that frame takes the timeout path (PPSSPP test of the path).
 */
#define GE_WAIT_US 1000000u
static u32 ge_timeouts, ge_force_to = ~0u;
/* GE wait per call site (r3b): CPU us blocked in ge_wait by `where`; the frame list's FINISH interrupt time
 * after its close (frame_close: sceGuFinishId(1)) = the GE's tail after the CPU closed the frame. Logged as "gewait:".
 */
static const char *gw_name[8];
static u32 gw_us[8], gw_n[8], sw_tag_us[32], ge_st_n[5];
static volatile u32 ge_close_ts, ge_close_at[2], ge_tail_us, ge_tail_max, ge_fin_n, ge_close_n, ge_gap_us, ge_gap_n,
    ge_closed;
static void ge_fin_cb(int id) /* GE finish interrupt: id 1 / 2 = frame list buffer 0 / 1 */
{
    if (id == 1 || id == 2) {
        u32 t = sceKernelGetSystemTimeLow() - ge_close_at[id - 1];
        ge_tail_us += t;
        if (t > ge_tail_max) {
            ge_tail_max = t;
        }
        ge_fin_n++;
    }
}
static void frame_close(void)
{
    ge_close_ts = ge_close_at[cur_list] = sceKernelGetSystemTimeLow();
    ge_close_n++;
    ge_closed = 1;
    sceGuFinishId(1 + cur_list);
}
static void gw_add(const char *where, u32 t0)
{
    u32 dt = sceKernelGetSystemTimeLow() - t0;
    for (int i = 0; i < 8; i++) {
        if (gw_name[i] == where || !gw_name[i]) {
            gw_name[i] = where;
            gw_us[i] += dt;
            gw_n[i]++;
            return;
        }
    }
}
static int ge_wait(int qid, const char *where)
{
    u32 t0 = sceKernelGetSystemTimeLow();
    int forced = st_frames >= ge_force_to;
    if (forced) {
        ge_force_to = ~0u;
    }
    for (;;) {
        int st = qid < 0 ? sceGeDrawSync(1) : sceGeListSync(qid, 1);
        /* 0 done, < 0 no such list: nothing to wait for */
        if (!forced && (st <= 0 || st > 4)) {
            gw_add(where, t0);
            return 0;
        }
        if (forced || sceKernelGetSystemTimeLow() - t0 >= GE_WAIT_US) {
            if (ge_timeouts++ < 4) {
                glue_log("gx: GE wait timeout%s (%s, list %d state %d) at frame %u: going on without the GE\n",
                         forced ? " (forced)" : "", where, qid, st, st_frames);
                glue_ge_hang_dump();
            }
            gw_add(where, t0);
            return -1;
        }
        sceKernelDelayThread(100);
    }
}

static const void *ge_clut;
static void shadows_reset(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    imm_state_ok = imm_tex_ok = 0;
    ge_clut = 0;
    st_shadow_ok = tex_shadow_ok = model_shadow_ok = texsc_shadow_ok = 0;
    ge_lit_on = ge_nl = ge_2x = -1;
}
/* debug toggles from ms0:/PSP/GAME/RE4PSP/gxdbg.txt (a hex number, optional): 1 alpha test off, 2 blending off,
 * 4 depth test off, 8 face culling off, 0x10 model parts only (no immediate draws), 0x20 log big particle quads
 * (gx_imm.h ge_cap), 0x40 no texture on model parts, 0x80 log each sidecar load, 0x200 each model part a flat colour by
 * draw order (logged at frame 1200, with its key), 0x400 no box culling, 0x800 ID units (HUD) through the game's GX
 * path instead of glue_id_quad, 0x1000 level 0 only (no mipmaps), 0x8000 C skinning instead of the VFPU
 * (func_patches.py), 0x1000000 run both and log the difference, 0x400000 per-part cull log at the paint frame
 * (dl_probe), 0x800000 never the far-view LOD list, 0x2000000 no billboards (nr.h), 0x80000000 the game's own far plane
 * (prep.py light.cpp re4_far), 0x4000 GE skin self check: the CPU position skinning runs as well, "skin check" logs the
 * difference (shares the bit with dvd.c's slow opens), 0x10000 x n: LOD bias -n/2 (default -1), 0x200000 nearest-level
 * instead of trilinear filtering */
int gx_dbg; /* also read by dvd.c / thread.c / os.c (stress 0x1000) */
/* the debug toggles: <root>gxdbg.txt holds one hex number (README); read once, on first use */
static u32 gx_dbg_frame = 1200;
int glue_dbg_flags(void)
{
    static int loaded;
    if (loaded) {
        return gx_dbg;
    }
    loaded = 1;
    char b[96];
    if (glue_switch_text("gxdbg.txt", b, sizeof b)) {
        char *e;
        gx_dbg = (int)strtoul(b, &e, 16); /* strtol clamps 80000000 to 7fffffff */
        /* optional second number: the frame of the 0x200 paint log */
        gx_dbg_frame = (u32)strtol(e, &e, 10);
        if (!gx_dbg_frame) {
            gx_dbg_frame = 1200;
        }
        glue_log("gx: debug toggles %x (paint log at frame %u)\n", gx_dbg, gx_dbg_frame);
    }
    {
        SceUID g3;
        glue_fnprof_init();
        if (glue_switch_present("fpguard.txt")) {
            glue_fp_guard = 1;
        }
        if (glue_switch_present("novram.txt")) {
            vram_on = 0;
        }
        if (glue_switch_present("mip.txt")) {
            mip_on = 1;
        }
        /* default (device r103: swap 96.5 -> 74.6 ms, GE wait 42.8 -> 8.3): textures with levels sample them, as the
         * GameCube does */
        mipf_on = 1;
        if (glue_switch_present("nomipf.txt")) {
            mipf_on = 0;
            glue_log("gx: nomipf.txt: mip filter off\n");
        }
        if (glue_switch_present("texprobe.txt")) {
            tex_probe = 1;
            glue_log("gx: texprobe on\n");
        }
        g3 = glue_switch_open("meshlvl.txt");
        if (g3 >= 0) {
            char b[4] = {0};
            sceIoRead(g3, b, 1);
            sceIoClose(g3);
            glue_mesh_level = b[0] - '0';
        }
        if (glue_switch_present("proftm.txt")) {
            glue_tm_on = 1;
        }
        if (glue_switch_present("hermite.txt")) {
            glue_motion_hermite = 1;
            glue_log("gx: compact Hermite kernel on (hermite.txt)\n");
        }
        /* A/B: far-list (idx_lod) switch distance */
        g3 = glue_switch_open("lod.txt");
        if (g3 >= 0) {
            char b[16] = {0};
            sceIoRead(g3, b, 15);
            sceIoClose(g3);
            dl_lod_dist = (f32)atoi(b);
            glue_log("gx: lod.txt: far list from %.0f\n", dl_lod_dist);
        }
        if (glue_switch_present("wire.txt")) {
            wire_on = 1;
        }
        if (glue_switch_present("noosd.txt")) {
            osd_on = 0;
        }
        if (glue_switch_present("nofast.txt")) {
            fp_off = 1;
        }
    }
    {
        gx_state_groups = 1;
        if (glue_switch_present("perfbaseline.txt")) {
            gx_state_groups = 0;
            gx_cpu_baseline = 1;
            gx_view_epoch_mode = 0;
        }
        char value[16];
        if (glue_switch_text("perfcombo.txt", value, sizeof value)) {
            gx_perf_combo_frame = 1;
            sscanf(value, "%u %u", &gx_perf_combo_frame, &gx_perf_combo_me);
            if (gx_perf_combo_frame == 0) {
                gx_perf_combo_frame = 1;
            }
            gx_view_epoch_mode = 0;
            glue_log("gx: combined CPU trial from frame %u\n", gx_perf_combo_frame);
        }
        if (glue_switch_text("stategroups.txt", value, sizeof value)) {
            gx_state_groups_frame = (u32)strtoul(value, NULL, 10);
            gx_state_groups = gx_state_groups_frame == 0;
            glue_log("gx: grouped draw state updates from frame %u\n", gx_state_groups_frame);
        }
#ifdef RE4_SCRATCH_CONCAT
        if (glue_switch_text("scratchconcat.txt", value, sizeof value)) {
            gx_scratch_concat_frame = (u32)strtoul(value, NULL, 10);
            if (gx_scratch_concat_frame == 0) {
                gx_scratch_concat_frame = 1;
            }
        }
#endif
        if (glue_switch_present("viewepoch.txt")) {
            gx_view_epoch_mode = 1;
        }
        if (glue_switch_present("lightrecip.txt")) {
            gx_light_recip = 1;
            glue_log("gx: reciprocal directional light normalization\n");
        }
        if (glue_switch_present("immtime.txt")) {
            imm_timing = 1;
            glue_log("gx: immediate draw timers on\n");
        }
        if (glue_switch_present("gxcall.txt")) {
            gxcall_on = 1;
        }
        if (glue_switch_present("scopeperf.txt")) {
            glue_scope_profile = 1;
        }
        if (glue_switch_present("satreuse.txt")) {
            glue_sat_reuse = 1;
            glue_log("sat: reuse line transforms and direction\n");
        }
        if (glue_switch_present("satcache.txt")) {
            glue_sat_cache = 1;
            glue_log("sat: exact floor and route query caches enabled\n");
        }
        int fd = glue_switch_open("atbodybatch.txt");
        if (fd >= 0) {
            char mode = 0;
            sceIoRead(fd, &mode, 1);
            sceIoClose(fd);
            glue_at_body_batch = mode == '2' ? 2 : 1;
            glue_log("atari: four-wide body collision rejection mode %d\n", glue_at_body_batch);
        }
        fd = glue_switch_open("atvfpu.txt");
        if (fd >= 0) {
            char mode[8] = {0};
            sceIoRead(fd, mode, sizeof mode - 1);
            sceIoClose(fd);
            glue_at_vfpu = mode[0] == '2' ? 2 : 1;
            glue_log("sat: VFPU line kernel mode %d\n", glue_at_vfpu);
        }
        fd = glue_switch_open("posevfpu.txt");
        if (fd >= 0) {
            char args[24] = {0};
            unsigned frame = 0;
            int mode = 1;
            sceIoRead(fd, args, sizeof args - 1);
            sceIoClose(fd);
            sscanf(args, "%d %u", &mode, &frame);
            gx_pose_nonuniform_frame = frame;
            gx_pose_nonuniform_mode = mode == 3 && frame > 8 ? 3 : mode == 0 || mode == 2 ? mode : 1;
            glue_pose_nonuniform = frame == 0 ? gx_pose_nonuniform_mode : 0;
        }
        fd = glue_switch_open("rotvfpu.txt");
        if (fd >= 0) {
            char args[24] = {0};
            unsigned frame = 0;
            int mode = 1;
            sceIoRead(fd, args, sizeof args - 1);
            sceIoClose(fd);
            sscanf(args, "%d %u", &mode, &frame);
            gx_rot_vfpu_frame = frame;
            gx_rot_vfpu_mode = mode == 0 || mode == 2 ? mode : 1;
            glue_rot_vfpu = frame == 0 ? gx_rot_vfpu_mode : 0;
        }
        if (glue_switch_present("hokanscale.txt")) {
            glue_hokan_scale_only = 1;
            glue_log("gx: scale-only pre-Hokan pass enabled\n");
        }
        if (glue_switch_present("lightpart.txt")) {
            light_per_part = 1;
            glue_log("gx: light selection per part box\n");
        }
        if (glue_switch_present("locktime.txt")) {
            extern int glue_lock_timing;
            glue_lock_timing = 1;
            glue_log("gx: big-lock hold timing on\n");
        }
        if (glue_switch_present("noposeskip.txt")) {
            glue_pose_skip = 0;
            glue_log("gx: off-screen pose skip off\n");
        }
        if (glue_switch_present("hokanverify.txt")) {
            glue_hokan_verify = 1;
        }
        fd = glue_switch_open("posefuse.txt");
        if (fd >= 0) {
            char frame[16] = {0};
            sceIoRead(fd, frame, sizeof frame - 1);
            sceIoClose(fd);
            glue_pose_fused = 1;
            glue_pose_fused_frame = (u32)strtoul(frame, NULL, 10);
            glue_log("gx: combined pose traversal enabled from frame %u\n", glue_pose_fused_frame);
        }
        fd = glue_switch_open("kick.txt");
        if (fd >= 0) {
            char value[16] = {0};
            sceIoRead(fd, value, sizeof value - 1);
            sceIoClose(fd);
            int interval = atoi(value);
            if (interval >= 1 && interval <= 120) {
                kick_every = interval;
            }
            glue_log("gx: kick interval %d\n", kick_every);
        }
    }
    {
        extern float mtx_vfpu_check(void);
        glue_log("gx: VFPU MTXConcat self-check: max difference %f\n", (double)mtx_vfpu_check());
    }
    {
        if (glue_switch_present("noround.txt")) {
            light_round = 0;
        }
    }
    {
        char value[16] = {0};
        if (glue_switch_text("cachedlist.txt", value, sizeof value)) {
            cached_list_frame = (u32)strtoul(value, NULL, 10);
            glue_log("gx: cached command writer from frame %u\n", cached_list_frame);
        }
    }
    {
        extern int glue_twopass;
        if (glue_switch_present("tp0.txt")) {
            glue_twopass = 0;
            glue_log("gx: two-pass render off (tp0.txt)\n");
        }
        if (glue_switch_present("tpv.txt")) {
            glue_twopass = 2;
            glue_log("gx: two-pass render verified per model (tpv.txt)\n");
        }
    }
    {
        char v[16] = {0};
        if (glue_switch_text("enemyoff.txt", v, sizeof v)) {
            re4_enemyoff = strtoul(v, 0, 16);
        }
        glue_log("gx: enemyoff %08x (E1 Ganado cap: bit0 = cap off, bit1 = test kills)\n", re4_enemyoff);
    }
    {
        char v[16] = {0};
        if (glue_switch_text("r2off.txt", v, sizeof v)) {
            re4_r2off = strtoul(v, 0, 16);
            glue_log("gx: r2off %08x (round-2 speedups off)\n", re4_r2off);
        }
    }
    {
        char v[16] = {0};
        if (glue_switch_text("worldoff.txt", v, sizeof v)) {
            char *e_;
            re4_worldoff = strtoul(v, &e_, 16);
            u32 d_ = strtoul(e_, 0, 10);
            if (d_ > 1000) {
                re4_w1_far = (f32)d_;
            }
        }
        glue_log("gx: worldoff %08x (world-render items off: W0 1 W1 2 W2 4 W3 8), W1 draw distance %.0f\n",
                 re4_worldoff, re4_w1_far);
    }
    {
        char v[16] = {0};
        if (glue_switch_text("smalloff.txt", v, sizeof v)) {
            re4_smalloff = strtoul(v, 0, 16);
        }
        glue_log("gx: smalloff %08x\n", re4_smalloff);
    }
    {
        char v[16] = {0};
        if (glue_switch_text("kernoff.txt", v, sizeof v)) {
            re4_kernoff = strtoul(v, 0, 16);
        }
        glue_log("gx: kernoff %08x\n", re4_kernoff);
    }
    {
        char v[16] = {0};
        if (glue_switch_text("staticoff.txt", v, sizeof v)) {
            re4_staticoff = strtoul(v, 0, 16);
        }
        glue_log("gx: staticoff %08x\n", re4_staticoff);
    }
    {
        if (glue_switch_present("ltabv.txt")) {
            glue_ltab_verify = 1;
            glue_log("gx: ltabv on (light table checked against the full scan)\n");
        }
    }
    {
        if (glue_switch_present("nobake.txt")) {
            glue_baked_off = 1;
            glue_log("gx: nobake on (per-model light selection, not the baked LIT lights)\n");
        }
    }
    {
        if (glue_switch_present("litfast.txt")) {
            light_slow = 0;
            glue_log("gx: litfast on (lights_select_nat)\n");
        }
    }
    {
        if (glue_switch_present("gebusy.txt")) {
            ge_busy = 1;
            glue_log("gx: gebusy on (ge wait = GE busy time)\n");
        }
    }
    {
        if (glue_switch_present("gesync.txt")) {
            ge_sync_probe = 1;
            glue_log("gx: gesync on (GE waited for at the frame end: no CPU/GE overlap)\n");
        }
    }
    {
        SceUID bf = glue_switch_open("fogramp.txt");
        fog_ramp = !(re4_worldoff & 2); /* W1: fog ends at the W1 draw distance */
        if (bf >= 0) {
            sceIoClose(bf);
            fog_ramp = 1;
            glue_log("gx: fogramp on\n");
        }
    } /* off by default: any end before the game's steepens the whole ramp (r101 s -7075 e 175030, far 13629: 82 % fog
         at 10 m instead of 9 %) */
    {
        char v[16] = {0};
        if (glue_switch_text("fdelay.txt", v, sizeof v)) {
            fdelay_us = atoi(v);
            glue_log("gx: fdelay %d us (probe: idle wait at the frame end, counted as ge wait)\n", fdelay_us);
        }
    }
    {
        SceUID gf = glue_switch_open("gecycle.txt");
        if (gf >= 0) {
            char b[4] = {0};
            sceIoRead(gf, b, 1);
            sceIoClose(gf);
            ge_cycle = 1;
            if (b[0] >= '0' && b[0] <= '9') {
                ge_fixed = 1;
                gem = b[0] - '0';
            }
            glue_log("gx: gecycle probe %s mode %d\n", ge_fixed ? "fixed" : "cycling", gem);
        }
    }
    {
        char b[12];
        if (glue_switch_text("getimeout.txt", b, sizeof b)) {
            ge_force_to = (u32)atoi(b);
            glue_log("gx: getimeout test: forced GE wait timeout at frame %u\n", ge_force_to);
        }
    }
    {
        if (glue_switch_present("nolight.txt")) {
            world_light = 0;
            glue_log("gx: nolight.txt: view-space lighting\n");
        }
    }
    /* far.txt next to the EBOOT: "<draw distance> <for small parts>" (game units; device frame-rate tests) */
    {
        extern f32 glue_dl_far, glue_dl_far_prop;
        char b[64];
        if (glue_switch_text("far.txt", b, sizeof b)) {
            char *e;
            f32 a = (f32)strtol(b, &e, 10), c = (f32)strtol(e, &e, 10);
            if (a > 1000.0f) {
                glue_dl_far = a;
            }
            glue_dl_far_prop = c > 1000.0f ? c : glue_dl_far * 0.75f;
            glue_log("gx: far.txt: draw distance %.0f, small parts %.0f\n", glue_dl_far, glue_dl_far_prop);
        }
    }
    { /* sceneryfar.txt: render-only maximum view depth for scenery models, in game units */
        extern f32 glue_dl_far, glue_scenery_far;
        char b[32];
        if (glue_switch_text("sceneryfar.txt", b, sizeof b)) {
            f32 cap = (f32)strtol(b, NULL, 10);
            if (cap > 1000.0f) {
                glue_scenery_far = cap < glue_dl_far ? cap : glue_dl_far;
                glue_log("gx: sceneryfar.txt: scenery render cap %.0f\n", glue_scenery_far);
            }
        }
    }
    return gx_dbg;
}
/* Hole probe (holes.txt next to the EBOOT, read once; "1" = on, "2" = on + self-test that skips every static part
 * nearer than 30000): the clear colour becomes magenta and every gameplay (letterbox) frame the finished draw buffer is
 * scanned for it. */
static int holes_mode = -1;
static int holes_on(void)
{
    if (holes_mode < 0) {
        char b[8] = {0};
        SceUID f = glue_switch_open("holes.txt");
        holes_mode = 0;
        if (f >= 0) {
            sceIoRead(f, b, sizeof b - 1);
            sceIoClose(f);
            holes_mode = atoi(b) > 1 ? 2 : 1;
            glue_log("gx: hole probe on (mode %d)\n", holes_mode);
        }
    }
    return holes_mode;
}
static void holes_scan(void)
{
    static u32 last_log, nlog, nbad, nscan;
    int top;
    int fmt;
    void *fb;
    sceDisplayGetFrameBuf(&fb, &top, &fmt, 0);
    u32 off = ((u32)fb & 0x1FFFFF) == 0 ? RE4_FB_SECOND : 0;
    const u16 *px = (const u16 *)(0x40000000u | ((u32)sceGeEdramGetAddr() + off));
    u32 nl = 0, nh = 0;
    int bx0 = 999, bx1 = -1, by0 = 999, by1 = -1;
    for (int y = 0; y < SCR_H; y++, px += 512) {
        for (int x = 0; x < SCR_W; x++) {
            /* 5650 -> 8888 (r low): magenta = R/B high, G low */
            u32 q = px[x], p = (q & 31) << 3 | ((q >> 5) & 63) << 10 | (q >> 11) << 19;
            if ((p & 255) >= 208 && ((p >> 16) & 255) >= 208 && ((p >> 8) & 255) <= 40) {
                if (y >= SCR_H * 45 / 100) {
                    nl++;
                    if (x < bx0) {
                        bx0 = x;
                    }
                    if (x > bx1) {
                        bx1 = x;
                    }
                    if (y < by0) {
                        by0 = y;
                    }
                    if (y > by1) {
                        by1 = y;
                    }
                } else {
                    nh++;
                }
            }
        }
    }
    nscan++;
    /* nh (sky) is only logged: the fog quad is skipped, so the sky is magenta too */
    if (nl > 30) {
        nbad++;
        if (st_frames - last_log >= 6) {
            extern int re4_test_player_pos(float *);
            f32 pp[3] = {0, 0, 0};
            re4_test_player_pos(pp);
            glue_log("holes %u %.0f %.0f %.0f %u %u box %d %d %d %d\n", st_frames, pp[0], pp[1], pp[2], nl, nh, bx0,
                     by0, bx1, by1);
            last_log = st_frames;
            nlog++;
        }
    }
    if (st_frames % 120 == 0) {
        glue_log("holes: %u of %u gameplay frames had holes\n", nbad, nscan);
    }
}
unsigned glue_dbg_frame(void) { return gx_dbg_frame; }
unsigned glue_gx_frame(void) { return st_frames; }
/* gesig.txt (sampled): GE time per render-list entry function. The CPU puts a marker at each
 * change of (OT type, draw function) and at the frame start / end: a NOP whose argument is 0x800000 | buffer << 16 |
 * index. The GE keeps the last word of each command, so a sampling thread reads sceGeGetCmd(0) every ~100 us and
 * charges the time to that marker's label while a list is drawing (stalled at the stall address / idle: own buckets).
 * Logged every 120 frames as "gesig:" lines: OT type, function address (symbolise with the module base), ms per frame.
 * GE SIGNALs were used before: on the device two signals a few commands apart lost an interrupt and the GE hung for
 * good (opening movie start, r100 movie end). */
#define GSIG_MAX 2000
static int gsig_on, gsig_n, gsig_frames;
static u32 gsig_lab[2][GSIG_MAX], gsig_cur = 0xFF000001u;
/* draw kind: 0 other 1 static model 2 static clipped 3 skinned 4 immediate 5 old static 6 blob quad 7 osd */
static u8 gsig_kd[2][GSIG_MAX], gsig_kcur;
static u32 *gsig_at; /* list position right after the last marker */
static u32 gsig_acc_lab[96], gsig_acc_us[96], gsig_acc_n, gsig_max;
static u8 gsig_acc_kd[96];
static u32 gsig_other_us, gsig_stall_us, gsig_idle_us, gsig_samples;
static void gsig_emit(u32 lab)
{
    if (!gsig_on || gsig_n >= GSIG_MAX) {
        return;
    }
    /* nothing since the last one */
    if (gsig_n && gu_list->current == gsig_at) {
        gsig_lab[cur_list][gsig_n - 1] = lab;
        gsig_kd[cur_list][gsig_n - 1] = gsig_kcur;
        return;
    }
    gsig_lab[cur_list][gsig_n] = lab;
    gsig_kd[cur_list][gsig_n] = gsig_kcur;
    /* NOP: the GE only latches it */
    *gu_list->current++ = 0x00800000u | (u32)cur_list << 16 | (u32)gsig_n++;
    gsig_at = gu_list->current;
}
void glue_ge_mark(u32 lab) /* trans_ot.cpp ExecOt: (type << 24) | function address low 24 bits */
{
    if (!gsig_on || lab == gsig_cur) {
        return;
    }
    gsig_cur = lab;
    if (frame_open) {
        gsig_emit(lab);
    }
}
static inline void gsig_kind(u8 k)
{
    if (gsig_on && k != gsig_kcur) {
        gsig_kcur = k;
        if (frame_open) {
            gsig_emit(gsig_cur);
        }
    }
}
static int gsig_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    u32 last = sceKernelGetSystemTimeLow();
    /* bounded: ends after ~5 min of samples; probe only, off on the device */
    for (u32 n = 0; gsig_on && n < 3000000u; n++) {
        sceKernelDelayThread(100);
        u32 now = sceKernelGetSystemTimeLow(), dt = now - last, w = sceGeGetCmd(0);
        last = now;
        int s0 = list_qid[0] >= 0 ? sceGeListSync(list_qid[0], 1) : 0,
            s1 = list_qid[1] >= 0 ? sceGeListSync(list_qid[1], 1) : 0;
        gsig_samples++;
        if (s0 != 2 && s1 != 2) {
            if (s0 == 3 || s1 == 3) {
                gsig_stall_us += dt;
            } else {
                gsig_idle_us += dt;
            }
            continue;
        }
        u32 i = w & 0xFFFF, bf = (w >> 16) & 1;
        if ((w >> 24) != 0 || !(w & 0x800000) || i >= GSIG_MAX) {
            gsig_other_us += dt;
            continue;
        }
        u32 lab = gsig_lab[bf][i], k;
        u8 kd = gsig_kd[bf][i];
        for (k = 0; k < gsig_acc_n && (gsig_acc_lab[k] != lab || gsig_acc_kd[k] != kd); k++) {
        }
        if (k == gsig_acc_n) {
            if (k == 96) {
                gsig_other_us += dt;
                continue;
            }
            gsig_acc_lab[k] = lab;
            gsig_acc_kd[k] = kd;
            gsig_acc_us[k] = 0;
            gsig_acc_n++;
        }
        gsig_acc_us[k] += dt;
    }
    return 0;
}
static void gsig_start(void)
{
    gsig_on = 1;
    SceUID t = sceKernelCreateThread("re4_gesig", gsig_thread, 0x18, 0x1000, 0, 0);
    if (t >= 0) {
        sceKernelStartThread(t, 0, 0);
    }
    glue_log("gx: gesig on (GE time per render-list function, sampled: thread %08x)\n", t);
}
static void gsig_collect(void) /* after the GE finished the frame (swap_now): the 120-frame report */
{
    if ((u32)gsig_n > gsig_max) {
        gsig_max = gsig_n;
    }
    if (!gsig_on) {
        return;
    }
    if (++gsig_frames == 120) {
        u32 busy = gsig_other_us;
        for (u32 k = 0; k < gsig_acc_n; k++) {
            busy += gsig_acc_us[k];
        }
        glue_log("gesig: GE busy %u.%u ms a frame, stalled %u.%u, idle %u.%u, unmarked %u.%u (120 frames, %u samples), "
                 "%u labels, %u markers max\n",
                 busy / 120 / 1000, busy / 120 % 1000 / 100, gsig_stall_us / 120 / 1000,
                 gsig_stall_us / 120 % 1000 / 100, gsig_idle_us / 120 / 1000, gsig_idle_us / 120 % 1000 / 100,
                 gsig_other_us / 120 / 1000, gsig_other_us / 120 % 1000 / 100, gsig_samples, gsig_acc_n, gsig_max);
        for (int r = 0; r < 40; r++) {
            u32 best = 0, bk = 0;
            for (u32 k = 0; k < gsig_acc_n; k++) {
                if (gsig_acc_us[k] > best) {
                    best = gsig_acc_us[k];
                    bk = k;
                }
            }
            if (!best) {
                break;
            }
            u32 l = gsig_acc_lab[bk];
            glue_log("gesig: type %u kind %u func %08x %u.%02u ms\n", l >> 24, gsig_acc_kd[bk],
                     (l >> 24) >= 0xFE ? l & 0xFFFFFF : 0x08000000u | (l & 0xFFFFFF), best / 120 / 1000,
                     best / 120 % 1000 / 10);
            gsig_acc_us[bk] = 0;
        }
        gsig_acc_n = gsig_frames = gsig_max = gsig_other_us = gsig_stall_us = gsig_idle_us = gsig_samples = 0;
    }
}
#include "gedump.h"
static void gu_init(void)
{
    if (gu_ready) {
        return;
    }
    gu_ready = 1;
    glue_dbg_flags();
    { /* edram4.txt (test): ask for the PSP-2000's 4 MB eDRAM (Fable: sceGeEdramSetSize(0x400000)) */
        if (glue_switch_present("edram4.txt")) {
            int r = sceGeEdramSetSize(0x400000);
            glue_log("gx: sceGeEdramSetSize(4 MB) = %08x, size now %x\n", r, sceGeEdramGetSize());
        } else {
            glue_log("gx: eDRAM %x bytes\n", sceGeEdramGetSize());
        }
    }
    {
        int bytes = sceGeEdramGetSize();
        vg_base = vram_on ? 0x200000u : RE4_FB_END;
        if (vram_on && bytes >= 0x400000) {
            vt_size += VT_EXTRA;
            vg_base += VT_EXTRA;
        }
        vg_capacity = bytes > 0x200000 ? bytes - vg_base : 0;
        /* the EFB copy target (GXCopyTex) right after the depth buffer, before the texture arena (gx_tex.h VT_BASE). It
         * was at the arena's end, eDRAM 0x24E000 with the 4 MB: the GE rendered into the upper 2 MB, and device title
         * runs hung in the GE right after a copied GXCopyTex (dev_mf100t_1128 frame 159; dev_sqrt1 x2, dev_g7103_1127).
         */
        vt_size -= CP_BYTES;
        if (vram_on) {
            cp_off = RE4_FB_END;
        }
    }
    sceGuInit();
    sceGuSetCallback(GU_CALLBACK_FINISH, ge_fin_cb);
    {
        if (glue_switch_present("gesig.txt")) {
            gsig_start();
        }
    }
    {
        if (glue_switch_present("gedump.txt")) {
            gd_on = 1;
            glue_log("gx: gedump on (GE list analysis every 120 frames)\n");
        }
    }
    {
        if (glue_switch_present("efbcopy.txt")) {
            efb_copies = 1;
            glue_log("gx: efbcopy: EFB copies on\n");
        }
    }
    {
        if (glue_switch_present("noefbcopy.txt")) {
            cp_off = 0;
            glue_log("gx: noefbcopy: EFB copies off (draws sampling them skipped)\n");
        }
    }
    {
        if (glue_switch_present("nocopy.txt")) {
            gd_nocopy = 1;
            glue_log("gx: nocopy probe: no overbright light copies\n");
        }
    }
    {
        if (glue_switch_present("genolight.txt")) {
            gd_nolight = 1;
            glue_log("gx: genolight probe: GE lighting off\n");
        }
    }
    {
        char b[16];
        if (glue_switch_text("farscale.txt", b, sizeof b)) {
            nr_far_pin = (f32)atof(b);
            glue_log("gx: farscale pinned %.2f\n", nr_far_pin);
        }
    }
    /* the point -> directional ratio (radius / distance), 0 = off */
    {
        char b[16];
        if (glue_switch_text("litdir.txt", b, sizeof b)) {
            lit_dir_thr = (f32)atof(b);
            glue_log("gx: litdir %.3f\n", lit_dir_thr);
        }
    }
    sceGuStart(GU_DIRECT, gelist[0]);
    sceGuDrawBuffer(RE4_FB_PSM, (void *)0, RE4_FB_STRIDE);
    sceGuDispBuffer(SCR_W, SCR_H, (void *)RE4_FB_SECOND, RE4_FB_STRIDE);
    sceGuDepthBuffer((void *)RE4_FB_DEPTH, RE4_FB_STRIDE);
    { /* 5650 colour: ordered dither hides the banding (fog, smoke) */
        ScePspIMatrix4 d = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
        /* the GE dithers 8888 too: +-4 levels per draw, then the glow / contrast gain: a 4x4 checker of 27-36 levels
         * over every PSP picture (PPSSPP does not show it). 8888 needs none: zero matrix, the GU_DITHER switches stay
         * for 5650 */
        if (RE4_FB32) {
            memset(&d, 0, sizeof d);
        }
        sceGuSetDither(&d);
        sceGuEnable(GU_DITHER);
    }
    sceGuClearStencil(0);
    glue_log("gx: native %s targets %u KB, texture arena %u KB, geometry %u KB\n", RE4_FB32 ? "8888" : "5650",
             RE4_FB_END >> 10, vt_size >> 10, vg_capacity >> 10);
    sceGuOffset(2048 - SCR_W / 2, 2048 - SCR_H / 2);
    sceGuViewport(2048, 2048, SCR_W, SCR_H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_W, SCR_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuShadeModel(GU_SMOOTH);
    sceGuLightMode(GU_SINGLE_COLOR);
    sceGuModelColor(0, 0xFFFFFFFFu, 0xFFFFFFFFu, 0);
    sceGuColorMaterial(0);
    sceGuClearColor(0xFF000000);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT | GU_STENCIL_BUFFER_BIT | GU_FAST_CLEAR_BIT);
    sceGuFinish();
    ge_wait(-1, __func__);
    sceDisplayWaitVblankStart();
    sceGuDisplay(1);
}

/* Two lists: GXCopyDisp closes the frame's list without waiting; the GE draws it while the CPU runs
 * the next frame's game logic. The wait and the swap come at the next frame's first draw, or at the next present when
 * no draw came (loading). */
static void *late_free[256];
static int n_late_free;
static int swap_deferred;
static u32 osd_ge_us; /* CPU time spent waiting for the GE (swap_now, frame_end) */
u32 glue_vsync_us;    /* io.c VIWaitForRetrace */
static struct re4_frame_stats swap_stats;
/* last swap-to-swap interval (nr.h nr_budget_frame: no draw-distance growth while under 30 fps) */
static u32 swap_dt_us;
extern u32 glue_shot_req;
extern int glue_shot_user;
extern u32 glue_shotf[16];
extern int glue_shotf_n;
/* trisdump ID frame (nr.h): on the dump frame every mesh draw is painted flat in its draw index (full fog in
 * that colour, blend off; 5650: r5 = index low 5 bits, g6 = next 6, b5 = 31 as the marker) and nothing else draws; the
 * swap counts the pixels per index (`tvis`): visible draws. The frame itself shows the ID colours. */
static int nr_idp_on, nr_idp_ready;
static u32 nr_idp_n;

static const u8 *finished_draw_buffer(void) { return (const u8 *)(0x44000000u + (u32)gx_draw_fb); }

static void idp_count(void)
{
#if RE4_FB32
    const u32 *fb = (const u32 *)finished_draw_buffer();
#define IDP_565(c) (((c) >> 3 & 31) | ((c) >> 10 & 63) << 5 | ((c) >> 19 & 31) << 11)
#else
    const u16 *fb = (const u16 *)finished_draw_buffer();
#define IDP_565(c) (c)
#endif
    static u32 cnt[2048];
    memset(cnt, 0, sizeof cnt);
    for (int y = 0; y < RE4_FB_HEIGHT; y++) { /* the OSD is not drawn on the ID frame */
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = IDP_565(fb[y * RE4_FB_STRIDE + x]);
            if ((c >> 11) == 31) {
                cnt[(c & 31) | ((c >> 5) & 63) << 5]++;
            }
        }
    }
    for (u32 i = 1; i < 2048 && i <= nr_idp_n; i++) {
        glue_log("tvis %u %u\n", i, cnt[i]);
    }
}
/* test: finished draw buffer (5650, the one not on display) to a 24-bit TGA */
static void shot_write(void)
{
    const u8 *fb = finished_draw_buffer();
    char path[160];
    snprintf(path, sizeof path, "%sshot_%05u.tga", glue_root, glue_shot_req);
    SceUID f = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    glue_shot_req = 0;
    if (f < 0) {
        return;
    }
    static u8 row[RE4_FB_WIDTH * 3];
    u8 h[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, RE4_FB_WIDTH & 255, RE4_FB_WIDTH >> 8, RE4_FB_HEIGHT, 1, 24, 0x20};
    h[14] = RE4_FB_HEIGHT & 255;
    h[15] = RE4_FB_HEIGHT >> 8;
    sceIoWrite(f, h, 18);
    for (int y = 0; y < RE4_FB_HEIGHT; y++) {
#if RE4_FB32
        /* 8888: r 0-7, g 8-15, b 16-23; TGA rows are b, g, r */
        const u32 *p = (const u32 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = p[x];
            row[x * 3] = (u8)(c >> 16);
            row[x * 3 + 1] = (u8)(c >> 8);
            row[x * 3 + 2] = (u8)c;
        }
#else
        /* 5650: r 0-4, g 5-10, b 11-15 */
        const u16 *p = (const u16 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = p[x];
            row[x * 3] = (u8)((c >> 11) << 3);
            row[x * 3 + 1] = (u8)(((c >> 5) & 63) << 2);
            row[x * 3 + 2] = (u8)((c & 31) << 3);
        }
#endif
        sceIoWrite(f, row, sizeof row);
    }
    sceIoClose(f);
    glue_log("gx: captured presented frame %u\n", st_frames);
}
/* SELECT + Circle (io.c): the finished draw buffer as <root>shot_rNNN_NN.png (room, first free number). Stored, not
 * compressed: no memory needed */
extern unsigned char *pG;
static void shot_png(void)
{
    enum { ROW = RE4_FB_WIDTH * 3 + 1, ROWS = 8 };
    /* one IDAT: length, type, stored blocks (one a row), zlib header / adler, crc */
    static u8 buf[8 + ROWS * (5 + ROW) + 2 + 4 + 4];
    static u32 next;
    const u8 *fb = finished_draw_buffer();
    char path[160];
    SceUID f;
    glue_shot_user = 0;
    for (;; next++) {
        snprintf(path, sizeof path, "%sshot_r%03x_%02u.png", glue_root, pG ? *(u16 *)(pG + 0x4F9C) : 0u,
                 (unsigned)next);
        if ((f = sceIoOpen(path, PSP_O_RDONLY, 0)) < 0) {
            break;
        }
        sceIoClose(f);
    }
    f = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f < 0) {
        glue_log("shot: cannot write %s (%08x)\n", path, f);
        return;
    }
#define BE32(p, v)               \
    do {                         \
        u32 v_ = (v);            \
        (p)[0] = (u8)(v_ >> 24); \
        (p)[1] = (u8)(v_ >> 16); \
        (p)[2] = (u8)(v_ >> 8);  \
        (p)[3] = (u8)v_;         \
    } while (0)
    static const u8 sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    u8 ih[25] = {0,
                 0,
                 0,
                 13,
                 'I',
                 'H',
                 'D',
                 'R',
                 0,
                 0,
                 RE4_FB_WIDTH >> 8,
                 RE4_FB_WIDTH & 255,
                 0,
                 0,
                 RE4_FB_HEIGHT >> 8,
                 RE4_FB_HEIGHT & 255,
                 8,
                 2};
    u8 ie[12] = {0, 0, 0, 0, 'I', 'E', 'N', 'D'};
    BE32(ih + 21, crc32(0, ih + 4, 17));
    BE32(ie + 8, crc32(0, ie + 4, 4));
    int ok = sceIoWrite(f, sig, 8) == 8 && sceIoWrite(f, ih, 25) == 25;
    u32 ad = adler32(0, 0, 0);
    for (int y = 0; ok && y < RE4_FB_HEIGHT;) {
        u8 *o = buf + 8;
        if (!y) {
            *o++ = 0x78;
            *o++ = 0x01;
        }
        for (int k = 0; k < ROWS && y < RE4_FB_HEIGHT; k++, y++) {
            o[0] = y == RE4_FB_HEIGHT - 1;
            o[1] = ROW & 255;
            o[2] = ROW >> 8;
            o[3] = ~ROW & 255;
            o[4] = (~ROW >> 8) & 255;
            u8 *r = o + 5;
            *r++ = 0; /* no filter */
#if RE4_FB32
            const u32 *p = (const u32 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
            for (int x = 0; x < RE4_FB_WIDTH; x++) {
                u32 c = p[x];
                *r++ = (u8)c;
                *r++ = (u8)(c >> 8);
                *r++ = (u8)(c >> 16);
            }
#else
            const u16 *p = (const u16 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
            for (int x = 0; x < RE4_FB_WIDTH; x++) {
                u32 c = p[x];
                *r++ = (u8)((c & 31) << 3);
                *r++ = (u8)(((c >> 5) & 63) << 2);
                *r++ = (u8)((c >> 11) << 3);
            }
#endif
            ad = adler32(ad, o + 5, ROW);
            o = r;
        }
        if (y == RE4_FB_HEIGHT) {
            BE32(o, ad);
            o += 4;
        }
        u32 n = (u32)(o - buf) - 8;
        BE32(buf, n);
        memcpy(buf + 4, "IDAT", 4);
        BE32(o, crc32(0, buf + 4, n + 4));
        ok = sceIoWrite(f, buf, n + 12) == (int)n + 12;
    }
    ok = ok && sceIoWrite(f, ie, 12) == 12;
#undef BE32
    sceIoClose(f);
    glue_log("shot: %s %s\n", path, ok ? "written" : "NOT complete (memory stick full?)");
    next++;
}
/* logsync.txt: where a console freeze happened (list closed / GE done / swapped) */
#define SYNC_MARK(w)                                     \
    do {                                                 \
        extern u32 pad_reads;                            \
        if (glue_log_sync == 1 && pad_reads >= 1690)     \
            glue_log("mark: pad %u " w "\n", pad_reads); \
    } while (0)
static void swap_now(void)
{
    if (!swap_deferred) {
        return;
    }
    swap_deferred = 0;
    u32 t0 = sceKernelGetSystemTimeLow();
    ge_wait(-1, __func__);
    SYNC_MARK("ge done");
    t0 = sceKernelGetSystemTimeLow() - t0;
    gx_wait_us += t0;
    osd_ge_us += t0;
    /* prof phase current at the swap wait */
    {
        u32 tg = *(volatile u32 *)0x00013FFCu;
        sw_tag_us[tg < 32 ? tg : 31] += t0;
    }
    gsig_collect();
    /* the OSD has a list of its own: the main one is the other buffer */
    gedump_frame(gelist[cur_list]);
    gedump_frame(gelist[cur_list ^ 1]);
    for (int i = 0; i < n_late_free; i++) {
        free(late_free[i]);
    }
    n_late_free = 0;
    if (mb_flush_req) {
        mb_flush_req = 0;
        vram_tex_reset();
    }
    /* "<frame> SHOTF": shot by presented frame (test; pad reads stop on some screens) */
    {
        static u32 swaps;
        swaps++;
        for (int i = 0; i < glue_shotf_n; i++) {
            if (glue_shotf[i] == swaps) {
                extern u32 pad_reads;
                glue_shot_req = 1000000 + swaps;
                glue_log("shotf: frame %u pad read %u\n", swaps, pad_reads);
            }
        }
    }
    if (glue_shot_user) {
        shot_png();
    }
    if (glue_shot_req || nr_idp_ready) {
        shot_write(); /* trisdump: the ID frame as shot_00000.tga too */
    }
    if (nr_idp_ready) {
        nr_idp_ready = 0;
        idp_count();
    }
    gx_draw_fb = sceGuSwapBuffers();
    {
        u32 now = sceKernelGetSystemTimeLow();
        swap_dt_us = swap_stats.ready ? now - swap_stats.last_us : 0;
        re4_frame_stats_sample(&swap_stats, now, sceDisplayGetVcount());
    }
    if (swap_stats.count == 120) {
        glue_log("cadence: frame %u swap %u intervals mean %u us min %u p95<=%u max %u | >34ms %u late-vblank %u "
                 "missed-vblanks %u fast-vblank %u\n",
                 st_frames, swap_stats.count, (u32)(swap_stats.total_us / swap_stats.count), swap_stats.min_us,
                 re4_frame_stats_percentile(&swap_stats, 95), swap_stats.max_us, swap_stats.over_budget,
                 swap_stats.late_vblank, swap_stats.missed_vblanks, swap_stats.fast_vblank);
        re4_frame_stats_reset_window(&swap_stats);
    }
}
/* The frame's clear. The game starts a frame with full-screen 2D quads before any 3D draw: a sky fill (fog
 * colour added, z ALWAYS) and a depth reset (colour writes off). Each was a full-screen blended pass on the GE;
 * imm_draw folds such quads into this clear's colour and depth instead (clear_absorb). */
static u32 clr_col, clr_dep;
static int clear_defer;
static void frame_clear(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    clear_pending = 0;
    sceGuDisable(GU_SCISSOR_TEST);
    sceGuPixelMask(0);
    sceGuClearColor(clr_col);
    sceGuClearDepth(clr_dep);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT | GU_STENCIL_BUFFER_BIT | GU_FAST_CLEAR_BIT);
    sceGuEnable(GU_SCISSOR_TEST);
    shadows_reset();
}
/* memory rewritten by a load (dvd.c, io.c; any thread): queued here, the texture caches drop what they made from it at
 * the next frame start (gx_tex.h tex_written_apply). A piece that continues the last one extends it; more than 16
 * ranges between two frames (room loads) drop everything. */
static struct {
    const u8 *p;
    u32 len;
} tw_q[16];
static volatile int tw_n;
void glue_tex_range_written(const void *p, u32 len)
{
    int st = sceKernelCpuSuspendIntr();
    if (tw_n > 16)
        ;
    else if (tw_n && tw_q[tw_n - 1].p + tw_q[tw_n - 1].len == (const u8 *)p) {
        tw_q[tw_n - 1].len += len;
    } else if (tw_n < 16) {
        tw_q[tw_n].p = p;
        tw_q[tw_n].len = len;
        tw_n++;
    } else {
        tw_q[0].p = 0;
        tw_q[0].len = 0xFFFFFFFFu;
        tw_n = 17;
    }
    sceKernelCpuResumeIntr(st);
}
static void tex_written_apply(void);
static void frame_begin(void)
{
    if (frame_open) {
        if (clear_pending && !clear_defer) {
            frame_clear();
        }
        return;
    }
    if (tw_n) {
        tex_written_apply(); /* a draw after quads the clear took in */
    }
    /* CPU: frame close -> next frame's first draw */
    if (ge_closed) {
        ge_closed = 0;
        ge_gap_us += sceKernelGetSystemTimeLow() - ge_close_ts;
        ge_gap_n++;
    }
    swap_now();
    gu_init();
    frame_open = 1;
    cur_list ^= 1;
    /* a frame closed without a present (GXDrawDone, more draws) skips swap_now's sync */
    if (list_qid[cur_list] >= 0) {
        /* 1 queued 2 drawing 3 stalled: the GE may still read this buffer */
        int st = sceGeListSync(list_qid[cur_list], 1);
        if (st > 0 && st < 5) {
            if (!list_reuse_waits++) {
                glue_log("gx: list buffer %d still on the GE (state %d) at frame %u: waiting\n", cur_list, st,
                         st_frames);
            }
            u32 t0 = sceKernelGetSystemTimeLow();
            ge_wait(list_qid[cur_list], "list reuse");
            t0 = sceKernelGetSystemTimeLow() - t0;
            gx_wait_us += t0;
            osd_ge_us += t0;
        }
    }
    sceGuStart(GU_DIRECT, gelist[cur_list]);
    list_qid[cur_list] = ge_list_executed[0];
    gsig_n = 0; /* gesig markers index this buffer's labels */
    kick_begin();
    occl_pass(gx_draw_fb);
    gsig_kcur = 0;
    gsig_emit(0xFF000001u); /* frame start: clears */
    ge_bytes = 0;
    proj_dirty = vp_dirty = 1;
    /* emitted now, or by imm_draw after it took in the game's full-screen quads */
    if (clear_pending) {
        /* culled distance ends in fog colour (also with the ramp off; the game's clear colour, mostly black, filled
         * everything past the cut) */
        clr_col = fog_ramp_on() || fog_cut_on() ? 0xFF000000u | fog_col_now() : clear_rgba;
        clr_dep = clear_z;
        if (!clear_defer) {
            frame_clear();
        }
    }
    ScePspFMatrix4 id;
    gumLoadIdentity(&id);
    sceGuSetMatrix(GU_VIEW, &id);
    ge_view_id = 1;
    sceGuSetMatrix(GU_MODEL, &id);
    sceGuSetMatrix(GU_TEXTURE, &id);
    model_dirty = 0;
    shadows_reset();
    /* the previous frame is done with them (frame_end synced) */
    if (dl_mem > DL_BUDGET || dl_flush) {
        dl_flush = 0;
        dl_free_all();
    }
    if (gsig_cur != 0xFF000001u) {
        gsig_emit(gsig_cur); /* the entry that opened the frame */
    }
}

/* texture blobs replaced mid-frame may still be read by GE lists already kicked: free them after the frame's sceGuSync
 */
static void *late_free[256];
static int n_late_free;
static void free_late(const void *b)
{
    if (!b) {
        return;
    }
    if (n_late_free == 256) { /* rare: drain the GE (as a draw too big for the list does), then free */
        sceKernelDcacheWritebackAll();
        if (frame_open) {
            kick_end();
            sceGuFinish();
        }
        ge_wait(-1, __func__);
        if (frame_open) {
            sceGuStart(GU_DIRECT, gelist[cur_list]);
            kick_begin();
            ge_bytes = 0;
        }
        for (int i = 0; i < n_late_free; i++) {
            free(late_free[i]);
        }
        n_late_free = 0;
    }
    late_free[n_late_free++] = (void *)b;
}
/* Immediate draw batching: consecutive triangle / quad draws with the same material, state, texture and viewport state
 * go into one scratch array and one sceGuDrawArray. The vertices are transformed on the CPU (decode_verts,
 * posmtx[cur_pnmtx]) and the GE model matrix stays the identity, so a matrix change between the draws does not matter.
 * The batch is emitted (batch_emit) before anything else touches the GE: the next non-matching draw, call_list
 * (dl_draw), free_late, frame_end. imm_merge = 0 turns it off (A/B). */

static void frame_end(void)
{
    if (!frame_open) {
        return;
    }
    if (clear_pending) {
        frame_clear(); /* a frame of nothing but folded quads */
    }
    frame_open = 0;
    u32 t0 = sceKernelGetSystemTimeLow();
    sceKernelDcacheWritebackAll();
    gsig_emit(0xFF000003u); /* frame end */
    kick_end();
    occl_frame_end();
    frame_close();
    ge_wait(-1, __func__);
    gsig_collect();
    gedump_frame(gelist[cur_list]);
    for (int i = 0; i < n_late_free; i++) {
        free(late_free[i]);
    }
    n_late_free = 0;
    if (mb_flush_req) {
        mb_flush_req = 0;
        vram_tex_reset();
    }
    t0 = sceKernelGetSystemTimeLow() - t0;
    gx_wait_us += t0;
    osd_ge_us += t0;
}
/* everything emitted so far is drawn and the GE reads no game memory (dvd.cpp MemorySwap) */
void glue_gx_drain(void)
{
    SYNC_MARK("drain");
    if (frame_open) {
        frame_end();
    } else {
        ge_wait(-1, __func__);
    }
    SYNC_MARK("drained");
}
static void frame_end_nowait(void)
{
    if (!frame_open) {
        return;
    }
    if (clear_pending) {
        frame_clear();
    }
    frame_open = 0;
    sceKernelDcacheWritebackAll(); /* vertex pool and texture copies' sources */
    gsig_emit(0xFF000003u);        /* frame end */
    kick_end();
    occl_frame_end();
    SYNC_MARK("closing list");
    frame_close();
    /* gesync.txt: the GE runs alone (CPU waits here): CPU phases without GE bus contention; ge wait = GE busy */
    if (ge_sync_probe) {
        u32 t0 = sceKernelGetSystemTimeLow();
        ge_wait(-1, __func__);
        t0 = sceKernelGetSystemTimeLow() - t0;
        gx_wait_us += t0;
        osd_ge_us += t0;
    }
    /* fdelay.txt probe: does a long idle wait at the frame end change the next frame's CPU time? */
    if (fdelay_us) {
        u32 t0 = sceKernelGetSystemTimeLow();
        sceKernelDelayThread(fdelay_us);
        t0 = sceKernelGetSystemTimeLow() - t0;
        gx_wait_us += t0;
        osd_ge_us += t0;
    }
}

void GXDrawDone(void)
{
    GXC();
    /* was frame_end(), whose sceGuSync blocked ~35 ms a frame (device) and undid the two-list design; the wait is in
     * swap_now */
    frame_end_nowait();
    if (drawsync_pending && drawsync_cb) {
        drawsync_pending = 0;
        drawsync_cb(drawsync_token);
    }
}
void GXSetDrawSync(u16 token)
{
    GXC();
    drawsync_token = token;
    drawsync_pending = 1;
}
void *GXSetDrawSyncCallback(void (*cb)(u16))
{
    GXC();
    void *o = (void *)drawsync_cb;
    drawsync_cb = cb;
    return o;
}
void GXPixModeSync(void) { GXC(); }
void *GXSetCurrentGXThread(void)
{
    GXC();
    return 0;
}

void GXSetCopyClear(GXColor c, u32 z)
{
    GXC();
    clear_rgba = (u32)c.a << 24 | (u32)c.b << 16 | (u32)c.g << 8 | c.r;
    if (holes_on()) {
        clear_rgba = 0xFFFF00FFu;
    }
    clear_z = (u32)(65535 - (z >> 8)); /* GX 0xFFFFFF far -> GE 0 far */
    if (clear_z > 65535) {
        clear_z = 0;
    }
}
/* On-screen stats, top left, updated every 30 frames: frames per second, triangles sent to the GE per
 * frame, CPU ms per frame (frame time minus the waits for the GE and the vblank) and GE wait ms. Text: libpspdebug's
 * 8x8 font (msx) as a 4444 texture, one sprite per character, drawn last in the frame's list (frame_begin resets the
 * state shadows). noosd.txt: off. */
static void mesh_forget(void);
extern unsigned char *pG; /* game state (global.h GLOBAL_WK) */
/* the last camera view matrix (nr.h nr_draw), for the OSD's yaw / pitch */
static f32 osd_cam[12];
static void osd_draw(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    gsig_kind(7);
    extern u8 msx[];
    static u16 font[128 * 64] __attribute__((aligned(16)));
    static char text[56], text2[56];
    static u32 t_last, n, tris0, ge0, vs0, dt, built;
    if (!built) {
        built = 1;
        for (int c = 32; c < 128; c++) { /* chars 32..127: 16 per row of 8x8 cells */
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    font[((c - 32) / 16 * 8 + y) * 128 + (c - 32) % 16 * 8 + x] =
                        msx[c * 8 + y] & (0x80 >> x) ? 0xFFFF : 0x0000;
                }
            }
        }
    }
    u32 now = sceKernelGetSystemTimeLow();
    if (t_last) {
        dt += now - t_last;
    }
    t_last = now;
    if (++n == 30) {
        u32 ge = osd_ge_us - ge0, vs = glue_vsync_us - vs0, fr = dt / 30;
        u32 cpu = fr > (ge + vs) / 30 ? fr - (ge + vs) / 30 : 0;
        snprintf(text, sizeof text, "%2u.%u fps %6u tri CPU %2u.%u GE wait %2u.%u r%03x", fr ? 10000000u / fr / 10 : 0,
                 fr ? 10000000u / fr % 10 : 0, (st_tris - tris0) / 30, cpu / 1000, cpu / 100 % 10, ge / 30 / 1000,
                 ge / 30 / 100 % 10,
                 pG ? *(u16 *)(pG + 0x4F9C) : 0u); /* room (stage << 8 | room), for Dolphin comparisons */
        extern int re4_test_player_pos(float *);
        f32 pp[3] = {0, 0, 0};
        re4_test_player_pos(pp);
        /* the camera looks down -z of the view matrix: yaw 0 = +z, 90 = +x */
        const f32(*cv)[4] = (const f32(*)[4])osd_cam;
        snprintf(text2, sizeof text2, "x %6d y %6d z %6d yaw %4d pitch %3d", (int)pp[0], (int)pp[1], (int)pp[2],
                 (int)(atan2f(-cv[2][0], -cv[2][2]) * 57.29578f),
                 (int)(asinf(-cv[2][1] < -1.0f  ? -1.0f
                             : -cv[2][1] > 1.0f ? 1.0f
                                                : -cv[2][1]) *
                       57.29578f));
        if (st_frames % 120 < 30) {
            glue_log("osd: %s | %s | tri nr %u me %u\n", text, text2, osd_nr_tris / 30, osd_me_tris / 30);
        }
        osd_nr_tris = osd_me_tris = 0;
        n = 0;
        dt = 0;
        tris0 = st_tris;
        ge0 = osd_ge_us;
        vs0 = glue_vsync_us;
    }
    int len = (int)strlen(text);
    if (!len) {
        return;
    }
    struct V {
        u16 u, v;
        s16 x, y, z;
    } *v = sceGuGetMemory((u32)(len + 56 + 1) * 2 * sizeof(struct V));
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDepthMask(1);
    sceGuPixelMask(0);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuColor(0xA0000000); /* dark band behind the text */
    int len2 = (int)strlen(text2), lmax = len > len2 ? len : len2;
    v[0] = (struct V){0, 0, 0, 0, 0};
    v[1] = (struct V){0, 0, (s16)(lmax * 8 + 4), len2 ? 22 : 12, 0};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    v += 2;
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(GU_PSM_4444, 0, 0);
    sceGuTexImage(0, 128, 64, 128, font);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexFlush();
    sceGuColor(0xFFFFFFFF);
    int nc = 0;
    /* line 1: fps, tris, CPU, GE, room; line 2: player position, camera yaw / pitch */
    for (int l = 0; l < 2; l++) {
        const char *t = l ? text2 : text;
        for (int i = 0; t[i]; i++, nc++) {
            int c = (u8)t[i] < 32 || (u8)t[i] > 127 ? '?' : t[i];
            u16 u = (u16)((c - 32) % 16 * 8), w = (u16)((c - 32) / 16 * 8);
            v[nc * 2] = (struct V){u, w, (s16)(2 + i * 8), (s16)(2 + l * 10), 0};
            v[nc * 2 + 1] = (struct V){(u16)(u + 8), (u16)(w + 8), (s16)(10 + i * 8), (s16)(10 + l * 10), 0};
        }
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, nc * 2, 0, v);
    shadows_reset();
    mesh_forget();
}
/* filter00's contrast pass (GC: the frame copy x (tex - bias) x 2^(level-1), added with alpha pow): frame + k (frame -
 * bias), k = pow / 255 x 2^(level-1), without a frame copy as two blended sprites: dst - k bias / (1 + k), then dst x
 * (1 + k) (the source slot's factor 0 is DST_COLOR on the GE). Same clamping as GX's. The copy GX blends is half size
 * (a slight blur): not kept. */
static int nr_litprobe; /* nr.h (tentative definition: nr.h comes later) */
/* filter00's glow and contrast (scenes ~40 % too dark without them). GC: the glow adds rate x (copy of the last
 * frame - power) (blur type 2; type 3 subtracts), then the contrast adds k x (copy of this frame - bias), k = pow / 255
 * x 2^(level - 1). No frame copies here: at a still image the glow is a steady gain (copy = in / (1 - rate)), so both
 * fold into out = m x (in - sub): one subtract and one or two multiply sprites. shortcut: no blur softness, darks below
 * the bias get a little darker (GC clamps); upgrade with a half-size copy if a scene needs the soft glow. */
static int filter_contrast(f32 k, int bias);
void glue_filter(int glow, int rate, int power, int level, int pow, int bias)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    if (nr_litprobe == 4 || nr_idp_on) {
        return; /* probe: filter off */
    }
    f32 r = glow ? (f32)glow * (f32)rate / 255.0f : 0.0f,
        k = level >= 1 && level <= 3 ? (f32)pow / 255.0f * (f32)(1 << (level - 1)) : 0.0f;
    /* the contrast clamps like GX's TEV and the GS (only what is above the bias gains); the m / off fold below
     * pushed darks under the bias to black (PS2 r200: level 2, bias 49: all under ~25 black). Now a half-size copy */
    if (k > 0.002f && filter_contrast(k, bias)) {
        k = 0.0f;
    }
    if (r > 0.9f) {
        r = 0.9f;
    }
    /* out = m x in - off */
    f32 m = (1.0f + k) / (1.0f - r), off = (1.0f + k) * r * (f32)power / (1.0f - r) + k * (f32)bias;
    if (m < 1.002f && m > 0.998f && off < 0.5f && off > -0.5f) {
        return;
    }
    frame_begin();
    imm_leave();
    struct V {
        s16 x, y, z;
    } *v = sceGuGetMemory(2 * sizeof(struct V));
    v[0] = (struct V){0, 0, 0};
    v[1] = (struct V){480, 272, 0};
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDepthMask(1);
    sceGuPixelMask(0);
    /* dither on 5650 blends: each full-screen pass lost ~4 levels to rounding */
    sceGuDisable(GU_DITHER);
    sceGuEnable(GU_BLEND);
    sceGuColor(0xFFFFFFFFu);
    if (m < 1.0f) { /* frame x m */
        u32 c8 = (u32)(m * 255.0f + 0.5f);
        sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0, c8 * 0x010101u);
        sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    }
    for (f32 f = m; f > 1.002f;) { /* frame x m: one pass multiplies by at most 2 */
        f32 c = f - 1.0f > 1.0f ? 1.0f : f - 1.0f;
        u32 c8 = (u32)(c * 255.0f + 0.5f);
        sceGuColor(0xFF000000u | c8 * 0x010101u);
        sceGuBlendFunc(GU_ADD, 0 /* DST_COLOR in the source slot */, GU_FIX, 0, 0xFFFFFFu);
        sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
        f /= 1.0f + c;
    }
    /* last: on 5650 a subtract before the multiply truncated red and blue away */
    f32 as = off < 0.0f ? -off : off;
    u32 sb = (u32)(as + 0.5f);
    if (sb > 255) {
        sb = 255;
    }
    if (sb) { /* frame -= off (or += for a subtracting glow) */
        sceGuBlendFunc(off > 0.0f ? GU_REVERSE_SUBTRACT : GU_ADD, GU_FIX, GU_FIX, sb * 0x010101u, 0xFFFFFFu);
        sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    }
    sceGuEnable(GU_DITHER);
    shadows_reset();
    mesh_forget();
}
void GXCopyDisp(void *dst, u8 clear)
{
    GXC();
    (void)dst;
    /* the game's GXDrawDone usually closed the frame already: a short list of its own */
    if (osd_on && !nr_idp_on) {
        frame_begin();
        imm_leave();
        osd_draw();
    }
    frame_end_nowait();
    if (clear) {
        clear_pending = 1;
    }
    swap_pending = 1;
}
/* ------------------------------------------------------------------ frame profile (debug.cpp ProcessTickGet marks) */
#define NPROF 24 /* 20 ProcessTickGet names exist: 12 dropped the game-logic marks */
static const char *prof_name[NPROF];
static u32 prof_us[NPROF], prof_last;
/* per-phase hardware counters, only once cpusamp.prx mapped them (glue_prf_flag 'PRF1'): profiler words
 * cpu cycles, memory stall, internal stall, uncached load, I-miss, D-miss, D-writeback, uncached store */
#define NPC 8
extern volatile u32 glue_prf_flag;
static const u8 pc_w[NPC] = {2, 4, 3, 9, 13, 14, 15, 10};
static u32 pc_last[NPC], pc_sum[NPROF][NPC];
/* Sparse measurements retain the production compiler layout. Counters are core-wide,
 * so interrupts and other threads that run during a sample contribute to the delta. */
enum { SCOPE_BONES, SCOPE_SAT, SCOPE_NATIVE_DRAW, SCOPE_COUNT };
static const char *const scope_names[SCOPE_COUNT] = {"partsWorldCalc", "SAT line block walk", "nr_draw"};
static struct {
    u32 calls, samples, start[NPC];
    u64 sum[NPC];
} scope_pc[SCOPE_COUNT];

int glue_scope_begin(int id)
{
    if (glue_prf_flag != 0x31465250) {
        return 0;
    }
    u32 call = ++scope_pc[id].calls;
    /* One sample per 32 calls, with the offset varying to avoid selecting the same skeleton. */
    if ((call & 31u) != ((call >> 5) & 31u)) {
        return 0;
    }
    for (int i = 0; i < NPC; ++i) {
        scope_pc[id].start[i] = ((volatile u32 *)0x5C400000)[pc_w[i]];
    }
    return 1;
}

void glue_scope_end(int id)
{
    u32 end[NPC];
    for (int i = 0; i < NPC; ++i) {
        end[i] = ((volatile u32 *)0x5C400000)[pc_w[i]];
    }
    for (int i = 0; i < NPC; ++i) {
        scope_pc[id].sum[i] += (u32)(end[i] - scope_pc[id].start[i]);
    }
    ++scope_pc[id].samples;
}

#define BONE_CALLER_SLOTS 64
static struct {
    u32 pc, calls;
} bone_callers[BONE_CALLER_SLOTS];
static u32 bone_caller_overflow;
void glue_bone_caller(const void *return_pc)
{
    u32 pc = (u32)return_pc;
    u32 slot = ((pc >> 3) ^ (pc >> 11)) & (BONE_CALLER_SLOTS - 1);
    for (u32 i = 0; i < BONE_CALLER_SLOTS; i++, slot = (slot + 1) & (BONE_CALLER_SLOTS - 1)) {
        if (!bone_callers[slot].pc || bone_callers[slot].pc == pc) {
            bone_callers[slot].pc = pc;
            bone_callers[slot].calls++;
            return;
        }
    }
    bone_caller_overflow++;
}

static void scope_report(void)
{
    for (int id = 0; id < SCOPE_COUNT; ++id) {
        u32 n = scope_pc[id].samples;
        if (n) {
            const u64 *c = scope_pc[id].sum;
            glue_log("scope %s: %u calls, %u samples; per sample cycles %u stall %u I-miss %u D-miss %u D-wb %u\n",
                     scope_names[id], scope_pc[id].calls, n, (u32)(c[0] / n), (u32)(c[1] / n), (u32)(c[4] / n),
                     (u32)(c[5] / n), (u32)(c[6] / n));
        }
        memset(&scope_pc[id], 0, sizeof scope_pc[id]);
    }
}

void glue_prof_mark(int no, const char *name)
{
    u32 now = sceKernelGetSystemTimeLow();
    u32 pc[NPC];
    int pc_on = glue_prf_flag == 0x31465250;
    if (pc_on) {
        for (int i = 0; i < NPC; i++) {
            pc[i] = ((volatile u32 *)0x5C400000)[pc_w[i]];
        }
    }
    if (gs_armed() && gs_trace) {
        gs_line(name ? name : "-", 0);
    }
    kick_flush();
    /* GE state at the marks (poll, no wait) */
    if (frame_open && list_qid[cur_list] >= 0) {
        int st = sceGeListSync(list_qid[cur_list], 1);
        ge_st_n[st >= 0 && st < 4 ? st : 4]++;
    }
    if (no >= 0) {
        int k;
        for (k = 0; k < NPROF && prof_name[k] && prof_name[k] != name; k++) {
        }
        if (k < NPROF) {
            prof_name[k] = name;
            prof_us[k] += now - prof_last;
        }
        if (k < NPROF && pc_on && pc_last[0]) {
            for (int i = 0; i < NPC; i++) {
                pc_sum[k][i] += pc[i] - pc_last[i];
            }
        }
        /* phase tag for cpusamp.prx (scratchpad, unused by the game) */
        *(volatile u32 *)0x00013FFCu = k + 1;
    } else {
        *(volatile u32 *)0x00013FFCu = 0;
    }
    prof_last = now;
    if (pc_on) {
        for (int i = 0; i < NPC; i++) {
            pc_last[i] = pc[i];
        }
    }
}
/* proftm.txt: the timers (trans.cpp, mesh_begin) and the part-loop top list */
int glue_tm_on;
#define GTM() (glue_tm_on ? sceKernelGetSystemTimeLow() : 0u)
u32 glue_tm[8];
/* game/motion.cpp MotionMoveCore, trans.cpp commonScreenMatSub */
u32 glue_anim_us, glue_bone_us;
static void prof_report(int frames)
{
    if (glue_rot_vfpu == 2) {
        glue_log("pose rotation: %u checked, %u mismatches\n", glue_rot_vfpu_checks, glue_rot_vfpu_bad);
        glue_rot_vfpu_checks = glue_rot_vfpu_bad = 0;
    }
    if (glue_pose_nonuniform == 2 && gx_pose_nonuniform_mode != 3) {
        glue_log("pose scaled: %u checked, %u mismatches\n", glue_pose_nonuniform_checks, glue_pose_nonuniform_bad);
        glue_pose_nonuniform_checks = glue_pose_nonuniform_bad = 0;
    }
    if (glue_pose_fused) {
        glue_log("pose fuse: %u combined traversals in %d frames\n", glue_pose_fused_count, frames);
        glue_pose_fused_count = 0;
    }
    if (glue_hokan_verify) {
        glue_log("hokan digest: %u poses %08x\n", glue_hokan_poses, glue_hokan_hash);
        glue_hokan_poses = 0;
        glue_hokan_hash = 2166136261u;
    }
    glue_log("pose skip: %u skipped, %u full poses, %u posed late, %u stale drawn in %d frames\n", glue_pose_skipped,
             glue_pose_full, glue_pose_late, glue_pose_stale_drawn, frames);
    glue_pose_skipped = glue_pose_full = glue_pose_stale_drawn = glue_pose_late = 0;
    if (glue_hokan_scale_only) {
        glue_log("hokan: %u full world traversals skipped in %d frames\n", glue_hokan_skipped, frames);
        glue_hokan_skipped = 0;
    }
    if (glue_scope_profile) {
        scope_report();
        for (u32 i = 0; i < BONE_CALLER_SLOTS; i++) {
            if (bone_callers[i].calls) {
                glue_log("bone caller %08x %u\n", bone_callers[i].pc, bone_callers[i].calls);
            }
        }
        if (bone_caller_overflow) {
            glue_log("bone caller overflow %u\n", bone_caller_overflow);
        }
        memset(bone_callers, 0, sizeof bone_callers);
        bone_caller_overflow = 0;
    }
    glue_log("prof anim (us/frame): motion %u, bone matrices %u\n", glue_anim_us / frames, glue_bone_us / frames);
    glue_anim_us = glue_bone_us = 0;
    char b[800];
    int o = 0;
    for (int k = 0; k < NPROF && prof_name[k]; k++) {
        o += snprintf(b + o, sizeof b - o, " %s %u", prof_name[k], prof_us[k] / frames / 100);
        prof_us[k] = 0;
    }
    /* per phase: cpu ms x10, memory / internal stall %, per frame uncached loads, I-miss, D-miss, D-wb */
    if (glue_prf_flag == 0x31465250) {
        for (int k = 0; k < NPROF && prof_name[k]; k++) {
            u32 *c = pc_sum[k];
            glue_log("pc %-10s cpu %4u mem %2u%% int %2u%% unc %6u imiss %6u dmiss %6u dwb %6u ust %6u\n", prof_name[k],
                     c[0] / frames / 33300, c[0] ? (u32)((u64)c[1] * 100 / c[0]) : 0,
                     c[0] ? (u32)((u64)c[2] * 100 / c[0]) : 0, c[3] / frames, c[4] / frames, c[5] / frames,
                     c[6] / frames, c[7] / frames);
            for (int i = 0; i < NPC; i++) {
                c[i] = 0;
            }
        }
    }
    glue_log("prof (0.1 ms/frame):%s | gx %u, ge wait %u | gx: dyn %u (%u verts) build %u imm %u (%u draws %u verts) | "
             "sk %u (%u verts)\n",
             b, gx_us / frames / 100, gx_wait_us / frames / 100, gx_t_dyn / frames / 100, gx_v_dyn / frames,
             gx_t_build / frames / 100, gx_t_imm / frames / 100, gx_n_imm / frames, gx_v_imm / frames,
             re4_sk_us / frames / 100, re4_sk_n / frames);
    re4_sk_us = re4_sk_n = 0;
    /* gewait: CPU us/frame blocked per ge_wait site, vblank wait, GE tail after the frame close, CPU close -> next
     * first draw */
    {
        static u32 vs0, tail0, fin0, cl0, gap0, gapn0;
        char b2[512];
        int o = 0;
        for (int i = 0; i < 8 && gw_name[i]; i++) {
            o += snprintf(b2 + o, sizeof b2 - o, " %s %u (%u)", gw_name[i], gw_us[i] / frames, gw_n[i]);
            gw_us[i] = gw_n[i] = 0;
            if (o >= 300) {
                break;
            }
        }
        if (o < 400) {
            o += snprintf(b2 + o, sizeof b2 - o, " | swap wait by phase tag:");
        }
        for (int i = 0; i < 32 && o < (int)sizeof b2 - 16; i++) {
            if (sw_tag_us[i] / frames) {
                o += snprintf(b2 + o, sizeof b2 - o, " %d:%u", i, sw_tag_us[i] / frames);
            }
        }
        memset(sw_tag_us, 0, sizeof sw_tag_us);
        if (o < 400) {
            o += snprintf(b2 + o, sizeof b2 - o,
                          " | frame list at marks: done %u queued %u drawing %u stalled %u other %u", ge_st_n[0],
                          ge_st_n[1], ge_st_n[2], ge_st_n[3], ge_st_n[4]);
        }
        memset(ge_st_n, 0, sizeof ge_st_n);
        u32 fin = ge_fin_n - fin0, gn = ge_gap_n - gapn0;
        glue_log("gewait (us/frame):%s | vsync %u | GE tail after close %u us max %u (finish %u, close %u) | close -> "
                 "next draw %u us\n",
                 b2, (glue_vsync_us - vs0) / frames, fin ? (ge_tail_us - tail0) / fin : 0, ge_tail_max, fin,
                 ge_close_n - cl0, gn ? (ge_gap_us - gap0) / gn : 0);
        vs0 = glue_vsync_us;
        tail0 = ge_tail_us;
        ge_tail_max = 0;
        fin0 = ge_fin_n;
        cl0 = ge_close_n;
        gap0 = ge_gap_us;
        gapn0 = ge_gap_n;
    }
    glue_log("vram textures (per frame): hits %u, copies %u (%u KB), full %u; resident %u KB | imm ring copies %u, in "
             "use %u; tex key hashes %u\n",
             vt_hits / frames, vt_copies / frames, vt_bytes / frames >> 10, vt_full / frames, vt_head >> 10,
             vi_copies / frames, vi_miss / frames, st_texhash);
    glue_log("vram textures: T4 without levels (total): VRAM full %u, none offline %u\n", t4_nomip_vram, t4_nomip_none);
    vt_hits = vt_copies = vt_bytes = vt_full = vi_copies = vi_miss = 0;
    glue_log("geometry VRAM: %u / %u KB\n", vg_head >> 10, vg_capacity >> 10);
    occl_log(frames);
    glue_log("skin packets: %u hits/frame, %u built, %u fallback/frame, %u KB\n", sk_packet_hits / frames,
             sk_packet_builds, sk_packet_fallback / frames, sk_packet_bytes >> 10);
    sk_packet_hits = sk_packet_builds = sk_packet_fallback = 0;
    glue_log("light regs (per frame): ge_lit_set %u, registers written %u; GE light slots point %u, directional %u\n",
             ge_lit_calls / frames, ge_lit_sent / frames, ge_l_point / frames, ge_l_dir / frames);
    ge_lit_calls = ge_lit_sent = 0;
    ge_l_point = ge_l_dir = 0;
    glue_log("prof skin (per frame): GE skinned parts %u, batches %u, dyn parts left on the CPU path %u, entry reloads "
             "%u (saved %u KB) | bones sent %u skipped %u | us/frame: dl_draw %u (before the draw %u) sk_draw %u (bone "
             "matrices %u)\n",
             sk_parts / frames, sk_batches / frames, sk_fall / frames, sk_reload, sk_compact_saved >> 10,
             sk_bone_up / frames, sk_bone_skip / frames, sk_t_total / frames, sk_t_pre / frames, sk_t_draw / frames,
             sk_t_bone / frames);
    sk_parts = sk_batches = sk_fall = 0;
    sk_t_total = sk_t_pre = sk_t_draw = sk_t_bone = sk_bone_up = sk_bone_skip = 0;
    memset(ims_us, 0, sizeof ims_us);
    {
        extern u32 glue_n_lock, glue_n_libc;
        glue_log("prof calls (per frame): dcache writeback %u (%u KB), GE stall update %u, timer %u, glue lock %u, "
                 "libc lock %u, imm draws %u, batches %u, part material hit %u miss %u mismatch %u\n",
                 n_wb / frames, n_wb_bytes / frames / 1024, n_stall / frames, n_time / frames, glue_n_lock / frames,
                 glue_n_libc / frames, n_imm_draw / frames, n_batch / frames, pc_hit / frames, pc_miss / frames,
                 pc_mis);
        n_wb = n_wb_bytes = n_stall = n_time = glue_n_lock = glue_n_libc = n_imm_draw = n_batch = 0;
        pc_hit = pc_miss = 0;
    }
    glue_log(
        "prof hits (per frame): material gen %u cmp %u full %u | state skip %u | texture same %u | imm mergeable %u",
        hc_mgen / frames, hc_mcmp / frames, hc_mfull / frames, hc_st / frames, hc_tex / frames, hc_imm_same / frames);
    if (dd_n1 || di_n1) {
        glue_log(" | twice: list %u us then %u us (%u), imm %u us then %u us (%u)", dd_n1 ? dd_us1 / dd_n1 : 0,
                 dd_n1 ? dd_us2 / dd_n1 : 0, dd_n1 / frames, di_n1 ? di_us1 / di_n1 : 0, di_n1 ? di_us2 / di_n1 : 0,
                 di_n1 / frames);
    }
    glue_log("\n");
    hc_mgen = hc_mcmp = hc_mfull = hc_st = hc_tex = hc_imm_same = dd_n1 = dd_us1 = dd_us2 = di_n1 = di_us1 = di_us2 = 0;
    memset(dls_us, 0, sizeof dls_us);
    gx_us = gx_wait_us = gx_t_dyn = gx_t_build = gx_t_imm = gx_n_imm = gx_v_imm = gx_v_dyn = 0;
}

/* VIFlush (io.c): show the finished frame */
u32 glue_frames_presented; /* io.c watchdog */
void glue_gx_present(void)
{
    if (!swap_pending) {
        return;
    }
    swap_pending = 0;
    glue_frames_presented++;
    if (band_now && holes_on()) {
        holes_scan();
    }
    band_prev = band_now;
    band_now = 0;
    vp_dirty = 1;
    if (__builtin_expect(near_off < 0, 0)) {
        SceUID f = glue_switch_open("nearoff.txt");
        near_off = f >= 0;
        if (f >= 0) {
            sceIoClose(f);
        }
    }
    near_on = near_want && !near_off;
    near_want = 0;
    st_near_frames += near_on;
    glue_fnprof_frame(st_frames + 1);
    ++st_frames;
    if (__builtin_expect(st_frames == gx_state_groups_frame, 0)) {
        gx_state_groups = 1;
    }
    if (__builtin_expect(st_frames == gx_rot_vfpu_frame, 0)) {
        glue_rot_vfpu = gx_rot_vfpu_mode;
    }
    if (__builtin_expect(gx_pose_nonuniform_mode == 3 && st_frames == gx_pose_nonuniform_frame - 8, 0)) {
        glue_pose_nonuniform = 2;
    }
    if (__builtin_expect(st_frames == gx_pose_nonuniform_frame, 0)) {
        if (gx_pose_nonuniform_mode == 3) {
            glue_pose_nonuniform = glue_pose_nonuniform_checks != 0 && !glue_pose_nonuniform_bad;
            glue_log("pose scaled device guard %s: %u checked, %u mismatches\n",
                     glue_pose_nonuniform ? "passed" : "failed", glue_pose_nonuniform_checks, glue_pose_nonuniform_bad);
        } else {
            glue_pose_nonuniform = gx_pose_nonuniform_mode;
        }
    }
#ifdef RE4_SCRATCH_CONCAT
    if (__builtin_expect(st_frames == gx_scratch_concat_frame, 0)) {
        int ok = glue_mtx_concat_scratch();
        glue_log("motion: scratchpad concat self-check %s\n", ok ? "passed" : "failed");
    }
#endif
    if (__builtin_expect(st_frames == gx_perf_combo_frame, 0)) {
        gx_view_epoch_mode = 1;
        if (gx_perf_combo_me) {
            me_use_published_clip_inputs();
        }
    }
    { /* the real CPU clock: COP0 Count (profiler word 2) over one frame of wall time (no 32-bit wrap), once cpusamp.prx
       * mapped the counters */
        static u32 c0;
        static u64 t0;
        if (glue_prf_flag == 0x31465250 && (st_frames % 120 == 0 || t0)) {
            u32 c = ((volatile u32 *)0x5C400000)[2];
            u64 t = sceKernelGetSystemTimeWide();
            if (t0) {
                if (t > t0) {
                    glue_log("clock: measured %u MHz (cycle counter)\n", (unsigned)((u64)(c - c0) / (t - t0)));
                }
                t0 = 0;
            } else {
                c0 = c;
                t0 = t;
            }
        }
    }
    if (st_frames % 120 == 0) {
        static u32 t_last;
        if (ge_cycle) {
            vp_dirty = 1; /* game frames per second of PSP time */
        }
        u32 now = sceKernelGetSystemTimeLow();
        u32 fps10 = t_last ? (u32)(1200000000ull / (u32)(now - t_last)) : 0;
        t_last = now;
        struct mallinfo mi = mallinfo();
        prof_report(120);
        glue_log("gx calls (per frame): %u\n", gxc_n / 120);
        if (gxcall_on) { /* top call sites, per frame */
            for (int r = 0; r < 24; r++) {
                int b = -1;
                for (int k = 0; k < 512; k++) {
                    if (gxcall[k].n && (b < 0 || gxcall[k].n > gxcall[b].n)) {
                        b = k;
                    }
                }
                if (b < 0) {
                    break;
                }
                glue_log("gxcall %08x %u\n", (unsigned)gxcall[b].ra, (unsigned)gxcall[b].n / 120);
                gxcall[b].n = 0;
            }
            memset(gxcall, 0, sizeof gxcall);
        }
        gxc_n = 0;
        glue_log("gx: lists %u hit / %u loaded / %u missing / %u general, %u culled (%u tris), %u far (%u tris saved) "
                 "per frame, cache %u KB, key hashes %u\n",
                 st_dlhit / 120, st_dlload, st_dlmiss, st_dlfall / 120, st_culled / 120, st_cull_tris / 120,
                 st_lod_draws / 120, st_lod_saved / 120, dl_mem >> 10, st_dlhash);
        if (gx_dbg & 0x400000) {
            glue_log("gx: guard-band clip: %u tris per frame\n", st_clipped / 120);
        }
        /* sccount.c: syscall counts (RE4_SCCOUNT=1 link.py only) */
        {
            extern void glue_sc_report(int);
            glue_sc_report(120);
        }
        glue_log("gx: triangles per frame: mesh blocks %u, static parts %u, skinned %u, immediate %u\n", st_tk[0] / 120,
                 st_tk[2] / 120, st_tk[1] / 120, st_tk[3] / 120);
        glue_log("gx: GE main-RAM vertex+index bytes per frame: mesh blocks %u KB, static parts %u KB, skinned %u KB, "
                 "immediate %u KB; vpool peak %u of %u KB\n",
                 st_bk[0] / 120 >> 10, st_bk[2] / 120 >> 10, st_bk[1] / 120 >> 10, st_bk[3] / 120 >> 10, vp_peak >> 10,
                 (u32)VP_CAP >> 10);
        vp_peak = 0;
        memset(st_tk, 0, sizeof st_tk);
        memset(st_bk, 0, sizeof st_bk);
        st_dlhit = st_dlfall = st_culled = st_cull_tris = st_lod_draws = st_lod_saved = st_clipped = 0;
        if (ge_cycle) {
            glue_log("gecycle: mode %d\n", gem);
        }
        glue_log("gx: frame %u: %u.%u fps, %u draws, %u verts, %u textured, %u lists, %u bad; tex %u KB, heap used %u "
                 "KB of %u KB, free mem %u KB\n",
                 st_frames, fps10 / 10, fps10 % 10, st_draws / 120, st_verts / 120, st_tex / 120, st_dl / 120,
                 stats_bad, tc_bytes >> 10, (u32)mi.uordblks >> 10, (u32)mi.arena >> 10,
                 (u32)sceKernelMaxFreeMemSize() >> 10);
        st_draws = st_verts = st_tex = st_dl = 0;
        imm_report();
        if (ge_cycle && !ge_fixed) {
            gem = st_frames / 120 % 6;
        }
        { /* the game's heaps (main_mem.cpp): size and highest allocated end of each live one */
            /* main_mem.cpp: bounds-checked walk (a load task may be allocating) */
            extern unsigned re4_mem_heap_end_safe(int);
            extern void *MemGetHeapStartAddr(int) __asm__("_Z19MemGetHeapStartAddri");
            extern void *MemGetHeapEndAddr(int) __asm__("_Z17MemGetHeapEndAddri");
            static u32 peak[13];
            extern unsigned char MemGetCurrentHeap(void) __asm__("_Z17MemGetCurrentHeapv");
            char b[768];
            int n = 0;
            b[0] = 0;
            for (int h = 0; h < 13; h++) {
                u32 s0 = (u32)MemGetHeapStartAddr(h), e0 = (u32)MemGetHeapEndAddr(h), t = re4_mem_heap_end_safe(h);
                if (!s0 || e0 <= s0) {
                    continue;
                }
                /* destroyed (-1) or suspended: walk the saved descriptor */
                if (t < s0 || t > e0) {
                    extern int Heap[];
                    extern u32 heap_backup[]; /* OSHeapDescriptor {size, free, allocated} */
                    int hd = Heap[h * 4];
                    u32 hops = 0;
                    t = 0;
                    if (hd >= 0 && (Heap[h * 4 + 3] & 0xFF) == 1) {
                        for (const u32 *c = (const u32 *)heap_backup[hd * 3 + 2];
                             c && (u32)c >= s0 && (u32)c < e0 && t != ~0u; c = (const u32 *)c[1]) {
                            if ((u32)c + c[2] > t) {
                                t = (u32)c + c[2];
                            }
                            if (++hops > 20000) {
                                t = ~0u; /* a stale or circular list: give up */
                            }
                        }
                    }
                    if (t < s0 || t > e0) { /* suspended: its free cells */
                        u32 fr = 0;
                        if (hd < 0) {
                            continue;
                        }
                        for (const u32 *c = (const u32 *)heap_backup[hd * 3 + 1]; c && hops < 40000;
                             c = (const u32 *)c[1], hops++) {
                            fr += c[2];
                        }
                        n += snprintf(b + n, sizeof b - n, " h%d(suspended) %u KB free of %u", h, fr >> 10,
                                      (e0 - s0) >> 10);
                        continue;
                    }
                }
                if (t - s0 > peak[h]) {
                    peak[h] = t - s0;
                }
                n += snprintf(b + n, sizeof b - n, " h%d %u/%u/%u", h, (t - s0) >> 10, peak[h] >> 10, (e0 - s0) >> 10);
                if (n > 640) {
                    break;
                }
            }
            extern void glue_dvd_stats(u32 *, u32 *);
            u32 fo, fr;
            glue_dvd_stats(&fo, &fr);
            glue_log("mem: current heap %d; heaps (top/peak/size KB)%s; partition free %u KB total, %u KB largest; "
                     "files %u opens, %u retries\n",
                     MemGetCurrentHeap(), b, (u32)sceKernelTotalFreeMemSize() >> 10,
                     (u32)sceKernelMaxFreeMemSize() >> 10, fo, fr);
            /* glue_memmap only on a fatal error: on the device it hung the title (dev_124..131) */
        }
        if ((st_frames / 120) % 2 == 0) {
            glue_log_flush(); /* the memory-stick log (os.c), every 8 s */
        }
        extern unsigned char *pG; /* game state (global.h GLOBAL_WK), for the test log */
        {
            extern int re4_test_player_pos(float *);
            f32 pp[3];
            if (re4_test_player_pos(pp)) {
                glue_log("gx: player at %.0f %.0f %.0f\n", pp[0], pp[1], pp[2]);
            }
        }
        /* G3.4 */
        if (pG) {
            extern void re4_test_counts(unsigned *);
            unsigned c[2];
            re4_test_counts(c);
            glue_log("gx: kills %u peseta %u\n", c[0], c[1]);
        }
        /* global.h stage_no / room_no as one LE halfword: G3.1 room tests */
        if (pG) {
            glue_log("gx: room r%03x\n", *(u16 *)(pG + 0x4F9C));
        }
        if (pG) {
            glue_log("gx: game Rno %d.%d.%d sys %08x sta %08x %08x stop %08x disp %08x\n", pG[0x20], pG[0x21], pG[0x22],
                     *(u32 *)(pG + 0x54), *(u32 *)(pG + 0x500C), *(u32 *)(pG + 0x5010), *(u32 *)(pG + 0x170),
                     *(u32 *)(pG + 0x58));
        }
    }
    extern unsigned char *pG;
    /* debug: the probe frame counts from the sub screen opening (second gxdbg number = frames after) */
    if (pG && (gx_dbg & 0x4000000)) {
        static u32 sub_at, off = 0xFFFFFFFFu;
        /* >= 1000: an absolute frame */
        if (off == 0xFFFFFFFFu) {
            off = gx_dbg_frame;
            if (off < 1000) {
                gx_dbg_frame = 0xFFFFFFF0u;
            } else {
                off = 0xFFFFFFF0u;
            }
        }
        if (*(u32 *)(pG + 0x500C) & 0x02000000) {
            if (!sub_at) {
                sub_at = st_frames;
            }
        } else {
            sub_at = 0;
        }
        if (sub_at && st_frames == sub_at + off) {
            gx_dbg_frame = st_frames + 1;
        }
    }
    swap_now(); /* the frame before, when no draw came since */
    swap_deferred = 1;
    if (nr_idp_on) {
        nr_idp_on = 0;
        nr_idp_ready = 1;
    } /* this frame's swap counts its ID pixels */
}
void GXSetDispCopySrc(u16 l, u16 t, u16 w, u16 h)
{
    GXC();
    (void)l;
    (void)t;
    if (w) {
        efb_w = w;
    }
    if (h) {
        efb_h = h;
    }
}
void GXSetDispCopyDst(u16 w, u16 h)
{
    GXC();
    (void)w;
    (void)h;
}
u32 GXSetDispCopyYScale(f32 y)
{
    GXC();
    return (u32)(efb_h * y);
}
void GXSetDispCopyGamma(int g)
{
    GXC();
    (void)g;
}
void GXSetCopyFilter(u8 aa, const u8 sp[12][2], u8 vf, const u8 vfil[7])
{
    GXC();
    (void)aa;
    (void)sp;
    (void)vf;
    (void)vfil;
}
void GXSetPixelFmt(int p, int z)
{
    GXC();
    (void)p;
    (void)z;
}
void GXSetDither(u8 d)
{
    GXC();
    (void)d;
}
void GXSetDstAlpha(u8 e, u8 a)
{
    GXC();
    (void)e;
    (void)a;
}
static u16 cp_src[4], cp_dst[3];
static u8 cp_mip;
void GXSetTexCopySrc(u16 l, u16 t, u16 w, u16 h)
{
    GXC();
    cp_src[0] = l;
    cp_src[1] = t;
    cp_src[2] = w;
    cp_src[3] = h;
}
void GXSetTexCopyDst(u16 w, u16 h, int f, u8 m)
{
    GXC();
    cp_dst[0] = w;
    cp_dst[1] = h;
    cp_dst[2] = (u16)f;
    cp_mip = m;
}
/* EFB -> texture copies are not done: remember the destinations, so draws that sample one are skipped (they would
 * sample stale memory: the codec's video windows) */
static const void *copy_dst[8];
/* frame of the last copy to each destination: the buffer may be freed and reused by a texture later */
static u32 copy_frame[8];
static const void *cp_owner; /* the destination whose copy the target holds */
static u32 cp_frame = ~0u, cp_made;
static void bat_flush(void);
static int ge_ml_ok;
/* colour copies (formats 4/5/6: RGB565 / RGB5A3 / RGBA8) are drawn into the VRAM target: the draw buffer as a texture,
 * one sprite mapping the EFB source rectangle (through the frame's EFB -> screen mapping: the letterbox band or the
 * full frame) onto the target, outside the screen black. imm_bind then binds the target for the destination. Alpha
 * copies (A8: filter03's depth-of-field mask) need destination alpha, which the 5650 framebuffer does not have:
 * skipped. */
/* off (user). The menus' shimmer units only drew the unwarped copy back over itself, and the PSP crashed in the
 * map at the 79th copy (3 of 3 runs; none without copies). efbcopy.txt turns them on.
 * later: on for the codec only (glue_codec_copy): there the copy brightens and tints the portraits. The crash fits
 * the sceGuGetMemory stall bug (list_mem), called twice below. */
static int copy_make(const void *dst)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    if (!(efb_copies | glue_codec_copy) || !cp_off || !frame_open ||
        (cp_dst[2] != 4 && cp_dst[2] != 5 && cp_dst[2] != 6) || !cp_src[2] || !cp_src[3]) {
        return 0;
    }
    bat_flush(); /* the immediate draws before the copy are in it */
    int lb = (band_now || band_prev) && !(gx_dbg & 0x100000);
    f32 sx = (f32)SCR_W / efb_w, sy = lb ? (f32)SCR_H / (efb_h - 111) : (f32)SCR_H / efb_h, yo = lb ? 56.0f : 0.0f;
    f32 u0 = cp_src[0] * sx, u1 = (cp_src[0] + cp_src[2]) * sx, v0 = (cp_src[1] - yo) * sy,
        v1 = (cp_src[1] + cp_src[3] - yo) * sy;
    f32 x0 = 0, x1 = CP_W, y0 = 0, y1 = CP_H; /* clip to the screen: the target outside it stays black */
    if (u0 < 0) {
        x0 = -u0 / (u1 - u0) * CP_W;
        u0 = 0;
    }
    if (u1 > SCR_W) {
        x1 = CP_W - (u1 - SCR_W) / (u1 - u0) * CP_W;
        u1 = SCR_W;
    }
    if (v0 < 0) {
        y0 = -v0 / (v1 - v0) * CP_H;
        v0 = 0;
    }
    if (v1 > SCR_H) {
        y1 = CP_H - (v1 - SCR_H) / (v1 - v0) * CP_H;
        v1 = SCR_H;
    }
    SYNC_MARK("screen copy");
    void *tgt = (void *)cp_off;
    sceGuDrawBufferList(GU_PSM_5650, tgt, CP_STRIDE);
    sceGuOffset(2048 - CP_W / 2, 2048 - CP_H / 2);
    sceGuViewport(2048, 2048, CP_W, CP_H);
    sceGuScissor(0, 0, CP_W, CP_H);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDepthMask(GU_TRUE);
    sceGuPixelMask(0);
    /* 10-byte vertices as the GE reads TEXTURE_16BIT | VERTEX_16BIT (a pad field made them 12: the second
     * vertex came out as (0, CP_W), a zero-width sprite, so the target was never cleared) */
    struct S {
        s16 u, v;
        s16 x, y, z;
    } *q = sceGuGetMemory(2 * sizeof(struct S));
    q[0] = (struct S){0, 0, 0, 0, 0};
    q[1] = (struct S){0, 0, CP_W, CP_H, 0};
    sceGuDisable(GU_TEXTURE_2D);
    sceGuSendCommandi(211, (GU_COLOR_BUFFER_BIT << 8) | 1); /* clear mode: the target black */
    sceGuColor(0);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, q);
    sceGuSendCommandi(211, 0);
    struct F {
        f32 u, v;
        f32 x, y, z;
    } *f = sceGuGetMemory(2 * sizeof(struct F));
    f[0] = (struct F){u0, v0, x0, y0, 0};
    f[1] = (struct F){u1, v1, x1, y1, 0};
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(RE4_FB_PSM, 0, 0);
    sceGuTexImage(0, 512, 512, RE4_FB_STRIDE, (void *)(0x04000000u + (u32)gx_draw_fb));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, f);
    sceGuTexFlush();
    sceGuEnable(GU_DITHER);
    sceGuDrawBufferList(RE4_FB_PSM, gx_draw_fb, RE4_FB_STRIDE);
    sceGuDepthBuffer((void *)RE4_FB_DEPTH, RE4_FB_STRIDE);
    sceGuOffset(2048 - RE4_FB_WIDTH / 2, 2048 - RE4_FB_HEIGHT / 2);
    vp_dirty = proj_dirty = 1; /* viewport, scissor and every shadowed GE state again */
    shadows_reset();
    mesh_forget();
    ge_ml_ok = 0;
    cp_owner = dst;
    cp_frame = st_frames;
    cp_made++;
    return 1;
}
/* filter00's contrast, clamped: frame + k max(0, frame - bias). a colour curve on the frame itself, no copy (the
 * half-size copy blended over the frame made the picture soft on the PSP; user). The frame is bound as a 32-bit CLUT
 * texture whose index is one colour channel, drawn 1:1 onto itself once per channel, the other channels masked.
 * 32-pixel strips: the texture cache. The curve stays in memory while the GE may read it: four tables, a new one only
 * when the values change. 0: not done */
static int filter_contrast(f32 k, int bias)
{
    if (!RE4_FB32 || !frame_open) {
        return 0;
    }
    static u32 __attribute__((aligned(64))) curve[4][256];
    static int cur, last_k = -1, last_bias;
    int ki = (int)(k * 256.0f + 0.5f);
    if (ki != last_k || bias != last_bias) {
        cur = (cur + 1) & 3;
        last_k = ki;
        last_bias = bias;
        for (int i = 0; i < 256; i++) {
            int o = i + (i > bias ? (ki * (i - bias)) >> 8 : 0);
            if (o > 255) {
                o = 255;
            }
            curve[cur][i] = (u32)o * 0x01010101u;
        }
        sceKernelDcacheWritebackRange(curve[cur], sizeof curve[cur]);
    }
    bat_flush();
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDepthMask(GU_TRUE);
    ge_clut_pre();
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(32, curve[cur]);
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(GU_PSM_T32, 0, 0);
    sceGuTexImage(0, 512, 512, RE4_FB_STRIDE, (void *)(0x04000000u + (u32)gx_draw_fb));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    struct Q {
        s16 u, v, x, y, z;
    } *q = sceGuGetMemory(2 * (SCR_W / 32) * sizeof(struct Q));
    for (int i = 0; i < SCR_W / 32; i++) {
        s16 x = (s16)(i * 32);
        q[2 * i] = (struct Q){x, 0, x, 0, 0};
        q[2 * i + 1] = (struct Q){(s16)(x + 32), SCR_H, (s16)(x + 32), SCR_H, 0};
    }
    for (int c = 0; c < 3; c++) {
        sceGuClutMode(GU_PSM_8888, 8 * c, 0xff, 0);
        sceGuPixelMask(~(0xffu << (8 * c)));
        sceGuTexFlush();
        sceGuTexSync();
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2 * (SCR_W / 32), 0, q);
    }
    sceGuPixelMask(0);
    sceGuTexFlush();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_DITHER);
    shadows_reset();
    mesh_forget();
    return 1;
}
void GXCopyTex(void *dst, u8 clear)
{
    GXC();
    (void)clear;
    int made = copy_make(dst);
    /* a copy not made (depth / intensity formats) overwrites the GameCube buffer: the colour copy is gone. The game's
     * effects share one temp buffer (TmpBuf.cpp): filter03's depth copy came after IdShimmerTrans' colour copy, and its
     * five blur passes drew the frame back over itself, shifted (the r102 ghost) */
    if (!made && dst == cp_owner) {
        cp_owner = 0;
    }
    for (int i = 0; i < 8; i++) {
        if (copy_dst[i] == dst) {
            copy_frame[i] = st_frames;
            return;
        }
        if (!copy_dst[i]) {
            copy_dst[i] = dst;
            copy_frame[i] = st_frames;
            glue_log("gx: GXCopyTex destination %p (%s) src %u %u %u %u dst %u x %u fmt %u mip %u clear %u from %08x\n",
                     dst, made ? "copied" : "not copied", cp_src[0], cp_src[1], cp_src[2], cp_src[3], cp_dst[0],
                     cp_dst[1], cp_dst[2], cp_mip, clear, (u32)__builtin_return_address(0));
            return;
        }
    }
}
void GXClearBoundingBox(void) { GXC(); }
void GXInvalidateVtxCache(void) { GXC(); }
void GXInvalidateTexAll(void) { GXC(); }

static u8 fifo_obj[0x80];
void *GXInit(void *base, u32 size)
{
    GXC();
    (void)base;
    (void)size;
    gu_init();
    return fifo_obj;
}

/* ------------------------------------------------------------------ vertex format state */
/* tracked again for the immediate path (GXBegin: 2D, HUD, manual, codec, text, effects) */
static u8 vcd[26]; /* GX_VA_* -> GX_NONE / DIRECT / INDEX8 / INDEX16 */
typedef struct {
    u8 cnt, type, frac;
} Vat;
static Vat vat[8][26];
static const u8 *arr_base[26];
static u8 arr_stride[26];
static f32 texmtx[10][3][4];
typedef struct {
    u8 func, src;
    u8 mtx;
} TexGen;
static TexGen texgen[8];
static int ntexgen = 1, nchans = 1, ntev = 1;
typedef struct {
    u8 coord, map, chan;
    u8 ca, cb, cc, cd, aa, ab, ac, ad;
    u8 kcsel, kasel;
    u8 cscale, cbias;
} Tev;
static Tev tev[16];
static GXColor tevreg[4], kreg[4];
static TexObj bound[8];
static int bound_ok[8];
/* bumped by the vertex descriptor / format setters (decode_verts' attribute table) */
static u32 vtx_gen = 1;
void GXClearVtxDesc(void)
{
    GXC();
    for (int a = 0; a < 26; a++) {
        if (vcd[a]) {
            vcd[a] = 0;
            vtx_gen++;
        }
    }
}
void GXSetVtxDesc(int attr, int type)
{
    GXC();
    if (attr == 25) {
        attr = 10;
    }
    if (attr >= 0 && attr < 26 && vcd[attr] != (u8)type) {
        vcd[attr] = (u8)type;
        vtx_gen++;
    }
}
void GXSetVtxAttrFmt(int fmt, int attr, int cnt, int type, u8 frac)
{
    GXC();
    if (attr == 25) {
        attr = 10;
        cnt = 1;
    }
    if (fmt >= 0 && fmt < 8 && attr >= 0 && attr < 26) {
        Vat *v = &vat[fmt][attr];
        if (v->cnt != (u8)cnt || v->type != (u8)type || v->frac != frac) {
            v->cnt = (u8)cnt;
            v->type = (u8)type;
            v->frac = frac;
            vtx_gen++;
        }
    }
}
void GXSetArray(int attr, void *base, u8 stride)
{
    GXC();
    if (attr == 25) {
        attr = 10;
    }
    if (attr >= 0 && attr < 26) {
        arr_base[attr] = base;
        arr_stride[attr] = stride;
    }
}

/* ------------------------------------------------------------------ matrices, viewport */
/* World-space lighting: commonModelTrans (prep.py) hands over the camera (view) and model matrices of the model it is
 * about to load as position matrix 0 (the product). dl_draw then sets GU_VIEW = view and GU_MODEL = model, and the
 * lights go in as world-space positions (the game's are in view space: gview_inv), so the GE light registers stay the
 * same while the camera moves. Any other GXLoadPosMtxImm(0) (rooms, effects) drops the split: view stays the identity,
 * lights in view space. */
static f32 gview[3][4], gmodel[3][4], gview_inv[3][4];
static u32 gview_epoch;
static int split_pending, split_valid;
/* mtx_epoch: bumped by every position matrix 0 load (dl_draw skips its GU_VIEW / GU_MODEL work while it stays);
 * sel_epoch: bumped when the selected lights are recomputed */
static u32 mtx_epoch = 1, sel_epoch = 1;
void glue_gx_view_model(const f32 v[3][4], const f32 m[3][4])
{
    /* the camera is the same for every model of a frame: the inverse is kept */
    static int inv_ok;
    memcpy(gmodel, m, sizeof gmodel);
    if (inv_ok && eqw(gview, v, sizeof gview)) {
        split_pending = 1;
        return;
    }
    memcpy(gview, v, sizeof gview);
    ++gview_epoch;
    inv_ok = 0;
    f32 a = v[0][0], b = v[0][1], c = v[0][2], d = v[1][0], e = v[1][1], f = v[1][2], g = v[2][0], h = v[2][1],
        i = v[2][2];
    f32 det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (det > -1e-12f && det < 1e-12f) {
        split_pending = 0;
        return;
    }
    f32 r = 1.0f / det;
    f32 iv[3][3] = {{(e * i - f * h) * r, (c * h - b * i) * r, (b * f - c * e) * r},
                    {(f * g - d * i) * r, (a * i - c * g) * r, (c * d - a * f) * r},
                    {(d * h - e * g) * r, (b * g - a * h) * r, (a * e - b * d) * r}};
    for (int k = 0; k < 3; k++) {
        for (int j = 0; j < 3; j++) {
            gview_inv[k][j] = iv[k][j];
        }
        gview_inv[k][3] = -(iv[k][0] * v[0][3] + iv[k][1] * v[1][3] + iv[k][2] * v[2][3]);
    }
    split_pending = 1;
    inv_ok = 1;
}
static inline int split_now(void) { return world_light && split_valid && cur_pnmtx == 0; }
void GXLoadPosMtxImm(const f32 m[3][4], u32 id)
{
    GXC();
    if (id == 0) {
        split_valid = split_pending;
        split_pending = 0;
        mtx_epoch++;
    }
    if (id / 3 < 10) {
        memcpy(posmtx[id / 3], m, sizeof posmtx[0]);
        box_epoch++;
    }
}
void GXLoadNrmMtxImm(const f32 m[3][4], u32 id)
{
    GXC();
    (void)m;
    (void)id;
}
void GXLoadTexMtxImm(const f32 m[][4], u32 id, int type)
{
    GXC();
    if (id >= 30 && id < 60) {
        int k = (id - 30) / 3;
        memset(texmtx[k], 0, sizeof texmtx[k]);
        memcpy(texmtx[k], m, (type == 1 ? 2 : 3) * 4 * sizeof(f32));
        if (type == 1) {
            texmtx[k][2][2] = 1;
        }
    }
}
void GXSetCurrentMtx(u32 id)
{
    GXC();
    cur_pnmtx = id / 3 < 10 ? (int)(id / 3) : 0;
}

void GXSetProjection(const f32 m[4][4], int type)
{
    /* the same projection (per model, per glyph): no batch break */
    if (proj_type == type && eqw(proj, m, sizeof proj)) {
        gxc_n++;
        return;
    }
    GXC();
    /* the letterbox mapping depends on the projection type */
    box_epoch++;
    memcpy(proj, m, sizeof proj);
    if (proj_type != type) {
        st_gen++;
    }
    proj_type = type;
    proj_dirty = 1;
    vp_dirty = 1;
}
void GXGetProjectionv(f32 *p)
{
    GXC();
    p[0] = (f32)proj_type;
    p[1] = proj[0][0];
    p[3] = proj[1][1];
    p[5] = proj[2][2];
    p[6] = proj[2][3];
    if (proj_type == 0) {
        p[2] = proj[0][2];
        p[4] = proj[1][2];
    } else {
        p[2] = proj[0][3];
        p[4] = proj[1][3];
    }
}
/* mov.c: this frame is gameplay letterbox without a 3D draw */
void glue_band_force(void)
{
    band_now = 1;
    vp_dirty = 1;
}
void GXSetViewport(f32 l, f32 t, f32 w, f32 h, f32 n, f32 f)
{
    GXC();
    if (vp[0] == l && vp[1] == t && vp[2] == w && vp[3] == h && vp[4] == n && vp[5] == f) {
        return;
    }
    vp[0] = l;
    vp[1] = t;
    vp[2] = w;
    vp[3] = h;
    vp[4] = n;
    vp[5] = f;
    vp_dirty = 1;
}
void GXSetViewportJitter(f32 l, f32 t, f32 w, f32 h, f32 n, f32 f, u32 field)
{
    GXC();
    (void)field;
    GXSetViewport(l, t, w, h, n, f);
}
void GXGetViewportv(f32 *v)
{
    GXC();
    memcpy(v, vp, sizeof vp);
}
void GXSetScissor(u32 l, u32 t, u32 w, u32 h)
{
    GXC();
    if (sc[0] == l && sc[1] == t && sc[2] == w && sc[3] == h) {
        return;
    }
    sc[0] = l;
    sc[1] = t;
    sc[2] = w;
    sc[3] = h;
    vp_dirty = 1;
}
void GXProject(f32 x, f32 y, f32 z, const f32 m[3][4], const f32 *pm, const f32 *v, f32 *sx, f32 *sy, f32 *sz)
{
    GXC();
    f32 ex = m[0][0] * x + m[0][1] * y + m[0][2] * z + m[0][3];
    f32 ey = m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3];
    f32 ez = m[2][0] * x + m[2][1] * y + m[2][2] * z + m[2][3];
    f32 xc, yc, zc, wc;
    if (pm[0] == 0.0f) {
        xc = ex * pm[1] + ez * pm[2];
        yc = ey * pm[3] + ez * pm[4];
        zc = pm[6] + ez * pm[5];
        wc = 1.0f / -ez;
    } else {
        xc = ex * pm[1] + pm[2];
        yc = ey * pm[3] + pm[4];
        zc = ez * pm[5] + pm[6];
        wc = 1.0f;
    }
    *sx = v[2] / 2 + v[0] + wc * xc * v[2] / 2;
    *sy = v[3] / 2 + v[1] - wc * yc * v[3] / 2;
    *sz = v[5] + wc * zc * (v[5] - v[4]);
}
void GXPeekZ(u16 x, u16 y, u32 *z)
{
    GXC();
    (void)x;
    (void)y;
    *z = 0xFFFFFF;
}

/* ------------------------------------------------------------------ pixel state */
void GXSetBlendMode(int type, int s, int d, int op)
{
    GXC();
    SETS(blend_type, type);
    SETS(blend_src, s);
    SETS(blend_dst, d);
    blend_op = op;
}
void GXSetAlphaCompare(int c0, u8 r0, int op, int c1, u8 r1)
{
    GXC();
    SETS(ac_comp0, c0);
    SETS(ac_ref0, r0);
    SETS(ac_op, op);
    SETS(ac_comp1, c1);
    SETS(ac_ref1, r1);
}
void GXSetZMode(u8 en, int func, u8 upd)
{
    GXC();
    SETS(z_en, en);
    SETS(z_func, func);
    SETS(z_upd, upd);
}
void GXSetZCompLoc(u8 b)
{
    GXC();
    (void)b;
}
void GXSetColorUpdate(u8 e)
{
    GXC();
    SETS(col_upd, e);
}
void GXSetAlphaUpdate(u8 e)
{
    GXC();
    alp_upd = e;
}
/* face culling: GX_CULL_FRONT 1 / BACK 2 with clockwise (on screen) as the GX front; the GE keeps the faces of the
 * sceGuFrontFace order. cull_flip swaps it if the winding through the projection turns out reversed. */
static int cull_mode, cull_flip;
static void chan_set(int k, u8 en, int amb, int mat, u32 mask, int diff, int attn);
/* game/trans.cpp ModelRender: its fixed state as one call before the model (alpha compare off, z mode
 * 0 / 1 / 2, alpha update) and one after (shaderReset's channels and alpha compare, alpha update off), ~9 GX calls a
 * model less */
void glue_model_begin(int zmode, int aupd)
{
    SETS(ac_comp0, 7);
    SETS(ac_ref0, 0);
    SETS(ac_op, 1);
    SETS(ac_comp1, 7);
    SETS(ac_ref1, 0);
    if (zmode >= 0 && zmode <= 2) {
        SETS(z_en, 1);
        SETS(z_func, zmode == 2 ? 7 : 3);
        SETS(z_upd, zmode == 0);
    }
    if (aupd) {
        alp_upd = 1;
    }
}
void glue_model_end(int aupd)
{
    if (aupd) {
        alp_upd = 0;
    }
    chan_set(0, 0, 0, 0, 0, 0, 2);
    chan_set(1, 0, 0, 0, 0, 0, 2);

    SETS(ac_comp0, 7);
    SETS(ac_ref0, 0);
    SETS(ac_op, 1);
    SETS(ac_comp1, 7);
    SETS(ac_ref1, 0);
}
void GXSetCullMode(int m)
{
    GXC();
    SETS(cull_mode, m & 3);
}
void GXSetLineWidth(u8 w, int t)
{
    GXC();
    (void)w;
    (void)t;
}
void GXEnableTexOffsets(int c, u8 l, u8 p)
{
    GXC();
    (void)c;
    (void)l;
    (void)p;
}
/* fog: the GE fogs by view depth, like the GX's perspective fog types (start / end in eye units) */
static int fog_on;
/* fog_gs/ge: the game's fog fitted to the cull distance (fog_fit) */
static f32 fog_s, fog_e, fog_gs, fog_ge;
static f32 fog_os; /* the start that decides the W1 ramp (fog_fit) */
extern f32 glue_dl_far;
/* Fog hides the draw-distance cut (re4dc idea): the game's linear fog keeps its value 5000 units before the
 * cull distance and reaches 100 % at it. The GE fog is one linear ramp, so the faint fog nearer than that is lost. */
static void fog_fit(void)
{
    f32 s = fog_s, e = fog_e, far = glue_dl_far;
    if (far > fog_os) {
        if (e > far && fog_ramp) {
            s = fog_os;
        }
    } /* else the haze below, no ramp */
    else {
        fog_gs = s;
        fog_ge = e;
        return;
    }
    /* the game's fog start kept, full fog at the cull distance (moving the start out to meet the cull
     * distance took the haze off everything nearer: r101 3161 -> 16870, distant trees black, scenes far too dark) */
    if (e > far && fog_ramp && far > s) {
        e = far;
        /* W1: a short cut distance makes the game's ramp (village start -7 m) nearly solid near the camera:
         * the start moves out to 30 % of the distance (closer fog wall, a deliberate concession) */
        if (!(re4_worldoff & 2) && s < far * 0.3f) {
            s = far * 0.3f;
        }
    }
    fog_gs = s;
    fog_ge = e;
}
static u32 fog_col;
static int fog_ramp_on(void) { return fog_on && fog_ramp && fog_ge < fog_e; }
static u32 fog_col_now(void) { return fog_col; }
/* the cull distance comes before the game's fog end */
static int fog_cut_on(void) { return fog_on && fog_e > glue_dl_far; }
void GXSetFog(int type, f32 s, f32 e, f32 n, f32 f, GXColor c)
{
    GXC();
    (void)n;
    (void)f;
    st_gen++;
    fog_on = type != 0 && e > s;
    fog_s = s;
    fog_e = e;
    fog_col = (u32)c.b << 16 | (u32)c.g << 8 | c.r;
    fog_os = (type & 7) >= 4 ? s + (e - s) * 0.1f : s;
    /* from the PS2 code (set_parameter__8FILTER0C 0x216510: a depth-indexed fog filter over the picture):
     * type 4: fog = 1.1 - 0.11 / (x + 0.1), x = (z - s) / (e - s); every other type linear s..e. Here the GE's line
     * through the curve at 400 and at the W1 draw distance. It was linear over 10..80 % of s..e: r40b's haze
     * (-8010..572615) started at 50 m, blacks stayed black (PS2 p5 19 15 13). Rooms whose old start is inside the draw
     * distance keep the W1 ramp */
    if ((type & 7) == 4 && fog_on) {
        f32 z0 = 400.0f, z1 = re4_w1_far, x0 = (z0 - s) / (e - s), x1 = (z1 - s) / (e - s);
        f32 f0 = x0 > 0.0f ? 1.1f - 0.11f / (x0 + 0.1f) : 0.0f, f1 = x1 > 0.0f ? 1.1f - 0.11f / (x1 + 0.1f) : 0.0f;
        if (f1 > 1.0f) {
            f1 = 1.0f;
        }
        if (f1 - f0 > 0.001f) {
            f32 k = (z1 - z0) / (f1 - f0);
            fog_s = z0 - f0 * k;
            fog_e = fog_s + k;
        }
    }
    fog_fit();
}

/* ------------------------------------------------------------------ channels, TEV */
void GXSetNumChans(u8 n)
{
    GXC();
    nchans = n;
}
/* channels: COLOR0 0, COLOR1 1, ALPHA0 2, ALPHA1 3, COLOR0A0 4, COLOR1A1 5 */
void GXSetChanMatColor(int ch, GXColor c)
{
    GXC();
    GXColor *m = &matc[ch == 1 || ch == 3 || ch == 5];
    GXColor o = *m;
    if (ch == 2 || ch == 3) {
        m->a = c.a;
    } else if (ch == 0 || ch == 1) {
        m->r = c.r;
        m->g = c.g;
        m->b = c.b;
    } else {
        *m = c;
    }
    if (m->r != o.r || m->g != o.g || m->b != o.b || m->a != o.a) {
        mat_gen++;
    }
}
void GXSetChanAmbColor(int ch, GXColor c)
{
    GXC();
    if (ch == 4 || ch == 0) {
        setm_col(&ambc[0], c);
    }
    if (ch == 5 || ch == 1) {
        setm_col(&ambc[1], c);
    }
}
void GXSetChanCtrl(int ch, u8 en, int amb, int mat, u32 mask, int diff, int attn)
{
    GXC();
    int k = ch == 4 ? 0 : ch == 5 ? 1 : ch;
    if (k == 0 && (chan_matsrc[0] != (u8)mat || chan_light[0] != en || chan_ambsrc[0] != (u8)amb ||
                   chan_mask[0] != (u8)mask || chan_diff[0] != (u8)diff || chan_attn[0] != (u8)attn)) {
        mat_gen++;
    }
    if (k >= 0 && k < 4) {
        chan_matsrc[k] = (u8)mat;
        chan_light[k] = en;
        chan_ambsrc[k] = (u8)amb;
        chan_mask[k] = (u8)mask;
        chan_diff[k] = (u8)diff;
        chan_attn[k] = (u8)attn;
    }
    if (ch == 4) {
        chan_matsrc[2] = (u8)mat;
        chan_light[2] = en;
        chan_ambsrc[2] = (u8)amb;
        chan_mask[2] = (u8)mask;
        chan_diff[2] = (u8)diff;
        chan_attn[2] = (u8)attn;
    }
    if (ch == 5) {
        chan_matsrc[3] = (u8)mat;
        chan_light[3] = en;
        chan_ambsrc[3] = (u8)amb;
        chan_mask[3] = (u8)mask;
        chan_diff[3] = (u8)diff;
        chan_attn[3] = (u8)attn;
    }
}
void GXSetNumTexGens(u8 n)
{
    GXC();
    ntexgen = n;
}
void GXSetTexCoordGen2(int dst, int func, int src, u32 mtx, u8 norm, u32 pt)
{
    GXC();
    (void)norm;
    (void)pt;
    if (dst >= 0 && dst < 8) {
        texgen[dst].func = (u8)func;
        texgen[dst].src = (u8)src;
        texgen[dst].mtx = (u8)mtx;
    }
}
void GXSetNumTevStages(u8 n)
{
    GXC();
    ntev = n ? n : 1;
}
void GXSetTevOrder(int s, int coord, int map, int chan)
{
    GXC();
    if (s >= 0 && s < 16) {
        tev[s].coord = (u8)coord;
        tev[s].map = (u8)map;
        tev[s].chan = (u8)chan;
    }
}
void GXSetTevColorIn(int s, int a, int b, int c, int d)
{
    GXC();
    if (s >= 0 && s < 16) {
        tev[s].ca = a;
        tev[s].cb = b;
        tev[s].cc = c;
        tev[s].cd = d;
    }
}
void GXSetTevAlphaIn(int s, int a, int b, int c, int d)
{
    GXC();
    if (s >= 0 && s < 16) {
        tev[s].aa = a;
        tev[s].ab = b;
        tev[s].ac = c;
        tev[s].ad = d;
    }
}
void GXSetTevColorOp(int s, int op, int bias, int scale, u8 clamp, int out)
{
    GXC();
    (void)op;
    (void)clamp;
    (void)out;
    if (s >= 0 && s < 16) {
        tev[s].cscale = (u8)scale;
        tev[s].cbias = (u8)bias;
    }
}
void GXSetTevAlphaOp(int s, int op, int bias, int scale, u8 clamp, int out)
{
    GXC();
    (void)s;
    (void)op;
    (void)bias;
    (void)scale;
    (void)clamp;
    (void)out;
}
/* GXSetTevOp modes: MODULATE 0, DECAL 1, BLEND 2, REPLACE 3, PASSCLR 4 (stage 0 takes the raster colour, later CPREV)
 */
void GXSetTevOp(int s, int mode)
{
    int prev = s == 0 ? 10 : 0, preva = s == 0 ? 5 : 0;
    switch (mode) {
    case 0:
        GXSetTevColorIn(s, 15, 8, prev, 15);
        GXSetTevAlphaIn(s, 7, 4, preva, 7);
        break;
    case 1:
        GXSetTevColorIn(s, prev, 8, 9, 15);
        GXSetTevAlphaIn(s, 7, 7, 7, preva);
        break;
    case 2:
        GXSetTevColorIn(s, prev, 12, 8, 15);
        GXSetTevAlphaIn(s, 7, 4, preva, 7);
        break;
    case 3:
        GXSetTevColorIn(s, 15, 15, 15, 8);
        GXSetTevAlphaIn(s, 7, 7, 7, 4);
        break;
    default:
        GXSetTevColorIn(s, 15, 15, 15, prev);
        GXSetTevAlphaIn(s, 7, 7, 7, preva);
        break;
    }
}
void GXSetTevColor(int id, GXColor c)
{
    GXC();
    if (id >= 0 && id < 4) {
        tevreg[id] = c;
    }
}
void GXSetTevKColor(int id, GXColor c)
{
    GXC();
    if (id >= 0 && id < 4) {
        kreg[id] = c;
    }
}
void GXSetTevKColorSel(int s, int sel)
{
    GXC();
    if (s >= 0 && s < 16) {
        tev[s].kcsel = sel;
    }
}
void GXSetTevKAlphaSel(int s, int sel)
{
    GXC();
    if (s >= 0 && s < 16) {
        tev[s].kasel = sel;
    }
}
void GXSetTevSwapMode(int s, int r, int t)
{
    GXC();
    (void)s;
    (void)r;
    (void)t;
}
void GXSetTevSwapModeTable(int t, int r, int g, int b, int a)
{
    GXC();
    (void)t;
    (void)r;
    (void)g;
    (void)b;
    (void)a;
}
void GXSetTevDirect(int s)
{
    GXC();
    (void)s;
}
void GXSetNumIndStages(u8 n)
{
    GXC();
    (void)n;
}
void GXSetIndTexOrder(int s, int c, int m)
{
    GXC();
    (void)s;
    (void)c;
    (void)m;
}
void GXSetIndTexCoordScale(int s, int a, int b)
{
    GXC();
    (void)s;
    (void)a;
    (void)b;
}
void GXSetIndTexMtx(int id, const f32 o[2][3], s8 e)
{
    GXC();
    (void)id;
    (void)o;
    (void)e;
}
void GXSetTevIndWarp(int s, int i, u8 so, u8 rm, int m)
{
    GXC();
    (void)s;
    (void)i;
    (void)so;
    (void)rm;
    (void)m;
}

/* ------------------------------------------------------------------ lights
 * The game's GXLightObj (0x40 bytes) is filled through these calls and loaded into slots with GXLoadLightObjImm. The
 * fields sit where the GameCube SDK puts them: colour +0x0C, angle attenuation a0..a2 +0x10, distance attenuation
 * k0..k2 +0x1C, position +0x28 (camera space), direction +0x34. dl_draw picks the 4 strongest of a draw's slots for the
 * GE (ge_lights, RE4 Lite: GE lighting with 4 lights); material() keeps the old colour-only estimate for the draws the
 * GE does not light (immediate draws, gxdbg 0x20). */
#define LO_COL 0x0C
#define LO_A 0x10
#define LO_K 0x1C
#define LO_POS 0x28
#define LO_DIR 0x34
static inline f32 *lo_f(void *l, int o) { return (f32 *)((u8 *)l + o); }
void GXInitLightAttn(void *l, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2)
{
    GXC();
    f32 *a = lo_f(l, LO_A), *k = lo_f(l, LO_K);
    a[0] = a0;
    a[1] = a1;
    a[2] = a2;
    k[0] = k0;
    k[1] = k1;
    k[2] = k2;
}
void GXInitLightAttnK(void *l, f32 k0, f32 k1, f32 k2)
{
    GXC();
    f32 *k = lo_f(l, LO_K);
    k[0] = k0;
    k[1] = k1;
    k[2] = k2;
}
void GXInitLightSpot(void *l, f32 c, int f) /* the SDK's spot functions as a0..a2 */
{
    GXC();
    f32 *a = lo_f(l, LO_A);
    if (c <= 0.0f || c > 90.0f) {
        f = 0;
    }
    f32 cr = cosf(c * 3.14159265f / 180.0f), d = (1.0f - cr) * (1.0f - cr);
    switch (f) {
    case 1:
        a[0] = -1000.0f * cr;
        a[1] = 1000.0f;
        a[2] = 0;
        break;
    case 2:
        a[0] = -cr / (1.0f - cr);
        a[1] = 1.0f / (1.0f - cr);
        a[2] = 0;
        break;
    case 3:
        a[0] = 0;
        a[1] = -cr / (1.0f - cr);
        a[2] = 1.0f / (1.0f - cr);
        break;
    case 4:
        a[0] = cr * (cr - 2.0f) / d;
        a[1] = 2.0f / d;
        a[2] = -1.0f / d;
        break;
    case 5:
        a[0] = -4.0f * cr / d;
        a[1] = 4.0f * (1.0f + cr) / d;
        a[2] = -4.0f / d;
        break;
    case 6:
        a[0] = 1.0f - 2.0f * cr * cr / d;
        a[1] = 4.0f * cr / d;
        a[2] = -2.0f / d;
        break;
    default:
        a[0] = 1.0f;
        a[1] = 0;
        a[2] = 0;
        break;
    }
}
/* reference distance r, brightness b there */
void GXInitLightDistAttn(void *l, f32 r, f32 b, int f)
{
    GXC();
    f32 *k = lo_f(l, LO_K);
    if (r < 0.0f || b <= 0.0f || b >= 1.0f) {
        f = 0;
    }
    switch (f) {
    case 1:
        k[0] = 1.0f;
        k[1] = (1.0f - b) / (b * r);
        k[2] = 0;
        break;
    case 2:
        k[0] = 1.0f;
        k[1] = 0.5f * (1.0f - b) / (b * r);
        k[2] = 0.5f * (1.0f - b) / (b * r * r);
        break;
    case 3:
        k[0] = 1.0f;
        k[1] = 0;
        k[2] = (1.0f - b) / (b * r * r);
        break;
    default:
        k[0] = 1.0f;
        k[1] = 0;
        k[2] = 0;
        break;
    }
}
void GXInitLightPos(void *l, f32 x, f32 y, f32 z)
{
    GXC();
    f32 *p = lo_f(l, LO_POS);
    p[0] = x;
    p[1] = y;
    p[2] = z;
}
void GXInitLightDir(void *l, f32 x, f32 y, f32 z)
{
    GXC();
    f32 *p = lo_f(l, LO_DIR);
    p[0] = x;
    p[1] = y;
    p[2] = z;
}
void GXInitLightColor(void *l, GXColor c)
{
    GXC();
    if (l) {
        *(GXColor *)((u8 *)l + LO_COL) = c;
    }
}
static GXColor light_col[8];
static u8 light_obj[8][0x40]; /* the objects as loaded into the slots */
/* game/trans_lit.cpp NatLight */
typedef struct {
    f32 pos[3], dir[3], a[3], k[3];
    u8 r, g, b, pad;
} NatLight;
static NatLight nat_l[8];
static f32 nat_view[3][4];
NatLight *glue_nat_lights(void) { return nat_l; }
static int nat_on; /* the lights came from glue_lights_native (world space) */
/* dl_draw's light selection, valid until a slot is loaded again */
static int sel_n = -1;
void GXLoadLightObjImm(void *l, u32 id)
{
    GXC();
    sel_n = -1;
    for (int n = 0; n < 8; n++) {
        if (id & (1u << n)) {
            setm_col(&light_col[n], *(const GXColor *)((const u8 *)l + LO_COL));
            memcpy(light_obj[n], l, 0x40);
        }
    }
    nat_on = 0;
}
/* GXSetChanCtrl without the call overhead (channel 0..3) */
static void chan_set(int k, u8 en, int amb, int mat, u32 mask, int diff, int attn)
{
    if (k == 0 && (chan_matsrc[0] != (u8)mat || chan_light[0] != en || chan_ambsrc[0] != (u8)amb ||
                   chan_mask[0] != (u8)mask || chan_diff[0] != (u8)diff || chan_attn[0] != (u8)attn)) {
        mat_gen++;
    }
    chan_matsrc[k] = (u8)mat;
    chan_light[k] = en;
    chan_ambsrc[k] = (u8)amb;
    chan_mask[k] = (u8)mask;
    chan_diff[k] = (u8)diff;
    chan_attn[k] = (u8)attn;
}
/* Native model lights: game/trans_lit.cpp LightSetModel hands its lights in world space with the
 * attenuation the GX light objects would get, plus the channel setup, in one call instead of ~12 GX calls a model.
 * lights_select reads them (no view round trip: world space as is when the view is split, else through the camera v).
 * Any GXLoadLightObjImm goes back to the GX slots. gxdbg 0x80000000: the game's GX path (A/B). */
int glue_nat_light(void) { return !(gx_dbg & 0x80000000u); }
void glue_lights_native(const NatLight *l, u32 mask, const f32 v[3][4], GXColor amb, GXColor mat, int selflit)
{
    sel_n = -1;
    nat_on = 1;
    /* trans_lit.cpp writes nat_l in place (glue_nat_lights) */
    if (l != nat_l) {
        memcpy(nat_l, l, sizeof nat_l);
    }
    memcpy(nat_view, v, sizeof nat_view);
    for (int n = 0; n < 8; n++) {
        if (mask & (1u << n)) {
            GXColor c = {l[n].r, l[n].g, l[n].b, 0x80};
            setm_col(&light_col[n], c);
        }
    }
    chan_set(0, 1, selflit, 0, mask, 2, 1);
    chan_set(2, 0, selflit, selflit, 0, 2, 2);
    if (!selflit) {
        setm_col(&ambc[0], amb);
    }
    setm_col(&matc[0], mat);
}

void GXInitTexObj(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip)
{
    GXC();
    TexObj *t = obj;
    memset(obj, 0, 0x20);
    /* levels wanted: GXInitTexObjLOD's max_lod narrows it */
    t->lv = mip ? 8 : 1;
    t->img = image;
    t->w = w;
    t->h = h;
    t->fmt = (u8)fmt;
    t->ws = (u8)ws;
    t->wt = (u8)wt;
}
void GXInitTexObjCI(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip, u32 tlut)
{
    GXC();
    GXInitTexObj(obj, image, w, h, fmt, ws, wt, mip);
    TexObj *t = obj;
    t->ci = 1;
    t->tlut = tlut;
}
void GXInitTexObjLOD(void *o, int a, int b, f32 c, f32 d, f32 e, u8 f, u8 g, int h)
{
    GXC();
    TexObj *t = o;
    (void)c;
    (void)f;
    (void)g;
    (void)h;
    /* the header's stamped filter / bias words (texPalette.c, texture.cpp) */
    if ((u32)a == TEX_STAMP) {
        union {
            f32 f;
            u32 u;
        } x = {e};
        t->key = (u32)b;
        t->desc = x.u;
    }
    if (t->lv > 1) {
        int n = (int)d + 1;
        t->lv = n < 1 ? 1 : n > 8 ? 8 : n;
    }
}
/* the GameCube returns the physical address and its callers (Espgen42/45 noise) add 0x80000000 for the cached mirror:
 * return img - 0x80000000 so that sum is img again. Returning img made it 0x8A..., a kernel address: an address-load
 * exception on the PSP (the ROOM 102 "hang"; PPSSPP does not enforce user/kernel). */
void *GXGetTexObjData(void *obj)
{
    GXC();
    return (void *)((u32)((TexObj *)obj)->img - 0x80000000u);
}
void GXInitTlutObj(void *obj, void *lut, int fmt, u16 n)
{
    GXC();
    TlutObj *t = obj;
    memset(obj, 0, 12);
    t->lut = lut;
    t->fmt = (u8)fmt;
    t->n = n;
}
void GXLoadTlut(void *obj, u32 name)
{
    GXC();
    if (name < 32) {
        tluts[name] = *(TlutObj *)obj;
    }
}
void GXLoadTexObj(void *obj, int id)
{
    GXC();
    if (id >= 0 && id < 8) {
        bound[id] = *(TexObj *)obj;
        bound_ok[id] = 1;
    }
}

static inline u32 rgba(u32 r, u32 g, u32 b, u32 a) { return a << 24 | b << 16 | g << 8 | r; }

/* Fixed-point mesh exponents fit in the normal float range. */
static inline f32 power_of_two(int exponent)
{
    union {
        u32 bits;
        f32 value;
    } scale;
    scale.bits = (u32)(127 + exponent) << 23;
    return scale.value;
}
static inline u16 rd16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }

static int pow2(int v)
{
    int p = 8;
    while (p < v) {
        p <<= 1;
    }
    return p;
}
#include "gx_tex.h"

/* ------------------------------------------------------------------ TEV reduction */
/* one input of the colour combiner */

/* ------------------------------------------------------------------ vertex decode */
typedef struct {
    f32 u, v;
    u32 c;
    f32 x, y, z;
} GeVtx;
static inline u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline f32 bef(const u8 *p)
{
    union {
        u32 u;
        f32 f;
    } x;
    x.u = be32(p);
    return x.f;
}

/* ------------------------------------------------------------------ GE state for a draw */
static const int zf[8] = {GU_NEVER, GU_GREATER, GU_EQUAL, GU_GEQUAL, GU_LESS, GU_NOTEQUAL, GU_LEQUAL, GU_ALWAYS};
static const int af[8] = {GU_NEVER, GU_LESS, GU_EQUAL, GU_LEQUAL, GU_GREATER, GU_NOTEQUAL, GU_GEQUAL, GU_ALWAYS};
static void blend_factor(int f, int is_src, int *gf, u32 *fix)
{
    *fix = 0;
    switch (f) {
    case 0:
        *gf = GU_FIX;
        *fix = 0;
        break;
    case 1:
        *gf = GU_FIX;
        *fix = 0xFFFFFF;
        break;
    case 2: *gf = GU_SRC_COLOR; break; /* src: dst colour / dst: src colour (same GE code) */
    case 3: *gf = GU_ONE_MINUS_SRC_COLOR; break;
    case 4: *gf = GU_SRC_ALPHA; break;
    case 5: *gf = GU_ONE_MINUS_SRC_ALPHA; break;
    case 6: *gf = GU_DST_ALPHA; break;
    default: *gf = GU_ONE_MINUS_DST_ALPHA; break;
    }
    (void)is_src;
}

static NR_COLD void apply_view_slow(void) /* projection / viewport changed: rare per draw */
{
    if (proj_dirty) {
        proj_dirty = 0;
        ScePspFMatrix4 m;
        f32 r2[4], p2[4] = {proj[2][0], proj[2][1], proj[2][2], proj[2][3]};
        int zmode = 0;
        if (proj_type == 0 && proj[2][2] != 0.0f) {
            /* RE4 Lite: the near plane at least dl_near_min. The GE (and PPSSPP) drop a whole triangle when a vertex in
             * front of the near plane lands outside the 4096-pixel window: big ground triangles under and beside a
             * near camera vanished (flat background showing through, the lower right on r101's path). A vertex
             * behind the near plane is clipped instead. GX: p22 = -n / (f - n), p23 = -f n / (f - n). */
            f32 n = p2[3] / (p2[2] - 1.0f), f = p2[3] / p2[2];
            if ((gx_dbg & 0x400000) && st_frames == gx_dbg_frame) {
                glue_log("gx: projection near %.1f far %.0f\n", n, f);
            }
            /* gameplay frames only (codec heads, examine, inventory keep theirs) */
            if ((band_now || band_prev) && n > 0.0f && n < dl_near_min && f > dl_near_min * 2) {
                f32 nc = near_draw ? NEAR_Z : dl_near_min;
                p2[2] = -nc / (f - nc);
                p2[3] = -f * nc / (f - nc);
                zmode = near_draw ? 2 : near_on;
            }
        }
        for (int k = 0; k < 4; k++) {
            r2[k] = 2 * p2[k] + proj[3][k]; /* GX z [-w, 0] -> GE [-w, w] */
        }
        m.x.x = proj[0][0];
        m.x.y = proj[1][0];
        m.x.z = r2[0];
        m.x.w = proj[3][0];
        m.y.x = proj[0][1];
        m.y.y = proj[1][1];
        m.y.z = r2[1];
        m.y.w = proj[3][1];
        m.z.x = proj[0][2];
        m.z.y = proj[1][2];
        m.z.z = r2[2];
        m.z.w = proj[3][2];
        m.w.x = proj[0][3];
        m.w.y = proj[1][3];
        m.w.z = r2[3];
        m.w.w = proj[3][3];
        sceGuSetMatrix(GU_PROJECTION, &m);
        if (zmode != ge_zmode) {
            ge_zmode = zmode;
            if (!zmode) {
                sceGuDepthRange(65535, 0);
            } else if (zmode == 1) {
                sceGuDepthRange(65535, 0);
                sceGuSendCommandf(0x44, -0.5f * NEAR_X);
                sceGuSendCommandf(0x47, 0.5f * NEAR_X);
            }
            /* 65535 at NEAR_Z, NEAR_X at dl_near_min: centre - scale, centre + scale x ndc(dl_near_min) */
            else {
                f32 t = 1.0f - 2.0f * NEAR_Z / dl_near_min, sc = (NEAR_X - 65535.0f) / (1.0f + t);
                sceGuSendCommandf(0x44, sc);
                sceGuSendCommandf(0x47, 65535.0f + sc);
                sceGuSendCommandi(0xD6, NEAR_X);
            }
        }
    }
    if (vp_dirty) {
        vp_dirty = 0;
        f32 sx = (f32)SCR_W / efb_w, sy = (f32)SCR_H / efb_h;
        /* The game letterboxes gameplay: full-frame 4:3 viewport, scissor rows 56..efb_h-55 (a 16:9 picture; GameCube
         * pixels are not square, so the band is 1.77:1 on a TV, like the PSP screen). In a frame with that letterbox
         * (this frame or the last one) every draw, the HUD included, maps the band to the whole 480 x 272: x 0.75,
         * y 272/337, nothing outside the band shows (the game's black bars fall outside). Frames without it (menus,
         * codec, manual, inventory) keep the full-frame mapping. gxdbg 0x100000 = the old letterbox. */
        int lbp = proj_type == 0 && sc[0] == 0 && sc[1] == 56 && (int)sc[2] == efb_w && (int)sc[3] == efb_h - 111 &&
                  vp[0] == 0 && vp[1] == 0 && (int)vp[2] == efb_w && (int)vp[3] == efb_h;
        if (lbp && !band_now) {
            band_now = 1;
        }
        int lb = (lbp || band_now || band_prev) && !(gx_dbg & 0x100000);
        /* test log */
        if (proj_type == 0 && (gx_dbg & 0x8000000) && st_frames % 120 == 5) {
            glue_log("gx: persp vp %.0f %.0f %.0f %.0f sc %u %u %u %u efb %d %d lb %d\n", vp[0], vp[1], vp[2], vp[3],
                     sc[0], sc[1], sc[2], sc[3], efb_w, efb_h, lb);
        }
        f32 sy2 = (f32)SCR_H / (efb_h - 111); /* the band's rows 56..efb_h-55 onto the 272 */
        vp_hw = vp[2] * sx * 0.5f;
        vp_hh = vp[3] * (lb ? sy2 : sy) * 0.5f;
        if (lb) {
            sceGuViewport(2048 - SCR_W / 2 + (int)((vp[0] + vp[2] / 2) * sx),
                          2048 - SCR_H / 2 + (int)((vp[1] + vp[3] / 2 - 56) * sy2), (int)(vp[2] * sx),
                          (int)(vp[3] * sy2));
            int x0 = (int)(sc[0] * sx), y0 = (int)((sc[1] - 56.0f) * sy2), x1 = (int)((sc[0] + sc[2]) * sx),
                y1 = (int)((sc[1] + sc[3] - 56.0f) * sy2 + 0.5f);
            sceGuScissor(x0 < 0 ? 0 : x0, y0 < 0 ? 0 : y0, x1 > SCR_W ? SCR_W : x1, y1 > SCR_H ? SCR_H : y1);
        } else {
            sceGuViewport(2048 - SCR_W / 2 + (int)((vp[0] + vp[2] / 2) * sx),
                          2048 - SCR_H / 2 + (int)((vp[1] + vp[3] / 2) * sy), (int)(vp[2] * sx), (int)(vp[3] * sy));
            int x0 = (int)(sc[0] * sx), y0 = (int)(sc[1] * sy), x1 = (int)((sc[0] + sc[2]) * sx),
                y1 = (int)((sc[1] + sc[3]) * sy);
            sceGuScissor(x0 < 0 ? 0 : x0, y0 < 0 ? 0 : y0, x1 > SCR_W ? SCR_W : x1, y1 > SCR_H ? SCR_H : y1);
        }
    }
}
static __attribute__((noinline)) void apply_state_slow(void);
static u32 as_last_gen;
static int as_last_dbg;
/* the per-draw check inline, the key compare and GE setters out of line (docs/profile.md P1) */
static inline void apply_state(void)
{
    if (__builtin_expect(proj_dirty | vp_dirty, 0)) {
        apply_view_slow();
    }
    /* no setter of the key's fields changed a value */
    if (st_shadow_ok && !st_cull_dirty && !st_alpha_dirty && as_last_gen == st_gen && as_last_dbg == gx_dbg) {
        hc_st++;
        return;
    }
    apply_state_slow();
}
static __attribute__((noinline)) void apply_state_slow(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    struct {
        int z_en, z_func, z_upd, col_upd, bt, bs, bd, cull, flip, fog, ac0, ar0, aop, ac1, ar1;
        f32 fs, fe;
        u32 fc;
    } k;
    static __typeof__(k) last;
    memset(&k, 0, sizeof k);
    k.z_en = z_en;
    k.z_func = z_func;
    k.z_upd = z_upd;
    k.col_upd = col_upd;
    k.bt = blend_type;
    k.bs = blend_src;
    k.bd = blend_dst;
    k.cull = cull_mode;
    k.flip = cull_flip;
    k.fog = fog_on && proj_type == 0;
    k.ac0 = ac_comp0;
    k.ar0 = ac_ref0;
    k.aop = ac_op;
    k.ac1 = ac_comp1;
    k.ar1 = ac_ref1;
    if (k.fog) {
        int ramp = z_en && z_upd;
        k.fs = ramp ? fog_gs : fog_s;
        k.fe = ramp ? fog_ge : fog_e;
        k.fc = fog_col;
    }
    int all = !gx_state_groups || !st_shadow_ok || as_last_dbg != gx_dbg;
    if (st_shadow_ok && !st_cull_dirty && !st_alpha_dirty && as_last_dbg == gx_dbg && eqw(&k, &last, sizeof k)) {
        as_last_gen = st_gen;
        return;
    }
    if (all || k.z_en != last.z_en || k.z_func != last.z_func || k.z_upd != last.z_upd) {
        if (z_en && !(gx_dbg & 4)) {
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDepthFunc(zf[z_func & 7]);
        } else {
            sceGuDisable(GU_DEPTH_TEST);
        }
        sceGuDepthMask(z_en && z_upd ? GU_FALSE : GU_TRUE);
    }
    if (all || k.col_upd != last.col_upd) {
        u32 mask = (col_upd ? 0 : 0x00FFFFFF) | 0xFF000000;
        sceGuPixelMask(mask);
    }
    if (all || k.bt != last.bt || k.bs != last.bs || k.bd != last.bd) {
        if ((blend_type == 1 || blend_type == 3) && !(gx_dbg & 2)) {
            int s, d;
            u32 fs, fd;
            blend_factor(blend_src, 1, &s, &fs);
            blend_factor(blend_dst, 0, &d, &fd);
            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(blend_type == 3 ? GU_REVERSE_SUBTRACT : GU_ADD, s, d, fs, fd);
        } else {
            sceGuDisable(GU_BLEND);
        }
    }
    if (all || st_cull_dirty || k.cull != last.cull || k.flip != last.flip) {
        if ((cull_mode == 1 || cull_mode == 2) && !(gx_dbg & 8)) {
            sceGuEnable(GU_CULL_FACE);
            sceGuFrontFace((cull_mode == 1) ^ cull_flip ? GU_CCW : GU_CW);
        } else {
            sceGuDisable(GU_CULL_FACE);
        }
    }
    if (all || k.fog != last.fog || k.fs != last.fs || k.fe != last.fe || k.fc != last.fc) {
        if (fog_on && proj_type == 0) {
            /* the ramp to the cull distance only for depth-writing draws (not the sky dome) */
            int ramp = z_en && z_upd;
            sceGuEnable(GU_FOG);
            sceGuFog(ramp ? fog_gs : fog_s, ramp ? fog_ge : fog_e, fog_col);
        } else {
            sceGuDisable(GU_FOG);
        }
    }
    if (all || st_alpha_dirty || k.ac0 != last.ac0 || k.ar0 != last.ar0 || k.aop != last.aop || k.ac1 != last.ac1 ||
        k.ar1 != last.ar1) {
        int c0 = ac_comp0 & 7, c1 = ac_comp1 & 7;
        int fn = c0, ref = ac_ref0;
        if (c0 == 7 && ac_op == 0) {
            fn = c1;
            ref = ac_ref1;
        }
        st_at_on = !(fn == 7 || (ac_op == 1 && (c0 == 7 || c1 == 7)) || (gx_dbg & 1));
        if (!st_at_on) {
            sceGuDisable(GU_ALPHA_TEST);
        } else {
            sceGuEnable(GU_ALPHA_TEST);
            sceGuAlphaFunc(af[fn], ref, 0xFF);
        }
    }
    last = k;
    as_last_dbg = gx_dbg;
    as_last_gen = st_gen;
    st_shadow_ok = 1;
    st_cull_dirty = st_alpha_dirty = 0;
}

/* The model path's GE state: trans.cpp ModelBatchDraw / NatModelRender and the foot shadows set depth, cull and
 * blend straight on the GE; no GX setters and no GX -> GE translation (apply_state_slow) per model. The GX shadow state
 * is marked stale, so the next draw that goes through apply_state sends its whole state again. */
/* nms_z / nms_cull: the last nr_model_state (nr.h nr_bb_flush) */
static int nr_state_native, nms_blend = -1, nms_z, nms_cull;
static int nms_add; /* the fog colour on the GE is black (additive model part) */
static void nms_blend_set(int b)
{
    /* trans.cpp blend_mode -> GX type, src, dst */
    static const signed char bl[5][3] = {{1, 4, 5}, {1, 4, 1}, {1, 1, 1}, {1, 2, 1}, {0, 1, 0}};
    if (b < 0 || b > 4) {
        b = 0;
    }
    if (b == nms_blend) {
        return;
    }
    nms_blend = b;
    if (bl[b][0] == 1 && !(gx_dbg & 2)) {
        int s, d;
        u32 fs, fd;
        blend_factor(bl[b][1], 1, &s, &fs);
        blend_factor(bl[b][2], 0, &d, &fd);
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, s, d, fs, fd);
    } else {
        sceGuDisable(GU_BLEND);
    }
}
/* zmode: cModel z_mode (0 test + write, 1 test, 2 always, else the current GX depth state); cull: GX cull mode; blend:
 * trans.cpp blend_mode (-1: none yet) */
void nr_model_state(int zmode, int cull, int blend)
{
    GXC(); /* ends an immediate batch (and counts) */
    nms_z = zmode;
    nms_cull = cull;
    int en = z_en, fn = z_func, upd = z_upd;
    /* 3: the sky (scroll.cpp SmxSetFlag): as 1, without fog */
    if (zmode >= 0 && zmode <= 3) {
        en = 1;
        fn = zmode == 2 ? 7 : 3;
        upd = zmode == 0;
    }
    /* depth, mask, fog and blend only when they differ from the last call and no other writer ran (ge_ext_gen);
     * nr draws in between change texture, alpha test and cull only. r2off bit 0x40000: always sent (old) */
    static u32 nms_gen = ~0u, nms_fc;
    static int nms_key = -1;
    static f32 nms_fs, nms_fe;
    /* W1: the sky stays in the fog that hides the cut */
    int fogon = fog_on && proj_type == 0 && (zmode != 3 || re4_w1_on);
    /* W1: backdrops without depth write need the short fog too, else they stand dark behind fully fogged houses (r103)
     */
    int ramp = en && (upd || (re4_w1_on && (zmode == 1 || zmode == 3)));
    f32 fs = ramp ? fog_gs : fog_s, fe = ramp ? fog_ge : fog_e;
    nms_add = 0;
    int key = (en && !(gx_dbg & 4)) | (fn & 7) << 1 | (en && upd) << 4 | (col_upd != 0) << 5 | fogon << 6;
    int same = nms_gen == ge_ext_gen && key == nms_key &&
               (!fogon || (fs == nms_fs && fe == nms_fe && fog_col == nms_fc)) && !(re4_r2off & 0x40000);
    if (!same) {
        if (en && !(gx_dbg & 4)) {
            sceGuEnable(GU_DEPTH_TEST);
            sceGuDepthFunc(zf[fn & 7]);
        } else {
            sceGuDisable(GU_DEPTH_TEST);
        }
        sceGuDepthMask(en && upd ? GU_FALSE : GU_TRUE);
        sceGuPixelMask((col_upd ? 0 : 0x00FFFFFF) | 0xFF000000);
        if (fogon) {
            sceGuEnable(GU_FOG);
            sceGuFog(fs, fe, fog_col);
        } else {
            sceGuDisable(GU_FOG);
        }
        nms_blend = -1;
        nms_gen = ge_ext_gen;
        nms_key = key;
        nms_fs = fs;
        nms_fe = fe;
        nms_fc = fog_col;
    }
    cull &= 3;
    if ((cull == 1 || cull == 2) && !(gx_dbg & 8)) {
        sceGuEnable(GU_CULL_FACE);
        sceGuFrontFace((cull == 1) ^ cull_flip ? GU_CCW : GU_CW);
    } else {
        sceGuDisable(GU_CULL_FACE);
    }
    sceGuDisable(GU_ALPHA_TEST);
    st_at_on = 0;
    nms_blend_set(blend < 0 ? 0 : blend);
    /* the GE no longer matches the GX shadow (apply_state sends everything next time) */
    st_shadow_ok = 0;
    nr_state_native = 1;
}
void nr_model_blend(int blend)
{
    /* additive: fades to black in the fog, as under the PS2's picture filter */
    int add = blend >= 1 && blend <= 3 && fog_on && proj_type == 0;
    nms_blend_set(blend);
    if (add != nms_add) {
        sceGuSendCommandi(207, add ? 0 : fog_col);
        nms_add = add;
        ge_ext_gen += add;
    }
}
void nr_model_done(void)
{
    nr_state_native = 0;
    st_shadow_ok = 0;
}

static int warned_mem, warned_list;
/* decode one batch from `p` and draw it; returns the stream bytes it used (-1: bad) */
/* the TEV reduction as one colour: tint (constant x material colour) and whether the vertex colour takes part.
 * Lit draws (a channel with lights, ambient from the register): `tint` carries the old colour-only estimate
 * (ambient + LIGHT_K x the lights, no directions) and mat_lit says the GE can light the draw: mat_tint is then the
 * material colour alone (dl_draw sets the GE lights and the ambient, mat_amb). */
#define LIGHT_K 0.7f

/* GE list memory for `need` bytes of vertices: near the end of the list, run it and start it again (the GE keeps
 * its state across lists; the list holds the commands as well as the vertices). 0 when it can never fit. */
static int ge_room(u32 need)
{
    if ((u32)sceGuCheckList() + need + 64 * 1024 <= sizeof gelist[0]) {
        return 1;
    }
    if (need + 128 * 1024 > sizeof gelist[0]) {
        if (!warned_mem++) {
            glue_log("gx: draw of %u bytes larger than the GE list, dropped\n", need);
        }
        return 0;
    }
    sceKernelDcacheWritebackAll();
    gsig_emit(0xFF000003u); /* frame end */
    kick_end();
    sceGuFinish();
    ge_wait(-1, __func__);
    sceGuStart(GU_DIRECT, gelist[cur_list]);
    kick_begin();
    ge_bytes = 0;
    proj_dirty = vp_dirty = model_dirty = 1;
    shadows_reset();
    gsig_emit(gsig_cur); /* the entry in progress continues */
    if (!warned_list++) {
        glue_log("gx: GE list full, restarted mid-frame\n");
    }
    return 1;
}

typedef struct {
    u32 mg, sg;
    int map, amap, hast, hasm, proj;
    TexObj t, m;
    TlutObj tl;
} BKey;

#include "gx_dl.h"
/* frustum + distance test of a static part's box (view space through the GX position matrix, the GX projection):
 * 1 = all eight corners outside one plane. The GE clips only at the near plane and drops a triangle with a vertex
 * outside its 4096-pixel window, so parts out of view are not sent at all. */
f32 glue_dl_far = 60000.0f;
f32 glue_scenery_far;      /* sceneryfar.txt: render-only kindid 2 cap; zero disables */
#define dl_far glue_dl_far /* draw distance (game units, view depth) */
f32 glue_dl_far_prop = 45000.0f;
/* RE4 Lite: shorter for parts under 12000 units (trees, rocks, props) */
#define dl_far_prop glue_dl_far_prop
static f32 dl_lod2_dist = 20000.0f;            /* past this view depth rigid parts draw their far2 stream */
/* was 14000 (60 fps goal: fewer triangles) */ /* RE4 Lite: past this view depth (nearest box corner) big static parts
                                                  use idx_lod */
static f32 dl_lod_dist = 8000.0f;
static int box_test(const f32 lo[3], const f32 hi[3], int small, f32 *depth);
/* Support-point AABB test: transform the four side planes once per model,
 * instead of transforming eight corners for every part. Depth remains the
 * nearest corner, so LOD selection retains its original conservative meaning. */
static int box_test_old(const f32 lo[3], const f32 hi[3], int small, f32 *depth)
{
    const f32(*m)[4] = posmtx[cur_pnmtx];
    f32 zmax = m[2][3], zmin = m[2][3];
    for (int k = 0; k < 3; k++) {
        zmax += m[2][k] * (m[2][k] >= 0 ? hi[k] : lo[k]);
        zmin += m[2][k] * (m[2][k] >= 0 ? lo[k] : hi[k]);
    }
    *depth = -zmax;
    if (proj_type != 0 || (gx_dbg & 0x400)) {
        return 0;
    }
    if (zmin > -1.0f + 0.01f || -zmax > (small ? dl_far_prop : dl_far) + 0.01f) {
        return 1;
    }
    for (int p = 0; p < 4; p++) {
        int axis = p / 2;
        f32 sign = (p & 1) ? -1.0f : 1.0f;
        f32 a = sign * proj[axis][axis], b = sign * proj[axis][2] - 1.0f, pl[4];
        for (int k = 0; k < 4; k++) {
            pl[k] = a * m[axis][k] + b * m[2][k];
        }
        f32 d = pl[3], mag = fabsf(d);
        for (int k = 0; k < 3; k++) {
            f32 v = pl[k] * (pl[k] >= 0 ? hi[k] : lo[k]);
            d += v;
            mag += fabsf(v);
        }
        if (d < -(0.01f + mag * 0.000001f)) {
            return 1;
        }
    }
    return 0;
}
/* box_test with a plane mask (step 2 of the CPU plan): bits 0-3 the side planes, 4 the near plane, 5 the far
 * distance. box_need_mask tests a model's whole box once; a plane its box is wholly inside cannot cull any of its
 * parts, so the part loop (nr_submit_rigid) tests only the planes the model box straddles. Mask 0 = depth only. */
static f32 bt_planes[4][4], bt_aplanes[4][3];
static inline void box_planes(const f32 (*m)[4])
{
    static u32 epoch;
    static int slot = -1;
    if (epoch == box_epoch && slot == cur_pnmtx) {
        return;
    }
    epoch = box_epoch;
    slot = cur_pnmtx;
    for (int p = 0; p < 4; p++) {
        int axis = p / 2;
        f32 sign = (p & 1) ? -1.0f : 1.0f;
        f32 a = sign * proj[axis][axis], b = sign * proj[axis][2] - 1.0f;
        for (int k = 0; k < 4; k++) {
            bt_planes[p][k] = a * m[axis][k] + b * m[2][k];
        }
        for (int k = 0; k < 3; k++) {
            bt_aplanes[p][k] = fabsf(bt_planes[p][k]);
        }
    }
}
static inline __attribute__((always_inline)) int box_test_mask(const f32 lo[3], const f32 hi[3], int small, f32 *depth,
                                                               u32 mask)
{
    /* A/B: the support-point test */
    if (__builtin_expect(re4_r2off & 0x10000, 0)) {
        return box_test_old(lo, hi, small, depth);
    }
    const f32(*m)[4] = posmtx[cur_pnmtx];
    /* centre / half-extent form, straight line (the support-point selects compiled to FPU<->GPR moves, device
     * cpusamp: box_test 0.6 ms a frame); the same tests up to rounding at the plane, the same 0.01 tolerance */
    f32 c0 = (lo[0] + hi[0]) * 0.5f, c1 = (lo[1] + hi[1]) * 0.5f, c2 = (lo[2] + hi[2]) * 0.5f;
    f32 e0 = (hi[0] - lo[0]) * 0.5f, e1 = (hi[1] - lo[1]) * 0.5f, e2 = (hi[2] - lo[2]) * 0.5f;
    f32 zc = m[2][0] * c0 + m[2][1] * c1 + m[2][2] * c2 + m[2][3];
    f32 zr = fabsf(m[2][0]) * e0 + fabsf(m[2][1]) * e1 + fabsf(m[2][2]) * e2;
    f32 zmax = zc + zr, zmin = zc - zr;
    *depth = -zmax;
    if (!mask || proj_type != 0 || (gx_dbg & 0x400)) {
        return 0;
    }
    if ((mask & 16) && zmin > -1.0f + 0.01f) {
        return 1;
    }
    if ((mask & 32) && -zmax > (small ? dl_far_prop : dl_far) + 0.01f) {
        return 1;
    }
    if (!(mask & 15)) {
        return 0;
    }
    box_planes(m);
    for (int p = 0; p < 4; p++) {
        if (!(mask & (1u << p))) {
            continue;
        }
        f32 d = bt_planes[p][0] * c0 + bt_planes[p][1] * c1 + bt_planes[p][2] * c2 + bt_planes[p][3];
        f32 r = bt_aplanes[p][0] * e0 + bt_aplanes[p][1] * e1 + bt_aplanes[p][2] * e2;
        if (d + r < -0.01f - (fabsf(d) + r) * 0.000001f) {
            return 1;
        }
    }
    return 0;
}
static int box_test(const f32 lo[3], const f32 hi[3], int small, f32 *depth)
{
    return box_test_mask(lo, hi, small, depth, 63);
}
/* the tests a part inside the box lo..hi still needs (box_test_mask's mask): a plane the whole box is inside (with
 * margin) is dropped */
static u32 box_need_mask(const f32 lo[3], const f32 hi[3])
{
    if (proj_type != 0 || (gx_dbg & 0x400) || (re4_r2off & 0x10000)) {
        return 63;
    }
    const f32(*m)[4] = posmtx[cur_pnmtx];
    f32 c0 = (lo[0] + hi[0]) * 0.5f, c1 = (lo[1] + hi[1]) * 0.5f, c2 = (lo[2] + hi[2]) * 0.5f;
    f32 e0 = (hi[0] - lo[0]) * 0.5f, e1 = (hi[1] - lo[1]) * 0.5f, e2 = (hi[2] - lo[2]) * 0.5f;
    f32 zc = m[2][0] * c0 + m[2][1] * c1 + m[2][2] * c2 + m[2][3];
    f32 zr = fabsf(m[2][0]) * e0 + fabsf(m[2][1]) * e1 + fabsf(m[2][2]) * e2;
    u32 need = 0;
    if (zc + zr > -1.0f) {
        need |= 16; /* a part could reach past the near plane */
    }
    if (-(zc - zr) > fminf(dl_far, dl_far_prop)) {
        need |= 32; /* a part could lie past the draw distance */
    }
    box_planes(m);
    for (int p = 0; p < 4; p++) {
        f32 d = bt_planes[p][0] * c0 + bt_planes[p][1] * c1 + bt_planes[p][2] * c2 + bt_planes[p][3];
        f32 r = bt_aplanes[p][0] * e0 + bt_aplanes[p][1] * e1 + bt_aplanes[p][2] * e2;
        if (d - r < (fabsf(d) + r) * 0.0001f + 1.0f) {
            need |= 1u << p; /* not wholly inside with margin */
        }
    }
    return need;
}

static inline int clip_on(void);
static inline int clip_on_e(const DlEnt *e);
static inline int clip_near_ok(void);

/* Guard-band clip (RE4 Lite, r101 ground holes). The GE clips only at the near plane and drops a whole triangle whose
 * vertex lands outside its 4096-pixel window, so a big ground triangle under or beside the camera vanishes (flat fog
 * grey showing through). Offline splitting (gemodel.py SPLIT) fixes the small triangles; a part that would grow over 3x
 * stays whole, and the triangles of such parts with an edge over CLIP_EDGE (view units: 4.7 x the 400 near plane of
 * gameplay frames; shorter edges cannot be dropped) are listed once per part (part_big). Every frame those few are
 * tested against the pyramid |ndc x| <= 0.9 x window, |ndc y| <= 0.9 x window; one with a vertex outside is clipped
 * against its four side planes (homogeneous, so triangles behind the camera go too) and drawn from a pool vertex list.
 * A triangle inside the pyramid stays inside after the GE's own near clip (convex). Only gameplay frames (near plane
 * 400) clip. gxdbg 0x40000 turns it off. */
#define CLIP_EDGE 1800.0f
#define CLIP_MAXNEW 8192
#define CLIP_GRP4 16 /* coarse group: 4 groups */
/* long triangles per group sphere (spatially sorted, part_big) */
#define CLIP_GRP 4
/* the guard band only matters when an edge of CLIP_EDGE view units can cover more than the GE's 4096-pixel window
 * (+-2048: 1808 px of the edge's length leaves room for its position): CLIP_EDGE x fx / near, fx = proj[0][0] x 240
 * half-screen pixels. A normal view stays below (the offline split at SPLIT = CLIP_EDGE already keeps the edges short);
 * aim zoom / the scope go above. */
static inline int clip_near_ok(void)
{
    f32 zn = proj[2][3] / (proj[2][2] - 1.0f);
    if (zn < dl_near_min) {
        zn = dl_near_min;
    }
    return CLIP_EDGE * proj[0][0] * 240.0f / zn > 1808.0f;
}
static inline int clip_on(void) { return !(gx_dbg & 0x40000) && proj_type == 0 && (band_now || band_prev); }
/* the clipper for this part: always for a part the offline split left whole (flag 0x20), else only when an edge can
 * reach the window */
static inline int clip_on_e(const DlEnt *e) { return clip_on() && ((e->h->flags & 0x20) || clip_near_ok()); }

/* GE lighting (RE4 Lite: the 4 strongest game lights per draw). The GE lights in "world" space, which here is the GX
 * camera space (GU_VIEW is the identity, GU_MODEL the GX position matrix), the space the game's light positions are in.
 * GX light = colour x a0 x spot(a1, a2) / (k0 + k1 d + k2 d^2) x N.L; the GE has no brightness factor, so a0 is folded
 * into the attenuation constants. gxdbg 0x20 goes back to the colour-only estimate. */
/* ex: its share of the ambient when it is not one of the four (colour x falloff at the part x 0.5 for the average N.L)
 */   /* att: the distance attenuation at the part's centre (0..1), for the one-colour estimate of rigid parts */
typedef struct {
    f32 pos[3], dir[3], c, l, q, cut;
    u32 col;
    u8 spot, slot;
    f32 att, ex[3];
} GeLight;
static GeLight sel_l[4], ge_l[4];
static u32 ge_amb, ge_diff = 0xFFFFFFFFu;

/* the lights beyond the GE's four, folded into the ambient (0..255 per channel) */
static f32 sel_extra[3];
static u32 sel_mask;
static int sel_split;
static __attribute__((noinline)) int lights_select_new(f32 bx, f32 by, f32 bz, u32 mask, int split);
static inline int lights_select_at(f32 bx, f32 by, f32 bz)
{
    u32 mask = chan_mask[0] & 0xFF;
    if (!mask) {
        return 0;
    }
    /* up to 4 lights: all of them, the same for every part until the game loads a slot (it does per model) */
    int split = split_now();
    /* once per model as on PS2 (LightSetModel picks by distance to the model): the selection made for the model's
     * first part stays until the next model loads its lights. lightpart.txt: the old per-part-box selection with more
     * than 4 lights */
    if (sel_n >= 0 && mask == sel_mask && sel_split == split && (!light_per_part || __builtin_popcount(mask) <= 4)) {
        return sel_n;
    }
    return lights_select_new(bx, by, bz, mask, split);
}
/* the common case (native world-space lights, split view) in a short loop: fnprof dev_fn4 showed lights_select_new
 * at 3700 cycles a call, 63 % memory stall, 28 I-cache misses a call (66 calls a frame). Scores first, a stable index
 * sort, then only the four kept lights are written. Same selection as the general path below (litslow.txt: that path
 * always). */
static __attribute__((noinline)) int lights_select_nat(f32 cx, f32 cy, f32 cz, u32 mask)
{
    f32 sc[8], br_[8], den_[8], cr_[8];
    u8 id[8];
    int m = 0;
    for (int i = 0; i < 8; i++) {
        if (!(mask & (1u << i))) {
            continue;
        }
        const NatLight *L = &nat_l[i];
        const f32 *a = L->a, *kk = L->k;
        f32 br = a[0], cr = 0.0f;
        if (a[1] != 0.0f || a[2] != 0.0f) {
            if (a[1] > 0.0f && a[2] == 0.0f && -a[0] / a[1] > 0.0f && -a[0] / a[1] < 1.0f) {
                cr = -a[0] / a[1];
                br = 1.0f;
            } else {
                br = a[0] + a[1] + a[2];
            }
        }
        f32 lum = (f32)(light_col[i].r + light_col[i].g + light_col[i].b);
        if (br <= 0.001f || lum <= 0.0f || !(br == br)) {
            continue;
        }
        f32 den = kk[0];
        if (kk[1] != 0.0f || kk[2] != 0.0f) {
            f32 dx = L->pos[0] - cx, dy = L->pos[1] - cy, dz = L->pos[2] - cz,
                dist = sqrtf(dx * dx + dy * dy + dz * dz);
            den += kk[1] * dist + kk[2] * dist * dist;
        }
        if (den <= 1e-6f) {
            den = 1e-6f;
        }
        f32 score = lum * br / den;
        /* stable: after the equal scores, as the general path inserts */
        int at = m;
        while (at > 0 && sc[at - 1] < score) {
            sc[at] = sc[at - 1];
            id[at] = id[at - 1];
            br_[at] = br_[at - 1];
            den_[at] = den_[at - 1];
            cr_[at] = cr_[at - 1];
            at--;
        }
        sc[at] = score;
        id[at] = (u8)i;
        br_[at] = br;
        den_[at] = den;
        cr_[at] = cr;
        m++;
    }
    int n = m < 4 ? m : 4;
    for (int j = 0; j < m; j++) {
        const NatLight *L = &nat_l[id[j]];
        const GXColor *c = &light_col[id[j]];
        f32 k0 = L->k[0] > 1e-6f ? L->k[0] : 1e-6f;
        f32 strength = br_[j] / k0, att = den_[j] > k0 ? k0 / den_[j] : 1.0f, se = strength * att * 0.5f;
        if (j >= 4) {
            sel_extra[0] += c->r * se;
            sel_extra[1] += c->g * se;
            sel_extra[2] += c->b * se;
            continue;
        }
        GeLight *g = &sel_l[j];
        memcpy(g->pos, L->pos, sizeof g->pos);
        memcpy(g->dir, L->dir, sizeof g->dir);
        g->cut = cr_[j];
        g->c = 1.0f;
        g->l = L->k[1] / k0;
        g->q = L->k[2] / k0;
        u32 cr8 = (u32)(c->r * strength), cg8 = (u32)(c->g * strength), cb8 = (u32)(c->b * strength);
        g->col = rgba(cr8 > 255 ? 255 : cr8, cg8 > 255 ? 255 : cg8, cb8 > 255 ? 255 : cb8, 255);
        g->spot = cr_[j] != 0.0f;
        g->att = att;
        g->ex[0] = c->r * se;
        g->ex[1] = c->g * se;
        g->ex[2] = c->b * se;
    }
    return sel_n = n;
}
/* a 32-entry per-model cache of this selection (key: mask, centre, the lights) measured 0.75 ms a frame SLOWER on the
 * device (marker A/B dev_bxc/bxl_1127: key copies and compares miss the D-cache), removed */

static __attribute__((noinline)) int lights_select_new(f32 bx, f32 by, f32 bz, u32 mask, int split)
{
    sel_mask = mask;
    sel_split = split;
    sel_epoch++;
    sel_extra[0] = sel_extra[1] = sel_extra[2] = 0.0f;
    if (nat_on && split && !light_slow) {
        return lights_select_nat(gmodel[0][0] * bx + gmodel[0][1] * by + gmodel[0][2] * bz + gmodel[0][3],
                                 gmodel[1][0] * bx + gmodel[1][1] * by + gmodel[1][2] * bz + gmodel[1][3],
                                 gmodel[2][0] * bx + gmodel[2][1] * by + gmodel[2][2] * bz + gmodel[2][3], mask);
    }
    f32(*m)[4] = posmtx[cur_pnmtx];
    if (nat_on && split) {
        m = gmodel; /* native lights are in world space */
    }
    f32 cx = m[0][0] * bx + m[0][1] * by + m[0][2] * bz + m[0][3],
        cy = m[1][0] * bx + m[1][1] * by + m[1][2] * bz + m[1][3],
        cz = m[2][0] * bx + m[2][1] * by + m[2][2] * bz + m[2][3];
    f32 sc[4] = {0, 0, 0, 0};
    const int sort_lights = (mask & (mask - 1)) != 0;
    int n = 0;
    for (int i = 0; i < 8; i++) {
        if (!(mask & (1u << i))) {
            continue;
        }
        const GXColor *c = &light_col[i];
        const f32 *a = (const f32 *)(light_obj[i] + LO_A), *kk = (const f32 *)(light_obj[i] + LO_K),
                  *p = (const f32 *)(light_obj[i] + LO_POS), *d = (const f32 *)(light_obj[i] + LO_DIR);
        f32 pv[3], dv[3];
        /* world space: as is when split (the box centre goes to world too), else into view space */
        if (nat_on) {
            a = nat_l[i].a;
            kk = nat_l[i].k;
            p = nat_l[i].pos;
            d = nat_l[i].dir;
            if (!split) {
                for (int j = 0; j < 3; j++) {
                    pv[j] = nat_view[j][0] * p[0] + nat_view[j][1] * p[1] + nat_view[j][2] * p[2] + nat_view[j][3];
                    dv[j] = nat_view[j][0] * d[0] + nat_view[j][1] * d[1] + nat_view[j][2] * d[2];
                }
                p = pv;
                d = dv;
            }
        }
        f32 br = a[0], cr = 0;
        int spot = 0;
        /* angle attenuation: the COS spot (a1 = 1 / (1 - cos), a0 = -cos a1) is a cone; the rest: its peak */
        if (a[1] != 0.0f || a[2] != 0.0f) {
            if (a[1] > 0.0f && a[2] == 0.0f && -a[0] / a[1] > 0.0f && -a[0] / a[1] < 1.0f) {
                spot = 1;
                cr = -a[0] / a[1];
                br = 1.0f;
            } else {
                br = a[0] + a[1] + a[2];
            }
        }
        f32 lum = (f32)(c->r + c->g + c->b);
        if (br <= 0.001f || lum <= 0.0f || !(br == br)) {
            continue;
        }
        f32 den = kk[0];
        if (!nat_on || kk[1] != 0.0f || kk[2] != 0.0f) {
            f32 dx = p[0] - cx, dy = p[1] - cy, dz = p[2] - cz;
            f32 dist = sqrtf(dx * dx + dy * dy + dz * dz);
            den = den + kk[1] * dist + kk[2] * dist * dist;
        }
        if (den <= 1e-6f) {
            den = 1e-6f;
        }
        f32 score = sort_lights ? lum * br / den : 0.0f;
        /* insert, strongest first */
        f32 k0 = kk[0] > 1e-6f ? kk[0] : 1e-6f;
        f32 strength = br / k0, att = den > k0 ? k0 / den : 1.0f;
        f32 se = strength * att * 0.5f, ex[3] = {c->r * se, c->g * se, c->b * se};
        int at = n < 4 ? n : 4;
        while (at > 0 && sc[at - 1] < score) {
            at--;
        }
        if (at >= 4) {
            for (int k = 0; k < 3; k++) {
                sel_extra[k] += ex[k];
            }
            continue;
        }
        /* the weakest of the four steps down to the ambient */
        if (n >= 4) {
            for (int k = 0; k < 3; k++) {
                sel_extra[k] += sel_l[3].ex[k];
            }
        }
        for (int j = (n < 4 ? n : 3); j > at; j--) {
            sc[j] = sc[j - 1];
            sel_l[j] = sel_l[j - 1];
        }
        sc[at] = score;
        GeLight *g = &sel_l[at];
        g->pos[0] = p[0];
        g->pos[1] = p[1];
        g->pos[2] = p[2];
        g->dir[0] = d[0];
        g->dir[1] = d[1];
        g->dir[2] = d[2];
        /* the GE clamps the attenuation to 1 (PPSSPP too): the factor at distance 0 (br / k0) scales the colour instead
         */
        g->cut = cr;
        g->c = 1.0f;
        g->l = kk[1] / k0;
        g->q = kk[2] / k0;
        u32 cr8 = (u32)(c->r * strength), cg8 = (u32)(c->g * strength), cb8 = (u32)(c->b * strength);
        g->col = rgba(cr8 > 255 ? 255 : cr8, cg8 > 255 ? 255 : cg8, cb8 > 255 ? 255 : cb8, 255);
        g->spot = (u8)spot;
        g->att = att;
        g->ex[0] = ex[0];
        g->ex[1] = ex[1];
        g->ex[2] = ex[2];
        if (n < 4) {
            n++;
        }
    }
    /* the game's lights are in view space: back to world space (GU_VIEW holds the camera) */
    if (split && !nat_on) {
        for (int j = 0; j < n; j++) {
            GeLight *g = &sel_l[j];
            f32 p0 = g->pos[0], p1 = g->pos[1], p2 = g->pos[2], d0 = g->dir[0], d1 = g->dir[1], d2 = g->dir[2];
            /* only spot lights use the direction (the point light default (0,0,1) is in view space and would change
             * with the camera): kept exact, a rounding at 1/1024 dimmed a spot-lit object by 20 % */
            f32 dn[3];
            for (int k = 0; k < 3; k++) {
                dn[k] = g->spot ? gview_inv[k][0] * d0 + gview_inv[k][1] * d1 + gview_inv[k][2] * d2 : 0.0f;
            }
            for (int k = 0; k < 3; k++) {
                /* rounded: the product with the inverse view differs in the last bits every frame, which would re-send
                 * the light registers */
                g->pos[k] = light_round
                                ? floorf((gview_inv[k][0] * p0 + gview_inv[k][1] * p1 + gview_inv[k][2] * p2 +
                                          gview_inv[k][3]) *
                                             8.0f +
                                         0.5f) *
                                      0.125f
                                : gview_inv[k][0] * p0 + gview_inv[k][1] * p1 + gview_inv[k][2] * p2 + gview_inv[k][3];
                g->dir[k] = dn[k];
            }
        }
    }
    return sel_n = n;
}

static int lights_select(const GeHead *h)
{
    f32 k = 0.5f / (f32)(1 << h->frac);
    return lights_select_at((h->bmin[0] + h->bmax[0]) * k, (h->bmin[1] + h->bmax[1]) * k,
                            (h->bmin[2] + h->bmax[2]) * k);
}
static void frag_2x(int on) /* the GE's colour doubling after the texture function */
{
    if (ge_2x == on) {
        return;
    }
    if (on) {
        sceGuEnable(GU_FRAGMENT_2X);
    } else {
        sceGuDisable(GU_FRAGMENT_2X);
    }
    ge_2x = on;
}
static void ge_lit_off(void)
{
    frag_2x(0);
    if (ge_lit_on == 0) {
        return;
    }
    sceGuDisable(GU_LIGHTING);
    ge_lit_on = 0;
}
static inline u32 col_mul(u32 c, f32 f) /* rgb x f, clamped; alpha kept */
{
    u32 r = (u32)((c & 0xFF) * f), g = (u32)((c >> 8 & 0xFF) * f), b = (u32)((c >> 16 & 0xFF) * f);
    return (c & 0xFF000000u) | (b > 255 ? 255 : b) << 16 | (g > 255 ? 255 : g) << 8 | (r > 255 ? 255 : r);
}
/* lighting on with the n selected lights and this ambient (the material is set by the caller); f scales the light
 * colours (the TEV scale left after the GE's doubling, clamped at 255) */
static NR_COLD u32 ge_lit_limit2(int n, u32 amb,
                                 f32 f) /* nrvar 2: GE cost: at most 2 GE lights and no overflow copies; lights 3+ and
                                         * what is over 255 go into the ambient at half strength (an average N.L) */
{
    int a[3] = {amb & 0xFF, amb >> 8 & 0xFF, amb >> 16 & 0xFF};
    for (int j = 0; j < n; j++) {
        for (int k = 0; k < 3; k++) {
            int v = (int)((sel_l[j].col >> (k * 8) & 0xFF) * f) - (j < 2 ? 255 : 0);
            if (v > 0) {
                a[k] += v / 2;
            }
        }
    }
    return (amb & 0xFF000000u) | (a[2] > 255 ? 255 : a[2]) << 16 | (a[1] > 255 ? 255 : a[1]) << 8 |
           (a[0] > 255 ? 255 : a[0]);
}
static f32 ge_f;
static u32 ge_sel_epoch;
/* (L1): the bound of the last send (ge_lr < 0: none, lights sent as points). staticoff 1: old. */
static f32 ge_lc[3], ge_lr = -1.0f;
static __attribute__((noinline)) void ge_lit_send(int n, f32 f);
/* the unchanged-lights check here, the register writes out of line (docs/profile.md P1) */
static void ge_lit_set_impl(int n, u32 amb, f32 f, int limit)
{
    /* nolight.txt probe: GE cost of lighting */
    if (__builtin_expect(gd_nolight, 0)) {
        if (ge_lit_on) {
            sceGuDisable(GU_LIGHTING);
            ge_lit_on = 0;
        }
        sceGuColor(amb);
        return;
    }
    if (__builtin_expect(limit == 2, 0)) {
        amb = ge_lit_limit2(n, amb, f);
        if (n > 2) {
            n = 2;
        }
    }
    if (ge_lit_on != 1) {
        sceGuEnable(GU_LIGHTING);
        ge_lit_on = 1;
    }
    if (amb != ge_amb || ge_nl < 0) {
        sceGuAmbient(amb);
        ge_amb = amb;
    }
    ge_lit_calls++;
    int bound_same = 1;
    if (n && !(re4_staticoff & 1)) {
        bound_same =
            lit_r == ge_lr && (lit_r < 0.0f || (lit_c[0] == ge_lc[0] && lit_c[1] == ge_lc[1] && lit_c[2] == ge_lc[2]));
    }
    if (ge_nl >= 0 && ge_nl == n && f == ge_f && bound_same &&
        (ge_sel_epoch == sel_epoch || eqw(ge_l, sel_l, n * sizeof(GeLight)))) {
        ge_sel_epoch = sel_epoch;
        if (!(re4_staticoff & 1)) {
            lit_r = -1.0f; /* the bound is used up, as after a send */
        }
        return;
    }
    ge_lit_send(n, f);
}
static __attribute__((noinline)) void ge_lit_send(int n, f32 f)
{
    static int ge_ns; /* GE light slots enabled */
    ge_lit_sent++;
    ge_sel_epoch = sel_epoch;
    ge_f = f;
    /* one slot per light, colour x f clamped at 255; what is over 255 goes into a free slot as a copy of the light */
    const GeLight *sg[4];
    u32 sc4[4];
    /* per light: its falloff when sent as directional (lit_bound), else 0 */
    f32 la[4];
    ScePspFVector3 ldir[4];
    for (int j = 0; j < n; j++) {
        const GeLight *g = &sel_l[j];
        la[j] = 0.0f;
        if (lit_r >= 0.0f && !g->spot) {
            f32 dx = g->pos[0] - lit_c[0], dy = g->pos[1] - lit_c[1], dz = g->pos[2] - lit_c[2],
                d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d > 0.0f && lit_r < lit_dir_thr * d) {
                f32 den = g->c + g->l * d + g->q * d * d;
                la[j] = den > 1.0f ? 1.0f / den : 1.0f;
                if (gx_light_recip) {
                    f32 inv = 1.0f / d;
                    ldir[j] = (ScePspFVector3){dx * inv, dy * inv, dz * inv};
                } else {
                    ldir[j] = (ScePspFVector3){dx / d, dy / d, dz / d};
                }
            }
        }
    }
    int ns = 0;
    for (int j = 0; j < n; j++) {
        sg[ns] = &sel_l[j];
        sc4[ns++] = col_mul(sel_l[j].col, la[j] > 0.0f ? f * la[j] : f);
    }
    /* GX lets the light colour x the length-2 normals exceed 255; the GE caps a light colour at 255: what is over goes
     * into a free slot as a copy of the light */
    for (int j = 0; j < n && ns < 4 && !gd_nocopy; j++) {
        int ex[3], any = 0;
        f32 fj = la[j] > 0.0f ? f * la[j] : f;
        for (int k = 0; k < 3; k++) {
            ex[k] = (int)((sel_l[j].col >> (k * 8) & 0xFF) * fj) - 255;
            if (ex[k] > 255) {
                ex[k] = 255;
            }
            if (ex[k] > 0) {
                any = 1;
            } else {
                ex[k] = 0;
            }
        }
        if (any) {
            sg[ns] = &sel_l[j];
            la[ns] = la[j];
            if (la[j] > 0.0f) {
                ldir[ns] = ldir[j];
            }
            sc4[ns++] = 0xFF000000u | ex[2] << 16 | ex[1] << 8 | ex[0];
        }
    }
    ge_lr = lit_r;
    ge_lc[0] = lit_c[0];
    ge_lc[1] = lit_c[1];
    ge_lc[2] = lit_c[2];
    lit_r = -1.0f;
    for (int j = 0; j < 4; j++) {
        if (j >= ns) {
            if (ge_nl < 0 || j < ge_ns) {
                *gu_list->current++ = (0x18u + j) << 24;
            }
            continue;
        }
        const GeLight *g = sg[j];
        /* directional: the colour carries the falloff, no attenuation */
        if (la[j] > 0.0f) {
            sceGuLight(j, GU_DIRECTIONAL, GU_DIFFUSE, &ldir[j]);
            sceGuLightColor(j, GU_DIFFUSE, sc4[j]);
            if (ge_nl < 0 || j >= ge_ns) {
                *gu_list->current++ = (0x18u + j) << 24 | 1; /* GU_LIGHT0 + j */
            }
            ge_l_dir++;
            continue;
        }
        ge_l_point++;
        ScePspFVector3 p = {g->pos[0], g->pos[1], g->pos[2]};
        sceGuLight(j, g->spot ? GU_SPOTLIGHT : GU_POINTLIGHT, GU_DIFFUSE, &p);
        if (g->spot) {
            ScePspFVector3 d = {g->dir[0], g->dir[1], g->dir[2]};
            sceGuLightSpot(j, &d, 1.0f, g->cut);
        }
        sceGuLightColor(j, GU_DIFFUSE, sc4[j]);
        sceGuLightAtt(j, g->c, g->l, g->q);
        if (ge_nl < 0 || j >= ge_ns) {
            *gu_list->current++ = (0x18u + j) << 24 | 1; /* GU_LIGHT0 + j */
        }
    }
    memcpy(ge_l, sel_l, n * sizeof(GeLight));
    ge_nl = n;
    ge_ns = ns;
}
/* GE lights per draw: 4 (the GE maximum); 2 = the old cheaper mode with the rest folded into the ambient (nrvar.txt
 * third digit 2) */
static int nr_lit_limit = 4;
static void ge_lit_set(int n, u32 amb, f32 f) { ge_lit_set_impl(n, amb, f, nr_lit_limit); }
static inline u32 mul_amb(u32 c, GXColor a)
{
    return (c & 0xFF000000u) | ((c >> 16 & 0xFF) * a.b / 255) << 16 | ((c >> 8 & 0xFF) * a.g / 255) << 8 |
           ((c & 0xFF) * a.r / 255);
}

/* draws a model part's list from its sidecar geometry: 1, or 0 for the general path (counted: st_dlfall) */
#if GX_SECT_PROF
#define DLS(i)                                \
    do {                                      \
        u32 n_ = sceKernelGetSystemTimeLow(); \
        dls_us[i] += n_ - dls_last;           \
        dls_last = n_;                        \
    } while (0)
#else
#define DLS(i) \
    do {       \
    } while (0)
#endif
/* GE skinning: the part's batches (<= 8 palette matrices each), the bone matrices from the model's palette copy:
 * X, Y, Z = the ROMtx columns a0-8, translation = a9-11 x 2^frac / 32768 (the GE reads s16 positions as s16 / 32768,
 * the CPU skinning (CalcSk1_x) worked on raw s16 with the translation x 2^frac); GU_MODEL stays the dyn parts' matrix
 */
/* what each GE bone slot holds (palette copy, matrix, frame, model scale) */
static struct {
    const u8 *pal;
    u32 mi, frame, frac;
} ge_bone[8];
#include "skin_packets.h"
/* skinned geometry goes to the eDRAM arena at its first draw. Before, every model of a loaded file (em10: 698
 * entries) took eDRAM at load: the arena was full and 93 of 2638 KB of drawn vertices a frame came from it (dev_154
 * gedump). draw[7] (the word after RET) marks the entry done. Safe to rewrite: the GE has never run these draw words
 * before. */
static void sk_promote(const DlEnt *e)
{
    if (!e->gpu_skin || e->gpu_skin[0].draw[7] || !vg_capacity) {
        return;
    }
    const SkHead *sk = e->sk;
    u32 nb = sk->nb_full + sk->nb_lod;
    for (u32 i = 0; i < nb; i++) {
        const SkBatch *b = &sk->b[i];
        u32 stride = ((b->nw + 1) & ~1u) + (e->h->flags & 1 ? 14 : 10);
        u32 *cmd = e->gpu_skin[i].draw;
        const void *vb = vram_geometry(e->gpu_skin[i].vb, b->nvert * stride);
        const void *ix = e->gpu_skin[i].idx ? vram_geometry(e->gpu_skin[i].idx, b->nidx * 2) : 0;
        e->gpu_skin[i].vb = vb; /* const struct: the entry is ours (load-time allocation) */
        if (ix) {
            u32 ia = (u32)ix;
            e->gpu_skin[i].idx = ix;
            cmd[1] = 0x10000000u | ((ia >> 8) & 0xF0000u);
            cmd[2] = 0x02000000u | (ia & 0xFFFFFFu);
        }
        u32 va = (u32)vb;
        cmd[3] = 0x10000000u | ((va >> 8) & 0xF0000u);
        cmd[4] = 0x01000000u | (va & 0xFFFFFFu);
    }
    e->gpu_skin[0].draw[7] = 1;
    sceKernelDcacheWritebackRange(e->gpu_skin, nb * sizeof *e->gpu_skin);
}
static __attribute__((noinline)) void sk_draw(const DlEnt *e, const u8 *pal, int lod, int vt, int frac)
{
    sk_promote(e);
    if (e->gpu_skin && gem != 1 && gem != 4 && sk_packet_emit((DlEnt *)e, pal, lod, frac)) {
        return;
    }
    /* per palette entry a 16-word GE sub-list: BOFS (slot m % 8), 12 BONE, RET (game/trans.cpp re4BoneWords) */
    const u32 *bw = (const u32 *)(pal + 16);
    const SkHead *sk = e->sk;
    const u8 *base = (const u8 *)e->h;
    u32 n0 = lod ? sk->nb_full : 0, n1 = lod ? sk->nb_full + sk->nb_lod : sk->nb_full, np = ((const u32 *)pal)[1];
    SKT(u32 t0 = sceKernelGetSystemTimeLow();)
    for (u32 q = n0; q < n1; q++) {
        const SkBatch *b = &sk->b[q];
        SKT(u32 tb = sceKernelGetSystemTimeLow();)
        for (u32 j = 0; j < b->nw; j++) {
            if (b->mats[j] == 0xFFFF) {
                continue; /* slot unused in this batch (gemodel.py stable slots) */
            }
            u32 mi = b->mats[j] < np ? b->mats[j] : 0;
            /* a block holds all its uploads */
            if (ge_bone[j].pal == pal && ge_bone[j].mi == mi && ge_bone[j].frame == st_frames &&
                ge_bone[j].frac == (u32)frac) {
                sk_bone_skip++;
                continue;
            }
            ge_bone[j].pal = pal;
            ge_bone[j].mi = mi;
            ge_bone[j].frame = st_frames;
            ge_bone[j].frac = (u32)frac;
            sk_bone_up++;
            u32 *p = (u32 *)gu_list->current; /* the list is uncached (libgu): every word is a bus write */
            const u32 *ent = bw + mi * 16;
            /* the entry's own BOFS: BASE + CALL, the GE reads the 12 words in place */
            if (j == mi % 8) {
                u32 a = (u32)ent & 0x0FFFFFFFu;
                p[0] = 0x10000000u | ((a >> 8) & 0xF0000u);
                p[1] = 0x0A000000u | (a & 0xFFFFFFu);
                gu_list->current = (void *)(p + 2);
                /* another slot (two matrices of one residue in the batch): our BOFS, then CALL past the entry's own */
            } else {
                u32 a = (u32)(ent + 1) & 0x0FFFFFFFu;
                p[0] = 0x2A000000u | j * 12;
                p[1] = 0x10000000u | ((a >> 8) & 0xF0000u);
                p[2] = 0x0A000000u | (a & 0xFFFFFFu);
                gu_list->current = (void *)(p + 3);
            }
        }
        SKT(sk_t_bone += sceKernelGetSystemTimeLow() - tb;)
        if (gem != 4 && gem != 1) {
            if (e->gpu_skin) {
                sceGuCallList(e->gpu_skin[q].draw);
            } else if (!sk->strips) {
                sceGuDrawArray(wire_on ? GU_LINE_STRIP : GU_TRIANGLES,
                               (sk->unindexed ? vt & ~GU_INDEX_16BIT : vt) | GU_WEIGHTS(b->nw) | GU_WEIGHT_8BIT,
                               b->nidx, sk->unindexed ? 0 : base + b->idx_off, base + b->vb_off);
            }
            u32 tris = b->nidx / 3;
            st_tris += tris;
            st_tk[1] += tris;
            /* This native format is fixed: avoid the generic format decoder in
             * the hot loop just to maintain a diagnostic byte counter. */
            st_bk[1] += b->nidx * (2 + ((b->nw + 1) & ~1u) + (e->h->flags & 1 ? 14 : 10));
        }
        sk_batches++;
    }
    SKT(sk_t_draw += sceKernelGetSystemTimeLow() - t0;)
}
/* ---- GE command blocks ---- */
/* GU_MODEL: the position matrix, s16 / 2^frac read by the GE as s16 / 32768; GU_VIEW = the camera for a split model */
static inline void dl_model_matrix(ScePspFMatrix4 *g, const f32 m[3][4], f32 k)
{
    g->x.x = m[0][0] * k;
    g->x.y = m[1][0] * k;
    g->x.z = m[2][0] * k;
    g->x.w = 0;
    g->y.x = m[0][1] * k;
    g->y.y = m[1][1] * k;
    g->y.z = m[2][1] * k;
    g->y.w = 0;
    g->z.x = m[0][2] * k;
    g->z.y = m[1][2] * k;
    g->z.z = m[2][2] * k;
    g->z.w = 0;
    g->w.x = m[0][3];
    g->w.y = m[1][3];
    g->w.z = m[2][3];
    g->w.w = 1;
}

/* (M1): the 13 GE words of a 4x3 matrix (num: 0x3A world, 0x3C view; data command is num + 1, 24 bits of
 * each float, columns x y z w as sceGuSetMatrix sends them). staticoff 2: sceGuSetMatrix (old). */
static inline void ge_matrix43(u32 num, int gu_type, const ScePspFMatrix4 *g)
{
    if (__builtin_expect(re4_staticoff & 2, 0)) {
        sceGuSetMatrix(gu_type, g);
        return;
    }
    /* 16 floats: x.xyzw, y.xyzw, z.xyzw, w.xyzw (memcpy: no aliasing read) */
    u32 w[16];
    memcpy(w, g, sizeof w);
    u32 *p = gu_list->current, data = (num + 1) << 24;
    p[0] = num << 24;
    for (int c = 0; c < 4; c++) {
        p[1 + c * 3] = data | w[c * 4] >> 8;
        p[2 + c * 3] = data | w[c * 4 + 1] >> 8;
        p[3 + c * 3] = data | w[c * 4 + 2] >> 8;
    }
    gu_list->current = p + 13;
}
static void dl_matrices(int frac)
{
    static u32 mtx_ep_set;
    static int mtx_fr_set = -1, mtx_sp_set = -1, mtx_cur_set = -1;
    if (model_shadow_ok && model_dirty && mtx_ep_set == mtx_epoch && mtx_fr_set == frac && mtx_sp_set == split_now() &&
        mtx_cur_set == cur_pnmtx && ge_view_id == !mtx_sp_set) {
        /* the GE already holds this part's model / view matrices (the parts of one model): nothing to build or compare
         */
    } else {
        int split = split_now();
        mtx_ep_set = mtx_epoch;
        mtx_fr_set = frac;
        mtx_sp_set = split;
        mtx_cur_set = cur_pnmtx;
        f32(*m)[4] = split ? gmodel : posmtx[cur_pnmtx];
        f32 k = power_of_two(15 - frac);
        ScePspFMatrix4 g;
        dl_model_matrix(&g, m, k);
        static ScePspFMatrix4 lastm, lastv;
        static u32 sent_view_epoch;
        ScePspFMatrix4 gv;
        if (split) { /* GU_VIEW = the camera */
            int reload = ge_view_id || !model_shadow_ok;
            if (!gx_view_epoch_mode || reload || sent_view_epoch != gview_epoch) {
                gv.x.x = gview[0][0];
                gv.x.y = gview[1][0];
                gv.x.z = gview[2][0];
                gv.x.w = 0;
                gv.y.x = gview[0][1];
                gv.y.y = gview[1][1];
                gv.y.z = gview[2][1];
                gv.y.w = 0;
                gv.z.x = gview[0][2];
                gv.z.y = gview[1][2];
                gv.z.z = gview[2][2];
                gv.z.w = 0;
                gv.w.x = gview[0][3];
                gv.w.y = gview[1][3];
                gv.w.z = gview[2][3];
                gv.w.w = 1;
                if (gx_view_epoch_mode || reload || !eqw(&gv, &lastv, sizeof gv)) {
                    ge_matrix43(0x3C, GU_VIEW, &gv);
                    sent_view_epoch = gview_epoch;
                    if (!gx_view_epoch_mode) {
                        lastv = gv;
                    }
                }
            }
            ge_view_id = 0;
        } else if (!ge_view_id) {
            ScePspFMatrix4 id;
            gumLoadIdentity(&id);
            sceGuSetMatrix(GU_VIEW, &id);
            ge_view_id = 1;
        }
        if (!(model_shadow_ok && model_dirty && eqw(&g, &lastm, sizeof g))) {
            ge_matrix43(0x3A, GU_MODEL, &g);
            lastm = g;
            model_shadow_ok = 1;
        }
        model_dirty = 1;
    }
}

/* the draw's bounding sphere in the GE light space (the space GU_MODEL maps to, dl_matrices) for ge_lit_set's
 * directional lights */
static void lit_bound(const GeHead *b, f32 grow)
{
    /* (L1): all infos of one model (one light load = one sel_epoch) take the first info's bound, so their
     * light registers are equal and ge_lit_set skips the resend. staticoff 1: a bound per info (old). */
    static u32 bound_epoch, bound_frame;
    static f32 bound_r = -1.0f;
    int share = !(re4_staticoff & 1) && lit_dir_thr >= 1.0f;
    if (share && bound_epoch == sel_epoch && bound_frame == st_frames && bound_r >= 0.0f) {
        lit_r = bound_r;
        return;
    }
    bound_r = -1.0f;
    if (lit_dir_thr <= 0.0f || !b->nv) {
        lit_r = -1.0f;
        return;
    }
    f32(*m)[4] = split_now() ? gmodel : posmtx[cur_pnmtx];
    f32 k = power_of_two(-b->frac), c[3], e[3];
    for (int i = 0; i < 3; i++) {
        c[i] = (b->bmin[i] + b->bmax[i]) * 0.5f * k;
        e[i] = (b->bmax[i] - b->bmin[i]) * 0.5f * k;
    }
    f32 sm = 0.0f;
    for (int j = 0; j < 3; j++) {
        f32 l = m[0][j] * m[0][j] + m[1][j] * m[1][j] + m[2][j] * m[2][j];
        if (l > sm) {
            sm = l;
        }
    }
    for (int i = 0; i < 3; i++) {
        lit_c[i] = m[i][0] * c[0] + m[i][1] * c[1] + m[i][2] * c[2] + m[i][3];
    }
    lit_r = sqrtf(sm * (e[0] * e[0] + e[1] * e[1] + e[2] * e[2])) * grow;
    bound_epoch = sel_epoch;
    bound_frame = st_frames;
    bound_r = lit_r;
}

/* after a block: the GE state it set is unknown to the shadows (lights and matrices excepted) */
static void mesh_forget(void)
{
    st_shadow_ok = tex_shadow_ok = texsc_shadow_ok = 0;
    ge_lit_on = ge_2x = -1;
    ge_diff_bad = 1;
    ge_amb = 1;
    ge_clut = 0;
    memset(ge_bone, 0, sizeof ge_bone);
}
/* after native fragments: they set texture, CLUT, texture scale and the alpha test only (nr_draw turns the alpha test
 * off) */
static void nr_forget(void)
{
    /* nr_draw wrote register 201 (TFUNC) itself (texture function + 2x) */
    tex_shadow_ok = texsc_shadow_ok = 0;
    ge_clut = 0;
    ge_2x = -1;
    if (st_at_on) {
        if (gx_state_groups) {
            st_alpha_dirty = 1;
        } else {
            st_shadow_ok = 0;
        }
    }
}
void glue_gx_view_model(const f32 v[3][4], const f32 m[3][4]);

/* No runtime GX consumer remains. Runtime lists are only the debug shapes in dbmodule.cpp;
 * their GXCallDisplayList calls are dropped too. Native model keys use disc display lists. */
#include "gx_imm.h"

#include "nr.h"
