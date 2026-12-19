/* me.h - work on the Media Engine through psp-media-engine-mist (2026-11-19).
 *
 * The firmware's ME program stays (sceSas, sceAtrac, sleep keep working); our task is injected as ME syscall 13 and
 * started per trigger. me.c (main CPU): MIST init, the job ring, the dispatcher thread, the GE fences, the audio lock.
 * me_task.c (runs on the ME as well): the task and the job kernels; no libc, no VFPU, no syscalls, -G0.
 *
 * Modes (me_mode): 0 off (the old CPU paths), 1 ME, 2 inline (the CPU runs each job at submit time and emits the same
 * GE sublist: PPSSPP has no ME, so it checks the job encoding). nome.txt next to the EBOOT forces 0. */
#ifndef RE4_ME_H
#define RE4_ME_H
#include <psptypes.h>
#include "psp_route_batch.h"
#include "psp_ot_batch.h"
#include "psp_sat_batch.h"

typedef float f32;

#define ME_ARENA (256 * 1024) /* W0 2026-12-14: was 128 KB; VP_CAP 256 -> 128 KB (CPU peak 34 KB, dev_a2) */                  /* ME output (indices, vertices) per GE list: the tail of gx.c's vertex pool;
                                                   2026-12-06: 512 KB + ring 64 tried on PS2 rooms (28 jobs a frame on the ME): 80 ms vs 76,
                                                   GE wait 4.6 -> 15.2 ms (the GE waits on the ME), device crashed after the run; reverted;
                                                   2026-11-21: was 64 KB, dev_172/173 1-4 overflows per 120 frames (big parts drawn
                                                   unclipped: the GE drops their off-window triangles); the CPU part peaks: gx vpool log;
                                                   full -> part drawn unclipped (me: arena full) */
#define ME_RING 64                              /* jobs in flight (power of two). 2026-12-14 W0: was 32 (also the per-list sublist cap) */
#define ME_SUBS 128                             /* clip sublists per list per frame. W0 (worldoff 1 = old caps 32 / 32): the
                                                   cliptab straddle runs made ~10 clip jobs a frame hit the 32 cap -> me_clip_run on the CPU (2.2 ms) */
#define ME_SUB_WORDS 16                         /* GE sublist per job */
#define ME_CLIP_VERTS 3000                      /* = NR_CLIP_VERTS */
#define ME_OC_MAX 16384                         /* = NR_OC_MAX */

typedef struct { f32 p[3], uv[2], c[4], n[3]; } MeCV;   /* = NrCV */

/* guard-band clip of one model part (nr_clip_part's loop): triangles inside every plane -> keep[] (indices into vb),
 * outside one plane -> dropped, crossing -> clipped into out[] (new vertices, vs bytes each, at most out_cap) */
typedef struct {
    const u8 *vb;
    const u16 *ix;
    u32 ni, nv;
    s32 vs, po, col, nrm;
    f32 k;
    f32 pl[5][4];
    f32 sp[4][4];                               /* the visible screen: a straddling triangle outside one plane is dropped */
    u16 *keep;
    u8 *out;
    u32 out_cap;
    u8 *oc;                                     /* ME_OC_MAX scratch */
    MeCV *poly;                                 /* 20 scratch */
    u32 nk, nn, use_oc;                         /* results */
} MeClip;

/* occlusion depth pyramid (occl.c): the GE's fog-depth map (OCCL_W x OCCL_H 8888, red = 255 x depth / far) -> max
 * levels 64x32, 32x16, 16x8, 8x4 of the red byte, OCCL_PYR bytes */
#define OCCL_W 128
#define OCCL_H 64
#define OCCL_PYR (64 * 32 + 32 * 16 + 16 * 8 + 8 * 4)
typedef struct { const u32 *src; u8 *dst; u32 *done, stamp; } MeOccl;   /* *done = stamp once dst is written back */

