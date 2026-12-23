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


// Room 5-0e (Separate Ways, PS2 only): the start of chapter 3, the castle roofs (r20b / r200 pieces). From the PS2 module
// st5_0.rel (0x1D6C0 .. 0x1EE18); the static names are ours. Room save flags: 0 = opening done, 1 = double door open,
// 2 = the opening was cancelled, 3 = first fight begun, 5 = autosave done. Room_flg[0] bit 1 = second wave out.

void EvtBlackBegin();   // event.cpp

static cEmWrap* r50e_wrap;

static void r50e_objects()
{
    static const u8 tbl[][2] = {
        {51, 53}, {70, 71}, {75, 76}, {80, 81}, {84, 87}, {89, 91}, {92, 97}, {99, 103}, {104, 107}, {109, 115},
        {118, 127}, {128, 131}, {145, 148}, {156, 161}
    };
    u32 i;
    int n;

    for (i = 0; i < sizeof(tbl) / sizeof(tbl[0]); i++) {
        for (n = tbl[i][0]; n < tbl[i][1]; n++) {
            SmdSetTrans(n, 1);
        }
    }
}

static void r50e_box(int no, int opened)
{
    switch (no) {
    case 134:
        OpenBoxMain(3, opened, 91, 135, -1, -1);
        break;
    case 137:
        OpenBoxMain(3, opened, 91, 136, -1, -1);
        break;
    case 132:
        OpenBoxMain(6, opened, 91, 137, -1, -1);
        break;
    case 135:
        OpenBoxMain(3, opened, 91, 138, -1, -1);
        break;
    case 144:
        OpenBoxMain(23, opened, 25, 158, 159, -1);
        break;
    }
}

static void r50e_openBox(int no)
{
    r50e_box(no, 0);
}

static void r50e_openedBox(int no)
{
    r50e_box(no, 1);
    SceExit();
}

static void r50e_start()
{
    SceSleep(1);
    SceEventStart(0);
    St5MissionRun(22);
    SceEventEnd(0);
    SceEventStart(0);
    EvtBlackBegin();   // black from the movie to the page of the chapter
    EvtMgr.EvtReadExec("event/evd/r50es00.evd", 0, 0);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        EvtMgr.EvtReadExec("event/evd/r50es01.evd", 0, 0);
    }
    St5PlPosSet(37424.0f, 0.0f, -37641.0f, -1.11f);
    SceEventEnd(0);
    St5Black();
    SceAtExecute(149);
    SceSleep(1);
    St5Black();
    SndBgmTblSet(0x50E, 1);
    SndRoomBgmStart(0, 0);
    SndRoomBgmStart(1, 0);
    SubScreenOpen(2, 1);
    SceSleep(1);
    while (!StaFlagChk(pG, STA_SSCRN_ENABLE)) {
        SceSleep(1);
    }
    SeAtSetOnOff(0, 1);
    SeAtSetOnOff(1, 1);
    SceExit();
}

static void r50e_wave2Set(int suspend)
{
    int i;

    for (i = 11; i <= 14; i++) {
        r50e_wrap[i].setEm(i, -1, 1, 1, 1);
        if (suspend) {
            r50e_wrap[i].setNoSuspend(1);
        }
    }
}

// Fight music while any Ganado is out, whether he has seen the player or not.
static void r50e_bgm()
{
    int on = 0;

    SceSleep(1);
    for (;;) {
        int alive = 0;
        u32 i;

        for (i = 0; i < EmMgr.getArrayNum(); i++) {
            cEm* em = EmMgr.fastAt(i);

            if (em->id >= 16 && em->id <= 32 && em->checkStatus(EM_STATUS_ACTIVE) && em->hp > 0 && em->isAlive()) {
                alive = 1;
            }
        }
        if (alive) {
            if (on == 0) {
                SndRoomStrStart(1, 0, 1);
                on = 1;
            }
        } else if (on) {
            SndRoomStrStop(3);
            on = 0;
        }
        SceSleep(1);
    }
}

static void r50e_doorEnd()
{
    int i;

    r50e_wrap[10].setFindPL();
    if (!(pG->Room_flg[0] & 0x40000000)) {
        r50e_wave2Set(0);
    }
    for (i = 10; i <= 14; i++) {
        r50e_wrap[i].setNoSuspend(0);
    }
    CamCtrl.Comeback(0);
    EXEC(r50e_bgm, 0);
    SceEventEnd(0);
    SceExit();
}

// The double door is opened from the other side.
static void r50e_door()
{
    cEmDoor* door0;
    cEmDoor* door1;
    Vec pos;

    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    SceEventStart(1);
    if (getRoomEtcDoor(3, &door0, 1)) {
        door0->setNormal();
    }
    if (getRoomEtcDoor(8, &door1, 1)) {
        door1->setNormal();
    }
    SceAtSetEnable(31, 0);
    RsfSet(G_ROOM_ID, 1);
    r50e_wrap[10].setEm(10, -1, 1, 1, 1);
    r50e_wrap[10].setNoSuspend(1);
    pos.x = 35340.0f;
    pos.y = 0.0f;
    pos.z = -23422.0f;
    r50e_wrap[10].setGoto(&pos, 1);
    SceSetEventCancel(1, (TaskFunc) r50e_doorEnd, 0, -1, 1);
    CamCtrl.CutCall(14);
    SceSleep(15);
    pG->Room_flg[0] |= 0x40000000;
    r50e_wave2Set(1);
    while (r50e_wrap[10].isAlive() && r50e_wrap[10].ckGoto()) {
        SceSleep(1);
    }
    SndCall(6, 5, 0, 0, 0, 0);
    r50e_wrap[10].setFindPL();
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50e_doorEnd();
}

