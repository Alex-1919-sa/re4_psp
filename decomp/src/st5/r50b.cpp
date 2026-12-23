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
#include "obj00.h"
#include "arc/core.h"


// Room 5-0b (Separate Ways, PS2 only): the house with the pendant (r11b of the disc 1). From the PS2 module st5_0.rel
// (0x1BF30 .. 0x1CA10); the static names are ours. Room save flags: 0 = the bearer is dead or gone with it,
// 1 = pendant taken, 2 = the scene was played. Room_flg[0] bits: 2 = fight music forced, 3 = second music set.

struct R50bWork {
    cEmWrap wrap[3];
    cModelInfo* pendant;
    u8 kind;
};

static R50bWork* r50b_work;

static void r50b_pendantWait()
{
    while (SceAtItemFlgCk(128) == 0) {
        SceSleep(1);
    }
    RsfSet(G_ROOM_ID, 1);
    if (r50b_work->pendant) {
        r50b_work->pendant->be_flag &= ~8;
    }
    EffectEspDelete(0, r50b_work->kind, 0, 0);
    EffectEspgenDelete(0, r50b_work->kind, 0);
    EffectEfmDelete(0, r50b_work->kind, 0);
    SceExit();
}

static void r50b_pendantSet()
{
    Vec pos;
    cObj00* obj;

    if (RsfCheck(G_ROOM_ID, 1)) {
        return;
    }
    if (GetEmPtrFromList(160) == 0) {
        SceSleep(1);
    }
    r50b_work->wrap[0].setEm(160, -1, 0, 1, 1);
    if (!r50b_work->wrap[0].isAlive()) {
        return;
    }
    RsfSet(G_ROOM_ID, 0);
    pos.x = 0.0f;
    pos.y = -40.0f;
    pos.z = 230.0f;
    obj = (cObj00*) SetObj00(CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &pos, 0);
    if (obj) {
        OyaSetObj00(obj, r50b_work->wrap[0].getPtr(), 2);
        obj->setNoSuspend(1);
    }
    r50b_work->pendant = ModInfoMgr.create(RARC(36), RARC(37));
    if (r50b_work->pendant) {
        r50b_work->wrap[0].addModel(r50b_work->pendant);
    }
    r50b_work->kind = EspPullCoreKind();
    EstSet(obj, -1, 0, 0, EFF_CORE, 45, 0x801, r50b_work->kind, 0, 0);
    EXEC(r50b_pendantWait, 0);
}

static void r50b_at26()
{
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        setEm(161, -1, 1, 1, 1);
        SceSleep(1);
        setEm(163, -1, 1, 1, 1);
        SceSleep(1);
        setEm(165, -1, 1, 1, 1);
        SceSleep(1);
        setEm(166, -1, 1, 1, 1);
    } else {
        r50b_work->wrap[1].setEm(162, -1, 1, 1, 1);
        SceSleep(1);
        r50b_work->wrap[2].setEm(164, -1, 1, 1, 1);
    }
    SceExit();
}

static void r50b_at0()
{
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        St5Mes(0, 0, 1);
    } else {
        SceAtExecute(0);
    }
    SceExit();
}

static void r50b_introEnd()
{
    cEm* em;

    CamCtrl.Comeback(0);
    SceEventEnd(0);
    r50b_work->wrap[0].setNoSuspend(0);
    setEm(167, -1, 1, 1, 1);
    SceSleep(1);
    em = setEm(168, -1, 0, 1, 1);
    if (em) {
        St5FindPL(168);
    }
    SceSleep(1);
    AT_EXEC(26, r50b_at26);
    AT_EXEC(0, r50b_at0);
    pG->Room_flg[0] &= ~0x20000000;
    SceExit();
}

static void r50b_intro()
{
    cEm* em;

    RsfSet(G_ROOM_ID, 2);
    r50b_pendantSet();
    pG->Room_flg[0] |= 0x20000000;
    SceSleep(1);
    SndRoomBgmVolSet(0, 1, 200);
    SceEventStart(0);
    r50b_work->wrap[0].setFindPL();
    r50b_work->wrap[0].setNoSuspend(1);
    EstSet(0, -1, 0, 0, EFF_ROOM, 9, 1, 3, 0, 0);
    em = r50b_work->wrap[0].getPtr();
    if (em) {
        em->setRno(1, 90, 0, 0);
    }
    SceSetEventCancel(1, (TaskFunc) r50b_introEnd, 0, -1, 1);
    CamCtrl.CutCall(12);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50b_introEnd();
}

static void r50b_bgm()
{
    int on = 0;

    while (RsfCheck(G_ROOM_ID, 2) == 0) {
        SceSleep(1);
    }
    for (;;) {
        if ((pG->Room_flg[0] & 0x20000000) || SceCkFindPL(0) == 1) {
            if (on == 0) {
                if (RsfCheck(G_ROOM_ID, 1) && !(pG->Room_flg[0] & 0x10000000)) {
                    pG->Room_flg[0] |= 0x10000000;
                    SndBgmTblSet(0x50B, 1);
                }
                SndRoomStrStart(1, 0, 1);
                on = 1;
            }
        } else if (on == 1) {
            SndRoomStrStop(3);
            on = 0;
        }
        SceSleep(1);
    }
}

void R50bInit()
{
    Vec pos;
    Vec ang;
    cEmHit* hit;
    cEmDoor* a;
    cEmDoor* b;

    r50b_work = (R50bWork*) MEM_CALLOC(sizeof(R50bWork), 1, 0xd);
    SceAtSetEnable(1, 0);
    SceAtSetEnable(8, 0);
    SceAtSetEnable(6, 0);
    SceAtSetEnable(24, 0);
    SceAtSetEnable(3, 0);
    SceAtSetEnable(4, 0);
    SceAtSetEnable(7, 0);
    EmReadSearch(22, 0, 0);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        AT_EXEC(25, r50b_intro);
    }
    if (RsfCheck(G_ROOM_ID, 1)) {
        SndBgmTblSet(0x50B, 1);
    }
    SeAtSetOnOff(0, 0);
    SeAtSetOnOff(1, 0);
    pos.x = 38391.0f;
    pos.y = -5950.0f;
    pos.z = -38581.0f;
    ang.x = 0.0f;
    ang.y = -0.49f;
    ang.z = 0.0f;
    hit = SetEmHit(RARC(31), RARC(32), &pos, &ang, 2);
    if (hit) {
        hit->setBeetle(RARC(33), RARC(35), RARC(34));
    }
    EXEC(r50b_bgm, 0);
    if (getRoomEtcDoor(1, &a, 1) && getRoomEtcDoor(2, &b, 1)) {
        a->setDoor(b);
    }
}

void R50bMain()
{
    if (RsfCheck(G_ROOM_ID, 1) && ScfFlagChk(pG, 194) == 0 && ItfFlagChk(pG, 149)) {
        ScfFlagOn(pG, 194);
    }
}
