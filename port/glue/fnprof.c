/* Per-function hardware profiler. Only active in a build made with RE4_FNPROF=1 (build.py / link.py add
 * -finstrument-functions -DRE4_FNPROF=1); in normal builds this file is just two empty frame hooks.
 *
 * GCC calls __cyg_profile_func_enter / _exit around every function (inlined ones too). Each hook reads the Allegrex
 * profiler counters, which cpusamp.prx maps for user mode at 0x5C400000 (0xBC000030 bits 8-9 = 3; it writes 'PRF1'
 * to scratchpad 0x00013FF8 when done). In thread-profile mode the counters follow the running thread, so they count
 * only the game thread's own work. The counter delta between two hook events is charged to the function on top of
 * the call stack (exclusive); the hooks' own cost is excluded by re-reading the counters on the way out. Inclusive
 * cycles subtract the hook time spent inside. Every thread that runs instrumented code gets its own call stack (found
 * by stack range; thread table at the end of the file).
 *
 * Switch file fnprof.txt in the game folder: "F0 F1" = record presented frames F0..F1, then write fnprof.bin there.
 * Read it with port/tools/debug/fnprof.py. Without the counters (PPSSPP) only call counts are recorded. */
#include <pspkernel.h>
#include <pspthreadman.h>
#include <string.h>
#include <stdio.h>
#include "glue.h"

#define NOI __attribute__((no_instrument_function))

/* cpusamp.prx writes 'PRF1' here once the counters are mapped for user mode (the game keeps this word's address at
 * scratchpad 0x00013FF8, every frame); gx.c's per-phase counters use it in normal builds too */
volatile u32 glue_prf_flag;

#ifdef RE4_FNPROF
/* profiler words, order as measured on a PSP-2000 (calibration below): from word 3 on the layout is yapspd 8.4's list
 * shifted by one row */
#define NC 12
#define CPUI 0  /* index in ci[] of the CPU cycle counter (word 2, = COP0 Count) */
#define NF 4096 /* function slots (power of 2) */
#define NE 4096 /* caller -> callee edges */
#define DEPTH 512
/* threads recorded: ctx 0 = the thread that started the window (root fn id 1), the others root 2.. */
#define NCTX 12
#define CDEPTH 192

/* incl/inclhi = 64-bit inclusive cycles (one u32 wrapped at 30 ms/frame over 360 frames) */
typedef struct {
    u32 fn, calls, incl, inclhi;
    u32 ex[NC];
} FnSlot;
typedef struct {
    u32 fn, caller, calls, incl, inclhi;
} Edge;
typedef struct {
    u32 fn, cpu0, hook0;
} Frame;

static FnSlot functions[NF];
static Edge edges[NE];
/* last / hook_cyc: this thread's own counter snapshot and hook time (deltas across threads were garbage) */
typedef struct {
    u32 lo, hi, root;
    int depth;
    char name[28];
    u32 last[NC], hook_cyc;
    Frame stk[CDEPTH];
} Ctx;
static Ctx contexts[NCTX];
static int context_count, active, have_hw, lost, calls_only;
static u32 hook_cyc_total, first_frame = 0xFFFFFFFF, last_frame, nframes;
/* word index in the profiler block: cpu cycles, stall internal, stall memory, stall COPz, stall VFPU, bus cycles,
 * uncached load, cached load, cached store, I-miss, D-miss, D-writeback. Verified with exact-count loops: cached
 * load/store, uncached load, D-miss, memory stall (~53 cycles per D-miss). COPz/VFPU stall read 0 in dependent
 * add.s / vmul.q loops (unverified). FPU/VFPU instruction counts are not in words 1..16. */
static const u8 counter_index[NC] = {2, 3, 4, 5, 6, 8, 9, 11, 12, 13, 14, 15};

static inline NOI void read_counters(u32 *c)
{
    if (!have_hw) {
        memset(c, 0, NC * 4);
        return;
    }
    volatile u32 *p = (volatile u32 *)0x5C400000;
    for (int i = 0; i < NC; i++) {
        c[i] = p[counter_index[i]];
    }
}

static NOI FnSlot *slot(u32 fn)
{
    u32 h = (fn >> 2) * 2654435761u >> 20;
    for (int n = 0; n < NF; n++, h++) {
        FnSlot *s = &functions[h & (NF - 1)];
        if (s->fn == fn) {
            return s;
        }
        if (!s->fn) {
            s->fn = fn;
            return s;
        }
    }
    lost++;
    return &functions[0];
}

static NOI void edge(u32 fn, u32 caller, u32 incl)
{
    u32 h = ((fn >> 2) * 2654435761u ^ (caller >> 2) * 40503u) >> 20;
    for (int n = 0; n < NE; n++, h++) {
        Edge *e = &edges[h & (NE - 1)];
        if (e->fn == fn && e->caller == caller) {
            e->calls++;
            e->incl += incl;
            if (e->incl < incl) {
                e->inclhi++;
            }
            return;
        }
        if (!e->fn) {
            e->fn = fn;
            e->caller = caller;
            e->calls = 1;
            e->incl = incl;
            e->inclhi = 0;
            return;
        }
    }
    lost++;
}

