// PSP port: out-of-line copies the original build had and GCC 15 does not emit (asm-label aliases, see prep.py
// OLD_LABELS)
#include "types.h"
#include "event.h"
#include "em.h"
#include <math.h>
extern "C" void glue_log(const char *fmt, ...);

extern "C" void re4_evt_flg_on_status(Event *e, u32 no) { e->FlgOnStatus(no); }

// GCC 2.95 runtime names game/sce_com.cpp calls directly
#include <new>
extern "C" void *__builtin_new(unsigned int size) { return ::operator new(size); }
extern "C" void __builtin_delete(void *p) { ::operator delete(p); }
extern "C" void *__builtin_vec_new(unsigned int size) { return ::operator new[](size); }
extern "C" void __builtin_vec_delete(void *p) { ::operator delete[](p); }

// The module prologs walk _ctors / _dtors (the SN linker script's constructor lists). On the PSP every module is linked
// into the program and its constructors already ran at start-up (init_array), so the lists are empty.
extern "C" {
void (*_ctors[1])(void) = {0};
void (*_dtors[1])(void) = {0};
}

// RE4 Lite: sound is cut for now (prep.py sound_off)
// glue_snd_init clears re4_sound_off (nosound.txt keeps it), the music player sets re4_snd_str (snd.c); sequenced BGM /
// door SE stay stubbed
extern "C" {
int re4_sound_off = 1;
int re4_snd_nomus = 1;
int re4_snd_str = 0;
}

// Test hooks for the input script (port/glue/io.c "TP"): move the player; read the player's position for the frame log
#include "player.h"
#include "global.h"
#include "scheduler.h"
extern "C" void re4_test_teleport(float x, float y, float z, float ry)
{
    if (pPL == 0) {
        return;
    }
    Vec p = {x, y, z};
    Vec a = {0.0f, ry, 0.0f};
    pPL->setPos(&p);
    pPL->setAng(&a);
}
// "<read no> ROOM 101 x y z rot" in input.txt (room tour): the door jump the room scripts use
#include "sce_at.h"
#include "sce_sys.h"
#include "game.h"
extern "C" void *malloc(__SIZE_TYPE__);
#include <string.h>
#include "room_data.h"
#include "flag_rsf.h"
// Every test jump starts from the same progress: a copy of the new game's save image, loaded before each jump.
// Without it the tour carried Ashley, lost life and story flags from room to room; the PS2 sweep loads a state per
// room.
static u8 *s_fresh;
// "ROOM ... MASK": save flags (word 0) the room starts with, e.g. its intro event seen
static unsigned s_room, s_rsf;
// SceSys.pDoorFunc: gameDoordemo calls it once the old room is stopped (a load in r207's running event broke the jump)
static void re4_test_fresh(void *)
{
    if (s_fresh == 0) {
        return;
    }
    memcpy(pSaveData, s_fresh, ((SAVE_DATA_HEAD *)s_fresh)->size);
    GameSave.load(pSaveData);
    if (s_rsf && RoomData.getRoomSavePtr(s_room)) {
        RsfFlags(s_room)[0] |= s_rsf;
    }
}
static void re4_test_fresh_take()
{
    if (s_fresh || pSaveData == 0 || pSaveData->base == 0) {
        return;
    }
    GameSave.save(pSaveData, -1);
    s_fresh = (u8 *)malloc(pSaveData->size);
    if (s_fresh == 0) {
        glue_log("pad: no memory for the save image copy\n");
        return;
    }
    memcpy(s_fresh, pSaveData, pSaveData->size);
}
// the pose of a scripted SHOT, same fields as refsweep.py's PS2 pose.txt: Leon's position, camera position, target, yaw
extern "C" void re4_test_pose(unsigned read_no)
{
    if (pPL == 0) {
        return;
    }
    CAMERA_POINT *c = &pG->Camera.param;
    glue_log("pad: shot %u r%03x pose %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f %.3f\n", read_no, pG->room_id,
             pPL->pos.x, pPL->pos.y, pPL->pos.z, c->Campos.x, c->Campos.y, c->Campos.z, c->Target.x, c->Target.y,
             c->Target.z, pPL->ang.y);
}
extern "C" void re4_test_room(unsigned room, float x, float y, float z, float ry, unsigned rsf)
{
    s_room = room;
    s_rsf = rsf;
    glue_log("pad: room jump state pl %p rno %d %d %d %d\n", (void *)pPL, pG->Rno0, pG->Rno1, pG->Rno2, pG->Rno3);
    if (pPL == 0) {
        return;
    }
    re4_test_fresh_take();
    Vec p = {x, y, z};
    Vec a = {0.0f, ry, 0.0f};
    // the door refuses while Ashley is out of reach (CheckDoorJumpWithAshley): the tour stayed in r332 from
    // r333 on with the HUD still running; a test jump skips that check
    int keep = ScfFlagChk(pG, SCF_NO_ASHLEY_DIST_CK);
    ScfFlagOn(pG, SCF_NO_ASHLEY_DIST_CK);
    SceAtExecRoomJump((u16)room, &p, &a, 0);
    if (pG->Rno0 == 4) {
        SceSys.pDoorFunc = (TaskFunc)re4_test_fresh;
        SceSys.pDoorParam = 0;
    }
    if (!keep) {
        ScfFlagOff(pG, SCF_NO_ASHLEY_DIST_CK);
    }
}
// "<read no> SAVE" in input.txt (test): the typewriter's save screen (what sceAtFunc_save does), in task slot 2 (only
// slots 0-3 run)
void CardSave(int no, int f);
static void re4_save_task()
{
    CardSave(0, 1);
    TaskExit();
}
extern "C" void re4_test_save()
{
    if (pPL != 0 && TaskStatus(2) == 0) {
        TaskExec(2, (TaskFunc)re4_save_task, 0);
    }
}
// "<read no> ARM id" in input.txt (test): get 10 of a weapon item and equip it, as closing the inventory does (sscrn.cpp)
#include "item.h"
static unsigned s_arm;
static void re4_arm_task()
{
    if (ItemMgr.search(s_arm) == 0) {
        ItemMgr.get((ITEM_ID)s_arm, 10);
    }
    cItem *item = ItemMgr.search(s_arm);
    int armed = item && ItemMgr.arm(item);
    int no = WeaponId2WeaponNo(ItemMgr.weaponId()), type = WeaponId2WeaponType(ItemMgr.weaponId());
    glue_log("pad: arm item %02x: %d, weapon %d type %d\n", s_arm, armed, no, type);
    if (armed) {
        pPL->weaponRelease();
        pPL->weaponLoad(no, type);
        pPL->weaponInit();
    }
    TaskExit();
}
extern "C" void re4_test_arm(unsigned item)
{
    s_arm = item;
    if (pPL != 0 && TaskStatus(2) == 0) {
        TaskExec(2, (TaskFunc)re4_arm_task, 0);
    }
}
// G3.4 log: kills, pesetas
extern "C" void re4_test_counts(unsigned *out)
{
    out[0] = pG->c_kill_cnt;
    out[1] = pG->peseta;
}
// "<read no> AIM" in input.txt (test, G3.4): turn the player to the nearest live enemy and log it (id, distance, hp)
extern "C" void re4_test_aim()
{
    if (pPL == 0) {
        return;
    }
    cEm *best = 0;
    float bd = 1e30f;
    for (cEm *e = EmMgr.getActiveWork(); e; e = EmMgr.getNext(e)) {
        if (e->id == 0 || e->hp <= 0) {
            continue;
        }
        float dx = e->pos.x - pPL->pos.x, dz = e->pos.z - pPL->pos.z, d = dx * dx + dz * dz;
        if (d < bd) {
            bd = d;
            best = e;
        }
    }
    if (!best) {
        return;
    }
    Vec a = {0.0f, atan2f(best->pos.x - pPL->pos.x, best->pos.z - pPL->pos.z), 0.0f};
    pPL->setAng(&a);
    glue_log("pad: aim enemy %x dist %.0f hp %d at %.0f %.0f %.0f\n", best->id, sqrtf(bd), best->hp, best->pos.x,
             best->pos.y, best->pos.z);
}
extern "C" float re4_last_drop[3];
float re4_last_drop[3];
// "<read no> GOITEM" (test, G3.4): stand on the last item an enemy dropped, so the pick-up prompt can be taken
extern "C" void re4_test_goitem()
{
    if (pPL && (re4_last_drop[0] != 0.0f || re4_last_drop[2] != 0.0f)) {
        Vec p = {re4_last_drop[0], re4_last_drop[1], re4_last_drop[2]};
        pPL->setPos(&p);
    }
}
extern "C" int re4_test_player_pos(float *out)
{
    if (pPL == 0) {
        return 0;
    }
    out[0] = pPL->pos.x;
    out[1] = pPL->pos.y;
    out[2] = pPL->pos.z;
    return 1;
}

