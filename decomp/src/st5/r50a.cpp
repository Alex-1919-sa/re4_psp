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
#include "flr_at.h"


// Room 5-0a (Separate Ways, PS2 only): the giant's quarry (r119 of the disc 1). The giant breaks four huts: its module
// (em2b.cpp, emrock.cpp) raises Room_flg 0 .. 3, the task here takes the hut away. From the PS2 module st5_0.rel
// (0x1AB60 .. 0x1BF30); the static names are ours. Room save flags: 0 .. 3 = hut gone, 6 = the giant is out.

struct R50aWork {
    cSat* sat[4];
    cSat* eat[4];
    cEmWrap em;
    int str;
};

static R50aWork* r50a_work;

// The floor attribute records numbered `no` on or off.
static void FlrAtSetOnOff(int no, int on)
{
    int i;

    if (pFlrSys->pHead == 0) {
        return;
    }
    for (i = 0; i < pFlrSys->pHead->num; i++) {
        FLR_AT_DATA* d = &pFlrSys->pData[i];

        if (d->no == no) {
            if (on) {
                d->flag |= 1;
            } else {
                d->flag &= ~1;
            }
        }
    }
}

static void r50a_areaInit()
{
    SceAtSetEnable(3, 0);
    SmdSetTrans(35, 0);
    SmdSetTrans(36, 0);
    SceAtSetActColor(6, 1);
}

static void r50a_hutOff(int no)
{
    SatMgr.destroy(r50a_work->sat[no]);
    EatMgr.destroy(r50a_work->eat[no]);
    switch (no) {
    case 0:
        SmdSetTrans(4, 0);
        SmdSetTrans(5, 0);
        FlrAtSetOnOff(0, 0);
        FlrAtSetOnOff(2, 0);
        SceAtSetEnable(128, 0);
        SceAtSetEnable(132, 0);
        SceAtSetEnable(131, 1);
        SceAtSetEnable(135, 1);
        break;
    case 1:
        SmdSetTrans(6, 0);
        SmdSetTrans(7, 0);
        FlrAtSetOnOff(1, 0);
        FlrAtSetOnOff(3, 0);
        SceAtSetEnable(134, 0);
        SceAtSetEnable(137, 0);
        SceAtSetEnable(171, 0);
        SceAtSetEnable(136, 1);
        SceAtSetEnable(138, 1);
        SceAtSetEnable(172, 1);
        break;
    case 2:
        SmdSetTrans(14, 0);
        SmdSetTrans(15, 0);
        SmdSetTrans(16, 0);
        break;
    case 3:
        SmdSetTrans(18, 0);
        SmdSetTrans(17, 0);
        SmdSetTrans(19, 0);
        break;
    }
}

static void r50a_hutBreak(int no)
{
    static const Vec tbl[4] = {
        {13370.0f, -70.0f, 38135.0f}, {20500.0f, -60.0f, 36273.0f}, {1329.0f, 0.0f, 35360.0f}, {44629.0f, 0.0f, 37658.0f}
    };
    static const f32 angY[4] = { 3.054326f, 3.3684855f, -2.3561945f, -1.5707964f };
    Vec pos = tbl[no];
    Vec ang;

    ang.x = 0.0f;
    ang.y = angY[no];
    ang.z = 0.0f;
    SndCall(8, 27, &pos, 43, 0, 0);
    EstSet(0, -1, &pos, &ang, EFF_ROOM, no < 2 ? 5 : 3, 0, 0, 0, 0);
    r50a_hutOff(no);
}

static void r50a_huts()
{
    int i;

    for (;;) {
        for (i = 0; i < 4; i++) {
            if ((pG->Room_flg[0] & (0x80000000u >> i)) && RsfCheck(G_ROOM_ID, i) == 0) {
                RsfSet(G_ROOM_ID, i);
                r50a_hutBreak(i);
            }
        }
        SceSleep(1);
    }
}

static void r50a_introEnd()
{
    cEmWrap em;
    Vec v;

    EffectEspDelete(1, 0, r50a_work->em.getPtr(), 0);
    EffectEspgenDelete(1, 0, r50a_work->em.getPtr());
    EffectEfmDelete(1, 0, r50a_work->em.getPtr());
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    r50a_work->em.setNoSuspend(0);
    v.x = 219.0f;
    v.y = 0.0f;
    v.z = 25932.0f;
    pPL->setPos(&v);
    v.x = 0.0f;
    v.y = 3.1f;
    v.z = 0.0f;
    pPL->setAng(&v);
    GamePointBossReset();
    r50a_work->em.destroy();
    em.setEm(18, -1, 1, 1, 1);
    v.x = 529.26f;
    v.y = -25.64f;
    v.z = 5624.71f;
    em.setPos(&v);
    v.x = 0.0f;
    v.y = -0.3f;
    v.z = 0.0f;
    em.setAng(&v);
    SceExit();
}

