/* mov.c - movies on the PSP. The game's cSofdec (decomp sofdec.cpp) calls these instead of CRI Sofdec
 * (prep.py PATCHES). Offline, avconv.py turned every movie/NAME.sfd into disc/movie/NAME.mvd (mvconv.c: GE DXT1 frames,
 * XOR delta + zlib) and NAME.vgs (VAG audio, played by mus.c on its movie slot). Here:
 *   - a decoder thread reads, inflates and XORs the frames in order into a ring of 4 GE DXT1 textures;
 *   - re4_mov_tick picks the frame for the audio clock (samples played x 30000 / 1001 / 44100); the video waits for the
 *     audio when it is late and shows the newest decoded frame when the decoder is late;
 *   - re4_mov_draw draws it as one GE-native textured quad (ge_imm) over the screen.
 * No firmware codecs: works with the ME worker (no firmware ME program) and in PPSSPP. */
#include <pspkernel.h>
#include <pspiofilemgr.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <malloc.h>
#include <zlib.h>
#include "glue.h"
#include "ge_imm.h"

void mus_movie_start(const char *path);
int mus_movie_pos(int *ended);
void mus_movie_pause(int on);
void mus_movie_stop(void);
void GXInitTexObj(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip);
void GXSetProjection(const float m[4][4], int type);

#define NRING 4
/* gx.c's layout, padded to GXTexObj's 0x20: GXInitTexObj writes all of it */
typedef struct {
    const u8 *img;
    u16 w, h;
    u8 fmt, ws, wt, ci, lv;
    u32 tlut, key, desc, pad;
} TexObj;

static struct {
    SceUID fd, th;
    u32 w, h, n, maxz, tsz;
    u32 *idx; /* offset, size per frame */
    u8 *ring[NRING], *z, *tmp;
    volatile int decoded, shown, quit, done;
    int open, audio, paused, late, ticks; /* late: ticks whose due frame was not decoded yet */
    u32 t0, tpause;
    z_stream zs;
} movie;
static TexObj tob __attribute__((aligned(16)));

static int dec_thread(SceSize a, void *argp)
{
    (void)a;
    (void)argp;
    for (u32 k = 0; k < movie.n && !movie.quit; k++) {
        /* slot k % 4 held frame k - 4: the GE may read shown and shown - 1 */
        while ((int)k > movie.shown + 2 && !movie.quit) {
            sceKernelDelayThread(2000);
        }
        if (movie.quit) {
            break;
        }
        u32 off = movie.idx[2 * k], sz = movie.idx[2 * k + 1];
        SceOff so = sz > movie.maxz ? -1 : sceIoLseek(movie.fd, off, PSP_SEEK_SET);
        int rd = so == (SceOff)off ? sceIoRead(movie.fd, movie.z, sz) : -1;
        if (rd != (int)sz) {
            glue_log("mov: read frame %u failed (fd %d off %u size %u seek %d read %08x)\n", k, movie.fd, off, sz,
                     (int)so, rd);
            break;
        }
        inflateReset(&movie.zs);
        movie.zs.next_in = movie.z;
        movie.zs.avail_in = sz;
        movie.zs.next_out = movie.tmp;
        movie.zs.avail_out = movie.tsz;
        if (inflate(&movie.zs, Z_FINISH) != Z_STREAM_END || movie.zs.avail_out) {
            glue_log("mov: inflate frame %u failed\n", k);
            break;
        }
        u32 *d = (u32 *)movie.ring[k % NRING];
        const u32 *x = (const u32 *)movie.tmp, *p = k ? (const u32 *)movie.ring[(k - 1) % NRING] : 0;
        if (p) {
            for (u32 i = 0; i < movie.tsz / 4; i++) {
                d[i] = p[i] ^ x[i];
            }
        } else {
            memcpy(d, x, movie.tsz);
        }
        sceKernelDcacheWritebackRange(d, movie.tsz);
        movie.decoded = (int)k;
    }
    movie.done = 1;
    return 0;
}

void re4_mov_close(void);

