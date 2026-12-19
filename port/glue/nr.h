/* nr.h - the native renderer: draws all 3D models, static and skinned. Part of gx.c (included at its end, uses its
 * helpers: sidecar entries, texture binding, lights, matrices).
 *
 * The game's ModelRender (trans.cpp) hands a static model here instead of running commonModelTrans. Per
 * (model data, texture set) one GE call list is built once: per part the texture words (swizzled T4 / CLUT, VRAM),
 * alpha test, vertex type and the sidecar's strip or list. Per instance and frame the CPU writes only the matrices,
 * the lights, the material colour and one CALL. No GX state, no TEV, no per-part lookups. */

/* nostatic.txt (probe r4, render state only): 1 no rigid model parts drawn, 2 only the guard-band clipped ones drawn */
static int nr_texnear, nr_nostatic;
/* nr_texnear: texnear.txt (probe): model textures sampled GU_NEAREST (texture-fetch share of the GE time; wrong look)
 */

typedef struct NrMesh {
    struct NrMesh *next;
    const void *d, *tpl, *atpl;
    GeHead box; /* all parts: model-space box (lights_select) */
    u8 frac, col, nrm, bad, skin, vc, dyn;
    /* hash of the model's texture-change table the fragments were built with */ /* vc: 0 not drawn yet, 1 vertex
                                                                                    colours, 2 plain (nr_plain) */
    u32 tchg;
    /* parts; per part a GE fragment (CALL, RET) and its sidecar entry */
    u16 np;
    /* rigid: [2i] near, [2i+1] far (texture state + draw); skinned: [2i] texture state */
    u32 **frag;
    /* rigid: triangles of frag[3i] near, frag[3i+1] far, frag[3i+2] far2 (NR_LV) */
    u32 *ptri;
    const DlEnt **ent;
    /* big parts (flags 0x20): the texture state alone, for the guard-band clipper (nr_clip_part) */
    u32 **sfrag;
    /* entry after immutable texture state in each rigid fragment */
    u32 **draw;
    /* exact equal command prefixes share an id within this mesh */
    u16 *state_id;
    u8 *bb; /* billboard blob (bbbake.py, sidecar key BB_K1 / k2) or 0 */
    /* hybrid far level (hybrid.py, key CROWN_K1): the twigs as billboards, drawn with the far lists */
    u8 *crown;
    struct {
        u32 *list;
        u32 parts, tris, own;
    } packet[3];
    u32 *billboard_state[2]; /* texture lists for the mesh billboard and crown */
    u32 billboard_tris;      /* far LOD triangles behind a whole-model billboard */
    u32 k2;                  /* model content key (trisdump.txt) */
    /* a part binds a DXT texture: the next CLUT load needs ge_clut_pre (nr_state_call) */
    u8 dxt;
    /* rigid: the part boxes packed in one array: the part loop read them through m->ent[i]->h, two dependent
     * cache misses per part (device cpusamp: those two loads ~0.5 ms a frame in r101). skip = no entry (ent[i] NULL) */
    struct NrPBox {
        s16 bmin[3], bmax[3];
        u8 small, skip;
        u16 pad;
    } *pbox;
} NrMesh;

/* (r50d candle glow in wrong colours, PSP only): the DXT -> CLUT reset (gx.c ge_clut_pre) was recorded into a fragment
 * only when a DXT texture happened to be bound while recording; replayed in another order it was missing. Now fragments
 * never hold it: the mesh draw does it before, the few meshes with a DXT part before every state list and for the next
 * draw after them. */
static int nr_cur_dxt;
static inline void nr_state_call(const void *list)
{
    ge_clut_pre();
    sceGuCallList(list);
    ge_tex_dxt = nr_cur_dxt;
}

#define NR_HASH 256
static NrMesh *nr_tab[NR_HASH];
/* built meshes: vertices, list indices, strip indices (sharing check) */
static u32 nr_snv, nr_sni, nr_sns;
static u32 nr_small, nr_skinned, nr_culled, nr_inst, nr_built, nr_badn, nr_why[32], nr_frame_tris;
static u32 nr_upload_cmds;
static u32 nr_ftris, nr_fbudget_frame; /* triangle budget state (nr_budget_frame) */
static f32 nr_far_scale = 1.0f;
static u32 nr_budget_over, nr_budget_peak;
static u32 nr_shadow_n, nr_shadow_miss;
static int nr_cm; /* nr_draw left the GE's colour material on */
/* entry bytes of meshes drawn plain / with vertex colours (memory study) */
static u32 nr_vc_plain, nr_vc_col, nr_trim_n, nr_trim_saved;
/* nr_part: texture state only (the clipper draws the part itself) */
static int nr_nodraw;
static u32 nr_clip_parts, nr_clip_tris, nr_clip_new, nr_clip_verts, nr_clip_idx;
/* cliptab.py cells per log period: drawn whole, clipped, skipped */
static u32 nr_ck_in, nr_ck_clip, nr_ck_out;
static u32 nr_clip_state_saved;
/* nrclipstate.txt: skip repeated exact texture-state lists in clipped part runs */
static int nr_clip_state_reuse;

/* crowns: meshes with one; per 120 frames: drawn, far instances without a fitting view (full mesh) */
static u32 nr_cr_n, nr_cr_draws, nr_cr_near;
/* billboards: meshes with one, blob bytes; per 120 frames: draws, mesh tris they replaced, instances with one drawn as
 * mesh */
static u32 nr_bb_n, nr_bb_bytes, nr_bb_draws, nr_bb_saved, nr_bb_near, nr_bbq_runs;
static u32 nr_bb_density_keep = 100, nr_bb_density_drop;
#define NR_LV 3 /* fragment levels per rigid part: near, far, far2 */
/* 0 corners, 1 support, 2 verify support, 3 mesh mask, 4 verify mesh mask */
static int nr_clipbox_mode = 1;
static u32 nr_clipbox_compared, nr_clipbox_bad;
/* level probe (per 120 frames): draws, triangles, draws whose level has its own fragment */
static u32 nr_lv_draw[NR_LV], nr_lv_tris[NR_LV], nr_lv_own[NR_LV];
static int nr_packet_mode;
static u32 nr_bb_fast_frame = ~0u, nr_bb_texlist_frame = ~0u;
static u32 nr_packet_bytes, nr_packet_hits, nr_packet_parts, nr_packet_bad;
/* part loop: parts tested / plane tests the model box made unnecessary */
static u32 nr_bmask_parts[2];
#define NR_PACKET_BUDGET (64u * 1024u)

/* room change / sidecar entries freed: the lists point into them */
static void nr_flush(void)
{
    for (int i = 0; i < t4_nkeep; i++) {
        free_late(t4_keep[i]);
    }
    t4_nkeep = 0;
    nr_bb_n = nr_bb_bytes = nr_cr_n = 0;
    for (int i = 0; i < NR_HASH; i++) {
        NrMesh *m = nr_tab[i];
        while (m) {
            NrMesh *n = m->next;
            for (u32 i = 0; m->frag && i < NR_LV * m->np; i++) {
                if (i % NR_LV == 0 ||
                    (m->frag[i] != m->frag[i - 1] && (i % NR_LV < 2 || m->frag[i] != m->frag[i - 2]))) {
                    free_late(m->frag[i]);
                }
            }
            for (u32 i = 0; m->sfrag && i < m->np; i++) {
                free_late(m->sfrag[i]);
            }
            for (int l = 0; l < NR_LV; ++l) {
                free_late(m->packet[l].list);
            }
            free_late(m->billboard_state[0]);
            free_late(m->billboard_state[1]);
            free_late(m->bb);
            free_late(m->crown);
            free(m->sfrag);
            free(m->frag);
            free(m->ent);
            free(m->ptri);
            free(m->draw);
            free(m->state_id);
            free(m->pbox);
            free(m);
            m = n;
        }
        nr_tab[i] = 0;
    }
    nr_packet_bytes = 0;
}

int nr_enabled(void)
{
    if (st_frames % 120 == 0) {
        static u32 lf;
        if (lf != st_frames) {
            lf = st_frames;
            glue_log("nr: per 120 frames: %u instances (%u culled, %u small, %u skinned), %u tris/frame; meshes built "
                     "%u, refused %u; fallbacks:",
                     nr_inst, nr_culled, nr_small, nr_skinned, nr_frame_tris / 120, nr_built, nr_badn);
            for (int i = 0; i < 32; i++) {
                if (nr_why[i]) {
                    glue_log(" %d:%u", i, nr_why[i]);
                }
            }
            glue_log(" | tex psm:nomip/mip");
            for (int i = 0; i < 16; i++) {
                if (tex_census[i][0] | tex_census[i][1]) {
                    glue_log(" %d:%u/%u", i, tex_census[i][0], tex_census[i][1]);
                }
            }
            glue_log(" | shadow quads %u (no texture %u) |", nr_shadow_n, nr_shadow_miss);
            nr_shadow_n = nr_shadow_miss = 0;
            glue_log(" | budget scale %.2f over %u peak %u | fog %d %.0f..%.0f col %06x far %.0f/%.0f lod %.0f |",
                     nr_far_scale, nr_budget_over, nr_budget_peak, fog_on, fog_s, fog_e, (unsigned)fog_col, dl_far,
                     dl_far_prop, dl_lod_dist);
            nr_budget_over = nr_budget_peak = 0;
            nr_clip_tris += me_st_kept;
            nr_clip_new += me_st_new;
            me_st_kept = me_st_new = 0;
            glue_log(" | clip %u parts %u kept %u new tris, %u verts %u idx tested, %u state calls saved | cells in %u "
                     "clip %u out %u |",
                     nr_clip_parts, nr_clip_tris, nr_clip_new, nr_clip_verts, nr_clip_idx, nr_clip_state_saved,
                     nr_ck_in, nr_ck_clip, nr_ck_out);
            nr_clip_parts = nr_clip_tris = nr_clip_new = nr_clip_verts = nr_clip_idx = nr_clip_state_saved = 0;
            nr_ck_in = nr_ck_clip = nr_ck_out = 0;
            glue_log(" vc plain %u KB col %u KB, trimmed %u entries %u KB |", nr_vc_plain >> 10, nr_vc_col >> 10,
                     nr_trim_n, nr_trim_saved >> 10);
            if (st_near_frames) {
                glue_log(" near clip: %u frames, %u draws |", st_near_frames, st_near_draws);
            }
            st_near_frames = st_near_draws = 0;
            glue_log(" billboards %u draws in %u queue runs (%u tris/frame replaced, %u as mesh), density drops %u, "
                     "keep %u%%, %u meshes %u KB | crowns %u draws, %u far as full mesh, %u meshes |",
                     nr_bb_draws, nr_bbq_runs, nr_bb_saved / 120, nr_bb_near, nr_bb_density_drop, nr_bb_density_keep,
                     nr_bb_n, nr_bb_bytes >> 10, nr_cr_draws, nr_cr_near, nr_cr_n);
            nr_bb_draws = nr_bb_saved = nr_bb_near = nr_cr_draws = nr_cr_near = nr_bbq_runs = nr_bb_density_drop = 0;
            glue_log(" lv draws %u/%u/%u own %u/%u tris/frame %u/%u/%u lod2 %.0f |", nr_lv_draw[0], nr_lv_draw[1],
                     nr_lv_draw[2], nr_lv_own[1], nr_lv_own[2], nr_lv_tris[0] / 120, nr_lv_tris[1] / 120,
                     nr_lv_tris[2] / 120, dl_lod2_dist);
            memset(nr_lv_draw, 0, sizeof nr_lv_draw);
            memset(nr_lv_tris, 0, sizeof nr_lv_tris);
            memset(nr_lv_own, 0, sizeof nr_lv_own);
            glue_log(" built: %u verts, %u list idx, %u strip idx; persistent transfers %u\n", nr_snv, nr_sni, nr_sns,
                     nr_upload_cmds);
            glue_log("nr bmask: parts/frame %u, tests skipped/frame %u of 6 each\n", nr_bmask_parts[0] / 120,
                     nr_bmask_parts[1] / 120);
            nr_bmask_parts[0] = nr_bmask_parts[1] = 0;
            if (nr_packet_mode) {
                glue_log("nr packet: %u models, %u parts, %u mismatches, %u bytes\n", nr_packet_hits, nr_packet_parts,
                         nr_packet_bad, nr_packet_bytes);
                nr_packet_hits = nr_packet_parts = nr_packet_bad = 0;
            }
            if (nr_clipbox_compared) {
                glue_log("clipbox: %u comparisons, %u mismatches\n", nr_clipbox_compared, nr_clipbox_bad);
                nr_clipbox_compared = nr_clipbox_bad = 0;
            }
            nr_inst = nr_culled = nr_small = nr_skinned = nr_frame_tris = 0;
            memset(nr_why, 0, sizeof nr_why);
        }
    }
    return 1;
}

void nr_reject(u32 why) { nr_why[why < 32 ? why : 31]++; }

/* the game's per-model texture change (cTexChg::move: texObj[dst] = texObj[src], in order; costumes: Leon's vest,
 * gloves): the mapping applies to every mesh built while it is set, and is part of the mesh key. */
static u8 nr_tc_map[256];
static u32 nr_tc_hash;
void nr_set_texchg(const u8 *tbl, u32 n)
{
    u32 h = 0;
    if (n && tbl && n <= 64) {
        for (u32 i = 0; i < 256; i++) {
            nr_tc_map[i] = (u8)i;
        }
        h = 0x811C9DC5u;
        for (u32 k = 0; k < n; k++) {
            nr_tc_map[tbl[2 * k]] = nr_tc_map[tbl[2 * k + 1]];
            h = (h ^ tbl[2 * k]) * 0x01000193u;
            h = (h ^ tbl[2 * k + 1]) * 0x01000193u;
        }
    }
    nr_tc_hash = h;
}

/* the GX texture object of texture i of the info's texture set (trans.cpp commonModelTrans) */
static int nr_texobj(TexObj *t, const u8 *tpl, const u8 *atpl, u32 i, int s16uv)
{
    if (nr_tc_hash && i < 256) {
        i = nr_tc_map[i];
    }
    u32 n = *(const u32 *)(tpl + 4); /* TEXPalette: version, count, descriptor array */
    const u8 *set = tpl;
    if (n == 0 || i >= n) {
        if (!atpl) {
            return 0;
        }
        set = atpl;
        if (n) {
            i -= n;
        }
    }
    if (i >= *(const u32 *)(set + 4)) {
        return 0;
    }
    const u8 *desc = *(const u8 *const *)(set + 8) + i * 8;
    const u8 *th = *(const u8 *const *)desc;
    if (!th) {
        return 0;
    }
    int ws = s16uv ? 1 : (int)*(const u32 *)(th + 0x0C), wt = s16uv ? 1 : (int)*(const u32 *)(th + 0x10);
    GXInitTexObj(t, *(void *const *)(th + 8), *(const u16 *)(th + 2), *(const u16 *)th, (int)*(const u32 *)(th + 4), ws,
                 wt, 0);
    if (*(const u32 *)(th + 0x14) == TEX_STAMP) {
        t->key = *(const u32 *)(th + 0x18);
        t->desc = *(const u32 *)(th + 0x1C);
    }
    return 1;
}

static int nr_tex_wrap(int w) { return w == 0 ? GU_CLAMP : GU_REPEAT; }

/* a compact GE-skinned entry (only the skin section kept) used rigidly: models the game draws rigidly (be_flag 0x4000)
 * with data converted skinned need the entry's own vertex / index arrays. A second, full entry (twin); the compact one
 * stays (GE skinned draws of the same list hold pointers into it). Leon's missing parts. */
static DlEnt *dl_twin(DlEnt *e)
{
    if (e->twin) {
        return e->twin;
    }
    void *blob;
    u32 size;
    if (!glue_ge_find(dl_key(e->dl, e->nbytes), e->k2, &blob, &size)) {
        return 0;
    }
    DlEnt *t = calloc(1, sizeof *t);
    if (!t) {
        free(blob);
        return 0;
    }
    t->dl = e->dl;
    t->nbytes = e->nbytes;
    t->k2 = e->k2;
    t->chk = e->chk;
    dl_fill(t, blob, size, 0);
    dl_mem += t->bytes;
    sk_reload++;
    return e->twin = t;
}

