#include "atari.h"
#include "light.h"
#include "dmg.h"
#include "st5_obj.h"
#include "st5_sub.h"
#include "obj15.h"
#include "emhit.h"
#include "em10.h"
#include "em_set.h"
#include "atari_init.h"
#include "arc/core.h"
#include "scroll.h"
#include "sce.h"
#include "sce_at.h"
#include "sce_sys.h"
#include "room_data.h"
#include "act_btn.h"
#include "cam_ctrl.h"
#include "esp.h"
#include "est.h"
#include "motion.h"
#include "pad.h"
#include "main.h"
#include "pl_wep.h"
#include "snd.h"
#include "player.h"
#include "rnd.h"
#include "global.h"
#include "math_sub.h"
#include "db_log.h"
#include "wep_mod.h"

// Separate Ways, room 5-13: the gun Ada takes the place of (PS2 cObjBattery, Id 67) and the four gondolas on the
// wire (PS2 cObjGon, Id 64). On the PS2 both are in the main program.

#define DEG(x) ((x) * 3.1415927f / 180.0f)
#define SHOT_WAIT 3      // frames between two shots of the gatling
#define BARREL_Y 1500.0f
#define BARREL_Z 1000.0f
#define RANGE 50000.0f

static f32 stickRate;       // digital pad: 0 .. 7
static f32 yawSpd, pitchSpd;

// ---- cObjBattery --------------------------------------------------------------------------------------------------

static void setHits(cObjBattery* o, int on)
{
    BatteryWork* w = BATTERY_WK(o);
    int i;

    for (i = 0; i < 3; i++) {
        if (w->hit[i]) {
            if (on) {
                w->hit[i]->hitInfo.flag |= 1;
            } else {
                w->hit[i]->hitInfo.flag &= ~1;
            }
        }
    }
}

void cObjBattery::yarareOnOff(int on)
{
    setHits(this, on);
}

cObjBattery* SetObjBattery(void* bin, void* tpl, Vec* pos, Vec* ang, int no)
{
    static const Vec lofs = { 0.0f, 0.0f, 0.0f };
    static const Vec lsize = { 3000.0f, 3000.0f, 3000.0f };
    static const f32 box[3][5] = {   // x, z, width, depth
        { 500.0f, 750.0f, 600.0f, 100.0f },
        { -500.0f, 750.0f, 600.0f, 100.0f },
        { 0.0f, -300.0f, 1500.0f, 1000.0f },
    };
    cObjBattery* o;
    BatteryWork* w;
    Vec zero = { 0.0f, 0.0f, 0.0f };
    int i;

    st5ObjInit();
    o = (cObjBattery*) ObjMgr.create(cObjMgr::ID_PL_BATTERY);
    if (o == 0) {
        return 0;
    }
    w = BATTERY_WK(o);
    memset(w, 0, sizeof(*w));
    w->no = no;
    if (o->modelInit(bin, tpl) == 0) {
        ObjMgr.destroy(o);
        return 0;
    }
    o->LightInfo.init2(0, 1, &lofs, &lsize, 4);
    o->atari.init(0.0f, 1000.0f, 0.0f, 600.0f, 600.0f, 600.0f, 1000.0f, 0, 0x2000, 10);
    o->atari.setPriority(3);
    o->atari.offSca();
    o->pos = pos ? *pos : zero;
    o->ang = ang ? *ang : zero;
    for (i = 0; i < 3; i++) {
        w->hit[i] = SetEmHit(CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &zero, &zero, 1);
        if (w->hit[i]) {
            w->hit[i]->setParent(o, 0, 0);
            YarareInitCube(w->hit[i], box[i][0], -900.0f, box[i][1], box[i][2], 2100.0f, box[i][3], 1, 1);
        }
    }
    setHits(o, 0);
    o->r_no_0 = 1;
    o->r_no_1 = 0;
    o->r_no_2 = 0;
    o->r_no_3 = 0;
    return o;
}

static void useInit(cObjBattery* o, int mot)
{
    BatteryWork* w = BATTERY_WK(o);

    MotionSetCore(o, &o->Motion, RARC(mot), 0, 0, 4, 0);
    memset(&w->yaw, 0, sizeof(Vec));
    memset(&w->pitch, 0, sizeof(Vec));
    o->r_no_2++;
}

static void fireButton()
{
    ActBtn.set(ACT_FIRE, 5, 0, 0, ACTCTR_ENFORCE_EXEC, DISP_STICK_A, ACT_FUNC_NORMAL, 0);
    SpfFlagOff(pG, SPF_ACTBTN);
}

