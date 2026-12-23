// game/filter09 (D:/Bio4/Prog/filter09.cpp): the pause / stop screen filter that blends a copy of
// the last frame back every frame. FilterTrans skips every other filter while it is in use.
#include "filter.h"
#include "light.h"
#include "gx.h"
#include "main_sub.h"
#include "main_mem.h"
#include "os_vi.h"
#include "db_log.h"
#include "trans_ot.h"
#include "view.h"
#include "ge_imm.h"
#include "global.h"
#include "camera.h"
#include "player.h"
#include "math_sub.h"

// Screen fade-out filter: keeps a half-size copy of the last frame and blends it back,
// spreading it outwards (g_bSpred) while the game is stopped.

int GetDrawTmpBufType();

void Filter09Render();
void Filter09GetEFB(int div, int div2);
static void Filter09GXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, f32 ofs, int div);
void Filter09DrawBuffer();
void Filter09GetEFB_801D19E0();
void Filter09SetbUse(int use, int spred);

void* filter09_buff = 0;
#ifdef RE4_PSP
extern "C" int glue_door_copy;   // port/glue/gx.c: frame copies on
#endif
static int g_bUse;
int g_bSpred;
int g_bGet;

// Boot: same as the room init.
void Filter09Init()
{
    Filter09RoomInit();
}

// Room init: off, no capture pending.
void Filter09RoomInit()
{
    filter09_buff = 0;
    g_bUse = 0;
    g_bGet = 0;
}

// Queues Filter09Render (called from the stop screen code, not FilterTrans).
// Never called (the original linker dropped the body; its 0.0f pool constant stayed).
static void Filter09Trans()
{
    if (Render_checkBlurPermission()) {
        AddOtDirect(0x12, (void*) 0xCDCDCDCD, Filter09Render, 7, 0x400, 0, 0.0f);
    }
}

// Copies the frame at 1/div x 1/div2 into the filter buffer.
void Filter09GetEFB(int div, int div2)
{
    GXRenderModeObj* rm = &Rmode;
    static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

    GXSetCopyFilter(0, rm->sample_pattern, 0, vfilter);
    GXSetTexCopySrc(0, 0, SCR_W / div, SCR_H / div);
    GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 6, 1);
    GXCopyTex(filter09_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// OT callback while in use: takes temp buffer 12 (error when someone else holds a temp buffer and no
// capture was requested) and draws the stored frame.
void Filter09Render()
{
    if (g_bUse == 0) {
        return;
    }
#ifdef RE4_PSP
    // PSP port: the blur between two rooms. Any effect of the room that had taken the shared buffer in this frame (heat, water,
    // fire) switched it off: some passages, stairs above all, only went black (user, 2026-12-23). The copy is in video memory
    // and the address only names it: one of its own, and copies are on for this draw alone.
    if (g_bSpred == 1) {
        static u8 door_buff[32] __attribute__((aligned(32)));
        filter09_buff = door_buff;
        glue_door_copy = 1;
        GXSetScissor(0, 56, SCR_W, SCR_H - 111);
        Filter09DrawBuffer();
        ge_imm_flush();
        glue_door_copy = 0;
        SetScissorState();
        LightMgr.setFog();
        return;
    }
#endif
    if (g_bGet == 0 && GetDrawTmpBufType() != 0) {
        pLog->err(0, 0, "Filter09SetbUse() : someone use TmpBuffer!!");
        return;
    }
    filter09_buff = GetDrawTmpBufAddr(12);
    if (filter09_buff == 0) {
        pLog->warn(0, 0, "Filter09Trans() : not enough memory");
        return;
    }
    DCInvalidateRange(filter09_buff, 0x38000);
    GXSetScissor(0, 56, SCR_W, SCR_H - 111);
    Filter09DrawBuffer();
    SetScissorState();
    LightMgr.setFog();
}

// Draws the buffer as a screen quad scaled by ofs around the centre. PSP: GE vertices
// (GX: blend SRCALPHA/INVSRCALPHA, no z, colour = texture, alpha = vertex).
static void Filter09GXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, f32 ofs, int div)
{
    static const GeMode m = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_DECAL, 0 };
    GXTexObj tex;
    u32 c = ge_rgba(0xFF, 0xFF, 0xFF, (u8) alpha);

    GXInitTexObj(&tex, filter09_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    GeVtx* q = ge_imm(&m, GE_QUADS, 4, &tex, 0);
    ge_v(&q[0], x - ofs, y - ofs, z, u, v, c);
    ge_v(&q[1], x + (f32) SCR_W / s + ofs, y - ofs, z, u + 1.0f, v, c);
    ge_v(&q[2], x + (f32) SCR_W / s + ofs, y + (f32) SCR_H / s + ofs, z, u + 1.0f, v + 1.0f, c);
    ge_v(&q[3], x - ofs, y + (f32) SCR_H / s + ofs, z, u, v + 1.0f, c);
}

