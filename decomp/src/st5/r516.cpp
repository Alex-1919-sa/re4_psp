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
#include "obj19.h"


// Room 5-16 (Separate Ways, PS2 only): the base's corridor and cold store (r30f), chapter 4. From the PS2 module
// st5_0.rel (0x2CBD8 .. 0x2D570); the static names are ours. Room save flag 2 = came through the window once.

static cEmWrap* r516_wrap;   // 4

// The item of area 131 stays where it is until the pane (etc 6) in front of it is broken.
static void r516_itemHold()
{
    cModel* m;
    Vec pos;

    SceAtSetEnable(131, 1);
    m = SceAtItemModelPtr(131);
    if (m == 0) {
        SceExit();
    }
    pos = m->pos;
    for (;;) {
        u16* f = GetEtcFlgPtr(6, pG->room_id);

        if (f == 0 || (*f & 1)) {
            break;
        }
        ((cItemObj*) m)->fall_spd.y = 0.0f;   // its fall speed (first work words of the item's object)
        m->setPos(&pos);
        SceSleep(1);
    }
    SceExit();
}

// Cold air while she stands in area 6.
static void r516_cold()
{
    int in = 0;
    ESP_CORE_KIND kind = (ESP_CORE_KIND) EspPullCoreKind();

    for (;;) {
        if (in == 0 && SceAtHitCheck(6) == 1) {
            in = 1;
            EstSet(0, -1, 0, 0, EFF_ROOM, 0, 1, kind, 0, 0);
            StaFlagOn(pG, STA_55);
            SceSleep(30);
        } else if (in && SceAtHitCheck(6) == 0) {
            in = 0;
            EffectEspDelete(0, kind, 0, 0);
            EffectEspgenDelete(0, kind, 0);
            EffectEfmDelete(0, kind, 0);
            EstSet(0, -1, 0, 0, EFF_ROOM, 1, 1, 0, 0, 0);
            StaFlagOff(pG, STA_55);
            SceSleep(30);
        }
        SceSleep(1);
    }
}

// Coming in: she jumps through the window.
static void r516_start()
{
    Vec pos = { -4588.0f, 5375.0f, -6271.0f };
    Vec at;

    SceSleep(1);
    St5Black();
    SceSleep(1);
    pPL->setPos(&pos);
    pPL->setRno(0, 14, 0, 0);
    SceSleep(2);
    at = pPL->pos;
    SndCall(6, 59, &at, 0, 0, 0);
    SceSleep(8);
    FadeSetW(0x80000001, 36, 0, 0);
    pPL->pos = pos;
    SceSleep(30);
    pPL->ang.y = 0.4f;
    SceExit();
}

static void r516_openBox(int no)
{
    if (no == 0) {
        OpenBoxMain(2, 0, 28, 63, -1, -1);
    }
}

static void r516_openedBox(int no)
{
    if (no == 0) {
        OpenBoxMain(2, 1, 28, 63, -1, -1);
    }
    SceExit();
}

static void r516_at8()
{
    r516_wrap[0].setEm(170, -1, 0, 1, 1);
    SceSleep(1);
    r516_wrap[1].setEm(171, -1, 0, 1, 1);
    SceExit();
}

static void r516_at9()
{
    r516_wrap[2].setEm(160, -1, 0, 1, 1);
    if (r516_wrap[2].isActive()) {
        r516_wrap[2].getPtr()->setRno(1, 67, 0, 0);
    }
    SceExit();
}

static void r516_at10()
{
    r516_wrap[3].setEm(165, -1, 0, 1, 1);
    SceExit();
}

// Area 11: the regenerator gets up when she looks away.
static void r516_at11()
{
    for (;;) {
        SceSleep(1);
        if (r516_wrap[2].isActive()) {
            break;
        }
        if (!(pPL->ang.y > -0.9f && pPL->ang.y < 0.6f)) {
            r516_wrap[2].setEm(165, -1, 0, 1, 1);
        }
    }
    SceExit();
}

void R516Init()
{
    static const u8 win[6] = { 16, 17, 18, 24, 25, 26 };
    cEmWindow* w = 0;
    int i;

    r516_wrap = (cEmWrap*) MEM_CALLOC(sizeof(cEmWrap) * 4, 1, 13);
    if (getRoomEtcWindow(4, &w, 1) && w) {
        w->SetBreakModel();
    }
    EmReadSearch(30, 0, 0);
    if (RsfCheck(G_ROOM_ID, 2) == 0) {
        RsfSet(G_ROOM_ID, 2);
        EXEC(r516_start, 0);
    }
    AT_EXEC(8, r516_at8);
    AT_EXEC(9, r516_at9);
    AT_EXEC(10, r516_at10);
    AT_EXEC(11, r516_at11);
    SceSetItemEvent(7, 132, 3, 2, (TaskFunc) r516_openBox, (TaskFunc) r516_openedBox, 0, 0);
    EXEC(r516_cold, 0);
    EXEC(r516_itemHold, 0);
    for (i = 0; i < 6; i++) {
        w = 0;
        if (getRoomEtcWindow(win[i], &w, 1) && w) {
            w->LightInfo.SelectMask &= ~0x10;
        }
    }
    pG->Em_list[160].be_flag &= ~3;
}

void R516Main()
{
}
