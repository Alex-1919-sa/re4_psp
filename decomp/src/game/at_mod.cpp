// game/at_mod.cpp: character-to-character collision, line traces against character and object
// bodies, and the YARARE_INFO hit box chain that the weapons in em_sub.cpp test against.

#include "atari.h"
#include "at_mod.h"
#include "at_sub.h"
#include "emhit.h"
#include "obj.h"
#include "player.h"
#include "global.h"
#include "math_sub.h"
#include "motion.h"
#include "db_log.h"
#include "em_sub.h"

void yarareInit0(YARARE_INFO* y, f32 x, f32 yy, f32 z, f32 w, f32 h, s16 no, u16 flags);
static bool priorityCheck(cModel* pMod, cModel* pMod2);
static u32 sphereRectCk(cAtariInfo* info, Vec& p, f32 rad);

// MTX_COPY (vec.h) as a do/while counting from 2, with `i_ = 2` between the pointer inits and
// `d_++` before `s_++`. This keeps ComnHitCheck's counter live across the getPartsPtr call and
// gives its `addi d; addi s` pairs, which makes ComnHitCheck byte-identical.
#define MTX_COPY_DO(src, dst)               \
    {                                    \
        MtxPtr d_ = (dst);               \
        int i_ = 2;                      \
        MtxPtr s_ = (src);               \
        int j_;                          \
        f32* sp_;                        \
        f32* dp_;                        \
        do {                             \
            dp_ = *d_;                   \
            sp_ = *s_;                   \
            for (j_ = 0; j_ < 4; j_++) { \
                *dp_++ = *sp_++;         \
            }                            \
            d_++;                        \
            s_++;                        \
        } while (i_--);                  \
    }

// Fills one hit box: offset, width (radius) / height, the parts it follows (1-based, 0 = model),
// flags; not linked.
void yarareInit0(YARARE_INFO* y, f32 x, f32 yy, f32 z, f32 w, f32 h, s16 no, u16 flags)
{
    y->offset.x = x;
    y->offset.y = yy;
    y->offset.z = z;
    y->radius = w;
    y->height = h;
    y->parts_no = no;
    y->flag = flags;
    y->pList = 0;
}

// Sets the character's primary hit box (cEm::hitInfo) as a cylinder of radius w / height h.
void YarareInit(cEm* pEm, f32 x, f32 y, f32 z, f32 r, f32 h, s16 pno, u16 flag)
{
    yarareInit0(&pEm->hitInfo, x, y, z, r, h, pno, flag);
}

// Sets the primary hit box as a box (flags bit3): half sizes w (x) / h (y) / extent (z).
void YarareInitCube(cEm* em, f32 x, f32 y, f32 z, f32 w, f32 h, f32 extent, s16 no, u16 flags)
{
    yarareInit0(&em->hitInfo, x, y, z, w, h, no, flags);
    em->hitInfo.extent = extent;
    em->hitInfo.flag |= 8;
}

// Appends a cylinder hit box to the character's hit box chain (error when already linked).
void YarareAdd(cEm* pEm, YARARE_INFO* pAt, f32 x, f32 y, f32 z, f32 r, f32 h, s16 pno, u16 flag)
{
    YARARE_INFO* p = &pEm->hitInfo;

    yarareInit0(pAt, x, y, z, r, h, pno, flag);
    for (; p->pList != 0; p = p->pList) {
        if (p == pAt) {
            pLog->err(0, 0, "YarareAdd() Add same pointer, EM%02x", pEm->id);
            return;
        }
    }
    if (p == pAt) {
        pLog->err(0, 0, "YarareAdd() Add same pointer, EM%02x", pEm->id);
        return;
    }
    p->pList = pAt;
}

// Appends a box hit box to the chain.
void YarareAddCube(cEm* em, YARARE_INFO* box, f32 x, f32 y, f32 z, f32 w, f32 h, f32 extent, s16 no, u16 flags)
{
    YARARE_INFO* p;

    yarareInit0(box, x, y, z, w, h, no, flags);
    box->extent = extent;
    box->flag |= YAT_FLAG_CUBE;
    p = &em->hitInfo;
    while (p->pList != 0) {
        if (p == box) {
            pLog->err(0, 0, "YarareAdd() Add same pointer, EM%02x", em->id);
        }
        p = p->pList;
    }
    if (p->pList != box) {
        p->pList = box;
    }
}

