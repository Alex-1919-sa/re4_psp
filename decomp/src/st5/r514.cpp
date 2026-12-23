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

#include "pl_sub.h"

// Room 5-14 (Separate Ways, PS2 only): from the landing place to the base (r31b), chapter 4. From the PS2 module
// st5_0.rel (0x2C020 .. 0x2C780); the static names are ours. Room save flag 0 = the door (etc 8) is unlocked.

#define NUM_WRAP 23

struct R514Work {
    cEmWrap em[NUM_WRAP];
    cEmDoor* door;
};
static R514Work* r514_work;

static void r514_at5()
{
    static const u8 t[4][2] = { { 5, 47 }, { 4, 46 }, { 3, 45 }, { 2, 44 } };
    St5EmGroup(t, 4, 2, r514_work->em, NUM_WRAP);
}

static void r514_at6()
{
    static const u8 t[7][2] = { { 7, 49 }, { 6, 48 }, { 13, 55 }, { 12, 54 }, { 10, 52 }, { 9, 51 }, { 8, 50 } };
    St5EmGroup(t, 7, 4, r514_work->em, NUM_WRAP);
}

static void r514_at7()
{
    static const u8 t[6][2] = { { 20, 62 }, { 18, 60 }, { 17, 59 }, { 16, 58 }, { 15, 57 }, { 14, 56 } };
    St5EmGroup(t, 6, 3, r514_work->em, NUM_WRAP);
}

static void r514_at8()
{
    static const u8 t[3][2] = { { 22, 64 }, { 21, 63 }, { 19, 61 } };
    St5EmGroup(t, 3, 6, r514_work->em, NUM_WRAP);
}

// Area 10: the door opens from this side only.
static void r514_door()
{
    if (pPL->pos.x < 5795.16f) {
        SndCall(6, 1, 0, 0, 0, 0);
        St5Mes(179, 1, 1);
        SceAtSetEnable(10, 0);
        RsfSet(G_ROOM_ID, 0);
        r514_work->door->setNormal();
        St5KeyOn(151);
    } else {
        SndCall(6, 2, 0, 0, 0, 0);
        St5Mes(178, 1, 1);
    }
    SceExit();
}

void R514Init()
{
    r514_work = (R514Work*) MEM_CALLOC(sizeof(R514Work), 1, 13);
    PlRegistMotion(0, 0, 0, 0, 0, 0, 0, 0, RARC(31), RARC(32), RARC(33), RARC(34));
    EmReadSearch(29, 0, 0);
    if (RsfCheck(G_ROOM_ID, 0) == 0 && getRoomEtcDoor(8, &r514_work->door, 1) && r514_work->door) {
        r514_work->door->setCloseLock();
        AT_EXEC(10, r514_door);
    } else {
        SceAtSetEnable(10, 0);
    }
    AT_EXEC(5, r514_at5);
    AT_EXEC(6, r514_at6);
    AT_EXEC(7, r514_at7);
    AT_EXEC(8, r514_at8);
    EmSetSub(0, 40, 0, r514_work->em);
    EmSetSub(1, 43, 0, r514_work->em);
}

void R514Main()
{
}
