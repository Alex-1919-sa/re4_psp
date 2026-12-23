// Player routines of Ada's crossbow (wep50 module; PSP port, from the PS2 program). PlAdaBowMove is the module's
// WeaponMoveFunc; r_no_2: 0 ready, 1 set, 2 fire, 3 down, 4 reload.

#include "atari.h"
#include "light.h"
#include "player.h"
#include "pl_wep.h"
#include "wep_ada_bow.h"
#include "global.h"
#include "main.h"
#include "cam_ctrl.h"
#include "motion.h"
#include "snd.h"
#include "math_sub.h"

#define BOW(pl) ((cObjAdaBow*) (pl)->Wep->m_pWep)

static void wepDown(cPlayer* pl);

static void bowSe(cPlayer* pl, int no)
{
    SndCall(2, no, &pl->getPartsPtr(4)->world, 0, 0, 0);
}

// The bolt in the hand, and from the hand onto the bow.
static void handAllow(cPlayer* pl, int on)
{
    if (pl->Wep->m_pWepHand) {
        pl->Wep->m_pWepHand->setDisp(1, on);
    }
    if (on == 0) {
        BOW(pl)->setDispAllow(1);
    }
}

static void bowMode(cPlayer* pl, int mode)
{
    cObjWep* obj = pl->Wep->m_pWep;

    obj->r_no_0 = mode;
    obj->r_no_1 = 0;
}

static void goReload(cPlayer* pl, int manual)
{
    pl->setRno(0, 6, 4, 0);
    pl->m_Work0 = manual;
}

static void ready00(cPlayer* pl)
{
    f32 pitch;
    void* mot;

    pl->m_Work1 = 0;
    pl->Wep->m_CenterY = 0.0f;
    pitch = CamCtrl.getCameraPitch();
    if (pitch > 0.0f) {
        pitch += pitch;
    }
    pl->Wep->pitch = pitch;
    pitch *= 2.0f / PI;
    m3r.reset(pitch);
    m3r.setDelay(0.0f);
    pl->m_Fwork0 = 0.0f;
    pl->Neck->init(0, 0, 0);
    pl->Wep->m_CamAdjY = CamCtrl.getCameraDirection();
    bowMode(pl, 1);
    mot = WEP_ARC_PTR(0x1A);
    mot3.set(pl, mot, mot, mot, 0, 3, 0, pl->stat.check(cPlayer::F_CROUCH) ? 4 : 5, 0);
    mot3.move(m3r);
    pl->r_no_3 = 1;
}

static void ready10(cPlayer* pl)
{
    if (pl->Motion.Seq_frame < 4.0f) {
        f32 d = pl->Wep->m_CamAdjY / (4.0f - pl->Motion.Seq_frame);

        pl->ang.y += d;
        pl->Wep->m_CamAdjY -= d;
    }
    if (MotionCheckCrossFrame(&pl->Motion, 10.0f)) {
        bowSe(pl, 9);
    }
    if (pl->motionMove()) {
        pl->setRno(0, 6, 1, 0);
    }
    m3r.move();
    mot3.move(m3r);
    pl->Waist->set(0.0f, 0.4f);
}

static void ready20(cPlayer* pl)
{
    if (MotionMove(pl, 0)) {
        pl->setRno(0, 6, 1, 0);
    }
    m3r.move();
    mot3.move(m3r);
    pl->Waist->set(0.0f, 0.4f);
}

static void r2_ready(cPlayer* pl)
{
    static void (*func_tbl[])(cPlayer*) = { ready00, ready10, ready20 };

    func_tbl[pl->r_no_3](pl);
    if (joyKamae() == 0) {
        if (pl->stat.check(cPlayer::F_CROUCH)) {
            pl->setRno(0, 0x11, 0, 0);
        } else {
            pl->setRno(0, 6, 3, 6);
        }
    } else if (pl->keyReload() && pl->Wep->m_pWep->reloadable()) {
        pl->Wep->m_Flag |= 1;
        goReload(pl, 1);
    } else {
        Vec aim = {0.0f, 1000.0f, 10000.0f};
        Vec hit;

        PSMTXMultVec(pl->mat, &aim, &aim);
        SatMgr.hitCheck(&pl->getPartsPtr(0)->world, &aim, &hit, 0, 0, 0);
        CamCtrlShoulderSetAim(&hit);
    }
}

