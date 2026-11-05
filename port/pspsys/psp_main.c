/* PSP port: program entry. The game's main() (game/main.cpp, renamed re4_game_main by prep.py) runs in its own
 * thread with a large stack; the GameCube program ran on the boot thread with the stack of its linker script. */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>

void glue_log(const char *fmt, ...);
void glue_log_flush(void);
void glue_volatile_release(void);
extern char glue_root[128];

PSP_MODULE_INFO("re4", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(8192);    /* the C heap (operator new, newlib); the rest stays free for the SDK glue (OSAlloc arena, ARAM, ...) */

int re4_game_main(void);
void glue_thread_init_main(void);   /* port/glue/thread.c: the game's main thread as an OSThread */

static int game_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    glue_log("re4: game thread started\n");
    glue_thread_init_main();
    int r = re4_game_main();
    glue_log("re4: re4_game_main returned %d\n", r);
    glue_log_flush();
    sceKernelExitGame();
    return 0;
}

/* HOME -> Exit: the system calls this on the callback thread */
static int exit_cb(int a, int b, void *c)
{
    (void)a; (void)b; (void)c;
    glue_log("re4: exit (HOME menu)\n");
    glue_log_flush();
    glue_volatile_release();
    sceKernelExitGame();
    return 0;
}
static int cb_thread(SceSize args, void *argp)
{
    (void)args; (void)argp;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("re4_exit", exit_cb, 0));
    sceKernelSleepThreadCB();
    return 0;
}

int main(int argc, char **argv)
{
    scePowerSetClockFrequency(333, 333, 166);   /* full speed */
    if (argc > 0 && argv[0]) {                   /* the EBOOT's folder (ms0: on a memory stick, ef0: on a PSP Go) */
        const char *sl = strrchr(argv[0], '/');
        size_t n = sl ? (size_t)(sl - argv[0] + 1) : 0;
        if (n > 4 && n < sizeof glue_root) { memcpy(glue_root, argv[0], n); glue_root[n] = 0; }
    }
    glue_log("re4: PSP port starting, build " __DATE__ " " __TIME__ ", folder %s, %u KB free (largest %u KB), clock %d MHz\n",
             glue_root, (unsigned)(sceKernelTotalFreeMemSize() >> 10), (unsigned)(sceKernelMaxFreeMemSize() >> 10),
             scePowerGetCpuClockFrequency());
    glue_log_flush();                            /* the first lines reach the card even if the boot freezes */
    SceUID cb = sceKernelCreateThread("re4_exit_cb", cb_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, 0);
    if (cb >= 0) sceKernelStartThread(cb, 0, 0);
    SceUID th = sceKernelCreateThread("re4_game", game_thread, 0x28 /* GameCube priority 16 */, 1024 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0);
    if (th < 0) { glue_log("re4: cannot create the game thread (%08x)\n", th); glue_log_flush(); return 1; }
    sceKernelStartThread(th, 0, 0);
    sceKernelWaitThreadEnd(th, 0);
    return 0;
}
