/* memmap.c - user partition map in the log: what holds the memory when an allocation fails.
 * Known blocks: the PRX image, the C heap, blocks noted with glue_mm_note (late buffers, ARAM pages), every thread's
 * stack; free holes found by allocating the largest free block until none is left (then freed again). Anything else
 * between them is printed as "other" (firmware modules, kernel objects, PSPSDK blocks). */
#include <pspkernel.h>
#include <pspsysmem.h>
#include <malloc.h>
#include <stdlib.h>
#include "glue.h"
#include "heap_kb.h"

typedef struct {
    u32 a, n;
    char name[24];
    char kind;
} Reg;
#define MM_MAX 160
static Reg notes[48];
static int nnotes;

void glue_mm_note(const char *name, void *p, u32 n)
{
    if (!p || nnotes >= 48) {
        return;
    }
    Reg *r = &notes[nnotes++];
    r->a = (u32)p & 0x1fffffffu;
    r->n = n;
    r->kind = 'B';
    int i = 0;
    for (; name[i] && i < 23; i++) {
        r->name[i] = name[i];
    }
    r->name[i] = 0;
}

static Reg R[MM_MAX];
static int nr;
static void add(char kind, const char *name, u32 a, u32 n)
{
    if (nr >= MM_MAX || !n) {
        return;
    }
    Reg *r = &R[nr++];
    r->a = a & 0x1fffffffu;
    r->n = n;
    r->kind = kind;
    int i = 0;
    for (; name[i] && i < 23; i++) {
        r->name[i] = name[i];
    }
    r->name[i] = 0;
}
static int by_addr(const void *x, const void *y)
{
    u32 a = ((const Reg *)x)->a, b = ((const Reg *)y)->a;
    return a < b ? -1 : a > b;
}

extern char _ftext[], _end[];
extern SceUID __psp_heap_blockid;

void glue_memmap(const char *why)
{
    nr = 0;
    add('I', "image (text+data+bss)", (u32)_ftext - 0x10, (u32)_end - (u32)_ftext + 0x10);
    /* size: PSP_HEAP_SIZE_KB of psp_main.c (no size query in user mode) */
    if (__psp_heap_blockid > 0) {
        add('H', "C heap (newlib, PSP_HEAP_SIZE_KB)", (u32)sceKernelGetBlockHeadAddr(__psp_heap_blockid),
            (u32)RE4_HEAP_KB << 10);
    }
    for (int i = 0; i < nnotes; i++) {
        R[nr++] = notes[i];
    }
    SceUID ids[64];
    int cnt = 0;
    sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, ids, 64, &cnt);
    for (int i = 0; i < cnt && i < 64; i++) {
        SceKernelThreadInfo ti;
        ti.size = sizeof ti;
        if (sceKernelReferThreadStatus(ids[i], &ti) < 0 || !ti.stack) {
            continue;
        }
        /* user stacks only: kernel ones hung the scan (device) */
        if (((u32)ti.stack & 0x1fffffffu) < 0x08800000u || ((u32)ti.stack & 0x1fffffffu) >= 0x0c000000u) {
            continue;
        }
        add('S', ti.name, (u32)ti.stack, ti.stackSize);
        /* untouched stack keeps the creation fill (0xff); the bottom 16 bytes hold guard words */
        const u8 *b = (const u8 *)ti.stack;
        u32 k = 16;
        while (k < (u32)ti.stackSize && b[k] == 0xff) {
            k++;
        }
        glue_log("  stack %-12s %4u KB, used %3u KB%s\n", ti.name, (unsigned)ti.stackSize >> 10,
                 (unsigned)(ti.stackSize - k) >> 10,
                 (ti.stackSize - k) * 2 > (u32)ti.stackSize ? "  WARNING: over half used" : "");
    }
    /* free holes: take the largest free block until nothing is left, note each, give them back */
    SceUID hole[40];
    int nh = 0;
    u32 free_total = sceKernelTotalFreeMemSize();
    while (nh < 40) {
        u32 m = sceKernelMaxFreeMemSize();
        if (m < 256) {
            break;
        }
        SceUID id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "mm_probe", PSP_SMEM_Low, m, 0);
        if (id < 0) {
            break;
        }
        hole[nh++] = id;
        add('F', "FREE", (u32)sceKernelGetBlockHeadAddr(id), m);
    }
    for (int i = 0; i < nh; i++) {
        sceKernelFreePartitionMemory(hole[i]);
    }
    qsort(R, nr, sizeof R[0], by_addr);
    struct mallinfo mi = mallinfo();
    glue_log("memmap (%s): free %u KB in %d holes; C heap block %d: malloc arena %u KB, in use %u KB, free %u KB\n",
             why, free_total >> 10, nh, (int)__psp_heap_blockid, (unsigned)mi.arena >> 10, (unsigned)mi.uordblks >> 10,
             (unsigned)mi.fordblks >> 10);
    {
        void glue_aram_usage(void);
        glue_aram_usage();
    }
    u32 prev = 0x08800000u, sum[4] = {0};
    for (int i = 0; i < nr; i++) {
        Reg *r = &R[i];
        if (r->a > prev && r->a - prev >= 1024) {
            glue_log("  %08x %6u KB  other (C heap, modules, kernel, untracked)\n", (unsigned)prev,
                     (unsigned)(r->a - prev) >> 10);
        }
        glue_log("  %08x %6u KB  %c %s\n", (unsigned)r->a, (unsigned)r->n >> 10, r->kind, r->name);
        sum[r->kind == 'S' ? 0 : r->kind == 'F' ? 1 : r->kind == 'B' ? 2 : 3] += r->n;
        if (r->a + r->n > prev) {
            prev = r->a + r->n;
        }
    }
    glue_log("  %08x end | stacks %u KB, noted blocks %u KB, image %u KB, free %u KB\n", (unsigned)prev,
             (unsigned)sum[0] >> 10, (unsigned)sum[2] >> 10, (unsigned)sum[3] >> 10, (unsigned)sum[1] >> 10);
}
