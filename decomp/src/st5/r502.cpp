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
#include "em.h"
#include "em_set.h"
#include "em_wrap.h"
#include "wep_mod.h"
#include "emhit.h"
#include "event.h"
#include "esp.h"
#include "est.h"
#include "math_sub.h"
#include "cam_ctrl.h"
#include "fade.h"
#include "item.h"
#include "mes.h"
#include "player.h"
#include "read.h"
#include "snd.h"
#include "sscrn.h"
#include "st5_sub.h"

// Room 5-02 (Separate Ways, PS2 only): the church front with the emblem panel (seven lamps, three or four steps at a
// time) and the grate. Written from the PS2 module st5_0.rel (R502Init 0x9FA8 .. 0xEAB8); the static names are ours.
// Room save flags: 2 = item 0x3C used on the wall (area 4), 3 = item 0x76 used, 4 = the panel's part taken, 5 = panel
// solved, 7 = the grate cut with the two enemies shown, 8 = panel done (area 140 filled), 9 = the group behind area 6 saw
// Ada, 10 = game saved here / area 29 open, 11 / 12 / 13 = the groups of areas 28 / 6 / 29 came, 17 = panel halves open.

enum R502_FLAG {
    R502_PANEL_PART = 8,    // the panel asks for its part only once per visit
    R502_CUT133_END = 11
};

struct R502Work {
    u8 bgmZone;            // the player is in area 5
    u8 effKind;
    f32 grateY;            // smd 200 down
    cEmWrap em[35];
    u32 grateSe;
    cEmHit* grateHit;      // smd 200's hit body while it is up
};

static R502Work* r502_work;

#define WK r502_work
#define EXEC(func, arg) SceExec(0x12, (TaskFunc) (func), (void*) (arg), 0, SCE_PRIO_DEF_2, 0)
#define AT_EXEC(no, func) SceAtDataSet_exec(no, SCE_LEVEL10, 0, (TaskFunc) (func), 0, 1)

static void r502_grateEvent(int down);
static void r502_panel();
static void r502_panelItem();

static void r502_black()
{
    GXColor start = { 0, 0, 0, 0 };
    GXColor end = { 0, 0, 0, 0xFF };

    FadeSet(1, &start, &end, 0, 0, 0);
}

