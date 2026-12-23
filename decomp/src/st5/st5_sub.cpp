#include "types.h"
#include "global.h"
#include "em.h"
#include "em_set.h"
#include "em_wrap.h"
#include "em10.h"
#include "camera.h"
#include "geometry.h"
#include "player.h"
#include "sce.h"
#include "st5_sub.h"
#include "atari.h"
#include "etc_model.h"
#include "emhit.h"
#include "emitem.h"
#include "esp.h"
#include "est.h"
#include "eye_of_ada.h"
#include "fade.h"
#include "flag_rsf.h"
#include "mes.h"
#include "obj.h"
#include "room_data.h"
#include "route_ck.h"
#include "sce_at.h"
#include "sce_sys.h"
#include "scroll.h"
#include "snd.h"

// Stage 5 (Separate Ways) shared room functions, from the PS2 module st5_0.rel (0x1F30 .. 0x25F0) and the PS2
// program (IsGanado, SceCountEmAliveGanado).

int SceCheckEmAlive(cEm* em);

int IsGanado(int id)
{
    if (id == 0x6B || id == 0x6E) {   // PS2 0x4B / 0x4E (em.h EM_ID_SW)
        return 0;
    }
    if (id >= 0x60 && id < 0x70) {
        return 1;
    }
    return id >= 0x10 && id < 0x21;
}

int SceCountEmAliveGanado()
{
    int cnt = 0;
    u32 i;

    for (i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);

        if (IsGanado(em->id) == 1 && SceCheckEmAlive(em) == 1) {
            cnt++;
        }
    }
    return cnt;
}

void EmSetSub(int wrapNo, int emNo, u32 mode, cEmWrap* wrap)
{
    cEm* em = EmSetFromList2(emNo, 1);

    if (em == errEm) {
        return;
    }
    wrap[wrapNo].setPtr(em, 1);
    if (mode == 0) {
        return;
    }
    wrap[wrapNo].setFlag(1);
    if (mode == 0x10) {
        wrap[wrapNo].setFindPL();
    } else {
        wrap[wrapNo].setGoto(&pPL->pos, mode);
    }
}

// The kinds the deletion leaves alone (chainsaw men, crossbows, ...).
static int isKeepType(int type)
{
    return type == 22 || type == 2 || type == 5 || type == 6 || type == 10 || type == 13;
}

static f32 distPL2(cEm* em)
{
    f32 x = em->pos.x - pPL->pos.x;
    f32 y = em->pos.y - pPL->pos.y;
    f32 z = em->pos.z - pPL->pos.z;

    return x * x + y * y + z * z;
}

static int isOnScreen(cEm* em)
{
    GEOM_SPHERE sph;

    sph.pos = em->pos;
    sph.pos.y += 1000.0f;
    sph.radius = 1000.0f;
    return collision_sphere_hexahedron(&sph, CameraViewFrustumPtr(&pG->Camera)) == 1;
}

// The enemy of em[0 .. num - 1] farthest from the player, out of view; `skip` = bits of wrappers to leave alone. -1 none.
int EmFarSearch(int num, u32 chkScreen, cEmWrap* wrap, u32 skip)
{
    int far = -1;
    f32 max = 0.0f;
    int i;

    for (i = 0; i < num; i++) {
        cEm* em;
        f32 d;

        if (wrap[i].isActive() != 1 || (i < 32 && (skip & (1 << i)))) {
            continue;
        }
        em = wrap[i].getPtr();
        if (em == 0 || isKeepType(em->type) || em->id == 0x6B || em->id == 0x6E || em->id == 0x3B
            || (em->flag & 0x10000000)) {
            continue;
        }
        d = distPL2(em);
        if (!(d > 3000.0f) || !(d > max) || (chkScreen == 1 && isOnScreen(em))) {
            continue;
        }
        max = d;
        far = i;
    }
    return far;
}

// Moves the point a climbing / jumping Ganado is held at (em10 TmpV) to where it was put.
void EmGanadoSetTmpPos(cEm* em)
{
    EM10_WK(em)->TmpV = em->pos;
}

