// em4e: Separate Ways, the guns of the ship (room 5-13), from the PS2 module em4e.rel. Id 0x4E on the PS2, 0x6E here.

#include "atari.h"
#include "light.h"
#include "dmg.h"
#include "ctrl.h"
#include "em4e.h"
#include "em10.h"
#include "emhit.h"
#include "em_set.h"
#include "em_sub.h"
#include "at_mod.h"
#include "atari_init.h"
#include "arc/core.h"
#include "esp.h"
#include "est.h"
#include "motion.h"
#include "quake.h"
#include "pad.h"
#include "pl_wep.h"
#include "snd.h"
#include "player.h"
#include "rnd.h"
#include "global.h"
#include "math_sub.h"
#include "db_log.h"
#include <dolphin/os.h>
#include "em_mod.h"

// Archive entries: gatling / cannon
#define E_BIN(t) ((t) ? 6 : 4)
#define E_TPL(t) ((t) ? 7 : 5)
#define E_EFF_GAT 10
#define E_EFF_CAN 11
#define E_WAIT(t) ((t) ? 17 : 12)
#define E_WAIT2(t) ((t) ? 18 : 13)     // at creation when `set` is 0
#define E_GAT_FIRE 15
#define E_GAT_END 16
#define E_CAN_FIRE 20

static const u8 effOwner[2] = { EFF_EM4E_GAT, EFF_EM4E_CAN };
static const f32 pitchMin[2] = { -50.0f, -80.0f };
static const f32 pitchMax[2] = { 16.0f, 22.0f };
static ATK_INFO gatAtk = { 100.0f, (PL_DM_TYPE) 8, 1000, 0, 10, 0 };
static ATK_INFO canAtk = { 250.0f, (PL_DM_TYPE) 8, 100, 0, 10, 0 };
#define NO_MOT ((void*) -1)
#define DEG(x) ((x) * 3.1415927f / 180.0f)

static void setR(cEm4e* em, u8 r0, u8 r1)
{
    em->r_no_0 = r0;
    em->r_no_1 = r1;
    em->r_no_2 = 0;
    em->r_no_3 = 0;
}

static void targetPos(cEm4e* em, Vec* out)
{
    Em4eWork* w = EM4E_WK(em);

    *out = w->snipe ? w->snipePos : pPL->pos;
}

static f32 clampPitch(cEm4e* em, f32 a)
{
    if (a > DEG(pitchMax[em->type])) {
        a = DEG(pitchMax[em->type]);
    }
    if (a < DEG(pitchMin[em->type])) {
        a = DEG(pitchMin[em->type]);
    }
    return a;
}

// Turns the gun (parts 4) and the barrel (parts 5) to the target.
static void aim(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);
    cParts* p = em->getPartsPtr(4);
    Vec t;
    Vec d;
    f32 a;

    targetPos(em, &t);
    if (w->turn) {
        p->ang.y = LIMIT_ANGLE(p->ang.y + w->turnY);
        w->turn--;
    } else {
        f32 dist;

        d.x = em->pos.x - t.x;
        d.z = em->pos.z - t.z;
        dist = SQRTF(d.x * d.x + d.z * d.z);
        if (dist < 5000.0f) {
            dist = 5000.0f;
        }
        a = Muku(&em->pos, &t, LIMIT_ANGLE(p->ang.y + em->ang.y), 1.0f / (dist * 0.0002f) * 0.019634955f);
        p->ang.y = LIMIT_ANGLE(p->ang.y + a);
    }
    if (w->snipe == 0) {
        t.y += 1400.0f;
    }
    p = em->getPartsPtr(5);
    PSVECSubtract(&t, &p->world, &d);
    a = -atan2f(d.y, SQRTF(d.x * d.x + d.z * d.z));
    p->ang.x = clampPitch(em, p->ang.x * 0.9f + a * 0.1f);
}

// The gatling's tracer: effect 53/3 flying from `pos` along `dir`.
static void tracer(Vec* pos, Vec* dir)
{
    cEsp* esp;
    Vec d = *dir;

    if (EspEstSetSelect(EFF_EM4E_GAT, 3, 0, &esp, 0) == 0) {
        return;
    }
    esp->m_Pos = *pos;
    if (d.x != 0.0f || d.y != 0.0f || d.z != 0.0f) {
        PSVECNormalize(&d, &d);
    }
    PSVECScale(&d, &esp->m_Speed, 3000.0f);
    if (StaFlagChk(pG, STA_ESP_COMPULSION_NOSUSPEND)) {
        esp->info.Core_flg |= 1;
    }
    esp->m_Flg |= 0x40;
}

