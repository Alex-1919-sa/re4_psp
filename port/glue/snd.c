/* snd.c - the game's sound driver on the PSP. The driver (decomp/src/game/snd*.cpp) programs GameCube AX voices and the
 * MIX library; this file implements the subset it uses on sceSasCore (32 voices, mixing in the firmware; it costs the
 * main CPU ~1.4 ms per 1024-sample call with interrupts off, device). On by default (glue_snd_init clears
 * re4_sound_off); nosound.txt next to the EBOOT keeps the driver stubbed (prep.py sound_off) and nothing here runs.
 *
 * Data: the converted sound banks (conv.py --snd) hold PS-ADPCM (VAG) in the PCM part of each nest, so the game's own
 * ARAM upload (ARQ, io.c) puts VAG frames at pcm_adrs, byte for byte where the GameCube had DSP-ADPCM.
 * An AX voice address is a nibble address: frame start = (cur - 2) / 2, the sample's VAG frames follow.
 *
 * Threads: one audio thread mixes GRAIN (1024, sas.txt) samples per round (sceSasCore, the music streams added by
 * mus_mix, sceAudioOutputBlocking) and runs the game's
 * AX frame callback 200 times a second under the big lock (like the AX interrupt). AX/MIX calls from the game
 * threads take only sas_mx; the thread takes big lock, then sas_mx, never the other way round. */
#include <pspkernel.h>
#include <pspaudio.h>
#include <pspsascore.h>
#include <psputility_avmodules.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "glue.h"
#include "me.h"

extern int re4_sound_off;
/* io.c: host pointer of an ARAM range (0 = unmapped / crosses a page) */
u8 *glue_aram_ptr(u32 a, u32 len);
void glue_aram_read(u32 a, u8 *dst, u32 len); /* io.c */
int glue_aram_valid(u32 a, u32 len);

#define NV 32 /* voice arrays; sas_nv voices are used (sas.txt) */
#define GRAIN_MAX 2048
/* sas.txt "NV GRAIN"; 1024 (device: __sceSasCore costs ~0.4 ms per call on the CPU, 256 -> 1024 saved 2.3 ms a frame)
 */
static int sas_nv = NV, GRAIN = 1024;
#define OUT_RATE 44100

/* include/dolphin/ax.h AXVPB (pointers are 32 bit on both machines): the game reads pb.state and pb.addr */
typedef struct {
    u32 next, prev, next1, priority, callback, userContext, index, sync, depop, updateMS, updateCounter, updateTotal,
        updateWrite;
    u16 updateData[128];
    u32 itd;
    /* AXPB: state at +0x0E, addr at +0x6E (loop, fmt, loop hi/lo, end hi/lo, cur hi/lo) */
    u16 pb[0x7A];
} VPB;
#define PB_STATE 7
#define PB_ADDR 0x37

typedef struct {
    int used, running, age;
    void (*drop)(void *);
    u32 cur, end, loop; /* nibble addresses as programmed */
    int loopflag;
    u32 ratio;   /* 16.16, relative to 32 kHz */
    int cB, pan; /* MIX input (1/10 dB), pan 0..127 */
    u8 *tmp;     /* copy of a sample that crosses an ARAM page */
} Voice;

static SceSasCore sas __attribute__((aligned(64)));
/* own mixer, opt-in: ownmix.txt = me_mix on the Media Engine (me.c; inline on this thread when the ME is
 * off, PPSSPP), mixcpu.txt = on this thread, nomix.txt = silence (the floor). Device rapid route: no-mix floor is only
 * 0.2-0.4 ms a frame under __sceSasCore, own-ME +0.8 ms over it (dispatcher wakes), own-CPU +1.7 ms: SAS stays the
 * default. VI = the voices as the game set them, VJ = the round's copy. */
