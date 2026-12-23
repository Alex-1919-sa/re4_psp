#ifndef ST5_OBJ_H
#define ST5_OBJ_H

#include "types.h"
#include "vec.h"
#include "obj.h"
#include "emhit.h"

struct BatteryWork {
    int no;            // 0 gatling gun, 1 cannon
    cEmHit* hit[3];
    Vec yaw, pitch;    // rotation of parts 0 / 1
    int firing, shot, cnt, wait, hold;
};

class cObjBattery : public cObj {
public:
    u8 free[OBJ_WORK_SIZE - 0x328];
    cObjBattery() {}
    virtual ~cObjBattery() {}
    virtual void move();
    void yarareOnOff(int on);
    void setBreak();
    MtxPtr getBarrelMtx();
};

struct GonWork {
    cSat* sat[2];
    cSat* eat;
    cObj* base;       // carries the gondola's area
    int no;
    int run;          // 1: moves from the start
};

class cObjGon : public cObj {
public:
    u8 free[OBJ_WORK_SIZE - 0x328];
    cObjGon() {}
    virtual ~cObjGon() {}
    virtual void move();
};

#define BATTERY_WK(o) ((BatteryWork*) (o)->free)
#define GON_WK(o) ((GonWork*) (o)->free)

cObjBattery* SetObjBattery(void* bin, void* tpl, Vec* pos, Vec* ang, int no);
cObjGon* SetObjGon(void* bin, void* tpl, Vec* pos, Vec* ang, int no);
void st5ObjInit();

#endif
