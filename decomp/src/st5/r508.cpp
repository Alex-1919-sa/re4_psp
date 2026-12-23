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

#include "act_btn.h"
#include "obj00.h"
#include "objGondola.h"
#include "stage.h"

// Room 5-08 (Separate Ways, PS2 only): the cable car (r10f of the disc 1): the power key, the ride, the door to the
// church side. From the PS2 module st5_0.rel (0x182C0 .. 0x1AA40); the static names are ours.
// Room save flags: 0 = ridden once, 1 .. 4 = item boxes, 5 = saved, 7 = arrival seen, 8 = power on, 9 = door 1 open,
// 10 = no battle music.

struct R508Work {
    int timer;
    cObjGondola* gondola[10];
    int idx;     // gondola Ada rides
};

static R508Work* r508_work;

static const s8 r508_smd[] = { 9, 24, 37, 40, 43, 44, 46 };     // the machines the power moves
static const s8 r508_group[] = { 10, 41, 42, 45 };

static void r508_getOff(int side);

static void r508_machines(int on)
{
    u32 i;
    cObj* o;

    for (i = 0; i < 10; i++) {
        if (on) {
            r508_work->gondola[i]->be_flag |= 0x20;
        } else {
            r508_work->gondola[i]->be_flag &= ~0x20;
        }
    }
    for (i = 0; i < sizeof(r508_smd); i++) {
        o = SmdGetObjPtr(r508_smd[i]);
        if (on) {
            o->be_flag |= 0x20;
        } else {
            o->be_flag &= ~0x20;
        }
    }
    for (i = 0; i < sizeof(r508_group); i++) {
        for (o = SmdGetGroupObjPtr(r508_group[i]); o != 0; o = SmdGetGroupNext(o)) {
            if (on) {
                o->be_flag |= 0x20;
            } else {
                o->be_flag &= ~0x20;
            }
        }
    }
    SmdGetObjPtr(9)->pModelInfo->flagsDC = on;
}

static void r508_noSuspend(int on)
{
    int i;

    for (i = 0; i < 10; i++) {
        if (r508_work->gondola[i] != 0) {
            r508_work->gondola[i]->setNoSuspend(on);
        }
    }
}

static void r508_powerOn()
{
    RsfSet(G_ROOM_ID, 8);
    r508_machines(1);
}

// No power: everything stops once it is in place.
static void r508_powerOff()
{
    while (r508_work->timer != 60) {
        r508_work->timer++;
        SceSleep(1);
    }
    r508_machines(0);
    SceExit();
}

static void r508_seOn()
{
    SeAtSetOnOff(0, 1);
    SeAtSetOnOff(1, 1);
    SeAtSetOnOff(2, 1);
    SeAtSetOnOff(3, 1);
}

static void r508_getOn(int side)
{
    Vec pos[2] = { {22720.641f, 10254.28f, -35939.129f}, {22720.641f, -18215.59f, -150858.22f} };
    Vec ang;
    Vec zero;
    Vec rot;
    cObj* obj;
    int i;
    int cut;

    if (RsfCheck(G_ROOM_ID, 8) == 0) {
        St5Mes(5, 0, 1);
        SceExit();
    }
    if (side != 0) {
        RsfSet(G_ROOM_ID, 10);
    }
    pG->Stop_flg |= 0x80000000;
    SceSleep(1);
    pG->Stop_flg &= ~0x80000000;
    SceEventStart(0);
    SndStrReq(1, 0xE1, 0x80000003, 0, 0, 0.0f);
    pPL->setNoSuspend(1);
    pPL->setPos(&pos[side]);
    ang.x = 0.0f;
    ang.y = 1.5707964f;
    ang.z = 0.0f;
    pPL->setAng(&ang);
    pPL->motionSet(RARC(41), 3, 0, 0x201, 0);
    zero.x = zero.y = zero.z = 0.0f;
    rot.x = rot.y = rot.z = 0.0f;
    obj = SetObj00(RARC(35), RARC(36), &zero, &rot);
    obj->setNoSuspend(1);
    MotSetObj00(obj, side == 0 ? RARC(42) : RARC(46), 1, 0);
    while (!(MotionGetState(pPL) & 4)) {
        SceSleep(1);
    }
    for (i = 0; i < 10; i++) {
        if (r508_work->gondola[i] != 0) {
            r508_work->gondola[i]->setMoveMotion(i == 0 ? RARC(37) : RARC(38), (u16) ((i * 450 + (side == 0 ? 150 : 400)) % 4500));
            r508_work->gondola[i]->setNoSuspend(1);
        }
    }
    rot.x = 0.0f;
    rot.z = 0.0f;
    if (side == 0) {
        cut = 6;
        r508_work->idx = 1;
        rot.y = 1.5707964f;
        SeAtSetOnOff(4, 1);
    } else {
        cut = 5;
        r508_work->idx = 4;
        rot.y = -1.5707964f;
    }
    r508_work->gondola[r508_work->idx]->setRidePL();
    pPL->setAng(&rot);
    CamCtrl.CutCall(cut);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    FadeSetW(0, 10, 0, 0);
    while (Fade[0].flags & 1) {
        SceSleep(1);
    }
    r508_noSuspend(0);
    CamCtrl.Comeback(0);
    obj->setNoSuspend(0);
    ObjMgr.destroy(obj);
    SeAtSetOnOff(4, 0);
    pPL->setNoSuspend(0);
    SceEventEnd(0);
    r508_getOff(side == 0);
    SceExit();
}