static int own_mix;
static MeVoiceIn VI[NV], VJ[NV] __attribute__((aligned(64)));
static MeVoiceSt VS[NV] __attribute__((aligned(64)));
static s32 mix_acc[GRAIN_MAX * 2];
static short outbuf[2][GRAIN_MAX * 2] __attribute__((aligned(64)));
static VPB vpb[NV];
static Voice V[NV];
static u8 *retired_tmp[NV];
static void (*frame_cb)(void);
static SceLwMutexWorkarea sas_mx;
static volatile int snd_run;
static u32 st_keyon, st_end, st_cb, st_nofree, st_unmapped, st_acq, st_onreq;

static void slock(void) { sceKernelLockLwMutex(&sas_mx, 1, 0); }
static void sunlock(void) { sceKernelUnlockLwMutex(&sas_mx, 1); }
static int vidx(void *p)
{
    int i = (int)((VPB *)p - vpb);
    return i >= 0 && i < NV ? i : -1;
}

/* ---- streamed music (mus.c): the game's stream player gets fake AX voices (left, right per stream work) whose
 * state / MIX input / free calls go to the music player; the game polls pb.state of the left one ---- */
static VPB mvpb[8];
void mus_state(int slot, int on);
void mus_vol(int slot, int cB);
void mus_free(int slot);
int mus_init(void);
int mus_mix(s16 *out, int n); /* mus.c: the music streams into the SAS buffer */
/* mus.c (P2): the raw streams into the mixer job */
void mus_job(MeMixJob *j, int unc);
void mus_post(void);
extern int mus_raw_ok;
extern int mus_own_thread, re4_snd_str;
void *re4_mus_voice(int slot, int ch)
{
    if (slot < 0 || slot > 3) {
        return 0;
    }
    memset(&mvpb[slot * 2 + ch], 0, sizeof(VPB));
    mvpb[slot * 2 + ch].userContext = 0x4D55;
    return &mvpb[slot * 2 + ch];
}
void snd_mus_vstate(int slot, int st) { mvpb[slot * 2].pb[PB_STATE] = (u16)st; }
static int midx(void *p)
{
    int i = (int)((VPB *)p - mvpb);
    return i >= 0 && i < 8 ? i : -1;
}

/* MIX input / pan -> SAS left / right volume (0x1000 = unity); constant-power pan like the AX mixer */
static void apply_vol(int i)
{
    Voice *v = &V[i];
    float lin = v->cB <= -904 ? 0.f : powf(10.f, v->cB / 200.f);
    float a = v->pan * 1.5707964f / 127.f;
    /* 3/4 of unity: eight loud voices clipped */
    int l = (int)(0xC00 * lin * cosf(a)), r = (int)(0xC00 * lin * sinf(a));
    VI[i].vl = l;
    VI[i].vr = r;
    if (!own_mix) {
        __sceSasSetVolume(&sas, i, l, r, 0, 0);
    }
}

static void apply_pitch(int i)
{
    u32 p = (u32)(((u64)V[i].ratio * 32000u * 0x1000u / OUT_RATE) >> 16);
    VI[i].pitch = p < 1 ? 1 : p > 0x4000 ? 0x4000 : (int)p;
    if (!own_mix) {
        __sceSasSetPitch(&sas, i, VI[i].pitch);
    }
}

static void voice_off(int i)
{
    Voice *v = &V[i];
    if (v->running) {
        if (own_mix) {
            VI[i].off = 1;
        } else {
            __sceSasSetKeyOff(&sas, i);
        }
        if (v->tmp) {
            free(retired_tmp[i]);
            retired_tmp[i] = v->tmp;
            v->tmp = 0;
        }
    } else {
        free(v->tmp);
        v->tmp = 0;
    }
    vpb[i].pb[PB_STATE] = 0;
}