int EmFarDelete(int keep, int num, u32 chkScreen, cEmWrap* wrap)
{
    int n = SceCountEmAliveGanado() - keep;
    int cnt;

    for (cnt = 0; cnt < n; cnt++) {
        int far = -1;
        f32 max = 0.0f;
        int i;

        for (i = 0; i < num; i++) {
            cEm* em;
            f32 d;

            if (wrap[i].isActive() != 1) {
                continue;
            }
            em = wrap[i].getPtr();
            if (em == 0 || isKeepType(em->type) || em->type == 26 || em->id == 0x6B || em->id == 0x6E
                || (em->flag & 0x10000000)) {
                continue;
            }
            d = distPL2(em);
            if (!(d > 3000.0f) || !(d > max) || (chkScreen == 1 && isOnScreen(em))) {
                continue;
            }
            max = d;
            far = i;
        }
        if (far == -1) {
            break;
        }
        wrap[far].destroy();
    }
    return cnt;
}

int EmFarDeleteNoWrap(int keep, u32 chkScreen)
{
    int n = SceCountEmAliveGanado() - keep;
    int cnt;

    for (cnt = 0; cnt < n; cnt++) {
        cEm* far = 0;
        f32 max = 0.0f;
        EM_LIST* list;
        u32 i;

        for (i = 0; i < EmMgr.getArrayNum(); i++) {
            cEm* em = EmMgr.fastAt(i);
            f32 d;

            if (IsGanado(em->id) != 1 || SceCheckEmAlive(em) != 1 || isKeepType(em->type) || (em->flag & 0x10000000)) {
                continue;
            }
            d = distPL2(em);
            if (!(d > 3000.0f) || !(d > max) || (chkScreen == 1 && isOnScreen(em))) {
                continue;
            }
            max = d;
            far = em;
        }
        if (far == 0) {
            break;
        }
        list = GetListPtrFromEm(far);
        if (list) {
            list->be_flag &= ~1;
        }
        EmMgr.destroy(far);
    }
    return cnt;
}

// ---- pieces repeated in the rooms ----------------------------------------------------------------------------------------

void St5PlPosSet(f32 x, f32 y, f32 z, f32 a)
{
    Vec pos = { x, y, z };
    Vec ang = { 0.0f, a, 0.0f };

    pPL->zeroPartsPosInit(&pos, &ang);
}

void St5Black()
{
    GXColor start = { 0, 0, 0, 0 };
    GXColor end = { 0, 0, 0, 0xFF };

    FadeSet(1, &start, &end, 0, 0, 0);
}

void St5Mes(int no, u32 flags, int sel)
{
    SceMesSet(no, flags, sel, 100, 336 - cMes.getLineGap(0) - cMes.getFontHeight(0) - 1);
}

cObjLadder* St5LadderInit(int no)
{
    static const char* const name[] = { "et06000.fcv", "et06001.fcv", "et06002.fcv", 0, "et06003.fcv", "et060000.seq",
        "et060010.seq", "et060020.seq", "et060030.seq", "et060031.seq", "pl01106.fcv", "pl01107.fcv", "pl01108.fcv",
        "pl01118.fcv" };
    cObjLadder* ladder;
    void* das;
    void* mot[20];
    int i;

    if (!getRoomEtcLadder(no, &ladder, 1)) {
        return 0;
    }
    if (pG->pl_type != 2 || !EtcGetDasAddr(ETC_HASIGO00, &das)) {
        return ladder;
    }
    for (i = 0; i < 6; i++) {
        mot[i] = RARC(41 + i);
    }
    for (i = 0; i < 14; i++) {
        mot[6 + i] = name[i] ? GetEtcAddr(das, (char*) name[i]) : RARC(47);
    }
    ladder->setMotion(mot);
    return ladder;
}

