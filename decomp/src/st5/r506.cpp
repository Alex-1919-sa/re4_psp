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

// Room 5-06 (Separate Ways, PS2 only): start of chapter 2 in the village (r101 of the disc 1), then the way back to the
// church (Scenario_flg 193). From the PS2 module st5_0.rel (0x148B8 .. 0x16800); the static names are ours.
// Room save flags: 0 .. 2 = pit (St5Pit), 3 .. 7 = item boxes, 10 = mission start shown, 11 = area 29 passed,
// 13 / 14 = r506s10 / r506s11 seen, 15 = list 133 came, 16 = second visit prepared.

void EvtBlackBegin();   // event.cpp

static cEmWrap r506_wrap[6];

static St5Pit r506_pit = { 49, 48, 141, 155, 17, 9, 30, 12, 1, 0.69f, -0.72999996f, 2000.0f, 95, 93, 94, 90, 91, 138, 0x04000000, 0x02000000 };

static const AtEffInfo r506_eff = { 1, {1, 0x2C}, {1, 0x2F}, {1, 0x2E}, {1, 0x2D}, {1, 0x20}, {1, 0x20}, {1, 0x2B}, {1, 0x2F} };

static void r506_boxOff(int no)
{
    cEm* em;

    if (getRoomEtc(no, (ETCMODEL_ID) 31, &em, 0)) {
        em->be_flag &= ~2;
        em->be_flag &= ~0x20;
        em->hp = 0;
    }
}

static void r506_areaInit()
{
    static const u8 off[] = { 7, 6, 0, 8, 26, 23 };
    cEmWindow* window;
    cEmDoor* door;
    u32 i;

    for (i = 0; i < sizeof(off); i++) {
        SceAtSetEnable(off[i], 0);
    }
    SmdSetTrans(35, 0);
    SmdSetTrans(32, 0);
    SmdSetTrans(33, 0);
    SmdSetTrans(34, 0);
    SmdSetTrans(50, 0);
    if (getRoomEtcWindow(5, &window, 1)) {
        window->SetEnableDamage(0);
        window->SetEnableFence(0, 0);
        window->SetAtariOff();
    }
    if (ScfFlagChk(pG, 193) == 0) {
        SceAtSetEnable(33, 0);
        SceAtSetEnable(28, 0);
        return;
    }
    SceAtSetEnable(27, 0);
    SceAtSetEnable(29, 0);
    SceAtSetEnable(32, 0);
    SceAtSetEnable(35, 0);
    if (getRoomEtcDoor(0, &door, 1)) {
        door->setCloseLock();
    }
    r506_boxOff(6);
    r506_boxOff(7);
    SceAtSetEnable(137, 0);
    SceAtSetEnable(138, 0);
    SceAtSetEnable(157, 0);
}

// Box 136: somebody comes in behind Ada.
static void r506_ambush()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 15);
    em = setEm(133, -1, 1, 1, 1);
    if (em == 0) {
        SceExit();
    }
    em->setNoSuspend(1);
    SceEventStart(0);
    while (pG->Status_flg[1] & 0x10000000) {
        SceSleep(1);
    }
    SceEventEnd(0);
    em->setNoSuspend(0);
    SceExit();
}

static void r506_box(int no, int opened)
{
    switch (no) {
    case 146:
        OpenBoxMain(0, opened, 25, 43, 44, -1);
        break;
    case 148:
        OpenBoxMain(0, opened, 26, 53, 54, -1);
        break;
    case 139:
        OpenBoxMain(0, opened, 26, 55, 56, -1);
        break;
    case 136:
        OpenBoxMain(11, opened, 24, 57, -1, -1);
        break;
    case 147:
        OpenBoxMain(16, opened, 27, 59, -1, 147);
        break;
    }
}

static void r506_openedBox(int no)
{
    r506_box(no, 1);
}

static void r506_openBox(int no)
{
    if (no == 136 && RsfCheck(G_ROOM_ID, 15) == 0) {
        EXEC(r506_ambush, 0);
    }
    r506_box(no, 0);
}

// Four more when few are left.
static void r506_at29()
{
    int alive;
    int i;

    RsfSet(G_ROOM_ID, 11);
    EmFarDelete(5, 6, 1, r506_wrap);
    alive = SceCountEmAlive(16, 32);
    if (alive <= 8) {
        for (i = alive <= 5 ? 107 : alive + 102; i <= 110; i++) {
            setEm(i, -1, 1, 1, 1);
            if (i < 110) {
                SceSleep(1);
            }
        }
    }
    SceExit();
}

