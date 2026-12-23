// wep50 module (PSP port, from the PS2 program): Ada's crossbow of Separate Ways (cObjAdaBow) and its hand bolt
// (cObjAdaAllow), driven by the routines in wep50/pl_adabow.cpp. The bolt is a cEmMine of type 3: it explodes where it hits.

#include "wep_ada_bow.h"
#include "light.h"
#include "esp.h"
#include "item.h"
#include "motion.h"
#include "snd.h"
#include "pad.h"
#include "emmine.h"

void PlAdaBowMove(cPlayer* pl);   // wep50/pl_adabow.cpp

static cMot3 mot3Wep50;   // the bow's own three-way motion

void Wep50_init(cModel* m)
{
    cPlayer* pl = (cPlayer*) m;
    cObjWep* obj = (cObjWep*) ObjMgr.createBack(cObjMgr::ID_WEP_BOW);

    if (obj == 0) {
        pLog->err(0, 0, "Wep50_init() cObjWep CREATE FAILED");
        return;
    }
    pl->Wep->m_pWep = obj;
    obj->init(pl);
    obj->setMotion(pl);
    obj = (cObjWep*) ObjMgr.createBack(cObjMgr::ID_WEP_ALLOW);
    if (obj == 0) {
        pLog->err(0, 0, "Wep50_init() cObjWep CREATE FAILED");
        return;
    }
    pl->Wep->m_pWepHand = obj;
    obj->init(pl);
    obj->setDisp(1, 0);
    ((cObjAdaBow*) pl->Wep->m_pWep)->pAllow = obj;
    EspDataLoad((u32) WEP_ARC_PTR(0x4), EFF_WEP28, 1);
}

void cObjAdaBow::moveReady()
{
}

// The bow's shot motion on the aim pitch (0x26 / 0x29 / 0x2A, 0x27 for the last bolt), vibration and SE; the bolt leaves two
// frames later.
void cObjAdaBow::moveFire()
{
    if (r_no_1 == 0) {
        if (ItemMgr.bulletNum()) {
            mot3Wep50.set(this, WEP_ARC_PTR(0x26), WEP_ARC_PTR(0x29), WEP_ARC_PTR(0x2A), 0, 0, 0, 4, 0);
        } else {
            void* mot = WEP_ARC_PTR(0x27);

            mot3Wep50.set(this, mot, mot, mot, 0, 0, 0, 4, 0);
        }
        mot3Wep50.move(m3r);
        Motion.Mot_attr &= ~4;   // no loop
        VibSetData((VibDataTbl*) CORE_ARC(CORE_VIBRATION), 0, 1);
        SndCall(2, 0, &pList->world, 0, 0, 0);
        r_no_1 = 1;
        shotWait = 0;
    }
    if (r_no_1 == 1) {
        if (++shotWait < 2) {
            return;
        }
        setDispAllow(0);
        setAllow();
        r_no_1 = 2;
        return;
    }
    if (MotionGetState(this)) {
        r_no_0 = 0;
        r_no_1 = 0;
        MotionBlendOff(this);
    }
}

// Reload motion 0x28; the bolts are loaded at frame 23. The player routine ends the mode.
void cObjAdaBow::moveReload()
{
    if (r_no_1 == 0) {
        motionSet(WEP_ARC_PTR(0x28), 0, 0, 1, 0);
        r_no_1 = 1;
    } else if (MotionCheckCrossFrame(&Motion, 23.0f)) {
        ItemMgr.reload();
    }
}

void cObjAdaBow::moveDown()
{
    if (r_no_1 == 0) {
        resetMotion();
        MotionBlendOff(this);
        r_no_1 = 1;
    }
    if (MotionGetState(this)) {
        r_no_0 = 0;
        r_no_1 = 0;
    }
}

static inline void wepLightInit(cObjWep* o)
{
    static const Vec p0 = { 0.0f, 0.0f, 0.0f };
    static const Vec p1 = { 500.0f, 0.0f, 0.0f };

    o->LightInfo.init2(1, 1, &p0, &p1, 1);
}

// Model 0x5 / texture 0x6 on the right hand; idle 0x2B with a bolt, 0x2C without.
void cObjAdaBow::init(cModel* parent)
{
    pAllow = 0;
    shotWait = 0;
    if (modelInit(WEP_ARC_PTR(0x5), WEP_ARC_PTR(0x6)) == 0) {
        pLog->err(0, 0, "cObjAdaBow::init() failed.");
        return;
    }
    atari.init(0.0f, 100.0f, 0.0f, 0.0f, 100.0f, 100.0f, 100.0f, 1, 0, 0);
    AtariFlagsAnd(&atari, 0xFCFF);
    pList->pParent = parent->getPartsPtr(0xA);
    wepLightInit(this);
    setParent(parent);
    itemId = 0x10;
    motReset[0] = WEP_ARC_PTR(0x2B);
    motReset[1] = WEP_ARC_PTR(0x2C);
    resetMotion();
    if (ItemMgr.bulletNum()) {
        setDispAllow(1);
        etcflag.off(ETC_ADABOW_NOARROW);
    } else {
        setDispAllow(0);
        etcflag.on(ETC_ADABOW_NOARROW);
    }
    setAbility(5.73f, 2.86f, 0.2864f, 0.2864f);
}

