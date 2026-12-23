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

// Room 5-05 (Separate Ways, PS2 only): the village house and the pit (r103 of the disc 1), before and after the farm
// (Scenario_flg 193). From the PS2 module st5_0.rel (0x13330 .. 0x148B0); the static names are ours.
// Room save flags: 0 .. 2 = pit (St5Pit), 3 .. 5 = item boxes, 6 = the six villagers saw Ada, 7 = second visit prepared.

static St5Pit r505_pit = { 82, 83, 138, 158, 6, 3, 15, 10, 0, 1.12f, -1.83f, 1200.0f, 9, 7, 8, 4, 5, 137, 0x80000000, 0x40000000 };

static const AtEffInfo r505_eff = { 1, {1, 0x2C}, {1, 0x2F}, {1, 0x2E}, {1, 0x2D}, {1, 0x20}, {1, 0x20}, {1, 0x2B}, {1, 0x2F} };

static void r505_box(int no, int opened)
{
    switch (no) {
    case 7:
        OpenBoxMain(0, opened, 26, 87, 88, -1);
        break;
    case 8:
        OpenBoxMain(0, opened, 26, 89, 90, -1);
        break;
    case 9:
        OpenBoxMain(0, opened, 26, 91, 92, -1);
        break;
    }
}

static void r505_openedBox(int no)
{
    r505_box(no, 1);
}

static void r505_openBox(int no)
{
    r505_box(no, 0);
}

// One of the six sees Ada: all know.
static void r505_watch()
{
    static const u8 list[6] = { 95, 96, 97, 99, 122, 123 };
    int i;

    SceSleep(1);
    for (;;) {
        for (i = 0; i < 6; i++) {
            if (St5CkFindPL(list[i])) {
                break;
            }
        }
        if (i < 6) {
            break;
        }
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 6);
    for (i = 0; i < 6; i++) {
        St5FindPL(list[i]);
    }
    SceExit();
}

static void r505_bgm()
{
    SceSleep(149);
    SndRoomStrStart(1, 15, 1);
    SceExit();
}

void R505Init()
{
    static const u8 gone[] = { 98, 95, 96, 97, 99, 122, 123, 115, 116, 117, 118, 119 };
    cEmRack* rack;

    SceAtSetActColor(2, 1);
    if (ScfFlagChk(pG, 193) == 0) {
        SceAtSetEnable(168, 0);
        SceAtSetEnable(169, 0);
        SceAtSetEnable(170, 0);
        SceAtSetEnable(171, 0);
        if (RsfCheck(G_ROOM_ID, 6) == 0) {
            EXEC(r505_watch, 0);
        }
    } else {
        SceAtSetEnable(13, 0);
        SceAtSetEnable(128, 0);
        if (RsfCheck(G_ROOM_ID, 7) == 0) {
            RsfSet(G_ROOM_ID, 7);
            St5EmDeadList(gone, sizeof(gone));
            setEm(86, -1, 1, 1, 1);
        }
    }
    St5PitInit(&r505_pit);
    EatMgr.registEffInfo(EAT_ET_ROOM0, (AtEffInfo*) &r505_eff);
    if (getRoomEtcRack(6, &rack, 1)) {
        rack->setRange(0.0f, 3000.0f, 0.0f, 3000.0f);
    }
    SceSetItemEvent(7, 146, 3, 10, r505_openBox, r505_openedBox, (void*) 7, 0);
    SceSetItemEvent(8, 129, 4, 11, r505_openBox, r505_openedBox, (void*) 8, 0);
    SceSetItemEvent(9, 131, 5, 9, r505_openBox, r505_openedBox, (void*) 9, 0);
    EXEC(r505_bgm, 0);
    St5LadderInit(0);
    St5LadderInit(1);
}

void R505Main()
{
    St5PitMain(&r505_pit);
}
