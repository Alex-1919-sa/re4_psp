// game/eye_of_ada (PS2 only: D:/ps2/Bio4/Prog/eye_of_ada.cpp and option.cpp): the screens of Separate Ways between two chapters:
// the mission result, Ada's report and the mission start.
#include "types.h"
#include "global.h"
#include "id_sys.h"
#include "mes.h"
#include "main.h"
#include "main_sub.h"
#include "pad.h"
#include "snd.h"
#include "dvd.h"
#include "fade.h"
#include "cockpit.h"
#include "sscrn.h"
#include "sce.h"
#include "sofdec.h"
#include "texture.h"
#include "main_mem.h"
#include "option.h"
#include "eye_of_ada.h"

#define DATA_PTR(d, ofs) ((void*) (*(u32*) ((u8*) (d) + (ofs)) + (u32) (d)))
#define IDC_REPORT IDC_EVENT

void num(int val, int n, int mode, int base, u8 type, int reverse);

static int rate(u32 hit, u32 shot)
{
    return shot ? (int) ((f32) hit * 100.0f / (f32) shot + 0.5f) : 0;
}

static void vis(u8 mark, int on)
{
    ID_UNIT* u = IdSys.unitPtr(mark, IDC_REPORT);

    if (on) {
        u->be_flag |= 8;
    } else {
        u->be_flag &= ~8;
    }
}

static void adaRead(char* name, void** data)
{
    int req;

    setLangExt3(name + 3);
    req = DvdReadN(name, 0, 0, 0, 0, 5, __FILE__, __LINE__);
    Dvd.ReadCheck(req, 0, 0, data);
}

// ---------------------------------------------------------------- mission result

void IDAdaMissionEnd::init(void* d)
{
    _addr = d;
    IdTexRelease(TEX_OWNER_ID_COCKPIT);
    IdSys.roomInit();
    IdTexDataLoad(DATA_PTR(d, 0x10), TEX_OWNER_ID_TITLE);
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(d, 0x14), 0xFF, IDC_TITLE, 0xD, 6, 0);
}

// The chapter's and the game's hit rate, kills and continues.
void IDAdaMissionEnd::move()
{
    ID_UNIT* u;

    num(rate(pG->c_hit_cnt, pG->c_shot_cnt), 4, 1, 1, IDC_TITLE, 0);
    u = IdSys.unitPtr(0, IDC_TITLE);
    u->tex_flag |= 2;
    u->texNo = 10;
    num(rate(pG->g_hit_cnt, pG->g_shot_cnt), 4, 1, 0x11, IDC_TITLE, 0);
    u = IdSys.unitPtr(0x10, IDC_TITLE);
    u->tex_flag |= 2;
    u->texNo = 10;
    num(pG->c_kill_cnt, 4, 1, 0x21, IDC_TITLE, 0);
    num(pG->g_kill_cnt, 4, 1, 0x31, IDC_TITLE, 0);
    num(pG->c_continue_cnt < 999 ? pG->c_continue_cnt : 999, 4, 1, 0x41, IDC_TITLE, 0);
    num(pG->g_continue_cnt < 999 ? pG->g_continue_cnt : 999, 4, 1, 0x51, IDC_TITLE, 0);
}

// The counters run in at once.
void IDAdaMissionEnd::skip(int time)
{
    IdSys.setTime(0, time);
}

void IDAdaMissionEnd::quit()
{
    Cckpt.roomInit();
    Cckpt.move();
}

// ---------------------------------------------------------------- the last result

void IDAdaResult::init(void* d)
{
    _addr = d;
    IdTexRelease(TEX_OWNER_ID_COCKPIT);
    IdSys.roomInit();
    IdTexDataLoad(DATA_PTR(d, 0x10), TEX_OWNER_ID_TITLE);
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(d, 0x14), 0xFF, IDC_TITLE, 0xD, 6, 0);
    _cnt = 0;
}

