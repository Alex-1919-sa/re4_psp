/* cpusamp.prx: PC sampling profiler for PSPLink runs (kernel module). A kernel alarm every 300 us reads COP0 EPC (the
 * PC the timer interrupt stopped) and the interrupted thread id; after 20 s it writes host0:/cpusamp.bin (pairs of
 * u32: pc, thread uid). Map the PCs with port/tools/debug/cpusamp.py. Start once the game is in the scene:
 * ldstart host0:/cpusamp.prx (from build/).
 * Second word = phase tag << 24 | thread uid low 24 bits. The tag is the game's word at scratchpad 0x00013FFC
 * (gx.c glue_prof_mark: 1 + index of the last ProcessTickGet mark, 0 = frame start). */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <pspthreadman_kernel.h>
#include <stdio.h>
#include <pspdebug.h>
#include <pspthreadman.h>

PSP_MODULE_INFO("cpusamp", 0x1000, 1, 0);
PSP_MAIN_THREAD_ATTR(0);

#define NS 32768 /* 512 KB no longer fit the kernel partition with edram4.prx loaded (0x800200D9) */
static u32 buf[NS * 2];
static volatile u32 n;
static volatile int stop;

static SceUInt on_alarm(void *arg)
{
    (void)arg;
    if (stop || n >= NS) {
        return 0;
    }
    u32 epc;
    __asm__ volatile("mfc0 %0, $14" : "=r"(epc));
    buf[n * 2] = epc;
    buf[n * 2 + 1] = (*(volatile u32 *)0x00013FFC << 24) | ((u32)sceKernelGetThreadId() & 0xFFFFFF);
    n++;
    return 300;
}

/* Allegrex profiler block (PSPTEK "PSP Profiler"): 0xBC400000 PROFEN, then 32-bit counters 0x04..0x4C (0x50 killed
 * the reading thread on a PSP-3000: not read). Read every 50 ms, deltas summed in 64 bits (the CPU clock wraps in ~13
 * s); PROFEN set only if it was 0. memory-stall share of the busy cycles (host0:/cpuperf.txt). */
#define PROF ((volatile u32 *)0xBC400000)
#define NPW 19
static const char *const pname[NPW] = {
    "sysclk",      "cpuclk",     "stall_total",   "stall_internal", "stall_memory", "stall_cop",    "stall_vfpu",
    "sleep",       "bus_access", "uncached_load", "uncached_store", "cached_load",  "cached_store", "icache_miss",
    "dcache_miss", "dcache_wb",  "cop0_inst",     "fpu_inst",       "vfpu_inst"};
static unsigned long long psum[NPW];
static u32 plast[NPW];

static void prof_read(int first)
{
    for (int i = 0; i < NPW; i++) {
        u32 v = PROF[1 + i];
        if (!first) {
            psum[i] += (u32)(v - plast[i]);
        }
        plast[i] = v;
    }
}

static u32 diag[8];
static void prof_write(u32 us)
{
    char t[1024];
    int k = 0;
    k += sprintf(t + k, "window_us %u\n", (unsigned)us);
    k += sprintf(t + k,
                 "diag mode0 %08x mode1 %08x en %08x grefp %08x gref_cpu %08x flagp %08x count0 %08x count1 %08x\n",
                 (unsigned)diag[0], (unsigned)diag[1], (unsigned)diag[2], (unsigned)diag[3], (unsigned)diag[4],
                 (unsigned)diag[5], (unsigned)diag[6], (unsigned)diag[7]);
    for (int i = 0; i < NPW; i++) {
        k += sprintf(t + k, "%s %llu\n", pname[i], psum[i]);
    }
    SceUID f = sceIoOpen("host0:/cpuperf.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f >= 0) {
        sceIoWrite(f, t, k);
        sceIoClose(f);
    }
}

static int main_thread(SceSize a, void *p)
{
    (void)a;
    (void)p;
    /* the counters read 0 until 0xBC000030 bits 8-9 select the profiler mode (yapspd ch. 8.1: 1 = thread
     * profile mode, 3 = also mapped for user mode at 0x5C400000). Clear the counters, then enable. Tell the game the
     * user mapping is live (scratchpad 0x00013FF8 = 'PRF1', gx.c prof hooks read the counters only then). */
    u32 mode0 = *(volatile u32 *)0xBC000030;
    *(volatile u32 *)0xBC000030 = mode0 | 0x300;
    __asm__ volatile("sync");
    PROF[0] = 0;
    for (int i = 1; i <= NPW; i++) {
        PROF[i] = 0;
    }
    PROF[0] = 1;
    __asm__ volatile("sync");
    /* 'PRF1' into the game's flag word, whose address the game keeps at scratchpad 0x00013FF8 (a plain scratchpad flag
     * written here was never seen by the game, dev_161).
     * Loaded at boot (devrun FNPROF=1) the game may not have stored that address yet: poll up to 120 s. */
    u32 fp = 0;
    for (int i = 0; i < 1200; i++) {
        fp = *(volatile u32 *)0x00013FF8;
        if (fp >= 0x08800000 && fp < 0x0C000000 && !(fp & 3)) {
            *(volatile u32 *)fp = 0x31465250;
            break;
        }
        fp = 0;
        sceKernelDelayThread(100 * 1000);
    }
    diag[5] = fp;
    diag[0] = mode0;
    diag[1] = *(volatile u32 *)0xBC000030;
    diag[2] = PROF[0];
    __asm__ volatile("mfc0 %0, $9" : "=r"(diag[6]));
    prof_read(1);
    u32 t0 = sceKernelGetSystemTimeLow();
    sceKernelSetAlarm(300, on_alarm, 0);
    for (int i = 0; i < 400; i++) {
        sceKernelDelayThread(50 * 1000);
        prof_read(0);
    }
    stop = 1;
    diag[4] = PROF[2];
    diag[3] = *(volatile u32 *)0xBC100050;
    __asm__ volatile("mfc0 %0, $9" : "=r"(diag[7]));
    u32 us = sceKernelGetSystemTimeLow() - t0;
    prof_write(us);
    sceKernelDelayThread(10000);
    SceUID f = sceIoOpen("host0:/cpusamp.bin", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f >= 0) {
        sceIoWrite(f, buf, n * 8);
        sceIoClose(f);
    }
    return 0;
}

int module_start(SceSize a, void *p)
{
    (void)a;
    (void)p;
    SceUID t = sceKernelCreateThread("cpusamp", main_thread, 0x10, 0x2000, 0, 0);
    if (t >= 0) {
        sceKernelStartThread(t, 0, 0);
    }
    return 0;
}
int module_stop(SceSize a, void *p)
{
    (void)a;
    (void)p;
    stop = 1;
    return 0;
}
