/* guard_band_clipper.inl: cuts large parts at the edge of the area the GE can draw. Part of gx.c. */
/* ---- guard-band clipper ----
 * The GE drops a whole triangle when one of its vertices lands outside the +-2048 pixel window around the screen
 * centre. Big ground / wall parts (flags 0x20: the offline split leaves them whole) lose their near triangles: black
 * holes, stretched slabs. Parts whose box leaves the guard band are drawn from here: every triangle is clipped (model
 * space, linear) against the near plane and the four side planes at NR_GUARD x the view pyramid; whole triangles inside
 * go out as one indexed draw, the clipped ones as new vertices (position, texture coordinate, colour, normal
 * interpolated). */
#define NR_GUARD 5.0f
#define NR_GUARD_X 8.0f  /* 1920 of the 2048 px half window (480 px screen) */
/* the letterbox view shows 337 of 448 rows: one unit is 224 x 272 / 337 = 181 px, not 136 (14 let vertices reach 2531 px) */
#define NR_GUARD_Y 11.0f /* 1989 of 2048 */
#define NR_CLIP_VERTS 3000
/* nr_clip_part outcode cache (vertices per entry); larger entries test per triangle */
#define NR_OC_MAX 16384

/* the visible screen's side planes (2 % margin). A cell or triangle outside one is never seen: skipped instead of
 * clipped against the much wider guard band (r102 cut ~2950 new triangles a frame, 0 of 128 cells skipped; the ME
 * needed > 60 ms). r2off 0x80000000: off */
static f32 nr_clip_planes[4][4];
static void nr_guard_planes(f32 pl[5][4])
{
    const f32(*m)[4] = position_matrices[current_position_matrix];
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
            nr_clip_planes[q][k] = a * m[axis][k] + bs * m[2][k];
        }
    }
    f32 n = proj[2][3] / (proj[2][2] - 1.0f), f = proj[2][3] / proj[2][2];
    if ((letterbox_now || letterbox_prev) && n > 0.0f && n < near_plane_min && f > near_plane_min * 2) {
        n = near_pass_drawing ? NEAR_PASS_ZNEAR : near_plane_min;
    }
    for (int k = 0; k < 3; k++) {
        pl[4][k] = -m[2][k];
    }
    pl[4][3] = -m[2][3] - n;
}

static inline __attribute__((always_inline)) f32 nr_plane_distance(const f32 *pl, const f32 *p)
{
    return pl[0] * p[0] + pl[1] * p[1] + pl[2] * p[2] + pl[3];
}

static int nr_clipbox_corners(const GeometryHeader *h, f32 k, const f32 planes[5][4])
{
    for (int c = 0; c < 8; c++) {
        f32 p[3] = {(c & 1 ? h->bmax[0] : h->bmin[0]) * k, (c & 2 ? h->bmax[1] : h->bmin[1]) * k,
                    (c & 4 ? h->bmax[2] : h->bmin[2]) * k};
        for (int q = 0; q < 5; q++) {
            if (nr_plane_distance(planes[q], p) < 0.0f) {
                return 1;
            }
        }
    }
    return 0;
}

/* Signed plane distance is minimized at one box corner. Test only that
 * corner with the original dot-product expression and rounding order. */
static int nr_clipbox_support(const GeometryHeader *h, f32 k, const f32 planes[5][4])
{
    f32 lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
        lo[a] = h->bmin[a] * k;
        hi[a] = h->bmax[a] * k;
    }
    for (int q = 0; q < 5; q++) {
        const f32 *plane = planes[q];
        f32 p[3] = {plane[0] < 0.0f ? hi[0] : lo[0], plane[1] < 0.0f ? hi[1] : lo[1], plane[2] < 0.0f ? hi[2] : lo[2]};
        if (nr_plane_distance(plane, p) < 0.0f) {
            return 1;
        }
    }
    return 0;
}

/* A plane containing the whole rigid mesh also contains every part.
 * Keep all five planes for the clip kernel when a part needs clipping. */
static unsigned nr_clipbox_mesh_mask(const GeometryHeader *box, f32 k, const f32 pl[5][4])
{
    unsigned mask = 0;
    for (unsigned q = 0; q < 5; ++q) {
        f32 p[3];
        for (int a = 0; a < 3; ++a) {
            p[a] = (pl[q][a] < 0.0f ? box->bmax[a] : box->bmin[a]) * k;
        }
        if (!(nr_plane_distance(pl[q], p) >= 0.0f)) {
            mask |= 1u << q;
        }
    }
    return mask;
}

static int nr_clipbox_masked(const GeometryHeader *h, f32 k, const f32 pl[5][4], unsigned mask)
{
    while (mask) {
        unsigned q = __builtin_ctz(mask);
        mask &= mask - 1;
        f32 p[3];
        for (int a = 0; a < 3; ++a) {
            p[a] = (pl[q][a] < 0.0f ? h->bmax[a] : h->bmin[a]) * k;
        }
        if (nr_plane_distance(pl[q], p) < 0.0f) {
            return 1;
        }
    }
    return 0;
}