/* one part into the open call list; 0 = cannot be drawn natively */
/* nr_frag: texture state + one PRIM word per strip (strips.py: at most 4000) */
#define FRAG_WORDS 4200
static int nr_part(NrMesh *m, const u8 *part, int far, u32 *bytes, u32 *tris, int s16uv, const DlEnt **skin_e, int skin)
{
    const u8 *dl = part + 0x20;
    u32 n = *(const u32 *)(part + 0x18);
    if (n < 8) {
        return 1;
    }
    u32 hh = ((u32)dl >> 5) % DL_HASH;
    DlEnt *e = dl_tab[hh];
    for (; e; e = e->next) {
        if (e->dl == dl && e->nbytes == n && e->k2 == dl_k2 && e->chk == dl_check(dl, n)) {
            break;
        }
    }
    if (!e) {
        if (!(e = dl_load(dl, n))) {
            nr_why[24]++;
            return 0;
        }
        e->next = dl_tab[hh];
        dl_tab[hh] = e;
    }
    const GeHead *h = e->h;
    if (!h->ni) {
        return 1;
    }
    /* a GE-skinned sidecar entry of a rigid (be_flag 0x4000) model: the full arrays again */
    if (!skin && e->compact) {
        if (!(e = dl_twin(e))) {
            nr_why[25]++;
            return 0;
        }
        h = e->h;
    }
    if (skin ? !e->sk || e->btex : e->compact || e->btex) {
        nr_why[25]++;
        return 0;
    }
    /* the game's prelit colours, once (as dl_draw) */
    if (!skin && h->col && !e->lit && !e->trimmed && !e->scn) {
        const u8 *ac = *(const u8 *const *)(m->d + 0x0C);
        int vcs = vsz(1, h->flags & 1);
        u8 *o = (u8 *)e->vb + 4;
        for (u32 i = 0; i < h->nv0; i++) {
            *(u32 *)(o + i * vcs) = *(const u32 *)(ac + e->cidx[i] * 4);
        }
        for (u32 i = h->nv0; i < h->nv; i++) {
            *(u32 *)(o + i * vcs) = avg_rgba(*(u32 *)(o + e->par[(i - h->nv0) * 2] * vcs),
                                             *(u32 *)(o + e->par[(i - h->nv0) * 2 + 1] * vcs));
        }
        sceKernelDcacheWritebackRange((void *)e->vb, h->nv * vcs);
        e->lit = 1;
    }
    /* texture: the part's material texture; alpha-texture parts the colour + mask pair, alpha tested */
    u8 flag = part[0x0B], mt = part[0x0C], at = part[0x0E];
    /* GXInitTexObj clears a whole GXTexObj (0x20 bytes, TexObj is 20) */
    union {
        TexObj o;
        u32 gx[8];
    } tu, au;
    TexObj *tp = &tu.o, *ap = &au.o;
    if (!nr_texobj(tp, m->tpl, m->atpl, mt, s16uv)) {
        nr_why[26]++;
        return 0;
    }
    ge_clut = 0;
    /* gecycle 7: no texture state, untextured (GE split probe) */
    if ((gem == 7 || gem == 3) && ge_fixed) {
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDisable(GU_ALPHA_TEST);
        goto notex;
    }
    bound_mf = 0;
    if (flag & 4) {
        /* PS2 rooms keep the alpha in the colour texture and `at` names an unrelated texture: no pair, so
           the colour texture alone, alpha tested on its own alpha */
        if (!(nr_texobj(ap, m->tpl, m->atpl, at, s16uv) && tex_bind_pair(tp, ap)) && !tex_bind_native(tp)) {
            nr_why[27]++;
            return 0;
        }
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(GU_GREATER, part[0x14], 0xFF);
    } else {
        if (!tex_bind_native(tp)) {
            nr_why[28]++;
            return 0;
        }
        sceGuDisable(GU_ALPHA_TEST);
    }
    /* no sceGuTexFunc here: its register (201, TFUNC) also holds the colour doubling, which nr_draw sets per draw */
    sceGuEnable(GU_TEXTURE_2D);
    if (__builtin_expect(nr_texnear, 0)) {
        sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    } else {
        /* GU_LINEAR never sampled the levels the bind sends */
        sceGuTexFilter(bound_lv > 1 && (mipf_on || bound_mf) ? GU_LINEAR_MIPMAP_NEAREST : GU_LINEAR, GU_LINEAR);
    }
    sceGuTexWrap(nr_tex_wrap(tp->ws), nr_tex_wrap(tp->wt));
    f32 sx = (f32)tp->w / pow2(tp->w), sy = (f32)tp->h / pow2(tp->h);
    if (h->flags & 2) {
        sceGuTexScale(sx * 128.0f, sy * 128.0f);
        sceGuTexOffset(-128.0f * sx, -128.0f * sy);
    } else {
        sceGuTexScale(sx, sy);
        sceGuTexOffset(0.0f, 0.0f);
    }
notex:
    /* skinned: state only; the draw is per instance (bones), nr_draw */
    if (skin) {
        if (m->frac != h->frac && m->box.nv) {
            nr_why[29]++;
            return 0;
        }
        m->frac = h->frac;
        m->nrm |= h->flags & 1;
        for (int k = 0; k < 3; k++) {
            if (!m->box.nv || h->bmin[k] < m->box.bmin[k]) {
                m->box.bmin[k] = h->bmin[k];
            }
            if (!m->box.nv || h->bmax[k] > m->box.bmax[k]) {
                m->box.bmax[k] = h->bmax[k];
            }
        }
        m->box.nv = 1;
        *skin_e = e;
        return 1;
    }
    /* vertices: the entry's buffer (coloured models: with the colours), strip when shorter than the list */
    int col = h->col, nrm = h->flags & 1;
    int vt = GU_TEXTURE_16BIT | (nrm ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_INDEX_16BIT | GU_TRANSFORM_3D |
             (col ? GU_COLOR_8888 : 0);
    int sl = far && e->idx_lod;
    const u16 *ix = e->idx, *st = e->strip;
    u32 ni = h->ni, ns = e->ns;
    if (sl) {
        ix = e->idx_lod;
        ni = h->ni_lod;
        st = e->strip_lod;
        ns = e->ns_lod;
    }
    /* dl_trim: only the unindexed streams are left (drawn plain) */
    if (e->trimmed) {
        int k = far; /* unv[1] / unv[2] fall back to the level before */
        vt = GU_TEXTURE_16BIT | (e->unvs == 14 ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_TRANSFORM_3D;
        if (!nr_nodraw && !(gem == 2 && ge_fixed)) {
            sceGuDrawArray(wire_on ? GU_LINE_STRIP : e->unprim[k], vt, e->unc[k], 0, e->unv[k]),
                *bytes += e->unc[k] * ge_fetch_bytes(vt);
        }
        col = 0;
        nrm = e->unvs == 14;
    } else if (nr_nodraw)
        ;
    else if (gem == 2 && ge_fixed)
        ; /* gecycle 2: no rigid draws */
    /* strips.py scenery: separate strips, then the single triangles, all sequential; the GE reads on after a PRIM */
    else if (e->scn) {
        const u16 *c = e->scn_cnt[sl];
        u32 k = e->scn_prims[sl] & 0xFFFF, sg = e->scn_prims[sl] >> 16, n = sg;
        sceGuDrawArray(wire_on ? GU_LINE_STRIP
                       : k     ? GU_TRIANGLE_STRIP
                               : GU_TRIANGLES,
                       vt & ~GU_INDEX_16BIT, k ? c[0] : sg, 0, sl ? e->vb_lod : e->vb);
        for (u32 q = 0; q < k; q++) {
            n += c[q];
            if (q) {
                sceGuSendCommandi(4, (wire_on ? GU_LINE_STRIP : GU_TRIANGLE_STRIP) << 16 | c[q]);
            }
        }
        if (k && sg) {
            sceGuSendCommandi(4, (wire_on ? GU_LINE_STRIP : GU_TRIANGLES) << 16 | sg);
        }
        *bytes += n * ge_fetch_bytes(vt & ~GU_INDEX_16BIT);
    } else if (st && ns < ni) {
        sceGuDrawArray(wire_on ? GU_LINE_STRIP : GU_TRIANGLE_STRIP, vt, ns, st, e->vb),
            *bytes += ns * ge_fetch_bytes(vt);
    } else {
        sceGuDrawArray(wire_on ? GU_LINE_STRIP : GU_TRIANGLES, vt, ni, ix, e->vb), *bytes += ni * ge_fetch_bytes(vt);
    }
    *tris += ni / 3;
    if (m->frac != h->frac && m->box.nv) {
        nr_why[29]++;
        return 0;
    } /* one model matrix for all parts */
    m->frac = h->frac;
    m->col |= col;
    m->nrm |= nrm;
    if (skin_e) {
        *skin_e = e; /* rigid: the entry (per-part cull) */
    }
    for (int k = 0; k < 3; k++) {
        if (!m->box.nv || h->bmin[k] < m->box.bmin[k]) {
            m->box.bmin[k] = h->bmin[k];
        }
        if (!m->box.nv || h->bmax[k] > m->box.bmax[k]) {
            m->box.bmax[k] = h->bmax[k];
        }
    }
    m->box.nv = 1;
    return 1;
}

/* one GE fragment (CALL list ending in RET) for a part; 0 = cannot. empty: 1 with *out 0 */
static int nr_frag(NrMesh *m, const u8 *part, int far, int skin, int s16uv, u32 **out, u32 *tris, const DlEnt **e)
{
    static u32 scratch[FRAG_WORDS] __attribute__((aligned(64)));
    u32 cap = FRAG_WORDS, *buf = scratch, bytes = 0;
    *out = 0;
    *e = 0;
    *tris = 0;
    /* libgu writes the list through the uncached address */
    sceKernelDcacheWritebackInvalidateRange(buf, cap * 4);
    sceGuStart(GU_CALL, buf);
    int outer_dxt = ge_tex_dxt;
    ge_tex_dxt = 0;
    int ok = nr_part(m, part, far, &bytes, tris, s16uv, e, skin);
    m->dxt |= ge_tex_dxt;
    ge_tex_dxt = outer_dxt;                /* recorded, not executed */
    u32 used = (u32)sceGuCheckList() + 16; /* bytes written (an offset), the RET to come */
    sceGuFinish();
    for (u32 *p = buf; (*p >> 24) != 0x0B; p++) {
        if ((*p >> 24) == 0xEA) {
            nr_upload_cmds++;
        }
    }
    ge_clut = 0;
    if (!ok || used > cap * 4) {
        if (ok) {
            nr_why[30]++;
        }
        return 0;
    }
    if (!*e) {
        return 1; /* an empty part */
    }
    if (!(buf = memalign(64, (used + 63) & ~63u))) {
        return 0;
    }
    memcpy(buf, (void *)((u32)scratch | 0x40000000u), used);
    /* later read and patched through the uncached address */
    sceKernelDcacheWritebackInvalidateRange(buf, (used + 63) & ~63u);
    *out = buf;
    return 1;
}

/* per part: rigid a near and a far fragment (texture state + draw), skinned the texture state */
static int nr_build_frags(NrMesh *m)
{
    const u8 *d = m->d;
    u32 np = *(const u16 *)(d + 0x1A);
    const u8 *part = *(const u8 *const *)(d + 0x1C);
    int s16uv = (*(const u32 *)(d + 0x20) & 0x80000000u) != 0;
    m->np = np;
    m->frag = calloc(NR_LV * np, sizeof *m->frag);
    m->ent = calloc(np, sizeof *m->ent);
    m->ptri = calloc(NR_LV * np, sizeof *m->ptri);
    m->draw = calloc(NR_LV * np, sizeof *m->draw);
    m->state_id = calloc(np, sizeof *m->state_id);
    m->sfrag = calloc(np, sizeof *m->sfrag);
    if (!m->frag || !m->ent || !m->ptri || !m->draw || !m->state_id || !m->sfrag) {
        return 0;
    }
    for (u32 i = 0; i < np; i++, part += 0x20 + *(const u32 *)(part + 0x18)) {
        if (*(const u32 *)(part + 0x18) < 8) {
            continue;
        }
        if (!nr_frag(m, part, 0, m->skin, s16uv, &m->frag[NR_LV * i], &m->ptri[NR_LV * i], &m->ent[i])) {
            return 0;
        }
        const DlEnt *e = m->ent[i], *e2;
        if (!e) {
            continue;
        }
        if (!m->skin && e->idx_lod) {
            if (!nr_frag(m, part, 1, 0, s16uv, &m->frag[NR_LV * i + 1], &m->ptri[NR_LV * i + 1], &e2)) {
                return 0;
            }
        } else {
            m->frag[NR_LV * i + 1] = m->frag[NR_LV * i];
            m->ptri[NR_LV * i + 1] = m->ptri[NR_LV * i];
        }
        /* far2: built like the far list, nr_plain points it at its own stream */
        if (!m->skin && e->unv[2] != e->unv[1]) {
            if (!nr_frag(m, part, 2, 0, s16uv, &m->frag[NR_LV * i + 2], &m->ptri[NR_LV * i + 2], &e2)) {
                return 0;
            }
            m->ptri[NR_LV * i + 2] = e->unc[2] / 3;
        } else {
            m->frag[NR_LV * i + 2] = m->frag[NR_LV * i + 1];
            m->ptri[NR_LV * i + 2] = m->ptri[NR_LV * i + 1];
        }
        /* (all rigid parts; first: flags 0x20) too big for the offline split: the GE drops a triangle with a vertex
         * outside its 4096-pixel window */
        if (!m->skin) {
            const DlEnt *e3;
            u32 t3;
            nr_nodraw = 1;
            int ok = nr_frag(m, part, 0, 0, s16uv, &m->sfrag[i], &t3, &e3);
            nr_nodraw = 0;
            if (!ok) {
                return 0;
            }
        }
        nr_snv += e->h->nv;
        nr_sni += e->h->ni;
        nr_sns += e->strip && e->ns < e->h->ni ? e->ns : e->h->ni;
        /* State ends at VTYPE (rigid) or RET (skin). Compare actual commands,
         * including palette/image pointers and UV scale; material ids alone are
         * insufficient. Only skip within this instance, where no external draw
         * can invalidate texture or alpha state. */
        u32 *start = m->frag[NR_LV * i], *end = start;
        while ((*end >> 24) != 0x12 && (*end >> 24) != 0x0B) {
            end++;
        }
        u32 words = end - start;
        for (int l = 0; l < NR_LV; l++) {
            m->draw[NR_LV * i + l] = m->frag[NR_LV * i + l] + words;
        }
        m->state_id[i] = i;
        for (u32 j = 0; j < i; j++) {
            if (m->frag[NR_LV * j] && m->sfrag[i] && m->sfrag[j] && m->draw[NR_LV * j] - m->frag[NR_LV * j] == words &&
                !memcmp(start, m->frag[NR_LV * j], words * 4)) {
                // A shared id also suppresses texture-state calls for clipped parts. Prove
                // their texture-only lists match as well as the rigid fragment prefixes.
                u32 *ca = m->sfrag[i], *cb = m->sfrag[j], *ea = ca, *eb = cb;
                while ((*ea >> 24) != 0x0B) {
                    ea++;
                }
                while ((*eb >> 24) != 0x0B) {
                    eb++;
                }
                if (ea - ca == eb - cb && !memcmp(ca, cb, (ea - ca) * 4)) {
                    m->state_id[i] = m->state_id[j];
                    break;
                }
            }
        }
    }
    if (!m->skin && (m->pbox = memalign(64, np * sizeof *m->pbox))) {
        for (u32 i = 0; i < np; i++) {
            struct NrPBox *b = &m->pbox[i];
            const DlEnt *e = m->ent[i];
            b->skip = !e;
            if (!e) {
                continue;
            }
            memcpy(b->bmin, e->h->bmin, sizeof b->bmin);
            memcpy(b->bmax, e->h->bmax, sizeof b->bmax);
            b->small = e->h->small & 1; /* bit 1: cliptab.py cell table */
        }
    }
    return 1;
}

/* Billboards: far away a room model is one textured quad, the one of its baked views (port/tools/viewpaths.py:
 * directions seen on the walks through the room; bbbake.py: LOD tool bake, T4 atlas) closest to the camera direction.
 */
#define BB_K1 0xB111B0A2u
#define CROWN_K1 0xB111B0A3u
/* (was 160, swapped in too close) switch when the model is under this many pixels: the 64-texel cell then is never
 * magnified */
#define BB_PX 64.0f
/* (was 3600) and never nearer than this (mm, viewpaths.py BB_MIN: no view was baked for less) */
#define BB_MIN 10000.0f
/* bbdensity.txt: keep percentage of far static billboards, selected by world transform + model key. */
static u32 nr_bb_density_hash(const NrMesh *m, const f32 pm[3][4])
{
    u32 h = 2166136261u ^ m->k2;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            s32 q = (s32)floorf(pm[r][c] * 256.0f);
            h = (h ^ (u32)q) * 16777619u;
        }
    }
    return h;
}
static int nr_bb_density_drop_instance(const NrMesh *m, const f32 pm[3][4])
{
    if (nr_bb_density_keep >= 100 || m->skin || m->dyn) {
        return 0;
    }
    return nr_bb_density_hash(m, pm) % 100 >= nr_bb_density_keep;
}
static u32 bb_voff(u32 n) { return 32 + ((12 * n + 15) & ~15u); }
/* BB_K1: the whole model; CROWN_K1: its crown (same layout) */
static u8 *nr_bb_load(NrMesh *m, u32 k1)
{
    void *b;
    u32 sz;
    /* gxdbg 2000000: no billboards (and no crowns: the far lists lack the twigs, so the */
    if (gx_dbg & 0x2000000 || !glue_ge_find(k1, dl_k2, &b, &sz)) {
        return 0;
    }
    const u16 *h = b; /* converter must run with GEMODEL_HYBRID=0 for a fair A/B) */
    u32 n = h[2], w = h[3], hh = h[4];
    if (*(const u32 *)b != 0x31444242u || !n || sz < bb_voff(n) + 80 * n + 64 + w * hh / 2) {
        free(b);
        return 0;
    }
    /* the GE model matrix (dl_matrices) is M x 32768 / 2^frac for s16 positions (read as s / 32768); float positions
     * are not normalised, so model mm x 2^frac / 32768. the / 32768 was missing, billboards 32768x too big (never seen)
     */
    f32 *v = (f32 *)((u8 *)b + bb_voff(n)), sc = (f32)(1 << m->frac) / 32768.0f;
    for (u32 i = 0; i < 4 * n; i++) {
        v[i * 5 + 2] *= sc;
        v[i * 5 + 3] *= sc;
        v[i * 5 + 4] *= sc;
    }
    sceKernelDcacheWritebackRange(b, sz);
    nr_bb_bytes += sz;
    if (k1 == BB_K1) {
        nr_bb_n++;
    } else {
        nr_cr_n++;
    }
    return b;
}
static u32 nr_bb_best; /* the view nr_bb_view picked (nr_bb_draw draws it) */
/* a baked view within 30 degrees of the camera direction */
static int nr_bb_view(const u8 *b, const f32 mv[3][4])
{
    f32 sc = mv[0][0] * mv[0][0] + mv[1][0] * mv[1][0] + mv[2][0] * mv[2][0];
    u32 n = ((const u16 *)b)[2];
    const f32 *c = (const f32 *)(b + 16), *dir = (const f32 *)(b + 32);
    f32 p[3];
    /* the camera in model space: -M^T t / scale^2, from the model's centre */
    for (int a = 0; a < 3; a++) {
        p[a] = -(mv[0][a] * mv[0][3] + mv[1][a] * mv[1][3] + mv[2][a] * mv[2][3]) / sc - c[a];
    }
    f32 bd = -1e30f;
    for (u32 k = 0; k < n; k++) {
        f32 d = dir[3 * k] * p[0] + dir[3 * k + 1] * p[1] + dir[3 * k + 2] * p[2];
        if (d > bd) {
            bd = d;
            nr_bb_best = k;
        }
    }
    /* a view the bake never saw (the quad of the nearest one is seen edge-on: the model vanished, village tower): the
     * mesh */
    return bd > 0.0f && bd * bd > 0.75f * (p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
}
/* under BB_PX on screen, past BB_MIN, and a baked view within 30 degrees */
static int nr_bb_far(const NrMesh *m, const f32 mv[3][4], f32 depth)
{
    f32 sc = mv[0][0] * mv[0][0] + mv[1][0] * mv[1][0] + mv[2][0] * mv[2][0], size = ((const f32 *)m->bb)[3];
    if (!(depth > BB_MIN && depth * depth * (BB_PX * BB_PX) > size * size * sc * (235.0f * 235.0f))) {
        return 0;
    }
    return nr_bb_view(m->bb, mv);
}
static inline void nr_bb_texture_state(const void *clut, const void *tex, u32 w, u32 hh)
{
    ge_clut_pre();
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(2, clut);
    ge_tex_mode(GU_PSM_T4, 0, 0);
    sceGuTexImage(0, w, hh, w, tex);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
}

static __attribute__((noinline)) void nr_bb_texture_list(u32 **cached, const void *clut, const void *tex, u32 w, u32 hh)
{
    if (!*cached) {
        u32 *list = memalign(64, 256);
        if (!list) {
            nr_bb_texture_state(clut, tex, w, hh);
            return;
        }
        sceKernelDcacheWritebackInvalidateRange(list, 256);
        int outer_dxt = ge_tex_dxt;
        ge_tex_dxt = 0;
        sceGuStart(GU_CALL, list);
        nr_bb_texture_state(clut, tex, w, hh);
        sceGuFinish();
        ge_tex_dxt = outer_dxt;
        *cached = list;
    }
    ge_clut_pre();
    sceGuCallList(*cached);
}

/* the billboard's colour: needs the model's lights (lights_select) */
static u32 nr_bb_col(NrMesh *m, int vcol, u32 color, f32 s)
{
    /* baked with the vertex colours (PS2 baked: x the cut's factor, doubled) */
    if (vcol) {
        return (m->col & 2) && re4_bake_l > 0.0f && re4_bake_l < 0.999f ? col_mul(0xFFFFFFFFu, re4_bake_l)
                                                                        : 0xFFFFFFFFu;
    }
    /* ambient + 0.7 x the lights at the model (the old rigid shortcut) */
    int nsel = m->nrm && chan_light[0] ? lights_select(&m->box) : 0, a[3] = {ambc[0].r, ambc[0].g, ambc[0].b};
    for (int j = 0; j < nsel; j++) {
        u32 lc = sel_l[j].col;
        f32 at = sel_l[j].att * 0.7f;
        a[0] += (int)((lc & 0xFF) * at);
        a[1] += (int)((lc >> 8 & 0xFF) * at);
        a[2] += (int)((lc >> 16 & 0xFF) * at);
    }
    GXColor est = {(u8)(a[0] > 255 ? 255 : a[0]), (u8)(a[1] > 255 ? 255 : a[1]), (u8)(a[2] > 255 ? 255 : a[2]), 255};
    return col_mul(mul_amb(color, est), s);
}
/* These fields describe only the immediately preceding draw in a contiguous
 * billboard run. Reset at every model-state change and at the end of the run. */
typedef struct {
    const u8 *blob;
    u32 color;
    int x2;
} NrBillboardState;
static int nr_bb_run_state, nr_bb_run_state_pending;
static u32 nr_bb_run_state_frame;

static __attribute__((noinline)) void nr_bb_draw2(NrMesh *m, const u8 *b, const f32 mv[3][4], u32 col, int x2,
                                                  NrBillboardState *previous)
{
    const u16 *h = (const u16 *)b;
    u32 n = h[2], w = h[3], hh = h[4];
    const f32 *v = (const f32 *)(b + bb_voff(n));
    u32 best = nr_bb_best;
    int first = !previous || !previous->blob;
    if (first) {
        ge_lit_off();
        sceGuEnable(GU_TEXTURE_2D);
        sceGuEnable(GU_ALPHA_TEST);
        sceGuAlphaFunc(GU_GREATER, 0x14, 0xFF); /* coverage alpha, blended (bbbake.py ALPHA_MIN) */
        sceGuDisable(GU_CULL_FACE);
        if (gx_state_groups) {
            st_cull_dirty = 1;
        } else {
            st_shadow_ok = 0;
        }
        bound_lv = 1;
    }
    if (first || previous->color != col) {
        sceGuColor(col);
    }
    if (first || previous->blob != b) {
        const void *clut = v + 20 * n, *tex = (const u8 *)clut + 64;
        if (st_frames >= nr_bb_texlist_frame) {
            nr_bb_texture_list(&m->billboard_state[b == m->crown], clut, tex, w, hh);
        } else {
            nr_bb_texture_state(clut, tex, w, hh);
        }
        ge_clut = 0;
    }
    if (first || previous->x2 != x2) {
        frag_2x(x2);
        sceGuSendCommandi(201, GU_TCC_RGBA << 8 | GU_TFX_MODULATE | (x2 ? 0x10000 : 0));
    }
    if (previous) {
        previous->blob = b;
        previous->color = col;
        previous->x2 = x2;
    }
    { /* self-check (checks/R1-billboards.json): the quad's view-space size as the GE sees it (GU_MODEL = M x 32768 /
       * 2^frac, dl_matrices) over the model's own size. ~1 when the blob's scaling matches; the bug gave 32768 */
        static u32 lf;
        if (st_frames - lf >= 120) {
            lf = st_frames;
            f32 g = power_of_two(15 - m->frac), q[4][3], d = 0.0f,
                sc = mv[0][0] * mv[0][0] + mv[1][0] * mv[1][0] + mv[2][0] * mv[2][0];
            for (int i = 0; i < 4; i++) {
                for (int a = 0; a < 3; a++) {
                    const f32 *p = v + 20 * best + 5 * i + 2;
                    q[i][a] = (mv[a][0] * p[0] + mv[a][1] * p[1] + mv[a][2] * p[2]) * g;
                }
            }
            for (int i = 0; i < 4; i++) {
                for (int j = i + 1; j < 4; j++) {
                    f32 x = q[i][0] - q[j][0], y = q[i][1] - q[j][1], z = q[i][2] - q[j][2], l = x * x + y * y + z * z;
                    if (l > d) {
                        d = l;
                    }
                }
            }
            glue_log("nr: bbchk ratio %.2f (quad %.0f model %.0f view mm)\n", sqrtf(d / sc) / ((const f32 *)b)[3],
                     sqrtf(d), ((const f32 *)b)[3] * sqrtf(sc));
        }
    }
    sceGuDrawArray(GU_TRIANGLE_FAN, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 4, 0, v + 20 * best);
    st_tris += 2;
    nr_bb_draws++;
}
static void nr_bb_draw(NrMesh *m, const u8 *b, const f32 mv[3][4], int vcol, u32 color, f32 s, int dbl)
{
    u32 col = nr_bb_col(m, vcol, color, s);
    nr_bb_draw2(m, b, mv, col, vcol && dbl, NULL);
}

/* Billboard queue: the far billboards of opaque models (blend 0) are queued by nr_draw with their colour (the model's
 * lights are current then) and drawn in one loop (nr_bb_flush): no per-draw front end, the billboard code stays in the
 * I-cache. their soft edges blend and write depth, so everything solid behind must be drawn first (else a fringe of the
 * sky stays around them: r109's posts, user "ghosting"). The queue waits until a blended or depthless draw, an
 * immediate draw or the run's end (nr_shadow_flush) and is drawn far to near. Crowns (twigs of a nearer mesh) go
 * through it too. r2off bit 0x20000: drawn in place (old). */
#define NR_BBQ 96
static struct {
    NrMesh *m;
    const u8 *b;
    const f32 (*v)[4];
    f32 pm[3][4], mv[3][4], depth;
    u32 col;
    u8 x2, best;
    s8 z;
} nr_bbq[NR_BBQ];
static f32 nr_c_depth;
static int nr_bbq_n;
static void nr_bb_flush(void)
{
    if (!nr_bbq_n) {
        return;
    }
    nr_bbq_runs++;
    int n = nr_bbq_n, z = -100, zc = nms_z, cc = nms_cull, bc = nms_blend, nat = nr_state_native;
    NrBillboardState state = {0};
    nr_bbq_n = 0;
    u8 ord[NR_BBQ]; /* far to near */
    for (int i = 0; i < n; i++) {
        int j = i;
        for (; j > 0 && nr_bbq[ord[j - 1]].depth < nr_bbq[i].depth; j--) {
            ord[j] = ord[j - 1];
        }
        ord[j] = (u8)i;
    }
    frame_begin();
    imm_leave();
    for (int i = 0; i < n; i++) {
        NrMesh *m = nr_bbq[ord[i]].m;
        if (nr_bbq[ord[i]].z != z) {
            z = nr_bbq[ord[i]].z;
            nr_model_state(z, 0, 0);
            state.blob = NULL;
        }
        if (proj_dirty | vp_dirty) {
            apply_view_slow();
        }
        /* Interior draws sharing a camera only need a new GU_MODEL. The
         * first and last full loads establish and restore the matrix shadows. */
        if (nr_bb_run_state >= 2 && i > 0 && i + 1 < n && nr_bbq[ord[i]].v == nr_bbq[ord[i - 1]].v) {
            ScePspFMatrix4 model;
            dl_model_matrix(&model, split_now() ? nr_bbq[ord[i]].pm : nr_bbq[ord[i]].mv, power_of_two(15 - m->frac));
            ge_matrix43(0x3A, GU_MODEL, &model);
            model_shadow_ok = 0;
        } else {
            glue_gx_view_model(nr_bbq[ord[i]].v, nr_bbq[ord[i]].pm);
            GXLoadPosMtxImm(nr_bbq[ord[i]].mv, 0);
            GXSetCurrentMtx(0);
            dl_matrices(m->frac);
        }
        nr_bb_best = nr_bbq[ord[i]].best;
        gsig_kind(1);
        nr_bb_draw2(m, nr_bbq[ord[i]].b, nr_bbq[ord[i]].mv, nr_bbq[ord[i]].col, nr_bbq[ord[i]].x2,
                    nr_bb_run_state ? &state : NULL);
        if (!nr_bb_run_state || i + 1 == n) {
            sceGuDisable(GU_ALPHA_TEST);
            nr_forget();
        }
        mtx_epoch++;
        kick();
    }
    /* mid-model (a blended draw follows): the model's own state again */
    if (nat) {
        nr_model_state(zc, cc, bc);
    } else {
        nr_model_done();
    }
}

static void nr_bb_queue(NrMesh *m, const u8 *b, const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], u32 col,
                        int x2, int view)
{
    if (nr_bbq_n == NR_BBQ) {
        nr_bb_flush();
    }
    typeof(nr_bbq[0]) *q = &nr_bbq[nr_bbq_n++];
    q->m = m;
    q->b = b;
    q->v = v;
    memcpy(q->pm, pm, sizeof q->pm);
    memcpy(q->mv, mv, sizeof q->mv);
    q->depth = nr_c_depth;
    q->col = col;
    q->x2 = (u8)x2;
    q->best = (u8)view;
    q->z = 0;
}

