#include "types.h"
#include "main_mem.h"
#include "st_room.h"
#include "atari.h"
#include "light.h"
#include "flag_rsf.h"
#include "global.h"
#include "room_data.h"
#include "sce.h"
#include "sce_sys.h"
#include "sce_at.h"
#include "scroll.h"
#include "obj.h"
#include "em.h"
#include "event.h"
#include "esp.h"
#include "est.h"
#include "math_sub.h"
#include "cam_ctrl.h"
#include "mes.h"
#include "player.h"
#include "snd.h"
#include "sofdec.h"
#include "st5_sub.h"

// Room 5-03 (Separate Ways, PS2 only): the church, the three lights of the stained glass; the end of chapter 1. Written
// from the PS2 module st5_0.rel (R503Init 0xEEF8 .. 0x11498); the static names are ours.
// Room save flags: 1 = solved, 2 = the lights are on, 3 + 4 * n + (0..3) = angle of light n, 15 + 4 * n + (0..3) = angle
// of its dial, 27 = the chapter's end was seen.

struct R503Work {
    u8 state;           // 0 the approach, 1 the dials
    u8 step;            // 0 which dial, 1 turn it?, 2 check, 3 solved
    s8 sel;
    s8 light[3];        // quarter turns
    s8 dial[3];
    cObj* dialObj[3];   // smd 50 / 48 / 49
    cEsp* esp[3];       // the lights on the glass
    u32 se;
    Vec pos1;           // smd 1 / 2 closed
    Vec pos2;
    cObj* glass;
};

static R503Work* r503_work;

#define WK r503_work
#define RARC(no) ROOM_ARC_PTR(pG->pRoom, no)
#define EXEC(func, arg) SceExec(0x12, (TaskFunc) (func), (void*) (arg), 0, SCE_PRIO_DEF_2, 0)
#define AT_EXEC(no, func) SceAtDataSet_exec(no, SCE_LEVEL10, 0, (TaskFunc) (func), 0, 1)
#define QUARTER 1.5707964f

static const f32 r503_turnTbl[10] = { 1.0f, 3.0f, 6.0f, 10.0f, 15.0f, 20.0f, 25.0f, 6.0f, 3.0f, 1.0f };

