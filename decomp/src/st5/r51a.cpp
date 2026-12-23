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


// Room 5-1a (Separate Ways, PS2 only): the sanctuary (r325), chapter 5. From the PS2 module st5_0.rel (0x31D60 ..
// 0x31FA8); the static names are ours. Room save flag 0 = the event. The two render targets the PS2 makes are not used by
// its (empty) event function: left out.

static void r51a_doorLock()
{
    cEmDoor* door = 0;

    if (getRoomEtcDoor(0, &door, 1) && door) {
        door->setCloseLock();
    }
}

static void Evt_R51A_R325S00(Event* e, u32)
{
}

static void r51a_event()
{
    if (RsfCheck(G_ROOM_ID, 0)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 0);
    SceAtSetEnable(3, 0);
    SndBlkStop(1);
    SndBlkStop(2);
    EvtMgr.EvtReadExec("event/evd/r325s00.evd", 0, 0);
    St5PlPosSet(5012.0f, 2627.0f, 3984.0f, -1.73f);
    SceAtSetEnable(4, 1);
    r51a_doorLock();
    SceExit();
}

void R51aInit()
{
    EvtMgr.SetFunc("evt_r325s00_func", (void*) Evt_R51A_R325S00);
    EvtMgr.SetFunc("evt_r325s99_func", (void*) Evt_R51A_R325S00);
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        AT_EXEC(3, r51a_event);
        SceAtSetEnable(4, 0);
    } else {
        SceAtSetEnable(4, 1);
        r51a_doorLock();
    }
}

void R51aMain()
{
}
