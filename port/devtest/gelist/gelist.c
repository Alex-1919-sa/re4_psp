/* Does the GE run CALLed display lists from the upper 2 MB of the PSP-2000's eDRAM, and does it see a list block that a block
 * transfer in the same list has just written there? Run over psplink: `ldstart host0:/edram4.prx`, then
 * `ldstart host0:/gelist.prx`; results in host0:/run/gelist.txt. Every wait is bounded. */
#include <pspkernel.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <pspge.h>
#include <pspdmac.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("gelist", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

#define BONES 64          /* 16-word blocks: BOFS, 12 BONE, RET */
#define CALLS 3300        /* bone uploads of a village frame */
#define UPPER 0x04300000u /* past the first 2 MB */
static u32 __attribute__((aligned(64))) dlist[32 * 1024], blocks[BONES * 16], tint[BONES * 16], sub[16 * 1024];
static s16 __attribute__((aligned(16))) points[BONES][8];
static SceUID fd;
static char line[200];
static void out(const char *s) { sceIoWrite(fd, s, strlen(s)); }

static int wait_ge(void) /* 1 = finished within half a second */
{
    for (int i = 0; i < 500; i++) {
        if (!sceGuSync(GU_SYNC_FINISH, GU_SYNC_NOWAIT)) {
            return 1;
        }
        sceKernelDelayThread(1000);
    }
    return 0;
}
static int timed(const char *name) /* the list just built in sub */
{
    sceGuFinish();
    sceKernelDcacheWritebackInvalidateAll();
    sceGuStart(GU_DIRECT, dlist);
    sceGuCallList(sub);
    u32 t = sceKernelGetSystemTimeLow();
    sceGuFinish();
    while (sceGuSync(GU_SYNC_FINISH, GU_SYNC_NOWAIT) && sceKernelGetSystemTimeLow() - t < 500000) {
    }
    t = sceKernelGetSystemTimeLow() - t;
    snprintf(line, sizeof line, "%-40s %6u us\n", name, (unsigned)t);
    out(line);
    return t < 500000 && wait_ge();
}
static void call_blocks(u32 base)
{
    for (int i = 0; i < CALLS; i++) {
        sceGuCallList((void *)(base + (i * 7 % BONES) * 64));
    }
}
/* pixel i gets the colour of block i, each block passing through the same eDRAM address */
static int order_test(u32 scratch, int pad)
{
    u32 *fb = (u32 *)0x44000000;
    memset(fb, 0, BONES * 4);
    sceGuStart(GU_DIRECT, dlist);
    sceGuDrawBufferList(GU_PSM_8888, (void *)0, 512);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthMask(GU_TRUE);
    sceGuShadeModel(GU_FLAT);
    sceGuScissor(0, 0, 480, 272);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_LIGHTING);
    for (int i = 0; i < BONES; i++) {
        sceGuCopyImage(GU_PSM_8888, 0, 0, 16, 1, 16, tint + i * 16, 0, 0, 16, (void *)scratch);
        sceGuTexSync();
        for (int k = 0; k < pad; k++) {
            sceGuSendCommandi(0, 0); /* NOP */
        }
        sceGuCallList((void *)scratch);
        s16 *v = points[i];
        v[0] = i, v[1] = 0, v[2] = 0;
        v[3] = i + 1, v[4] = 1, v[5] = 0;
        sceKernelDcacheWritebackRange(v, 16);
        sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    }
    sceGuFinish();
    if (!wait_ge()) {
        return -1;
    }
    int bad = 0;
    for (int i = 0; i < BONES; i++) {
        bad += (fb[i] & 0xFFFFFF) != (tint[i * 16] & 0xFFFFFF);
    }
    return bad;
}
/* geometry_residency.inl gv_copy: any even address and size, 1 KB rows */
static void copy_even(u32 to, const void *from, u32 size)
{
    u32 a = (u32)from & 0x0FFFFFFF, units = (size + 1) / 2, shift = (a & 15) / 2;
    a &= ~15u;
    while (units) {
        u32 w = units < 512 ? units : 512, h = units < 512 ? 1 : units / 512;
        sceGuCopyImage(GU_PSM_5650, shift, 0, w, h, 512, (void *)a, 0, 0, 512, (void *)to);
        a += w * h * 2;
        to += w * h * 2;
        units -= w * h;
    }
}
static int copy_test(u32 to)
{
    static const u32 sizes[] = {2, 14, 30, 510, 1022, 1024, 1026, 3000, 9998, 40000};
    static u8 __attribute__((aligned(64))) from[40064];
    int bad = 0;
    for (u32 i = 0; i < sizeof from; i++) {
        from[i] = (u8)(i * 7 + (i >> 8) * 13);
    }
    sceKernelDcacheWritebackInvalidateAll();
    for (int shift = 0; shift < 16; shift += 2) {
        for (u32 q = 0; q < sizeof sizes / sizeof *sizes; q++) {
            memset((void *)(to | 0x40000000u), 0xEE, 40064);
            sceGuStart(GU_DIRECT, dlist);
            copy_even(to, from + shift, sizes[q]);
            sceGuTexSync();
            sceGuFinish();
            if (!wait_ge()) {
                return -1;
            }
            sceKernelDelayThread(1000);
            const u8 *got = (const u8 *)(to | 0x40000000u);
            bad += memcmp(got, from + shift, sizes[q]) != 0 || got[sizes[q]] != 0xEE;
        }
    }
    return bad;
}
static u32 seed = 12345;
static u32 rnd(u32 n) { return (seed = seed * 1664525u + 1013904223u) / 65536 % n; }
/* copies of any size to any 16-byte aligned place; sync: a TSYNC after each; busy: full-screen sprites drawn first */
static int cpu_mode; /* meanwhile the CPU 1 writes, 2 reads eDRAM uncached, 3 writes through its cache, 4 writes main RAM */
static int random_test(u32 to, int sync, int busy, int align)
{
    static u8 __attribute__((aligned(64))) from[100000];
    u32 a[6], b[6], n[6];
    sceGuStart(GU_DIRECT, dlist);
    if (busy) {
        static s16 __attribute__((aligned(16))) q[8] = {0, 0, 0, 480, 272, 0};
        sceKernelDcacheWritebackRange(q, 16);
        sceGuDrawBufferList(GU_PSM_8888, (void *)0, 512);
        sceGuEnable(GU_SCISSOR_TEST);
        sceGuScissor(0, 0, 480, 272);
        for (int i = 0; i < 8; i++) {
            sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, q);
        }
    }
    for (int i = 0; i < 6; i++) {
        a[i] = rnd(20000) * 2;
        b[i] = rnd(4000) * align;
        n[i] = rnd(4) ? 14 + rnd(3000) * 2 : rnd(25000) * 2 + 14;
        copy_even(to + b[i], from + a[i], n[i]);
        if (sync) {
            sceGuTexSync();
        }
    }
    sceGuTexSync();
    sceGuFinish();
    static u8 __attribute__((aligned(64))) other[16384];
    u32 t0 = sceKernelGetSystemTimeLow();
    while (cpu_mode && sceKernelGetSystemTimeLow() - t0 < 600) {
        void *vram = (void *)((to + 0x80000) | (cpu_mode == 3 ? 0 : 0x40000000u));
        if (cpu_mode == 2) {
            memcpy(other, vram, sizeof other);
        } else {
            memcpy(cpu_mode == 4 ? (void *)((u32)from + 80000) : vram, other, sizeof other);
        }
        if (cpu_mode == 3) {
            sceKernelDcacheWritebackInvalidateRange(vram, sizeof other);
        }
    }
    if (wait_ge()) {
        return 1;
    }
    for (int i = 0; i < 6; i++) {
        snprintf(line, sizeof line, "  hung: from ..%05x to %07x bytes %u\n", (unsigned)((u32)from + a[i]) & 0xFFFFF,
                 (unsigned)(to + b[i]), (unsigned)n[i]);
        out(line);
    }
    return 0;
}
/* CALLs to any word of a block in the eDRAM (bone palettes start 16 bytes into theirs, or are entered past the first word):
 * pixel i gets the colour of block i. */