/* 1 = the part was drawn here (state + draws); 0 = it stays inside the guard band: the caller draws its fragment */
/* a cliptab.py cell box (s16 sidecar units) against the guard planes (k folded in): 0 inside all, 1 straddles, 2
 * outside one */
static inline int nr_cell_class(const s16 *b, const f32 pk[5][4], const f32 sk[5][4])
{
    int r = 0;
    for (int q = 0; q < 5; q++) { /* outside the visible screen, or all of it in solid fog */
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
    ge_mark_kind(2);
    sceGuDrawArray(GU_TRIANGLES, vt | GU_INDEX_16BIT, n, ix, vb);
    stat_tris += n / 3;
}
/* one clip job (ME, or here when the ring is full); 0: no vertex pool room (the caller draws unclipped) */
static int nr_clip_emit(MeClip *cc, u32 vt, const u8 *vb, int vs, const void *state, int *ss)
{
    MeClip c = *cc;
    u32 ni = c.ni;
    int slot;
    u32 *sub = me_clip_submit(&c, vt, &slot); /* ME (or inline) job: outputs + sublist in the ME arena */
    if (sub) {
        ge_mark_kind(2);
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
    if (vpool_used + need > VP_CAP) {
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
        u32 end = (u32)((u8 *)c.out - vpool[current_list]) + ((c.nn * vs + 15) & ~15u);
        if (end < vpool_used && end >= vpool_written_back) {
            vpool_used = end; /* never below a writeback mark */
        }
    }
    u16 *keep = c.keep;
    u8 *nv = c.out;
    u32 nk = c.nk, nn = c.nn;
    int use_oc = c.use_oc;
    ge_mark_kind(2);
    if (*ss) {
        nr_state_call(state);
        *ss = 0;
    } /* exact command prefix shared with state_id */
    if (nk) {
        ge_vertices_done(keep, nk * 2);
        sceGuDrawArray(GU_TRIANGLES, vt | GU_INDEX_16BIT, nk, keep, vb);
    }
    if (nn) {
        ge_vertices_done(nv, nn * vs);
        sceGuDrawArray(GU_TRIANGLES, vt, nn, 0, nv);
    }
    nr_clip_parts++;
    nr_clip_tris += nk / 3;
    nr_clip_new += nn / 3;
    nr_clip_verts += use_oc ? c.nv : 0;
    nr_clip_idx += ni;
    stat_tris += nk / 3 + nn / 3;
    return 1;
}

/* Scenery between the game's near plane and near_plane_min (a wall beside a cramped camera: r102's well tunnel showed the void
 * behind it). A cell that reaches into that small part of the view asks for the near pass (renderer_state.inl near_pass_on);
 * nr_draw then draws the model a second time, and only such cells pass here. */
static int near_scenery_hit;
static int nr_near_reach(const f32 lo[3], const f32 hi[3])
{
    const f32(*m)[4] = position_matrices[current_position_matrix];
    f32 reach[3] = {near_plane_min / proj[0][0], near_plane_min / proj[1][1], (near_plane_min - NEAR_PASS_ZNEAR) * 0.5f};
    f32 mid[3] = {0.0f, 0.0f, (near_plane_min + NEAR_PASS_ZNEAR) * -0.5f};
    for (int r = 2; r >= 0; r--) {
        f32 c = m[r][3] - mid[r], h = reach[r];
        for (int a = 0; a < 3; a++) {
            c += m[r][a] * (lo[a] + hi[a]) * 0.5f;
            h += fabsf(m[r][a]) * (hi[a] - lo[a]) * 0.5f;
        }
        if (fabsf(c) > h) {
            return 0;
        }
    }
    return 1;
}

/* trisdump.txt: one scenery cell (cliptab.py): how it was drawn: C clipped, I inside, H hidden by the occluders, O off screen */
static NR_COLD void nr_dump_cell(const NrMesh *m, u32 pi, u32 cell, u32 n, char how, const s16 *b, f32 k)
{
    f32 c[3], h[3];
    if (!nr_occ_pm) {
        return;
    }
    for (int r = 0; r < 3; r++) {
        c[r] = nr_occ_pm[r][3];
        h[r] = 0.0f;
        for (int x = 0; x < 3; x++) {
            c[r] += nr_occ_pm[r][x] * (b[x] + b[3 + x]) * 0.5f * k;
            h[r] += fabsf(nr_occ_pm[r][x]) * (b[3 + x] - b[x]) * 0.5f * k;
        }
    }
    glue_log("tcell %08x %u %u %c tris %u c %.0f %.0f %.0f h %.0f %.0f %.0f\n", m->k2, pi, cell, how, n / 3, c[0], c[1], c[2], h[0], h[1], h[2]);
}
#define NR_DUMPING (__builtin_expect(nr_dump_tris_frame && stat_frames == nr_dump_tris_frame, 0))
static __attribute__((noinline)) int nr_clip_part(const NrMesh *m, u32 pi, const void *state, const GeometryEntry *e,
                                                  int far, f32 k, f32 pl[5][4], int *guard_mask, int send_state)
{
    if (*guard_mask < 0) {
        nr_guard_planes(pl);
        *guard_mask =
            nr_clipbox_mode >= 3 && !m->dyn && m->np > 2 && m->box.nv ? nr_clipbox_mesh_mask(&m->box, k, pl) : 31;
    }
    const GeometryHeader *h = e->h;
    int outside, near_test = 0;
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
                glue_log("clipbox mismatch: frame %u part %u\n", stat_frames, pi);
            }
            outside = reference;
        }
    }
    if (!m->dyn && (outside || near_pass_drawing)) {
        f32 lo[3], hi[3];
        for (int a = 0; a < 3; a++) {
            lo[a] = h->bmin[a] * k;
            hi[a] = h->bmax[a] * k;
        }
        int reach = nr_near_reach(lo, hi);
        if (near_pass_drawing && !reach) {
            return 1;
        }
        near_test = reach && (near_pass_drawing || !near_scenery_hit);
        if (near_test && !e->nck) {
            near_scenery_hit = 1;
        }
    }
    if (!outside) {
        return 0;
    }
    int col = h->col && m->vc != 2, nrm = h->flags & 1, vs = vertex_stride(col, nrm), po = vpos(col, vs);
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
    c.ge_vb = vb = vram_vertices((VramVertices *)&e->clip_vertices[vb == (const u8 *)e->vb_lod && vb], vb, cnv * vs);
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
            c.sp[q][a] = nr_clip_planes[q][a];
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
        f32 sk[5][4];
        for (int q = 0; q < 4; q++) {
            for (int a = 0; a < 3; a++) {
                sk[q][a] = nr_clip_planes[q][a] * k;
            }
            sk[q][3] = nr_clip_planes[q][3];
        }
        /* past the solid fog a cell has the colour of everything behind it. No fog wall: never outside */
        const f32 *vz = position_matrices[current_position_matrix][2];
        int fog = fog_hides();
        for (int a = 0; a < 3; a++) {
            sk[4][a] = fog ? vz[a] * k : 0.0f;
        }
        sk[4][3] = fog ? vz[3] + fog_ge_end : 1.0f;
        const u8 *cp = e->ck;
        /* the open run of inside cells / of straddling cells (one draw / one clip job each) */
        u32 r0 = 0, rn = 0, c0 = 0, cn = 0;
        c.nv = 0;
        for (u32 i = 0; i <= e->nck; i++, cp += 20) {
            u32 first = i < e->nck ? ((const u32 *)cp)[0] : ni, cnt = i < e->nck ? ((const u32 *)cp)[1] : 0;
            int cls = i < e->nck ? nr_cell_class((const s16 *)(cp + 8), pk, sk) : 3;
            if (near_test && cls < 2) {
                const s16 *b = (const s16 *)(cp + 8);
                f32 lo[3] = {b[0] * k, b[1] * k, b[2] * k}, hi[3] = {b[3] * k, b[4] * k, b[5] * k};
                if (nr_near_reach(lo, hi)) {
                    near_scenery_hit = 1;
                } else if (near_pass_drawing) {
                    cls = 2;
                }
            }
            if (cls < 2 && i < e->nck && nr_occ_v) { /* occlusion (occl.c) per cell */
                const s16 *b = (const s16 *)(cp + 8);
                f32 lo[3] = {b[0] * k, b[1] * k, b[2] * k}, hi[3] = {b[3] * k, b[4] * k, b[5] * k};
                if (re4_occl_scenery_hidden(nr_occ_v, nr_occ_pm, lo, hi)) {
                    if (NR_DUMPING) {
                        nr_dump_cell(m, pi, i, cnt, 'H', b, k);
                    }
                    cls = 2;
                    nr_occl_cells_hidden++;
                }
            }
            if (NR_DUMPING && i < e->nck) {
                nr_dump_cell(m, pi, i, cnt, "ICO"[cls], (const s16 *)(cp + 8), k);
            }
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
                nr_cells_inside++;
                if (!rn) {
                    r0 = first;
                }
                rn += cnt;
            } else if (cls == 1) {
                nr_cells_clipped++;
                if (!cn) {
                    c0 = first;
                }
                cn += cnt;
            } else if (cls == 2) {
                nr_cells_outside++;
            }
        }
        return 1;
    }
    return nr_clip_emit(&c, vt, vb, vs, state, &ss);
}
