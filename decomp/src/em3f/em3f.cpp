// em3f: Separate Ways, the last boss (room 5-1d), from the PS2 module em3f.rel.
// Routines (w->rno): 0-27 r1_xx (stand, walk, attacks, grabs), 28-36 r2_x (flinches), 37 death.

#include "atari.h"
#include "map_obj.h"
#include "light.h"
#include "dmg.h"
#include "ctrl.h"
#include "em3f.h"
#include "obj41.h"
#include "em10.h"
#include "emhit.h"
#include "em_set.h"
#include "em_sub.h"
#include "at_mod.h"
#include "atari_init.h"
#include "esp.h"
#include "est.h"
#include "cam_ctrl.h"
#include "quake.h"
#include "motion.h"
#include "route_ck.h"
#include "act_btn.h"
#include "item.h"
#include "game.h"
#include "snd.h"
#include "sscrn.h"
#include "pad.h"
#include "player.h"
#include "pl_sub.h"
#include "pl_wep.h"
#include "wep_mod.h"
#include "rnd.h"
#include "global.h"
#include "math_sub.h"
#include "main_mem.h"
#include "em_cloth.h"
#include "arc/core.h"
#include "em_mod.h"

#define WK(em) EM3F_WK(em)
#define MOTF(off, hokan, flags, frame) MotionSetCore(em, &em->Motion, ARC((off) / 4), 0, hokan, flags, frame)
#define MOT(off, hokan, flags) MOTF(off, hokan, flags, 0)
#define TENT(off, eff) MotSetObj41(w->rno, w->tent, ARC((off) / 4), eff)
#define SPEAR(off, eff) MotSetObj41(w->rno, w->spear, ARC((off) / 4), eff)
#define EST(no) EstSet(em, -1, 0, 0, w->effId, no, 0, 0, em, 0)
#define VIB(no, type) VibSetData((VibDataTbl*) CORE_ARC(CORE_VIBRATION), no, type)

typedef char Em3fWorkSize[sizeof(Em3fWork) <= 0xDE0 - 0x3E0 ? 1 : -1];

static ATK_INFO atkGun = { 300.0f, PL_DM_AUTO, 800, 0, 10, 0 };
static ATK_INFO atkGunNear = { 650.0f, PL_DM_AUTO, 800, 0, 10, 0 };
static ATK_INFO atkCharge = { 800.0f, PL_DM_AUTO, 1000, 0, 10, 0 };
static ATK_INFO atkStab = { 600.0f, PL_DM_AUTO, 800, 0, 10, 0 };

static inline f32 distXZ(Vec* a, Vec* b)
{
    f32 x = a->x - b->x;
    f32 z = a->z - b->z;

    return sqrtf(x * x + z * z);
}

static inline void flagRange(Em3fWork* w, u32 bit, f32 start, f32 end)
{
    if (w->timer >= start && w->timer < end) {
        w->flags |= bit;
    } else {
        w->flags &= ~bit;
    }
}

static f32 hardRate(cEm3f* em);
static f32 waitFrame(cEm3f* em, f32 t);
static int aboveCk(cEm3f* em);
static int aimedCk(cEm3f* em);
static int belowCk(cEm3f* em);
static int c1_11(cEm3f* em);
static int c1_20(cEm3f* em);
static int c1_23(cEm3f* em);
static int chargeHit(cEm3f* em);
static int counter(cEm3f* em);
static int dieCk(cEm3f* em);
static int dmgFull(cEm3f* em);
static int emRno(cPlayer* pl, int r1);
static int evadeCk(cEm3f* em);
static int gaugeUp(cEm3f* em);
static int groundCk(cEm3f* em);
static int gunShot(cEm3f* em);
static int heightCk(cEm3f* em, int n);
static int hpCount(cEm3f* em);
static int inArea(Vec* p);
static int isAttack(cEm3f* em);
static int jumpCk(cEm3f* em);
static int jumpTurn(cEm3f* em);
static int leapDownCk(cEm3f* em);
static int needWait(cEm3f* em);
static int onScreen(Vec* p);
static int plCanHit();
static int screenCk(cEm3f* em);
static int seAdd(cEm3f* em, int no, int loop, int keep, f32 frame);
static int selectAtk(cEm3f* em);
static int setNo(cEm3f* em, int no, int opt);
static int stabHit(cEm3f* em);
static int swingLCk(cEm3f* em);
static int swingRCk(cEm3f* em);
static int think(cEm3f* em);
static int turnCk(cEm3f* em);
static int upCk(cEm3f* em);
static int waitDown(cEm3f* em);
static int waitEnd(cEm3f* em);
static int weakAdd(cEm3f* em, f32 v);
static void Em3fInit(cEm* em);
static void airState(cEm3f* em, f32 end);
static void atkTypeSet(cEm3f* em);
static void blendMot(cEm3f* em, int off, int offUp, int offDown, void* s0, void* s1, void* s2, int flag, int hokan);
static void blendPitch(cEm3f* em);
static void catchPos(cEm3f* em);
static void checkPl(cEm3f* em);
static void damageCk(cEm3f* em);
static void dmgAdd(cEm3f* em, f32 v);
static void dmgDown(cEm3f* em);
static void dmgMot(cEm3f* em, void* mot, int hokan, int flags, int se);
static void dmgReset(cEm3f* em);
static void ev_b008(cEm3f* em);
static void ev_b1c8(cEm3f* em);
static void ev_b358(cEm3f* em);
static void ev_b4f8(cEm3f* em);
static void ev_b640(cEm3f* em);
static void evadeDone(cEm3f* em);
static void evadeHold(cEm3f* em);
static void eyeEff(cEm3f* em);
static void flinchBlend(cEm3f* em);
static void knifeOff(cPlayer* pl);
static void knifeOn(cPlayer* pl);
static void modelSet(cEm3f* em);
static void neckMove(cEm3f* em);
static void partsRot(cEm3f* em, int no, f32 x, f32 y);
static void plDodge(cPlayer* pl, int kind, const u16* se);
static void plFree(cPlayer* pl);
static void plHeld(cPlayer* pl, int r1, int off, int est, int knife, int timer, const u16* se);
static void plToEm(cPlayer* pl);
static void plTurn(cPlayer* pl);
static void plem3f_Catch(cPlayer* pl);
static void plem3f_CatchDie(cPlayer* pl);
static void plem3f_Charge(cPlayer* pl);
static void plem3f_Free(cPlayer* pl);
static void plem3f_Knife(cPlayer* pl);
static void plem3f_StabDie(cPlayer* pl);
static void plem3f_StabHit(cPlayer* pl);
static void plem3f_b040(cPlayer* pl);
static void plem3f_b200(cPlayer* pl);
static void plem3f_b390(cPlayer* pl);
static void plem3f_b530(cPlayer* pl);
static void r0_init(cEm3f* em);
static void r1_00(cEm3f* em);
static void r1_01(cEm3f* em);
static void r1_02(cEm3f* em);
static void r1_03(cEm3f* em);
static void r1_04(cEm3f* em);
static void r1_05(cEm3f* em);
static void r1_06(cEm3f* em);
static void r1_07(cEm3f* em);
static void r1_08(cEm3f* em);
static void r1_09(cEm3f* em);
static void r1_10(cEm3f* em);
static void r1_11(cEm3f* em);
static void r1_12(cEm3f* em);
static void r1_13(cEm3f* em);
static void r1_14(cEm3f* em);
static void r1_15(cEm3f* em);
static void r1_16(cEm3f* em);
static void r1_17(cEm3f* em);
static void r1_18(cEm3f* em);
static void r1_19(cEm3f* em);
static void r1_20(cEm3f* em);
static void r1_21(cEm3f* em);
static void r1_22(cEm3f* em);
static void r1_23(cEm3f* em);
static void r1_24(cEm3f* em);
static void r1_25(cEm3f* em);
static void r1_26(cEm3f* em);
static void r1_27(cEm3f* em);
static void r2_0(cEm3f* em);
static void r2_1(cEm3f* em);
static void r2_2(cEm3f* em);
static void r2_3(cEm3f* em);
static void r2_4(cEm3f* em);
static void r2_5(cEm3f* em);
static void r2_6(cEm3f* em);
static void r2_7(cEm3f* em);
static void r2_8(cEm3f* em);
static void r3_0(cEm3f* em);
static void seMove(cEm3f* em);
static void seReset(cEm3f* em);
static void setEvade(cEm3f* em, int type, int shorter, f32 start, f32 end);
static void spdCharge(cEm3f* em);
static void spdDown(cEm3f* em, f32 v, f32 min);
static void spdMove(cEm3f* em);
static void spdReset(cEm3f* em);
static void spdRun(cEm3f* em);
static void spdUp(cEm3f* em, f32 v, f32 max);
static void swingAtk(cEm3f* em, int no);
static void toPl(cEm3f* em);
static void turnClear(cEm3f* em);
static void turnDir(cEm3f* em, f32 ang, f32 speed, f32 time);
static void turnPos(cEm3f* em, Vec* p);
static void turnSpeed(cEm3f* em, f32 v);
static void turnTarget(cEm3f* em, f32 turn);
static void turnTime(cEm3f* em, f32 t);
static void waistMove(cEm3f* em);
static void waitSet(cEm3f* em);
static void walkMove(cEm3f* em, f32 turn);
static void weakReset(cEm3f* em);
static void* evadeFunc(cEm3f* em);
extern void (*const r1_tbl[28])(cEm3f*);

