// pl11 module: the partner Ashley (PS2 pl11.rel layout, see below). cSubAshley reuses the cSubChar
// routines of game/pl_npc.cpp and only replaces modelSet / setFace / setHand.

#include "atari.h"
#include "light.h"
#include "pl_mod.h"
#include "db_log.h"
#include "esp.h"

// EmInitFunc of the module: placement-constructs the partner in the cEm work, builds her models,
// runs the cSubChar init and clears Status_flg[1] bit17.
static void Pl11Init(cEm* em)
{
    cSubAshley* sub = new (em) cSubAshley();

    sub->modelSet();
    sub->init();
    StaFlagOff(pG, STA_CRITICAL);
}

// 2026-12-05: cSubAshley follows the PS2 pl11.rel (SNR2), because the partner archive em/pl11.drs
// now comes from the PS2 pl11.dat (125 slots: body 4/5, head 9/8, hands 12..16 with texture 17,
// effects 20, face shapes 111/112). The GC module (knight armour layout, effects 0x11, texture 5)
// read the wrong slots: EspDataLoad "Invalid" and a model.cpp HALT on the first spawn.

// Constructor: hp from the saved ashley_life, the light area on, the players' foot shadow table,
// the partner effects (archive 20 as group 4), and registers herself as pSUB.
cSubAshley::cSubAshley()
{
    hp = pG->ashley_life;
    State.SetLightIgnore();
    pFsdTbl = pl_fs_tbl;
    EspDataLoad((u32) SUB_ARC(this, 20), EFF_PL01, 0);
    pSUB = this;
}

// PS2 modelSet: ot_type 7 (as cPlayer::init1), the body (4/5) as the base model, the head (9 with
// texture 8; be_flag 0x40 except in r20a / r20b), then the hands (setHand(0)). The PS2 module
// leaves m_pFace unset, so setFace stays a no-op as on the PS2.
void cSubAshley::modelSet()
{
    cModelInfo* info;

    ot_type = 7;
    if (modelInit(SUB_ARC(this, 4), SUB_ARC(this, 5)) == 0) {
        pLog->err(0, 0, "cSubChar::modelSet() failed.");
    }
    info = ModInfoMgr.create(SUB_ARC(this, 9), SUB_ARC(this, 8));
    if (info) {
        if ((u16) (pG->room_id - 0x20A) >= 2) {
            info->be_flag |= 0x40;
        }
        addModel(info);
    }
    setHand(0);
}

// Face expression on the head shapes: 0 ends the blend (neutral), 1 / 2 the shapes 111 / 112
// with blend type 2, 3 / 4 the same shapes with type 6 (held).
void cSubAshley::setFace(int no)
{
    void* data = 0;
    int type = 0;

    if (m_pFace == 0) {
        return;
    }
    switch ((u32) no) {
    case 0:
        break;
    case 1:
        data = SUB_ARC(this, 111);
        type = 2;
        break;
    case 2:
        data = SUB_ARC(this, 112);
        type = 2;
        break;
    case 3:
        data = SUB_ARC(this, 111);
        type = 6;
        break;
    case 4:
        data = SUB_ARC(this, 112);
        type = 6;
        break;
    }
    if (no != 0) {
        ShapeSet(m_pFace, 0, data, type);
    } else {
        ShapeEnd(m_pFace);
    }
}

// Hand models: m_pModRHand (right) 12 / 13 / 14 and m_pModLHand (left) 15 / 16 / 15 for hand
// set 0 (open) / 1 / 3, all with the hand texture 17.
void cSubAshley::setHand(int no)
{
    cModelInfo* info;
    void* data;

    if (m_pModRHand) {
        deleteModelInfo(m_pModRHand);
        m_pModRHand = 0;
    }
    data = SUB_ARC(this, no == 1 ? 13 : no == 3 ? 14 : 12);
    m_pModRHand = ModInfoMgr.create(data, SUB_ARC(this, 17));
    if (m_pModRHand) {
        addModel(m_pModRHand);
    }
    if (m_pModLHand) {
        deleteModelInfo(m_pModLHand);
        m_pModLHand = 0;
    }
    data = SUB_ARC(this, no == 1 ? 16 : 15);
    info = ModInfoMgr.create(data, SUB_ARC(this, 17));
    m_pModLHand = info;
    if (info) {
        addModel(info);
    }
}

// REL entry: registers the partner constructor as the enemy init function.
extern "C" void _prolog()
{
    EmInitFunc = Pl11Init;
}

// REL exit: nothing to free.
extern "C" void _epilog()
{
}

// Target of every unresolved cross-module branch (snmakerel patches them to `bl _unresolved`).
extern "C" void _unresolved()
{
}