void cObjAdaBow::setDispAllow(int on)
{
    cParts* parts = getPartsPtr(3);
    f32 s = on == 1 ? 1.0f : 0.0f;

    if (parts == 0) {
        return;
    }
    parts->scale.x = s;
    parts->scale.y = s;
    parts->scale.z = s;
}

void cObjAdaBow::setMotion(cPlayer* pl)
{
    WEP_MOT(pl, 0x00, 0x0A);
    WEP_MOT(pl, 0x02, 0x0B);
    WEP_MOT(pl, 0x03, 0x14);
    WEP_MOT(pl, 0x06, 0x0D);
    WEP_MOT(pl, 0x07, 0x16);
    WEP_MOT(pl, 0x08, 0x0C);
    WEP_MOT(pl, 0x09, 0x15);
    WEP_MOT(pl, 0x0B, 0x0E);
    WEP_MOT(pl, 0x0C, 0x17);
    WEP_MOT(pl, 0x0D, 0x0F);
    WEP_MOT(pl, 0x0E, 0x12);
    WEP_MOT(pl, 0x0F, 0x10);
    WEP_MOT(pl, 0x10, 0x13);
    WEP_MOT(pl, 0x5B, 0x18);
    WEP_MOT(pl, 0x57, 0x19);
    pl->m_MotTbl[0x39] = 0;   // the damage set stays the player archive's
    pl->m_MotTbl[0x3A] = 0;
    pl->m_MotTbl[0x3D] = 0;
    pl->m_MotTbl[0x41] = 0;
    pl->m_MotTbl[0x42] = 0;
    pl->m_MotTbl[0x3F] = 0;
    pl->m_MotTbl[0x40] = 0;
    pl->Body->initWepHand((u32) (pG->pl_costume == 3 ? WEP_ARC_PTR(0x2E) : pG->pl_costume == 1 ? WEP_ARC_PTR(0x2D) : WEP_ARC_PTR(0x7)));
    pl->setRightHand(1);
    pl->setLeftHand(2);
}

// Shoots the bolt from the bow's nose at 1500 units a frame along the hand's -X.
void cObjAdaBow::setAllow()
{
    static const Vec dir = { -1500.0f, 0.0f, 0.0f };
    static const Vec ofs = { 0.0f, 0.0f, 140.0f };
    cParts* parts = pPL->getPartsPtr(0xA);
    Vec spd;
    Vec p;
    Vec hit;
    Vec nrm;

    PSMTXMultVecSR(parts->mat, &dir, &spd);
    PSMTXMultVec(parts->mat, &ofs, &p);
    if (EatMgr.hitCheck(&pPL->getPartsPtr(0)->world, &p, &hit, &nrm, 0, 0)) {
        PSVECScale(&nrm, &nrm, 2000.0f);
        PSVECAdd(&hit, &nrm, &p);
        setPos(&p);
    }
    SetMine(PL_ARC_PTR(pG->pPlayer, 137), PL_ARC_PTR(pG->pPlayer, 138), &p, &spd, 3);
}

void cObjAdaBow::interrupt()
{
    cObjWep::interrupt();   // finishes a running reload and sets the idle motion
    MotionBlendOff(this);
    if (ItemMgr.bulletNum()) {
        setDispAllow(1);
        etcflag.off(ETC_ADABOW_NOARROW);
    } else {
        setDispAllow(0);
        etcflag.on(ETC_ADABOW_NOARROW);
    }
    if (pAllow) {
        pAllow->setDisp(1, 0);
    }
    r_no_0 = 0;
    r_no_1 = 0;
}

void ObjAdaBow_init(cObj* obj)
{
    new (obj) cObjAdaBow();
}

void cObjAdaAllow::moveFire()
{
}

// The bolt (player archive 137 / 138) in the right hand.
void cObjAdaAllow::init(cModel* parent)
{
    itemId = 0x2B;
    if (modelInit(PL_ARC_PTR(pG->pPlayer, 137), PL_ARC_PTR(pG->pPlayer, 138)) == 0) {
        pLog->err(0, 0, "cObjAdaAllow::init() failed.");
        return;
    }
    atari.init(0.0f, 100.0f, 0.0f, 0.0f, 100.0f, 100.0f, 100.0f, 1, 0, 0);
    AtariFlagsAnd(&atari, 0xFCFF);
    wepLightInit(this);
    pos.x = -385.78f;
    pos.y = -35.69f;
    pos.z = 8.67f;
    ang.x = 0.0f;
    ang.y = -(PI / 2.0f);
    ang.z = 0.0f;
    parentSet(parent, 0xA, &pos, &ang);
}

void cObjAdaAllow::setMotion(cPlayer* pl)
{
}

void ObjAdaAllow_init(cObj* obj)
{
    new (obj) cObjAdaAllow();
}

extern "C" void _prolog()
{
    WeaponInitFunc = Wep50_init;
    WeaponMoveFunc = PlAdaBowMove;
    ObjInitFunc[0x11] = ObjAdaBow_init;
    ObjInitFunc[0x10] = ObjAdaAllow_init;
    OSReport("Wep50 ADA-BOW prolog Ok\n");
}

extern "C" void _epilog()
{
    ObjInitFunc[0x11] = 0;
    ObjInitFunc[0x10] = 0;
}

extern "C" void _unresolved()
{
}