static void r503_mes(int no, u32 flags)
{
    SceMesSet(no, flags, 1, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
}

static void r503_est(int no, u32 flag, int kind)
{
    EstSet(0, -1, 0, 0, EFF_ROOM, no, flag, (ESP_CORE_KIND) kind, 0, 0);
}

static void r503_espKindDelete(int kind)
{
    EffectEspDelete(1, kind, 0, 0);
    EffectEspgenDelete(1, kind, 0);
    EffectEfmDelete(1, kind, 0);
}

// The three lights in one of their sets (1 projected, 2 .. 4 the cuts of the check), 0 = none.
static void r503_lights(int set)
{
    static const u8 est[4][3] = { { 5, 13, 9 }, { 6, 14, 10 }, { 7, 15, 11 }, { 8, 16, 12 } };
    int i;

    for (i = 0; i < 3; i++) {
        if (WK->esp[i]) {
            PushEsp(WK->esp[i]);
        }
    }
    for (i = 0; i < 3; i++) {
        if (set == 0 || EspEstSetSelect(EFF_ROOM, est[set - 1][i], 0, &WK->esp[i], 1) != 1) {
            WK->esp[i] = 0;
        } else {
            WK->esp[i]->m_Ang.z = WK->light[i] * QUARTER;
        }
    }
}

static void r503_wayClosed()
{
    SceAtSetEnable(9, 0);
    SceAtSetEnable(10, 0);
    SmdGetObjPtr(1)->be_flag &= ~2;
    SmdGetObjPtr(2)->be_flag &= ~2;
    SceAtSetEnable(12, 0);
    SceAtSetEnable(13, 0);
    SceAtSetEnable(4, 0);
    SceAtSetEnable(3, 0);
    SceAtSetEnable(5, 1);
}

static void r503_wayShown()
{
    SmdGetObjPtr(1)->be_flag |= 2;
    SmdGetObjPtr(2)->be_flag |= 2;
    SmdGetObjPtr(1)->pos = WK->pos1;
    SmdGetObjPtr(2)->pos = WK->pos2;
}

// The dials stay as the player left them; the quarter turn of each is one of four save flags.
static void r503_load(int first, s8* no)
{
    int i;
    int n;

    for (n = 0; n < 3; n++) {
        for (i = 0; i < 4; i++) {
            if (RsfCheck(G_ROOM_ID, first + n * 4 + i)) {
                no[n] = i;
            }
        }
    }
}

static void r503_puzzle();

static void r503_puzzleInit()
{
    static const s8 start[3] = { 1, 3, 0 };
    static const u8 smd[3] = { 50, 48, 49 };
    int i;

    if (RsfCheck(G_ROOM_ID, 1)) {
        WK->light[0] = WK->light[1] = WK->light[2] = 0;
        r503_wayClosed();
        r503_est(37, 1, 2);
        r503_load(15, WK->dial);
    } else {
        SceAtDataSet_exec(8, SCE_LEVEL10, 8, (TaskFunc) r503_puzzle, 0, 1);
        if (RsfCheck(G_ROOM_ID, 2) == 0) {
            for (i = 3; i < 27; i++) {
                RsfClear(G_ROOM_ID, i);
            }
            for (i = 0; i < 3; i++) {
                WK->light[i] = start[i];
                WK->dial[i] = 0;
                RsfSet(G_ROOM_ID, 3 + i * 4 + WK->light[i]);
                RsfSet(G_ROOM_ID, 15 + i * 4 + WK->dial[i]);
            }
        } else {
            r503_load(3, WK->light);
            r503_load(15, WK->dial);
            for (i = 0; i < 4; i++) {
                r503_est(i, 1, 2);
            }
            r503_lights(1);
        }
        r503_est(17, 1, 3);
        SceAtSetEnable(5, 0);
    }
    for (i = 0; i < 3; i++) {
        WK->dialObj[i] = SmdGetObjPtr(smd[i]);
        WK->dialObj[i]->ang.z = WK->dial[i] * QUARTER;
        WK->dialObj[i]->matUpdate();
    }
}

// The beams (smd 27 / 25 / 26) point from their lamps at the lights.
static void r503_beam(int i)
{
    static const u8 smd[3] = { 27, 25, 26 };
    cObj* beam = SmdGetObjPtr(smd[i]);
    Vec x = { 0.0f, 1.0f, 0.0f };
    Vec z;
    Mtx m;

    if (WK->esp[i] == 0) {
        return;
    }
    PSVECSubtract(&beam->pos, &WK->esp[i]->m_Pos, &z);
    SetOrientationZX(&z, &x, m);
    Matrix2AxisAngle(m, &beam->ang);
    beam->matUpdate();
}

// ---- the end of the puzzle -------------------------------------------------------------------------------------------------

static void r503_puzzleEnd(int solved)
{
    if (solved) {
        SndStop(WK->se, 0);
        r503_wayShown();
        RsfClear(G_ROOM_ID, 2);
        r503_espKindDelete(2);
        r503_lights(0);
        r503_est(37, 0x801, 2);
        EvtMgr.EvtReadExec("event/evd/r503s00.evd", 0, EvtReadFlagFadeOut);
        RsfSet(G_ROOM_ID, 27);
        SceSetEventCancel(0, 0, 0, -1, 1);
        SceSetMissionEnd(ADA_MISSION_1, 21);
        SceEventEnd(0);
    } else {
        SceEventEnd(0);
    }
    CamCtrl.Comeback(0);
    SceExit();
}

// One quarter turn back of dial `i` and its light.
static void r503_turn(int i, f32 dir)
{
    int t;

    RoomSeCall(5, 0, 0, 0, 0);
    for (t = 0; t < 10; t++) {
        f32 a = r503_turnTbl[t] * 0.017453292f * dir;

        if (WK->esp[i]) {
            WK->esp[i]->m_Ang.z += a;
        }
        WK->dialObj[i]->ang.z += a;
        WK->dialObj[i]->matUpdate();
        SceSleep(1);
    }
    if (WK->esp[i]) {
        WK->esp[i]->m_Ang.z = WK->light[i] * QUARTER;
    }
    WK->dialObj[i]->ang.z = WK->dial[i] * QUARTER;
    WK->dialObj[i]->matUpdate();
}

// The lights are effects 06 (esp06.cpp, a sprite on a path): bit 2 of its Flg (second byte of its own work) = arrived.
static void r503_waitEsp(cEsp* esp)
{
    while (esp && (esp->m_Be_flg & 1) && esp->m_Id == 6 && !(((u8*) (esp + 1))[1] & 4)) {
        SceSleep(1);
    }
}

// state 0: up to the lamps; the first time they are lit.
static void r503_approach()
{
    int i;

    SceEventStart(1);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        r503_est(41, 1, 4);
        CamCtrl.CutCall(4);
        SceSleep(30);
        r503_lights(1);
        for (i = 0; i < 4; i++) {
            r503_est(i, 1, 2);
        }
        RoomSeCall(15, 0, 0, 0, 0);
        RsfSet(G_ROOM_ID, 2);
        while (CamCtrl.IsMotionEnd() == 0) {
            SceSleep(1);
        }
        SceSleep(30);
    }
    r503_espKindDelete(4);
    CamCtrl.CutCall(2);
    WK->state++;
}

