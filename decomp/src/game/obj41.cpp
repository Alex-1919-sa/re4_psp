// obj41: Separate Ways, the tentacle and the spear of the boss em3f (PS2 game/obj41).
#include "atari.h"
#include "map_obj.h"
#include "light.h"
#include "dmg.h"
#include "ctrl.h"
#include "obj41.h"
#include "em3f.h"
#include "emhit.h"
#include "em_sub.h"
#include "at_mod.h"
#include "esp.h"
#include "est.h"
#include "quake.h"
#include "motion.h"
#include "pad.h"
#include "player.h"
#include "pl_sub.h"
#include "rnd.h"
#include "snd.h"
#include "global.h"
#include "math_sub.h"
#include "arc/core.h"

#define OARC(no) PL_ARC_PTR(em->subArc, no)
#define VIB41 ((VibDataTbl*) CORE_ARC(CORE_VIBRATION))

static int plSeNo;

void em3fPlSEReset()
{
    plSeNo = 0;
}

// Sounds of the player's motions: {count, {frame, block, number}...}.
int em3fPlSECtrl(const u16* tbl)
{
    const u16* e = tbl + 1 + plSeNo * 3;

    if (plSeNo >= tbl[0] || pPL->Motion.Mot_frame < (f32) e[0]) {
        return 0;
    }
    SndCall(e[1], e[2], &pPL->pos, 0, 0, 0);
    plSeNo++;
    return 1;
}

static void seClear(cObj* o)
{
    Obj41Work* w = OBJ41_WK(o);
    int i;

    for (i = 0; i < 4; i++) {
        w->seMot[i] = 0;
        w->seFrame[i] = 0.0f;
        w->seNo[i] = w->seDone[i] = w->seOwn[i] = 0;
    }
    w->seNum = 0;
}

static void seSet(cObj* o, int no, int own, f32 frame)
{
    Obj41Work* w = OBJ41_WK(o);
    int i = w->seNum;

    if (i < 4) {
        w->seMot[i] = o->Motion.pMot;
        w->seNo[i] = no;
        w->seFrame[i] = frame;
        w->seDone[i] = 0;
        w->seOwn[i] = own;
        w->seNum++;
    }
}

static void seMove(cObj* o)
{
    Obj41Work* w = OBJ41_WK(o);
    f32 fr = o->Motion.Mot_frame;
    int i;

    for (i = 0; i < w->seNum; i++) {
        if (w->seMot[i] == 0 || w->seMot[i] != o->Motion.pMot) {
            continue;
        }
        if (w->seDone[i]) {
            if (fr >= w->seFrame[i]) {
                continue;
            }
            w->seDone[i] = 0;
        }
        if (fr >= w->seFrame[i]) {
            Vec p = (w->seOwn[i] & 1) ? o->pos : w->em->pos;

            SndCall(8, w->seNo[i], &p, w->em->id, 0, w->em);
            w->seDone[i] = 1;
        }
    }
}

static void objRno(cObj* o, int r1)
{
    o->r_no_0 = 1;
    o->r_no_1 = r1;
    o->r_no_2 = 0;
    o->r_no_3 = 0;
}