// The battle music while somebody has seen Ada, until save flag 10.
static void r508_battleBgm()
{
    int i;

    for (;;) {
        while (SceCkFindPL(0) == 0) {
            if (RsfCheck(G_ROOM_ID, 10)) {
                SceExit();
            }
            SceSleep(1);
        }
        SndRoomStrStart(1, 3, 1);
        while (SceCountEmAliveGanado() != 0 && RsfCheck(G_ROOM_ID, 10) == 0) {
            SceSleep(1);
        }
        SndRoomStrStop(3);
        for (i = 0; i < 90; i++) {
            if (RsfCheck(G_ROOM_ID, 10)) {
                SceExit();
            }
            SceSleep(1);
        }
    }
}

static void r508_getOff(int side)
{
    Vec pos[2] = { {24750.641f, 10254.28f, -35129.551f}, {24892.949f, -18215.59f, -149970.91f} };
    Vec ang;
    Vec zero;
    Vec rot;
    cObj* obj;

    SceAtSetEnable(9, 0);
    SceEventStart(0);
    SndStrReq(1, 0xE2, 0x80000003, 0, 0, 0.0f);
    pPL->setNoSuspend(1);
    pPL->setPos(&pos[side]);
    ang.x = 0.0f;
    ang.y = -1.5707964f;
    ang.z = 0.0f;
    pPL->setAng(&ang);
    pPL->motionSet(RARC(45), 3, 0, 0x201, 0);
    zero.x = zero.y = zero.z = 0.0f;
    rot.x = rot.y = rot.z = 0.0f;
    obj = SetObj00(RARC(35), RARC(36), &zero, &rot);
    obj->setNoSuspend(1);
    MotSetObj00(obj, side == 0 ? RARC(42) : RARC(46), 1, 0);
    FadeSetW(0x80000000, 10, 0, 0);
    while (!(MotionGetState(pPL) & 4)) {
        SceSleep(1);
    }
    obj->setNoSuspend(0);
    ObjMgr.destroy(obj);
    pPL->setNoSuspend(0);
    if (side == 0) {
        ang.x = 0.0f;
        ang.y = -0.35f;
        ang.z = 0.0f;
        pPL->setAng(&ang);
    }
    SceEventEnd(0);
    r508_work->gondola[r508_work->idx]->setGetOffPL();
    RsfSet(G_ROOM_ID, 0);
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        RsfSet(G_ROOM_ID, 5);
        GameSave.save(pSaveData, -1);
    }
    if (side != 0) {
        RsfClear(G_ROOM_ID, 10);
        EXEC(r508_battleBgm, 0);
    }
}

// Action button success of r508s00.
static void r508_succeed()
{
    pG->Room_flg[0] |= 0x80000000;
}