// No 0, the gatling gun: r_no_2 0 start, 1 at rest, 2 firing, 3 slowing down, 4 stop.
static void useGatling(cObjBattery* o)
{
    BatteryWork* w = BATTERY_WK(o);

    w->firing = 0;
    if (o->r_no_2 != 0 && o->r_no_2 != 2) {
        if (Key.trg & 0x80000000ULL) {
            MotionSetCore(o, &o->Motion, RARC(57), 0, 0, 4, 0);
            SndCall(6, 16, &o->pos, 0, 0, 0);
            o->r_no_2 = 2;
        }
        fireButton();
    }
    switch (o->r_no_2) {
    case 0:
        useInit(o, 55);
        break;
    case 2:
        if (Key.on & 0x80000000ULL) {
            w->hold = SHOT_WAIT + 2;
        }
        if (w->hold) {
            w->hold--;
            w->firing = 1;
        } else {
            MotionSetCore(o, &o->Motion, RARC(56), 0, 0, 4, 0);
            w->wait = 15;
            o->r_no_2++;
        }
        break;
    case 3:
        if (w->wait) {
            w->wait--;
        } else {
            MotionSetCore(o, &o->Motion, RARC(58), 0, 0, 0, 0);
            SndCall(6, 17, &o->pos, 0, 0, 0);
            o->r_no_2++;
        }
        break;
    case 4:
        if (MotionGetState(o)) {
            MotionSetCore(o, &o->Motion, RARC(55), 0, 0, 4, 0);
            o->r_no_2 = 1;
        }
        break;
    }
    if (w->firing == 0) {
        w->cnt = 0;
        return;
    }
    if (w->cnt == 0) {
        w->shot = 1;
        EstSet(o, -1, 0, 0, EFF_ROOM, 10, 0, 0, o, 0);
    }
    w->cnt++;
    if (w->cnt == SHOT_WAIT) {
        w->cnt = 0;
    }
}

// No 1, the cannon: one shot per press.
static void useCannon(cObjBattery* o)
{
    BatteryWork* w = BATTERY_WK(o);

    w->firing = 0;
    switch (o->r_no_2) {
    case 0:
        useInit(o, 53);
    case 1:
        if (Key.trg & 0x80000000ULL) {
            MotionSetCore(o, &o->Motion, RARC(54), 0, 0, 0, 0);
            w->shot = 1;
            EstSet(o, -1, 0, 0, EFF_ROOM, 4, 0, 0, o, 0);
            o->r_no_2++;
        }
        fireButton();
        break;
    case 2:
        if (MotionGetState(o)) {
            MotionSetCore(o, &o->Motion, RARC(53), 0, 0, 4, 0);
            o->r_no_2 = 1;
        }
        break;
    }
}

// One axis of the sight: the stick / the pad bits speed it up, let go it slows down.
static void aimAxis(f32* spd, int stick, int plus, int minus, f32 rate, f32 accel, f32 max, f32 lo, f32 hi, f32* ang, int rev)
{
    f32 step = accel * rate;

    if (stick != 0 || plus || minus) {
        f32 d = rate * (f32) stick * -0.05f * 0.017453292f;

        if (plus) {
            d += step * stickRate / 7.0f;
        }
        if (minus) {
            d -= step * stickRate / 7.0f;
        }
        if (rev) {
            d = -d;
        }
        *spd += d;
        if (*spd < -max) {
            *spd = -max;
        }
        if (*spd > max) {
            *spd = max;
        }
    } else {
        if (*spd <= -step) {
            *spd += step;
        } else if (*spd < 0.0f) {
            *spd = 0.0f;
        }
        if (*spd >= step) {
            *spd -= step;
        } else if (*spd > 0.0f) {
            *spd = 0.0f;
        }
    }
    *ang += *spd;
    if (*ang < lo) {
        *ang = lo;
        *spd = 0.0f;
    }
    if (*ang > hi) {
        *ang = hi;
        *spd = 0.0f;
    }
}

static void aim(cObjBattery* o, int first)
{
    BatteryWork* w = BATTERY_WK(o);
    u32 b = Joy[0].on;
    f32 rate = w->no == 1 ? 0.016f : 0.02f;
    f32 max = w->no == 1 ? 0.02f : 0.03f;

    if (Joy[0].stickX || Joy[0].stickY || (b & 0xF)) {
        if (stickRate < 7.0f) {
            stickRate += 1.0f;
        }
    } else {
        stickRate = 0.0f;
    }
    if (first) {
        yawSpd = 0.0f;
        pitchSpd = 0.0f;
    }
    aimAxis(&yawSpd, Joy[0].stickX, b & 1, b & 2, rate, 0.0628319f, max, -1.5707964f, 1.5707964f, &w->yaw.y, 0);
    aimAxis(&pitchSpd, Joy[0].stickY, b & 4, b & 8, rate, 0.0628319f, max, -0.785398f, 0.523599f, &w->pitch.x,
            CfgFlagChk(pSys, CFG_AIM_REVERSE));
    o->getPartsPtr(0)->ang = w->yaw;
    o->getPartsPtr(1)->ang = w->pitch;
}