static void voice_on(int i)
{
    Voice *v = &V[i];
    if (v->cur < 2) {
        vpb[i].pb[PB_STATE] = 0;
        return;
    }
    u32 span = v->end > v->cur ? v->end - v->cur : 0, samples = span / 16 * 14 + span % 16,
        frames = (samples + 27) / 28;
    /* byte address of the sample's first VAG frame */
    u32 from = (v->cur - 2) / 2;
    if (!frames) {
        frames = 1;
    }
    if (frames > 0x20000) {
        frames = 0x20000;
    }
    u32 bytes = frames * 16;
    if (!glue_aram_valid(from, bytes)) {
        st_unmapped++;
        vpb[i].pb[PB_STATE] = 0;
        return;
    }
    u8 *tmp = 0;
    u8 *p = glue_aram_ptr(from, bytes);
    if (!p) { /* crosses a 1 MB page: copy */
        tmp = memalign(64, bytes);
        /* the ME reads it */
        if (tmp) {
            glue_aram_read(from, tmp, bytes);
            sceKernelDcacheWritebackRange(tmp, bytes);
            p = tmp;
        }
    }
    /* never loaded: the game sees a finished voice */
    if (!p) {
        free(tmp);
        st_unmapped++;
        vpb[i].pb[PB_STATE] = 0;
        return;
    }
    int r = own_mix ? 0 : __sceSasSetVoice(&sas, i, p, bytes, v->loopflag ? 1 : 0);
    if (r) {
        free(tmp);
        static int nerr;
        if (nerr++ < 8) {
            glue_log("snd: SetVoice %d %p %u bytes -> %08x\n", i, p, bytes, r);
        }
        vpb[i].pb[PB_STATE] = 0;
        return;
    }
    free(v->tmp);
    v->tmp = tmp;
    free(retired_tmp[i]);
    retired_tmp[i] = 0;
    apply_pitch(i);
    apply_vol(i);
    {
        static int nlog;
        if (nlog++ < 40) {
            glue_log("snd: on %d from %08x frames %u loop %d ratio %x cB %d pan %d\n", i, from, frames, v->loopflag,
                     v->ratio, v->cB, v->pan);
        }
    }
    if (own_mix) {
        VI[i].vag = p;
        VI[i].frames = frames;
        VI[i].loop = v->loopflag ? 1 : 0;
        VI[i].off = 0;
        VI[i].on++;
    } else {
        __sceSasSetSimpleADSR(&sas, i, 0x80FF, 0x1FEE);
        __sceSasSetKeyOn(&sas, i);
    }
    v->running = 1;
    v->age = 0;
    vpb[i].pb[PB_STATE] = 1;
    st_keyon++;
}

/* ---- AX ---- */
void AXInitEx(u32 mode) { (void)mode; }
void AXQuit(void)
{
    slock();
    for (int i = 0; i < NV; i++) {
        if (V[i].used) {
            voice_off(i);
            V[i].used = 0;
        }
    }
    sunlock();
}
void AXSetMode(u32 m) { (void)m; }
void AXSetCompressor(u32 c) { (void)c; }
void *AXRegisterCallback(void (*cb)(void))
{
    void *o = (void *)frame_cb;
    frame_cb = cb;
    return o;
}
u32 AXGetDspCycles(void) { return 0; }
u32 AXGetMaxDspCycles(void) { return 1; }

void *AXAcquireVoice(u32 prio, void (*cb)(void *), u32 user)
{
    void *r = 0;
    slock();
    for (int i = 0; i < sas_nv; i++) {
        if (V[i].used) {
            continue;
        }
        memset(&V[i], 0, sizeof V[i]);
        memset(&vpb[i], 0, sizeof vpb[i]);
        V[i].used = 1;
        V[i].drop = cb;
        V[i].pan = 64;
        vpb[i].priority = prio;
        vpb[i].userContext = user;
        vpb[i].index = i;
        r = &vpb[i];
        break;
    }
    if (!r) {
        st_nofree++;
    } else {
        st_acq++;
    }
    sunlock();
    return r;
}
void AXFreeVoice(void *p)
{
    int m = midx(p), i = vidx(p);
    if (m >= 0) {
        if (!(m & 1)) {
            mus_free(m >> 1);
        }
        return;
    }
    if (i < 0) {
        return;
    }
    slock();
    voice_off(i);
    /* voice_off moves a live temporary sample to retired_tmp; the SAS core
     * can still reference it until this voice is replaced or ends. */
    free(V[i].tmp);
    V[i].tmp = 0;
    V[i].used = 0;
    sunlock();
}
void AXSetVoicePriority(void *p, u32 prio)
{
    int i = vidx(p);
    if (i >= 0) {
        vpb[i].priority = prio;
    }
}
void AXSetVoiceType(void *p, u16 t)
{
    (void)p;
    (void)t;
}
void AXSetVoiceSrcType(void *p, u32 t)
{
    (void)p;
    (void)t;
}
void AXSetVoiceAdpcm(void *p, void *a)
{
    (void)p;
    (void)a;
}
void AXSetVoiceAdpcmLoop(void *p, void *a)
{
    (void)p;
    (void)a;
}
void AXSetVoiceLpf(void *p, void *l)
{
    (void)p;
    (void)l;
}
void AXSetVoiceLpfCoefs(void *p, u16 a, u16 b)
{
    (void)p;
    (void)a;
    (void)b;
}

