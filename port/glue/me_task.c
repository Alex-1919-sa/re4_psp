/* me_task.c - code that runs on the Media Engine (and, for the same results, on the main CPU): the MIST task and the
 * job kernels. Rules for everything here (the ME has no libc, no VFPU, no syscalls, and the firmware's $gp):
 *   - no calls out of this file except the me-core-mapper inline cache ops in me_task;
 *   - no memset/memcpy, no struct copies (gcc turns them into libc calls): word loops;
 *   - -G0 (link.py), no jump tables, no loop-to-memset rewrites (pragma below);
 *   - check: psp-objdump -dr build/link/me_task.o | grep jal  -> nothing but the cache helpers.
 * The ME's cache is not coherent with the main CPU's: me_task invalidates what it reads (job, mesh data) and writes
 * back what it writes (outputs, sublist, done counter). Mesh data is written back by the CPU when it is built (the GE
 * reads it too); the arena and sublists are never touched by the main CPU's cache. */
#pragma GCC optimize("no-tree-loop-distribute-patterns", "no-jump-tables")
#include <pspgu.h>
#include <me-mist/me-mist-easy.h>
#include "me.h"
#include "psp_bone_words.h"

#define GECMD(c_, a_) (((u32)(c_) << 24) | ((u32)(a_) & 0xffffffu))
#define GEBASE(p_) GECMD(0x10, ((u32)(p_) >> 8) & 0xf0000u)

static inline f32 pd(const f32 *pl, const f32 *p) { return pl[0] * p[0] + pl[1] * p[1] + pl[2] * p[2] + pl[3]; }

static void cv_get(MeCV *o, const u8 *vb, u32 v, int col, int nrm, int vs, int po, f32 k)
{
    const u8 *q = vb + v * vs;
    const s16 *ps = (const s16 *)(q + po);
    for (int a = 0; a < 3; a++) o->p[a] = ps[a] * k;
    o->uv[0] = *(const u16 *)q; o->uv[1] = *(const u16 *)(q + 2);
    if (col) for (int a = 0; a < 4; a++) o->c[a] = q[4 + a];
    if (nrm) for (int a = 0; a < 3; a++) o->n[a] = (s8)q[po - 4 + a];
}

static void cv_put(u8 *q, const MeCV *o, int col, int nrm, int vs, int po, f32 k)
{
    for (int i = 0; i < vs; i++) q[i] = 0;
    f32 ik = 1.0f / k;
    s16 *ps = (s16 *)(q + po);
    for (int a = 0; a < 3; a++) { f32 x = o->p[a] * ik; ps[a] = (s16)(x > 32767.0f ? 32767 : x < -32768.0f ? -32768 : x + (x < 0 ? -0.5f : 0.5f)); }
    *(u16 *)q = (u16)(o->uv[0] + 0.5f); *(u16 *)(q + 2) = (u16)(o->uv[1] + 0.5f);
    if (col) for (int a = 0; a < 4; a++) q[4 + a] = (u8)(o->c[a] < 0 ? 0 : o->c[a] > 255 ? 255 : o->c[a] + 0.5f);
    if (nrm) for (int a = 0; a < 3; a++) q[po - 4 + a] = (u8)(s8)(o->n[a] < -127 ? -127 : o->n[a] > 127 ? 127 : (int)(o->n[a] + (o->n[a] < 0 ? -0.5f : 0.5f)));
}

static inline void cv_copy(MeCV *d, const MeCV *s)
{
    const u32 *a = (const u32 *)s;
    u32 *b = (u32 *)d;
    for (unsigned i = 0; i < sizeof(MeCV) / 4; i++) b[i] = a[i];
}