/* every thread that runs instrumented code gets its own call stack (the game logic runs in task threads, the
 * render in the main thread, audio in its own); a thread is found by its stack range and registered on its first hook
 */
static NOI Ctx *ctx_find(void)
{
    u32 sp;
    __asm__ volatile("move %0, $sp" : "=r"(sp));
    if (!active) {
        return 0;
    }
    for (int i = 0; i < context_count; i++) {
        if (sp >= contexts[i].lo && sp < contexts[i].hi) {
            return &contexts[i];
        }
    }
    if (context_count >= NCTX) {
        return 0;
    }
    SceKernelThreadInfo ti;
    memset(&ti, 0, sizeof ti);
    ti.size = sizeof ti;
    if (sceKernelReferThreadStatus(0, &ti) < 0) {
        return 0;
    }
    u32 lo = (u32)ti.stack, hi = lo + (u32)ti.stackSize;
    if (sp < lo || sp >= hi) {
        return 0;
    }
    Ctx *c = &contexts[context_count];
    c->lo = lo;
    c->hi = hi;
    c->root = context_count ? 1 + context_count : 1;
    c->depth = 0;
    c->hook_cyc = 0;
    read_counters(c->last);
    strncpy(c->name, ti.name, sizeof c->name - 1);
    context_count++;
    return c;
}

static inline NOI void charge_time(Ctx *c, const u32 *now)
{
    /* time outside any recorded function: the root id */
    FnSlot *s = slot(c->depth ? c->stk[(c->depth < CDEPTH ? c->depth : CDEPTH) - 1].fn : c->root);
    for (int i = 0; i < NC; i++) {
        s->ex[i] += now[i] - c->last[i];
    }
}

NOI void __cyg_profile_func_enter(void *fn, void *site)
{
    (void)site;
    Ctx *c = ctx_find();
    if (!c) {
        return;
    }
    u32 now[NC];
    read_counters(now);
    charge_time(c, now);
    if (c->depth < CDEPTH) {
        c->stk[c->depth].fn = (u32)fn;
        c->stk[c->depth].cpu0 = now[CPUI];
        c->stk[c->depth].hook0 = c->hook_cyc;
    }
    c->depth++;
    slot((u32)fn)->calls++;
    read_counters(c->last);
    c->hook_cyc += c->last[CPUI] - now[CPUI];
    hook_cyc_total += c->last[CPUI] - now[CPUI];
}

NOI void __cyg_profile_func_exit(void *fn, void *site)
{
    (void)site;
    Ctx *c = ctx_find();
    if (!c) {
        return;
    }
    u32 now[NC];
    read_counters(now);
    charge_time(c, now);
    if (c->depth > 0) {
        c->depth--;
        if (c->depth < CDEPTH) {
            Frame *f = &c->stk[c->depth];
            u32 incl = (now[CPUI] - f->cpu0) - (c->hook_cyc - f->hook0);
            {
                FnSlot *sl = slot((u32)fn);
                sl->incl += incl;
                if (sl->incl < incl) {
                    sl->inclhi++;
                }
            }
            edge((u32)fn, c->depth ? c->stk[c->depth - 1].fn : c->root, incl);
        }
    }
    read_counters(c->last);
    c->hook_cyc += c->last[CPUI] - now[CPUI];
    hook_cyc_total += c->last[CPUI] - now[CPUI];
}

/* calibration (instrumented on purpose), once per recorded frame: known cost, to check the counters.
 * spin: 10000 dependent adds, no data access (measured 6.2 cycles per loop pass, ~0 D-misses).
 * miss: one load per 64-byte line over 64 KB (> 16 KB D-cache) = 1024 lines (expect ~1024 D-misses, high memory stall).
 */
static u8 calib_buf[64 * 1024] __attribute__((aligned(64)));
__attribute__((noinline)) u32 fnprof_calib_spin(u32 x)
{
    for (int i = 0; i < 10000; i++) {
        __asm__ volatile("addu %0, %0, %1" : "+r"(x) : "r"(i));
    }
    return x;
}
__attribute__((noinline)) u32 fnprof_calib_miss(void)
{
    u32 s = 0;
    for (int i = 0; i < (int)sizeof calib_buf; i += 64) {
        s += *(volatile u8 *)&calib_buf[i];
    }
    return s;
}

/* load: 16384 cached loads that hit (1 KB). store: 16384 cached stores that hit. unc: 4096 uncached loads (0x40000000
 * mirror). fpu: 16384 dependent add.s. Counts are exact; the words that move by these amounts are those counters. */
