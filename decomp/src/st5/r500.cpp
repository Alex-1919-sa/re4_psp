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
#include "obj01.h"
#include "obj13.h"
#include "em.h"
#include "em_set.h"
#include "em_wrap.h"
#include "emdoor.h"
#include "emwindow.h"
#include "etc_model.h"
#include "event.h"
#include "esp.h"
#include "est.h"
#include "math_sub.h"
#include "cam_ctrl.h"
#include "area.h"
#include "fade.h"
#include "item.h"
#include "mes.h"
#include "motion.h"
#include "player.h"
#include "rnd.h"
#include "route_ck.h"
#include "snd.h"
#include "sofdec.h"
#include "sscrn.h"
#include "st5_sub.h"

// Room 5-00 (Separate Ways, PS2 only): the village; the bell tower, then the siege after the bell. Written from the
// PS2 module st5_0.rel (R500Init 0x5878 .. 0x95F0), which names the global functions only: the static names are ours.
// Room save flags: 0 = the opening events ran, 1 = the bell was rung (siege), 2 = rack 15 moved, 3 = the opening was
// cancelled, 5 / 6 = the helper passed area 52 / 56. Room_flg[0]: 8 = enemies keep coming, 9 = the clock of the first
// part runs, 10 = object 30 hidden; Room_flg[2] 6..12 = the part of the village the player is in (areas, every frame).
// SE positions and reinforcements follow those seven parts.

enum R500_FLAG {
    R500_EMSET = 8,
    R500_TIMER = 9,
    R500_OBJ30_OFF = 10,
    R500_PART0 = 64 + 6
};

struct R500EmCnt {
    u32 cnt;
    u32 max;
};

struct R500Work {
    cObjLadder* ladder[3];    // etc ladders 5..7: laid away until the bell
    cObj* bird;               // the helper of the scripted attacks (room models 51, 53..55)
    cEmWrap em[68];
    u32 resetTimer;           // frames since the enemies out of reach were last taken back
    u32 frame;                // length of the first part
    R500EmCnt part[7];        // reinforcements per part of the village
    u32 aliveMin;             // new enemies come when no more than these are alive
    u32 wait;
    int siege;
    u32 siegeCnt;             // reinforcements sent since the bell
    u8 effKind;
};

void EvtBlackBegin();   // event.cpp

static R500Work* r500_work;

#define WK r500_work
#define RARC(no) ROOM_ARC_PTR(pG->pRoom, no)
#define EXEC(func, arg) SceExec(0x12, (TaskFunc) (func), (void*) (arg), 0, SCE_PRIO_DEF_2, 0)
#define AT_EXEC(no, func) SceAtDataSet_exec(no, SCE_LEVEL10, 0, (TaskFunc) (func), 0, 1)

static void r500_opening();
static void r500_openingSub();
static void r500_door();
static void r500_bell();
static void r500_birdDelete();

static void r500_black()
{
    GXColor start = { 0, 0, 0, 0 };
    GXColor end = { 0, 0, 0, 0xFF };

    FadeSet(1, &start, &end, 0, 0, 0);
}

