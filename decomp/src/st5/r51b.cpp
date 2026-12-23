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

// Room 5-1b (Separate Ways, PS2 only): the machine rooms below the tower (r326), chapter 5. From the PS2 module st5_0.rel
// (0x31FA8 .. 0x32B08); the static names are ours. Room save flags: 0 / 1 = the drawer and the cabinet, 3 = the box fell,
// 5 = the enemies of area 10 have come.

struct R51bWork {
    cEmWrap em[3];
    cObj* cloth;
    int pad;
};
static R51bWork* r51b_work;

static void r51b_add(cModel* m, Vec* pos, Vec* ang, f32 k)
{
    m->pos.x += pos->x * k;
    m->pos.y += pos->y * k;
    m->pos.z += pos->z * k;
    m->pList->ang.x += ang->x * k;
    m->pList->ang.y += ang->y * k;
    m->pList->ang.z += ang->z * k;
}

// Opens thing `no` (0 drawer, 1 cabinet, 2 the box), at once with `now`.
static void r51b_open(int no, int now)
{
    Vec pos = { 0.0f, 0.0f, 0.0f };
    Vec ang = { 0.0f, 0.0f, 0.0f };
    cModel* m = 0;
    cModel* item = 0;
    int se = 0;
    int i;

    switch (no) {
    case 0:
        m = SmdGetObjPtr(48);
        item = SceAtItemModelPtr(128);
        pos.z = 300.0f;
        se = 27;
        break;
    case 1:
        m = SmdGetObjPtr(49);
        ang.y = 2.7925267f;
        se = 24;
        break;
    case 2:
        m = SmdGetObjPtr(50);
        ang.x = 1.5707964f;
        se = 19;
        break;
    default:
        SceExit();
    }
    if (m == 0) {
        return;
    }
    m->setMove(1);
    if (now == 1) {
        r51b_add(m, &pos, &ang, 1.0f);
        if (item) {
            r51b_add(item, &pos, &ang, 1.0f);
        }
        return;
    }
    RoomSeCall(se, 0, 0, 0, 0);
    for (i = 0; i < 30; i++) {
        r51b_add(m, &pos, &ang, 1.0f / 30.0f);
        if (item) {
            r51b_add(item, &pos, &ang, 1.0f / 30.0f);
        }
        SceSleep(1);
    }
}

static void r51b_openItem(int no)
{
    r51b_open(no, 0);
}

static void r51b_openedItem(int no)
{
    r51b_open(no, 1);
    SceExit();
}

static void r51b_at10()
{
    if (RsfCheck(G_ROOM_ID, 5)) {
        SceExit();
    }
    RsfSet(G_ROOM_ID, 5);
    r51b_work->em[0].setEm(180, -1, 1, 1, 1);
    r51b_work->em[1].setEm(181, -1, 1, 1, 1);
    r51b_work->em[2].setEm(182, -1, 1, 1, 1);
    SceExit();
}

// They also come when the one of list entry 183 is no longer active.
static void r51b_watch()
{
    SceSleep(1);
    while (RsfCheck(G_ROOM_ID, 5) == 0) {
        cEm* em = GetEmPtrFromList(183);

        if (em) {
            cEmWrap wrap;

            wrap.setPtr(em, 1);
            if (wrap.isActive() == 0) {
                EXEC(r51b_at10, 0);
                SceAtSetEnable(10, 0);
                break;
            }
        }
        SceSleep(1);
    }
    SceExit();
}

static void r51b_turn(cModel* m, f32 x, int frames, int first)
{
    Vec pos = { 0.0f, 0.0f, 0.0f };
    Vec ang = { x, 0.0f, 0.0f };
    int i;

    for (i = 0; i < frames; i++) {
        r51b_add(m, &pos, &ang, 1.0f / (f32) frames);
        if (first && i == 2) {
            if (r51b_work->cloth) {
                ObjMgr.destroy(r51b_work->cloth);
                r51b_work->cloth = 0;
            }
            EffectEspgenDelete(16, 0, 0);
        }
        SceSleep(1);
    }
}

// Area 5: the pressure bursts the lid down.
static void r51b_lid()
{
    cModel* m;

    SceAtSetEnable(5, 0);
    SceEventStart(0);
    CamCtrl.CutCall(5);
    if (r51b_work->cloth) {
        RoomSeCall(0, &r51b_work->cloth->pos, 0, 0, 0);
        r51b_work->cloth->motionSet(RARC(33), 10, 0, 4, 0);
    }
    EstSet(0, -1, 0, 0, EFF_ROOM, 0, 16, 0, 0, 0);
    SceSleep(30);
    m = SmdGetObjPtr(50);
    r51b_turn(m, -1.5707964f, 3, 1);
    SndCall(6, 20, &m->pos, 0, 0, 0);
    r51b_turn(m, 0.5235988f, 3, 0);
    r51b_turn(m, -0.5235988f, 5, 0);
    SceSleep(10);
    St5Mes(3, 0, 1);
    RsfSet(G_ROOM_ID, 3);
    SceEventEnd(0);
    SceAtSetEnable(6, 1);
    SceExit();
}

static void r51b_clothSe()
{
    SceSleep(1);
    if (r51b_work->cloth) {
        RoomSeCall(0, &r51b_work->cloth->pos, 0, 0, 0);
    }
    SceExit();
}

static void r51b_at0()
{
    St5Mes(4, 0, 1);
    SceExit();
}

void R51bInit()
{
    Vec pos = { -3242.0f, 3863.0f, -1793.0f };
    Vec ang = { 0.0f, 0.0f, 0.0f };
    cModel* m;

    r51b_work = (R51bWork*) MEM_CALLOC(sizeof(R51bWork), 1, 13);
    SceSetItemEvent(3, 128, 0, 3, (TaskFunc) r51b_openItem, (TaskFunc) r51b_openedItem, 0, 0);
    SceSetItemEvent(4, 129, 1, 4, (TaskFunc) r51b_openItem, (TaskFunc) r51b_openedItem, (void*) 1, 0);
    if (RsfCheck(G_ROOM_ID, 5) == 0) {
        EmReadSearch(GetEmIdFromList(180) & 0xFF, 0, 0);
        AT_EXEC(10, r51b_at10);
        EXEC(r51b_watch, 0);
    }
    PlRegistMotion(RARC(35), RARC(36), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    r51b_work->cloth = SetObjSmd(RARC(31), RARC(32), &pos, &ang, 16, 1);
    if (RsfCheck(G_ROOM_ID, 3) == 0) {
        m = SmdGetObjPtr(50);
        if (m) {
            m->setMove(1);
            m->pList->ang.x += 1.5707964f;
        }
        AT_EXEC(5, r51b_lid);
        SceAtSetEnable(6, 0);
    } else {
        EXEC(r51b_clothSe, 0);
    }
    AT_EXEC(0, r51b_at0);
}

void R51bMain()
{
}
