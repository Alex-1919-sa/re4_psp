// game/esp.cpp: the effect sprite (cEsp) pool. The game loop runs every live effect through EspMove,
// and trans.cpp sorts them into the ordering tables through EspTrans.

#include "atari.h"
#include "light.h"
#include "global.h"
#include "main_mem.h"
#include "eprintf.h"
#include "math_sub.h"
#include "esp.h"
#include "espgen.h"

// number of live effects per owner id (debug display)
u16 esp_num_list[EFF_MAX];
EspTransFunc EspTransTbl[0xFF];
EspCreateFunc EspCreateTbl[0xFF];

void EspDummyTrans(cEsp* esp);
void EspFuncTblInit();
int ESP_IsActive(cEsp* esp);
int EspMove();
f32 EspGetCameraPan();
f32 EspGetCameraPan2();
int EspTrans();
int EspDispInfo();
int EspArrayAlloc(u32 n);
int EspArrayFree();
int EspArrayPush(u32 n);
int EspArrayPop();

// Default EspTransTbl entry: an effect whose id has no registered trans function is reported and
// released.
void EspDummyTrans(cEsp* pEsp)
{
    pLog->err(0, 0, "ESP_TRANS : ESP_ID[%x] invalid.", pEsp->m_Id);
    PushEsp(pEsp);
}

// Resets both per-id tables (0xFF ids) to "unregistered"; called once from the effect system init
// (eff_sys.cpp) before the esp units register themselves.
void EspFuncTblInit()
{
    int i;

    for (i = 0; i < 0xFF; i++) {
        EspTransTbl[i] = EspDummyTrans;
        EspCreateTbl[i] = NULL;
    }
}

// Registers the factory and draw function for effect id `id` (each esp??.cpp calls this at init).
void EspFuncTblSet(int id, EspCreateFunc create, EspTransFunc trans)
{
    EspCreateTbl[id] = create;
    EspTransTbl[id] = trans;
}

