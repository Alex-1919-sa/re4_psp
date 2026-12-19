/* Isolate matrix alignment and data stride using the game's VFPU concat.
 * This models matrix traffic alone; it does not model motion, IK, or the GE. */
#include <pspkernel.h>
#include <psppower.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("posebench", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

typedef float Mtx[3][4];
typedef float (*MtxPtr)[4];
void C_MTXConcat(const Mtx a, const Mtx b, Mtx out);
typedef struct {
    float x, y, z;
} Vec;
typedef void (*MultVec)(const Mtx, const Vec *, Vec *);
void C_MTXMultVec(const Mtx m, const Vec *src, Vec *dst);

enum { MODELS = 17, PARTS = 36, PASSES = 3, REPEATS = 1200, MAX_STRIDE = 496 };
static unsigned char storage[MODELS * PARTS * MAX_STRIDE] __attribute__((aligned(64)));
static Mtx reference[MODELS * PARTS];
static Vec vec_reference[MODELS * PARTS];
static const Mtx identity __attribute__((aligned(16))) = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

static MtxPtr world(unsigned slot, unsigned stride, unsigned offset)
{
    return (MtxPtr)(storage + slot * stride + offset);
}

static void transform(unsigned stride, unsigned offset)
{
    for (unsigned model = 0; model < MODELS; ++model) {
        unsigned first = model * PARTS;
        for (unsigned pass = 0; pass < PASSES; ++pass) {
            for (unsigned i = 0; i < PARTS; ++i) {
                MtxPtr dst = world(first + i, stride, offset);
                const float (*parent)[4] = i ? world(first + (i - 1) / 2, stride, offset) : identity;
                C_MTXConcat(parent, dst + 3, dst);
            }
        }
    }
}

static void run(SceUID log, const char *label, unsigned stride, unsigned offset, int save_reference)
{
    for (unsigned i = 0; i < MODELS * PARTS; ++i) {
        MtxPtr local = world(i, stride, offset) + 3;
        memcpy(local, identity, sizeof(Mtx));
        local[0][3] = (float)(i % 11) * 21.25f;
        local[1][3] = (float)(i % 5) * -8.5f;
        local[2][3] = (float)(i % 17) * 13.5f;
        local[0][0] = 1.0625f;
        local[1][1] = 0.9375f;
    }
    transform(stride, offset);
    unsigned start = sceKernelGetSystemTimeLow();
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
        transform(stride, offset);
    }
    unsigned elapsed = sceKernelGetSystemTimeLow() - start;
    unsigned mismatches = 0;
    for (unsigned i = 0; i < MODELS * PARTS; ++i) {
        MtxPtr actual = world(i, stride, offset);
        if (save_reference) {
            memcpy(reference[i], actual, sizeof(Mtx));
        } else {
            mismatches += memcmp(reference[i], actual, sizeof(Mtx)) != 0;
        }
    }
    char line[192];
    int length = snprintf(line, sizeof line, "%s: %.1f us per %u transforms, %u mismatches\n", label,
                          (double)elapsed / REPEATS, MODELS * PARTS * PASSES, mismatches);
    sceIoWrite(log, line, length);
}

/* Same dot products as the live routine, with the original stack staging. */
static void mult_vec_stack(const Mtx m, const Vec *src, Vec *dst)
{
    float v[4] __attribute__((aligned(16))) = {src->x, src->y, src->z, 1.0f};
    unsigned x, y, z;
    __asm__ volatile("ulv.q C000, 0(%3)\n"
                     "ulv.q C010, 16(%3)\n"
                     "ulv.q C020, 32(%3)\n"
                     "lv.q C100, 0(%4)\n"
                     "vdot.q S200, C000, C100\n"
                     "vdot.q S201, C010, C100\n"
                     "vdot.q S202, C020, C100\n"
                     "mfv %0, S200\n"
                     "mfv %1, S201\n"
                     "mfv %2, S202\n"
                     : "=r"(x), "=r"(y), "=r"(z)
                     : "r"(m), "r"(v)
                     : "memory");
    memcpy(&dst->x, &x, sizeof x);
    memcpy(&dst->y, &y, sizeof y);
    memcpy(&dst->z, &z, sizeof z);
}

static void run_vec(SceUID log, const char *label, MultVec transform_vec, int save_reference)
{
    enum { COUNT = MODELS * PARTS, STRIDE = 472 };
    for (unsigned i = 0; i < COUNT; ++i) {
        MtxPtr m = world(i, STRIDE, 12);
        Vec *v = (Vec *)(m + 3);
        for (unsigned row = 0; row < 3; ++row) {
            for (unsigned col = 0; col < 4; ++col) {
                m[row][col] = ((int)((i * 29 + row * 7 + col * 3) % 47) - 23) / 7.0f;
            }
        }
        v[0] = (Vec){(int)(i % 67) - 15.0f, -0.22f * i, (i % 97) / 3.0f};
        transform_vec(m, v, v + 1);
    }
    unsigned start = sceKernelGetSystemTimeLow();
    for (unsigned repeat = 0; repeat < REPEATS; ++repeat) {
        for (unsigned i = 0; i < COUNT; ++i) {
            MtxPtr m = world(i, STRIDE, 12);
            Vec *v = (Vec *)(m + 3);
            transform_vec(m, v, v + 1);
        }
    }
    unsigned elapsed = sceKernelGetSystemTimeLow() - start;
    unsigned mismatches = 0;
    for (unsigned i = 0; i < COUNT; ++i) {
        MtxPtr m = world(i, STRIDE, 12);
        Vec *v = (Vec *)(m + 3);
        if (save_reference) {
            vec_reference[i] = v[1];
        } else {
            mismatches += memcmp(&vec_reference[i], v + 1, sizeof *v) != 0;
            transform_vec(m, v, v);
            mismatches += memcmp(&vec_reference[i], v, sizeof *v) != 0;
        }
    }
    char line[128];
    int length = snprintf(line, sizeof line, "%s: %.1f us per %u vectors, %u mismatches\n", label,
                          (double)elapsed / REPEATS, COUNT, mismatches);
    sceIoWrite(log, line, length);
}

int main(void)
{
    SceUID log = sceIoOpen("host0:/run/posebench.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (log < 0) {
        return 1;
    }
    char clock[64];
    int length = snprintf(clock, sizeof clock, "nominal CPU clock: %d MHz\n", scePowerGetCpuClockFrequencyInt());
    sceIoWrite(log, clock, length);
    run(log, "472-byte stride, unaligned", 472, 12, 1);
    run(log, "496-byte stride, unaligned", 496, 12, 0);
    run(log, "496-byte stride, aligned", 496, 16, 0);
    run(log, "96-byte stride, unaligned", 96, 4, 0);
    run(log, "96-byte stride, aligned", 96, 0, 0);
    run(log, "472-byte stride, unaligned again", 472, 12, 0);
    run_vec(log, "MultVec stack", mult_vec_stack, 1);
    run_vec(log, "MultVec direct", C_MTXMultVec, 0);
    run_vec(log, "MultVec stack again", mult_vec_stack, 0);
    sceIoClose(log);
    return 0;
}