static void muzzle(cEm4e* em, Vec* from, Vec* to)
{
    cParts* p = em->getPartsPtr(5);

    from->x = 0.0f;
    from->y = 375.0f;
    from->z = 5000.0f;
    PSMTXMultVec(p->mat, from, from);
    PSMTXMultVec(p->mat, to, to);
}

// One shot of the gatling.
static void gatlingShot(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);
    Vec from;
    Vec to;
    Vec cross;
    Vec norm;
    u32 attr;
    YARARE_INFO* hit;

    if (em->type == 0) {
        EstSet(em, -1, 0, 0, EFF_EM4E_GAT, 0, 1, 0, 0, 0);
    }
    SndCall(6, w->atkSe, &em->pos, 0, 0, 0);
    to.x = fRand1_1() * 1000.0f;
    to.y = fRand1_1() * 1000.0f;
    to.z = 50000.0f;
    muzzle(em, &from, &to);
    PlWepHitCheck2(0, &from, &to, 12, 3, 6000.0f);
    hit = EmAtkLineHitCk(&from, &to, &cross, &norm, &attr);
    if (hit == 0) {
        Vec ang;
        Vec d;

        ang.x = -atan2f(norm.y, SQRTF(norm.x * norm.x + norm.z * norm.z));
        ang.y = atan2f(norm.x, norm.z);
        ang.z = 0.0f;
        PSVECScale(&norm, &d, 30.0f);
        PSVECAdd(&cross, &d, &cross);
        EstSet(0, -1, &cross, &ang, EFF_EM4E_GAT, 1, 0, 0, 0, 0);
        PSVECSubtract(&cross, &from, &d);
        tracer(&from, &d);
        SndCall(6, 10, &cross, 0, 0, 0);
    } else {
        Vec t;

        targetPos(em, &t);
        VibSetData((VibDataTbl*) CORE_ARC(CORE_VIBRATION), 7, 1);
        SndCall(6, 21, &t, 0, 0, 0);
        QuakeExec(0, 0, 5, 22.0f, 2);
        EmPlBloodSet2(em, &em->pos, 1, EFF_EM4E_GAT, 2);
        EmAtkSetDamagePL(hit, &gatAtk, &from, &to);
    }
}

// The cannon lets a ball go.
static void cannonShot(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);
    Vec from;
    Vec to;
    Vec spd;
    f32 x;
    f32 len;

    EstSet(em, -1, 0, 0, EFF_EM4E_CAN, 0, 0, 0, em, 0);
    SndCall(6, 4, &em->pos, 0, 0, 0);
    x = fRand1_1() * 1000.0f + 2000.0f;
    if (Rnd() & 1) {
        x = -x;
    }
    to.x = x;
    to.y = -fRand1_1() * 3000.0f - 2000.0f;
    to.z = 50000.0f;
    muzzle(em, &from, &to);
    w->bomb = SetObj08(em, CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &from, &em->getPartsPtr(5)->ang, 0xC0000000,
                       &canAtk);
    if (w->bomb == 0) {
        return;
    }
    PSVECSubtract(&to, &from, &spd);
    len = SQRTF(spd.x * spd.x + spd.y * spd.y + spd.z * spd.z);
    PSVECScale(&spd, &spd, 1000.0f / len);
    SetObj08Spd(w->bomb, &spd, 0.0f, 100.0f, 300);
    w->bombPos = w->bomb->pos;
    w->bombSe = RoomSeCall(26, &w->bomb->pos, 0, 0, w->bomb);
    EstSet(w->bomb, -1, 0, 0, EFF_EM4E_CAN, 7, 0, 0, w->bomb, 0);
}

int cEm4e::isSnipe()
{
    return EM4E_WK(this)->snipe;
}

// Follows the ball; it bursts where it vanished.
void cEm4e::CannonBomb()
{
    Em4eWork* w = EM4E_WK(this);
    Vec p;

    if (w->bombOn == 0) {
        return;
    }
    if (w->bomb && w->bomb->isAlive() && w->bomb->id == 8) {
        w->bombPos = w->bomb->pos;
        return;
    }
    w->bombOn = 0;
    if (w->bomb == 0) {
        return;
    }
    EffectEspgenDelete(0, 0, w->bomb);
    EstSet(0, -1, &w->bombPos, 0, EFF_EM4E_CAN, 1, 0, 0, 0, 0);
    SndStop(w->bombSe, 0);
    SndCall(6, 5, &w->bombPos, 0, 0, 0);
    StaFlagOn(pG, STA_PL_FIRE);
    p = w->bombPos;
    p.y += 800.0f;
    PlWepHitCheck2(0, &p, &p, 18, 3, 5000.0f);
    StaFlagOn(pG, STA_SE_BURST);
    pG->SeInfo.pos = w->bombPos;
    pG->SeInfo.type = 1;
    w->bomb = 0;
}