void St5EmDead(int no)
{
    int list = (s8) pG->em_list_no;

    if (list >= 0) {
        EM_FLG_ROW(list)[no >> 5] |= 0x80000000 >> (no & 31);
    }
}

int St5EmDeadChk(int no)
{
    int list = (s8) pG->em_list_no;

    return list >= 0 && (EM_FLG_ROW(list)[no >> 5] & (0x80000000 >> (no & 31))) != 0;
}

void St5FindPL(int no)
{
    cEm* em = GetEmPtrFromList(no);

    if (em) {
        ((cEmGanado*) em)->setFindPL();
    }
}

int St5CkFindPL(int no)
{
    cEm* em = GetEmPtrFromList(no);

    return em != 0 && ((cEmGanado*) em)->ckFindPL();
}

static AdaMissionStart* st5_mission;

void St5MissionRead()
{
    static AdaMissionStart work;

    st5_mission = &work;
    st5_mission->read();
}

void St5MissionRun(int chapter)
{
    if (st5_mission == 0) {
        return;
    }
    st5_mission->init(chapter);
    while (st5_mission->move()) {
        SceSleep(1);
    }
    St5Black();
    SceSleep(2);
    st5_mission->quit();
    st5_mission->dump();
    st5_mission = 0;
    FadeKill(1);
}

void St5SetRoute(void* rtp)
{
    pG->Rtp = (RTP*) rtp;
#ifdef RE4_PSP
    RouteCkSetLoadedRoom();
#endif
}

void St5BgmTask()
{
    int on = 0;

    for (;;) {
        if (SceCkFindPL(0) == 1) {
            if (on == 0) {
                SndRoomStrStart(1, 0, 1);
                on = 1;
            }
        } else if (on) {
            SndRoomStrStop(3);
            on = 0;
        }
        SceSleep(1);
    }
}

// ---- the pit -------------------------------------------------------------------------------------------------------------

#define PIT_OPEN 0
#define PIT_COVER 1
#define PIT_ITEM 2

static f32* pitAng(St5Pit* p)
{
    cParts* lid = SmdGetObjPtr(p->lid)->pList;

    return p->axisZ ? &lid->ang.z : &lid->ang.x;
}

// The item is dirty now: another model, another name.
static void pitItemFall(St5Pit* p)
{
    SCE_AT_ITEM* a = (SCE_AT_ITEM*) SceAtPtr(p->item);
    SCE_AT_ITEM* b = (SCE_AT_ITEM*) SceAtPtr(p->item2);

    RsfSet(G_ROOM_ID, PIT_ITEM);
    a->item.item_id = p->itemId;
    if (b->item.pModel && a->item.pModel) {
        b->item.pModel->pos = a->item.pModel->pos;
        b->item.pModel->ang = a->item.pModel->ang;
        a->item.pModel->be_flag &= ~2;
        a->item.pModel = b->item.pModel;
    }
    a->item.radius = 1.0f;
    SceAtSetEnable(p->item, 0);
    SceAtSetEnable(p->item, 1);
}

static void pitOpenLid(St5Pit* p)
{
    f32* ang = pitAng(p);

    RsfSet(G_ROOM_ID, PIT_OPEN);
    SndCall(6, p->seOpen, &SmdGetObjPtr(p->lid)->pos, 0, 0, 0);
    for (;;) {
        *ang -= 0.06981317f;
        if (*ang < p->angOpen) {
            break;
        }
        SceSleep(1);
    }
    *ang = p->angOpen;
    if (RsfCheck(G_ROOM_ID, PIT_ITEM) == 0) {
        SceAtSetEnable(p->atPit, 1);
    }
    SceExit();
}