static void r1_00(cEm3f* em)   // appears: waits for the room (flag 1), then its go (flag 2)
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(288, 0, 5);
        TENT(320, 0);
        SPEAR(384, 0);
        w->timer = 0.0f;
        em->r_no_2++;
    case 1:
        if (em->flag & 1) {
            em->r_no_2++;
        } else if (em->flag & 2) {
            em->r_no_2++;
        }
        break;
    case 2:
        if (pG->room_id == 0x51D) {
            MotionMove(em, 0);
            if (em->flag & 2) {
                MOT(56, 0, 1);
                MotionMove(em, 0);
                w->flags |= 0x200000;
                setNo(em, 1, 0);
            }
        } else if (MotionMove(em, 0) || (em->flag & 2)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void r1_01(cEm3f* em)   // stands
{
    Em3fWork* w = WK(em);

    w->flags |= 0x100;
    waitDown(em);
    switch (em->r_no_2) {
    case 0:
        w->timer = 0.0f;
        em->r_no_2++;
    case 1:
        MOT(56, 5, 5);
        TENT(320, 0);
        SPEAR(384, 0);
        em->r_no_2++;
        break;
    case 2:
        MotionMove(em, 0);
        think(em);
        break;
    }
}

static void r1_02(cEm3f* em)   // looks round
{
    Em3fWork* w = WK(em);

    waitDown(em);
    if (waitEnd(em) == 1) {
        gaugeUp(em);
    }
    switch (em->r_no_2) {
    case 0:
        MOT(292, 5, 5);
        TENT(320, 0);
        SPEAR(384, 0);
        seReset(em);
        seAdd(em, 57, 0, 0, 10.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void walkMove(cEm3f* em, f32 turn)
{
    Em3fWork* w = WK(em);

    if (em->Motion.Hokan_cnt == 0) {
        em->ang.y += Muku(&em->pos, &w->target, em->ang.y, turn);
        em->ang.y = LIMIT_ANGLE(em->ang.y);
    }
    MotionMove(em, 0);
    flinchBlend(em);
    think(em);
}

static void r1_03(cEm3f* em)   // walks fast
{
    Em3fWork* w = WK(em);

    w->flags |= 0x100;
    switch (em->r_no_2) {
    case 0:
        MOT(76, 5, 5);
        seReset(em);
        seAdd(em, 0, 1, 0, 11.0f);
        seAdd(em, 1, 1, 0, 28.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        walkMove(em, 0.05235988f);
        break;
    }
}

static void r1_04(cEm3f* em)   // walks
{
    Em3fWork* w = WK(em);

    w->flags |= 0x100;
    switch (em->r_no_2) {
    case 0:
        MOT(60, 5, 5);
        seReset(em);
        seAdd(em, 0, 1, 0, 10.0f);
        seAdd(em, 1, 1, 0, 26.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        walkMove(em, 0.06981317f);
        break;
    }
}

static void r1_05(cEm3f* em)
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(280, 5, 5);
        seReset(em);
        seAdd(em, 54, 0, 0, 12.0f);
        seAdd(em, 53, 0, 0, 13.0f);
        seAdd(em, 0, 0, 0, 22.0f);
        seAdd(em, 1, 0, 0, 25.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void turnTarget(cEm3f* em, f32 turn)
{
    em->ang.y += Muku(&em->pos, &WK(em)->target, em->ang.y, turn);
    em->ang.y = LIMIT_ANGLE(em->ang.y);
}

static void r1_06(cEm3f* em)   // dash: start, run, brake
{
    Em3fWork* w = WK(em);

    w->flags |= 0x100;
    switch (em->r_no_2) {
    case 0:
        MOT(84, 5, 5);
        spdReset(em);
        EST(11);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (em->Motion.Hokan_cnt == 0) {
            turnTarget(em, 0.31415927f);
        }
        if (MotionMove(em, 0)) {
            MOT(88, 0, 5);
            seReset(em);
            seAdd(em, 52, 0, 1, 0.0f);
            seAdd(em, 32, 0, 0, 0.0f);
            em->r_no_2++;
        }
        break;
    case 2:
        turnTarget(em, 0.31415927f);
        MotionMove(em, 0);
        spdRun(em);
        spdMove(em);
        if ((distXZ(&em->pos, &pPL->pos) < 2500.0f && heightCk(em, 4) == 1) || jumpCk(em) == 1 || w->timer >= 150.0f) {
            MOT(92, 2, 5);
            EST(13);
            em->r_no_2++;
        } else {
            EST(12);
        }
        break;
    case 3:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        spdDown(em, 50.0f, 0.0f);
        spdMove(em);
        if (jumpCk(em) == 1) {
            setNo(em, 8, 0);
        } else if ((w->flags & 1) && w->distLv < 2) {
            setNo(em, 20, w->repeat ? 6 : 2);
            return;
        }
        break;
    }
    if (w->rno == 6 && em->r_no_2 == 2) {
        w->flags |= 0x20000000;
    } else {
        w->flags &= ~0x20000000;
    }
}

static void r1_07(cEm3f* em)
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(72, 5, 5);
        seReset(em);
        seAdd(em, 0, 0, 0, 19.0f);
        seAdd(em, 1, 0, 0, 40.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 4, 0);
        }
        break;
    }
}

// Off the ground until `end`: no enemy push, air scenario check.
static void airState(cEm3f* em, f32 end)
{
    Em3fWork* w = WK(em);

    if (w->timer < end) {
        em->atari.m_flag &= ~0x100;
        w->flags |= 0x10010;
    } else {
        em->atari.m_flag |= 0x300;
    }
}

static void r1_08(cEm3f* em)   // leaps down
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(64, 5, 5);
        seReset(em);
        seAdd(em, 54, 0, 0, 15.0f);
        seAdd(em, 53, 0, 0, 18.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        MotionMove(em, 0);
        if (w->timer >= 35.0f) {
            EST(15);
            SndCall(8, 4, &em->pos, em->id, 0, em);
            em->r_no_2++;
        }
        break;
    case 2:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    airState(em, 45.0f);
}

static void r1_09(cEm3f* em)   // leaps up
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(80, 5, 5);
        seReset(em);
        seAdd(em, 54, 0, 0, 13.0f);
        seAdd(em, 53, 0, 0, 14.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        MotionMove(em, 0);
        if (w->timer >= 36.0f) {
            EST(15);
            SndCall(8, 4, &em->pos, em->id, 0, em);
            em->r_no_2++;
        }
        break;
    case 2:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    airState(em, 40.0f);
    jumpTurn(em);
}

static void r1_10(cEm3f* em)   // swings over with the tentacle
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(68, 5, 5);
        TENT(300, 1);
        EST(14);
        seReset(em);
        seAdd(em, 22, 0, 0, 14.0f);
        seAdd(em, 23, 0, 0, 23.0f);
        seAdd(em, 54, 0, 0, 35.0f);
        seAdd(em, 53, 0, 0, 36.0f);
        seAdd(em, 4, 0, 0, 61.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
            return;
        }
        break;
    }
    airState(em, 64.0f);
    jumpTurn(em);
}

static int c1_11(cEm3f* em)
{
    if (em->hp > 0 && em->r_no_2 != 0 && WK(em)->tentHit) {
        setNo(em, 27, 0);
        return 1;
    }
    return 0;
}


static void r1_11(cEm3f* em)   // tentacle thrust, aimed up / down
{
    Em3fWork* w = WK(em);
    f32 t;

    switch (em->r_no_2) {
    case 0:
        blendPitch(em);
        blendMot(em, 108, 272, 276, 0, 0, 0, 1, 5);
        TENT(304, 1);
        setEvade(em, 4, 1, 19.0f, 44.0f);
        seReset(em);
        seAdd(em, 31, 0, 0, 18.0f);
        seAdd(em, 21, 0, 0, 36.0f);
        seAdd(em, 22, 0, 0, 37.0f);
        seAdd(em, 23, 0, 0, 60.0f);
        seAdd(em, 38, 0, 0, 70.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            if (w->dodged == 1) {
                if (counter(em) == 1) {
                    break;
                }
                w->atkType = 0;
            }
            setNo(em, needWait(em) == 1 ? 2 : 1, 0);
        } else if (evadeCk(em) == 1) {
            ActBtn.set(ACT_GUARD, 11, (void*) ev_b1c8, em, 3, w->btnRnd == 0 ? 3 : 4, 0, 0);
        }
        break;
    }
    t = w->timer;
    if (t < 40.0f) {
        w->flags |= 0x200;
    } else if (t < 63.0f) {
        w->flags |= 0x400;
    }
    flagRange(w, 0x10000000, 25.0f, 43.0f);
    flagRange(w, 0x20000000, 21.0f, 44.0f);
}

static void r1_12(cEm3f* em)   // long tentacle swing
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        blendPitch(em);
        blendMot(em, 96, 100, 104, 0, 0, 0, 1, 5);
        TENT(308, 1);
        turnSpeed(em, 0.05235988f);
        turnTime(em, 55.0f);
        seReset(em);
        seAdd(em, 20, 0, 0, 15.0f);
        seAdd(em, 21, 0, 0, 68.0f);
        seAdd(em, 22, 0, 0, 69.0f);
        seAdd(em, 23, 0, 0, 99.0f);
        seAdd(em, 38, 0, 0, 121.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, needWait(em) == 1 ? 2 : 1, 0);
        }
        break;
    }
    if (w->timer < 68.0f) {
        Vec p = pPL->pos;

        w->flags |= 0x200;
        turnPos(em, &p);
        jumpTurn(em);
    } else if (w->timer < 115.0f) {
        w->flags |= 0x400;
    }
    flagRange(w, 0x20000000, 15.0f, 65.0f);
}

static int hpCount(cEm3f* em)
{
    f32 r = WK(em)->hpRate;

    return r < 0.25f ? 4 : r < 0.5f ? 3 : r < 0.75f ? 2 : 1;
}

static void* evadeFunc(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (w->btnRnd == 0) {
        return (void*) ev_b008;
    }
    return w->count < 2 ? (void*) ev_b4f8 : (void*) ev_b358;
}

static void r1_13(cEm3f* em)   // tentacle in the ground, comes out under the player
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(172, 5, 5);
        EST(22);
        w->ground = 0;
        seReset(em);
        seAdd(em, 19, 0, 0, 8.0f);
        seAdd(em, 22, 0, 0, 29.0f);
        seAdd(em, 21, 0, 0, 30.0f);
        seAdd(em, 47, 0, 0, 35.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        MotionMove(em, 0);
        if (w->timer >= 35.0f) {
            em->r_no_2++;
        }
        break;
    case 2:
        if (MotionMove(em, 0)) {
            MOT(176, 0, 5);
            setEvade(em, 1, 0, 0.0f, 999.0f);
            w->fTimer = waitFrame(em, 25.0f);
            w->count = hpCount(em);
            em->r_no_2++;
        }
        break;
    case 3:
        EST(23);
        MotionMove(em, 0);
        if (w->dodged == 1) {
            w->fTimer = 0.0f;
        } else {
            w->fTimer -= 1.0f;
        }
        if (w->fTimer <= 0.0f) {
            w->ground = 1;
            TENT(360, 1);
            w->fTimer = w->count < 2 ? 28.0f : 36.0f;
            em->r_no_2++;
        }
        break;
    case 4:
        EST(23);
        MotionMove(em, 0);
        w->fTimer -= 1.0f;
        if (w->fTimer <= 0.0f) {
            w->count--;
            if (w->count > 0 && !w->hit && (!(w->flags & 1) || w->distLv > 0)) {
                setEvade(em, 2, 0, 0.0f, 999.0f);
                w->fTimer = waitFrame(em, 25.0f);
                em->r_no_2 = 3;
                break;
            }
            w->ground = 0;
            EST(24);
            MOT(180, 0, 5);
            TENT(364, 1);
            seReset(em);
            seAdd(em, 23, 0, 0, 10.0f);
            seAdd(em, 38, 0, 0, 22.0f);
            em->r_no_2++;
        }
        break;
    case 5:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    if (w->rno == 13 && em->r_no_2 == 3 && evadeCk(em) == 1) {
        ActBtn.set(ACT_GUARD, 11, evadeFunc(em), em, 3, w->btnRnd == 0 ? 3 : 4, 0, 0);
    }
    if (em->r_no_2 >= 2 && em->r_no_2 < 5) {
        QuakeExec(0, 0, 20, 15.0f, 2);
    }
}

// Side swings of the tentacle, one to four in a row: 14 left, 15 right.
static void swingAtk(cEm3f* em, int no)
{
    Em3fWork* w = WK(em);
    int r = no == 15;

    switch (em->r_no_2) {
    case 0:
        MOT(56, 5, 5);
        if (w->rnoOld != no) {
            setEvade(em, 1, 0, 0.0f, r ? 15.0f : 10.0f);
            w->count = hpCount(em);
        } else {
            setEvade(em, 2, 0, 0.0f, r ? 15.0f : 10.0f);
        }
        w->fTimer = waitFrame(em, 15.0f);
        w->timer = 0.0f;
        em->r_no_2++;
    case 1:
        MotionMove(em, 0);
        if (w->dodged == 1) {
            w->fTimer = 0.0f;
        } else {
            w->fTimer -= 1.0f;
        }
        if (w->fTimer <= 0.0f) {
            w->count--;
            MOT(r ? 168 : 164, 5, 5);
            TENT(r ? 344 : 340, 1);
            EST(r ? 21 : 20);
            seReset(em);
            seAdd(em, 21, 0, 0, 7.0f);
            seAdd(em, 22, 0, 0, 8.0f);
            seAdd(em, 38, 0, 0, 22.0f);
            seAdd(em, 23, 0, 0, 35.0f);
            em->r_no_2++;
        }
        w->timer = 0.0f;
        break;
    case 2:
        MotionMove(em, 0);
        if (em->Motion.Mot_frame >= (r ? 46.0f : 39.0f)) {
            if (w->count <= 0 || w->hit) {
                if (em->Motion.Mot_state) {
                    setNo(em, 1, 0);
                }
            } else if ((r ? swingRCk(em) : swingLCk(em)) == 1) {
                setNo(em, no, 1);
            } else {
                w->count = 0;
            }
        }
        break;
    }
    if (evadeCk(em) == 1) {
        evadeHold(em);
        ActBtn.set(ACT_GUARD, 11, evadeFunc(em), em, 3, w->btnRnd == 0 ? 3 : 4, 0, 0);
    }
}

static void r1_14(cEm3f* em) { swingAtk(em, 14); }
static void r1_15(cEm3f* em) { swingAtk(em, 15); }

static void r1_17(cEm3f* em)   // the arm gun
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        if (w->movie == 0) {   // the clip plays only the first time
            w->movie = 1;
        }
        blendPitch(em);
        blendMot(em, 124, 136, 148, 0, 0, 0, 1, 5);
        w->shots = 20;
        w->gunCnt = 0;
        w->gunHit = 0;
        seReset(em);
        seAdd(em, 24, 0, 0, 10.0f);
        seAdd(em, 20, 0, 0, 15.0f);
        EST(40);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            blendPitch(em);
            blendMot(em, 128, 140, 152, 0, 0, 0, 1, 0);
            seReset(em);
            seAdd(em, 55, 0, 0, 0.0f);
            seAdd(em, 42, 1, 0, 0.0f);
            w->gunTimer = 2.0f;
            EST(42);
            em->r_no_2 = 10;
        }
        break;
    case 10:
        EST(41);
        if (MotionMove(em, 0)) {
            w->shots--;
            if (w->shots <= 0) {
                blendMot(em, 132, 144, 156, 0, 0, 0, 1, 0);
                EST(43);
                em->r_no_2 = 20;
            } else {
                blendPitch(em);
                blendMot(em, 128, 140, 152, 0, 0, 0, 1, 0);
                w->gunTimer = 2.0f;
                EST(42);
            }
        } else {
            w->gunTimer -= 1.0f;
            if (w->gunTimer == 0.0f) {
                gunShot(em);
            }
        }
        break;
    case 20:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    flagRange(w, 0x20000000, 30.0f, 80.0f);
    if (w->rno == 17 && em->r_no_2 < 20) {
        Vec p = pPL->pos;

        turnPos(em, &p);
        turnSpeed(em, 0.044879895f);
        turnTime(em, 999.0f);
        jumpTurn(em);
    }
}

