// game/filter03: alpha glow filter (D:/Bio4/Prog/filter03.cpp) that blurs the frame's alpha channel
// and blends it over the screen. Rooms and enemies request it with Filter03SetParam.
#include "filter.h"
#include "light.h"
#include "gx.h"
#include "main_sub.h"
#include "main_mem.h"
#include "os_vi.h"
#include "db_log.h"
#include "trans_ot.h"
#include "global.h"
#include "view.h"
#include "ge_imm.h"

// Glow filter: the frame buffer's alpha is copied to quarter-size textures, blurred by drawing it
// back with pixel offsets, then blended over the screen with the requested color.

struct Flt03Work {
    int on;      // 0x00
    u32 level;   // 0x04  blur spread (level_tbl3 rows)
    u32 loop;    // 0x08  feedback passes
    u8 r;        // 0x0C
    u8 g;        // 0x0D
    u8 b;        // 0x0E
    u8 pri;      // 0x0F  0xFF = locked
    int flag;    // 0x10  sets pG->flags_5010 bit 0x80 while active
};


void* filter03_buff = 0;
Flt03Work flt03;

static const f32 level_tbl3[32] = { 0.008f, 0.008f, 0.008f, 0.008f, 0.008f, 0.016f, 0.008f, 0.016f };

void Filter03Render();
void Filter03GetEFB(int div, int div2);
void Filter03GXDraw(const GeMode* m, f32 x, f32 y, f32 z, f32 u, f32 v, u8 r, u8 g, u8 b, u8 a, f32 s, int div, int fmt);
static void Filter03DrawBuffer();

// Boot: forgets the buffer.
void Filter03Init()
{
    filter03_buff = 0;
}

// Room init: glow off, default level 1 / 2 passes / orange colour.
void Filter03RoomInit()
{
    filter03_buff = 0;
    memclr_asm(&flt03, sizeof(Flt03Work));
    flt03.level = 1;
    flt03.loop = 2;
    flt03.r = 0xFF;
    flt03.g = 0x80;
    flt03.b = 0x40;
}

// Requests the glow this frame: passes = level + 2 (min 0), colour r,g,b; a request only replaces a
// pending one of lower priority (pri 0xFF = locked); flag != 0 raises Status_flg[1] 0x80.
void Filter03SetParam(int level, u8 r, u8 g, u8 b, u8 pri, int bUse_AlphaDraw2)
{
    if (flt03.on == 1) {
        if (flt03.pri == 0xFF) {
            return;
        }
        if (pri != 0xFF && flt03.pri < pri) {
            return;
        }
    }
    flt03.on = 1;
    flt03.pri = pri;
    if (level < -2) {
        level = -2;
    }
    flt03.loop = level + 2;
    flt03.r = r;
    flt03.g = g;
    flt03.b = b;
    flt03.flag = bUse_AlphaDraw2;
    if (bUse_AlphaDraw2) {
        StaFlagOn(pG, STA_ALPHA_DRAW2);
    }
}

// Queues Filter03Render when a request is pending (and clears the request).
void Filter03Trans()
{
    static int use_filter3 = 1;

    if (use_filter3 == 0) {
        return;
    }
    if (flt03.on == 0) {
        return;
    }
    flt03.on = 0;
    if (Render_checkBlurPermission()) {
        AddOtDirect(0x12, (void*) 0xCDCDCDCD, Filter03Render, 7, 0x400, 0, 0.0f);
    }
}

