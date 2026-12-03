// game/esp01.cpp: effect id 0x01, a motion-trail strip that the trans re-integrates from pos0 every
// frame. EspStrip_draw_poly is the quad emitter shared with esp02.

#include "atari.h"
#include "light.h"
#include "gx.h"
#include "global.h"
#include "math_sub.h"
#include "esp.h"
#include "espgen.h"
#include "ge_imm.h"

#define ESP_STRIP_PTS_MAX 16

typedef struct tagESP01_WK {
    u16 Wari_num;      // 0x00 number of strip segments (15 - gen->Work8[0], clamped)
    u16 Long_num;  // 0x02 frames between two trail points (gen->Work8[1])
    u32 x4;        // 0x04
    Vec BasePos;      // 0x08 position at the time the sprite left its parent
} ESP01_WK;

// Motion trail strip: replays the speed/acceleration backwards to get the last positions and
// draws them as a textured strip.
class cEsp01 : public cEsp {
public:
    ESP01_WK m_Free;  // 0xF8

    virtual void move();
    virtual int SetFreeWork(cEspSeqTbl* gen, u32* seed);
};

void EspStrip01_setup(cEsp01* esp);
void esp01Trans_sub(cEsp01* esp);
void EspGeMode(cEsp* esp, GeMode* m);
u32 EspGeColor(cEsp* esp, GXColor col, GeMode* m);
GXTexObj* EspGeTex(int id, int ptn, ESP_TEX_WK** out);
GXTexObj* EspGeStd(cEsp* esp, GeMode* m, ESP_TEX_WK** tw, u32* c);
void EspGeTexGen(GeVtx* v, const f32 (*tm)[4], int proj, f32 x, f32 y, f32 z);
void EspStripGePoly(cEsp* esp, int no, Vec* v, u8 texRepeat, int flag, const GeMode* m, GXTexObj* tex, u32 c, const f32 (*tm)[4]);

// EspCreateTbl[0x01] factory.
cEsp* Esp01_Create()
{
    return new cEsp01;
}

// Own update: on release from the parent captures pos0 in world space; applies scale / colour
// fade / life / animation but leaves m_Pos untouched (the trail is rebuilt from the speed).
// Never Z-culled.
void cEsp01::move()
{
    ESP01_WK* w = &m_Free;

    if (parent != pEffParentWorld && m_Release_time != 0xFF && m_Release_time <= m_Life_time) {
        ApplyMatrix(parent->mat);
        w->BasePos = m_Pos;
        parent = pEffParentWorld;
    }
    if (m_Size_start_cnt <= m_Life_time) {
        m_Size_mul += m_Size_plus;
        m_Size_plus *= m_D_size_plus;
        if (m_Size_mul <= 0.0f) {
            PushEsp(this);
            return;
        }
    }
    if (ColorUpdate()) {
        if (m_Life_max != 0 && m_Life_max <= m_Life_time) {
            PushEsp(this);
            return;
        }
        m_Life_time++;
        if (!AnmMove()) {
            PushEsp(this);
            return;
        }
        m_Radius = 100000000.0f;
        m_Flg |= 2;
    }
}

// EspTransTbl[0x01]: GX setup then the strip.
void Esp01_Trans(cEsp01* esp)
{
    EspStrip01_setup(esp);
    esp01Trans_sub(esp);
}

// Builds m_Mat = view * parent * Rot(m_Ang) * Trans(pos0) (PSP: the draw state is set by esp01Trans_sub in GE
// terms). Screen-mode Parts_no releases the effect.
void EspStrip01_setup(cEsp01* pEsp)
{
    ESP01_WK* w = &pEsp->m_Free;
    Mtx m;

    CameraCurrentProjection();
    if ((s8)pEsp->m_Parts_no >= -8 && (s8)pEsp->m_Parts_no <= -3) {
        pLog->err(0, 0, "ESP_STRIP : SCREEN MODE is invalid.");
        PushEsp(pEsp);
        return;
    }
    PSMTXIdentity(pEsp->m_Mat);
    RotMatrix(pEsp->m_Mat, &pEsp->m_Ang);
    TransMatrix(pEsp->m_Mat, &w->BasePos);
    PSMTXConcat(pG->Camera.v_mat, pEsp->parent->mat, m);
    PSMTXConcat(m, pEsp->m_Mat, pEsp->m_Mat);
}

