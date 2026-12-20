/* Boot stub: the EBOOT.PBP of the device package. It is small, so the firmware always starts it, and it loads the game
 * (re4.prx, next to the EBOOT) itself. Every step is written to <folder>boot.txt (open, append, close: it survives a
 * crash), and every failure is shown on the screen with its code, so one photo says why the game did not start.
 * REQUIRED_KB / IMAGE_KB come from build/link/stub/stub_cfg.h (link.py, from psp-size of the game image).
 * Debug: <folder>stubtest.txt with a number (KB) replaces REQUIRED_KB, to see the "not enough memory" screen. */
#include <pspkernel.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <psppower.h>
#include <psploadexec_kernel.h>
#include <systemctrl.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "stub_cfg.h"

PSP_MODULE_INFO("RE4STUB", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_MAIN_THREAD_STACK_SIZE_KB(64);
PSP_HEAP_SIZE_KB(128); /* the default heap takes all free memory: the game would not fit */

static char root[128] = "ms0:/PSP/GAME/RE4PSP/";

/* one line to the screen and to boot.txt (open-append-close) */
static void say(int screen, const char *fmt, ...)
{
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (screen) {
        pspDebugScreenPrintf("%s", line);
    }
    char path[160];
    snprintf(path, sizeof path, "%sboot.txt", root);
    static int first = 1;
    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | (first ? PSP_O_TRUNC : PSP_O_APPEND), 0777);
    if (fd >= 0) {
        sceIoWrite(fd, line, strlen(line));
        sceIoClose(fd);
        first = 0;
    }
}

static const char *explain(unsigned c)
{
    switch (c) {
    case 0x80020130: return "file error: re4.prx missing or unreadable";
    case 0x80020131: return "memory in use";
    case 0x80020133: return "module already started";
    case 0x8002013a: return "library not yet linked";
    case 0x8002013c: return "library not found (an import is missing)";
    case 0x80020148: return "unsupported PRX type (the game image must stay under 32 MB)";
    case 0x80020190: return "out of memory (the game does not fit)";
    case 0x80020192: return "illegal entry";
    case 0x800200d3:
    case 0x800200d1: return "bad address";
    case 0x80010002: return "file not found";
    case 0x80010018: return "too many open files";
    }
    return "unknown";
}

static int exit_cb(int a, int b, void *c)
{
    (void)a;
    (void)b;
    (void)c;
    sceKernelExitGame();
    return 0;
}
static int cb_thread(SceSize n, void *p)
{
    (void)n;
    (void)p;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("stub_exit", exit_cb, 0));
    sceKernelSleepThreadCB();
    return 0;
}

/* a button press; HOME -> Exit still works (the callback runs in the delay) */
static unsigned wait_pad(void)
{
    SceCtrlData d;
    unsigned last = ~0u;
    for (;;) {
        sceCtrlPeekBufferPositive(&d, 1);
        if (last == ~0u) {
            last = d.Buttons;
        } else if (d.Buttons & ~last) {
            return d.Buttons & ~last;
        } else {
            last = d.Buttons;
        }
        sceKernelDelayThreadCB(30000);
    }
}

static void stop(const char *what)
{
    pspDebugScreenPrintf("\n %s\n Photo this screen. Bring boot.txt (and log.txt).\n Press any button to exit.\n",
                         what);
    wait_pad();
    sceKernelExitGame();
}

#ifndef RELAUNCH_FILE
#define RELAUNCH_FILE "%sEBOOT.PBP", root
#endif
/* Started from the PSP's menu, the firmware keeps 4 MB (partition 11) and the custom firmware gives the game 51 MB. A
 * program started by another program does not have that partition: 55 MB. So the stub starts itself once more. The
 * second argument marks that second start. Returns only if it did not work (older custom firmware without the call). */
static void relaunch(void)
{
    static char args[192];
    char file[160];
    snprintf(file, sizeof file, RELAUNCH_FILE);
    int n = snprintf(args, sizeof args - 8, "%s", file) + 1;
    strcpy(args + n, "again");
    struct SceKernelLoadExecVSHParam p;
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.args = n + 6;
    p.argp = args;
    p.key = "game";
    say(0, "starting again for more memory\n");
    say(0, "start again = %08x\n", (unsigned)sctrlKernelLoadExecVSHMs2(file, &p));
}

