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


// Room 5-0d (Separate Ways, PS2 only): the castle hall with the grappling point (r209 of the disc 1). From the PS2 module
// st5_0.rel (0x1CE78 .. 0x1D6C0); the static names are ours. Room save flags: 2 .. 6 = item boxes, 7 = locked door seen.

struct R50dWork {
    cEmDoor* door;
    cEmWrap wrap[11];
};

static R50dWork* r50d_work;

static const u8 r50d_list[5] = { 15, 20, 21, 22, 23 };

// The gemstone is in Ada's hands (from here or from another room): the two later doors know it.
static void r50d_keyWait()
{
    while (ItemMgr.num(27) == 0) {
        SceSleep(1);
    }
    ScfFlagOn(pG, 199);
    ScfFlagOn(pG, 200);
    SceExit();
}

static void r50d_box(int no, int opened)
{
    switch (no) {
    case 33:
        OpenBoxMain(8, opened, 91, no, -1, -1);
        break;
    case 35:
    case 38:
    case 39:
        OpenBoxMain(9, opened, 91, no, -1, -1);
        break;
    case 42:
        OpenBoxMain(15, opened, 27, no, -1, -1);
        break;
    }
}

static void r50d_openBox(int no)
{
    r50d_box(no, 0);
}

static void r50d_openedBox(int no)
{
    r50d_box(no, 1);
    SceExit();
}

static void r50d_doorLocked()
{
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        SceEventStart(0);
        CamCtrl.CutCall(7);
        SndCall(6, 3, 0, 0, 0, 0);
        while (CamCtrl.IsMotionEnd() == 0) {
            SceSleep(1);
        }
        St5Mes(0, 0, 1);
        RsfSet(G_ROOM_ID, 7);
        SceAtSetEnable(5, 1);
        SceEventEnd(0);
    } else {
        SndCall(6, 3, 0, 0, 0, 0);
        St5Mes(RmfFlagChk(pG, 64) ? 1 : 0, 0, 1);   // 64 .. = Room_flg[2], set by the areas every frame
    }
    SceExit();
}

// Upstairs again: those of the list may come once more.
static void r50d_at21()
{
    int i;

    EmFarDelete(0, 11, 1, r50d_work->wrap);
    for (i = 0; i < 5; i++) {
        pG->Em_list[r50d_list[i]].be_flag &= ~2;
    }
    SceAtSetEnable(20, 1);
    SceExit();
}

static void r50d_at20()
{
    int i;

    EmFarDelete(0, 11, 1, r50d_work->wrap);
    for (i = 0; i < 5 && SceCountEmAlive(16, 32) < 8; i++) {
        r50d_work->wrap[i].setEm(r50d_list[i], -1, 0, 1, 1);
        SceSleep(1);
    }
    SceAtSetEnable(21, 1);
    SceExit();
}

void R50dInit()
{
    int i;

    r50d_work = (R50dWork*) MEM_CALLOC(sizeof(R50dWork), 1, 0xd);
    WireSetMot(4, 0, 0, 0, 0, 0, 0, RARC(35), PL_ARC_PTR(pG->pPlayer, 146));
    if (getRoomEtcDoor(17, &r50d_work->door, 1)) {
        r50d_work->door->setCloseLock();
        AT_EXEC(2, r50d_doorLocked);
    } else {
        r50d_work->door = 0;
    }
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        SceAtSetEnable(5, 0);
    }
    SceSetItemEvent(7, 136, 2, 9, (TaskFunc) r50d_openBox, (TaskFunc) r50d_openedBox, (void*) 33, 0);
    SceSetItemEvent(8, 144, 3, 10, (TaskFunc) r50d_openBox, (TaskFunc) r50d_openedBox, (void*) 35, 0);
    SceSetItemEvent(12, 138, 4, 11, (TaskFunc) r50d_openBox, (TaskFunc) r50d_openedBox, (void*) 38, 0);
    SceSetItemEvent(11, 128, 5, 12, (TaskFunc) r50d_openBox, (TaskFunc) r50d_openedBox, (void*) 39, 0);
    SceSetItemEvent(14, 145, 6, 13, (TaskFunc) r50d_openBox, (TaskFunc) r50d_openedBox, (void*) 42, 0);
    SceAtSetActColor(13, 1);
    if (pG->room_id_prev == 0x50E) {
        for (i = 0; i < 5; i++) {
            r50d_work->wrap[i].setEm(r50d_list[i], -1, 0, 1, 1);
        }
        SceAtSetEnable(20, 0);
    }
    AT_EXEC(21, r50d_at21);
    AT_EXEC(20, r50d_at20);
    EXEC(r50d_keyWait, 0);
}

void R50dMain()
{
}
