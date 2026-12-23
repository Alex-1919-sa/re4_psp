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


// Room 5-10 (Separate Ways, PS2 only): the hall over the battle, Leon is heard fighting below (r205 of the disc 1). From
// the PS2 module st5_0.rel (0x21128 .. 0x21E98); the static names are ours. The PS2 also puts a Leon without any model
// (pl10.rel, its modelSet is empty) down there: nothing of him is seen or used, he is left out.
// Room save flags: 0 = event s00 played, 1 .. 3 = the three groups came. Room_flg[0] bits: 0 = message shown, 1 = event over;
// Room_flg[2] (64 ..) = where the player is (areas, every frame).

struct R510Work {
    cEmWrap wrap[11];
    cSat* sat[3];
    cSat* eat[3];
};

static R510Work* r510_work;

static void r510_groups()
{
    for (;;) {
        if (RmfFlagChk(pG, 64)) {
            if (RsfCheck(G_ROOM_ID, 1) == 0) {
                RsfSet(G_ROOM_ID, 1);
                EmSetSub(3, 225, 0, r510_work->wrap);
                SceSleep(1);
                EmSetSub(6, 233, 0, r510_work->wrap);
                SceSleep(1);
                EmSetSub(7, 234, 0, r510_work->wrap);
                SceSleep(1);
                EmSetSub(8, 245, 0, r510_work->wrap);
                SceSleep(1);
            }
            if (RsfCheck(G_ROOM_ID, 2) == 0 && pPL->ang.y > 0.0f && pPL->ang.y < 3.14f) {
                RsfSet(G_ROOM_ID, 2);
                EmSetSub(4, 229, 0, r510_work->wrap);
                SceSleep(1);
                EmSetSub(5, 230, 0, r510_work->wrap);
                SceSleep(1);
            }
        }
        if (RmfFlagChk(pG, 65) && RsfCheck(G_ROOM_ID, 3) == 0) {
            RsfSet(G_ROOM_ID, 3);
            EmSetSub(9, 237, 0, r510_work->wrap);
            SceSleep(1);
            EmSetSub(10, 246, 0, r510_work->wrap);
            SceSleep(1);
        }
        SceSleep(1);
    }
}

static void r510_message()
{
    for (;;) {
        if (!(pG->Room_flg[0] & 0x80000000)) {
            if (SceCheckEventStart() == 1 && RmfFlagChk(pG, 67)) {
                pG->Room_flg[0] |= 0x80000000;
                St5Mes(0, 0, 1);
            }
        } else if (!RmfFlagChk(pG, 66)) {
            pG->Room_flg[0] &= ~0x80000000;
        }
        SceSleep(1);
    }
}

// A burst of 5 .. 7 shots at one of the two places.
static void r510_shots(int far)
{
    Vec pos;
    int num = Rnd() % 3 + 5;
    int i;

    if (far) {
        pos.x = 52460.0f;
        pos.y = 3500.0f;
        pos.z = 10250.0f;
    } else {
        pos.x = 63880.0f;
        pos.y = 0.0f;
        pos.z = 16750.0f;
    }
    for (i = 0; i < num; i++) {
        SndCall(6, 6, &pos, 0, 0, 0);
        SceSleep(3);
    }
    SceExit();
}

static void r510_battle(int far)
{
    int time = 0;

    while (far || !(pG->Room_flg[0] & 0x40000000)) {
        if (time <= 0) {
            EXEC(r510_shots, far);
            time = Rnd() % 30 + 50;
        }
        SceSleep(1);
        time--;
    }
}

static void r510_first()
{
    int i;

    if (pG->pl_type != 2) {
        SceExit();
    }
    SceSleep(10);
    r510_battle(0);
    for (i = 0; i < 3; i++) {
        cEm* em;

        r510_work->wrap[i].setPtr(220 + i, -1, 0);
        em = r510_work->wrap[i].getPtr();
        if (em) {
            em->flag |= 0x40;
        }
    }
    SceExit();
}

static void r510_again()
{
    int i;

    for (i = 0; i < 3; i++) {
        r510_work->wrap[i].setPtr(220 + i, -1, 0);
    }
    for (i = 0; i < 3; i++) {
        r510_work->wrap[i].destroy();
    }
    SceSleep(10);
    r510_battle(1);
}

static void r510_at3()
{
    if (RsfCheck(G_ROOM_ID, 0)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 0);
    SceAtSetEnable(3, 0);
    EvtMgr.EvtReadExec("event/evd/r510s00.evd", 0, 0);
    St5PlPosSet(57134.0f, 3500.0f, 24884.0f, 2.46f);
    pG->Room_flg[0] |= 0x40000000;
    SndRoomStrStart(1, 0, 1);
    SceExit();
}

void R510Init()
{
    Vec zero;
    Vec zero2;
    cObj* obj;
    cEmDoor* door;

    r510_work = (R510Work*) MEM_CALLOC(sizeof(R510Work), 1, 0xd);
    EmReadSearch((u8) GetEmIdFromList(225), 0, 0);
    zero.x = zero.y = zero.z = 0.0f;
    zero2 = zero;
    r510_work->sat[0] = SatMgr.create(RARC(5), 0, &zero, &zero2, 1);
    r510_work->sat[1] = SatMgr.create(RARC(5), 0, &zero, &zero2, 2);
    r510_work->sat[2] = SatMgr.create(RARC(5), 0, &zero, &zero2, 3);
    r510_work->eat[1] = EatMgr.create(RARC(18), 0, &zero, &zero2, 1);
    r510_work->eat[2] = EatMgr.create(RARC(18), 0, &zero, &zero2, 2);
    obj = SmdGetObjPtr(24);
    if (obj) {
        obj->setPos(obj->pos.x, 3500.0f, obj->pos.z);
    }
    obj = SmdGetObjPtr(25);
    if (obj) {
        obj->setAng(obj->ang.x, obj->ang.y, 1.5707964f);
    }
    if (r510_work->sat[0]) {
        r510_work->sat[0]->setDisable();
    }
    if (r510_work->sat[1]) {
        r510_work->sat[1]->setEnable();
    }
    if (r510_work->sat[2]) {
        r510_work->sat[2]->setEnable();
    }
    if (r510_work->eat[1]) {
        r510_work->eat[1]->setEnable();
    }
    if (r510_work->eat[2]) {
        r510_work->eat[2]->setEnable();
    }
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        EXEC(r510_first, 0);
        AT_EXEC(3, r510_at3);
    } else {
        EXEC(r510_again, 0);
    }
    EXEC(r510_groups, 0);
    if (getRoomEtcDoor(15, &door, 1)) {
        door->setLock(RARC(31), RARC(32), 0, 0);
    }
    EXEC(r510_message, 0);
}

void R510Main()
{
}