static void set00(cPlayer* pl)
{
    PlArc* arc = pG->pWep;

    mot3.set(pl, PL_ARC_PTR(arc, 0x1C), PL_ARC_PTR(arc, 0x1E), PL_ARC_PTR(arc, 0x20), 0, 3, 0, 4, 0);
    mot3.move(m3r);
    pl->motionMove();
    pl->r_no_3 = 1;
}

static void set10(cPlayer* pl)
{
    MotionMove(pl, 0);
}

static void turnMove(cPlayer* pl, u32 key)
{
    if ((Key.on & key) == 0) {
        pl->r_no_3 = 0;
    }
    MotionMove(pl, 0);
    if (pl->Motion.Seq_frame > 9.7f && pl->Motion.Seq_frame < 10.3f) {
        SndCall(5, 0, &pl->getPartsPtr(0x14)->world, 0, 0, 0);
    }
    if (pl->Motion.Seq_frame > 22.7f && pl->Motion.Seq_frame < 23.3f) {
        SndCall(5, 1, &pl->getPartsPtr(0x18)->world, 0, 0, 0);
    }
}

static void set20(cPlayer* pl)
{
    turnMove(pl, 4);
}

static void set30(cPlayer* pl)
{
    turnMove(pl, 8);
}

static void set40(cPlayer* pl)
{
    if (pl->motionMove() || (Key.on & 0x10F)) {
        pl->r_no_3 = 0;
    }
}

static void r2_set(cPlayer* pl)
{
    static void (*func_tbl[])(cPlayer*) = { set00, set10, set20, set30, set40 };

    func_tbl[pl->r_no_3](pl);
    pl->setLaserSight(1, 0);
    PlWepLockCtrl(pl);
    if (joyKamae() == 0) {
        if (pl->stat.check(cPlayer::F_CROUCH)) {
            pl->setRno(0, 0x11, 0, 0);
        } else {
            wepDown(pl);
        }
        return;
    }
    if (joyFireTrg()) {
        if (pl->Wep->m_pWep->bulletNum()) {
            // bolts loaded but none on the bow (the last shot's reload was cut): put one on first
            if (pl->Wep->m_pWep->etcflag.check(cObjWep::ETC_ADABOW_NOARROW)) {
                pl->Wep->m_Flag |= 1;
                goReload(pl, 0);
            } else {
                pl->setRno(0, 6, 2, 0);
            }
            return;
        }
        if (pl->Wep->m_pWep->reloadable()) {
            pl->Wep->m_Flag |= 1;
            goReload(pl, 0);
            return;
        }
        bowSe(pl, 2);
    } else if (joyFireOn() && pl->Wep->m_pWep->bulletNum()) {
        pl->setRno(0, 6, 2, 0);
        return;
    }
    if (pl->keyReload() && pl->Wep->m_pWep->reloadable()) {
        goReload(pl, 1);
    }
}

static void fire00(cPlayer* pl)
{
    PlArc* arc = pG->pWep;
    f32 pitch;

    pl->Wep->m_pWep->trigger();
    if (pl->Wep->m_pWep->bulletNum()) {
        mot3.set(pl, PL_ARC_PTR(arc, 0x22), PL_ARC_PTR(arc, 0x23), PL_ARC_PTR(arc, 0x24), 0, 0, 0, 4, 0);
    } else {
        mot3.set(pl, PL_ARC_PTR(arc, 0x1D), PL_ARC_PTR(arc, 0x1F), PL_ARC_PTR(arc, 0x21), 0, 0, 0, 4, 0);
        pl->Wep->m_pWep->etcflag.on(cObjWep::ETC_ADABOW_NOARROW);
    }
    mot3.move(m3r);
    MotionMove(pl, 0);
    pl->m_Work5 = 1;
    pl->m_Work4 = 1;
    bowMode(pl, 2);
    pitch = m3r;
    PlWepLockRand(pl, 2, &pitch, &pl->m_Fwork0);
    m3r = pitch;
    pl->r_no_3 = 1;
}