static void r502_mes(int no, u32 flags, int sel)
{
    SceMesSet(no, flags, sel, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
}

static void r502_setEm(int i, int no, int errOn)
{
    WK->em[i].setEm(no, -1, errOn, 1, 1);
}

// The part of the panel (area 130 / 140) or of the wall (150) as an item model.
static void r502_partSmall(cModel* m)
{
    m->ang.x -= 1.570796f;
    m->scale.z = 0.7f;
    m->scale.y = 0.7f;
    m->scale.x = 0.7f;
    m->setNoSuspend(1);
}

static void r502_partWall()
{
    cModel* m = SceAtItemModelPtr(150);

    if (m) {
        m->ang.y -= 1.178097f;
        m->LightInfo.EnableMask = (m->LightInfo.EnableMask & 0xDF) | 0x10;
        m->setNoSuspend(1);
        m->matUpdate();
    }
}

// ---- the bell-like target up on the wall --------------------------------------------------------------------------------

static void r502_target()
{
    Vec pos = { 36794.0f, 24251.0f, -23146.0f };
    Vec ang = { 0.0f, -1.1920075f, 0.0f };
    cEmHit* hit = SetEmHit(CORE_ARC(8), CORE_ARC(9), &pos, &ang, 1);

#ifdef RE4_PSP
    if (hit == 0) {
        SceExit();
    }
#endif
    YarareInitCube(hit, 0.0f, 0.0f, 500.0f, 1000.0f, 3000.0f, 1000.0f, 0, 1);
    for (;;) {
        if (hit->ckStatus() == 1) {
            int wep = hit->dmg.m_Wep;

            SndCall(6, (wep == 13 || wep == 15 || wep == 18 || wep == 19) ? 13 : 12, &pos, 0, 0, 0);
            SceEventStart(1);
            SceUpCut(1, 21, 0, 4);
            CamCtrl.Comeback(0);
            SceEventEnd(0);
        }
        SceSleep(1);
    }
}

// Area 4: the hole in the wall takes item 0x3C.
static void r502_wall()
{
    if (SceCheckEventStart() == 0) {
        SceExit();
    }
    SceUpCut(0, 22, 7, 4);
    ScfFlagOn(pG, 187);
    if (ItemMgr.num(0x3C) == 1) {
        r502_black();
        SubScreenOpen(SS_OPEN_ITEM, 1);
    }
    CamCtrl.Comeback(0);
    SceExit();
}

// ---- the grate (smd 200) --------------------------------------------------------------------------------------------------

static void r502_grateEnd(int down)
{
    cObj* grate = SmdGetObjPtr(200);

    EffectEspDelete(1, 4, 0, 0);
    if (WK->grateSe) {
        SndStop(WK->grateSe, 0);
        WK->grateSe = 0;
    }
    if (down == 0) {
        Vec ang;

        grate->be_flag |= 2;
        SceAtSetEnable(20, 1);
        ang = grate->ang;
        ang.y = LIMIT_ANGLE(ang.y + 1.5707964f);
        WK->grateHit = SetEmHit(CORE_ARC(8), CORE_ARC(9), &grate->pos, &ang, 1);
        if (WK->grateHit) {
            WK->grateHit->atari.init(0.0f, 0.0f, 0.0f, 300.0f, 1500.0f, 1500.0f, 1500.0f, 0, 2, 0);
            WK->grateHit->atari.setPriority(3);
            AtariFlagsAnd(&WK->grateHit->atari, 0xFEFF);
        }
        SceAtSetEnable(27, 1);
        SceAtSetEnable(21, 1);
        SceAtSetEnable(22, 1);
        grate->pos.y = WK->grateY + 3300.0f;
        grate->matUpdate();
    } else {
        if (WK->grateHit) {
            EmMgr.destroy(WK->grateHit);
            WK->grateHit = 0;
        }
        SceAtSetEnable(20, 0);
        SceAtSetEnable(27, 0);
        grate->pos.y = WK->grateY;
        grate->matUpdate();
        grate->be_flag &= ~2;
    }
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        Vec pos0 = { 44010.0f, 10780.0f, -25640.0f };
        Vec pos1 = { 42740.0f, 10800.0f, -25240.0f };
        cEm* em;

        WK->em[17].setPos(&pos0);
        WK->em[21].setPos(&pos1);
        WK->em[17].setNoSuspend(0);
        WK->em[21].setNoSuspend(0);
        if ((em = WK->em[17].getPtr()) != 0) {
            em->atari.m_flag |= 0x300;
            EmGanadoSetTmpPos(em);
        }
        if ((em = WK->em[21].getPtr()) != 0) {
            em->atari.m_flag |= 0x300;
            EmGanadoSetTmpPos(em);
        }
        RsfSet(G_ROOM_ID, 7);
    }
    pG->Stop_flg &= ~0x10000000;
    EmMgr.endEvent(0);
    ObjMgr.endEvent(0);
    SceEventEnd(0);
    CamCtrl.Comeback(0);
    SceAtSetEnable(10, 1);
    if (RsfCheck(G_ROOM_ID, 8)) {
        SceAtSetEnable(10, 0);
    }
    SceExit();
}

static void r502_grateMove(int se, int seEnd, int est, f32 spd)
{
    cObj* grate = SmdGetObjPtr(200);
    int i;

    WK->grateSe = RoomSeCall(se, 0, 0, 0, 0);
    EstSet(0, -1, 0, 0, EFF_ROOM, est, 1, (ESP_CORE_KIND) 4, 0, 0);
    for (i = 0; i < 25; i++) {
        grate->pos.y += spd;
        grate->matUpdate();
        SceSleep(1);
    }
    WK->grateSe = 0;
    RoomSeCall(seEnd, 0, 0, 0, 0);
}