// 1 when `esp` is in use and should move/draw this frame. Under Status_flg[1] 0x10000000
// (event pause) only effects with Core_flg bit0 count, and an effect attached to a model only
// when that model carries be_flag 0x800 (moves during events, see emMove).
int ESP_IsActive(cEsp* pEsp)
{
    if (!(pEsp->m_Be_flg & 1)) {
        return 0;
    }
    if (StaFlagChk(pG, STA_SUSPEND)) {
        if (!(pEsp->info.Core_flg & 1)) {
            return 0;
        }
        if (pEsp->parent != pEffParentWorld) {
            cModel* m = pEsp->m_pMod;
            if (m != NULL) {
                int off = !(m->be_flag & 0x800);
                if (off) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

// Dead-stripped by the original link (nothing calls it).
int cEsp::IsActive()
{
    return m_Be_flg & 1;
}

// Allocates an effect of id `id`: runs its registered create (operator new picks a free slot),
// marks it live (m_Be_flg bit0), stores the id and bumps ActiveEspNum. Returns 1 on success;
// on a bad id or a full pool *out is the dummy esp (pDmyEsp) and 0 is returned.
// PSP port (2026-11-19): sorted index list of the live slots, so EspDelete (est.cpp, called per enemy per frame) does
// not touch every 0x150-byte slot of the pool. Kept by PullEsp / PushEsp; rebuilt when the pool pointer or size
// changes. Entries are re-checked for the live bit, so a stale entry is harmless.
#define ESP_LIVE_MAX 2048
static u16 s_esp_live[ESP_LIVE_MAX];
static int s_esp_nlive = -1;
static u8* s_esp_live_arr;
static u32 s_esp_live_n;
static int esp_live_ok(cEspSystem* sys)
{
    if (sys->nEsp > ESP_LIVE_MAX || sys->EspArray == NULL) {
        return 0;
    }
    if (s_esp_nlive < 0 || s_esp_live_arr != sys->EspArray || s_esp_live_n != sys->nEsp) {
        s_esp_nlive = 0;
        s_esp_live_arr = sys->EspArray;
        s_esp_live_n = sys->nEsp;
        for (u32 i = 0; i < sys->nEsp; i++) {
            if (((cEsp*) (sys->EspArray + i * 0x150))->m_Be_flg & 1) {
                s_esp_live[s_esp_nlive++] = (u16) i;
            }
        }
    }
    return 1;
}
static int esp_live_find(u32 idx)   // first position whose index >= idx
{
    int lo = 0, hi = s_esp_nlive;
    while (lo < hi) {
        int mid = (lo + hi) >> 1;
        if (s_esp_live[mid] < idx) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}
static void esp_live_set(cEsp* esp, int live)
{
    cEspSystem* sys = g_pEspSys;
    if (s_esp_nlive < 0 || s_esp_live_arr != sys->EspArray || (u8*) esp < sys->EspArray) {
        return;
    }
    u32 idx = (u32) ((u8*) esp - sys->EspArray) / 0x150;
    if (idx >= s_esp_live_n) {
        return;
    }
    int k = esp_live_find(idx);
    int there = k < s_esp_nlive && s_esp_live[k] == idx;
    if (live && !there) {
        for (int j = s_esp_nlive++; j > k; j--) {
            s_esp_live[j] = s_esp_live[j - 1];
        }
        s_esp_live[k] = (u16) idx;
    } else if (!live && there) {
        s_esp_nlive--;
        for (int j = k; j < s_esp_nlive; j++) {
            s_esp_live[j] = s_esp_live[j + 1];
        }
    }
}
// Calls fn on every live slot in ascending slot order, like a full scan. fn may push the slot and create new ones
// (Destruct): the walk continues after the current slot. Returns 0 when the list is not usable (caller scans).
int EspLiveEach(int (*fn)(cEsp*, void*), void* arg)
{
    cEspSystem* sys = g_pEspSys;
    if (!esp_live_ok(sys)) {
        return 0;
    }
    int k = 0;
    while (k < s_esp_nlive) {
        u32 idx = s_esp_live[k];
        fn((cEsp*) (sys->EspArray + idx * 0x150), arg);
        while (k < s_esp_nlive && s_esp_live[k] <= idx) {
            k++;
        }
    }
    return 1;
}

// The next live slot index >= *i (1), or 0 at the end; without the list (live 0) every slot up to nEsp.
// EspMove / EspTrans walk the pool with it: same ascending order as the full scan, and slots created during the
// walk at a higher index are still visited (the scan touched every 0x150-byte slot twice a frame: ~0.7 ms).
extern "C" u32 re4_r2off;
static inline int esp_next_slot(cEspSystem* sys, int live, u32* i)
{
    if (!live) {
        return *i < sys->nEsp;
    }
    // PSP port (2026-11-21, docs/profile.md P4): the walk is ascending, so the last position is the usual answer;
    // the binary search only when the list changed under it
    static int s_k;
    int k = s_k;
    if (!(k < s_esp_nlive && s_esp_live[k] >= *i && (k == 0 || s_esp_live[k - 1] < *i))) {
        k = esp_live_find(*i);
    }
    s_k = k;
    if (k >= s_esp_nlive) {
        return 0;
    }
    *i = s_esp_live[k];
    if (!(re4_r2off & 0x400)) {
        s_k = k + 1;   // 2026-11-27: the caller asks for *i + 1 next, which is at k + 1 (was k: a search per slot)
    }
    return 1;
}

int PullEsp(cEsp** ppEsp, int id)
{
    cEspSystem* sys = g_pEspSys;
    EspCreateFunc create = EspCreateTbl[id];
    cEsp* esp;
    int ret = 0;

    if (create == NULL) {
        pLog->err(0, 0, "ESP : EspID[%x] is invalid.", id);
        *ppEsp = sys->pDmyEsp;
        return 0;
    }
    esp = create();
    *ppEsp = esp;
    if (esp != sys->pDmyEsp) {
        esp->m_Be_flg |= 1;
        esp_live_set(esp, 1);
        ret = 1;
        sys->ActiveEspNum++;
        (*ppEsp)->m_Id = id;
    } else {
        pLog->warn(6, 0, "ESP : ESP work full!!");
    }
    return ret;
}

// Pool slot search from the last hit, stealing a live Tool_flg 0x40000 (low-priority) slot when none
// is free. Loop 3 is a real `for` loop for cse_around_loop, with a `do { ... } while (0)` wrapper that
// stops loop.c from moving the found block. Loops 1, 2 and 4 stay goto loops to avoid strength reduction.
void* cEsp::operator new(unsigned int size)
{
    static u32 old_hit = 0;
    cEspSystem* sys = g_pEspSys;
    u32 i;
    cEsp* esp;
    cEsp* ret;
    u32 start;
    u32 ofs;

    if (old_hit >= sys->nEsp) {
        old_hit = 0;
    }
    i = old_hit;
    start = i;
    ret = sys->pDmyEsp;
    if (i < sys->nEsp) {
        ofs = i * 0x150;
loop1:
        esp = (cEsp*) (sys->EspArray + ofs);
        if (!(esp->m_Be_flg & 1)) {
            goto found;
        }
        i++;
        ofs += 0x150;
        if (i < sys->nEsp) {
            goto loop1;
        }
    }
    i = 0;
    if (i < start) {
        ofs = 0;
loop2:
        esp = (cEsp*) (sys->EspArray + ofs);
        if (!(esp->m_Be_flg & 1)) {
            goto found;
        }
        i++;
        ofs += 0x150;
        if (i < start) {
            goto loop2;
        }
    }
    if (ret == sys->pDmyEsp) {
        for (i = start; i < sys->nEsp; i++) {
            esp = (cEsp*) (sys->EspArray + i * 0x150);
            if ((esp->m_Be_flg & 1) && (esp->m_Tool_flg & 0x40000)) {
                do { // keeps loop.c from moving this block out of the loop (see above)
                    PushEsp(esp);
                    goto found;
                } while (0);
            }
        }
        i = 0;
        if (i < start) {
            ofs = 0;
loop4:
            esp = (cEsp*) (sys->EspArray + ofs);
            if ((esp->m_Be_flg & 1) && (esp->m_Tool_flg & 0x40000)) {
found:
                memclr_asm(esp, 0x150);
                old_hit = i + 1;
                return esp;
            }
            i++;
            ofs += 0x150;
            if (i < start) {
                goto loop4;
            }
        }
    }
    return ret;
}

u32 tubo_amb = 0;

// Releases a live effect: clears m_Be_flg bits 0-1, decrements ActiveEspNum and runs Destruct().
// Pushing a slot that is not live only warns.
void PushEsp(cEsp* pEsp)
{
    if (pEsp->m_Be_flg & 1) {
        pEsp->m_Be_flg &= ~3;
        esp_live_set(pEsp, 0);
        g_pEspSys->ActiveEspNum--;
        pEsp->Destruct();
    } else {
        pLog->warn(0, 0, "PushEsp() : No alive work is pushed.");
    }
}

// Per-frame update of all effects (game loop, after EspgenMove). Drops effects whose attached model
// died or was re-used (be_flag / serial mismatch); during the pause (Status_flg[1] bit1) only
// Core_flg 0x8000 effects move. Prints the live count (debug page 0xE also lists per-owner counts).
int EspMove()
{
    cEspSystem* sys = g_pEspSys;
    cEsp* esp;
    u32 cnt;
    u32 i;
    int pause;
    int color;
    int y;

    for (i = 0; i < EFF_MAX; i++) {
        esp_num_list[i] = 0;
    }
    pause = 0;
    if (StaFlagChk(pG, STA_ITEM_GET)) {
        pause = 1;
    }
    cnt = 0;
    int live = esp_live_ok(sys);   // PSP port: the live-slot list (esp_next_slot)
    for (i = 0; esp_next_slot(sys, live, &i); i++) {
        esp = (cEsp*) (sys->EspArray + i * 0x150);
        if (!ESP_IsActive(esp)) {
            continue;
        }
        if (esp->parent != pEffParentWorld) {
            cModel* m = esp->m_pMod;
            if (m != NULL) {
                if (!m->isAlive() || m->guid != esp->m_Guid_pMod) {
                    PushEsp(esp);
                    continue;
                }
            }
        }
        if (pause) {
            if (!(esp->info.Core_flg & 0x8000)) {
                continue;
            }
        }
        esp->move();
        if (esp->m_Be_flg & 1) {
            cnt++;
            if (pG->debug_mode == 0xE) {
                esp_num_list[esp->info.owner]++;
            }
        }
    }
    color = 0;
    if ((f32) cnt > (f32) sys->nEsp * 0.7f) {
        color = 0x16;
    }
    if ((f32) cnt > (f32) sys->nEsp * 0.9f) {
        color = 2;
    }
    if (DbgFlagChk(pG, DBG_EFF_NUM_DISP)) {
        eprintf(0x1B0, 0xC8, color, 0, "%d/%d", sys->ActiveEspNum, cnt);
    } else {
        eprintf(0x1D8, 0xC8, color, 0xE, "%d", cnt);
    }
    if (!DbgFlagChk(pG, DBG_TEST_MODE) && pG->debug_mode == 0xE) {
        eprintf(0x20, 0x60, 0, 0xE, "TOTAL:%d", cnt);
        // y counts printed rows; `0x70 + y * 0x10` is a strength-reduced giv whose `li 0x70` init
        // is emitted by loop.c after the hoisted `lis`/`addi`s (a plain `y = 0x70; y += 0x10`
        // schedules the li before the call).
        y = 0;
        for (i = 0; i < EFF_MAX; i++) {
            if (esp_num_list[i] != 0) {
                eprintf(0x20, 0x70 + y * 0x10, 0, 0xE, "%s:%d", owner_name_tbl[i], esp_num_list[i]);
                y++;
            }
        }
    }
    return 1;
}

// Camera yaw in degrees as computed by the last EspTrans (used by the sprite transforms).
f32 EspGetCameraPan()
{
    return g_pEspSys->CameraPan;
}

// Camera pitch in degrees as computed by the last EspTrans.
f32 EspGetCameraPan2()
{
    return g_pEspSys->CameraPan2;
}

// Draw registration, called once per frame from trans.cpp. Queues every active effect's trans
// function into the ordering tables by Parts_no, Tool_flg and Core_flg. Tool_flg 0x100 hides an
// effect in the scope / binocular view, and 0x200 hides it outside that view.
int EspTrans()
{
    cEspSystem* sys = g_pEspSys;
    Vec dir;
    Vec wpos;
    Vec* wp;
    cEsp* esp;
    EspTransFunc trans;
    CAMERA* cam;
    u32 i;
    u16 prio;
    int ot;
    f32 zlimit;

    if (sys == NULL) {
        return 0;
    }
    LightMgr.setEsp(&sys->EspLightEnv, 8);
    cam = &pG->Camera;
    dir.x = cam->param.Target.x - cam->param.Campos.x;
    dir.y = cam->param.Target.y - cam->param.Campos.y;
    dir.z = cam->param.Target.z - cam->param.Campos.z;
    if (dir.x == 0.0f && dir.y == 0.0f && dir.z == 0.0f) {
        dir.y = 1.0f;
    }
#line 584 "D:/Bio4/Prog/esp.cpp"
    VECNormalize(&dir, &dir);
    if (dir.x == 0.0f && dir.z == 0.0f) {
        sys->CameraPan = 0.0f;
    } else {
        sys->CameraPan = atan2f(dir.x, dir.z) * 57.295776f;
    }
    if (dir.y == 0.0f) {
        sys->CameraPan2 = 0.0f;
    } else {
        sys->CameraPan2 = -atan2f(dir.y, SQRTF(dir.x * dir.x + dir.z * dir.z)) * 57.295776f;
    }
    int live = esp_live_ok(sys);   // PSP port: the live-slot list (esp_next_slot)
    for (i = 0; esp_next_slot(sys, live, &i); i++) {
        esp = (cEsp*) (sys->EspArray + i * 0x150);
        if (!ESP_IsActive(esp)) {
            continue;
        }
        // PSP port (2026-11-28): m_Release_time (same line as m_pMod) before the model's be_flag (a model-line miss)
        if (esp->m_pMod != NULL && esp->m_Release_time == 0xFF && !(esp->m_pMod->be_flag & 2)) {
            continue;
        }
        trans = EspTransTbl[esp->m_Id];
        if (trans == NULL) {
            continue;
        }
        if (esp->info.Core_flg & 0x400) {
            if (StaFlagChk(pG, STA_THERMO_GRAPH)) {
                continue;
            }
        }
        if (StaFlagChk(pG, STA_LOOK_THROUGH)) {
            if (esp->m_Tool_flg & 0x100) {
                continue;
            }
        } else {
            if (esp->m_Tool_flg & 0x200) {
                continue;
            }
        }
        prio = 0x10;
        if (trans == EspCommonTrans && esp->m_Shimmer_type == 0 && !(esp->m_Tool_flg & 0x6000)) {
            prio = 8;
        }
        if (StaFlagChk(pG, STA_ITEM_GET)) {
            if (!(esp->info.Core_flg & 0x8000)) {
                continue;
            }
            AddOtDirect(0x14, esp, (void (*)()) trans, 0, prio, NULL, 0.0f);
            continue;
        }
        if (esp->m_Tool_flg & 0x10000) {
            StaFlagOn(pG, STA_TEX_RENDER);
            ot = 0;
            if (!(esp->info.Core_flg & 8)) {
                if (esp->info.Core_flg & 0x10) {
                    ot = 1;
                } else if (esp->info.Core_flg & 0x20) {
                    ot = 2;
                } else if (esp->info.Core_flg & 0x40) {
                    ot = 3;
                } else if (esp->info.Core_flg & 0x80) {
                    ot = 4;
                } else if (esp->info.Core_flg & 0x100) {
                    ot = 5;
                } else if (esp->info.Core_flg & 0x200) {
                    ot = 6;
                } else if (!DbgFlagChk(pG, DBG_TEST_MODE)) {
                    pLog->err(6, 0, "ESP : FLG_TEX_RENDER but no set tex_no");
                }
            }
            if ((u8) (esp->m_Parts_no + 8) <= 5) {
                switch (esp->m_Parts_no) {
                case ESP_PARTS_SCREEN:
                    AddOtDirect(ot, esp, (void (*)()) trans, 3, prio, NULL, 0.0f);
                    break;
                case ESP_PARTS_SCREEN_AFTER1:
                    AddOtDirect(ot, esp, (void (*)()) trans, 2, prio, NULL, 0.0f);
                    break;
                case ESP_PARTS_SCREEN_AFTER2:
                    AddOtDirect(ot, esp, (void (*)()) trans, 1, prio, NULL, 0.0f);
                    break;
                case ESP_PARTS_SCREEN_PRE1:
                    AddOtDirect(ot, esp, (void (*)()) trans, 5, prio, NULL, 0.0f);
                    break;
                case ESP_PARTS_SCREEN_PRE2:
                    AddOtDirect(ot, esp, (void (*)()) trans, 4, prio, NULL, 0.0f);
                    break;
                case ESP_PARTS_SCREEN_FIRST:
                    AddOtDirect(ot, esp, (void (*)()) trans, 6, prio, NULL, 0.0f);
                    break;
                default:
                    pLog->err(0, 0, "ESP : FLG_TEX_RENDER but no screen");
                    break;
                }
            } else {
                pLog->err(0, 0, "ESP : FLG_TEX_RENDER but no screen");
            }
            continue;
        }
        if (esp->m_Tool_flg & 0x1000) {
            if ((u8) (esp->m_Parts_no + 8) <= 5) {
                AddOtDirect(0x12, esp, (void (*)()) trans, 8, prio, NULL, 0.0f);
            } else {
                AddOtDirect(0x12, esp, (void (*)()) trans, 9, prio, NULL, 0.0f);
            }
            continue;
        }
        if (esp->m_Flg & 8) {
            AddOtDirect(0x12, esp, (void (*)()) trans, 6, prio, NULL, 0.0f);
            continue;
        }
        if (esp->m_Tool_flg & 0x400000) {
            if ((esp->m_Tool_flg & 0xC00) == 0xC00) {
                AddOtDirect(0xB, esp, (void (*)()) trans, 3, prio, NULL, 0.0f);
            } else {
                AddOtDirect(0x10, esp, (void (*)()) trans, 4, prio, NULL, 0.0f);
            }
            continue;
        }
        if (esp->m_Tool_flg & 0x400) {
            if (esp->m_Tool_flg & 0x800) {
                AddOtDirect(0x10, esp, (void (*)()) trans, 3, prio, NULL, 0.0f);
            } else {
                AddOtDirect(0x10, esp, (void (*)()) trans, 2, prio, NULL, 0.0f);
            }
            continue;
        }
        if (esp->m_Tool_flg & 0x800) {
            AddOtDirect(0x10, esp, (void (*)()) trans, 0, prio, NULL, 0.0f);
            continue;
        }
        if ((u8) (esp->m_Parts_no + 8) <= 5) {
            switch (esp->m_Parts_no) {
            case 0xFD:
                AddOtDirect(0x12, esp, (void (*)()) trans, 3, prio, NULL, 0.0f);
                break;
            case 0xFC:
                AddOtDirect(0x12, esp, (void (*)()) trans, 2, prio, NULL, 0.0f);
                break;
            case 0xFB:
                AddOtDirect(0x12, esp, (void (*)()) trans, 1, prio, NULL, 0.0f);
                break;
            case 0xFA:
                AddOtDirect(0x12, esp, (void (*)()) trans, 5, prio, NULL, 0.0f);
                break;
            case 0xF9:
                AddOtDirect(0x12, esp, (void (*)()) trans, 4, prio, NULL, 0.0f);
                break;
            case 0xF8:
                AddOtDirect(0x12, esp, (void (*)()) trans, 6, prio, NULL, 0.0f);
                break;
            }
            continue;
        }
        if (esp->parent != pEffParentWorld) {
            PSMTXMultVec(esp->parent->mat, &esp->m_Pos, &wpos);
        } else {
            wp = &wpos;
            *wp = esp->m_Pos;
        }
        wp = &wpos;
        zlimit = 0.0f;
        if (esp->m_Radius == zlimit) {
            AddOtWorldPos(esp, (void (*)(void*)) trans, wp, prio, 200.0f);
        } else {
            if ((esp->m_Flg & 2) == 0 && (esp->m_Tool_flg & 1) == 0) {
                zlimit = 200.0f;
            }
            AddOtWorldPosRadius(esp, (void (*)(void*)) trans, wp, esp->m_Radius, prio, zlimit);
        }
    }
    return 1;
}

// Debug page 12 "EP" row: current / peak / total esp slot usage.
int EspDispInfo()
{
    static u32 max = 0;
    cEspSystem* sys = g_pEspSys;
    u8* p = sys->EspArray;
    u32 cnt;
    u32 i;

    if (p == NULL) {
        return 0;
    }
    cnt = 0;
    for (i = 0; i < sys->nEsp; i++) {
        if (((cEsp*) (p + i * 0x150))->m_Be_flg & 1) {
            cnt++;
        }
    }
    eprintf(0x1A0, 0x38, 0, 0xC, "%3d/%3d/%4d", cnt, max, sys->nEsp);
    if (cnt > max) {
        max = cnt;
    }
    return 1;
}

u32 esp_dmy_amb = 0;

// Allocates the esp pool with `n` slots (game.cpp room start, count from the cons table); frees
// the previous pool first. Returns 1 on success.
int EspArrayAlloc(u32 workNum)
{
    cEspSystem* sys = g_pEspSys;
    u32 size;
    u8* p;

    EspArrayFree();
    if (workNum == 0) {
        return 0;
    }
    size = workNum * 0x150;
#line 879 "D:/Bio4/Prog/esp.cpp"
    p = (u8*) MEM_ALLOC(size, 1, 0xD);
    sys->EspArray = p;
    if (p == NULL) {
        return 0;
    }
    sys->nEsp = workNum;
    memclr_asm(p, size);
    return 1;
}

// Frees the esp pool. Returns 0 when there was none.
int EspArrayFree()
{
    cEspSystem* sys = g_pEspSys;

    if (sys->EspArray == NULL) {
        return 0;
    }
    Mem_free(sys->EspArray);
    sys->EspArray = NULL;
    return 1;
}

// Debug tools: swaps in a Debug_alloc'd pool of `n` slots, saving the game pool. 0 if one is
// already pushed.
int EspArrayPush(u32 esp_num)
{
    cEspSystem* sys = g_pEspSys;

    if (sys->pEspBufSave != NULL) {
        return 0;
    }
    sys->pEspBufSave = sys->EspArray;
    sys->EspArray = (u8*) Debug_alloc(esp_num * 0x150, 1);
    sys->nEspBack = sys->nEsp;
    sys->nEsp = esp_num;
    return 1;
}

// Debug tools: restores the pool saved by EspArrayPush. 0 if none was pushed.
int EspArrayPop()
{
    cEspSystem* sys = g_pEspSys;

    if (sys->pEspBufSave == NULL) {
        return 0;
    }
    Debug_free(sys->EspArray);
    sys->EspArray = sys->pEspBufSave;
    sys->pEspBufSave = NULL;
    sys->nEsp = sys->nEspBack;
    return 1;
}

// Releases every live effect in the pool (room change, est.cpp).
void EspArrayClear()
{
    cEspSystem* sys = g_pEspSys;
    cEsp* esp;
    u32 i;

    for (i = 0; i < sys->nEsp; i++) {
        esp = (cEsp*) (sys->EspArray + i * 0x150);
        if (esp->m_Be_flg & 1) {
            PushEsp(esp);
        }
    }
}

// The dummy esp that PullEsp hands out when it fails; callers compare against it.
cEsp* EspGetDmyPtr()
{
    return g_pEspSys->pDmyEsp;
}

// Queues `func(esp)` in the after-render OT (0x16) so an effect can read the depth buffer (the
// HideCheck occlusion tests of esp09/esp0e/esp45). Skipped while the generator loop pre-runs.
void EspAddOtAfterRender(cEsp* esp, void (*func)(cEsp*))
{
    if (EspGenGetMoveLoop() == 0) {
        AddOtDirect(0x16, esp, (void (*)()) func, 0, 0x20, NULL, 0.0f);
    }
}