static void r1_18(cEm3f* em)   // sweep
{
    Em3fWork* w = WK(em);

    w->flags |= 0x100;
    switch (em->r_no_2) {
    case 0:
        MOT(160, 5, 5);
        TENT(356, 1);
        EST(19);
        seReset(em);
        seAdd(em, 21, 0, 0, 18.0f);
        seAdd(em, 22, 0, 0, 19.0f);
        seAdd(em, 38, 0, 0, 40.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, needWait(em) == 1 ? 2 : 1, 0);
        }
        break;
    }
}

static void r1_19(cEm3f* em)   // quick stab
{
    Em3fWork* w = WK(em);
    Vec p;

    w->flags |= 0x100;
    switch (em->r_no_2) {
    case 0:
        MOT(284, 5, 5);
        TENT(368, 1);
        turnSpeed(em, 0.05235988f);
        turnTime(em, 20.0f);
        seReset(em);
        seAdd(em, 19, 0, 0, 0.0f);
        seAdd(em, 31, 0, 0, 1.0f);
        seAdd(em, 22, 0, 0, 17.0f);
        seAdd(em, 21, 0, 0, 18.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, needWait(em) == 1 ? 2 : 1, 0);
        }
        break;
    }
    p = pPL->pos;
    turnPos(em, &p);
    jumpTurn(em);
}


static void toPl(cEm3f* em)   // turns to the player at the speed / for the time set
{
    Vec p = pPL->pos;

    turnPos(em, &p);
    jumpTurn(em);
}

static void r1_16(cEm3f* em)   // charge
{
    Em3fWork* w = WK(em);
    f32 y;

    switch (em->r_no_2) {
    case 0: {
        Vec p = pPL->pos;

        MOT(112, 3, 1);
        turnPos(em, &p);
        turnSpeed(em, 0.31415927f);
        turnTime(em, 999.0f);
        spdReset(em);
        setEvade(em, w->repeat == 0 ? 4 : 2, 0, 8.0f, 999.0f);
        w->fTimer = waitFrame(em, w->repeat == 0 ? 35.0f : 27.0f);
        EST(16);
        seReset(em);
        seAdd(em, 52, 0, 1, 0.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    }
    case 1:
        MotionMove(em, 0);
        w->fTimer -= 1.0f;
        if (w->dodged == 1 || w->fTimer <= 0.0f) {
            MOT(296, 0, 5);
            em->r_no_2++;
        }
        toPl(em);
        break;
    case 2:
        if (MotionMove(em, 0)) {
            MOT(116, 0, 5);
            seReset(em);
            seAdd(em, 32, 0, 0, 0.0f);
            seAdd(em, 21, 0, 0, 0.0f);
            w->fTimer = 10.0f;
            em->r_no_2++;
        }
        break;
    case 3:
        MotionMove(em, 0);
        w->fTimer -= 1.0f;
        if (w->fTimer <= 0.0f || chargeHit(em) == 1) {
            EST(18);
            MOT(120, 0, 5);
            em->r_no_2++;
            break;
        }
        spdCharge(em);
        spdMove(em);
        y = SatMgr.getFloor(&em->pos, &em->pFloor_norm, 900.0f, 100000.0f, 0);
        if (fabsf(y - em->pos.y) < 1000.0f) {
            em->pos.y = y;
        }
        break;
    case 4:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        } else if (em->Motion.Seq_frame >= 20.0f && em->Motion.Seq_frame <= 30.0f && w->distLv < 2) {
            MOTF(280, 5, 5, 9);
            em->r_no_2++;
        }
        break;
    case 5:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
            return;
        }
        break;
    }
    if (w->rno == 16) {
        if (em->r_no_2 >= 2 && em->r_no_2 < 4) {
            EST(17);
        }
        if (em->r_no_2 < 4) {
            w->flags |= 0x20000000;
            if (evadeCk(em) == 1) {
                ActBtn.set(ACT_GUARD, 11, (void*) ev_b008, em, 3, w->btnRnd == 0 ? 3 : 4, 0, 0);
            }
            return;
        }
    }
    w->flags &= ~0x20000000;
}

static int c1_20(cEm3f* em)
{
    int r;

    if (em->hp <= 0 || em->r_no_2 == 0) {
        return 0;
    }
    r = stabHit(em);
    if (r == 1) {
        em->r_no_2 = 20;
        SndCall(1, 75, &pPL->pos, 0, 0, 0);
    } else if (r == 2) {
        if (LifeDownSet2(pPL, 9999, 0, 0) <= 0) {
            setNo(em, 22, 0);
            pG->pl_life = 1;
        } else {
            setNo(em, 21, 0);
        }
        return 1;
    }
    return 0;
}

static void r1_20(cEm3f* em)   // big stab with the arm
{
    Em3fWork* w = WK(em);
    f32 fr;

    switch (em->r_no_2) {
    case 0: {
        Vec p = pPL->pos;

        MOT(200, 5, 5);
        turnPos(em, &p);
        turnSpeed(em, 0.31415927f);
        turnTime(em, 28.0f);
        setEvade(em, w->repeat == 0 ? 5 : 2, 1, 4.0f, 28.0f);
        em->atari.set(810.0f, 550.0f, 10);
        EST(27);
        seReset(em);
        seAdd(em, 21, 0, 0, 23.0f);
        seAdd(em, 31, 0, 0, 24.0f);
        seAdd(em, 40, 0, 0, 31.0f);
        if (w->rnoOld != 6) {
            seAdd(em, 19, 0, 0, 2.0f);
        }
        w->timer = 0.0f;
        em->r_no_2 = 10;
        break;
    }
    case 10:
        MotionMove(em, 0);
        fr = em->Motion.Seq_frame;
        if (fr >= 52.0f && fr <= 60.0f && w->distLv < 2) {
            em->atari.set(450.0f, 550.0f, 0);
            MOTF(280, 10, 5, 9);
            em->r_no_2 = 30;
        } else if (em->Motion.Mot_state) {
            if (w->dodged == 1 && counter(em) == 1) {
                return;
            }
            em->atari.set(450.0f, 550.0f, 0);
            setNo(em, 1, 0);
            return;
        } else if (evadeCk(em) == 1) {
            void* f = em->pos.y < 2000.0f && heightCk(em, 0) ? (void*) ev_b008 : (void*) ev_b358;

            ActBtn.set(ACT_GUARD, 11, f, em, 3, w->btnRnd ? 4 : 3, 0, 0);
        }
        break;
    case 20:
        MotionMove(em, 0);
        fr = em->Motion.Seq_frame;
        if (fr >= 52.0f && fr <= 60.0f && w->distLv < 2 && (s16) pG->pl_life >= 2) {
            em->atari.set(450.0f, 550.0f, 0);
            MOTF(280, 10, 5, 9);
            em->r_no_2 = 30;
        } else if (em->Motion.Mot_state) {
            em->atari.set(450.0f, 550.0f, 0);
            setNo(em, 1, 0);
        }
        break;
    case 30:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
            return;
        }
        break;
    }
    flagRange(w, 0x20000000, w->rnoOld == 6 ? 0.0f : 6.0f, 28.0f);
    if (w->rnoOld == 6) {
        spdDown(em, 50.0f, 0.0f);
        spdMove(em);
    }
    toPl(em);
}

static void r1_21(cEm3f* em)   // the stab hit: she is thrown off
{
    Em3fWork* w = WK(em);

    w->flags |= 0x10000;
    switch (em->r_no_2) {
    case 0:
        em->dmg.set(0, 0);
        VIB(7, 1);
        PlSetDamageSe(0);
        MOT(204, 0, 1);
        em->atari.off();
        SetPlDamage(em, plem3f_StabHit);
        catchPos(em);
        EST(28);
        seReset(em);
        seAdd(em, 21, 0, 0, 0.0f);
        seAdd(em, 31, 0, 0, 1.0f);
        seAdd(em, 50, 0, 0, 9.0f);
        w->timer = 1.0f;
        em->r_no_2 = 10;
    case 10:
        MotionMove(em, 0);
        if (w->timer >= 7.0f) {
            em->r_no_2 = 20;
            QuakeExec(0, 0, 5, 20.0f, 2);
        }
        break;
    case 20:
        MotionMove(em, 0);
        if (em->Motion.Seq_frame >= 30.0f) {
            em->atari.on();
            em->atari.set(450.0f, 550.0f, 0);
            if (w->distLv < 2) {
                MOTF(280, 5, 5, 9);
                em->r_no_2 = 30;
                break;
            }
        }
        if (em->Motion.Mot_state) {
            setNo(em, 1, 0);
        }
        break;
    case 30:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void r1_22(cEm3f* em)   // the stab kills her
{
    Em3fWork* w = WK(em);

    w->flags |= 0x10000;
    switch (em->r_no_2) {
    case 0:
        MOT(208, 0, 1);
        em->atari.off();
        SetPlDamage(em, plem3f_StabDie);
        catchPos(em);
        EST(29);
        seReset(em);
        seAdd(em, 21, 0, 0, 0.0f);
        seAdd(em, 31, 0, 0, 1.0f);
        seAdd(em, 50, 0, 0, 9.0f);
        seAdd(em, 21, 0, 0, 62.0f);
        seAdd(em, 56, 0, 0, 63.0f);
        w->timer = 1.0f;
        em->r_no_2 = 10;
    case 10:
        MotionMove(em, 0);
        if (w->timer >= 7.0f) {
            pG->pl_life = 0;
            em->r_no_2 = 20;
            QuakeExec(0, 0, 5, 20.0f, 2);
        }
        break;
    case 20:
        MotionMove(em, 0);
        if (w->timer >= 7.0f) {
            em->r_no_2 = 30;
        }
        break;
    case 30:
        MotionMove(em, 0);
        break;
    }
}

static int c1_23(cEm3f* em)
{
    Em3fWork* w = WK(em);
    f32 t;

    if (em->hp <= 0 || em->r_no_2 == 0) {
        return 0;
    }
    if (w->tentHit) {
        setNo(em, 27, 0);
        return 1;
    }
    t = w->timer;
    if (t >= 28.0f && t < 34.0f && (w->flags & 1) && heightCk(em, 0) == 1) {
        Vec p0 = em->pos;
        Vec p1;
        Vec hit;
        Vec nrm;
        f32 a = GetXZAngle(&em->pos, &pPL->pos);

        p0.y += 1000.0f;
        p1.x = p0.x + sinf(a) * 3500.0f;
        p1.y = p0.y;
        p1.z = p0.z + cosf(a) * 3500.0f;
        if (!EatMgr.hitCheck(&p0, &p1, &hit, &nrm, 0, 0x4000)) {
            w->flags |= 0x8000000;
            if (Obj41CatchCk(w->tent) == 1) {
                setNo(em, 24, 0);
                return 1;
            }
        }
    }
    if (t < 24.0f) {
        w->flags |= 0x200;
    } else if (t < 40.0f) {
        w->flags |= 0x400;
    }
    flagRange(w, 0x10000000, 8.0f, 22.0f);
    flagRange(w, 0x20000000, 6.0f, 25.0f);
    return 0;
}

static void r1_23(cEm3f* em)   // tentacle grab
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(184, 5, 5);
        TENT(324, 1);
        setEvade(em, 4, 1, 4.0f, 25.0f);
        seReset(em);
        seAdd(em, 25, 0, 0, 0.0f);
        seAdd(em, 19, 0, 0, 1.0f);
        seAdd(em, 21, 0, 0, 17.0f);
        seAdd(em, 22, 0, 0, 18.0f);
        seAdd(em, 23, 0, 0, 40.0f);
        seAdd(em, 38, 0, 0, 60.0f);
        w->timer = 0.0f;
        em->r_no_2 = 10;
        break;
    case 10:
        if (MotionMove(em, 0)) {
            if (w->dodged == 1) {
                if (counter(em) == 1) {
                    break;
                }
                w->atkType = 0;
            }
            setNo(em, 1, 0);
        } else if (evadeCk(em) == 1) {
            ActBtn.set(ACT_GUARD, 11, (void*) ev_b1c8, em, 3, w->btnRnd == 0 ? 3 : 4, 0, 0);
        }
        break;
    }
}

static void heldMove(Em3fWork* w)   // the tentacle and the spear, one step
{
    if (w->tent) {
        MotionMove(w->tent, 0);
    }
    if (w->spear) {
        MotionMove(w->spear, 0);
    }
}

