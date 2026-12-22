/* Test helper: holds 4 MB of user memory until the next psplink reset, so that the game finds what a start from the
 * PSP's menu leaves it (about 51.8 MB instead of 55.9). spot.sh loads it with HOLD=1. */
#include <pspkernel.h>
#include <pspsysmem_kernel.h>
PSP_MODULE_INFO("holdmem", PSP_MODULE_KERNEL, 1, 0);
int module_start(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    SceUID id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "holdmem", PSP_SMEM_Low, 4 << 20, 0);
    Kprintf("holdmem: %08x\n", id);
    return 0;
}
