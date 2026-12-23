#ifndef ST5_SUB_H
#define ST5_SUB_H

#include "types.h"
#include "em_wrap.h"
#include "obj13.h"

// Stage 5 (Separate Ways): the functions the PS2 module st5_0.rel shares between its rooms.

int IsGanado(int id);                 // 1 for the enemy ids a Ganado module drives (0x10..0x20, 0x60..0x6F less 0x6B / 0x6E)
int SceCountEmAliveGanado();          // living Ganados of the room
// Creates list entry `emNo` in wrap[wrapNo]; mode 0 = as set, 0x10 = already knows the player, else walks to him (setGoto mode).
void EmSetSub(int wrapNo, int emNo, u32 mode, cEmWrap* wrap);
// Destroys the Ganados farthest from the player until `keep` are left (chkScreen 1: only those out of the view); the count.
int EmFarDelete(int keep, int num, u32 chkScreen, cEmWrap* wrap);
int EmFarDeleteNoWrap(int keep, u32 chkScreen);

int EmFarSearch(int num, u32 chkScreen, cEmWrap* wrap, u32 skip);
void EmGanadoSetTmpPos(cEm* em);

// ---- pieces the PS2 repeats in every room (static functions there) -------------------------------------------------------

// Task of level 0x12 / of area `no` (the PS2 writes level 20).
#define EXEC(func, arg) SceExec(0x12, (TaskFunc) (func), (void*) (arg), 0, SCE_PRIO_DEF_2, 0)
#define AT_EXEC(no, func) SceAtDataSet_exec(no, SCE_LEVEL10, 0, (TaskFunc) (func), 0, 1)
#define RARC(no) ROOM_ARC_PTR(pG->pRoom, no)

void St5PlPosSet(f32 x, f32 y, f32 z, f32 a);   // PS2 EventMgr::EvtPosSet: the player to a place, motion parts at rest
void St5Black();                             // FadeSet(1): black at once
void St5Mes(int no, u32 flags, int sel);     // SceMesSet at the subtitle place
cObjLadder* St5LadderInit(int no);           // ladder `no` with Ada's climb set (room models 41..47); 0 = not there
void St5EmDead(int no);                      // list entry `no` of the room's enemy list will not come any more
int St5EmDeadChk(int no);
void St5FindPL(int no);                      // the Ganado of list entry `no` knows where the player is
void St5BgmTask();                          // task: fight music (stream 1) while a Ganado has seen the player
int St5CkFindPL(int no);                     // list entry `no` is out and has seen the player
// Mission start screen (chapter 21 ..): `read` at the room's init, `run` inside an event.
void St5MissionRead();
void St5MissionRun(int chapter);
// New routes for the room (an RTP file).
void St5SetRoute(void* rtp);

// The pit with an item under a cover and a lid (r103 on the disc 1; PS2 r505_ / r506_checkCesspit0..2). Room save flags
// 0 = lid open, 1 = cover shot, 2 = the item fell in.
struct St5Pit {
    u8 cover, lid;        // smd
    u8 item, item2;       // item areas: the item, the model it changes to when fallen
    u8 atShut, atPit, atPit2, atLid;   // areas: looking at the closed lid, into the pit (2: with the item in it), opening the lid
    u8 axisZ;             // the lid turns about z (else x)
    f32 angShut, angOpen;
    f32 coverH;
    u8 seOpen, seFall, seShut;
    u8 seItemOpen, seItemShut;
    u8 itemId;            // the item fallen in
    u32 seen, taken;      // Room_flg[0] bits
};
void St5PitInit(St5Pit* p);
void St5PitMain(St5Pit* p);
// EmSetSub of list[first .. last] into wrap[first .. last]; sleep = frames between two.
void St5EmSub(cEmWrap* wrap, const u8* list, int first, int last, int sleep);
// Takes the enemies of the list out of the room's Em list for good.
void St5EmDeadList(const u8* list, int num);
// Area task: at most `keep` Ganados stay, then the entries {wrap, list} of `t` come, one a frame; with n alive the first
// n - (9 - num) are left out. Ends the task.
void St5EmGroup(const u8 (*t)[2], int num, int keep, cEmWrap* wrap, int numWrap);

void St5SeStop();   // PS2 SndSeStopDoor

#endif
