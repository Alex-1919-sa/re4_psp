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
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "stub_cfg.h"
#include "p11mem.h"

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

/* partition 11 (p11mem.prx): 1 = the game's 2.5 MB block fits there and holds what is written */
static P11Request p11;
static int p11_probe(void)
{
    char path[160];
    int st = 0;
    P11Request *arg = &p11;
    /* the test below can stop the console if the memory stays closed: its file is still there then, and this start and the
     * later ones do without (delete the file to test again) */
    char flag[160];
    snprintf(flag, sizeof flag, "%sp11try.txt", root);
    SceUID ff = sceIoOpen(flag, PSP_O_RDONLY, 0);
    if (ff >= 0) {
        sceIoClose(ff);
        say(0, "p11: the last test did not end (p11try.txt): not used\n");
        return 0;
    }
    snprintf(path, sizeof path, "%sp11mem.prx", root);
    p11.size[0] = 0x280000;
    p11.size[1] = 0x100000;
    p11.probe = 1;
    SceUID m = sceKernelLoadModule(path, 0, NULL);
    int r = m < 0 ? m : sceKernelStartModule(m, sizeof arg, &arg, &st, NULL);
    for (int i = 0; r >= 0 && !st && i < 1000 && !p11.done; i++) {
        sceKernelDelayThread(1000);
    }
    say(0, "p11: module %08x start %08x done %d protection %08x %08x free %d KB largest %d KB blocks %08x (%08x) %08x (%08x)\n",
        (unsigned)m, (unsigned)r, p11.done, p11.prot[0], p11.prot[1], p11.total_free >> 10, p11.max_free >> 10,
        p11.addr[0], (unsigned)p11.id[0], p11.addr[1], (unsigned)p11.id[1]);
    if (p11.done) {
        sceKernelDelayThread(2000);
        sceKernelStopModule(m, 0, 0, &st, 0);
        sceKernelUnloadModule(m);
    }
    say(0, "p11: heads %08x %08x protection after %08x %08x, known open memory %08x\n", p11.head[0], p11.head[1], p11.after[0], p11.after[1], p11.known);
    if (!p11.done || !p11.addr[0]) {
        return 0;
    }
    ff = sceIoOpen(flag, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (ff < 0) {
        return 0;
    }
    sceIoClose(ff);
    sceIoSync("ms0:", 0);
    int bad = 0;
    for (int i = 0; i < P11_BLOCKS; i++) {
        volatile unsigned int *u = (volatile unsigned int *)(p11.addr[i] | 0x40000000u);
        if (!p11.addr[i]) {
            continue;
        }
        for (int k = 0; k < p11.size[i] / 4; k += 1024) {
            u[k] = 0x5A000000u ^ (unsigned int)(k + i);
        }
        for (int k = 0; k < p11.size[i] / 4; k += 1024) {
            bad += u[k] != (0x5A000000u ^ (unsigned int)(k + i));
        }
    }
    sceIoRemove(flag);
    say(0, "p11: test %s (%d bad)\n", bad ? "FAILED" : "ok", bad);
    return !bad;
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
    /* re4_low.prx: the same game with a smaller C heap, for a firmware that does not give the block (models go missing) */
    snprintf(prx, sizeof prx, "%s%s", root, p11_probe() ? "re4.prx" : "re4_low.prx");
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