static NrMesh *nr_mesh(const void *d, const void *tpl, const void *atpl, int skin)
{
    u32 hh = ((u32)d >> 5 ^ (u32)tpl >> 4) % NR_HASH;
    NrMesh *m = nr_tab[hh];
    for (; m; m = m->next) {
        if (m->d == d && m->tpl == tpl && m->atpl == atpl && m->skin == skin && m->tchg == nr_tc_hash) {
            return m->bad ? 0 : m;
        }
    }
    m = calloc(1, sizeof *m);
    if (!m) {
        return 0;
    }
    m->d = d;
    m->tpl = tpl;
    m->atpl = atpl;
    m->skin = skin;
    m->tchg = nr_tc_hash;
    m->next = nr_tab[hh];
    nr_tab[hh] = m;
    /* the sidecar key of this model's parts (glue_gx_model_arrays) */
    const u8 *md = d;
    const u8 *vtx = *(const u8 *const *)(md + 0x30), *tex = *(const u8 *const *)(md + 0x10);
    u32 nv = *(const u16 *)(md + 0x38);
    /* first part: its list's stamp carries the model key (gemodel.py STAMP) */
    const u8 *p0 = *(const u8 *const *)(md + 0x1C);
    if (p0 && *(const u16 *)(md + 0x1A) && *(const u32 *)(p0 + 0x18) >= 12 && *(const u32 *)(p0 + 0x20) == DL_STAMP) {
        dl_k2 = *(const u32 *)(p0 + 0x28);
    } else {
        dl_k2 = fnv(tex, 4, fnv(vtx, (nv < 4 ? nv : 4) * 8, 0x811C9DC5u));
        st_dlhash++;
    }
    u32 why0[32];
    memcpy(why0, nr_why, sizeof why0);
    if (!nr_build_frags(m)) {
        m->bad = 1;
        nr_badn++;
        {
            static int nb;
            if (nb++ < 40) {
                int w = -1;
                for (int i = 0; i < 32; i++) {
                    if (nr_why[i] != why0[i]) {
                        w = i;
                    }
                }
                glue_log("nrbad d %p k2 %08x np %u skin %d why %d\n", d, dl_k2, *(const u16 *)(md + 0x1A), skin, w);
            }
        }
        return 0;
    }
    if (m->np >= 3 && glue_dbg_flags() == 0) {
        static int nm;
        if (nm++ < 40) {
            u32 tt = 0;
            for (u32 i = 0; i < m->np; i++) {
                if (m->ent[i]) {
                    tt += m->ent[i]->h->ni / 3;
                }
            }
            glue_log("nrmesh d %p np %u skin %d tris %u\n", m->d, m->np, m->skin, tt);
            const u8 *pt = *(const u8 *const *)((const u8 *)m->d + 0x1C);
            for (u32 i = 0; i < m->np; i++, pt += 0x20 + *(const u32 *)(pt + 0x18)) {
                const DlEnt *e = m->ent[i];
                if (!e) {
                    continue;
                }
                glue_log("nrpart d %p i %u tris %u nv %u flag %02x mt %u at %u aref %u hflags %x col %d\n", m->d, i,
                         e->h->ni / 3, e->h->nv, pt[0x0B], pt[0x0C], pt[0x0E], pt[0x14], e->h->flags, e->h->col);
            }
        }
    }
    nr_built++;
    m->k2 = dl_k2;
    if (!skin) {
        m->bb = nr_bb_load(m, BB_K1);
        m->crown = nr_bb_load(m, CROWN_K1);
        if (m->bb) {
            for (u32 i = 0; i < m->np; ++i) {
                m->billboard_tris += m->ptri[NR_LV * i + 2];
            }
        }
    }
    return m;
}

