// game/esp0f.cpp: effect id 0x0F, a screen-distortion sprite that draws a half-resolution copy of
// the frame through its own texture as an alpha mask. Used for heat haze and shock rings.

#include "light.h"
#include "atari.h"
#include "gx.h"
#include "global.h"
#include "math_sub.h"
#include "esp.h"
#include "main_sub.h"
#include "view.h"
#include "ge_imm.h"


struct Esp0fWork {
    u8 Pow;  // 0x00 TEV colour scale of the copied frame (0..2)
};

// Screen distortion sprite: copies the frame buffer into a texture and draws the sprite with
// that texture projected onto it, modulated by the sprite's own texture.
class cEsp0f : public cEsp {
public:
    Esp0fWork m_Free;  // 0xF8

    virtual void move();
    virtual int SetFreeWork(cEspSeqTbl* gen, u32* seed);
};

void EspGeMode(cEsp* esp, GeMode* m);
u32 EspGeChanCol(cEsp* esp, GXColor col);   // esp01.cpp
void EspGeTexGen(GeVtx* v, const f32 (*tm)[4], int proj, f32 x, f32 y, f32 z);

// EspCreateTbl[0x0F] factory.
cEsp* Esp0f_Create()
{
    return new cEsp0f;
}

// Standard sprite update; released when the animation ends.
void cEsp0f::move()
{
    if (CommonMove()) {
        if (!AnmMove()) {
            PushEsp(this);
        }
    }
}

// EspTransTbl[0x0F]: builds the sprite matrix (screen ortho / camera-facing / fully rotated with
// Tool_flg bit0), copies the frame buffer into a half-size texture, sets up 3 TEV stages (frame
// copy scaled by Pow, sprite texture as alpha) and draws the quad; then restores the GX state.
void Esp0f_Trans(cEsp0f* esp)
{
    static Mtx Matrix = {
        { 0.001953125f, 0.0f, 0.0f, 0.0f },
        { 0.0f, 0.0029762f, -0.167f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f },
    };
    Mtx44 proj;
    cAnm* anm;
    void* buf;
    f32 sx;
    f32 sy;
    f32 ox;
    f32 oy;
    f32 x0;
    f32 y0;
    f32 z;

    if (!EspGetAnmAddr(esp->m_Tex_id, &anm)) {
        pLog->err(0, 0, "ESP : TexId[%x] no data", esp->m_Tex_id);
        return;
    }
    CameraCurrentProjection();
    if ((s8)esp->m_Parts_no >= -8 && (s8)esp->m_Parts_no <= -3) {
        PSMTXIdentity(esp->m_Mat);
        RotMatrix(esp->m_Mat, &esp->m_Ang);
        TransMatrix(esp->m_Mat, &esp->m_Pos);
        C_MTXOrtho(proj, 0.0f, 448.0f, 0.0f, 512.0f, 0.0f, -100.0f);
        GXSetProjection(proj, 1);
    } else if (!(esp->m_Tool_flg & 1)) {
        Vec p;
        Mtx m;

        PSMTXIdentity(esp->m_Mat);
        PSMTXRotRad(esp->m_Mat, 'z', esp->m_Ang.z);
        PSMTXConcat(pG->Camera.v_mat, esp->parent->mat, m);
        PSMTXMultVec(m, &esp->m_Pos, &p);
        esp->m_Mat[0][3] = p.x;
        esp->m_Mat[1][3] = p.y;
        esp->m_Mat[2][3] = p.z;
    } else {
        Mtx m;

        PSMTXIdentity(esp->m_Mat);
        RotMatrix(esp->m_Mat, &esp->m_Ang);
        TransMatrix(esp->m_Mat, &esp->m_Pos);
        PSMTXConcat(pG->Camera.v_mat, esp->parent->mat, m);
        PSMTXConcat(m, esp->m_Mat, esp->m_Mat);
    }
    GXTexObj tex;
    // PSP: GE state: alpha > 1, z LEQUAL without write, no fog (GXSetFog off on the GameCube)
    GXColor col;
    GeMode m;
    esp->ChannelCol(&col);
    EspGeMode(esp, &m);
    m.aref = 1;
    m.tfx = GE_T_MOD;
    m.fl = 0;
    u32 c = EspGeChanCol(esp, col);
    sx = esp->m_Size_base_x * esp->m_Size_mul;
    sy = esp->m_Size_base_y * esp->m_Size_mul;
    ox = -anm->Cx;
    oy = (f32)anm->Cy;
    z = 1.0f;
    if (ox == 0.0f) {
        ox = -anm->Width * 0.5f;
    }
    if (oy == 0.0f) {
        oy = anm->Height * 0.5f;
    }
    x0 = ox * sx / anm->Width;
    y0 = oy * sy / anm->Height;
    buf = GetDrawTmpBufAddr(3);
    if (buf == NULL) {
        pLog->warn(0, 0, "Esp0d() : not enough memory");
        return;
    }
    GXSetTexCopySrc(0, 0, (u32)Screen.width, (u32)Screen.height);
    GXSetTexCopyDst((u32)Screen.width / 2, (u32)Screen.height / 2, 6, 1);
    GXCopyTex(buf, 0);
    GXPixModeSync();
    GXInvalidateTexAll();
    GXInitTexObj(&tex, buf, (u32)Screen.width / 2, (u32)Screen.height / 2, 6, 0, 0, 0);
    GXInitTexObjLOD(&tex, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
    Mtx tm;
    int proj3d = !((s8)esp->m_Parts_no >= -8 && (s8)esp->m_Parts_no <= -3);
    if (!proj3d) {
        PSMTXConcat(Matrix, esp->m_Mat, tm);
    } else {
        Mtx pm;

        C_MTXLightPerspective(pm, pG->Camera.param.Fovy, 1.3333334f, 0.5f, -0.5f, 0.5f, 0.5f);
        PSMTXConcat(pm, esp->m_Mat, tm);
    }
    // TODO PSP: approximated as copy x colour. The GameCube drew colour x (1 - copy x Pow (x1/x2/x4)) with the alpha of
    // the sprite's own texture (TEV stage 2): no GE equivalent. The draw samples an EFB copy and is skipped anyway.
    static const f32 q[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
    GeVtx* v = ge_imm(&m, GE_QUADS, 4, &tex, 0);
    for (int i = 0; i < 4; i++, v++) {
        f32 px = x0 + sx * q[i][0];
        f32 py = y0 - sy * q[i][1];
        ge_xf(v, esp->m_Mat, px, py, z);
        EspGeTexGen(v, tm, proj3d, px, py, z);
        v->c = c;
    }
}

// Brightness scale Pow from Work8[0] (0..2, else fails).
int cEsp0f::SetFreeWork(cEspSeqTbl* pSeq, u32* pRand_seed)
{
    m_Free.Pow = pSeq->Work8[0];
    if (m_Free.Pow > 2) {
        pLog->err(0, 0, "ESP_0F : Power[%d] invalid", m_Free.Pow);
        return 0;
    }
    return 1;
}
