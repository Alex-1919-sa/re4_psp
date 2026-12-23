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

#include "embarrel.h"
#include "pl_sub.h"

// Room 5-18 (Separate Ways, PS2 only): the way up to the ruins with the two laser gates (r31a), start of chapter 5. From
// the PS2 module st5_0.rel (0x2DAB8 .. 0x31730); the static names are ours. Room save flags: 0 opening, 1 area 5,
// 2 area 6, 3 area 7, 4 the helicopter's Ganados (area 8), 5 its second wave is over, 6 area 10 (the gates close),
// 7 area 11, 8 area 12, 11 first switch, 12 / 13 the two switches of the second gate, 14 saved, 15 the last gate open.
// Room_flg[0]: 0x40000000 / 0x20000000 = gate 1 / 2 is down again (area 10).

struct R518Work {
    cEmWrap boss[4];      // 0 the one of the helicopter, 2 area 12, 3 area 11
    cEmWrap em[10];
    cEmWrap wave[15];     // helicopter
    cObj* rope;
    s16 waveNum;
    u16 waveMask;
    f32 fallSpd;
    u32 se[4];
    int pad;
};
void EvtBlackBegin();   // event.cpp

static R518Work* r518_work;
#define WK r518_work

static void r518_effDel(int kind)
{
    EffectEspDelete(1, kind, 0, 0);
    EffectEspgenDelete(1, kind, 0);
    EffectEfmDelete(1, kind, 0);
}

static void r518_eff(int no, int kind)
{
    EstSet(0, -1, 0, 0, EFF_ROOM, no, 1, (ESP_CORE_KIND) kind, 0, 0);
}

static void r518_lampOff()
{
    SmdSetTrans(22, 0);
    SmdSetTrans(23, 0);
    SmdSetTrans(24, 0);
    SmdSetTrans(18, 0);
    SmdSetTrans(50, 0);
    SmdSetTrans(51, 0);
}

static void r518_lampOn()
{
    SmdSetTrans(18, 1);
    SmdSetTrans(50, 1);
    SmdSetTrans(51, 1);
}

static void r518_areaInit()
{
    static const u8 off[9] = { 24, 25, 26, 36, 45, 54, 13, 14, 19 };
    Vec pos = { 72593.0f, 9390.0f, 7073.0f };
    cEmBarrel* b = 0;
    cEmDoor* door = 0;
    int i;

    for (i = 0; i < 9; i++) {
        SceAtSetEnable(off[i], 0);
    }
    if (RsfCheck(G_ROOM_ID, 6)) {
        SceAtSetEnable(10, 0);
        SceAtSetEnable(39, 0);
    }
    if (getRoomEtcDram(35, &b, 1) && b) {   // the drum the helicopter drops
        b->hp = 0;
        b->setTrans(0);
        b->atari.off();
        b->pos.x = 73000.0f;
        b->be_flag |= 0x10000000;
    }
    SceAtSetEnable(15, 0);
    SceAtSetEnable(16, 0);
    if (getRoomEtcDoor(2, &door, 1) && door) {
        door->setOpen(&pos, 0, 1, 0);
    }
}

