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

#include "em_sub.h"
#include "cockpit.h"
#include "main_sub.h"
#include "game.h"
#include "cDataSwap.h"
#include "card.h"
#include "dvd.h"
#include "pad.h"
#include "option.h"
#include "main.h"
#include "act_btn.h"
#include "db_log.h"

// Room 5-1e (Separate Ways, PS2 only): the way to the helicopter while the dying Saddler is behind her (r332), end of the
// story. From the PS2 module st5_0.rel (0x34518 .. 0x36E38); the static names are ours. Room save flag 10 = the last
// movie / event was skipped. Room_flg[0] 0x40000000 = the end of the countdown was skipped.

#define NUM_WRAP 18
#define NUM_HIT 5

struct R51eWork {
    cEmWrap em[NUM_WRAP];
    cObj* boss;            // the thing behind the scaffolding
    cObj* bossArm;         // hangs on its parts 10
    cObj* claw;
    cObj* clawTip;
    cEmHit* hit[NUM_HIT];
    u32 str;
};
static R51eWork* r51e_work;
#define WK r51e_work

static void r51e_se(int on)
{
    int i;

    for (i = 0; i <= 8; i++) {
        SeAtSetOnOff(i, on);
    }
}

static void r51e_effDel(int kind)
{
    EffectEspDelete(1, kind, 0, 0);
    EffectEspgenDelete(1, kind, 0);
    EffectEfmDelete(1, kind, 0);
}

static void r51e_eff(cModel* m, int no, int kind)
{
    EstSet(m, -1, 0, 0, EFF_ROOM, no, 1, (ESP_CORE_KIND) kind, 0, 0);
}

static cObj* r51e_obj(int bin, int tpl, Vec* pos, Vec* ang)
{
    cObj* o = SetObjSmd(RARC(bin), RARC(tpl), pos, ang, 16, 1);

    if (o == 0) {
        SceExit();
    }
    return o;
}

static void r51e_addModel(cObj* o, int bin, int tpl)
{
    cModelInfo* info = ModInfoMgr.create(RARC(bin), RARC(tpl));

    if (info == 0) {
        SceExit();
    }
    o->addModel(info);
}

static void r51e_objFlags(cObj* o)
{
    o->setNoClip(1);
    o->LightInfo.EnableMask = 2;
    o->be_flag |= 0x10;
    o->setNoSuspend(0);
}

static int r51e_motEnd(cObj* o)
{
    return (MotionGetState(o) & 4) != 0;
}

