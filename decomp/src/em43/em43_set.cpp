// em43: Separate Ways, the per-enemy object of a Ganado module (like src/em16/em16_set.cpp). From the PS2 module em43.rel:
// the archive entries each model type takes. Id 0x43 on the PS2, 0x63 here (em.h EM_ID_SW).

#include "types.h"
#include "atari.h"
#include "global.h"
#include "cManager.h"
#include "em10.h"
#include <dolphin/os.h>
#include "em_mod.h"

static void Em43Init(cEm* em)
{
    new (em) cEm10();
}

static void Em43Set(cEm10* em)
{
    FREE_EM10* w = EM10_WK(em);

    switch (em->type) {
    default:
        em->type = 14;
        Em10SetSeTbl(em, 0);
        w->mot[0] = ARC(0x230);
        w->mot[1] = ARC(0x22f);
        w->mot[2] = ARC(0x231);
        w->mot[3] = ARC(0x233);
        w->mot[4] = ARC(0x233);
        w->mot[5] = ARC(0x232);
        w->mot[6] = ARC(0x234);
        w->mot[7] = ARC(0x235);
        w->mot[8] = ARC(0x236);
        w->mot[9] = ARC(0x237);
        w->mot[10] = ARC(0x237);
        w->mot[11] = ARC(0x238);
        w->mot[12] = ARC(0x239);
        w->mot[13] = ARC(0x23a);
        w->mot[14] = ARC(0x23b);
        w->mot[15] = ARC(0x23c);
        w->mot[16] = 0;
        w->mot[17] = 0;
        w->mot[18] = 0;
        w->mot[19] = 0;
        w->mot[20] = 0;
        w->mot[21] = 0;
        w->mot[22] = 0;
        w->mot[23] = 0;
        w->mot[24] = 0;
        w->mot[25] = 0;
        w->mot[26] = 0;
        w->mot[27] = 0;
        w->mot[28] = 0;
        w->mot[29] = 0;
        w->mot[30] = 0;
        w->mot[31] = 0;
        w->mot[32] = 0;
        w->mot[33] = 0;
        w->mot[34] = 0;
        w->mot[35] = 0;
        w->mot[36] = 0;
        w->mot[37] = 0;
        w->mot[38] = 0;
        w->mot[39] = 0;
        w->mot[40] = 0;
        w->mot[41] = 0;
        w->mot[42] = 0;
        w->mot[43] = 0;
        w->mot[44] = 0;
        w->mot[45] = 0;
        w->mot[46] = 0;
        w->mot[47] = 0;
        w->mot[48] = 0;
        w->mot[49] = 0;
        w->mot[50] = 0;
        w->mot[51] = 0;
        w->mot[52] = 0;
        w->mot[53] = 0;
        w->mot[54] = 0;
        w->mot[55] = 0;
        w->mot[56] = 0;
        w->mot[57] = 0;
        w->mot[58] = 0;
        w->mot[59] = 0;
        w->mot[60] = 0;
        w->mot[61] = 0;
        w->mot[62] = 0;
        w->mot[63] = 0;
        w->mot[64] = 0;
        w->mot[65] = 0;
        w->mot[66] = 0;
        w->mot[67] = 0;
        w->mot[68] = 0;
        w->mot[69] = 0;
        w->mot[70] = 0;
        w->mot[71] = 0;
        w->mot[72] = 0;
        w->mot[73] = 0;
        w->mot[74] = 0;
        w->mot[75] = 0;
        w->mot[76] = 0;
        w->mot[77] = 0;
        w->mot[78] = 0;
        w->Ganado = 2;
        break;
    }
}

extern "C" void _prolog()
{
    OSReport("em43 prolog Ok\n");
    EmInitFunc = Em43Init;
    Em10SetFunc = Em43Set;
}

extern "C" void _epilog()
{
}

extern "C" void _unresolved()
{
}