// Area 30: Ada shoots the wire and swings across (the player's motion in the room archive).
static void r518_swing()
{
    cPlayer* pl = pPL;
    Vec pos = { 58241.0f, 16680.2f, -11855.78f };
    Vec ang = { 0.0f, -0.18653207f, 0.0f };
    u32 max;
    u32 i;

    pl->beginAction();
    pl->atari.off();
    pl->atari.setPriority(1);
    pl->dmg.set(0, 0x80);
    pl->be_flag &= ~0x10;
    pl->setRightHand(1);
    pl->Wep->setTrans(0, 0);
    PlSetHand(1, 0);
    pl->setPos(&pos);
    pl->setAng(&ang);
    pl->motionSet(RARC(34), 0, 0, 0x201, 0);
    if (WK->rope) {
        WK->rope->setNoSuspend(0);
        WK->rope->motionSet(RARC(37), 10, 0, 1, 0);
        WK->rope->Motion.Seq_speed = 1.0f;
    }
    SndCall(6, 24, 0, 0, 0, 0);
    max = (u32) MotionGetMaxFrame(&pl->Motion);
    for (i = 0; i < max; i++) {
        if (i >= 61 && i < max - 30) {
            PlWepHitCheck2(0, &pPL->pos, &pPL->pos, 19, 2, 1500.0f);
        }
        SceSleep(1);
        if (i == 80) {
            SndCall(6, 25, 0, 0, 0, 0);
        }
        if (i == 102) {
            SndCall(5, 20, 0, 0, 0, 0);
        }
    }
    PlSetHand(0, 0);
    pl->setRightHand(1);
    pl->Wep->setTrans(1, 0);
    pl->endAction(5);
    pPL->dmg.clear();
    pPL->atari.on();
    pPL->atari.setPriority(0);
    pl->be_flag |= 0x10;
    if (WK->rope) {
        WK->rope->setNoSuspend(1);
    }
    SceExit();
}

// Turns a switch lever from `from` to `to`, faster and faster.
static void r518_lever(cModel* m, f32 from, f32 to)
{
    f32 spd = 0.0f;
    f32* a;

    m->setMove(1);
    SndCall(6, 15, &m->pos, 0, 0, 0);
    a = &m->pList->ang.z;
    for (;;) {
        if (from < to) {
            *a += spd;
            if (*a >= to) {
                break;
            }
        } else {
            *a -= spd;
            if (*a <= to) {
                break;
            }
        }
        spd += 0.008f * 1.85f;
        SceSleep(1);
    }
    *a = to;
}

static void r518_leverBack1()
{
    r518_lever(SmdGetObjPtr(47), -1.24f, -0.59f);
    SceExit();
}

static void r518_leverBack2()
{
    r518_lever(SmdGetObjPtr(48), -1.24f, -0.59f);
    SceExit();
}

static void r518_gateMove(cModel* m, f32 to)
{
    if (m->pos.y < to) {
        while (m->pos.y < to) {
            m->pos.y += 100.0f - fRand0_1() * 100.0f;
            SceSleep(1);
        }
    } else {
        while (m->pos.y > to) {
            m->pos.y -= 100.0f - fRand0_1() * 100.0f;
            SceSleep(1);
        }
    }
}

// Gate 1 opens (at once with `now`).
static void r518_gate1(int now)
{
    cModel* m;

    St5KeyOn(150);
    r518_lampOn();
    m = SmdGetObjPtr(42);
    m->setMove(1);
    if (now == 0) {
        SceEventStart(1);
        CamCtrl.CutCall(21);
        r518_eff(24, 0);
        SndCall(6, 16, &m->pos, 0, 0, 0);
        r518_gateMove(m, 10961.0f);
        SndCall(6, 17, &m->pos, 0, 0, 0);
        SceSleep(15);
        CamCtrl.Comeback(0);
        SceEventEnd(0);
    }
    m->pos.y = 10961.0f;
    SceAtSetEnable(31, 0);
    SceAtSetEnable(39, 0);
}

// Gate 2 opens (at once with `now`).
static void r518_gate2(int now)
{
    cModel* m;

    pG->Room_flg[1] |= 0x08000000;
    St5KeyOn(152);
    m = SmdGetObjPtr(43);
    m->setMove(1);
    if (now == 0) {
        SceEventStart(1);
        CamCtrl.CutCall(22);
        r518_eff(27, 0);
        SndCall(6, 16, &m->pos, 0, 0, 0);
        r518_gateMove(m, 10961.0f);
        SndCall(6, 17, &m->pos, 0, 0, 0);
        SceSleep(15);
        CamCtrl.Comeback(0);
        SceEventEnd(0);
    }
    m->pos.y = 10961.0f;
    SceAtSetEnable(32, 0);
    SceAtSetEnable(49, 0);
}