void *nr_prepare(const void *d, const void *tpl, const void *atpl, int skin)
{
    frame_begin();
    imm_leave();
    return nr_mesh(d, tpl, atpl, skin);
}

int nr_ready(const void *d, const void *tpl, const void *atpl, int skin) { return nr_prepare(d, tpl, atpl, skin) != 0; }

/* CPU-skinned / face-morph models (be_flag 2 shapes: Leon's head): the game's per-frame skinned position and normal
 * buffers (commonScreenMatSub, s16 positions in the model's fixed point, s16 or s8 normals) are copied into the rigid
 * mesh's own vertex arrays, which the fragments draw from. 1 = updated; 0 = not possible (coloured / nonindexed
 * entries). The mesh is then drawn rigid with the skinned matrix and without box culling (the bind-pose boxes do not
 * hold the pose). */
int nr_dyn(const void *d, const void *tpl, const void *atpl, const void *pos, const void *nrm, int nrm8)
{
    frame_begin();
    imm_leave();
    NrMesh *m = nr_mesh(d, tpl, atpl, 0);
    if (!m) {
        return 0;
    }
    for (u32 i = 0; i < m->np; i++) {
        const DlEnt *e = m->ent[i];
        if (e && (e->scn || e->unv[0] || !e->pidx || (e->h->col && !e->vb_plain))) {
            return 0;
        }
    }
    for (u32 i = 0; i < m->np; i++) {
        const DlEnt *e = m->ent[i];
        if (!e) {
            continue;
        }
        const GeHead *h = e->h;
        /* a coloured entry: its vertices with the colour, then without (vb_plain, nr_plain) */
        for (int pass = 0; pass <= (h->col ? 1 : 0); pass++) {
            int c = h->col && pass == 0, vs = vsz(c, h->flags & 1), po = vpos(c, vs);
            u8 *vb = (u8 *)(pass == 0 ? e->vb : e->vb_plain);
            for (u32 v = 0; v < h->nv0; v++) {
                s16 *o = (s16 *)(vb + v * vs + po);
                const s16 *sp = (const s16 *)((const u8 *)pos + e->pidx[v] * 6);
                o[0] = sp[0];
                o[1] = sp[1];
                o[2] = sp[2];
                if (h->flags & 1) {
                    s8 *n = (s8 *)(vb + v * vs + po - 4);
                    if (nrm8) {
                        const s8 *sn = (const s8 *)nrm + e->nidx[v] * 3;
                        n[0] = sn[0];
                        n[1] = sn[1];
                        n[2] = sn[2];
                    } else {
                        const s16 *sn = (const s16 *)((const u8 *)nrm + e->nidx[v] * 6);
                        n[0] = sn[0] >> 7;
                        n[1] = sn[1] >> 7;
                        n[2] = sn[2] >> 7;
                    }
                }
            }
            for (u32 v = h->nv0; v < h->nv; v++) { /* split triangles: the middle of the two parents */
                u32 a = e->par[(v - h->nv0) * 2], b = e->par[(v - h->nv0) * 2 + 1];
                s16 *o = (s16 *)(vb + v * vs + po), *pa = (s16 *)(vb + a * vs + po), *pb = (s16 *)(vb + b * vs + po);
                for (int k = 0; k < 3; k++) {
                    o[k] = (pa[k] + pb[k]) >> 1;
                }
                if (h->flags & 1) {
                    s8 *n = (s8 *)(vb + v * vs + po - 4), *na = (s8 *)(vb + a * vs + po - 4),
                       *nb = (s8 *)(vb + b * vs + po - 4);
                    for (int k = 0; k < 3; k++) {
                        n[k] = (na[k] + nb[k]) >> 1;
                    }
                }
            }
            sceKernelDcacheWritebackRange(vb, h->nv * vs);
        }
    }
    m->dyn = 1;
    return 1;
}

/* trans.cpp NatModelRender, per model info: view and model matrices (GX 3x4), the info's texture set, material colour
 * (RGBA bytes), the TEV colour scale index (0 x1, 1 x2, 2 x4), the GE bone palette of a skinned instance (0: rigid). 1
 * = drawn. */

/* Triangle budget (user rule: never more than 50k triangles on screen). The previous frame's native triangle count
 * steers the scale: over the budget it shrinks (at most 10 % a frame), under 90 % it grows back 2 % a frame while the
 * frame makes 30 fps. the scale no longer cuts big parts (ground, buildings): with full meshes the near geometry
 * dominates, the scale fell to 0.24 and the far ground went missing (fog-coloured holes) for ~15 % fewer triangles. It
 * now moves only the far-list switch (dl_lod_dist: parts past it draw their coarse idx_lod). */
#define NR_TRI_BUDGET 48000u
static f32 nr_lod_base;
static void nr_budget_frame(void)
{
    if (nr_fbudget_frame == st_frames) {
        return;
    }
    if (nr_lod_base == 0.0f) {
        nr_lod_base = dl_lod_dist;
    }
    /* farscale.txt: a fixed scale (A/B: the CPU cost of the draw distance) */
    if (nr_far_pin > 0.0f) {
        nr_far_scale = nr_far_pin;
    }
    u32 last = nr_ftris;
    nr_fbudget_frame = st_frames;
    nr_ftris = 0;
    if (last > nr_budget_peak) {
        nr_budget_peak = last;
    }
    if (nr_far_pin > 0.0f) {
        if (last > NR_TRI_BUDGET) {
            nr_budget_over++;
        }
    } else if (last > NR_TRI_BUDGET) {
        nr_budget_over++;
        f32 f = sqrtf((f32)NR_TRI_BUDGET * 0.95f / (f32)last);
        nr_far_scale *= f < 0.9f ? 0.9f : f;
        if (nr_far_scale < 0.1f) {
            nr_far_scale = 0.1f;
        }
    } else if (last < NR_TRI_BUDGET / 10 * 9 && nr_far_scale < 1.0f && swap_dt_us <= 34000) {
        nr_far_scale *= 1.02f;
        if (nr_far_scale > 1.0f) {
            nr_far_scale = 1.0f;
        }
    }
    /* no distance cull. Everything draws up to the game's fog end (past it the fog covers it; no fog:
     * everything); the budget scale only moves the far-list switch (dl_lod_dist) nearer: far parts draw their low list.
     * Tried the game's own far plane (VIEW::setFarPlane, village 70 m): 1 instance a frame fewer, no gain. */
    f32 far = fog_on && fog_e > 0.0f ? fog_e : 1e9f;
    static f32 scenery_boot = -1.0f;
    if (scenery_boot < 0.0f) {
        scenery_boot = glue_scenery_far;
    }
    if (re4_w1_on && !(re4_worldoff & 2) && fog_on && far > re4_w1_far) {
        /* W1: draw distance cut to re4_w1_far under fog (fog_fit ends the fog there); the game's scenery models
         * (trans.cpp kindid 2) past it get no batch, lights or draw. No fog (interiors): unchanged. worldoff 2: off */
        far = re4_w1_far;
        glue_scenery_far = scenery_boot > 0.0f && scenery_boot < far ? scenery_boot : far;
    } else {
        glue_scenery_far = scenery_boot;
    }
    dl_far = far;
    /* small parts too: at 0.75 they vanished before the fog covered them */
    dl_far_prop = far;
    f32 lod = nr_lod_base * nr_far_scale;
    dl_lod_dist = lod < 2000.0f ? 2000.0f : lod;
    dl_lod2_dist = dl_lod_dist * 2.5f; /* far2 (super-low) follows the far switch */
    /* fog ramp follows the cull distance */
    if (fog_ge != (fog_e > dl_far && fog_ramp ? dl_far : fog_e)) {
        fog_fit();
        st_gen++;
    }
}

/* nrvar.txt (two digits, A/B switches): first 1 = the old one-colour estimate for lit rigid parts, second 1 = the old
 * prelit vertex colour path (no GE lighting for vertex-colour parts) */
/* trans.cpp: the model being drawn is hidden by the occlusion bake (pvsdry.txt) */
int nr_pvs_cur;
static f32 nr_scenery_ratio_sq = 80.0f * 80.0f;
/* trisdump.txt: the frame (decimal) whose draws are logged one per line */
static u32 nr_tdump_frame;
/* trisdump: this instance's parts at near / far / far2 / culled (skinned: [1] = LOD body) */
static u32 nr_tlv[4], nr_small_hit;
/* litprobe.txt (probe, dark scenes): 1 lighting off + white material, 2 colour x2 forced */
static int nr_var_loaded, nr_old_rigid, nr_old_vcol, nr_skip_shadow, nr_litprobe;
static NR_COLD void nr_var_load(void)
{
    nr_var_loaded = 1;
    char b[8];
    if (glue_switch_text("nrvar.txt", b, sizeof b)) {
        nr_old_rigid = b[0] == '1';
        nr_old_vcol = b[1] == '1';
        if (b[2] == '2') {
            nr_lit_limit = 2;
        }
        nr_skip_shadow = b[3] == '1';
        glue_log("nr: nrvar %d %d\n", nr_old_rigid, nr_old_vcol);
    }
    int f = glue_switch_open("bbdensity.txt");
    if (f >= 0) {
        char b[8] = {0};
        sceIoRead(f, b, sizeof b - 1);
        sceIoClose(f);
        int keep = atoi(b);
        if (keep >= 1 && keep <= 99) {
            nr_bb_density_keep = (u32)keep;
            glue_log("nr: far static billboard density keep %u%%\n", nr_bb_density_keep);
        } else {
            glue_log("nr: ignoring invalid bbdensity.txt value\n");
        }
    }
    if (glue_switch_present("texnear.txt")) {
        nr_texnear = 1;
        glue_log("nr: texnear probe: model textures nearest\n");
    }
    f = glue_switch_open("nostatic.txt");
    if (f >= 0) {
        char b = '1';
        sceIoRead(f, &b, 1);
        sceIoClose(f);
        nr_nostatic = b == '2' ? 2 : 1;
        glue_log("nr: nostatic probe %d\n", nr_nostatic);
    }
    f = glue_switch_open("litprobe.txt");
    if (f >= 0) {
        char b[4] = {0};
        sceIoRead(f, b, 3);
        sceIoClose(f);
        nr_litprobe = b[0] - '0';
        glue_log("nr: litprobe %d\n", nr_litprobe);
    }
    f = glue_switch_open("clipbox.txt");
    if (f >= 0) {
        char b = '1';
        sceIoRead(f, &b, 1);
        sceIoClose(f);
        nr_clipbox_mode = b >= '0' && b <= '4' ? b - '0' : 1;
        glue_log("clipbox: mode %d\n", nr_clipbox_mode);
    }
    if (glue_switch_present("nrclipstate.txt")) {
        nr_clip_state_reuse = 1;
        glue_log("nr: clipped rigid state reuse on (nrclipstate.txt)\n");
    }
    f = glue_switch_open("bbtexlist.txt");
    if (f >= 0) {
        char value[16] = {0};
        sceIoRead(f, value, sizeof value - 1);
        sceIoClose(f);
        nr_bb_texlist_frame = (u32)strtoul(value, NULL, 10);
        glue_log("nr: cached billboard texture lists from frame %u\n", nr_bb_texlist_frame);
    }
    nr_bb_fast_frame = !gx_cpu_baseline && gx_perf_combo_frame == ~0u ? 0 : gx_perf_combo_frame;
    f = glue_switch_open("bbfast.txt");
    if (f >= 0) {
        char value[16] = {0};
        sceIoRead(f, value, sizeof value - 1);
        sceIoClose(f);
        nr_bb_fast_frame = (u32)strtoul(value, NULL, 10);
        glue_log("nr: billboard-only state setup from frame %u\n", nr_bb_fast_frame);
    }
    f = glue_switch_open("bbrunstate.txt");
    if (f >= 0) {
        char value[24] = {0};
        sceIoRead(f, value, sizeof value - 1);
        sceIoClose(f);
        char *end;
        nr_bb_run_state_pending = value[0] == '2' ? 2 : 1;
        nr_bb_run_state_frame = (u32)strtoul(value + 1, &end, 10);
        if (end == value + 1) {
            nr_bb_run_state = nr_bb_run_state_pending;
            nr_bb_run_state_pending = 0;
        } else {
            glue_log("nr: billboard run-state mode %d activates at frame %u\n", nr_bb_run_state_pending,
                     nr_bb_run_state_frame);
        }
    }
    f = glue_switch_open("rigidpacket.txt");
    if (f >= 0) {
        char b = '1';
        sceIoRead(f, &b, 1);
        sceIoClose(f);
        nr_packet_mode = b == '2' ? 2 : 1;
        glue_log("nr packet: mode %d\n", nr_packet_mode);
    }
    f = glue_switch_open("scenerypx.txt");
    if (f >= 0) {
        char b[8] = {0};
        sceIoRead(f, b, sizeof b - 1);
        sceIoClose(f);
        int pixels = atoi(b);
        if (pixels >= 4 && pixels <= 8) {
            f32 ratio = 240.0f / pixels;
            nr_scenery_ratio_sq = ratio * ratio;
            glue_log("nr: far scenery threshold %d px\n", pixels);
        }
    }
    f = glue_switch_open("trisdump.txt");
    if (f >= 0) {
        char b[12] = {0};
        sceIoRead(f, b, 11);
        sceIoClose(f);
        nr_tdump_frame = (u32)atoi(b);
        glue_log("nr: trisdump at frame %u\n", nr_tdump_frame);
    }
}