static void r1_24(cEm3f* em)   // holds her up: hammer the button
{
    Em3fWork* w = WK(em);
    int n;

    w->flags |= 0x10000;
    switch (em->r_no_2) {
    case 0: {
        Vec a;

        em->dmg.set(0, 0);
        PlGachaInit();
        VIB(7, 1);
        PlSetDamageSe(0);
        MOT(188, 0, 1);
        TENT(328, 1);
        SPEAR(372, 0);
        heldMove(w);
        em->atari.off();
        SetPlDamage(em, plem3f_Catch);
        a.x = 0.0f;
        a.y = GetXZAngle(&em->pos, &pPL->pos);
        a.z = 0.0f;
        em->setAng(&a);
        turnClear(em);
        catchPos(em);
        EST(25);
        seReset(em);
        seAdd(em, 35, 0, 0, 5.0f);
        seAdd(em, 36, 0, 0, 24.0f);
        seAdd(em, 28, 0, 0, 60.0f);
        seAdd(em, 39, 0, 0, 71.0f);
        w->timer = 1.0f;
        em->r_no_2 = 10;
    }
    case 10:
        LifeDownSet2(pPL, 9, 0, 1);
        if ((s16) pG->pl_life >= 2) {
            PlGachaMove();
        }
        MotionMove(em, 0);
        if (em->Motion.Mot_frame >= 120.0f) {
            n = pG->Game_level * 5 + 40;
            if (n > 90) {
                n = 90;
            }
            if (PlGachaGet() < n || (s16) pG->pl_life < 2) {
                setNo(em, 26, 0);
            } else {
                setNo(em, 25, 0);
            }
        }
        break;
    }
    if (w->timer >= 101.0f) {
        eyeEff(em);
    }
}

static void r1_25(cEm3f* em)   // she breaks free
{
    Em3fWork* w = WK(em);

    w->flags |= 0x10000;
    switch (em->r_no_2) {
    case 0:
        MOT(192, 0, 1);
        TENT(332, 1);
        SPEAR(376, 0);
        heldMove(w);
        em->atari.on();
        EST(26);
        SetPlDamage(em, plem3f_Free);
        catchPos(em);
        seReset(em);
        seAdd(em, 37, 0, 0, 35.0f);
        seAdd(em, 18, 0, 0, 36.0f);
        seAdd(em, 25, 0, 0, 41.0f);
        seAdd(em, 29, 0, 0, 50.0f);
        seAdd(em, 16, 0, 0, 69.0f);
        w->timer = 1.0f;
        em->r_no_2 = 10;
    case 10:
        MotionMove(em, 0);
        if (w->timer >= 35.0f) {
            LifeDownSet2(em, 75, 0, 0);
            em->r_no_2 = 20;
        }
        break;
    case 20:
        MotionMove(em, 0);
        if (w->timer >= 70.0f) {
            em->r_no_2 = 30;
        }
        break;
    case 30:
        w->flags &= ~0x10000;
        MotionMove(em, 0);
        if (em->Motion.Mot_state) {
            setNo(em, 1, 0);
        }
        break;
    }
    if (w->rno == 25 && em->r_no_2 < 11) {
        eyeEff(em);
    }
}


static void r1_26(cEm3f* em)   // she does not: dead
{
    Em3fWork* w = WK(em);

    w->flags |= 0x10000;
    switch (em->r_no_2) {
    case 0:
        MOT(196, 0, 1);
        TENT(336, 1);
        SPEAR(380, 0);
        heldMove(w);
        SetPlDamage(em, plem3f_CatchDie);
        catchPos(em);
        seReset(em);
        seAdd(em, 21, 0, 0, 57.0f);
        seAdd(em, 30, 0, 0, 58.0f);
        w->timer = 1.0f;
        em->r_no_2 = 10;
    case 10:
        MotionMove(em, 0);
        if (w->timer >= 56.0f) {
            pG->pl_life = 0;
            VIB(11, 1);
            em->r_no_2 = 20;
        }
        break;
    case 20:
        MotionMove(em, 0);
        break;
    }
    eyeEff(em);
}

static void r1_27(cEm3f* em)   // the tentacle was hit
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(236, 5, 5);
        TENT(352, 1);
        seReset(em);
        seAdd(em, 8, 0, 0, 0.0f);
        seAdd(em, 23, 0, 0, 1.0f);
        seAdd(em, 38, 0, 0, 40.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void dmgMot(cEm3f* em, void* mot, int hokan, int flags, int se)
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MotionSetCore(em, &em->Motion, mot, 0, hokan, flags, 0);
        if (se >= 0) {
            seReset(em);
            seAdd(em, se, 0, 0, 0.0f);
        }
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
}

static void r2_0(cEm3f* em) { dmgMot(em, ARC(53), 5, 0x41, 8); }
static void r2_1(cEm3f* em) { dmgMot(em, ARC(53), 5, 5, 8); }
static void r2_2(cEm3f* em) { dmgMot(em, ARC(54), 5, 5, 8); }
static void r2_3(cEm3f* em) { dmgMot(em, ARC(54), 5, 0x41, 8); }

static void r2_4(cEm3f* em)
{
    WK(em)->flags |= 0x100;
    waitDown(em);
    dmgMot(em, ARC(60), 0, 5, -1);
}

static void r2_5(cEm3f* em)
{
    WK(em)->flags |= 0x100;
    waitDown(em);
    dmgMot(em, ARC(61), 0, 5, -1);
}

static void r2_6(cEm3f* em)   // down on her knees, the eye open: the player can jump at it
{
    static const u8 num[11] = { 5, 5, 4, 4, 3, 3, 3, 2, 2, 2, 1 };
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(220, 5, 5);
        seReset(em);
        seAdd(em, 11, 0, 0, 0.0f);
        seAdd(em, 39, 0, 0, 1.0f);
        GameAddPoint(9);
        if (w->rnoOld == 11 || w->rnoOld == 23) {
            TENT(348, 1);
            seAdd(em, 38, 0, 0, 10.0f);
        }
        w->timer = 0.0f;
        em->r_no_2 = 10;
        break;
    case 10:
        if (MotionMove(em, 0)) {
            MOT(224, 0, 5);
            em->r_no_2 = 20;
            w->count = pG->Game_level < 11 ? num[pG->Game_level] : 1;
            setEvade(em, 3, 0, 0.0f, 9999.0f);
            seReset(em);
            seAdd(em, 12, 1, 0, 0.0f);
        }
        break;
    case 20:
        if (MotionMove(em, 0)) {
            w->count--;
            if (w->count <= 0) {
                MOT(228, 0, 5);
                em->r_no_2 = 30;
            }
        }
        eyeEff(em);
        break;
    case 30:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    if (w->rno == 34 && em->r_no_2 == 20) {
        w->flags |= 0xC0000000;
        w->hit_info[9].flag |= 1;
        em->lockParts = 35;
    } else {
        w->flags &= ~0xC0000000;
        w->hit_info[9].flag &= ~1;
        em->lockParts = 5;
    }
    em->lockOfs.x = em->lockOfs.y = em->lockOfs.z = 0.0f;
    if (evadeCk(em) == 1) {
        ActBtn.set(ACT_QUICK_STICK, 11, (void*) ev_b640, em, 3, 14, 0, 0);
    }
}

static void r2_7(cEm3f* em)
{
    if (em->r_no_2 == 0) {
        GameAddPoint(9);
    }
    dmgMot(em, ARC(58), 0, 5, 16);
}

static void r2_8(cEm3f* em)   // the knife in the eye
{
    Em3fWork* w = WK(em);

    switch (em->r_no_2) {
    case 0:
        MOT(268, 0, 5);
        EST(35);
        seReset(em);
        seAdd(em, 37, 0, 0, 19.0f);
        seAdd(em, 18, 0, 0, 20.0f);
        seAdd(em, 16, 0, 0, 40.0f);
        w->timer = 0.0f;
        em->r_no_2++;
        break;
    case 1:
        MotionMove(em, 0);
        if (w->timer >= 19.0f) {
            em->r_no_2++;
        }
        break;
    case 2:
        MotionMove(em, 0);
        if (w->timer >= 39.0f) {
            LifeDownSet2(em, 500, 0, 0);
            em->r_no_2++;
        }
        break;
    case 3:
        if (MotionMove(em, 0)) {
            setNo(em, 1, 0);
        }
        break;
    }
    if (w->rno == 36 && em->r_no_2 < 2) {
        eyeEff(em);
    }
}

static void r3_0(cEm3f* em)   // dies: hand-shake with the room (public_die / public_go), then `deadDone`
{
    Em3fWork* w = WK(em);

    SubScreenWait(20);
    switch (em->r_no_2) {
    case 0:
        w->dieOn = 1;
        if (!w->dieGo) {
            break;
        }
        KeyStop(0xEFCF0000ULL);
        w->sndId = SndStrReq(1, 275, 0x80000003, 0, 0, 0.0f);
        CamCtrl.clearAttachCamera();
        MOT(256, 0, 5);
        TENT(320, 0);
        SPEAR(384, 0);
        EstSet(em, -1, 0, 0, w->effId, 46, 1, w->effKind, em, 0);
        w->timer = 1.0f;
        em->r_no_2++;
    case 1:
        if (MotionMove(em, 0)) {
            em->atari.off();
            em->r_no_2++;
        }
        break;
    case 2:
        pG->Stop_flg &= 0x7FFFFFFF;
        SndStrReq(w->sndId, 8, 0, 0);
        w->deadDone = 1;
        break;
    }
}

// Every frame: the route to the player, distances and angles, the player in sight, hp rate.
static void checkPl(cEm3f* em)
{
    Em3fWork* w = WK(em);
    Vec p0;
    Vec p1;
    Vec hit;
    Vec nrm;
    f32 d;

    if (em->hp <= 0) {
        return;
    }
    if (RouteCkToPos(em, &pPL->pos, &w->target, 0, 0) == 1) {
        w->flags |= 1;
        em->RckTo = -1;
        em->RckMy = -1;
    }
    w->dirT = Muku(&em->pos, &w->target, em->ang.y, 3.1415927f);
    w->dirTAbs = fabsf(w->dirT);
    w->routeDist = RouteCkPosToPosDis(&em->pos, &pPL->pos);
    w->dist = sqrtf(em->l_pl);
    d = w->routeDist;
    w->routeLv = d < 3600.0f ? 0 : d < 8750.0f ? 1 : d < 14000.0f ? 2 : d < 19500.0f ? 3 : d < 33000.0f ? 4 : 5;
    d = w->dist;
    w->distLv = d < 900.0f ? 0 : d < 2500.0f ? 1 : d < 4000.0f ? 2 : d < 6500.0f ? 3 : d < 11000.0f ? 4 : 5;
    if (w->dirPAbs <= 1.3962634f) {
        w->flags |= 0x100000;
    }
    p0 = em->getPartsPtr(7)->world;
    p1 = pPL->pos;
    p1.y += 1500.0f;
    w->dirP = Muku(&p0, &p1, em->ang.y, 3.1415927f);
    w->dirPAbs = fabsf(w->dirP);
    w->dy = em->pos.y - pPL->pos.y;
    if (!EatMgr.hitCheck(&p0, &p1, &hit, &nrm, 0, 0x4000)) {
        w->flags |= 0x800000;
    }
    w->hpRate = (f32) em->hp / (f32) em->hp_max;
}

static void modelSet(cEm3f* em)
{
    Em3fWork* w = WK(em);
    int i;

    em->modelInit(ARC(8), ARC(5));
    w->info = ModInfoMgr.create(ARC(9), ARC(5));
    if (w->info) {
        em->addModel(w->info);
    }
    for (i = 10; i < 12; i++) {
        cModelInfo* m = ModInfoMgr.create(ARC(i), ARC(5));

        if (m) {
            em->addModel(m);
        }
    }
    w->tent = SetObj41(em, 0);
    w->spear = SetObj41(em, 1);
}