static int call_offset_test(u32 at, u32 offset)
{
    u32 *fb = (u32 *)0x44000000, *to = (u32 *)((at + offset) | 0x40000000u);
    memset(fb, 0, BONES * 4);
    for (int i = 0; i < BONES; i++) {
        to[i * 16] = tint[i * 16], to[i * 16 + 1] = tint[i * 16 + 1], to[i * 16 + 2] = tint[i * 16 + 2];
    }
    __asm__ volatile("sync");
    sceGuStart(GU_DIRECT, dlist);
    sceGuDrawBufferList(GU_PSM_8888, (void *)0, 512);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuScissor(0, 0, 480, 272);
    sceGuShadeModel(GU_FLAT);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_LIGHTING);
    for (int i = 0; i < BONES; i++) {
        s16 *v = points[i];
        v[0] = i, v[1] = 0, v[2] = 0, v[3] = i + 1, v[4] = 1, v[5] = 0;
        sceGuCallList((void *)(at + offset + i * 64));
        sceGuDrawArray(GU_SPRITES, GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, v);
    }
    sceKernelDcacheWritebackAll();
    sceGuFinish();
    if (!wait_ge()) {
        return -1;
    }
    int bad = 0;
    for (int i = 0; i < BONES; i++) {
        bad += (fb[i] & 0xFFFFFF) != (tint[i * 16] & 0xFFFFFF);
    }
    return bad;
}
/* main RAM to the eDRAM by the firmware's DMA, against the CPU */
static void dma_test(u32 to)
{
    static const u32 sizes[] = {1040, 16384, 65536, 98304};
    static u32 __attribute__((aligned(64))) from[98304 / 4];
    for (u32 q = 0; q < 4; q++) {
        u32 n = sizes[q], wrong = 0, us[2];
        for (int cpu = 0; cpu < 2; cpu++) {
            for (u32 i = 0; i < n / 4; i++) {
                from[i] = i * 2654435761u ^ (n + cpu);
            }
            sceKernelDcacheWritebackInvalidateAll();
            u32 t = sceKernelGetSystemTimeLow();
            if (cpu) {
                memcpy((void *)(to | 0x40000000u), from, n);
            } else {
                wrong += sceDmacMemcpy((void *)to, from, n) < 0;
            }
            us[cpu] = sceKernelGetSystemTimeLow() - t;
            for (u32 i = 0; i < n / 4; i++) {
                wrong += ((volatile u32 *)(to | 0x40000000u))[i] != from[i];
            }
        }
        snprintf(line, sizeof line, "to eDRAM %6u bytes: DMA %5u us, CPU %5u us, %u wrong\n", (unsigned)n, (unsigned)us[0],
                 (unsigned)us[1], (unsigned)wrong);
        out(line);
    }
}
/* skinned triangles with the game's bone palettes (blocks 16 bytes into the buffer, slots other than block % 8 entered past the
 * block's first word): the picture with the blocks in main RAM against the one with a DMA copy of them in the eDRAM.
 * way 0: one after the other; 1: vertices in the eDRAM too; 2: the CPU writes main RAM meanwhile */