// Captures the frame when requested, draws it back, and with g_bSpred adds the expanding
// fade_alpha/fade_scale copy and recaptures (feedback ripple).
#ifdef RE4_PSP
// PSP port: the door's blur. The original feeds its own picture back every frame; on the GE each pass moved it a little and
// after 50 frames the blur ran upwards (user). Here every frame starts from the frozen scene: one copy, drawn over it in
// layers that grow around the middle of the picture (the door), more and more.
static void Filter09DoorBlur()
{
    static const GeMode m = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_DECAL, 0 };
    enum { LAYERS = 12 };
    static int cnt;
    GXTexObj tex;
    f32 w = (f32) SCR_W, h = (f32) SCR_H;
    static f32 cx, cy;

    if (g_bGet == 1) {
        g_bGet = 0;
        cnt = 0;
        OSReport("door blur: room %03x to %03x\n", pG->room_id, pG->RoomNo_next);
        // where the door is on the screen: its middle, 1 m up and 0.9 m in front of the player, who faces it (user: the blur
        // must go to the door; around the middle of the picture it still ran a little upwards)
        f32 bh = h - 111.0f;   // the part between the bars
        cx = w * 0.5f;
        cy = 56.0f + bh * 0.5f;
        if (pPL != NULL) {
            CAMERA* cam = &pG->Camera;
            Vec p = pPL->pos, q;
            p.x += sinf(pPL->ang.y) * 900.0f;
            p.y += 1000.0f;
            p.z += cosf(pPL->ang.y) * 900.0f;
            PSMTXMultVec(cam->v_mat, &p, &q);
            if (q.z < -300.0f) {
                f32 nx = (cam->ProjMat[0][0] * q.x + cam->ProjMat[0][2] * q.z) / -q.z;
                f32 ny = (cam->ProjMat[1][1] * q.y + cam->ProjMat[1][2] * q.z) / -q.z;
                f32 x = w * 0.5f * (1.0f + nx), y = h * 0.5f * (1.0f - ny);
                cx = x < w * 0.25f ? w * 0.25f : x > w * 0.75f ? w * 0.75f : x;
                cy = y < 56.0f + bh * 0.3f ? 56.0f + bh * 0.3f : y > 56.0f + bh * 0.8f ? 56.0f + bh * 0.8f : y;
            }
        }
    }
    cnt++;
    // only the picture between the game's black bars. With the whole frame the bars were in the copy too: for the first frames,
    // while the layers have hardly grown, their edge came into the picture, a black line at the bottom above all (user, 2026-12-23)
    GXSetTexCopySrc(0, 56, SCR_W, SCR_H - 111);
    GXSetTexCopyDst(SCR_W >> 1, SCR_H >> 1, 6, 1);
    GXCopyTex(filter09_buff, 0);
    GXPixModeSync();
    GXInvalidateTexAll();
    GXInitTexObj(&tex, filter09_buff, SCR_W >> 1, SCR_H >> 1, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    f32 t = cnt < 50 ? cnt / 50.0f : 1.0f;
    f32 near_s = 0.25f * t * t, far_s = 0.12f * t + 1.1f * t * t;   // growth of the first and the last layer
    const f32 top = 56.0f, bottom = h - 55.0f;
    const f32 u0 = 0.5f / 240.0f, u1 = 1.0f - u0, v0 = 0.5f / 136.0f, v1 = 1.0f - v0;   // half a texel in: past the copy's edge is no picture
    for (int i = 0; i < LAYERS; i++) {
        f32 k = 1.0f + near_s + (far_s - near_s) * i / (LAYERS - 1);
        // equal shares: layer i over i others; the first one comes in over the sharp scene
        f32 a = i == 0 ? (cnt < 8 ? cnt / 8.0f : 1.0f) : 1.0f / (i + 1);
        u32 c = ge_rgba(0xFF, 0xFF, 0xFF, (u8) (a * 255.0f));
        GeVtx* q = ge_imm(&m, GE_QUADS, 4, &tex, 0);
        ge_v(&q[0], cx - cx * k, cy - (cy - top) * k, 65530.0f, u0, v0, c);
        ge_v(&q[1], cx + (w - cx) * k, cy - (cy - top) * k, 65530.0f, u1, v0, c);
        ge_v(&q[2], cx + (w - cx) * k, cy + (bottom - cy) * k, 65530.0f, u1, v1, c);
        ge_v(&q[3], cx - cx * k, cy + (bottom - cy) * k, 65530.0f, u0, v1, c);
    }
}
#endif

void Filter09DrawBuffer()
{
    Mtx44 proj;
    f32 y = 0.0f;
    f32 z;
    int a;
    static f32 fade_alpha = 64.0f;
    static f32 fade_scale = 20.0f;

    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
#ifdef RE4_PSP
    if (g_bSpred == 1) {
        Filter09DoorBlur();
        GXSetZMode(1, 3, 1);
        GXSetAlphaUpdate(1);
        return;
    }
#endif
    y = 0.0f;
    z = 65530.0f;
    if (g_bGet == 1) {
        g_bGet = 0;
        Filter09GetEFB(1, 1);
    }
    a = 0xFF;
    Filter09GXDraw(y, y, z, y, y, (f32) (u8) a, 1.0f, 1.0f, 1);
    if (g_bSpred == 1) {
        Filter09GXDraw(y, y, z, y, y, fade_alpha, 1.0f, fade_scale, 1);
        Filter09GetEFB(1, 1);
    }
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
}

// Requests a fresh capture of the frame on the next render.
void Filter09GetEFB_801D19E0()
{
    g_bGet = 1;
}

// Turns the stop filter on/off and selects the spreading variant.
void Filter09SetbUse(int use, int bSpred)
{
    g_bUse = use;
    g_bSpred = bSpred;
}

// 1 while the stop filter is in use (FilterTrans then skips the other filters).
int Filter09GetbUse()
{
    return g_bUse;
}

asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
asm(".section .sbss,\"aw\",@nobits\n\t.balign 8\n\t.text");
