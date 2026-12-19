/* GE micro-benchmark for the real PSP: what a vertex, a draw and a pixel cost, in the vertex format the port
 * uses (u16 texcoords, s8 normals, s16 positions, u8 weights). Run over psplink with no game: `ldstart
 * host0:/gebench.prx`; results go to host0:/run/gebench.txt. Each case is built into a CALL list first, then timed
 * alone (sceGuFinish .. sceGuSync). Vertex cases draw through a 1-pixel scissor (no fill); fill cases draw full-screen
 * layers in 2D mode. */
#include <pspkernel.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspge.h>
#include <pspiofilemgr.h>
#include <psprtc.h>
#include <psppower.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("gebench", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(12 * 1024);

#define GW 100 /* grid vertices per side: 9801 quads, 19602 triangles */
#define NV (GW * GW)
#define NT ((GW - 1) * (GW - 1) * 2)
static u32 __attribute__((aligned(64))) dlist[64 * 1024];
static u32 __attribute__((aligned(64))) sub[256 * 1024];
static SceUID fd;
static char line[256];
static int fill_tex, fill_fb16, fill_blend, fill_minify;

static void out(const char *s) { sceIoWrite(fd, s, strlen(s)); }
static u32 now(void) { return sceKernelGetSystemTimeLow(); }

static u8 *vbuf[9]; /* per weight count 0..8: NV vertices */
static u32 vstride[9];
/* indexed list (NT*3), indexed strip (rows joined by degenerates) */
static u16 *ilist, *istrip;
static u32 nstrip;
/* the list expanded (no index), weights 0 */
static u8 *vexp, *vexpw[9], *vsexp;
static u16 *ismall; /* the list again, reused for many small draws */
static u8 tex4[128 * 64] __attribute__((aligned(16)));
static u32 clut[16] __attribute__((aligned(16)));

static void make_mesh(void)
{
    for (int nw = 0; nw <= 8; nw++) {
        u32 wb = nw ? (nw + 1) & ~1u : 0, st = wb + 14;
        vstride[nw] = st;
        u8 *b = vbuf[nw] = memalign(16, NV * st);
        for (int y = 0; y < GW; y++) {
            for (int x = 0; x < GW; x++) {
                u8 *v = b + (y * GW + x) * st;
                memset(v, 0, st);
                if (nw) {
                    v[(x + y) % nw] = 128;
                }
                u16 *uv = (u16 *)(v + wb);
                uv[0] = x * 655;
                uv[1] = y * 655;
                s8 *n = (s8 *)(v + wb + 4);
                n[0] = 0;
                n[1] = 0;
                n[2] = 127;
                s16 *p = (s16 *)(v + wb + 8);
                p[0] = (s16)(-29000 + x * 58000 / (GW - 1));
                p[1] = (s16)(-29000 + y * 58000 / (GW - 1));
                p[2] = 0;
            }
        }
        sceKernelDcacheWritebackRange(b, NV * st);
    }
    ilist = memalign(16, NT * 3 * 2);
    u32 k = 0;
    for (int y = 0; y < GW - 1; y++) {
        for (int x = 0; x < GW - 1; x++) {
            u16 a = y * GW + x, b = a + 1, c = a + GW, d = c + 1;
            ilist[k++] = a;
            ilist[k++] = c;
            ilist[k++] = b;
            ilist[k++] = b;
            ilist[k++] = c;
            ilist[k++] = d;
        }
    }
    istrip = memalign(16, (GW * 2 + 4) * GW * 2);
    k = 0;
    for (int y = 0; y < GW - 1; y++) {
        if (y) {
            istrip[k] = istrip[k - 1];
            k++;
            istrip[k++] = y * GW;
        }
        for (int x = 0; x < GW; x++) {
            istrip[k++] = y * GW + x;
            istrip[k++] = (y + 1) * GW + x;
        }
    }
    nstrip = k;
    vexp = memalign(16, NT * 3 * 14);
    for (u32 i = 0; i < NT * 3; i++) {
        memcpy(vexp + i * 14, vbuf[0] + ilist[i] * 14, 14);
    }
    for (int nw = 1; nw <= 8; nw *= 2) {
        u32 st = vstride[nw];
        vexpw[nw] = memalign(16, NT * 3 * st);
        for (u32 i = 0; i < NT * 3; i++) {
            memcpy(vexpw[nw] + i * st, vbuf[nw] + ilist[i] * st, st);
        }
        sceKernelDcacheWritebackRange(vexpw[nw], NT * 3 * st);
    }
    vsexp = memalign(16, nstrip * 14);
    for (u32 i = 0; i < nstrip; i++) {
        memcpy(vsexp + i * 14, vbuf[0] + istrip[i] * 14, 14);
    }
    sceKernelDcacheWritebackRange(vsexp, nstrip * 14);
    sceKernelDcacheWritebackRange(ilist, NT * 6);
    sceKernelDcacheWritebackRange(istrip, nstrip * 2);
    sceKernelDcacheWritebackRange(vexp, NT * 3 * 14);
    for (int i = 0; i < 128 * 64; i++) {
        tex4[i] = (u8)(i * 37 + (i >> 7) * 11);
    }
    for (int i = 0; i < 16; i++) {
        clut[i] = 0xFF000000u | (i * 0x111111u);
    }
    sceKernelDcacheWritebackRange(tex4, sizeof tex4);
    sceKernelDcacheWritebackRange(clut, sizeof clut);
}