// Character-vs-character collision for `em` (called from its move): refreshes every collidable
// body's world position (m_flag 0x200, non-zero radius), pushes `em` against every other
// character and then every object (__em_at_core), stores the old positions and recomputes the
// parts world positions. A body without collision only marks m_stat bit0.
// PSP (2026-11-13): the active characters and objects are collected into arrays. EmAtCheck runs for every
// character and walked both active lists three times (village: 50 characters, 246 objects, none collidable): ~22k list
// nodes a frame, 9 % of the device frame (dev_27). The collidable ones (the original's test) are kept; the arrays are
// rebuilt each frame and when any list link or head changes (re4_unit_link_gen), and each call tests them again. A unit
// that turns collidable later in the frame joins the next frame. 2026-11-20: the be_flag filter is gone (not in the
// original; enemies were seen inside Leon), and every active unit in the arrays cost 6.5 ms on the device (dev_147).
// Over AT_MAX of a kind: the old walk.
#define AT_MAX 512
static cModel* atEm[AT_MAX];
static cModel* atObj[AT_MAX];
static int atNe, atNo;
static u32 atFrame = ~0u, atGen;
static void *atHe, *atHo;   // list heads: a head change is not a setNext
extern "C" u32 re4_unit_link_gen;
static inline int atOn(cModel* m) { return (m->atari.m_flag & 0x200) && m->atari.m_radius2 != 0.0f; }
static int atCollect()
{
    u32 f = pG->Frame_cnt;   // the game's loop count (also ticks without a GX frame: loads, dialogs)
    if (f != atFrame || atGen != re4_unit_link_gen || atHe != (void*) EmMgr.getActiveWork() || atHo != (void*) ObjMgr.getActiveWork()) {
        atFrame = f;
        atGen = re4_unit_link_gen;
        atHe = EmMgr.getActiveWork();
        atHo = ObjMgr.getActiveWork();
        atNe = atNo = 0;
        for (cEm* m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
            if (atOn(m) && atNe++ < AT_MAX) atEm[atNe - 1] = m;
        }
        for (cObj* o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
            if (atOn(o) && atNo++ < AT_MAX) atObj[atNo - 1] = o;
        }
    }
    return atNe <= AT_MAX && atNo <= AT_MAX;
}

#ifdef RE4_PSP
extern "C" int glue_at_body_batch;
extern "C" void glue_log(const char*, ...);

// Reject only sphere pairs separated along at least one horizontal axis.
// The padding covers the scalar near-zero distance rule and rounding at contact.
static unsigned atSeparatedFour(cModel* mover, cModel* const* bodies)
{
    struct __attribute__((aligned(16))) {
        f32 dx[4], dz[4], limit[4];
    } lanes;
    for (int lane = 0; lane < 4; ++lane) {
        const cAtariInfo& body = bodies[lane]->atari;
        lanes.dx[lane] = body.m_Pos.x - mover->atari.m_Pos.x;
        lanes.dz[lane] = body.m_Pos.z - mover->atari.m_Pos.z;
        lanes.limit[lane] = fabsf(body.m_radius2 + mover->atari.m_radius2) + 0.01f;
    }
    f32 result[4] __attribute__((aligned(16)));
    asm volatile(
        "lv.q C000, 0(%1)\n"
        "lv.q C010, 16(%1)\n"
        "lv.q C020, 32(%1)\n"
        "vabs.q C000, C000\n"
        "vabs.q C010, C010\n"
        "vmax.q C000, C000, C010\n"
        "vslt.q C000, C020, C000\n"
        "sv.q C000, 0(%0)\n"
        : : "r"(result), "r"(&lanes) : "memory");
    unsigned separated = 0;
    for (int lane = 0; lane < 4; ++lane) {
        if (result[lane] != 0.0f) separated |= 1u << lane;
    }
    if (glue_at_body_batch == 2) {
        unsigned reference = 0;
        for (int lane = 0; lane < 4; ++lane) {
            if (fabsf(lanes.dx[lane]) > lanes.limit[lane] || fabsf(lanes.dz[lane]) > lanes.limit[lane]) {
                reference |= 1u << lane;
            }
        }
        static unsigned comparisons, mismatches;
        ++comparisons;
        if (reference != separated && ++mismatches == 1) {
            glue_log("atari: VFPU mask %x, scalar mask %x at comparison %u\n", separated, reference, comparisons);
        }
        if ((comparisons & 8191) == 0) {
            glue_log("atari: %u VFPU masks checked, %u mismatches\n", comparisons, mismatches);
        }
        return reference;
    }
    return separated;
}

static void atCheckBatched(cModel* mover, cModel* const* bodies, int count)
{
    int i = 0;
    while (i + 4 <= count && !(mover->atari.m_flag & 2)) {
        const unsigned separated = atSeparatedFour(mover, bodies + i);
        const int end = i + 4;
        for (unsigned lane = 0; i < end; ++lane) {
            cModel* body = bodies[i++];
            if (body == mover || !atOn(body)) {
                continue;
            }
            if ((body->atari.m_flag & 2) || !(separated & (1u << lane))) {
                // A response can write either body and their linked models. Read
                // live centers again before rejecting any subsequent pair.
                __em_at_core(mover, body);
                break;
            }
        }
    }
    for (; i < count; ++i) {
        if (bodies[i] != mover && atOn(bodies[i])) {
            __em_at_core(mover, bodies[i]);
        }
    }
}
#endif

