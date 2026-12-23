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

// Room 5-07 (Separate Ways, PS2 only): the farm (r104 / r107 of the disc 1): villagers keep coming until Ada reaches the
// house (r507s00), then the army's Ganados. From the PS2 module st5_0.rel (0x16900 .. 0x180E0); the static names are ours.
// Room save flags: 0 = r507s00 seen, 1 / 2 = shelves, 3 = saved for the retry, 4 = area 27 passed, 5 = area 28 passed.

struct R507Work {
    int bgm;
    cEmWrap em[6];      // 0 .. 3 = list 141 .. 144, 4 / 5 = the ones that come again (list 145 / 146)
    cEmWrap old[4];     // bodies of 4 / 5 still lying about
    cEmWrap sub[9];
    u16 out;            // bits of em[] that came
    u16 replaced;       // bits of em[0 .. 3] already replaced by 4 / 5
    u16 oldUse;
    s16 timer;
    s16 count;          // times 4 / 5 came again
};

static R507Work* r507_work;

#define WK r507_work

static const u8 r507_list[9] = { 150, 151, 132, 134, 135, 136, 152, 137, 139 };
static const u8 r507_find[5] = { 2, 3, 6, 7, 8 };

static void r507_set(int no, int list, int mode)
{
    cEm* em;

    if (no >= 4) {
        int i;

        for (i = 0; i < 4; i++) {
            if (!(WK->oldUse & (1 << i))) {
                break;
            }
        }
        if (i >= 4) {
            return;
        }
        WK->old[i] = WK->em[no];
        WK->oldUse |= 1 << i;
    }
    em = EmSetEvent(&pG->Em_list[list]);
    if (em == errEm) {
        return;
    }
    em->emset_no = list;
    WK->em[no].setPtr(em, 1);
    WK->em[no].setFlag(1);
    if (mode) {
        WK->em[no].setGoto(&pPL->pos, mode);
    } else {
        WK->em[no].setFindPL();
    }
}

// The first four; when two of them have fallen, 4 and 5 come.
static void r507_replace()
{
    int i;
    int no;

    if ((WK->out & 0xF) != 0xF) {
        for (i = 0; i < 4; i++) {
            cEm* em;

            if (WK->out & (1 << i)) {
                continue;
            }
            em = GetEmPtrFromList(141 + i);
            if (em) {
                WK->em[i].setPtr(em, 1);
                WK->out |= 1 << i;
            }
        }
        if ((WK->out & 0xF) != 0xF) {
            return;
        }
    }
    if ((WK->out & 0x30) == 0x30) {
        return;
    }
    for (i = 0; i < 4; i++) {
        if ((WK->replaced & (1 << i)) || WK->em[i].isActive() == 1) {
            continue;
        }
        no = (WK->out & 0x30) == 0 ? (Rnd() & 1) : ((WK->out & 0x10) ? 1 : 0);
        r507_set(no + 4, no + 145, 15);
        WK->out |= 1 << (no + 4);
        WK->replaced |= 1 << i;
        return;
    }
}

static void r507_again()
{
    int i;

    if ((WK->out & 0x30) == 0) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if ((WK->out & (1 << (i + 4))) && WK->em[i + 4].isActive() != 1) {
            r507_set(i + 4, i + 145, 15);
            WK->count++;
            return;
        }
    }
}

static void r507_clearOld()
{
    int i;

    for (i = 0; i < 4; i++) {
        if (!(WK->oldUse & (1 << i)) || WK->old[i].isAlive() != 1 || WK->old[i].isActive() || !WK->old[i].ckResetEnable()) {
            continue;
        }
        WK->old[i].destroy();
        WK->oldUse &= ~(1 << i);
    }
}

// Room_flg 3: nobody is by the house.
static void r507_checkHouse()
{
    int num = 0;
    u32 i;

    for (i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);

        if (em->id < 16 || em->id > 32 || (em->be_flag & 0x201) != 1 || em->checkStatus(5) == 0) {
            continue;
        }
        if (117527.0f < em->pos.x && em->pos.x < 123447.0f && -27359.0f < em->pos.z && em->pos.z < -17213.0f) {
            num++;
        }
    }
    if (num == 0) {
        pG->Room_flg[0] |= 0x10000000;
    } else {
        pG->Room_flg[0] &= ~0x10000000;
    }
}