// Ninety seconds, or all four treasures found, with few enemies left and the player out of the part of Room_flg[2] bit 6.
static void r50e_doorWait()
{
    int time = 5400;

    for (;;) {
        if (time) {
            time--;
        }
        if (!RmfFlagChk(pG, 70) && SceCountEmAlive(16, 32) < 5) {
            if (time == 0) {
                break;
            }
            if (ItfFlagChk(pG, 118) && ItfFlagChk(pG, 119) && ItfFlagChk(pG, 120) && ItfFlagChk(pG, 121)) {
                break;
            }
        }
        SceSleep(1);
    }
    EXEC(r50e_door, 0);
    SceExit();
}

static void r50e_fightEnd()
{
    int i;

    for (i = 0; i <= 8; i++) {
        r50e_wrap[i].setNoSuspend(0);
    }
    EXEC(r50e_doorWait, 0);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r50e_fight()
{
    Vec pos;
    int i;

    SceEventStart(1);
    RsfSet(G_ROOM_ID, 3);
    for (i = 0; i <= 8; i++) {
        r50e_wrap[i].setEm(i, -1, 1, 1, 1);
        r50e_wrap[i].setNoSuspend(1);
    }
    pos.x = 27253.0f;
    pos.y = 3215.0f;
    pos.z = -24624.0f;
    r50e_wrap[1].setGoto(&pos, 1);
    SndRoomStrStart(1, 0, 1);
    SceSetEventCancel(1, (TaskFunc) r50e_fightEnd, 0, -1, 1);
    CamCtrl.CutCall(13);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50e_fightEnd();
}

static void r50e_doorLocked()
{
    SndCall(6, 6, 0, 0, 0, 0);
    St5Mes(1, 0, 1);
    SceExit();
}

static void r50e_autosave()
{
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        RsfSet(G_ROOM_ID, 5);
        GameSave.save(pSaveData, -1);
    }
    SceExit();
}

// s00 cancelled skips s01; s01 goes black at its end.
static void Evt_R50ES00_Func(Event* e, u32)
{
    if (e->GetFuncType() == 3) {
        RsfSet(G_ROOM_ID, 2);
    }
}

static void Evt_R50ES01_Func(Event* e, u32)
{
    if (e->GetFuncType() == 2) {
        St5Black();
    }
}

void R50eInit()
{
    cEmDoor* a;
    cEmDoor* b;
    Vec pos;
    int first = RsfCheck(G_ROOM_ID, 0) == 0;

    r50e_wrap = (cEmWrap*) MEM_CALLOC(sizeof(cEmWrap) * 15, 1, 0xd);
    if (first) {
        St5MissionRead();
    }
    EmReadSearch((u8) GetEmIdFromList(0), 0, 0);
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        AT_EXEC(30, r50e_fight);
    }
    SceAtSetEnable(28, 0);
    SmdSetTrans(166, 0);
    pG->Room_flg[0] &= ~0x80000000;
    r50e_objects();
    if (getRoomEtcDoor(6, &a, 1)) {
        pos.x = 17000.0f;
        pos.y = 87.0f;
        pos.z = -3600.0f;
        a->setOpen(&pos, 0, 1, 1);
    }
    if (getRoomEtcDoor(7, &a, 1)) {
        pos.x = -1100.0f;
        pos.y = 0.0f;
        pos.z = -39000.0f;
        a->setOpen(&pos, 0, 1, 1);
    }
    SmdSetTrans(81, 0);
    SmdSetTrans(82, 1);
    SmdSetTrans(83, 1);
    SceAtSetEnable(27, 0);
    SceSetItemEvent(18, 134, 13, 6, (TaskFunc) r50e_openBox, (TaskFunc) r50e_openedBox, (void*) 134, 0);
    SceSetItemEvent(19, 137, 14, 9, (TaskFunc) r50e_openBox, (TaskFunc) r50e_openedBox, (void*) 137, 0);
    SceSetItemEvent(20, 132, 15, 8, (TaskFunc) r50e_openBox, (TaskFunc) r50e_openedBox, (void*) 132, 0);
    SceSetItemEvent(21, 135, 16, 7, (TaskFunc) r50e_openBox, (TaskFunc) r50e_openedBox, (void*) 135, 0);
    SceSetItemEvent(24, 144, 19, 11, (TaskFunc) r50e_openBox, (TaskFunc) r50e_openedBox, (void*) 144, 0);
    SmdSetTrans(161, 0);
    SetSstAddAreaFlag(0x800);
    if (first) {
        SeAtSetOnOff(0, 0);
        SeAtSetOnOff(1, 0);
        EvtMgr.SetFunc("evt_r60es00_func", (void*) Evt_R50ES00_Func);
        EvtMgr.SetFunc("evt_r60es01_func", (void*) Evt_R50ES01_Func);
        EXEC(r50e_start, 0);
    } else {
        SndBgmTblSet(0x50E, 1);
        EXEC(r50e_bgm, 0);
    }
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        if (getRoomEtcDoor(3, &a, 1)) {
            a->setCloseLock();
        }
        if (getRoomEtcDoor(8, &b, 1)) {
            b->setCloseLock();
        }
        AT_EXEC(31, r50e_doorLocked);
    }
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        AT_EXEC(32, r50e_autosave);
    }
    if (getRoomEtcDoor(3, &a, 1) && getRoomEtcDoor(8, &b, 1)) {
        a->setDoor(b);
    }
    SceAtSetEnable(4, 0);
    SceAtSetEnable(5, 0);
    SmdSetTrans(143, 0);
    RsfSet(G_ROOM_ID, 0);
    SceAtSetEnable(2, 0);
}

void R50eMain()
{
}