// The shot; with bolts left Ada puts the next one on the bow.
static void fire10(cPlayer* pl)
{
    int endFrame = 25;

    if (pl->Wep->m_pWep->bulletNum()) {
        endFrame = 65;
        if (MotionCheckCrossFrame(&pl->Motion, 22.0f)) {
            handAllow(pl, 1);
        } else if (MotionCheckCrossFrame(&pl->Motion, 32.0f)) {
            handAllow(pl, 0);
            bowSe(pl, 0x15);
        } else if (MotionCheckCrossFrame(&pl->Motion, 50.0f)) {
            bowSe(pl, 0x16);
        } else if (MotionCheckCrossFrame(&pl->Motion, 55.0f)) {
            bowSe(pl, 0x17);
        } else if (MotionCheckCrossFrame(&pl->Motion, 71.0f)) {
            bowSe(pl, 9);
        }
    }
    PlWepLockCtrl(pl);
    if (pl->motionMove()) {
        pl->setRno(0, 6, 1, 0);
    } else if (pl->Motion.Seq_frame >= (f32) endFrame && joyKamae() == 0) {
        pl->setRno(0, 6, 3, 0xD);
    }
}

static void r2_fire(cPlayer* pl)
{
    static void (*func_tbl[])(cPlayer*) = { fire00, fire10 };

    func_tbl[pl->r_no_3](pl);
}

static void wepDown(cPlayer* pl)
{
    bowMode(pl, 3);
    if (dmMotCk()) {
        pl->motionSet(WEP_ARC_PTR(0x1B), 15, pl->r_no_3, 1, 0);
        pl->setRno(0, 0, 2, 0);
    } else {
        pl->r_no_3 = 1;
        pl->m_Hokan = 0xF;
        pl->r_no_0 = 0;
        pl->r_no_1 = 0;
        pl->r_no_2 = 0;
        pl->m_Frame = 0;
    }
    pl->motionMove();
}

static void r2_reload(cPlayer* pl)
{
    switch (pl->r_no_3) {
    case 0:
        MotionSetCore(pl, &pl->Motion, WEP_ARC_PTR(0x25), 0, 3, 1, 0);
        pl->motionMove();
        pl->r_no_3 = 1;
        bowMode(pl, 4);
        break;
    case 1: {
        int end;

        if (MotionCheckCrossFrame(&pl->Motion, 9.0f)) {
            handAllow(pl, 1);
        } else if (MotionCheckCrossFrame(&pl->Motion, 19.0f)) {
            handAllow(pl, 0);
            pl->Wep->m_pWep->etcflag.off(cObjWep::ETC_ADABOW_NOARROW);
            bowSe(pl, 0x15);
        } else if (MotionCheckCrossFrame(&pl->Motion, 37.0f)) {
            bowSe(pl, 0x16);
        } else if (MotionCheckCrossFrame(&pl->Motion, 42.0f)) {
            bowSe(pl, 0x17);
        } else if (MotionCheckCrossFrame(&pl->Motion, 58.0f)) {
            bowSe(pl, 9);
        }
        end = pl->Motion.Mot_frame >= PlReloadEndTbl[pG->weapon_no][pG->weapon_lv_reload];
        if (end && joyKamae() == 0) {
            if (pl->stat.check(cPlayer::F_CROUCH)) {
                pl->setRno(0, 0x11, 0, 0);
            } else {
                wepDown(pl);
                pl->r_no_3 = 1;
            }
        } else if (m3r < -0.1f || m3r > 0.1f) {
            if (end) {
                pl->r_no_3 = 2;
            }
        } else if (pl->Motion.Seq_frame >= (f32) (pl->Motion.Seq_frame_num - 1)) {
            pl->setRno(0, 6, 1, 0);
        }
        pl->motionMove();
        break;
    }
    case 2: {
        PlArc* arc = pG->pWep;

        mot3.set(pl, PL_ARC_PTR(arc, 0x1C), PL_ARC_PTR(arc, 0x1E), PL_ARC_PTR(arc, 0x20), 0, 9, 0, 4, 0);
        pl->m_Work0 = 0;
        pl->r_no_3 = 3;
    }
    case 3:
        pl->m_Work0++;
        if ((int) pl->m_Work0 > 8) {
            pl->setRno(0, 6, 1, 0);
        }
        mot3.move(m3r);
        pl->motionMove();
        break;
    }
}

void PlAdaBowMove(cPlayer* pl)
{
    static void (*func_tbl[])(cPlayer*) = { r2_ready, r2_set, r2_fire, wepDown, r2_reload };

    func_tbl[pl->r_no_2](pl);
}