static void tracer(Vec* pos, Vec* dir)
{
    cEsp* esp;
    Vec d = *dir;

    if (EspEstSetSelect(EFF_ROOM, 12, 0, &esp, 0) == 0) {
        return;
    }
    esp->m_Pos = *pos;
    if (d.x != 0.0f || d.y != 0.0f || d.z != 0.0f) {
        PSVECNormalize(&d, &d);
    }
    PSVECScale(&d, &esp->m_Speed, 3000.0f);
    if (StaFlagChk(pG, STA_ESP_COMPULSION_NOSUSPEND)) {
        esp->info.Core_flg |= 1;
    }
}

static void shoot(cObjBattery* o)
{
    BatteryWork* w = BATTERY_WK(o);
    Vec from;
    Vec to;
    Vec cross;
    Vec norm = { 0.0f, 0.0f, 0.0f };
    Vec ang;
    Vec d;
    u32 attr;
    f32 water;

    SndCall(6, w->no == 1 ? 18 : 15, &o->pos, 0, 0, 0);
    if (w->no == 1) {   // through the middle of the picture
        from.x = 0.0f;
        from.y = 0.0f;
        from.z = -2.5f * BARREL_Y;
        to.x = 0.0f;
        to.y = 0.0f;
        to.z = -RANGE;
        PSMTXMultVec(pG->Camera.mat, &from, &from);
        PSMTXMultVec(pG->Camera.mat, &to, &to);
        PlWepHitCheck2(0, &from, &to, 13, 3, 6000.0f);
    } else {
        cParts* p = o->getPartsPtr(1);

        from.x = 0.0f;
        from.y = 0.0f;
        from.z = BARREL_Y;
        to.x = fRand1_1() * BARREL_Z;
        to.y = fRand1_1() * BARREL_Z;
        to.z = RANGE;
        PSMTXMultVec(p->mat, &from, &from);
        PSMTXMultVec(p->mat, &to, &to);
        PlWepHitCheck2(0, &from, &to, 15, 3, 6000.0f);
        PSVECSubtract(&to, &from, &d);
        tracer(&from, &d);
    }
    cross = to;
    EmAtkLineHitCk(&from, &to, &cross, &norm, &attr);
    if (w->no == 1) {
        ang.x = 0.0f;
        ang.y = 1.0f;
    } else {
        ang.x = -atan2f(norm.y, SQRTF(norm.x * norm.x + norm.z * norm.z));
        ang.y = atan2f(norm.x, norm.z);
    }
    ang.z = 0.0f;
    PSVECScale(&norm, &d, 30.0f);
    PSVECAdd(&cross, &d, &cross);
    if (w->no == 1) {
        EstSet(0, -1, &cross, &ang, EFF_ROOM, 5, 0, 0, 0, 0);
        SndCall(6, 5, &cross, 0, 0, 0);
    } else if (GetWaterHeight(&cross, &water) && cross.y <= water) {
        cross.y = water;
        EstSet(0, -1, &cross, 0, EFF_ROOM, 13, 0, 0, 0, 0);
    } else {
        EstSet(0, -1, &cross, &ang, EFF_ROOM, 11, 0, 0, 0, 0);
    }
}

void cObjBattery::move()
{
    BatteryWork* w = BATTERY_WK(this);
    int i;

    if (!isMove()) {
        return;
    }
    for (i = 0; i < 3; i++) {   // hit: the pad shakes
        if (w->hit[i]) {
            int wep = w->hit[i]->ckDmgWeapon();

            w->hit[i]->dmg.m_Flag = 0;
            w->hit[i]->dmg.m_Wep = 0;
            EMHIT_WK(w->hit[i])->Status = 0;
            if (wep == 18) {
                VibSet(10, 255, 0, 1);
            } else if (wep == 12) {
                VibSet(5, 32, 0, 1);
            }
        }
    }
    if (r_no_1 == 0) {
        int first = r_no_2 == 0;

        w->shot = 0;
        if (w->no == 1) {
            useCannon(this);
        } else {
            useGatling(this);
        }
        if (w->shot == 1) {
            shoot(this);
        }
        aim(this, first);
        MotionMove(this, 0);
        matUpdate();
    } else if (r_no_2 == 0) {
        setBreak();
        atari.off();
        r_no_2++;
    }
    atari.move();
}

void cObjBattery::setBreak()
{
    BatteryWork* w = BATTERY_WK(this);
    int i;

    for (i = 0; i < 3; i++) {
        if (w->hit[i]) {
            w->hit[i]->hp = 0;
            w->hit[i] = 0;
        }
    }
    setTrans(0);
}

MtxPtr cObjBattery::getBarrelMtx()
{
    return getPartsPtr(1)->mat;
}

// ---- cObjGon ------------------------------------------------------------------------------------------------------