static void r500_mes(int no)
{
    SceMesSet(no, 0, 1, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
}

// The ladder motions of Ada (her own climb set from the etc archive), as r400.
static void r500_setLadderMotion(int no)
{
    cObjLadder* ladder;
    void* das;
    void* mot[20];

    if (!getRoomEtcLadder(no, &ladder, 1) || pG->pl_type != 2 || !EtcGetDasAddr(ETC_HASIGO00, &das)) {
        return;
    }
    mot[0] = RARC(41);
    mot[1] = RARC(42);
    mot[2] = RARC(43);
    mot[3] = RARC(44);
    mot[4] = RARC(45);
    mot[5] = RARC(46);
    mot[6] = GetEtcAddr(das, "et06000.fcv");
    mot[7] = GetEtcAddr(das, "et06001.fcv");
    mot[8] = GetEtcAddr(das, "et06002.fcv");
    mot[9] = RARC(47);
    mot[10] = GetEtcAddr(das, "et06003.fcv");
    mot[11] = GetEtcAddr(das, "et060000.seq");
    mot[12] = GetEtcAddr(das, "et060010.seq");
    mot[13] = GetEtcAddr(das, "et060020.seq");
    mot[14] = GetEtcAddr(das, "et060030.seq");
    mot[15] = GetEtcAddr(das, "et060031.seq");
    mot[16] = GetEtcAddr(das, "pl01106.fcv");
    mot[17] = GetEtcAddr(das, "pl01107.fcv");
    mot[18] = GetEtcAddr(das, "pl01108.fcv");
    mot[19] = GetEtcAddr(das, "pl01118.fcv");
    ladder->setMotion(mot);
}

// ---- enemies -------------------------------------------------------------------------------------------------------

// Reinforcements of the seven parts: before the bell, then after it.
static void r500_partInit(const u8* max)
{
    int i;

    for (i = 0; i < 7; i++) {
        WK->part[i].max = max[i];
        WK->part[i].cnt = 0;
    }
}

static const u8 r500_partMax[7] = { 5, 2, 3, 4, 2, 3, 2 };
static const u8 r500_partMaxSiege[7] = { 10, 4, 6, 8, 3, 4, 3 };

// List entry `emNo` into em[wrapNo] while fewer than `aliveMax` Ganados live; `part`: counted there, up to its maximum,
// and only an entry that is not out already. 1 when it came.
static int r500_emSet(int emNo, int wrapNo, R500EmCnt* part, u32 aliveMax)
{
    cEm* em;

    if (part) {
        if (part->cnt >= part->max || (pG->Em_list[emNo].be_flag & 2)) {
            return 0;
        }
    }
    if ((u32) SceCountEmAlive(0x10, 0x20) >= aliveMax) {
        return 0;
    }
    em = EmSetEvent(&pG->Em_list[emNo]);
    if (em == 0) {
        return 0;
    }
    em->emset_no = emNo;
    WK->em[wrapNo].setPtr(em, 1);
    if (part) {
        if (RsfCheck(G_ROOM_ID, 1)) {
            WK->siegeCnt++;
        }
        part->cnt++;
    }
    return 1;
}

struct R500PartEm {
    u8 emNo;
    u8 wrapNo;
};

static const R500PartEm r500_part0[] = { { 25, 13 }, { 26, 14 }, { 27, 15 }, { 30, 16 }, { 31, 17 }, { 32, 18 }, { 33, 19 }, { 0, 0 } };
static const R500PartEm r500_part1[] = { { 34, 20 }, { 35, 21 }, { 36, 22 }, { 37, 23 }, { 0, 0 } };
static const R500PartEm r500_part2[] = { { 38, 24 }, { 39, 25 }, { 40, 26 }, { 41, 27 }, { 42, 28 }, { 0, 0 } };
static const R500PartEm r500_part3[] = { { 43, 29 }, { 44, 30 }, { 46, 31 }, { 47, 32 }, { 48, 33 }, { 49, 34 }, { 50, 35 }, { 0, 0 } };
static const R500PartEm r500_part4[] = { { 54, 36 }, { 55, 37 }, { 56, 38 }, { 57, 39 }, { 0, 0 } };
static const R500PartEm r500_part5[] = { { 58, 40 }, { 59, 41 }, { 60, 42 }, { 62, 43 }, { 0, 0 } };
static const R500PartEm r500_part6[] = { { 71, 44 }, { 72, 45 }, { 73, 46 }, { 74, 47 }, { 0, 0 } };
static const R500PartEm* const r500_partEm[7] = {
    r500_part0, r500_part1, r500_part2, r500_part3, r500_part4, r500_part5, r500_part6
};

// The part of the village the player is in, -1 = none.
static int r500_partNo()
{
    int i;

    for (i = 0; i < 7; i++) {
        if (RmfFlagChk(pG, R500_PART0 + i)) {
            return i;
        }
    }
    return -1;
}

// Takes em[i] back: its list entry can be used again.
static void r500_emBack(int i)
{
    pG->Em_list[WK->em[i].getPtr()->emset_no].be_flag &= ~2;
    WK->em[i].destroy();
}

static void r500_emResetFar()
{
    int i;

    for (i = 0; i < 68; i++) {
        if (WK->em[i].isAlive() == 1 && WK->em[i].ckResetEnable()) {
            r500_emBack(i);
        }
    }
}

static void r500_emResetAll()
{
    int i;

    for (i = 0; i < 68; i++) {
        if (WK->em[i].isAlive() == 1) {
            r500_emBack(i);
        }
    }
}

// Task: em[no] walks to its point, then goes for the player.
static void r500_gotoEnd(int no)
{
    cEmGanado* em;

    if (!WK->em[no].isAlive()) {
        SceExit();
    }
    em = (cEmGanado*) WK->em[no].getPtr();
    if (em == 0) {
        SceExit();
    }
    for (;;) {
        if (!WK->em[no].isAlive()) {
            SceExit();
        }
        if (em->ckGoto() == 0) {
            break;
        }
        SceSleep(1);
    }
    WK->em[no].setFindPL();
    WK->em[no].setGoto(&pPL->pos, 11);
    SceExit();
}

struct R500Attack {
    u8 emNo;
    u8 wrapNo;
    u8 aliveMax;
    f32 x;
    f32 z;
};

static const R500Attack r500_attack40[] = { { 81, 59, 9, -1274.0f, -2943.0f }, { 82, 60, 7, -1274.0f, -2943.0f } };
static const R500Attack r500_attack41[] = {
    { 103, 65, 9, -1528.0f, -12730.0f }, { 106, 66, 9, -4971.0f, 4177.0f }, { 116, 67, 7, -4971.0f, 4177.0f }
};
static const R500Attack r500_attack42[] = {
    { 19, 5, 9, 670.0f, 3868.0f }, { 17, 3, 9, 6670.0f, 2025.0f }, { 18, 4, 7, 5057.0f, 738.0f }
};
static const R500Attack r500_attack53[] = {
    { 16, 2, 9, -12743.0f, -5781.0f }, { 14, 0, 9, -11696.0f, 2453.0f }, { 15, 1, 7, -11696.0f, 2453.0f }
};
static const R500Attack r500_attack55[] = { { 98, 63, 9, -6021.0f, 7963.0f }, { 99, 64, 7, -6021.0f, 7963.0f } };

// The group that comes with the helper's attack; stops at the first one that cannot be set.
static void r500_attackSet(const R500Attack* p, int num)
{
    int i;

    for (i = 0; i < num; i++, p++) {
        Vec pos;

        if (!r500_emSet(p->emNo, p->wrapNo, 0, p->aliveMax)) {
            return;
        }
        pos.x = p->x;
        pos.y = 0.0f;
        pos.z = p->z;
        WK->em[p->wrapNo].setGoto(&pos, 13);
        EXEC(r500_gotoEnd, p->wrapNo);
    }
}

#define ATTACK(tbl) r500_attackSet(tbl, sizeof(tbl) / sizeof(tbl[0]))

// ---- the helper's model ----------------------------------------------------------------------------------------------

static void r500_birdSet()
{
    Vec pos = { 0.0f, 0.0f, 0.0f };
    Vec ang = { 0.0f, 0.0f, 0.0f };
    int i;

    r500_birdDelete();
    WK->bird = SetObjSmd(RARC(51), RARC(52), &pos, &ang, 0x10, 1);
#ifdef RE4_PSP
    if (WK->bird == 0) {   // the PS2 writes through the null pointer
        return;
    }
#endif
    for (i = 53; i <= 55; i++) {
        cModelInfo* info = ModInfoMgr.create(RARC(i), RARC(52));

        if (info) {
            WK->bird->addModel(info);
        }
    }
    WK->bird->be_flag |= 0x1000;
    WK->bird->LightInfo.EnableMask = 4;
    WK->bird->be_flag |= 0x10;
    WK->bird->be_flag &= ~2;
}

static void r500_birdDelete()
{
    if (WK->bird) {
        ObjMgr.destroy(WK->bird);
        WK->bird = 0;
    }
}

static void r500_birdMoveEnd()
{
    for (;;) {
        if (WK->bird == 0) {
            SceExit();
        }
        if (MotionGetState(WK->bird)) {
            break;
        }
        SceSleep(1);
    }
    r500_birdDelete();
    SceExit();
}

static void r500_birdMove(void* mot)
{
    if (WK->bird == 0) {
        SceExit();
    }
    WK->bird->be_flag |= 2;
    WK->bird->motionSet(mot, 0, 0, 1, 0);
    EXEC(r500_birdMoveEnd, 0);
}

// Areas in pairs: the first one readies the helper, the second sends it with a group of enemies.
static void r500_at41()
{
    r500_birdSet();
    SceAtSetEnable(51, 1);
    SceExit();
}

static void r500_at51()
{
    r500_birdMove(RARC(56));
    EmFarDelete(4, 68, 1, WK->em);
    ATTACK(r500_attack41);
    SceExit();
}

static void r500_at42()
{
    r500_birdSet();
    SceAtSetEnable(50, 1);
    SceExit();
}

static void r500_at50()
{
    r500_birdMove(RARC(57));
    EmFarDelete(4, 68, 1, WK->em);
    ATTACK(r500_attack42);
    SceExit();
}

static void r500_at53()
{
    r500_birdSet();
    SceAtSetEnable(54, 1);
    SceExit();
}

static void r500_at54()
{
    r500_birdMove(RARC(60));
    EmFarDelete(4, 68, 1, WK->em);
    ATTACK(r500_attack53);
    SceExit();
}

static void r500_at40()
{
    r500_birdSet();
    SceAtSetEnable(52, 1);
    SceAtSetEnable(58, 1);
    SceAtSetEnable(67, 1);
    SceAtSetEnable(56, 0);
    SceAtSetEnable(57, 0);
    if (RsfCheck(G_ROOM_ID, 6) == 0) {
        SceAtSetEnable(55, 1);
    }
    SceExit();
}

static void r500_at52()
{
    r500_birdMove(RARC(58));
    EmFarDelete(4, 68, 1, WK->em);
    ATTACK(r500_attack40);
    SceAtSetEnable(52, 0);
    SceAtSetEnable(58, 0);
    SceAtSetEnable(67, 0);
    RsfSet(G_ROOM_ID, 5);
    SceExit();
}

static void r500_at55()
{
    r500_birdSet();
    SceAtSetEnable(52, 0);
    SceAtSetEnable(58, 0);
    SceAtSetEnable(67, 0);
    SceAtSetEnable(56, 1);
    SceAtSetEnable(57, 1);
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        SceAtSetEnable(40, 1);
    }
    SceExit();
}