int IDAdaResult::move()
{
    ID_UNIT* u;
    u32 h;
    u32 m;
    u32 s;

    num(rate(pG->g_hit_cnt, pG->g_shot_cnt), 4, 1, 1, IDC_TITLE, 0);
    u = IdSys.unitPtr(0, IDC_TITLE);
    u->tex_flag |= 2;
    u->texNo = 10;
    num(pG->g_kill_cnt, 4, 1, 0x21, IDC_TITLE, 0);
    num(pG->g_continue_cnt < 999 ? pG->g_continue_cnt : 999, 4, 1, 0x31, IDC_TITLE, 0);
    SecToTime(pG->play_time, &h, &m, &s);
    num(h, 2, 0, 21, IDC_TITLE, 0);
    num(m, 2, 0, 19, IDC_TITLE, 0);
    num(s, 2, 0, 17, IDC_TITLE, 0);
    _cnt++;
    if (_cnt > 255) {
        _cnt = 255;
        return 1;
    }
    if (Key.trg & 0x10000) {
        _cnt = 255;
    }
    return 0;
}

void IDAdaResult::quit()
{
    Cckpt.roomInit();
    Cckpt.move();
}

void IDAdaResult::omake_init(void* d)
{
    _addr = d;
    IdTexRelease(TEX_OWNER_ID_COCKPIT);
    IdSys.roomInit();
    IdTexRelease(TEX_OWNER_ID_TITLE);
    IdTexDataLoad(DATA_PTR(d, 0x10), TEX_OWNER_ID_TITLE);
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(d, 0x18), 0xFF, IDC_TITLE, 0xD, 6, 0);
    _cnt = 0;
}

int IDAdaResult::omake_move()
{
    _cnt++;
    if (_cnt > 300) {
        _cnt = 300;
        return 1;
    }
    if (Key.trg & 0xC0010000) {
        _cnt = 300;
    }
    return 0;
}

// ---------------------------------------------------------------- Ada's report

enum { REP_LIST = 0, REP_MOVIE = 1, REP_TEXT = 2, REP_OUT = 3 };
#define REP_MAX 5
#define REP_PAGES 5   // of every report, every language
#define REP_LAST (SystemSave.__ssd_padding0[0])   // PS2 SystemSave + 0xD: the last report that can be read

void AdasReport::read()
{
    static char name[] = "SS/___/ada_rep.dat";

    adaRead(name, &m_addr);
}

// mode 0: from the title's list; 1: after a mission, the new report at once (its movie, then the text).
void AdasReport::room_init(int mode)
{
    m_step = mode == 1 ? REP_MOVIE : REP_LIST;
    m_sub = mode == 1 ? 0 : 4;
    m_no = 0;
    m_first = 1;
    m_wait = 0;
    init();
}

void AdasReport::init()
{
    IdTexRoomInit();
    IdSys.roomInit();
    IdTexDataLoad(DATA_PTR(m_addr, 0x18), TEX_OWNER_ID_TITLE);
}

void AdasReport::setReportNo(int no)
{
    m_no = no;
    if (REP_LAST < no) {
        REP_LAST = no;
    }
    ExtFlagOn(pSys, EXT_0f);   // the title offers it from now on
}

void AdasReport::quit()
{
    IdSys.roomInit();
}

void AdasReport::dump()
{
    quit();
    Mem_free(m_addr);
}

void AdasReport::page(int ofs)
{
    init();
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(m_addr, ofs), 0xFF, IDC_REPORT, 0xD, 6, 0);
}

// 0 while the screen is up.
int AdasReport::move()
{
    switch (m_step) {
    case REP_LIST:
        switch (list()) {
        case 1:
            m_step = REP_MOVIE;
            m_sub = 0;
            break;
        case 2:
            FadeSetW(0, 10, 0, 0);
            m_step = REP_OUT;
            m_sub = 0;
            break;
        }
        break;
    case REP_MOVIE:
        if (movie()) {
            m_step = REP_TEXT;
            m_sub = 0;
        }
        break;
    case REP_TEXT:
        if (text()) {
            m_step = REP_LIST;
            m_sub = 0;
        }
        break;
    case REP_OUT:
        if (!(Fade[0].flags & 1)) {
            return 0;
        }
        break;
    }
    return 1;
}

// The names (1..5; 6 = back) that can be chosen, the cursor (0) on the current one.
void AdasReport::cursor(int restart)
{
    int i;

    for (i = 0; i < REP_MAX + 1; i++) {
        vis(i + 1, i == REP_MAX || i <= REP_LAST);
        if (i == m_no) {
            ID_UNIT* c = IdSys.unitPtr(0, IDC_REPORT);

            c->pos0 = IdSys.unitPtr(i + 1, IDC_REPORT)->pos0;
            if (restart) {
                IdSys.setTime(c, 0);
            }
        }
    }
}