void MotSetObj41(int rno, cObj* o, void* mot, int eff)
{
    Obj41Work* w;
    Em3fWork* ew;

    if (o == 0) {
        return;
    }
    w = OBJ41_WK(o);
    ew = EM3F_WK((cEm3f*) w->em);
    o->pos.x = o->pos.y = o->pos.z = 0.0f;
    if (o->type == 1 && (w->rno == 25 || w->rno == 26)) {
        EffectEspDelete(0, ew->effKind, o, 0);
        EffectEspgenDelete(0, ew->effKind, o);
        EffectEfmDelete(0, ew->effKind, o);
    }
    MotionSetCore(o, &o->Motion, mot, 0, 0, 0, 0);
    w->rno = rno;
    w->frame = 0.0f;
    w->first = 1;
    w->eff = eff != 0;
#define ATK(a, b, n) w->hitStart = a; w->hitEnd = b; w->atk = n; objRno(o, 1)
    switch (rno) {
    case 11:
        ATK(42.0f, 54.0f, 0);
        break;
    case 12:
        ATK(68.0f, 74.0f, 1);
        break;
    case 13:
        if (ew->ground) {
            ATK(0.0f, 30.0f, 1);
            seClear(o);
            seSet(o, 33, 1, 0.0f);
            seSet(o, 38, 1, 22.0f);
            EstSet(o, -1, 0, 0, ew->effId, 45, 0, 0, o, 0);
        } else {
            objRno(o, 0);
        }
        break;
    case 14:
        ATK(12.0f, 30.0f, 1);
        break;
    case 15:
        ATK(16.0f, 30.0f, 1);
        break;
    case 18:
        ATK(22.0f, 32.0f, 2);
        break;
    case 19:
        ATK(21.0f, 28.0f, 3);
        break;
    case 23:
        ATK(25.0f, 37.0f, 4);
        break;
    case 24:
    case 25:
    case 26:
        objRno(o, 0);
        if (o->type == 1) {
            EstSet(o, -1, 0, 0, ew->effId, 47 + rno - 24, 0, ew->effKind, o, 0);
        }
        break;
    default:
        objRno(o, 0);
        seClear(o);
        break;
    }
}

static void matCalc41(cObj* o)
{
    Obj41Work* w = OBJ41_WK(o);
    cEm* em = w->em;

    if (o->type == 0) {
        if (w->rno == 13 && EM3F_WK((cEm3f*) em)->ground) {
            PSMTXIdentity(o->mat);
            TransMatrix(o->mat, &o->pos);
        } else {
            RotMatrix(o->mat, &o->ang);
            TransMatrix(o->mat, &o->pos);
            ScaleMatrix(o->mat, &o->scale);
            PSMTXConcat(em->getPartsPtr(w->parts)->mat, o->mat, o->mat);
        }
    } else {
        RotMatrix(o->mat, &em->ang);
        TransMatrix(o->mat, &em->pos);
        ScaleMatrix(o->mat, &em->scale);
    }
    o->Motion.Mot_flag |= 0x40000000;
    if (o->Motion.pMot == 0) {
        o->partsMatCalc();
    }
    o->partsWorldCalc();
}

// Shots at the tentacle: blood, and the boss draws it back while flag 0x10000000 is up.
static void dmgCk41(cObj* o)
{
    Obj41Work* w = OBJ41_WK(o);
    Em3fWork* ew = EM3F_WK((cEm3f*) w->em);
    int got = 0;
    int i;

    if (o->type != 0 || w->em->hp <= 0) {
        return;
    }
    for (i = 0; i < 5; i++) {
        cEmHit* h = w->hit[i];
        int b0 = -1;
        int b1 = -1;
        int wep;

        if (h == 0) {
            continue;
        }
        wep = h->ckDmgWeapon();
        switch (wep) {
        case 0:
            break;
        case 16:
            b0 = 9;
            break;
        case 11: case 12: case 27: case 29: case 39:
            b0 = 6;
            b1 = 7;
            got = 1;
            break;
        case 7: case 8: case 33:
            b0 = h->dmg.m_Dist < 16000000.0f ? 5 : 4;
            got = 1;
            break;
        case 5: case 6: case 13: case 15: case 18: case 19: case 41: case 44: case 45:
            b0 = 5;
            got = 1;
            break;
        default:
            b0 = 4;
            got = 1;
            break;
        }
        if (b0 != -1) {
            EmDmBloodSet2(h, ew->effId, b0, 0, 0, 0);
        }
        if (b1 != -1) {
            EmDmBloodSet2(h, ew->effId, b1, 0, 0, 0);
        }
    }
    if ((ew->flags & 0x10000000) && got) {
        ew->tentHit = 1;
    }
}

