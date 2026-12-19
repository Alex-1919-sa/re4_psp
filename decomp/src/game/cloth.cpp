// game/cloth.cpp: grid cloth simulation (esp4e sheets): a nx*ny grid of points joined by springs,
// pulled down by gravity, drawn as triangle strips with the lights of the room.

#include "light.h"
#include "global.h"
#include "model.h"
#include "camera.h"
#include "gx.h"
#include "tpl.h"
#include "cloth.h"
#include "math_sub.h"
#include "main_mem.h"
#include "trans_ot.h"
#include <dolphin/os.h>
#include "ge_imm.h"

// game/trans_lit.cpp defines it with Vec* pos; this unit was built with the by-value prototype (three words
// in r5..r7), so trans_lit.h is not included.
void commonClothLightSet(cLight** list, int n, Vec pos, f32 radius);

Cloth ClothWk[8];

// clothTrans builds a temporary cModel for the light setup. The real cModel is 0x320 bytes
// (see the KNOWN DEBT note in docs/matching.md: motion/atari fields still live in cEm/cObj), so an
// unused pad local follows it to keep the original frame layout until cModel carries them itself.

f32 K_PARAM = 7.5f;   // spring constant
f32 G_PARAM = 0.5f;   // gravity
f32 T_PARAM = 0.06f;  // time step
static f32 D_PARAM = 0.006f;  // unused (the 0.006 word after T_PARAM in .sdata; name unknown)

// Boot: marks the 8 cloth works free.
void ClothInit()
{
    int i;

    for (i = 0; i < 8; i++) {
        ClothWk[i].be_flag = 0;
    }
}

// Room start: frees every live cloth's grid memory and marks the works free.
void ClothRoomInit()
{
    ClothInit();
}

// Dead-stripped in the DOL (only its strings and its 0.0f pool survive, ahead of Cloth::Set's
// .rodata): a helper that allocates a Vec and normalises into it. Body unknown; this one
// reproduces the string order (__FILE__ before "VECNormalize:[%s/%d]") and the pool.
static Vec* clothAllocNormal(Vec* dir)
{
#line 120 "D:/Bio4/Prog/cloth.cpp"
    Vec* v = (Vec*) MEM_ALLOC(sizeof(Vec), 1, 13);
    VECNormalize(dir, v);
    return v;
}

// Builds an nx x ny cloth: allocates the vertex / normal / speed grids, lays the points out w
// apart horizontally and h vertically hanging from the top row at pos_ / ang, binds the texture
// (and TLUT) and the owner pointer p_; be_flag 0x31 = live, drawn. The top row (or the top four
// rows in the alternate pin mode) stays fixed.
void Cloth::Set(Vec ang, Vec pos_, u8 nx_, u8 ny_, f32 w, f32 h, f32 d, GXTexObj* tex_, GXTexObj* p_, GXTlutObj* tlut_,
                int flag_)
{
    Vec zero = {0.0f, 0.0f, 0.0f};
    Vec n = {0.0f, 0.0f, 1.0f};
    Vec* pp;
    Vec* pn;
    Vec* ps;
    u32 rowSize;
    int i;
    int j;

    Wgap = w;
    Hgap = h;
    Scale = d;
    divH = nx_;
    divV = ny_;
    isWave = flag_;
    RotMatrix(mat, &ang);
    TransMatrix(mat, &pos_);
    rowSize = ny_ * sizeof(Vec);
#line 212 "D:/Bio4/Prog/cloth.cpp"
    m_pMem = MEM_ALLOC(nx_ * rowSize * 3, 1, 13);
    if (m_pMem == 0) {
        OSReport("ClothSet(): Can't allocate memory.\n");
        be_flag = 0;
    }
    pp = (Vec*) m_pMem;
    pVer = pp;
    pn = pp + nx_ * ny_;
    pNor = pn;
    ps = pp + nx_ * 2 * ny_;
    pSpd = ps;
    for (j = 0; j < ny_; j++) {
        for (i = 0; i < nx_; i++) {
            pp->x = i * Wgap;
            pp->y = -j * Hgap;
            if (flag_ != 0 && (j >= 0 && j <= 3)) {
                int m = i % 6;
                pp->z = sinf(m * 6.2831855f / 6.0f) * -2.0f;
            } else {
                pp->z = 0.0f;
            }
            *ps = zero;
            *pn = n;
            pp++;
            ps++;
            pn++;
        }
    }
    for (i = 0; i < 120; i++) {
        calcSpeed(0.9f);
        move();
    }
    center.x = Wgap * divH * 0.5f * Scale;
    center.y = 0.0f;
    center.z = 0.0f;
    PSMTXMultVec(mat, &center, &center);
    radius = Wgap * divH * 0.5f * Scale;
    tex = tex_;
    pTlobjC = tlut_;
    pTobjA = p_;
    be_flag = 0x31;
    colR = 0xFF;
    colG = 0xFF;
    colB = 0xFF;
    colA = 0xFF;
    blendMode = 0;
}

