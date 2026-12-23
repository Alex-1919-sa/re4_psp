#include "types.h"
#include "main_mem.h"
#include "st_room.h"
#include "atari.h"
#include "light.h"
#include "flag_rsf.h"
#include "global.h"
#include "room_data.h"
#include "game.h"
#include "sce.h"
#include "sce_sys.h"
#include "sce_at.h"
#include "scroll.h"
#include "obj.h"
#include "obj01.h"
#include "obj13.h"
#include "em.h"
#include "em_set.h"
#include "em_wrap.h"
#include "emdoor.h"
#include "emhit.h"
#include "emitem.h"
#include "emobj.h"
#include "emwindow.h"
#include "etc_model.h"
#include "event.h"
#include "esp.h"
#include "est.h"
#include "math_sub.h"
#include "cam_ctrl.h"
#include "area.h"
#include "fade.h"
#include "id_sys.h"
#include "item.h"
#include "mes.h"
#include "motion.h"
#include "player.h"
#include "pl_wep.h"
#include "rnd.h"
#include "read.h"
#include "route_ck.h"
#include "snd.h"
#include "sofdec.h"
#include "sscrn.h"
#include "wep_mod.h"
#include "eye_of_ada.h"
#include "st5_sub.h"

#include "st5_obj.h"
#include "em4e.h"
#include "obj02.h"
#include "cockpit.h"
#include "act_btn.h"
#include "embox.h"
#include "main.h"
#include "pad.h"

// Room 5-13 (Separate Ways, PS2 only): the ship and its guns, chapter 4. From the PS2 module st5_0.rel (0x22E20 ..
// 0x2BE30); the static names are ours. Wraps 0..58 = Ganados (list 93 ..), 59..66 = the ship's guns (cEm4e), 67 = the
// merchant once the ship is gone. Room save flags: 2 item box, 3 first gun fight on, 4 second one, 5 the ship blew up,
// 6 the last gun is down, 7 battery 0 broken, 8 battery 0 used, 9 / 10 their levers put in, 11 the gondolas run,
// 12 autosave, 13 battery 1 used, 14 after the explosion, 15..20 number of enemies that came to battery 0.

enum { NUM_WRAP = 68, W_GUN = 59, W_LAST = 66, W_MERCHANT = 67 };

struct R513Work {
    cEmWrap em[NUM_WRAP];
    cObjGon* gon[4];
    cObjBattery* batt[2];
    cSat* sat[4];
    cSat* eat[9];
    u8 kind;             // effect kind of the shown lever
    u8 lastGun;          // wrap of the last of the first three guns
    void* tExpl;
    void* tAim1;
    void* tAim2;
    void* tWatch2;
    void* tRumble;
    int aim;             // where the player stands (which targets the guns have)
    u32 str;
    u32 se;
    Vec plPos;
    int frame;
    int come[2];         // enemies that came to the batteries
};
static R513Work* WK;

static const u8 gun3[3] = { 61, 62, 64 };
static const u8 gun5[5] = { 59, 60, 63, 65, 66 };

#define RF0 pG->Room_flg[0]
#define NOSUS(m, on) (m)->setNoSuspend(on)
#define KEY_BACK 0x40000000ULL

static void r513_explosion();
static void r513_watch3();
static void r513_watch5();
static void r513_gondolaStart();
static void r513_alarm();
static void r513_aimTask1();
static void r513_aimTask2();
static void r513_battery0();
static void r513_battery1();

static cEm4e* gunPtr(int no)
{
    return (cEm4e*) WK->em[no].getPtr();
}

static void satOnOff(cSat* s, int on)
{
    if (s) {
        if (on) {
            s->setEnable();
        } else {
            s->setDisable();
        }
    }
}

static void killTask(void** t)
{
    if (*t) {
        SceKill((SCE_TASK*) *t);
        *t = 0;
    }
}

static void waitCut()
{
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
}

static void delEff(int core, int kind)
{
    EffectEspDelete(core, kind, 0, 0);
    EffectEspgenDelete(core, kind, 0);
    EffectEfmDelete(core, kind, 0);
}

static void plSet(f32 x, f32 y, f32 z, f32 a)
{
    Vec p = { x, y, z };
    Vec r = { 0.0f, a, 0.0f };

    pPL->setPos(&p);
    pPL->setAng(&r);
}

// ---- collision pieces ---------------------------------------------------------------------------------------------

static void satInit()
{
    static const u8 eatType[9] = { 2, 3, 4, 5, 6, 1, 7, 8, 9 };
    static const u8 eatOn[9] = { 0, 0, 1, 1, 0, 1, 0, 0, 1 };
    Vec zero = { 0.0f, 0.0f, 0.0f };
    int i;

    for (i = 0; i < 4; i++) {
        WK->sat[i] = SatMgr.create(RARC(5), 0, &zero, &zero, 9 + i);
        satOnOff(WK->sat[i], 1);
    }
    for (i = 0; i < 9; i++) {
        WK->eat[i] = EatMgr.create(RARC(18), 0, &zero, &zero, eatType[i]);
        satOnOff(WK->eat[i], eatOn[i]);
    }
}

// The guns' shells of the first three / of the other five.
static void eatGun3()
{
    static const u8 e[3] = { 3, 2, 5 };
    int i;

    for (i = 0; i < 3; i++) {
        cEm* em = WK->em[gun3[i]].getPtr();

        if (em && em->hp > 0) {
            satOnOff(WK->eat[e[i]], 1);
        }
    }
}

static void eatGun5()
{
    static const u8 e[5] = { 1, 0, 4, 6, 7 };
    int i;

    for (i = 0; i < 5; i++) {
        cEm* em = WK->em[gun5[i]].getPtr();

        if (em && em->hp > 0) {
            satOnOff(WK->eat[e[i]], 1);
        }
    }
}

static void eatOff8()
{
    int i;

    for (i = 0; i < 8; i++) {
        satOnOff(WK->eat[i], 0);
    }
}

// ---- guns, batteries, gondolas ------------------------------------------------------------------------------------

static void gunInit()
{
    static const u8 list[8] = { 23, 25, 26, 27, 28, 29, 30, 31 };
    int n = 0;
    int i;

    for (i = 0; i < 8; i++) {
        cEm4e* em;

        WK->em[W_GUN + i].setEm(list[i], -1, 0, 1, 1);
        em = gunPtr(W_GUN + i);
        if (em && em->type == 0) {
            if (n & 1) {   // the second, the fourth ..
                em->setGatlingSound(1);
            }
            n++;
        }
    }
    for (i = 0; i < 5; i++) {
        WK->em[gun5[i]].setTrans(0);
    }
}

static void gun3On()
{
    int i;

    for (i = 0; i < 3; i++) {
        cEm* em = WK->em[gun3[i]].getPtr();

        if (em) {
            em->flag |= 1;
            em->setNoSuspend(0);
        }
    }
}

static void batteryInit()
{
    static Vec pos[2] = { { -14618.0f, -4176.0f, -13778.0f }, { 12931.0f, 2024.0f, 1088.0f } };
    static Vec ang[2] = { { 0.0f, 2.3561945f, 0.0f }, { 0.0f, 3.1415927f, 0.0f } };
    int i;

    for (i = 0; i < 2; i++) {
        WK->batt[i] = i == 0 ? SetObjBattery(RARC(51), RARC(52), &pos[0], &ang[0], 0)
                             : SetObjBattery(RARC(49), RARC(50), &pos[1], &ang[1], 1);
        if (WK->batt[i]) {
            WK->batt[i]->setMove(0);
            WK->batt[i]->setTrans(0);
        }
    }
    SmdSetTrans(167, 0);
    SmdSetTrans(168, 0);
}

