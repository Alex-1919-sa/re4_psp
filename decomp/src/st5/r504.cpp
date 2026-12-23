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

// Room 5-04 (Separate Ways, PS2 only): the village again (as r500). Twice: on the way from r506 (chapter 2) and, once
// Scenario_flg 193 is set, on the way back with the military base's Ganados. From the PS2 module st5_0.rel (0x11678 ..
// 0x13318); the static names are ours.
// Room save flags: 0 = list 24 came, 1 = the villagers saw Ada, 2 = the big one of em[0] is dead, 3 = the second group was
// shown, 4 = first visit's enemies, 5 = second visit's, 6 / 7 / 8 = ladder 5 / 6 / 7 down, 9 = area 29 passed.

struct R504Work {
    cEmWrap em;         // list 25
    cEmWrap sub[13];
    cObjLadder* ladder[3];
};

static R504Work* r504_work;

#define WK r504_work

// List entries of sub[]
static const u8 r504_list[13] = { 40, 41, 26, 27, 30, 34, 35, 36, 68, 76, 42, 43, 77 };

static void r504_sub(int first, int last)
{
    int i;

    for (i = first; i <= last; i++) {
        EmSetSub(i, r504_list[i], 0, WK->sub);
    }
}

static void r504_areaInit()
{
    static const u8 off[] = { 4, 21, 24, 23, 26, 7, 8, 15, 19 };
    cEmWindow* window;
    u32 i;

    for (i = 0; i < sizeof(off); i++) {
        SceAtSetEnable(off[i], 0);
    }
    if (getRoomEtcWindow(0, &window, 1)) {
        window->SetBreakModel();
    }
    if (getRoomEtcWindow(10, &window, 1)) {
        window->SetBreakModel();
    }
    if (ScfFlagChk(pG, 193) == 0) {
        SceAtSetEnable(33, 0);
        SceAtSetEnable(29, 0);
    } else {
        SceAtSetEnable(28, 0);
    }
}

// ---- first visit -----------------------------------------------------------------------------------------------------------

static const u8 r504_first[] = { 20, 21, 22, 23, 28, 31, 52, 67, 74, 79 };

static void r504_firstEm()
{
    u32 i;

    RsfSet(G_ROOM_ID, 4);
    for (i = 0; i < sizeof(r504_first); i++) {
        setEm(r504_first[i], -1, 1, 1, 1);
    }
}

static void r504_at28()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 0);
    em = setEm(24, -1, 0, 1, 1);
    if (RsfCheck(G_ROOM_ID, 1) && em) {
        ((cEmGanado*) em)->setFindPL();
    }
    SceExit();
}

// List 67 sees Ada: the others know too.
static void r504_watch()
{
    int i;

    SceSleep(1);
    while (!St5CkFindPL(67)) {
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 1);
    for (i = 21; i <= 24; i++) {
        St5FindPL(i);
    }
    SceExit();
}

// ---- second visit ----------------------------------------------------------------------------------------------------------

// The body can be looked at.
static void r504_lookBody()
{
    cEm* em = WK->em.getPtr();

    if (em == 0) {
        SceExit();
    }
    CamCtrl.StartLookDownEm(em);
    SceEventStart(1);
    em->setNoSuspend(1);
    St5Mes(23, 32, 1);
    SceEventEnd(0);
    CamCtrl.EndLookDownEm();
    SceExit();
}

static void r504_bossDead(cEm* em)
{
    static Vec area[4] = {
        { 750.0f, 0.0f, -750.0f }, { 750.0f, 0.0f, 750.0f }, { -750.0f, 0.0f, 750.0f }, { -750.0f, 0.0f, -750.0f }
    };

    if (em && em != errEm) {
        em->setNoSuspend(0);
        while (em->checkStatus(5)) {
            SceSleep(1);
        }
    }
    RsfSet(G_ROOM_ID, 2);
    SceAtCreateExecAt(em, area, 1000.0f, 1, 8, 1, 1, 0.0f, 0.0f, 1, 0x12, (TaskFunc) r504_lookBody, 0, 2);
    SceExit();
}

static void r504_secondEm()
{
    int alive;

    if (RsfCheck(G_ROOM_ID, 4) && RsfCheck(G_ROOM_ID, 5) == 0) {   // the first visit's are gone
        u32 i;

        St5EmDead(24);
        for (i = 0; i < sizeof(r504_first); i++) {
            St5EmDead(r504_first[i]);
        }
    }
    RsfSet(G_ROOM_ID, 5);
    setEm(54, -1, 1, 1, 1);
    setEm(129, -1, 1, 1, 1);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        cEm* em;

        WK->em.setEm(25, -1, 1, 1, 1);
        em = WK->em.getPtr();
        if (em && em != errEm) {
            em->setNoItem();
            SceExecLinkEmDead(em, 0x12, (TaskFunc) r504_bossDead, em, 0);
        }
    }
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        r504_sub(0, 1);
        return;
    }
    if (RsfCheck(G_ROOM_ID, 9) && pG->room_id_prev == 0x506) {
        r504_sub(10, 12);
        alive = SceCountEmAlive(0x64, -1);
        if (alive <= 8) {
            r504_sub(alive <= 1 ? 2 : alive + 1, 9);
        }
        return;
    }
    r504_sub(2, 9);
    if (RsfCheck(G_ROOM_ID, 9)) {
        alive = SceCountEmAlive(0x64, -1);
        if (alive <= 8) {
            r504_sub(alive < 7 ? 10 : alive + 4, 12);
        }
    }
}

