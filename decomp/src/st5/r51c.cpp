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

#include "em39.h"

// Room 5-1c (Separate Ways, PS2 only): Ada against Krauser on the scaffolding, chapter 5. From the PS2 module st5_0.rel
// (0x32B08 .. 0x33948); the static names are ours. Room_flg[0]: 0x80000000 = the second fight is over (the shooting
// outside stops), 0x40000000 = the last scene was skipped.

void EffSetRoomSeFunc(int no, void (*func)(Vec*));   // esp_app.cpp

struct R51cWork {
    cEmWrap em[10];   // 0 .. 2: Krauser's three fights
    int stage;
};
static R51cWork* r51c_work;
#define WK r51c_work

static int r51c_over()
{
    return (pG->Room_flg[0] & 0x80000000) != 0;
}

// Wire up (area 33), then the door of area 1.
static void r51c_wire()
{
    SceAtExecute(32);
    SceSleep(83);
    SceAtExecute(1);
    SceExit();
}

// The battle outside: three effects while the second fight lasts.
static void r51c_battleEff()
{
    static const u16 wait[3] = { 400, 300, 300 };
    int i;

    for (i = 0; i < 3; i++) {
        SceSleep(wait[i]);
        if (WK->em[1].isActive() == 0) {
            break;
        }
        EstSet(0, -1, 0, 0, EFF_ROOM, 8 + i, 1, 0, 0, 0);
    }
    SceExit();
}

static void r51c_wait(int n)
{
    int i;

    for (i = 0; i < n; i++) {
        if (r51c_over()) {
            SceExit();
        }
        SceSleep(1);
    }
}

static void r51c_battleSe1()
{
    static const u8 list[7] = { 9, 10, 11, 12, 13, 14, 15 };
    Vec pos;

    while (r51c_over() == 0) {
        EM_LIST* l = &pG->Em_list[list[Rnd() % 7]];

        pos.x = l->pos[0] * 10.0f;
        pos.y = l->pos[1] * 10.0f;
        pos.z = l->pos[2] * 10.0f;
        RoomSeCall(8, &pos, 0, 0, 0);
        SceSleep((int) (fRand0_1() * 60.0f) + 120);
    }
    SceExit();
}

static void r51c_battleSe2()
{
    static const u8 se[6] = { 40, 40, 40, 41, 41, 44 };
    Vec pos;
    int n;

    SceSleep(1);
    while (r51c_over() == 0) {
        n = (int) (fRand0_1() * 6.0f);
        if (n > 5) {
            n = 0;
        }
        pos.x = -12000.0f - fRand0_1() * 10000.0f;
        pos.y = 10348.0f;
        pos.z = fRand0_1() * 9000.0f + 24000.0f;
        RoomSeCall(se[n], &pos, 0, 0, 0);
        r51c_wait((int) (fRand0_1() * 60.0f) + 30);
    }
    SceExit();
}

static void r51c_battleSe3()
{
    Vec pos;

    SceSleep(1);
    while (r51c_over() == 0) {
        pos.x = -12000.0f - fRand0_1() * 10000.0f;
        pos.y = 10348.0f;
        pos.z = fRand0_1() * 9000.0f + 24000.0f;
        RoomSeCall(45, &pos, 0, 0, 0);
        r51c_wait(((int) (fRand0_1() * 60.0f) + 30) * 3);
    }
    SceExit();
}

// He is dead (or the cut was skipped): the last scene, the way on.
static void r51c_end()
{
    cEmWrap wrap;

    SceEventEnd(0);
    if (pG->Room_flg[0] & 0x40000000) {
        cEm* em = WK->em[2].getPtr();

        if (em) {
            ((cEm39*) em)->setDieCancel();
        }
    }
    StaFlagOff(pG, STA_ESP_COMPULSION_NOSUSPEND);
    CamCtrl.Comeback(0);
    EvtMgr.EvtReadExec("event/evd/r51cs10.evd", 0, 0);
    pG->Status_flg[3] &= ~0x1000;
    SceAtExecute(30);
    SceSleep(2);
    pG->Status_flg[3] |= 0x1000;
    wrap.setEm(7, -1, 0, 1, 1);
    WK->em[2].destroy();
    SceExit();
}