static void r518_gate1Close()
{
    cModel* m;

    St5KeyOff(150);
    pPL->setNoSuspend(1);
    CamCtrl.CutCall(23);
    r518_eff(25, 7);
    m = SmdGetObjPtr(42);
    m->setMove(1);
    WK->se[0] = SndCall(6, 18, &m->pos, 0, 0, 0);
    r518_gateMove(m, 8124.0f);
    WK->se[1] = SndCall(6, 19, &m->pos, 0, 0, 0);
    r518_eff(14, 7);
    SceSleep(15);
    SceAtSetEnable(31, 1);
    pPL->setNoSuspend(0);
    CamCtrl.Comeback(0);
    pG->Room_flg[0] |= 0x40000000;
}

static void r518_gate2Close()
{
    cModel* m;

    pG->Room_flg[1] |= 0x10000000;
    St5KeyOff(152);
    CamCtrl.CutCall(31);
    r518_eff(26, 7);
    EXEC(r518_leverBack1, 0);
    EXEC(r518_leverBack2, 0);
    SceSleep(15);
    r518_effDel(4);
    r518_effDel(5);
    r518_eff(9, 4);
    r518_eff(11, 5);
    SndCall(6, 20, 0, 0, 0, 0);
    m = SmdGetObjPtr(43);
    m->setMove(1);
    WK->se[2] = SndCall(6, 16, &m->pos, 0, 0, 0);
    r518_gateMove(m, 8184.0f);
    m->pos.y = 8184.0f;
    WK->se[3] = SndCall(6, 17, &m->pos, 0, 0, 0);
    r518_eff(15, 7);
    SceSleep(15);
    SceAtSetEnable(32, 1);
    SceAtSetEnable(49, 1);
    CamCtrl.Comeback(0);
    pG->Room_flg[0] |= 0x20000000;
}

// Areas 27 / 28 / 29: the switches.
static void r518_switch(int rsf, int cut, int smd, int kind, int eff)
{
    RsfSet(G_ROOM_ID, rsf);
    SceEventStart(1);
    CamCtrl.CutCall(cut);
    r518_lever(SmdGetObjPtr(smd), -0.59f, -1.24f);
    r518_effDel(kind);
    r518_eff(eff, kind);
    SndCall(6, 20, 0, 0, 0, 0);
    SceSleep(15);
}