void EmAtCheck(cModel* pMod)
{
    cEm* m;
    cObj* o;

    if (!(pMod->atari.m_flag & 0x200) || pMod->atari.m_radius2 == 0.0f) {
        pMod->atari.m_stat |= 1;
        return;
    }
    pMod->atari.getPos(pMod, &pMod->atari.m_Pos);
    if (atCollect()) {
        int i;
        for (i = 0; i < atNe; i++) if (atOn(atEm[i])) atEm[i]->atari.getPos(atEm[i], &atEm[i]->atari.m_Pos);
#ifdef RE4_PSP
        if (glue_at_body_batch) atCheckBatched(pMod, atEm, atNe);
        else
#endif
            for (i = 0; i < atNe; i++) if (atEm[i] != pMod && atOn(atEm[i])) __em_at_core(pMod, atEm[i]);
        for (i = 0; i < atNe; i++) if (atOn(atEm[i])) atEm[i]->atari.m_oldPos = atEm[i]->atari.m_Pos;
        for (i = 0; i < atNo; i++) if (atOn(atObj[i])) atObj[i]->atari.getPos(atObj[i], &atObj[i]->atari.m_Pos);
#ifdef RE4_PSP
        if (glue_at_body_batch) atCheckBatched(pMod, atObj, atNo);
        else
#endif
            for (i = 0; i < atNo; i++) if (atObj[i] != pMod && atOn(atObj[i])) __em_at_core(pMod, atObj[i]);
        for (i = 0; i < atNo; i++) if (atOn(atObj[i])) atObj[i]->atari.m_oldPos = atObj[i]->atari.m_Pos;
        PartsWorldPosCalc(pMod);
        pMod->atari.m_stat &= ~1;
        return;
    }
    for (m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if ((m->atari.m_flag & 0x200) && m->atari.m_radius2 != 0.0f) {
            m->atari.getPos(m, &m->atari.m_Pos);
        }
    }
    for (m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if ((m->atari.m_flag & 0x200) && m != pMod && m->atari.m_radius2 != 0.0f) {
            __em_at_core(pMod, m);
        }
    }
    for (m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if ((m->atari.m_flag & 0x200) && m->atari.m_radius2 != 0.0f) {
            m->atari.m_oldPos = m->atari.m_Pos;
        }
    }
    for (o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
        if ((o->atari.m_flag & 0x200) && o->atari.m_radius2 != 0.0f) {
            o->atari.getPos(o, &o->atari.m_Pos);
        }
    }
    for (o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
        if ((o->atari.m_flag & 0x200) && o != pMod && o->atari.m_radius2 != 0.0f) {
            __em_at_core(pMod, o);
        }
    }
    for (o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
        if ((o->atari.m_flag & 0x200) && o->atari.m_radius2 != 0.0f) {
            o->atari.m_oldPos = o->atari.m_Pos;
        }
    }
    PartsWorldPosCalc(pMod);
    pMod->atari.m_stat &= ~1;
}

// 1 when pMod's push priority (m_flag bits 3-4) is non-zero and not below pMod2's, i.e. pMod is
// not the one to be pushed.
static bool priorityCheck(cModel* pMod, cModel* pMod2)
{
    u8 pa = pMod->atari.m_flag & 0x18;
    u8 pb = pMod2->atari.m_flag & 0x18;

    if (pa != 0 && pa >= pb) {
        return 1;
    }
    return 0;
}

// Pushes pMod out of pMod2 unless priority says otherwise, choosing the box-box, sphere-box or
// sphere-sphere test by the bodies' m_flag bit1.
void __em_at_core(cModel* pMod, cModel* pMod2)
{
    if (priorityCheck(pMod, pMod2) == 1) {
        return;
    }
    if (pMod->atari.m_flag & 2) {
        if (pMod2->atari.m_flag & 2) {
            At_em_rect_rect_ck(pMod, pMod2);
        } else {
            At_em_sphere_rect_ck(pMod2, pMod);
        }
    } else {
        if (pMod2->atari.m_flag & 2) {
            At_em_sphere_rect_ck(pMod, pMod2);
        } else {
            At_em_sphere_sphere_ck(pMod, pMod2);
        }
    }
}