int main(int argc, char **argv)
{
    pspDebugScreenInit();
    pspDebugScreenSetBackColor(0x00400000);
    pspDebugScreenSetTextColor(0x00FFFFFF);
    pspDebugScreenClear();
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_DIGITAL);
    SceUID cb = sceKernelCreateThread("stub_cb", cb_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, 0);
    if (cb >= 0) {
        sceKernelStartThread(cb, 0, 0);
    }

    const char *a0 = argc > 0 && argv[0] ? argv[0] : "";
    const char *sl = strrchr(a0, '/');
    if (sl && (size_t)(sl - a0 + 1) < sizeof root && sl - a0 > 4) {
        memcpy(root, a0, sl - a0 + 1);
        root[sl - a0 + 1] = 0;
    }

    unsigned need = REQUIRED_KB;
    char tp[160];
    snprintf(tp, sizeof tp, "%sstubtest.txt", root);
    SceUID tf = sceIoOpen(tp, PSP_O_RDONLY, 0);
    if (tf >= 0) {
        char b[16] = {0};
        sceIoRead(tf, b, 15);
        sceIoClose(tf);
        need = (unsigned)atoi(b);
    }

    unsigned freekb = sceKernelTotalFreeMemSize() >> 10, maxkb = sceKernelMaxFreeMemSize() >> 10;
    say(0,
        "re4 stub: build " __DATE__ " " __TIME__
        "\nfirmware %08x\nargv0 %s\nfolder %s\nfree %u KB, largest block %u KB\n"
        "need %u KB (game image %u KB)\nclock cpu %d bus %d\n",
        (unsigned)sceKernelDevkitVersion(), a0, root, freekb, maxkb, need, IMAGE_KB, scePowerGetCpuClockFrequency(),
        scePowerGetBusClockFrequency());
    pspDebugScreenPrintf(" RE4 PSP boot, free %u KB, need %u KB\n", freekb, need);

    if (freekb < need && freekb > 32 * 1024 && argc < 2) {
        relaunch();
    }
    if (freekb < need || maxkb < IMAGE_KB + 256) {
        say(0, "memory too small\n");
        pspDebugScreenSetTextColor(0x0000FFFF);
        pspDebugScreenPrintf("\n\n  NOT ENOUGH MEMORY\n\n  Free: %u MB (largest block %u MB)\n  Needed: %u MB\n\n"
                             "  Turn on the extra memory / 64 MB mode\n  in the ARK settings and try again.\n\n"
                             "  Circle: exit     Cross: try anyway\n",
                             freekb >> 10, maxkb >> 10, (need + 1023) >> 10);
        pspDebugScreenSetTextColor(0x00FFFFFF);
        unsigned k;
        do {
            k = wait_pad();
        } while (!(k & (PSP_CTRL_CIRCLE | PSP_CTRL_CROSS)));
        if (k & PSP_CTRL_CIRCLE) {
            say(0, "user: exit\n");
            sceKernelExitGame();
        }
        say(0, "user: try anyway\n");
        pspDebugScreenClear();
    }

    /* edram4.prx (kernel helper, port/devtest/edram4): 4 MB eDRAM on a PSP-2000+; missing or refused = 2 MB, game still
     * runs */
    {
        char ep[160];
        snprintf(ep, sizeof ep, "%sedram4.prx", root);
        SceUID em = sceKernelLoadModule(ep, 0, NULL);
        int es = 0, er = em >= 0 ? sceKernelStartModule(em, 0, NULL, &es, NULL) : (int)em;
        say(0, "edram4.prx load %08x start %08x\n", (unsigned)em, (unsigned)er);
    }
    char prx[160];
    snprintf(prx, sizeof prx, "%sre4.prx", root);
    pspDebugScreenPrintf("\n Loading %s ...\n", prx);
    SceUID m = sceKernelLoadModule(prx, 0, NULL);
    say(0, "LoadModule %s = %08x\n", prx, (unsigned)m);
    if (m < 0) {
        char t[200];
        snprintf(t, sizeof t, "LoadModule failed: %08x\n %s", (unsigned)m, explain((unsigned)m));
        say(0, "%s\n", t);
        stop(t);
    }
    int status = 0;
    pspDebugScreenPrintf(" Starting ...\n");
    say(0, "StartModule uid %08x, arg %s\n", (unsigned)m, a0);
    /* argv[0] of the game = this EBOOT's path */
    int r = sceKernelStartModule(m, strlen(a0) + 1, (void *)a0, &status, NULL);
    say(0, "StartModule = %08x, status %08x\nfree now %u KB\n", (unsigned)r, (unsigned)status,
        sceKernelTotalFreeMemSize() >> 10);
    if (r < 0) {
        char t[200];
        snprintf(t, sizeof t, "StartModule failed: %08x\n %s", (unsigned)r, explain((unsigned)r));
        say(0, "%s\n", t);
        stop(t);
    }
    sceKernelSleepThreadCB(); /* the game runs in its own thread; HOME -> Exit works through the callback */
    return 0;
}