static void r518_at27()
{
    r518_switch(11, 18, 46, 3, 8);
    r518_gate1(0);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r518_at28()
{
    r518_switch(12, 19, 47, 4, 10);
    if (RsfCheck(G_ROOM_ID, 13)) {
        r518_gate2(0);
    }
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r518_at29()
{
    r518_switch(13, 20, 48, 5, 12);
    if (RsfCheck(G_ROOM_ID, 12)) {
        r518_gate2(0);
    }
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

// The last gate slides open after the helicopter's waves; the game is saved.
static void r518_lastGate()
{
    cModel* m;
    f32 to;

    St5KeyOn(149);
    RsfSet(G_ROOM_ID, 15);
    r518_effDel(6);
    r518_eff(20, 6);
    SndCall(6, 20, 0, 0, 0, 0);
    SceAtSetEnable(44, 0);
    SceAtSetEnable(17, 0);
    SceEventStart(1);
    CamCtrl.CutCall(37);
    r518_eff(23, 0);
    SceSleep(15);
    m = SmdGetObjPtr(54);
    SndCall(6, 26, &m->pos, 0, 0, 0);
    SndCall(6, 27, &m->pos, 0, 0, 0);
    to = m->pList->pos.x - 1140.0f;
    m->setMove(1);
    while (m->pList->pos.x > to) {
        m->pList->pos.x -= 38.0f - fRand0_1() * 38.0f;
        SceSleep(1);
    }
    m->pList->pos.x = to;
    SceSleep(15);
    CamCtrl.Comeback(0);
    r518_lampOn();
    SceEventEnd(0);
    RsfSet(G_ROOM_ID, 14);
    GameSave.save(pSaveData, -1);
}

static void r518_lastGateNow()
{
    cModel* m;

    SceAtSetEnable(44, 0);
    SceAtSetEnable(17, 0);
    m = SmdGetObjPtr(54);
    m->setMove(1);
    m->pList->pos.x -= 1140.0f;
    r518_eff(20, 6);
}

static void r518_start()
{
    SeAtSetOnOff(0, 0);
    SeAtSetOnOff(1, 0);
    SceSleep(1);
    RsfSet(G_ROOM_ID, 0);
    SceEventStart(0);
    St5MissionRun(24);
    SceEventEnd(0);
    SceEventStart(0);
    EvtBlackBegin();   // black from the movie to the page of the chapter
    EvtMgr.EvtReadExec("event/evd/r518s00.evd", 0, 0);
    SceEventEnd(0);
    SceAtExecute(188);
    St5Black();
    SceSleep(1);
    St5Black();
    SndBgmTblSet(0x518, 1);
    SndRoomBgmStart(0, 0);
    SubScreenOpen(2, 1);
    St5Black();
    SceSleep(1);
    while (StaFlagChk(pG, STA_SSCRN_ENABLE) == 0) {
        SceSleep(1);
    }
    SndRoomStrStart(1, 0, 1);
    SeAtSetOnOff(0, 1);
    SeAtSetOnOff(1, 1);
    SceExit();
}

static void r518_at5End()
{
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    EmSetSub(2, 88, 0, WK->em);
    SceSleep(1);
    EmSetSub(3, 84, 0, WK->em);
    SceExit();
}

static void r518_at5()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 1);
    EmSetSub(1, 41, 0, WK->em);
    em = WK->em[1].getPtr();
    if (em && IsGanado(em->id)) {
        Vec pos = { 40530.0f, 8667.0f, 31000.0f };
        cEmGanado* g = (cEmGanado*) em;

        g->setEvtMotion(RARC(48), RARC(49), 0, 0);
        g->setNoSuspend(1);
        g->setFindPL();
        g->setGoto(&pos, 11);
    }
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r518_at5End, 0, -1, 1);
    CamCtrl.CutCall(39);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r518_at5End();
}

static void r518_at6()
{
    static const u8 t[6][2] = { { 4, 43 }, { 5, 78 }, { 6, 80 }, { 7, 70 }, { 8, 71 }, { 9, 72 } };

    RsfSet(G_ROOM_ID, 2);
    St5EmGroup(t, 6, 3, WK->em, 10);
}

static void r518_at7()
{
    static const u8 t[4] = { 63, 81, 85, 96 };
    int i;
    int n;

    RsfSet(G_ROOM_ID, 3);
    EmFarDelete(5, 10, 1, WK->em);
    n = SceCountEmAlive(16, 32);
    if (n < 9) {
        for (i = n < 5 ? 0 : n - 5; i < 4; i++) {
            setEm(t[i], -1, 1, 1, 1);
            if (i < 3) {
                SceSleep(1);
            }
        }
    }
    SceExit();
}

// One more Ganado of the helicopter's waves.
static void r518_waveAdd(int list)
{
    WK->wave[4 + WK->waveNum].setEm(list, -1, 1, 1, 1);
    WK->waveMask |= 1 << (WK->waveNum + 4);
    WK->waveNum++;
}

static void r518_waveOver()
{
    RsfSet(G_ROOM_ID, 5);
    setEm(64, -1, 1, 1, 1);
    SceSleep(1);
    setEm(65, -1, 1, 1, 1);
    SceSleep(1);
    setEm(66, -1, 1, 1, 1);
    SceSleep(1);
    setEm(97, -1, 1, 1, 1);
}

