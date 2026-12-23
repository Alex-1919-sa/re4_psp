// em42: Separate Ways, the per-enemy object of a Ganado module (like src/em16/em16_set.cpp). From the PS2 module em42.rel:
// the archive entries each model type takes. Id 0x42 on the PS2, 0x62 here (em.h EM_ID_SW).

#include "types.h"
#include "atari.h"
#include "global.h"
#include "cManager.h"
#include "em10.h"
#include <dolphin/os.h>
#include "em_mod.h"

static void Em42Init(cEm* em)
{
    new (em) cEm10();
}

static void Em42Set(cEm10* em)
{
    FREE_EM10* w = EM10_WK(em);

    switch (em->type) {
    case 3:
        Em10SetSeTbl(em, 2);
        w->mot[0] = ARC(0x1dd);
        w->mot[1] = ARC(0x1dc);
        w->mot[2] = ARC(0x1de);
        w->mot[3] = ARC(0x1df);
        w->mot[4] = ARC(0x1df);
        w->mot[5] = ARC(0x1dd);
        w->mot[6] = ARC(0x1c0);
        w->mot[7] = ARC(0x1c1);
        w->mot[8] = ARC(0x1c2);
        w->mot[9] = ARC(0x1c3);
        w->mot[10] = ARC(0x1c4);
        w->mot[11] = ARC(0x1c5);
        w->mot[12] = ARC(0x1c6);
        w->mot[13] = ARC(0x1c7);
        w->mot[14] = ARC(0x1c8);
        w->mot[15] = ARC(0x1c8);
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
        w->mot[41] = ARC(0x254);
        w->mot[42] = ARC(0x255);
        w->mot[43] = 0;
        w->mot[44] = 0;
        w->mot[45] = 0;
        w->mot[46] = 0;
        w->mot[47] = 0;
        w->mot[48] = 0;
        w->mot[49] = 0;
        w->mot[50] = 0;
        w->mot[51] = 0;
        w->mot[52] = ARC(0x25f);
        w->mot[53] = ARC(0x260);
        w->mot[54] = ARC(0x261);
        w->mot[55] = 0;
        w->mot[56] = 0;
        w->mot[57] = 0;
        w->mot[58] = ARC(0x265);
        w->mot[59] = ARC(0x266);
        w->mot[60] = ARC(0x267);
        w->mot[61] = ARC(0x268);
        w->mot[62] = ARC(0x269);
        w->mot[63] = ARC(0x26a);
        w->mot[64] = ARC(0x26b);
        w->mot[65] = ARC(0x26c);
        w->mot[66] = ARC(0x26d);
        w->mot[67] = ARC(0x104);
        w->mot[68] = ARC(0x105);
        w->mot[69] = 0;
        w->mot[70] = 0;
        w->mot[71] = ARC(0x270);
        w->mot[72] = ARC(0x271);
        w->mot[73] = 0;
        w->mot[74] = 0;
        w->mot[75] = 0;
        w->mot[76] = 0;
        w->mot[77] = ARC(0x1d6);
        w->mot[78] = ARC(0x1d7);
        w->Ganado = 0;
        break;
    case 11:
        Em10SetSeTbl(em, 0);
        w->mot[0] = ARC(0x1ca);
        w->mot[1] = ARC(0x1c9);
        w->mot[2] = ARC(0x1cb);
        w->mot[3] = ARC(0x1cc);
        w->mot[4] = ARC(0x1cc);
        w->mot[5] = ARC(0x1ca);
        w->mot[6] = ARC(0x1c0);
        w->mot[7] = ARC(0x1c1);
        w->mot[8] = ARC(0x1c2);
        w->mot[9] = ARC(0x1c3);
        w->mot[10] = ARC(0x1c4);
        w->mot[11] = ARC(0x1c5);
        w->mot[12] = ARC(0x1c6);
        w->mot[13] = ARC(0x1c7);
        w->mot[14] = ARC(0x1c8);
        w->mot[15] = ARC(0x1c8);
        w->mot[16] = 0;
        w->mot[17] = 0;
        w->mot[18] = 0;
        w->mot[19] = 0;
        w->mot[20] = 0;
        w->mot[21] = ARC(0x1d1);
        w->mot[22] = ARC(0x1d2);
        w->mot[23] = ARC(0x1d3);
        w->mot[24] = ARC(0x1d4);
        w->mot[25] = ARC(0x1d5);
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
        w->mot[41] = ARC(0x254);
        w->mot[42] = ARC(0x255);
        w->mot[43] = 0;
        w->mot[44] = 0;
        w->mot[45] = 0;
        w->mot[46] = 0;
        w->mot[47] = 0;
        w->mot[48] = 0;
        w->mot[49] = 0;
        w->mot[50] = 0;
        w->mot[51] = 0;
        w->mot[52] = ARC(0x25f);
        w->mot[53] = ARC(0x260);
        w->mot[54] = ARC(0x261);
        w->mot[55] = 0;
        w->mot[56] = 0;
        w->mot[57] = 0;
        w->mot[58] = ARC(0x265);
        w->mot[59] = ARC(0x266);
        w->mot[60] = ARC(0x267);
        w->mot[61] = ARC(0x268);
        w->mot[62] = ARC(0x269);
        w->mot[63] = ARC(0x26a);
        w->mot[64] = ARC(0x26b);
        w->mot[65] = ARC(0x26c);
        w->mot[66] = ARC(0x26d);
        w->mot[67] = ARC(0x104);
        w->mot[68] = ARC(0x105);
        w->mot[69] = 0;
        w->mot[70] = 0;
        w->mot[71] = ARC(0x270);
        w->mot[72] = ARC(0x271);
        w->mot[73] = 0;
        w->mot[74] = 0;
        w->mot[75] = 0;
        w->mot[76] = 0;
        w->mot[77] = ARC(0x1d6);
        w->mot[78] = ARC(0x1d7);
        w->Ganado = 0;
        break;
    case 12:
        Em10SetSeTbl(em, 3);
        w->mot[0] = ARC(0x1ce);
        w->mot[1] = ARC(0x1cd);
        w->mot[2] = ARC(0x1cf);
        w->mot[3] = ARC(0x1d0);
        w->mot[4] = ARC(0x1d0);
        w->mot[5] = ARC(0x1ce);
        w->mot[6] = ARC(0x1c0);
        w->mot[7] = ARC(0x1c1);
        w->mot[8] = ARC(0x1c2);
        w->mot[9] = ARC(0x1c3);
        w->mot[10] = ARC(0x1c4);
        w->mot[11] = ARC(0x1c5);
        w->mot[12] = ARC(0x1c6);
        w->mot[13] = ARC(0x1c7);
        w->mot[14] = ARC(0x1c8);
        w->mot[15] = ARC(0x1c8);
        w->mot[16] = 0;
        w->mot[17] = 0;
        w->mot[18] = 0;
        w->mot[19] = 0;
        w->mot[20] = 0;
        w->mot[21] = 0;
        w->mot[22] = 0;
        w->mot[23] = ARC(0x1d3);
        w->mot[24] = ARC(0x1d4);
        w->mot[25] = ARC(0x1d5);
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
        w->mot[41] = ARC(0x254);
        w->mot[42] = ARC(0x255);
        w->mot[43] = 0;
        w->mot[44] = 0;
        w->mot[45] = 0;
        w->mot[46] = 0;
        w->mot[47] = 0;
        w->mot[48] = 0;
        w->mot[49] = 0;
        w->mot[50] = 0;
        w->mot[51] = 0;
        w->mot[52] = ARC(0x25f);
        w->mot[53] = ARC(0x260);
        w->mot[54] = ARC(0x261);
        w->mot[55] = 0;
        w->mot[56] = 0;
        w->mot[57] = 0;
        w->mot[58] = ARC(0x265);
        w->mot[59] = ARC(0x266);
        w->mot[60] = ARC(0x267);
        w->mot[61] = ARC(0x268);
        w->mot[62] = ARC(0x269);
        w->mot[63] = ARC(0x26a);
        w->mot[64] = ARC(0x26b);
        w->mot[65] = ARC(0x26c);
        w->mot[66] = ARC(0x26d);
        w->mot[67] = ARC(0x104);
        w->mot[68] = ARC(0x105);
        w->mot[69] = 0;
        w->mot[70] = 0;
        w->mot[71] = ARC(0x270);
        w->mot[72] = ARC(0x271);
        w->mot[73] = 0;
        w->mot[74] = 0;
        w->mot[75] = 0;
        w->mot[76] = 0;
        w->mot[77] = ARC(0x1d6);
        w->mot[78] = ARC(0x1d7);
        w->Ganado = 0;
        break;
    default:
        Em10SetSeTbl(em, 1);
        w->mot[0] = ARC(0x1d9);
        w->mot[1] = ARC(0x1d8);
        w->mot[2] = ARC(0x1da);
        w->mot[3] = ARC(0x1db);
        w->mot[4] = ARC(0x1db);
        w->mot[5] = ARC(0x1d9);
        w->mot[6] = ARC(0x1c0);
        w->mot[7] = ARC(0x1c1);
        w->mot[8] = ARC(0x1c2);
        w->mot[9] = ARC(0x1c3);
        w->mot[10] = ARC(0x1c4);
        w->mot[11] = ARC(0x1c5);
        w->mot[12] = ARC(0x1c6);
        w->mot[13] = ARC(0x1c7);
        w->mot[14] = ARC(0x1c8);
        w->mot[15] = ARC(0x1c8);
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
        w->mot[41] = ARC(0x254);
        w->mot[42] = ARC(0x255);
        w->mot[43] = 0;
        w->mot[44] = 0;
        w->mot[45] = 0;
        w->mot[46] = 0;
        w->mot[47] = 0;
        w->mot[48] = 0;
        w->mot[49] = 0;
        w->mot[50] = 0;
        w->mot[51] = 0;
        w->mot[52] = ARC(0x25f);
        w->mot[53] = ARC(0x260);
        w->mot[54] = ARC(0x261);
        w->mot[55] = 0;
        w->mot[56] = 0;
        w->mot[57] = 0;
        w->mot[58] = ARC(0x265);
        w->mot[59] = ARC(0x266);
        w->mot[60] = ARC(0x267);
        w->mot[61] = ARC(0x268);
        w->mot[62] = ARC(0x269);
        w->mot[63] = ARC(0x26a);
        w->mot[64] = ARC(0x26b);
        w->mot[65] = ARC(0x26c);
        w->mot[66] = ARC(0x26d);
        w->mot[67] = ARC(0x104);
        w->mot[68] = ARC(0x105);
        w->mot[69] = 0;
        w->mot[70] = 0;
        w->mot[71] = ARC(0x270);
        w->mot[72] = ARC(0x271);
        w->mot[73] = 0;
        w->mot[74] = 0;
        w->mot[75] = 0;
        w->mot[76] = 0;
        w->mot[77] = ARC(0x1d6);
        w->mot[78] = ARC(0x1d7);
        w->Ganado = 0;
        break;
    }
}

extern "C" void _prolog()
{
    OSReport("em42 prolog Ok\n");
    EmInitFunc = Em42Init;
    Em10SetFunc = Em42Set;
}

extern "C" void _epilog()
{
}

extern "C" void _unresolved()
{
}
