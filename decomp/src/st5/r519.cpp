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


// Room 5-19 (Separate Ways, PS2 only): the shaft beyond the last gate (r31c), chapter 5. From the PS2 module st5_0.rel
// (0x31910 .. 0x31B80); the static names are ours. Room save flag 0 = area 5.

static void r519_at5()
{
    RsfSet(G_ROOM_ID, 0);
    setEm(121, -1, 1, 1, 1);
    SceSleep(1);
    setEm(122, -1, 1, 1, 1);
    SceSleep(1);
    setEm(123, -1, 1, 1, 1);
    SceExit();
}

void R519Init()
{
    Vec pos = { 0.0f, 0.0f, 0.0f };
    Vec ang = { 0.0f, 0.0f, 0.0f };
    cObj* o;

    pG->Debug_flg[3] |= 0x00200000;
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        AT_EXEC(5, r519_at5);
    }
    EmReadSearch(31, 0, 0);
    SceAtSetEnable(2, 0);
    SmdSetTrans(15, 0);
    o = SetObjSmd(RARC(31), RARC(32), &pos, &ang, 16, 1);
    if (o) {
        o->LightInfo.EnableMask |= 2;
        o->motionSet(RARC(33), 10, 0, 1, 0);
        o->Motion.Seq_speed = 0.0f;
        o->setNoClip(1);
        o->setNoSuspend(1);
    }
    EstSet(0, -1, 0, 0, EFF_ROOM, 1, 1, 0, 0, 0);
    EspGenSetMoveLoop(200);
}

void R519Main()
{
}