// Copies the frame alpha at 1/div x 1/div2 into the filter buffer.
void Filter03GetEFB(int div, int div2)
{
    GXRenderModeObj* rm = &Rmode;
    static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

    GXSetCopyFilter(0, rm->sample_pattern, 0, vfilter);
    GXSetTexCopySrc(0, 0, SCR_W / div, SCR_H / div);
    GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 0x27, 1);
    GXCopyTex(filter03_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// OT callback: runs the glow passes without scissor and restores the fog; clears Status_flg[1] 0x80
// unless flag was set.
void Filter03Render()
{
    SetNoScissor();
    filter03_buff = GetDrawTmpBufAddr(8);
    if (filter03_buff == 0) {
        pLog->warn(0, 0, "Filter03Trans() : not enough memory");
        return;
    }
    DCInvalidateRange(filter03_buff, 0x38000);
    Filter03DrawBuffer();
    LightMgr.setFog();
    SetScissorState();
    if (flt03.flag == 0) {
        StaFlagOff(pG, STA_ALPHA_DRAW2);
    }
}

// Draws the buffer as a screen quad (scale s, offset u,v, colour r,g,b,a). PSP: GE vertices, mode m.
void Filter03GXDraw(const GeMode* m, f32 x, f32 y, f32 z, f32 u, f32 v, u8 r, u8 g, u8 b, u8 a, f32 s, int div, int fmt)
{
    GXTexObj tex;
    u32 c = ge_rgba(r, g, b, a);

    GXInitTexObj(&tex, filter03_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, fmt, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    GeVtx* q = ge_imm(m, GE_QUADS, 4, &tex, 0);
    ge_v(&q[0], x, y, z, u, v, c);
    ge_v(&q[1], x + (f32) SCR_W / s, y, z, u + 1.0f, v, c);
    ge_v(&q[2], x + (f32) SCR_W / s, y + (f32) SCR_H / s, z, u + 1.0f, v + 1.0f, c);
    ge_v(&q[3], x, y + (f32) SCR_H / s, z, u, v + 1.0f, c);
}

// The glow passes: 1/2, 1/4 copies, then `loop` feedback passes with the level_tbl3 offsets, and the
// final additive draw in flt03 colour.
static void Filter03DrawBuffer()
{
    Mtx44 proj;
    f32 zero = 0.0f;
    f32 x;
    f32 y;
    f32 px;
    f32 py;
    f32 z;
    u32 i;
    int j;
    int n;
    static f32 ppx = 0.0f;
    static f32 ppy = 0.0f;

    // PSP: GE state. The blur passes write only the alpha (GX colour update off, blend ONE/ZERO) as texture alpha x
    // vertex alpha x 2 (TEV scale 2: vertex alpha doubled on the CPU, 0xFF saturates); the last pass adds texture x
    // flt03 colour x 2 (GE_DBL). No z (GX z off), no alpha test.
    static const GeMode m_pass = { GE_NOBLEND, GE_NOZ, GE_NOAT, GE_T_MODA, GE_NOCOL | GE_AW };
    static const GeMode m_add = { GE_ADD, GE_NOZ, GE_NOAT, GE_T_MODA | GE_DBL, 0 };
    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
    zero = 0.0f;
    y = 0.0f;
    x = 0.0f;
    px = 0.0f;
    py = 0.0f;
    z = 65530.0f;
    Filter03GetEFB(1, 1);
    Filter03GXDraw(&m_pass, px, py, z, 0.0f, 0.0f, 0xFF, 0xFF, 0xFF, 0xFF, 2.0f, 1, 1);
    Filter03GetEFB(2, 2);
    Filter03GXDraw(&m_pass, px, py, z, 0.0f, 0.0f, 0xFF, 0xFF, 0xFF, 0xFF, 4.0f, 2, 1);
    for (i = 0; i < flt03.loop; i++) {
        n = 4;
        switch (flt03.level) {
        case 0:
            n = 1;
            break;
        case 1:
            n = 2;
            break;
        case 2:
            n = 3;
            break;
        case 3:
            n = 4;
            break;
        case 4:
            n = 5;
            break;
        case 5:
            n = 6;
            break;
        case 6:
            n = 7;
            break;
        case 7:
            n = 8;
            break;
        }
        for (j = 0; j < n; j++) {
            f32 t;

            Filter03GetEFB(4, 4);
            t = level_tbl3[j];
            switch (j) {
            case 0:
            case 4:
                x = zero - t;
                y = zero;
                break;
            case 1:
            case 5:
                x = zero + t;
                y = zero;
                break;
            case 2:
            case 6:
                x = zero;
                y = zero - t;
                break;
            case 3:
            case 7:
                x = zero;
                y = zero + t;
                break;
            }
            x += ppx;
            y += ppy;
            Filter03GXDraw(&m_pass, px, py, z, x, y, 0xFF, 0xFF, 0xFF, 0xFF, 4.0f, 4, 1);   // alpha 0x80 x 2
        }
    }
    Filter03GetEFB(4, 4);
    SetScissorState();
    Filter03GXDraw(&m_add, px, py, z, x, y, flt03.r, flt03.g, flt03.b, 0xFF, 1.0f, 4, 1);
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
}

asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