static void dmCk(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);
    int near = 0;
    int val = 0;
    int wep;

    if (em->r_no_0 == 3 || em->dmg.m_Flag == 0) {
        return;
    }
    em->dmg.m_Flag = 0;
    wep = em->dmg.m_Wep;
    if (em->dmg.m_pDamageYarare->len < 36000000.0f) {
        near = 1;
    }
    em->dmg.m_Timer = wep == 16 ? 17 : 1;
    if (wep <= 0x30) {
        val = GetWepDmVal(em, wep, near);
    }
    if (wep == 15) {
        val /= 10;
    }
    if (wep == 13) {
        val *= 10;
    }
    LifeDownSet(em, val, 0);
    EmDmBloodSet2(em, effOwner[em->type], 5, 0, 0, 0);
    if (wep == 15) {
        RoomSeCall(29, &em->pos, 0, 0, 0);
    }
    if (em->hp <= 0) {
        if (em->flag & 0x10) {
            em->flag &= ~1;
            setR(em, 1, 0);
        } else {
            EffectEspgenDelete(0, 0, em);
            setR(em, 3, 0);
            EmSetDie(em);
        }
    } else if (em->hp < w->hpMax / 2) {
        EstSet(em, -1, 0, 0, effOwner[em->type], 6, 0, 0, em, 0);
        w->hpMax = 0;
    }
}

static void r1_Wait(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);

    switch (em->r_no_2) {
    case 0:
        if (!(em->flag & 1)) {
            break;
        }
        w->motSeDone = 1;
        MotionSetCore(em, &em->Motion, ARC(E_WAIT(em->type)), 0, 0, 5, 0);
        em->r_no_2++;
        if (w->delaySet) {
            em->r_no_3 = 0;
            w->delaySet = 0;
        } else {
            em->r_no_3 = w->waitTime;
        }
    case 1:
        if (em->r_no_3 == 0) {
            setR(em, 1, 1);
        } else {
            aim(em);
            em->r_no_3--;
        }
        break;
    default:
        em->r_no_2 = 0;
        break;
    }
    MotionMove(em, 0);
    PosToPos(&em->pos, &w->setPos, &em->pos, 0.01f);
}

static void r1_Atk(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);

    switch (em->r_no_2) {
    case 0:
        if (em->type == 1 && w->bomb) {
            MotionSetCore(em, &em->Motion, ARC(17), 0, 0, 5, 0);
            MotionMove(em, 0);
            return;
        }
        em->r_no_2++;
        em->r_no_3 = 32;
        if (em->type == 0) {
            MotionSetCore(em, &em->Motion, ARC(E_GAT_FIRE), 0, 0, 5, 0);
            if (w->seOn == 0) {
                w->seOn = 1;
                w->seId = SndCall(6, 36, &em->pos, 0, 0, 0);
            }
        } else {
            int len;

            MotionSetCore(em, &em->Motion, ARC(17), 0, 0, 1, 0);
            len = ((MotionData*) ARC(E_CAN_FIRE))->maxFrame & 0x3FFF;
            em->r_no_3 = w->fireTime < len ? 0 : w->fireTime - len;
            em->r_no_3 += 8 + (Rnd() & 0xF);
        }
    case 1:
        aim(em);
        if (em->r_no_3 != 0) {
            em->r_no_3--;
            MotionMove(em, 0);
            break;
        }
        if (em->type == 0) {
            em->r_no_2++;
            em->r_no_3 = w->fireTime - 32 - (((MotionData*) ARC(E_GAT_END))->maxFrame & 0xFF);
            w->cnt = 0;
        } else {
            em->r_no_2 += 2;
            MotionSetCore(em, &em->Motion, ARC(E_CAN_FIRE), 0, 0, 1, 0);
            cannonShot(em);
            w->bombOn = 1;
        }
        break;
    case 2:
        aim(em);
        if (w->cnt == 2) {
            gatlingShot(em);
            w->cnt = 0;
        } else {
            w->cnt++;
        }
        if (em->r_no_3 != 0) {
            em->r_no_3--;
            MotionMove(em, 0);
        } else if (em->type == 0) {
            MotionSetCore(em, &em->Motion, ARC(E_GAT_END), 0, 0, 1, 0);
            em->r_no_2++;
        }
        break;
    case 3:
        if (MotionMove(em, 0)) {
            setR(em, 1, 0);
            if (em->type == 0) {
                SndStop(w->seId, 0);
                w->seOn = 0;
            }
        }
        break;
    }
}

