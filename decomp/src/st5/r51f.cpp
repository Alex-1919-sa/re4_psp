#include "types.h"
#include "main_mem.h"
#include "main.h"
#include "st_room.h"
#include "global.h"
#include "room_data.h"
#include "game.h"
#include "sce.h"
#include "sce_sys.h"
#include "event.h"
#include "fade.h"
#include "id_sys.h"
#include "cockpit.h"
#include "datactrl.h"
#include "dvd.h"
#include "option.h"
#include "snd.h"
#include "sofdec.h"
#include "sscrn.h"
#include "eye_of_ada.h"
#include "st5_sub.h"
#include <string.h>
#include <stdio.h>
extern "C" int re4_mov_started(void);   // port/glue/mov.c

// Room 5-1F (PS2 only): the empty room behind two entries of the title's EXTRAS list, the movie browser and Ada's report.
// From the PS2 module st5_0.rel (0x37028 .. 0x386D8) and MovieBrowserExec of the main program; the static names are ours.
// Left out: the "new" marks of the list and their save, the reading of all the events of an entry at once (EvtReadExec
// reads each: they are 150 KB at most).

#define DATA_PTR(d, ofs) ((void*) (*(u32*) ((u8*) (d) + (ofs)) + (u32) (d)))
#define UNIT(no) IdSys.unitPtr(no, IDC_EVENT)

struct MovieEntry {
    const char* evt;   // the events, one after the other
    u16 bgm;           // room whose music the entry takes
    u8 flag;           // EvtReadFlag of the last event
};

static const MovieEntry movieTbl[] = {
    { "r120s99", 0x120, 0 },
    { "r120s00 r120s01 r100s40", 0x120, 0 },
    { "r100s03", 0x100, 0 },
    { "r100s20", 0x100, 0 },
    { "r100s30", 0x100, 0 },
    { "r101s21", 0x101, 0 },
    { "r101s30", 0x101, 0 },
    { "r106s00", 0x106, 0 },
    { "r104s00 r104s01", 0x104, 0 },
    { "r104s20", 0x104, 0 },
    { "r105s00", 0x105, 16 },
    { "r105s10", 0x105, 0 },
    { "r10bs00", 0x10B, 0 },
    { "r10bs10", 0x10B, 0 },
    { "r10bs20 r10bs22", 0x10B, 16 },
    { "r11bs00", 0x11B, 0 },
    { "r119s00", 0x119, 0 },
    { "r119s10", 0x119, 0 },
    { "r117s00", 0x117, 0 },
    { "r117s10", 0x117, 0 },
    { "r11cs00", 0x11C, 0 },
    { "r11cs10", 0x11C, 16 },
    { "r11fs00 r11fs02", 0x11F, 0 },
    { "r200s00", 0x200, 16 },
    { "r203s00", 0x203, 0 },
    { "r201s00", 0x201, 0 },
    { "r204s00", 0x204, 16 },
    { "r209s00", 0x209, 0 },
    { "r20bs00", 0x20B, 0 },
    { "r206s00", 0x206, 0 },
    { "r206s10", 0x206, 0 },
    { "r206s20", 0x206, 0 },
    { "r212s00", 0x212, 0 },
    { "r213s00", 0x213, 0 },
    { "r214s00", 0x214, 0 },
    { "r215s00 r215s01", 0x215, 0 },
    { "r221s00", 0x221, 0 },
    { "r22bs00", 0x22B, 0 },
    { "r227s00 r227s01", 0x227, 0 },
    { "r228s00 r228s01 r228s02", 0x228, 0 },
    { "r22as00", 0x22A, 16 },
    { "r300s00", 0x300, 0 },
    { "r304s00", 0x304, 0 },
    { "r30as10", 0x30A, 0 },
    { "r30cs00", 0x30C, 0 },
    { "r30bs00", 0x30B, 0 },
    { "r310s00", 0x310, 0 },
    { "r316s00", 0x316, 0 },
    { "r30as00", 0x30A, 0 },
    { "r317s00 r317s07 r317s09 r317s11 r317s01 r317s03 r317s13 r317s05", 0x317, 0 },
    { "r31bs00", 0x31B, 0 },
    { "r31cs00", 0x31C, 0 },
    { "r31cs02", 0x31C, 0 },
    { "r31cs01", 0x31C, 0 },
    { "r320s00 r320s01", 0x320, 0 },
    { "r321s00", 0x321, 0 },
    { "r325s00", 0x325, 0 },
    { "r329s00", 0x329, 0 },
    { "r330s00", 0x330, 0 },
    { "r331s00", 0x331, 0 },
    { "r332s00", 0x332, 0 },
    { "r332s20", 0x332, 0 },
    { "r332s41 r332s30", 0x332, 0 },
    { "r331s10", 0x331, 0 },
    { "r333s00", 0x333, 0 },
    { "r333s10", 0x333, 0 },
    { "r333s20", 0x333, 0 },
    { "r500s10 r500s03", 0x500, 0 },
    { "r503s00", 0x503, 0 },
    { "r506s00", 0x506, 0 },
    { "r507s00", 0x507, 0 },
    { "r506s10", 0x506, 0 },
    { "r506s11 r508s00 r508s01", 0x506, 0 },
    { "r509s00", 0x509, 0 },
    { "r50es00 r50es01", 0x50E, 0 },
    { "r510s00", 0x510, 0 },
    { "r50cs00 r206s00 r50cs01", 0x50C, 0 },
    { "r30as00 r511s00", 0x30A, 0 },
    { "r517s01 r317s05", 0x517, 0 },
    { "r518s00", 0x518, 0 },
    { "r325s00", 0x325, 0 },
    { "r51cs00", 0x51C, 0 },
    { "r51cs10", 0x51C, 0 },
    { "r329s00", 0x329, 0 },
    { "r51ds00 r51es00", 0x51D, 0 },
    { "r51es10", 0x51E, 0 },
    { "r51es20", 0x51E, 0 },
};

