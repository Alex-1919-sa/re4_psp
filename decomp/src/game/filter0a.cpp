// game/filter0a (D:/Bio4/Prog/filter0a.cpp): masked blur filter that blends a feedback blur of the
// frame back through an ID-system texture mask, used for the scope and binocular vignette.
#include "filter.h"
#include "light.h"
#include "gx.h"
#include "main_sub.h"
#include "main_mem.h"
#include "os_vi.h"
#include "db_log.h"
#include "trans_ot.h"
#include "global.h"
#include "id_sys.h"
#include "texture.h"
#include "view.h"
#include "ge_imm.h"

// Blur filter with an optional ID-texture mask (filter0a_mask_id) blended over the result.


GXTexObj* filter0a_mask_tex(GXTexObj* tex);
void Filter0aRender();
void Filter0aGetEFB(int div, int div2);
void Filter0aGXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, int div, int mask);
void Filter0aDrawBuffer();

u8 use_filter0a = 0;
u8 filter0a_mask_flag = 0;
u8 filter0a_mask_id = 0;
u8 filter0a_mask_alpha = 0;
void* filter0a_buff = 0;

static const f32 level_tbl2[32] = { 0.002f, 0.004f, 0.002f, 0.004f, 0.008f, 0.016f, 0.008f, 0.016f };

// Loads the mask texture (CI8/CI4 with its TLUT, or direct) from the id texture work into map 1. PSP: inits *tex
// for ge_imm (TLUT slot 1) and returns it; NULL without a mask.
GXTexObj* filter0a_mask_tex(GXTexObj* tex)
{
    GXTlutObj tlut;
    TEX_WK* wk;
    TEXDescriptor* desc;
    TEXHeader* hdr;
    CLUTHeader* clut;

    if (filter0a_mask_flag == 0) {
        return NULL;
    }
    wk = IdGetTexWk(filter0a_mask_id, 1);
    if (wk == 0) {
        return NULL;
    }
    desc = TEXGet(wk->Tpl_addr, 0);
    hdr = desc->textureHeader;
    if (hdr->format == 8 || hdr->format == 9) {
        GXInitTexObjCI(tex, hdr->data, hdr->width, hdr->height, hdr->format, 0, 0, 0, 1);
        clut = desc->CLUTHeader;
        GXInitTlutObj(&tlut, clut->data, clut->format, clut->numEntries);
        ge_imm_tlut(&tlut, 1);
    } else {
        GXInitTexObj(tex, hdr->data, hdr->width, hdr->height, hdr->format, 0, 0, 0);
        // PSP: the header's texture key for the glue (conv.py tex_stamp)
        GXInitTexObjLOD(tex, (GXTexFilter) hdr->minFilter, (GXTexFilter) hdr->magFilter, 0.0f, 0.0f, hdr->LODBias, 0, 0, 0);
    }
    return tex;
}

// Boot: off, no mask.
void Filter0aInit()
{
    filter0a_buff = 0;
    use_filter0a = 0;
    filter0a_mask_flag = 0;
    filter0a_mask_id = 0;
}

// Room init: off, no mask.
void Filter0aRoomInit()
{
    filter0a_buff = 0;
    use_filter0a = 0;
    filter0a_mask_flag = 0;
    filter0a_mask_id = 0;
}

// Queues Filter0aRender when enabled and the thermal scope is not active.
void Filter0aTrans()
{
    if (use_filter0a == 0) {
        return;
    }
    if (StaFlagChk(pG, STA_THERMO_GRAPH)) {
        return;
    }
    if (Render_checkBlurPermission()) {
        AddOtDirect(0x12, (void*) 0xCDCDCDCD, Filter0aRender, 7, 0x400, 0, 0.0f);
    }
}

// Copies the frame at 1/div x 1/div2 into the filter buffer.
void Filter0aGetEFB(int div, int div2)
{
    GXRenderModeObj* rm = &Rmode;
    static u8 vfilter[7] __attribute__((aligned(32))) = { 32, 0, 0, 0, 0, 0, 32 };

    GXSetCopyFilter(0, rm->sample_pattern, 0, vfilter);
    GXSetTexCopySrc(0, 0, SCR_W / div, SCR_H / div);
    GXSetTexCopyDst((SCR_W >> 1) / div2, (SCR_H >> 1) / div2, 6, 1);
    GXCopyTex(filter0a_buff, 0);
    GXSetCopyFilter(rm->aa, rm->sample_pattern, 1, rm->vfilter);
    GXPixModeSync();
    GXInvalidateTexAll();
}

