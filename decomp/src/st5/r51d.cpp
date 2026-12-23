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

#include "em3f.h"

// Room 5-1d (Separate Ways, PS2 only): the last boss, chapter 5. From the PS2 module st5_0.rel; the static names are
// ours. Room_flg[0]: 0x80000000 = the opening scene asked for its last part. Room save flag 0 = the opening was seen.

struct R51dWork {
    cEmWrap boss;
    Vec plPos;
    Vec plAng;
    Vec emPos;
    Vec emAng;
};
static R51dWork* r51d_work;
#define WK r51d_work

static void r51d_evtFunc(Event* e, u32)
{
    if (e->GetFuncType() == 3) {
        pG->Room_flg[0] |= 0x80000000;
    }
}

// Plays the clip of the boss's special attack over the game.
static void r51d_clip()
{
    Sofdec.Initialize("movie/r51d_ev.sfd", 0);
    SceSleep(1);
    while (Sofdec.IsActive()) {
        SceSleep(1);
    }
}

// The fight, then its end: the boss dies, the last scene, the platform of 5-1e.
static void r51d_watch()
{
    cEm3f* em = (cEm3f*) WK->boss.getPtr();
    Vec pos = { -18576.0f, 23311.0f, 41248.0f };
    Vec ang = { 0.0f, -0.93f, 0.0f };

    SceSleep(1);
    SndRoomStrStart(1, 0, 1);
    while (EM3F_WK(em)->dieOn != 1) {
        if (EM3F_WK(em)->movie == 1) {
            EM3F_WK(em)->movie = 2;
            r51d_clip();
        }
        SceSleep(1);
    }
    SceEventStart(1);
    em->setNoSuspend(1);
    EM3F_WK(em)->dieGo = 1;
    SndRoomStrStop(2);
    while (EM3F_WK(em)->deadDone == 0) {
        SceSleep(1);
    }
    em->setNoSuspend(0);
    SceEventEnd(0);
    SndBlkStop(6);
    EvtMgr.EvtReadExec("event/evd/r51ds00.evd", 0, 0);
    FadeSetW(2, 0, 0, 0);
    SceAtExecRoomJump(0x51E, &pos, &ang, 0);
    SceExit();
}

static void r51d_startEnd()
{
    cEm* em = WK->boss.getPtr();

    pPL->setNoSuspend(0);
    pPL->setPos(&WK->plPos);
    pPL->setAng(&WK->plAng);
    pPL->atari.on();
    if (em) {
        em->setNoSuspend(0);
        em->setPos(&WK->emPos);
        em->setAng(&WK->emAng);
        em->flag |= 3;
        em->atari.on();
        EXEC(r51d_watch, 0);
    }
    SceEventEnd(0);
    SceExit();
}

static void r51d_start()
{
    Vec zero = { 0.0f, 0.0f, 0.0f };
    cEm* em;

    SeAtSetOnOff(1, 0);
    SceSleep(1);
    EmSetSub(0, 0, 0, &WK->boss);
    RsfSet(G_ROOM_ID, 0);
    em = WK->boss.getPtr();
    WK->plPos = pPL->pos;
    WK->plAng = pPL->ang;
    if (em) {
        WK->emPos = em->pos;
        WK->emAng = em->ang;
    }
    if ((pG->System_flg & 0x40) == 0) {
        EvtMgr.EvtReadExec("event/evd/r329s00.evd", 0, 0);
    }
    SeAtSetOnOff(1, 1);
    SceEventStart(0);
    SndStrReq(1, 279, 0x80000003, 0, 0, 0.0f);
    SceSetEventCancel(1, r51d_startEnd, 0, -1, 1);
    pPL->beginEvent(0);
    pPL->setNoSuspend(1);
    pPL->setPos(&zero);
    pPL->setAng(&zero);
    pPL->atari.off();
    MotionSetCore(pPL, &pPL->Motion, RARC(31), 0, 0, 1, 0);
    if (em) {
        em->setNoSuspend(1);
        em->setPos(&zero);
        em->setAng(&zero);
        em->atari.off();
        em->flag |= 1;
    }
    while (MotionGetState(pPL) == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r51d_startEnd();
}

void R51dInit()
{
    int i;

    WK = (R51dWork*) MEM_CALLOC(sizeof(R51dWork), 1, 0xD);
    EvtMgr.SetFunc("evt_r329s00_func", (void*) r51d_evtFunc);
    for (i = 0; i < 4; i++) {
        CamCtrl.AreaOnOff(1, i, 0);
    }
    EmReadSearch(GetEmIdFromList(0) & 0xFF, 0, 0);
    SceAtSetActColor(6, 1);
    SceAtSetActColor(7, 1);
    SceExec(20, r51d_start, 0, 0, 2, 0);
}

void R51dMain()   // she does not sink below the level of the grating
{
    Vec p = pPL->pos;

    if (p.x >= -3200.0f && p.x <= -450.0f && p.z >= -9287.0f && p.z <= -4500.0f && p.y <= -323.0f) {
        p.y = -323.0f;
        pPL->setPos(&p);
    }
}