static void r507_crowd()
{
    SceSleep(1);
    while (RsfCheck(G_ROOM_ID, 0) == 0) {
        if (!(pG->Room_flg[2] & 0x80000000) && WK->count < 6) {
            r507_replace();
            r507_again();
        }
        r507_checkHouse();
        SceSleep(1);
    }
    SceExit();
}

// The house door: 20 on the way in, 24 / 25 once inside; only with nobody near.
static void r507_door()
{
    while (RsfCheck(G_ROOM_ID, 0) == 0) {
        int clear = (pG->Room_flg[0] & 0x10000000) != 0;

        if (pG->Room_flg[2] & 0x40000000) {
            if (!(pG->Room_flg[0] & 0x20000000)) {
                SceAtSetEnable(20, clear);
            } else {
                SceAtSetEnable(24, clear);
                SceAtSetEnable(25, clear);
            }
            pG->Room_flg[0] |= 0x20000000;
        } else {
            pG->Room_flg[0] &= ~0x20000000;
        }
        SceSleep(1);
    }
    SceAtSetEnable(20, 0);
    SceAtSetEnable(24, 0);
    SceAtSetEnable(25, 0);
    SceExit();
}

static void r507_shelf(int no, int opened)
{
    cObj* a = SmdGetObjPtr(no ? 43 : 41);
    cObj* b = SmdGetObjPtr(no ? 44 : 42);
    int i;

    if (a == 0 || b == 0) {
        return;
    }
    a->be_flag |= 0x20;
    b->be_flag |= 0x20;
    if (opened == 1) {
        a->pList->ang.y = -1.9198622f;
        b->pList->ang.y = 1.9198622f;
        return;
    }
    SndCall(6, 26, 0, 0, 0, 0);
    for (i = 0; i < 30; i++) {
        a->pList->ang.y += -0.063995406f;
        b->pList->ang.y += 0.063995406f;
        SceSleep(1);
    }
}

static void r507_openedShelf(int no)
{
    r507_shelf(no, 1);
}

static void r507_openShelf(int no)
{
    r507_shelf(no, 0);
}

static void r507_at27()
{
    int alive;

    RsfSet(G_ROOM_ID, 4);
    EmFarDelete(2, 9, 1, WK->sub);
    alive = SceCountEmAlive(16, 32);
    if (alive <= 8) {
        St5EmSub(WK->sub, r507_list, alive <= 2 ? 2 : alive, 8, 1);
    }
    SceExit();
}

static void r507_findPL()
{
    int i;

    for (i = 0; i < 5; i++) {
        WK->sub[r507_find[i]].setFindPL();
    }
}

static void r507_at28()
{
    RsfSet(G_ROOM_ID, 5);
    r507_findPL();
    SceExit();
}

static void r507_house()
{
    Vec pos = { 119682.0f, -7720.0f, -26880.0f };
    Vec ang = { 0.0f, 2.0f, 0.0f };
    cEmDoor* door;

    if (RsfCheck(G_ROOM_ID, 0)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 0);
    SndRoomStrStop(3);
    SceEventStart(0);
    EvtMgr.EvtReadExec("event/evd/r507s00.evd", 0, 0);
    SceEventEnd(0);
    St5Black();
    ScfFlagOn(pG, 193);
    SubScreenOpen(2, 1);
    if (getRoomEtcDoor(8, &door, 1)) {
        door->setNormal();
    }
    SceAtSetEnable(26, 0);
    SceDestroyEm(16, 32);
    SceSleep(1);
    setEm(148, -1, 1, 1, 1);
    SceSleep(1);
    setEm(149, -1, 1, 1, 1);
    SceSleep(1);
    St5EmSub(WK->sub, r507_list, 0, 1, 1);
    SceAtSetEnable(17, 0);
    pPL->setPos(&pos);
    pPL->setAng(&ang);
    RsfSet(G_ROOM_ID, 3);
    GameSave.save(pSaveData, -1);
    AT_EXEC(27, r507_at27);
    SceAtSetEnable(27, 1);
    AT_EXEC(28, r507_at28);
    SceAtSetEnable(28, 1);
    SceExit();
}

static void r507_at25()
{
    EXEC(r507_house, 0);
    SceAtSetEnable(25, 0);
    SceExit();
}

static void r507_bgm(int on)
{
    if (on == 1) {
        if (WK->bgm == 0) {
            WK->bgm = 1;
            SndRoomStrStart(1, 3, 1);
        }
    } else if (WK->bgm == 1) {
        WK->bgm = 0;
        SndRoomStrStop(3);
    }
    SceExit();
}

