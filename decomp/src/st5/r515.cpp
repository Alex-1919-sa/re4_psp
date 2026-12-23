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


// Room 5-15 (Separate Ways, PS2 only): the store room beside 5-16, chapter 4. From the PS2 module st5_0.rel (0x2C960 ..
// 0x2CBD8); the static names are ours. Room save flags 1 .. 3 = the box and the two things she pushes aside.

static void r515_openBox(int id)
{
    OpenBoxMain(7, 0, 24, id, -1, -1);
}

static void r515_openedBox(int id)
{
    OpenBoxMain(7, 1, -1, id, -1, -1);
    SceExit();
}

static f32 r515_step(int id)
{
    return id == 31 ? 26.666666f : -26.666666f;
}

static void r515_push(int id)
{
    int i;

    SmdGetObjPtr(id)->setMove(1);
    SndCall(6, 27, 0, 0, 0, 0);
    for (i = 0; i < 30; i++) {
        SmdGetObjPtr(id)->pos.x += r515_step(id);
        SceSleep(1);
    }
}

static void r515_pushed(int id)
{
    int i;

    SmdGetObjPtr(id)->setMove(1);
    for (i = 0; i < 30; i++) {
        SmdGetObjPtr(id)->pos.x += r515_step(id);
    }
    SceExit();
}

void R515Init()
{
    SceSetItemEvent(4, 131, 1, 4, (TaskFunc) r515_openBox, (TaskFunc) r515_openedBox, (void*) 20, 0);
    SceSetItemEvent(3, 130, 3, 3, (TaskFunc) r515_push, (TaskFunc) r515_pushed, (void*) 31, 0);
    SceSetItemEvent(2, 132, 2, 2, (TaskFunc) r515_push, (TaskFunc) r515_pushed, (void*) 34, 0);
}

void R515Main()
{
}
