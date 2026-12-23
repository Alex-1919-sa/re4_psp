#include "types.h"
#include "main_mem.h"
#include "st_room.h"
#include "atari.h"
#include "flag_rsf.h"
#include "global.h"
#include "sce.h"
#include "sce_sys.h"
#include "sce_at.h"
#include "scroll.h"
#include "obj.h"
#include "em.h"
#include "em_wrap.h"
#include "emdoor.h"
#include "etc_model.h"
#include "cam_ctrl.h"
#include "snd.h"
#include "mes.h"
#include "read.h"

// Room 5-01 (Separate Ways, PS2 only). Written from the PS2 module st5_0.rel (R501Init 0x97D0 .. 0x9DC4), which
// carries the names of the global functions only: the names of the static ones below are ours.
// Room save flags: 0 = object 0x25 (a door leaf) has fallen, 2 = the first enemies were set.

void Espgen42SetNoWater(int flg);

struct R501Work {
    u8 dummy[8];
};

static R501Work* r501_work;

static void r501_firstEmSet();
static void r501_emSet();
static void r501_bgm();
static void r501_findStr();
static void r501_objFall();

// Room init: object 0x25 already down (flag 0) or its event on area 3; the enemies of areas 7 and 8; the music tasks.
void R501Init()
{
#line 40 "D:/ps2/Bio4/Prog/r501.cpp"
    r501_work = (R501Work*) MEM_CALLOC(sizeof(R501Work), 1, 0xd);
    EmReadSearch(0x16, 0, 0);
    SceAtSetActColor(0, 1);
    Espgen42SetNoWater(1);
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        SceAtDataSet_exec(3, SCE_LEVEL10, 0, (TaskFunc) r501_objFall, 0, 2);
    } else {
        SmdGetObjPtr(0x25)->pList->ang.z = -2.46091008f;   // -141 degrees
        SmdGetObjPtr(0x25)->be_flag |= 0x20;
    }
    SceAtDataSet_exec(7, SCE_LEVEL10, 0, (TaskFunc) r501_firstEmSet, 0, 1);
    SceAtDataSet_exec(8, SCE_LEVEL10, 0, (TaskFunc) r501_emSet, 0, 1);
    SceExec(0x12, (TaskFunc) r501_bgm, 0, 0, SCE_PRIO_DEF_2, 0);
    SceExec(0x12, (TaskFunc) r501_findStr, 0, 0, SCE_PRIO_DEF_2, 0);
}

// Per-frame room main: nothing.
void R501Main()
{
}

// Area 7, once (flag 2): enemy 4, then enemy 5; the sound at door 0 while it still stands.
static void r501_firstEmSet()
{
    cEmWrap em;
    cEmDoor* door;

    if (RsfCheck(G_ROOM_ID, 2)) {
        SceExit();
    }
    em.setEm(4, -1, 0, 1, 1);
    SceSleep(1);
    setEm(5, -1, 1, 1, 1);
    if (getRoomEtcDoor(0, &door, 1) && door->hp != 0) {
        PlSeCall(0x19, &door->pos, 0, 0, 0);
    }
    RsfSet(G_ROOM_ID, 2);
    SceExit();
}

// Area 8: enemies 3, 6, 7 and 8, one per frame.
static void r501_emSet()
{
    setEm(3, -1, 1, 1, 1);
    SceSleep(1);
    setEm(6, -1, 1, 1, 1);
    SceSleep(1);
    setEm(7, -1, 1, 1, 1);
    SceSleep(1);
    setEm(8, -1, 1, 1, 1);
    SceExit();
}

// Room music: starts at volume 1 when the player comes from r500, else at 0; area 4 holds volume 1, outside it the
// room's own volume returns (600 frames each way).
static void r501_bgm()
{
    int reset;

    SceSleep(1);
    reset = 1;
    if (pG->room_id_prev == 0x500) {
        reset = 0;
        SndRoomBgmStart(0, 1);
    } else {
        SndRoomBgmStart(0, 0);
    }
    SceSleep(1);
    for (;;) {
        if (SceAtHitCheck(4) == 1) {
            if (reset == 1) {
                reset = 0;
                SndRoomBgmVolSet(0, 1, 600);
            }
        } else if (reset == 0) {
            reset = 1;
            SndRoomBgmVolReset(0, 600);
        }
        SceSleep(1);
    }
}

// The fight stream: from the moment an enemy sees the player until no Ganado is alive.
static void r501_findStr()
{
    for (;;) {
        while (SceCkFindPL(0) == 0) {
            SceSleep(1);
        }
        SndRoomStrStart(1, 3, 1);
        while (SceCountEmAlive(0x10, 0x20) != 0) {
            SceSleep(1);
        }
        SndRoomStrStop(3);
        SceSleep(90);
    }
}

// Area 3, once (flag 0): camera cut 4 while object 0x25 falls (-3 x 2, -5.4 x 25 degrees, one bounce of 1.2).
static void r501_objFall()
{
    cObj* obj;
    int i;

    RsfSet(G_ROOM_ID, 0);
    SceEventStart(0);
    CamCtrl.CutCall(4);
    SndCall(6, 3, 0, 0, 0, 0);
    obj = SmdGetObjPtr(0x25);
    obj->be_flag |= 0x20;
    obj->pList->ang.z += -0.0523598790f;
    SceSleep(1);
    obj->pList->ang.z += -0.0523598790f;
    SceSleep(1);
    SceSleep(1);
    for (i = 0; i < 25; i++) {
        obj->pList->ang.z += -0.0942477807f;
        SceSleep(1);
    }
    obj->pList->ang.z -= -0.0209439509f;
    SceSleep(1);
    obj->pList->ang.z += -0.0209439509f;
    SceSleep(10);
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

// Not called by the room (dead code in the original too): message 1 at the bottom of the screen.
static void r501_mes()
{
    SceMesSet(1, 0, 1, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
    SceExit();
}
