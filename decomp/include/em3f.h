#ifndef EM3F_H
#define EM3F_H

#include "types.h"
#include "vec.h"
#include "em.h"
#include "obj.h"
#include "pl_cloth.h"

// PSP port, Separate Ways: the boss of room 5-1d (PS2 module em3f.rel, class cEm3f).
struct Em3fWork {
    u32 flags;            // 1 a way to the player, 0x10 in the air, 0x100 neck / 0x200 waist follow the player,
                          // 0x400 waist holds, 0x1000 flinching, 0x10000 holds the player, 0x100000 the player is ahead,
                          // 0x800000 in sight, 0x8000000 the tentacle grabs only with its base, 0x10000000 the
                          // tentacle can be hit, 0x20000000 a head hit counts, 0x40000000 / 0x80000000 on her knees
    f32 routeDist;
    f32 dist;
    f32 dy;
    Vec target;           // next point of the way
    f32 dirT;             // angle to it, absolute
    f32 dirTAbs;
    f32 dirP;             // angle to the player, absolute
    f32 dirPAbs;
    cModelInfo* info;
    f32 neckX;
    f32 neckY;
    f32 waistY;
    f32 blendDir;         // -255 .. 255
    u32 sndId;
    f32 evStart;          // frames the player can dodge between
    f32 evEnd;
    cObj* tent;           // the tentacle, the spear (obj41)
    cObj* spear;
    Vec turnTo;
    f32 turnSpd;
    f32 turnTim;
    f32 timer;            // frames of this routine
    f32 gauge;            // attacks at 100
    f32 wait;
    f32 gunTimer;
    f32 jumpTimer;
    f32 weak;
    f32 dmgSum;
    f32 hpRate;
    f32 spd;
    int stuck;
    s16 rno;              // routine: now, before, before that
    s16 rnoOld;
    s16 rnoOld2;
    s16 distLv;
    s16 routeLv;
    s16 gunCnt;           // bullets taken: 40 = answers with the gun
    s16 shots;
    u8 btnRnd;
    u8 atkType;
    u8 effId;
    u8 effKind;
    u8 effCnt;
    u8 dmgBlend;
    u8 dodged;
    u8 tentHit;
    u8 hit;
    u8 ground;
    u8 gunHit;
    u8 repeat;
    u8 deadDone;          // read by the room
    u8 movie;             // 1: the room plays movie/r51d_ev, 2 done
    u8 dieOn;             // 1: the boss is dead, waits for dieGo (the room)
    u8 dieGo;
    s16 blinkCnt;
    f32 fTimer;
    int count;
    MotionData* seMot[8];
    f32 seFrame[8];
    u8 seNo[8];
    u8 seDone[8];
    u8 seLoop[8];
    u8 seKeep[8];
    s16 seNum;
    u32 seId;
    YARARE_INFO hit_info[10];
    CLOTH_INFO cloth[2];
    MOTION_INFO mot2;
};

class cEm3f : public cEm {
public:
    u8 free[0xDE0 - 0x3E0];   // Em3fWork
    virtual void move();
};

#define EM3F_WK(em) ((Em3fWork*) (em)->free)

#endif