// The seven rows on the left: five stages of Leon's game, Separate Ways, back.
enum { CAT_ADA = 5, CAT_BACK = 6, THUMB = 9 };
static const u8 catFirst[7] = { 0, 15, 24, 32, 41, 67, 87 };
static const u8 catNum[7] = { 15, 9, 8, 9, 26, 20, 0 };
static const u8 catRows[7] = { 5, 3, 3, 3, 9, 7, 0 };
static const u8 catLast[7] = { 0, 0, 2, 0, 2, 2, 0 };   // entries of the last row, 0 = three

class MovieBrowser {
    void* m_addr;
    int m_step;
    int m_cat;
    int m_no;    // entry of movieTbl
    int m_col;
    int m_row;
    int m_top;   // first row shown

    void init();
    void category(int help);
    void cursor(int on);
    void thumbs(int on, int hilite, int load);
    void moveCategory();
    void moveList();

public:
    void read();
    void room_init();
    int move();
    void quit();
};

static void unitDisp(int no, int on)
{
    ID_UNIT* u = UNIT(no);

    if (on) {
        u->be_flag |= 8;
    } else {
        u->be_flag &= ~8;
    }
}

// The way in (1) or out (0) of the whole screen.
static void frameAnim(int in)
{
    ID_UNIT* a = UNIT(0);
    ID_UNIT* b = UNIT(1);

    if (in) {
        a->rev_flag &= 0xF0;
        b->rev_flag &= 0xF0;
        SndCall(0, 27, 0, 0, 0, 0);
    } else {
        a->rev_flag |= 0xF;
        b->rev_flag |= 0xF;
    }
}

static int frameAnimEnd()
{
    return (UNIT(0)->anima_state & 1) && (UNIT(1)->anima_state & 1);
}

static void thumbsRestart()
{
    int i;

    for (i = 0; i < THUMB; i++) {
        ID_UNIT* u = UNIT(26 + i);

        IdSys.setTime(u, 0);
        u->rev_flag &= 0xF0;
    }
}

void MovieBrowser::read()
{
    static char name[] = "SS/___/id51f.dat";
    int req;

    setLangExt3(name + 3);
    req = DvdReadN(name, 0, 0, 0, 0, 5, __FILE__, __LINE__);
    Dvd.ReadCheck(req, 0, 0, &m_addr);
}

void MovieBrowser::room_init()
{
    m_step = 0;
    m_cat = 0;
    m_no = 0;
    m_col = 0;
    m_row = 0;
    m_top = 0;
    init();
}