static void gondolaInit(int run)
{
    Vec zero = { 0.0f, 0.0f, 0.0f };
    cObj* o;
    int i;

    for (i = 0; i < 4; i++) {
        cObjGon* g = SetObjGon(RARC(31), RARC(32), &zero, &zero, i);

        WK->gon[i] = g;
        if (g) {
            g->setNoClip(1);
            g->setNoSuspend(1);
            MotionSetCore(g, &g->Motion, RARC(36), 0, 0, 4, (u16) (i * 250));
            GON_WK(g)->run = run ? 1 : 0;
        }
    }
    if ((o = SmdGetObjPtr(64)) != 0 && o->pModelInfo) {
        o->pModelInfo->flagsDC = 0;
    }
    if ((o = SmdGetObjPtr(65)) != 0) {
        o->type = 0;
    }
    if ((o = SmdGetObjPtr(66)) != 0) {
        o->type = 0;
    }
}

// The wire turns: the rope's texture and the two wheels.
static void gondolaRun()
{
    cObj* o;
    int i;

    SeAtSetOnOff(0, 1);
    SeAtSetOnOff(1, 1);
    SeAtSetOnOff(2, 1);
    for (i = 0; i < 4; i++) {
        if (WK->gon[i]) {
            WK->gon[i]->Motion.Mot_attr &= ~8;
            WK->gon[i]->Motion.Mot_attr &= ~2;
        }
    }
    if ((o = SmdGetObjPtr(64)) != 0 && o->pModelInfo) {
        o->pModelInfo->flagsDC = 1;
    }
    for (i = 65; i <= 66; i++) {
        if ((o = SmdGetObjPtr(i)) != 0) {
            cObjScr* s = (cObjScr*) o;

            o->setMove(1);
            o->type = 1;
            *(f32*) &s->free[0] = 0.01f;
            s->free[0x10] = 1;
        }
    }
}

// Getting on / off is possible while they run.
static void gondolaAreas()
{
    static const u8 at[3] = { 0, 1, 17 };
    int run = RsfCheck(G_ROOM_ID, 11) != 0;
    int i;

    for (i = 0; i < 3; i++) {
        SceAtSetEnable(at[i], run);
        if (run) {
            SceAtPtr(at[i])->act_type = StaFlagChk(pG, STA_RIDE_GONDOLA) ? ACT_GET_OFF : ACT_RIDE;
        }
    }
}

// Area `no` (0 .. 2): Ada swings to the nearest gondola / to the platform with the hook.
static void r513_gondola(int no)
{
    static const u8 motPl[2][3] = { { 40, 41, 42 }, { 43, 44, 45 } };
    static const u8 motWire[2][3] = { { 33, 34, 35 }, { 37, 38, 39 } };
    static const Vec posTbl[2][3] = {
        { { 12200.0f, -13000.0f, -21600.0f }, { 12200.0f, -5600.0f, -5050.0f }, { 12200.0f, -11000.0f, -5400.0f } },
        { { 12200.0f, -11000.0f, -5400.0f }, { 12200.0f, -13000.0f, -21600.0f }, { 12200.0f, -5600.0f, -5050.0f } },
    };
    static const f32 angTbl[2][3] = { { -3.14f, 0.0f, -3.14f }, { 0.0f, -2.29f, 0.0f } };
    int ride = StaFlagChk(pG, STA_RIDE_GONDOLA) != 0;
    int best = 4;
    f32 dist = 1.0e12f;
    Vec pos = { 0.0f, 0.0f, 0.0f };   // the motions are in world coordinates
    Vec ang = { 0.0f, 0.0f, 0.0f };
    Vec to;
    cObj* wire;
    int i;

    SceEventStart(0);
    for (i = 0; i < 4; i++) {
        if (WK->gon[i]) {
            NOSUS(WK->gon[i], 0);
        }
    }
    pPL->be_flag &= ~0x00100000;
    if (ride == 0) {
        for (i = 0; i < 4; i++) {
            if (WK->gon[i]) {
                f32 d = GetDistance(&pPL->pos, &WK->gon[i]->getPartsPtr(1)->world);

                if (d <= dist) {
                    dist = d;
                    best = i;
                }
            }
        }
    }
    wire = SetObjSmd(RARC(31), RARC(32), &pos, &ang, 16, 1);
    if (wire) {
        wire->setNoClip(1);
        wire->setNoSuspend(1);
        MotionSetCore(wire, &wire->Motion, RARC(motWire[ride][no]), 0, 0, 1, 0);
    }
    pPL->beginEvent(0);
    pPL->atari.offSca();
    pPL->setNoSuspend(1);
    pPL->setPos(&pos);
    pPL->setAng(&ang);
    MotionSetCore(pPL, &pPL->Motion, RARC(motPl[ride][no]), 0, 0, 513, 0);
    while (MotionGetState(pPL) == 0) {
        SceSleep(1);
    }
    if (wire) {
        ObjMgr.destroy(wire);
    }
    to = posTbl[ride][no];
    if (ride == 0) {
        if (best != 4) {
            to = WK->gon[best]->getPartsPtr(1)->world;
            pPL->setPos(&to);
        }
    } else {
        pPL->setPos(&to);
    }
    ang.y = angTbl[ride][no];
    if (RsfCheck(G_ROOM_ID, 6) && ride == 1 && no == 1) {
        ang.y = -2.8f;
    }
    pPL->setAng(&ang);
    MotionClear(pPL, 0);
    pPL->move();
    pPL->atari.m_flag |= 0x100;
    for (i = 0; i < 4; i++) {
        if (WK->gon[i]) {
            NOSUS(WK->gon[i], 1);
        }
    }
    SceEventEnd(0);
    SceExit();
}

// ---- Ganados ------------------------------------------------------------------------------------------------------

// Straight from the list entry: it comes again even when it was already out or died (the batteries need 50 men).
static void come(int wrap, int list, int mode)
{
    cEm* em = EmSetEvent(&pG->Em_list[list]);

    if (em == errEm) {
        return;
    }
    em->emset_no = list;
    WK->em[wrap].setPtr(em, 1);
    WK->em[wrap].setFlag(1);
    if (mode == 0) {
        return;
    }
    if (mode == 16) {
        WK->em[wrap].setFindPL();
    } else {
        WK->em[wrap].setGoto(&pPL->pos, mode);
    }
}

#define DEL(keep) EmFarDelete(keep, NUM_WRAP, 0, WK->em)

static void r513_first()
{
    SceSleep(1);
    come(0, 93, 16);
    come(1, 94, 8);
    come(3, 96, 16);
    SceDestroyEm(16, 32);
    SceExit();
}

static void r513_at9()
{
    DEL(6);
    SceSleep(1);
    SceExit();
}

// wrap, list, mode triples with a frame between two
static void comeList(const u8* t, int num)
{
    int i;

    for (i = 0; i < num; i++, t += 3) {
        if (i) {
            SceSleep(1);
        }
        come(t[0], t[1], t[2]);
    }
}

static void r513_at10()
{
    static const u8 a[] = { 40, 133, 16, 41, 133, 16 };
    static const u8 b[] = { 11, 104, 15, 12, 105, 15, 13, 106, 15, 16, 109, 16, 29, 122, 16 };

    if (RsfCheck(G_ROOM_ID, 6)) {
        DEL(6);
        comeList(a, 2);
    } else {
        DEL(3);
        comeList(b, 5);
    }
    SceExit();
}

static void r513_at11()
{
    static const u8 a[] = { 25, 118, 16, 45, 138, 16, 46, 139, 16, 47, 140, 16 };
    static const u8 b[] = { 15, 108, 16, 17, 110, 16, 19, 112, 16 };

    if (RsfCheck(G_ROOM_ID, 6)) {
        DEL(4);
        comeList(a, 4);
    } else {
        DEL(3);
        comeList(b, 3);
    }
    SceExit();
}

static void r513_at15()
{
    DEL(7);
    come(38, 131, 15);
    SceExit();
}

static void r513_at12()
{
    static const u8 a[] = { 22, 115, 15, 23, 116, 8 };

    DEL(6);
    comeList(a, 2);
    SceExit();
}