// The rock on the way in: guard in time, or die (Room_flg 8 = second try, 5 = which buttons).
static void r508_s00Func(Event* e)
{
    switch (e->GetFuncType()) {
    case 0:
        if (pG->Room_flg[0] & 0x00800000) {
            e->FlgOnStatus(3);
            e->SetEvtCancelCut(2);
            e->RunEvtCancel();
            e->CancelNoSet();
        }
        break;
    case 1:
        switch (e->GetNowCut()) {
        case 3:
            e->CancelNoSet();
        case 4:
            SpfFlagOff(pG, SPF_ACTBTN);
            if (!(pG->Room_flg[0] & 0x80000000)) {
                DpfFlagOff(pG, DPF_MESSAGE);
                ActBtn.set(ACT_GUARD, 5, (void*) r508_succeed, 0, ACTCTR_ENFORCE_EXEC | ACTCTR_EXACT_KEY,
                           (pG->Room_flg[0] & 0x04000000) ? DISP_L_R : DISP_A_B, ACT_FUNC_NORMAL, 0);
            } else {
                e->CancelSet();
            }
            break;
        }
        break;
    case 3:
        if (!(e->StatusFlag & 0x4000)) {
            pG->Room_flg[0] |= 0x00800000;
        }
        break;
    }
}

static void r508_s01Func(Event* e)
{
}

static void r508_start()
{
    Vec pos;
    Vec ang;

    if (RsfCheck(G_ROOM_ID, 7)) {
        SndBgmTblSet(0x508, RsfCheck(0x50B, 1) ? 2 : 1);
        if (pG->room_id_prev == 0x50A) {
            RsfSet(G_ROOM_ID, 10);
        } else {
            EXEC(r508_battleBgm, 0);
        }
        SceExit();
    }
    SceSleep(1);
    RsfSet(G_ROOM_ID, 7);
    pos.x = 4100.0f;
    pos.y = -16741.0f;
    pos.z = -109100.0f;
    pPL->setPos(&pos);
    ang.x = 0.0f;
    ang.y = 2.07f;
    ang.z = 0.0f;
    pPL->setAng(&ang);
    if (Rnd() & 0x80) {
        pG->Room_flg[0] |= 0x04000000;
    } else {
        pG->Room_flg[0] &= ~0x04000000;
    }
    if (!SysFlagChk(pG, SYS_START_EVT_SKIP)) {
        SceEventStart(0);
        SysFlagOn(pG, SYS_SCREEN_STOP);
        EvtMgr.EvtReadExec("event/evd/r508s00.evd", 0, 32);
        if (pG->Room_flg[0] & 0x00800000) {
            EvtMgr.EvtReadExec("event/evd/r508s00c.evd", 0, 32);
        }
        SysFlagOn(pG, SYS_SCREEN_STOP);
        if (pG->Room_flg[0] & 0x80000000) {
            EvtMgr.EvtReadExec("event/evd/r508s01.evd", 0, 32);
        } else {
            SysFlagOff(pG, SYS_START_EVT_SKIP);
            EvtMgr.EvtReadExec("event/evd/r508s02.evd", 0, 2);
            for (;;) {
                SceSleep(1);
            }
        }
        St5Black();
        FadeSetW(0x80000001, 15, 0, 0);
        SceEventEnd(0);
    }
    SndBgmTblSet(0x508, 1);
    if (pG->room_id_prev == 0x50A) {
        RsfSet(G_ROOM_ID, 10);
    } else {
        EXEC(r508_battleBgm, 0);
    }
    SceExit();
}

static void r508_powerEnd(int done)
{
    if (done == 0) {
        EstSet(0, -1, 0, 0, EFF_ROOM, 3, 1, 2, 0, 0);
        r508_powerOn();
        r508_seOn();
    }
    CamCtrl.Comeback(0);
    r508_noSuspend(0);
    SceEventEnd(0);
    SceExit();
}