/* AXPBADDR: loopFlag, format, loop hi/lo, end hi/lo, cur hi/lo */
void AXSetVoiceAddr(void *p, const u16 *a)
{
    int i = vidx(p);
    if (i < 0) {
        return;
    }
    V[i].loopflag = a[0];
    V[i].loop = a[2] << 16 | a[3];
    V[i].end = a[4] << 16 | a[5];
    V[i].cur = a[6] << 16 | a[7];
    /* the game reads these as u32 (GameCube order); a big "end" keeps one-shots pausable */
    u16 *pa = &vpb[i].pb[PB_ADDR];
    pa[0] = a[0];
    pa[1] = a[1];
    pa[6] = pa[7] = 0;
    pa[4] = 0xFFFF;
    pa[5] = 0x7FFF;
}
void AXSetVoiceLoop(void *p, u16 l)
{
    int i = vidx(p);
    if (i >= 0) {
        V[i].loopflag = l;
    }
}
void AXSetVoiceLoopAddr(void *p, u32 a)
{
    int i = vidx(p);
    if (i >= 0) {
        V[i].loop = a;
    }
}
void AXSetVoiceEndAddr(void *p, u32 a)
{
    int i = vidx(p);
    if (i >= 0) {
        V[i].end = a;
    }
}
/* AXPBSRC: ratio hi/lo */
void AXSetVoiceSrc(void *p, const u16 *s)
{
    int i = vidx(p);
    if (i >= 0) {
        V[i].ratio = s[0] << 16 | s[1];
    }
}
void AXSetVoiceSrcRatio(void *p, float ratio)
{
    int i = vidx(p);
    if (i < 0) {
        return;
    }
    V[i].ratio = (u32)(ratio * 65536.0f);
    if (V[i].running) {
        slock();
        apply_pitch(i);
        sunlock();
    }
}
void AXSetVoiceState(void *p, u16 state)
{
    int m = midx(p), i = vidx(p);
    if (m >= 0) {
        if (!(m & 1)) {
            mus_state(m >> 1, state);
        }
        return;
    }
    if (i < 0) {
        return;
    }
    if (state) {
        st_onreq++;
    }
    slock();
    if (state && !V[i].running) {
        voice_on(i);
    } else if (!state) {
        voice_off(i);
    }
    sunlock();
}

/* ---- MIX ---- */
void MIXInit(void) {}
void MIXQuit(void) {}
void MIXSetSoundMode(u32 m) { (void)m; }
void MIXUpdateSettings(void) {}
void MIXInitChannel(void *p, u32 mode, int input, int auxA, int auxB, int pan, int span, int fader)
{
    int i = vidx(p), m = midx(p);
    (void)mode;
    (void)auxA;
    (void)auxB;
    (void)span;
    (void)fader;
    if (m >= 0) {
        if (!(m & 1)) {
            mus_vol(m >> 1, input);
        }
        return;
    }
    if (i < 0) {
        return;
    }
    V[i].cB = input;
    V[i].pan = pan;
}
void MIXReleaseChannel(void *p) { (void)p; }
void MIXSetInput(void *p, int cB)
{
    int i = vidx(p), m = midx(p);
    if (m >= 0) {
        if (!(m & 1)) {
            mus_vol(m >> 1, cB);
        }
        return;
    }
    if (i < 0) {
        return;
    }
    V[i].cB = cB;
    if (V[i].running) {
        slock();
        apply_vol(i);
        sunlock();
    }
}
void MIXSetPan(void *p, int pan)
{
    int i = vidx(p);
    if (i < 0) {
        return;
    }
    V[i].pan = pan;
    if (V[i].running) {
        slock();
        apply_vol(i);
        sunlock();
    }
}
void MIXSetSPan(void *p, int s)
{
    (void)p;
    (void)s;
}
void MIXSetAuxA(void *p, int d)
{
    (void)p;
    (void)d;
}
void MIXSetAuxB(void *p, int d)
{
    (void)p;
    (void)d;
}

