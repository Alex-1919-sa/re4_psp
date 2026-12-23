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


// Room 5-12 (Separate Ways, PS2 only): the island's landing place (r30a), start of chapter 4. From the PS2 module
// st5_0.rel (0x21FD0 .. 0x22C40); the static names are ours. Room save flags: 0 = opening done, 1 = it was cancelled.

void EvtBlackBegin();   // event.cpp

static cEmWrap* r512_wrap;
#define NUM_WRAP 21

// Makes room (at most `keep` Ganados stay), then entries wrap / list `first` .. of the group `t` while they fit: with
// n alive the first n - (9 - num) are left out.
static void r512_group(const u8 (*t)[2], int num, int keep)
{
    int n;
    int i;

    EmFarDelete(keep, NUM_WRAP, 1, r512_wrap);
    n = SceCountEmAlive(16, 32);
    if (n < 9) {
        i = n - (9 - num);
        if (i < 0) {
            i = 0;
        }
        for (; i < num; i++) {
            EmSetSub(t[i][0], t[i][1], 0, r512_wrap);
            if (i + 1 < num) {
                SceSleep(1);
            }
        }
    }
    SceExit();
}

static void r512_at11()
{
    static const u8 t[1][2] = { { 10, 12 } };
    r512_group(t, 1, 8);
}

static void r512_at12()
{
    static const u8 t[3][2] = { { 0, 1 }, { 1, 2 }, { 11, 13 } };
    r512_group(t, 3, 6);
}

static void r512_at13()
{
    static const u8 t[2][2] = { { 4, 5 }, { 5, 6 } };
    r512_group(t, 2, 7);
}

static void r512_at14()
{
    static const u8 t[3][2] = { { 13, 15 }, { 14, 16 }, { 15, 17 } };
    r512_group(t, 3, 6);
}

static void r512_at15()
{
    static const u8 t[5][2] = { { 16, 18 }, { 17, 19 }, { 18, 20 }, { 19, 21 }, { 20, 22 } };
    r512_group(t, 5, 4);
}

static void r512_at16()
{
    static const u8 t[2][2] = { { 2, 3 }, { 3, 4 } };
    r512_group(t, 2, 7);
}

static void r512_firstEm()
{
    static const u8 t[5][2] = { { 6, 7 }, { 7, 8 }, { 8, 9 }, { 9, 10 }, { 12, 14 } };
    static const u8 back[4][2] = { { 16, 18 }, { 17, 19 }, { 18, 20 }, { 20, 22 } };
    int i;

    for (i = 0; i < 5; i++) {
        EmSetSub(t[i][0], t[i][1], 0, r512_wrap);
    }
    if (pG->room_id_prev == 0x513) {
        for (i = 0; i < 4; i++) {
            EmSetSub(back[i][0], back[i][1], 0, r512_wrap);
        }
        if (SceCountEmAlive(16, 32) < 9) {
            EmSetSub(19, 21, 0, r512_wrap);
        }
        SceAtSetEnable(15, 0);
    }
}

static void r512_start()
{
    SeAtSetOnOff(0, 0);
    SeAtSetOnOff(1, 0);
    SceSleep(1);
    RsfSet(G_ROOM_ID, 0);
    SceEventStart(0);
    St5MissionRun(23);
    SceEventEnd(0);
    SceEventStart(0);
    EvtBlackBegin();   // black from the movie to the page of the chapter
    EvtMgr.EvtReadExec("event/evd/r30as00.evd", 0, 0);
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        EvtMgr.EvtReadExec("event/evd/r511s00.evd", 0, 0);
    }
    SceEventEnd(0);
    SceAtExecute(158);
    St5Black();
    SceSleep(1);
    St5Black();
    SubScreenOpen(2, 1);
    St5Black();
    SceSleep(1);
    while (StaFlagChk(pG, STA_SSCRN_ENABLE) == 0) {
        SceSleep(1);
    }
    SndBgmTblSet(0x512, 1);
    SndRoomStrStart(1, 0, 1);
    SeAtSetOnOff(0, 1);
    SeAtSetOnOff(1, 1);
    SceExit();
}

static void Evt_R30AS00_Func(Event* e, u32)
{
    switch (e->GetFuncType()) {
    case 1:
        if (e->GetNowCut() == 0 && e->GetNowFrame() == 0) {
            FadeSetW(0x80000002, 60, 0, 0);
        } else if (e->GetNowCut() == 7 && e->GetNowFrame() == 50) {
            FadeSetW(2, 30, 0, 0);
        }
        break;
    case 2:
        FadeSetW(0x80000002, 0, 0, 0);
        break;
    case 3:
        RsfSet(G_ROOM_ID, 1);
        break;
    }
}

void R512Init()
{
    r512_wrap = (cEmWrap*) MEM_CALLOC(sizeof(cEmWrap) * NUM_WRAP, 1, 13);
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        St5MissionRead();
        EvtMgr.SetFunc("evt_r30as00_func", (void*) Evt_R30AS00_Func);
        EXEC(r512_start, 0);
    } else {
        SndBgmTblSet(0x512, 1);
        SndRoomStrStart(1, 0, 1);
    }
    PlRegistMotion(0, 0, 0, 0, 0, 0, 0, 0, RARC(31), RARC(32), RARC(33), RARC(34));
    EmReadSearch(31, 0, 0);
    r512_firstEm();
    AT_EXEC(11, r512_at11);
    AT_EXEC(12, r512_at12);
    AT_EXEC(13, r512_at13);
    AT_EXEC(14, r512_at14);
    AT_EXEC(15, r512_at15);
    AT_EXEC(16, r512_at16);
}

void R512Main()
{
}