// The power key (item 142) in the panel.
static void r508_power()
{
    while (ItemMgr.check(142) != 1) {
        SceSleep(1);
    }
    SceAtSetEnable(15, 0);
    SceAtSetEnable(16, 0);
    SceAtSetEnable(7, 1);
    SceAtSetEnable(8, 1);
    SceAtDataSet_exec(7, SCE_LEVEL10, 0, (TaskFunc) r508_getOn, 0, 1);
    SceAtDataSet_exec(8, SCE_LEVEL10, 0, (TaskFunc) r508_getOn, (void*) 1, 1);
    SceSetEventCancel(1, (TaskFunc) r508_powerEnd, 0, -1, 1);
    SceEventStart(1);
    ScfFlagOn(pG, 192);
    r508_noSuspend(1);
    CamCtrl.CutCall(19);
    SceSleep(20);
    EstSet(0, -1, 0, 0, EFF_ROOM, 3, 1, 2, 0, 0);
    SceSleep(1);
    RoomSeCall(16, 0, 0, 0, 0);
    St5Mes(4, 32, 1);
    SceMesWait();
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    CamCtrl.CutCall(20);
    SceSleep(30);
    r508_powerOn();
    r508_seOn();
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r508_powerEnd(1);
    SceExit();
}

static void r508_doorKey()
{
    while (ItemMgr.check(129) != 1) {
        SceSleep(1);
    }
    St5KeyOn(131);
    RsfSet(G_ROOM_ID, 9);
    SceAtDataReset(1);
    RoomSeCall(1, 0, 0, 0, 0);
    St5Mes(3, 0, 1);
    SceExit();
}

static void r508_panel()
{
    St5Mes(1, 0, 1);
    if (ItemMgr.num(142) == 1) {
        St5Black();
        SubScreenOpen(SS_OPEN_ITEM, SS_ATTR_EVENT);
    }
    SceExit();
}

static void r508_door()
{
    RoomSeCall(0, 0, 0, 0, 0);
    St5Mes(2, 0, 1);
    if (ItemMgr.num(129) == 1) {
        St5Black();
        SubScreenOpen(SS_OPEN_ITEM, SS_ATTR_EVENT);
    }
    SceExit();
}

static void r508_locker(int id)
{
    OpenBoxMain(0, 0, 28, 0xFFFFFFFF, id, -1);
}

static void r508_lockerOpened(int id)
{
    OpenBoxMain(0, 1, 28, 0xFFFFFFFF, id, -1);
    SceExit();
}

static void r508_chest(int id)
{
    OpenBoxMain(3, 0, 91, id, 0xFFFFFFFF, -1);
}

static void r508_chestOpened(int id)
{
    OpenBoxMain(3, 1, 91, id, 0xFFFFFFFF, -1);
    SceExit();
}

static void r508_at24()
{
    int i;

    for (i = 0; i < 86; i++) {
        SceSleep(1);
    }
    SceAtSetEnable(25, 1);
    SceExit();
}

static void r508_locked(int no)
{
    switch (no) {
    case 0:
        RoomSeCall(17, 0, 0, 0, 0);
        St5Mes(0, 0, 1);
        break;
    case 1:
        RoomSeCall(7, 0, 0, 0, 0);
        St5Mes(8, 0, 1);
        break;
    case 2:
        RoomSeCall(17, 0, 0, 0, 0);
        St5Mes(7, 0, 1);
        break;
    }
    SceExit();
}

// The enemies of the way back: four of the seven, then the fixed ones.
static void r508_enemies()
{
    static const u8 list[7] = { 2, 0, 1, 29, 32, 33, 51 };
    static const u8 list2[5] = { 53, 59, 39, 38, 37 };
    cEmWrap one;
    cEmWrap wrap[7];
    int alive = 0;
    int i;

    for (i = 0; i < 7; i++) {
        wrap[i].setEm(list[i], -1, 1, 1, 1);
        if (wrap[i].isActive()) {
            alive++;
        }
    }
    alive -= 4;
    for (i = 0; i < 7 && alive > 0; i++) {
        if (wrap[i].isActive()) {
            wrap[i].destroy();
            alive--;
        }
    }
    for (i = 0; i < 5; i++) {
        one.setEm(list2[i], -1, 0, 1, 1);
    }
    SceExit();
}