static void r502_grate(int down)
{
    pG->Stop_flg |= 0x10000000;
    SceEventStart(0);
    WK->grateSe = 0;
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        Vec ang = { 0.0f, 0.11f, 0.0f };
        cEm* em;
        int i;

        for (i = 0; i < 35; i++) {
            if (WK->em[i].isActive() == 1 && WK->em[i].ckFindPL()) {
                WK->em[i].clearFindPL();
            }
        }
        CamCtrl.CutCall(19);
        WK->em[17].setNoSuspend(1);
        WK->em[21].setNoSuspend(1);
        if ((em = WK->em[17].getPtr()) != 0) {
            EmSeCall(58, &em->pos, 0x62, 0, 0, 0);
        }
        pPL->setPos(&pPL->pos);
        pPL->setAng(&ang);
        SceSetEventCancel(1, (TaskFunc) r502_grateEnd, (void*) down, -1, 1);
        SceSleep(2);
        SceSleep(38);
    } else {
        CamCtrl.CutCall(20);
        SceSetEventCancel(1, (TaskFunc) r502_grateEnd, (void*) down, -1, 1);
    }
    if (down == 0) {
        SmdGetObjPtr(200)->be_flag |= 2;
        r502_grateMove(36, 37, 17, 132.0f);
    } else if (down == 1) {
        r502_grateMove(38, 39, 18, -132.0f);
    }
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r502_grateEnd(down);
}

// Everything stands still, then the grate goes up (down == 0) or down; the first time two villagers run in.
static void r502_grateEvent(int down)
{
    EmMgr.beginEvent(0);
    ObjMgr.beginEvent(0);
    pG->Disp_flg &= ~0x80000000;
    pG->Disp_flg &= ~0x10000000;
    EffectEventDelete();
    if (RsfCheck(G_ROOM_ID, 7) == 0) {
        static Vec pos0 = { 44010.0f, 10780.0f, -25640.0f };
        static Vec pos1 = { 42740.0f, 10800.0f, -25240.0f };
        cEm* em;

        CamCtrl.CutCall(19);
        r502_setEm(17, 151, 0);
        r502_setEm(21, 155, 0);
        if ((em = WK->em[17].getPtr()) != 0) {
            AtariFlagsAnd(&em->atari, 0xFCFF);
        }
        if ((em = WK->em[21].getPtr()) != 0) {
            AtariFlagsAnd(&em->atari, 0xFCFF);
        }
        WK->em[17].setGoto(&pos0, 12);
        WK->em[21].setGoto(&pos1, 12);
    } else {
        CamCtrl.CutCall(20);
    }
    EXEC(r502_grate, down);
}

// ---- groups of enemies ------------------------------------------------------------------------------------------------------

static void r502_at28()
{
    RsfSet(G_ROOM_ID, 11);
    r502_setEm(13, 147, 1);
    SceSleep(1);
    r502_setEm(18, 152, 1);
    SceSleep(1);
    r502_setEm(19, 153, 1);
    SceExit();
}

static const u8 r502_at29Em[][2] = { { 27, 92 }, { 28, 93 }, { 29, 94 }, { 30, 77 }, { 25, 90 }, { 26, 91 } };

static void r502_at29End()
{
    int i;

    SceEventEnd(0);
    CamCtrl.Comeback(0);
    while (WK->em[29].ckGoto() == 8) {
        SceSleep(1);
    }
    WK->em[29].setGoto(&pPL->pos, 12);
    for (i = 0; i < 6; i++) {
        WK->em[r502_at29Em[i][0]].setNoSuspend(0);
    }
    SceExit();
}

// Marks em[i]'s list entry dead and takes the enemy away.
static void r502_emKill(int i)
{
    cEm* em = WK->em[i].getPtr();
    int list = (s8) pG->em_list_no;

    if (em && list >= 0) {
        EM_FLG_ROW(list)[em->emset_no >> 5] |= 0x80000000 >> (em->emset_no & 31);
    }
    WK->em[i].destroy();
}