// The boss: it claws at the scaffolding, twitches when it is shot. mode / step: the body; arm / armStep: the claw.
static void r51e_boss()
{
    static const struct {
        int parts;
        f32 x;
        f32 y;
        f32 z;
        f32 r;
        f32 h;
    } tbl[NUM_HIT] = {
        { 1, 0.0f, -30.0f, 0.0f, 200.0f, 100.0f },
        { 2, 0.0f, 0.0f, 0.0f, 210.0f, 130.0f },
        { 4, 0.0f, 0.0f, 0.0f, 120.0f, 80.0f },
        { 18, -20.0f, -300.0f, 0.0f, 170.0f, 300.0f },
        { 22, 20.0f, -300.0f, 0.0f, 170.0f, 300.0f },
    };
    Vec pos = { -51500.0f, 17311.0f, 75300.0f };
    Vec ang = { 0.0f, 3.14f, 0.0f };
    Vec clawPos = { -53500.0f, 17311.0f, 71800.0f };
    Vec zero = { 0.0f, 0.0f, 0.0f };
    int mode = 0;
    int step = 0;
    int arm = 0;
    int armStep = 0;
    int side = 1;
    int i;

    WK->boss = r51e_obj(76, 77, &pos, &ang);
    r51e_addModel(WK->boss, 78, 79);
    r51e_addModel(WK->boss, 80, 82);
    r51e_addModel(WK->boss, 81, 82);
    r51e_objFlags(WK->boss);
    WK->bossArm = r51e_obj(83, 84, &zero, &zero);
    r51e_objFlags(WK->bossArm);
    WK->bossArm->atari.off();
    WK->bossArm->pList->pParent = WK->boss->getPartsPtr(10);
    for (i = 0; i < NUM_HIT; i++) {
        cEmHit* hit = SetEmHit(CORE_ARC(8), CORE_ARC(9), 0, 0, 1);

        WK->hit[i] = hit;
        if (hit) {
            hit->setParent(WK->boss, tbl[i].parts, 0);
            YarareInit(hit, tbl[i].x, tbl[i].y, tbl[i].z, tbl[i].r, tbl[i].h, 0, 1);
        }
    }
    WK->claw = r51e_obj(94, 97, &clawPos, &zero);
    r51e_addModel(WK->claw, 96, 97);
    r51e_objFlags(WK->claw);
    WK->clawTip = r51e_obj(95, 97, &zero, &zero);
    r51e_objFlags(WK->clawTip);
    WK->clawTip->pList->pParent = WK->claw->getPartsPtr(1);
    if (WK->clawTip->pList->pList) {
        WK->clawTip->pList->pList->pParent = WK->claw->getPartsPtr(1);
    }
    WK->boss->motionSet(RARC(85), 0, 0, 4, 0);
    WK->bossArm->motionSet(RARC(92), 10, 0, 1, 0);
    WK->claw->motionSet(RARC(98), 0, 0, 4, 0);
    WK->clawTip->motionSet(RARC(99), 10, 0, 1, 0);
    for (;;) {
        if (mode < 2) {
            for (i = 0; i < NUM_HIT; i++) {
                if (WK->hit[i] && WK->hit[i]->ckStatus() == 1) {
                    EmDmBloodSet2(WK->hit[i], 0, 1, 0, 0, 0);
                    mode = 4;
                    step = 0;
                }
            }
        }
        switch (mode) {
        case 0:   // waits
            if (step == 0) {
                WK->boss->motionSet(RARC(85), 3, 0, 4, 0);
                step++;
            } else if (step == 1 && arm == 0) {
                if (Rnd() % 10 < 5) {
                    mode = 1;
                    step = 0;
                } else {
                    arm = 1;
                    armStep = 0;
                    step++;
                }
            }
            break;
        case 1:   // strikes, sometimes twice
            switch (step) {
            case 0:
                WK->boss->motionSet(RARC(86), 3, 0, 0, 0);
                step++;
                break;
            case 1:
            case 3:
                if (r51e_motEnd(WK->boss)) {
                    WK->boss->motionSet(RARC(87), 3, 0, 4, 0);
                    step++;
                }
                break;
            case 2:
                WK->boss->motionSet(RARC(88), 3, 0, 0, 0);
                SndCall(6, 0, &WK->boss->pList->world, 0, 0, 0);
                EstSet(WK->bossArm, -1, 0, 0, EFF_ROOM, 27, 0, (ESP_CORE_KIND) 10, 0, 0);
                arm = 2;
                armStep = 0;
                step++;
                if (!(Rnd() & 1)) {
                    step = 1;
                }
                break;
            case 4:
                WK->boss->motionSet(RARC(89), 3, 3, 0, 0);
                step++;
                break;
            case 5:
                if (r51e_motEnd(WK->boss)) {
                    mode = 0;
                    step = 0;
                }
                break;
            }
            break;
        case 2:
        case 3:
        case 4:   // 4: hurt
            if (step == 0) {
                if (mode == 4) {
                    WK->boss->motionSet(RARC(105), 3, 0, 0, 0);
                } else {
                    side = mode == 2;
                    WK->boss->motionSet(RARC(mode == 2 ? 90 : 91), 3, 0, 1, 0);
                }
                step++;
            } else if (r51e_motEnd(WK->boss)) {
                mode = 0;
                step = 0;
            }
            break;
        }
        switch (arm) {
        case 0:
            if (armStep == 0) {
                WK->claw->motionSet(RARC(98), 10, 0, 4, 0);
                WK->clawTip->motionSet(RARC(99), 10, 0, 4, 0);
                armStep++;
            }
            break;
        case 1:
            if (armStep == 0) {
                WK->claw->motionSet(RARC(100), 10, 20, 0, 0);
                WK->clawTip->motionSet(RARC(102), 10, 20, 0, 0);
                SndCall(6, 2, &WK->claw->pList->world, 0, 0, 0);
                armStep++;
            } else if (armStep == 1) {
                if (WK->claw->Motion.Seq_frame >= 50.0f) {
                    if (mode == 0) {
                        mode = side == 0 ? 2 : 3;
                        step = 0;
                    }
                    armStep++;
                }
            } else {
                if (MotionCheckCrossFrame(&WK->claw->Motion, 65.0f) || MotionCheckCrossFrame(&WK->claw->Motion, 72.0f)) {
                    SndCall(6, 1, &WK->claw->pList->world, 0, 0, 0);
                }
                if (MotionCheckCrossFrame(&WK->claw->Motion, 130.0f) || r51e_motEnd(WK->claw)) {
                    arm = 0;
                    armStep = 0;
                }
            }
            break;
        case 2:
            if (armStep == 0) {
                WK->claw->motionSet(RARC(101), 5, 0, 0, 0);
                WK->clawTip->motionSet(RARC(103), 5, 0, 0, 0);
                armStep++;
            } else if (MotionCheckCrossFrame(&WK->claw->Motion, 70.0f) || r51e_motEnd(WK->claw)) {
                arm = 0;
                armStep = 0;
            }
            break;
        }
        WK->claw->setPos(&clawPos);
        SceSleep(1);
    }
}

