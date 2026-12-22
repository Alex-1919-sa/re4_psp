/* Can the Media Engine's local memory be moved into the GE's eDRAM by the DMACplus "ME to SC" channel, how fast, and does
 * the main CPU's own memory traffic slow down meanwhile? Over psplink: `ldstart host0:/edram4.prx`, then
 * `ldstart host0:/medma/medma.prx`; results in host0:/run/medma.txt. Every wait is bounded.
 * The channel registers and control bits are from psp-media-engine-custom-core's dmacplus.h (mcidclan, MIT); here without
 * its completion interrupt. */
#define DISABLE_AVC_CONFIG
#include <me-core-mapper/me-core.h>
#include <pspgu.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("medma", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

#define LOCAL 0x00100000u /* in the ME's own memory, away from its stack at the top */
#define BYTES 65520u      /* 4095 x 16, the most one transfer moves */
enum { IDLE, FILL, SUM, POKE, STOP };
static volatile u32 shared_mem[16] __attribute__((aligned(64)));
#define shared ((volatile u32 *)(0x40000000u | (u32)shared_mem))
#define cmd shared[0]
#define beat shared[1]
#define result shared[2]
#define arg shared[3]
static u32 __attribute__((aligned(64))) ram[BYTES / 4 + 16], traffic[256 * 1024];
static SceUID fd;
static char line[200];
static void out(const char *s) { sceIoWrite(fd, s, strlen(s)); }
static u32 word(u32 i, u32 seed) { return (i * 2654435761u) ^ seed; }

extern "C" void meLibOnSleep(void) {}
extern "C" void meLibOnWake(void) {}
__attribute__((noinline, aligned(4))) void meLibOnProcess(void)
{
    volatile u32 *s = (volatile u32 *)(0xA0000000u | ((u32)shared_mem & 0x1FFFFFFFu));
    volatile u32 *local = (volatile u32 *)(0xA0000000u | LOCAL);
    for (;;) {
        u32 c = s[0];
        s[1]++;
        if (c == FILL) {
            for (u32 i = 0; i < BYTES / 4; i++) {
                local[i] = (i * 2654435761u) ^ s[3];
            }
        } else if (c == SUM) {
            u32 bad = 0;
            for (u32 i = 0; i < BYTES / 4; i++) {
                bad += local[i] != ((i * 2654435761u) ^ s[3]);
            }
            s[2] = bad;
        } else if (c == POKE) { /* the ME's own store into the GE's eDRAM */
            ((volatile u32 *)(0xA0000000u | 0x04300000u))[0] = s[3];
        }
        if (c) {
            meLibSync();
            s[0] = IDLE;
        }
        if (c == STOP) {
            meLibHalt();
        }
        for (int i = 0; i < 50; i++) {
            meLibDelayPipeline();
        }
    }
}
static int ask(u32 c, u32 a)
{
    arg = a;
    cmd = c;
    for (int i = 0; i < 200; i++) {
        if (cmd == IDLE) {
            return 1;
        }
        sceKernelDelayThread(1000);
    }
    return 0;
}