// OT callback: runs the blur passes and restores the fog.
void Filter0aRender()
{
    filter0a_buff = GetDrawTmpBufAddr(13);
    if (filter0a_buff == 0) {
        pLog->warn(0, 0, "Filter0aTrans() : not enough memory");
        return;
    }
    DCInvalidateRange(filter0a_buff, 0x38000);
    Filter0aDrawBuffer();
    LightMgr.setFog();
}

// Draws the buffer as a screen quad; mask != 0 adds the mask texture stage. PSP: GE vertices (GX: blend
// SRCALPHA/INVSRCALPHA, no z, colour = texture, alpha = the lit vertex alpha (amb = mat = vertex, no lights: alpha
// squared). TODO: the GX mask stage adds the mask's alpha; the GE pair (CMPR + I4/I8 mask of one size) does not
// take an RGBA8 copy, so the mask is ignored.
void Filter0aGXDraw(f32 x, f32 y, f32 z, f32 u, f32 v, f32 alpha, f32 s, int div, int mask)
{
    static const GeMode m = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_DECAL, 0 };
    GXTexObj tex;
    GXTexObj mtex;
    u32 a = (u8) alpha;
    u32 c = ge_rgba(0xFF, 0xFF, 0xFF, a * a / 255);

    GXInitTexObj(&tex, filter0a_buff, (SCR_W >> 1) / div, (SCR_H >> 1) / div, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    GeVtx* q = ge_imm(&m, GE_QUADS, 4, &tex, mask ? filter0a_mask_tex(&mtex) : NULL);
    ge_v(&q[0], x, y, z, u, v, c);
    ge_v(&q[1], x + (f32) SCR_W / s, y, z, u + 1.0f, v, c);
    ge_v(&q[2], x + (f32) SCR_W / s, y + (f32) SCR_H / s, z, u + 1.0f, v + 1.0f, c);
    ge_v(&q[3], x, y + (f32) SCR_H / s, z, u, v + 1.0f, c);
}

// Quarter copy, nFeedLp feedback passes with the level_tbl2 offsets, then the masked blend with
// filter0a_mask_alpha.
void Filter0aDrawBuffer()
{
    Mtx44 proj;
    f32 y = 0.0f;
    f32 x;
    f32 px;
    f32 py;
    f32 z;
    u8 a;
    u32 i;
    int j;
    int n;
    static u32 FocusLevel = 7;
    static f32 x_old = 0.0f;
    static f32 y_old = 0.0f;
    static f32 ppx = 0.0f;
    static f32 ppy = 0.0f;
    static u32 nFeedLp = 2;

    SetNoScissor();
    C_MTXOrtho(proj, 0.0f, (f32) SCR_H, 0.0f, (f32) SCR_W, 0.0f, -65536.0f);
    GXSetProjection(proj, 1);
    y = 0.0f;
    px = 0.0f;
    z = 65530.0f;
    Filter0aGetEFB(1, 1);
    py = 0.0f;
    a = 0xFF;
    Filter0aGXDraw(px, py, z, 0.0f, 0.0f, (f32) a, 4.0f, 1, 0);
    x = 0.0f;
    for (i = 0; i < nFeedLp; i++) {
        n = 4;
        switch (FocusLevel) {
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

            a = 0x80;
            Filter0aGetEFB(4, 4);
            t = level_tbl2[j];
            switch (j) {
            case 0:
            case 4:
                x = x_old - t;
                y = y_old;
                break;
            case 1:
            case 5:
                x = x_old + t;
                y = y_old;
                break;
            case 2:
            case 6:
                x = x_old;
                y = y_old - t;
                break;
            case 3:
            case 7:
                x = x_old;
                y = y_old + t;
                break;
            }
            x += ppx;
            y += ppy;
            Filter0aGXDraw(px, py, z, x, y, (f32) a, 4.0f, 4, 0);
        }
    }
    Filter0aGetEFB(4, 4);
    SetScissorState();
    Filter0aGXDraw(px, py, z, x, y, (f32) filter0a_mask_alpha, 1.0f, 4, 1);
    GXSetZMode(1, 3, 1);
    GXSetAlphaUpdate(1);
}

asm(".section .sdata,\"aw\"\n\t.balign 32\n\t.text");