static void plem41_Hit(cPlayer* pl)   // knocked down by the tentacle
{
    cEm* em = pl->pEmCatch;
    Em3fWork* ew = EM3F_WK((cEm3f*) em);

    pl->subArc = em->subArc;
    switch (pl->r_no_2) {
    case 0: {
        int kind = 0;
        int flip;

        pl->dmg.m_Timer = 10;
        PlSetDamageSe(0);
        if (ew->rno == 18 || ew->rno == 19) {
            kind = 1;
        } else if (ew->rno == 23) {
            kind = 2;
        }
        if (kind == 0) {
            flip = Rnd() & 1;
        } else if (fabsf(Muku(&pl->pos, &em->pos, pl->ang.y, 3.1415927f)) < 1.5707964f) {
            pl->ang.y += Muku(&pl->pos, &em->pos, pl->ang.y, 3.1415927f);
            flip = kind != 2;
        } else {
            pl->ang.y += Muku(&em->pos, &pl->pos, pl->ang.y, 3.1415927f);
            flip = kind == 2;
        }
        MotionSetCore(pl, &pl->Motion, OARC(112), 0, 5, flip ? 0x41 : 1, 0);
        em3fPlSEReset();
        pl->r_no_2++;
    }
    case 1:
        if (MotionMove(pl, 0)) {
            EndPlDamage();
        }
        break;
    }
    pl->subArc = pl->subArc2;
}

static int atkCk41(cObj* o, int parts)
{
    static const ATK_INFO tbl[5] = {
        { 400.0f, PL_DM_AUTO, 600, 0, 10, 0 },
        { 400.0f, PL_DM_AUTO, 700, 0, 10, 0 },
        { 300.0f, PL_DM_AUTO, 500, 0, 10, 0 },
        { 300.0f, PL_DM_AUTO, 500, 0, 10, 0 },
        { 400.0f, PL_DM_AUTO, 650, 0, 10, 0 },
    };
    Obj41Work* w = OBJ41_WK(o);
    cEm* em = w->em;
    Em3fWork* ew = EM3F_WK((cEm3f*) em);
    ATK_INFO atk;
    int near = 0;
    Vec* p;

    if (em->hp <= 0 || (s16) pG->pl_life <= 0 || pPL->dmg.isDamage() || ew->hit) {
        return 0;
    }
    atk = tbl[w->atk];
    p = &o->getPartsPtr(parts)->world;
    if (!(w->rno >= 13 && w->rno < 16) && ew->distLv < 2) {
        atk.power = (u16) ((f32) atk.power * 1.25f);
        near = 1;
    }
    if (!(EmAtkHitCk(&atk, p, p, 0) & 1)) {
        return 0;
    }
    VibSetData(VIB41, 7, 1);
    QuakeExec(0, 0, 5, 20.0f, 2);
    EmPlBloodSet2(o, p, 1, 255, 255);
    ew->hit = 1;
    EstSet(em, -1, 0, 0, ew->effId, 44, 0, 0, em, 0);
    SndCall(8, 34, p, em->id, 0, em);
    if (near && (s16) pG->pl_life > 0) {
        SetPlDamage(em, plem41_Hit);
    }
    return 1;
}

// The player inside the tentacle: grabbed.
int Obj41CatchCk(cObj* o)
{
    static const u8 no[7] = { 3, 4, 5, 6, 7, 10, 13 };
    Obj41Work* w;
    Vec p;
    int i;

    if (o == 0) {
        return 0;
    }
    w = OBJ41_WK(o);
    if (w->em == 0 || w->em->hp <= 0 || (s16) pG->pl_life <= 0 || pPL->dmg.isDamage()) {
        return 0;
    }
    p = pPL->pos;
    p.y += 1500.0f;
    for (i = 0; i < 7; i++) {
        if (PSVECSquareDistance(&o->getPartsPtr(no[i])->world, &p) < 122500.0f) {
            return 1;
        }
    }
    return 0;
}

static void groundPos(cObj* o)   // comes out of the floor under the player
{
    Obj41Work* w = OBJ41_WK(o);

    if (w->rno == 13 && EM3F_WK((cEm3f*) w->em)->ground && w->frame < 2.0f) {
        o->pos.x = pPL->pos.x;
        o->pos.z = pPL->pos.z;
        o->pos.y = SatMgr.getFloor(&pPL->pos, 0, 600.0f, 100000.0f, 0);
    }
}

