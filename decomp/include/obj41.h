#ifndef OBJ41_H
#define OBJ41_H

#include "types.h"
#include "vec.h"
#include "obj.h"

class cEm;
class cEmHit;

// PSP port, Separate Ways: what the boss em3f holds (PS2 game/obj41). type 0 = the tentacle of the arm (hits
// the player, can be shot), 1 = the piece she is lifted with.
struct Obj41Work {
    cEm* em;
    int parts;            // parts of the boss it hangs on, -1 the boss itself
    Vec tip;
    int rno;              // the boss routine it was started by
    f32 frame;
    f32 hitStart;
    f32 hitEnd;
    int atk;
    MotionData* seMot[4];
    f32 seFrame[4];
    u8 seNo[4];
    u8 seDone[4];
    u8 seOwn[4];
    s16 seNum;
    cEmHit* hit[5];
    u8 first;
    u8 eff;
};

class cObj41 : public cObj {
public:
    u8 free[OBJ_WORK_SIZE - 0x328];
    virtual void move();
};

#define OBJ41_WK(o) ((Obj41Work*) ((cObj41*) (o))->free)

cObj* SetObj41(cEm* em, u32 type);
void MotSetObj41(int rno, cObj* obj, void* mot, int eff);
int Obj41CatchCk(cObj* obj);
void em3fPlSEReset();
int em3fPlSECtrl(const u16* tbl);

#endif