static void r51e_start()
{
    if (!SysFlagChk(pG, SYS_START_EVT_SKIP)) {
        SceSleep(1);
        EvtMgr.EvtReadExec("event/evd/r51es00.evd", 0, 0);
    }
    EXEC(r51e_boss, 0);
    r51e_eff(pPL, 9, 4);
    r51e_eff(0, 10, 4);
    r51e_eff(0, 12, 5);
    r51e_eff(0, 26, 3);
    SndRoomStrStart(1, 0, 1);
    SndRoomBgmStart(0, 0);
    SceExit();
}

#define FADE_TIME 15

static void r51e_fade(u32 no)
{
    FadeSetW(no, FADE_TIME, 0, 0);
    while (Fade[2].flags & 1) {
        SceSleep(1);
    }
}

static void r51e_keyWait()
{
    while (!(Key.trg & 0xC0010000)) {
        SceSleep(1);
    }
}

// The result of the whole story, what it unlocks (first time), the save question, back to the title.
static void r51e_result()
{
    static char name[] = "SS/___/ada_res.dat";
    cDataSwap swap;
    IDAdaResult res;
    u32 disp_bak;
    u32 stop_bak;
    u32 size = 0;
    void* data = 0;
    int sel;

    SceEventStart(0);
    disp_bak = pG->Disp_flg;
    pG->Disp_flg = 0xFFFFFFFF;
    DpfFlagOff(pG, DPF_ID_SYSTEM);
    DpfFlagOff(pG, DPF_MESSAGE);
    DpfFlagOff(pG, DPF_COCKPIT);
    stop_bak = pG->Stop_flg;
    pG->Stop_flg = 0xFFFFFFFF;
    SpfFlagOff(pG, SPF_SCE);
    SpfFlagOff(pG, SPF_KEY);
    SpfFlagOff(pG, SPF_ID_SYSTEM);
    SceSleep(2);
    setLangExt3(name + 3);
    Dvd.FileExistCheck(name, &size);
    size += 12;
    size += 0x20000;
    swap.SwapOut((u32) pG->pRoom, size, 0);
    Dvd.ReadCheck(DvdReadN(name, 0, 0, 0, 0, 5, __FILE__, __LINE__), 0, 0, &data);
    res.init(data);
    FadeKillAll();
    r51e_fade(0x80000002);
    while (res.move() == 0) {
        SceSleep(1);
    }
    r51e_keyWait();
    r51e_fade(2);
    {
        AdasReport rep;
        rep.setReportNo(4);
    }
    if (!ExtFlagChk(pSys, EXT_GET_TOMPSON)) {
        res.omake_init(data);
        r51e_fade(0x80000002);
        cMes.MesSet(4, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1, 0x1000052, 0, 0, 4);
        while (res.omake_move() == 0) {
            SceSleep(1);
        }
        for (int i = 0; i < 16; i++) {
            cMes.Delete(i);
        }
        r51e_fade(2);
    }
    SceMesSet(MES_CORE(0x80), 1, 1, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
    sel = SceMesGetSelection();
    res.quit();
    swap.SwapIn();
    pG->game_cnt = pG->game_cnt + 1;
    if (pG->game_cnt > 99) {
        pG->game_cnt = 99;
    }
    ExtFlagOn(pSys, EXT_GET_TOMPSON);   // Leon's Chicago Typewriter at the merchant, these movies in the browser
    ExtFlagOn(pSys, EXT_0c);            // the special costume
    if (sel == 1) {
        CardSave(0, 0x12);
        SceSleep(1);
    }
    pG->Disp_flg = disp_bak;
    pG->Stop_flg = stop_bak;
    SysFlagOn(pG, SYS_SOFT_RESET);
}

static void r51e_timeEnd()
{
    Cckpt.endCountDownTimer();
}

// Area 145: the helicopter.
static void r51e_goal()
{
    SndRoomStrStop(3);
    r51e_se(0);
    r51e_timeEnd();
    SndRoomBgmStop(0, 3);
    EvtMgr.EvtReadExec("event/evd/r51es10.evd", 0, 0);
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        pG->Status_flg[3] &= ~0x1000;
        Sofdec.Initialize("movie/r332s41.sfd", 0x2000);
        SceSleep(1);
        while (Sofdec.IsActive()) {
            SceSleep(1);
        }
        if (Sofdec.isCancel()) {
            RsfSet(G_ROOM_ID, 10);
        }
    }
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        EvtMgr.EvtReadExec("event/evd/r51es20.evd", 0, 0);
    }
    pG->Status_flg[3] |= 0x1000;
    SetGameTime();
    EXEC(r51e_result, 0);
    SceExit();
}