// Keeps three of them alive until all eleven have come, waits for the last and opens the gate.
static void r518_waves()
{
    static const u8 list[11] = { 59, 67, 74, 87, 92, 124, 125, 127, 128, 129, 130 };
    int i;
    int n;

    do {
        n = 0;
        for (i = 0; i < 15; i++) {
            if (((WK->waveMask >> i) & 1) && WK->wave[i].isActive()) {
                n++;
            }
        }
        if (n < 3) {
            r518_waveAdd(list[WK->waveNum]);
        }
        SceSleep(1);
    } while (WK->waveNum < 11);
    do {
        n = 0;
        for (i = 0; i < 15; i++) {
            if (WK->wave[i].isActive()) {
                n++;
            }
        }
        SceSleep(1);
    } while (n != 0);
    r518_waveOver();
    r518_lastGate();
    SceExit();
}

static void r518_at8End()
{
    static const u8 list[4] = { 86, 93, 94, 126 };
    int i;

    r518_effDel(2);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    WK->boss[0].destroy();
    r518_eff(22, 2);
    SeAtSetOnOff(3, 1);
    SceAtSetEnable(13, 1);
    SceAtSetEnable(14, 1);
    SceAtSetEnable(19, 1);
    for (i = 0; i < 4; i++) {
        WK->wave[i].setEm(list[i], -1, 1, 1, 1);
        if (i < 3) {
            SceSleep(1);
        }
    }
    WK->waveMask = 0xF;
    EXEC(r518_waves, 0);
    SceExit();
}

// The drum falls from above during the cut.
static void r518_drum()
{
    cEmBarrel* b = 0;

    if (!getRoomEtcDram(35, &b, 1) || b == 0) {
        SceExit();
    }
    b->setTrans(1);
    WK->fallSpd = 0.0f;
    while (b->pos.y > 10470.0f) {
        b->pos.y -= WK->fallSpd;
        WK->fallSpd += 5.0f;
        if (b->ang.z < 2.0943952f) {
            b->ang.z += 0.06981317f;
        }
        RotMatrix(b->l_mat, &b->ang);
        b->l_mat[0][3] = b->pos.x;
        b->l_mat[1][3] = b->pos.y;
        b->l_mat[2][3] = b->pos.z;
        ScaleMatrix(b->l_mat, &b->scale);
        b->partsMatCalc();
        b->partsWorldCalc();
        if (pG->Room_flg[0] & 0x80000000) {
            break;
        }
        SceSleep(1);
    }
    if (!(pG->Room_flg[0] & 0x80000000)) {
        SndCall(6, 0, &b->pos, 0, 0, 0);
    }
    b->setTrans(0);
    SceExit();
}

static void r518_at8()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 4);
    SceDestroyEm(16, 32);
    WK->boss[0].setEm(131, -1, 1, 1, 1);
    WK->boss[0].setNoSuspend(1);
    em = WK->boss[0].getPtr();
    if (em) {
        em->Motion.Hokan_frame = 0;
        em->Motion.Hokan_cnt = 0;
    }
    SceEventStart(0);
    r518_eff(21, 2);
    SceSetEventCancel(1, (TaskFunc) r518_at8End, 0, 0, 1);
    EXEC(r518_drum, 0);
    CamCtrl.CutCall(40);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r518_at8End();
}

static void r518_at10Em()
{
    static const u8 list[6] = { 45, 46, 47, 51, 54, 58 };
    int i;

    r518_effDel(2);
    for (i = 0; i < 6; i++) {
        setEm(list[i], -1, 1, 1, 1);
    }
    RsfSet(G_ROOM_ID, 6);
}