static void r504_bossPos(int back)
{
    static Vec pos[2] = { { -14177.0f, 2709.0f, 33600.0f }, { -12484.0f, 676.0f, 14025.0f } };
    static Vec ang[2] = { { 0.0f, 2.91f, 0.0f }, { 0.0f, -0.16f, 0.0f } };

    WK->em.setPos(&pos[back]);
    WK->em.setAng(&ang[back]);
    WK->em.setRno(1, 0);
}

static void r504_noSuspend(int on)
{
    int i;

    WK->em.setNoSuspend(on);
    for (i = 2; i <= 9; i++) {
        WK->sub[i].setNoSuspend(on);
    }
}

// Area 33: the group is shown, its big one leaves for the church.
static void r504_at33()
{
    static Vec goto6 = { -8150.0f, 0.0f, 5330.0f };
    static Vec goto0 = { -14177.0f, 2709.0f, 33600.0f };
    Vec pos = { 12180.0f, 0.0f, -3295.0f };
    Vec ang = { 0.0f, -1.25f, 0.0f };
    int i;

    RsfSet(G_ROOM_ID, 3);
    WK->sub[0].destroy();
    WK->sub[1].destroy();
    r504_sub(2, 9);
    r504_noSuspend(1);
    SceEventStart(0);
    SndStrReq(1, 278, 0x80000003, 0, 0, 0.0f);
    CamCtrl.CutCall(29);
    WK->sub[6].setGoto(&goto6, 15);
    while (WK->sub[6].ckGoto()) {
        SceSleep(1);
    }
    WK->sub[6].setGoto(&pPL->pos, 8);
    while (WK->sub[6].ckGoto() == 8) {
        SceSleep(1);
    }
    WK->em.setGoto(&goto0, 15);
    for (i = 2; i <= 9; i++) {
        if (i != 6) {
            WK->sub[i].setFindPL();
        }
    }
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    pPL->setPos(&pos);
    pPL->setAng(&ang);
    r504_noSuspend(0);
    r504_bossPos(0);
    SceExit();
}

static void r504_secondStart()
{
    int i;

    SceSleep(1);
    for (i = 2; i <= 9; i++) {
        WK->sub[i].setFindPL();
    }
    if (RsfCheck(G_ROOM_ID, 9)) {
        for (i = 10; i <= 12; i++) {
            WK->sub[i].setFindPL();
        }
    }
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        r504_bossPos(pG->room_id_prev == 0x506);
    }
    SceExit();
}

static void r504_at29()
{
    int alive;
    int i;

    RsfSet(G_ROOM_ID, 9);
    EmFarDelete(6, 13, 1, WK->sub);
    alive = SceCountEmAlive(0x64, -1);
    if (alive <= 8) {
        for (i = alive < 7 ? 10 : alive + 4; i <= 12; i++) {
            r504_sub(i, i);
            if (i < 12) {
                SceSleep(1);
            }
        }
    }
    SceExit();
}

// ---- areas, sound -----------------------------------------------------------------------------------------------------------

static void r504_at0()
{
    SndCall(6, 38, 0, 0, 0, 0);
    St5Mes(0, 0, 1);
    SceExit();
}

static void r504_at25()
{
    SceUpCut(1, 14, 40, 4);
    CamCtrl.Comeback(0);
    SceExit();
}

static void r504_battleBgm()
{
    while (SceCkFindPL(0) != 1) {
        SceSleep(1);
    }
    SndRoomStrStart(1, 3, 1);
    while (SceCountEmAliveGanado() != 0) {
        SceSleep(1);
    }
    SndRoomStrStop(3);
    SceExit();
}

// ---- room ------------------------------------------------------------------------------------------------------------------

void R504Init()
{
    Vec pos = { -2880.0f, 1550.0f, 2810.0f };
    int i;

#line 60 "D:/ps2/Bio4/Prog/r504.cpp"
    r504_work = (R504Work*) MEM_CALLOC(sizeof(R504Work), 1, 0xd);
    r504_areaInit();
    if (ScfFlagChk(pG, 193) == 0) {
        EmReadSearch(21, 0, 0);
        if (RsfCheck(G_ROOM_ID, 0) == 0) {
            AT_EXEC(28, r504_at28);
        }
        if (RsfCheck(G_ROOM_ID, 1) == 0) {
            EXEC(r504_watch, 0);
        }
        r504_firstEm();
    } else {
        EmReadSearch(0x64, 0, 0);
        if (RsfCheck(G_ROOM_ID, 3) == 0) {
            AT_EXEC(33, r504_at33);
        } else {
            EXEC(r504_secondStart, 0);
        }
        if (RsfCheck(G_ROOM_ID, 9) == 0) {
            AT_EXEC(29, r504_at29);
        }
        r504_secondEm();
    }
    AT_EXEC(0, r504_at0);
    AT_EXEC(25, r504_at25);
    SndCall(6, 88, &pos, 0, 0, 0);
    EXEC(r504_battleBgm, 0);
    for (i = 0; i < 3; i++) {
        WK->ladder[i] = St5LadderInit(5 + i);
    }
    EvtMgr.SetEmWindowFcv(RARC(48), RARC(49), RARC(50));
    for (i = 0; i < 3; i++) {
        if (WK->ladder[i] && RsfCheck(G_ROOM_ID, 6 + i)) {
            WK->ladder[i]->setDowned();
        }
    }
}

void R504Main()
{
    int i;

    for (i = 0; i < 3; i++) {
        if (WK->ladder[i]) {
            if (WK->ladder[i]->getStatus()) {
                RsfSet(G_ROOM_ID, 6 + i);
            } else {
                RsfClear(G_ROOM_ID, 6 + i);
            }
        }
    }
}
