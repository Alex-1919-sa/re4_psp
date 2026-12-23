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


#include "emBarred.h"

// Room 5-0f (Separate Ways, PS2 only): the cage trap and the portcullis with the emblem lock (r20c of the disc 1, the cage
// part is the same script). From the PS2 module st5_0.rel (0x1EFF8 .. 0x20F40); the static names are ours.
// Room save flags: 0 = lock examined, 3 = cage down, 4 = portcullis opened with the emblem, 6 = only one enemy at a time.

struct R50fGate {
    cObj* obj;
    f32 y;          // closed height
    f32 spd;
    u32 se;
    u8 r_no, step;
    u8 status;      // 0 closed, 1 open, 4 moving
};

struct R50fWork {
    cEmWrap em[11];
    int resetIdx[2];
    int resetCnt;
    cSat* sat;
    cSat* eat;
    f32 cageY;
    f32 doorY[2];
    R50fGate gate;
};

static R50fWork* r50f_work;

static Vec r50f_emGoto[4] = {
    {35700.0f, 3500.0f, 17000.0f}, {34000.0f, 3500.0f, 10250.0f}, {26700.0f, 3500.0f, 14400.0f}, {30300.0f, 3500.0f, 18100.0f}
};
static Vec r50f_plPos0 = {32000.0f, 3500.0f, 16100.0f};
static Vec r50f_plPos1 = {30380.0f, 3500.0f, 15900.0f};
static Vec r50f_plAng = {0.0f, 1.27f, 0.0f};
static const u8 r50f_resetTbl[6] = { 4, 9, 7, 5, 8, 6 };
static const u8 r50f_list[11] = { 203, 204, 210, 213, 214, 215, 216, 217, 218, 238, 239 };

#define GATE_H 2700.0f

// ---- the portcullis (object 21; PS2 class cR50fDoor) -----------------------------------------------------------------------

static void gateInit()
{
    R50fGate* g = &r50f_work->gate;

    g->obj = SmdGetObjPtr(21);
    if (g->obj) {
        g->obj->be_flag |= 0x20;
        g->y = g->obj->pos.y;
    }
}

static void gateSet(int open)
{
    R50fGate* g = &r50f_work->gate;

    if (g->obj == 0) {
        return;
    }
    g->status = open;
    g->r_no = 0;
    g->step = 0;
    g->obj->pos.y = open ? g->y + GATE_H : g->y;
    if (g->se) {
        SndStop(g->se, 0);
    }
}

static void gateStart(int open)
{
    R50fGate* g = &r50f_work->gate;

    if (g->obj == 0 || g->status == open || g->r_no == (open ? 1 : 2)) {
        return;
    }
    g->status = 4;
    g->r_no = open ? 1 : 2;
    g->step = 0;
}

static void gateMove()
{
    R50fGate* g = &r50f_work->gate;

    if (g->obj == 0 || g->r_no == 0) {
        return;
    }
    switch (g->step) {
    case 0:
        g->se = RoomSeCall(g->r_no == 1 ? 36 : 38, &g->obj->pos, 0, 0, g->obj);
        g->spd = -40.0f;
        g->step++;
    case 1:
        if (g->r_no == 1) {
            g->obj->pos.y += 40.0f;
            if (g->obj->pos.y > g->y + GATE_H) {
                g->obj->pos.y = g->y + GATE_H;
                g->step++;
            }
        } else {
            g->spd -= 10.0f;
            g->obj->pos.y += g->spd;
            if (g->obj->pos.y < g->y) {
                g->obj->pos.y = g->y;
                g->step++;
            }
        }
        break;
    case 2:
        g->se = RoomSeCall(g->r_no == 1 ? 37 : 39, &g->obj->pos, 0, 0, g->obj);
        g->status = g->r_no == 1;
        g->r_no = 0;
        g->step = 0;
        break;
    }
}

// ---- the cage ----------------------------------------------------------------------------------------------------------------

static void r50f_doorY(cEmDoor* door, f32 y)
{
    if (door) {
        door->setPos(door->pos.x, y, door->pos.z);
        door->Motion.Pos_world = door->pos;
    }
}

