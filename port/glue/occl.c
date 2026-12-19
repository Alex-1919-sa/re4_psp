/* Runtime occlusion culling: GE depth pass from the predicted next camera, ME depth pyramid, CPU box test.
 *
 * Frame N, at the head of its GE list (occl_pass, gx.c frame_begin, before the clear): the room's occluders
 * (disc/occl/rNNN.occ, port/tools/occl.py: big opaque triangles, cutout parts left out) drawn into a 128 x 64 8888
 * target inside the main depth buffer (the frame's clear wipes it afterwards), from the camera predicted for frame N+1
 * (eye extrapolated from the last two frames, a 30 % wider field of view), with fog-encoded depth: vertex colour black,
 * fog white from 0 to `far`, so red = 255 x view depth / far (device probe: exact). The GE copies the target
 * to main RAM, then a stamp word. At the end of frame N (occl_frame_end, gx.c kick_end) the ME builds a max pyramid of
 * the map when the stamp is there. Frame N+1's ModelTrans (trans.cpp) asks re4_occl_hidden with the character's exact
 * position: hidden when, inside the screen rectangle of its box (+ 1 pixel) in the predicted view, every occluder pixel
 * is at least 2 steps nearer than the box's nearest point.
 * Conservative: no map, a room change, a box not wholly inside the map, near the camera or past `far`, or an eye error
 * over OCCL_EYE_MAX -> visible. The eye error also grows the box (2 x error + 50 mm): a heuristic, checked in dry runs.
 * View rotation does not change what is occluded (only what is in the map), so only the eye is predicted.
 * Off by default (the village hides <= 2 of 50 characters, ceiling test). occl.txt in the game folder: on.
 * occldry.txt: computed, everything drawn (trisdump logs `pvs 1` on hidden draws). */
#include <pspgu.h>
#include <pspgum.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glue.h"
#include "framebuffer.h"
#include "me.h"

/* VRAM offsets: map colour (32 KB) and z (16 KB) inside the main z buffer */
#define OCC_FB RE4_FB_DEPTH
#define OCC_ZB (RE4_FB_DEPTH + OCCL_W * OCCL_H * 4)
#define OCCL_NEAR 200.0f    /* mm */
#define OCCL_WIDE 1.3f      /* map field of view: tan(half angle) x this */
#define OCCL_EYE_MAX 300.0f /* mm: eye prediction error past which the map is not used */
typedef char OcclFits[OCC_ZB + OCCL_W * OCCL_H * 2 <= RE4_FB_END ? 1 : -1];

typedef struct {
    u32 magic, nv, ni;
    f32 org[3], scale, far;
} OcclHead;

static u8 *occ_buf; /* the room's file, user partition */
static SceUID occ_blk = -1;
static OcclHead *occ_h;
static int occ_room = -1, occ_mode = -1; /* mode: 0 off, 1 on, 2 dry */
int re4_occl_dry;
int re4_static_occl_dry;
static u32 static_tested, static_hidden;

static u32 occ_map[OCCL_W * OCCL_H] __attribute__((aligned(64)));      /* GE copy of the target */
static u8 occ_pyr[(OCCL_PYR + 63) & ~63] __attribute__((aligned(64))); /* ME pyramid */
static u32 occ_done[16] __attribute__((aligned(64)));                  /* ME: pyramid stamp */
/* GE copies [0] (8 words) -> [1] */
static u32 occ_gstamp[2][16] __attribute__((aligned(64)));

/* cameras: the last two noted (ModelTrans), the one the map was drawn from */
static f32 cam_r[3][3], cam_e[3], cam_e1[3], cam_ty;
static u32 cam_frame, cam_frame1;
/* map: what the pyramid holds */
static struct {
    f32 r[3][3], e[3], ty, far;
    u32 stamp;
    int room;
} pass, map;
static u32 occ_stamp;
static int occ_cam_room = -1;
u32 re4_occl_tested_n, re4_occl_hidden_n;
/* visible because: near, outside the map, past far, not covered */
static u32 st_pass, st_pyr, st_nomap, st_miss, st_why[4];
/* occldump.txt: the frame (decimal) whose map is written to run/occl_FRAME.pgm */
static u32 occ_pass_frame, occ_dump_frame, occ_dbg_frame;