/* the sound mixer (snd.c's own mixer since 2026-11-27, replaces __sceSasCore): VAG decode, pitch, envelope, volume,
 * stereo mix of n samples. MeVoiceIn is written by the CPU (copied under the sound lock each round), MeVoiceSt only by
 * the mixer (the CPU reads end flags through an uncached pointer in ME mode). */
typedef struct {
    const u8 *vag;                              /* first VAG frame (16 bytes per 28 samples) */
    u32 frames;
    u32 on;                                     /* key-on serial: a change restarts the voice */
    u32 off;                                    /* key off (release) */
    u32 loop;                                   /* follow the frames' loop flags */
    s32 pitch;                                  /* 0x1000 = 1.0 at the output rate, 1..0x4000 */
    s32 vl, vr;                                 /* 0x1000 = unity */
} MeVoiceIn;
typedef struct {
    const u8 *fp, *lp, *ep;                     /* current frame, loop start frame, end */
    u32 on, end, fl, nib, phase;                /* serial seen, ended, frame flags, next nibble (28 = need a frame), 0 off 1 attack 2 sustain 3 release */
    s32 s1, s2, cur, nxt, frac, env, shift, filt;
} MeVoiceSt;                                    /* 64 bytes */
/* music (P2, 2026-12-14; smalloff 0x4 = old CPU decode + mus_mix): mus.c's decoder thread only reads the .vgs and copies
 * its VAG frames into a raw ring (32-byte entries: left frame, right frame); the mixer decodes and adds them. Byte 1 of
 * the left frame: first sample kept (0..27) | 0x80 history from h0 (loop start) | 0x40 history 0 (a seek); byte 1 of the
 * right frame: end sample (exclusive, 1..28). MeMusIn is written by the CPU, MeMusSt only by the mixer. */
typedef struct {
    const u8 *raw;                              /* ring of mask + 1 entries */
    u32 mask, wr;                               /* entries written (written back before wr is published) */
    u32 on;                                     /* stream serial: a change resets the state */
    u32 play;                                   /* 0: paused / not playing (nothing consumed) */
    s32 g0, g1;                                 /* gain Q15 at the start and the end of the block */
    s32 h0[2][2];                               /* history (s1, s2) per channel at the loop start */
} MeMusIn;                                      /* 52 bytes */
typedef struct {
    u32 on, rd, played, miss;                   /* serial seen, entries consumed, samples output, samples short in the last block */
    s32 h[2][2];
    u32 nl, pl;                                 /* decoded samples in buf, next one */
    s16 buf[2 * 28];
    u32 pad[10];
} MeMusSt;                                      /* 192 bytes */
typedef struct {
    const MeVoiceIn *in;
    MeVoiceSt *st;
    s16 *out;                                   /* n stereo frames */
    s32 *acc;                                   /* 2n scratch */
    u32 n, nv, me;                              /* me: on the ME (invalidate sample lines before reading) */
    const MeMusIn *mus_in;                      /* music streams added after the voices (P2) */
    MeMusSt *mus_st;
    u32 nmus;
} MeMixJob;
typedef struct {
    MeMixJob job;
    u32 pad0[16 - sizeof(MeMixJob) / 4 - 1];
    volatile u32 req;                           /* CPU line: request serial */
    volatile u32 done;                          /* ME line: request served */
    u32 pad1[15];
} __attribute__((aligned(64))) MeMix;
void me_mix_run(const MeMixJob *j);             /* the kernel (CPU and ME) */
void me_mix(const MeMixJob *j);                 /* me.c: on the ME when it runs, else on the calling CPU thread; returns when done */

enum { ME_JOB_PING = 0, ME_JOB_CLIP = 1, ME_JOB_OCCL = 2, ME_JOB_BONE_PROBE = 3, ME_JOB_BLEND_PROBE = 4, ME_JOB_ROUTE = 5, ME_JOB_OT = 6, ME_JOB_SAT = 7 };