// Damage of this frame: life, blood, which reaction.
static void damageCk(cEm3f* em)
{
    Em3fWork* w = WK(em);
    YARARE_INFO* hit = em->dmg.m_pDamageYarare;
    int near;
    int val = 0;
    int eye;
    int arm = 0;
    int b0 = -1;
    int b1 = -1;
    int part;
    int wep = em->dmg.m_Wep;
    f32 d;

    if (em->dmg.m_Flag == 0) {
        return;
    }
    em->dmg.m_Flag = 0;
    em->dmg.m_Timer = wep == 16 ? 17 : 1;
    if (hit == 0) {
        return;
    }
    near = hit->len <= 4410000.0f;
    if (wep < 49) {
        val = GetWepDmVal(em, wep, 1);
    }
    part = hit->parts_no;
    d = sqrtf(hit->len) - 2100.0f;
    if (part != 5 && part != 35) {
        f32 rate = 0.5f;

        if (d > 0.0f) {
            rate -= d / 5000.0f;
            if (rate < 0.25f) {
                rate = 0.25f;
            }
        }
        val = (int) ((f32) val * rate);
    }
    LifeDownSet2(em, val, 0, 0);
    eye = part == 35;
    switch (wep) {
    case 16:
        b0 = eye ? 9 : 8;
        break;
    case 11: case 12: case 27: case 29: case 39:
        b0 = eye ? 6 : 2;
        b1 = eye ? 7 : 3;
        break;
    case 7: case 8: case 33:
        b0 = near ? (eye ? 5 : 1) : (eye ? 4 : 0);
        break;
    case 5: case 6: case 13: case 15: case 18: case 19: case 41: case 44: case 45:
        b0 = eye ? 5 : 1;
        break;
    case 25: case 31: case 32:
        return;
    default:
        b0 = eye ? 4 : 0;
        break;
    }
    if (b0 != -1) {
        EmDmBloodSet2(em, w->effId, b0, 0, 0, 0);
    }
    if (b1 != -1) {
        EmDmBloodSet2(em, w->effId, b1, 0, 0, 0);
    }
    SndCall(8, 5, &em->pos, em->id, 0, em);
    if (w->rno != 17 && em->hp > 0) {
        switch (wep) {
        case 1: case 2: case 3: case 4: case 5: case 17:
            w->gunCnt = w->gunCnt < 40 ? w->gunCnt + 2 : 40;
            break;
        case 11: case 12: case 27: case 29: case 39:
            w->gunCnt = w->gunCnt < 40 ? w->gunCnt + 1 : 40;
            break;
        }
        if (w->gunCnt >= 40) {
            w->gauge += 100.0f;
            w->wait = 0.0f;
        }
    }
    near = 0;
    if ((w->flags & 0x80000000) && eye) {
        LifeDownSet2(em, 150, 0, 0);
        near = 1;
    }
    if (w->flags & 0x10000) {
        return;
    }
    if (dieCk(em) == 1) {
        return;
    }
    if (near) {
        setNo(em, 35, 0);
        return;
    }
    if (wep == 16 || wep == 26) {
        return;
    }
    if (weakAdd(em, (f32) val) == 1) {
        setNo(em, 34, 0);
        w->gauge += 100.0f;
        w->wait = 0.0f;
        TENT(320, 0);
        SPEAR(384, 0);
        EmDmBloodSet2(em, w->effId, 50, 0, 0, 0);
        weakReset(em);
        return;
    }
    if (w->flags & 0x1000) {
        return;
    }
    if (val <= 0) {
        return;
    }
    if (isAttack(em) == 1) {
        return;
    }
    dmgAdd(em, (f32) val);
    if (dmgFull(em) == 0) {
        if (waitEnd(em) == 1) {
            static const f32 up[4] = { 5.0f, 4.0f, 3.0f, 2.0f };

            w->gauge += w->distLv < 4 ? up[w->distLv] : 1.0f;
        } else {
            w->wait = 0.0f;
        }
        switch (part) {
        case 6: case 9: case 20: case 21:
            arm = 1;
            break;
        case 12: case 15: case 24: case 25:
            arm = 2;
            break;
        }
        switch (w->rno) {
        case 1:
            setNo(em, arm == 2 ? 33 : 32, 0);
            break;
        case 3:
        case 4: {
            int off = w->rno == 3 ? (arm == 2 ? 264 : 260) : (arm == 2 ? 252 : 248);

            MotionSetCore(em, &w->mot2, ARC(off / 4), 0, 0, 0, (int) em->Motion.Seq_frame);
            em->pMotionB = &w->mot2;
            w->mot2.Brate = 0.0f;
            w->dmgBlend = 1;
            break;
        }
        }
        return;
    }
    dmgReset(em);
    w->gauge += 100.0f;
    w->wait = 0.0f;
    if (fabsf(Muku(&em->pos, &em->dmg.m_PosFrom, em->ang.y, 3.1415927f)) < 1.5707964f) {
        switch (part) {
        case 6: case 9:
            setNo(em, 28, 0);
            break;
        case 5: case 12: case 15:
            setNo(em, 29, 0);
            break;
        default:
            setNo(em, 31, 0);
            break;
        }
    } else {
        setNo(em, part == 12 || part == 15 ? 31 : 30, 0);
    }
}

// What to do next: standing / walking routines call it every frame.
static int think(cEm3f* em)
{
    Em3fWork* w = WK(em);
    static const f32 reach[3] = { 2100.0f, 4000.0f, 7000.0f };
    int r;

    if (upCk(em) == 1) {
        return 1;
    }
    if (jumpCk(em) == 1) {
        return setNo(em, 8, 0);
    }
    if (leapDownCk(em) == 1) {
        return 1;
    }
    if (turnCk(em) == 1) {
        return 1;
    }
    r = 0;
    if (waitEnd(em) == 1) {
        r = selectAtk(em);
    }
    if (r == 1) {
        w->gauge = 0.0f;
        waitSet(em);
        atkTypeSet(em);
        return 1;
    }
    if (w->wait > 0.0f) {
        setNo(em, 1, 0);
        return 0;
    }
    if (heightCk(em, 4) != 1 || w->dirPAbs >= 1.2217305f || !(w->flags & 1)) {
        setNo(em, 4, 0);
        return 0;
    }
    if (w->atkType < 3) {
        setNo(em, w->dist <= reach[w->atkType] ? 1 : 4, 0);
    }
    return 0;
}

static int selectAtk(cEm3f* em)
{
    Em3fWork* w = WK(em);
    int r = 0;

#define SEE (((w->flags) & 0x900000) == 0x900000)
#define WAY (((w->flags) & 0x100001) == 0x100001)
    if (swingLCk(em) == 1 && setNo(em, 14, 0) == 1) {
        return 1;
    }
    if (swingRCk(em) == 1 && setNo(em, 15, 0) == 1) {
        return 1;
    }
    if (gaugeUp(em) == 0) {
        return 0;
    }
    if (w->gunCnt >= 40 && setNo(em, 17, 0) == 1) {
        return 1;
    }
    if (groundCk(em) == 1 && setNo(em, 13, 0) == 1) {
        return 1;
    }
    switch (w->distLv) {
    case 0:
        if (w->flags & 1) {
            r = setNo(em, 20, 0);
        }
        break;
    case 1:
        if (w->hpRate < fRand0_1() && WAY && heightCk(em, 4) == 1) {
            r = setNo(em, 20, 0);
        }
        if (!r && SEE && heightCk(em, 1) == 1) {
            r = setNo(em, 19, 0);
        }
        if (!r && SEE) {
            r = setNo(em, 11, 0);
        }
        if (!r && w->routeLv > 0 && w->atkType == 0) {
            r = setNo(em, 6, 0);
        }
        break;
    case 2:
        if (WAY && heightCk(em, 1) == 1) {
            r = setNo(em, 23, 0);
        }
        if (!r && SEE) {
            r = setNo(em, 11, 0);
        }
        if (!r && w->routeLv >= 2 && w->atkType < 2) {
            r = setNo(em, 6, 0);
        }
        break;
    case 3:
        if (w->hpRate < fRand0_1() && WAY && heightCk(em, 4) == 1 && screenCk(em) == 1) {
            r = setNo(em, 16, 0);
        }
        if (!r && SEE) {
            r = setNo(em, 11, 0);
        }
        if (!r && w->routeLv >= 3) {
            r = setNo(em, 6, 0);
        }
        break;
    case 4:
        if (w->hpRate < fRand0_1() && WAY && screenCk(em) == 1) {
            r = setNo(em, 6, 0);
        }
        if (!r && SEE && screenCk(em) == 1) {
            r = setNo(em, 12, 0);
        }
        if (!r && w->routeLv >= 4) {
            r = setNo(em, 6, 0);
        }
        break;
    case 5:
        r = setNo(em, 6, 0);
        break;
    }
    return r;
}

// The player got out of the way: another attack at once (at most twice).
static int counter(cEm3f* em)
{
    Em3fWork* w = WK(em);
    f32 r;

    if (w->repeat >= 2) {
        return 0;
    }
    r = fRand0_1();
    if (w->repeat == 0) {
        r *= 1.2f;
    }
    if (r < w->hpRate || !(w->flags & 1)) {
        return 0;
    }
    return setNo(em, w->distLv >= 4 ? 6 : w->distLv >= 2 ? 16 : 20, 4);
}

static int dieCk(cEm3f* em)
{
    if ((WK(em)->flags & 0x10000) || em->hp > 0) {
        return 0;
    }
    setNo(em, 37, 0);
    return 1;
}

// Fills the attack gauge; 1 = full.
static int gaugeUp(cEm3f* em)
{
    static const f32 lvRate[11] = { 0.3f, 0.3f, 0.6f, 0.6f, 1.0f, 1.0f, 1.0f, 1.3f, 1.3f, 1.3f, 1.6f };
    static const f32 distUp[4] = { 5.0f, 3.0f, 2.0f, 1.0f };
    static const f32 reach[3] = { 2100.0f, 4000.0f, 7000.0f };
    static const f32 reachUp[3] = { 2.5f, 2.0f, 1.5f };
    Em3fWork* w = WK(em);
    f32 v = w->distLv < 4 ? distUp[w->distLv] : 0.5f;

    v += (1.0f - w->hpRate) * 3.0f;
    if (aimedCk(em) == 1) {
        v += 2.0f;
    }
    v *= pG->Game_level < 11 ? lvRate[pG->Game_level] : 1.6f;
    if (w->rno == 1 && w->atkType < 3 && w->dist <= reach[w->atkType]) {
        v += reachUp[w->atkType];
    }
    w->gauge += v;
    return w->gauge >= 100.0f;
}

static void waitSet(cEm3f* em)
{
    f32 lv = pG->Game_level;

    if (lv > 10.0f) {
        lv = 10.0f;
    }
    WK(em)->wait = (10.0f - lv) * 3.0f + 30.0f;
}

static int waitDown(cEm3f* em)
{
    Em3fWork* w = WK(em);
    f32 v = w->routeLv >= 5 ? 3.0f : w->distLv >= 4 ? 2.5f : w->distLv >= 3 ? 2.0f : w->distLv >= 2 ? 1.5f : 1.0f;

    v += 1.0f - w->hpRate;
    if (aimedCk(em) == 1) {
        v += 1.0f;
    }
    w->wait -= v;
    if (w->wait <= 0.0f) {
        w->wait = 0.0f;
        return 1;
    }
    return 0;
}

static int waitEnd(cEm3f* em)
{
    return WK(em)->wait <= 0.0f;
}

// An attack is running: a hit does not stop it.
static int isAttack(cEm3f* em)
{
    int n = WK(em)->rno;

    return n == 6 || (n >= 11 && n <= 18) || n == 20 || n == 23;
}

// The player stands aiming at it.
static int aimedCk(cEm3f* em)
{
    cEm* sight;

    if (pPL->r_no_0 != 0 || pPL->r_no_1 != 6 || pG->weapon_no == 16 || ItemMgr.bulletNumCurrent() == 0) {
        return 0;
    }
    if (WK(em)->dirPAbs >= 1.5707964f || pPL->Wep == 0 || pPL->Wep->m_pWep == 0) {
        return 0;
    }
    sight = pPL->Wep->m_pWep->m_SightEm;
    return sight == em;
}

// Changes routine. opt: 1 also when it is the same, 2 keeps the second tentacle state, 4 counts a follow-up.
static int setNo(cEm3f* em, int no, int opt)
{
    Em3fWork* w = WK(em);

    if (no >= 38) {
        return 0;
    }
    if (!(opt & 1) && w->rno == no) {
        w->repeat = 0;
        return 0;
    }
    w->repeat = (opt & 4) ? w->repeat + 1 : 0;
    w->rnoOld2 = w->rnoOld;
    w->rnoOld = w->rno;
    w->rno = no;
    em->r_no_0 = no < 28 ? 1 : no < 37 ? 2 : 3;
    em->r_no_1 = no < 28 ? no : no < 37 ? no - 28 : 0;
    em->r_no_2 = 0;
    em->r_no_3 = 0;
    w->flags &= 0x2FFFFFFF;
    w->hit_info[9].flag &= ~1;
    em->lockParts = 5;
    em->lockOfs.x = em->lockOfs.y = em->lockOfs.z = 0.0f;
    w->tentHit = 0;
    w->dmgBlend = 0;
    w->hit = 0;
    if (opt & 2) {
        w->blinkCnt = 5;
    } else {
        w->flags &= ~0x20000000;
        weakReset(em);
    }
    if (w->seId) {
        SndStop(w->seId, 0);
        w->seId = 0;
    }
    return 1;
}

static int needWait(cEm3f* em)
{
    Em3fWork* w = WK(em);

    return w->hit && w->hpRate >= fRand0_1();
}


