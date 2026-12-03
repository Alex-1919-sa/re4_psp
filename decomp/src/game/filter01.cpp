// game/filter01: depth-of-field filter (D:/Bio4/Prog/filter01.cpp), driven by the room light
// environment, the event focus curves (Filter01SetParam_CamZ) and rooms (Filter01SetParam).
#include "filter.h"
#include "light.h"
#include "gx.h"
#include "main_sub.h"
#include "os_vi.h"
#include "db_log.h"
#include "trans_ot.h"
#include "view.h"
#include "ge_imm.h"

// Depth-of-field filter: copies the frame buffer to a half-size texture and draws it back
// shifted by `level_tbl1[level]` pixels, in front of / behind the focus depth.

struct LensEffectWork {
    int on;     // 0x00
    int z;      // 0x04  focus depth (screen z, 0..65535)
    f32 level;  // 0x08  blur level (index into level_tbl1)
    u8 Mode;    // 0x0C  0 near, 1 far
    u8 type;    // 0x0D  0 quads by level, 1 four quads + fade
};


void* filter01_buff = 0;
LensEffectWork g_LeNear;
LensEffectWork g_LeFar;
LensEffectWork g_LeLit;

static const f32 level_tbl1[11] = { 0.0f, 0.6f, 1.5f, 2.6f, 1.5f, 1.6f, 1.6f, 2.5f, 2.6f, 4.5f, 6.6f };

void Filter01Render(LensEffectWork* w);
void Filter01SetParam(int mode, f32 level, int z, u8 type);
void Filter01SetParam_CamZ(int mode, f32 level, f32 camz, u8 type);

// Boot: focus off in the light environment and both near/far works.
void Filter01Init()
{
    filter01_buff = 0;
    LightMgr.getEnvPtr()->FocusLevel = 0;
    g_LeNear.on = 0;
    g_LeNear.Mode = 0;
    g_LeFar.on = 0;
    g_LeFar.Mode = 1;
}

// Room init: same as Filter01Init.
void Filter01RoomInit()
{
    filter01_buff = 0;
    LightMgr.getEnvPtr()->FocusLevel = 0;
    g_LeNear.on = 0;
    g_LeNear.Mode = 0;
    g_LeFar.on = 0;
    g_LeFar.Mode = 1;
}

// Queues a render for the light environment's focus (when no explicit near/far request is pending)
// and for each of the near/far requests set this frame, then clears the requests.
void Filter01Trans()
{
    if (Render_checkBlurPermission()) {
        cLightEnv* env = LightMgr.getEnvPtr();
        if (g_LeNear.on == 0 && g_LeFar.on == 0 && env->FocusLevel) {
            g_LeLit.on = 1;
            g_LeLit.z = env->FocusZ;
            g_LeLit.level = (f32) env->FocusLevel;
            g_LeLit.Mode = env->FocusMode;
            AddOtDirect(0x12, &g_LeLit, (void (*)()) Filter01Render, 7, 0x400, 0, 0.0f);
        }
        if (g_LeNear.on) {
            AddOtDirect(0x12, &g_LeNear, (void (*)()) Filter01Render, 7, 0x400, 0, 0.0f);
        }
        if (g_LeFar.on) {
            AddOtDirect(0x12, &g_LeFar, (void (*)()) Filter01Render, 7, 0x400, 0, 0.0f);
        }
        g_LeNear.on = 0;
        g_LeFar.on = 0;
    }
}