static void r50f_doors(cEmDoor** door0, cEmDoor** door1)
{
    *door0 = 0;
    *door1 = 0;
    getRoomEtcDoor(13, door0, 1);
    getRoomEtcDoor(14, door1, 1);
}

static void r50f_cageY(cObj* obj, cEmDoor* door0, cEmDoor* door1, f32 up)
{
    if (obj) {
        obj->setPos(obj->pos.x, r50f_work->cageY + up, obj->pos.z);
    }
    r50f_doorY(door0, r50f_work->doorY[0] + up);
    r50f_doorY(door1, r50f_work->doorY[1] + up);
}

static void r50f_cageUp()
{
    cObj* obj = SmdGetObjPtr(6);
    cEmDoor* door0;
    cEmDoor* door1;

    r50f_doors(&door0, &door1);
    if (obj) {
        r50f_work->cageY = obj->pos.y;
    }
    if (door0) {
        r50f_work->doorY[0] = door0->pos.y;
    }
    if (door1) {
        r50f_work->doorY[1] = door1->pos.y;
    }
    r50f_cageY(obj, door0, door1, 4000.0f);
    if (r50f_work->sat) {
        r50f_work->sat->setDisable();
    }
    if (r50f_work->eat) {
        r50f_work->eat->setDisable();
    }
}

static void r50f_cageDown(int lock)
{
    cEmDoor* door0;
    cEmDoor* door1;

    if (pG->Room_flg[0] & 0x80000000) {
        return;
    }
    pG->Room_flg[0] |= 0x80000000;
    r50f_doors(&door0, &door1);
    r50f_cageY(SmdGetObjPtr(6), door0, door1, 0.0f);
    if (lock) {
        if (door0) {
            door0->setLock(RARC(31), RARC(32), 0, 1);
        }
        if (door1) {
            door1->setLock(RARC(31), RARC(32), 0, 1);
        }
    }
    if (r50f_work->sat) {
        r50f_work->sat->setEnable();
    }
    if (r50f_work->eat) {
        r50f_work->eat->setEnable();
    }
}

static cEmWrap* r50f_resetSub(int slot)
{
    int no = r50f_resetTbl[r50f_work->resetCnt];
    cEmWrap* em = &r50f_work->em[no];

    em->setFlag(1);
    r50f_work->resetIdx[slot] = no;
    r50f_work->resetCnt++;
    return em;
}

// The next one six seconds after one of the two watched ones is out.
static void r50f_reset()
{
    SceSleep(1);
    while (r50f_work->resetCnt < 6) {
        int slot = -1;
        int i;

        while (slot < 0) {
            for (i = 0; i < 2; i++) {
                if (r50f_work->em[r50f_work->resetIdx[i]].isActive() == 0) {
                    slot = i;
                    break;
                }
            }
            SceSleep(1);
        }
        for (i = 0; i < 360; i++) {
            SceSleep(1);
        }
        r50f_resetSub(slot);
        SceSleep(1);
    }
    SceExit();
}

static void r50f_cageAgain()
{
    cEmDoor* door0;
    cEmDoor* door1;

    SceSleep(1);
    r50f_work->em[4].setEm(214, -1, 0, 1, 1);
    r50f_resetSub(0);
    r50f_doors(&door0, &door1);
    if (door0) {
        door0->setDowned(0);
    }
    if (door1) {
        door1->setDowned(0);
    }
    SceExit();
}

static int r50f_resetNum()
{
    return RsfCheck(G_ROOM_ID, 6) ? 1 : 2;
}

static void r50f_cageEnd()
{
    int i;
    int num;

    gateSet(0);
    r50f_cageDown(1);
    SndCall(6, 8, &pPL->pos, 0, 0, 0);
    pPL->setPos(&r50f_plPos1);
    pPL->setAng(&r50f_plAng);
    for (i = 0; i < 11; i++) {
        r50f_work->em[i].setNoSuspend(0);
    }
    for (i = 0; i < 4; i++) {
        r50f_work->em[i].setGoto(&r50f_emGoto[i], 1);
    }
    r50f_work->resetCnt = 0;
    num = r50f_resetNum();
    for (i = 0; i < num; i++) {
        r50f_resetSub(i);
    }
    if (num == 2) {
        EXEC(r50f_reset, 0);
    }
    SceEventEnd(0);
    SceExit();
}