void MovieBrowser::init()
{
    int i;

    IdTexRoomInit();
    IdSys.roomInit();
    IdTexDataLoad(DATA_PTR(m_addr, 0x10), TEX_OWNER_ID_TITLE);
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(m_addr, 0x14), 0xFF, IDC_EVENT, 0xD, 6, 0);
    for (i = 0; i < THUMB; i++) {
        UNIT(26 + i)->rev_flag |= 0xF;
    }
    thumbs(0, 0, 1);
    for (i = 0; i < 7; i++) {
        unitDisp(41 + i, 0);   // only their textures are used
    }
    frameAnim(1);
}

void MovieBrowser::quit()
{
    IdSys.roomInit();
}

// The rows: the chosen one in the colour of unit 18, the others in that of 19; `help`: its frame too.
void MovieBrowser::category(int help)
{
    static const u8 name[7] = { 12, 13, 14, 15, 16, 17, 5 };
    static const u8 mark[6] = { 20, 21, 22, 23, 24, 25 };
    static const u8 frame[7] = { 35, 36, 37, 38, 39, 40, 6 };
    int i;

    unitDisp(name[CAT_ADA], ExtFlagChk(pSys, EXT_GET_TOMPSON) != 0);
    for (i = 0; i < 7; i++) {
        memcpy(UNIT(name[i])->col0, UNIT(m_cat == i ? 18 : 19)->col0, 4);
    }
    for (i = 0; i < 7; i++) {
        unitDisp(frame[i], help && m_cat == i);
    }
    for (i = 0; i < 6; i++) {
        unitDisp(mark[i], m_cat == i);
    }
}

void MovieBrowser::cursor(int on)
{
    if (on) {
        UNIT(7)->pos0 = UNIT(26 + (m_row - m_top) * 3 + m_col)->pos0;
    }
    unitDisp(7, on);
}

// The nine pictures. on: the cursor is among them; hilite: animate the chosen one; load: other pictures.
void MovieBrowser::thumbs(int on, int hilite, int load)
{
    ID_UNIT* tex = UNIT(41 + m_cat);
    ID_UNIT* none = UNIT(47);
    int sel = (m_row - m_top) * 3 + m_col;
    int i;

    for (i = 0; i < THUMB; i++) {
        ID_UNIT* u = UNIT(26 + i);

        if (hilite) {
            if (i == sel && on && m_no < catFirst[m_cat] + catNum[m_cat]) {
                IdSys.setTime(u, 0);
                u->rev_flag &= 0xF0;
            } else {
                u->rev_flag |= 0xF;
            }
        }
        u->tex_flag |= 2;
        if (load) {
            int no = m_top * 3 + i;

            if (no < catNum[m_cat]) {
                u->texNo = no;
                u->texId = tex->texId;
            } else {
                u->texNo = 0;
                u->texId = none->texId;
            }
        }
    }
    if (load) {   // the scroll bar
        ID_UNIT* bar = UNIT(2);
        ID_UNIT* top = UNIT(3);
        ID_UNIT* end = UNIT(4);

        if (catRows[m_cat] >= 4) {
            f32 len = top->pos0.y - end->pos0.y;

            bar->size_H = 3.0f / catRows[m_cat] * len;
            bar->pos0.y = top->pos0.y - (f32) m_top / catRows[m_cat] * len;
            bar->be_flag |= 8;
        } else {
            bar->be_flag &= ~8;
        }
    }
}

void MovieBrowser::moveCategory()
{
    int enter = 0;
    int load = 0;
    int old = m_cat;

    if (Key.trg & KEY_B) {
        if (m_cat != CAT_BACK) {
            m_cat = CAT_BACK;
            SndCall(0, 6, 0, 0, 0, 0);
        } else {
            m_step = 8;
            SndCall(0, 57, 0, 0, 0, 0);
        }
    } else if ((Key.trg & KEY_A) || (Key.rep & KEY_RIGHT)) {
        if (m_cat != CAT_BACK) {
            m_step = 1;
            enter = 1;
            SndCall(0, 6, 0, 0, 0, 0);
        } else if (Key.trg & KEY_A) {
            m_step = 8;
            SndCall(0, 57, 0, 0, 0, 0);
        }
    } else if (Key.rep & (KEY_UP | KEY_DOWN)) {
        int d = (Key.rep & KEY_DOWN) ? 1 : -1;

        m_cat += d;
        if (m_cat == CAT_ADA && !ExtFlagChk(pSys, EXT_GET_TOMPSON)) {
            m_cat += d;
        }
        m_cat = m_cat < 0 ? 0 : m_cat > CAT_BACK ? CAT_BACK : m_cat;
        if (m_cat != old) {
            m_col = 0;
            m_row = 0;
            m_top = 0;
            load = m_cat != CAT_BACK;
            SndCall(0, 10, 0, 0, 0, 0);
        }
    }
    if (m_cat != CAT_BACK) {
        m_no = catFirst[m_cat] + m_row * 3 + m_col;
    }
    category(1);
    cursor(enter);
    thumbs(enter, enter, load);
}