static void occl_load(int room)
{
    if (occ_blk >= 0) {
        sceKernelFreePartitionMemory(occ_blk);
    }
    occ_blk = -1;
    occ_buf = 0;
    occ_h = 0;
    occ_room = room;
    char p[192];
    snprintf(p, sizeof p, "%sdisc/occl/r%03x.occ", glue_root, room & 0xFFF);
    SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
    if (f < 0) {
        glue_log("occl: r%03x: no occluders\n", room & 0xFFF);
        return;
    }
    int n = (int)sceIoLseek(f, 0, PSP_SEEK_END);
    sceIoLseek(f, 0, PSP_SEEK_SET);
    occ_blk = n > (int)sizeof(OcclHead)
                  ? sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "re4_occl", PSP_SMEM_Low, n, 0)
                  : -1;
    u8 *b = occ_blk >= 0 ? sceKernelGetBlockHeadAddr(occ_blk) : 0;
    if (b && sceIoRead(f, b, n) == n && ((OcclHead *)b)->magic == 0x3143434F &&
        sizeof(OcclHead) + ((OcclHead *)b)->nv * 8 + ((OcclHead *)b)->ni * 2 <= (u32)n) {
        occ_buf = b;
        occ_h = (OcclHead *)b;
        sceKernelDcacheWritebackRange(b, n);
        glue_log("occl: r%03x %u tris, %u verts, far %.0f m, %d KB\n", room & 0xFFF, occ_h->ni / 3, occ_h->nv,
                 occ_h->far / 1000.0f, n >> 10);
    } else {
        glue_log("occl: r%03x: %s\n", room & 0xFFF, b ? "bad file" : "out of memory");
        if (occ_blk >= 0) {
            sceKernelFreePartitionMemory(occ_blk);
        }
        occ_blk = -1;
    }
    sceIoClose(f);
}

static int occl_on(void)
{
    if (occ_mode < 0) {
        char p[192];
        SceUID f;
        /* opt-in: the village hides <= 2 of 50 characters; the pass costs GE time every frame */
        snprintf(p, sizeof p, "%soccl.txt", glue_root);
        occ_mode = (f = sceIoOpen(p, PSP_O_RDONLY, 0)) >= 0 ? 1 : 0;
        if (f >= 0) {
            sceIoClose(f);
        }
        f = glue_switch_open("occldry.txt");
        if (f >= 0) {
            occ_mode = 2;
            sceIoClose(f);
        }
        if (glue_switch_present("occstaticdry.txt")) {
            re4_static_occl_dry = 1;
            occ_mode = 2;
        }
        re4_occl_dry = occ_mode == 2;
        f = glue_switch_open("occldump.txt");
        if (f >= 0) {
            char b[12] = {0};
            sceIoRead(f, b, 11);
            sceIoClose(f);
            occ_dump_frame = occ_dbg_frame = (u32)atoi(b) + 1;
        }
        sceKernelDcacheWritebackInvalidateRange(occ_map, sizeof occ_map);
        sceKernelDcacheWritebackInvalidateRange(occ_pyr, sizeof occ_pyr);
        sceKernelDcacheWritebackInvalidateRange(occ_done, sizeof occ_done);
        glue_log("occl: %s\n", occ_mode == 0   ? "off (occl.txt / occldry.txt switch it on)"
                               : occ_mode == 2 ? "dry run (occldry.txt)"
                                               : "on");
    }
    return occ_mode;
}

static void eye_of(const f32 v[3][4], f32 e[3])
{
    for (int i = 0; i < 3; i++) {
        e[i] = -(v[0][i] * v[0][3] + v[1][i] * v[1][3] + v[2][i] * v[2][3]);
    }
}

/* ModelTrans, every character: the first call of a frame notes the camera (frame N's) */
void re4_occl_note(int room, const f32 v[3][4], const f32 proj11, u32 frame)
{
    if (frame == cam_frame && room == occ_cam_room) {
        return;
    }
    if (room != occ_cam_room) {
        cam_frame = cam_frame1 = 0;
    }
    occ_cam_room = room;
    cam_frame1 = cam_frame;
    memcpy(cam_e1, cam_e, sizeof cam_e);
    cam_frame = frame;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            cam_r[i][j] = v[i][j];
        }
    }
    eye_of(v, cam_e);
    cam_ty = proj11 > 0.01f ? OCCL_WIDE / proj11 : 1.0f;
}