static void r50f_cage()
{
    static const u8 off[5] = { 209, 223, 224, 227, 228 };
    cObj* obj = SmdGetObjPtr(6);
    cEmDoor* door0;
    cEmDoor* door1;
    int num;
    int i;

    r50f_doors(&door0, &door1);
    if (RsfCheck(G_ROOM_ID, 3)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 3);
    SceAtSetEnable(3, 0);
    if (pG->Game_level <= 3 || pG->game_country == 0) {
        RsfSet(G_ROOM_ID, 6);
    }
    SceDestroyEm(16, 32);
    for (i = 0; i < 5; i++) {
        EmListSetAlive(off[i], 0);
    }
    for (i = 0; i < 11; i++) {
        r50f_work->em[i].setEm(r50f_list[i], -1, 0, 1, 1);
    }
    SndRoomStrStop(3);
    SndBgmTblSet(0x50F, 1);
    SndRoomStrStart(1, 0, 1);
    St5SeStop();
    SndBlkStop(0);
    SndBlkStop(1);
    EXEC(St5BgmTask, 0);
    SceEventStart(0);
    SceSetEventCancel(1, (TaskFunc) r50f_cageEnd, 0, -1, 1);
    CamCtrl.CutCall(6);
    EstSet(0, -1, 0, 0, EFF_ROOM, 0, 1, 0, 0, 0);
    pPL->beginEvent(0);
    pPL->setNoSuspend(1);
    pPL->setPos(&r50f_plPos0);
    pPL->setAng(&r50f_plAng);
    MotionSetCore(pPL, &pPL->Motion, RARC(33), 0, 0, 1, 0);
    SndCall(6, 0, &pPL->pos, 0, 0, 0);
    for (i = 0; i < 20; i++) {
        r50f_cageY(obj, door0, door1, 4000.0f - i * 4000.0f / 20.0f);
        SceSleep(1);
    }
    SndCall(6, 1, &pPL->pos, 0, 0, 0);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    pPL->setPos(&r50f_plPos1);
    pPL->setAng(&r50f_plAng);
    MotionSetCore(pPL, &pPL->Motion, PL_ARC_PTR(pG->pPlayer, 51), 0, 0, 4, 0);
    r50f_cageDown(1);
    CamCtrl.CutCall(16);
    gateStart(0);
    while (r50f_work->gate.obj && r50f_work->gate.status) {
        SceSleep(1);
    }
    CamCtrl.CutCall(7);
    for (i = 0; i < 2; i++) {
        r50f_work->em[i].setGoto(&r50f_emGoto[i], 1);
        r50f_work->em[i].setNoSuspend(1);
    }
    SceSleep(50);
    CamCtrl.CutCall(8);
    for (i = 2; i < 4; i++) {
        r50f_work->em[i].setGoto(&r50f_emGoto[i], 1);
        r50f_work->em[i].setNoSuspend(1);
    }
    SceSleep(50);
    CamCtrl.CutCall(9);
    r50f_work->resetCnt = 0;
    num = r50f_resetNum();
    for (i = 0; i < num; i++) {
        r50f_resetSub(i)->setNoSuspend(1);
    }
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50f_cageEnd();
}

// ---- the lock with the emblem (item 27) ---------------------------------------------------------------------------------------

static void r50f_cover(int at_once)
{
    cObj* obj = SmdGetObjPtr(22);
    int i;

    if (obj == 0) {
        return;
    }
    obj->be_flag |= 0x20;
    if (at_once) {
        obj->ang.z += -1.55f;
        return;
    }
    SndCall(6, 7, &obj->pos, 0, 0, 0);
    for (i = 0; i < 30; i++) {
        obj->ang.z += -0.051666666f;
        SceSleep(1);
    }
}

static void r50f_gateEnd()
{
    ScfFlagOn(pG, 201);
    gateSet(1);
    SceEventEnd(0);
    SceExit();
}