// Glass, light 0 turned by `light[0]`: the picture the three lights make together.
static const u8 r503_pictTbl[64] = {
    0x17, 0x18, 0x16, 0x15, 0x21, 0x24, 0x23, 0x22, 0x1D, 0x20, 0x1F, 0x1E, 0x19, 0x1C, 0x1B, 0x1A,
    0x1A, 0x19, 0x1C, 0x1B, 0x15, 0x17, 0x18, 0x16, 0x22, 0x21, 0x24, 0x23, 0x1E, 0x1D, 0x20, 0x1F,
    0x1F, 0x1E, 0x1D, 0x20, 0x1B, 0x1A, 0x19, 0x1C, 0x16, 0x15, 0x17, 0x18, 0x23, 0x22, 0x21, 0x24,
    0x24, 0x23, 0x22, 0x21, 0x20, 0x1F, 0x1E, 0x1D, 0x1C, 0x1B, 0x1A, 0x19, 0x18, 0x16, 0x15, 0x17
};

static void r503_check()
{
    static const f32 pictAng[4] = { 0.0f, 1.0f, 2.0f, 3.0f };
    cEsp* pict;

    CamCtrl.CutCall(6);
    r503_lights(2);
    r503_waitEsp(WK->esp[0]);
    r503_espKindDelete(3);
    r503_lights(4);
    if (EspEstSetSelect(EFF_ROOM, r503_pictTbl[WK->light[2] + WK->light[1] * 4 + WK->light[0] * 16], 0, &pict, 1) == 1) {
        pict->m_Ang.z = pictAng[WK->light[0]] * QUARTER;
    }
    if (WK->light[0] == 2 && WK->light[1] == 2 && WK->light[2] == 2) {
        RoomSeCall(4, 0, 0, 0, 0);
        r503_est(4, 1, 2);
        SceSleep(60);
        WK->step++;
        return;
    }
    SceSleep(15);
    r503_mes(5, 32);
    CamCtrl.CutCall(7);
    r503_lights(3);
    r503_est(17, 1, 3);
    r503_waitEsp(WK->esp[0]);
    r503_lights(1);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    CamCtrl.CutCall(2);
    WK->step = 0;
}

// Solved: the lights turn upright, the way (smd 1 / 2) comes down.
static void r503_solved()
{
    cObj* o1 = SmdGetObjPtr(1);
    cObj* o2 = SmdGetObjPtr(2);
    int i;
    int t;

    RsfSet(G_ROOM_ID, 1);
    SceAtDataReset(8);
    RsfClear(G_ROOM_ID, 2);
    SceSleep(15);
    SceSleep(15);
    RoomSeCall(5, 0, 0, 0, 0);
    for (t = 0; t < 10; t++) {
        for (i = 0; i < 3; i++) {
            if (WK->esp[i]) {
                WK->esp[i]->m_Ang.z -= r503_turnTbl[t] * 0.017453292f * -2.0f;
            }
        }
        SceSleep(1);
    }
    SceSleep(30);
    CamCtrl.CutCall(5);
    WK->se = RoomSeCall(13, 0, 0, 0, 0);
    SceSetEventCancel(1, (TaskFunc) r503_puzzleEnd, (void*) 1, -1, 1);
    r503_est(42, 1, 4);
    o1->be_flag |= 2;
    o2->be_flag |= 2;
    o1->pos.y += 2640.0f;
    o2->pos.y += 2640.0f;
    for (t = 30; t < 150; t++) {
        o1->pos.y -= 22.0f;
        o1->matUpdate();
        o2->pos.y -= 22.0f;
        o2->matUpdate();
        SceSleep(1);
    }
    RoomSeCall(14, 0, 0, 0, 0);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSleep(15);
    SceSetEventCancel(0, 0, 0, -1, 1);
    r503_puzzleEnd(1);
}