static void r500_at56()
{
    r500_birdMove(RARC(59));
    EmFarDelete(4, 68, 1, WK->em);
    ATTACK(r500_attack55);
    SceAtSetEnable(56, 0);
    SceAtSetEnable(57, 0);
    RsfSet(G_ROOM_ID, 6);
    SceExit();
}

// Areas 58 / 67: the player left the way of area 52, back to waiting for area 40.
static void r500_at58()
{
    if (WK->bird == 0) {
        SceExit();
    }
    SceAtSetEnable(52, 0);
    SceAtSetEnable(58, 0);
    SceAtSetEnable(67, 0);
    SceAtSetEnable(40, 1);
    r500_birdDelete();
    SceExit();
}

// ---- voices and bombs -------------------------------------------------------------------------------------------------

// Where the villagers of the player's part shout from; 0 = he is in none.
static int r500_voicePos(Vec* pos)
{
    static const Vec tbl[7] = {
        { -6400.0f, 0.0f, -20274.0f }, { -8165.0f, 0.0f, 16478.0f }, { 16611.0f, 0.0f, -1563.0f },
        { 28778.0f, 2151.0f, -22141.0f }, { -15897.0f, 0.0f, -8607.0f }, { 956.0f, 0.0f, 2907.0f },
        { -40052.0f, 114.0f, 12523.0f }
    };
    int no = r500_partNo();

    if (no < 0) {
        return 0;
    }
    *pos = tbl[no];
    return 1;
}