typedef struct {
    u32 kind, seq;
    u32 list;                                   /* GE list (arena half) */
    u32 reset;                                  /* first job of the list's frame: arena cursor to 0 */
    u32 vt;                                     /* vertex type for the sublist (sceGuDrawArray's vtype, no index bits) */
    u32 *sub;                                   /* ME_SUB_WORDS: VTYPE/BASE/IADDR/VADDR/PRIM ... RET */
    MeClip c;
    union {
        MeOccl o;
        MeRouteBatch *route;
        MeOtBatch *ot;
        MeSatBatch *sat;
        struct {
            const f32 (*mat)[3][4];
            u32 (*words)[16];
            u32 count;
            f32 scale;
        } bones;
    };
} __attribute__((aligned(64))) MeJob;

/* me_task.c */
void me_clip_run(MeClip *c);                    /* the kernel (CPU and ME) */
void me_occl_run(const MeOccl *o);              /* the pyramid (CPU and ME) */
void me_job_run(MeJob *j, u32 *cursor, u8 *const *arena);   /* arena allocation + kernel + sublist; cursor per list */
int me_task(int index, void *param);            /* the MIST task: param = MeCtl */

typedef struct {
    MeJob *jobs;                                /* ME_RING */
    u8 *arena[2];                               /* ME_ARENA per GE list (vertex pool tails, gx.c) */
    volatile u32 wr;                            /* jobs submitted (CPU) */
    MeMix *mix;                                 /* the sound mixer request (set once at init) */
    volatile u32 quit;                          /* ME worker: 1 = the worker loop ends (CPU) */
    u32 flags;                                  /* CPU, set before the worker boots: ME_CTL_MIX_BATCH = the mix is served only between job batches (old, meoff 0x1) */
    u32 pad0[9];
    volatile u32 rd;                            /* jobs done (ME) */
    volatile u32 ntask, nkern;                  /* tasks run, jobs run (ME) */
    volatile u32 quit_ack;                      /* ME worker: the worker loop ended (ME) */
    volatile u32 bad;                           /* jobs the ME skipped: an output address outside user RAM / VRAM (ME) */
    volatile u32 idle;                          /* worker idle passes (ME, published every 64 passes; meoff round 2: ME load = 1 - rate / zero-load rate) */
    volatile u32 mixes, mix_between;            /* mixes served, of them between two ring jobs (ME) */
    u32 pad1[8];
} __attribute__((aligned(64))) MeCtl;
#define ME_CTL_MIX_BATCH 1u
void me_worker_loop(MeCtl *ctl);                /* ME worker: the ME's loop from the reset vector */
void me_exit(void);                             /* before the game exits: the worker loop ends */

/* me.c */
extern int me_mode;
u8 *gx_vpool_tail(int list);                    /* gx.c: ME_ARENA bytes at the end of the list's vertex pool */
void me_init(void);                             /* before the AV modules are loaded (MIST resets the ME) */
void me_lock(void);                             /* around firmware ME calls (sceSasCore, sceAtrac decode) */
void me_unlock(void);
void me_use_published_clip_inputs(void);
void me_list_begin(int list);                   /* kick_begin: the list's arena starts over */
u32 *me_clip_submit(const MeClip *c, u32 vt, int *slot);   /* NULL: ring full or mode 0 (caller clips on the CPU) */
void me_commit(int slot, u32 *fence);           /* after the CALL to the sublist was emitted at fence */
u32 *me_stall_limit(u32 *cur);                  /* kick(): not past the first unfinished job's CALL */
void me_drain(void);
int me_occl_submit(const MeOccl *o);    /* the pyramid as an ME job; 0: not taken (mode 0 or ring full: caller runs it) */                            /* kick_end: every job done before the list is finished */
extern u32 me_st_tris, me_st_kept, me_st_new;
extern u8 me_cpu_oc[ME_OC_MAX];                 /* CPU clip scratch, shared with nr_clip_part's CPU path */
extern MeCV me_cpu_poly[20];   /* clip results harvested at me_drain (for the nr: line) */
#endif