// The Ganado modules em10..em20 share one linked copy of em10.cpp (build.py SHARED_UNITS). On the GameCube each module
// carried its own copy and so its own Em10SetFunc (the model / motion table setup its prolog registers); here there is
// one variable. Each enemy module slot keeps the value its prolog set and puts it back when the slot is reused
// (read.cpp), and every enemy remembers the value at its creation (em.cpp), which em10_R0_Init uses.
extern "C" void *Em10SetFunc;
static void *em10_slot[4];
extern "C" void re4_em10_slot_save(int i)
{
    if ((unsigned)i < 4) {
        em10_slot[i] = Em10SetFunc;
    }
}
extern "C" void re4_em10_slot_load(int i)
{
    if ((unsigned)i < 4 && em10_slot[i]) {
        Em10SetFunc = em10_slot[i];
    }
}
static struct {
    void *em;
    void *fn;
} em10_reg[1024];
extern "C" void re4_em10_set_reg(void *em)
{
    unsigned h = ((unsigned)em >> 4) & 1023;
    for (int i = 0; i < 1024; i++, h = (h + 1) & 1023) {
        if (em10_reg[h].em == em || !em10_reg[h].em) {
            break;
        }
    }
    em10_reg[h].em = em;
    em10_reg[h].fn = Em10SetFunc;
}
extern "C" void *re4_em10_set_get(void *em, void *fallback)
{
    unsigned h = ((unsigned)em >> 4) & 1023;
    for (int i = 0; i < 1024 && em10_reg[h].em; i++, h = (h + 1) & 1023) {
        if (em10_reg[h].em == em) {
            return em10_reg[h].fn ? em10_reg[h].fn : fallback;
        }
    }
    return fallback;
}

// io.c PADRead: a menu is open (title, options, sub screen, typewriter), the d-pad is the GameCube d-pad as well
// The same for a question in play (Yes / No: an item, the save after a chapter; mes.cpp code08 sets re4_mes_select) and
// for Continue / Quit.
int re4_mes_select;
extern "C" int re4_menu_open(void)
{
    if (re4_mes_select > 0) {
        re4_mes_select--;
        return 1;
    }
    return pG != 0 && (StaFlagChk(pG, STA_DIEDEMO) || StaFlagChk(pG, STA_SUB_SCRN) || StaFlagChk(pG, STA_TITLE) || SysFlagChk(pG, SYS_TYPEWRITER) || pG->Rno0 == 6);
}