static void r500_voice()
{
    int shouted = 0;
    Vec pos;

    SceSleep((Rnd() % 100) + 10);
    for (;;) {
        int n;
        int time;

        if (RsfCheck(G_ROOM_ID, 1)) {
            n = Rnd() % 3;
            time = Rnd() % 10 + 5;
            if (n == 1 && r500_voicePos(&pos)) {
                shouted = 1;
                SndCall(6, 8, &pos, 0, 0, 0);
                SceSleep(time);
            }
        }
        for (n = Rnd() & 3; n != 0; n--) {
            if (WK->bird == 0 && r500_voicePos(&pos)) {
                SndCall(6, 10, &pos, 0, 0, 0);
            }
            SceSleep(Rnd() % 10 + 5);
        }
        if (RsfCheck(G_ROOM_ID, 1)) {
            n = Rnd() % 3;
            time = Rnd() % 10 + 5;
            if (n == 1 && shouted == 0 && r500_voicePos(&pos)) {
                SndCall(6, 8, &pos, 0, 0, 0);
                SceSleep(time);
            }
            shouted = 0;
        }
        SceSleep((Rnd() % 80) + 10);
    }
}

// A flame bottle (obj 0x01) thrown from `from` to a random point of area 21, as r101.
static void r500_setFlameBottle(Vec* from, Vec* to)
{
    Vec zero = { 0.0f, 0.0f, 0.0f };
    Vec spd;
    cObj* obj;

    AreaGetInsidePos(to, &SceAtPtr(21)->area);
    CalcParabolaVector(&spd, from, to, 2000.0f);
    obj = SetObj01(RARC(37), RARC(38), from, &zero, &spd, 20.0f, 50.0f, 210, 5);
#ifdef RE4_PSP
    if (obj == 0) {
        return;
    }
#endif
    Obj01SetEst(obj, 1, 18, 2, 1, 17, 0, 20, 0, 0);
    EstSet(obj, -1, 0, 0, EFF_ROOM, 16, 0, ESP_CORE_KIND_NONE, obj, 0);
}