static void r508_keyItem()
{
    while (!ItfFlagChk(pG, 122)) {
        SceSleep(1);
    }
    ScfFlagOn(pG, 191);
    SceExit();
}

void R508Init()
{
    Vec pos = {0.0f, -1000.0f, 0.0f};
    Vec rot = {0.0f, 0.0f, 0.0f};
    MOTION_INFO* m;
    cEmWindow* win;
    u32 i;

    r508_work = (R508Work*) MEM_CALLOC(sizeof(R508Work), 1, 0xd);
    WireSetMot(2, 0, 0, 0, 0, 0, 0, RARC(54), PL_ARC_PTR(pG->pPlayer, 146));
    m = (MOTION_INFO*) MEM_CALLOC(sizeof(MOTION_INFO) * 10, 1, 0xd);
    for (i = 0; i < 10; i++) {
        cObjGondola* g = (cObjGondola*) SetGondola(RARC(35), RARC(36), &pos, &rot);

        r508_work->gondola[i] = g;
        if (g != 0) {
            g->setMoveMotion(RARC(38), (u16) (i * 450));
            if (m != 0) {
                g->setSubMotion(m, RARC(50), RARC(51));
                m++;
            }
        }
    }
    EXEC(r508_keyItem, 0);
    SceAtSetActColor(20, 1);
    SceAtSetEnable(25, 0);
    AT_EXEC(24, r508_at24);
    SceAtDataSet_exec(0, SCE_LEVEL10, 0, (TaskFunc) r508_locked, 0, 1);
    SceAtDataSet_exec(2, SCE_LEVEL10, 0, (TaskFunc) r508_locked, (void*) 1, 1);
    SceAtDataSet_exec(3, SCE_LEVEL10, 0, (TaskFunc) r508_locked, (void*) 2, 1);
    SceAtSetEnable(7, 1);
    SceAtSetEnable(8, 1);
    SceAtDataSet_exec(7, SCE_LEVEL10, 0, (TaskFunc) r508_getOn, 0, 1);
    SceAtDataSet_exec(8, SCE_LEVEL10, 0, (TaskFunc) r508_getOn, (void*) 1, 1);
    if (RsfCheck(G_ROOM_ID, 8)) {
        r508_powerOn();
        SceAtSetEnable(15, 0);
        SceAtSetEnable(16, 0);
        EstSet(0, -1, 0, 0, EFF_ROOM, 3, 1, 2, 0, 0);
    } else {
        EXEC(r508_powerOff, 0);
        AT_EXEC(15, r508_panel);
        AT_EXEC(16, r508_panel);
        EXEC(r508_power, 0);
        EXEC(r508_doorKey, 0);
        SeAtSetOnOff(0, 0);
        SeAtSetOnOff(1, 0);
        SeAtSetOnOff(2, 0);
        SeAtSetOnOff(3, 0);
        SeAtSetOnOff(4, 0);
    }
    SceAtSetEnable(22, 0);
    if (RsfCheck(G_ROOM_ID, 9)) {
        SceAtSetEnable(1, 1);
        if (ItemMgr.num(142) == 1) {
            EXEC(r508_enemies, 0);
        }
    } else {
        AT_EXEC(1, r508_door);
    }
    EvtMgr.SetFunc("evt_r608s00_func", (void*) r508_s00Func);
    EvtMgr.SetFunc("evt_r608s01_func", (void*) r508_s01Func);
    EXEC(r508_start, 0);
    SceSetItemEvent(10, 129, 1, 13, (TaskFunc) r508_locker, (TaskFunc) r508_lockerOpened, (void*) 53, 0);
    SceSetItemEvent(11, 142, 2, 15, (TaskFunc) r508_locker, (TaskFunc) r508_lockerOpened, (void*) 54, 0);
    SceSetItemEvent(12, 141, 3, 14, (TaskFunc) r508_locker, (TaskFunc) r508_lockerOpened, (void*) 56, 0);
    if (getRoomEtcWindow(12, &win, 1)) {
        win->SetBreakModel();
    }
    SceSetItemEvent(14, 135, 4, 16, (TaskFunc) r508_chest, (TaskFunc) r508_chestOpened, (void*) 94, 0);
}

void R508Main()
{
}
