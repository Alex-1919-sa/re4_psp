/* thread.c - OSThread / OSSemaphore on PSP threads. The GameCube runs one core with strict priorities, like the PSP:
 * GameCube priority p (0 highest .. 31) -> PSP 0x18 + p, so the game's coroutine-style task scheduler
 * (game/scheduler.cpp: resume a higher-priority task thread, the task suspends its parent, sleeps on its queue when it
 * yields) keeps its order. Suspend counts are kept here (the PSP's suspend does not count). Each OSThread gets a real
 * PSP stack (the game's 8-12 KB task stacks are not used). */
#include <pspkernel.h>
#include <pspthreadman.h>
#include <string.h>
#include "glue.h"

#define MAXT 96
#define PSP_STACK (128 * 1024)

typedef struct {
    void *os;                      /* the game's OSThread */
    SceUID uid, wake;              /* PSP thread, its wake semaphore (sleep / self-suspend) */
    int suspend, started, selfwait, used;
    volatile int pending;          /* suspended by another thread, not stopped yet (glue_suspend_point) */
    void *(*func)(void *);
    void *param;
    void *queue;                   /* the OSThreadQueue it sleeps on */
} GThread;

static GThread th[MAXT];
static volatile int pending_any;   /* threads with a pending suspend (glue_suspend_point's fast path) */
static unsigned char main_os[0x320] __attribute__((aligned(8)));   /* sizeof(OSThread) = 0x318 */
static SceUID main_uid;

/* the SDK's view in the game's OSThread (game code reads it: scheduler.cpp iTaskSuspend tests state == RUNNING) */
enum { OS_READY = 1, OS_RUNNING = 2, OS_WAITING = 4, OS_MORIBUND = 8 };
static void os_state(GThread *g, u16 state)
{
    *(u16 *)((u8 *)g->os + 0x2C8) = state;
    *(s32 *)((u8 *)g->os + 0x2CC) = g->suspend;
}

static int psp_prio(s32 p) { int q = 0x18 + (int)p; return q < 0x11 ? 0x11 : q > 0x6F ? 0x6F : q; }

static GThread *by_os(void *os)
{
    for (int i = 0; i < MAXT; i++)
        if (th[i].used && th[i].os == os) return &th[i];
    return 0;
}
static GThread *by_uid(SceUID uid)
{
    for (int i = 0; i < MAXT; i++)
        if (th[i].used && th[i].uid == uid) return &th[i];
    return 0;
}
static GThread *slot(void *os)
{
    GThread *g = by_os(os);
    if (g) return g;
    for (int i = 0; i < MAXT; i++)
        if (!th[i].used) { memset(&th[i], 0, sizeof th[i]); th[i].used = 1; th[i].os = os; return &th[i]; }
    glue_fatal("thread table full\n");
    return 0;
}

/* the game's main thread: registered by the PSP entry before re4_game_main */
void glue_thread_init_main(void)
{
    main_uid = sceKernelGetThreadId();
    GThread *g = slot(main_os);
    g->uid = main_uid; g->started = 1;
    g->wake = sceKernelCreateSema("re4_main_wake", 0, 0, 0x7FFFFFFF, 0);
    os_state(g, OS_RUNNING);
}

void *OSGetCurrentThread(void)
{
    SceUID me = sceKernelGetThreadId();
    glue_lock();
    GThread *g = by_uid(me);
    if (!g) {                                              /* a glue thread (DVD, VI): give it an identity */
        static unsigned char extra[8][0x320];
        static int nextra;
        g = slot(extra[nextra++ & 7]);
        g->uid = me; g->started = 1;
        g->wake = sceKernelCreateSema("re4_wake", 0, 0, 0x7FFFFFFF, 0);
    }
    void *os = g->os;
    glue_unlock();
    return os;
}

static int entry(SceSize args, void *argp)
{
    (void)args;
    GThread *g = *(GThread **)argp;
    void *r = g->func(g->param);
    (void)r;
    glue_lock();
    if (g->pending) { g->pending = 0; pending_any--; }
    os_state(g, OS_MORIBUND);
    sceKernelDeleteSema(g->wake);
    g->used = 0;
    glue_unlock();
    sceKernelExitDeleteThread(0);
    return 0;
}