static void r50a_intro()
{
    EM_LIST* d;

    RsfSet(G_ROOM_ID, 6);
    r50a_work->em.setEm(19, -1, 1, 1, 1);
    d = &pG->Em_list[18];
    d->pos[0] = -165;
    d->pos[1] = 8;
    d->pos[2] = 3078;
    d->rot[1] = 16292;
    d->be_flag |= 1;
    d->set = 1;
    SceEventStart(0);
    SndStrReq(r50a_work->str, 2, 0, 0);
    r50a_work->em.setNoSuspend(1);
    SceSetEventCancel(1, (TaskFunc) r50a_introEnd, 0, -1, 1);
    CamCtrl.CutCall(2);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r50a_introEnd();
}

static void r50a_bgm()
{
    int on = 0;

    for (;;) {
        int giant = 0;
        u32 i;

        for (i = 0; i < EmMgr.getArrayNum(); i++) {
            cEm* em = EmMgr.fastAt(i);

            if (em->id == 0x2B && em->checkStatus(5) != 0 && em->hp > 0 && (em->be_flag & 0x201) == 1) {
                giant = 1;
            }
        }
        if (giant) {
            if (on == 0) {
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

static void r50a_at1()
{
    SceUpCut(0, -1, 4, 0);
    SceExit();
}

static void r50a_at11()
{
    int i;

    for (i = 0; i < 86; i++) {
        SceSleep(1);
    }
    SceAtSetEnable(10, 1);
    SceExit();
}

void R50aInit()
{
    Vec pos[4] = {
        {13389.0f, -56.0f, 38152.0f}, {20505.0f, -56.0f, 36293.0f}, {1579.0f, 0.0f, 35259.0f}, {44737.0f, 0.0f, 37383.0f}
    };
    Vec ang[4] = { {0.0f, -3.2183871f, 0.0f}, {0.0f, -2.9024825f, 0.0f}, {0.0f, 0.7773697f, 0.0f}, {0.0f, 1.5707964f, 0.0f} };
    int i;

    r50a_work = (R50aWork*) MEM_CALLOC(sizeof(R50aWork), 1, 0xd);
    r50a_areaInit();
    WireSetMot(3, 0, 0, 0, 0, 0, 0, RARC(37), PL_ARC_PTR(pG->pPlayer, 146));
    EmReadSearch(43, 0, 0);
    EXEC(r50a_huts, 0);
    for (i = 0; i < 4; i++) {
        r50a_work->sat[i] = SatMgr.create(i < 2 ? RARC(34) : RARC(36), 0, &pos[i], &ang[i], 0);
    }
    for (i = 0; i < 4; i++) {
        r50a_work->eat[i] = EatMgr.create(i < 2 ? RARC(35) : RARC(36), 0, &pos[i], &ang[i], 0);
    }
    if (RsfCheck(G_ROOM_ID, 0)) {
        r50a_hutOff(0);
    } else {
        SceAtSetEnable(131, 0);
        SceAtSetEnable(135, 0);
    }
    if (RsfCheck(G_ROOM_ID, 1)) {
        r50a_hutOff(1);
    } else {
        SceAtSetEnable(136, 0);
        SceAtSetEnable(138, 0);
        SceAtSetEnable(172, 0);
    }
    if (RsfCheck(G_ROOM_ID, 2)) {
        r50a_hutOff(2);
    }
    if (RsfCheck(G_ROOM_ID, 3)) {
        r50a_hutOff(3);
    }
    if (RsfCheck(G_ROOM_ID, 6) == 0) {
        r50a_work->str = SndStrReq(1, 76, 0x80000001, 0, 0, 0.0f);
        AT_EXEC(2, r50a_intro);
    }
    SceExec(0x12, (TaskFunc) r50a_bgm, 0, 2, SCE_PRIO_DEF_2, 0);
    AT_EXEC(1, r50a_at1);
    AT_EXEC(11, r50a_at11);
    SceAtSetEnable(10, 0);
}

void R50aMain()
{
    int on = 0;

    if (RsfCheck(G_ROOM_ID, 6)) {
        on = SceCountEmAlive(43, -1) != 0;
        SceAtSetEnable(4, !on);
        SceAtSetEnable(5, !on);
    }
    CamCtrl.AreaOnOff(1, 0, on);
}