/* ---- audio threads ----
 * re4_snd mixes and outputs only; it never waits for the big lock (a game frame can hold it for 20 ms, longer than the
 * two queued 5.8 ms blocks: the output ran dry and crackled). Each round it signals re4_ax, which runs the
 * game's AX frame callback under the big lock (the AX interrupt, 200 Hz); a late re4_ax catches up from the semaphore
 * count. */
void re4_fpu_noexc(void);
static SceUID ax_sema = -1;
extern u32 glue_lock_hold_max;
extern void *glue_lock_hold_ra;
/* 5 s maxima: AX wake to callbacks done, wait for the big lock, callbacks in one wake */
static volatile u32 st_axmax, st_axwait, st_axburst;
static int ax_thread(SceSize a, void *p)
{
    u32 acc = 0;
    (void)a;
    (void)p;
    re4_fpu_noexc();
    while (snd_run) {
        if (sceKernelWaitSema(ax_sema, 1, 0) < 0) {
            break;
        }
        u32 t0 = sceKernelGetSystemTimeLow();
        glue_lock();
        u32 tw = sceKernelGetSystemTimeLow() - t0, nb = 0;
        if (tw > st_axwait) {
            st_axwait = tw;
        }
        acc += GRAIN * 200;
        for (; acc >= OUT_RATE; acc -= OUT_RATE) {
            if (frame_cb) {
                frame_cb();
                st_cb++;
                nb++;
            }
        }
        if (nb > st_axburst) {
            st_axburst = nb;
        }
        glue_unlock();
        u32 dt = sceKernelGetSystemTimeLow() - t0;
        if (dt > st_axmax) {
            st_axmax = dt;
        }
    }
    return 0;
}
static int snd_thread(SceSize a, void *p)
{
    re4_fpu_noexc();
    /* K-src (kernoff bit 4 = old PCM channel): the SRC channel's DMA reads our buffer directly. A PCM
     * channel goes through the firmware's SceAudioMixer thread, which wakes every 64 samples (~30 times a frame) and
     * cost 1.64 ms of CPU a frame on the device (kprobe, dev_kern_p1). */
    int src = !(re4_kernoff & 4) && sceAudioSRCChReserve(GRAIN, OUT_RATE, 2) >= 0;
    int ch = src ? 0 : sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, GRAIN, PSP_AUDIO_FORMAT_STEREO), n = 0, b = 0;
    u32 rounds = 0, t_sum = 0, t_max = 0, peak = 0, gap_max = 0, late = 0, t_prev = 0;
    u64 sq = 0, cnt = 0;
    (void)a;
    (void)p;
    glue_log("snd: audio channel %d%s\n", ch, src ? " (SRC)" : "");
    if (ch < 0) {
        snd_run = 0;
        if (ax_sema >= 0) {
            sceKernelSignalSema(ax_sema, 1);
        }
        return 0;
    }
    while (snd_run) {
        u32 t0 = sceKernelGetSystemTimeLow();
        if (t_prev) {
            u32 g = t0 - t_prev;
            if (g > gap_max) {
                gap_max = g;
            }
            if (g > 2u * GRAIN * 1000000u / OUT_RATE) {
                late++;
            }
        }
        t_prev = t0;
        int r = 0;
        if (own_mix) {
            slock();
            memcpy(VJ, VI, sas_nv * sizeof *VJ);
            sunlock();
            MeMixJob j = {VJ, VS, outbuf[b], mix_acc, (u32)GRAIN, (u32)sas_nv, 0};
            if (re4_snd_str && own_mix != 3) {
                mus_job(&j, me_mode == 1 && own_mix == 1);
            }
            /* nomix.txt: silence, every voice ends at once (the floor of any mixer) */
            if (own_mix == 3) {
                memset(outbuf[b], 0, GRAIN * 4);
                for (int i = 0; i < sas_nv; i++) {
                    VS[i].on = VJ[i].on;
                    VS[i].end = 1;
                }
            } else if (own_mix == 2) {
                me_mix_run(&j); /* mixcpu.txt: on this thread */
            } else {
                me_mix(&j); /* the ME mixes while this thread sleeps */
            }
            slock();
            const volatile MeVoiceSt *vs =
                me_mode == 1 && own_mix == 1 ? (const volatile MeVoiceSt *)(0x40000000u | (u32)VS) : VS;
            if (j.nmus) {
                mus_post();
            }
            for (int i = 0; i < sas_nv; i++) {
                if (V[i].running && vs[i].on == VI[i].on && vs[i].end) {
                    V[i].running = 0;
                    vpb[i].pb[PB_STATE] = 0;
                    st_end++;
                }
                if (!V[i].running && retired_tmp[i]) {
                    free(retired_tmp[i]);
                    retired_tmp[i] = 0;
                }
            }
        } else {
            slock();
            me_lock(); /* the ME runs sceSasCore: no MIST task in between (me.c) */
            r = __sceSasCore(&sas, outbuf[b]);
            me_unlock();
            u32 endf = __sceSasGetEndFlag(&sas);
            for (int i = 0; i < sas_nv; i++) {
                if (V[i].running && V[i].age++ >= 2 && (endf >> i & 1)) {
                    V[i].running = 0;
                    vpb[i].pb[PB_STATE] = 0;
                    st_end++;
                }
                if (!V[i].running && retired_tmp[i]) {
                    free(retired_tmp[i]);
                    retired_tmp[i] = 0;
                }
            }
        }
        /* one audio channel for the voices and music */
        if (re4_snd_str && !mus_own_thread) {
            mus_mix(outbuf[b], GRAIN);
        }
        sunlock();
        if (r && n++ < 3) {
            glue_log("snd: sceSasCore %08x\n", r);
        }
        sceKernelSignalSema(ax_sema, 1);
        u32 dt = sceKernelGetSystemTimeLow() - t0;
        t_sum += dt;
        if (dt > t_max) {
            t_max = dt;
        }
        if ((rounds & 15) == 0) { /* the level stats on every 16th round only */
            for (int k = 0; k < GRAIN * 2; k++) {
                int s = outbuf[b][k];
                u32 m = s < 0 ? -s : s;
                sq += (u64)s * s;
                if (m > peak) {
                    peak = m;
                }
            }
            cnt += GRAIN * 2;
        }
        /* DMA: no cache snoop */
        if (src) {
            sceKernelDcacheWritebackRange(outbuf[b], GRAIN * 4);
            sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, outbuf[b]);
        } else {
            sceAudioOutputBlocking(ch, PSP_AUDIO_VOLUME_MAX, outbuf[b]);
        }
        b ^= 1;
        if (++rounds == 860 * 256 / GRAIN) { /* about 5 s */
            /* output rate check: samples played per wall second */
            static u32 t_5s;
            u32 now = sceKernelGetSystemTimeLow();
            if (t_5s) {
                glue_log("snd: output rate %u Hz (%u rounds in %u us)\n",
                         (u32)((u64)rounds * GRAIN * 1000000u / (now - t_5s)), rounds, now - t_5s);
            }
            t_5s = now;
            int act = 0;
            for (int i = 0; i < NV; i++) {
                act += V[i].running;
            }
            glue_log("snd: 5s: acquire %u on-req %u keyon %u end %u cb %u active %d nofree %u unmapped %u | mix rms %u "
                     "peak %u | thread us avg %u max %u gap max %u late %u | ax max %u lock wait %u burst %u | big "
                     "lock hold max %u at %p | stack free %d\n",
                     st_acq, st_onreq, st_keyon, st_end, st_cb, act, st_nofree, st_unmapped,
                     (u32)sqrt((double)sq / (double)cnt), peak, t_sum / rounds, t_max, gap_max, late, st_axmax,
                     st_axwait, st_axburst, glue_lock_hold_max, glue_lock_hold_ra, sceKernelGetThreadStackFreeSize(0));
            glue_lock_hold_max = 0;
            rounds = t_sum = t_max = peak = gap_max = late = 0;
            sq = cnt = 0;
            st_axmax = st_axwait = st_axburst = 0;
        }
    }
    return 0;
}