/* GE state common to the cases */
static void base_state(int fill)
{
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, 512);
    sceGuDepthBuffer((void *)0x88000, 512);
    sceGuOffset(2048 - 240, 2048 - 136);
    sceGuViewport(2048, 2048, 480, 272);
    sceGuDepthRange(65535, 0);
    sceGuEnable(GU_SCISSOR_TEST);
    if (fill) {
        sceGuScissor(0, 0, 480, 272);
        sceGuClearDepth(0);
        sceGuClear(GU_DEPTH_BUFFER_BIT);
    } else {
        sceGuScissor(0, 0, 1, 1);
    }
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(2, clut);
    sceGuTexMode(GU_PSM_T4, 0, 0, 1);
    sceGuTexImage(0, 128, 128, 128, tex4);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0, 0);
    sceGuColor(0xFFFFFFFF);
    sceGuSetMatrix(GU_PROJECTION, &(ScePspFMatrix4){{2, 0, 0, 0}, {0, 2, 0, 0}, {0, 0, -0.5f, 0}, {0, 0, 0.5f, 1}});
    ScePspFMatrix4 id = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    sceGuSetMatrix(GU_VIEW, &id);
    sceGuSetMatrix(GU_MODEL, &id);
    for (int i = 0; i < 8; i++) {
        sceGuBoneMatrix(i, &id);
    }
}
static void lights(int n, int point)
{
    if (!n) {
        sceGuDisable(GU_LIGHTING);
        return;
    }
    sceGuEnable(GU_LIGHTING);
    sceGuAmbient(0xFF202020);
    for (int i = 0; i < 4; i++) {
        if (i >= n) {
            sceGuDisable(GU_LIGHT0 + i);
            continue;
        }
        ScePspFVector3 p = {0.2f * i - 0.3f, 0.1f, 0.5f};
        sceGuLight(i, point ? GU_POINTLIGHT : GU_DIRECTIONAL, GU_DIFFUSE, &p);
        sceGuLightColor(i, GU_DIFFUSE, 0xFF808080);
        sceGuLightAtt(i, 1.0f, 0.1f, 0.01f);
        sceGuEnable(GU_LIGHT0 + i);
    }
}

typedef void (*Body)(int arg);
static u32 run(const char *name, Body f, int arg, int fill, u32 nvert)
{
    u32 best = ~0u;
    for (int rep = 0; rep < 5; rep++) {
        sceGuStart(GU_CALL, sub);
        f(arg);
        sceGuFinish();
        sceKernelDcacheWritebackAll();
        sceGuStart(GU_DIRECT, dlist);
        base_state(fill);
        sceGuFinish();
        sceGuSync(0, 0); /* state set, GE idle */
        sceGuStart(GU_DIRECT, dlist);
        sceGuCallList(sub);
        u32 t0 = now();
        sceGuFinish();
        sceGuSync(0, 0);
        u32 t = now() - t0;
        if (t < best) {
            best = t;
        }
    }
    snprintf(line, sizeof line, "%-44s %7u us", name, best);
    out(line);
    if (nvert) {
        snprintf(line, sizeof line, "  %6u verts  %5u ns/vert", nvert, (u32)((u64)best * 1000 / nvert));
        out(line);
    }
    out("\n");
    return best;
}

#define VT(nw)                                                               \
    (GU_TEXTURE_16BIT | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D | \
     ((nw) ? GU_WEIGHTS(nw) | GU_WEIGHT_8BIT : 0))
