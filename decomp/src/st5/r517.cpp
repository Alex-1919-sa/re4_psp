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

#include "act_btn.h"

// Room 5-17 (Separate Ways, PS2 only): Krauser's ambush (r317), end of chapter 4. From the PS2 module st5_0.rel (0x2D570
// .. 0x2DAC0); the static names are ours. Room_flg[0]: 0x80000000 = the button came in time, 0x4000000 = which buttons,
// 0x800000 = the first scene was skipped, 0x400000 = the event's sound (area 1) on.

static void r517_se()
{
    u32 old = pG->Room_flg[0] & 0x00400000;

    for (;;) {
        u32 now = pG->Room_flg[0] & 0x00400000;

        if (now != old) {
            SeAtSetOnOff(1, now ? 1 : 0);
        }
        old = now;
        SceSleep(1);
    }
}

static void r517_event()
{
    int i;

    for (i = 0; i < 125; i++) {
        pG->Stop_flg |= 0x80000000;
        SceSleep(1);
    }
    St5SeStop();
    SceSleep(10);
    SeAtSetOnOff(1, 0);
    pG->Stop_flg &= 0x7FFFFFFF;
    if (Rnd() & 0x80) {
        pG->Room_flg[0] |= 0x04000000;
    } else {
        pG->Room_flg[0] &= ~0x04000000;
    }
    SceEventStart(0);
    SysFlagOn(pG, SYS_SCREEN_STOP);
    EvtMgr.EvtReadExec("event/evd/r517s01.evd", 0, 32);
    if (pG->Room_flg[0] & 0x00800000) {
        EvtMgr.EvtReadExec("event/evd/r517s01c.evd", 0, 32);
    }
    SysFlagOn(pG, SYS_SCREEN_STOP);
    if (pG->Room_flg[0] & 0x80000000) {
        EvtMgr.EvtReadExec("event/evd/r317s05.evd", 0, 48);
    } else {
        SysFlagOff(pG, SYS_START_EVT_SKIP);
        EvtMgr.EvtReadExec("event/evd/r317s06.evd", 0, 1026);
        for (;;) {
            SceSleep(1);
        }
    }
    SceEventEnd(0);
    SceSetMissionEnd(23, 1);
    SceExit();
}

static void r517_succeed()
{
    pG->Room_flg[0] |= 0x80000000;
}

static void Evt_R517S01_Func(Event* e, u32)
{
    switch (e->GetFuncType()) {
    case 0:
        if (pG->Room_flg[0] & 0x00800000) {
            e->FlgOnStatus(3);
            e->SetEvtCancelCut(16);
            e->RunEvtCancel();
            e->CancelNoSet();
        }
        break;
    case 1:
        if (e->GetNowCut() == 16) {
            e->CancelNoSet();
        } else if (e->GetNowCut() == 19 && e->GetNowFrame() >= 81) {
            SpfFlagOff(pG, SPF_ACTBTN);
            if (pG->Room_flg[0] & 0x80000000) {
                e->CancelSet();
            } else {
                DpfFlagOff(pG, DPF_MESSAGE);   // PS2 Event::ActBtnInit: the messages on the screen go away once
                if (!e->FlgCkStatus(EvtStfActMesClear)) {
                    e->FlgOnStatus(EvtStfActMesClear);
                    cMes.Clear();
                }
                ActBtn.set(ACT_FIRE, 5, (void*) r517_succeed, 0, ACTCTR_ENFORCE_EXEC | ACTCTR_EXACT_KEY,
                           (pG->Room_flg[0] & 0x04000000) ? DISP_L_R : DISP_A_B, ACT_FUNC_NORMAL, 0);
            }
        }
        break;
    case 3:
        if (!(e->StatusFlag & 0x4000)) {
            pG->Room_flg[0] |= 0x00800000;
        }
        break;
    }
}

void R517Init()
{
    Vec pos = { 0.0f, 10825.0f, 0.0f };

    AT_EXEC(10, r517_event);
    EvtMgr.SetFunc("evt_r617s01_func", (void*) Evt_R517S01_Func);
    SmdGetObjPtr(42)->setPos(&pos);
    EXEC(r517_se, 0);
    SeAtSetOnOff(1, 0);
}

void R517Main()
{
}