// Computes the trail points by replaying the motion in m_Mat space (a shared 48-entry table
// when the sampled frame range fits, else per point), then builds each segment's quad
// perpendicular to the view and draws it with the texture's t split across the segments.
void esp01Trans_sub(cEsp01* pEsp)
{
    static Vec tmp_poss[48];
    static int tmp_n[ESP_STRIP_PTS_MAX];
    ESP01_WK* w = &pEsp->m_Free;
    Vec spd;
    Vec acc;
    Vec org;
    Vec pts[ESP_STRIP_PTS_MAX];
    Vec s;
    int max;
    int min;
    int i;
    int j;
    GeMode gm;
    ESP_TEX_WK* tw;
    u32 gc;
    GXTexObj* tex = EspGeStd(pEsp, &gm, &tw, &gc);

    if (tex == NULL) {
        return;
    }
    PSMTXMultVecSR(pEsp->m_Mat, &pEsp->m_Speed, &spd);
    PSMTXMultVecSR(pEsp->m_Mat, &pEsp->m_Speed_plus, &acc);
    org.x = 0.0f;
    org.y = 0.0f;
    org.z = 0.0f;
    PSMTXMultVec(pEsp->m_Mat, &org, &org);
    max = 0;
    min = 999999;
    for (i = 0; i < w->Wari_num + 1; i++) {
        int n;

        n = pEsp->m_Life_time - i * (w->Long_num + 1);
        if (n < 0) {
            n = 0;
        }
        tmp_n[i] = n;
        if (n > max) {
            max = n;
        }
        if (n < min) {
            min = n;
        }
    }
    if (max - min <= 47) {
        Vec p;

        p = org;
        tmp_poss[0] = p;
        s = spd;
        for (j = 1; j <= max; j++) {
            p.x += s.x;
            p.y += s.y;
            p.z += s.z;
            if (j >= min) {
                tmp_poss[j - min] = p;
            }
            s.x += acc.x;
            s.y += acc.y;
            s.z += acc.z;
            PSVECScale(&s, &s, pEsp->m_D_speed);
        }
        for (i = 0; i < w->Wari_num + 1; i++) {
            pts[i] = tmp_poss[tmp_n[i] - min];
        }
    } else {
        for (i = 0; i < w->Wari_num + 1; i++) {
            Vec s2;
            int n;

            s2 = spd;
            n = pEsp->m_Life_time - i * (w->Long_num + 1);
            pts[i] = org;
            if (n < 0) {
                n = 0;
            }
            for (j = 0; j < n; j++) {
                pts[i].x += s2.x;
                pts[i].y += s2.y;
                pts[i].z += s2.z;
                s2.x += acc.x;
                s2.y += acc.y;
                s2.z += acc.z;
                PSVECScale(&s2, &s2, pEsp->m_D_speed);
            }
        }
    }
    for (i = 0; i < w->Wari_num; i++) {
        Vec d;
        Vec tmp;
        Vec cross;
        Vec q[2];
        Vec v[4];
        f32 rate;
        f32 half;

        PSVECSubtract(&pts[i + 1], &pts[i], &d);
        tmp = pts[i];
        PSVECCrossProduct(&d, &tmp, &cross);
        if (cross.x == 0.0f && cross.y == 0.0f && cross.z == 0.0f) {
            continue;
        }
#line 379 "D:/Bio4/Prog/esp01.cpp"
        VECNormalize(&cross, &cross);
        rate = (f32)i / (f32)(w->Wari_num - 1);
        half = (rate * pEsp->m_Size_base_y + (1.0f - rate) * pEsp->m_Size_base_x) * pEsp->m_Size_mul;
        PSVECScale(&cross, &q[0], half);
        PSVECScale(&cross, &q[1], -half);
        if (i == 0) {
            PSVECAdd(&pts[i], &q[0], &v[0]);
            PSVECAdd(&pts[i], &q[1], &v[1]);
        } else {
            v[0] = v[2];
            v[1] = v[3];
        }
        PSVECAdd(&pts[i + 1], &q[0], &v[2]);
        PSVECAdd(&pts[i + 1], &q[1], &v[3]);
        EspStripGePoly(pEsp, i, v, w->Wari_num, 0, &gm, tex, gc, tw->_Mtx);
    }
}