/* ---- guard-band clipper ----
 * The GE drops a whole triangle when one of its vertices lands outside the +-2048 pixel window around the screen
 * centre. Big ground / wall parts (flags 0x20: the offline split leaves them whole) lose their near triangles: black
 * holes, stretched slabs. Parts whose box leaves the guard band are drawn from here: every triangle is clipped (model
 * space, linear) against the near plane and the four side planes at NR_GUARD x the view pyramid; whole triangles inside
 * go out as one indexed draw, the clipped ones as new vertices (position, texture coordinate, colour, normal
 * interpolated). */
#define NR_GUARD 5.0f
#define NR_GUARD_X 8.0f  /* 1920 of the 2048 px half window (480 px screen) */
#define NR_GUARD_Y 14.0f /* 1904 of 2048 (272 px screen) */
#define NR_CLIP_VERTS 3000
/* nr_clip_part outcode cache (vertices per entry); larger entries test per triangle */
#define NR_OC_MAX 16384

/* the visible screen's side planes (2 % margin). A cell or triangle outside one is never seen: skipped instead of
 * clipped against the much wider guard band (r102 cut ~2950 new triangles a frame, 0 of 128 cells skipped; the ME
 * needed > 60 ms). r2off 0x80000000: off */
static f32 nr_sp[4][4];
static void nr_guard_planes(f32 pl[5][4])
{
    const f32(*m)[4] = posmtx[cur_pnmtx];
    for (int q = 0; q < 4; q++) {
        int axis = q / 2;
        /* per axis, near the GE's +-2048 window (x 8 x 240 = 1920 px, y 14 x 136 = 1904 px). At 5 x both
         * (+-1200 x 680 px) parts that never reach the window were clipped: CPU clip ~15 % of a PS2-data frame on the
         * device (dev_ab_A_samp: me_clip_run 9.0 %, cv_put 3.1 %). r2off 0x8: 5 x both (old) */
        f32 g = (re4_r2off & 0x8) ? NR_GUARD : axis ? NR_GUARD_Y : NR_GUARD_X;
        f32 sign = (q & 1) ? -1.0f : 1.0f, a = sign * proj[axis][axis], b = sign * proj[axis][2] - g;
        for (int k = 0; k < 4; k++) {
            pl[q][k] = a * m[axis][k] + b * m[2][k];
        }
        f32 bs = sign * proj[axis][2] - ((re4_r2off & 0x80000000u) ? 1000.0f : 1.02f);
        for (int k = 0; k < 4; k++) {
            nr_sp[q][k] = a * m[axis][k] + bs * m[2][k];
        }
    }
    f32 n = proj[2][3] / (proj[2][2] - 1.0f), f = proj[2][3] / proj[2][2];
    if ((band_now || band_prev) && n > 0.0f && n < dl_near_min && f > dl_near_min * 2) {
        n = near_draw ? NEAR_Z : dl_near_min;
    }
    for (int k = 0; k < 3; k++) {
        pl[4][k] = -m[2][k];
    }
    pl[4][3] = -m[2][3] - n;
}

static inline __attribute__((always_inline)) f32 nr_pd(const f32 *pl, const f32 *p)
{
    return pl[0] * p[0] + pl[1] * p[1] + pl[2] * p[2] + pl[3];
}

static int nr_clipbox_corners(const GeHead *h, f32 k, const f32 planes[5][4])
{
    for (int c = 0; c < 8; c++) {
        f32 p[3] = {(c & 1 ? h->bmax[0] : h->bmin[0]) * k, (c & 2 ? h->bmax[1] : h->bmin[1]) * k,
                    (c & 4 ? h->bmax[2] : h->bmin[2]) * k};
        for (int q = 0; q < 5; q++) {
            if (nr_pd(planes[q], p) < 0.0f) {
                return 1;
            }
        }
    }
    return 0;
}

/* Signed plane distance is minimized at one box corner. Test only that
 * corner with the original dot-product expression and rounding order. */
static int nr_clipbox_support(const GeHead *h, f32 k, const f32 planes[5][4])
{
    f32 lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
        lo[a] = h->bmin[a] * k;
        hi[a] = h->bmax[a] * k;
    }
    for (int q = 0; q < 5; q++) {
        const f32 *plane = planes[q];
        f32 p[3] = {plane[0] < 0.0f ? hi[0] : lo[0], plane[1] < 0.0f ? hi[1] : lo[1], plane[2] < 0.0f ? hi[2] : lo[2]};
        if (nr_pd(plane, p) < 0.0f) {
            return 1;
        }
    }
    return 0;
}

/* A plane containing the whole rigid mesh also contains every part.
 * Keep all five planes for the clip kernel when a part needs clipping. */
static unsigned nr_clipbox_mesh_mask(const GeHead *box, f32 k, const f32 pl[5][4])
{
    unsigned mask = 0;
    for (unsigned q = 0; q < 5; ++q) {
        f32 p[3];
        for (int a = 0; a < 3; ++a) {
            p[a] = (pl[q][a] < 0.0f ? box->bmax[a] : box->bmin[a]) * k;
        }
        if (!(nr_pd(pl[q], p) >= 0.0f)) {
            mask |= 1u << q;
        }
    }
    return mask;
}

static int nr_clipbox_masked(const GeHead *h, f32 k, const f32 pl[5][4], unsigned mask)
{
    while (mask) {
        unsigned q = __builtin_ctz(mask);
        mask &= mask - 1;
        f32 p[3];
        for (int a = 0; a < 3; ++a) {
            p[a] = (pl[q][a] < 0.0f ? h->bmax[a] : h->bmin[a]) * k;
        }
        if (nr_pd(pl[q], p) < 0.0f) {
            return 1;
        }
    }
    return 0;
}

/* 1 = the part was drawn here (state + draws); 0 = it stays inside the guard band: the caller draws its fragment */
/* a cliptab.py cell box (s16 sidecar units) against the guard planes (k folded in): 0 inside all, 1 straddles, 2
 * outside one */
static inline int nr_cell_class(const s16 *b, const f32 pk[5][4], const f32 sk[4][4])
{
    int r = 0;
    for (int q = 0; q < 4; q++) { /* outside the visible screen */
        f32 hi = sk[q][3];
        for (int a = 0; a < 3; a++) {
            hi += sk[q][a] * b[sk[q][a] > 0.0f ? 3 + a : a];
        }
        if (hi < 0.0f) {
            return 2;
        }
    }
    for (int q = 0; q < 5; q++) {
        f32 hi = pk[q][3], lo = pk[q][3];
        for (int a = 0; a < 3; a++) {
            f32 u = pk[q][a] * b[a], v = pk[q][a] * b[3 + a];
            if (u > v) {
                hi += u;
                lo += v;
            } else {
                hi += v;
                lo += u;
            }
        }
        if (hi < 0.0f) {
            return 2;
        }
        if (lo < 0.0f) {
            r = 1;
        }
    }
    return r;
}
static void nr_cell_draw(u32 vt, const u8 *vb, const u16 *ix, u32 n, const void *state, int *ss)
{
    if (*ss) {
        nr_state_call(state);
        *ss = 0;
    }
    gsig_kind(2);
    sceGuDrawArray(GU_TRIANGLES, vt | GU_INDEX_16BIT, n, ix, vb);
    st_tris += n / 3;
}
/* one clip job (ME, or here when the ring is full); 0: no vertex pool room (the caller draws unclipped) */
static int nr_clip_emit(MeClip *cc, u32 vt, const u8 *vb, int vs, const void *state, int *ss)
{
    MeClip c = *cc;
    u32 ni = c.ni;
    int slot;
    u32 *sub = me_clip_submit(&c, vt, &slot); /* ME (or inline) job: outputs + sublist in the ME arena */
    if (sub) {
        gsig_kind(2);
        if (*ss) {
            nr_state_call(state);
            *ss = 0;
        } /* exact command prefix shared with state_id */
        u32 *f = gu_list->current; /* the GE must not pass this CALL before the job is done */
        sceGuCallList(sub);
        me_commit(slot, f);
        nr_clip_parts++;
        nr_clip_verts += c.nv <= NR_OC_MAX ? c.nv : 0;
        nr_clip_idx += ni;
        return 1;
    }
    u32 need = ((ni * 2 + 15) & ~15u) + ((NR_CLIP_VERTS * vs + 15) & ~15u);
    /* never the GE list: sceGuGetMemory inside the model's draw hangs the frame */
    if (vp_used + need > VP_CAP) {
        return 0;
    }
    c.keep = ge_vmem(ni * 2);
    c.out = ge_vmem(NR_CLIP_VERTS * vs);
    c.out_cap = NR_CLIP_VERTS;
    c.oc = me_cpu_oc;
    c.poly = me_cpu_poly;
    me_clip_run(&c);
    /* (frame plan N1): give back the unused tail of the NR_CLIP_VERTS reservation (c.out is the last ge_vmem).
     * Without it ~9 CPU clips a frame filled the 256 KB pool (peak 255 KB): later parts drew unclipped (the GE drops
     * triangles past its window) and vpool_writeback walked the untouched space. r2off 0x800: no trim (old). */
    if (!(re4_r2off & 0x800)) {
        u32 end = (u32)((u8 *)c.out - vpool[cur_list]) + ((c.nn * vs + 15) & ~15u);
        if (end < vp_used && end >= vp_wb) {
            vp_used = end; /* never below a writeback mark */
        }
    }
    u16 *keep = c.keep;
    u8 *nv = c.out;
    u32 nk = c.nk, nn = c.nn;
    int use_oc = c.use_oc;
    gsig_kind(2);
    if (*ss) {
        nr_state_call(state);
        *ss = 0;
    } /* exact command prefix shared with state_id */
    if (nk) {
        ge_vdone(keep, nk * 2);
        sceGuDrawArray(GU_TRIANGLES, vt | GU_INDEX_16BIT, nk, keep, vb);
    }
    if (nn) {
        ge_vdone(nv, nn * vs);
        sceGuDrawArray(GU_TRIANGLES, vt, nn, 0, nv);
    }
    nr_clip_parts++;
    nr_clip_tris += nk / 3;
    nr_clip_new += nn / 3;
    nr_clip_verts += use_oc ? c.nv : 0;
    nr_clip_idx += ni;
    st_tris += nk / 3 + nn / 3;
    return 1;
}

