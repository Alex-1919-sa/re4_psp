// game/filter08 (D:/Bio4/Prog/filter08.cpp): the aiming zoom blur, which blurs the frame outwards
// from the weapon marker while the scope/zoom view flag Status_flg[3] 0x08000000 is set.
#include "filter.h"
#include "light.h"
#include "atari.h"
#include "gx.h"
#include "main_sub.h"
#include "main_mem.h"
#include "os_vi.h"
#include "db_log.h"
#include "trans_ot.h"
#include "global.h"
#include "camera.h"
#include "rnd.h"
#include "player.h"
#include "pl_wep.h"
#include "view.h"
#include "ge_imm.h"

// Zoom-blur filter centred on the weapon marker (filter08_ratio fades it in/out); the last pass
// blends a tinted (sr/sg/sb[ptn]) I8 copy back over the frame.


void Filter08GetEFB(int div, int div2, int mip, int mode);
static void Filter08Render();
void Filter08GXDraw(const GeMode* m, f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 alpha2, f32 alpha3, f32 s, int div, int mode);
void Filter08DrawBuffer();

static void* filter08_buff = 0;
f32 filter08_ratio = 0.0f;
static f32 g_cx = 0.5f;
f32 g_cy = 0.5f;
static f32 g_cx2 = 0.5f;
f32 g_cy2 = 0.5f;

// Boot: same as the room init.
void Filter08Init()
{
    Filter08RoomInit();
}

// Room init: ratio 0, centre at the screen middle.
void Filter08RoomInit()
{
    filter08_buff = 0;
    filter08_ratio = 0.0f;
    g_cx = 0.5f;
    g_cy = 0.5f;
    g_cx2 = 0.5f;
    g_cy2 = 0.5f;
}

// Per-frame: eases filter08_ratio towards 1 (zoom on) or 0 (off; skipped below 0.01), tracks the
// weapon marker screen position with random jitter, and queues Filter08Render.
void Filter08Trans()
{
    static int use_filter8 = 1;
    static f32 filter08_rnd_dist = 0.01f;
    Vec pos;
    cPlayer* pl = pPL;

    if (use_filter8 == 0) {
        return;
    }
    if (!StaFlagChk(pG, STA_SLOW)) {
        filter08_ratio -= filter08_ratio * 0.6f;
        if (filter08_ratio < 0.01f) {
            return;
        }
    } else {
        filter08_ratio += (1.0f - filter08_ratio) * 0.25f;
    }
    if (pl->Wep->getMarkerPos(&pos)) {
        PSMTXMultVec(pG->Camera.v_mat, &pos, &pos);
        PSMTX44MultVec(pG->Camera.ProjMat, &pos, &pos);
        g_cx2 = pos.x * 0.5f * 1.2f + 0.5f;
        g_cy2 = -pos.y * 0.5f * 0.9f + 0.5f;
    } else {
        g_cx2 = 0.5f;
        g_cy2 = 0.5f;
    }
    g_cx2 += fRand1_1() * filter08_rnd_dist;
    g_cy2 += fRand1_1() * filter08_rnd_dist;
    g_cx += (g_cx2 - g_cx) * 0.3f;
    g_cy += (g_cy2 - g_cy) * 0.3f;
    if (Render_checkBlurPermission()) {
        AddOtDirect(0x12, (void*) 0xCDCDCDCD, Filter08Render, 7, 0x400, 0, 0.0f);
    }
}