/* nr_clip_part's loop, moved here unchanged (2026-11-19): same math, same order, same results */
void me_clip_run(MeClip *c)
{
    const u8 *vb = c->vb;
    const u16 *ix = c->ix;
    const u32 ni = c->ni, nvtx = c->nv;
    const int vs = c->vs, po = c->po, col = c->col, nrm = c->nrm;
    const f32 k = c->k;
    const f32 (*pl)[4] = (const f32 (*)[4])c->pl;
    u16 *keep = c->keep;
    u8 *nv = c->out, *oc = c->oc;
    MeCV *poly = c->poly;
    u32 nk = 0, nn = 0;
    const int use_oc = nvtx <= ME_OC_MAX;
    if (use_oc) {
        f32 pk[5][4];                           /* the planes in the stream's s16 units (k folded in) */
        for (int q = 0; q < 5; q++) { for (int a = 0; a < 3; a++) pk[q][a] = pl[q][a] * k; pk[q][3] = pl[q][3]; }
        const f32 a0 = pk[0][0], b0 = pk[0][1], c0 = pk[0][2], d0 = pk[0][3], a1 = pk[1][0], b1 = pk[1][1], c1 = pk[1][2], d1 = pk[1][3];
        const f32 a2 = pk[2][0], b2 = pk[2][1], c2 = pk[2][2], d2 = pk[2][3], a3 = pk[3][0], b3 = pk[3][1], c3 = pk[3][2], d3 = pk[3][3];
        const f32 a4 = pk[4][0], b4 = pk[4][1], c4 = pk[4][2], d4 = pk[4][3];
        const u8 *vp = vb + po;
        for (u32 v = 0; v < nvtx; v++, vp += vs) {
            const s16 *ps = (const s16 *)vp;
            f32 x = ps[0], y = ps[1], z = ps[2];
            union { f32 f; u32 u; } e0, e1, e2, e3, e4;
            e0.f = a0 * x + b0 * y + c0 * z + d0; e1.f = a1 * x + b1 * y + c1 * z + d1;
            e2.f = a2 * x + b2 * y + c2 * z + d2; e3.f = a3 * x + b3 * y + c3 * z + d3;
            e4.f = a4 * x + b4 * y + c4 * z + d4;
            oc[v] = (u8)((e0.u >> 31) | (e1.u >> 31) << 1 | (e2.u >> 31) << 2 | (e3.u >> 31) << 3 | (e4.u >> 31) << 4);
        }
    }
    for (u32 t = 0; t + 2 < ni; t += 3) {
        if (use_oc && ix[t] < nvtx && ix[t + 1] < nvtx && ix[t + 2] < nvtx) {
            u32 o0 = oc[ix[t]], o1 = oc[ix[t + 1]], o2 = oc[ix[t + 2]];
            if (o0 & o1 & o2) continue;          /* outside one plane entirely */
            if (!(o0 | o1 | o2)) { keep[nk++] = ix[t]; keep[nk++] = ix[t + 1]; keep[nk++] = ix[t + 2]; continue; }
        }
        f32 pp[3][3], d[3][5];
        int bad[5] = {0, 0, 0, 0, 0};
        unsigned outside = 0;
        for (int a = 0; a < 3; a++) {
            const s16 *ps = (const s16 *)(vb + ix[t + a] * vs + po);
            for (int q = 0; q < 3; q++) pp[a][q] = ps[q] * k;
            for (int q = 0; q < 5; q++) { d[a][q] = pd(pl[q], pp[a]); if (d[a][q] < 0.0f) { bad[q]++; outside |= 1u << q; } }
        }
        int rej = 0;
        for (int q = 0; q < 5; q++) if (bad[q] == 3) rej = 1;
        if (rej) continue;                      /* outside one plane entirely */
        if (!outside || nn + 18 > c->out_cap) { keep[nk++] = ix[t]; keep[nk++] = ix[t + 1]; keep[nk++] = ix[t + 2]; continue; }
        int cnt = 3, cur = 0;
        for (int a = 0; a < 3; a++) cv_get(&poly[a], vb, ix[t + a], col, nrm, vs, po, k);
        /* Planes containing the original triangle only copy it. Start at
         * the first cut, then retain the original order for new vertices. */
        for (int q = 31 - __builtin_clz(outside); q >= 0 && cnt >= 3; q--) {
            int nc = 0;
            MeCV *src = poly + cur * 10, *dst = poly + (cur ^ 1) * 10;
            f32 da = pd(pl[q], src[0].p);
            for (int a = 0; a < cnt; a++) {
                const MeCV *A = &src[a], *B = a + 1 == cnt ? src : A + 1;
                f32 db = pd(pl[q], B->p);
                if (da >= 0.0f) cv_copy(&dst[nc++], A);
                if ((da >= 0.0f) != (db >= 0.0f)) {
                    f32 u = da / (da - db);
                    MeCV *o = &dst[nc++];
                    for (int a2 = 0; a2 < 3; a2++) { o->p[a2] = A->p[a2] + (B->p[a2] - A->p[a2]) * u; o->n[a2] = A->n[a2] + (B->n[a2] - A->n[a2]) * u; }
                    for (int a2 = 0; a2 < 2; a2++) o->uv[a2] = A->uv[a2] + (B->uv[a2] - A->uv[a2]) * u;
                    for (int a2 = 0; a2 < 4; a2++) o->c[a2] = A->c[a2] + (B->c[a2] - A->c[a2]) * u;
                }
                da = db;
            }
            cnt = nc; cur ^= 1;
        }
        MeCV *res = poly + cur * 10;
        for (int a = 1; a + 1 < cnt; a++) {
            cv_put(nv + (nn++) * vs, &res[0], col, nrm, vs, po, k);
            cv_put(nv + (nn++) * vs, &res[a], col, nrm, vs, po, k);
            cv_put(nv + (nn++) * vs, &res[a + 1], col, nrm, vs, po, k);
        }
    }
    c->nk = nk; c->nn = nn; c->use_oc = use_oc;
}