// Up on the tower (area 24): after 600 frames a bottle every 150 while somebody lives.
static void r500_bottle()
{
    int time = 0;

    for (;;) {
        if (SceCountEmAlive(0x10, 0x20) != 0) {
            time++;
            if (SceAtHitCheck(24) == 0) {
                time = 0;
            } else if (time >= 600 && time % 150 == 0) {
                Vec from = { 15307.0f, 2800.0f, -1931.0f };
                Vec to = { 17394.0f, 10800.0f, -4968.0f };

                r500_setFlameBottle(&from, &to);
            }
        }
        SceSleep(1);
    }
}

// ---- areas and events ---------------------------------------------------------------------------------------------------

static void r500_mesDoor0()
{
    SndCall(6, 38, 0, 0, 0, 0);
    r500_mes(0);
    SceExit();
}

static void r500_mesDoor2()
{
    SndCall(6, 41, 0, 0, 0, 0);
    r500_mes(0);
    SceExit();
}

static void r500_mesDoor1()
{
    SndCall(6, 39, 0, 0, 0, 0);
    r500_mes(2);
    SceExit();
}

static void r500_mesTower()
{
    r500_mes(4);
    SceExit();
}

// The door of area 25: opened by item 0x3B, used from the sub screen.
static void r500_keyWait()
{
    while (ItemMgr.check(0x3B) != 1) {
        SceSleep(1);
    }
    SndCall(6, 37, 0, 0, 0, 0);
    r500_mes(20);
    St5KeyOn(129);
    SceAtDataReset(25);
    SceExit();
}

static void r500_keyDoor()
{
    SceUpCut(1, 14, 40, 4);
    if (ItemMgr.num(0x3B) == 0) {
        CamCtrl.Comeback(0);
    } else {
        SubScreenOpen(SS_OPEN_ITEM, 1);
    }
    SceExit();
}

static void r500_at32()
{
    SceAtExecute(32);
    SceExit();
}

// The enemies the room starts with.
static void r500_firstEm()
{
    SceSleep(1);
    WK->em[6].setPtr(20, -1, 1);
    WK->em[7].setPtr(21, -1, 1);
    WK->em[8].setPtr(22, -1, 1);
    WK->em[9].setPtr(23, -1, 1);
    WK->em[10].setPtr(24, -1, 1);
    WK->em[12].setPtr(29, -1, 1);
    WK->em[56].setPtr(75, -1, 1);
    SceExit();
}

// Event functions: s03 goes black at its end; s10 cancelled skips s03 (flag 3).
static void Evt_R500S03_Func(Event* e, u32)
{
    if (e->GetFuncType() == 2) {
        r500_black();
    }
}

static void Evt_R500S10_Func(Event* e, u32)
{
    if (e->GetFuncType() == 3) {
        RsfSet(G_ROOM_ID, 3);
    }
}

static void r500_roomSound()
{
    Vec pos = { -2880.0f, 1550.0f, 2810.0f };

    SndCall(6, 88, &pos, 0, 0, 0);
}