// 1: a report was chosen, 2: leave.
int AdasReport::list()
{
    int old;

    switch (m_sub) {
    case 0:
        if (Fade[0].flags & 1) {
            break;
        }
        FadeSetW(0x80000000, 10, 0, 0);
        m_sub = m_first ? 4 : 1;
        break;
    case 1:
        page(0x1C);
        if (!m_first) {
            for (int i = 249; i <= 252; i++) {
                IdSys.setTime(IdSys.unitPtr(i, IDC_REPORT), 45);
            }
        } else {
            SndCall(0, 27, 0, 0, 0, 0);
        }
        m_first = 0;
        vis(7, 0);
        cursor(1);
        m_sub++;
        break;
    case 2:
        old = m_no;
        if (Key.trg & KEY_B) {
            if (m_no != REP_MAX) {
                m_no = REP_MAX;
            } else {
                m_sub = 3;
                m_leave = 1;
                SndCall(0, 3, 0, 0, 0, 0);
                break;
            }
        } else if (Key.trg & KEY_A) {
            m_sub = 3;
            if (m_no == REP_MAX) {
                m_leave = 1;
                SndCall(0, 3, 0, 0, 0, 0);
            } else {
                m_leave = 0;
                SndCall(0, 4, 0, 0, 0, 0);
                m_wait = 0;
                IdSys.unitPtr(7, IDC_REPORT)->be_flag |= 8;
                IdSys.setTime(IdSys.unitPtr(7, IDC_REPORT), 0);
            }
            break;
        } else if (Key.rep & KEY_UP) {
            if (m_no == REP_MAX) {
                m_no = REP_LAST;
            } else if (m_no > 0) {
                m_no--;
            }
        } else if (Key.rep & KEY_DOWN) {
            if (m_no == REP_LAST) {
                m_no = REP_MAX;
            } else if (m_no < REP_MAX) {
                m_no++;
            }
        }
        cursor(old != m_no);
        if (old != m_no) {
            SndCall(0, 6, 0, 0, 0, 0);
        }
        break;
    case 3:
        return m_leave ? 2 : 1;
    case 4:
        page(0x28);
        SndCall(0, 2, 0, 0, 0, 0);
        m_wait = 0;
        m_sub++;
        // fall through
    case 5:
        if (++m_wait >= 30) {
            m_sub = 1;
        }
        break;
    }
    return 0;
}

// 1 at the end of the report's movie.
int AdasReport::movie()
{
    // PS2 MovieBrowserEventTbl entries 87..91 (events that only play these)
    static const char* const name[REP_MAX] = {
        "movie/r503s10.sfd", "movie/r509s10.sfd", "movie/r50cs10.sfd", "movie/r517s10.sfd", "movie/r51es30.sfd",
    };

    switch (m_sub) {
    case 0:
        if (m_first) {
            if (!(Fade[0].flags & 1)) {
                FadeSetW(0x80000000, 10, 0, 0);
                m_sub = 6;
            }
        } else if (++m_wait >= 17) {
            m_sub++;
        }
        break;
    case 1:
        page(0x20);
        m_wait = 0;
        m_sub++;
        break;
    case 2:
        if (++m_wait >= 4) {
            m_sub++;
        }
        break;
    case 3:
        vis(0, 0);
        Sofdec.Initialize(name[m_no], 0);
        m_sub++;
        break;
    case 4:
        if (!Sofdec.IsActive()) {
            FadeKill(FADE_NO_ROOM);
            return 1;
        }
        break;
    case 6:
        page(0x28);
        m_wait = 0;
        SndCall(0, 2, 0, 0, 0, 0);
        m_sub++;
        // fall through
    case 7:
        if (++m_wait >= 30) {
            m_sub++;
        }
        break;
    case 8:
        page(0x1C);
        for (int i = 248; i <= 252; i++) {
            vis(i, 0);
        }
        m_first = 0;
        m_wait = 0;
        m_sub = 0;
        break;
    }
    return 0;
}

// The page number of `max` and the arrows.
void AdasReport::pageNo(int no)
{
    ID_UNIT* u;

    vis(0x10, 0);
    vis(0x13, 0);
    u = IdSys.unitPtr(0x11, IDC_REPORT);
    u->tex_flag |= 2;
    u->texNo = no + 1;
    u = IdSys.unitPtr(0x12, IDC_REPORT);
    u->tex_flag |= 2;
    u->texNo = REP_PAGES;
    vis(1, no != 0);
    vis(2, no != REP_PAGES - 1);
    vis(3, no == REP_PAGES - 1);
}

