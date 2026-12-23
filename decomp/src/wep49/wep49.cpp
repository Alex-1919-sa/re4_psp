// wep49 module (PSP port, from the PS2 program): Ada's Chicago Typewriter of Separate Ways: wep12 (wep12/objTompson.cpp and
// the routines of wep/pl_machine.cpp) with her motions.

#include "wep_mod.h"
#include "light.h"
#include "esp.h"
#include "item.h"

void PlMachineMove(cPlayer* pl);   // wep/pl_machine.cpp

class cObjTompsonAda : public cObjTompson {
public:
    virtual void setMotion(cPlayer* pl);
};

// Ada's Typewriter never runs dry and never reloads: the PS2 item manager answers 1 round for the capacity 0x8000 and does
// not count the shots. Our WeaponId2ChargeNum returns a u8 (0x8000 -> 0), so the gun would come empty: keep 1 round in it.
static void keepRound()
{
    cItem* p = ItemMgr.weapon();

    if (p && p->id == 0x53 && (p->bullet & 0x1FFF) == 0) {
        p->bullet = (p->bullet & 0xE000) | 1;
    }
}

static void wep49Move(cPlayer* pl)
{
    keepRound();
    PlMachineMove(pl);
    keepRound();   // before the weapon object picks the motion of the last round
}

// WeaponInitFunc: creates the weapon object, installs its motions and loads the muzzle flash.
void Wep49_init(cModel* m)
{
    cPlayer* pl = (cPlayer*) m;
    cObjWep* obj = (cObjWep*) ObjMgr.createBack(cObjMgr::ID_WEP_TOMPSON);

    if (obj == 0) {
        pLog->err(0, 0, "Wep49_init() cObjWep CREATE FAILED");
        return;
    }
    keepRound();
    obj->init(pl);
    pl->Wep->m_pWep = obj;
    obj->setMotion(pl);
    EspDataLoad((u32) WEP_ARC_PTR(0x4), EFF_WEP12, 1);
    PlWepMot[0] = WEP_ARC_PTR(0x1B);
    PlWepMot[1] = WEP_ARC_PTR(0x1F);
    PlWepMot[2] = WEP_ARC_PTR(0x21);
}

void ObjTompsonAda_init(cObj* obj)
{
    new (obj) cObjTompsonAda();
}

void cObjTompsonAda::setMotion(cPlayer* pl)
{
    WEP_MOT(pl, 0x00, 0x0D);
    pl->m_MotTbl[0x01] = 0;
    WEP_MOT(pl, 0x02, 0x12);
    WEP_MOT(pl, 0x03, 0x13);
    WEP_MOT(pl, 0x06, 0x16);
    WEP_MOT(pl, 0x07, 0x17);
    WEP_MOT(pl, 0x08, 0x14);
    WEP_MOT(pl, 0x09, 0x15);
    WEP_MOT(pl, 0x0B, 0x18);
    WEP_MOT(pl, 0x0C, 0x19);
    WEP_MOT(pl, 0x0D, 0x0E);
    WEP_MOT(pl, 0x0E, 0x0F);
    WEP_MOT(pl, 0x0F, 0x10);
    WEP_MOT(pl, 0x10, 0x11);
    pl->m_MotTbl[0x5D] = 0;
    pl->m_MotTbl[0x5E] = 0;
    WEP_MOT(pl, 0x5B, 0x25);
    WEP_MOT(pl, 0x57, 0x26);
    WEP_MOT(pl, 0x52, 0x29);
    pl->m_MotTbl[0x39] = 0;   // the damage set stays the player archive's
    pl->m_MotTbl[0x3A] = 0;
    pl->m_MotTbl[0x3D] = 0;
    pl->m_MotTbl[0x41] = 0;
    pl->m_MotTbl[0x42] = 0;
    pl->m_MotTbl[0x3F] = 0;
    pl->m_MotTbl[0x40] = 0;
    pl->Body->initWepHand((u32) (pG->pl_costume == 3 ? WEP_ARC_PTR(0x3B) : pG->pl_costume == 1 ? WEP_ARC_PTR(0x3A) : WEP_ARC_PTR(0xC)));
    pl->setRightHand(1);
    pl->setLeftHand(8);
}

extern "C" void _prolog()
{
    WeaponInitFunc = Wep49_init;
    WeaponMoveFunc = wep49Move;
    ObjInitFunc[0x25] = ObjTompsonAda_init;
    OSReport("Wep49 tompson prolog Ok\n");
}

extern "C" void _epilog()
{
    ObjInitFunc[0x25] = 0;
}

extern "C" void _unresolved()
{
}
