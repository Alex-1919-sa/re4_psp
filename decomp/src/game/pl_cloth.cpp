// game/pl_cloth.cpp: player cloth simulation setup: hair / jacket / holster (Leon), hair / skirt /
// sweater / ribbon (Ashley), hair (Luis), dress / hair / ribbon (Ada). The chain tables give each
// link its model part and neighbours; CLOTH_INFO* (pendulum.cpp) does the simulation.

#include "obj1d.h"
#include "event.h"
#include "atari.h"
#include "pl_cloth.h"
#include "pendulum.h"
#include "model.h"
#include "global.h"
#include "math_sub.h"

CLOTH_INFO leonHair;
CLOTH_INFO leonJacket;
CLOTH_INFO leonHolster;
CLOTH_INFO girlHair;
CLOTH_INFO girlSkirt;
CLOTH_INFO girlSweater;
CLOTH_INFO luisHair;
CLOTH_INFO adaDress;
CLOTH_INFO adaHair;
CLOTH_INFO adaRibbon;

void testHairSetLeon(cModel* pl, CLOTH_INFO* pCloth);
void testHairMoveLeon(cModel* pl, CLOTH_INFO* pCloth);
void testJacketSetLeon(cModel* pl, CLOTH_INFO* pCloth);
void testJacketMoveLeon(cModel* pl, CLOTH_INFO* pCloth);
void testHolsterSetLeon(cModel* pl, CLOTH_INFO* pCloth);
void testHolsterMoveLeon(cModel* pl, CLOTH_INFO* pCloth);
void testHairSetGirl(cModel* pl, CLOTH_INFO* pCloth, int evt);
void testHairMoveGirl(cModel* pl, CLOTH_INFO* pCloth);
void testHair2SetGirl(cModel* pl, CLOTH_INFO* pCloth);
void testSkirtSetGirl(cModel* pl, CLOTH_INFO* pCloth, int evt);
void testSkirtMoveGirl(cModel* pl, CLOTH_INFO* pCloth);
void testSweaterSetGirl(cModel* pl, CLOTH_INFO* c);
void testSweaterMoveGirl(cModel* pl, CLOTH_INFO* c);
void testRibbonSetGirl(cModel* pl, CLOTH_INFO* pCloth);
void testRibbonMoveGirl(cModel* pl, CLOTH_INFO* pCloth);
void girlLapelMove(cModel* pl);
void testHairSetLuis(cModel* pl, CLOTH_INFO* pCloth);
void testHairMoveLuis(cModel* pl, CLOTH_INFO* pCloth);
void testDressSetAda(cModel* pl, CLOTH_INFO* c, int evt);
void testDressMoveAda(cModel* pl, CLOTH_INFO* c);
void testHairSetAda(cModel* pl, CLOTH_INFO* c);
void testHairMoveAda(cModel* pl, CLOTH_INFO* c);