// Area 29 (once the emblem was used): everybody else gone, six new ones with a cut.
static void r502_at29()
{
    int i;

    if (RsfCheck(G_ROOM_ID, 13)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 13);
    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    pG->Em_list[10].be_flag &= ~2;
    setEm(10, -1, 0, 1, 1);
    SceEventStart(0);
    for (i = 0; i < 35; i++) {
        if (WK->em[i].isActive() && WK->em[i].getPtr()->id != 0x3B) {
            r502_emKill(i);
        }
    }
    for (i = 0; i < 6; i++) {
        r502_setEm(r502_at29Em[i][0], r502_at29Em[i][1], 0);
    }
    for (i = 0; i < 6; i++) {
        WK->em[r502_at29Em[i][0]].setFindPL();
    }
    WK->em[27].setGoto(&pPL->pos, 12);
    WK->em[28].setGoto(&pPL->pos, 12);
    WK->em[30].setGoto(&pPL->pos, 12);
    for (i = 0; i < 6; i++) {
        WK->em[r502_at29Em[i][0]].setNoSuspend(1);
    }
    WK->em[29].setGoto(&pPL->pos, 8);
    CamCtrl.CutCall(25);
    SceSetEventCancel(1, (TaskFunc) r502_at29End, 0, -1, 1);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r502_at29End();
}

// The item of area 133 is shown with its three keepers.
static void r502_cut133End()
{
    cModel* item = SceAtItemModelPtr(133);

    CamCtrl.Comeback(0);
    WK->em[20].setNoSuspend(0);
    WK->em[6].setNoSuspend(0);
    WK->em[7].setNoSuspend(0);
    if (item) {
        item->setNoSuspend(0);
    }
    SceEventEnd(0);
    RmfFlagOn(pG, R502_CUT133_END);
    SceExit();
}

static void r502_cut133()
{
    cModel* item;

    SceEventStart(1);
    LightMgr.endEvent();
    item = SceAtItemModelPtr(133);
    if (item) {
        item->setNoSuspend(1);
        EstSet(item, -1, 0, 0, EFF_CORE, 45, 0xC01, (ESP_CORE_KIND) WK->effKind, 0, 0);
    }
    WK->em[20].setNoSuspend(1);
    WK->em[6].setNoSuspend(1);
    WK->em[7].setNoSuspend(1);
    CamCtrl.CutCall(23);
    EstSet(0, -1, 0, 0, EFF_ROOM, 20, 1, ESP_CORE_KIND_NONE, 0, 0);
    SceSetEventCancel(1, (TaskFunc) r502_cut133End, 0, -1, 1);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    r502_cut133End();
}

// em[20] sees Ada, or leaves its first routine: the other two go for her.
static void r502_watch()
{
    int seen = 0;

    if (RsfCheck(G_ROOM_ID, 9)) {
        SceExit();
    }
    SceSleep(30);
    while (WK->em[20].isActive()) {
        cEm* em = WK->em[20].getPtr();

        if (WK->em[20].ckFindPL()) {
            if (seen) {
                break;
            }
            seen = 1;
            RsfSet(G_ROOM_ID, 9);
            if (RmfFlagChk(pG, 64) && (em->r_no_0 == 1 || em->r_no_1 == 14)) {
                EXEC(r502_cut133, 0);
                while (!RmfFlagChk(pG, R502_CUT133_END)) {
                    SceSleep(1);
                }
            }
            WK->em[6].setFindPL();
            WK->em[7].setFindPL();
        } else if (em->r_no_0 != 1 || em->r_no_1 != 0) {
            RsfSet(G_ROOM_ID, 9);
            WK->em[6].setFindPL();
            WK->em[7].setFindPL();
            break;
        }
        SceSleep(1);
    }
    SceExit();
}

// Takes the Ganados over `keep` back for good, the farthest ones out of view first (module function 0xD5B8: as
// EmFarDelete, but em[6] and em[7] stay and the list entries count as dead).
static void r502_farKill(int keep)
{
    int n = SceCountEmAliveGanado() - keep;

    for (; n > 0; n--) {
        int far = EmFarSearch(35, 1, WK->em, 0xC0);

        if (far < 0) {
            break;
        }
        r502_emKill(far);
    }
}

static void r502_at6()
{
    RsfSet(G_ROOM_ID, 12);
    r502_farKill(6);
    r502_setEm(20, 154, 0);
    SceSleep(1);
    r502_setEm(6, 85, 0);
    SceSleep(1);
    r502_setEm(7, 86, 0);
    SceSleep(2);
    EXEC(r502_watch, 0);
    SceExit();
}