// Copies the frame at 1/div x 1/div2 into the buffer (mode 1: I8 mono copy).
void Filter08GetEFB(int div, int div2, int mip, int mode)
{
    GXRenderModeObj* rm = &Rmode;
    static u8 vfilter[8] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32, 0 };

    GXSetCopyFilter(0, rm->sample_pattern, 0, vfilter);
    GXSetTexCopySrc(0, 0, SCR_W / div, SCR_H / div);
    if (mode == 1) {
        GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 1, mip);
    } else {
        GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 6, mip);
    }
    GXCopyTex(filter08_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// OT callback: runs the zoom blur passes without scissor and restores the fog.
static void Filter08Render()
{
    SetNoScissor();
    filter08_buff = GetDrawTmpBufAddr(11);
    if (filter08_buff == 0) {
        pLog->warn(0, 0, "Filter08Trans() : not enough memory");
        return;
    }
    DCInvalidateRange(filter08_buff, 0x38000);
    Filter08DrawBuffer();
    LightMgr.setFog();
    SetScissorState();
}

// One vertex (PSP: GE) at (x, y, z), colour c, its texture coordinate (s, t) scaled away from the blur centre by
// (su, sv) (was setCoord).
static void Filter08Vtx(GeVtx* q, f32 x, f32 y, f32 z, u32 c, f32 s, f32 t, f32 su, f32 sv)
{
    ge_v(q, x, y, z, (g_cx - s) * su + s, (g_cy - t) * sv + t, c);
}

u8 ptn = 1;
static u8 sr[5] = { 0xFF, 0xB9, 0, 0, 0 };
static u8 sg[5] = { 0xEB, 0xE1, 0, 0, 0 };
static u8 sb[5] = { 0xD7, 0xFF, 0, 0, 0 };

// Draws the buffer as a fan of 5 quads around the blur centre with three alpha rings (alpha,
// alpha2, alpha3); mode 1 tints with the sr/sg/sb palette entry. PSP: GE fan + strip in mode m; the GX lit channel
// (ambient = the tint, material = vertex, no lights) gives tint x tint.
void Filter08GXDraw(const GeMode* m, f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 alpha2, f32 alpha3, f32 s, int div, int mode)
{
    GXTexObj tex;
    u32 r;
    u32 g;
    u32 b;
    f32 sw;
    f32 sh;

    if (mode == 1) {
        r = sr[ptn] * sr[ptn] / 255;
        g = sg[ptn] * sg[ptn] / 255;
        b = sb[ptn] * sb[ptn] / 255;
        GXInitTexObj(&tex, filter08_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, 1, 0, 0, 0);
    } else {
        r = g = b = 0xFF;
        GXInitTexObj(&tex, filter08_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, 6, 0, 0, 0);
    }
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    u32 c1 = ge_rgba(r, g, b, (u8) alpha);
    u32 c2 = ge_rgba(r, g, b, (u8) alpha2);
    u32 c3 = ge_rgba(r, g, b, (u8) alpha3);
    sw = (f32) SCR_W / s;
    sh = (f32) SCR_H / s;
    GeVtx* q = ge_imm(m, GE_FAN, 6, &tex, 0);
    Filter08Vtx(&q[0], x + sw * 0.5f, y + sh * 0.5f, z, c3, 0.5f, 0.5f, u, v);
    Filter08Vtx(&q[1], x + sw * 0.25f, y + sh * 0.25f, z, c2, 0.25f, 0.25f, u, v);
    Filter08Vtx(&q[2], x + sw * 0.75f, y + sh * 0.25f, z, c2, 0.75f, 0.25f, u, v);
    Filter08Vtx(&q[3], x + sw * 0.75f, y + sh * 0.75f, z, c2, 0.75f, 0.75f, u, v);
    Filter08Vtx(&q[4], x + sw * 0.25f, y + sh * 0.75f, z, c2, 0.25f, 0.75f, u, v);
    Filter08Vtx(&q[5], x + sw * 0.25f, y + sh * 0.25f, z, c2, 0.25f, 0.25f, u, v);
    q = ge_imm(m, GE_STRIP, 10, &tex, 0);
    Filter08Vtx(&q[0], x + sw * 0.25f, y + sh * 0.25f, z, c2, 0.25f, 0.25f, u, v);
    Filter08Vtx(&q[1], x + 0.0f, y + 0.0f, z, c1, 0.0f, 0.0f, u, v);
    Filter08Vtx(&q[2], x + sw * 0.75f, y + sh * 0.25f, z, c2, 0.75f, 0.25f, u, v);
    Filter08Vtx(&q[3], x + sw, y + 0.0f, z, c1, 1.0f, 0.0f, u, v);
    Filter08Vtx(&q[4], x + sw * 0.75f, y + sh * 0.75f, z, c2, 0.75f, 0.75f, u, v);
    Filter08Vtx(&q[5], x + sw, y + sh, z, c1, 1.0f, 1.0f, u, v);
    Filter08Vtx(&q[6], x + sw * 0.25f, y + sh * 0.75f, z, c2, 0.25f, 0.75f, u, v);
    Filter08Vtx(&q[7], x + 0.0f, y + sh, z, c1, 0.0f, 1.0f, u, v);
    Filter08Vtx(&q[8], x + sw * 0.25f, y + sh * 0.25f, z, c2, 0.25f, 0.25f, u, v);
    Filter08Vtx(&q[9], x + 0.0f, y + 0.0f, z, c1, 0.0f, 0.0f, u, v);
}

// The zoom passes: full copy, nFeedLp08 feedback passes with offsets px/py * ratio, then the mono
// tinted blend with mono_alpha* scaled by filter08_ratio.
void Filter08DrawBuffer()
{
    Mtx44 proj;
    f32 y = 0.0f;
    f32 z;
    u32 i;
    static f32 px = 0.03f;
    static f32 py = 0.03f;
    static f32 flip = 1.0f;
    static u8 alpha = 0x40;
    static u8 alpha2 = 0x20;
    static u8 alpha3 = 0;
    static u8 flt08_blend_type = 0;
    static u8 flt08_blend_add = 1;
    static u32 nFeedLp08 = 1;
    static u8 mono_alpha = 0x90;
    static u8 mono_alpha2 = 0x30;
    static u8 mono_alpha3 = 0x18;

    // PSP: GE modes (GX: no z, no alpha test, colour = texture, alpha = vertex; the mono pass: texture x tint x 2)
    static const GeMode m_alpha = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_MOD, 0 };
    static const GeMode m_add = { GE_ADDA, GE_NOZ, GE_NOAT, GE_T_MOD, 0 };
    static const GeMode m_mono = { GE_ADDA, GE_NOZ, GE_NOAT, GE_T_MOD | GE_DBL, 0 };
    const GeMode* m;
    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
    y = 0.0f;
    z = 65530.0f;
    Filter08GetEFB(1, 1, 1, 0);
    Filter08GXDraw(&m_alpha, y, y, z, y, y, 255.0f, 255.0f, 255.0f, 2.0f, 1, 0);
    // PSP: GXSetDither(0) / (1) around the feedback passes dropped (no ge_imm equivalent; dither ends on as before)
    if (flt08_blend_type == 0) {
        m = &m_alpha;
    } else {
        m = &m_add;
    }
    for (i = 0; i < nFeedLp08; i++) {
        if (flt08_blend_add != 0 && i >= nFeedLp08 - flt08_blend_add) {
            m = &m_add;
        }
        Filter08GetEFB(2, 1, 0, 0);
        Filter08GXDraw(m, y, y, z, px * flip, py * flip, (f32) (int) alpha * filter08_ratio,
                       (f32) (int) alpha2 * filter08_ratio, (f32) (int) alpha3 * filter08_ratio, 2.0f, 1, 0);
    }
    Filter08GetEFB(2, 1, 0, 0);
    Filter08GXDraw(&m_alpha, y, y, z, px * filter08_ratio, py * filter08_ratio, 255.0f, 255.0f, 255.0f, 1.0f, 1, 0);
    Filter08GetEFB(1, 1, 1, 1);
    Filter08GXDraw(&m_mono, y, y, z, px * flip, py * flip, (f32) (int) mono_alpha * filter08_ratio,
                   (f32) (int) mono_alpha2 * filter08_ratio, (f32) (int) mono_alpha3 * filter08_ratio, 1.0f, 1, 1);
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
}

asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