static __attribute__((noinline)) int nr_clip_part(const NrMesh *m, u32 pi, const void *state, const DlEnt *e, int far,
                                                  f32 k, f32 pl[5][4], int *guard_mask, int send_state)
{
    if (*guard_mask < 0) {
        nr_guard_planes(pl);
        *guard_mask =
            nr_clipbox_mode >= 3 && !m->dyn && m->np > 2 && m->box.nv ? nr_clipbox_mesh_mask(&m->box, k, pl) : 31;
    }
    const GeHead *h = e->h;
    int outside;
    if (!nr_clipbox_mode) {
        outside = nr_clipbox_corners(h, k, pl);
    } else if (*guard_mask == 31) {
        outside = nr_clipbox_support(h, k, pl);
    } else {
        outside = nr_clipbox_masked(h, k, pl, *guard_mask);
    }
    if (nr_clipbox_mode == 2 || nr_clipbox_mode == 4) {
        int reference = nr_clipbox_corners(h, k, pl);
        nr_clipbox_compared++;
        if (outside != reference) {
            if (nr_clipbox_bad++ == 0) {
                glue_log("clipbox mismatch: frame %u part %u\n", st_frames, pi);
            }
            outside = reference;
        }
    }
    if (!outside) {
        return 0;
    }
    int col = h->col && m->vc != 2, nrm = h->flags & 1, vs = vsz(col, nrm), po = vpos(col, vs);
    const u8 *vb = (const u8 *)(col || !h->col ? e->vb : e->vb_plain);
    const u16 *ix = far && e->idx_lod ? e->idx_lod : e->idx;
    u32 ni = far && e->idx_lod ? h->ni_lod : h->ni;
    u32 cnv = h->nv;
    if (e->scn && far && e->idx_lod) {
        vb = e->vb_lod;
        cnv = e->nv_lod;
    }
    if (!vb || !ix || !ni) {
        return 0;
    }
    u32 vt =
        GU_TEXTURE_16BIT | (nrm ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_TRANSFORM_3D | (col ? GU_COLOR_8888 : 0);
    /* the loop lives in me_task.c (me_clip_run): the same code on the ME or here */
    MeClip c;
    c.vb = vb;
    c.ix = ix;
    c.ni = ni;
    c.nv = cnv;
    c.vs = vs;
    c.po = po;
    c.col = col;
    c.nrm = nrm;
    c.k = k;
    for (int q = 0; q < 5; q++) {
        for (int a = 0; a < 4; a++) {
            c.pl[q][a] = pl[q][a];
        }
    }
    for (int q = 0; q < 4; q++) {
        for (int a = 0; a < 4; a++) {
            c.sp[q][a] = nr_sp[q][a];
        }
    }
    int ss = send_state;
    if (e->nck && !(far && e->idx_lod) && !(re4_r2off & 0x400000)) {
        /* cliptab.py cells. Inside cells draw straight from idx (runs of neighbours merged), outside cells are
         * skipped, only straddling cells are clipped (c.nv = 0: per-triangle tests, no pass over the whole part's
         * vertices). Device PS2 data before: ~95 % of the clipper's triangles needed nothing. r2off 0x400000: whole
         * part (old) */
        f32 pk[5][4];
        for (int q = 0; q < 5; q++) {
            for (int a = 0; a < 3; a++) {
                pk[q][a] = pl[q][a] * k;
            }
            pk[q][3] = pl[q][3];
        }
        f32 sk[4][4];
        for (int q = 0; q < 4; q++) {
            for (int a = 0; a < 3; a++) {
                sk[q][a] = nr_sp[q][a] * k;
            }
            sk[q][3] = nr_sp[q][3];
        }
        const u8 *cp = e->ck;
        /* the open run of inside cells / of straddling cells (one draw / one clip job each) */
        u32 r0 = 0, rn = 0, c0 = 0, cn = 0;
        c.nv = 0;
        for (u32 i = 0; i <= e->nck; i++, cp += 20) {
            u32 first = i < e->nck ? ((const u32 *)cp)[0] : ni, cnt = i < e->nck ? ((const u32 *)cp)[1] : 0;
            int cls = i < e->nck ? nr_cell_class((const s16 *)(cp + 8), pk, sk) : 3;
            if (rn && (cls != 0 || r0 + rn != first)) {
                nr_cell_draw(vt, vb, ix + r0, rn, state, &ss);
                rn = 0;
            }
            if (cn && (cls != 1 || c0 + cn != first)) {
                c.ix = ix + c0;
                c.ni = cn;
                /* no room: unclipped */
                if (!nr_clip_emit(&c, vt, vb, vs, state, &ss)) {
                    nr_cell_draw(vt, vb, ix + c0, cn, state, &ss);
                }
                cn = 0;
            }
            if (cls == 0) {
                nr_ck_in++;
                if (!rn) {
                    r0 = first;
                }
                rn += cnt;
            } else if (cls == 1) {
                nr_ck_clip++;
                if (!cn) {
                    c0 = first;
                }
                cn += cnt;
            } else if (cls == 2) {
                nr_ck_out++;
            }
        }
        return 1;
    }
    return nr_clip_emit(&c, vt, vb, vs, state, &ss);
}

/* nr_cull: the model box against the frustum before the caller sets up lights (trans.cpp: LightSetModel only for
 * visible models). 0 culled, 1 visible, -1 no mesh. Keeps the mesh and its nearest-corner depth for nr_draw. */
static NrMesh *nr_c_mesh;
static f32 nr_c_depth;
int nr_cull_prepared(const f32 mv[3][4], void *mesh, int skin)
{
    nr_budget_frame();
    NrMesh *m = mesh;
    nr_c_mesh = m;
    if (!m) {
        nr_why[23]++;
        return -1;
    }
    GXLoadPosMtxImm(mv, 0);
    GXSetCurrentMtx(0);
    f32 k = power_of_two(-m->frac);
    f32 lo[3] = {m->box.bmin[0] * k, m->box.bmin[1] * k, m->box.bmin[2] * k},
        hi[3] = {m->box.bmax[0] * k, m->box.bmax[1] * k, m->box.bmax[2] * k};
    int out;
    nr_small_hit = 0;
    if (skin) {
        // The bind-pose box may miss posed parts such as Leon's hair. Only
        // test the expanded root box, and use the root depth for skin LOD.
        f32 extent = hi[0] - lo[0], unusedDepth;
        for (int axis = 1; axis < 3; ++axis) {
            if (hi[axis] - lo[axis] > extent) {
                extent = hi[axis] - lo[axis];
            }
        }
        f32 radius = 3.0f * extent > 2200.0f ? 3.0f * extent : 2200.0f;
        for (int axis = 0; axis < 3; ++axis) {
            lo[axis] = -radius;
            hi[axis] = radius;
        }
        out = box_test(lo, hi, 0, &unusedDepth);
        nr_c_depth = -mv[2][3];
    } else {
        out = box_test(lo, hi, 0, &nr_c_depth);
        if (m->dyn) {
            out = 0;  // CPU-posed: retain depth, but the bind box cannot cull it.
        }
        if (!out && !m->dyn && nr_c_depth > dl_lod_dist) {
            // Far scenery under roughly three pixels on the PSP screen.
            f32 e = 0.0f, sc = mv[0][0] * mv[0][0] + mv[1][0] * mv[1][0] + mv[2][0] * mv[2][0];
            for (int axis = 0; axis < 3; ++axis) {
                e += (hi[axis] - lo[axis]) * (hi[axis] - lo[axis]);
            }
            f32 ratio_sq = proj_type == 0 ? nr_scenery_ratio_sq : 80.0f * 80.0f;
            if (nr_c_depth * nr_c_depth > e * sc * ratio_sq) {
                nr_small++;
                out = 1;
                nr_small_hit = 1;
            }
        }
    }
    /* world position: the view's R^T (mv t - view t) */
    if (out && nr_tdump_frame && st_frames == nr_tdump_frame) {
        const f32(*v)[4] = (const f32(*)[4])osd_cam;
        f32 t[3] = {mv[0][3] - v[0][3], mv[1][3] - v[1][3], mv[2][3] - v[2][3]};
        glue_log("tcull %08x %.0f %.0f %.0f %s depth %.0f skin %d\n", m->k2,
                 v[0][0] * t[0] + v[1][0] * t[1] + v[2][0] * t[2], v[0][1] * t[0] + v[1][1] * t[1] + v[2][1] * t[2],
                 v[0][2] * t[0] + v[1][2] * t[1] + v[2][2] * t[2], nr_small_hit ? "small" : "frustum", nr_c_depth,
                 skin);
    }
    if (out) {
        st_culled++;
        nr_culled++;
        nr_c_mesh = 0;
        return 0;
    }
    return 1;
}
int nr_cull(const f32 mv[3][4], const void *d, const void *tpl, const void *atpl, int skin)
{
    nr_budget_frame();
    return nr_cull_prepared(mv, nr_mesh(d, tpl, atpl, skin), skin);
}

/* two-pass render (trans.cpp NatModelCull / NatModelDraw, docs/profile.md P1.3): the cull pass keeps each visible
 * info's mesh and depth, the draw pass puts them back before nr_draw */
void *nr_cull_take(f32 *depth)
{
    void *m = nr_c_mesh;
    *depth = nr_c_depth;
    nr_c_mesh = 0;
    return m;
}
void nr_cull_put(void *mesh, f32 depth)
{
    nr_c_mesh = (NrMesh *)mesh;
    nr_c_depth = depth;
}
/* after nr_cull returned 1 for the same model data */
/* A coloured rigid mesh the game draws with one colour: its fragments switch to the entry's plain vertices (no colour,
 * 4 bytes less per vertex) and the GE lighting stays off (device: rigid parts cost 32 ms of GE time).
 * shortcut: decided at the first draw; a later draw that wants the vertex colours gets the constant colour, rebuild the
 * fragments per channel mode if that shows. */
/* A sidecar entry drawn plain from its unindexed streams needs nothing else: keep the head and the streams, free the
 * rest (vb, vb_plain, pidx, idx, strip, cidx, nidx: about 60 % of a village's entries, the full meshes did not fit the
 * heap). The bytes are copied as they are (no format change). Not for big parts (flag 0x20: the clipper reads vb /
 * idx), entries without both streams, or ones with skin data. A later mesh that builds from a trimmed entry draws from
 * the streams too (nr_part). */
static NR_COLD void dl_trim(DlEnt *e)
{
    const GeHead *h = e->h;
    if (e->trimmed || (h->flags & 0x30) || e->sk || e->twin || e->packets || e->gpu_skin || !e->unv[0] || !e->unv[1]) {
        return;
    }
    const u8 *s0 = (const u8 *)e->unv[0] - 16; /* the stream section: 16-byte header, near, far */
    u32 nb = (e->unc[0] * e->unvs + 15) & ~15u, fb = e->unv[1] == e->unv[0] ? 0 : (e->unc[1] * e->unvs + 15) & ~15u;
    u32 f2 = e->unv[2] == e->unv[1] ? 0 : (e->unc[2] * e->unvs + 15) & ~15u;
    u32 sec = 16 + nb + fb + f2, size = 32 + sec;
    if (size + 1024 > e->bytes) {
        return;
    }
    u8 *b = memalign(16, size);
    if (!b) {
        return;
    }
    memcpy(b, h, 32);
    memcpy(b + 32, s0, sec);
    sceKernelDcacheWritebackRange(b, size);
    int same = e->unv[1] == e->unv[0], same2 = e->unv[2] == e->unv[1];
    e->unv[0] = b + 48;
    e->unv[1] = same ? e->unv[0] : b + 48 + nb;
    e->unv[2] = same2 ? e->unv[1] : b + 48 + nb + fb;
    /* first draw of the mesh: its fragments are repointed before the GE ever calls them */
    free((void *)h);
    e->h = (const GeHead *)b;
    e->vb = e->vb_plain = 0;
    e->pidx = e->idx = e->idx_lod = e->cidx = e->nidx = e->par = e->strip = e->strip_lod = 0;
    e->ns = e->ns_lod = 0;
    nr_trim_n++;
    nr_trim_saved += e->bytes - (size + sizeof *e);
    dl_mem -= e->bytes - (size + sizeof *e);
    e->bytes = size + sizeof *e;
    e->trimmed = 1;
}

static NR_COLD void nr_plain(NrMesh *m)
{
    for (u32 i = 0; i < NR_LV * m->np; i++) {
        const DlEnt *e = m->ent[i / NR_LV];
        u32 l = i % NR_LV;
        /* a level sharing the fragment before it: already patched */
        if (l && m->frag[i] == m->frag[i - 1]) {
            continue;
        }
        /* an unindexed stream without normals (stride 10) only for a mesh without normals, or the GE lights it without
         * normals (r101 ground at half brightness, a light straight above darkened it); stride 14 streams keep them */
        int un = e && e->unv[l] && (!(e->h->flags & 1) || e->unvs == 14);
        if (!m->frag[i] || !e || e->scn || (!un && (!e->vb_plain || !e->h->col))) {
            continue;
        }
        /* gxdbg 200000: keep whole entries (A/B) */
        if (un && !l && !(gx_dbg & 0x200000)) {
            dl_trim((DlEnt *)e);
        }
        if (un && vg_capacity) {
            const void *old = e->unv[l];
            const void *resident = vram_geometry(old, e->unc[l] * e->unvs);
            for (int q = 0; q < NR_LV; q++) {
                if (e->unv[q] == old) {
                    ((DlEnt *)e)->unv[q] = resident;
                }
            }
        }
        u32 *u = (u32 *)((u32)m->frag[i] | 0x40000000u), a = (u32)(un ? e->unv[l] : e->vb_plain);
        /* to the RET: VTYPE without the colour, VADDR (and its BASE) = vb_plain */
        for (; *u >> 24 != 0x0B; u++) {
            if (*u >> 24 == 0x12) {
                *u &= ~((7u << 2) | (un ? ((e->unvs == 14 ? 0 : 3u << 5) | (3u << 11)) : 0));
            } else if (*u >> 24 == 0x01) {
                *u = 0x01000000u | (a & 0xFFFFFF);
                if (u[-1] >> 24 == 0x10) {
                    u[-1] = 0x10000000u | ((a >> 8) & 0xF0000);
                }
            } else if (un && *u >> 24 == 0x04) {
                *u = 0x04000000u | (wire_on ? GU_LINE_STRIP : e->unprim[l]) << 16 | e->unc[l];
            }
        }
    }
    m->col = 0;
}
/* litprobe 3 (dark scenes): one-shot light values */
static NR_COLD void lit_dump(const char *w, int nsel, f32 f, int dbl, u32 color, u32 amb)
{
    static int nd;
    if (nr_litprobe != 3 || nd >= 80 || st_frames < 3893) {
        return; /* 3895: the first shot of tour.py */
    }
    nd++;
    glue_log("litd %s nat %d nsel %d f %.2f dbl %d col %08x amb %08x ambc %d %d %d ext %.0f %.0f %.0f mask %02x\n", w,
             nat_on, nsel, f, dbl, color, amb, ambc[0].r, ambc[0].g, ambc[0].b, sel_extra[0], sel_extra[1],
             sel_extra[2], chan_mask[0]);
    glue_log("litd  split %d lit_c %.0f %.0f %.0f r %.0f\n", split_now(), lit_c[0], lit_c[1], lit_c[2], lit_r);
    for (int j = 0; j < nsel; j++) {
        const GeLight *g = &sel_l[j];
        glue_log("litd  sel %d col %08x att %.3f c %.3g l %.3g q %.3g spot %d cut %.2f pos %.0f %.0f %.0f dir %.2f "
                 "%.2f %.2f\n",
                 j, g->col, g->att, g->c, g->l, g->q, g->spot, g->cut, g->pos[0], g->pos[1], g->pos[2], g->dir[0],
                 g->dir[1], g->dir[2]);
    }
    if (nat_on) {
        for (int i = 0; i < 8; i++) {
            if (chan_mask[0] & (1u << i)) {
                glue_log("litd  nat %d rgb %d %d %d a %.3g %.3g %.3g k %.3g %.3g %.3g\n", i, nat_l[i].r, nat_l[i].g,
                         nat_l[i].b, nat_l[i].a[0], nat_l[i].a[1], nat_l[i].a[2], nat_l[i].k[0], nat_l[i].k[1],
                         nat_l[i].k[2]);
            }
        }
    }
}
/* (docs/profile.md P1): nr_draw's rare paths live out of line (cold section), so the per-draw body stays small
 * in the 16 KB I-cache (dev_170: 54 I-misses per call) */
static NR_COLD u32 nr_idp_begin(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    if (!nr_idp_on) {
        nr_idp_on = 1;
        nr_idp_n = 0;
    }
    u32 idp = ++nr_idp_n;
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_DITHER);
    sceGuEnable(GU_FOG);
    sceGuFog(0.0f, 0.001f, (idp & 31) << 3 | ((idp >> 5) & 63) << 10 | 0xF80000u);
    return idp;
}
/* the mesh draws its vertex colours: the game's channel takes them, or PS2 baked colours (col 2: always, unlit) */
#define NR_VCOL(m) (((m)->col & 2) || ((m)->col && (chan_matsrc[0] == 1 || (chan_light[0] && chan_ambsrc[0] == 1))))
/* first draw: does the game take this mesh's vertex colours? */
static NR_COLD void nr_first_draw(NrMesh *m)
{
    int want = NR_VCOL(m);
    m->vc = want ? 1 : 2;
    for (u32 i = 0; i < m->np; i++) {
        if (m->ent[i]) {
            if (want) {
                nr_vc_col += m->ent[i]->bytes;
            } else {
                nr_vc_plain += m->ent[i]->bytes;
            }
        }
    }
    if (!want) {
        nr_plain(m);
    }
}
/* nrvar.txt: the old rigid one-colour shortcut (A/B) */
static NR_COLD void nr_old_rigid_set(int nsel, u32 color, f32 s, int col)
{
    int a[3] = {ambc[0].r, ambc[0].g, ambc[0].b};
    for (int j = 0; j < nsel; j++) {
        u32 c = sel_l[j].col;
        /* with the distance falloff at the part (far lights lit caves like noon) */
        f32 at = sel_l[j].att * 0.7f;
        a[0] += (int)((c & 0xFF) * at);
        a[1] += (int)((c >> 8 & 0xFF) * at);
        a[2] += (int)((c >> 16 & 0xFF) * at);
    }
    GXColor est = {(u8)(a[0] > 255 ? 255 : a[0]), (u8)(a[1] > 255 ? 255 : a[1]), (u8)(a[2] > 255 ? 255 : a[2]), 255};
    u32 c = col_mul(mul_amb(color, est), s);
    /* lighting on with no lights: the stored colours are ignored */
    if (col) {
        frag_2x(0);
        sceGuMaterial(GU_AMBIENT, 0xFFFFFFFFu);
        ge_lit_set(0, c, 1.0f);
    } else {
        ge_lit_off();
        sceGuColor(c);
    }
}
/* probe: material setup of coloured scenery (litprobe.txt only) */
static NR_COLD void nr_mat_probe(const NrMesh *m, f32 depth)
{
    static const void *seen[40];
    static int ns;
    int q = 0;
    for (; q < ns && seen[q] != m->d; q++)
        ;
    if (q == ns && ns < 40) {
        seen[ns++] = m->d;
        glue_log("mat %p col %d np %u depth %.0f nch %d ch0 m%d a%d l%d ch1 m%d a%d l%d ch2 m%d a%d l%d ntev %d:", m->d,
                 m->col, m->np, depth, nchans, chan_matsrc[0], chan_ambsrc[0], chan_light[0], chan_matsrc[1],
                 chan_ambsrc[1], chan_light[1], chan_matsrc[2], chan_ambsrc[2], chan_light[2], ntev);
        for (int t = 0; t < ntev && t < 4; t++) {
            glue_log(" [map %d ch %d c %d %d %d %d a %d %d %d %d]", tev[t].map, tev[t].chan, tev[t].ca, tev[t].cb,
                     tev[t].cc, tev[t].cd, tev[t].aa, tev[t].ab, tev[t].ac, tev[t].ad);
        }
        glue_log("\n");
    }
}
static NR_COLD void nr_tdump_log(const f32 v[3][4], const f32 pm[3][4], const NrMesh *m, u32 idp, u32 tris, int skin,
                                 int bb_far, f32 depth, f32 k)
{
    /* world position = the model matrix's translation; the camera = -R^T t of the view */
    static u32 cam_logged;
    if (cam_logged != st_frames) {
        cam_logged = st_frames;
        glue_log("tcam %.0f %.0f %.0f fwd %.3f %.3f %.3f\n",
                 -(v[0][0] * v[0][3] + v[1][0] * v[1][3] + v[2][0] * v[2][3]),
                 -(v[0][1] * v[0][3] + v[1][1] * v[1][3] + v[2][1] * v[2][3]),
                 -(v[0][2] * v[0][3] + v[1][2] * v[1][3] + v[2][2] * v[2][3]), -v[2][0], -v[2][1], -v[2][2]);
    }
    glue_log("tdump id %u %08x %.0f %.0f %.0f tris %u skin %d bb %d depth %.0f lv %u %u %u %u size %.0f pvs %d\n", idp,
             m->k2, pm[0][3], pm[1][3], pm[2][3], tris, skin, bb_far, depth, nr_tlv[0], nr_tlv[1], nr_tlv[2], nr_tlv[3],
             (f32)(m->box.bmax[0] - m->box.bmin[0] > m->box.bmax[2] - m->box.bmin[2]
                       ? m->box.bmax[0] - m->box.bmin[0]
                       : m->box.bmax[2] - m->box.bmin[2]) *
                 k,
             nr_pvs_cur);
}
static inline __attribute__((always_inline)) int nr_setup_lighting(NrMesh *m, u32 color, f32 s, int dbl,
                                                                   const void *pal, f32 depth)
{
    /* lit: always with the GE's doubling (the PS2's sum reaches 255 = 2.0) */
    f32 f = s * 0.5f;
    /* vertex colours only when the game's channel takes them (as material()): most scenery carries colours but is lit
     * with the material colour; with lighting on the GE ignores the stored colours (sceGuColorMaterial(0)) */
    if (__builtin_expect(!m->vc, 0)) {
        nr_first_draw(m);
    }
    int vcol = NR_VCOL(m);
    if (__builtin_expect(!nr_var_loaded, 0)) {
        nr_var_load();
    }
    /* the cached GE light / material state can be out of step with the GE after rigid draws with lights (a skinned Leon
     * came out black in r218): every draw sends its lighting state again */
    /* (L1): the registers stay; ge_lit_set compares lights and bound */
    if (re4_staticoff & 1) {
        ge_nl = -1;
    }
    ge_lit_on = -1;
    ge_amb = 0x12345678u;
    ge_diff_bad = 1;
    /* PS2 baked room colours (128 = 1.0): the PS2 draws them unlit */
    if (m->col & 2) {
        /* x the model colour (SMX MaterialColor, scroll.cpp SmdInit). r208's light overlays (white 2.0, alpha
         * band 0 / 128 over the arches) carry 0x11..0x3c there; without it they drew as hard white arcs. The GE:
         * lighting with no lights, the ambient light = the colour, the vertex colour as ambient material */
        /* data x the LIT's largest PS2 factor (ps2body PS2_FACTOR); here x 2 (the GS's 128 = 1.0) x this cut's
         * factor / that one (re4_bake_l, 0: old data, as before) */
        f32 bl = re4_bake_l;
        u32 bc = bl > 0.0f && bl < 0.999f ? col_mul(color, bl) : color;
        if ((bc & 0xFFFFFFu) != 0xFFFFFFu) {
            sceGuColorMaterial(GU_AMBIENT);
            nr_cm = 1;
            ge_lit_set(0, 0xFF000000u | bc, 1.0f);
        } else {
            ge_lit_off();
        }
        /* not doubled. With x2 r101's ground drew 151 (PCSX2 64, Dolphin 79); without 78. Textures and stored
         * colours match the PS2 (GS dump: vertex colours median 63, stored 54): the doubling the GS modulate implies is
         * already in the converted data (cause not found: found, the PS2 colour factor, see bl above) */
        frag_2x(bl > 0.0f);
    } else if (vcol && chan_light[0] && m->nrm && !nr_old_vcol) {
        /* the game's channel lights with the vertex colour as material (and / or ambient): GX = colour x (ambient + sum
         * of lights); the GE does the same with a colour material (without the lights r225's cave walls came out pale)
         */
        int nsel = lights_select(&m->box), mt = chan_matsrc[0] == 1, am = chan_ambsrc[0] == 1;
        /* GX: material x (ambient + lights); the GE: ambient light x the material AMBIENT register + lights x DIFFUSE.
         * Both registers carry the material (vertex colour or the register colour): the ambient one otherwise kept a
         * stale sceGuColor (dark scenery) */
        sceGuColorMaterial(am ? GU_AMBIENT | (mt ? GU_DIFFUSE : 0) : mt ? GU_AMBIENT | GU_DIFFUSE : 0);
        nr_cm = 1;
        if (!mt) {
            sceGuMaterial(am ? GU_DIFFUSE : GU_AMBIENT | GU_DIFFUSE, color);
            ge_diff = color;
            ge_diff_bad = 0;
        }
        frag_2x(1);
        lit_bound(&m->box, pal ? 1.5f : 1.0f);
        ge_lit_set(nsel, col_mul(am ? 0xFFFFFFFFu : (0xFF000000u | ambc[0].b << 16 | ambc[0].g << 8 | ambc[0].r), f),
                   f * 2.0f);
        if (nr_litprobe == 3) {
            lit_dump("vc", nsel, f, dbl, color, ge_amb);
        }
    } else if (vcol) { /* prelit vertex colours */
        ge_lit_off();
        frag_2x(dbl);
    } else {
        int nsel = m->nrm && chan_light[0] ? lights_select(&m->box) : 0;
        if (nsel && !pal && nr_old_rigid) { /* gxdbg 80000000: the old rigid shortcut (no GE per-vertex lights; device
                                             * dev_51: ~20 ms of GE time): one colour, ambient + 0.7 x the selected
                                             * lights. off by default, it lit caves like noon (r225) */
            nr_old_rigid_set(nsel, color, s, m->col);
        } else if (nsel) {
            /* GX: colour x (ambient + lights), see above */
            sceGuMaterial(GU_AMBIENT | GU_DIFFUSE, color);
            ge_diff = color;
            ge_diff_bad = 0;
            frag_2x(1);
            lit_bound(&m->box, pal ? 1.5f : 1.0f); /* skinned: the bind-pose box, grown for the pose */
            {
                int ar = ambc[0].r + (int)sel_extra[0], ag = ambc[0].g + (int)sel_extra[1],
                    ab = ambc[0].b + (int)sel_extra[2];
                ge_lit_set(nsel,
                           col_mul(0xFF000000u | (ab > 255 ? 255 : ab) << 16 | (ag > 255 ? 255 : ag) << 8 |
                                       (ar > 255 ? 255 : ar),
                                   f),
                           f * 2.0f);
            }
            if (nr_litprobe == 3) {
                lit_dump(pal ? "sk" : "rg", nsel, f, dbl, color, ge_amb);
            }
            /* constant colour on a coloured buffer: lighting on, no lights, the colour as ambient */
        } else if (m->col) {
            frag_2x(0);
            /* the colour is all in the ambient light (material ambient: no stale sceGuColor) */
            sceGuMaterial(GU_AMBIENT, 0xFFFFFFFFu);
            ge_lit_set(0, col_mul(mul_amb(color, ambc[0]), s), 1.0f);
        } else {
            ge_lit_off();
            sceGuColor(col_mul(mul_amb(color, ambc[0]), s));
        }
    }
    if (nr_litprobe == 1) {
        ge_lit_off();
        sceGuColor(0xFFFFFFFFu);
    } else if (nr_litprobe == 2) {
        frag_2x(1);
    }
    /* texture function MODULATE / RGBA with the colour doubling: the 2x bit shares the register with the texture
     * function, and the fragments' sceGuTexFunc used to clear it, so every TEV-scale-2 model drew at half brightness
     * (dark scenes) */
    sceGuSendCommandi(201, GU_TCC_RGBA << 8 | GU_TFX_MODULATE | (ge_2x == 1 ? 0x10000 : 0));
    if (__builtin_expect(nr_litprobe != 0, 0) && !pal) {
        nr_mat_probe(m, depth);
    }
    return vcol;
}