// Hens and a cow about the farm.
static void r507_animals()
{
    static const s16 tbl[6][9] = {
        // id type set hp  x y z  ang  range
        { 41, 0, 1, 10, 7772, -574, -2608, -7918, 11 },   { 41, 0, 1, 10, 7723, -574, -2608, -7918, 10 },
        { 41, 0, 1, 10, 7902, -574, -2611, -7918, 11 },   { 46, 1, 0, 1000, 11412, -825, -3360, -3549, 0 },
        { 46, 0, 1, 1000, 11111, -658, -3526, 15291, 0 }, { 46, 1, 1, 1000, 10919, -656, -3286, -9648, 0 },
    };
    int i;

    for (i = 0; i < 6; i++) {
        EM_LIST d;

        memset(&d, 0, sizeof(d));
        d.id = tbl[i][0];
        d.type = tbl[i][1];
        d.set = tbl[i][2];
        d.hp = tbl[i][3];
        d.pos[0] = tbl[i][4];
        d.pos[1] = tbl[i][5];
        d.pos[2] = tbl[i][6];
        d.rot[1] = tbl[i][7];
        d.room = pG->room_id;
        d.Guard_r = tbl[i][8];
        EmSetEvent(&d);
    }
}

void R507Init()
{
    static const u8 off[] = { 11, 13, 3, 2, 14, 21 };
    Vec pos = { 33528.0f, -7745.0f, -10770.0f };
    Vec ang = { 0.0f, 2.75f, 0.0f };
    cEmDoor* door;
    cEmRack* rack;
    cEmHit* hit;
    u32 i;

#line 60 "D:/ps2/Bio4/Prog/r507.cpp"
    r507_work = (R507Work*) MEM_CALLOC(sizeof(R507Work), 1, 0xd);
    for (i = 0; i < sizeof(off); i++) {
        SceAtSetEnable(off[i], 0);
    }
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        SceAtSetEnable(27, 0);
        SceAtSetEnable(28, 0);
    }
    EmReadSearch(18, 0, 0);
    if (RsfCheck(G_ROOM_ID, 0) == 0) {
        EXEC(r507_door, 0);
        AT_EXEC(20, r507_house);
        AT_EXEC(24, r507_house);
        AT_EXEC(25, r507_at25);
        EXEC(r507_crowd, 0);
        if (getRoomEtcDoor(8, &door, 1)) {
            door->setCloseLock();
        }
    } else {
        SceAtSetEnable(26, 0);
        SceAtSetEnable(17, 0);
        SceDestroyEm(16, 32);
        if (RsfCheck(G_ROOM_ID, 4) == 0) {
            St5EmSub(WK->sub, r507_list, 0, 1, 0);
            AT_EXEC(27, r507_at27);
        } else {
            St5EmSub(WK->sub, r507_list, 2, 8, 0);
        }
        if (RsfCheck(G_ROOM_ID, 5) == 0) {
            AT_EXEC(28, r507_at28);
        } else {
            r507_findPL();
        }
    }
    SceAtSetEnable(20, 0);
    SceAtSetEnable(24, 0);
    SceAtSetEnable(25, 0);
    SceSetItemEvent(6, 133, 1, 6, r507_openShelf, r507_openedShelf, (void*) 0, 0);
    SceSetItemEvent(7, 134, 2, 7, r507_openShelf, r507_openedShelf, (void*) 1, 0);
    r507_animals();
    if (getRoomEtcRack(0, &rack, 1)) {
        rack->pos.x += 1800.0f;
        rack->setRange(0.0f, 0.0f, 0.0f, 0.0f);
    }
    hit = SetEmHit(RARC(36), RARC(37), &pos, &ang, 2);
    if (hit) {
        hit->setBeetle(RARC(38), RARC(40), RARC(39));
    }
    SceAtDataSet_exec(4, SCE_LEVEL10, 0, (TaskFunc) r507_bgm, (void*) 1, 1);
    SceAtDataSet_exec(5, SCE_LEVEL10, 0, (TaskFunc) r507_bgm, 0, 1);
}

void R507Main()
{
    if (RsfCheck(G_ROOM_ID, 0)) {
        return;
    }
    if (++WK->timer > 60) {
        WK->timer = 1;
        r507_clearOld();
    }
}