static void r502_at2()
{
    if (RsfCheck(G_ROOM_ID, 10)) {
        SceExit();
    }
    r502_setEm(14, 148, 0);
    SceSleep(1);
    r502_setEm(15, 149, 0);
    if (WK->em[14].isActive() == 0) {
        r502_setEm(5, 53, 0);
    }
    SceSleep(1);
    if (WK->em[15].isActive() == 0) {
        r502_setEm(4, 51, 0);
    }
    SceExit();
}

// em[33] finds Ada: em[3] comes too.
static void r502_em33()
{
    while (WK->em[33].isActive()) {
        if (WK->em[33].ckFindPL()) {
            SceSleep(75);
            WK->em[3].setGoto(&pPL->pos, 11);
            break;
        }
        SceSleep(1);
    }
    SceExit();
}

// ---- the panel ----------------------------------------------------------------------------------------------------------------

struct R502Lamp {
    u8 flag;      // Room_flg[0] bit: lit
    u8 est;
    u8 answer;
    u8 kind;
};

static R502Lamp r502_lamp[7] = {
    { 0, 9, 1, 0 }, { 1, 10, 0, 0 }, { 2, 11, 1, 0 }, { 3, 12, 1, 0 }, { 4, 13, 0, 0 }, { 5, 14, 0, 0 }, { 6, 15, 0, 0 }
};
static u8 r502_handPos;     // lamp the hand points at
static u8 r502_panelMes;
static cObj* r502_hand;     // smd 49
static cObj* r502_half0;    // smd 50 / 51: the two halves of the lid
static cObj* r502_half1;

static void r502_lampOff(int i)
{
    EffectEspDelete(0, r502_lamp[i].kind, 0, 0);
    EffectEspgenDelete(0, r502_lamp[i].kind, 0);
    EffectEfmDelete(0, r502_lamp[i].kind, 0);
}

static void r502_initPuzzle(u32 hand, u32 half0, u32 half1, u32 mes)
{
    cModel* item;
    int i;

    for (i = 0; i < 7; i++) {
        r502_lamp[i].kind = EspPullCoreKind();
    }
    r502_hand = SmdGetObjPtr(hand);
    r502_hand->be_flag |= 0x20;
    r502_half0 = SmdGetObjPtr(half0);
    r502_half1 = SmdGetObjPtr(half1);
    r502_half0->be_flag |= 0x20;
    r502_half1->be_flag |= 0x20;
    r502_panelMes = mes;
    i = RsfCheck(G_ROOM_ID, 4) ? 140 : 130;
    SceAtSetEnable(i, 1);
    item = SceAtItemModelPtr(i);
    if (item) {
        r502_partSmall(item);
    }
    AT_EXEC(10, r502_panel);
}

// The hand turns by `step` lamps and switches the one it stops at.
static void r502_handTurn(int step)
{
    f32 ang = r502_handPos * 0.8975979f;
    R502Lamp* lamp;
    int i;

    for (i = 0; i < step; i++) {
        f32 to;

        SndCall(6, 3, 0, 0, 0, 0);
        r502_handPos++;
        to = r502_handPos * 0.8975979f;
        for (;;) {
            r502_hand->pList->ang.y = -LIMIT_ANGLE(ang);
            ang += 0.10471976f;
            if (to <= ang) {
                break;
            }
            SceSleep(1);
        }
        r502_hand->pList->ang.y = -LIMIT_ANGLE(to);
        SceSleep(2);
    }
    r502_handPos %= 7;
    lamp = &r502_lamp[r502_handPos];
    if (RmfFlagChk(pG, lamp->flag)) {
        RmfFlagOff(pG, lamp->flag);
        r502_lampOff(r502_handPos);
    } else {
        RmfFlagOn(pG, lamp->flag);
        EstSet(0, -1, 0, 0, EFF_ROOM, lamp->est, 1, (ESP_CORE_KIND) lamp->kind, 0, 0);
    }
    SceSleep(15);
}