static inline __attribute__((always_inline)) void nr_submit_skin(const NrMesh *m, const void *pal, int far)
{
    u32 last_state = ~0u;
    for (u32 i = 0; i < m->np; i++) {
        const DlEnt *e = m->ent[i];
        if (!e) {
            continue;
        }
        if (last_state != m->state_id[i]) {
            nr_state_call(m->frag[NR_LV * i]);
        }
        last_state = m->state_id[i];
        int vt = GU_TEXTURE_16BIT | (e->h->flags & 1 ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_INDEX_16BIT |
                 GU_TRANSFORM_3D;
        sk_draw(e, pal, far && e->sk->nb_lod, vt, m->frac);
        nr_tlv[far && e->sk->nb_lod ? 1 : 0]++;
    }
    nr_skinned++;
}

/* Admission uses the minimum signed distance for every side plane.
 * A packet can cover the draw when all parts share a level and stay inside. */
static int nr_packet_level(const NrMesh *m, f32 k)
{
    const f32(*mv)[4] = posmtx[cur_pnmtx];
    f32 lo[3], hi[3];
    f32 low_z = mv[2][3], high_z = mv[2][3];
    for (int a = 0; a < 3; ++a) {
        lo[a] = m->box.bmin[a] * k;
        hi[a] = m->box.bmax[a] * k;
        low_z += mv[2][a] * (mv[2][a] >= 0.0f ? lo[a] : hi[a]);
        high_z += mv[2][a] * (mv[2][a] >= 0.0f ? hi[a] : lo[a]);
    }
    if (!(high_z <= -1.0f && -low_z <= fminf(dl_far, dl_far_prop))) {
        return -1;
    }
    int level = -high_z <= dl_lod_dist ? 0 : -high_z <= dl_lod2_dist ? 1 : 2;
    int last = -low_z <= dl_lod_dist ? 0 : -low_z <= dl_lod2_dist ? 1 : 2;
    if (level != last) {
        return -1;
    }

    for (int q = 0; q < 4; ++q) {
        int axis = q / 2;
        f32 sign = q & 1 ? -1.0f : 1.0f;
        f32 a = sign * proj[axis][axis], b = sign * proj[axis][2] - 1.0f;
        f32 plane[4], point[3];
        for (int j = 0; j < 4; ++j) {
            plane[j] = a * mv[axis][j] + b * mv[2][j];
        }
        for (int j = 0; j < 3; ++j) {
            point[j] = plane[j] < 0.0f ? hi[j] : lo[j];
        }
        /* Match box_test's accumulation order. */
        f32 distance = plane[3];
        for (int j = 0; j < 3; ++j) {
            distance += plane[j] * point[j];
        }
        if (!(distance >= 0.0f)) {
            return -1;
        }
    }
    f32 guard[5][4];
    nr_guard_planes(guard);
    return nr_clipbox_mesh_mask(&m->box, k, guard) ? -1 : level;
}

static __attribute__((noinline)) int nr_submit_packet(NrMesh *m, f32 k)
{
    if (m->dyn || m->dxt || m->crown || !m->box.nv || m->np < 4 || m->np > 128 || proj_type != 0 ||
        (gx_dbg & (0x400 | 0x40000)) || nr_clipbox_mode == 2 || nr_clipbox_mode == 4) {
        return 0;
    }
    int level = nr_packet_level(m, k);
    if (level < 0) {
        return 0;
    }

    if (nr_packet_mode == 2) {
        f32 guard[5][4];
        nr_guard_planes(guard);
        for (u32 i = 0; i < m->np; ++i) {
            if (!m->ent[i]) {
                continue;
            }
            const GeHead *h = m->ent[i]->h;
            f32 lo[3], hi[3], depth;
            for (int a = 0; a < 3; ++a) {
                lo[a] = h->bmin[a] * k;
                hi[a] = h->bmax[a] * k;
            }
            int outside = box_test(lo, hi, h->small & 1, &depth);
            int part_level = depth <= dl_lod_dist ? 0 : depth <= dl_lod2_dist ? 1 : 2;
            if (outside || part_level != level || (m->sfrag[i] && nr_clipbox_corners(h, k, guard))) {
                if (nr_packet_bad++ == 0) {
                    glue_log("nr packet mismatch: frame %u part %u\n", st_frames, i);
                }
                return 0;
            }
        }
    }

    if (!m->packet[level].list) {
        u32 bytes = ((2 * m->np + 1) * 4 + 63) & ~63u;
        if (nr_packet_bytes + bytes > NR_PACKET_BUDGET) {
            return 0;
        }
        u32 *packet = memalign(64, bytes);
        if (!packet) {
            return 0;
        }
        u32 *out = packet;
        u32 last_state = ~0u, parts = 0, tris = 0, own = 0;
        for (u32 i = 0; i < m->np; ++i) {
            if (!m->ent[i]) {
                continue;
            }
            u32 j = NR_LV * i + level;
            u32 address = (u32)(last_state == m->state_id[i] ? m->draw[j] : m->frag[j]);
            *out++ = 0x10000000u | ((address >> 8) & 0xf0000u);
            *out++ = 0x0a000000u | (address & 0xffffffu);
            last_state = m->state_id[i];
            ++parts;
            tris += m->ptri[j];
            if (level && m->frag[j] != m->frag[j - 1]) {
                ++own;
            }
        }
        *out++ = 0x0b000000u;
        sceKernelDcacheWritebackRange(packet, (out - packet) * sizeof(u32));
        m->packet[level].list = packet;
        m->packet[level].parts = parts;
        m->packet[level].tris = tris;
        m->packet[level].own = own;
        nr_packet_bytes += bytes;
    }
    sceGuCallList(m->packet[level].list);
    u32 parts = m->packet[level].parts, tris = m->packet[level].tris;
    nr_tlv[level] += parts;
    nr_lv_draw[level] += parts;
    nr_lv_tris[level] += tris;
    nr_lv_own[level] += m->packet[level].own;
    st_tris += tris;
    ++nr_packet_hits;
    nr_packet_parts += parts;
    return 1;
}

static inline __attribute__((always_inline)) int nr_submit_rigid(NrMesh *m, const f32 mv[3][4], f32 depth, f32 k)
{
    /* hybrid far level (hybrid.py): the far lists hold only the thick triangles, the twigs are the crown billboard. One
     * level for the whole model (by its nearest corner) so crown and parts agree; no baked view near the camera: the
     * near lists (twigs) */
    if (__builtin_expect(nr_packet_mode != 0, 0) && nr_submit_packet(m, k)) {
        return -1;
    }
    int cr = -1;
    if (m->crown && proj_type == 0 && !m->dyn && depth > dl_lod_dist) {
        if (nr_bb_view(m->crown, mv)) {
            cr = depth > dl_lod2_dist ? 2 : 1;
        } else {
            cr = 0;
            nr_cr_near++;
        }
    } else if (m->crown) {
        cr = 0;
    }
    int test_box = m->np > 1 && !m->dyn;
    u32 box_mask = 63;
    if (test_box && m->box.nv) { /* only the frustum planes the whole model box straddles */
        f32 lo[3], hi[3];
        for (int a = 0; a < 3; ++a) {
            lo[a] = m->box.bmin[a] * k;
            hi[a] = m->box.bmax[a] * k;
        }
        box_mask = box_need_mask(lo, hi);
        nr_bmask_parts[0] += m->np;
        nr_bmask_parts[1] += m->np * __builtin_popcount(~box_mask & 63);
    }
    int test_guard = proj_type == 0 && !(gx_dbg & 0x40000);
    /* Each eligible part shares this draw's model matrix and projection. */
    int guard_mask = -1;
    f32 planes[5][4];
    u32 last_state = ~0u;
    u32 last_clip_state = ~0u;
    const struct NrPBox *pb = m->pbox;
    if (!pb) {
        test_box = 0; /* (allocation failed: draw every part) */
    }
    for (u32 i = 0; i < m->np; i++) {
        f32 pd = depth;
        if (test_box) {
            const struct NrPBox *b = &pb[i];
            if (b->skip) {
                continue;
            }
            f32 lo[3], hi[3];
            for (int axis = 0; axis < 3; ++axis) {
                lo[axis] = b->bmin[axis] * k;
                hi[axis] = b->bmax[axis] * k;
            }
            if (box_test_mask(lo, hi, b->small, &pd, box_mask)) {
                st_culled++;
                nr_tlv[3]++;
                continue;
            }
        }
        const DlEnt *e = m->ent[i];
        if (!e) {
            continue;
        }
        int pf = cr >= 0 ? cr : proj_type != 0 || pd <= dl_lod_dist ? 0 : pd > dl_lod2_dist ? 2 : 1;
        nr_tlv[pf]++;
        if (__builtin_expect(nr_nostatic == 1, 0)) {
            continue;
        }
        const void *clip_state = test_guard ? m->sfrag[i] : NULL;
        if (clip_state && (guard_mask || nr_clipbox_mode == 4)) {
            int reuse_clip_state = nr_clip_state_reuse && last_clip_state == m->state_id[i];
            if (nr_clip_part(m, i, clip_state, e, pf, k, planes, &guard_mask, !reuse_clip_state)) {
                if (reuse_clip_state) {
                    nr_clip_state_saved++;
                }
                last_clip_state = m->state_id[i];
                // The clip sublist has its own vertex/index commands. Do not let its
                // state id suppress the next normal fragment's setup.
                last_state = ~0u;
                gsig_kind(1);
                continue;
            }
            // A failed clip attempt may fall through to a normal fragment. Keep the two
            // state domains separate even when the clipper emitted no draw.
            last_clip_state = ~0u;
            last_state = ~0u;
        }
        if (__builtin_expect(nr_nostatic == 2, 0)) {
            continue;
        }
        last_clip_state = ~0u;
        if (last_state == m->state_id[i]) {
            sceGuCallList(m->draw[NR_LV * i + pf]);
        } else {
            nr_state_call(m->frag[NR_LV * i + pf]);
        }
        last_state = m->state_id[i];
        st_tris += m->ptri[NR_LV * i + pf];
        nr_lv_draw[pf]++;
        nr_lv_tris[pf] += m->ptri[NR_LV * i + pf];
        if (pf && m->frag[NR_LV * i + pf] != m->frag[NR_LV * i + pf - 1]) {
            nr_lv_own[pf]++;
        }
    }
    return cr;
}

static int nr_draw_run(const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], const void *d, const void *tpl,
                       const void *atpl, u32 color, int scale, const void *pal)
{
    (void)d;
    (void)tpl;
    (void)atpl;
    frame_begin();
    imm_leave();
    if (nr_bb_run_state_pending && st_frames >= nr_bb_run_state_frame) {
        nr_bb_run_state = nr_bb_run_state_pending;
        nr_bb_run_state_pending = 0;
        glue_log("nr: billboard run-state mode %d active at frame %u\n", nr_bb_run_state, st_frames);
    }
    nr_budget_frame();
    NrMesh *m = nr_c_mesh;
    if (!m) {
        return 0;
    }
    if (__builtin_expect(!nr_var_loaded, 0)) {
        nr_var_load();
    }
    int scope = glue_scope_profile && glue_scope_begin(SCOPE_NATIVE_DRAW);
    nr_c_mesh = 0;
    /* nr_model_state set z, cull, blend on the GE */
    if (nr_state_native) {
        if (proj_dirty | vp_dirty) {
            apply_view_slow();
        }
    } else {
        apply_state(); /* blend, z, cull the caller set (GX calls) */
    }
    u32 idp = nr_tdump_frame && st_frames == nr_tdump_frame ? nr_idp_begin() : 0;
    glue_gx_view_model(v, pm);
    static u32 osd_cam_epoch;
    if (!gx_view_epoch_mode || osd_cam_epoch != gview_epoch) {
        memcpy(osd_cam, v, sizeof osd_cam);
        osd_cam_epoch = gview_epoch;
    }
    GXLoadPosMtxImm(mv, 0);
    GXSetCurrentMtx(0);
    int bb_ok = !pal && m->bb && proj_type == 0 && !m->dyn;
    int bb_far = bb_ok && nr_bb_far(m, mv, nr_c_depth);
    if (bb_far && nr_bb_density_drop_instance(m, pm)) {
        nr_bb_density_drop++;
        nr_inst++;
        if (scope) {
            glue_scope_end(SCOPE_NATIVE_DRAW);
        }
        return 1;
    }
    int bb_view = nr_bb_best; /* flushing earlier draws overwrites the selected view */
    if (!(re4_r2off & 0x20000) && nr_state_native && nms_blend == 0 && nms_z == 0 && bb_far &&
        st_frames >= nr_bb_fast_frame && !nr_litprobe && !gd_nolight && !idp) {
        if (__builtin_expect(!m->vc, 0)) {
            nr_first_draw(m);
        }
        f32 s = scale * 0.25f;
        int vcol = NR_VCOL(m);
        u32 billboard_color = nr_bb_col(m, vcol, color, s);
        nr_bb_queue(m, m->bb, v, pm, mv, billboard_color, vcol && ((m->col & 2) && re4_bake_l > 0.0f ? 1 : s >= 1.0f),
                    bb_view);
        nr_bb_saved += m->billboard_tris;
        /* the triangle budget sees them in draw order */
        nr_inst++;
        st_draws++;
        nr_frame_tris += 2;
        nr_ftris += 2;
        if (scope) {
            glue_scope_end(SCOPE_NATIVE_DRAW);
        }
        return 1;
    }
    /* not solid: the queued billboards first, then this draw's matrices again */
    if (nr_bbq_n && !(nr_state_native && nms_blend == 0 && nms_z == 0)) {
        nr_bb_flush();
        glue_gx_view_model(v, pm);
        GXLoadPosMtxImm(mv, 0);
        GXSetCurrentMtx(0);
    }
    dl_matrices(m->frac);
    f32 k = power_of_two(-m->frac), depth = nr_c_depth;
    int far = depth > dl_lod_dist && proj_type == 0;
    /* scale = the PS2's colour factor x 4 (calc_src_col: 128 = 1.0); it was the GameCube's, twice that */
    f32 s = scale * 0.25f;
    int dbl = s >= 1.0f;
    if (bb_far) {
        nr_bb_best = bb_view;
    }
    int vcol;
    if (__builtin_expect(bb_far && st_frames >= nr_bb_fast_frame && !nr_litprobe && !gd_nolight, 0)) {
        if (__builtin_expect(!m->vc, 0)) {
            nr_first_draw(m);
        }
        vcol = NR_VCOL(m);
        /* The billboard uses its own colour and texture state. Invalidate
         * the mesh lighting shadow for the next geometry draw. */
        ge_nl = -1;
        ge_diff_bad = 1;
        ge_amb = 0x12345678u;
    } else {
        vcol = nr_setup_lighting(m, color, s, dbl, pal, depth);
    }
    u32 t0 = st_tris;
    memset(nr_tlv, 0, sizeof nr_tlv);
    gsig_kind(pal ? 3 : 1);
    nr_bb_near += bb_ok && !bb_far;
    ge_clut_pre();
    nr_cur_dxt = m->dxt;
    if (bb_far) {
        nr_bb_draw(m, m->bb, mv, vcol, color, s, dbl);
        nr_bb_saved += m->billboard_tris;
    } else if (pal) {
        nr_submit_skin(m, pal, far);
    } else {
        int cr = nr_submit_rigid(m, mv, depth, k);
        if (cr > 0) { /* nr_bb_best: the view nr_bb_view picked above */
            if (nr_cm) {
                sceGuColorMaterial(0);
                nr_cm = 0;
            }
            if (nr_state_native && nms_blend == 0 && nms_z == 0 && !near_draw && !idp) {
                nr_bb_queue(m, m->crown, v, pm, mv, nr_bb_col(m, vcol, color, s), vcol && dbl, (int)nr_bb_best);
            } else {
                nr_bb_draw(m, m->crown, mv, vcol, color, s, dbl);
            }
            nr_bb_draws--;
            nr_cr_draws++;
        }
    }
    if (nr_cm) {
        sceGuColorMaterial(0);
        nr_cm = 0;
    }
    sceGuDisable(GU_ALPHA_TEST);
    nr_forget();
    /* the GE's model matrix: dl_matrices must load its own again */
    mtx_epoch++;
    kick();
    nr_inst++;
    st_draws++;
    nr_frame_tris += st_tris - t0;
    nr_ftris += st_tris - t0;
    osd_nr_tris += st_tris - t0;
    if (nr_tdump_frame && st_frames == nr_tdump_frame) {
        nr_tdump_log(v, pm, m, idp, st_tris - t0, pal != 0, bb_far, depth, k);
    }
    if (scope) {
        glue_scope_end(SCOPE_NATIVE_DRAW);
    }
    return 1;
}
/* 1 = a character or a small rigid model (weapon) inside dl_near_min (gx.c near_on); only characters ask for the mode
 */