#define SKINS 512
static u32 rnd(u32 n);
static int skin_test(u32 at, int way, int loops)
{
    static struct { u8 w[4]; s16 x, y, z, pad; } __attribute__((aligned(16))) tri[SKINS][24];
    static u32 __attribute__((aligned(64))) palette[4 + 256 * 16 + 12], picture[2][64 * 512], junk[16384];
    static u8 bones[SKINS][4];
    int bad = 0;
    for (int l = 0; l < loops; l++) {
        for (int i = 0; i < 256; i++) {
            u32 *b = palette + 4 + i * 16;
            float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, (rnd(200) - 100.0f) / 100, (rnd(120) - 60.0f) / 100, 0};
            b[0] = 0x2A000000u | i % 8 * 12;
            for (int k = 0; k < 12; k++) {
                union { float f; u32 u; } v = {m[k]};
                b[1 + k] = 0x2B000000u | v.u >> 8;
            }
            b[13] = 0x0B000000u;
            b[14] = b[15] = 0;
        }
        for (int i = 0; i < SKINS; i++) {
            for (int j = 0; j < 4; j++) {
                bones[i][j] = rnd(256);
            }
            for (int v = 0; v < 24; v++) {
                for (int j = 0; j < 4; j++) {
                    tri[i][v].w[j] = 32;
                }
                tri[i][v].x = (rnd(200) - 100) * 80, tri[i][v].y = (rnd(200) - 100) * 80, tri[i][v].z = 0;
            }
        }
        sceKernelDcacheWritebackAll();
        if (sceDmacMemcpy((void *)at, palette, sizeof palette) < 0) {
            return -1;
        }
        if (way == 1) {
            memcpy((void *)((at + 0x8000) | 0x40000000u), tri, sizeof tri);
            __asm__ volatile("sync");
        }
        for (int e = 0; e < 2; e++) {
            u32 from = (e ? at : (u32)palette) + 16;
            sceGuStart(GU_DIRECT, dlist);
            sceGuDrawBufferList(GU_PSM_8888, (void *)0, 512);
            sceGuEnable(GU_SCISSOR_TEST);
            sceGuScissor(0, 0, 480, 272);
            sceGuOffset(2048 - 240, 2048 - 136);
            sceGuViewport(2048, 2048, 480, 272);
            sceGuDisable(GU_TEXTURE_2D);
            sceGuDisable(GU_DEPTH_TEST);
            sceGuDisable(GU_CULL_FACE);
            sceGuDisable(GU_BLEND);
            sceGuDisable(GU_LIGHTING);
            sceGuClearColor(0);
            sceGuClear(GU_COLOR_BUFFER_BIT);
            ScePspFMatrix4 I;
            gumLoadIdentity(&I);
            sceGuSetMatrix(GU_PROJECTION, &I);
            sceGuSetMatrix(GU_VIEW, &I);
            sceGuSetMatrix(GU_MODEL, &I);
            for (int i = 0; i < SKINS; i++) {
                for (int j = 0; j < 4; j++) {
                    u32 mi = bones[i][j], block = from + mi * 64;
                    if (mi % 8 != (u32)j) {
                        sceGuSendCommandi(0x2A, j * 12);
                        block += 4;
                    }
                    sceGuCallList((void *)block);
                }
                sceGuColor(0xFF000000u | i * 0x030507u);
                sceGuDrawArray(GU_TRIANGLES, GU_WEIGHTS(4) | GU_WEIGHT_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D, 24, 0,
                               way == 1 ? (u8 *)(at + 0x8000) + i * sizeof tri[0] : (u8 *)tri[i]);
            }
            sceGuFinish();
            for (int k = 0; way == 2 && k < 6; k++) {
                memset(junk, k, sizeof junk);
            }
            if (!wait_ge()) {
                return -1;
            }
            memcpy(picture[e], (void *)(0x44000000u + 100 * 512 * 4), sizeof picture[0]);
        }
        u32 differ = 0;
        for (u32 k = 0; k < 64 * 512; k++) {
            differ += picture[0][k] != picture[1][k];
        }
        bad += differ != 0;
        if (differ && bad < 4) {
            snprintf(line, sizeof line, "  picture %d: %u pixels differ, eDRAM copy %s\n", l, (unsigned)differ,
                     memcmp((void *)(at | 0x40000000u), palette, sizeof palette) ? "WRONG" : "right");
            out(line);
        }
    }
    return bad;
}
/* the same as the game's skin packets: a list that calls the bone blocks and, per batch, a draw block that jumps to its strips.
 * Only some of the 8 slots change between batches, and batches are small.
 * way bit 0: vertices in the eDRAM, bit 1: `pad` NOPs after each bone CALL, bit 2: before each draw block */
