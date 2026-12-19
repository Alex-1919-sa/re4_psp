/* stickcopy.prx: copies the memory-stick package over USB (psplink, host0: = build/) to ms0:/PSP/GAME/RE4PSP. Started
 * by port/tools/device/stick.py, which writes host0:/stick/list.txt: "crc32 size path" per line, files under
 * host0:/stick/RE4PSP. A file on the stick with the same size and crc32 is kept, so a stopped copy continues and a
 * second run is the check. Never deletes anything. Progress and the result go to host0:/stick/log.txt. */
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("stickcopy", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(4096);

#define BUF (1 << 20)
#define DST "ms0:/PSP/GAME/RE4PSP/"
static u32 tab[256];
static u8 *buf;
static SceUID lg;

static void say(const char *s) { sceIoWrite(lg, s, strlen(s)); }
static u32 crc(u32 c, const u8 *p, int n)
{
    while (n--) {
        c = tab[(c ^ *p++) & 255] ^ c >> 8;
    }
    return c;
}

static long long stick_free(void)
{
    u32 d[5] = {0}, *p = d; /* clusters, free, free now, sector size, sectors a cluster */
    return sceIoDevctl("ms0:", 0x02425818, &p, 4, 0, 0) < 0 ? -1 : (long long)d[2] * d[3] * d[4];
}

static int same(const char *path, u32 size, u32 want)
{
    SceIoStat st;
    if (sceIoGetstat(path, &st) < 0 || st.st_size != size) {
        return 0;
    }
    SceUID f = sceIoOpen(path, PSP_O_RDONLY, 0);
    if (f < 0) {
        return 0;
    }
    u32 c = ~0u;
    int n;
    while ((n = sceIoRead(f, buf, BUF)) > 0) {
        c = crc(c, buf, n);
    }
    sceIoClose(f);
    return n == 0 && ~c == want;
}

static int copy(const char *from, const char *to, u32 size)
{
    for (char *q = strchr(to + 5, '/'); q; q = strchr(q + 1, '/')) {
        *q = 0;
        sceIoMkdir(to, 0777);
        *q = '/';
    }
    SceUID a = sceIoOpen(from, PSP_O_RDONLY, 0),
           b = a < 0 ? a : sceIoOpen(to, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    u32 at = 0;
    int n = 0, ok = b >= 0;
    while (ok && at < size) {
        n = sceIoRead(a, buf, BUF);
        if (n <= 0 || sceIoWrite(b, buf, n) != n) {
            ok = 0;
        } else {
            at += n;
        }
        scePowerTick(0);
    }
    if (b >= 0 && sceIoClose(b) < 0) {
        ok = 0;
    }
    if (a >= 0) {
        sceIoClose(a);
    }
    return ok;
}

int main(void)
{
    char line[400], from[320], to[320];
    u32 kept = 0, copied = 0, bad = 0, total = 0;
    long long bytes = 0;
    scePowerSetClockFrequency(333, 333, 166);
    for (u32 i = 0; i < 256; i++) {
        u32 c = i;
        for (int k = 0; k < 8; k++) {
            c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
        }
        tab[i] = c;
    }
    lg = sceIoOpen("host0:/stick/log.txt", PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    SceUID f = sceIoOpen("host0:/stick/list.txt", PSP_O_RDONLY, 0);
    int ln = f < 0 ? 0 : sceIoLseek32(f, 0, PSP_SEEK_END);
    char *list = malloc(ln + 1);
    buf = malloc(BUF);
    snprintf(line, sizeof line, "free %lld\n", stick_free());
    say(line);
    if (ln <= 0 || !list || !buf) {
        say("FAIL no list or memory\nSTICKEND\n");
        sceKernelExitGame();
    }
    sceIoLseek32(f, 0, PSP_SEEK_SET);
    sceIoRead(f, list, ln);
    sceIoClose(f);
    list[ln] = 0;
    for (char *s = strtok(list, "\n"); s; s = strtok(0, "\n")) {
        u32 want, size;
        int o = 0;
        if (sscanf(s, "%lx %lu %n", &want, &size, &o) < 2 || !o) {
            continue;
        }
        total++;
        snprintf(from, sizeof from, "host0:/stick/RE4PSP/%s", s + o);
        snprintf(to, sizeof to, DST "%s", s + o);
        if (same(to, size, want)) {
            kept++;
        } else if (copy(from, to, size) && same(to, size, want)) {
            copied++;
            bytes += size;
        } else {
            bad++;
            snprintf(line, sizeof line, "FAIL %s (free %lld)\n", s + o, stick_free());
            say(line);
            if (bad > 20) {
                break;
            }
        }
        if (total % 10 == 0) {
            snprintf(line, sizeof line, "files %lu kept %lu copied %lu bad %lu, %lld MB copied\n", total, kept, copied,
                     bad, bytes >> 20);
            say(line);
        }
    }
    snprintf(line, sizeof line, "files %lu kept %lu copied %lu bad %lu, %lld MB copied, free %lld\nSTICKEND\n", total,
             kept, copied, bad, bytes >> 20, stick_free());
    say(line);
    sceIoClose(lg);
    sceKernelExitGame();
    return 0;
}