// The lid's halves slide 220 apart (close == 0) or back.
static void r502_lid(int close)
{
    f32 x0 = r502_half0->pos.x;
    f32 x1 = r502_half1->pos.x;
    f32 dir = close ? -1.0f : 1.0f;
    int i;

    if (close == 0) {
        RsfSet(G_ROOM_ID, 17);
    } else {
        RsfClear(G_ROOM_ID, 17);
    }
    SceSleep(15);
    SndCall(6, 4, 0, 0, 0, 0);
    for (i = 1; i <= 22; i++) {
        r502_half0->pos.x = x0 + dir * (i * 10.0f);
        r502_half1->pos.x = x1 - dir * (i * 10.0f);
        if (i < 22) {
            SceSleep(1);
        }
    }
    SceSleep(15);
}

static void r502_takeAt()
{
    AT_EXEC(10, r502_panelItem);
    SceAtPtr(10)->act_type = 40;
}

// Area 10 with the lid open: the part is taken out; the grate comes up.
static void r502_panelItem()
{
    cModel* item = SceAtItemModelPtr(130);

    if (item) {
        item->ang.x += 1.570796f;
        item->scale.z = 1.0f;
        item->scale.y = 1.0f;
        item->scale.x = 1.0f;
        item->pos.z = 0.0f;
        item->pos.y = 0.0f;
        item->pos.x = 0.0f;
    }
    SceAtExecute(130);
    SceAtSetEnable(10, 0);
    AT_EXEC(10, r502_panel);
    SceAtPtr(10)->act_type = 1;
    r502_grateEvent(0);
    RsfSet(G_ROOM_ID, 4);
    SceExit();
}

static int r502_panelSolved()
{
    int i;

    for (i = 0; i < 7; i++) {
        if ((RmfFlagChk(pG, r502_lamp[i].flag) != 0) != (r502_lamp[i].answer != 0)) {
            return 0;
        }
    }
    return 1;
}

static void r502_panel()
{
    int i;
    int sel;

    if (SceCheckEventStart() == 0) {
        SceExit();
    }
    if (RsfCheck(G_ROOM_ID, 4) && RsfCheck(G_ROOM_ID, 3) == 0) {   // the part is out: put one of the two back
        SceEventStart(1);
        CamCtrl.CutCall(5);
        SceSleep(1);
        r502_mes(7, 0, 1);
        RmfFlagOff(pG, R502_PANEL_PART);
        SceEventEnd(0);
        if (ItemMgr.num(0x3C) == 1 || ItemMgr.num(0x76) == 1) {
            r502_black();
            SubScreenOpen(SS_OPEN_ITEM, 1);
        }
        CamCtrl.Comeback(0);
        SceExit();
    }
    SceEventStart(0);
    LightMgr.endEvent();
    if (RsfCheck(G_ROOM_ID, 5)) {
        CamCtrl.CutCall(5);
        r502_lid(0);
        r502_takeAt();
        CamCtrl.Comeback(0);
        SceEventEnd(0);
        SceExit();
    }
    r502_handPos = 0;
    for (i = 0; i < 7; i++) {
        RmfFlagOff(pG, r502_lamp[i].flag);
    }
    CamCtrl.CutCall(5);
    SceSleep(1);
    r502_mes(r502_panelMes, 48, 1);
    SceMesWait();
    sel = 1;
    for (;;) {
        int end = 0;

        r502_mes(r502_panelMes + 1, 0x2B0, (s8) sel);
        SceMesWait();
        sel = SceMesGetSelection();
        switch (sel) {
        case 1:
            r502_handTurn(3);
            break;
        case 2:
            r502_handTurn(4);
            break;
        case -1:
        case 3:
            end = 1;
            break;
        }
        if (r502_panelSolved()) {
            RsfSet(G_ROOM_ID, 5);
            r502_lid(0);
            SceAtSetEnable(2, 1);
            r502_takeAt();
            break;
        }
        SceSleep(1);
        if (end) {
            break;
        }
    }
    r502_hand->pList->ang.y = 0.0f;
    r502_handPos = 0;
    for (i = 0; i < 7; i++) {
        r502_lampOff(i);
    }
    CamCtrl.Comeback(0);
    SceEventEnd(0);
    SceExit();
}