static void r513_at13()
{
    static const u8 a[] = { 32, 125, 16, 33, 126, 16, 34, 127, 16, 35, 128, 16 };

    if (RsfCheck(G_ROOM_ID, 6) == 0) {
        SceExit();
    }
    DEL(4);
    comeList(a, 4);
    SceExit();
}

static void r513_at14()
{
    static const u8 a[] = { 30, 123, 16, 31, 124, 16 };

    DEL(6);
    comeList(a, 2);
    SceExit();
}

// Nobody may stand where the battery is: destroys the Ganados near the player (`len` = squared distance) but for the
// big ones.
static void nearDelete(f32 len)
{
    int i;

    for (i = 0; i < NUM_WRAP; i++) {
        cEm* em;

        if (WK->em[i].isActive() != 1 || (em = WK->em[i].getPtr()) == 0 || em->id == 0x6B || em->id == 0x6E) {
            continue;
        }
        switch (em->type) {
        case 2:
        case 5:
        case 6:
        case 10:
        case 13:
        case 22:
            continue;
        }
        if (em->flag & 0x10000000) {
            continue;
        }
        if (GetDistance(&em->pos, &pPL->pos) < len) {
            WK->em[i].destroy();
        }
    }
}

// Two men more come to the battery in use while fewer than 4 are there, 50 in all.
static void countSave(int n)
{
    int i;

    for (i = 0; i < 6; i++, n >>= 1) {
        if (n & 1) {
            RsfSet(G_ROOM_ID, 15 + i);
        } else {
            RsfClear(G_ROOM_ID, 15 + i);
        }
    }
}

static int countLoad()
{
    int n = 0;
    int i;

    for (i = 0; i < 6; i++) {
        if (RsfCheck(G_ROOM_ID, 15 + i)) {
            n |= 1 << i;
        }
    }
    return n;
}

static void comeMore(int b)
{
    static const u8 wrap[2][4] = { { 51, 52, 53, 58 }, { 54, 55, 56, 57 } };
    static const u8 list[2][4] = { { 144, 145, 146, 151 }, { 147, 148, 149, 150 } };
    static Vec to[2][4] = {
        { { 1600.0f, -5000.0f, -23540.0f }, { 4995.0f, -5000.0f, -24325.0f }, { 8300.0f, -5000.0f, -24890.0f },
          { -6050.0f, -8000.0f, -28320.0f } },
        { { 1600.0f, -5000.0f, -23540.0f }, { 3850.0f, -5000.0f, -29700.0f }, { -9115.0f, -8000.0f, -32545.0f },
          { -9675.0f, -13000.0f, -25250.0f } },
    };
    static int next[2];
    int n = 0;
    int done = 0;
    int i;

    if (WK->come[b] >= 50) {
        return;
    }
    if (b == 0) {
        n = SceCountEmAlive(16, 32);
    } else {
        for (i = 0; i < 4; i++) {
            if (WK->em[wrap[1][i]].isActive()) {
                n++;
            }
        }
    }
    if (n >= 4) {
        return;
    }
    for (i = 0; i < 4; i++) {
        int k = next[b];
        int w = wrap[b][k];

        if (WK->em[w].isAlive() == 0) {
            come(w, list[b][k], 0);
            WK->em[w].setFlag(1);
            WK->em[w].setGoto(&to[b][k], 1);
            if (WK->em[w].getPtr()) {
                WK->em[w].getPtr()->itemFlag = 1;
            }
            done++;
            WK->come[b]++;
            if (b == 0) {
                countSave(WK->come[0]);
            }
        }
        if (WK->come[b] >= 50 || done >= 4 - n) {
            break;
        }
        next[b] = (k + 1) & 3;
    }
}

// ---- the player at a battery --------------------------------------------------------------------------------------

static void battEnter(int no)
{
    static const u8 smd[2][4] = { { 161, 160, 159, 165 }, { 163, 162, 166, 168 } };
    cObjBattery* b = WK->batt[no];
    Vec p;
    int i;

    b->r_no_0 = 0;
    b->r_no_1 = 0;
    b->r_no_2 = 0;
    b->be_flag |= 0x1022;
    for (i = 0; i < 4; i++) {
        cObj* o = SmdGetObjPtr(smd[no][i]);

        if (o) {
            o->setMove(1);
            o->setTrans(0);
        }
    }
    if (no == 0) {
        SmdGetObjPtr(167)->setMove(1);
        SmdSetTrans(167, 0);
    }
    SceAtSetEnable(no == 0 ? 21 : 22, 0);
    SpfFlagOn(pG, SPF_PL);
    DpfFlagOn(pG, DPF_PL);
    SpfFlagOn(pG, SPF_ACTBTN);
    pPL->dmg.set(0, 0x80);
    b->yarareOnOff(1);
    b->matUpdate();
    p = b->pos;
    p.y -= 1000.0f;
    pPL->setPos(&p);
    CamCtrl.startBattery(b->getBarrelMtx(), no, no);
    KeyClear(0x5402FCF1000ULL);
}

static void battLeave(int no)
{
    static const u8 smd[2][4] = { { 161, 160, 159, 165 }, { 163, 162, 166, 168 } };
    cObjBattery* b = WK->batt[no];
    int i;

    b->setMove(0);
    b->setTrans(0);
    for (i = 0; i < 4; i++) {
        SmdSetTrans(smd[no][i], 1);
    }
    if (no == 0) {
        SmdSetTrans(167, 1);
        SceAtSetEnable(21, RsfCheck(G_ROOM_ID, 7) == 0);
        if (b->r_no_2 == 2 || b->r_no_2 == 3) {
            SndCall(6, 17, &b->pos, 0, 0, 0);
        }
    } else {
        SceAtSetEnable(22, 1);
    }
    SpfFlagOff(pG, SPF_PL);
    DpfFlagOff(pG, DPF_PL);
    SpfFlagOff(pG, SPF_ACTBTN);
    pPL->dmg.clear();
    b->yarareOnOff(0);
    CamCtrl.endBattery();
}

// ---- what the guns aim at -----------------------------------------------------------------------------------------

struct AimSet {
    u8 start[5];       // frame each gun takes it up
    Vec pos[5];        // 0 0 0 = the player
};

static void aimSet(const u8* gun, int num, const AimSet* s, int fire, int wait, int turn)
{
    int t;
    int i;
    int last = 0;

    SceSleep(1);
    for (i = 0; i < num; i++) {
        if (s->start[i] > last) {
            last = s->start[i];
        }
    }
    for (t = 0; t <= last; t++) {
        if (t) {
            SceSleep(1);
        }
        for (i = 0; i < num; i++) {
            cEm4e* em;
            Vec p;

            if (s->start[i] != t || (em = gunPtr(gun[i])) == 0) {
                continue;
            }
            p = s->pos[i];
            em->SniperModeEnd();
            if ((num == 3 && RsfCheck(G_ROOM_ID, 8)) || (p.x == 0.0f && p.y == 0.0f && p.z == 0.0f)) {
                em->SetSnipePos(0, turn);
            } else {
                em->SetSnipePos(&p, 0);
            }
            em->setDelay(fire, wait);
        }
    }
}

static void r513_aim3(int no)
{
    static const AimSet tbl[3] = {
        { { 15, 30, 0 }, { { 10750.0f, -11000.0f, -1750.0f }, { -9852.0f, -5800.0f, -1869.0f }, { 0.0f, 0.0f, 0.0f } } },
        { { 15, 30, 0 }, { { 14505.0f, -5000.0f, -1817.0f }, { -9852.0f, -5800.0f, -1869.0f }, { 0.0f, 0.0f, 0.0f } } },
        { { 15, 30, 0 }, { { 19000.0f, 1000.0f, 2670.0f }, { -9852.0f, -5800.0f, -1869.0f }, { 0.0f, 0.0f, 0.0f } } },
    };

    aimSet(gun3, 3, &tbl[no], 150, 150, 0);
    WK->aim = no == 0 ? 0 : no == 1 ? 5 : 6;
    SceExit();
}

