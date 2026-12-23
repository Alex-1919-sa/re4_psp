/* p11mem.c - kernel helper: on PRO CFW a homebrew program keeps partition 11 (4 MB at 0x0BC00000) next to its 51 MB, empty
 * but closed to user code (measured on a PSP-2000 with 6.61 PRO). The blocks taken here are opened, until the power goes off. Taken through the allocator: whatever the
 * firmware holds there stays. */
#include <pspkernel.h>
#include <pspsysmem_kernel.h>
#include "p11mem.h"

PSP_MODULE_INFO("p11mem", PSP_MODULE_KERNEL, 1, 0);

/* user access rights, 4 bits per 256 KB: 0x0BC00000.. and 0x0BE00000.. */
#define PROT ((volatile unsigned int *)0xBC000078)

/* the block's own 256 KB units and nothing else; 1 = the registers took it */
static int open_block(unsigned int a, unsigned int size)
{
    if ((a | size) & 0x3FFFF) {
        return 0;
    }
    int ok = 1, intr;
    __asm__ volatile("mfic %0, $0\n mtic $0, $0\n nop\n nop" : "=r"(intr));
    for (unsigned int u = (a - 0x0BC00000) >> 18; u < (a - 0x0BC00000 + size) >> 18; u++) {
        PROT[u >> 3] |= 0xFu << ((u & 7) * 4);
    }
    __asm__ volatile("sync");
    for (unsigned int u = (a - 0x0BC00000) >> 18; u < (a - 0x0BC00000 + size) >> 18; u++) {
        ok &= (PROT[u >> 3] >> ((u & 7) * 4) & 0xF) == 0xF;
    }
    __asm__ volatile("mtic %0, $0\n nop" : : "r"(intr));
    return ok;
}

static int worker(SceSize args, void *argp)
{
    (void)args;
    P11Request *r = *(P11Request **)argp;
    r->prot[0] = PROT[0];
    r->prot[1] = PROT[1];
    r->known = *(volatile unsigned int *)0xBC000040;
    r->max_free = sceKernelPartitionMaxFreeMemSize(11);
    r->total_free = sceKernelPartitionTotalFreeMemSize(11);
    for (int i = 0; i < P11_BLOCKS; i++) {
        r->addr[i] = 0;
        r->id[i] = sceKernelAllocPartitionMemory(11, "re4_p11", PSP_SMEM_Low, r->size[i], 0);
        if (r->id[i] >= 0) {
            unsigned int a = (unsigned int)sceKernelGetBlockHeadAddr(r->id[i]) & 0x1FFFFFFF;
            r->head[i] = a;
            if (a >= 0x0BC00000 && a + r->size[i] <= 0x0C000000) {
                open_block(a, r->size[i]); /* reads back 0 on a PSP-2000 even where it is open: the stub tests by writing */
                r->addr[i] = a;
            }
            if (!r->addr[i] || r->probe) {
                sceKernelFreePartitionMemory(r->id[i]);
            }
        }
    }
    r->after[0] = PROT[0];
    r->after[1] = PROT[1];
    sceKernelDcacheWritebackAll();
    r->done = 1;
    return sceKernelExitDeleteThread(0);
}
int module_start(SceSize args, void *argp)
{
    if (args < sizeof(P11Request *)) {
        return 1;
    }
    SceUID t = sceKernelCreateThread("p11mem", worker, 0x12, 0x1000, 0, 0);
    return t < 0 || sceKernelStartThread(t, args, argp) < 0;
}
int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    return 0;
}