static int r503_ask(int no)
{
    cMes.MesSet(no, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1, 0x100052, 0, 0, 4);
    return SceMesGetSelection();
}

static void r503_dials()
{
    int sel;
    int light;
    int dial;

    switch (WK->step) {
    case 0:
        sel = r503_ask(3);
        if (sel == 4) {
            WK->step = 2;
        } else if (sel == -1 || sel == 5) {
            r503_puzzleEnd(0);
        } else {
            WK->step++;
            WK->sel = sel - 1;
        }
        break;
    case 1:
        sel = WK->sel;
        light = WK->light[sel];
        dial = WK->dial[sel];
        if (r503_ask(4) != 1) {
            WK->step--;
            break;
        }
        WK->light[sel] = (light + 3) & 3;
        WK->dial[sel] = (dial + 3) & 3;
        r503_turn(sel, -1.0f);
        RsfClear(G_ROOM_ID, 3 + sel * 4 + light);
        RsfClear(G_ROOM_ID, 15 + sel * 4 + dial);
        RsfSet(G_ROOM_ID, 3 + sel * 4 + WK->light[sel]);
        RsfSet(G_ROOM_ID, 15 + sel * 4 + WK->dial[sel]);
        break;
    case 2:
        r503_check();
        break;
    case 3:
        r503_solved();
        break;
    }
}

// Area 8.
static void r503_puzzle()
{
    WK->state = 0;
    WK->step = 0;
    for (;;) {
        if (WK->state == 0) {
            r503_approach();
        } else {
            r503_dials();
        }
        SceSleep(1);
    }
}

// ---- areas, sound -------------------------------------------------------------------------------------------------------------

static void r503_at0()
{
    RoomSeCall(1, 0, 0, 0, 0);
    r503_mes(0, 0);
    SceExit();
}

static void r503_at17()
{
    RoomSeCall(0, 0, 0, 0, 0);
    r503_mes(1, 0);
    SceExit();
}

// The room's sound area 0 is off while the player is in the part of Room_flg[2] bit 0.
static void r503_seAt()
{
    int old = 0;

    for (;;) {
        int now = RmfFlagChk(pG, 64) != 0;

        if (now != old) {
            SeAtSetOnOff(0, now == 0);
        }
        old = now;
        SceSleep(1);
    }
}

static void r503_battleBgm()
{
    for (;;) {
        while (SceCkFindPL(0) == 0) {
            SceSleep(1);
        }
        SndRoomStrStart(1, 3, 1);
        while (SceCountEmAliveGanado() != 0) {
            SceSleep(1);
        }
        SndRoomStrStop(3);
        SceSleep(90);
    }
}

// ---- room --------------------------------------------------------------------------------------------------------------------------

void R503Init()
{
    static Vec pos = { 0.0f, 9826.0f, -2072.0f };
    static Vec ang = { 0.0f, 0.0f, 0.0f };

#line 60 "D:/ps2/Bio4/Prog/r503.cpp"
    r503_work = (R503Work*) MEM_CALLOC(sizeof(R503Work), 1, 0xd);
    WK->glass = SetObjSmd(RARC(31), RARC(32), &pos, &ang, 0x10, 1);
    if (WK->glass) {
        WK->glass->be_flag |= 0x1000;
    }
    SceAtSetEnable(23, 0);
    r503_puzzleInit();
    r503_wayClosed();
    WK->pos1 = SmdGetObjPtr(1)->pos;
    WK->pos2 = SmdGetObjPtr(2)->pos;
    AT_EXEC(0, r503_at0);
    AT_EXEC(17, r503_at17);
    SceAtSetEnable(19, 0);
    EXEC(r503_seAt, 0);
    EXEC(r503_battleBgm, 0);
}

void R503Main()
{
    int i;

    if (RsfCheck(G_ROOM_ID, 2)) {
        for (i = 0; i < 3; i++) {
            r503_beam(i);
        }
    }
}