// The two corridors round the arena of room 5-1d.
static int inArea(Vec* p)
{
    if (p->x >= 1200.0f && p->x <= 4300.0f && p->z >= -12800.0f && p->z <= -11100.0f) {
        return 1;
    }
    if (p->x >= 0.0f && p->x <= 1100.0f && p->z >= -11100.0f && p->z <= -4500.0f) {
        return 2;
    }
    return 0;
}

static int swingLCk(cEm3f* em)   // boss below, player above
{
    return pG->room_id == 0x51D && belowCk(em) && inArea(&em->pos) && inArea(&pPL->pos);
}

static int swingRCk(cEm3f* em)   // boss above, player below
{
    return pG->room_id == 0x51D && aboveCk(em) && inArea(&em->pos) && inArea(&pPL->pos);
}

static int groundCk(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (pG->room_id != 0x51D || em->pos.y >= -300.0f || (w->flags & 1)) {
        return 0;
    }
    return w->atkType < 3 && w->routeLv < 3 + w->atkType;
}

static void turnDir(cEm3f* em, f32 ang, f32 speed, f32 time)
{
    Vec p = em->pos;

    p.x += sinf(ang) * 10000.0f;
    p.z += cosf(ang) * 10000.0f;
    turnPos(em, &p);
    turnSpeed(em, speed);
    turnTime(em, time);
}

static int upCk(cEm3f* em)   // over the rail with the tentacle
{
    int n = 0;

    if (pG->room_id != 0x51D) {
        return 0;
    }
    if (belowCk(em) == 1) {
        if (em->pos.x >= 1100.0f && em->pos.x <= 11400.0f && em->pos.z >= -10100.0f && em->pos.z <= -10050.0f) {
            n = 1;
        }
        if (em->pos.x >= 2100.0f && em->pos.x <= 2150.0f && em->pos.z >= -11100.0f && em->pos.z <= -4300.0f) {
            n = 2;
        }
    }
    if (n == 0 || !(Rnd() & 8) || setNo(em, 10, 0) != 1) {
        return 0;
    }
    turnDir(em, n == 1 ? 3.1415927f : -1.5707964f, 0.20943952f, 20.0f);
    return 1;
}

static int jumpCk(cEm3f* em)   // a ledge ahead (scenario attribute)
{
    Vec p0 = { 0.0f, 500.0f, 0.0f };
    Vec p1 = { 0.0f, 500.0f, 850.0f };
    Vec nrm;

    if (pG->room_id != 0x51D) {
        return 0;
    }
    PSMTXMultVec(em->mat, &p0, &p0);
    PSMTXMultVec(em->mat, &p1, &p1);
    return (SatMgr.hitCheck(&p0, &p1, 0, &nrm, 0, 0) & 0x100000) != 0;
}

static int leapDownCk(cEm3f* em)   // leaps down from the corridors now and then
{
    Em3fWork* w = WK(em);
    int n;

    if (pG->room_id != 0x51D || aboveCk(em) != 1) {
        return 0;
    }
    n = inArea(&em->pos);
    if (n == 0) {
        return 0;
    }
    w->jumpTimer += 1.0f;
    if (w->jumpTimer < fRand0_1() * 180.0f) {
        return 0;
    }
    if (setNo(em, 9, 0) != 1) {
        return 0;
    }
    w->jumpTimer = 0.0f;
    turnDir(em, n == 1 ? 0.0f : 1.5707964f, 0.31415927f, 10.0f);
    return 1;
}

static int turnCk(cEm3f* em)   // the player is behind
{
    Em3fWork* w = WK(em);
    int no = 7;

    if (((w->flags & 1) ? w->dirPAbs : w->dirTAbs) < 2.0943952f) {
        return 0;
    }
    if (w->rnoOld == 7 || w->rnoOld == 18 || w->rnoOld2 == 18) {
        return 0;
    }
    if ((w->flags & 1) && w->dist <= 3500.0f) {
        no = 18;
    }
    return setNo(em, no, 0);
}

static void turnPos(cEm3f* em, Vec* p) { WK(em)->turnTo = *p; }
static void turnSpeed(cEm3f* em, f32 v) { WK(em)->turnSpd = v; }
static void turnTime(cEm3f* em, f32 t) { WK(em)->turnTim = t; }

static int jumpTurn(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (w->turnTim <= 0.0f) {
        return 0;
    }
    w->turnTim -= 1.0f;
    em->ang.y += Muku(&em->pos, &w->turnTo, em->ang.y, w->turnSpd);
    em->ang.y = LIMIT_ANGLE(em->ang.y);
    return 1;
}

static void partsRot(cEm3f* em, int no, f32 x, f32 y)
{
    cParts* p = em->getPartsPtr(no);

    p->motParts.flags |= 0x40000000;
    p->inv_offset.x = x;
    p->inv_offset.y = y;
    p->inv_offset.z = 0.0f;
}

static void neckMove(cEm3f* em)
{
    Em3fWork* w = WK(em);
    f32 a = 0.0f;

    if (w->flags & 0x100) {
        a = Muku(&em->pos, &pPL->pos, em->ang.y, 1.0471976f);
    }
    w->neckY = w->neckY * 0.9f + a * 0.1f;
    partsRot(em, 3, w->neckX, w->neckY);
}

static void waistMove(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (w->flags & 0x200) {
        w->waistY = w->waistY * 0.9f + Muku(&em->pos, &pPL->pos, em->ang.y, 1.3962634f) * 0.1f;
    } else if (!(w->flags & 0x400)) {
        w->waistY *= 0.9f;
    }
    partsRot(em, 1, 0.0f, w->waistY);
}

static void turnClear(cEm3f* em)
{
    cParts* p = em->getPartsPtr(1);

    WK(em)->waistY = 0.0f;
    p->inv_offset.x = p->inv_offset.y = p->inv_offset.z = 0.0f;
}

// How far up / down the player is, for the blend of the three aim motions: -255 up .. 255 down.
static void blendPitch(cEm3f* em)
{
    Em3fWork* w = WK(em);
    Vec from = em->pos;
    Vec to = pPL->pos;
    f32 lim = w->rno == 11 ? 0.87266463f : 1.0471976f;
    f32 v;

    if (w->rno == 17) {
        from = em->getPartsPtr(10)->world;
        to.y += 600.0f;
    }
    v = 256.0f / lim * -atan2f(to.y - from.y, distXZ(&from, &to));
    w->blendDir = v > 255.0f ? 255.0f : v < -255.0f ? -255.0f : v;
}

static void blendMot(cEm3f* em, int off, int offUp, int offDown, void* s0, void* s1, void* s2, int flag, int hokan)
{
    Em3fWork* w = WK(em);

    MotionSetCore(em, &em->Motion, ARC(off / 4), s0, hokan, flag, 0);
    MotionSetCore(em, &w->mot2, w->blendDir < 0.0f ? ARC(offUp / 4) : ARC(offDown / 4), w->blendDir < 0.0f ? s1 : s2,
                  hokan, flag, 0);
    em->pMotionB = &w->mot2;
    w->mot2.Brate = fabsf(w->blendDir) * 0.00390625f;
}

static int plCanHit()
{
    return (s16) pG->pl_life > 0 && !pPL->dmg.isDamage();
}

static int chargeHit(cEm3f* em)   // the charge runs into the player
{
    Em3fWork* w = WK(em);
    Vec p = { 0.0f, 1000.0f, 500.0f };

    if (!plCanHit()) {
        return 0;
    }
    PSMTXMultVec(em->mat, &p, &p);
    if (!(EmAtkHitCk(&atkCharge, &p, &p, 0) & 1)) {
        return 0;
    }
    pPL->ang.y = GetXZAngle(&em->getPartsPtr(10)->world, &pPL->pos);
    SetPlDamage(em, plem3f_Charge);
    EST(44);
    SndCall(8, 50, &em->pos, em->id, 0, em);
    return 1;
}

static int gunShot(cEm3f* em)   // one bullet of the arm gun
{
    Em3fWork* w = WK(em);
    cParts* p = em->getPartsPtr(10);
    Vec from = { -68.0f, -6.0f, 10.0f };
    Vec to;
    Vec hit;
    Vec nrm;
    int attr;
    YARARE_INFO* y = 0;
    int near = 0;
    ATK_INFO* atk = &atkGun;

    if (p == 0 || !plCanHit()) {
        return 0;
    }
    to.x = fRand1_1() * 1000.0f;
    to.y = -50000.0f;
    to.z = fRand1_1() * 1000.0f;
    PSMTXMultVec(p->mat, &from, &from);
    PSMTXMultVec(p->mat, &to, &to);
    hit = pPL->getPartsPtr(3)->world;
    if (!w->gunHit) {
        y = EmAtkLineHitCk(&from, &to, &hit, &nrm, (u32*) &attr);
        if (y == 0) {
            Vec c = { 0.0f, 1200.0f, 400.0f };

            PSMTXMultVec(em->mat, &c, &c);
            near = EmAtkHitCk2(&atkGunNear, &c, &c) != 0;
        }
    }
    if (y == 0 && !near) {
        attr = SatMgr.hitCheck(&from, &to, &hit, &nrm, 0x400000, 0);
        if (attr & 0x1000000) {
            Vec rot;
            Vec dir;

            rot.x = -atan2f(nrm.y, sqrtf(nrm.x * nrm.x + nrm.z * nrm.z));
            rot.y = atan2f(nrm.x, nrm.z);
            rot.z = 0.0f;
            PSVECSubtract(&hit, &from, &dir);
            EspSetGatling(from, dir);
            SndCall(8, 44, &hit, em->id, 0, em);
        }
        return 0;
    }
    w->gunHit = 1;
    VIB(7, 1);
    QuakeExec(0, 0, 5, 20.0f, 2);
    EmPlBloodSet2(em, &hit, 1, 255, 255);
    if (y == 0) {
        atk = &atkGunNear;
        y = pPL->dmg.m_pDamageYarare;
    }
    if (y == 0) {
        y = &pPL->m_Yarare[0];
    }
    EmAtkSetDamagePL(y, atk, &from, &to);
    EST(44);
    SndCall(8, 43, &y->cross, em->id, 0, em);
    return 1;
}

static int stabHit(cEm3f* em)   // 1: grazed, 2: run through
{
    Em3fWork* w = WK(em);
    Vec p = { 0.0f, 1000.0f, 600.0f };
    f32 t = w->timer;
    Vec q;

    if (!plCanHit() || t < 23.0f || t >= 29.0f || em->r_no_2 != 10) {
        return 0;
    }
    PSMTXMultVec(em->mat, &p, &p);
    turnSpeed(em, 0.10471976f);
    if (w->dirPAbs >= 1.5707964f || !heightCk(em, 0)) {
        if (EmAtkHitCk(&atkStab, &p, &p, 0) & 1) {
            VIB(7, 1);
            QuakeExec(0, 0, 5, 20.0f, 2);
            EmPlBloodSet2(em, &em->getPartsPtr(8)->world, 1, 255, 255);
            return 1;
        }
        return 0;
    }
    q = pPL->pos;
    q.y += 1000.0f;
    return PSVECSquareDistance(&p, &q) < 360000.0f ? 2 : 0;
}

static void flinchBlend(cEm3f* em)   // fades the flinch blended on the walk in and out
{
    Em3fWork* w = WK(em);

    if (em->pMotionB != &w->mot2) {
        return;
    }
    switch (w->dmgBlend) {
    case 1:
        w->mot2.Brate += 0.5f;
        if (w->mot2.Brate >= 1.0f) {
            w->dmgBlend = 2;
            w->mot2.Brate = 1.0f;
        }
        break;
    case 2:
        w->mot2.Brate -= 0.1f;
        if (w->mot2.Brate <= 0.0f) {
            w->dmgBlend = 0;
            w->mot2.Brate = 0.0f;
        }
        break;
    default:
        w->dmgBlend = 0;
        w->mot2.Brate = 0.0f;
        em->pMotionB = 0;
        break;
    }
}


static int weakAdd(cEm3f* em, f32 v)   // hits on the head while an attack prepares: 1 = down on her knees
{
    Em3fWork* w = WK(em);
    YARARE_INFO* hit = em->dmg.m_pDamageYarare;
    f32 lim = 75.0f;

    if (!(w->flags & 0x20000000) || hit == 0) {
        return 0;
    }
    if (w->rno == 6 || (w->rno == 20 && w->rnoOld == 6)) {
        lim = 100.0f;
    } else if (hit->parts_no != 5) {
        return 0;
    }
    w->weak += v;
    return w->weak >= lim;
}

static void weakReset(cEm3f* em) { WK(em)->weak = 0.0f; }
static void dmgAdd(cEm3f* em, f32 v) { WK(em)->dmgSum += v; }
static void dmgReset(cEm3f* em) { WK(em)->dmgSum = 0.0f; }
static int dmgFull(cEm3f* em) { return WK(em)->dmgSum >= 125.0f; }