static void b_ilist(int nw) { sceGuDrawArray(GU_TRIANGLES, VT(nw) | GU_INDEX_16BIT, NT * 3, ilist, vbuf[nw]); }
static void b_istrip(int nw) { sceGuDrawArray(GU_TRIANGLE_STRIP, VT(nw) | GU_INDEX_16BIT, nstrip, istrip, vbuf[nw]); }
static void b_list(int nw) { sceGuDrawArray(GU_TRIANGLES, VT(nw), NT * 3, 0, nw ? vexpw[nw] : vexp); }
static void b_strip(int nw)
{
    (void)nw;
    sceGuDrawArray(GU_TRIANGLE_STRIP, VT(0), nstrip, 0, vsexp);
}
static void b_ulit(int a)
{
    lights(a & 7, a >> 3);
    b_list(0);
    lights(0, 0);
}
static void b_tfill(int strip) /* the grid scaled to just cover the screen, drawn once */
{
    ScePspFMatrix4 m = {{0.6f, 0, 0, 0}, {0, 0.6f, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    sceGuSetMatrix(GU_MODEL, &m);
    if (fill_fb16) {
        sceGuDrawBufferList(GU_PSM_5650, (void *)0, 512);
    }
    if (strip) {
        b_strip(0);
    } else {
        b_list(0);
    }
}
static void b_usmall(int per)
{
    for (u32 i = 0; i < NT * 3; i += per) {
        sceGuDrawArray(GU_TRIANGLES, VT(1), per, 0, vexpw[1] + i * vstride[1]);
    }
}
static void b_ilist_vram(int nw)
{
    (void)nw;
    u8 *vv = (u8 *)0x44110000;
    u16 *iv = (u16 *)(0x44110000 + ((NV * 14 + 63) & ~63));
    sceGuDrawArray(GU_TRIANGLES, VT(0) | GU_INDEX_16BIT, NT * 3, (void *)((u32)iv & ~0x40000000u),
                   (void *)((u32)vv & ~0x40000000u));
}
static void b_small(int per) /* the same triangles in draws of `per` indices */
{
    for (u32 i = 0; i < NT * 3; i += per) {
        sceGuDrawArray(GU_TRIANGLES, VT(1) | GU_INDEX_16BIT, per, ilist + i, vbuf[1]);
    }
}
static void b_lit(int a)
{
    lights(a & 7, a >> 3);
    b_ilist(0);
    lights(0, 0);
}
static void b_lit_strip(int a)
{
    lights(a & 7, a >> 3);
    b_istrip(0);
    lights(0, 0);
}
static void b_bones(int n) /* bone matrix uploads only: n x 8 matrices */
{
    ScePspFMatrix4 id = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < 8; j++) {
            sceGuBoneMatrix(j, &id);
        }
    }
}
/* fill: `layers` full-screen quads, 2D, depth test on (each layer nearer) */

static void b_fill(int layers)
{
    if (fill_fb16) {
        sceGuDrawBufferList(GU_PSM_5650, (void *)0, 512);
    }
    if (!fill_tex) {
        sceGuDisable(GU_TEXTURE_2D);
    }
    if (fill_tex == 2) {
        sceGuTexMode(GU_PSM_T4, 0, 0, 0);
    }
    if (fill_blend) {
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    }
    struct V {
        u16 u, v;
        u16 x, y, z;
    } *q = sceGuGetMemory(layers * 2 * sizeof(struct V));
    u16 tu = fill_minify ? 128 * 16 : 128;
    for (int l = 0; l < layers; l++) {
        struct V *v = q + l * 2;
        v[0] = (struct V){0, 0, 0, 0, (u16)(1000 + l * 100)};
        v[1] = (struct V){tu, tu, 480, 272, (u16)(1000 + l * 100)};
    }
    for (int l = 0; l < layers; l++) {
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, q + l * 2);
    }
}