static void r50f_lockWait()
{
    while (ItemMgr.check((ITEM_ID) 27) != 1) {
        SceSleep(1);
    }
    SceEventStart(0);
    CamCtrl.CutCall(17);
    SceSleep(3);
    SmdSetTrans(23, 1);
    SndCall(6, 6, 0, 0, 0, 0);
    SceSleep(3);
    RsfSet(G_ROOM_ID, 4);
    St5KeyOn(132);
    SceAtSetEnable(12, 0);
    SceAtSetEnable(2, 1);
    SceAtSetEnable(13, 0);
    St5Mes(6, 0, 1);
    CamCtrl.CutCall(16);
    gateStart(1);
    SceSetEventCancel(1, (TaskFunc) r50f_gateEnd, 0, -1, 1);
    SceSleep(100);
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50f_gateEnd();
}

static void r50f_lock()
{
    int first = RsfCheck(G_ROOM_ID, 0) == 0;

    SceEventStart(0);
    CamCtrl.CutCall(17);
    SceSleep(1);
    if (first) {
        ScfFlagOn(pG, 199);
        St5Mes(4, 0, 1);
        r50f_cover(0);
        SceAtSetEnable(11, 1);
        EXEC(r50f_lockWait, 0);
    }
    St5Mes(5, 0, 1);
    if (first) {
        RsfSet(G_ROOM_ID, 0);
    } else if (ItemMgr.num(27)) {
        SubScreenOpen(SS_OPEN_ITEM, 1);
    }
    SceEventEnd(0);
    SceExit();
}

// The picture on the wall is open here from the start.
static void r50f_picture()
{
    cObj* a = SmdGetObjPtr(7);
    cObj* b = SmdGetObjPtr(9);

    if (a && b) {
        a->setAng(a->ang.x, a->ang.y, 0.0f);
        b->setAng(b->ang.x, b->ang.y, 0.0f);
        pG->Room_flg[0] |= 0x01000000;
        SceAtSetEnable(9, 0);
    }
}

void R50fInit()
{
    Vec zero;
    Vec zero2;
    cEmBarred* barred = 0;
    cObj* obj;

    r50f_work = (R50fWork*) MEM_CALLOC(sizeof(R50fWork), 1, 0xd);
    SceAtSetEnable(10, 0);
    EmReadSearch((u8) GetEmIdFromList(203), 0, 0);
    r50f_picture();
    SmdSetTrans(9, 0);
    EstSet(0, -1, 0, 0, EFF_ROOM, 2, 1, 0, 0, 0);
    getRoomEtcBarred(0, &barred, 1);
    if (barred) {
        barred->setOpened();
    }
    obj = SmdGetObjPtr(6);
    if (obj) {
        zero.x = zero.y = zero.z = 0.0f;
        zero2 = zero;
        r50f_work->sat = SatMgr.create(RARC(5), 0, &zero, &zero2, 1);
        r50f_work->eat = EatMgr.create(RARC(18), 0, &zero, &zero2, 1);
        r50f_cageUp();
        if (RsfCheck(G_ROOM_ID, 3)) {
            r50f_cageDown(0);
            EXEC(r50f_cageAgain, 0);
            EXEC(St5BgmTask, 0);
        } else {
            AT_EXEC(3, r50f_cage);
        }
        obj->matUpdate();
    }
    if (RsfCheck(G_ROOM_ID, 4) == 0) {
        AT_EXEC(12, r50f_lock);
        if (RsfCheck(G_ROOM_ID, 0)) {
            EXEC(r50f_lockWait, 0);
        } else {
            SceAtSetEnable(11, 0);
        }
        SceAtSetEnable(2, 0);
    } else {
        SceAtSetEnable(13, 0);
    }
    if (RsfCheck(G_ROOM_ID, 0)) {
        r50f_cover(1);
    }
    gateInit();
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        gateSet(1);
        SmdSetTrans(23, 0);
    } else if (RsfCheck(G_ROOM_ID, 4)) {
        gateSet(1);
    } else {
        gateSet(0);
        SmdSetTrans(23, 0);
    }
    OpenBoxMain(6, 1, 91, 17, -1, -1);
}

void R50fMain()
{
    gateMove();
}