__attribute__((noinline)) u32 fnprof_calib_load(void)
{
    volatile u32 *b = (volatile u32 *)calib_buf;
    u32 s = 0;
    for (int i = 0; i < 16384; i++) {
        s += b[i & 255];
    }
    return s;
}
__attribute__((noinline)) void fnprof_calib_store(u32 x)
{
    volatile u32 *b = (volatile u32 *)calib_buf;
    for (int i = 0; i < 16384; i++) {
        b[i & 255] = x;
    }
}
__attribute__((noinline)) u32 fnprof_calib_unc(void)
{
    volatile u32 *b = (volatile u32 *)((u32)calib_buf | 0x40000000);
    u32 s = 0;
    for (int i = 0; i < 4096; i++) {
        s += b[i & 255];
    }
    return s;
}
__attribute__((noinline)) float fnprof_calib_fpu(float f)
{
    for (int i = 0; i < 16384; i++) {
        __asm__ volatile("add.s %0, %0, %0" : "+f"(f));
    }
    return f;
}

/* empty: the counters the hooks themselves leak into one call (fnprof.py subtracts this per call and per child call) */
__attribute__((noinline)) void fnprof_calib_empty(void) { __asm__ volatile(""); }

/* vfpu: 4096 dependent vmul.q (expect VFPU stall cycles in w6) */
__attribute__((noinline)) void fnprof_calib_vfpu(void)
{
    for (int i = 0; i < 4096; i++) {
        __asm__ volatile("vmul.q C000, C000, C000");
    }
}

static NOI void fnprof_write(void)
{
    char path[160];
    snprintf(path, sizeof path, "%sfnprof.bin", glue_root);
    SceUID f = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0644);
    if (f < 0) {
        glue_log("fnprof: cannot write %s (%08x)\n", path, f);
        return;
    }
    u32 hdr[8] = {0x33504E46, NF, NE, NC, nframes, have_hw, lost, hook_cyc_total};
    u32 anchor[8] = {(u32)&glue_fnprof_init}; /* the tool finds the load address from this */
    sceIoWrite(f, hdr, sizeof hdr);
    sceIoWrite(f, anchor, sizeof anchor);
    sceIoWrite(f, functions, sizeof functions);
    sceIoWrite(f, edges, sizeof edges);
    u32 tn = (u32)context_count; /* tail: thread table {root id, name[28]} */
    sceIoWrite(f, &tn, 4);
    for (int i = 0; i < context_count; i++) {
        sceIoWrite(f, &contexts[i].root, 4);
        sceIoWrite(f, contexts[i].name, 28);
    }
    sceIoClose(f);
    glue_log("fnprof: wrote %s: %u frames, hw counters %d, lost %d, hook cycles %u\n", path, nframes, have_hw, lost,
             hook_cyc_total);
}
#endif

/* once at boot (gx.c): read fnprof.txt */
NOI void glue_fnprof_init(void)
{
#ifdef RE4_FNPROF
    char path[160], t[32] = {0};
    SceUID f = glue_switch_open("fnprof.txt");
    if (f < 0) {
        glue_log("fnprof: instrumented build, no fnprof.txt: off\n");
        return;
    }
    sceIoRead(f, t, sizeof t - 1);
    sceIoClose(f);
    unsigned a = 0, b = 0;
    char mode[8] = {0};
    if (sscanf(t, "%u %u %7s", &a, &b, mode) >= 2 && b > a) {
        first_frame = a;
        last_frame = b;
        calls_only = !strcmp(mode, "calls");
    }
    glue_log("fnprof: frames %u..%u%s\n", first_frame, last_frame, calls_only ? " (calls only)" : "");
#endif
}

/* every presented frame (gx.c glue_gx_present), main thread */
NOI void glue_fnprof_frame(u32 frame)
{
#ifdef RE4_FNPROF
    static int started;
    *(volatile u32 *)0x00013FF8 = (u32)&glue_prf_flag;
    u32 flag = glue_prf_flag;
    /* start at F0 once cpusamp.prx has mapped the counters (it loads late; slow instrumented frames), or calls only
     * after 2400 frames of waiting; record F1 - F0 frames from there */
    if (!started && frame >= first_frame && (calls_only || flag == 0x31465250 || frame - first_frame >= 2400)) {
        started = 1;
        last_frame = frame + (last_frame - first_frame);
        have_hw = !calls_only && flag == 0x31465250;
        context_count = 0;
        active = 1;
        ctx_find(); /* ctx 0 = this (main) thread */
        glue_log("fnprof: start at frame %u, threads recorded by stack range, hw counters %d (flag %08x)\n", frame,
                 have_hw, flag);
    } else if (active && frame >= last_frame) {
        active = 0;
        fnprof_write();
    } else if (active) {
        nframes++;
        static volatile u32 sink;
        sink += fnprof_calib_spin(frame) + fnprof_calib_miss() + fnprof_calib_load() + fnprof_calib_unc();
        fnprof_calib_store(frame);
        fnprof_calib_vfpu();
        for (int i = 0; i < 64; i++) {
            fnprof_calib_empty();
        }
        sink += (u32)fnprof_calib_fpu((float)frame);
    }
#else
    (void)frame;
    *(volatile u32 *)0x00013FF8 = (u32)&glue_prf_flag;
#endif
}
