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


// Room 5-09 (Separate Ways, PS2 only): the way out of the village, end of chapter 2. From the PS2 module st5_0.rel
// (0x1AA40 .. 0x1AB60).

static void r509_end()
{
    SceSleep(1);
    St5SeStop();
    SndBlkStop(0);
    SndBlkStop(1);
    EvtMgr.EvtReadExec("event/evd/r509s00.evd", 0, 16);
    SceSetMissionEnd(21, 14);
    SceExit();
}

void R509Init()
{
    cObj* o = SmdGetObjPtr(52);

    o->pos.y += 3600.0f;
    o->be_flag |= 0x20;
    SceAtSetEnable(5, 0);
    SceAtSetEnable(10, 0);
    SceAtSetEnable(11, 0);
    AT_EXEC(13, r509_end);
}

void R509Main()
{
}