// Copy the frame buffer to the half-size blur texture.
static inline void Filter01CopyEFB(u8* vf)
{
    GXRenderModeObj* rm = &Rmode;

    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, vf);
    GXSetTexCopySrc(0, 0, SCR_W, SCR_H);
    GXSetTexCopyDst(SCR_W / 2, SCR_H / 2, 6, 1);
    GXCopyTex(filter01_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// PSP: one screen quad of the blur copy at (x, y), depth z, white with alpha a
static void Filter01Quad(const GeMode* m, GXTexObj* tex, f32 x, f32 y, f32 z, u32 a)
{
    u32 c = ge_rgba(0xFF, 0xFF, 0xFF, a);
    GeVtx* v = ge_imm(m, GE_QUADS, 4, tex, 0);
    ge_v(&v[0], x, y, z, 0.0f, 0.0f, c);
    ge_v(&v[1], x + (f32) SCR_W, y, z, 1.0f, 0.0f, c);
    ge_v(&v[2], x + (f32) SCR_W, y + (f32) SCR_H, z, 1.0f, 1.0f, c);
    ge_v(&v[3], x, y + (f32) SCR_H, z, 0.0f, 1.0f, c);
}

// OT callback: copies the frame, then draws it back 1..4 times shifted diagonally by the level's
// pixel offset (type 0: number of taps from the level; type 1: four taps scaled by level*0.33 plus
// an extra fade pass for levels > 1), each pass Z-tested at the focus depth (+100 per pass).
void Filter01Render(LensEffectWork* w)
{
    GXTexObj tex;
    Mtx44 proj;
    f32 lv = level_tbl1[(u8) w->level];
    f32 z = 0.0f;
    f32 x;
    f32 y;
    f32 cx;
    f32 cy;
    int i;
    static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

    filter01_buff = GetDrawTmpBufAddr(6);
    if (filter01_buff == 0) {
        pLog->warn(0, 0, "Filter01Trans() : not enough memory");
        return;
    }
    DCInvalidateRange(filter01_buff, 0x38000);
    Filter01CopyEFB(vfilter);
    GXInitTexObj(&tex, filter01_buff, SCR_W / 2, SCR_H / 2, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
    x = 0.0f;
    y = 0.0f;
    cx = 0.0f;
    cy = 0.0f;
    // PSP: GE state (GX: blend SRCALPHA/INVSRCALPHA, colour = texture, alpha = the lit vertex alpha); near: z GEQUAL, far: z LEQUAL
    static const GeMode m_near = { GE_ALPHA, GE_Z_LE, GE_NOAT, GE_T_DECAL, 0 };
    static const GeMode m_far = { GE_ALPHA, GE_Z_GE, GE_NOAT, GE_T_DECAL, 0 };
    const GeMode* m = &m_far;
    switch (w->Mode) {
    case 0:
        m = &m_near;
        z = (f32) w->z;
        break;
    case 1:
        z = (f32) w->z;
        break;
    default:
        pLog->err(0, 0, "Filter01: [%d]invalid FocusMode.", w->Mode);
        break;
    }
    if (w->type == 0) {
        int n = 4;
        static f32 fc_z_plus = 100.0f;

        switch ((u8) w->level) {
        case 0:
            n = 0;
            break;
        case 1:
            n = 1;
            break;
        case 2:
            n = 1;
            break;
        case 3:
            n = 1;
            break;
        case 4:
            n = 2;
            break;
        case 5:
            n = 3;
            break;
        }
        for (i = 0; i < n; i++) {
            switch (i) {
            case 0:
                x = cx - lv;
                y = cy - lv;
                break;
            case 1:
                x = cx + lv;
                y = cy + lv;
                break;
            case 2:
                x = cx + lv;
                y = cy - lv;
                break;
            case 3:
                x = cx - lv;
                y = cy + lv;
                break;
            }
            z += fc_z_plus;
            if (z > 65536.0f) {
                z = 65536.0f;
            }
            Filter01Quad(m, &tex, x, y, z, 0x40);   // GX lit channel (amb = mat = vertex, no lights): 0x80 x 0x80
        }
    } else if (w->type == 1) {
        int n = 4;
        static f32 fc_z_plus = 100.0f;

        lv = w->level * 0.33f;
        for (i = 0; i < n; i++) {
            switch (i) {
            case 0:
                x = cx - lv;
                y = cy - lv;
                break;
            case 1:
                x = cx + lv;
                y = cy + lv;
                break;
            case 2:
                x = cx + lv;
                y = cy - lv;
                break;
            case 3:
                x = cx - lv;
                y = cy + lv;
                break;
            }
            z += fc_z_plus;
            if (z > 65536.0f) {
                z = 65536.0f;
            }
            Filter01Quad(m, &tex, x, y, z, 0x40);   // GX lit channel (amb = mat = vertex, no lights): 0x80 x 0x80
        }
        if (w->level > 1.0f) {
            f32 a = w->level - 1.0f;
            u8 alpha;
            static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

            a *= 25.0f;
            if (a > 255.0f) {
                a = 255.0f;
            }
            alpha = (u8) a;
            if (a > 0.0f) {
                Filter01CopyEFB(vfilter);
                Filter01Quad(m, &tex, x + 0.25f, y + 0.25f, z, alpha * alpha / 255);   // lit: vertex alpha squared
            }
        }
    }
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
    LightMgr.setFog();
}

// Sets a focus from a normalised screen Z (0..1).
// Never called: the original linker dropped the body but kept its statics and constant pool.
static void Filter01SetParam_ScrZ(int mode, u8 type, f32 level, f32 z)
{
    static f32 Zscale = 1.0f;
    static f32 Zoffset = 1.0f;

    z = (1.0f - z) * Zscale + Zoffset;
    Filter01SetParam(mode, level, (u32) (z * 65535.0f), type);
}

// Sets a focus from a camera-space distance (units): converts through the projection to the 16-bit
// screen Z. Used by the event focus curves.
void Filter01SetParam_CamZ(int mode, f32 level, f32 camz, u8 type)
{
    static f32 Zscale = 1.0f;
    static f32 Zoffset = 1.0f;
    f32 inv;
    f32 zv;

    if (camz == 0.0f) {
        camz = 0.01f;
    }
    camz = -camz;
    inv = 1.0f / (ZFAR - ZNEAR);
    zv = (-(ZFAR * ZNEAR) * inv + (-ZNEAR * inv) * camz) * Zscale;
    Filter01SetParam(mode, level, (u32) (((1.0f / -camz) * zv + Zoffset) * 65535.0f), type);
}

// Requests this frame's near (mode 0) or far (mode 1) blur at screen depth z (0..65535) with the
// given type and level.
void Filter01SetParam(int mode, f32 level, int z, u8 type)
{
    if (mode == 0) {
        g_LeNear.on = 1;
        g_LeNear.Mode = 0;
        g_LeNear.level = level;
        g_LeNear.z = z;
        g_LeNear.type = type;
    } else {
        g_LeFar.on = 1;
        g_LeFar.Mode = 1;
        g_LeFar.level = level;
        g_LeFar.z = z;
        g_LeFar.type = type;
    }
}

// The next unit's .sdata (filter06: 32-byte aligned vfilter tables) starts 32-byte aligned.
asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