// The cut was skipped: everything to its end state.
static void r518_at10Cancel()
{
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    if (!(pG->Room_flg[0] & 0x40000000)) {
        SmdGetObjPtr(42)->pos.y = 8124.0f;
        SceAtSetEnable(31, 1);
        if (WK->se[0]) {
            SndStop(WK->se[0], 0);
        }
        if (WK->se[1]) {
            SndStop(WK->se[1], 0);
        }
        pG->Room_flg[0] |= 0x40000000;
    }
    if (RsfCheck(G_ROOM_ID, 6) == 0) {
        r518_at10Em();
    }
    if (!(pG->Room_flg[0] & 0x20000000)) {
        SmdGetObjPtr(43)->pos.y = 8184.0f;
        SceAtSetEnable(32, 1);
        SceAtSetEnable(49, 1);
        SmdGetObjPtr(47)->pList->ang.z = -0.59f;
        SmdGetObjPtr(48)->pList->ang.z = -0.59f;
        r518_effDel(4);
        r518_effDel(5);
        r518_eff(9, 4);
        r518_eff(11, 5);
        if (WK->se[2]) {
            SndStop(WK->se[2], 0);
        }
        if (WK->se[3]) {
            SndStop(WK->se[3], 0);
        }
        pG->Room_flg[0] |= 0x20000000;
    }
    r518_effDel(7);
    pPL->setNoSuspend(0);
    St5KeyOff(150);
    St5KeyOff(152);
    SceExit();
}

static void r518_at10()
{
    SceEventStart(0);
    SceDestroyEm(16, 32);
    SceSetEventCancel(1, (TaskFunc) r518_at10Cancel, 0, -1, 1);
    r518_gate1Close();
    r518_at10Em();
    r518_gate2Close();
    SceSetEventCancel(0, 0, 0, -1, 1);
    SceEventEnd(0);
    SceExit();
}

static void r518_at11End()
{
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    WK->boss[3].setRno(1, 0);
    WK->boss[3].setNoSuspend(0);
    SceExit();
}

static void r518_at11()
{
    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 7);
    WK->boss[3].setEm(133, -1, 1, 1, 1);
    WK->boss[3].setNoSuspend(1);
    WK->boss[3].setFindPL();
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r518_at11End, 0, -1, 1);
    CamCtrl.CutCall(41);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r518_at11End();
}

static void r518_at12End()
{
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    WK->boss[2].setNoSuspend(0);
    SceExit();
}

static void r518_at12()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 8);
    WK->boss[2].setEm(132, -1, 1, 1, 1);
    WK->boss[2].setNoSuspend(1);
    WK->boss[2].setFindPL();
    em = WK->boss[2].getPtr();
    if (em && IsGanado(em->id)) {
        ((cEmGanado*) em)->setEvtMotion(RARC(48), RARC(49), 0, 0);
    }
    StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r518_at12End, 0, -1, 1);
    CamCtrl.CutCall(42);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r518_at12End();
}

static void r518_at0()
{
    St5Mes(2, 0, 1);
    SceExit();
}