/* gx.c frame_begin, list open, before the clear: the depth pass from the predicted next camera */
extern u32 ge_ext_gen;
void *list_mem(int size); /* gx.c: sceGuGetMemory without its stall update */
void occl_pass(void *draw_fb)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    if (occl_on() <= 0 || !cam_frame) {
        return;
    }
    if (occ_cam_room != occ_room) {
        occl_load(occ_cam_room);
    }
    /* one pass per game frame (frame_begin can run twice) */
    if (!occ_h || cam_frame == occ_pass_frame) {
        return;
    }
    /* the ME still reads the last map */
    if (map.stamp && *(volatile u32 *)((u32)occ_done | 0x40000000u) != map.stamp) {
        return;
    }
    f32 e[3];
    int vel = cam_frame1 && cam_frame - cam_frame1 == 1;
    for (int i = 0; i < 3; i++) {
        e[i] = cam_e[i] + (vel ? cam_e[i] - cam_e1[i] : 0.0f);
    }
    occ_stamp++;
    occ_pass_frame = cam_frame;
    memcpy(pass.r, cam_r, sizeof pass.r);
    memcpy(pass.e, e, sizeof pass.e);
    pass.ty = cam_ty;
    pass.far = occ_h->far;
    pass.stamp = occ_stamp;
    pass.room = occ_room;

    sceGuDrawBufferList(GU_PSM_8888, (void *)OCC_FB, OCCL_W);
    sceGuDepthBuffer((void *)OCC_ZB, OCCL_W);
    sceGuOffset(2048 - OCCL_W / 2, 2048 - OCCL_H / 2);
    sceGuViewport(2048, 2048, OCCL_W, OCCL_H);
    sceGuScissor(0, 0, OCCL_W, OCCL_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_FOG);
    sceGuPixelMask(0);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDepthMask(GU_FALSE); /* GU_FALSE = depth writes on */
    struct C {
        u32 c;
        s16 x, y, z, pad;
    } *cv = list_mem(2 * sizeof(struct C));
    cv[0] = (struct C){0xFFFFFFFFu, 0, 0, 0, 0};
    cv[1] = (struct C){0xFFFFFFFFu, OCCL_W, OCCL_H, 0, 0};
    /* clear mode, this rectangle only */
    sceGuSendCommandi(211, ((GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT) << 8) | 1);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, cv);
    sceGuSendCommandi(211, 0);
    sceGuEnable(GU_FOG);
    sceGuFog(0.0f, occ_h->far, 0x00FFFFFFu);
    ScePspFMatrix4 m;
    gumLoadIdentity(&m);
    gumPerspective(&m, 2.0f * atanf(cam_ty) * 57.29578f, (f32)OCCL_W / OCCL_H, OCCL_NEAR, occ_h->far * 4.0f);
    sceGuSetMatrix(GU_PROJECTION, &m);
    memset(&m, 0, sizeof m); /* view: the rotation only, the eye is in the model matrix */
    m.x.x = pass.r[0][0];
    m.x.y = pass.r[1][0];
    m.x.z = pass.r[2][0];
    m.y.x = pass.r[0][1];
    m.y.y = pass.r[1][1];
    m.y.z = pass.r[2][1];
    m.z.x = pass.r[0][2];
    m.z.y = pass.r[1][2];
    m.z.z = pass.r[2][2];
    m.w.w = 1.0f;
    sceGuSetMatrix(GU_VIEW, &m);
    f32 s = occ_h->scale * 32768.0f; /* s16 positions are normalised (/ 32768) */
    memset(&m, 0, sizeof m);
    m.x.x = s;
    m.y.y = s;
    m.z.z = s;
    m.w.x = occ_h->org[0] - e[0];
    m.w.y = occ_h->org[1] - e[1];
    m.w.z = occ_h->org[2] - e[2];
    m.w.w = 1.0f;
    sceGuSetMatrix(GU_MODEL, &m);
    const u8 *vb = occ_buf + sizeof(OcclHead), *ib = vb + occ_h->nv * 8;
    sceGuDrawArray(GU_TRIANGLES, GU_COLOR_5650 | GU_VERTEX_16BIT | GU_INDEX_16BIT | GU_TRANSFORM_3D, occ_h->ni, ib, vb);
    sceGuCopyImage(GU_PSM_8888, 0, 0, OCCL_W, OCCL_H, OCCL_W, (void *)(0x04000000u + OCC_FB), 0, 0, OCCL_W, occ_map);
    sceGuTexSync();
    u32 *gs = (u32 *)((u32)occ_gstamp[0] | 0x40000000u);
    for (int i = 0; i < 8; i++) {
        gs[i] = occ_stamp;
    }
    sceGuCopyImage(GU_PSM_8888, 0, 0, 8, 1, 8, occ_gstamp[0], 0, 0, 8, occ_gstamp[1]);
    sceGuTexSync();

    sceGuDisable(GU_FOG);
    sceGuEnable(GU_DITHER);
    sceGuDrawBufferList(RE4_FB_PSM, draw_fb, RE4_FB_STRIDE);
    sceGuDepthBuffer((void *)RE4_FB_DEPTH, RE4_FB_STRIDE);
    sceGuOffset(2048 - RE4_FB_WIDTH / 2, 2048 - RE4_FB_HEIGHT / 2);
    sceGuViewport(2048, 2048, RE4_FB_WIDTH, RE4_FB_HEIGHT);
    sceGuScissor(0, 0, RE4_FB_WIDTH, RE4_FB_HEIGHT);
    st_pass++;
}

