/* kprobe.prx: thread statistics over a 9 s window for psplink runs (kernel module; devrun PROFMOD=kprobe loads it at
 * frame SAMP0). Kernel mode sees every thread (psplink, USB, audio driver, idle). Writes host0:/kprobe.txt: wall time,
 * system thread switches, and per thread the run time and the preempt / release counts over the window. */
#include <pspkernel.h>
#include <pspthreadman_kernel.h>
#include <pspiofilemgr.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("kprobe", 0x1000, 1, 0);
PSP_MAIN_THREAD_ATTR(0);

#define MT 96
typedef struct {
    SceUID id;
    char name[32];
    u64 run;
    u32 ip, tp, rel;
    int prio;
} T;
static T a[MT], b[MT];
static SceKernelSystemStatus sa, sb;

static int snap(T *t)
{
    SceUID ids[MT];
    int n = 0;
    if (sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, ids, MT, &n) < 0) {
        return 0;
    }
    if (n > MT) {
        n = MT;
    }
    int k = 0;
    for (int i = 0; i < n; i++) {
        SceKernelThreadInfo ti;
        memset(&ti, 0, sizeof ti);
        ti.size = sizeof ti;
        if (sceKernelReferThreadStatus(ids[i], &ti) < 0) {
            continue;
        }
        t[k].id = ids[i];
        memcpy(t[k].name, ti.name, 31);
        t[k].name[31] = 0;
        t[k].run = ((u64)ti.runClocks.hi << 32) | ti.runClocks.low;
        t[k].ip = ti.intrPreemptCount;
        t[k].tp = ti.threadPreemptCount;
        t[k].rel = ti.releaseCount;
        t[k].prio = ti.currentPriority;
        k++;
    }
    return k;
}

static char out[8192];
static int main_thread(SceSize as, void *ap)
{
    (void)as;
    (void)ap;
    sa.size = sb.size = sizeof sa;
    sceKernelReferSystemStatus(&sa);
    int na = snap(a);
    u64 t0 = sceKernelGetSystemTimeWide();
    sceKernelDelayThread(9000000);
    u64 t1 = sceKernelGetSystemTimeWide();
    int nb = snap(b);
    sceKernelReferSystemStatus(&sb);
    u64 ia = ((u64)sa.idleClocks.hi << 32) | sa.idleClocks.low, ib = ((u64)sb.idleClocks.hi << 32) | sb.idleClocks.low;
    int k = sprintf(out, "wall_us %u switches %u vfpu_switches %u out_of_idle %u idle_us %u\n", (unsigned)(t1 - t0),
                    sb.threadSwitchCount - sa.threadSwitchCount, sb.vfpuSwitchCount - sa.vfpuSwitchCount,
                    sb.comesOutOfIdleCount - sa.comesOutOfIdleCount, (unsigned)(ib - ia));
    u64 sum = 0;
    for (int j = 0; j < nb; j++) {
        T *p = &b[j], *q = 0;
        for (int i = 0; i < na; i++) {
            if (a[i].id == p->id) {
                q = &a[i];
            }
        }
        u64 run = p->run - (q ? q->run : 0);
        sum += run;
        if (k < (int)sizeof out - 160) {
            k += sprintf(out + k, "%08x %-24s prio %3d run_us %8u intr_preempt %6u thread_preempt %6u release %6u%s\n",
                         (unsigned)p->id, p->name, p->prio, (unsigned)run, p->ip - (q ? q->ip : 0),
                         p->tp - (q ? q->tp : 0), p->rel - (q ? q->rel : 0), q ? "" : " (new)");
        }
    }
    k += sprintf(out + k, "sum_run_us %u\n", (unsigned)sum);
    SceUID f = sceIoOpen("host0:/kprobe.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f >= 0) {
        sceIoWrite(f, out, k);
        sceIoClose(f);
    }
    return 0;
}

int module_start(SceSize as, void *ap)
{
    (void)as;
    (void)ap;
    SceUID t = sceKernelCreateThread("kprobe", main_thread, 0x10, 0x2000, 0, 0);
    if (t >= 0) {
        sceKernelStartThread(t, 0, 0);
    }
    return 0;
}
int module_stop(SceSize as, void *ap)
{
    (void)as;
    (void)ap;
    return 0;
}
