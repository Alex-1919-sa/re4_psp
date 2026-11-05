// PSP port: out-of-line copies the original build had and GCC 15 does not emit (asm-label aliases, see prep.py OLD_LABELS)
#include "types.h"
#include "event.h"

extern "C" void re4_evt_flg_on_status(Event* e, u32 no) { e->FlgOnStatus(no); }

// GCC 2.95 runtime names game/sce_com.cpp calls directly
#include <new>
extern "C" void* __builtin_new(unsigned int size) { return ::operator new(size); }
extern "C" void __builtin_delete(void* p) { ::operator delete(p); }
extern "C" void* __builtin_vec_new(unsigned int size) { return ::operator new[](size); }
extern "C" void __builtin_vec_delete(void* p) { ::operator delete[](p); }

// The module prologs walk _ctors / _dtors (the SN linker script's constructor lists). On the PSP every module is linked
// into the program and its constructors already ran at start-up (init_array), so the lists are empty.
extern "C" {
void (*_ctors[1])(void) = {0};
void (*_dtors[1])(void) = {0};
}

// RE4 Lite: sound is cut for now (prep.py sound_off)
extern "C" { int re4_sound_off = 1; }

// Test hooks for the input script (port/glue/io.c "TP"): move the player; read the player's position for the frame log
#include "player.h"
extern "C" void re4_test_teleport(float x, float y, float z, float ry)
{
    if (pPL == 0) return;
    Vec p = {x, y, z};
    Vec a = {0.0f, ry, 0.0f};
    pPL->setPos(&p);
    pPL->setAng(&a);
}
extern "C" int re4_test_player_pos(float* out)
{
    if (pPL == 0) return 0;
    out[0] = pPL->pos.x; out[1] = pPL->pos.y; out[2] = pPL->pos.z;
    return 1;
}

// The Ganado modules em10..em20 share one linked copy of em10.cpp (build.py SHARED_UNITS). On the GameCube each module
// carried its own copy and so its own Em10SetFunc (the model / motion table setup its prolog registers); here there is
// one variable. Each enemy module slot keeps the value its prolog set and puts it back when the slot is reused
// (read.cpp), and every enemy remembers the value at its creation (em.cpp), which em10_R0_Init uses.
extern "C" void* Em10SetFunc;
static void* em10_slot[4];
extern "C" void re4_em10_slot_save(int i) { if ((unsigned) i < 4) em10_slot[i] = Em10SetFunc; }
extern "C" void re4_em10_slot_load(int i) { if ((unsigned) i < 4 && em10_slot[i]) Em10SetFunc = em10_slot[i]; }
static struct { void* em; void* fn; } em10_reg[1024];
extern "C" void re4_em10_set_reg(void* em)
{
    unsigned h = ((unsigned) em >> 4) & 1023;
    for (int i = 0; i < 1024; i++, h = (h + 1) & 1023)
        if (em10_reg[h].em == em || !em10_reg[h].em) break;
    em10_reg[h].em = em;
    em10_reg[h].fn = Em10SetFunc;
}
extern "C" void* re4_em10_set_get(void* em, void* fallback)
{
    unsigned h = ((unsigned) em >> 4) & 1023;
    for (int i = 0; i < 1024 && em10_reg[h].em; i++, h = (h + 1) & 1023)
        if (em10_reg[h].em == em) return em10_reg[h].fn ? em10_reg[h].fn : fallback;
    return fallback;
}
