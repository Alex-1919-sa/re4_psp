// game/cinesco.cpp: the cinema-scope letterbox bars. Events / rooms leave Status_flg[0]
// 0x1000000 set to request them; the bars fade in / out over 15 frames and Draw_cinesco paints
// the two black strips at the end of the frame.
#include "types.h"
#include "global.h"
#include "vec.h"
#include "gx.h"
#include "view.h"
#include "main_mem.h"
#include "cinesco.h"
#include "ge_imm.h"

CINE_WORK cine_work;

void cine_polling(CINE_WORK* w);
void cine_on_move(CINE_WORK* w);
void cine_off_move(CINE_WORK* w);

// Per-frame: marks the letterbox request bit (Status_flg[0] 0x1000000; the room / event code
// clears it to turn the bars off) and runs the fade state (0 polling, 1 fading in, 2 fading out).
void CinescoMove(void)
{
    static void (*cine_tbl[])(CINE_WORK*) = {
        cine_polling,
        cine_on_move,
        cine_off_move,
    };

    StaFlagOn(pG, STA_CINESCO);
    cine_tbl[cine_work.rno0](&cine_work);
}

// Rno0 == 0: watches the request bit and starts a 15 frame fade in / out when it changes.
void cine_polling(CINE_WORK* cp)
{
    int on;

    if (!StaFlagChk(pG, STA_CINESCO)) {
        on = 0;
    } else {
        on = 1;
    }
    if (cp->old_flag != on) {
        cp->old_flag = on;
        if (on) {
            cp->rno0 = 1;
            cp->timer0 = 15.0f;
        } else {
            cp->rno0 = 2;
            cp->timer0 = 15.0f;
        }
    }
}

// Rno0 == 1: alpha ramps 0 -> 255 over 15 frames.
void cine_on_move(CINE_WORK* cp)
{
    cp->timer0 -= 1.0f;
    cp->alpha = (u8) ((15.0f - cp->timer0) / 15.0f * 255.0f);
    if (cp->timer0 <= 0.0f) {
        cp->rno0 = 0;
        cp->alpha = 255;
    }
}

// Rno0 == 2: alpha ramps 255 -> 0 over 15 frames.
void cine_off_move(CINE_WORK* cp)
{
    cp->timer0 -= 1.0f;
    cp->alpha = (u8) (cp->timer0 / 15.0f * 255.0f);
    if (cp->timer0 <= 0.0f) {
        cp->rno0 = 0;
        cp->alpha = 0;
    }
}

// Draws the two black bars (rows 0..56 and 393..449 of the 512 x 448 screen) with the current
// alpha in an ortho projection; nothing when alpha is 0.
void Draw_cinesco(void)
{
    Mtx44 proj;
    u8 a = cine_work.alpha;

    if (a == 0) {
        return;
    }
    C_MTXOrtho(proj, 0.0f, 448.0f, 0.0f, 512.0f, 0.0f, -100.0f);
    GXSetProjection(proj, 1);
    // PSP: two GE quads, alpha blend, no z, no fog
    static const GeMode m = { GE_ALPHA, GE_NOZ, GE_NOAT, GE_T_MODA, GE_NT };
    static const s16 xy[8][2] = { { 0, 0 }, { 512, 0 }, { 512, 56 }, { 0, 56 }, { 0, 393 }, { 512, 393 }, { 512, 449 }, { 0, 449 } };
    GeVtx* v = ge_imm(&m, GE_QUADS, 8, 0, 0);
    for (int i = 0; i < 8; i++) {
        ge_v(&v[i], xy[i][0], xy[i][1], 10.0f, 0.0f, 0.0f, (u32) a << 24);
    }
}

// Clears the letterbox state.
void CinescoInit(void)
{
    memclr_asm(&cine_work, sizeof(CINE_WORK));
}