static void mvd_path(char *p, int n, const char *fname, const char *ext)
{
    char base[64];
    const char *s = strrchr(fname, '/');
    snprintf(base, sizeof base, "%s", s ? s + 1 : fname);
    char *dot = strrchr(base, '.');
    if (dot) {
        *dot = 0;
    }
    static char sub[32];
    static int sub_read;
    /* movsub.txt (test): play this movie in place of any other (in-game movies via the opening) */
    if (!sub_read) {
        sub_read = 1;
        SceUID f = glue_switch_open("movsub.txt");
        if (f >= 0) {
            int r = sceIoRead(f, sub, sizeof sub - 1);
            sceIoClose(f);
            sub[r > 0 ? r : 0] = 0;
            sub[strcspn(sub, "\r\n ")] = 0;
        }
    }
    snprintf(p, n, "%sdisc/movie/%s.%s", glue_root, sub[0] ? sub : base, ext);
}

/* sofdec.cpp initWork: is the converted movie there? */
int re4_mov_exists(const char *fname)
{
    char p[160];
    SceIoStat st;
    mvd_path(p, sizeof p, fname, "mvd");
    return sceIoGetstat(p, &st) >= 0;
}

/* fname: the game's "movie/NAME.sfd"; 0 when the converted movie is missing */
int re4_mov_open(const char *fname)
{
    char p[160];
    re4_mov_close();
    memset(&movie, 0, sizeof movie);
    movie.fd = -1;
    movie.th = -1;
    movie.decoded = movie.shown = -1;
    mvd_path(p, sizeof p, fname, "mvd");
    u32 hd[16];
    movie.fd = sceIoOpen(p, PSP_O_RDONLY, 0);
    if (movie.fd < 0 || sceIoRead(movie.fd, hd, 64) != 64 || memcmp(hd, "RE4M", 4)) {
        glue_log("mov: cannot open %s\n", p);
        re4_mov_close();
        return 0;
    }
    movie.w = hd[1];
    movie.h = hd[2];
    movie.n = hd[3];
    movie.maxz = hd[6];
    movie.tsz = movie.w * movie.h / 2;
    movie.idx = malloc(movie.n * 8);
    movie.z = memalign(64, movie.maxz + 64);
    movie.tmp = memalign(64, movie.tsz);
    for (int i = 0; i < NRING; i++) {
        movie.ring[i] = memalign(64, movie.tsz);
    }
    int ok = movie.idx && movie.z && movie.tmp && movie.ring[NRING - 1] &&
             sceIoRead(movie.fd, movie.idx, movie.n * 8) == (int)(movie.n * 8) && inflateInit(&movie.zs) == Z_OK;
    if (!ok) {
        glue_log("mov: no memory for %s (%u frames)\n", p, movie.n);
        re4_mov_close();
        return 0;
    }
    movie.open = 1;
    movie.th = sceKernelCreateThread("re4_mov", dec_thread, 0x19, 16 * 1024, PSP_THREAD_ATTR_USER, 0);
    if (movie.th < 0) {
        glue_log("mov: thread %08x\n", movie.th);
        re4_mov_close();
        return 0;
    }
    sceKernelStartThread(movie.th, 0, 0);
    mvd_path(p, sizeof p, fname, "vgs");
    mus_movie_start(p);
    movie.audio = 1;
    movie.t0 = sceKernelGetSystemTimeLow();
    glue_log("mov: %s: %ux%u, %u frames, largest frame %u bytes\n", fname, movie.w, movie.h, movie.n, movie.maxz);
    return 1;
}

