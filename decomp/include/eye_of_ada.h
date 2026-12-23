#ifndef EYE_OF_ADA_H
#define EYE_OF_ADA_H

#include "types.h"

// The screens of Separate Ways between two chapters (game/eye_of_ada.cpp).

// Mission result: archive SS/___/ada_c0N.dat.
class IDAdaMissionEnd {
    void* _addr;

public:
    void init(void* data);
    void move();
    void skip(int time);
    void quit();
};

// The result of the whole story: archive SS/___/ada_res.dat.
class IDAdaResult {
    void* _addr;
    u32 _cnt;

public:
    void init(void* data);
    int move();                               // 1 when it has been up long enough or a button was pressed
    void quit();
    void omake_init(void* data);              // the picture of what the end of the story unlocks
    int omake_move();
};

// Ada's report: archive SS/___/ada_rep.dat (list, movie frame, text, title pages; font; messages).
class AdasReport {
    void* m_addr;
    int m_step;
    int m_sub;
    int m_no;      // report 0..4; 5 = back
    int m_first;   // nothing shown yet
    int m_wait;
    int m_leave;
    int m_page;
    int m_px;
    int m_py;

    void init();
    void page(int ofs);
    void cursor(int restart);
    void pageNo(int no);
    int list();
    int movie();
    int text();
    void quit();

public:
    void read();
    void room_init(int mode);
    void setReportNo(int no);
    int move();
    void dump();
};

// "Mission N" title: archive SS/___/ada_sub.dat.
class AdaMissionStart {
    void* m_addr;
    u32 m_cnt;
    int m_step;
    u32 m_snd;

public:
    void read();
    void dump();
    void init(int chapter);
    int move();
    void quit();
};

#endif