// Moves the cloth's hanging matrix.
void Cloth::SetPosAng(Vec ang, Vec pos_)
{
    RotMatrix(mat, &ang);
    TransMatrix(mat, &pos_);
}

// Frees the grid memory and the work.
void Cloth::Destroy()
{
    Mem_free(m_pMem);
    be_flag = 0;
}

// Relocates an in-file TPL in place (descriptor / image / CLUT offsets -> pointers), once.
void ClothCalcTplAddr(void* tpl)
{
    TEXPalette* pal = (TEXPalette*) tpl;
    TEXDescriptor* d;
    u32 i;

    if (pal == 0) {
        return;
    }
    if ((s32) pal->descriptorArray < 0) {
        return;
    }
    pal->descriptorArray = (TEXDescriptor*) ((u32) pal->descriptorArray + (u32) pal);
    for (i = 0; i < pal->numDescriptors; i++) {
        d = &pal->descriptorArray[i];
        d->textureHeader = (TEXHeader*) ((u32) pal + (u32) d->textureHeader);
        d->textureHeader->data = (void*) ((u32) pal + (u32) d->textureHeader->data);
        if (d->CLUTHeader != 0) {
            d->CLUTHeader = (CLUTHeader*) ((u32) pal + (u32) d->CLUTHeader);
            d->CLUTHeader->data = (void*) ((u32) pal + (u32) d->CLUTHeader->data);
        }
    }
}

// Initialises a GXTexObj (and TLUT for CI formats); 1 on success.
int ClothTexSetUp(void* tpl, GXTexObj* tex, GXTexObj* unusedTex, GXTlutObj* tlut)
{
    TEXDescriptor* d;
    TEXHeader* t;
    CLUTHeader* c;
    int ret = 0;

    ClothCalcTplAddr(tpl);
    d = TEXGet((TEXPalette*) tpl, 0);
    t = d->textureHeader;
    if (t->format >= 8 && t->format <= 9) {
        GXInitTexObjCI(tex, t->data, t->width, t->height, t->format, 0, 0, 0, 0);
        ret = 1;
        c = d->CLUTHeader;
        GXInitTlutObj(tlut, c->data, c->format, c->numEntries);
        GXLoadTlut(tlut, 0);
    } else {
        GXInitTexObj(tex, t->data, t->width, t->height, t->format, 0, 0, 0);
        // PSP: the header's texture key for the glue (conv.py tex_stamp)
        GXInitTexObjLOD(tex, (GXTexFilter) t->minFilter, (GXTexFilter) t->magFilter, 0.0f, 0.0f, t->LODBias, 0, 0, 0);
    }
    return ret;
}

// One simulation step of the speeds: spring forces (K_PARAM) toward each neighbour's rest
// distance (Wgap / Hgap), gravity G_PARAM, then the speed scaled by `damping`.
void Cloth::calcSpeed(f32 mul)
{
    Vec v;
    Vec* p = pVer;
    Vec* s = pSpd;
    int i;
    int j;
    int k;
    int w;
    f32 len;

    for (i = 0; i < divV; i++) {
        for (j = 0; j < divH; j++) {
            if (i == 0 && j != 0 && j != divH - 1) {
                continue;
            }
            w = divH;
            k = j + i * w;
            if (j != 0) {
                PSVECSubtract(&p[k - 1], &p[k], &v);
                len = PSVECMag(&v);
                if (len > Wgap) {
                    PSVECScale(&v, &v, K_PARAM * (len - Wgap) / len);
                    PSVECAdd(&v, &s[k], &s[k]);
                }
            }
            if (j != divH - 1) {
                PSVECSubtract(&p[k + 1], &p[k], &v);
                len = PSVECMag(&v);
                if (len > Wgap) {
                    PSVECScale(&v, &v, K_PARAM * (len - Wgap) / len);
                    PSVECAdd(&v, &s[k], &s[k]);
                }
            }
            if (i != 0) {
                PSVECSubtract(&p[k - w], &p[k], &v);
                len = PSVECMag(&v);
                if (len > Hgap) {
                    PSVECScale(&v, &v, K_PARAM * (len - Hgap) / len);
                    PSVECAdd(&v, &s[k], &s[k]);
                }
            }
            if (i != divV - 1) {
                PSVECSubtract(&p[k + w], &p[k], &v);
                len = PSVECMag(&v);
                if (len > Hgap) {
                    PSVECScale(&v, &v, K_PARAM * (len - Hgap) / len);
                    PSVECAdd(&v, &s[k], &s[k]);
                }
            }
            s[k].y -= G_PARAM;
            PSVECScale(&s[k], &s[k], mul);
        }
    }
}

