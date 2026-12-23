#include "types.h"
#include "room_data.h"
#include "map_obj.h"
#include "light.h"
#include "widget.h"
#include "atari.h"
#include "global.h"
#include <dolphin/os.h>
#include "db_log.h"

// Stage 5 room module entry (Separate Ways, PS2 st5_0.rel): registers the Init/Main pairs of the stage-5 rooms
// written so far in St5_data_tbl, then the REL entry points (same form as st4.cpp).


// _ctors/_dtors: the linker script's labels on the .ctors/.dtors lists (null terminated)
extern void (*_ctors[])(void);
extern void (*_dtors[])(void);

void R500Init();
void R500Main();
void R501Init();
void R501Main();
void R502Init();
void R502Main();
void R503Init();
void R503Main();
void R504Init();
void R504Main();
void R505Init();
void R505Main();
void R506Init();
void R506Main();
void R507Init();
void R507Main();
void R508Init();
void R508Main();
void R509Init();
void R509Main();
void R50aInit();
void R50aMain();
void R50bInit();
void R50bMain();
void R50cInit();
void R50cMain();
void R50dInit();
void R50dMain();
void R50eInit();
void R50eMain();
void R50fInit();
void R50fMain();
void R510Init();
void R510Main();
void R511Init();
void R511Main();
void R512Init();
void R512Main();
void R513Init();
void R513Main();
void R514Init();
void R514Main();
void R515Init();
void R515Main();
void R516Init();
void R516Main();
void R517Init();
void R517Main();
void R518Init();
void R518Main();
void R519Init();
void R519Main();
void R51aInit();
void R51aMain();
void R51bInit();
void R51bMain();
void R51cInit();
void R51cMain();
void R51eInit();
void R51eMain();
void R51dInit();
void R51dMain();
void R51fInit();
void R51fMain();

// Store one room's Init/Main pair into St5_data_tbl (index = room number & 0xFF).
void set(int no, void (*init)(), void (*main)())
{
    St5_data_tbl[no].pInit = init;
    St5_data_tbl[no].pMain = main;
}

// The rooms written so far; the others keep a null Init / Main.
void setTbl()
{
    set(0, R500Init, R500Main);
    set(1, R501Init, R501Main);
    set(2, R502Init, R502Main);
    set(3, R503Init, R503Main);
    set(0x4, R504Init, R504Main);
    set(0x5, R505Init, R505Main);
    set(0x6, R506Init, R506Main);
    set(0x7, R507Init, R507Main);
    set(0x8, R508Init, R508Main);
    set(0x9, R509Init, R509Main);
    set(0xa, R50aInit, R50aMain);
    set(0xb, R50bInit, R50bMain);
    set(0xc, R50cInit, R50cMain);
    set(0xd, R50dInit, R50dMain);
    set(0xe, R50eInit, R50eMain);
    set(0xf, R50fInit, R50fMain);
    set(0x10, R510Init, R510Main);
    set(0x11, R511Init, R511Main);
    set(0x12, R512Init, R512Main);
    set(0x13, R513Init, R513Main);
    set(0x14, R514Init, R514Main);
    set(0x15, R515Init, R515Main);
    set(0x16, R516Init, R516Main);
    set(0x17, R517Init, R517Main);
    set(0x18, R518Init, R518Main);
    set(0x19, R519Init, R519Main);
    set(0x1a, R51aInit, R51aMain);
    set(0x1b, R51bInit, R51bMain);
    set(0x1c, R51cInit, R51cMain);
    set(0x1e, R51eInit, R51eMain);
    set(0x1d, R51dInit, R51dMain);
    set(0x1f, R51fInit, R51fMain);
}

// REL entry point (called by the loader after linking): run the static constructors, then register the rooms.
extern "C" void _prolog()
{
    void (**p)(void);

    for (p = _ctors; *p; p++) {
        (*p)();
    }
    setTbl();
    OSReport("prolog...\n");
}

// REL exit point (before unlinking): run the static destructors.
extern "C" void _epilog()
{
    void (**p)(void);

    for (p = _dtors; *p; p++) {
        (*p)();
    }
    OSReport("epilog...\n");
}

// Stub the loader binds unresolved imports to: reports and halts (the HALT line number is baked in).
extern "C" void _unresolved()
{
    OSReport("unresolved...\n");
#line 121 "D:/ps2/Bio4/Prog/st5.cpp"
    HALT();
}