// A motion of the room's events.
static void r1_Motion(cEm4e* em)
{
    static const u16 se[2] = { 8, 6 };
    Em4eWork* w = EM4E_WK(em);

    if (w->mot == NO_MOT) {
        setR(em, 1, 0);
        return;
    }
    if (em->r_no_2 == 0) {
        MotionSetCore(em, &em->Motion, w->mot, 0, 0, 17, 0);
        em->r_no_2++;
        if (w->motSeDone == 0) {
            if (!(em->flag & 1)) {
                w->motSe = 1;
            }
            w->motSeId = SndCall(6, se[em->set & 1], &em->pos, 0, 0, 0);
            w->motSeDone = 1;
        }
    }
    if (w->motSe == 1 && (em->flag & 1)) {
        SndStop(w->motSeId, 0);
        w->motSe = 0;
    }
    if (MotionMove(em, 0)) {
        setR(em, 1, 0);
        SndCall(6, 7, &em->pos, 0, 0, 0);
    }
}

static void r0_Init(cEm4e* em)
{
    static const Vec ofs = { 0.0f, 0.0f, 0.0f };
    static const Vec size = { 3000.0f, 3000.0f, 3000.0f };
    Em4eWork* w = EM4E_WK(em);

    if (em->modelInit(ARC(E_BIN(em->type)), ARC(E_TPL(em->type))) == 0) {
        pLog->err(0, 0, "em4e() ModelInit failed.");
        em->r_no_0 = 0xFF;
        return;
    }
    if (em->set == 1) {   // no gunner
        Vec zero = { 0.0f, 0.0f, 0.0f };

        em->getPartsPtr(1)->scale = zero;
        em->getPartsPtr(2)->scale = zero;
        if (em->type == 0) {
            em->getPartsPtr(8)->scale = zero;
        }
    }
    em->LightInfo.init2(0, 1, &ofs, &size, 4);
    em->atari.init(0.0f, 1000.0f, 0.0f, 600.0f, 600.0f, 600.0f, 1000.0f, 0, 0x2000, 10);
    em->atari.setPriority(3);
    em->atari.offSca();
    if (em->type == 0) {
        YarareInitCube(em, 0.0f, 0.0f, 0.0f, 1200.0f, 1700.0f, 1300.0f, 5, 1);
        YarareAddCube(em, &w->hit[0], 0.0f, 0.0f, 0.0f, 1200.0f, 2400.0f, 900.0f, 5, 1);
        YarareAddCube(em, &w->hit[1], 0.0f, -400.0f, 600.0f, 600.0f, 2600.0f, 600.0f, 6, 1);
    } else {
        YarareInitCube(em, 0.0f, 0.0f, 0.0f, 1100.0f, 1000.0f, 1600.0f, 5, 1);
        YarareAddCube(em, &w->hit[0], 0.0f, 0.0f, -200.0f, 800.0f, 2600.0f, 1300.0f, 5, 1);
    }
    EspDataLoad(ARC(E_EFF_GAT), EFF_EM4E_GAT, 0);
    EspDataLoad(ARC(E_EFF_CAN), EFF_EM4E_CAN, 0);
    w->seId = 0;
    w->setPos = em->pos;
    em->setStatus(5);
    setR(em, 1, 0);
    MotionSetCore(em, &em->Motion, em->set == 1 ? ARC(E_WAIT(em->type)) : ARC(E_WAIT2(em->type)), 0, 0, 5, 0);
    MotionMove(em, 0);
    w->hpMax = em->hp;
    w->mot = NO_MOT;
    w->fireTime = 150;
    w->waitTime = 150;
    w->atkSe = 9;
    r1_Wait(em);
}

static void r0_Die(cEm4e* em)
{
    Em4eWork* w = EM4E_WK(em);

    if (em->r_no_2 == 0) {
        EstSet(0, -1, &em->pos, &em->ang, effOwner[em->type], 4, 0, 0, 0, 0);
        SndStop(w->seId, 0);
        SndCall(6, 19, &em->pos, 0, 0, 0);
        em->be_flag &= ~2;
        em->atari.off();
        em->r_no_2++;
    }
}