/* gx.c kick_end (frame end): the map of this frame's pass is in RAM once the GE wrote the stamp: pyramid on the ME */
void occl_frame_end(void)
{
    if (occ_mode <= 0 || !pass.stamp || map.stamp == pass.stamp) {
        return;
    }
    /* the GE is not there yet: no map for the next frame */
    if (*(volatile u32 *)((u32)occ_gstamp[1] | 0x40000000u) != pass.stamp) {
        return;
    }
    MeOccl o = {occ_map, occ_pyr, occ_done, pass.stamp};
    if (!me_occl_submit(&o)) {
        sceKernelDcacheInvalidateRange(occ_map, sizeof occ_map);
        me_occl_run(&o);
        sceKernelDcacheWritebackInvalidateRange(occ_pyr, sizeof occ_pyr);
        *(volatile u32 *)((u32)occ_done | 0x40000000u) = pass.stamp;
    }
    map = pass;
    st_pyr++;
    /* the map as a PGM (red byte), the camera in a comment */
    if (occ_dump_frame && cam_frame >= occ_dump_frame) {
        occ_dump_frame = 0;
        char p[192], h[320];
        snprintf(p, sizeof p, "%soccl_%u.pgm", glue_root, (unsigned)cam_frame);
        SceUID f = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
        if (f >= 0) {
            int n =
                snprintf(h, sizeof h,
                         "P5\n# eye %.0f %.0f %.0f far %.0f ty %.4f r %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n%d "
                         "%d\n255\n",
                         map.e[0], map.e[1], map.e[2], map.far, map.ty, map.r[0][0], map.r[0][1], map.r[0][2],
                         map.r[1][0], map.r[1][1], map.r[1][2], map.r[2][0], map.r[2][1], map.r[2][2], OCCL_W, OCCL_H);
            sceIoWrite(f, h, n);
            u8 row[OCCL_W];
            const u32 *src = (const u32 *)((u32)occ_map | 0x40000000u);
            for (int y = 0; y < OCCL_H; y++) {
                for (int x = 0; x < OCCL_W; x++) {
                    row[x] = (u8)src[y * OCCL_W + x];
                }
                sceIoWrite(f, row, OCCL_W);
            }
            sceIoClose(f);
            glue_log("occl: map of frame %u -> %s\n", (unsigned)cam_frame, p);
        }
    }
}

/* 1: the box (centre c, half sizes h, world axes) cannot be seen from the camera v (frame N+1, exact) */
/* ModelTrans skips the bone box when off (smalloff 0x10 = old) */
int re4_occl_enabled(void) { return occl_on() > 0; }