cObjGon* SetObjGon(void* bin, void* tpl, Vec* pos, Vec* ang, int no)
{
    static const u8 satType[2][4] = { { 1, 2, 3, 4 }, { 5, 6, 7, 8 } };
    static const u8 eatType[4] = { 12, 11, 10, 13 };
    static const u8 area[4] = { 0x27, 0x28, 0x29, 0x2A };
    static const Vec lofs = { 0.0f, 0.0f, 0.0f };
    static const Vec lsize = { 3000.0f, 3000.0f, 3000.0f };
    cObjGon* o;
    GonWork* w;
    Vec zero = { 0.0f, 0.0f, 0.0f };

    st5ObjInit();
    o = (cObjGon*) ObjMgr.create(cObjMgr::ID_GON);
    if (o == 0) {
        return 0;
    }
    w = GON_WK(o);
    memset(w, 0, sizeof(*w));
    if (o->modelInit(bin, tpl) == 0) {
        ObjMgr.destroy(o);
        return 0;
    }
    o->LightInfo.init2(0, 1, &lofs, &lsize, 16);
    o->atari.off();
    o->pos = pos ? *pos : zero;
    o->ang = ang ? *ang : zero;
    o->matUpdate();
    w->sat[0] = SatMgr.create(RARC(5), 0, &zero, &zero, satType[0][no]);
    w->sat[1] = SatMgr.create(RARC(5), 0, &zero, &zero, satType[1][no]);
    w->eat = EatMgr.create(RARC(18), 0, &zero, &zero, eatType[no]);
    w->base = SetObjSmd(CORE_ARC(CORE_DUMMY_BIN), CORE_ARC(CORE_DUMMY_TPL), &zero, &zero, 16, 1);
    if (w->base) {
        SceAtSetParent(area[no], w->base, 0);
        w->base->setTrans(0);
    }
    w->no = no;
    o->r_no_0 = 0;
    o->r_no_1 = 0;
    o->r_no_2 = 0;
    o->r_no_3 = 0;
    return o;
}

// Standing on the floor at `c`: goes along by `d`.
static int ride(int no, cModel* m, Vec* c, Vec* d)
{
    Vec t;

    if (no == 3) {
        m->be_flag &= ~0x00100000;
    }
    if (m->pos.x < c->x - 1100.0f || m->pos.x > c->x + 1100.0f || m->pos.z < c->z - 1600.0f || m->pos.z > c->z + 1600.0f ||
        __builtin_fabsf(c->y - m->pos.y) > 1000.0f) {
        return 0;
    }
    PSVECAdd(&m->pos, d, &t);
    m->setPos(&t);
    m->be_flag |= 0x00100000;
    return 1;
}

void cObjGon::move()
{
    GonWork* w = GON_WK(this);
    Vec old = { 0.0f, 100.0f, 0.0f };
    Vec now = { 0.0f, 100.0f, 0.0f };
    Vec zero = { 0.0f, 0.0f, 0.0f };
    Vec d;
    int i;

    if (r_no_0 == 0) {
        MotionSetCore(this, &Motion, RARC(36), 0, 0, 4, (u16) (w->no * 250));
        if (w->run == 0) {
            MotionPause(this);
        }
        r_no_0 = 1;
        return;
    }
    PSMTXMultVec(getPartsPtr(1)->mat, &old, &old);
    MotionMove(this, 0);
    partsWorldCalc();
    PSMTXMultVec(getPartsPtr(1)->mat, &now, &now);
    PSVECSubtract(&now, &old, &d);
    if (!pPL->stat.check(cPlayer::F_FALLING) && ride(w->no, pPL, &old, &d) == 1) {
        CamCtrl.m_QuasiFPS.setPlayerLocation(pPL->mat, pPL->pFloor_norm);
        StaFlagOn(pG, STA_RIDE_GONDOLA);
    }
    for (i = 0; i < EmMgr.getArrayNum(); i++) {
        cEm* em = EmMgr.fastAt(i);

        if (em->isAlive() && IsGanado(em->id) && em->id != 24) {
            ride(w->no, em, &old, &d);
        }
    }
    for (i = 0; i < 2; i++) {
        if (w->sat[i]) {
            w->sat[i]->setCoord(&old, &zero);
        }
    }
    if (w->eat) {
        w->eat->setCoord(&old, &zero);
    }
    if (w->base) {
        w->base->setPos(&old);
    }
}

// ---- creation -----------------------------------------------------------------------------------------------------

static void batteryNew(cObj* o) { new (o) cObjBattery(); }
static void gonNew(cObj* o) { new (o) cObjGon(); }

void st5ObjInit()
{
    ObjInitFunc[cObjMgr::ID_GON] = gonNew;
    ObjInitFunc[cObjMgr::ID_PL_BATTERY] = batteryNew;
}