static void r513_aim5(int no)
{
    static const AimSet tbl[4] = {
        { { 15, 15, 30, 0, 0 },
          { { 25365.0f, 5345.0f, -25850.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 34380.0f, 0.0f, -11560.0f },
            { 25715.0f, 5345.0f, -32810.0f } } },
        { { 15, 30, 15, 0, 0 },
          { { 0.0f, 0.0f, 0.0f }, { 13730.0f, 400.0f, -12050.0f }, { 0.0f, 0.0f, 0.0f }, { 16150.0f, 400.0f, -480.0f },
            { 0.0f, 0.0f, 0.0f } } },
        { { 0, 30, 0, 15, 15 },
          { { 0.0f, 0.0f, 0.0f }, { 36750.0f, -2000.0f, -32610.0f }, { 9745.0f, -5600.0f, -5420.0f },
            { 1300.0f, -5000.0f, -30240.0f }, { 0.0f, 0.0f, 0.0f } } },
        { { 15, 15, 30, 0, 0 },
          { { 25365.0f, 5345.0f, -25850.0f }, { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 34380.0f, 0.0f, -11560.0f },
            { 0.0f, 0.0f, 0.0f } } },
    };

    aimSet(gun5, 5, &tbl[no], 90, 90, no == 3 ? 90 : 0);
    WK->aim = no + 1;
    SceExit();
}

// Every 45 frames: where is she?
static void r513_aimTask1()
{
    for (;;) {
        int old = WK->aim;

        if (pPL->pos.x > -500.0f && pPL->pos.y > 200.0f) {
            WK->aim = 6;
        } else if (pPL->pos.x > -500.0f && pPL->pos.y > -5600.0f) {
            WK->aim = 5;
        } else {
            WK->aim = 0;
        }
        if (WK->aim != old) {
            EXEC(r513_aim3, WK->aim == 0 ? 0 : WK->aim - 4);
        }
        SceSleep(45);
    }
}

static void aimAtBattery5();

static void r513_aimTask2()
{
    for (;;) {
        int old = WK->aim;

        if (pPL->pos.z < -17800.0f) {
            WK->aim = pPL->pos.y > 5300.0f ? 1 : 4;
        } else {
            WK->aim = pPL->pos.y > 300.0f ? 2 : 3;
        }
        if (WK->aim != old) {
            aimAtBattery5();
            EXEC(r513_aim5, WK->aim - 1);
        }
        SceSleep(45);
    }
}

// She is at a battery: they aim at it.
static void aimAtBattery3()
{
    static const u8 delay[3][2] = { { 120, 45 }, { 150, 45 }, { 120, 60 } };
    int i;

    for (i = 0; i < 3; i++) {
        cEm4e* em = gunPtr(gun3[i]);
        Vec p;
        f32 r;

        if (em == 0) {
            continue;
        }
        p = WK->batt[0]->pos;
        r = fRand1_1() * 300.0f;
        p.x += r > 0.0f ? r + 200.0f : r - 200.0f;
        em->SetSnipePos(&p, 0);
        em->setDelay(delay[i][0], delay[i][1]);
    }
}

static void aimAtBattery5()
{
    int i;

    for (i = 0; i < 5; i++) {
        cEm4e* em = gunPtr(gun5[i]);

        if (em == 0) {
            continue;
        }
        if (em->isSnipe() == 0) {
            Vec p = WK->batt[1]->pos;

            p.x += fRand1_1() * 300.0f;
            em->SetSnipePos(&p, 0);
        }
        em->setDelay(120, 45);
    }
}

// Area 21: the gatling battery, until she lets go.
static void r513_battery0()
{
    WK->plPos = pPL->pos;
    if (RsfCheck(G_ROOM_ID, 8) == 0) {
        SceDestroyEm(16, 32);
        come(48, 141, 16);
        come(49, 142, 16);
        come(50, 143, 16);
    }
    RsfSet(G_ROOM_ID, 8);
    battEnter(0);
    aimAtBattery3();
    killTask(&WK->tAim1);
    eatOff8();
    for (;;) {
        if (RF0 & 0x00800000) {
            SceExit();
        }
        SubScreenWait(5);
        nearDelete(3000.0f);
        comeMore(0);
        if (Key.trg & KEY_BACK) {
            break;
        }
        SceSleep(1);
    }
    eatGun3();
    WK->aim = -1;
    WK->tAim1 = EXEC(r513_aimTask1, 0);
    pPL->setPos(&WK->plPos);
    battLeave(0);
    SceExit();
}

// Area 22: the cannon.
static void r513_battery1()
{
    static const u8 wrap[4] = { 54, 55, 56, 57 };
    int i;

    WK->plPos = pPL->pos;
    StaFlagOn(pG, STA_TIMER_NO_PAUSE);
    if (RsfCheck(G_ROOM_ID, 13) == 0) {
        SceDestroyEm(16, 32);
        come(20, 113, 16);
        come(36, 129, 16);
        come(37, 130, 16);
        come(39, 132, 16);
    }
    RsfSet(G_ROOM_ID, 13);
    RF0 |= 0x00400000;
    battEnter(1);
    killTask(&WK->tAim2);
    aimAtBattery5();
    if ((RF0 & 0x08000000) == 0) {
        RF0 |= 0x08000000;
        WK->tWatch2 = EXEC(r513_watch5, 0);
    }
    eatOff8();
    for (;;) {
        SubScreenWait(5);
        nearDelete(3000.0f);
        comeMore(1);
        if ((Key.trg & KEY_BACK) || (RF0 & 0x04000000)) {
            break;
        }
        SceSleep(1);
    }
    eatGun5();
    for (i = 0; i < 4; i++) {
        if (WK->em[wrap[i]].isAlive() == 1) {
            WK->em[wrap[i]].destroy();
        }
    }
    if (RF0 & 0x04000000) {
        for (i = 0; i < 45; i++) {
            SubScreenWait(5);
            SceSleep(1);
        }
        SubScreenWait(1);
    }
    StaFlagOff(pG, STA_TIMER_NO_PAUSE);
    WK->aim = -1;
    WK->tAim2 = EXEC(r513_aimTask2, 0);
    pPL->setPos(&WK->plPos);
    battLeave(1);
    if (RF0 & 0x04000000) {
        SceAtSetEnable(22, 0);
        SceAtSetEnable(24, 0);
    }
    RF0 &= ~0x00400000;
    SceExit();
}

// ---- the last of the three guns shoots battery 0 to pieces ----------------------------------------------------------

static void lastGunShow()
{
    cEm4e* em = gunPtr(WK->lastGun);
    Vec to = { -15680.0f, -5800.0f, -12830.0f };
    cParts* p;
    int i;

    if (em == 0) {
        return;
    }
    em->setNoSuspend(1);
    CamCtrl.CutCall(WK->lastGun == 61 ? 31 : WK->lastGun == 62 ? 30 : 32);
    p = em->getPartsPtr(4);
    for (i = 0; i < 10; i++) {
        f32 a = Muku(&em->pos, &to, LIMIT_ANGLE(p->ang.y + em->ang.y), 0.19634955f);

        p->ang.y = LIMIT_ANGLE(p->ang.y + a);
        SceSleep(1);
        if (__builtin_fabsf(a) < 0.017453292f) {
            break;
        }
    }
    for (i = 0; CamCtrl.IsMotionEnd() == 0; i++) {
        if (em->type == 0) {
            if (i % 3 == 0) {
                cEsp* esp;

                em->setMotionNo(ROOM_ARC_PTR(em->subArc, 15));
                EstSet(em, -1, 0, 0, EFF_EM4E_GAT, 0, 1, 0, 0, 0);
                SndCall(6, 9, &em->pos, 0, 0, 0);
                if (EspEstSetSelect(EFF_EM4E_GAT, 3, 0, &esp, 0)) {
                    Vec from = { 0.0f, 375.0f, 5000.0f };
                    Vec at = { fRand1_1() * 1000.0f, fRand1_1() * 1000.0f, 50000.0f };
                    Vec d;

                    PSMTXMultVec(em->getPartsPtr(5)->mat, &from, &from);
                    PSMTXMultVec(em->getPartsPtr(5)->mat, &at, &at);
                    PSVECSubtract(&at, &from, &d);
                    PSVECNormalize(&d, &d);
                    esp->m_Pos = from;
                    PSVECScale(&d, &esp->m_Speed, 3000.0f);
                    esp->info.Core_flg |= 1;
                }
            }
        } else if (i % 20 == 0) {
            em->setMotionNo(ROOM_ARC_PTR(em->subArc, 20));
            EstSet(em, -1, 0, 0, EFF_EM4E_CAN, 0, 1, 0, 0, 0);
            SndCall(6, 4, &em->pos, 0, 0, 0);
        }
        SceSleep(1);
    }
    em->flag &= ~0x10;
    em->setBreak();
    SceSleep(10);
}