// 1 when the reader leaves.
int AdasReport::text()
{
    int old;
    ID_UNIT* u;

    switch (m_sub) {
    case 0:
        FadeSetW(0x80000000, 10, 0, 0);
        m_sub++;
        // fall through
    case 1:
        page(0x24);
        u = IdSys.unitPtr(254, IDC_REPORT);
        m_px = (int) ((u->pos0.x + 320.0f) * 0.8f);
        m_py = (int) ((240.0f - u->pos0.y) * 0.8f);
        if (pSys->language == 0) {
            cMes.setupFont(28, 28, (u8*) DATA_PTR(m_addr, 0x10), 3);
        }
        MesData.registData(2, (u8*) DATA_PTR(m_addr, 0x14));
        cMes.setLayout(1, LAYOUT_FILE);
        m_page = -1;
        m_sub++;
        // fall through
    case 2:
        if (Key.trg & KEY_B) {
            cMes.Delete(1);
            m_sub++;
            break;
        }
        old = m_page;
        if ((Key.trg & KEY_A) || ((Key.trg & KEY_RIGHT) && m_page != REP_PAGES - 1)) {
            m_page++;
        } else if (Key.trg & KEY_LEFT) {
            m_page--;
        }
        if (m_page < 0) {
            m_page = 0;
        } else if (m_page >= REP_PAGES) {
            m_page = REP_PAGES - 1;
        }
        if (old != m_page) {
            cMes.MesSet(m_no * REP_PAGES + m_page, m_px, m_py, 0x1030054, 1, 0, 3);
            SndCall(0, 34, 0, 0, 0, 0);
        }
        pageNo(m_page);
        break;
    case 3:
        FadeSetW(0, 10, 0, 0);
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------- mission start

void AdaMissionStart::read()
{
    static char name[] = "SS/___/ada_sub.dat";

    adaRead(name, &m_addr);
}

void AdaMissionStart::dump()
{
    Mem_free(m_addr);
}

// chapter: ADA_MISSION_2.. (units 1..4 the number, 0x11..0x14 the title).
void AdaMissionStart::init(int chapter)
{
    int i;
    ID_UNIT* u;

    IdSys.roomInit();
    IdTexRoomInit();
    IdTexDataLoad(DATA_PTR(m_addr, 0x10), TEX_OWNER_ID_EVENT);
    IdSys.set((ID_FILE_HEADER*) DATA_PTR(m_addr, 0x14), 0xFF, IDC_REPORT, 0xD, 6, 0);
    for (i = 1; i < 5; i++) {
        vis(i, i == chapter - 20);
        vis(0x10 + i, i == chapter - 20);
    }
    vis(254, 0);
    vis(253, 0);
    u = IdSys.unitPtr(253, IDC_REPORT);
    u->rev_flag |= 0xF;
    m_cnt = 0;
    m_step = 0;
    m_snd = SndStrReq(0, 80, 0x80000003, 0, 0, 0.0f);
}

// 1 while the screen is up.
int AdaMissionStart::move()
{
    m_cnt++;
    switch (m_step) {
    case 0:
        if (m_cnt < 162) {
            if (!(Key.trg & 0xC0010000)) {
                return 1;
            }
            ID_UNIT* u = IdSys.unitPtr(253, IDC_REPORT);

            u->be_flag |= 8;
            u->rev_flag &= 0xF0;
            for (int i = 1; i < 5; i++) {
                IdSys.setTime(IdSys.unitPtr(i, IDC_REPORT), 162);
            }
            vis(0x10, 0);
        }
        m_step = 1;
        return 1;
    case 1:
        if (Key.trg & 0xC0010000) {
            ID_UNIT* u = IdSys.unitPtr(254, IDC_REPORT);

            u->be_flag |= 8;
            IdSys.setTime(u, 0);
            m_cnt = 0;
            m_step = 2;
            SndStrReq(m_snd, 4, 400, 0);
        }
        return 1;
    case 2:
        return m_cnt < 45;
    }
    return 1;
}

void AdaMissionStart::quit()
{
    Cckpt.roomInit();
}
