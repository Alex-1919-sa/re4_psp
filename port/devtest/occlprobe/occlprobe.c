/* Occlusion readback probe for the real PSP. Run over psplink with no game: `ldstart host0:/occlprobe.prx`;
 * results go to host0:/run/occlprobe.txt. Draws two quads at known view depths into a 128 x 64 8888 target with
 * fog-encoded depth (vertex colour black, fog white, fog 0 .. FAR: colour = 255 * z / FAR) and a 16-bit z buffer,
 * then reads both back: colour through the uncached VRAM view, depth through the plain and the +6 MB (linear) mirrors,
 * colour again after sceGuCopyImage to main RAM. Last: GE time of a 5000-triangle depth pass at 128 x 64. */
#include <pspkernel.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspge.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("occlprobe", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(4 * 1024);

#define W 128
#define H 64
#define FAR 10000.0f
/* VRAM offsets: colour target, z buffer (above any display buffer) */
#define FBP 0x100000u
#define ZBP 0x120000u
static u32 __attribute__((aligned(64))) dlist[256 * 1024];
static u32 __attribute__((aligned(64))) ram[W * H];
static SceUID fd;
static char line[256];
typedef struct {
    u32 c;
    float x, y, z;
} V;

static void out(const char *s) { sceIoWrite(fd, s, strlen(s)); }

static void setup(void)
{
    sceGuDrawBufferList(GU_PSM_8888, (void *)FBP, W);
    sceGuDepthBuffer((void *)ZBP, W);
    sceGuOffset(2048 - W / 2, 2048 - H / 2);
    sceGuViewport(2048, 2048, W, H);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, W, H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_BLEND);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_FOG);
    sceGuFog(0.0f, FAR, 0xFFFFFFFF);
    sceGuClearColor(0xFFFFFFFF);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(60.0f, (float)W / H, 100.0f, FAR);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
}

/* quad over screen x range [x0, x1] (NDC) at view depth z (camera looks down -z) */
static void quad(float x0, float x1, float z)
{
    V *v = sceGuGetMemory(6 * sizeof(V));
    float t = 0.5773503f * z, a = (float)W / H; /* tan(30 deg) * depth: NDC 1 */
    float xs[2] = {x0 * t * a, x1 * t * a}, ys[2] = {-t, t};
    int k[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < 6; i++) {
        v[i].c = 0xFF000000;
        v[i].x = xs[k[i][0]];
        v[i].y = ys[k[i][1]];
        v[i].z = -z;
    }
    sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 6, 0, v);
}

int main(void)
{
    fd = sceIoOpen("host0:/run/occlprobe.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) {
        return 0;
    }
    scePowerSetClockFrequency(333, 333, 166);
    sceGuInit();
    sceGuStart(GU_DIRECT, dlist);
    setup();
    sceGuDepthMask(GU_FALSE); /* GU_FALSE = writes on (pspsdk naming) */
    /* left half: 1 m; right half: 5 m, then a 2.5 m strip in front */
    quad(-1.0f, 0.0f, 1000.0f);
    quad(0.0f, 1.0f, 5000.0f);
    quad(0.5f, 0.75f, 2500.0f);
    sceGuFinish();
    sceGuSync(0, 0);
    const u32 *c = (const u32 *)(0x44000000 + FBP);
    const u16 *z0 = (const u16 *)(0x44000000 + ZBP), *z6 = (const u16 *)(0x44600000 + ZBP);
    out("occlprobe: expect colour 255 * z / 10 m: 1 m = 25, 5 m = 127, 2.5 m = 63, clear = 255\n");
    int xs[5] = {16, 48, 80, 104, 120};
    for (int i = 0; i < 5; i++) {
        int x = xs[i], y = 32;
        snprintf(line, sizeof line, "px %3d,%d colour %08lx  z plain %04x  z +6MB %04x\n", x, y, c[y * W + x],
                 z0[y * W + x], z6[y * W + x]);
        out(line);
    }
    /* GE copy colour target -> main RAM */
    sceKernelDcacheWritebackInvalidateRange(ram, sizeof ram);
    u32 t0 = sceKernelGetSystemTimeLow();
    sceGuStart(GU_DIRECT, dlist);
    sceGuCopyImage(GU_PSM_8888, 0, 0, W, H, W, (void *)(0x04000000 + FBP), 0, 0, W, ram);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0, 0);
    u32 t1 = sceKernelGetSystemTimeLow();
    const u32 *r = (const u32 *)((u32)ram | 0x40000000);
    snprintf(line, sizeof line, "copy to RAM %lu us: px16 %08lx px80 %08lx px104 %08lx\n", t1 - t0, r[32 * W + 16],
             r[32 * W + 80], r[32 * W + 104]);
    out(line);
    /* depth pass cost: 5000 triangles across the view at 2..9 m, 128 x 64, colour + z */
    int nt = 5000;
    V *tv = memalign(16, nt * 3 * sizeof(V));
    for (int i = 0; i < nt; i++) {
        float zz = 2000.0f + (i % 70) * 100.0f, cx = ((i * 37) % 200 - 100) * 0.01f * zz * 0.7f,
              cy = ((i * 53) % 100 - 50) * 0.01f * zz * 0.6f, s = 0.04f * zz;
        V *v = tv + 3 * i;
        v[0] = (V){0xFF000000, cx - s, cy - s, -zz};
        v[1] = (V){0xFF000000, cx + s, cy - s, -zz};
        v[2] = (V){0xFF000000, cx, cy + s, -zz};
    }
    sceKernelDcacheWritebackRange(tv, nt * 3 * sizeof(V));
    for (int rep = 0; rep < 3; rep++) {
        sceGuStart(GU_DIRECT, dlist);
        setup();
        sceGuDepthMask(GU_FALSE);
        sceGuFinish();
        sceGuSync(0, 0);
        t0 = sceKernelGetSystemTimeLow();
        sceGuStart(GU_DIRECT, dlist);
        sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, nt * 3, 0, tv);
        sceGuFinish();
        sceGuSync(0, 0);
        t1 = sceKernelGetSystemTimeLow();
        snprintf(line, sizeof line, "5000 tris f32 colour+z at %dx%d: %lu us\n", W, H, t1 - t0);
        out(line);
    }
    out("occlprobe: done\n");
    sceIoClose(fd);
    sceGuTerm();
    return 0;
}