static int nr_near_model(const NrMesh *m, const f32 mv[3][4], int skin)
{
    /* the root's depth; the head and arms reach ~450 towards the camera */
    if (skin) {
        if (nr_c_depth < -450.0f || fabsf(mv[0][3]) > 1000.0f) {
            return 0;
        }
        near_want = 1;
        return 1;
    }
    if (nr_c_depth >= dl_near_min) {
        return 0;
    }
    f32 k = power_of_two(-m->frac);
    for (int a = 0; a < 3; a++) {
        if ((m->box.bmax[a] - m->box.bmin[a]) * k > 1500.0f) {
            return 0;
        }
    }
    return 1;
}
int nr_draw(const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], const void *d, const void *tpl, const void *atpl,
            u32 color, int scale, const void *pal)
{
    NrMesh *m = nr_c_mesh;
    f32 depth = nr_c_depth;
    int twice = m && depth < dl_near_min + 450.0f && proj_type == 0 && nr_near_model(m, mv, pal || m->dyn) && near_on;
    int r = nr_draw_run(v, pm, mv, d, tpl, atpl, color, scale, pal);
    if (__builtin_expect(twice, 0)) {
        nr_cull_put(m, depth);
        near_draw = proj_dirty = 1;
        st_near_draws++;
        nr_draw_run(v, pm, mv, d, tpl, atpl, color, scale, pal);
        near_draw = 0;
        proj_dirty = 1;
    }
    return r;
}

/* Foot shadow blob (game/foot_shadow.cpp drawShadowParts): one flat textured quad on the floor, black, alpha = the
 * sprite's alpha x `alpha` (GX: TEV colour 0, alpha in = texture x channel; blend src alpha / inv src alpha; z test, no
 * z write, no cull). */
/* batched. The quads of a run of models (ExecOt's two-pass run, or one table) are queued and drawn at nr_shadow_flush
 * with one state setup and one draw per texture. Black blended by its alpha only scales the destination (dst x (1 -
 * a)), so the order among the quads does not matter; the flush comes before the next non-model entry, so later effects
 * still draw over them. r2off bit 0x4000: one setup and draw per quad (the old path). */
#define NR_SHQ 128
static struct {
    const TexObj *tp;
    f32 x, y, z, size;
    u32 a;
} nr_shq[NR_SHQ];
static int nr_shq_n;
static const f32 (*nr_shq_v)[4];
static void nr_shadow_quad1(const void *texobj, const f32 v[3][4], f32 x, f32 y, f32 z, f32 size, f32 alpha);
void nr_shadow_flush(void)
{
    nr_bb_flush();
    if (!nr_shq_n) {
        return;
    }
    int n = nr_shq_n;
    nr_shq_n = 0;
    static const f32 id[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    frame_begin();
    imm_leave();
    nr_model_state(1, 0, 0);
    nr_state_native = 0;
    if (proj_dirty | vp_dirty) {
        apply_view_slow();
    }
    glue_gx_view_model(nr_shq_v, id);
    GXLoadPosMtxImm(nr_shq_v, 0);
    GXSetCurrentMtx(0);
    dl_matrices(15);
    ge_lit_off();
    sceGuDisable(GU_ALPHA_TEST);
    for (int i0 = 0; i0 < n;) {
        const TexObj *tp = nr_shq[i0].tp;
        int i1 = i0 + 1;
        while (i1 < n && nr_shq[i1].tp == tp) {
            i1++;
        }
        ge_clut = 0;
        if (!tex_bind_native(tp)) {
            nr_shadow_miss += i1 - i0;
            i0 = i1;
            continue;
        }
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
        sceGuTexWrap(GU_CLAMP, GU_CLAMP);
        sceGuTexScale((f32)tp->w / pow2(tp->w), (f32)tp->h / pow2(tp->h));
        sceGuTexOffset(0.0f, 0.0f);
        int nv = (i1 - i0) * 6;
        struct {
            f32 u, v;
            u32 c;
            f32 x, y, z;
        } *q = ge_vmem(nv * 24);
        if (!q) {
            break;
        }
        static const u8 corner[6] = {0, 1, 2, 2, 1, 3}; /* the strip 0 1 2 3 as two triangles */
        for (int k = i0, j = 0; k < i1; k++) {
            for (int c = 0; c < 6; c++, j++) {
                int i = corner[c];
                q[j].u = (f32)(i & 1);
                q[j].v = (f32)(i >> 1);
                q[j].c = nr_shq[k].a << 24;
                q[j].x = nr_shq[k].x + ((i & 1) ? nr_shq[k].size : -nr_shq[k].size);
                q[j].y = nr_shq[k].y;
                q[j].z = nr_shq[k].z + ((i >> 1) ? nr_shq[k].size : -nr_shq[k].size);
            }
        }
        ge_vdone(q, nv * 24);
        gsig_kind(6);
        sceGuDrawArray(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, nv, 0, q);
        sceGuDisable(GU_TEXTURE_2D);
        st_draws++;
        nr_shadow_n += i1 - i0;
        i0 = i1;
    }
    mtx_epoch++;
    kick();
}
void nr_shadow_quad(const void *texobj, const f32 v[3][4], f32 x, f32 y, f32 z, f32 size, f32 alpha)
{
    const TexObj *tp = (const TexObj *)texobj;
    if (!tp || !tp->img || alpha <= 0.0f || nr_skip_shadow || nr_idp_on) {
        return;
    }
    if (re4_r2off & 0x4000) {
        nr_shadow_quad1(texobj, v, x, y, z, size, alpha);
        return;
    }
    if (nr_shq_n && (nr_shq_v != v || nr_shq_n == NR_SHQ)) {
        nr_shadow_flush();
    }
    nr_shq_v = v;
    nr_shq[nr_shq_n].tp = tp;
    nr_shq[nr_shq_n].x = x;
    nr_shq[nr_shq_n].y = y;
    nr_shq[nr_shq_n].z = z;
    nr_shq[nr_shq_n].size = size;
    nr_shq[nr_shq_n].a = alpha > 255.0f ? 255u : (u32)alpha;
    nr_shq_n++;
}
static void nr_shadow_quad1(const void *texobj, const f32 v[3][4], f32 x, f32 y, f32 z, f32 size, f32 alpha)
{
    const TexObj *tp = (const TexObj *)texobj;
    static const f32 id[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    frame_begin();
    imm_leave();
    /* depth test without write, no cull, src alpha / inv src alpha */
    nr_model_state(1, 0, 0);
    nr_state_native = 0;
    if (proj_dirty | vp_dirty) {
        apply_view_slow();
    }
    glue_gx_view_model(v, id);
    GXLoadPosMtxImm(v, 0);
    GXSetCurrentMtx(0);
    dl_matrices(15);
    ge_lit_off();
    sceGuDisable(GU_ALPHA_TEST);
    ge_clut = 0;
    if (!tex_bind_native(tp)) {
        nr_shadow_miss++;
        return;
    }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale((f32)tp->w / pow2(tp->w), (f32)tp->h / pow2(tp->h));
    sceGuTexOffset(0.0f, 0.0f);
    u32 a = alpha > 255.0f ? 255u : (u32)alpha;
    /* the colour goes in the vertices: sceGuColor would set the GE's material (ambient too) for the next lit model */
    struct {
        f32 u, v;
        u32 c;
        f32 x, y, z;
    } *q = ge_vmem(4 * 24);
    if (!q) {
        return;
    }
    for (int i = 0; i < 4; i++) {
        q[i].u = (f32)(i & 1);
        q[i].v = (f32)(i >> 1);
        q[i].c = a << 24;
        q[i].x = x + ((i & 1) ? size : -size);
        q[i].y = y;
        q[i].z = z + ((i >> 1) ? size : -size);
    }
    ge_vdone(q, 4 * 24);
    gsig_kind(6);
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D, 4, 0, q);
    sceGuDisable(GU_TEXTURE_2D);
    mtx_epoch++;
    kick();
    st_draws++;
    nr_shadow_n++;
}
