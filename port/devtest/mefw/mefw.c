/* mefw.c - kernel helper for the Media Engine's owner change (see mefw.h).
 *
 * The game's worker runs from the ME's reset vector, so the firmware's ME program is gone while we play. The firmware's
 * sceMeBootStart loads that program from flash and resets the ME, but returns at once when its own variable says the
 * program is running. This helper clears that variable first. The variable is found through the firmware's sleep
 * handler "SceMeRpc", whose first instructions test it (uOFW src/kd/me_wrapper/me_wrapper.c, eventHandler). */
#include <pspkernel.h>
#include <pspsysevent.h>
#include "../../glue/mefw.h"

PSP_MODULE_INFO("mefw", PSP_MODULE_KERNEL, 1, 0);

int sceMeBootStart(unsigned int type);

/* sceMeBootStart rewrites the ME's boot code from +0x40 on only; the worker library overwrote it from +0 */
#define RESET_CODE ((volatile unsigned int *)0xBFC00000)
#define RESET_ENABLE (*(volatile unsigned int *)0xBC10004C) /* bit 2 = ME */

static PspSysEventHandler *me_handler(void)
{
    PspSysEventHandler *h = sceKernelReferSysEventHandler();
    for (; h; h = h->next) {
        const char *a = h->name, *b = "SceMeRpc";
        while (*a && *a == *b) {
            a++;
            b++;
        }
        if (*a == *b) {
            return h;
        }
    }
    return 0;
}

/* the address of the first "lui rX; lw rY, n(rX)" pair: the variable the handler tests */
static int *first_global(const unsigned int *code)
{
    unsigned int hi[32] = {0}, known = 0;
    for (int i = 0; i < 8; i++) {
        unsigned int op = code[i], rs = op >> 21 & 31, rt = op >> 16 & 31;
        if (op >> 26 == 0x0F) {
            hi[rt] = op << 16;
            known |= 1u << rt;
        } else if (op >> 26 == 0x23 && (known >> rs & 1)) {
            return (int *)(hi[rs] + (int)(short)op);
        }
    }
    return 0;
}

static int worker(SceSize args, void *argp)
{
    (void)args;
    MefwRequest *r = *(MefwRequest **)argp;
    PspSysEventHandler *h = me_handler();
    r->result = -1;
    if (h && r->op == MEFW_SAVE) {
        for (int i = 0; i < MEFW_RESET_WORDS; i++) {
            r->reset_code[i] = RESET_CODE[i];
        }
        r->firmware_handler = (void *)h->handler;
        r->boot_type = first_global((const unsigned int *)h->handler);
        if (r->boot_type && ((unsigned int)r->boot_type >> 24) == 0x88) {
            r->boot_value = *r->boot_type;
            r->result = r->boot_value >= 1 && r->boot_value <= 4 ? 0 : -2;
        } else {
            r->result = -3;
        }
    } else if (h && r->op == MEFW_FIRMWARE) {
        r->game_handler = (void *)h->handler;
        RESET_ENABLE |= 4; /* the ME is halted already; held while its code changes */
        for (int i = 0; i < MEFW_RESET_WORDS; i++) {
            RESET_CODE[i] = r->reset_code[i];
        }
        *r->boot_type = 0;
        r->result = sceMeBootStart(r->boot_value);
        h->handler = (PspSysEventHandlerFunc)r->firmware_handler;
    } else if (h && r->op == MEFW_LEAVE) {
        /* as MEFW_FIRMWARE without the start: the system's restart loads the ME again */
        if (r->firmware_handler && r->boot_type && ((unsigned int)r->boot_type >> 24) == 0x88) {
            RESET_ENABLE |= 4;
            for (int i = 0; i < MEFW_RESET_WORDS; i++) {
                RESET_CODE[i] = r->reset_code[i];
            }
            *r->boot_type = 0;
            h->handler = (PspSysEventHandlerFunc)r->firmware_handler;
            r->result = 0;
        }
    } else if (h && r->op == MEFW_GAME) {
        h->handler = (PspSysEventHandlerFunc)r->game_handler;
        r->result = 0;
    }
    sceKernelDcacheWritebackAll();
    r->done = 1;
    return sceKernelExitDeleteThread(0);
}

int module_start(SceSize args, void *argp)
{
    if (args < sizeof(MefwRequest *)) {
        return 1;
    }
    SceUID t = sceKernelCreateThread("mefw", worker, 0x12, 0x2000, 0, 0);
    return t < 0 || sceKernelStartThread(t, args, argp) < 0;
}

int module_stop(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    return 0;
}