void cEm4e::move()
{
    Em4eWork* w = EM4E_WK(this);

    if (r_no_0 == 0) {
        flag = 0;
        r0_Init(this);
        return;
    }
    if (r_no_0 == 0xFF) {
        return;
    }
    if (type == 1) {
        CannonBomb();
    }
    if (flag & 1) {
        dmCk(this);
    }
    if (hp <= 0 && !(flag & 0x10)) {
        r0_Die(this);
        return;
    }
    if ((flag & 0x20) && type == 0) {
        aim(this);
        if (w->cnt == 2) {
            gatlingShot(this);
            w->cnt = 0;
        } else {
            w->cnt++;
        }
        MotionMove(this, 0);
        return;
    }
    switch (r_no_1) {
    case 0:
        r1_Wait(this);
        break;
    case 1:
        r1_Atk(this);
        break;
    case 2:
        r1_Motion(this);
        break;
    }
    atari.move();
}

void cEm4e::setBreak()
{
    if (r_no_0 == 3) {
        return;
    }
    hp = 0;
    EmSetDie(this);
    setR(this, 3, 0);
}

void cEm4e::setMotionNo(void* mot)
{
    if (r_no_0 == 3) {
        return;
    }
    EM4E_WK(this)->mot = mot;
    if (mot != NO_MOT) {
        setR(this, 1, 2);
    }
}

void cEm4e::setDelay(int fire, int wait)
{
    Em4eWork* w = EM4E_WK(this);

    w->fireTime = fire;
    w->waitTime = wait;
    w->delaySet = 1;
    r_no_3 = 0;
}

// The gatling fires without a pause until SniperModeEnd.
void cEm4e::SniperModeStart(Vec*)
{
    Em4eWork* w = EM4E_WK(this);
    cEm4e* em = this;

    if (hp == 0 || (flag & 0x20)) {
        return;
    }
    flag |= 0x20;
    if (type == 0) {
        MotionSetCore(this, &Motion, ARC(E_GAT_FIRE), 0, 0, 5, 0);
    } else {
        MotionSetCore(this, &Motion, ARC(17), 0, 0, 1, 0);
    }
    if (w->seOn == 0) {
        w->seOn = 1;
        w->seId = SndCall(6, 36, &pos, 0, 0, 0);
    }
    w->cnt = 0;
}

void cEm4e::SniperModeEnd()
{
    Em4eWork* w = EM4E_WK(this);

    if (hp == 0) {
        return;
    }
    flag &= ~0x20;
    SndStop(w->seId, 0);
    w->seOn = 0;
    setR(this, 1, 0);
}

// Points the gun at `p` at once.
void cEm4e::setTurnRound(Vec* p)
{
    cParts* q = getPartsPtr(4);
    Vec d;

    q->ang.y = LIMIT_ANGLE(q->ang.y + Muku(&pos, p, LIMIT_ANGLE(q->ang.y + ang.y), 3.1415927f));
    q = getPartsPtr(5);
    PSVECSubtract(p, &q->world, &d);
    q->ang.x = clampPitch(this, -atan2f(d.y, SQRTF(d.x * d.x + d.z * d.z)));
}

// Target: `p`, 0 = the player; `frames` 0 = turns at once.
void cEm4e::SetSnipePos(Vec* p, int frames)
{
    Em4eWork* w = EM4E_WK(this);

    if (hp == 0) {
        return;
    }
    if (p) {
        w->snipe = 1;
        w->snipePos = *p;
    } else {
        w->snipe = 0;
        w->snipePos = pPL->pos;
    }
    if (frames == 0) {
        setTurnRound(&w->snipePos);
    } else {
        cParts* q = getPartsPtr(4);

        w->turn = frames;
        w->turnY = Muku(&pos, &w->snipePos, LIMIT_ANGLE(q->ang.y + ang.y), 3.1415927f) / (f32) frames;
    }
}

void cEm4e::setGatlingSound(int on)
{
    if (type == 0) {
        EM4E_WK(this)->atkSe = on ? 13 : 9;
    }
}

static void Em4eInit(cEm* em)
{
    new (em) cEm4e();
}

extern "C" void _prolog()
{
    OSReport("em4e prolog Ok\n");
    EmInitFunc = Em4eInit;
}

extern "C" void _epilog()
{
}

extern "C" void _unresolved()
{
}