// Area 27: she lands on the platform.
static void r51e_land()
{
    Vec pos = { -71831.47f, 26282.19f, 71039.39f };
    Vec ang = { 0.0f, 1.5707964f, 0.0f };
    int n = 0;

    SceEventStart(0);
    StaFlagOn(pG, STA_TIMER_NO_PAUSE);
    pPL->beginEvent(0);
    pPL->setNoSuspend(1);
    pPL->setPos(&pos);
    pPL->setAng(&ang);
    pPL->motionSet(RARC(106), 0, 0, 1, 0);
    while (MotionGetState(pPL) != 4) {
        if (n == 36) {
            SndCall(5, 20, &pPL->pos, 0, 0, pPL);
        }
        n++;
        SceSleep(1);
    }
    pPL->setNoSuspend(0);
    SceEventEnd(0);
    StaFlagOff(pG, STA_TIMER_NO_PAUSE);
    SceExit();
}

static void r51e_boomEnd()
{
    if (pG->Room_flg[0] & 0x40000000) {
        r51e_effDel(2);
        SndStop(WK->str, 0);
    }
    pPL->setTrans(0);
    DiedemoExec(0, 0);
    SceExit();
}

// Two minutes are over: the island goes up.
static void r51e_boom()
{
    static const u8 smd[11] = { 73, 90, 92, 98, 109, 111, 114, 117, 118, 124, 125 };
    int i;

    SceEventStart(0);
    for (i = 0; i < 11; i++) {
        SmdSetTrans(smd[i], 0);
    }
    r51e_se(0);
    CamCtrl.CutCall(13);
    r51e_effDel(3);
    r51e_eff(0, 22, 2);
    WK->str = SndStrReq(1, 280, 0x80000003, 0, 0, 0.0f);
    pG->Room_flg[0] &= ~0x40000000;
    SceSetEventCancel(1, (TaskFunc) r51e_boomEnd, 0, 1, 1);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r51e_boomEnd();
}