// PSP: EspStrip_draw_poly as GE vertices (view-space positions, uvs through the texture matrix tm); also used by esp02.
void EspStripGePoly(cEsp* esp, int no, Vec* v, u8 texRepeat, int flag, const GeMode* m, GXTexObj* tex, u32 c, const f32 (*tm)[4])
{
    // corner per vertex v[0], v[1], v[3], v[2]: bit 0 s + sw, bit 1 t + tw; [flag][Tool_flg bit1][Tool_flg bit2]
    static const u8 k[2][2][2][4] = {
        { { { 0, 1, 3, 2 }, { 2, 3, 1, 0 } }, { { 1, 0, 2, 3 }, { 3, 2, 0, 1 } } },
        { { { 0, 2, 3, 1 }, { 2, 0, 1, 3 } }, { { 3, 1, 0, 2 }, { 1, 3, 2, 0 } } },
    };
    static const u8 vi[4] = { 0, 1, 3, 2 };
    cAnm* anm;
    f32 s;
    f32 t;
    f32 sw;
    f32 tw;

    if (!EspGetAnmAddr(esp->m_Tex_id, &anm)) {
        pLog->err(0, 0, "ESP : TexId[%x] no data", esp->m_Tex_id);
        return;
    }
    if (flag) {
        sw = 1.0f / (f32)texRepeat;
        tw = 1.0f;
        s = esp->m_Tool_flg & 4 ? 1.0f - 1.0f / texRepeat * no : 1.0f / texRepeat * no;
        t = 0.0f;
    } else {
        sw = 1.0f;
        tw = 1.0f / (f32)texRepeat;
        s = 0.0f;
        t = esp->m_Tool_flg & 4 ? 1.0f - 1.0f / texRepeat * no : 1.0f / texRepeat * no;
    }
    const u8* q = k[flag != 0][(esp->m_Tool_flg & 2) != 0][(esp->m_Tool_flg & 4) != 0];
    GeVtx* g = ge_imm(m, GE_QUADS, 4, tex, 0);
    for (int n = 0; n < 4; n++, g++) {
        f32 u = q[n] & 1 ? s + sw : s;
        if (q == k[1][0][1] && n == 2) {
            u = (f32)(s16)u;   // sic: the original truncates this one
        }
        Vec* p = &v[vi[n]];
        g->x = p->x;
        g->y = p->y;
        g->z = p->z;
        EspGeTexGen(g, tm, 0, u, q[n] & 2 ? t + tw : t, 1.0f);
        g->c = c;
    }
}

// PSP: GE helpers shared by the effect draws (esp03..esp19, espgen45, esp_sub's shimmer / nega).

// The standard sprite state (EspTexSet + ChannelSet + the effect's blend + CommonStateSet) in GE terms: the effect
// texture's pattern (*tw: its texture matrix for the uvs), alpha > 1, z LEQUAL without write, the ChannelSet colour
// (*c). NULL when the texture is not registered.
GXTexObj* EspGeStd(cEsp* esp, GeMode* m, ESP_TEX_WK** tw, u32* c)
{
    GXColor col;
    GXTexObj* tex = EspGeTex(esp->m_Tex_id, esp->m_Ptn_no, tw);

    if (tex == NULL) {
        return NULL;
    }
    esp->ChannelCol(&col);
    EspGeMode(esp, m);
    m->aref = 1;   // EspGeMode's 0x100000 / 0x200000 states belong to EspCommonTrans only
    m->fl &= ~GE_ZW;
    *c = EspGeColor(esp, col, m);
    return tex;
}

// The ChannelSet colour alone (lit by the effect lights with Tool_flg 0x40), for draws that set their own TEV
// afterwards (PASSCLR or a scale-1 stage): EspGeColor without the TEV scales.
u32 EspGeChanCol(cEsp* esp, GXColor col)
{
    GeMode t;
    u32 f = esp->m_Tool_flg;

    if (f & 0x40) {   // EspGeColor doubles lit colours (ChannelSet's TEV x4): halve first
        col.r >>= 1;
        col.g >>= 1;
        col.b >>= 1;
    }
    esp->m_Tool_flg = f & 0x40;
    u32 c = EspGeColor(esp, col, &t);
    esp->m_Tool_flg = f;
    return c;
}

// GX texgen on the CPU: uv = tm x (x, y, z, 1), divided by row 2 when proj (GX_MTX3x4 from the position). The
// texcoord source (s, t) is (s, t, 1).
void EspGeTexGen(GeVtx* v, const f32 (*tm)[4], int proj, f32 x, f32 y, f32 z)
{
    f32 s = tm[0][0] * x + tm[0][1] * y + tm[0][2] * z + tm[0][3];
    f32 t = tm[1][0] * x + tm[1][1] * y + tm[1][2] * z + tm[1][3];

    if (proj) {
        f32 q = tm[2][0] * x + tm[2][1] * y + tm[2][2] * z + tm[2][3];
        if (q != 0.0f) {
            s /= q;
            t /= q;
        }
    }
    v->u = s;
    v->v = t;
}

// Segment count 15 - Work8[0] (2 when Work8[0] > 12, max 15), point interval Work8[1], and the
// spawn position as pos0.
int cEsp01::SetFreeWork(cEspSeqTbl* pSeq, u32* pRand_seed)
{
    ESP01_WK* w = &m_Free;

    w->BasePos = m_Pos;
    w->Wari_num = (s8)pSeq->Work8[0];
    w->Long_num = (s8)pSeq->Work8[1];
    if (w->Wari_num > 12) {
        w->Wari_num = 2;
    } else {
        w->Wari_num = 15 - w->Wari_num;
    }
    if (w->Wari_num > 15) {
        w->Wari_num = 15;
    }
    return 1;
}
