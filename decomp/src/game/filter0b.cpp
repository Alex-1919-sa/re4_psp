// game/filter0b: captured-screen overlay (D:/Bio4/Prog/filter0b.cpp). The captured frame is blended
// back once as the cross-fade used by the sub screens and result screens.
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

// Captured-screen overlay: Filter0bCapture copies the frame buffer to a half-size texture that
// is blended back with filter0b_alpha (once per SetAlpha) inside the letterbox area.


void Filter0bAllocBuf();
void Filter0bFreeBuf();
void Filter0bCapture();
void Filter0bSetAlpha(u8 alpha);
void Filter0bRender();
void Filter0bGetEFB(int div, int div2);
void Filter0bGXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, f32 ofs, int div);
void Filter0bDrawBuffer();

void* filter0b_buff = 0;
u8 filter0b_alpha = 0;

// Boot: same as the room init.
void Filter0bInit()
{
    Filter0bRoomInit();
}

// Room init: buffer pointer and alpha cleared.
void Filter0bRoomInit()
{
    filter0b_buff = 0;
    filter0b_alpha = 0;
}

// Allocates the 0x38000-byte capture buffer (memory group 13) if not yet present.
void Filter0bAllocBuf()
{
    if (filter0b_buff == 0) {
#line 76 "D:/Bio4/Prog/filter0b.cpp"
        filter0b_buff = MEM_ALLOC(0x38000, 1, 13);
    }
}

// Frees the capture buffer.
void Filter0bFreeBuf()
{
    if (filter0b_buff) {
        Mem_free(filter0b_buff);
        filter0b_buff = 0;
    }
}

// Copies the current frame into the capture buffer.
void Filter0bCapture()
{
    Filter0bGetEFB(1, 1);
}

// Sets the alpha of the next overlay draw (0 = nothing drawn).
void Filter0bSetAlpha(u8 alpha)
{
    filter0b_alpha = alpha;
}

// Queues Filter0bRender when an alpha is pending.
void Filter0bTrans()
{
    if (filter0b_alpha == 0) {
        return;
    }
    if (Render_checkBlurPermission()) {
        AddOtDirect(0x12, (void*) 0xCDCDCDCD, Filter0bRender, 7, 0x400, 0, 0.0f);
    }
}

// Copies the frame at 1/div x 1/div2 into the capture buffer.
void Filter0bGetEFB(int div, int div2)
{
    GXRenderModeObj* rm = &Rmode;
    static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

    GXSetCopyFilter(0, rm->sample_pattern, 0, vfilter);
    GXSetTexCopySrc(0, 0, SCR_W / div, SCR_H / div);
    GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 6, 1);
    GXCopyTex(filter0b_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// OT callback: draws the captured frame and restores scissor/fog.
void Filter0bRender()
{
    DCInvalidateRange(filter0b_buff, 0x38000);
    GXSetScissor(0, 56, SCR_W, SCR_H - 111);
    Filter0bDrawBuffer();
    SetScissorState();
    LightMgr.setFog();
}

// Draws the capture buffer as a screen quad (letterboxed) with the given alpha. PSP: GE vertices
// (GX: blend SRCALPHA/INVSRCALPHA, no z, colour = texture, alpha = vertex).
void Filter0bGXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, f32 ofs, int div)
{
    static const GeMode m = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_DECAL, 0 };
    GXTexObj tex;
    u32 c = ge_rgba(0xFF, 0xFF, 0xFF, (u8) alpha);

    GXInitTexObj(&tex, filter0b_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    GeVtx* q = ge_imm(&m, GE_QUADS, 4, &tex, 0);
    ge_v(&q[0], x - ofs, y - ofs, z, u, v, c);
    ge_v(&q[1], x + (f32) SCR_W / s + ofs, y - ofs, z, u + 1.0f, v, c);
    ge_v(&q[2], x + (f32) SCR_W / s + ofs, y + (f32) SCR_H / s + ofs, z, u + 1.0f, v + 1.0f, c);
    ge_v(&q[3], x - ofs, y + (f32) SCR_H / s + ofs, z, u, v + 1.0f, c);
}

// Draws the captured frame once with filter0b_alpha and clears the alpha.
void Filter0bDrawBuffer()
{
    Mtx44 proj;
    f32 y = 0.0f;
    f32 z;
    u8 a;

    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
    y = 0.0f;
    z = 65530.0f;
    a = filter0b_alpha;
    filter0b_alpha = 0;
    Filter0bGXDraw(y, y, z, y, y, (f32) a, 1.0f, 1.0f, 1);
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
}

asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