// First visit: the shop on a second round, the two events, then the villagers find Ada.
static void r500_opening()
{
    static Vec goto0 = { -1673.0f, 0.0f, -11091.0f };
    static Vec goto1 = { -3709.0f, 0.0f, -7346.0f };
    cEm* em;

    SceEventStart(0);
    SceSleep(1);
    if (pG->game_cnt != 0) {
        r500_black();
        SubScreenOpen(SS_OPEN_SHOP, 0);
        SceSleep(1);
    }
    SceEventEnd(0);
    SceEventStart(0);
    EvtBlackBegin();   // black from the movie to the page of the chapter
    EvtMgr.EvtReadExec("event/evd/r500s10.evd", 0, EvtReadFlagNone);
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        EvtMgr.EvtReadExec("event/evd/r500s03.evd", 0, EvtReadFlagNone);
    }
    SceEventEnd(0);
    r500_black();
    SceAtExecute(172);
    // GetEmPtrFromList gives NULL for a list entry that did not come (no work left): the PS2 calls through it
    if ((em = GetEmPtrFromList(20)) != 0) {
        ((cEmGanado*) em)->setGoto(&goto0, 12);
    }
    if ((em = GetEmPtrFromList(21)) != 0) {
        ((cEmGanado*) em)->setGoto(&goto1, 12);
    }
    if ((em = GetEmPtrFromList(22)) != 0) {
        ((cEmGanado*) em)->setFindPL();
    }
    if ((em = GetEmPtrFromList(23)) != 0) {
        ((cEmGanado*) em)->setFindPL();
    }
    EXEC(r500_openingSub, 0);
    RsfSet(G_ROOM_ID, 0);
    RmfFlagOn(pG, R500_EMSET);
    SceSleep(1);
    r500_black();
    SubScreenOpen(SS_OPEN_MAP, 1);
    SceSleep(1);
    SndBgmTblSet(0x500, 1);
    SndRoomBgmStart(0, 0);
    while (!StaFlagChk(pG, 6)) {
        SceSleep(1);
    }
    r500_roomSound();
    SndRoomStrStart(1, 0, 1);
    RmfFlagOn(pG, R500_TIMER);
    SceExit();
}

static void r500_openingSub()
{
    r500_birdSet();
    r500_birdMove(RARC(64));
    SceSleep(80);
    EXEC(r500_voice, 0);
    SceExit();
}

// Doors 2 and 3 stay open until the bell (or until rack 15 was moved), then shut and work as usual.
static void r500_door()
{
    cEmDoor* door2;
    cEmDoor* door3;

    if (!getRoomEtcDoor(2, &door2, 1)) {
        SceExit();
    }
    if (!getRoomEtcDoor(3, &door3, 1)) {
        SceExit();
    }
    while (RsfCheck(G_ROOM_ID, 1) == 0 && RsfCheck(G_ROOM_ID, 2) == 0) {
        door2->setOpenLock(0);
        door3->setOpenLock(0);
        SceSleep(1);
    }
    SceSleep(1);
    door2->setCloseLock();
    door3->setCloseLock();
    SceSleep(30);
    door2->setNormal();
    door3->setNormal();
    SceExit();
}

// Area 33: ladder 7 thrown down. Area 31: the way through door 2, rack 15 broken.
static void r500_at33()
{
    SceAtSetEnable(31, 0);
    if (WK->ladder[2]) {
        WK->ladder[2]->setDowned();
    }
    SceExit();
}

static void r500_at31()
{
    cEmDoor* door;
    cEmRack* rack;

    SceAtSetEnable(33, 0);
    if (!getRoomEtcDoor(2, &door, 1)) {
        SceExit();
    }
    door->setOpenLock(0);
    if (!getRoomEtcRack(15, &rack, 1)) {
        SceExit();
    }
    rack->setBreak(&rack->pos);
    SceExit();
}

static void r500_at31End()
{
    SceSleep(900);
    SceAtSetEnable(31, 0);
    SceAtSetEnable(33, 0);
    SceExit();
}

// The item of area 148 is shown with the last enemy (list 78); its area and the grapple point (28) open.
static void r500_lastCutEnd()
{
    cEm* em = GetEmPtrFromList(78);
    cModel* item;

    if (em) {
        em->setNoSuspend(0);
    }
    item = SceAtItemModelPtr(148);
    if (item) {
        item->setNoSuspend(0);
        EffectEspDelete(0, WK->effKind, 0, 0);
        EffectEspgenDelete(0, WK->effKind, 0);
        EffectEfmDelete(0, WK->effKind, 0);
    }
    SceAtSetEnable(28, 1);
    SceEventEnd(0);
    CamCtrl.Comeback(0);
    SceExit();
}

static void r500_lastCut()
{
    cEm* em;
    cModel* item;

    while (SceCheckEventStart() == 0) {
        SceSleep(1);
    }
    SceAtSetEnable(148, 1);
    em = setEm(78, -1, 1, 1, 1);
    if (em) {
        em->setNoSuspend(1);
        em->Motion.Mot_flag &= ~0x02000000;
    }
    item = SceAtItemModelPtr(148);
    if (item) {
        item->setNoSuspend(1);
        WK->effKind = EspPullCoreKind();
        EstSet(item, -1, 0, 0, EFF_CORE, 45, 0xC01, WK->effKind, 0, 0);
    }
    SceEventStart(1);
    SceSetEventCancel(1, (TaskFunc) r500_lastCutEnd, 0, -1, 1);
    CamCtrl.CutCall(27);
    while (CamCtrl.IsMotionEnd() == 0) {
        SceSleep(1);
    }
    SceSetEventCancel(0, 0, 0, -1, 1);
    r500_lastCutEnd();
}