static int motStep(cObj* o)
{
    Obj41Work* w = OBJ41_WK(o);
    int end = 0;

    if (o->Motion.pMot == 0) {
        return 0;
    }
    if (w->first) {
        w->first = 0;
        return 0;
    }
    if (MotionMove(o, 0)) {
        w->eff = 0;
        end = 1;
    }
    if (w->eff) {
        EstSet(o, -1, 0, 0, EM3F_WK((cEm3f*) w->em)->effId, 30, 0, 0, o, 0);
    }
    return end;
}

void cObj41::move()
{
    static const u8 far[9] = { 3, 4, 5, 6, 7, 8, 10, 12, 14 };
    Obj41Work* w = OBJ41_WK(this);
    int i;

    if (w->em == 0) {
        return;
    }
    if (type == 0) {
        w->tip = getPartsPtr(14)->world;
    }
    if (r_no_0) {
        dmgCk41(this);
    }
    if (r_no_1 == 0) {
        motStep(this);
        matCalc41(this);
    } else if (motStep(this)) {
        objRno(this, 0);
        matCalc41(this);
    } else {
        matCalc41(this);
        if (w->frame >= w->hitStart && w->frame < w->hitEnd) {
            atkCk41(this, 1);
            atkCk41(this, 2);
            if (!(EM3F_WK((cEm3f*) w->em)->flags & 0x8000000)) {
                for (i = 0; i < 9; i++) {
                    atkCk41(this, far[i]);
                }
            }
        }
        groundPos(this);
    }
    if (type == 0) {
        int on = (EM3F_WK((cEm3f*) w->em)->flags & 0x10000000) || w->em->hp <= 0;

        for (i = 0; i < 5; i++) {
            if (w->hit[i]) {
                if (on) {
                    w->hit[i]->hitInfo.flag |= 1;
                } else {
                    w->hit[i]->hitInfo.flag &= ~1;
                }
            }
        }
        be_flag |= 2;
    } else if (w->rno >= 24 && w->rno < 27) {
        be_flag |= 2;
    } else {
        be_flag &= ~2;
    }
    if (r_no_0) {
        seMove(this);
    }
    w->frame += 1.0f;
}

cObj* SetObj41(cEm* em, u32 type)
{
    static const Vec lightOfs = { 0.0f, 0.0f, 0.0f };
    static const Vec lightSize = { 2000.0f, 2000.0f, 2000.0f };
    static const u8 hitParts[5] = { 2, 4, 6, 8, 11 };
    static const f32 hitR[5] = { 100.0f, 75.0f, 75.0f, 50.0f, 50.0f };
    static const f32 hitH[5] = { 400.0f, 300.0f, 300.0f, 150.0f, 150.0f };
    cObj* o;
    Obj41Work* w;
    int i;

    if (em == 0 || em->pList == 0) {
        return 0;
    }
    o = ObjMgr.createBack(cObjMgr::ID_EM3F_TENTACLE);
    if (o == 0) {
        return 0;
    }
    w = OBJ41_WK(o);
    if (o->modelInit(OARC(type ? 13 : 12), OARC(type ? 7 : 6)) == 0) {
        ObjMgr.destroy(o);
        return 0;
    }
    o->LightInfo.init2(0, 1, &lightOfs, &lightSize, 2);
    o->atari.off();
    for (i = 0; i < 5; i++) {
        w->hit[i] = 0;
    }
    if (type == 0) {
        for (i = 0; i < 5; i++) {
            Vec zero = { 0.0f, 0.0f, 0.0f };

            w->hit[i] = SetEmHit(CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &zero, &zero, 1);
            if (w->hit[i]) {
                w->hit[i]->setParent(o, hitParts[i], 1);
                YarareInit(w->hit[i], 0.0f, 0.0f, 0.0f, hitR[i], hitH[i], 0, 2);
            }
        }
    }
    o->pos.x = o->pos.y = o->pos.z = 0.0f;
    o->ang.x = o->ang.y = o->ang.z = 0.0f;
    o->scale.x = o->scale.y = o->scale.z = 1.0f;
    o->type = type;
    w->em = em;
    w->parts = type ? -1 : 36;
    w->rno = 0;
    w->seNum = 0;
    MotSetObj41(1, o, OARC(type ? 96 : 80), 0);
    w->first = 0;
    matCalc41(o);
    o->setNoSuspend((em->be_flag & 0x800) != 0);
    seClear(o);
    return o;
}