static void dmgDown(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (em->hp > 0 && !(w->flags & 0x1000)) {
        w->dmgSum -= 0.2f;
        if (w->dmgSum <= 0.0f) {
            w->dmgSum = 0.0f;
        }
    }
}

static int onScreen(Vec* p)
{
    Vec s;

    return GetScreenPos(p, &s) && s.x > 0.0f && s.x < 512.0f && s.y > 0.0f && s.y < 448.0f;
}

static int screenCk(cEm3f* em)   // she can see it coming
{
    Vec p = em->pos;

    if (onScreen(&p)) {
        return 1;
    }
    p = em->getPartsPtr(4)->world;
    if (onScreen(&p)) {
        return 1;
    }
    p = em->getPartsPtr(8)->world;
    if (onScreen(&p)) {
        return 1;
    }
    p = em->getPartsPtr(14)->world;
    return onScreen(&p);
}

static int belowCk(cEm3f* em) { return em->pos.y <= -300.0f && pPL->pos.y >= 2000.0f; }
static int aboveCk(cEm3f* em) { return em->pos.y >= 2000.0f && pPL->pos.y <= -300.0f; }

static int heightCk(cEm3f* em, int n)   // about the same height as the player: 0 same floor, 1..4 looser
{
    static const f32 lim[5] = { 0.0f, 300.0f, 650.0f, 1000.0f, 1500.0f };
    f32 dy = fabsf(WK(em)->dy);

    if (em->pos.y <= -300.0f && pPL->pos.y <= -300.0f && dy <= 100.0f) {
        return 1;
    }
    if (em->pos.y >= 2000.0f && pPL->pos.y >= 2000.0f && dy <= 100.0f) {
        return 1;
    }
    return n > 0 && n < 5 && dy <= lim[n];
}

static void evadeHold(cEm3f* em)   // follows the player from the other floor
{
    if (inArea(&pPL->pos)) {
        em->pos.x = pPL->pos.x;
        em->pos.z = pPL->pos.z;
    }
}

static void spdUp(cEm3f* em, f32 v, f32 max)
{
    Em3fWork* w = WK(em);

    w->spd += v;
    if (w->spd > max) {
        w->spd = max;
    }
}

static void spdDown(cEm3f* em, f32 v, f32 min)
{
    Em3fWork* w = WK(em);

    w->spd -= v;
    if (w->spd < min) {
        w->spd = min;
    }
}

static void spdReset(cEm3f* em) { WK(em)->spd = 0.0f; }

static void spdRun(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if ((w->flags & 1) && w->dirPAbs <= 1.0471976f) {
        spdUp(em, 200.0f, 400.0f);
    } else {
        spdDown(em, 50.0f, 0.0f);
    }
}

static void spdCharge(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (((w->flags & 1) && w->dirPAbs <= 0.7853982f) || w->dodged == 1) {
        spdUp(em, 250.0f, 500.0f);
    } else {
        spdDown(em, 100.0f, 0.0f);
    }
}

static void spdMove(cEm3f* em)
{
    f32 v = WK(em)->spd;

    if (v > 0.0f) {
        em->pos.x += sinf(em->ang.y) * v;
        em->pos.z += cosf(em->ang.y) * v;
    }
}

static void atkTypeSet(cEm3f* em)   // from how far the next attack starts
{
    static const u8 tbl[4][16] = {
        { 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 1, 0 },
        { 2, 1, 0, 1, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 2 },
        { 2, 1, 0, 1, 2, 0, 1, 1, 1, 1, 0, 2, 1, 0, 1, 2 },
        { 2, 1, 1, 1, 2, 1, 2, 1, 1, 2, 1, 2, 1, 1, 1, 2 },
    };
    Em3fWork* w = WK(em);
    f32 r = w->hpRate;

    w->atkType = tbl[r < 0.25f ? 0 : r < 0.5f ? 1 : r < 0.75f ? 2 : 3][Rnd() & 15];
}

static void seReset(cEm3f* em)
{
    Em3fWork* w = WK(em);
    int i;

    for (i = 0; i < 8; i++) {
        w->seMot[i] = 0;
        w->seFrame[i] = 0.0f;
        w->seNo[i] = 0;
        w->seDone[i] = 0;
        w->seLoop[i] = 0;
        w->seKeep[i] = 0;
    }
    w->seNum = 0;
}

// Sound `no` when the motion set now reaches `frame`. loop: every turn; keep: stopped by the next routine.
static int seAdd(cEm3f* em, int no, int loop, int keep, f32 frame)
{
    Em3fWork* w = WK(em);
    int i = w->seNum;

    if (i >= 8) {
        return 0;
    }
    w->seMot[i] = em->Motion.pMot;
    w->seFrame[i] = frame;
    w->seNo[i] = no;
    w->seDone[i] = 0;
    w->seLoop[i] = loop;
    w->seKeep[i] = keep;
    w->seNum++;
    return 1;
}

static void seMove(cEm3f* em)
{
    Em3fWork* w = WK(em);
    int i;

    for (i = 0; i < w->seNum; i++) {
        f32 fr = em->Motion.Mot_frame;

        if (w->seMot[i] == 0 || w->seMot[i] != em->Motion.pMot) {
            continue;
        }
        if (w->seDone[i]) {
            if (!(w->seLoop[i] & 1) || fr > w->seFrame[i]) {
                continue;
            }
            w->seDone[i] = 0;
        }
        if (fr >= w->seFrame[i]) {
            u32 id = SndCall(8, w->seNo[i], &em->pos, em->id, 0, em);

            if (w->seKeep[i] == 1) {
                w->seId = id;
            }
            w->seDone[i] = 1;
        }
    }
}

static void eyeEff(cEm3f* em)
{
    Em3fWork* w = WK(em);

    if (++w->effCnt & 1) {
        EST(10);
    }
}

static f32 hardRate(cEm3f* em)
{
    return ((1.0f - WK(em)->hpRate) * 10.0f + (f32) pG->Game_level) * 0.5f;
}

// Opens the player's dodge between the frames given. type: which button (btnRnd), short: opens later when hard.
static void setEvade(cEm3f* em, int type, int shorter, f32 start, f32 end)
{
    Em3fWork* w = WK(em);

    switch (type) {
    case 1:
        w->btnRnd = Rnd() & 1;
        break;
    case 2:
        w->btnRnd ^= 1;
        break;
    case 4: {
        f32 r = fRand0_1();

        w->btnRnd = (w->hpRate < 0.3f && r >= 0.5f) || (w->hpRate >= 0.3f && w->hpRate < 0.7f && r >= 0.75f);
        break;
    }
    case 5:
        w->btnRnd = w->hpRate < 0.3f && fRand0_1() >= 0.75f;
        break;
    default:
        w->btnRnd = 0;
        break;
    }
    if (shorter & 1) {
        start += hardRate(em);
        if (end - start < 12.0f) {
            start = end - 12.0f;
        }
    }
    w->dodged = 0;
    w->evStart = start;
    w->evEnd = end;
}

static f32 waitFrame(cEm3f* em, f32 t)
{
    t -= hardRate(em);
    return t < 12.0f ? 12.0f : t;
}

static int evadeCk(cEm3f* em)
{
    Em3fWork* w = WK(em);
    int front = w->dirPAbs < 1.5707964f;

    if (w->dodged || w->timer < w->evStart || w->timer > w->evEnd || !plCanHit() || em->hp <= 0) {
        return 0;
    }
    switch (w->rno) {
    case 11:
        return front && w->dist < 6700.0f && w->blendDir > -200.0f && w->blendDir < 200.0f;
    case 13:
        return 1;
    case 14:
        return swingLCk(em);
    case 15:
        return swingRCk(em);
    case 16:
        return (w->flags & 1) && w->distLv < 5;
    case 20:
        return front && heightCk(em, 4) && w->dist < 2700.0f;
    case 23:
        return front && heightCk(em, 2) && w->dist < 4000.0f;
    case 34:
        return (w->flags & 0x40000000) && (w->flags & 1) && heightCk(em, 0) && w->dist < 3500.0f && w->dirPAbs < 1.134464f;
    }
    return 0;
}

static void evadeDone(cEm3f* em)
{
    Em3fWork* w = WK(em);

    w->dodged = 1;
    if (w->rno == 16) {
        w->fTimer = 10.0f;
    }
}

static void catchPos(cEm3f* em)
{
    pPL->setPos(&em->pos);
    pPL->setAng(&em->ang);
}


// The player's side: dodges and what the attacks do to her.

static const u16 se_b040[] = { 2, 0, 1, 72, 14, 1, 73 };
static const u16 se_b200[] = { 2, 1, 1, 67, 2, 1, 68 };
static const u16 se_b390[] = { 4, 8, 1, 67, 9, 1, 68, 24, 5, 13, 26, 5, 14 };
static const u16 se_b530[] = { 3, 8, 1, 67, 9, 1, 68, 27, 5, 73 };
static const u16 se_b6c8[] = { 5, 0, 1, 77, 15, 1, 16, 58, 5, 13, 60, 5, 14, 71, 5, 2 };
static const u16 se_b8c0[] = { 5, 9, 5, 5, 70, 1, 67, 71, 1, 68, 83, 5, 13, 85, 5, 14 };
static const u16 se_baa8[] = { 3, 8, 1, 9, 9, 5, 5, 56, 1, 8 };
static const u16 se_bc50[] = { 1, 62, 1, 12 };
static const u16 se_bdb0[] = { 3, 30, 1, 16, 58, 5, 13, 60, 5, 14 };
static const u16 se_bf78[] = { 1, 61, 1, 13 };
static const u16 se_c120a[] = { 1, 1, 1, 9 };
static const u16 se_c120b[] = { 1, 20, 5, 5 };

static cObjWep* plKnife;   // the knife in her hand
static u32 plCnt;

static void knifeOn(cPlayer* pl)
{
    static const Vec ofs = { 0.0f, 0.0f, 0.0f };
    static const Vec size = { 500.0f, 0.0f, 0.0f };
    cParts* p;

    if (plKnife) {
        return;
    }
    plKnife = (cObjWep*) ObjMgr.create(cObjMgr::ID_PL_WEAPON);
    if (plKnife) {
        plKnife->modelInit(PL_ARC_PTR(pl->subArc, 98), PL_ARC_PTR(pl->subArc, 97));
        plKnife->atari.off();
        plKnife->pList->pParent = pPL->getPartsPtr(10);
        plKnife->LightInfo.init2(1, 1, &ofs, &size, 1);
        plKnife->setParent(pPL);
        p = plKnife->getPartsPtr(1);
        if (p) {
            p->ang.x = -3.106686f;
            p->ang.y = -0.47123888f;
            p->ang.z = -3.1241393f;
        }
        if (pG->pl_type == 2) {
            pPL->setRightHand(11);
        }
    }
    if (pl->Wep->m_pWep) {
        pl->Wep->m_pWep->setDisp(1, 0);
        pl->Wep->m_pWep->setDisp(2, 0);
    }
    pl->Wep->setTrans(0, 0);
}

static void knifeOff(cPlayer* pl)
{
    if (plKnife) {
        if (pG->pl_type == 2) {
            pPL->setRightHand(1);
        }
        ObjMgr.destroy(plKnife);
        plKnife = 0;
    }
    if (pl->Wep->m_pWep) {
        pl->Wep->m_pWep->setDisp(1, 1);
        pl->Wep->m_pWep->setDisp(2, 1);
    }
    pl->Wep->setTrans(1, 0);
}

#define PMOT(pl, off, hokan, flags) \
    MotionSetCore(pl, &(pl)->Motion, PL_ARC_PTR((pl)->subArc, (off) / 4), 0, hokan, flags, 0)
#define PEST(pl, no) EstSet(pl, -1, 0, 0, WK((cEm3f*) (pl)->pEmCatch)->effId, no, 0, 0, pl, 0)

static void plToEm(cPlayer* pl)
{
    pl->setPos(&pl->pEmCatch->pos);
    pl->setAng(&pl->pEmCatch->ang);
}

static void plTurn(cPlayer* pl)   // faces the boss
{
    pl->ang.y += Muku(&pl->pos, &pl->pEmCatch->pos, pPL->ang.y, 3.1415927f);
}

// The dodges: a motion, then control again. kind 0 sideways (either side), 1 / 2 back, 3 jump.
static void plDodge(cPlayer* pl, int kind, const u16* se)
{
    static const u16 mot[4] = { 396, 400, 404, 408 };

    pl->subArc = pl->pEmCatch->subArc;
    pl->dmg.set(0, 30);
    switch (pl->r_no_2) {
    case 0:
        GameAddPoint(11);
        if (kind == 0) {
            PEST(pl, 38);
        }
        PEST(pl, 44);
        em3fPlSEReset();
        if (kind == 1 || (kind == 2 && WK((cEm3f*) pl->pEmCatch)->rno == 20)) {
            plTurn(pl);
        }
        PMOT(pl, mot[kind], 5, kind == 0 && !(Rnd() & 1) ? 1 : kind == 0 ? 0x41 : 1);
        pl->r_no_2++;
    case 1:
        if (MotionMove(pl, 0)) {
            EndPlDamage();
        }
        break;
    }
    em3fPlSECtrl(se);
    pl->subArc = pl->subArc2;
}