// The siege lasts 1800 frames (900 when the first part took more than 3629) or six reinforcements.
static void r500_siege()
{
    int time = WK->frame > 3629 ? 900 : 1800;

    while (time != 0) {
        time--;
        if (WK->siegeCnt >= 6) {
            break;
        }
        SceSleep(1);
    }
    EXEC(r500_lastCut, 0);
    SceExit();
}

// The bell (any area of the tower): the movie, new routes, the ladders down and the siege begins.
static void r500_bell()
{
    static const u8 at[] = { 44, 45, 46, 47, 48, 49, 68, 69, 70, 138 };
    static const u8 em[] = { 61, 63, 64, 65, 66, 67, 69, 70 };
    cEmRack* rack;
    cEmWindow* window;
    u32 i;

    if (RsfCheck(G_ROOM_ID, 1)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 1);
    for (i = 0; i < sizeof(at); i++) {
        SceAtSetEnable(at[i], 0);
    }
    WK->aliveMin = 1;
    RmfFlagOff(pG, R500_EMSET);
    SceEventStart(0);
    SysFlagOn(pG, SYS_SCREEN_STOP);
    if (getRoomEtcRack(15, &rack, 1)) {
        rack->setNoSuspend(0);
        rack->pos.x = 7201.0f;
        rack->pos.z = -7280.0f;
        rack->setPos(&rack->pos);
        rack->setAng(&rack->ang);
        rack->flag &= 0x7FFFFFFF;
    }
    r500_emResetAll();
    SceSleep(2);
    pG->Rtp = RARC(63);
#ifdef RE4_PSP
    RouteCkSetLoadedRoom();
#endif
    SysFlagOff(pG, SYS_SCREEN_STOP);
    Sofdec.Initialize("movie/r500_ev.sfd", 0);
    SceSleep(1);
    for (i = 0; i < sizeof(em); i++) {
        WK->em[48 + i].setEm(em[i], -1, 1, 1, 1);
    }
    if (getRoomEtcWindow(0, &window, 1)) {
        window->SetBreakModel();
    }
    for (i = 0; i < 3; i++) {
        if (WK->ladder[i]) {
            WK->ladder[i]->setOn();
        }
    }
    WK->siege = 1;
    RotMatrix(pPL->l_mat, &pPL->ang);
    TransMatrix(pPL->l_mat, &pPL->pos);
    ScaleMatrix(pPL->l_mat, &pPL->scale);
    PSMTXCopy(pPL->l_mat, pPL->mat);
    CamCtrl.m_QuasiFPS.setPlayerLocation(pPL->mat, pPL->pFloor_norm);
    CamCtrl.roomInit();
    SceEventEnd(0);
    EXEC(r500_at31End, 0);
    AT_EXEC(40, r500_at40);
    AT_EXEC(52, r500_at52);
    AT_EXEC(58, r500_at58);
    AT_EXEC(67, r500_at58);
    SceAtSetEnable(52, 0);
    SceAtSetEnable(58, 0);
    SceAtSetEnable(67, 0);
    AT_EXEC(55, r500_at55);
    AT_EXEC(56, r500_at56);
    AT_EXEC(57, r500_at56);
    SceAtSetEnable(56, 0);
    SceAtSetEnable(57, 0);
    SceAtSetEnable(41, 1);
    SceAtSetEnable(42, 1);
    SceAtSetEnable(53, 1);
    r500_partInit(r500_partMaxSiege);
    EXEC(r500_siege, 0);
    RmfFlagOn(pG, R500_EMSET);
    SceExit();
}

// ---- room --------------------------------------------------------------------------------------------------------------

