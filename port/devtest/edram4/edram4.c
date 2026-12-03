#include <pspkernel.h>
#include <pspkdebug.h>
#include <pspge.h>

PSP_MODULE_INFO("edram4", PSP_MODULE_KERNEL, 1, 0);

int module_start(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    int result = sceGeEdramSetSize(0x400000);
    unsigned int size = sceGeEdramGetSize();
    Kprintf("edram4: SetSize(0x400000)=%08x GetSize=%08x\n", result, size);
    return 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    Kprintf("edram4: stop (EDRAM size unchanged)\n");
    return 0;
}
