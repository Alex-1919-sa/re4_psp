#ifndef EM4E_H
#define EM4E_H

#include "types.h"
#include "vec.h"
#include "em.h"
#include "obj.h"

// PSP port, Separate Ways: the ship's guns of room 5-13 (PS2 module em4e.rel; id 0x4E there, 0x6E here).
// cModel::type 0 = gatling gun, 1 = cannon.
struct Em4eWork {
    u8 seOn;              // firing sound running
    u32 seId;
    int cnt;              // frames since the last shot
    YARARE_INFO hit[2];
    Vec setPos;           // where the list put it
    int hpMax;            // smoke once hp is under the half; 0 = done
    void* mot;            // motion asked for by the room (setMotionNo), -1 none
    int fireTime;         // setDelay: frames of an attack / between two
    int waitTime;
    cObj* bomb;           // the ball in flight, its sound, last position
    u32 bombSe;
    int bombOn;
    Vec bombPos;
    int snipe;            // 1: aims at snipePos, 0: at the player
    Vec snipePos;
    int delaySet;
    int motSeDone;
    int turn;             // frames left of a slow turn, its step
    f32 turnY;
    int motSe;
    u32 motSeId;
    int atkSe;
};

class cEm4e : public cEm {
public:
    u8 free[0xDE0 - 0x3E0];
    virtual void move();
    // called by the room: virtual, the room's module is another one
    virtual void setBreak();
    virtual void setMotionNo(void* mot);
    virtual void setDelay(int fire, int wait);
    virtual void SniperModeStart(Vec* pos);
    virtual void SniperModeEnd();
    virtual void SetSnipePos(Vec* pos, int frames);
    virtual void setGatlingSound(int on);
    virtual int isSnipe();
    void setTurnRound(Vec* pos);
    void CannonBomb();
};

#define EM4E_WK(em) ((Em4eWork*) (em)->free)

#endif