BOOL OSCreateThread(void *t, void *(*func)(void *), void *param, void *stack, u32 stackSize, s32 priority, u16 attr)
{
    (void)attr;
    if (stack && stackSize >= 4) *(u32 *)((u8 *)stack - stackSize) = 0xDEADBABE;   /* the SDK's stack-end guard */
    glue_lock();
    GThread *g = by_os(t);
    if (g && g->uid > 0 && g->uid != main_uid) {          /* an old thread of this OSThread still around */
        if (g->pending) { g->pending = 0; pending_any--; }
        sceKernelTerminateDeleteThread(g->uid);
        sceKernelDeleteSema(g->wake);
        g->used = 0;
    }
    g = slot(t);
    g->func = func; g->param = param; g->suspend = 1; g->started = 0; g->queue = 0; g->selfwait = 0;
    g->uid = sceKernelCreateThread("re4_task", entry, psp_prio(priority), PSP_STACK,
                                   PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
    g->wake = sceKernelCreateSema("re4_wake", 0, 0, 0x7FFFFFFF, 0);
    os_state(g, OS_READY);
    glue_unlock();
    if (g->uid < 0) glue_fatal("OSCreateThread: %08x\n", g->uid);
    return 1;
}

void glue_itask_wait(void *t);
static void suspend_other(GThread *g);

/* is thread u of higher priority (lower PSP number) than the caller? */
static int outranks(SceUID u)
{
    SceKernelThreadInfo ti;
    ti.size = sizeof ti;
    if (sceKernelReferThreadStatus(u, &ti) < 0) return 0;
    return ti.currentPriority < sceKernelGetThreadCurrentPriority();
}

/* The GameCube switches to a resumed higher-priority thread at once and only comes back when that thread sleeps,
 * suspends, waits on an OS object or exits, interrupts off or not. Here the caller would get the CPU back as soon
 * as the thread blocks on anything (the lock, a DVD wait), so it waits for one of those states (glue_itask_wait). */
s32 OSResumeThread(void *t)
{
    glue_lock();
    GThread *g = by_os(t);
    if (!g) { glue_unlock(); return 0; }
    s32 prev = g->suspend;
    if (g->suspend > 0 && --g->suspend == 0) {
        os_state(g, g->queue ? OS_WAITING : OS_RUNNING);
        if (!g->started) {
            g->started = 1;
            GThread *arg = g;
            int d = glue_lock_release_all();
            sceKernelStartThread(g->uid, sizeof arg, &arg);
            glue_lock_restore(d);
        } else if (g->pending) {                         /* never stopped (glue_suspend_point not reached) */
            g->pending = 0;
            pending_any--;
        } else {
            /* a higher-priority thread runs at once: the caller's "interrupts off" (the lock) is its own, as on the
             * GameCube, so give it up across the wake-up (else the woken thread can spin on work that needs the lock
             * while the caller, preempted, holds it: the room load hung so with the DVD task in interrupt mode) */
            int sw = g->selfwait;
            g->selfwait = 0;
            int d = glue_lock_release_all();
            glue_stress();
            if (sw) sceKernelSignalSema(g->wake, 1);
            else sceKernelResumeThread(g->uid);
            glue_lock_restore(d);
            /* suspended again in that gap (the vblank thread suspends interrupt tasks): its kernel suspend came while
             * the thread was still suspended (a no-op), so the resume above undid it; suspend it for real now */
            if (!sw && g->suspend > 0 && !g->pending) suspend_other(g);
        }
        if (!g->queue && outranks(g->uid)) {
            glue_unlock();
            glue_itask_wait(t);
            return prev;
        }
    }
    glue_unlock();
    return prev;
}

/* suspends another thread now, or (when it waits for the big lock) once it has the lock: see OSSuspendThread */
static void suspend_other(GThread *g)
{
    SceKernelThreadInfo ti;
    ti.size = sizeof ti;
    if (sceKernelReferThreadStatus(g->uid, &ti) >= 0 && (ti.status & PSP_THREAD_WAITING) && ti.waitId == glue_lock_uid()) {
        if (!g->pending) { g->pending = 1; pending_any++; }
    } else {
        sceKernelSuspendThread(g->uid);
    }
}

s32 OSSuspendThread(void *t)
{
    glue_lock();
    GThread *g = by_os(t);
    if (!g) { glue_unlock(); return 0; }
    s32 prev = g->suspend++;
    os_state(g, OS_READY);
    if (prev == 0 && g->started) {
        if (g->uid == sceKernelGetThreadId()) {           /* suspending itself: wait for the resume, the lock given up */
            g->selfwait = 1;
            SceUID w = g->wake;
            int d = glue_lock_release_all();
            sceKernelWaitSema(w, 1, 0);
            glue_lock_restore(d);
            glue_unlock();
            return prev;
        }
        /* Another thread: stopped at once (the GameCube switches away from it at once), unless it waits for the big
         * lock: a thread suspended there is handed the lock when it is released and keeps it while suspended, and
         * everyone else then waits for it. That one is marked and stops itself as soon as it has the lock
         * (glue_suspend_point), between two locked sections. */
        suspend_other(g);
    }
    glue_unlock();
    return prev;
}

/* os.c glue_lock, on taking the lock with nothing held: a pending suspend of this thread takes effect here */
void glue_suspend_point(void)
{
    if (!pending_any) return;
    GThread *g = by_uid(sceKernelGetThreadId());
    if (!g || !g->pending) return;
    g->pending = 0;
    pending_any--;
    g->selfwait = 1;
    SceUID w = g->wake;
    int d = glue_lock_release_all();
    sceKernelWaitSema(w, 1, 0);
    glue_lock_restore(d);
}

void OSInitThreadQueue(void *q) { memset(q, 0, 8); }

void OSSleepThread(void *q)
{
    SceUID me = sceKernelGetThreadId();
    glue_lock();
    GThread *g = by_uid(me);
    if (!g) { glue_unlock(); OSGetCurrentThread(); glue_lock(); g = by_uid(me); }
    g->queue = q;
    os_state(g, OS_WAITING);
    SceUID w = g->wake;
    glue_unlock();
    sceKernelWaitSema(w, 1, 0);
}

void OSWakeupThread(void *q)
{
    void *run[MAXT];
    int nrun = 0;
    glue_lock();
    for (int i = 0; i < MAXT; i++)
        if (th[i].used && th[i].queue == q) {
            th[i].queue = 0;
            os_state(&th[i], th[i].suspend ? OS_READY : OS_RUNNING);
            sceKernelSignalSema(th[i].wake, 1);
            if (!th[i].suspend && th[i].uid != sceKernelGetThreadId() && outranks(th[i].uid)) run[nrun++] = th[i].os;
        }
    glue_unlock();
    for (int i = 0; i < nrun; i++)            /* as OSResumeThread: a woken higher-priority thread runs until it waits */
        glue_itask_wait(run[i]);
}

void OSExitThread(void *val)
{
    (void)val;
    SceUID me = sceKernelGetThreadId();
    glue_lock();
    GThread *g = by_uid(me);
    if (g) { if (g->pending) { g->pending = 0; pending_any--; } os_state(g, OS_MORIBUND); sceKernelDeleteSema(g->wake); g->used = 0; }
    glue_unlock();
    sceKernelExitDeleteThread(0);
}

void OSCancelThread(void *t)
{
    glue_lock();
    GThread *g = by_os(t);
    if (!g) { glue_unlock(); return; }
    if (g->uid == sceKernelGetThreadId()) { glue_unlock(); OSExitThread(0); return; }
    if (g->pending) { g->pending = 0; pending_any--; }
    if (g->started) sceKernelTerminateDeleteThread(g->uid); else sceKernelDeleteThread(g->uid);
    sceKernelDeleteSema(g->wake);
    g->used = 0;
    glue_unlock();
}

s32 OSEnableScheduler(void) { return 0; }
s32 OSDisableScheduler(void) { return 0; }

/* ------------------------------------------------------------------ semaphores */
/* Woken in priority order: the GameCube wakes every waiter and the highest-priority one takes the count. The task
 * scheduler relies on it: the main thread and the game task both wait on scheduler.cpp's Sema, and a scenario task's
 * TaskSleep must wake the game task (higher priority), not the main thread that has waited longer (FIFO). */
typedef struct { void *os; SceUID uid; } GSema;
static GSema sem[64];
static SceUID sema_of(void *s)
{
    for (int i = 0; i < 64; i++) if (sem[i].os == s) return sem[i].uid;
    return -1;
}
void OSInitSemaphore(void *s, s32 count)
{
    glue_lock();
    SceUID u = sema_of(s);
    if (u >= 0) sceKernelDeleteSema(u);
    for (int i = 0; i < 64; i++)
        if (sem[i].os == s || !sem[i].os) { sem[i].os = s; sem[i].uid = sceKernelCreateSema("re4_sema", 0x100 /* priority order */, count, 0x7FFFFFFF, 0); break; }
    *(s32 *)s = count;
    glue_unlock();
}
s32 OSWaitSemaphore(void *s)
{
    SceUID u = sema_of(s);
    if (u < 0) return -1;
    glue_lock();
    GThread *g = by_uid(sceKernelGetThreadId());
    if (g) os_state(g, OS_WAITING);                  /* a thread that resumed us may go on (glue_itask_wait) */
    glue_unlock();
    sceKernelWaitSema(u, 1, 0);
    if (g) { glue_lock(); os_state(g, OS_RUNNING); glue_unlock(); }
    return --*(s32 *)s + 1;
}
s32 OSSignalSemaphore(void *s)
{
    SceUID u = sema_of(s);
    if (u < 0) return -1;
    s32 c = (*(s32 *)s)++;
    sceKernelSignalSema(u, 1);
    return c;
}

/* scheduler.cpp iTaskScheduler (prep.py): on the GameCube the main thread only gets the CPU back once the interrupt
 * task has been suspended at vblank, gone to sleep or exited. Here it could also run while that task waits for the
 * interrupt lock, so it waits for one of those states. */
void glue_itask_wait(void *t)
{
    int d = glue_lock_release_all();                       /* called with the lock held: the task needs it */
    for (int n = 0; n < 200000; n++) {
        u16 st = *(volatile u16 *)((u8 *)t + 0x2C8);
        if (st != OS_RUNNING) break;
        glue_lock();
        GThread *g = by_os(t);
        int live = g && g->started && !g->suspend;
        glue_unlock();
        if (!live) break;
        sceKernelDelayThread(100);
    }
    glue_lock_restore(d);
}

/* test log: each new caller of TaskSleep, once (where a task waits) */
void glue_sleep_trace(void *ra)
{
    static void *seen[64];
    static int n;
    for (int i = 0; i < n; i++) if (seen[i] == ra) return;
    if (n < 64) seen[n++] = ra;
    glue_log("sleep: caller %p\n", ra);
}