static int packet_test(u32 at, int way, int pad, int spread, int loops)
{
    static struct { u8 w[8]; s8 n[4]; s16 x, y, z; } __attribute__((aligned(16))) vert[SKINS * 32];
    static u32 __attribute__((aligned(64))) palette[4 + 256 * 16 + 12], picture[2][160 * 512], packet[2][64 * 1024],
        draw[SKINS][8], strips[SKINS][8], junk[32768];
    int bad = 0;
    for (int l = 0; l < loops; l++) {
        for (int i = 0; i < 256; i++) {
            u32 *b = palette + 4 + i * 16;
            float m[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, (rnd(200) - 100.0f) / 100, (rnd(200) - 100.0f) / 100, 0};
            b[0] = 0x2A000000u | i % 8 * 12;
            for (int k = 0; k < 12; k++) {
                union { float f; u32 u; } v = {m[k]};
                b[1 + k] = 0x2B000000u | v.u >> 8;
            }
            b[13] = 0x0B000000u;
            b[14] = b[15] = 0;
        }
        u32 slot[SKINS][8];
        for (int i = 0; i < SKINS; i++) {
            u32 change = i ? rnd(256) & rnd(256) : 255, n = 0;
            for (int j = 0; j < 8; j++) {
                slot[i][j] = change >> j & 1 ? (rnd(4) ? rnd(32) * 8 + j : rnd(256)) : ~0u;
            }
            for (int k = 0; k < 2; k++) {
                u32 c = 3 + rnd(6);
                strips[i][k] = 0x04040000u | c;
                n += c;
            }
            strips[i][2] = 0x0B000000u;
            for (u32 v = 0; v < n; v++) {
                int a = rnd(8), b = rnd(8), w = 1 + rnd(127);
                memset(&vert[i * 32 + v], 0, sizeof *vert);
                vert[i * 32 + v].w[a] += w;
                vert[i * 32 + v].w[b] += 128 - w;
                vert[i * 32 + v].x = ((int)rnd(200) - 100) * spread, vert[i * 32 + v].y = ((int)rnd(200) - 100) * spread;
                vert[i * 32 + v].n[2] = 127;
            }
            u32 va = way & 1 ? at + 0x8000 + i * 32 * sizeof *vert : (u32)&vert[i * 32], pa = (u32)strips[i];
            u32 *d = draw[i];
            d[0] = 0x12000000u | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D | GU_WEIGHTS(8) | GU_WEIGHT_8BIT;
            d[1] = d[2] = 0;
            d[3] = 0x10000000u | (va >> 8 & 0xF0000), d[4] = 0x01000000u | (va & 0xFFFFFF);
            d[5] = 0x10000000u | (pa >> 8 & 0xF0000), d[6] = 0x08000000u | (pa & 0xFFFFFF);
            d[7] = 0;
        }
        for (int e = 0; e < 2; e++) {
            u32 from = (e ? at : (u32)palette) + 16, *o = packet[e];
            for (int i = 0; i < SKINS; i++) {
                for (u32 j = 0; j < 8; j++) {
                    if (slot[i][j] == ~0u) {
                        continue;
                    }
                    u32 block = from + slot[i][j] * 64;
                    if (slot[i][j] % 8 != j) {
                        *o++ = 0x2A000000u | j * 12;
                        block += 4;
                    }
                    *o++ = 0x10000000u | (block >> 8 & 0xF0000);
                    *o++ = 0x0A000000u | (block & 0xFFFFFF);
                    for (int k = 0; way & 2 && k < pad; k++) {
                        *o++ = 0;
                    }
                }
                *o++ = 0x55000000u | i * 0x030507u % 0xFFFFFF;
                *o++ = 0x580000FFu;
                for (int k = 0; way & 4 && k < pad; k++) {
                    *o++ = 0;
                }
                *o++ = 0x10000000u | ((u32)draw[i] >> 8 & 0xF0000);
                *o++ = 0x0A000000u | ((u32)draw[i] & 0xFFFFFF);
            }
            *o = 0x0B000000u;
        }
        sceKernelDcacheWritebackAll();
        if (sceDmacMemcpy((void *)at, palette, sizeof palette) < 0) {
            return -1;
        }
        memcpy((void *)((at + 0x8000) | 0x40000000u), vert, sizeof vert);
        __asm__ volatile("sync");
        for (int e = 0; e < 2; e++) {
            sceGuStart(GU_DIRECT, dlist);
            sceGuDrawBufferList(GU_PSM_8888, (void *)0, 512);
            sceGuEnable(GU_SCISSOR_TEST);
            sceGuScissor(0, 0, 480, 272);
            sceGuOffset(2048 - 240, 2048 - 136);
            sceGuViewport(2048, 2048, 480, 272);
            sceGuDisable(GU_TEXTURE_2D);
            sceGuDisable(GU_DEPTH_TEST);
            sceGuDisable(GU_CULL_FACE);
            sceGuDisable(GU_BLEND);
            if (way & 8) {
                static const ScePspFVector3 light = {0, 0, 1};
                sceGuEnable(GU_LIGHTING);
                sceGuAmbient(0xFFFFFFFF);
                for (int k = 0; k < 4; k++) {
                    sceGuEnable(GU_LIGHT0 + k);
                    sceGuLight(k, GU_DIRECTIONAL, GU_DIFFUSE_AND_SPECULAR, &light);
                    sceGuLightColor(k, GU_DIFFUSE, 0xFF202020);
                    sceGuLightColor(k, GU_SPECULAR, 0xFF202020);
                }
            } else {
                sceGuDisable(GU_LIGHTING);
            }
            sceGuShadeModel(GU_FLAT);
            sceGuClearColor(0);
            sceGuClear(GU_COLOR_BUFFER_BIT);
            ScePspFMatrix4 I;
            gumLoadIdentity(&I);
            sceGuSetMatrix(GU_PROJECTION, &I);
            sceGuSetMatrix(GU_VIEW, &I);
            sceGuSetMatrix(GU_MODEL, &I);
            sceGuCallList(packet[e]);
            sceGuFinish();
            for (int k = 0; way & 16 && k < 4; k++) {
                memset(junk, k, sizeof junk);
            }
            if (!wait_ge()) {
                return -1;
            }
            memcpy(picture[e], (void *)(0x44000000u + 60 * 512 * 4), sizeof picture[0]);
        }
        u32 differ = 0;
        for (u32 k = 0; k < 160 * 512; k++) {
            differ += picture[0][k] != picture[1][k];
        }
        bad += differ != 0;
        if (differ && bad < 3) {
            snprintf(line, sizeof line, "  picture %d: %u pixels differ\n", l, (unsigned)differ);
            out(line);
        }
    }
    return bad;
}
int main(int argc, char **argv) /* any argument: the long tests with block transfers too */
{
    fd = sceIoOpen("host0:/run/gelist.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (fd < 0) {
        return 0;
    }
    scePowerSetClockFrequency(333, 333, 166);
    snprintf(line, sizeof line, "eDRAM %x bytes\n", sceGeEdramGetSize());
    out(line);
    u32 upper = sceGeEdramGetSize() >= 0x400000 ? UPPER : 0x04180000u;
    for (int b = 0; b < BONES; b++) {
        u32 *p = blocks + b * 16;
        *p++ = 0x2A000000u | (b % 8) * 12;
        for (int k = 0; k < 12; k++) {
            *p++ = 0x2B000000u | (k % 4 == 0 ? 0x3F8000u : 0);
        }
        *p = 0x0B000000u;
        tint[b * 16] = 0x55000000u | (b * 0x030507 + 0x101010); /* material ambient: the colour of vertices without one */
        tint[b * 16 + 1] = 0x580000FFu;
        tint[b * 16 + 2] = 0x0B000000u;
    }
    memcpy((void *)(upper | 0x40000000u), blocks, sizeof blocks);
    sceKernelDcacheWritebackInvalidateAll();
    sceGuInit();
    int ok = 1;
    dma_test(upper + 0x8000);
    for (u32 k = 0; k < 32 && ok; k++) {
        u32 offset = k * 4 % 64; int bad = call_offset_test(upper + 0x6000, offset);
        snprintf(line, sizeof line, "CALL %2u bytes into a cache line: %d of %d wrong\n", (unsigned)offset, bad, BONES);
        out(line);
        ok = bad >= 0;
    }
    for (int r = 0; r < 3 && ok; r++) {
        sceGuStart(GU_CALL, sub);
        call_blocks((u32)blocks);
        ok = timed("3300 bone blocks, main RAM");
        if (ok) {
            sceGuStart(GU_CALL, sub);
            call_blocks(upper);
            ok = timed("3300 bone blocks, upper eDRAM");
        }
    }
    /* bit 3: four lights, bit 4: the CPU writes main RAM meanwhile */
    static const u8 tests[][3] = {{1, 0, 80}, {0, 0, 4}, {1, 0, 4}, {9, 0, 4}, {25, 0, 4}, {24, 0, 4}, {24, 0, 1}, {25, 0, 1}, {17, 0, 1}};
    for (u32 q = 0; q < sizeof tests / 3 && ok; q++) {
        int bad = packet_test(upper + 0x20000, tests[q][0], tests[q][1], tests[q][2], 12);
        snprintf(line, sizeof line, "skin packets, way %d, size %d: %d of 12 pictures differ\n", tests[q][0], tests[q][2], bad);
        out(line);
        ok = bad >= 0;
    }
    for (int way = 0; way < 3 && ok; way++) {
        int bad = skin_test(upper + 0x20000, way, 10);
        snprintf(line, sizeof line, "skinned triangles, way %d: %d of 10 pictures differ\n", way, bad);
        out(line);
        ok = bad >= 0;
    }
    int all = argc > 1;
    if (ok && all) {
        sceGuStart(GU_CALL, sub);
        for (int i = 0; i < 20; i++) {
            sceGuCopyImage(GU_PSM_8888, 0, 0, 16, BONES, 16, blocks, 0, 0, 16, (void *)(upper + 0x2000));
            sceGuTexSync();
        }
        ok = timed("20 block transfers of 4 KB");
    }
    if (ok && all) {
        snprintf(line, sizeof line, "copies from even addresses: %d of 80 wrong\n", copy_test(upper + 0x8000));
        out(line);
        static const u8 pads[] = {0, 2, 4, 6, 8, 12, 16, 24, 32, 48, 64, 128};
        for (u32 q = 0; q < sizeof pads; q++) {
            int bad = 0;
            for (int r = 0; r < 20; r++) {
                bad += order_test(upper + 0x4000, pads[q]);
            }
            snprintf(line, sizeof line, "replaced blocks, %3d NOPs between: %d of %d wrong\n", pads[q], bad, 20 * BONES);
            out(line);
        }
    }
    for (int t = 0; t < 16 && ok && all; t++) {
        static const u8 modes[] = {0, 4, 3, 2, 1};
        int sync = !(t & 1), busy = t >> 1 & 1;
        cpu_mode = modes[1 + (t >> 2)];
        snprintf(line, sizeof line, "random copies, wait after each %d, drawing %d, CPU mode %d: ", sync, busy, cpu_mode);
        out(line);
        int r = 0;
        for (; r < 300 && ok; r++) {
            ok = random_test(upper + 0x10000, sync, busy, 16);
        }
        snprintf(line, sizeof line, "%d lists %s\n", r, ok ? "ok" : "HUNG");
        out(line);
    }
    out(ok ? "gelist: done\n" : "gelist: the GE did not finish\n");
    sceIoClose(fd);
    sceGuTerm();
    return 0;
}