// A free cloth work in *out; 0 when all 8 are used.
int PullCloth(Cloth** ppCl)
{
    Cloth* c = ClothWk;
    int i;

    *ppCl = 0;
    for (i = 0; i < 8; i++) {
        if ((c->be_flag & 1) == 0) {
            *ppCl = c;
            return 1;
        }
        c++;
    }
    return 0;
}

// Integrates the speeds into the vertex positions (time step T_PARAM), skipping the pinned top
// row(s).
void Cloth::move()
{
    Vec v;
    int i;
    int j;

    for (i = 0; i < divV; i++) {
        if (isWave == 0) {
            if (i == 0) {
                continue;
            }
        } else if (i >= 0 && i <= 3) {
            continue;
        }
        for (j = 0; j < divH; j++) {
            int k = j + divH * i;
            PSVECScale(&pSpd[k], &v, T_PARAM);
            PSVECAdd(&pVer[k], &v, &pVer[k]);
        }
    }
}

// Recomputes the vertex normals from the neighbouring points for lighting.
void Cloth::calcNormal()
{
    Vec a;
    Vec b;
    Vec c;
    int i;
    int j;
    int k;

    for (i = 0; i < divV; i++) {
        for (j = 0; j < divH; j++) {
            u8 w = divH;
            k = j + i * w;
            if (i == divV - 1) {
                pNor[k] = pNor[k - w];
            } else if (j == w - 1) {
                pNor[k] = pNor[k - 1];
            } else {
                PSVECSubtract(&pVer[k + 1], &pVer[k], &a);
                PSVECSubtract(&pVer[k + w], &pVer[k], &b);
                PSVECCrossProduct(&b, &a, &c);
#line 622 "D:/Bio4/Prog/cloth.cpp"
                VECNormalize(&c, &pNor[k]);
            }
        }
    }
}

// Pushes grid point (x, y): adds `power` to its z speed and half to y (bullets / wind).
void Cloth::disturbance(u32 w, u32 h, f32 pow)
{
    u32 idx = w + divH * h;

    pSpd[idx].z += pow;
    pSpd[idx].y += pow * 0.5f;
}

// Draw registration: queues clothTrans in OT 13 for every cloth flagged drawn (be_flag 0x20).
void ClothDraw()
{
    Cloth* c = ClothWk;
    int i;

    for (i = 0; i < 8; i++, c++) {
        if (c->be_flag & 0x20) {
            AddOtDirect(0xD, c, (void (*)()) clothTrans, 0, 0x1000, 0, 0.0f);
        }
    }
}