void R518Init()
{
    static const u8 hide[9] = { 37, 39, 31, 21, 33, 9, 16, 22, 23 };
    cEmWindow* w = 0;
    cEmBarrel* b;
    int i;

    WK = (R518Work*) MEM_CALLOC(sizeof(R518Work), 1, 13);
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        St5MissionRead();
    }
    pG->Debug_flg[3] |= 0x00200000;
    r518_areaInit();
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        EXEC(r518_start, 0);
    } else {
        SndBgmTblSet(0x518, 1);
        SndRoomBgmStart(0, 0);
    }
    if (RsfCheck(G_ROOM_ID, 4) == 0) {
        EmSetSub(0, 40, 0, WK->em);
    }
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        AT_EXEC(5, r518_at5);
    }
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        AT_EXEC(6, r518_at6);
    }
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        AT_EXEC(7, r518_at7);
    }
    if (RsfCheck(G_ROOM_ID, 4) == 0) {
        AT_EXEC(8, r518_at8);
        SeAtSetOnOff(3, 0);
    }
    if (RsfCheck(G_ROOM_ID, 6) == 0) {
        AT_EXEC(10, r518_at10);
    }
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        AT_EXEC(11, r518_at11);
    }
    if (RsfCheck(G_ROOM_ID, 8) == 0) {
        AT_EXEC(12, r518_at12);
    }
    if (getRoomEtcWindow(30, &w, 1) && w) {
        w->SetBreakModel();
        w->setTrans(0);
    }
    for (i = 0; i < 9; i++) {
        SmdSetTrans(hide[i], 0);
    }
    r518_lampOff();
    SceAtSetEnable(18, 0);
    SceAtSetEnable(38, 1);
    SceAtSetEnable(40, 1);
    SceAtSetEnable(41, 1);
    for (i = 46; i <= 48; i++) {
        SmdGetObjPtr(i)->setMove(1);
    }
    if (RsfCheck(G_ROOM_ID, 11) == 0) {
        AT_EXEC(27, r518_at27);
        r518_eff(7, 3);
    } else if (RsfCheck(G_ROOM_ID, 6) == 0) {
        SmdGetObjPtr(46)->pList->ang.z = -1.24f;
        r518_eff(8, 3);
        r518_gate1(1);
    }
    if (RsfCheck(G_ROOM_ID, 12) == 0) {
        AT_EXEC(28, r518_at28);
    }
    r518_eff(10, 4);
    if (RsfCheck(G_ROOM_ID, 13) == 0) {
        AT_EXEC(29, r518_at29);
    }
    r518_eff(12, 5);
    SmdGetObjPtr(47)->pList->ang.z = -1.24f;
    SmdGetObjPtr(48)->pList->ang.z = -1.24f;
    r518_eff(10, 4);
    r518_eff(12, 5);
    r518_gate2(1);
    AT_EXEC(30, r518_swing);
    if (RsfCheck(G_ROOM_ID, 15) == 0) {
        r518_eff(19, 6);
    } else {
        r518_lastGateNow();
    }
    r518_lampOff();
    if (pG->pl_type == 2) {
        Vec pos = { 0.0f, 0.0f, 0.0f };
        Vec ang = { 0.0f, 0.0f, 0.0f };

        WK->rope = SetObjSmd(RARC(35), RARC(36), &pos, &ang, 16, 1);
        if (WK->rope) {
            WK->rope->LightInfo.EnableMask = 4;
            WK->rope->motionSet(RARC(37), 10, 0, 1, 0);
            WK->rope->Motion.Seq_speed = 0.0f;
            WK->rope->setNoClip(1);
        }
    }
    SmdSetTrans(34, 0);
    for (i = 0; i < 64; i++) {
        b = 0;
        if (getRoomEtcDram(i, &b, 0) && b) {
            b->atari.offOba();
        }
    }
    if (RsfCheck(G_ROOM_ID, 11)) {
        r518_lampOn();
        SceAtSetEnable(49, 0);
    }
    AT_EXEC(0, r518_at0);
    if (pG->room_id_prev != 0x519 && RsfCheck(G_ROOM_ID, 14) && SysFlagChk(pG, 12)) {
        // continued from the save made at the last gate
        Vec pos = { 82984.0f, 10468.0f, 5357.0f };
        Vec ang = { 0.0f, -2.28f, 0.0f };

        pPL->setPos(&pos);
        pPL->setAng(&ang);
        r518_lampOn();
        r518_eff(22, 2);
        SeAtSetOnOff(3, 1);
        SceAtSetEnable(13, 1);
        SceAtSetEnable(14, 1);
        SceAtSetEnable(19, 1);
        setEm(64, -1, 1, 1, 1);
        setEm(65, -1, 1, 1, 1);
        setEm(66, -1, 1, 1, 1);
        setEm(97, -1, 1, 1, 1);
    }
    St5LadderInit(5);
    St5LadderInit(29);
}

void R518Main()
{
}