static void battWreck()
{
    SmdSetTrans(161, 0);
    SmdSetTrans(159, 0);
    SmdSetTrans(165, 0);
    SmdSetTrans(167, 0);
}

static void r513_wreckEnd()
{
    CamCtrl.Comeback(0);
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        cEm4e* em = gunPtr(WK->lastGun);

        if (em) {
            em->flag &= ~0x10;
            em->setBreak();
            em->setTrans(0);
            em->atari.off();
            em->r_no_2 = 2;
        }
    }
    RsfSet(G_ROOM_ID, 7);
    battLeave(0);
    killTask(&WK->tAim1);
    plSet(-13550.0f, -5800.0f, -11070.0f, 1.44f);
    pPL->atari.m_flag |= 0x100;
    pPL->setNoSuspend(0);
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    battWreck();
    WK->batt[0]->setBreak();
    delEff(1, 6);
    EstSet(0, -1, 0, 0, EFF_ROOM, 29, 1, 0, 0, 0);
    SeAtSetOnOff(3, 1);
    SceAtSetEnable(31, 1);
    SceAtSetEnable(32, 1);
    SceEventEnd(0);
    RF0 |= 0x02000000;
    SceExit();
}

static void r513_wreck()
{
    int i;

    SceEventStart(0);
    SceSetEventCancel(1, (TaskFunc) r513_wreckEnd, 0, -1, 1);
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    lastGunShow();
    RsfSet(G_ROOM_ID, 7);
    battLeave(0);
    plSet(-15450.0f, -5350.0f, -12980.0f, 2.3f);
    pPL->atari.offSca();
    pPL->setNoSuspend(1);
    pPL->motionSet(pPL->m_MotTbl[0], pPL->m_MotTbl[1], pPL->m_MotTbl[95], pPL->m_MotTbl[96], 0, 0);
    CamCtrl.Comeback(0);
    CamCtrl.CutCall(33);
    for (i = 0; i < 20; i++) {
        SceSleep(1);
    }
    pPL->pos.y = -5000.0f;
    pPL->motionSet(RARC(80), 0, 0, 513, RARC(81));
    SndCall(1, 72, &pPL->pos, 0, 0, pPL);
    SndCall(1, 17, &pPL->getPartsPtr(4)->world, 0, 0, pPL);
    battWreck();
    EstSet(0, -1, 0, 0, EFF_ROOM, 14, 1, (ESP_CORE_KIND) 6, 0, 0);
    SndCall(6, 19, 0, 0, 0, 0);
    SeAtSetOnOff(3, 1);
    for (i = 0; i < 20; i++) {
        f32 f = pPL->Motion.Seq_frame;

        if (f > 11.7f && f < 12.3f) {
            EstSet(0, -1, &pPL->pos, 0, EFF_PL00, 19, 0, 0, 0, 0);
            SndCall(5, 5, &pPL->pos, 0, 0, pPL);
        }
        pPL->pos.y -= 40.0f;
        if (i == 15) {
            SndCall(1, 73, &pPL->pos, 0, 0, pPL);
        }
        SceSleep(1);
    }
    pPL->pos.y = -5800.0f;
    waitCut();
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_wreckEnd();
}

// Task: the first three guns. The last one does not die before it broke the battery; then the gondolas start.
static void r513_watch3()
{
    static const u8 satNo[3] = { 1, 0, 2 };
    static const u8 eatNo[3] = { 3, 2, 5 };
    int show = 0;

    for (;;) {
        int alive = 0;
        int no = 0;
        int i;

        for (i = 0; i < 3; i++) {
            cEm* em = WK->em[gun3[i]].getPtr();

            if (em && em->hp > 0) {
                alive++;
                no = i;
            } else {
                satOnOff(WK->sat[satNo[i]], 0);
                satOnOff(WK->eat[eatNo[i]], 0);
            }
        }
        if (alive == 0) {
            break;
        }
        if (show == 0 && alive == 1) {
            WK->lastGun = gun3[no];
            WK->em[gun3[no]].getPtr()->flag |= 0x10;
            show = 1;
        }
        SceSleep(1);
    }
    if (show) {
        RF0 |= 0x00800000;
        EXEC(r513_wreck, 0);
        while ((RF0 & 0x02000000) == 0) {
            SceSleep(1);
        }
    }
    EXEC(r513_gondolaStart, 0);
    if (show == 0) {
        battLeave(0);
    }
    for (int i = 48; i <= 50; i++) {
        if (WK->em[i].isAlive()) {
            WK->em[i].destroy();
        }
    }
    SceExit();
}

static void r513_gondolaEnd()
{
    if (WK->se) {
        SndStop(WK->se, 0);
    }
    gondolaRun();
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    come(21, 114, 16);
    SceExit();
}

static void r513_gondolaStart()
{
    int i;

    if (RsfCheck(G_ROOM_ID, 11)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 11);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r513_gondolaEnd, 0, -1, 1);
    WK->se = SndCall(6, 24, 0, 0, 0, 0);
    CamCtrl.CutCall(22);
    SceSleep(15);
    for (i = 0; i < 4; i++) {
        if (WK->gon[i]) {
            WK->gon[i]->Motion.Mot_attr &= ~8;
            WK->gon[i]->Motion.Mot_attr |= 2;
        }
    }
    SceSleep(2);
    gondolaRun();
    waitCut();
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_gondolaEnd();
}

// ---- first gun fight (area 18) --------------------------------------------------------------------------------------

// Shows the item of area `no` (a lever) in the scene.
static void leverShow(int no)
{
    cModel* m = SceAtItemModelPtr(no);

    if (m) {
        m->setNoSuspend(1);
        WK->kind = EspPullCoreKind();
        EstSet(m, -1, 0, 0, 0, 45, 3073, (ESP_CORE_KIND) WK->kind, 0, 0);
    }
}

static void leverHide(int no)
{
    cModel* m = SceAtItemModelPtr(no);

    if (m) {
        m->setNoSuspend(0);
        delEff(0, WK->kind);
    }
}

static const u8 runWrap[7] = { 5, 6, 7, 8, 9, 10, 21 };

static void r513_runIn()
{
    static const u8 list[7] = { 98, 99, 100, 101, 102, 103, 114 };
    static Vec to = { 14800.0f, -11000.0f, -3040.0f };
    int i;

    for (i = 0; i < 7; i++) {
        come(runWrap[i], list[i], i == 1 ? 0 : 16);
        WK->em[runWrap[i]].setNoSuspend(1);
        WK->em[runWrap[i]].setGoto(&to, 12);
        SceSleep(1);
    }
    SceExit();
}