/* a clip job: outputs from the list's arena half, then the sublist the CPU's CALL points at. No room: the part is
 * drawn unclipped (as nr_clip_part's caller does when the vertex pool is full). */
void me_occl_run(const MeOccl *o)
{
    const u32 *s = o->src;
    u8 *d = o->dst;
    for (int y = 0; y < OCCL_H / 2; y++)
        for (int x = 0; x < OCCL_W / 2; x++) {
            const u32 *a = s + 2 * y * OCCL_W + 2 * x, *b = a + OCCL_W;
            u32 m = a[0] & 0xFF, t;
            if ((t = a[1] & 0xFF) > m) m = t;
            if ((t = b[0] & 0xFF) > m) m = t;
            if ((t = b[1] & 0xFF) > m) m = t;
            d[y * (OCCL_W / 2) + x] = (u8)m;
        }
    for (int w = OCCL_W / 2, h = OCCL_H / 2; w > 8; w >>= 1, h >>= 1) {
        u8 *n = d + w * h;
        for (int y = 0; y < h / 2; y++)
            for (int x = 0; x < w / 2; x++) {
                const u8 *a = d + 2 * y * w + 2 * x, *b = a + w;
                u8 m = a[0];
                if (a[1] > m) m = a[1];
                if (b[0] > m) m = b[0];
                if (b[1] > m) m = b[1];
                n[y * (w / 2) + x] = m;
            }
        d = n;
    }
}

void me_job_run(MeJob *j, u32 *cursor, u8 *const *arena)
{
    MeClip *c = &j->c;
    u8 *base = arena[j->list];
    if (j->reset) cursor[j->list] = 0;
    u32 cur = cursor[j->list], kb = (c->ni * 2 + 15) & ~15u;
    u32 *s = j->sub;
    int w = 0;
    if (cur + kb + 18 * (u32)c->vs > ME_ARENA) {
        c->keep = 0; c->out = 0;
        c->nk = c->ni; c->nn = 0; c->use_oc = 0;
        s[w++] = GECMD(0x12, j->vt | GU_INDEX_16BIT);
        s[w++] = GEBASE(c->ix); s[w++] = GECMD(0x02, c->ix);
        s[w++] = GEBASE(c->vb); s[w++] = GECMD(0x01, c->vb);
        s[w++] = GECMD(0x04, (GU_TRIANGLES << 16) | c->ni);
    } else {
        u32 cap = (ME_ARENA - cur - kb) / (u32)c->vs;
        c->keep = (u16 *)(base + cur);
        c->out = base + cur + kb;
        c->out_cap = cap < ME_CLIP_VERTS ? cap : ME_CLIP_VERTS;
        me_clip_run(c);
        cursor[j->list] = cur + kb + ((c->nn * (u32)c->vs + 15) & ~15u);
        if (c->nk) {
            s[w++] = GECMD(0x12, j->vt | GU_INDEX_16BIT);
            s[w++] = GEBASE(c->keep); s[w++] = GECMD(0x02, c->keep);
            s[w++] = GEBASE(c->vb); s[w++] = GECMD(0x01, c->vb);
            s[w++] = GECMD(0x04, (GU_TRIANGLES << 16) | c->nk);
        }
        if (c->nn) {
            s[w++] = GECMD(0x12, j->vt);
            s[w++] = GEBASE(c->out); s[w++] = GECMD(0x01, c->out);
            s[w++] = GECMD(0x04, (GU_TRIANGLES << 16) | c->nn);
        }
    }
    s[w++] = GECMD(0x0B, 0);                    /* RET */
}