static void plem3f_b040(cPlayer* pl) { plDodge(pl, 0, se_b040); }
static void plem3f_b200(cPlayer* pl) { plDodge(pl, 1, se_b200); }
static void plem3f_b390(cPlayer* pl) { plDodge(pl, 2, se_b390); }
static void plem3f_b530(cPlayer* pl) { plDodge(pl, 3, se_b530); }

static void ev_b008(cEm3f* em)
{
    SetPlDamage(em, plem3f_b040);
    evadeDone(em);
}

static void ev_b1c8(cEm3f* em)
{
    SetPlDamage(em, plem3f_b200);
    evadeDone(em);
}

static void ev_b358(cEm3f* em)
{
    SetPlDamage(em, plem3f_b390);
    evadeDone(em);
}

static void ev_b4f8(cEm3f* em)
{
    SetPlDamage(em, plem3f_b530);
    evadeDone(em);
}

static void plem3f_Knife(cPlayer* pl)   // jumps on the boss and stabs the eye
{
    int end = 0;

    pl->subArc = pl->pEmCatch->subArc;
    pl->dmg.set(0, 30);
    switch (pl->r_no_2) {
    case 0:
        GameAddPoint(9);
        em3fPlSEReset();
        pl->atari.off();
        knifeOn(pl);
        PMOT(pl, 424, 0, 1);
        plToEm(pl);
        PEST(pl, 34);
        pl->r_no_2++;
    case 1:
        MotionMove(pl, 0);
        if (pPL->Motion.Mot_frame >= 35.0f) {
            pl->atari.on();
            pl->r_no_2++;
        }
        break;
    case 2:
        end = MotionMove(pl, 0) != 0;
        break;
    }
    if (end) {
        pl->atari.on();
        EndPlDamage();
        pl->dmg.set(0, 30);
        knifeOff(pl);
    }
    em3fPlSECtrl(se_b6c8);
    pl->subArc = pl->subArc2;
}

static void ev_b640(cEm3f* em)
{
    Vec a;

    SetPlDamage(em, plem3f_Knife);
    setNo(em, 36, 0);
    a.x = 0.0f;
    a.y = GetXZAngle(&em->pos, &pPL->pos);
    a.z = 0.0f;
    em->setAng(&a);
    evadeDone(em);
}

static int emRno(cPlayer* pl, int r1)
{
    return pl->pEmCatch->r_no_0 == 1 && pl->pEmCatch->r_no_1 == r1;
}

static void plFree(cPlayer* pl)
{
    pl->atari.on();
    EndPlDamage();
    pl->dmg.set(0, 30);
}

// Held by the boss: the same step as routine `r1` of the boss, free when the boss leaves it.
static void plHeld(cPlayer* pl, int r1, int off, int est, int knife, int timer, const u16* se)
{
    int end;

    StaFlagOn(pG, STA_PL_CATCHED);
    pl->subArc = pl->pEmCatch->subArc;
    pl->dmg.m_Timer = timer;
    if (pl->r_no_2 == 0) {
        pl->atari.off();
        if (timer == 10) {
            PlSetFace(1);
        }
        PMOT(pl, off, 0, 1);
        plToEm(pl);
        if (knife) {
            knifeOn(pl);
        }
        em3fPlSEReset();
        if (est >= 0) {
            PEST(pl, est);
        }
        pl->r_no_2 = 10;
    }
    end = MotionMove(pl, 0) != 0;
    if (emRno(pl, r1)) {
        pl->r_no_2 = pl->pEmCatch->r_no_2;
        if (r1 != 25 && r1 != 21) {
            end = 0;
        }
    } else if (r1 != 21) {
        end = 1;
    }
    if (pl->r_no_2 == 0) {
        pl->r_no_2 = 10;
    }
    if (end) {
        plFree(pl);
        if (knife) {
            knifeOff(pl);
        }
    } else if (r1 == 21 && pPL->Motion.Mot_frame >= 35.0f) {
        pl->atari.on();
    }
    em3fPlSECtrl(se);
    pl->subArc = pl->subArc2;
}

static void plem3f_StabHit(cPlayer* pl) { plHeld(pl, 21, 428, 36, 0, 10, se_b8c0); }
static void plem3f_StabDie(cPlayer* pl) { plHeld(pl, 22, 432, 37, 0, 10, se_baa8); }
static void plem3f_Catch(cPlayer* pl) { plHeld(pl, 24, 412, -1, 1, 10, se_bc50); }
static void plem3f_Free(cPlayer* pl) { plHeld(pl, 25, 416, 32, 1, 2, se_bdb0); }
static void plem3f_CatchDie(cPlayer* pl) { plHeld(pl, 26, 420, 33, 1, 2, se_bf78); }

static void plem3f_Charge(cPlayer* pl)   // thrown by the charge: down when she meets a wall
{
    void* mot = pl->pEmCatch->subArc ? PL_ARC_PTR(pl->pEmCatch->subArc, 109) : 0;
    void* mot2 = pl->pEmCatch->subArc ? PL_ARC_PTR(pl->pEmCatch->subArc, 110) : 0;

    pl->subArc = pl->pEmCatch->subArc;
    pl->dmg.m_Timer = 2;
    switch (pl->r_no_2) {
    case 0:
        PlSetFace(1);
        PMOT(pl, 436, 0, 1);
        em3fPlSEReset();
        plCnt = 1;
        pl->r_no_2++;
        break;
    case 1:
        if (MotionMove(pl, 0)) {
            pl->r_no_2++;
        } else if (plCnt) {
            plCnt--;
        } else if (pl->Wall_norm.x != 0.0f || pl->Wall_norm.y != 0.0f || pl->Wall_norm.z != 0.0f) {
            PMOT(pl, 440, 0, 1);
            em3fPlSEReset();
            VIB(7, 1);
            QuakeExec(0, 0, 5, 20.0f, 2);
            SndCall(8, 50, &pl->pos, pl->pEmCatch->id, 0, pl->pEmCatch);
            pl->r_no_2++;
        }
        break;
    case 2:
        if (MotionMove(pl, 0) && (s16) pG->pl_life > 0) {
            PMOT(pl, 444, 0, 1);
            MotionMove(pl, 0);
            pl->r_no_2++;
        }
        break;
    case 3:
        if (MotionMove(pl, 0)) {
            EndPlDamage();
        }
        break;
    }
    if (pl->Motion.pMot == mot) {
        em3fPlSECtrl(se_c120a);
    } else if (pl->Motion.pMot == mot2) {
        em3fPlSECtrl(se_c120b);
    }
    pl->subArc = pl->subArc2;
}

static void r0_init(cEm3f* em)
{
    static const Vec lightOfs = { 0.0f, 0.0f, 0.0f };
    static const Vec lightSize = { 1000.0f, 1000.0f, 0.0f };
    Em3fWork* w = WK(em);
    YARARE_INFO* h = w->hit_info;

    modelSet(em);
    w->effId = EFF_EM3F;
    EspDataLoad((u32) ARC(4), w->effId, 0);
    w->effKind = EspPullCoreKind();
    Em3fClothSet1(em, &w->cloth[0]);
    Em3fClothSet2(em, &w->cloth[1]);
    em->Motion.pAttachCam = (ATTACH_CAMERA*) MEM_ALLOC(0x98, 1, 0xD);
    em->LightInfo.init2(0, 1, &lightOfs, &lightSize, 2);
    em->setTarget(5, 0.0f, 0.0f, 0.0f);
    em->atari.init(0.0f, 0.0f, 0.0f, 450.0f, 550.0f, 550.0f, 800.0f, 1, 0x2000, 10);
    YarareInit(em, 0.0f, -100.0f, -50.0f, 300.0f, 380.0f, 1, 1);
    YarareAdd(em, &h[0], 0.0f, -40.0f, 10.0f, 150.0f, 115.0f, 5, 1);
    YarareAdd(em, &h[1], -250.0f, 0.0f, 0.0f, 130.0f, 250.0f, 6, 3);
    YarareAdd(em, &h[2], 0.0f, 0.0f, 0.0f, 130.0f, 250.0f, 12, 3);
    YarareAdd(em, &h[3], -300.0f, 0.0f, 0.0f, 130.0f, 300.0f, 9, 3);
    YarareAdd(em, &h[4], 0.0f, 0.0f, 0.0f, 130.0f, 300.0f, 15, 3);
    YarareAdd(em, &h[5], 0.0f, -100.0f, 0.0f, 200.0f, 200.0f, 20, 1);
    YarareAdd(em, &h[6], 0.0f, -100.0f, 0.0f, 200.0f, 200.0f, 24, 1);
    YarareAdd(em, &h[7], 0.0f, 0.0f, 0.0f, 200.0f, 200.0f, 21, 1);
    YarareAdd(em, &h[8], 0.0f, 0.0f, 0.0f, 200.0f, 200.0f, 25, 1);
    YarareAdd(em, &h[9], 0.0f, 0.0f, 50.0f, 110.0f, 0.0f, 35, 4);
    em->scale.x = em->scale.y = em->scale.z = 1.0f;
    em->hp = em->hp_max;
    em->l_pl = 100000000.0f;
    w->distLv = 4;
    w->routeLv = 4;
    w->rno = -1;
    w->rnoOld = -2;
    w->rnoOld2 = -3;
    w->hpRate = 1.0f;
    w->atkType = 1;
    seReset(em);
    plKnife = 0;
    setNo(em, pG->room_id == 0x51D ? 0 : 1, 0);
    r1_tbl[em->r_no_1](em);
}

void (*const r1_tbl[28])(cEm3f*) = {
    r1_00, r1_01, r1_02, r1_03, r1_04, r1_05, r1_06, r1_07, r1_08, r1_09, r1_10, r1_11, r1_12, r1_13,
    r1_14, r1_15, r1_16, r1_17, r1_18, r1_19, r1_20, r1_21, r1_22, r1_23, r1_24, r1_25, r1_26, r1_27,
};

static void (*const r2_tbl[9])(cEm3f*) = { r2_0, r2_1, r2_2, r2_3, r2_4, r2_5, r2_6, r2_7, r2_8 };

static u16 flipTbl[54] = {
    0, 1, 2, 3, 4, 11, 12, 13, 14, 15, 16, 5, 6, 7, 8, 9, 10, 17, 22, 23, 24, 25, 18, 19, 20, 21, 26, 27,
    28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53,
};

void cEm3f::move()
{
    Em3fWork* w = WK(this);
    f32 d;
    int no;

    if (r_no_0) {
        if (!dieCk(this)) {
            dmgDown(this);
            damageCk(this);
        }
    }
    w->flags &= 0xF76EE8EE;
    if (r_no_0) {
        checkPl(this);
    }
    switch (r_no_0) {
    case 0:
        r0_init(this);
        break;
    case 1:
        no = r_no_1;
        if (no == 11) {
            c1_11(this);
        } else if (no == 20) {
            c1_20(this);
        } else if (no == 23) {
            c1_23(this);
        }
        r1_tbl[r_no_1](this);
        break;
    case 2:
        w->flags |= 0x1000;
        r2_tbl[r_no_1](this);
        break;
    default:
        r3_0(this);
        break;
    }
    RotMatrix(mat, &ang);
    TransMatrix(mat, &pos);
    neckMove(this);
    waistMove(this);
    partsWorldCalc();
    d = distXZ(&pos_old, &pos);
    EmAtCheck(this);
    atari.move();
    if (w->flags & 0x10) {
        SatMgr.checkAir(this, 0x1C2810);
    } else {
        SatMgr.check(this, 0);
    }
    pXFlip = flipTbl;
    Em3fClothMove1(this, &w->cloth[0]);
    Em3fClothMove2(this, &w->cloth[1]);
    Em3fClothReset(this);
    w->stuck = distXZ(&pos, &pos_old) < d * 0.5f ? w->stuck + 1 : 0;
    if (r_no_0) {
        seMove(this);
    }
    if (w->flags & 0x20000000) {
        if (++w->blinkCnt >= 5) {
            w->blinkCnt = 0;
        }
    }
    if (w->timer < 99999.0f) {
        w->timer += 1.0f;
    }
}

static void Em3fInit(cEm* em)
{
    new (em) cEm3f();
}

extern "C" void _prolog()
{
    EmInitFunc = Em3fInit;
}

extern "C" void _epilog()
{
}

extern "C" void _unresolved()
{
}