// Box vs box (both yaw-aligned): when the XZ boxes overlap, the moving one is pushed out along
// the axis it moved on (x or z), the other when pMod has priority. 1 when pMod moved >= 1 unit.
u32 At_em_rect_rect_ck(cModel* pMod, cModel* pMod2)
{
    Vec ra;
    Vec rb;
    Vec posA;
    f32 aw;
    f32 ad;
    f32 bw;
    f32 bd;
    u8 pa;
    u8 pb;
    int ret;

    ret = em_rect2_ck_sub(pMod, pMod2);
    if (ret != 0) {
    posA = pMod->pos;
    if (!(Get_ang_dir(pMod->ang.y) & 1)) {
        aw = pMod->atari.m_radius;
        ad = pMod->atari.m_radius2;
    } else {
        aw = pMod->atari.m_radius2;
        ad = pMod->atari.m_radius;
    }
    RotVector(&pMod->atari.m_offset, &pMod->ang, &ra);
    if (!(Get_ang_dir(pMod2->ang.y) & 1)) {
        bw = pMod2->atari.m_radius;
        bd = pMod2->atari.m_radius2;
    } else {
        bw = pMod2->atari.m_radius2;
        bd = pMod2->atari.m_radius;
    }
    RotVector(&pMod2->atari.m_offset, &pMod2->ang, &rb);
    pa = pMod->atari.m_flag & 0x18;
    pb = pMod2->atari.m_flag & 0x18;
    if (pa > pb || (pa == 0 && pb == 0)) {
        if (pMod->pos.x != pMod->pos_old.x) {
            f32 ax = pMod->pos.x + ra.x;
            f32 bx = pMod2->pos.x + rb.x;
            if (ax < bx) {
                pMod2->pos.x = ax + aw + bw + 1.0f - rb.x;
            } else {
                pMod2->pos.x = ax - aw - bw - 1.0f - rb.x;
            }
        } else if (pMod->pos.z != pMod->pos_old.z) {
            f32 az = pMod->pos.z + ra.z;
            f32 bz = pMod2->pos.z + rb.z;
            if (az > bz) {
                pMod2->pos.z = pMod->pos.z + rb.z + ad + bd + 1.0f - rb.z;
            } else {
                pMod2->pos.z = pMod->pos.z + rb.z - ad - bd - 1.0f - rb.z;
            }
        }
    } else if (pa != pb) {
        if (pMod->pos.x != pMod->pos_old.x) {
            f32 ax = pMod->pos.x + ra.x;
            f32 bx = pMod2->pos.x + rb.x;
            if (ax > bx) {
                pMod->pos.x = bx + bw + aw + 1.0f - ra.x;
            } else {
                pMod->pos.x = bx - bw - aw - 1.0f - ra.x;
            }
        } else if (pMod->pos.z != pMod->pos_old.z) {
            f32 az = pMod->pos.z + ra.z;
            f32 bz = pMod2->pos.z + rb.z;
            if (az > bz) {
                pMod->pos.z = bz + bd + ad + 1.0f - ra.z;
            } else {
                pMod->pos.z = bz - bd - ad - 1.0f - ra.z;
            }
        }
    }
    if (fabsf(pMod->pos.x - posA.x) >= 1.0f || fabsf(pMod->pos.z - posA.z) >= 1.0f) {
        ret = 1;
    } else {
        ret = 0;
    }
    }
    return ret;
}

// Keep RotVector's arithmetic and corner order, sharing the rotation across the four corners.
static void bodyBoxCorners(cModel* model, Vec corners[4])
{
    Mtx rotation;
    low_RotMatrix(rotation, &model->ang);
    const f32 rx = model->atari.m_radius;
    const f32 rz = model->atari.m_radius2;
    for (int i = 0; i < 4; i++) {
        Vec v = {i < 2 ? rx : -rx, 0.0f, i == 0 || i == 3 ? rz : -rz};
        PSVECAdd(&v, &model->atari.m_offset, &v);
        PSMTXMultVec(rotation, &v, &v);
        PSVECAdd(&v, &model->pos, &corners[i]);
    }
}

// Tests the two rotated collision boxes for overlap.
int em_rect2_ck_sub(cModel* pMod, cModel* pMod2)
{
    Vec ra[4], rb[4];
    cAtariInfo* ia = &pMod->atari;
    cAtariInfo* ib = &pMod2->atari;
    int ret;
    bodyBoxCorners(pMod, ra);
    bodyBoxCorners(pMod2, rb);
    if (fabsf(ra[0].y - rb[0].y) > ia->m_height + ib->m_height) {
        ret = 0;
    } else if (At_rect_rect_ck(ra, rb) != 0) {
        ret = 1;
    } else {
        ret = 0;
    }
    return ret;
}