int re4_occl_hidden(int room, const f32 v[3][4], const f32 c[3], const f32 h[3])
{
    if (occl_on() <= 0) {
        return 0;
    }
    re4_occl_tested_n++;
    if (!map.stamp || map.room != room || *(volatile u32 *)((u32)occ_done | 0x40000000u) != map.stamp) {
        st_nomap++;
        return 0;
    }
    f32 a[3];
    eye_of(v, a);
    f32 dx = a[0] - map.e[0], dy = a[1] - map.e[1], dz = a[2] - map.e[2], err = sqrtf(dx * dx + dy * dy + dz * dz);
    if (err > OCCL_EYE_MAX) {
        st_miss++;
        return 0;
    }
    f32 g = 2.0f * err + 50.0f, hx = h[0] + g, hy = h[1] + g, hz = h[2] + g;
    f32 kx = (OCCL_W / 2) / (map.ty * ((f32)OCCL_W / OCCL_H)), ky = (OCCL_H / 2) / map.ty;
    f32 x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f, zn = 1e9f;
    for (int k = 0; k < 8; k++) {
        f32 p[3] = {c[0] + (k & 1 ? hx : -hx) - map.e[0], c[1] + (k & 2 ? hy : -hy) - map.e[1],
                    c[2] + (k & 4 ? hz : -hz) - map.e[2]};
        f32 vx = map.r[0][0] * p[0] + map.r[0][1] * p[1] + map.r[0][2] * p[2];
        f32 vy = map.r[1][0] * p[0] + map.r[1][1] * p[1] + map.r[1][2] * p[2];
        f32 z = -(map.r[2][0] * p[0] + map.r[2][1] * p[1] + map.r[2][2] * p[2]);
        if (z < OCCL_NEAR) {
            st_why[0]++;
            return 0;
        }
        f32 sx = OCCL_W / 2 + vx / z * kx, sy = OCCL_H / 2 - vy / z * ky;
        if (sx < x0) {
            x0 = sx;
        }
        if (sx > x1) {
            x1 = sx;
        }
        if (sy < y0) {
            y0 = sy;
        }
        if (sy > y1) {
            y1 = sy;
        }
        if (z < zn) {
            zn = z;
        }
    }
    if (cam_frame == occ_dbg_frame) {
        glue_log("occl: test c %.0f %.0f %.0f h %.0f %.0f %.0f eye err %.0f: x %.1f..%.1f y %.1f..%.1f near %.0f\n",
                 c[0], c[1], c[2], hx, hy, hz, err, x0, x1, y0, y1, zn);
    }
    int i0 = (int)x0 - 1, i1 = (int)x1 + 1, j0 = (int)y0 - 1, j1 = (int)y1 + 1;
    /* not wholly in the map */
    if (i0 < 0 || j0 < 0 || i1 >= OCCL_W || j1 >= OCCL_H) {
        st_why[1]++;
        return 0;
    }
    int code = (int)(zn * 255.0f / map.far);
    if (code >= 255) {
        st_why[2]++;
        return 0;
    }
    const u8 *lv = (const u8 *)((u32)occ_pyr | 0x40000000u);
    int w = OCCL_W / 2, ht = OCCL_H / 2, l = 1;
    /* finest level with <= 64 texels */
    while (((i1 >> l) - (i0 >> l) + 1) * ((j1 >> l) - (j0 >> l) + 1) > 64 && l < 4) {
        lv += w * ht;
        w >>= 1;
        ht >>= 1;
        l++;
    }
    int mx = 0;
    for (int j = j0 >> l; j <= j1 >> l; j++) {
        for (int i = i0 >> l; i <= i1 >> l; i++) {
            if (lv[j * w + i] > mx) {
                mx = lv[j * w + i];
            }
        }
    }
    if (cam_frame == occ_dbg_frame) {
        glue_log("occl:   rect %d..%d %d..%d level %d code %d occluder max %d\n", i0, i1, j0, j1, l, code, mx);
    }
    if (mx >= 255 || code < mx + 2) {
        st_why[3]++;
        return 0;
    }
    re4_occl_hidden_n++;
    return 1;
}

/* The prediction and baked geometry can disagree with the main scene.
 * Count these candidates separately and leave the ordering table untouched. */
int re4_static_occl_test(int room, const f32 v[3][4], const f32 c[3], const f32 h[3])
{
    ++static_tested;
    int hidden = re4_occl_hidden(room, v, c, h);
    static_hidden += hidden;
    return hidden;
}

/* gx.c, with the prof lines */
void occl_log(u32 frames)
{
    if (re4_static_occl_dry) {
        glue_log("static occ dry: %u candidates, %u depth rejects in %u frames\n", static_tested, static_hidden,
                 frames);
        static_tested = static_hidden = 0;
    }
    if (occ_mode > 0 && st_pass && frames) {
        glue_log("occl: per frame tested %u hidden %u | in %u frames: passes %u maps %u, tests without map %u, eye "
                 "misses %u; visible: near %u, off map %u, past far %u, uncovered %u\n",
                 re4_occl_tested_n / frames, re4_occl_hidden_n / frames, frames, st_pass, st_pyr, st_nomap, st_miss,
                 st_why[0], st_why[1], st_why[2], st_why[3]);
    }
    re4_occl_tested_n = re4_occl_hidden_n = st_pass = st_pyr = st_nomap = st_miss = 0;
    memset(st_why, 0, sizeof st_why);
}