/* one game frame: 1 while playing, 0 at the end (or when nothing is open) */
int re4_mov_tick(void)
{
    if (!movie.open) {
        return 0;
    }
    int ended = 0, pos = movie.audio ? mus_movie_pos(&ended) : -1;
    if (movie.audio && pos < 0 && ended) {
        movie.audio = 0;
        movie.t0 = sceKernelGetSystemTimeLow();
        glue_log("mov: no audio, timed by the clock\n");
    }
    long long t; /* frame due now */
    /* audio can end a frame before the video (opening: 2277.7 of 2278) */
    if (movie.audio) {
        t = ended ? (long long)movie.n - 1 : pos < 0 ? -1 : (long long)pos * 30000 / (1001LL * 44100);
    } else {
        t = movie.paused ? -1 : (long long)(sceKernelGetSystemTimeLow() - movie.t0) * 30 / 1001000;
    }
    if (t > movie.decoded) {
        if (!movie.done) {
            movie.late++;
        }
        t = movie.decoded;
    }
    if (t > movie.shown) {
        movie.shown = (int)t;
    }
    if (++movie.ticks % 1800 == 0) {
        glue_log("mov: tick %d shown %d decoded %d audio %d pos %d ended %d paused %d\n", movie.ticks, movie.shown,
                 movie.decoded, movie.audio, pos, ended, movie.paused);
    }
    if (movie.shown >= (int)movie.n - 1 && (!movie.audio || ended)) {
        return 0;
    }
    /* decoder stopped on an error */
    if (movie.done && movie.decoded < (int)movie.n - 1 && movie.shown >= movie.decoded) {
        return 0;
    }
    return 1;
}

/* frame on screen (event.cpp: the event follows it) */
int re4_mov_frame(void) { return movie.open ? movie.shown : -1; }
int re4_mov_started(void) { return movie.open && movie.shown >= 0; }

void glue_band_force(void);
static void mov_draw(float top, float bottom)
{
    if (!movie.open || movie.shown < 0) {
        return;
    }
    /* GX row-major: x, y in -1..1 */
    static const float ortho[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, -1, -1}, {0, 0, 0, 1}};
    GXInitTexObj(&tob, movie.ring[movie.shown % NRING], (u16)movie.w, (u16)movie.h, 14, 0, 0, 0);
    /* gx/texture_binding.inl native descriptor: DXT1, native, rows of w texels, h rows; bit 30 = changes every frame:
     * sampled from RAM */
    tob.desc = 8 | 0x20 | (movie.w / 4) << 6 | (movie.h / 4) << 18 | 0x40000000u;
    GXSetProjection(ortho, 1);
    static const GeMode mode = {GE_NOBLEND, GE_NOZ, GE_NOAT, GE_T_REPLACE, 0};
    GeVtx *v = ge_imm(&mode, GE_SPRITES, 2, &tob, 0);
    /* the picture is the left 480 texels (avconv.py VIDEO_FILTER) */
    float u1 = 480.f / (float)movie.w;
    ge_v(&v[0], -1, top, -0.5f, 0, 0, 0xFFFFFFFFu);
    ge_v(&v[1], 1, bottom, -0.5f, u1, 1, 0xFFFFFFFFu);
}

void re4_mov_draw(void) { mov_draw(1, -1); }
/* a cutscene (main.cpp): the gameplay mapping, where rows 56..392 of 448 fill the screen, so the subtitles keep their
 * shape and the game's letterbox bars fall outside */
void re4_mov_draw_band(void)
{
    glue_band_force();
    mov_draw(1 - 2 * 56.f / 448, 1 - 2 * 393.f / 448);
}

void re4_mov_pause(int on)
{
    if (!movie.open) {
        return;
    }
    movie.paused = on;
    if (movie.audio) {
        mus_movie_pause(on);
    } else if (on) {
        movie.tpause = sceKernelGetSystemTimeLow();
    } else {
        movie.t0 += sceKernelGetSystemTimeLow() - movie.tpause;
    }
}

void re4_mov_close(void)
{
    if (movie.th >= 0 && movie.open) {
        movie.quit = 1;
        sceKernelWaitThreadEnd(movie.th, 0);
        sceKernelDeleteThread(movie.th);
    }
    if (movie.open) {
        mus_movie_stop();
        inflateEnd(&movie.zs);
        glue_log("mov: closed after frame %d of %u (decoded %d, decoder late on %d ticks)\n", movie.shown, movie.n,
                 movie.decoded, movie.late);
    }
    if (movie.fd > 0) {
        sceIoClose(movie.fd); /* 0: the static start state, not a file */
    }
    free(movie.idx);
    free(movie.z);
    free(movie.tmp);
    for (int i = 0; i < NRING; i++) {
        free(movie.ring[i]);
    }
    memset(&movie, 0, sizeof movie);
    movie.fd = -1;
    movie.th = -1;
}