// Sphere (character) vs box (object): with overlapping heights pushes the sphere out of the box
// along the nearest face (sphereRectCk in the box's yaw frame); 1 on contact.
u32 At_em_sphere_rect_ck(cModel* pMod, cModel* pMod2)
{
    Vec ps;
    Vec pr;
    Mtx m;
    Mtx inv;
    Vec c;
    Vec step;
    Vec p;
    Vec q;
    cAtariInfo* ir;
    f32 rad;
    int n;
    int i;
    int hit;

    ps = pMod->atari.m_Pos;
    pr = pMod2->atari.m_Pos;
    if (ps.y + pMod->atari.m_height < pr.y - pMod2->atari.m_height) {
        return 0;
    }
    if (ps.y - pMod->atari.m_height > pr.y + pMod2->atari.m_height) {
        return 0;
    }
    ir = &pMod2->atari;
    if (ir->m_parts_no != 0) {
        cParts* pm = pMod2->getPartsPtr(ir->m_parts_no - 1);
        PSMTXRotRad(m, 'y', pm->ang.y);
        PSMTXMultVecSR(m, &ir->m_offset, &c);
        PSVECAdd(&c, &pr, &c);
        TransMatrix(m, &c);
    } else {
        PSMTXRotRad(m, 'y', pMod2->ang.y);
        TransMatrix(m, &pMod2->pos);
        PSMTXMultVec(m, &ir->m_offset, &c);
        m[0][3] = c.x;
        m[1][3] = c.y;
        m[2][3] = c.z;
    }
    PSMTXInverse(m, inv);
    c = pMod->atari.m_Pos;
    rad = pMod->atari.m_radius;
    if (!(pMod->atari.m_stat & 1)) {
        PSMTXMultVec(inv, &pMod->atari.m_Pos, &step);
        PSMTXMultVec(inv, &pMod->atari.m_oldPos, &p);
        if (rad >= 200.0f) {
            n = (int) (GetDistance3(&step, &p) / rad) + 1;
        } else {
            n = 1;
        }
        PSVECSubtract(&step, &p, &step);
        PSVECScale(&step, &step, 1.0f / (f32) n);
    } else {
        PSMTXMultVec(inv, &pMod->atari.m_Pos, &p);
        n = 1;
        step.x = 0.0f;
        step.y = 0.0f;
        step.z = 0.0f;
    }
    hit = 0;
    for (i = 0; i < n; i++) {
        PSVECAdd(&p, &step, &p);
        hit = sphereRectCk(ir, p, rad);
        if (hit != 0) {
            break;
        }
    }
    if (hit != 0) {
        p.y = c.y;
        PSMTXMultVec(m, &p, &q);
        PSVECSubtract(&q, &c, &q);
        q.y = 0.0f;
        PSVECAdd(&pMod->pos, &q, &pMod->pos);
        pMod->atari.getPos(pMod, &pMod->atari.m_Pos);
    }
    return hit;
}

// Sphere of radius `rad` at box-space point `p` against the box `info`: moves `p` to the nearest
// face; 1 when it was inside.
static u32 sphereRectCk(cAtariInfo* pAt2, Vec& ipos, f32 r)
{
    Vec corner;
    Vec d;
    f32 rx = pAt2->m_radius;
    f32 rz = pAt2->m_radius2;
    f32 rr;
    int hit = 0;

    if (ipos.z > -rz && ipos.z < rz) {
        if (ipos.x > 0.0f) {
            if (ipos.x < rx + r) {
                ipos.x = rx + r;
                hit = 1;
            }
        } else {
            if (ipos.x > -(rx + r)) {
                ipos.x = -(rx + r);
                hit = 1;
            }
        }
    }
    if (ipos.x > -rx && ipos.x < rx) {
        if (ipos.z > 0.0f) {
            if (ipos.z < rz + r) {
                ipos.z = rz + r;
                hit = 1;
            }
        } else {
            if (ipos.z > -(rz + r)) {
                ipos.z = -(rz + r);
                hit = 1;
            }
        }
    }
    if (hit == 0) {
        corner.x = rx;
        corner.y = 0.0f;
        corner.z = rz;
        ipos.y = 0.0f;
        rr = r * r;
        if (GetDistance(&corner, &ipos) < rr) {
            PSVECSubtract(&ipos, &corner, &d);
#line 788 "D:/Bio4/Prog/at_mod.cpp"
            VECNormalize(&d, &d);
            PSVECScale(&d, &d, r);
            hit = 1;
            PSVECAdd(&corner, &d, &ipos);
        } else {
            corner.x = -rx;
            corner.y = 0.0f;
            corner.z = rz;
            if (GetDistance(&corner, &ipos) < rr) {
                PSVECSubtract(&ipos, &corner, &d);
#line 797 "D:/Bio4/Prog/at_mod.cpp"
                VECNormalize(&d, &d);
                PSVECScale(&d, &d, r);
                hit = 1;
                PSVECAdd(&corner, &d, &ipos);
            } else {
                corner.x = rx;
                corner.y = 0.0f;
                corner.z = -rz;
                if (GetDistance(&corner, &ipos) < rr) {
                    PSVECSubtract(&ipos, &corner, &d);
#line 806 "D:/Bio4/Prog/at_mod.cpp"
                    VECNormalize(&d, &d);
                    PSVECScale(&d, &d, r);
                    hit = 1;
                    PSVECAdd(&corner, &d, &ipos);
                } else {
                    corner.x = -rx;
                    corner.y = 0.0f;
                    corner.z = -rz;
                    if (GetDistance(&corner, &ipos) < rr) {
                        PSVECSubtract(&ipos, &corner, &d);
#line 815 "D:/Bio4/Prog/at_mod.cpp"
                        VECNormalize(&d, &d);
                        PSVECScale(&d, &d, r);
                        hit = 1;
                        PSVECAdd(&corner, &d, &ipos);
                    }
                }
            }
        }
    }
    return hit;
}