static void r513_fight1End()
{
    SceDestroyEm(16, 32);
    come(14, 107, 16);
    come(28, 121, 16);
    come(42, 135, 16);
    come(43, 136, 16);
    come(44, 137, 16);
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    leverHide(129);
    gun3On();
    WK->aim = -1;
    WK->tAim1 = EXEC(r513_aimTask1, 0);
    pPL->endEvent(0);
    pPL->setNoSuspend(0);
    St5PlPosSet(6530.0f, -11000.0f, -2810.0f, 1.5707964f);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r513_fight1()
{
    static const u8 cut[3] = { 9, 10, 12 };
    static const u8 mot[3] = { 64, 59, 63 };
    cEm4e* em;
    int i;

    if (RsfCheck(G_ROOM_ID, 3)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 3);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r513_fight1End, 0, -1, 1);
    SceAtSetEnable(18, 0);
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    leverShow(129);
    EXEC(r513_watch3, 0);
    pPL->beginEvent(0);
    pPL->setNoSuspend(1);
    pPL->be_flag |= 0x200000;
    if (pG->pl_type == 2 && pG->pl_costume == 3) {
        for (i = 90; i < 98; i++) {   // the dress' motion parts back to rest
            Vec zero = { 0.0f, 0.0f, 0.0f };

            pPL->getPartsPtr(i)->ang = zero;
        }
    }
    SndRoomStrStart(1, 0, 1);
    CamCtrl.CutCall(26);
    SceSleep(75);
    EXEC(r513_runIn, 0);
    waitCut();
    for (i = 0; i < 3; i++) {
        if ((em = gunPtr(gun3[i])) != 0) {
            em->setNoSuspend(1);
        }
    }
    for (i = 0; i < 3; i++) {
        if ((em = gunPtr(gun3[i])) != 0) {
            em->setMotionNo(RARC(mot[i]));
        }
        CamCtrl.CutCall(cut[i]);
        waitCut();
    }
    if ((em = gunPtr(61)) != 0) {
        em->SetSnipePos(0, 0);
        em->SniperModeStart(0);
    }
    CamCtrl.CutCall(28);
    for (i = 0; i < 7; i++) {
        WK->em[runWrap[i]].setNoSuspend(0);
    }
    plSet(2840.0f, -11000.0f, -2720.0f, -3.1415927f);
    MotionSetCore(pPL, &pPL->Motion, RARC(79), 0, 0, 257, 0);
    waitCut();
    if ((em = gunPtr(61)) != 0) {
        em->SniperModeEnd();
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_fight1End();
}

// ---- second gun fight (area 19) -------------------------------------------------------------------------------------

static void r513_up()
{
    while (!(pPL->pos.z > -2500.0f && pPL->pos.y > 300.0f)) {
        SceSleep(1);
    }
    DEL(4);
    SceExit();
}

static void r513_lever2()
{
    while (ItemMgr.num(51) == 0) {
        SceSleep(1);
    }
    SceAtSetEnable(28, 1);
    ScfFlagOn(pG, 196);
    SceExit();
}

static void r513_fight2End()
{
    int i;

    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    leverHide(130);
    for (i = 0; i < 5; i++) {
        cEm* em = WK->em[gun5[i]].getPtr();

        if (em) {
            em->flag |= 1;
            em->setNoSuspend(0);
        }
    }
    WK->aim = -1;
    WK->tAim2 = EXEC(r513_aimTask2, 0);
    pPL->setNoSuspend(0);
    EXEC(r513_lever2, 0);
    AT_EXEC(33, r513_at10);
    AT_EXEC(34, r513_at11);
    EXEC(r513_up, 0);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r513_fight2()
{
    static const u8 cut[5] = { 8, 7, 11, 13, 36 };
    static const u8 mot[5] = { 65, 62, 60, 61, 66 };
    cEm4e* em;
    int i;

    if (RsfCheck(G_ROOM_ID, 4)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 4);
    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r513_fight2End, 0, -1, 1);
    ScfFlagOn(pG, 195);
    SceAtSetEnable(19, 0);
    SceAtSetEnable(27, 1);
    SceAtSetEnable(35, 1);
    SceAtSetEnable(36, 1);
    SceAtSetEnable(37, 1);
    pPL->setNoSuspend(1);
    St5PlPosSet(29000.0f, -2000.0f, -32510.0f, 1.5707964f);
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    leverShow(130);
    for (i = 0; i < 5; i++) {
        satOnOff(WK->eat[i], 1);
    }
    SmdSetTrans(174, 0);
    SmdSetTrans(175, 0);
    for (i = 0; i < 5; i++) {
        WK->em[gun5[i]].setTrans(1);
    }
    for (i = 0; i < NUM_WRAP; i++) {
        cEm* e;

        if (WK->em[i].isActive() == 0 || (e = WK->em[i].getPtr()) == 0 || IsGanado(e->id) != 1) {
            continue;
        }
        if (e->pos.x >= 30170.0f && e->pos.y >= -2200.0f && e->pos.z <= -17800.0f) {
            WK->em[i].destroy();
        }
    }
    for (i = 0; i < 5; i++) {
        if ((em = gunPtr(gun5[i])) != 0) {
            em->setNoSuspend(1);
        }
    }
    CamCtrl.CutCall(cut[4]);
    SceSleep(30);
    if ((em = gunPtr(gun5[4])) != 0) {
        em->setMotionNo(RARC(mot[4]));
    }
    waitCut();
    for (i = 0; i < 4; i++) {
        if ((em = gunPtr(gun5[i])) != 0) {
            em->setMotionNo(RARC(mot[i]));
        }
        CamCtrl.CutCall(cut[i]);
        waitCut();
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_fight2End();
}

// Task: the other five guns. The first one down starts the countdown; with the last the way out is free.
static void r513_watch5()
{
    static const u8 eatNo[5] = { 1, 0, 4, 6, 7 };
    int down[5] = { 0, 0, 0, 0, 0 };
    int all;

    do {
        cEm* em;
        int i;

        SceSleep(1);
        if ((RF0 & 0x40000000) == 0) {
            for (i = 0; i < 5; i++) {
                em = WK->em[gun5[i]].getPtr();
                if (em && em->hp <= 0) {
                    RF0 |= 0x40000000;
                    KeyStop(0x20000000);
                    SceSleep(30);
                    EXEC(r513_alarm, 0);
                    break;
                }
            }
        }
        em = WK->em[W_LAST].getPtr();
        if (em && em->hp <= 0) {
            SceAtSetEnable(27, 0);
            SceAtSetEnable(35, 0);
            SceAtSetEnable(36, 0);
            SceAtSetEnable(37, 0);
            ScfFlagOn(pG, 197);
            RsfSet(G_ROOM_ID, 6);
        }
        all = 1;
        for (i = 0; i < 5; i++) {
            em = WK->em[gun5[i]].getPtr();
            if (down[i] == 0 && !(em && em->hp > 0)) {
                if (gun5[i] == W_LAST) {
                    satOnOff(WK->sat[3], 0);
                    SmdSetTrans(174, 1);
                }
                satOnOff(WK->eat[eatNo[i]], 0);
                down[i] = 1;
            }
            if (down[i] == 0) {
                all = 0;
            }
        }
    } while (all == 0);
    RF0 |= 0x04000000;
    for (;;) {
        SceSleep(1);
    }
}

// ---- three minutes until the ship blows up ----------------------------------------------------------------------------

static void r513_siren()
{
    int n = 0;
    int i;

    SndCall(6, 38, 0, 0, 0, 0);
    while (n < 3) {
        for (i = 0; i < 32; i++) {
            SceSleep(1);
        }
        SndCall(6, 38, 0, 0, 0, 0);
        n++;
    }
    SceExit();
}

static void r513_timer()
{
    while ((RF0 & 0x40000000) == 0) {
        SceSleep(1);
    }
    Cckpt.transCountDownTimer(1);
    Cckpt.startCountDownTimer(3, 0, 0);
    Cckpt.setWarningTime(0, 45, 0);
    for (;;) {
        SceSleep(1);
        if (RF0 & 0x20000000) {
            Cckpt.endCountDownTimer();
            break;
        }
        if (Cckpt.isZeroCountDownTimer()) {
            SndEventStrStop(0);
            RF0 |= 0x10000000;
            Cckpt.endCountDownTimer();
            EXEC(r513_explosion, 0);
            break;
        }
    }
    SceExit();
}

// Smoke while she stands in the water area.
static void r513_smoke()
{
    int old = 0;

    for (;;) {
        int now = EffAreaCheckNo(&pPL->pos, 0) != 0;

        if (now != old) {
            if (now) {
                EstSet(0, -1, 0, 0, EFF_ROOM, 32, 0, (ESP_CORE_KIND) 5, 0, 0);
            } else {
                delEff(0, 5);
            }
        }
        SceSleep(1);
        old = now;
    }
}

static void r513_alarmEnd()
{
    EstSet(0, -1, 0, 0, EFF_ROOM, 28, 0, 0, 0, 0);
    EXEC(r513_siren, 0);
    EXEC(r513_timer, 0);
    WK->tRumble = EXEC(r513_smoke, 0);
    if (WK->str) {
        SndStrReq(WK->str, 8, 0, 0);
    }
    if (RF0 & 0x00400000) {
        CamCtrl.startBattery(WK->batt[1]->getBarrelMtx(), 1, 1);
    } else {
        CamCtrl.Comeback(0);
    }
    SceEventEnd(0);
    SceExit();
}

static void r513_alarm()
{
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r513_alarmEnd, 0, -1, 1);
    EstSet(0, -1, 0, 0, EFF_ROOM, 30, 1, (ESP_CORE_KIND) 5, 0, 0);
    WK->str = SndStrReq(1, 277, 0x80000003, 0, 0, 0.0f);
    CamCtrl.CutCall(35);
    waitCut();
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_alarmEnd();
}

// ---- the explosion ----------------------------------------------------------------------------------------------------

static const u8 shipSmd[36] = { 3,  10, 11, 12, 13, 14, 15, 16, 17, 18, 20,  32,  41,  43,  44,  45,  46,  47,
                                50, 51, 52, 53, 54, 55, 56, 57, 62, 101, 102, 103, 104, 105, 106, 172, 173, 174 };

static void shipShow()
{
    Vec zero = { 0.0f, 0.0f, 0.0f };
    int i;

    for (i = 0; i < 36; i++) {
        cObj* o = SmdGetObjPtr(shipSmd[i]);

        if (o) {
            o->setTrans(1);
            o->pos = zero;
            o->ang = zero;
            o->matUpdate();
        }
    }
}

static void shipHide()
{
    int i;

    for (i = 0; i < 36; i++) {
        SmdSetTrans(shipSmd[i], 0);
    }
    for (i = 0; i < 4; i++) {
        satOnOff(WK->sat[i], 0);
    }
    satOnOff(WK->sat[3], 1);
    for (i = 0; i < 9; i++) {
        satOnOff(WK->eat[i], 0);
    }
}

// Task: the ship shakes, tilts and goes down.
static void r513_shipSink()
{
    int n;
    int i;

    for (i = 0; i < 36; i++) {
        cObj* o = SmdGetObjPtr(shipSmd[i]);

        if (o) {
            o->setMove(1);
            o->pos.x += -12000.0f;
        }
    }
    for (n = 0;; n++) {
        f32 z = fRand1_1() * 5.0f;

        for (i = 0; i < 36; i++) {
            cObj* o = SmdGetObjPtr(shipSmd[i]);

            if (o == 0) {
                continue;
            }
            o->pos.z = z;
            o->ang.x += 3.1415927f / -8000.0f;
            o->ang.z += 3.1415927f / ((f32) n * 2.0f + 500.0f);
            if (o->ang.z < 2.5132742f) {
                o->pos.x += -110.0f;
                o->pos.y += -180.0f;
            }
        }
        SceSleep(1);
    }
}

// Everything that was on the ship goes: guns, three boxes, item areas.
static void shipClear()
{
    static const u8 at[42] = { 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
                               143, 145, 146, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158,
                               159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172 };
    Vec p[3];
    cObj* o;
    cObj* next;
    int i;

    for (i = 0; i < 8; i++) {
        if (WK->em[W_GUN + i].isAlive()) {
            WK->em[W_GUN + i].destroy();
        }
    }
    for (i = 0; i < 3; i++) {
        cEmBox* box = 0;

        p[i].x = p[i].y = p[i].z = 1.0e30f;
        if (getRoomEtcBox(4 + i, &box, 1) && box) {
            box->setTrans(0);
            box->setMove(0);
            p[i] = box->pos;
        }
    }
    for (i = 0; i < ObjMgr.getArrayNum(); i++) {   // what stood in them
        o = ObjMgr.fastAt(i);
        if (o->isAlive()) {
            int k;

            for (k = 0; k < 3; k++) {
                if (o->pos.x == p[k].x && o->pos.y == p[k].y && o->pos.z == p[k].z) {
                    ObjMgr.destroy(o);
                    break;
                }
            }
        }
    }
    for (i = 0; i < 42; i++) {
        SceAtSetEnable(at[i], 0);
    }
}

static void r513_explosionEnd()
{
    if (RF0 & 0x10000000) {   // too late
        if (RF0 & 0x01000000) {
            cEsp* esp;

            FadeKillAll();
            EspEstSetSelect(EFF_ROOM, 2, 14, &esp, 1);
        }
        DiedemoExec(0, 0);
        SceExit();
    }
    delEff(1, 3);
    SndStrReq(WK->str, 8, 0, 0);
    killTask(&WK->tExpl);
    shipHide();
    EstSet(0, -1, 0, 0, EFF_ROOM, 22, 0, (ESP_CORE_KIND) 4, 0, 0);
    pPL->endEvent(0);
    St5Black();
    pG->Em_list[32].be_flag &= ~2;
    WK->em[W_MERCHANT].setEm(32, -1, 1, 1, 1);
    FadeKill(1);
    RsfSet(G_ROOM_ID, 14);
    CamCtrl.Comeback(0);
    plSet(42558.0f, -2000.0f, -33038.0f, 1.43f);
    SceEventEnd(0);
    SceExit();
}

// Area 20 (the way out), or the time is up.
static void r513_explosion()
{
    if (RsfCheck(G_ROOM_ID, 5)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 5);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r513_explosionEnd, 0, 7, 1);
    ScfFlagOn(pG, 198);
    SceAtSetEnable(20, 0);
    RF0 |= 0x20000000;
    killTask(&WK->tWatch2);
    killTask(&WK->tRumble);
    killTask(&WK->tAim2);
    SceDestroyEm(16, 32);
    shipClear();
    SceAtItemEmItemDelete();
    shipShow();
    pPL->beginEvent(0);
    St5PlPosSet(41580.0f, -2000.0f, -33075.0f, -1.78f);
    delEff(1, 5);
    delEff(1, 2);
    EstSet(0, -1, 0, 0, EFF_ROOM, 2, 1, (ESP_CORE_KIND) 3, 0, 0);
    WK->str = SndStrReq(1, 276, 0x80000003, 0, 0, 0.0f);
    SndRoomStrStop(1);
    CamCtrl.CutCall(23);
    waitCut();
    WK->tExpl = EXEC(r513_shipSink, 0);
    CamCtrl.CutCall(24);
    waitCut();
    CamCtrl.CutCall(21);
    waitCut();
    SceSetEventCancel(0, 0, 0, -1, 1);
    r513_explosionEnd();
}