static void pitCover(St5Pit* p)
{
    cObj* cover = SmdGetObjPtr(p->cover);
    cObj* lid = SmdGetObjPtr(p->lid);
    f32* ang = pitAng(p);
    f32 spd = 0.0f;
    cEmHit* hit;

    cover->be_flag |= 0x20;
    lid->be_flag |= 0x20;
    if (p->axisZ == 0) {
        cover->ang.x = -0.5235988f;
    }
    hit = SetEmHit(CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &cover->pos, &cover->ang, 0);
    YarareInitCube(hit, 0.0f, 0.0f, 50.0f, 100.0f, p->coverH, 100.0f, 0, YAT_FLAG_ON);
    while (hit->ckStatus() != 1) {
        SceSleep(1);
    }
    EstSet(0, -1, 0, 0, EFF_ROOM, 16, 0, ESP_CORE_KIND_NONE, 0, 0);
    SndCall(6, p->seFall, &cover->pos, 0, 0, 0);
    cover->be_flag &= ~2;
    SceAtSetEnable(p->atShut, 1);
    RsfSet(G_ROOM_ID, PIT_COVER);
    for (;;) {
        *ang += spd;
        if (p->angShut < *ang) {
            break;
        }
        spd += 0.017453292f;
        SceSleep(1);
    }
    *ang = p->angShut;
    SndCall(6, p->seShut, &lid->pos, 0, 0, 0);
    EstSet(0, -1, 0, 0, EFF_ROOM, 17, 0, ESP_CORE_KIND_NONE, 0, 0);
    RsfSet(G_ROOM_ID, PIT_COVER);
    *ang -= 0.06981317f;
    SceSleep(1);
    *ang -= 0.02617994f;
    SceSleep(1);
    *ang += 0.02617994f;
    SceSleep(1);
    *ang += 0.06981317f;
    SceSleep(1);
    SceExit();
}

// Lid open: only the item can still fall in.
static void pitCheck2(St5Pit* p)
{
    while (RsfCheck(G_ROOM_ID, PIT_ITEM) || SceAtItemFindFlgCk(p->item) != 1) {
        SceSleep(1);
    }
    pitItemFall(p);
    SceExit();
}

// Lid shut over the pit.
static void pitCheck1(St5Pit* p)
{
    SCE_AT_ITEM* a = (SCE_AT_ITEM*) SceAtPtr(p->item);

    while (RsfCheck(G_ROOM_ID, PIT_OPEN) == 0) {
        if (RsfCheck(G_ROOM_ID, PIT_ITEM) == 0) {
            if (!(pG->Room_flg[0] & p->seen)) {
                if (a->item.pModel && ((cEmItem*) a->item.pModel)->ckStatus() == 3) {
                    SceAtSetEnable(p->atLid, 0);
                }
                if (SceAtItemFindFlgCk(p->item) == 1) {
                    SceAtSetEnable(p->atLid, 0);
                    pG->Room_flg[0] |= p->seen;
                }
            } else if (!(pG->Room_flg[0] & p->taken)) {
                if (SceAtItemFlgCk(p->item) == 1) {
                    SceAtSetEnable(p->atLid, 1);
                    pG->Room_flg[0] |= p->taken;
                }
            }
        }
        SceSleep(1);
    }
    a->item.se_no = p->seItemOpen;
    SceAtSetEnable(p->atShut, 0);
    SceAtSetEnable(p->atLid, 0);
    if (SceAtItemFlgCk(p->item) == 1) {
        SceExit();
    }
    if (RsfCheck(G_ROOM_ID, PIT_ITEM)) {
        a->item.ctrl_flag |= 0x10;
        if (a->item.pModel) {
            a->item.pModel->pos.y += 10.0f;
        }
        SceAtSetEnable(p->item, 1);
    }
    pitCheck2(p);
}

// Cover still up.
static void pitCheck0(St5Pit* p)
{
    SCE_AT_ITEM* a = (SCE_AT_ITEM*) SceAtPtr(p->item);

    while (RsfCheck(G_ROOM_ID, PIT_COVER) == 0) {
        if (RsfCheck(G_ROOM_ID, PIT_ITEM) == 0 && SceAtItemFindFlgCk(p->item) == 1) {
            pitItemFall(p);
        }
        SceSleep(1);
    }
    a->item.se_no = p->seItemShut;
    SceAtSetEnable(p->atShut, 1);
    if (RsfCheck(G_ROOM_ID, PIT_ITEM)) {
        SceAtSetEnable(p->item, 0);
    }
    SceAtDataSet_exec(p->atLid, SCE_LEVEL10, 0, (TaskFunc) pitOpenLid, p, 1);
    SceAtSetEnable(p->atPit, 0);
    pitCheck1(p);
}