// Cylinder vs cylinder: with overlapping heights and XZ distance below the radii sum, pushes
// pMod (and its m_pMod companion, or pMod2's) apart by the overlap; 1 on contact.
u32 At_em_sphere_sphere_ck(cModel* pMod, cModel* pMod2)
{
    Vec pa;
    Vec pb;
    Vec d;
    const f32 rate = 0.3f;
    f32 hh;
    f32 dist;
    f32 rr;
    cModel* m;

    pa = pMod->atari.m_Pos;
    pb = pMod2->atari.m_Pos;
    hh = pMod->atari.m_height + pMod2->atari.m_height;
    if (pa.y < pb.y - hh) {
        return 0;
    }
    if (pa.y > pb.y + hh) {
        return 0;
    }
    d.x = pb.x - pa.x;
    d.y = 0.0f;
    d.z = pb.z - pa.z;
    rr = pMod->atari.m_radius2 + pMod2->atari.m_radius2;
    const f32 distanceSquared = d.x * d.x + d.z * d.z;
    // Keep SQRTF's near-zero rule and its rounded contact test at the boundary.
    // If the squared distance exceeds the rounded radius squared, it also
    // exceeds its exact value. The rounded square root cannot be below rr.
    if (rr <= 0.0f || (distanceSquared > 0.00001f && distanceSquared > rr * rr)) {
        return 0;
    }
    dist = SQRTF(distanceSquared);
    if (dist < rr) {
        if (dist < 0.1f) {
            d.x += 0.1f;
        }
#line 869 "D:/Bio4/Prog/at_mod.cpp"
        VECNormalize(&d, &d);
        PSVECScale(&d, &d, rr - dist);
        PSVECSubtract(&pMod->pos, &d, &pMod->pos);
        pMod->atari.getPos(pMod, &pMod->atari.m_Pos);
        if (pMod->atari.m_pMod != 0) {
            m = pMod->atari.m_pMod;
            PSVECSubtract(&m->pos, &d, &m->pos);
            ((cEm*) m)->atari.getPos(m, &((cEm*) m)->atari.m_Pos);
        }
        if ((pMod2->atari.m_flag & 0x18) == 0 && (u32) pMod2 > (u32) pMod) {
            PSVECScale(&d, &d, rate);
            PSVECAdd(&pMod2->pos, &d, &pMod2->pos);
            pMod2->atari.getPos(pMod2, &pMod2->atari.m_Pos);
            if (pMod2->atari.m_pMod != 0) {
                m = pMod2->atari.m_pMod;
                PSVECAdd(&m->pos, &d, &m->pos);
                ((cEm*) m)->atari.getPos(m, &((cEm*) m)->atari.m_Pos);
            }
        }
        return 1;
    }
    return 0;
}

// Dead-stripped by the original linker: only its constant pool (a double 0.0) survives in .rodata
// between At_em_sphere_sphere_ck's and EmHitCheck's pools. Body unknown.
static int atModIsZero(f32 x)
{
    return x == 0.0;
}

// Line pos0 -> pos1 against every collidable character body (the player only with flag bit2):
// nearest hit and normal; 1 when hit. The camera uses it to keep characters in view.
BOOL EmHitCheck(Vec* ret_cross, Vec* ret_norm, Vec* pos0, Vec* pos1, u32 flag)
{
    Vec h;
    Vec n;
    f32 dist = 100000.0f;
    f32 d;
    int ret = 0;
    cEm* m;

    if (ret_cross != 0) {
        *ret_cross = *pos1;
    }
    for (m = EmMgr.getActiveWork(); m != 0; m = EmMgr.getNext(m)) {
        if (!(m->atari.m_flag & 0x200)) {
            continue;
        }
        if (!(flag & 4) && m == pPL) {
            continue;
        }
        if (ComnHitCheck(&h, &n, m, pos0, pos1, flag) == 0) {
            continue;
        }
        d = GetDistance3(pos0, &h);
        if (d < dist) {
            dist = d;
            if (ret_cross != 0) {
                *ret_cross = h;
            }
            if (ret_norm != 0) {
                *ret_norm = n;
            }
            ret = 1;
        }
    }
    return ret;
}