static void r502_panelPutStart(int se)
{
    SceEventStart(1);
    LightMgr.endEvent();
    RmfFlagOn(pG, R502_PANEL_PART);
    pG->Stop_flg |= 0x10000000;
    pG->Stop_flg |= 0x20000000;
    SceAtSetEnable(10, 0);
    CamCtrl.CutCall(5);
    SceSleep(20);
    RoomSeCall(se, 0, 0, 0, 0);
}

static void r502_panelPutEnd()
{
    r502_lid(1);
    CamCtrl.Comeback(0);
    pG->Stop_flg &= ~0x10000000;
    pG->Stop_flg &= ~0x20000000;
    SceEventEnd(0);
    r502_grateEvent(1);
}

// The items used from the sub screen: 0x3C on the wall (after 0x76 went into the panel) or back into the panel, 0x76
// into the panel.
static void r502_itemWait()
{
    for (;;) {
        int use3C = ItemMgr.check(0x3C);
        int use76 = ItemMgr.check(0x76);
        cModel* item;

        if (use3C == 1 && RsfCheck(G_ROOM_ID, 3)) {
            St5KeyOn(130);
            SceSleep(1);
            RsfSet(G_ROOM_ID, 2);
            SceAtSetEnable(4, 0);
            SceAtSetEnable(24, 1);
            SceEventStart(1);
            CamCtrl.CutCall(22);
            SceSleep(20);
            SceAtSetEnable(150, 1);
            r502_partWall();
            SndCall(6, 8, 0, 0, 0, 0);
            r502_mes(8, 0, 1);
            CamCtrl.Comeback(0);
            SceEventEnd(0);
            SceExit();
        } else if (use3C == 1) {
            r502_panelPutStart(8);
            RsfClear(G_ROOM_ID, 4);
            ItfFlagOff(pG, 115);
            SceAtSetEnable(130, 1);
            SceAtSetEnable(21, 0);
            SceAtSetEnable(22, 0);
            item = SceAtItemModelPtr(130);
            if (item) {
                r502_partSmall(item);
            }
            SceSleep(1);
            r502_mes(11, 32, 1);
            SceMesWait();
            r502_panelPutEnd();
        } else if (use76 == 1) {
            RsfSet(G_ROOM_ID, 3);
            r502_panelPutStart(9);
            RsfSet(G_ROOM_ID, 8);
            ItfFlagOff(pG, 116);
            SceAtSetEnable(140, 1);
            SceAtSetEnable(21, 0);
            SceAtSetEnable(22, 0);
            item = SceAtItemModelPtr(140);
            if (item) {
                item->setNoSuspend(1);
            }
            SceSleep(1);
            r502_mes(10, 32, 1);
            SceMesWait();
            r502_panelPutEnd();
            if (RsfCheck(G_ROOM_ID, 10) == 0) {
                RsfSet(G_ROOM_ID, 10);
                SceAtSetEnable(29, 1);
                GameSave.save(pSaveData, -1);
            }
        }
        SceSleep(1);
    }
}

// ---- areas, sound -----------------------------------------------------------------------------------------------------------------

static void r502_at1()
{
    if (SceCheckEventStart() == 0) {
        SceExit();
    }
    SndCall(6, 5, 0, 0, 0, 0);
    r502_mes(6, 0, 1);
    SceExit();
}

// Two tracks: area 5 has the second one.
static void r502_bgm()
{
    SceSleep(1);
    WK->bgmZone = 1;
    SndRoomBgmStart(0, 1);
    SndRoomBgmStart(1, 0);
    SceSleep(1);
    for (;;) {
        if (SceAtHitCheck(5) == 1) {
            if (WK->bgmZone == 0) {
                WK->bgmZone = 1;
                SndRoomBgmVolReset(1, 2000);
                SndRoomBgmVolSet(0, 1, 2000);
            }
        } else if (WK->bgmZone == 1) {
            WK->bgmZone = 0;
            SndRoomBgmVolReset(0, 2000);
            SndRoomBgmVolSet(1, 1, 2000);
        }
        SceSleep(1);
    }
}