void MovieBrowser::moveList()
{
    int on = 1;
    int hilite = 0;
    int rows = catRows[m_cat];
    int old = m_no;
    int max;

    if ((Key.trg & KEY_B) || ((Key.rep & KEY_LEFT) && m_col == 0 && !(Key.trg & KEY_A))) {
        m_step = 0;
        on = 0;
        hilite = 1;
        SndCall(0, 10, 0, 0, 0, 0);
    } else if (Key.trg & KEY_A) {
        if (m_no < catFirst[m_cat] + catNum[m_cat]) {
            frameAnim(0);
            m_step = 2;
            SndCall(0, 8, 0, 0, 0, 0);
        }
    } else {
        if (Key.rep & KEY_LEFT) {
            m_col--;
        } else if (Key.rep & KEY_RIGHT) {
            m_col++;
        } else if (Key.rep & KEY_DOWN) {
            m_row++;
        } else if (Key.rep & KEY_UP) {
            m_row--;
        }
        m_row = m_row < 0 ? 0 : m_row > rows - 1 ? rows - 1 : m_row;
        max = m_row == rows - 1 && catLast[m_cat] ? catLast[m_cat] - 1 : 2;
        m_col = m_col < 0 ? 0 : m_col > max ? max : m_col;
        if (m_row > m_top + 2) {
            m_top = m_row - 2;
            thumbsRestart();
        } else if (m_row < m_top) {
            m_top = m_row;
            thumbsRestart();
        }
    }
    m_no = catFirst[m_cat] + m_row * 3 + m_col;
    if (m_no != old) {
        hilite = 1;
        SndCall(0, 6, 0, 0, 0, 0);
    }
    category(0);
    cursor(on);
    thumbs(on, hilite, 1);
}

// ---------------------------------------------------------------- the events (PS2 MovieBrowserExec, evt callbacks)

static void evt_r10bs10(Event* e, u32)
{
    if (e->GetFuncType() == 1 && e->GetNowCut() == 6 && e->GetNowFrame() == 10) {
        SndStrReq(0, 4, 0x80000003, 0, 0, 0.0f);
    }
}

static void evt_r317s00(Event* e, u32)
{
    if (e->GetFuncType() == 1 && e->GetNowCut() == 3 && e->GetNowFrame() == 1) {
        SndStrReq(0, 71, 0x80000003, 0, 0, 0.0f);
    }
}

static void evt_r317s03(Event* e, u32)
{
    if (e->GetFuncType() == 1 && e->GetNowCut() == 5 && e->GetNowFrame() == 1) {
        SndStrReq(0, 72, 0x80000003, 0, 0, 0.0f);
    }
}

static void evt_r209s00(Event* e, u32)
{
    if (e->GetFuncType() == 0) {
        SndBgmTblSet2(0x209, 1);
    }
}

static void evt_r320s00(Event* e, u32)
{
    if (e->GetFuncType() == 1 && e->GetNowCut() == 7 && e->GetNowFrame() == 120) {
        FadeSetW(2, e->GetMaxFrame() - 120, 0, 0);
    }
}

static void evt_r320s01(Event* e, u32)
{
    if (e->GetFuncType() == 1 && e->GetNowCut() == 0 && e->GetNowFrame() == 0) {
        FadeSetW(0x80000002, 30, 0, 0);
    } else if (e->GetFuncType() == 2) {
        FadeSetW(2, 0, 0, 0);
    }
}