static void r506_start()
{
    SceSleep(1);
    RsfSet(G_ROOM_ID, 10);
    SceEventStart(0);
    St5MissionRun(21);
    SceEventEnd(0);
    SceEventStart(0);
    EvtBlackBegin();   // black from the movie to the page of the chapter
    EvtMgr.EvtReadExec("event/evd/r506s00.evd", 0, 0);
    SceEventEnd(0);
    SceAtExecute(156);
    St5Black();
    SceSleep(1);
    St5Black();
    SndBgmTblSet(0x506, 1);
    SubScreenOpen(2, 1);
    SceExit();
}

static void r506_at33()
{
    RsfSet(G_ROOM_ID, 13);
    SceEventStart(0);
    EvtMgr.EvtReadExec("event/evd/r506s10.evd", 0, 0);
    SceEventEnd(0);
    SceExit();
}

static void r506_at28()
{
    RsfSet(G_ROOM_ID, 14);
    SceEventStart(0);
    EvtMgr.EvtReadExec("event/evd/r506s11.evd", 0, 0);
    SceEventEnd(0);
    St5Black();
    ScfFlagOn(pG, 190);
    SceAtExecute(34);
    SceExit();
}

// Room_flg 3 = somebody sees Ada, 4 = the battle stream plays.
static void r506_battleBgm()
{
    pG->Room_flg[0] &= ~0x08000000;
    for (;;) {
        if (SceCkFindPL(0) == 1) {
            pG->Room_flg[0] |= 0x10000000;
        } else {
            pG->Room_flg[0] &= ~0x10000000;
        }
        if (pG->Room_flg[0] & 0x10000000) {
            if (!(pG->Room_flg[0] & 0x08000000)) {
                pG->Room_flg[0] |= 0x08000000;
                SndStrReq(0, 69, 0x80000003, 0, 0, 0.0f);
                SceSleep(30);
            }
        } else if (pG->Room_flg[0] & 0x08000000) {
            pG->Room_flg[0] &= ~0x08000000;
            SndStrReq(0, 69, 4, 600, 0, 0.0f);
            SceSleep(30);
        }
        SceSleep(1);
    }
}

void R506Init()
{
    static const u8 gone[] = { 89, 94, 114, 107, 108, 109, 110, 133, 101, 102, 104, 105, 111, 112, 113, 124 };
    static const u8 list[] = { 101, 102, 104, 105, 89, 94 };

    memset(r506_wrap, 0, sizeof(r506_wrap));
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        St5MissionRead();
    }
    pG->Status_flg[2] |= 0x1000;
    r506_areaInit();
    if (RsfCheck(G_ROOM_ID, 10)) {
        SndBgmTblSet(0x506, 1);
        SndRoomBgmStart(0, 0);
    }
    if (ScfFlagChk(pG, 193) == 0) {
        EmReadSearch(40, 0, 0);
        if (RsfCheck(G_ROOM_ID, 10) == 0) {
            EXEC(r506_start, 0);
        }
        if (RsfCheck(G_ROOM_ID, 11) == 0) {
            AT_EXEC(29, r506_at29);
        }
        if (!St5EmDeadChk(114)) {
            setEm(114, -1, 1, 1, 1);
        }
        SceAtSetEnable(35, 0);
        EXEC(r506_battleBgm, 0);
        St5EmSub(r506_wrap, list, 0, 3, 0);
        if (RsfCheck(G_ROOM_ID, 11) == 0) {
            St5EmSub(r506_wrap, list, 4, 5, 0);
        }
    } else {
        if (RsfCheck(G_ROOM_ID, 16) == 0) {
            RsfSet(G_ROOM_ID, 16);
            St5EmDeadList(gone, sizeof(gone));
        }
        if (RsfCheck(G_ROOM_ID, 13) == 0) {
            AT_EXEC(33, r506_at33);
        }
        if (RsfCheck(G_ROOM_ID, 14) == 0) {
            AT_EXEC(28, r506_at28);
        }
    }
    SceSetItemEvent(10, 146, 3, 8, r506_openBox, r506_openedBox, (void*) 146, 0);
    SceSetItemEvent(11, 147, 4, 6, r506_openBox, r506_openedBox, (void*) 147, 0);
    SceSetItemEvent(13, 148, 5, 9, r506_openBox, r506_openedBox, (void*) 148, 0);
    SceSetItemEvent(14, 136, 6, 11, r506_openBox, r506_openedBox, (void*) 136, 0);
    SceSetItemEvent(15, 139, 7, 10, r506_openBox, r506_openedBox, (void*) 139, 0);
    St5PitInit(&r506_pit);
    EatMgr.registEffInfo(EAT_ET_ROOM0, (AtEffInfo*) &r506_eff);
}

void R506Main()
{
    St5PitMain(&r506_pit);
}
