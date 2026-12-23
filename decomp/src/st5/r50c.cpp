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


#include "pl_npc.h"
#include "pl_sub.h"

// Room 5-0c (Separate Ways, PS2 only): Ashley caught in the trap, the end of chapter 3 (r206 of the disc 1). From the PS2
// module st5_0.rel (0x1CA08 .. 0x1CE78); the static names are ours. Room save flag 10 = an event was cancelled.

static void r50c_end()
{
    SceEventStart(0);
    St5SeStop();
    SndBlkStop(0);
    SndBlkStop(1);
    EvtMgr.EvtReadExec("event/evd/r50cs00.evd", 0, 0);
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        EvtMgr.EvtReadExec("event/evd/r206s00.evd", 0, 0);
    }
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        EvtMgr.EvtReadExec("event/evd/r50cs01.evd", 0, 16);
    }
    SceSetMissionEnd(22, 20);
    SceSleep(1);
    SceExit();
}

// Ashley calls for help now and then.
static void r50c_voice()
{
    int time = 240;

    for (;;) {
        if (--time == 0) {
            time = (int) (fRand0_1() * 60.0f) + 60;
            if (pSUB) {
                SndCall(6, 6, &pSUB->pos, 0, 0, 0);
            }
        }
        SceSleep(1);
    }
}

static void Evt_R50C_Cancel(Event* e, u32)
{
    if (e->GetFuncType() == 3) {
        RsfSet(G_ROOM_ID, 10);
    }
}

static void Evt_R50CS01_Func(Event* e, u32)
{
    if (e->GetFuncType() == 2) {
        St5Black();
    }
}

void R50cInit()
{
    Vec pos;

    pos.x = 0.0f;
    pos.y = 0.0f;
    pos.z = 900.0f;
    AT_EXEC(12, r50c_end);
    EvtMgr.SetFunc("evt_r206s00_func", (void*) Evt_R50C_Cancel);
    EvtMgr.SetFunc("evt_r60cs00_func", (void*) Evt_R50C_Cancel);
    EvtMgr.SetFunc("evt_r60cs01_func", (void*) Evt_R50CS01_Func);
    SubCharInit(1, &pos, -3.14f);
    SubCharCtrl(5, 0);
    if (pSUB) {
        pSUB->motionSet(RARC(32), 0, 0, 5, 0);
        pSUB->dmg.m_Timer = 128;
        pSUB->setPos(&pos);
        EXEC(r50c_voice, 0);
    }
    SceAtSetEnable(10, 0);
    SceAtSetEnable(11, 0);
}

void R50cMain()
{
}