static void r51e_timer()
{
    SceCTask()->setNoSuspend(0);
    Cckpt.transCountDownTimer(1);
    Cckpt.startCountDownTimer(2, 0, 0);
    Cckpt.setWarningTime(0, 10, 0);
    while (Cckpt.isZeroCountDownTimer() == 0) {
        SceSleep(1);
    }
    r51e_timeEnd();
    SndEventStrStop(0);
    EXEC(r51e_boom, 0);
    StaFlagOff(pG, STA_TIMER_NO_PAUSE);
    SceExit();
}

static void r51e_alarm()
{
    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    SceEventStart(0);
    r51e_se(1);
    r51e_eff(0, 23, 3);
    CamCtrl.CutCall(15);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    CamCtrl.CutCall(16);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSleep(15);
    SceEventEnd(0);
    EXEC(r51e_timer, 0);
    WK->em[1].setEm(98, -1, 1, 1, 1);
    WK->em[2].setEm(99, -1, 1, 1, 1);
    SceExit();
}

static void r51e_at20()
{
    EXEC(r51e_alarm, 0);
    SceExit();
}

static void r51e_at21()
{
    WK->em[4].setEm(102, -1, 1, 1, 1);
    WK->em[6].setEm(108, -1, 1, 1, 1);
    SceExit();
}

static void r51e_at22()
{
    WK->em[8].setEm(110, -1, 1, 1, 1);
    SceExit();
}

static void r51e_at23()
{
    WK->em[1].destroy();
    WK->em[2].destroy();
    WK->em[4].destroy();
    WK->em[6].destroy();
    WK->em[8].destroy();
    WK->em[10].setEm(112, -1, 1, 1, 1);
    WK->em[11].setEm(113, -1, 1, 1, 1);
    WK->em[12].setEm(114, -1, 1, 1, 1);
    WK->em[13].setEm(115, -1, 1, 1, 1);
    WK->em[15].setEm(117, -1, 1, 1, 1);
    SceExit();
}

static void r51e_one(int no, int list, int jump)
{
    EmFarDelete(4, NUM_WRAP, 1, WK->em);
    if (SceCountEmAlive(16, 32) < 5) {
        WK->em[no].setEm(list, -1, 1, 1, 1);
        if (jump && WK->em[no].getPtr()) {
            WK->em[no].getPtr()->setRno(1, 67, 0, 0);
        }
    }
    SceExit();
}

static void r51e_at24()
{
    r51e_one(16, 118, 0);
}

static void r51e_at25()
{
    r51e_one(0, 4, 1);
}

static void r51e_at26()
{
    r51e_one(17, 119, 1);
}

static void Evt_R51ES10_Func(Event* e, u32)
{
    if (e->GetFuncType() == 3) {
        RsfSet(G_ROOM_ID, 10);
    }
}

void R51eInit()
{
    WK = (R51eWork*) MEM_CALLOC(sizeof(R51eWork), 1, 13);
    WireSetMot(7, RARC(70), RARC(66), RARC(71), RARC(67), RARC(72), RARC(68), RARC(73), RARC(69));
    WireSetMot(8, RARC(74), RARC(75), 0, 0, 0, 0, 0, 0);
    EmReadSearch(GetEmIdFromList(98) & 0xFF, 0, 0);
    AT_EXEC(20, r51e_at20);
    AT_EXEC(21, r51e_at21);
    AT_EXEC(22, r51e_at22);
    AT_EXEC(23, r51e_at23);
    AT_EXEC(24, r51e_at24);
    AT_EXEC(25, r51e_at25);
    AT_EXEC(26, r51e_at26);
    EXEC(r51e_start, 0);
    AT_EXEC(145, r51e_goal);
    AT_EXEC(27, r51e_land);
    EvtMgr.SetFunc("evt_r61es10_func", (void*) Evt_R51ES10_Func);
    r51e_se(0);
}

void R51eMain()
{
}