static u32 dma_dst, dma_busy;
static int dma_start(void)
{
    hw(0xBC8001a0) = LOCAL;
    hw(0xBC8001a4) = dma_dst;
    hw(0xBC8001a8) = 0;
    hw(0xBC8001ac) = 1u << 24 | 4u << 21 | 4u << 18 | 1u << 15 | 1u << 12 | BYTES / 16;
    hw(0xBC8001b0) = 1;
    meLibSync();
    return 0;
}
static int dma_poll(void) { return dma_busy = hw(0xBC8001b0) & 1; }
static int dma_off(void) { return hw(0xBC8001b0) = 0; }
static int run_dma(u32 dst, u32 *us)
{
    dma_dst = dst & 0x1FFFFFFFu;
    u32 t = sceKernelGetSystemTimeLow(), dt;
    kcall(dma_start, 0x80000000u);
    do {
        kcall(dma_poll, 0x80000000u);
        dt = sceKernelGetSystemTimeLow() - t;
    } while (dma_busy && dt < 100000);
    *us = dt;
    if (dma_busy) {
        kcall(dma_off, 0x80000000u);
        return 0;
    }
    return 1;
}
static int copy_test(const char *name, u32 dst, u32 seed)
{
    volatile u32 *d = (volatile u32 *)(0x40000000u | dst);
    u32 us, wrong = 0;
    for (u32 i = 0; i < BYTES / 4; i++) {
        d[i] = 0;
    }
    if (!ask(FILL, seed) || !ask(SUM, seed)) {
        out("the ME does not answer\n");
        return 0;
    }
    int ok = run_dma(dst, &us);
    for (u32 i = 0; i < BYTES / 4; i++) {
        wrong += d[i] != word(i, seed);
    }
    snprintf(line, sizeof line, "%-28s ME's own check %u wrong | %s, %u us for %u bytes, %u of %u words wrong\n", name, (unsigned)result,
             ok ? "finished" : "TIMED OUT", (unsigned)us, (unsigned)BYTES, (unsigned)wrong, (unsigned)BYTES / 4);
    out(line);
    return ok;
}
/* the main CPU reads 1 MB of main memory, a cache miss per line; mode 1: transfers run all the time */
static void traffic_test(const char *name, u32 dst, int dma)
{
    u32 n = 0, sum = 0;
    sceKernelDcacheWritebackInvalidateAll();
    dma_dst = dst & 0x1FFFFFFFu;
    u32 t = sceKernelGetSystemTimeLow();
    for (u32 i = 0; i < sizeof traffic / 4; i += 16) {
        if (!(i & 4095)) { /* the same calls with and without transfers */
            kcall(dma_poll, 0x80000000u);
            if (dma && !dma_busy) {
                kcall(dma_start, 0x80000000u);
                n++;
            }
        }
        sum += *(volatile u32 *)&traffic[i];
    }
    t = sceKernelGetSystemTimeLow() - t;
    for (int i = 0; i < 100 && (kcall(dma_poll, 0x80000000u), dma_busy); i++) {
        sceKernelDelayThread(1000);
    }
    snprintf(line, sizeof line, "CPU reads 1 MB, %-20s %6u us, %u transfers\n", name, (unsigned)t, (unsigned)(n + (sum & 0)));
    out(line);
}

int main(void)
{
    fd = sceIoOpen("host0:/run/medma.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    scePowerSetClockFrequency(333, 333, 166);
    for (int i = 0; i < 16; i++) {
        shared_mem[i] = 0;
    }
    sceKernelDcacheWritebackInvalidateAll();
    int r = meLibDefaultInit();
    sceKernelDelayThread(100000);
    u32 b = beat;
    sceKernelDelayThread(50000);
    snprintf(line, sizeof line, "ME start %d, %s, eDRAM %u KB\n", r, beat != b ? "running" : "DEAD", (unsigned)sceGeEdramGetSize() / 1024);
    out(line);
    if (r >= 0 && beat != b) {
        int ok = copy_test("to main memory", (u32)ram, 0x1111);
        ok = ok && copy_test("to eDRAM, lower 2 MB", 0x04100000, 0x2222);
        if (ok && sceGeEdramGetSize() > 0x200000) {
            ok = copy_test("to eDRAM, upper 2 MB", 0x04300000, 0x3333);
        }
        if (ok) {
            traffic_test("nothing else", 0x04100000, 0);
            traffic_test("transfers to eDRAM", 0x04100000, 1);
            traffic_test("transfers to main RAM", (u32)ram, 1);
            traffic_test("nothing else", 0x04100000, 0);
        }
        if (ok && sceGeEdramGetSize() > 0x200000) { /* last: a store the bus does not take may stop the ME */
            *(volatile u32 *)0x44300000 = 0;
            out("ME stores into eDRAM itself: ");
            int a = ask(POKE, 0xCAFE1234);
            out(!a ? "the ME stopped\n" : *(volatile u32 *)0x44300000 == 0xCAFE1234 ? "works\n" : "nothing arrives\n");
        }
        out(ask(STOP, 0) ? "ME stopped\n" : "ME did not stop\n");
    }
    out("medma: done\n");
    sceIoClose(fd);
    sceKernelSleepThread();
    return 0;
}