/* ---- the sound mixer (2026-11-27): replaces __sceSasCore ----
 * VAG as sndconv.c decodes it (low nibble first), the frame flags as SAS reads them (4 loop start, bit 1 repeat, bit 0
 * end), linear interpolation for the pitch, the SAS SimpleADSR attack 0x80FF (exponential, rate 0: full in 6 samples),
 * sustain at full, and a short exponential release (~7 ms; AX key-off is immediate on the GameCube, this only avoids
 * the click). */
static const s32 VF0[5] = {0, 60, 115, 98, 122}, VF1[5] = {0, 0, -52, -55, -60};

static s32 mix_dec(MeVoiceSt *s, u32 me, u32 loop)
{
    if (s->end) return 0;
    if (s->nib == 28) {
        if (s->fl & 1) {                                        /* the frame just played was the last one */
            if ((s->fl & 2) && loop && s->lp) s->fp = s->lp;   /* a one-shot ends at the loop-end frame */
            else { s->end = 1; return 0; }
        }
        if (s->fp >= s->ep) { s->end = 1; return 0; }
        if (me && !((u32)s->fp & 63)) meCoreDcacheInvalidateRange((void *)s->fp, 64);
        u32 h = s->fp[0];
        s->shift = 12 - (s32)(h & 15); s->filt = (s32)(h >> 4); if (s->filt > 4) s->filt = 0;
        s->fl = s->fp[1];
        if (s->fl & 4) s->lp = s->fp;
        s->nib = 0;
        s->fp += 16;
    }
    u32 b = s->fp[-14 + (s->nib >> 1)];
    s32 n = (s32)((s->nib & 1) ? b >> 4 : b & 15);
    n = (n ^ 8) - 8;
    s->nib++;
    s32 y = ((VF0[s->filt] * s->s1 + VF1[s->filt] * s->s2 + 32) >> 6) + (s->shift >= 0 ? n << s->shift : n >> -s->shift);
    y = y > 32767 ? 32767 : y < -32768 ? -32768 : y;
    s->s2 = s->s1; s->s1 = y;
    return y;
}