void R500Init()
{
    static const u8 bellAt[] = { 44, 45, 46, 47, 48, 49, 68, 69, 70 };
    cEmDoor* door;
    cEmRack* rack;
    u32 i;

#line 60 "D:/ps2/Bio4/Prog/r500.cpp"
    r500_work = (R500Work*) MEM_CALLOC(sizeof(R500Work), 1, 0xd);
    StaFlagOn(pG, 83);
    EXEC(r500_firstEm, 0);
    AT_EXEC(32, r500_at32);
    if (getRoomEtcDoor(11, &door, 1)) {
        door->setLock(RARC(30), RARC(31), 0, 0);
    }
    if (getRoomEtcRack(13, &rack, 1)) {
        rack->setRange(0.0f, 1000.0f, 0.0f, 2000.0f);
    }
    if (getRoomEtcRack(15, &rack, 1)) {
        rack->setRange(2000.0f, 2000.0f, 0.0f, 2600.0f);
        if (RsfCheck(G_ROOM_ID, 2) == 0) {
            rack->flag |= 0x80000000;
        }
    }
    if (getRoomEtcRack(17, &rack, 1)) {
        rack->pos.x = 6656.0f;
        rack->pos.y = 902.0f;
        rack->pos.z = 8925.0f;
        rack->setRange(2000.0f, 800.0f, 0.0f, 4400.0f);
    }
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        for (i = 0; i < 3; i++) {
            if (getRoomEtcLadder(5 + i, &WK->ladder[i], 1)) {
                WK->ladder[i]->setOff();
            }
        }
    }
    if (RsfCheck(G_ROOM_ID, 0)) {
        SndBgmTblSet(0x500, 1);
        SndRoomBgmStart(0, 0);
        r500_roomSound();
    } else {
        EvtMgr.SetFunc("evt_r600s03_func", (void*) Evt_R500S03_Func);
        EvtMgr.SetFunc("evt_r600s10_func", (void*) Evt_R500S10_Func);
        EXEC(r500_opening, 0);
    }
    if (RsfCheck(G_ROOM_ID, 1) == 0) {
        EXEC(r500_door, 0);
        AT_EXEC(31, r500_at31);
        AT_EXEC(33, r500_at33);
        for (i = 0; i < sizeof(bellAt); i++) {
            AT_EXEC(bellAt[i], r500_bell);
        }
        SceAtSetEnable(148, 0);
        SceAtSetEnable(28, 0);
        AT_EXEC(138, r500_mesTower);
    } else {
        SceAtSetEnable(138, 0);
    }
    r500_partInit(r500_partMax);
    AT_EXEC(41, r500_at41);
    AT_EXEC(51, r500_at51);
    SceAtSetEnable(51, 0);
    AT_EXEC(42, r500_at42);
    AT_EXEC(50, r500_at50);
    SceAtSetEnable(50, 0);
    AT_EXEC(53, r500_at53);
    AT_EXEC(54, r500_at54);
    SceAtSetEnable(54, 0);
    r500_setLadderMotion(5);
    r500_setLadderMotion(6);
    r500_setLadderMotion(7);
    EvtMgr.SetEmWindowFcv(RARC(48), RARC(49), RARC(50));
    AT_EXEC(0, r500_mesDoor0);
    AT_EXEC(2, r500_mesDoor2);
    AT_EXEC(1, r500_mesDoor1);
    if (St5KeyChk(129) == 0) {
        AT_EXEC(25, r500_keyDoor);
        EXEC(r500_keyWait, 0);
    }
    EXEC(r500_bottle, 0);
    WK->aliveMin = 0;
    WK->wait = 150;
    WireSetMot(1, RARC(62), RARC(61), 0, 0, 0, 0, 0, 0);
}

void R500Main()
{
    int cam = CamCtrl.CurrentCameraNo();
    int part;

    if (cam == 24 || cam == 26) {
        if (!RmfFlagChk(pG, R500_OBJ30_OFF)) {
            RmfFlagOn(pG, R500_OBJ30_OFF);
            SmdSetTrans(30, 0);
        }
    } else if (RmfFlagChk(pG, R500_OBJ30_OFF)) {
        RmfFlagOff(pG, R500_OBJ30_OFF);
        SmdSetTrans(30, 1);
    }
    if (RmfFlagChk(pG, R500_TIMER) && WK->frame < 10800) {
        WK->frame++;
    }
    if (!RmfFlagChk(pG, R500_EMSET)) {
        return;
    }
    WK->resetTimer++;
    if (WK->resetTimer > 300) {
        WK->resetTimer = 1;
        r500_emResetFar();
    }
    if ((u32) SceCountEmAlive(0x10, 0x20) > WK->aliveMin) {
        return;
    }
    if (WK->aliveMin == 0) {
        if (WK->wait != 0) {
            WK->wait--;
            return;
        }
        WK->wait = 150;
    }
    part = r500_partNo();
    if (part >= 0) {
        const R500PartEm* p;

        for (p = r500_partEm[part]; p->emNo != 0; p++) {
            r500_emSet(p->emNo, p->wrapNo, &WK->part[part], 7);
        }
    }
}