// Draws the cloth: a temporary cModel picks up the room lights (commonClothLightSet), then one
// two-sided textured triangle strip per row with the vertex normals.
void clothTrans(Cloth* pCL)
{
    GXTexObj* tex = pCL->tex;
    GXTlutObj* tlut = pCL->pTlobjC;
    int i;
    int j;
    int k;
    int t;
    f32 r;

    CameraSetProjection(1);
    cModel model;
    u8 modelPad[0x320 - sizeof(cModel)];  // see the cModel size note above
    PSMTXIdentity(model.mat);
    {
        static const Vec p0 = {0.0f, 0.0f, 0.0f};
        static const Vec p1 = {10000.0f, 10000.0f, 10000.0f};
        model.LightInfo.init2(1, 0, &p0, &p1, 0x10);
    }
    model.pos = pCL->center;
    LightMgr.setCloth(&model, 8);
    if (model.LightInfo.Size.x > model.LightInfo.Size.y) {
        r = model.LightInfo.Size.x;
    } else {
        r = model.LightInfo.Size.y;
    }
    // PSP: the GX lit channel (commonClothLightSet: ambient + up to 8 diffuse lights with the radius fade) per vertex
    // on the CPU, in world space; colour = texture x material x light x 4 (CPU x 2, GE doubling), alpha x 4 on the CPU.
    // Lost: the second texture stage (pTobjA), spot cones and the GX attenuation curves (linear radius fade only).
    (void) r;
    Vec lp[8];
    f32 lc[8][3], lrad[8];
    int nl = 0;
    GXColor amb = LightMgr.getEnvPtr()->AmbientScr;
    for (i = 0; i < 8; i++) {
        cLight* l = model.LightInfo.pLight[i];
        if (l == NULL || l->Type == 7) {
            continue;
        }
        l->getPos(&lp[nl]);
        lc[nl][0] = l->Col.r * l->Intensity;
        lc[nl][1] = l->Col.g * l->Intensity;
        lc[nl][2] = l->Col.b * l->Intensity;
        lrad[nl] = l->Radius;
        nl++;
    }
    if (tlut != 0) {
        ge_imm_tlut(tlut, 0);
    }
    GeMode m = { GE_ALPHA, GE_Z_GE, GE_AT_GT(4), GE_T_MODA | GE_DBL, GE_ZW | GE_FOG };
    if (pCL->blendMode != 0) {
        m.src = GE_ONE;
        m.dst = GE_ONE;
        m.fl = GE_FOG;
    }
    Mtx wm;
    Mtx vm;
    {
        Mtx scale;
        PSMTXScale(scale, pCL->Scale, pCL->Scale, pCL->Scale);
        PSMTXConcat(pCL->mat, scale, wm);
        PSMTXConcat(pG->Camera.v_mat, wm, vm);
    }
    f32 ma = pCL->color.a * 4.0f;
    u32 ca = ma > 255.0f ? 255 : (u32) ma;
    for (i = 0; i < pCL->divV - 1; i++) {
        GeVtx* v = ge_imm(&m, GE_STRIP, pCL->divH * 2, tex, 0);
        for (j = 0; j < pCL->divH * 2; j++, v++) {
            Vec* pp;
            Vec* pn;
            if (j & 1) {
                k = pCL->divH * (i + 1) + j / 2;
                t = 1;
            } else {
                k = i * pCL->divH + j / 2;
                t = 0;
            }
            pp = &pCL->pVer[k];
            pn = &pCL->pNor[k];
            Vec w, n;
            PSMTXMultVec(wm, pp, &w);
            PSMTXMultVecSR(pCL->mat, pn, &n);
            f32 nn = n.x * n.x + n.y * n.y + n.z * n.z;
            nn = nn > 0.0f ? 1.0f / sqrtf(nn) : 0.0f;
            f32 c[3] = { (f32) amb.r, (f32) amb.g, (f32) amb.b };
            for (int q = 0; q < nl; q++) {
                f32 dx = lp[q].x - w.x, dy = lp[q].y - w.y, dz = lp[q].z - w.z;
                f32 d = sqrtf(dx * dx + dy * dy + dz * dz);
                f32 f = d > 0.0f ? (dx * n.x + dy * n.y + dz * n.z) * nn / d : 0.0f;
                if (f < 0.0f) {
                    f = 0.0f;   // GX diffuse clamp
                }
                if (lrad[q] > 0.0f) {
                    f *= d < lrad[q] ? (lrad[q] - d) / lrad[q] : 0.0f;
                }
                c[0] += lc[q][0] * f;
                c[1] += lc[q][1] * f;
                c[2] += lc[q][2] * f;
            }
            u32 cc[3];
            const u8 mc[3] = { pCL->color.r, pCL->color.g, pCL->color.b };
            for (int q = 0; q < 3; q++) {
                f32 x = (c[q] > 255.0f ? 255.0f : c[q]) * mc[q] * (2.0f / 255.0f);
                cc[q] = x > 255.0f ? 255 : (u32) x;
            }
            ge_xf(v, vm, pp->x, pp->y, pp->z);
            v->u = (f32) (j / 2) / (f32) (pCL->divH - 1);
            v->v = (f32) (i + t) / (f32) (pCL->divV - 1);
            v->c = ge_rgba(cc[0], cc[1], cc[2], ca);
        }
    }
}