// ---- the levers -------------------------------------------------------------------------------------------------------

static void leverLook(int cut, int mes, int item)
{
    SceEventStart(1);
    CamCtrl.CutCall(cut);
    SceSleep(1);
    St5Mes(mes, 0, 1);
    if (ItemMgr.num(item)) {
        St5Black();
        SubScreenOpen(SS_OPEN_ITEM, 1);
    }
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r513_at23()
{
    leverLook(16, 0, 49);
}

static void r513_at24()
{
    leverLook(18, 2, 51);
}

// The two parts the lever moves, on battery `no`.
static void leverMotion(int no)
{
    static const u8 smd[2][2] = { { 167, 165 }, { 168, 166 } };
    static const u8 mot[2][2] = { { 75, 76 }, { 77, 78 } };
    static const Vec pos[2] = { { -14942.52f, -4104.86f, -12725.28f }, { 13490.061f, 2095.15f, -158.77f } };
    int i;

    for (i = 0; i < 2; i++) {
        cObj* o = SmdGetObjPtr(smd[no][i]);

        if (o) {
            if (i == 0) {
                o->pos = pos[no];
            }
            o->be_flag |= 0x22;
            MotionSetCore(o, &o->Motion, RARC(mot[no][i]), 0, 0, 1, 0);
        }
    }
}

static void r513_lever(int no)
{
    static const u8 item[2] = { 49, 51 };
    static const u8 cut[2] = { 17, 19 };

    while (ItemMgr.check((ITEM_ID) item[no]) == 0) {
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 9 + no);
    SceEventStart(0);
    CamCtrl.CutCall(cut[no]);
    leverMotion(no);
    SceSleep(15);
    SndCall(6, 14, 0, 0, 0, 0);
    waitCut();
    SceAtSetEnable(21 + no, 1);
    SceAtSetEnable(23 + no, 0);
    SceEventEnd(0);
    if (no == 0) {
        EXEC(r513_battery0, 0);
    } else {
        EXEC(r513_battery1, 0);
    }
    SceExit();
}

// ---- small things -----------------------------------------------------------------------------------------------------

static void r513_openBox(int no)
{
    if (no == 173) {
        OpenBoxMain(5, 0, 91, 2, -1, -1);
    }
}

static void r513_openedBox(int no)
{
    if (no == 173) {
        OpenBoxMain(5, 1, 91, 2, -1, -1);
    }
    SceExit();
}

static void r513_autosave()
{
    while ((pG->Room_flg[2] & 0x80000000) == 0) {
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 12);
    GameSave.save(pSaveData, -1);
    SceExit();
}

// After everything else of the frame: the gondolas set the flag again when she stands on one.
static void R513Last()
{
    for (;;) {
        StaFlagOff(pG, STA_RIDE_GONDOLA);
        SceSleep(1);
    }
}

void R513Init()
{
    int i;

    WK = (R513Work*) MEM_CALLOC(sizeof(R513Work), 1, 13);
    for (i = 0; i < NUM_WRAP; i++) {
        WK->em[i].initWork();
    }
    WK->come[0] = countLoad();
    SceExec(19, (TaskFunc) R513Last, 0, 0, SCE_PRIO_DEF_2, 0);
    WireSetMot(5, RARC(47), RARC(46), 0, 0, 0, 0, 0, 0);
    WireSetMot(10, RARC(83), RARC(82), 0, 0, 0, 0, 0, 0);
    WireSetMot(11, RARC(85), RARC(84), 0, 0, 0, 0, 0, 0);
    WireSetMot(6, RARC(71), RARC(67), RARC(72), RARC(68), RARC(73), RARC(69), RARC(74), RARC(70));
    if (RsfCheck(G_ROOM_ID, 11)) {
        gondolaInit(1);
        gondolaRun();
    } else {
        gondolaInit(0);
        SeAtSetOnOff(0, 0);
        SeAtSetOnOff(1, 0);
        SeAtSetOnOff(2, 0);
    }
    SceAtDataSet_exec(0, SCE_LEVEL10, 0, (TaskFunc) r513_gondola, (void*) 0, 1);
    SceAtDataSet_exec(1, SCE_LEVEL10, 0, (TaskFunc) r513_gondola, (void*) 1, 1);
    SceAtDataSet_exec(17, SCE_LEVEL10, 0, (TaskFunc) r513_gondola, (void*) 2, 1);
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        EXEC(r513_first, 0);
        AT_EXEC(9, r513_at9);
        AT_EXEC(10, r513_at10);
        AT_EXEC(11, r513_at11);
        AT_EXEC(15, r513_at15);
        AT_EXEC(12, r513_at12);
        AT_EXEC(13, r513_at13);
        AT_EXEC(14, r513_at14);
    } else {
        WK->em[W_MERCHANT].setEm(32, -1, 1, 1, 1);
    }
    SceSetItemEvent(8, 173, 2, 27, (TaskFunc) r513_openBox, (TaskFunc) r513_openedBox, (void*) 173, 0);
    satInit();
    if (RsfCheck(G_ROOM_ID, 11)) {
        for (i = 0; i < 3; i++) {
            static const u8 e[3] = { 3, 2, 5 };

            satOnOff(WK->sat[i], 0);
            satOnOff(WK->eat[e[i]], 0);
        }
    }
    batteryInit();
    gunInit();
    SmdSetTrans(174, 1);
    SmdSetTrans(175, 1);
    AT_EXEC(21, r513_battery0);
    if (RsfCheck(G_ROOM_ID, 9) == 0) {
        SceAtSetEnable(21, 0);
        EXEC(r513_lever, 0);
        AT_EXEC(23, r513_at23);
    } else {
        SceAtSetEnable(23, 0);
        leverMotion(0);
    }
    AT_EXEC(22, r513_battery1);
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        SceAtSetEnable(22, 0);
        EXEC(r513_lever, 1);
        AT_EXEC(24, r513_at24);
    } else {
        SceAtSetEnable(24, 0);
    }
    if (RsfCheck(G_ROOM_ID, 7)) {
        SceAtSetEnable(21, 0);
        SceAtSetEnable(23, 0);
        battWreck();
        EstSet(0, -1, 0, 0, EFF_ROOM, 29, 1, 0, 0, 0);
        SceAtSetEnable(31, 1);
        SceAtSetEnable(32, 1);
        SeAtSetOnOff(3, 1);
    } else {
        SceAtSetEnable(31, 0);
        SceAtSetEnable(32, 0);
        SeAtSetOnOff(3, 0);
    }
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        AT_EXEC(18, r513_fight1);
    } else if (RsfCheck(G_ROOM_ID, 11) == 0) {
        gun3On();
        EXEC(r513_watch3, 0);
        WK->aim = -1;
        WK->tAim1 = EXEC(r513_aimTask1, 0);
    }
    if (RsfCheck(G_ROOM_ID, 4) == 0) {
        SceAtSetEnable(27, 0);
        SceAtSetEnable(28, 0);
        SceAtSetEnable(35, 0);
        SceAtSetEnable(36, 0);
        SceAtSetEnable(37, 0);
        AT_EXEC(19, r513_fight2);
    }
    if (RsfCheck(G_ROOM_ID, 5)) {
        shipHide();
        shipClear();
        for (i = 4; i <= 6; i++) {
            cEmBox* box = 0;

            if (getRoomEtcBox(i, &box, 1) && box) {
                box->pos.y -= 1000000.0f;
            }
        }
        SmdSetTrans(175, 0);
    } else {
        AT_EXEC(20, r513_explosion);
        EstSet(0, -1, 0, 0, EFF_ROOM, 3, 1, (ESP_CORE_KIND) 2, 0, 0);
    }
    if (RsfCheck(G_ROOM_ID, 12) == 0) {
        EXEC(r513_autosave, 0);
    }
    if (RsfCheck(G_ROOM_ID, 3) && RsfCheck(G_ROOM_ID, 5) == 0) {
        SndRoomStrStart(1, 0, 1);
    }
}

void R513Main()
{
    int i;

    gondolaAreas();
    if (++WK->frame < 151) {
        return;
    }
    WK->frame = 0;
    if (RsfCheck(G_ROOM_ID, 14)) {
        return;
    }
    for (i = 0; i < NUM_WRAP; i++) {
        if (WK->em[i].isAlive() == 1 && WK->em[i].isActive() == 0 && WK->em[i].ckResetEnable()) {
            WK->em[i].destroy();
        }
    }
}