static void pitInit(St5Pit* p)
{
    SceAtSetEnable(p->item2, 1);
    SmdGetObjPtr(p->lid)->be_flag |= 0x20;
    if (RsfCheck(G_ROOM_ID, PIT_COVER) == 0) {
        EXEC(pitCover, p);
        EXEC(pitCheck0, p);
        SceAtSetEnable(p->atShut, 0);
        SceAtSetEnable(p->item, 1);
    } else {
        SmdGetObjPtr(p->cover)->be_flag &= ~2;
        if (RsfCheck(G_ROOM_ID, PIT_OPEN) == 0) {
            *pitAng(p) = p->angShut;
            SceAtDataSet_exec(p->atLid, SCE_LEVEL10, 0, (TaskFunc) pitOpenLid, p, 1);
            SceAtSetEnable(p->atPit, 0);
            if (RsfCheck(G_ROOM_ID, PIT_ITEM)) {
                SceAtSetEnable(p->item, 1);
                SceAtSetEnable(p->item, 0);
                SceAtSetEnable(p->atShut, 1);
            } else if (SceAtItemFindFlgCk(p->item) == 1) {
                SceAtSetEnable(p->atShut, 1);
                SceAtSetEnable(p->item, 1);
            } else {
                SceAtSetEnable(p->atShut, 1);
            }
            EXEC(pitCheck1, p);
        } else {
            *pitAng(p) = p->angOpen;
            SceAtSetEnable(p->atShut, 0);
            if (SceAtItemFlgCk(p->item) == 0) {
                EXEC(pitCheck2, p);
            }
        }
    }
    SceSleep(1);
    if (RsfCheck(G_ROOM_ID, PIT_ITEM)) {
        pitItemFall(p);
    } else {
        SceAtSetEnable(p->atPit2, 0);
    }
    SceExit();
}

void St5PitInit(St5Pit* p)
{
    EXEC(pitInit, p);
}

void St5PitMain(St5Pit* p)
{
    if (RsfCheck(G_ROOM_ID, PIT_ITEM) && (SceAtPtr(p->atPit)->be_flg & 1) == 1) {
        SceAtSetEnable(p->atPit2, 1);
        SceAtSetEnable(p->atPit, 0);
    }
}

void St5EmSub(cEmWrap* wrap, const u8* list, int first, int last, int sleep)
{
    int i;

    for (i = first; i <= last; i++) {
        EmSetSub(i, list[i], 0, wrap);
        if (sleep && i < last) {
            SceSleep(sleep);
        }
    }
}

void St5EmDeadList(const u8* list, int num)
{
    int i;

    for (i = 0; i < num; i++) {
        St5EmDead(list[i]);
    }
}

void St5EmGroup(const u8 (*t)[2], int num, int keep, cEmWrap* wrap, int numWrap)
{
    int n;
    int i;

    EmFarDelete(keep, numWrap, 1, wrap);
    n = SceCountEmAlive(16, 32);
    if (n < 9) {
        i = n - (9 - num);
        if (i < 0) {
            i = 0;
        }
        for (; i < num; i++) {
            EmSetSub(t[i][0], t[i][1], 0, wrap);
            if (i + 1 < num) {
                SceSleep(1);
            }
        }
    }
    SceExit();
}

// PS2 SndSeStopDoor: stops every SE bank but 0, 1, 3 and 4 (and, with a partner alive, those from 8 on) before a cutscene.
void St5SeStop()
{
    int i;

    for (i = 2; i < 14; i++) {
        if (i != 3 && i != 4) {
            SndBlkStop(i);
        }
    }
}