/* sound is on by default; nosound.txt next to the EBOOT turns it off (called once from main) */
void glue_snd_init(void)
{
    if (glue_switch_present("nosound.txt")) {
        glue_log("snd: nosound.txt: sound off\n");
        return;
    }
    /* own_mix 1, 2, 3 (A/B) */
    static const char *const mixf[3] = {"ownmix.txt", "mixcpu.txt", "nomix.txt"};
    for (int k = 0; k < 3; k++) {
        if (glue_switch_present(mixf[k])) {
            own_mix = k + 1;
        }
    }
    extern int me_worker;
    /* ME worker: no firmware ME, so no sceSasCore: the own mixer on the ME ring */
    if (me_worker && !own_mix) {
        own_mix = 1;
    }
    glue_dbg_flags(); /* reads smalloff.txt (gx.c) once */
    /* P2: music decoded and mixed by the own mixer */
    mus_raw_ok = (own_mix == 1 || own_mix == 2) && !(re4_smalloff & 4);
    sceKernelCreateLwMutex(&sas_mx, "re4_sas", PSP_LW_MUTEX_ATTR_RECURSIVE, 0, 0);
    char t[32];
    if (glue_switch_text("sas.txt", t, sizeof t)) {
        int nv = 0, gr = 0;
        sscanf(t, "%d %d", &nv, &gr);
        if (nv >= 8 && nv <= NV) {
            sas_nv = nv;
        }
        if (gr >= 64 && gr <= GRAIN_MAX && !(gr & 63)) {
            GRAIN = gr;
        }
    }
    glue_log("snd: voices %d grain %d, mixer %s\n", sas_nv, GRAIN,
             own_mix == 3 ? "none (nomix.txt)"
             : own_mix    ? (me_mode == 1 && own_mix == 1 ? "own (ME)" : "own (CPU)")
                          : "sceSasCore");
    if (!own_mix) {
        /* the firmware's sceSasCore library; PPSSPP needs no load */
        int m = sceUtilityLoadAvModule(PSP_AV_MODULE_SASCORE);
        int r = __sceSasInit(&sas, GRAIN, sas_nv, PSP_SAS_OUTPUTMODE_STEREO, OUT_RATE);
        glue_log("snd: load sascore module %08x, SasInit %08x\n", m, r);
        if (r) {
            return;
        }
    }
    sceKernelDcacheWritebackInvalidateRange(VS, sizeof VS); /* the ME owns VS from here on */
    {
        void mus_ms_own(void);
        mus_ms_own();
    } /* and the music states (P2) */
    re4_sound_off = 0;
    /* A/B: the streamed music off */
    if (glue_switch_present("nomusic.txt")) {
        glue_log("snd: nomusic.txt: streamed music off\n");
    } else {
        glue_log("snd: streamed music %s\n", mus_init() ? "on" : "off (ATRAC3 module or threads failed)");
    }
    snd_run = 1;
    ax_sema = sceKernelCreateSema("re4_ax", 0, 0, 64, 0);
    sceKernelStartThread(
        sceKernelCreateThread("re4_ax", ax_thread, 0x14, 16 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0), 0,
        0);
    sceKernelStartThread(
        sceKernelCreateThread("re4_snd", snd_thread, 0x10, 16 * 1024, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, 0),
        0, 0);
}