static u32 att_px(float k0, u32 lc)
{
    sceGuStart(GU_DIRECT, dlist);
    base_state(1);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuClearColor(0);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuEnable(GU_LIGHTING);
    sceGuAmbient(0xFF000000);
    sceGuModelColor(0, 0xFFFFFFFF, 0xFFFFFFFF, 0);
    ScePspFVector3 p = {0, 0, 0.5f};
    sceGuLight(0, GU_POINTLIGHT, GU_DIFFUSE, &p);
    sceGuLightColor(0, GU_DIFFUSE, lc);
    sceGuLightAtt(0, k0, 0, 0);
    sceGuEnable(GU_LIGHT0);
    sceGuDisable(GU_LIGHT1);
    sceGuDisable(GU_LIGHT2);
    sceGuDisable(GU_LIGHT3);
    b_list(0);
    sceGuDisable(GU_LIGHTING);
    sceGuFinish();
    sceGuSync(0, 0);
    return *(volatile u32 *)(0x44000000 + (136 * 512 + 240) * 4);
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    fd = sceIoOpen("host0:/run/gebench.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (fd < 0) {
        return 0;
    }
    scePowerSetClockFrequency(333, 333, 166);
    out("gebench: GE costs on this PSP (best of 3, sceGuSync timed)\n");
    make_mesh();
    memcpy((void *)0x44110000, vbuf[0], NV * 14);
    memcpy((void *)(0x44110000 + ((NV * 14 + 63) & ~63)), ilist, NT * 6);
    sceGuInit();
    sceGuStart(GU_DIRECT, dlist);
    base_state(0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceGuDisplay(GU_TRUE);

    out("-- vertex path (1-pixel scissor, textured T4, no light)\n");
    run("indexed list, RAM", b_ilist, 0, 0, NT * 3);
    run("indexed list, VRAM", b_ilist_vram, 0, 0, NT * 3);
    run("unindexed list, RAM", b_list, 0, 0, NT * 3);
    run("indexed strip, RAM", b_istrip, 0, 0, nstrip);
    for (int nw = 1; nw <= 8; nw *= 2) {
        snprintf(line, sizeof line, "indexed list, %d weights", nw);
        run(line, b_ilist, nw, 0, NT * 3);
    }
    run("indexed strip, 1 weight", b_istrip, 1, 0, nstrip);
    out("-- unindexed\n");
    run("unindexed strip, RAM", b_strip, 0, 0, nstrip);
    for (int nw = 1; nw <= 8; nw *= 2) {
        snprintf(line, sizeof line, "unindexed list, %d weights", nw);
        run(line, b_list, nw, 0, NT * 3);
    }
    run("unindexed draws of 6 verts, 1 weight", b_usmall, 6, 0, NT * 3);
    run("unindexed draws of 54 verts, 1 weight", b_usmall, 54, 0, NT * 3);
    for (int n = 2; n <= 4; n += 2) {
        snprintf(line, sizeof line, "unindexed, %d point", n);
        run(line, b_ulit, n | 8, 0, NT * 3);
    }
    for (int n = 2; n <= 4; n += 2) {
        snprintf(line, sizeof line, "unindexed, %d directional", n);
        run(line, b_ulit, n, 0, NT * 3);
    }
    out("-- triangle fill: the grid covering the screen once (19.6k tris)\n");
    fill_tex = 1;
    fill_fb16 = 0;
    run("unindexed list, 8888", b_tfill, 0, 1, NT * 3);
    run("unindexed strip, 8888", b_tfill, 1, 1, nstrip);
    fill_fb16 = 1;
    run("unindexed list, 565", b_tfill, 0, 1, NT * 3);
    run("unindexed strip, 565", b_tfill, 1, 1, nstrip);
    fill_fb16 = 0;
    {
        u32 a = att_px(1.0f, 0xFF606060), b = att_px(0.5f, 0xFF606060), c = att_px(0.25f, 0xFF404040);
        snprintf(line, sizeof line,
                 "attenuation: k0 1 colour 60 -> %08lx, k0 0.5 colour 60 -> %08lx, k0 0.25 colour 40 -> %08lx\n", a, b,
                 c);
        out(line);
    }
    out("-- draw overhead (indexed list, 1 weight, same triangles)\n");
    run("draws of 6 indices", b_small, 6, 0, NT * 3);
    run("draws of 54 indices", b_small, 54, 0, NT * 3);
    run("draws of 594 indices", b_small, 594, 0, NT * 3);
    run("1000 x 8 bone matrices", b_bones, 1000, 0, 0);
    out("-- lighting (indexed list)\n");
    for (int n = 1; n <= 4; n++) {
        snprintf(line, sizeof line, "%d directional", n);
        run(line, b_lit, n, 0, NT * 3);
    }
    for (int n = 1; n <= 4; n++) {
        snprintf(line, sizeof line, "%d point", n);
        run(line, b_lit, n | 8, 0, NT * 3);
    }
    run("4 point, indexed strip", b_lit_strip, 4 | 8, 0, nstrip);
    out("-- fill: 10 full-screen layers (1.3 M pixels), 32-bit target unless said\n");
    fill_tex = 0;
    run("untextured", b_fill, 10, 1, 0);
    fill_tex = 1;
    run("T4 swizzled", b_fill, 10, 1, 0);
    fill_tex = 2;
    run("T4 unswizzled", b_fill, 10, 1, 0);
    fill_tex = 1;
    fill_minify = 1;
    run("T4 swizzled, minified 16x (no mips)", b_fill, 10, 1, 0);
    fill_tex = 2;
    run("T4 unswizzled, minified 16x", b_fill, 10, 1, 0);
    fill_minify = 0;
    fill_tex = 1;
    fill_blend = 1;
    run("T4 swizzled + alpha blend", b_fill, 10, 1, 0);
    fill_blend = 0;
    fill_fb16 = 1;
    run("T4 swizzled, 16-bit 565 target", b_fill, 10, 1, 0);
    fill_tex = 0;
    run("untextured, 16-bit 565 target", b_fill, 10, 1, 0);
    out("gebench: done\n");
    sceIoClose(fd);
    sceGuTerm();
    return 0;
}
