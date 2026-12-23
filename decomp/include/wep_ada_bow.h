#ifndef WEP_ADA_BOW_H
#define WEP_ADA_BOW_H

// PSP port (from the PS2 program): Ada's crossbow of Separate Ways (wep50) and the bolt she takes in her hand.
#include "wep_mod.h"

class cObjAdaAllow : public cObjWep {
private:
    virtual void moveFire();
public:
    virtual void init(cModel* pMod);
    virtual void setMotion(cPlayer* pEm);
};

class cObjAdaBow : public cObjWep {
public:
    cObjWep* pAllow;   // the bolt in the hand (cObjAdaAllow, ObjMgr id 0x10)
    int shotWait;      // frames since the trigger: the bolt leaves on the second one

private:
    virtual void moveReady();
    virtual void moveFire();
    virtual void moveDown();
    virtual void moveReload();
public:
    virtual void init(cModel* pMod);
    virtual void setMotion(cPlayer* pEm);
    virtual void interrupt();

    void setDispAllow(int on);   // scale the bolt's parts (3) to 1 / 0
    void setAllow();             // shoot: the exploding bolt, SetMine type 3
};

#endif