// He gets up again at the next place: area `at` moves the player there.
static void r51c_next(int no, int list, int cut, int at)
{
    cEm* em;

    WK->stage++;
    WK->em[no - 1].destroy();
    pG->Stop_flg |= 0x00400000;
    pG->Stop_flg |= 0x80000000;
    SceSleep(60);
    WK->em[no].setEm(list, -1, 0, 1, 1);
    CamCtrl.CutCall(cut);
    SceSleep(15);
    em = WK->em[no].getPtr();
    if (em) {
        RoomSeCall(0, &em->pos, 0, 0, 0);
        while (em->r_no_1 == 47 && em->r_no_3 == 0) {
            SceSleep(1);
        }
    }
    if (no == 2) {
        pG->Room_flg[0] |= 0x80000000;
    }
    pG->Stop_flg &= ~0x00400000;
    SceAtExecute(at);
    pG->Stop_flg &= 0x7FFFFFFF;
    SceSleep(2);
    CamCtrl.Comeback(0);
}

static void r51c_battle()
{
    int cnt = 0;
    int dying = 0;

    SceSleep(1);
    St5SeStop();
    SndBlkStop(0);
    SndBlkStop(1);
    pPL->pos.x = -13175.0f;
    pPL->pos.y = 14685.0f;
    pPL->pos.z = 29350.0f;
    pPL->ang.y = -1.82f;
    EvtMgr.EvtReadExec("event/evd/r51cs00.evd", 0, 0);
    WK->em[0].setEm(1, -1, 0, 1, 1);
    SndRoomStrStart(1, 0, 1);
    pG->Stop_flg |= 0x80000000;
    CamCtrl.CutCall(26);
    for (;; SceSleep(1)) {
        cEmWrap* w = &WK->em[WK->stage];

        if (WK->stage > 2 || w->isAlive() == 0) {
            continue;
        }
        switch (WK->stage) {
        case 0:
            if (w->isActive() == 0) {
                r51c_next(1, 2, 27, 28);
                cnt = 0;
                break;
            }
            if (cnt == 120) {
                w->getPtr()->flag |= 1;
                pG->Stop_flg &= 0x7FFFFFFF;
                cnt = 121;
            }
            if (cnt == 0 && CamCtrl.IsMotionEnd() == 1) {
                cnt = 120;
                CamCtrl.Comeback(0);
            }
            break;
        case 1:
            if (w->isActive() == 0) {
                r51c_next(2, 3, 28, 29);
                cnt = 0;
                break;
            }
            if (cnt == 150) {
                w->getPtr()->flag |= 1;
                EXEC(r51c_battleSe1, 0);
                EXEC(r51c_battleSe2, 0);
                EXEC(r51c_battleSe3, 0);
                EXEC(r51c_battleEff, 0);
            }
            if (cnt <= 150) {
                cnt++;
            }
            break;
        case 2:
            if (w->getPtr()->hp == 0 && dying == 0) {
                SndRoomStrStop(1);
                StaFlagOn(pG, STA_ESP_COMPULSION_NOSUSPEND);
                w->setNoSuspend(1);
                SceEventStart(0);
                w->getPtr()->setNoSuspend(1);
                CamCtrl.clearAttachCamera();
                ((cEm39*) w->getPtr())->setDie();
                dying = 1;
                SceSetEventCancel(1, (TaskFunc) r51c_end, 0, 1, 1);
            }
            if (w->isActive() == 0) {
                SceSetEventCancel(0, 0, 0, -1, 1);
                r51c_end();
                SceExit();
            }
            if (cnt == 150) {
                w->getPtr()->flag |= 1;
            }
            if (cnt <= 150) {
                cnt++;
            }
            break;
        }
    }
}

static void r51cSeFunc00(Vec* pos)
{
    SndCall(6, 5, pos, 0, 0, 0);
}

static void r51cSeFunc01(Vec* pos)
{
    SndCall(6, 6, pos, 0, 0, 0);
}

void R51cInit()
{
    WK = (R51cWork*) MEM_CALLOC(sizeof(R51cWork), 1, 13);
    EmReadSearch(57, 0, 0);
    EmReadSearch(24, 0, 0);
    AT_EXEC(33, r51c_wire);
    AT_EXEC(31, r51c_battle);
    WireSetMot(6, RARC(35), RARC(31), RARC(36), RARC(32), RARC(37), RARC(33), RARC(38), RARC(34));
    SceAtSetActColor(33, 1);
    EffSetRoomSeFunc(0, r51cSeFunc00);
    EffSetRoomSeFunc(1, r51cSeFunc01);
}

void R51cMain()
{
}