// Same against every live object (except id 2): nearest hit / normal.
#ifdef __psp__
extern "C" {
u32 re4_unit_link_gen;   // PSP port: bumped by every cUnit list link write (cManager.h setNext)
}
#endif
int ObjHitCheck(Vec* ret_cross, Vec* ret_norm, Vec* pos0, Vec* pos1, u32 flag)
{
    Vec h;
    Vec n;
    f32 dist = 10000000000.0f;
    f32 d;
    int ret = 0;
    cObj* o;

    if (ret_cross != 0) {
        *ret_cross = *pos1;
    }
#ifdef __psp__
    // PSP port: the camera casts ~5 rays a frame (flag 1: box bodies only) through ~250 list works, ~3 of them box
    // bodies; the walk was all cache misses (1.1 ms/frame on the device). The box bodies are collected once per frame
    // while the list is unchanged (same order, so the same nearest hit) and rechecked on use.
    static cObj* cand[32];
    static int ncand = -1;
    static u32 c_frame, c_gen;
    static cObj* c_head;
    if ((flag & 3) == 1) {
        if (ncand < 0 || c_frame != pG->Frame_cnt || c_gen != re4_unit_link_gen || c_head != ObjMgr.getActiveWork()) {
            ncand = 0;
            for (o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
                if (o->isAlive() && o->id != 2 && (((cEm*) o)->atari.m_flag & 2)) {
                    if (ncand == 32) {
                        ncand = -1;
                        break;
                    }
                    cand[ncand++] = o;
                }
            }
            c_frame = pG->Frame_cnt;
            c_gen = re4_unit_link_gen;
            c_head = ObjMgr.getActiveWork();
        }
        if (ncand >= 0) {
            for (int i = 0; i < ncand; i++) {
                o = cand[i];
                if (!o->isAlive() || !(((cEm*) o)->atari.m_flag & 2)) {
                    continue;
                }
                if (ComnHitCheck(&h, &n, (cEm*) o, pos0, pos1, flag) == 0) {
                    continue;
                }
                d = (pos0->x - h.x) * (pos0->x - h.x) + (pos0->y - h.y) * (pos0->y - h.y) + (pos0->z - h.z) * (pos0->z - h.z);
                if (d < dist) {
                    dist = d;
                    if (ret_cross != 0) {
                        *ret_cross = h;
                    }
                    if (ret_norm != 0) {
                        *ret_norm = n;
                    }
                    ret = 1;
                }
            }
            return ret;
        }
    }
#endif
    for (o = ObjMgr.getActiveWork(); o != 0; o = ObjMgr.getNext(o)) {
        if (!o->isAlive()) {
            continue;
        }
        if (o->id == 2) {
            continue;
        }
        if (ComnHitCheck(&h, &n, (cEm*) o, pos0, pos1, flag) == 0) {
            continue;
        }
        d = (pos0->x - h.x) * (pos0->x - h.x) + (pos0->y - h.y) * (pos0->y - h.y) + (pos0->z - h.z) * (pos0->z - h.z);
        if (d < dist) {
            dist = d;
            if (ret_cross != 0) {
                *ret_cross = h;
            }
            if (ret_norm != 0) {
                *ret_norm = n;
            }
            ret = 1;
        }
    }
    return ret;
}

// Line against one body: a box body (flag bit0 required) through emLineCubeCrossCk in its
// parts / model matrix, a cylinder body (flag bit1) through ObaLineHitChk. 1 on a hit.
int ComnHitCheck(Vec* cross, Vec* norm, cModel* pMod, Vec* pos0, Vec* pos1, u32 flag)
{
    Mtx mat;
    int r;

    if (pMod->atari.m_flag & 2) {
        if (!(flag & 1)) {
            return 0;
        }
        if (pMod->atari.m_parts_no > 0) {
            MTX_COPY_DO(pMod->getPartsPtr(pMod->atari.m_parts_no - 1)->mat, mat);
        } else {
            MTX_COPY_DO(pMod->mat, mat);
        }
        r = emLineCubeCrossCk(pos0, pos1, mat, &pMod->atari.m_offset, cross, pMod->atari.m_radius, pMod->atari.m_height,
                              pMod->atari.m_radius2);
        if (r != 0) {
            return 1;
        }
    } else if (flag & 2) {
        r = ObaLineHitChk(pMod, &pMod->atari, *pos0, *pos1, *cross, *norm);
        if (r != 0) {
            return 1;
        }
    }
    if (cross != 0) {
        *cross = *pos1;
    }
    return 0;
}