static void movieExec(int no)
{
    const MovieEntry* m = &movieTbl[no];
    const char* p = m->evt;

    OSReport("movie browser: %d %s\n", no, m->evt);
    StaFlagOn(pG, STA_56);
    SceEventStart(1);
    StaFlagOff(pG, STA_EVENT_CANCEL);
    EvtMgr.SetFunc("evt_r10bs10_func", (void*) evt_r10bs10);
    EvtMgr.SetFunc("evt_r317s00_func", (void*) evt_r317s00);
    EvtMgr.SetFunc("evt_r317s03_func", (void*) evt_r317s03);
    EvtMgr.SetFunc("evt_r209s00_func", (void*) evt_r209s00);
    EvtMgr.SetFunc("evt_r320s00_func", (void*) evt_r320s00);
    EvtMgr.SetFunc("evt_r320s01_func", (void*) evt_r320s01);
    SndBgmTblSet2(m->bgm, 0);
    while (*p && !StaFlagChk(pG, STA_EVENT_CANCEL)) {
        char name[32];

        sprintf(name, "event/evd/%.7s.evd", p);
        p += 7;
        if (*p) {
            p++;
        }
        EvtMgr.EvtReadExec(name, 0, (*p ? 0 : m->flag) | EvtReadFlagSceEventStartTrue);
    }
    if (StaFlagChk(pG, STA_EVENT_CANCEL)) {
        SndAllStop();
    } else {
        SndAllFadeOut();
    }
    DC.deleteAll();
    StaFlagOff(pG, STA_EVENT_CANCEL);
    SndBgmTblSet(0x51F, 0);
    SceEventEnd(0);
    StaFlagOff(pG, STA_56);
}

// 0 when the reader leaves.
int MovieBrowser::move()
{
    switch (m_step) {
    case 0:
        moveCategory();
        break;
    case 1:
        moveList();
        break;
    case 2:
    case 8:
        if (m_step == 8 && !(UNIT(0)->rev_flag & 0xF)) {
            frameAnim(0);
        }
        if (frameAnimEnd()) {
            FadeSetW(0, 5, 0, 0);
            m_step++;
        }
        break;
    case 3:
        if (!(Fade[0].flags & 1)) {
            quit();
            m_step++;
        }
        break;
    case 4:
        movieExec(m_no);
        m_step++;
        // fall through
    case 5:
        if (Sofdec.IsActive()) {
            if (re4_mov_started()) {
                FadeKill(0);   // the black of step 2 stays until the first picture (it was removed before: a grey screen)
            }
            break;
        }
        FadeKill(FADE_NO_ROOM);
        m_step++;
        // fall through
    case 6:
        FadeSetW(0x80000000, 5, 0, 0);
        init();
        category(0);
        cursor(1);
        thumbs(1, 1, 1);
        m_step++;
        break;
    case 7:
        if (!(Fade[0].flags & 1)) {
            FadeKill(0);
            m_step = 1;
        }
        break;
    case 9:
        if (!(Fade[0].flags & 1)) {
            quit();
            return 0;
        }
        break;
    }
    return 1;
}

// ---------------------------------------------------------------- the room

static MovieBrowser* browser;
static AdasReport* report;

static void r51f_task()
{
    static const u8 stop[5] = { SPF_PL, SPF_EM, SPF_SUBCHAR, SPF_OBJ, SPF_ESP };
    u32 stopBak = pG->Stop_flg;
    u32 dispBak = pG->Disp_flg;
    int i;

    for (i = 0; i < 5; i++) {
        pG->Stop_flg |= 0x80000000 >> stop[i];
    }
    pG->Disp_flg |= 0xFE000000;   // DPF_EM .. DPF_SHADOW
    for (;;) {
        SubScreenWait(5);
        if (browser && browser->move() == 0) {
            break;
        }
        if (report && report->move() == 0) {
            break;
        }
        SceSleep(1);
    }
    IdSys.roomInit();
    FadeSetW(0, 0, 0, 0);
    pG->Stop_flg = stopBak;
    pG->Disp_flg = dispBak;
    SysFlagOn(pG, SYS_SOFT_RESET);
    SceExit();
}

void R51fInit()
{
    browser = 0;
    report = 0;
    if (SysFlagChk(pG, SYS_MOVIE_BROWSER)) {
        browser = new MovieBrowser;
        browser->read();
        browser->room_init();
    } else if (SysFlagChk(pG, SYS_ADA_REPORT)) {
        report = new AdasReport;
        report->read();
        report->room_init(0);
    }
    EXEC(r51f_task, 0);
}

void R51fMain() {}