static void r502_battleBgm()
{
    for (;;) {
        while (SceCkFindPL(0) == 0) {
            SceSleep(1);
        }
        SndRoomStrStart(1, 3, 1);
        while (SceCountEmAlive(0x60, 0x6F) != 0) {   // PS2 0x40 .. 0x4F
            SceSleep(1);
        }
        SndRoomStrStop(3);
        SceSleep(90);
    }
}

// The map marks follow the two items picked up (item flags 114, 115).
static void r502_mapMark()
{
    while (ItfFlagChk(pG, 114) == 0) {
        SceSleep(1);
    }
    ScfFlagOn(pG, 188);
    SceSleep(1);
    while (RsfCheck(G_ROOM_ID, 3) == 0 || ItfFlagChk(pG, 115) == 0) {
        SceSleep(1);
    }
    ScfFlagOn(pG, 189);
    SceSleep(1);
    SceExit();
}

// ---- room -------------------------------------------------------------------------------------------------------------------------

void R502Init()
{
    static const u8 offAt[] = { 168, 169, 170, 171, 172, 30 };
    static const u8 firstEm[][2] = {
        { 3, 45 }, { 10, 119 }, { 11, 145 }, { 12, 146 }, { 31, 87 }, { 14, 148 }, { 15, 149 }, { 33, 96 }, { 32, 95 },
        { 22, 156 }, { 23, 157 }, { 24, 158 }
    };
    cObj* grate;
    cModel* item;
    u32 i;

#line 60 "D:/ps2/Bio4/Prog/r502.cpp"
    r502_work = (R502Work*) MEM_CALLOC(sizeof(R502Work), 1, 0xd);
    EXEC(r502_bgm, 0);
    EXEC(r502_battleBgm, 0);
    EmReadSearch(0x62, 0, 0);
    for (i = 0; i < sizeof(offAt); i++) {
        SceAtSetEnable(offAt[i], 0);
    }
    r502_initPuzzle(49, 50, 51, 2);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        AT_EXEC(4, r502_wall);
        SceAtSetEnable(24, 0);
        SceAtSetEnable(150, 0);
    } else {
        SceAtSetEnable(150, 1);
        r502_partWall();
    }
    if (RsfCheck(G_ROOM_ID, 8)) {
        SceAtSetEnable(10, 0);
        SceAtSetEnable(140, 1);
        item = SceAtItemModelPtr(140);
        if (item) {
            item->setNoSuspend(1);
        }
    } else if (RsfCheck(G_ROOM_ID, 5)) {
        if (RsfCheck(G_ROOM_ID, 17)) {
            r502_takeAt();
            SmdGetObjPtr(50)->pos.x += 220.0f;
            SmdGetObjPtr(51)->pos.x -= 220.0f;
        }
    } else {
        ItfFlagOn(pG, 116);
    }
    if (RsfCheck(G_ROOM_ID, 11) == 0) {
        AT_EXEC(28, r502_at28);
    }
    AT_EXEC(2, r502_at2);
    if (RsfCheck(G_ROOM_ID, 10) == 0) {
        SceAtSetEnable(29, 0);
    }
    AT_EXEC(29, r502_at29);
    SceAtSetEnable(2, 0);
    SceAtSetEnable(20, 0);
    AT_EXEC(1, r502_at1);
    if (RsfCheck(G_ROOM_ID, 12) == 0) {
        AT_EXEC(6, r502_at6);
    }
    SceAtSetEnable(27, 0);
    EXEC(r502_em33, 0);
    EXEC(r502_target, 0);
    EXEC(r502_itemWait, 0);
    EXEC(r502_mapMark, 0);
    SceAtSetActColor(4, 1);
    grate = SmdGetObjPtr(200);
    grate->be_flag &= ~2;
    grate->pos.y -= 3300.0f;
    SceAtSetEnable(21, 0);
    SceAtSetEnable(22, 0);
    WK->grateY = grate->pos.y;
    for (i = 0; i < sizeof(firstEm) / sizeof(firstEm[0]); i++) {
        r502_setEm(firstEm[i][0], firstEm[i][1], 0);
    }
}

void R502Main()
{
}