// Debug draw of the character's body and every chained info (Debug_flg[2] 0x10000000).
void DrawOba(cModel* pMod)
{
    cAtariInfo* info;

    if (pMod->atari.m_flag & 0x200) {
        info = &pMod->atari;
        do {
            info->disp(pMod);
            info = info->m_pList;
        } while (info != 0);
    }
}

// Line a -> b against the cylinder body treated as a sphere of radius m_radius2 at the body's
// position: nearest entry point in `hit`, outward normal in `nrm`; 1 on a hit.
BOOL ObaLineHitChk(cModel* m, cAtariInfo* info, const Vec& a, const Vec& b, Vec& hit, Vec& nrm)
{
    Vec p0;
    Vec p1;
    Vec w0;
    Vec w1;
    Vec d;
    Vec e;
    Vec f;
    Vec g;
    Vec h;
    Vec q;
    Vec r;
    Vec n;
    cCoord* pm;
    f32 rad;
    f32 dd;
    f32 ee;
    f32 df;
    f32 ef;
    f32 de;
    f32 den;
    f32 t;
    f32 s;
    f32 tc;
    f32 rr;
    f32 depth;
    int parts;

    p1 = info->m_offset;
    p0 = info->m_offset;
    p0.y += info->m_height;
    parts = info->m_parts_no;
    // COMPILER-DIFF: 12 (cse AROUND path): the target's `&p0` argument is a fresh `addi r4,r1,8` (the
    // copy's address pseudo dies at the copy). With `pm = m; if (parts) pm = ..;` cse skips the arm and
    // carries the copy pseudo into the join, folding `&p0` into it across the getPartsPtr call. The
    // explicit else arm is followed as a TAKEN branch and falls into the join label, which ends the
    // extended block: `&p0` stays a hard-reg argument set (never PRE'd, no longer cse-folded).
    if (parts != 0) {
        pm = m->getPartsPtr(parts - 1);
    } else {
        pm = m;
    }
    rad = info->m_radius * 0.75f;
    PSMTXMultVec(pm->mat, &p0, &w0);
    PSMTXMultVec(pm->mat, &p1, &w1);
    PSVECSubtract(&w1, &w0, &d);
    PSVECSubtract(&b, &a, &e);
    PSVECSubtract(&a, &w0, &f);
    dd = PSVECSquareMag(&d);
    ee = PSVECSquareMag(&e);
    df = PSVECDotProduct(&d, &f);
    ef = PSVECDotProduct(&e, &f);
    de = PSVECDotProduct(&d, &e);
    den = dd * ee - de * de;
    // COMPILER-DIFF: 13 (FPR naming): den is settled in f0 before the t numerator is formed. The
    // `de * ef` input makes the anchor ready one cycle later in sched2 (the product's fmuls, not den,
    // gates it), so the `mr r3,r27` hoisted argument takes the slot the codeless anchor used to
    // occupy; the extra `"f"(den)` reference keeps den's local-alloc priority above the product's
    // (which gained a third reference) so den stays in f0 and the product in f13.
    asm("" : "+f"(den) : "f"(den), "f"(de * ef));
    t = (ee * df - de * ef) / den;
    s = (de * df - dd * ef) / den;
    tc = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    // s is clamped in place: the ternary's temporary (f13) is copied back into s (f30) after the join.
    s = s < 0.0f ? 0.0f : (s > 1.0f ? 1.0f : s);
    PSVECScale(&w0, &g, 1.0f - tc);
    rr = rad * rad;
    PSVECScale(&w1, &h, tc);
    PSVECAdd(&g, &h, &q);
    PSVECScale(&a, &g, 1.0f - s);
    PSVECScale(&b, &h, s);
    PSVECAdd(&g, &h, &r);
    if (PSVECSquareDistance(&q, &r) <= rr) {
        PSVECSubtract(&q, &r, &n);
        {
            f32 mag = PSVECMag(&n);
            depth = SQRTF(rr - mag * mag);
        }
#line 1434 "D:/Bio4/Prog/at_mod.cpp"
        VECNormalize(&e, &n);
        PSVECScale(&n, &n, -depth);
        PSVECAdd(&r, &n, &hit);
        PSVECSubtract(&hit, &p1, &nrm);
        nrm.y = 0.0f;
#line 1440 "D:/Bio4/Prog/at_mod.cpp"
        VECNormalize(&nrm, &nrm);
        return 1;
    }
    return 0;
}