// leonHair / leonJacket: PS2 tables (SLUS_211.34 fn_00249938 / fn_00249a68, 2026-12-04). The PS2 skeleton has 5 hair
// joints (64-68) and a 7-joint jacket tail (69-75, a ring of left neighbours); the GC tables (hair 65-85, jacket 86-109)
// moved the wrong joints on PS2 models (hair "tentacles").
u8 leonHairP[5] = {64, 65, 66, 67, 68};
u8 leonHairUp[5] = {0xFF, 64, 65, 0xFF, 67};
u8 leonHairDp[5] = {65, 66, 0xFF, 68, 0xFF};
f32 leonHairMax[5] = {0.3f, 0.35f, 0.4f, 0.3f, 0.35f};
f32 leonHairWindS[5] = {0.0f, 0.0f, 0.0f, -1.5f, -1.5f};
f32 leonHairWindR[5] = {0.5f, 1.0f, 1.0f, 0.5f, 1.0f};
CLOTH_AT_SET leonHairAt[4] = {
    {0x0000, 0x04, 0x04, 1.0f, 90.0f, {0.0f, 90.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 85.0f, {0.0f, 90.0f, 50.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 90.0f, {0.0f, 100.0f, 25.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 75.0f, {0.0f, 65.0f, 50.0f}, {0.0f, 0.0f, 0.0f}},
};

// leonJacket
u8 leonJacketP[7] = {69, 70, 71, 72, 73, 74, 75};
u8 leonJacketLp[7] = {70, 71, 72, 73, 74, 75, 0xFF};
u8 leonJacketUp[7] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
u8 leonJacketDp[7] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
f32 leonJacketMax[7] = {0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f};
f32 leonJacketWindS[7] = {0.0f, 0.9f, 1.5f, 1.7f, 1.9f, 2.4f, 3.1f};
f32 leonJacketWindR[7] = {0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f};
CLOTH_AT_SET leonJacketAt[2] = {
    {0x0000, 0x02, 0x0D, 0.9f, 145.0f, {-50.0f, 0.0f, 30.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x10, 0.9f, 160.0f, {50.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
};

// leonHolster
u8 leonHolsterP[2] = {29, 30};
u8 leonHolsterLp[2] = {0xFF, 0xFF};
u8 leonHolsterRp[2] = {0xFF, 0xFF};
u8 leonHolsterUp[2] = {0xFF, 0xFF};
u8 leonHolsterDp[2] = {0xFF, 0xFF};
f32 leonHolsterMax[2] = {0.1f, 0.1f};
f32 leonHolsterWindS[2] = {0.0f, 1.5f};
f32 leonHolsterWindR[2] = {0.1f, 0.1f};
CLOTH_AT_SET leonHolsterAt[1] = {
    {0x0000, 0x02, 0x02, 1.0f, 90.0f, {0.0f, 50.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
};

// girlHair
// PS2 (SLUS_211.34 fn_00249ce8): 5 independent links; the At sets are the GC ones.
u8 girlHairP[5] = {64, 65, 66, 67, 68};
u8 girlHairUp[5] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
u8 girlHairDp[5] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
f32 girlHairMax[5] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 girlHairMaxEvt[5] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
f32 girlHairWindS[5] = {1.4f, 0.4f, 1.4f, 0.4f, 1.4f};
// PS2 fn_00249e20 (game_costume 2): one link, the girlHairAt set.
u8 girlHair2P[1] = {67};
u8 girlHair2Up[1] = {0xFF};
f32 girlHair2Max[1] = {1.0f};
f32 girlHair2WindS[1] = {1.4f};
f32 girlHair2WindR[1] = {0.4f};
f32 girlHairWindR[5] = {0.4f, 0.4f, 0.4f, 0.4f, 0.4f};
CLOTH_AT_SET girlHairAt[5] = {
    {0x0000, 0x04, 0x04, 1.0f, 72.0f, {0.0f, 50.0f, -10.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x03, 0x04, 0.5f, 75.0f, {0.0f, 60.0f, 0.0f}, {0.0f, 60.0f, 0.0f}},
    {0x0000, 0x03, 0x03, 1.0f, 100.0f, {0.0f, -20.0f, 10.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {-3.0f, 100.0f, 42.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 68.0f, {-3.0f, 60.0f, 45.0f}, {0.0f, 0.0f, 0.0f}},
};
CLOTH_AT_SET girlHairAtEvt[7] = {
    {0x0000, 0x04, 0x04, 1.0f, 65.0f, {0.0f, 50.0f, -10.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x03, 0x04, 0.5f, 80.0f, {0.0f, 50.0f, 0.0f}, {0.0f, 50.0f, 0.0f}},
    {0x0000, 0x03, 0x03, 1.0f, 90.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 65.0f, {0.0f, 100.0f, 35.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 60.0f, {0.0f, 70.0f, 50.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x03, 0.3f, 100.0f, {-50.0f, 0.0f, -10.0f}, {-50.0f, 0.0f, -10.0f}},
    {0x0000, 0x02, 0x03, 0.3f, 100.0f, {50.0f, 0.0f, -10.0f}, {50.0f, 0.0f, -10.0f}},
};

// girlSkirt
// PS2 (fn_00249f28): a ring of 12 links; the At sets are the GC ones.
u8 girlSkirtP[12] = {69, 70, 71, 72, 73, 74, 80, 79, 78, 77, 76, 75};
u8 girlSkirtLp[12] = {70, 71, 72, 73, 74, 80, 79, 78, 77, 76, 75, 69};
u8 girlSkirtUp[12] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
u8 girlSkirtDp[12] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
f32 girlSkirtMax[12] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
f32 girlSkirtMaxEvt[12] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f};
f32 girlSkirtWindS[12] = {0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 2.7f, 2.4f, 1.8f, 1.3f, 0.7f};
f32 girlSkirtWindR[12] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
CLOTH_AT_SET girlSkirtAt[11] = {
    {0x0000, 0x12, 0x12, 1.0f, 80.0f, {10.0f, -50.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 80.0f, {10.0f, -100.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 80.0f, {10.0f, -150.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 80.0f, {10.0f, -200.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 80.0f, {-10.0f, -50.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 80.0f, {-10.0f, -100.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 80.0f, {-10.0f, -150.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 80.0f, {-10.0f, -200.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 80.0f, {0.0f, -50.0f, -20.0f}, {0.0f, -50.0f, -20.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 80.0f, {0.0f, -100.0f, -20.0f}, {0.0f, -100.0f, -20.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 85.0f, {0.0f, -150.0f, -20.0f}, {0.0f, -150.0f, -20.0f}},
};
CLOTH_AT_SET girlSkirtAtEvt[11] = {
    {0x0000, 0x12, 0x12, 1.0f, 90.0f, {10.0f, -50.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 90.0f, {10.0f, -100.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 90.0f, {10.0f, -150.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 90.0f, {10.0f, -200.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 90.0f, {-10.0f, -50.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 90.0f, {-10.0f, -100.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 90.0f, {-10.0f, -150.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 90.0f, {-10.0f, -200.0f, -20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 80.0f, {0.0f, -50.0f, -20.0f}, {0.0f, -50.0f, -20.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 80.0f, {0.0f, -100.0f, -20.0f}, {0.0f, -100.0f, -20.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 85.0f, {0.0f, -150.0f, -20.0f}, {0.0f, -150.0f, -20.0f}},
};

// girlSweater
u8 girlSweaterP[8] = {85, 86, 87, 88, 89, 90, 91, 92};
u8 girlSweaterLp[8] = {87, 88, 89, 90, 91, 92, 0xFF, 0xFF};
u8 girlSweaterUp[8] = {0xFF, 85, 0xFF, 87, 0xFF, 89, 0xFF, 91};
u8 girlSweaterDp[8] = {86, 0xFF, 88, 0xFF, 90, 0xFF, 92, 0xFF};
f32 girlSweaterMax[8] = {0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f};
f32 girlSweaterWindS[8] = {0.0f, 0.0f, 1.0f, 1.0f, 2.0f, 2.0f, 3.0f, 3.0f};
f32 girlSweaterWindR[8] = {0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f};
CLOTH_AT_SET girlSweaterAt[6] = {
    {0x0000, 0x02, 0x02, 1.0f, 100.0f, {-70.0f, 0.0f, 0.0f}, {-70.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x02, 1.0f, 100.0f, {70.0f, 0.0f, 0.0f}, {70.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x03, 0.75f, 100.0f, {-70.0f, 0.0f, 0.0f}, {-70.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x03, 0.75f, 100.0f, {70.0f, 0.0f, 0.0f}, {70.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x03, 0.5f, 100.0f, {-70.0f, 0.0f, 0.0f}, {-70.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x03, 0.5f, 100.0f, {70.0f, 0.0f, 0.0f}, {70.0f, 0.0f, 0.0f}},
};

// girlRibbon
u8 girlRibbonP[12] = {144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155};
u8 girlRibbonUp[12] = {0xFF, 144, 0xFF, 146, 0xFF, 148, 0xFF, 150, 0xFF, 152, 0xFF, 154};
u8 girlRibbonDp[12] = {145, 0xFF, 147, 0xFF, 149, 0xFF, 151, 0xFF, 153, 0xFF, 155, 0xFF};
f32 girlRibbonMax[12] = {0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f, 0.3f, 0.6f};
f32 girlRibbonWindS[12] = {0.0f, 0.0f, 0.5f, 0.5f, 1.0f, 1.0f, 1.5f, 1.5f, 2.0f, 2.0f, 2.5f, 2.5f};
f32 girlRibbonWindR[12] = {0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f};
CLOTH_AT_SET girlRibbonAt[8] = {
    {0x0000, 0x02, 0x02, 1.0f, 110.0f, {-30.0f, 0.0f, 0.0f}, {-30.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x02, 1.0f, 110.0f, {30.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}},
    {0x0000, 0x01, 0x02, 0.75f, 110.0f, {-30.0f, 0.0f, 0.0f}, {-30.0f, 0.0f, 0.0f}},
    {0x0000, 0x01, 0x02, 0.75f, 110.0f, {30.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}},
    {0x0000, 0x01, 0x02, 0.5f, 110.0f, {-30.0f, 0.0f, 0.0f}, {-30.0f, 0.0f, 0.0f}},
    {0x0000, 0x01, 0x02, 0.5f, 110.0f, {30.0f, 0.0f, 0.0f}, {30.0f, 0.0f, 0.0f}},
    {0x0000, 0x11, 0x12, 0.2f, 140.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x11, 0x16, 0.2f, 140.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
};

// luisHair
// PS2 (fn_0024a748) stores Num 26 but fills only 8 links; Num 8 here. The At set is the GC one.
u8 luisHairP[8] = {64, 65, 66, 67, 68, 69, 70, 71};
u8 luisHairUp[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
u8 luisHairDp[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
f32 luisHairMax[8] = {0.3f, 0.3f, 0.15f, 0.15f, 0.15f, 0.15f, 0.3f, 0.3f};
f32 luisHairWindS[8] = {1.0f, 1.5f, 2.0f, 2.5f, -2.5f, -2.0f, -1.5f, -1.0f};
f32 luisHairWindR[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
CLOTH_AT_SET luisHairAt[7] = {
    {0x0000, 0x04, 0x04, 1.0f, 75.0f, {0.0f, 50.0f, 8.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {0.0f, 90.0f, 75.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 75.0f, {0.0f, 70.0f, 35.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {0.0f, 65.0f, 80.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {0.0f, 35.0f, 80.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {0.0f, 20.0f, 10.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x03, 0x03, 1.0f, 90.0f, {0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}},
};

// adaDress
u8 adaDressP[146] = {73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218};
u8 adaDressUp[146] = {0xFF, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 0xFF, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 0xFF, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 0xFF, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 0xFF, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 0xFF, 128, 129, 130, 131, 132, 133, 134, 135, 136, 0xFF, 138, 139, 140, 141, 142, 143, 144, 145, 146, 0xFF, 148, 149, 150, 151, 152, 153, 154, 155, 156, 0xFF, 158, 159, 160, 161, 162, 163, 164, 165, 166, 0xFF, 168, 169, 170, 171, 172, 173, 174, 175, 176, 0xFF, 178, 179, 180, 181, 182, 183, 184, 185, 186, 0xFF, 188, 189, 190, 191, 192, 193, 194, 195, 196, 0xFF, 198, 199, 200, 201, 202, 203, 204, 205, 206, 0xFF, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217};
u8 adaDressDp[146] = {74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 0xFF, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 0xFF, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 0xFF, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 0xFF, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 0xFF, 129, 130, 131, 132, 133, 134, 135, 136, 137, 0xFF, 139, 140, 141, 142, 143, 144, 145, 146, 147, 0xFF, 149, 150, 151, 152, 153, 154, 155, 156, 157, 0xFF, 159, 160, 161, 162, 163, 164, 165, 166, 167, 0xFF, 169, 170, 171, 172, 173, 174, 175, 176, 177, 0xFF, 179, 180, 181, 182, 183, 184, 185, 186, 187, 0xFF, 189, 190, 191, 192, 193, 194, 195, 196, 197, 0xFF, 199, 200, 201, 202, 203, 204, 205, 206, 207, 0xFF, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 0xFF};
u8 adaDressLp[146] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207};
u8 adaDressULp[146] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 0xFF, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 0xFF, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 0xFF, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 0xFF, 118, 119, 120, 121, 122, 123, 124, 125, 126, 0xFF, 128, 129, 130, 131, 132, 133, 134, 135, 136, 0xFF, 138, 139, 140, 141, 142, 143, 144, 145, 146, 0xFF, 148, 149, 150, 151, 152, 153, 154, 155, 156, 0xFF, 158, 159, 160, 161, 162, 163, 164, 165, 166, 0xFF, 168, 169, 170, 171, 172, 173, 174, 175, 176, 0xFF, 178, 179, 180, 181, 182, 183, 184, 185, 186, 0xFF, 188, 189, 190, 191, 192, 193, 194, 195, 196, 0xFF, 198, 198, 199, 200, 201, 202, 203, 204, 205, 206};
f32 adaDressMax[146] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 adaDressWindS[146] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.0f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 2.5f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.5f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -2.0f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.5f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
f32 adaDressWindR[146] = {0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
CLOTH_AT_SET adaDressAt[35] = {
    {0x0000, 0x12, 0x12, 1.0f, 85.0f, {20.0f, 100.0f, 0.0f}, {20.0f, 100.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 85.0f, {20.0f, 50.0f, 0.0f}, {20.0f, 50.0f, 0.0f}},
    {0x0000, 0x12, 0x12, 1.0f, 85.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x13, 0.8f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x13, 0.6f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x13, 0.4f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x13, 0.2f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x13, 1.0f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x14, 0.8f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x14, 0.6f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x14, 0.4f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x14, 0.2f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x14, 0x14, 1.0f, 95.0f, {20.0f, 0.0f, 0.0f}, {20.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 85.0f, {-20.0f, 50.0f, 0.0f}, {-20.0f, 50.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 85.0f, {-20.0f, 100.0f, 0.0f}, {-20.0f, 100.0f, 0.0f}},
    {0x0000, 0x16, 0x16, 1.0f, 85.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x17, 0.8f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x17, 0.6f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x17, 0.4f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x16, 0x17, 0.2f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x17, 0x17, 1.0f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x17, 0x18, 0.8f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x17, 0x18, 0.6f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x17, 0x18, 0.4f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x17, 0x18, 0.2f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x18, 0x18, 1.0f, 95.0f, {-20.0f, 0.0f, 0.0f}, {-20.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, -50.0f, 0.0f}, {0.0f, -50.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, -100.0f, 0.0f}, {0.0f, -100.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, -150.0f, 0.0f}, {0.0f, -150.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, -200.0f, 0.0f}, {0.0f, -200.0f, 0.0f}},
    {0x0000, 0x12, 0x16, 0.5f, 95.0f, {0.0f, -250.0f, 0.0f}, {0.0f, -250.0f, 0.0f}},
    {0x0000, 0x13, 0x17, 0.5f, 95.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x13, 0x17, 0.5f, 95.0f, {0.0f, -50.0f, 0.0f}, {0.0f, -50.0f, 0.0f}},
    {0x0000, 0x13, 0x17, 0.5f, 95.0f, {0.0f, -100.0f, 0.0f}, {0.0f, -100.0f, 0.0f}},
};

// adaHair
u8 adaHairP[14] = {65, 66, 67, 68, 69, 70, 71, 72, 219, 220, 221, 222, 223, 224};
u8 adaHairUp[14] = {0xFF, 65, 0xFF, 67, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 219, 0xFF, 221, 0xFF, 223};
u8 adaHairDp[14] = {66, 0xFF, 68, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 220, 0xFF, 222, 0xFF, 224, 0xFF};
f32 adaHairMax[14] = {0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.1f, 0.1f, 0.1f, 0.1f};
f32 adaHairWindS[14] = {0.0f, 0.0f, 0.5f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.0f, -2.5f, -2.5f, -2.0f, -2.0f};
f32 adaHairWindR[14] = {0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 1.0f, 0.5f, 1.0f, 0.5f, 1.0f};
CLOTH_AT_SET adaHairAt[6] = {
    {0x0000, 0x04, 0x04, 1.0f, 65.0f, {0.0f, 50.0f, -10.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x03, 0x04, 0.5f, 70.0f, {0.0f, 50.0f, 0.0f}, {0.0f, 50.0f, 0.0f}},
    {0x0000, 0x03, 0x03, 1.0f, 60.0f, {0.0f, 30.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {-5.0f, 100.0f, 30.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {-3.0f, 70.0f, 30.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x04, 0x04, 1.0f, 70.0f, {0.0f, 50.0f, 30.0f}, {0.0f, 0.0f, 0.0f}},
};

// adaRibbon
u8 adaRibbonP[22] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22};
u8 adaRibbonUp[22] = {0xFF, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0xFF, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21};
u8 adaRibbonDp[22] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0xFF, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 0xFF};
f32 adaRibbonMax[22] = {0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 adaRibbonWindS[22] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 adaRibbonWindR[22] = {0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
CLOTH_AT_SET adaRibbonAt[10] = {
    {0x0000, 0x04, 0x04, 1.0f, 90.0f, {0.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 20.0f}},
    {0x0000, 0x03, 0x03, 1.0f, 70.0f, {0.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 20.0f}},
    {0x0000, 0x03, 0x02, 0.666f, 130.0f, {0.0f, 0.0f, 30.0f}, {0.0f, 0.0f, 30.0f}},
    {0x0000, 0x03, 0x02, 0.333f, 130.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x02, 1.0f, 130.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x01, 0.666f, 130.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x02, 0x01, 0.333f, 130.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x01, 0x01, 1.0f, 130.0f, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x06, 0x06, 1.0f, 130.0f, {0.0f, 0.0f, 30.0f}, {0.0f, 0.0f, 30.0f}},
    {0x0000, 0x0C, 0x0C, 1.0f, 130.0f, {0.0f, 0.0f, 30.0f}, {0.0f, 0.0f, 30.0f}},
};

// Ada's dress on the PS2 (SLUS_211.34 fn_0024a850): one 12-link chain, 6 volumes; no hair cloth on the PS2.
u8 adaDress2P[12] = {78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89};
u8 adaDress2Up[12] = {0xFF, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88};
u8 adaDress2Dp[12] = {79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 0xFF};
f32 adaDress2Max[12] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 adaDress2WindS[12] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
f32 adaDress2WindR[12] = {0.0f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
CLOTH_AT_SET adaDress2At[6] = {
    {0x0000, 0x03, 0x04, 0.8f, 100.0f, {0.0f, 0.0f, 50.0f}, {0.0f, 0.0f, 20.0f}},
    {0x0000, 0x03, 0x02, 0.55f, 140.0f, {0.0f, 0.0f, 20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x03, 0x02, 0.3f, 130.0f, {0.0f, 0.0f, 15.0f}, {0.0f, 0.0f, 15.0f}},
    {0x0000, 0x02, 0x01, 0.8f, 120.0f, {0.0f, 0.0f, 15.0f}, {0.0f, 0.0f, 15.0f}},
    {0x0000, 0x06, 0x05, 0.6f, 100.0f, {0.0f, -30.0f, 20.0f}, {0.0f, 0.0f, 0.0f}},
    {0x0000, 0x0C, 0x0B, 0.6f, 100.0f, {0.0f, -30.0f, 20.0f}, {0.0f, 0.0f, 0.0f}},
};

// The callers pass (&leonHair, &leonJacket, &leonHolster); the works are used as jacket, holster, hair.
void PlClothSetLeon(cModel* pl, CLOTH_INFO* pCloth1, CLOTH_INFO* pCloth2, CLOTH_INFO* pCloth3)
{
    testJacketSetLeon(pl, pCloth1);
    testHolsterSetLeon(pl, pCloth2);
    testHairSetLeon(pl, pCloth3);
}

// Per frame (cPlLeon::moveCloth): simulates the jacket, holster and hair, then clears the model's
// warp / no-cloth flags (be_flag 0x00E00000) that reset the chains this frame.
void PlClothMoveLeon(cModel* pl, CLOTH_INFO* pCloth1, CLOTH_INFO* pCloth2, CLOTH_INFO* pCloth3)
{
    testJacketMoveLeon(pl, pCloth1);
    testHolsterMoveLeon(pl, pCloth2);
    testHairMoveLeon(pl, pCloth3);
    pl->be_flag &= ~0x00E00000;
}

// Likewise (&girlHair, &girlSkirt, &girlSweater) are used as skirt, hair, ribbon. PS2 order (fn_002496f0):
// game_costume 2 sets only the one-link hair; otherwise hair, then ribbon (costume 1) or skirt. No sweater on the PS2.
void PlClothSetGirl(cModel* pl, CLOTH_INFO* pCloth1, CLOTH_INFO* pCloth2, CLOTH_INFO* pCloth3, int mode)
{
    if (pG->game_costume == 2) {
        testHair2SetGirl(pl, pCloth2);
        return;
    }
    testHairSetGirl(pl, pCloth2, mode);
    if (pG->game_costume == 1) {
        testRibbonSetGirl(pl, pCloth3);
    } else {
        testSkirtSetGirl(pl, pCloth1, mode);
    }
}

// Per frame (PS2 fn_002497a0): hair, then ribbon + lapels (game_costume 1) or skirt; costume 2 only the hair.
// Clears be_flag 0x00E00000.
void PlClothMoveGirl(cModel* pl, CLOTH_INFO* pCloth1, CLOTH_INFO* pCloth2, CLOTH_INFO* pCloth3)
{
    testHairMoveGirl(pl, pCloth2);
    if (pG->game_costume == 1) {
        testRibbonMoveGirl(pl, pCloth3);
        girlLapelMove(pl);
    } else if (pG->game_costume != 2) {
        testSkirtMoveGirl(pl, pCloth1);
    }
    pl->be_flag &= ~0x00E00000;
}

// Luis: hair chain only.
void PlClothSetLuis(cModel* pl, CLOTH_INFO* pCloth1)
{
    testHairSetLuis(pl, pCloth1);
}

// Luis per frame: hair; clears be_flag 0x00E00000.
void PlClothMoveLuis(cModel* pl, CLOTH_INFO* pCloth1)
{
    testHairMoveLuis(pl, pCloth1);
    pl->be_flag &= ~0x00E00000;
}

// Ada (PS2 fn_002498d0): the dress only; the ribbon is a separate chain object (AdaRibbonSet).
void PlClothSetAda(cModel* pl, CLOTH_INFO* ribbon, CLOTH_INFO* dress, CLOTH_INFO* hair, int evt)
{
    testDressSetAda(pl, dress, evt);
}

// Ada per frame (PS2 fn_002498f0): dress; clears be_flag 0x00E00000.
void PlClothMoveAda(cModel* pl, CLOTH_INFO* ribbon, CLOTH_INFO* dress, CLOTH_INFO* hair)
{
    testDressMoveAda(pl, dress);
    pl->be_flag &= ~0x00E00000;
}

// Leon's hair: 21 links, 4 collision spheres, gravity 15, Flag 0x302 (no floor, border collision).
void testHairSetLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    if (pG->pl_costume == 4) {   // PS2: no hair cloth in costume 4
        return;
    }
    pCloth->Num = 5;
    pCloth->pCloth = leonHairP;
    pCloth->pLeft = 0;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = leonHairUp;
    pCloth->pChild = leonHairDp;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->pMax = leonHairMax;
    pCloth->pWindSin = leonHairWindS;
    pCloth->pWindRate = leonHairWindR;
    pCloth->pAtset = leonHairAt;
    pCloth->At_num = 4;
    pCloth->Gravity = 15.0f;
    pCloth->Rate = 0.75f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x302;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Hair: the plain simulation.
void testHairMoveLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    PenClothMove(pl, pCloth);
}

// Leon's jacket (costume 0 only): 24 links, 6 volumes, gravity 25, soft constraints (Stretchy 0.1).
void testJacketSetLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    if (pG->pl_costume != 0) {
        return;
    }
    pCloth->Num = 7;
    pCloth->pCloth = leonJacketP;
    pCloth->pLeft = leonJacketLp;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = leonJacketUp;
    pCloth->pChild = leonJacketDp;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->pMax = leonJacketMax;
    pCloth->pWindSin = leonJacketWindS;
    pCloth->pWindRate = leonJacketWindR;
    pCloth->pAtset = leonJacketAt;
    pCloth->At_num = 2;
    pCloth->Gravity = 25.0f;
    pCloth->pEm_at = 0;
    pCloth->Rate = 0.5f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 0.1f;
    pCloth->Move_rate = 0.5f;
    pCloth->Flag = 0x100;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

#ifdef __psp__
extern "C" u32 re4_smalloff;
#endif
// Jacket (costume 0): the Move3 variant with parallel collision.
void testJacketMoveLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    if (pG->pl_costume == 0) {
#ifdef __psp__
        if (!(re4_smalloff & 1) && (pG->Frame_cnt & 1)) {   // P1: the jacket at 15 Hz (pendulum.cpp PenClothKeep3)
            PenClothKeep3(pl, pCloth);
            return;
        }
#endif
        PenClothMove3(pl, pCloth);
    }
}

// Leon's holster strap (costume 1, no jacket): a 2-link chain with one volume.
void testHolsterSetLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    if (pG->pl_costume != 1) {
        return;
    }
    pCloth->Num = 2;
    pCloth->pCloth = leonHolsterP;
    pCloth->pLeft = leonHolsterLp;
    pCloth->pRight = leonHolsterRp;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = leonHolsterUp;
    pCloth->pChild = leonHolsterDp;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->pMax = leonHolsterMax;
    pCloth->pWindSin = leonHolsterWindS;
    pCloth->pWindRate = leonHolsterWindR;
    pCloth->pAtset = leonHolsterAt;
    pCloth->At_num = 1;
    pCloth->Gravity = 25.0f;
    pCloth->Rate = 0.7f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x100;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Holster (costume 1): Move3.
void testHolsterMoveLeon(cModel* pl, CLOTH_INFO* pCloth)
{
    if (pG->pl_costume == 1) {
        PenClothMove3(pl, pCloth);
    }
}

// Ashley's hair: 21 links, 7 collision spheres in events (evt) else 5, Flag 0x302.
void testHairSetGirl(cModel* pl, CLOTH_INFO* pCloth, int mode)
{
    pCloth->Num = 5;
    pCloth->pCloth = girlHairP;
    pCloth->pLeft = 0;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = girlHairUp;
    pCloth->pChild = girlHairDp;
    pCloth->pWindSin = girlHairWindS;
    pCloth->pWindRate = girlHairWindR;
    if (mode) {
        pCloth->pMax = girlHairMaxEvt;
        pCloth->pAtset = girlHairAtEvt;
        pCloth->At_num = 7;
    } else {
        pCloth->pMax = girlHairMax;
        pCloth->pAtset = girlHairAt;
        pCloth->At_num = 5;
    }
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->Gravity = 15.0f;
    pCloth->Rate = 0.75f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x302;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Hair: the plain simulation.
void testHairMoveGirl(cModel* pl, CLOTH_INFO* pCloth)
{
    PenClothMove(pl, pCloth);
}

// Ashley, game_costume 2 (PS2 fn_00249e20): one hair link with the girlHairAt volumes.
void testHair2SetGirl(cModel* pl, CLOTH_INFO* pCloth)
{
    pCloth->Num = 1;
    pCloth->pCloth = girlHair2P;
    pCloth->pLeft = 0;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = girlHair2Up;
    pCloth->pChild = girlHair2Up;
    pCloth->pMax = girlHair2Max;
    pCloth->pWindSin = girlHair2WindS;
    pCloth->pWindRate = girlHair2WindR;
    pCloth->pAtset = girlHairAt;
    pCloth->At_num = 5;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->Gravity = 15.0f;
    pCloth->Rate = 0.75f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x302;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Ashley's skirt: 48 links (a ring of 4 x 12) with 11 volumes (a different set in events).
void testSkirtSetGirl(cModel* pl, CLOTH_INFO* pCloth, int mode)
{
    pCloth->Num = 12;
    pCloth->pCloth = girlSkirtP;
    pCloth->pLeft = girlSkirtLp;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = girlSkirtUp;
    pCloth->pChild = girlSkirtDp;
    if (mode) {
        pCloth->pMax = girlSkirtMaxEvt;
        pCloth->pAtset = girlSkirtAtEvt;
        pCloth->At_num = 11;
    } else {
        pCloth->pMax = girlSkirtMax;
        pCloth->pAtset = girlSkirtAt;
        pCloth->At_num = 11;
    }
    pCloth->pWindSin = girlSkirtWindS;
    pCloth->pWindRate = girlSkirtWindR;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->Gravity = 10.0f;
    pCloth->Rate = 0.9f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x100;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Skirt: Move3, stiffer while Status_flg[1] 0x200000 (Ashley carried / on the ladder).
void testSkirtMoveGirl(cModel* pl, CLOTH_INFO* pCloth)
{
    if (StaFlagChk(pG, STA_PL_BOAT)) {
        pCloth->Move_rate = 0.9f;
    } else {
        pCloth->Move_rate = 0.5f;
    }
    PenClothMove3(pl, pCloth);
}

// Ashley's sweater hem: 8 links, 6 volumes.
void testSweaterSetGirl(cModel* pl, CLOTH_INFO* c)
{
    c->Num = 8;
    c->pCloth = girlSweaterP;
    c->pLeft = girlSweaterLp;
    c->pRight = 0;
    c->pUpLeft = 0;
    c->pUpRight = 0;
    c->pParent = girlSweaterUp;
    c->pChild = girlSweaterDp;
    c->pGravity = 0;
    c->pRate = 0;
    c->pMax = girlSweaterMax;
    c->pWindSin = girlSweaterWindS;
    c->pWindRate = girlSweaterWindR;
    c->pAtset = girlSweaterAt;
    c->At_num = 6;
    c->Gravity = 10.0f;
    c->Rate = 0.7f;
    c->Bundle_num = 4;
    c->WindSin = 0.0f;
    c->Stretchy = 0.1f;
    c->Move_rate = 0.5f;
    c->pEm_at = 0;
    c->Flag = 0x100;
    c->pPtbl = 0;
    PenClothSet(pl, c, 100.0f);
}

// Sweater: the plain simulation.
void testSweaterMoveGirl(cModel* pl, CLOTH_INFO* c)
{
    PenClothMove(pl, c);
}

// Ashley's alternate costume ribbon: 12 links, 8 volumes, gravity 10, soft constraints.
void testRibbonSetGirl(cModel* pl, CLOTH_INFO* pCloth)
{
    pCloth->Num = 12;
    pCloth->pCloth = girlRibbonP;
    pCloth->pLeft = 0;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = girlRibbonUp;
    pCloth->pChild = girlRibbonDp;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->pMax = girlRibbonMax;
    pCloth->pWindSin = girlRibbonWindS;
    pCloth->pWindRate = girlRibbonWindR;
    pCloth->pAtset = girlRibbonAt;
    pCloth->At_num = 8;
    pCloth->Gravity = 10.0f;
    pCloth->Rate = 0.7f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 0.1f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x100;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Ribbon: the plain simulation.
void testRibbonMoveGirl(cModel* pl, CLOTH_INFO* pCloth)
{
    PenClothMove(pl, pCloth);
}

// One lapel of Ashley's alternate costume, rotated away from the body as the chest rises. A plain
// block, not do/while(0), because a loop note would make haifa pin the PRE copies behind the second
// lapel's first call. The inner block re-derives `pm1` so `pm1` itself dies in bb 0.
#define LAPEL_MOVE(no, pa, pb, lift, sy, sz)                                        \
    {                                                                               \
        f32 ang;                                                                    \
        p = pl->getPartsPtr(no);                                                    \
        PSMTXIdentity(p->l_mat);                                                 \
        TransMatrix(p->l_mat, &p->pos);                                          \
        PSMTXConcat(p->pParent->mat, p->l_mat, p->mat);                          \
        p->world.x = p->mat[0][3];                                               \
        p->world.y = p->mat[1][3];                                               \
        p->world.z = p->mat[2][3];                                               \
        PSMTXConcat(p->mat, rotm, pm1);                                             \
        PSMTXInverse(pm1, pinv);                                                    \
        a = pl->getPartsPtr(pa);                                                    \
        b = pl->getPartsPtr(pb);                                                    \
        PosToPos(&a->world, &b->world, pv, lapel_weight);                     \
        PSMTXMultVec(pinv, pv, pv);                                                 \
        v.y += lift;                                                                \
        if (v.y > 0.0f) {                                                           \
            ang = asinf(v.y / sqrtf(v.x * v.x + v.y * v.y + v.z * v.z));            \
        } else {                                                                    \
            ang = 0.0f;                                                             \
        }                                                                           \
        {                                                                           \
            f32 (*pm1)[4] = m1;                                                     \
            f32 (*pm3)[4] = m3;                                                      \
            Vec* pax = &axis;                                                       \
            rot.x = -ang * lapel_rate_x;                                            \
            rot.y = sy ang * lapel_rate_y;                                          \
            rot.z = sz ang * lapel_rate_z;                                          \
            PSMTXRotRad(p->l_mat, 'x', rot.x);                                   \
            TransMatrix(p->l_mat, &p->pos);                                      \
            PSMTXConcat(p->pParent->mat, p->l_mat, p->mat);                      \
            PSMTXConcat(p->mat, rotm, pm1);                                         \
            axis.x = 0.0f;                                                          \
            axis.y = 1.0f;                                                          \
            axis.z = 0.0f;                                                          \
            PSMTXMultVecSR(pm1, pax, pax);                                          \
            PSMTXRotAxisRad(pm3, pax, rot.y);                                       \
            PSMTXConcat(pm3, p->mat, p->mat);                                       \
            TransMatrix(p->mat, &p->world);                                      \
            PSMTXConcat(p->mat, rotm, pm1);                                         \
            axis.x = 0.0f;                                                          \
            axis.y = 0.0f;                                                          \
            axis.z = 1.0f;                                                          \
            PSMTXMultVecSR(pm1, pax, pax);                                          \
            PSMTXRotAxisRad(pm3, pax, rot.z);                                       \
            PSMTXConcat(pm3, p->mat, p->mat);                                       \
            TransMatrix(p->mat, &p->world);                                      \
        }                                                                           \
    }

// Ashley's alternate-costume lapels (parts 0x8D / 0x8E): each is tilted away from the chest by the
// angle the chest (weighted parts 7/8 and 0xD/0xE) rises above it, then bent about its Y and Z axes.
void girlLapelMove(cModel* pl)
{
    static f32 lapel_rr = 50.0f;
    static f32 lapel_rl = 50.0f;
    static char lapel_name[3] = "CH";
    static f32 lapel_rate_x = 1.3f;
    static f32 lapel_rate_y = 0.3f;
    static f32 lapel_rate_z = 0.6f;
    static f32 lapel_weight = 0.32f;
    Mtx rotm;
    Mtx m1;
    Mtx inv;
    Mtx m3;
    Vec v;
    Vec axis;
    Vec rot;
    cParts* p;
    cParts* a;
    cParts* b;
    f32 (*pm1)[4] = m1;
    f32 (*pinv)[4] = inv;
    Vec* pv = &v;

    PSMTXRotRad(rotm, 'x', 0.75049156f);
    pl->getPartsPtr(4);
    LAPEL_MOVE(0x8D, 7, 8, lapel_rr, -, -);
    {
        f32 (*pm1)[4] = m1;
        f32 (*pinv)[4] = inv;
        Vec* pv = &v;

        LAPEL_MOVE(0x8E, 0xD, 0xE, lapel_rl, +, +);
    }
}

// Luis's hair: 26 links.
void testHairSetLuis(cModel* pl, CLOTH_INFO* pCloth)
{
    pCloth->Num = 8;
    pCloth->pCloth = luisHairP;
    pCloth->pLeft = 0;
    pCloth->pRight = 0;
    pCloth->pUpLeft = 0;
    pCloth->pUpRight = 0;
    pCloth->pParent = luisHairUp;
    pCloth->pChild = luisHairDp;
    pCloth->pGravity = 0;
    pCloth->pRate = 0;
    pCloth->pMax = luisHairMax;
    pCloth->pWindSin = luisHairWindS;
    pCloth->pWindRate = luisHairWindR;
    pCloth->pAtset = luisHairAt;
    pCloth->At_num = 7;
    pCloth->Gravity = 15.0f;
    pCloth->Rate = 0.75f;
    pCloth->Bundle_num = 4;
    pCloth->WindSin = 0.0f;
    pCloth->Stretchy = 1.0f;
    pCloth->Move_rate = 0.5f;
    pCloth->pEm_at = 0;
    pCloth->Flag = 0x302;
    pCloth->pPtbl = 0;
    PenClothSet(pl, pCloth, 100.0f);
}

// Hair: the plain simulation.
void testHairMoveLuis(cModel* pl, CLOTH_INFO* pCloth)
{
    PenClothMove(pl, pCloth);
}

// The zero stores come out in source order because none of them is the zero's last use: `x54 = 0`
// is the last one (issued first). x44 is stored directly in both arms (jump2 folds the two `li`s
// into `li 10; beq; li 2` after reload, so nothing is hoisted above the zero stores).
void testDressSetAda(cModel* pl, CLOTH_INFO* c, int evt)
{
    c->Num = 12;
    c->pCloth = adaDress2P;
    c->pLeft = 0;
    c->pRight = 0;
    c->pUpLeft = 0;
    c->pUpRight = 0;
    c->pParent = adaDress2Up;
    c->pChild = adaDress2Dp;
    c->pGravity = 0;
    c->pRate = 0;
    c->pMax = adaDress2Max;
    c->pWindSin = adaDress2WindS;
    c->pWindRate = adaDress2WindR;
    c->pAtset = adaDress2At;
    c->At_num = 6;
    c->Gravity = 10.0f;
    c->Rate = 0.6f;
    c->Bundle_num = 4;   // PS2 stores 0; GC count kept as for the other chains
    c->WindSin = 0.0f;
    c->Stretchy = 1.0f;
    c->Move_rate = 0.5f;
    c->pEm_at = 0;
    c->Flag = 0x200;
    c->pPtbl = 0;
    PenClothSet(pl, c, 100.0f);
}

// Dress: Move3.
void testDressMoveAda(cModel* pl, CLOTH_INFO* c)
{
    PenClothMove3(pl, c);
}

// Ada's hair: 14 links, 6 volumes, Flag 0x302.
void testHairSetAda(cModel* pl, CLOTH_INFO* c)
{
    c->Num = 14;
    c->pCloth = adaHairP;
    c->pLeft = 0;
    c->pRight = 0;
    c->pUpLeft = 0;
    c->pUpRight = 0;
    c->pParent = adaHairUp;
    c->pChild = adaHairDp;
    c->pGravity = 0;
    c->pRate = 0;
    c->pWindSin = adaHairWindS;
    c->pWindRate = adaHairWindR;
    c->pMax = adaHairMax;
    c->pAtset = adaHairAt;
    c->At_num = 6;
    c->Gravity = 15.0f;
    c->Rate = 0.75f;
    c->Bundle_num = 4;
    c->WindSin = 0.0f;
    c->Stretchy = 1.0f;
    c->Move_rate = 0.5f;
    c->pEm_at = 0;
    c->Flag = 0x302;
    c->pPtbl = 0;
    PenClothSet(pl, c, 100.0f);
}

// Hair: the plain simulation.
void testHairMoveAda(cModel* pl, CLOTH_INFO* c)
{
    PenClothMove(pl, c);
}

// Ada's dress ribbon as a cObjChain (its own model bin/tpl, 22 links, 10 volumes, Flag 0x200) hung
// on parts 0x40 of the player. Returns 0 when the model data is missing.
cObjChain* AdaRibbonSet(cModel* pl, CLOTH_INFO* c, void* bin, void* tpl)
{
    cObjChain* chain;
    Vec pos;
    Vec rot;
    f32 zero;

    if (bin == 0 || tpl == 0) {
        return 0;
    }
    c->Num = 22;
    c->pCloth = adaRibbonP;
    c->pLeft = 0;
    c->pRight = 0;
    c->pUpLeft = 0;
    c->pUpRight = 0;
    c->pParent = adaRibbonUp;
    c->pChild = adaRibbonDp;
    c->pGravity = 0;
    c->pRate = 0;
    c->pMax = adaRibbonMax;
    c->Gravity = 10.0f;
    c->Rate = 0.8f;
    c->Bundle_num = 0;
    zero = 0.0f;
    c->Move_rate = 0.5f;
    c->Stretchy = 1.0f;
    c->pPtbl = 0;
    c->pWindSin = adaRibbonWindS;
    c->pWindRate = adaRibbonWindR;
    c->pAtset = adaRibbonAt;
    c->At_num = 10;
    c->Flag = 0x200;
    c->pEm_at = pl;
    c->WindSin = 0.0f;
    pos.x = 0.0f;
    pos.y = 0.0f;
    pos.z = 0.0f;
    rot.x = 0.0f;
    rot.y = 0.0f;
    rot.z = 0.0f;
    chain = SetChain(bin, tpl, &pos, &rot);
    chain->setChain(c);
    pos.x = 0.0f;
    pos.y = 0.0f;
    pos.z = 0.0f;
    chain->setParent(pl, 0x40, &pos, 0);
    return chain;
}