#define MIX_BLK 128                             /* stereo frames per pass: the s32 accumulator (1 KB) stays in the cache */
void me_mix_run(const MeMixJob *j)
{
    const u32 n = j->n, me = j->me, nv = j->nv;
    s32 *acc = j->acc;
    for (u32 v = 0; v < nv; v++) {
        const MeVoiceIn *in = &j->in[v];
        MeVoiceSt *s = &j->st[v];
        if (s->on != in->on) {                                  /* key on */
            s->on = in->on; s->end = 0; s->phase = 1; s->env = 0;
            s->fp = in->vag; s->ep = in->vag + in->frames * 16; s->lp = 0;
            s->fl = 0; s->nib = 28; s->s1 = s->s2 = 0; s->frac = 0;
            if (me && ((u32)s->fp & 63)) meCoreDcacheInvalidateRange((void *)((u32)s->fp & ~63u), 64);
            s->cur = mix_dec(s, me, in->loop); s->nxt = mix_dec(s, me, in->loop);
        }
        if (s->phase && in->off) s->phase = 3;
    }
    for (u32 b0 = 0; b0 < n; b0 += MIX_BLK) {
        const u32 bn = n - b0 < MIX_BLK ? n - b0 : MIX_BLK;
        for (u32 k = 0; k < 2 * bn; k++) acc[k] = 0;
        for (u32 v = 0; v < nv; v++) {
            MeVoiceSt *s = &j->st[v];
            u32 ph = s->phase;
            if (!ph) continue;
            const MeVoiceIn *in = &j->in[v];
            const s32 pitch = in->pitch, vl = in->vl, vr = in->vr;
            const u32 loop = in->loop;
            s32 cur = s->cur, nxt = s->nxt, frac = s->frac, env = s->env;
            u32 k = 0;
            if (ph == 2) {                                      /* sustain: no envelope */
                for (; k < bn; k++) {
                    s32 x = cur + (((nxt - cur) * frac) >> 12);
                    acc[2 * k] += (x * vl) >> 12;
                    acc[2 * k + 1] += (x * vr) >> 12;
                    for (frac += pitch; frac >= 0x1000; frac -= 0x1000) {
                        cur = nxt;
                        nxt = mix_dec(s, me, loop);
                    }
                    if (s->end && cur == 0 && nxt == 0) { ph = 0; break; }
                }
            } else {
                for (; k < bn; k++) {
                    if (ph == 1) { env += env < 0x6000 ? 0x3800 : 0xE00; if (env >= 0x7FFF) { env = 0x7FFF; ph = 2; } }
                    else if (ph == 3) { env -= (env >> 5) + 1; if (env <= 0) { env = 0; ph = 0; break; } }
                    s32 x = cur + (((nxt - cur) * frac) >> 12);
                    x = (x * env) >> 15;
                    acc[2 * k] += (x * vl) >> 12;
                    acc[2 * k + 1] += (x * vr) >> 12;
                    for (frac += pitch; frac >= 0x1000; frac -= 0x1000) {
                        cur = nxt;
                        nxt = mix_dec(s, me, loop);
                    }
                    if (s->end && cur == 0 && nxt == 0) { ph = 0; break; }
                }
            }
            s->cur = cur; s->nxt = nxt; s->frac = frac; s->env = env; s->phase = ph;
            if (!ph) s->end = 1;
        }
        s16 *o = j->out + 2 * b0;
        for (u32 k = 0; k < 2 * bn; k++) { s32 x = acc[k]; o[k] = (s16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
    }
}

/* ---- the ME side ---- */
static u8 me_oc[ME_OC_MAX] __attribute__((aligned(64)));
static MeCV me_poly[20] __attribute__((aligned(64)));
static u32 me_cursor[2];
#define ME_JOBS_PER_TASK 3                      /* ~0.25 ms each: the firmware's SAS/ATRAC calls wait for the task */

static inline void inv(const void *p, u32 n) { if (n) meCoreDcacheInvalidateRange((void *)((u32)p & ~63u), (((u32)p & 63u) + n + 63u) & ~63u); }
static inline void wb(const void *p, u32 n) { if (n) meCoreDcacheWritebackRange((void *)((u32)p & ~63u), (((u32)p & 63u) + n + 63u) & ~63u); }

/* ME-side address guard (2026-11-28): the custom core lifts the ME's RAM / register limits, so a bad pointer in a job
 * would let the ME write kernel memory or hardware registers. Every output range must lie in VRAM or user RAM. */
static inline int me_addr_ok(const void *p, u32 n)
{
    u32 a = (u32)p & 0x1FFFFFFFu;               /* cached / uncached alias alike */
    return (a >= 0x04000000u && a + n <= 0x04200000u) || (a >= 0x08800000u && a + n <= 0x0C000000u);
}
static int me_job_ok(const MeCtl *ctl, const MeJob *j)
{
    if (j->kind == ME_JOB_CLIP)
        return j->list < 2 && me_addr_ok(j->sub, ME_SUB_WORDS * 4) && me_addr_ok(ctl->arena[j->list], ME_ARENA);
    if (j->kind == ME_JOB_OCCL) return me_addr_ok(j->o.dst, OCCL_PYR) && me_addr_ok(j->o.done, 4);
    if (j->kind == ME_JOB_BONE_PROBE || j->kind == ME_JOB_BLEND_PROBE)
        return j->bones.count <= 4096 && me_addr_ok(j->bones.words, j->bones.count * sizeof *j->bones.words);
    return 1;
}

/* one pass over the mixer request and up to max ring jobs; 1 when it did any work. The MIST task (me_task) and the
 * reset-vector worker (me_worker_loop, the default) share it. */
static int me_pass(MeCtl *ctl, int max)
{
    int did = 0;
    inv(ctl, sizeof *ctl);
    MeMix *mx = ctl->mix;
    if (mx) {                                   /* the sound mix first: the audio thread waits for it */
        inv(mx, sizeof *mx);
        if (mx->req != mx->done && !(me_addr_ok(mx->job.out, mx->job.n * 4) && me_addr_ok(mx->job.st, mx->job.nv * sizeof *mx->job.st))) {
            ctl->bad++; mx->done = mx->req; wb((const void *)&mx->done, 64);   /* bad mix request: served empty, the CPU's timeout path does not fire */
        } else if (mx->req != mx->done) {
            const MeMixJob *mj = &mx->job;
            inv(mj->in, mj->nv * sizeof *mj->in);
            inv(mj->st, mj->nv * sizeof *mj->st);
            me_mix_run(mj);
            wb(mj->st, mj->nv * sizeof *mj->st);
            wb(mj->out, mj->n * 4);
            mx->done = mx->req;
            wb((const void *)&mx->done, 64);
            did = 1;
        }
    }
    u32 rd = ctl->rd, wr = ctl->wr;
    for (int n = 0; rd != wr && n < max; n++) {
        did = 1;
        MeJob *j = &ctl->jobs[rd % ME_RING];
        inv(j, sizeof *j);
        if (!me_job_ok(ctl, j)) {               /* skipped and counted (the CPU logs ctl->bad); a clip job's sublist (if it is valid) returns at once */
            ctl->bad++;
            if (j->kind == ME_JOB_CLIP && me_addr_ok(j->sub, 4)) { j->sub[0] = 0x0Bu << 24; wb(j->sub, 4); }
        } else if (j->kind == ME_JOB_CLIP) {
            MeClip *c = &j->c;
            inv(c->vb, c->nv * (u32)c->vs);
            inv(c->ix, c->ni * 2);
            c->oc = me_oc; c->poly = me_poly;
            me_job_run(j, me_cursor, ctl->arena);
            if (c->keep) wb(c->keep, c->nk * 2);
            if (c->out) wb(c->out, c->nn * (u32)c->vs);
            wb(j->sub, ME_SUB_WORDS * 4);
            wb(j, sizeof *j);
        } else if (j->kind == ME_JOB_OCCL) {
            inv(j->o.src, OCCL_W * OCCL_H * 4);
            me_occl_run(&j->o);
            wb(j->o.dst, OCCL_PYR);
            *j->o.done = j->o.stamp;
            wb(j->o.done, 4);
        } else if (j->kind == ME_JOB_BONE_PROBE || j->kind == ME_JOB_BLEND_PROBE) {
            inv(j->bones.mat, j->bones.count * sizeof *j->bones.mat);
            inv(j->bones.words, j->bones.count * sizeof *j->bones.words);
            for (u32 i = 0; i < j->bones.count; ++i) {
                if (j->kind == ME_JOB_BONE_PROBE) {
                    re4_pack_bone_words(j->bones.mat[i], j->bones.words[i], i, j->bones.scale);
                    continue;
                }
                f32 m[3][4] = {{0}};
                float total = 0;
                for (int bone = 0; bone < 3; ++bone) {
                    float rate = re4_probe_weight(i, bone, total);
                    total += rate;
                    const f32 (*src)[4] = j->bones.mat[(i + 13 * bone) % j->bones.count];
                    for (int row = 0; row < 3; ++row)
                        for (int col = 0; col < 4; ++col)
                            m[row][col] += src[row][col] * rate;
                }
                re4_pack_bone_words(m, j->bones.words[i], i, j->bones.scale);
            }
            wb(j->bones.words, j->bones.count * sizeof *j->bones.words);
        }
        rd++;
        ctl->rd = rd; ctl->nkern++;
        wb((const void *)&ctl->rd, 64);
    }
    return did;
}

MIST_TASK(me_task, index, param, {
    MeCtl *ctl = (MeCtl *)param;
    me_pass(ctl, ME_JOBS_PER_TASK);
    ctl->ntask++;
    wb((const void *)&ctl->rd, 64);
});

/* ME worker (default; mist.txt = off): the ME runs this loop from the reset vector (psp-media-engine-custom-core) instead of the firmware's ME
 * program: no trigger, no CPU thread. It polls the ring and the mixer request until ctl->quit. */
void me_worker_loop(MeCtl *ctl)
{
    for (;;) {
        if (!me_pass(ctl, 1 << 30)) {
            if (ctl->quit) break;                       /* inv in me_pass read it fresh */
            for (volatile int i = 0; i < 400; i++) {}   /* ~2 us idle: fewer bus reads while the ring is empty */
        } else {
            ctl->ntask++;
            wb((const void *)&ctl->rd, 64);
        }
    }
    ctl->quit_ack = 1;
    wb((const void *)&ctl->rd, 64);
}
