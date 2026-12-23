/* mesh_draw.inl: draws a mesh: lights, distance version, skinned or rigid submission. Part of gx.c. */
/* PS2 baked room colours (128 = 1.0): the PS2 draws them unlit */
static void nr_baked_lighting(u32 color)
{
    /* x the model colour (SMX MaterialColor, scroll.cpp SmdInit). r208's light overlays (white 2.0, alpha
     * band 0 / 128 over the arches) carry 0x11..0x3c there; without it they drew as hard white arcs. The GE:
     * lighting with no lights, the ambient light = the colour, the vertex colour as ambient material */
    /* data x the LIT's largest PS2 factor (ps2body PS2_FACTOR); here x 2 (the GS's 128 = 1.0) x this cut's
     * factor / that one (re4_bake_l, 0: old data, as before) */
    f32 bl = re4_bake_l;
    u32 bc = bl > 0.0f && bl < 0.999f ? color_scale(color, bl) : color;
    if ((bc & 0xFFFFFFu) != 0xFFFFFFu) {
        sceGuColorMaterial(GU_AMBIENT);
        nr_color_material_on = 1;
        ge_set_lights(0, 0xFF000000u | bc, 1.0f);
    } else {
        ge_lighting_off();
    }
    /* not doubled. With x2 r101's ground drew 151 (PCSX2 64, Dolphin 79); without 78. Textures and stored
     * colours match the PS2 (GS dump: vertex colours median 63, stored 54): the doubling the GS modulate implies is
     * already in the converted data (cause not found: found, the PS2 colour factor, see bl above) */
    set_double_color(bl > 0.0f);
}

static inline __attribute__((always_inline)) int nr_setup_lighting(NrMesh *m, u32 color, f32 s, int dbl,
                                                                   const void *pal, f32 depth)
{
    /* lit: always with the GE's doubling (the PS2's sum reaches 255 = 2.0) */
    /* characters too: texture x factor x (ambient / 2 + lights) / 128, exact in a GS dump of the r100 house (2026-12-22: floor
     * 21 = 56 x 0.75 / 2, peak 195 = 21 + 155 x 1.5 x 0.75) */
    f32 f = s * 0.5f;
    /* vertex colours only when the game's channel takes them (as material()): most scenery carries colours but is lit
     * with the material colour; with lighting on the GE ignores the stored colours (sceGuColorMaterial(0)) */
    if (__builtin_expect(!m->vc, 0)) {
        nr_first_draw(m);
    }
    int vcol = NR_VCOL(m);
    if (__builtin_expect(!nr_switches_loaded, 0)) {
        nr_load_switches();
    }
    /* the cached GE light / material state can be out of step with the GE after rigid draws with lights (a skinned Leon
     * came out black in r218): every draw sends its lighting state again */
    /* (L1): the registers stay; ge_set_lights compares lights and bound_textures */
    if (re4_staticoff & 1) {
        ge_light_count = -1;
    }
    ge_lighting_on = -1;
    ge_ambient = 0x12345678u;
    ge_diff_bad = 1;
    /* PS2 baked room colours (128 = 1.0): the PS2 draws them unlit */
    if (m->col & 2) {
        nr_baked_lighting(color);
    } else if (vcol && channel_lighting_on[0] && m->nrm && !nr_old_vcol) {
        /* the game's channel lights with the vertex colour as material (and / or ambient): GX = colour x (ambient + sum
         * of lights); the GE does the same with a colour material (without the lights r225's cave walls came out pale)
         */
        int nsel = lights_select(&m->box), mt = channel_material_source[0] == 1, am = channel_ambient_source[0] == 1;
        /* GX: material x (ambient + lights); the GE: ambient light x the material AMBIENT register + lights x DIFFUSE.
         * Both registers carry the material (vertex colour or the register colour): the ambient one otherwise kept a
         * stale sceGuColor (dark scenery) */
        sceGuColorMaterial(am ? GU_AMBIENT | (mt ? GU_DIFFUSE : 0) : mt ? GU_AMBIENT | GU_DIFFUSE : 0);
        nr_color_material_on = 1;
        if (!mt) {
            sceGuMaterial(am ? GU_DIFFUSE : GU_AMBIENT | GU_DIFFUSE, color);
            ge_diffuse = color;
            ge_diff_bad = 0;
        }
        set_double_color(1);
        set_light_bound(&m->box, pal ? 1.5f : 1.0f);
        ge_set_lights(
            nsel,
            color_scale(am ? 0xFFFFFFFFu
                           : (0xFF000000u | ambient_colors[0].b << 16 | ambient_colors[0].g << 8 | ambient_colors[0].r),
                        f),
            f * 2.0f);
        if (nr_light_probe == 3) {
            dump_lights("vc", nsel, f, dbl, color, ge_ambient);
        }
    } else if (vcol) { /* prelit vertex colours */
        ge_lighting_off();
        set_double_color(dbl);
        if (nr_light_probe == 3) {
            dump_lights(pal ? "pvs" : "pv", 0, f, dbl, color, 0);
        }
    } else {
        int nsel = m->nrm && channel_lighting_on[0] ? lights_select(&m->box) : 0;
        if (nsel && !pal && nr_old_rigid) { /* gxdbg 80000000: the old rigid shortcut (no GE per-vertex lights; device
                                             * dev_51: ~20 ms of GE time): one colour, ambient + 0.7 x the selected
                                             * lights. off by default, it lit caves like noon (r225) */
            nr_old_rigid_set(nsel, color, s, m->col);
        } else if (nsel) {
            /* GX: colour x (ambient + lights), see above */
            sceGuMaterial(GU_AMBIENT | GU_DIFFUSE, color);
            ge_diffuse = color;
            ge_diff_bad = 0;
            set_double_color(1);
            set_light_bound(&m->box, pal ? 1.5f : 1.0f); /* skinned: the bind-pose box, grown for the pose */
            {
                int ar = ambient_colors[0].r + (int)selected_extra_ambient[0],
                    ag = ambient_colors[0].g + (int)selected_extra_ambient[1],
                    ab = ambient_colors[0].b + (int)selected_extra_ambient[2];
                ge_set_lights(nsel,
                              color_scale(0xFF000000u | (ab > 255 ? 255 : ab) << 16 | (ag > 255 ? 255 : ag) << 8 |
                                              (ar > 255 ? 255 : ar),
                                          f),
                              f * 2.0f);
            }
            if (nr_light_probe == 3) {
                dump_lights(pal ? "sk" : "rg", nsel, f, dbl, color, ge_ambient);
            }
            /* constant colour on a coloured buffer: lighting on, no lights, the colour as ambient */
        } else if (m->col) {
            if (nr_light_probe == 3) {
                dump_lights(pal ? "sk0" : "rg0", 0, f, dbl, color, ge_ambient);
            }
            set_double_color(0);
            /* the colour is all in the ambient light (material ambient: no stale sceGuColor) */
            sceGuMaterial(GU_AMBIENT, 0xFFFFFFFFu);
            ge_set_lights(0, color_scale(color_scale_ambient(color, ambient_colors[0]), s), 1.0f);
        } else {
            ge_lighting_off();
            sceGuColor(color_scale(color_scale_ambient(color, ambient_colors[0]), s));
            if (nr_light_probe == 3) {
                dump_lights(pal ? "c0s" : "c0", 0, f, dbl, color, 0);
            }
        }
    }
    if (nr_light_probe == 1) {
        ge_lighting_off();
        sceGuColor(0xFFFFFFFFu);
    } else if (nr_light_probe == 2) {
        set_double_color(1);
    }
    /* texture function MODULATE / RGBA with the colour doubling: the 2x bit shares the register with the texture
     * function, and the fragments' sceGuTexFunc used to clear it, so every TEV-scale-2 model drew at half brightness
     * (dark scenes) */
    if (model_state_blend == 5) {
        /* shadowbake.py decal (multiply): the texture alone. Vertex colour x room colour factor drew it at x0.46
         * over the whole decal (r101, 2026-12-20) */
        set_double_color(0);
        ge_lighting_off();
        sceGuColor(0xFFFFFFFFu);
        sceGuSendCommandi(201, GU_TCC_RGB << 8 | GU_TFX_REPLACE);
        return vcol;
    }
    sceGuSendCommandi(201, GU_TCC_RGBA << 8 | GU_TFX_MODULATE | (ge_double_color == 1 ? 0x10000 : 0));
    if (__builtin_expect(nr_light_probe != 0, 0) && !pal) {
        nr_matrix_probe(m, depth);
    }
    return vcol;
}

static inline __attribute__((always_inline)) void nr_submit_skin(const NrMesh *m, const void *pal, int far)
{
    u32 last_state = ~0u;
    for (u32 i = 0; i < m->np; i++) {
        const GeometryEntry *e = m->ent[i];
        if (!e) {
            continue;
        }
        if (last_state != m->state_id[i]) {
            nr_state_call(m->frag[NR_LEVELS * i]);
        }
        last_state = m->state_id[i];
        int vt = GU_TEXTURE_16BIT | (e->h->flags & 1 ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_INDEX_16BIT |
                 GU_TRANSFORM_3D;
        skin_draw(e, pal, far && e->sk->nb_lod, vt, m->frac);
        nr_draw_level_parts[far && e->sk->nb_lod ? 1 : 0]++;
    }
    nr_skinned++;
}

/* Admission uses the minimum signed distance for every side plane.
 * A packet can cover the draw when all parts share a level and stay inside. */
static int nr_packet_level(const NrMesh *m, f32 k)
{
    const f32(*mv)[4] = position_matrices[current_position_matrix];
    f32 lo[3], hi[3];
    f32 low_z = mv[2][3], high_z = mv[2][3];
    for (int a = 0; a < 3; ++a) {
        lo[a] = m->box.bmin[a] * k;
        hi[a] = m->box.bmax[a] * k;
        low_z += mv[2][a] * (mv[2][a] >= 0.0f ? lo[a] : hi[a]);
        high_z += mv[2][a] * (mv[2][a] >= 0.0f ? hi[a] : lo[a]);
    }
    if (!(high_z <= -1.0f && -low_z <= far_limit())) {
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

/* parts first .. first + n (in NrMesh.order) of a mesh at one level as one GE list of calls; 0 = no memory */
static u32 *nr_packet_list(NrMesh *m, int level, u32 first, u32 n, u32 *parts, u32 *tris, u32 *own)
{
    /* meshes with a DXT part: ge_clut_pre before every state list (nr_state_call), here as a call of its own */
    static u32 reset[32] __attribute__((aligned(64)));
    if (m->dxt && !reset[0]) {
        sceKernelDcacheWritebackInvalidateRange(reset, sizeof reset);
        sceGuStart(GU_CALL, reset);
        ge_clut_reset();
        sceGuFinish();
    }
    u32 bytes = (((m->dxt ? 4 : 2) * n + 1) * 4 + 63) & ~63u;
    if (nr_packet_bytes + bytes > NR_PACKET_BUDGET) {
        return 0;
    }
    u32 *packet = memalign(64, bytes);
    if (!packet) {
        return 0;
    }
    u32 *out = packet;
    u32 last_state = ~0u;
    *parts = *tris = *own = 0;
    for (u32 q = first; q < first + n; ++q) {
        u32 i = m->order ? m->order[q] : q;
        if (!m->ent[i]) {
            continue;
        }
        u32 j = NR_LEVELS * i + level;
        u32 address = (u32)(last_state == m->state_id[i] ? m->draw[j] : m->frag[j]);
        if (m->dxt && last_state != ~0u && last_state != m->state_id[i]) {
            *out++ = 0x10000000u | (((u32)reset >> 8) & 0xf0000u);
            *out++ = 0x0a000000u | ((u32)reset & 0xffffffu);
        }
        *out++ = 0x10000000u | ((address >> 8) & 0xf0000u);
        *out++ = 0x0a000000u | (address & 0xffffffu);
        last_state = m->state_id[i];
        ++*parts;
        *tris += m->ptri[j];
        if (level && m->frag[j] != m->frag[j - 1]) {
            ++*own;
        }
    }
    *out++ = 0x0b000000u;
    sceKernelDcacheWritebackRange(packet, (out - packet) * sizeof(u32));
    nr_packet_bytes += bytes;
    return packet;
}
/* all parts, built once */
static int nr_packet_build(NrMesh *m, int level)
{
    if (!m->packet[level].list) {
        m->packet[level].list = nr_packet_list(m, level, 0, m->np, &m->packet[level].parts, &m->packet[level].tris,
                                               &m->packet[level].own);
    }
    return m->packet[level].list != 0;
}

/* a model-space box as far scenery: 0 = no (too near, past the draw distance, or outside the guard band, where the GE would
 * drop triangles), -1 = off screen or a few pixels (nr_cull_prepared), else the level: 1 far, 2 far2 */
static int nr_far_box(const f32 mv[3][4], const f32 lo[3], const f32 hi[3])
{
    f32 c[3], h[3], e = 0.0f;
    for (int r = 0; r < 3; r++) {
        c[r] = mv[r][3];
        h[r] = 0.0f;
        for (int a = 0; a < 3; a++) {
            c[r] += mv[r][a] * (lo[a] + hi[a]) * 0.5f;
            h[r] += fabsf(mv[r][a]) * (hi[a] - lo[a]) * 0.5f;
        }
        e += 4.0f * h[r] * h[r];
    }
    f32 near_z = -c[2] - h[2], far_z = -c[2] + h[2];
    if (near_z <= dl_lod_dist || nr_backdrop || proj[0][2] != 0.0f || proj[1][2] != 0.0f) {
        return 0;
    }
    f32 x = fabsf(c[0]) * proj[0][0], y = fabsf(c[1]) * proj[1][1], hx = h[0] * proj[0][0], hy = h[1] * proj[1][1];
    if (x - hx > far_z || y - hy > far_z || near_z > far_limit() || near_z * near_z > e * nr_scenery_ratio_sq) {
        return -1;
    }
    if (far_z > far_limit() || (x + hx) * 240.0f > 1800.0f * near_z || (y + hy) * 240.0f > 1800.0f * near_z) {
        return 0;
    }
    return near_z > dl_lod2_dist ? 2 : 1;
}
/* one cell of a big model: 1 = done (drawn with one call, or not visible), 0 = part by part */
static int nr_draw_group(NrMesh *m, struct NrGroup *g, const f32 mv[3][4], f32 k)
{
    f32 lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
        lo[a] = g->bmin[a] * k;
        hi[a] = g->bmax[a] * k;
    }
    int level = nr_far_box(mv, lo, hi);
    if (level <= 0) {
        return level;
    }
    if (nr_occ_v && re4_occl_scenery_hidden(nr_occ_v, nr_occ_pm, lo, hi)) {
        nr_occl_parts += g->n;
        return 1;
    }
    u32 parts, own;
    if (!g->list[level] && !(g->list[level] = nr_packet_list(m, level, g->first, g->n, &parts, &g->tris[level], &own))) {
        return 0;
    }
    g->seen = geometry_stamp(level);
    ge_clut_pre();
    sceGuCallList(g->list[level]);
    ge_tex_dxt = m->dxt;
    stat_tris += g->tris[level];
    nr_level_draws[level] += g->n;
    nr_level_tris[level] += g->tris[level];
    if (csh_recording) {
        for (u32 q = g->first; q < g->first + g->n; q++) {
            u32 i = m->order ? m->order[q] : q;
            csh_part(m, i, m->draw[NR_LEVELS * i + level], 0);
        }
    }
    nr_far_groups++;
    return 1;
}

static __attribute__((noinline)) int nr_submit_packet(NrMesh *m, f32 k)
{
    if (m->dyn || m->dxt || m->crown || !m->box.nv || m->np < 4 || m->np > 128 || projection_type != 0 ||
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
            const GeometryHeader *h = m->ent[i]->h;
            f32 lo[3], hi[3], depth;
            for (int a = 0; a < 3; ++a) {
                lo[a] = h->bmin[a] * k;
                hi[a] = h->bmax[a] * k;
            }
            int outside = box_test(lo, hi, h->small & 1, &depth);
            int part_level = depth <= dl_lod_dist ? 0 : depth <= dl_lod2_dist ? 1 : 2;
            if (outside || part_level != level || (m->sfrag[i] && nr_clipbox_corners(h, k, guard))) {
                if (nr_packet_bad++ == 0) {
                    glue_log("nr packet mismatch: frame %u part %u\n", stat_frames, i);
                }
                return 0;
            }
        }
    }

    if (!nr_packet_build(m, level)) {
        return 0;
    }
    m->packet_seen = geometry_stamp(level);
    sceGuCallList(m->packet[level].list);
    u32 parts = m->packet[level].parts, tris = m->packet[level].tris;
    nr_draw_level_parts[level] += parts;
    nr_level_draws[level] += parts;
    nr_level_tris[level] += tris;
    nr_level_own_parts[level] += m->packet[level].own;
    stat_tris += tris;
    ++nr_packet_hits;
    nr_packet_parts += parts;
    return 1;
}

/* occlusion and solid fog per cliptab cell (big parts): 1 = drawn here (runs of the visible cells), 0 = nothing worth
 * leaving out */
static int nr_occl_cells(const NrMesh *m, u32 i, const GeometryEntry *e, f32 k)
{
    u32 n = e->nck;
    if (n < 2 || n > 256 || !m->sfrag[i] || (re4_r2off & 0x400000)) {
        return 0;
    }
    u8 hid[256];
    int any = 0;
    u32 fogged = 0, all = 0;
    const f32 *vz = position_matrices[current_position_matrix][2];
    f32 fog_z = fog_hides() ? -fog_ge_end : -1e9f;
    const u8 *cp = e->ck;
    for (u32 c = 0; c < n; c++, cp += 20) {
        const s16 *b = (const s16 *)(cp + 8);
        f32 lo[3] = {b[0] * k, b[1] * k, b[2] * k}, hi[3] = {b[3] * k, b[4] * k, b[5] * k};
        u32 cnt = ((const u32 *)cp)[1];
        f32 near_z = vz[3];
        for (int a = 0; a < 3; a++) {
            near_z += vz[a] * (vz[a] > 0.0f ? hi[a] : lo[a]);
        }
        all += cnt;
        if (near_z < fog_z) { /* all of it in solid fog: the colour of everything behind it */
            hid[c] = 1;
            fogged += cnt;
        } else {
            hid[c] = nr_occ_v && re4_occl_scenery_hidden(nr_occ_v, nr_occ_pm, lo, hi);
            any |= hid[c];
        }
        if (NR_DUMPING) {
            nr_dump_cell(m, i, c, ((const u32 *)cp)[1], hid[c] ? 'H' : 'I', b, k);
        }
    }
    nr_occl_cells_tested += n;
    if (!any && fogged * 4 < all + !all) { /* the cells are triangle lists, the whole part is mostly strips */
        return 0;
    }
    const GeometryHeader *h = e->h;
    int col = h->col && m->vc != 2, nrm = h->flags & 1;
    const u8 *vb = (const u8 *)(col || !h->col ? e->vb : e->vb_plain);
    const u16 *ix = e->idx;
    if (!vb || !ix) {
        return 0;
    }
    vb = vram_vertices((VramVertices *)&e->clip_vertices[0], vb, h->nv * vertex_stride(col, nrm));
    u32 vt =
        GU_TEXTURE_16BIT | (nrm ? GU_NORMAL_8BIT : 0) | GU_VERTEX_16BIT | GU_TRANSFORM_3D | (col ? GU_COLOR_8888 : 0);
    int ss = 1;
    u32 r0 = 0, rn = 0;
    cp = e->ck;
    for (u32 c = 0; c < n; c++, cp += 20) {
        u32 first = ((const u32 *)cp)[0], cnt = ((const u32 *)cp)[1];
        if (hid[c]) {
            nr_occl_cells_hidden++;
            continue;
        }
        if (rn && r0 + rn == first) {
            rn += cnt;
            continue;
        }
        if (rn) {
            nr_cell_draw(vt, vb, ix + r0, rn, m->sfrag[i], &ss);
        }
        r0 = first;
        rn = cnt;
    }
    if (rn) {
        nr_cell_draw(vt, vb, ix + r0, rn, m->sfrag[i], &ss);
    }
    return 1;
}
static NR_COLD void nr_dump_hidden(const f32 lo[3], const f32 hi[3]) /* trisdump.txt: a hidden part's or model's box */
{
    f32 c[3], h[3];
    for (int r = 0; r < 3; r++) {
        c[r] = nr_occ_pm[r][3];
        h[r] = 0.0f;
        for (int x = 0; x < 3; x++) {
            c[r] += nr_occ_pm[r][x] * (lo[x] + hi[x]) * 0.5f;
            h[r] += fabsf(nr_occ_pm[r][x]) * (hi[x] - lo[x]) * 0.5f;
        }
    }
    glue_log("thide c %.0f %.0f %.0f h %.0f %.0f %.0f\n", c[0], c[1], c[2], h[0], h[1], h[2]);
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
    if (m->crown && projection_type == 0 && !m->dyn && depth > dl_lod_dist) {
        if (nr_billboard_pick_view(m->crown, mv)) {
            cr = depth > dl_lod2_dist ? 2 : 1;
        } else {
            cr = 0;
            nr_crown_near_draws++;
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
        nr_backdrop = backdrop_box(position_matrices[current_position_matrix], lo, hi);
        box_mask = box_need_mask(lo, hi);
        nr_clip_mask_parts[0] += m->np;
        nr_clip_mask_parts[1] += m->np * __builtin_popcount(~box_mask & 63);
    }
    int test_guard = projection_type == 0 && !(gx_dbg & 0x40000);
    /* Each eligible part shares this draw's model matrix and projection. */
    int guard_mask = -1;
    f32 planes[5][4];
    u32 last_state = ~0u;
    u32 last_clip_state = ~0u;
    const struct NrPBox *pb = m->pbox;
    if (!pb) {
        test_box = 0; /* (allocation failed: draw every part) */
    }
    if (nr_occ_v && m->box.nv) { /* the whole model behind the occluders (models of one part have no other test) */
        f32 lo[3], hi[3];
        for (int x = 0; x < 3; x++) {
            lo[x] = m->box.bmin[x] * k;
            hi[x] = m->box.bmax[x] * k;
        }
        if (re4_occl_scenery_hidden(nr_occ_v, nr_occ_pm, lo, hi)) {
            nr_occl_parts += m->np;
            if (__builtin_expect(nr_dumping(), 0)) {
                nr_dump_hidden(lo, hi);
            }
            return 0;
        }
    }
    int grouped = m->grp && test_box && !nr_far_off && projection_type == 0 && cr < 0 && !nr_nostatic && !near_pass_drawing &&
                  !nr_dumping() && !(gx_dbg & (0x400 | 0x40000));
    const struct NrGroup *next_group = m->grp;
    for (u32 q = 0; q < m->np; q++) {
        if (grouped && next_group < m->grp + m->ngrp && next_group->first == q) {
            struct NrGroup *g = &m->grp[next_group++ - m->grp];
            if (nr_draw_group(m, g, mv, k)) {
                q += g->n - 1u;
                last_state = last_clip_state = ~0u;
                continue;
            }
        }
        u32 i = m->order ? m->order[q] : q;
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
                stat_culled++;
                nr_draw_level_parts[3]++;
                continue;
            }
            if (nr_occ_v && re4_occl_scenery_hidden(nr_occ_v, nr_occ_pm, lo, hi)) {
                stat_culled++;
                nr_occl_parts++;
                if (__builtin_expect(nr_dumping(), 0)) {
                    nr_dump_hidden(lo, hi);
                }
                continue;
            }
        }
        const GeometryEntry *e = m->ent[i];
        if (!e) {
            continue;
        }
        int pf = cr >= 0 ? cr : projection_type != 0 || pd <= dl_lod_dist || nr_backdrop ? 0 : pd > dl_lod2_dist ? 2 : 1; /* a sky keeps its shape */
        if (__builtin_expect(nr_dump_tris_frame && stat_frames == nr_dump_tris_frame, 0) && nr_occ_pm) { /* trisdump.txt */
            const struct NrPBox *b = test_box ? &pb[i] : 0;
            f32 c[3], h[3];
            for (int r = 0; r < 3; r++) {
                c[r] = nr_occ_pm[r][3];
                h[r] = 0.0f;
                for (int x = 0; x < 3; x++) {
                    f32 l = (b ? b->bmin[x] : m->box.bmin[x]) * k, u = (b ? b->bmax[x] : m->box.bmax[x]) * k;
                    c[r] += nr_occ_pm[r][x] * (l + u) * 0.5f;
                    h[r] += fabsf(nr_occ_pm[r][x]) * (u - l) * 0.5f;
                }
            }
            glue_log("tpart %08x %u lv %d tris %u cells %u occ %d blend %d guard %d c %.0f %.0f %.0f h %.0f %.0f %.0f\n", m->k2, i, pf,
                     m->ptri[NR_LEVELS * i + pf], e->nck, nr_occ_v != 0, model_state_blend, guard_mask, c[0], c[1], c[2], h[0], h[1], h[2]);
        }
        nr_draw_level_parts[pf]++;
        gu_state_end = gu_list->current;
        if (__builtin_expect(nr_nostatic == 1, 0)) {
            continue;
        }
        const void *clip_state = test_guard ? m->sfrag[i] : NULL;
        if (clip_state && (guard_mask || near_pass_drawing || nr_clipbox_mode == 4)) {
            int reuse_clip_state = nr_clip_state_reuse && last_clip_state == m->state_id[i];
            if (nr_clip_part(m, i, clip_state, e, pf, k, planes, &guard_mask, !reuse_clip_state)) {
                if (reuse_clip_state) {
                    nr_clip_state_saved++;
                }
                last_clip_state = m->state_id[i];
                // The clip sublist has its own vertex/index commands. Do not let its
                // state id suppress the next normal fragment's setup.
                last_state = ~0u;
                if (csh_recording) {
                    csh_part_since(m, i);
                }
                ge_mark_kind(1);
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
        if ((nr_occ_v || box_mask & 32) && pf == 0 && e->nck && nr_occl_cells(m, i, e, k)) {
            if (csh_recording) {
                csh_part_since(m, i);
            }
            last_state = ~0u;
            continue;
        }
        if (m->pbox) {
            m->pbox[i].seen = geometry_stamp(pf);
        }
        if (last_state == m->state_id[i]) {
            sceGuCallList(m->draw[NR_LEVELS * i + pf]);
        } else {
            nr_state_call(m->frag[NR_LEVELS * i + pf]);
        }
        last_state = m->state_id[i];
        if (csh_recording) {
            csh_part(m, i, m->draw[NR_LEVELS * i + pf], 0);
        }
        stat_tris += m->ptri[NR_LEVELS * i + pf];
        nr_level_draws[pf]++;
        nr_level_tris[pf] += m->ptri[NR_LEVELS * i + pf];
        if (pf && m->frag[NR_LEVELS * i + pf] != m->frag[NR_LEVELS * i + pf - 1]) {
            nr_level_own_parts[pf]++;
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
    if (nr_billboard_run_state_pending && stat_frames >= nr_billboard_run_state_frame) {
        nr_billboard_run_state = nr_billboard_run_state_pending;
        nr_billboard_run_state_pending = 0;
        glue_log("nr: billboard run-state mode %d active at frame %u\n", nr_billboard_run_state, stat_frames);
    }
    nr_budget_frame();
    NrMesh *m = nr_culled_mesh;
    if (!m) {
        return 0;
    }
    if (__builtin_expect(!nr_switches_loaded, 0)) {
        nr_load_switches();
    }
    int scope = glue_scope_profile && glue_scope_begin(SCOPE_NATIVE_DRAW);
    nr_culled_mesh = 0;
    /* nr_model_state set z, cull, blend on the GE */
    if (nr_state_native) {
        if (proj_dirty | vp_dirty) {
            apply_view_slow();
        }
    } else {
        apply_state(); /* blend, z, cull the caller set (GX calls) */
    }
    if (nr_dump_tris_step && stat_frames > nr_dump_tris_frame) {
        nr_dump_tris_frame += nr_dump_tris_step;
    }
    u32 idp = nr_dump_tris_frame && stat_frames == nr_dump_tris_frame ? nr_draw_id_begin() : 0;
    glue_gx_view_model(v, pm);
    static u32 osd_cam_epoch;
    if (!gx_view_epoch_mode || osd_cam_epoch != camera_epoch) {
        memcpy(osd_camera, v, sizeof osd_camera);
        osd_cam_epoch = camera_epoch;
    }
    GXLoadPosMtxImm(mv, 0);
    GXSetCurrentMtx(0);
    int bb_ok = !pal && m->bb && projection_type == 0 && !m->dyn;
    int bb_far = bb_ok && nr_billboard_is_far(m, mv, nr_culled_depth);
    if (bb_far && nr_billboard_density_drop_instance(m, pm)) {
        nr_billboard_density_drop++;
        nr_instances++;
        if (scope) {
            glue_scope_end(SCOPE_NATIVE_DRAW);
        }
        return 1;
    }
    int bb_view = nr_billboard_best_view; /* flushing earlier draws overwrites the selected view */
    if (!(re4_r2off & 0x20000) && nr_state_native && model_state_blend == 0 && model_state_depth == 0 && bb_far &&
        stat_frames >= nr_billboard_fast_frame && !nr_light_probe && !ge_probe_no_lights && !idp) {
        if (__builtin_expect(!m->vc, 0)) {
            nr_first_draw(m);
        }
        f32 s = scale * 0.25f;
        int vcol = NR_VCOL(m);
        u32 billboard_color = nr_billboard_color(m, vcol, color, s);
        nr_billboard_enqueue(m, m->bb, v, pm, mv, billboard_color,
                             vcol && ((m->col & 2) && re4_bake_l > 0.0f ? 1 : s >= 1.0f), bb_view);
        nr_billboard_tris_saved += m->billboard_tris;
        /* the triangle budget sees them in draw order */
        nr_instances++;
        stat_draws++;
        nr_frame_tris += 2;
        nr_frame_tri_total += 2;
        if (scope) {
            glue_scope_end(SCOPE_NATIVE_DRAW);
        }
        return 1;
    }
    /* not solid: the queued billboards first, then this draw's matrices again */
    if (nr_billboard_queue_count && !(nr_state_native && model_state_blend == 0 && model_state_depth == 0)) {
        nr_billboard_flush();
        glue_gx_view_model(v, pm);
        GXLoadPosMtxImm(mv, 0);
        GXSetCurrentMtx(0);
    }
    dl_matrices(m->frac);
    f32 k = power_of_two(-m->frac), depth = nr_culled_depth;
    int far = depth > dl_lod_dist && projection_type == 0;
    /* scale = the PS2's colour factor x 4 (calc_src_col: 128 = 1.0); it was the GameCube's, twice that */
    f32 s = scale * 0.25f;
    int dbl = s >= 1.0f;
    if (bb_far) {
        nr_billboard_best_view = bb_view;
    }
    int vcol;
    if (__builtin_expect(bb_far && stat_frames >= nr_billboard_fast_frame && !nr_light_probe && !ge_probe_no_lights,
                         0)) {
        if (__builtin_expect(!m->vc, 0)) {
            nr_first_draw(m);
        }
        vcol = NR_VCOL(m);
        /* The billboard uses its own colour and texture state. Invalidate
         * the mesh lighting shadow for the next geometry draw. */
        ge_light_count = -1;
        ge_diff_bad = 1;
        ge_ambient = 0x12345678u;
    } else {
        vcol = nr_setup_lighting(m, color, s, dbl, pal, depth);
    }
    u32 t0 = stat_tris;
    memset(nr_draw_level_parts, 0, sizeof nr_draw_level_parts);
    ge_mark_kind(pal ? 3 : 1);
    nr_billboard_near_draws += bb_ok && !bb_far;
    ge_clut_pre();
    nr_dxt_bound = m->dxt;
    if (bb_far) {
        nr_billboard_draw(m, m->bb, mv, vcol, color, s, dbl);
        nr_billboard_tris_saved += m->billboard_tris;
    } else if (pal) {
        nr_submit_skin(m, pal, far);
    } else {
        /* occlusion (occl.c): placed models, not effects */
        nr_occ_v = !m->dyn && projection_type == 0 ? v : 0;
        nr_occ_pm = pm;
        nr_backdrop = 0;
        /* the sea and the coast of Assignment Ada reach the horizon: the game's own long fog, not the one that ends at the
         * draw distance (it turned the sea into a flat light sheet; user, 2026-12-22) */
        int sea = 0;
        if (model_fog_on && !m->dyn && m->box.nv && fog_long_end > fog_long_start && backdrop_room()) {
            f32 lo[3], hi[3];
            for (int a = 0; a < 3; a++) {
                lo[a] = m->box.bmin[a] * k;
                hi[a] = m->box.bmax[a] * k;
            }
            sea = backdrop_box(mv, lo, hi) && !model_state_additive;
        }
        if (sea) {
            /* no haze: on the PS2 the sea is almost black and the far trees are black against the sky (user, 2026-12-23) */
            sceGuFog(1e7f, 2e7f, fog_color);
        }
        nr_long_fog = sea;
        int cr = nr_submit_rigid(m, mv, depth, k);
        nr_long_fog = 0;
        if (sea) {
            sceGuFog(model_fog_start, model_fog_end, fog_color);
        }
        nr_backdrop = 0;
        nr_occ_v = 0;
        if (cr > 0) { /* nr_billboard_best_view: the view nr_billboard_pick_view picked above */
            if (nr_color_material_on) {
                sceGuColorMaterial(0);
                nr_color_material_on = 0;
            }
            if (nr_state_native && model_state_blend == 0 && model_state_depth == 0 && !near_pass_drawing && !idp) {
                nr_billboard_enqueue(m, m->crown, v, pm, mv, nr_billboard_color(m, vcol, color, s), vcol && dbl,
                                     (int)nr_billboard_best_view);
            } else {
                nr_billboard_draw(m, m->crown, mv, vcol, color, s, dbl);
            }
            nr_billboard_draws--;
            nr_crown_draws++;
        }
    }
    if (nr_color_material_on) {
        sceGuColorMaterial(0);
        nr_color_material_on = 0;
    }
    sceGuDisable(GU_ALPHA_TEST);
    nr_forget();
    /* the GE's model matrix: dl_matrices must load its own again */
    matrix_epoch++;
    kick();
    nr_instances++;
    stat_draws++;
    nr_frame_tris += stat_tris - t0;
    nr_frame_tri_total += stat_tris - t0;
    osd_model_tri_count += stat_tris - t0;
    if (nr_dump_tris_frame && stat_frames == nr_dump_tris_frame) {
        nr_dump_tris_log(v, pm, m, idp, stat_tris - t0, pal != 0, bb_far, depth, k);
    }
    if (__builtin_expect(nr_popl, 0)) {
        nr_pop_note(v, pm, m->k2, depth);
    }
    if (scope) {
        glue_scope_end(SCOPE_NATIVE_DRAW);
    }
    return 1;
}
/* 1 = a character or a small rigid model (weapon) inside near_plane_min (gx.c near_pass_on); only characters ask for
 * the mode
 */
static int nr_near_model(const NrMesh *m, const f32 mv[3][4], int skin)
{
    /* the root's depth; the head and arms reach ~450 towards the camera */
    if (skin) {
        if (nr_culled_depth < -450.0f || fabsf(mv[0][3]) > 1000.0f) {
            return 0;
        }
        near_pass_wanted = 1;
        return 1;
    }
    if (nr_culled_depth >= near_plane_min) {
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
static void sun_shadow_record(NrMesh *m, const f32 pm[3][4], const f32 mv[3][4]); /* sun_shadows.inl */
int nr_draw(const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], const void *d, const void *tpl, const void *atpl,
            u32 color, int scale, const void *pal)
{
    NrMesh *m = nr_culled_mesh;
    f32 depth = nr_culled_depth;
    int twice = m && depth < near_plane_min + 450.0f && projection_type == 0 && nr_near_model(m, mv, pal || m->dyn) &&
                near_pass_on;
    near_scenery_hit = 0;
    if (!pal && m && model_state_blend == 0) {
        csh_model(m, pm, mv);
    }
    int r = nr_draw_run(v, pm, mv, d, tpl, atpl, color, scale, pal);
    csh_model_end();
    if (near_scenery_hit && m && !pal) {
        near_pass_wanted = 1;
        twice = near_pass_on;
    }
    if (!pal && model_state_blend == 0) {
        sun_shadow_record(m, pm, mv);
    }
    if (__builtin_expect(twice, 0)) {
        nr_cull_put(m, depth);
        near_pass_drawing = proj_dirty = 1;
        stat_near_draws++;
        nr_draw_run(v, pm, mv, d, tpl, atpl, color, scale, pal);
        near_pass_drawing = 0;
        proj_dirty = 1;
    }
    return r;
}

/* Far scenery (2026-12-22). Most of the CPU cost of a distant model is per instance (lights, state, part boxes), not
 * triangles: the r101 look view had 65 of 99 scenery models wholly past 20 m. A static model with baked colours, opaque,
 * wholly between the far switch and the draw distance and inside the guard band needs none of that: its matrix and one call
 * of its far list (nr_packet_build). Same lists as nr_submit_rigid would draw, in the game's order (coplanar ground and the
 * edges of alpha-tested parts depend on it). nofar.txt: off.
 * nr_far_level, pass A (trans.cpp ModelBatchAdd): 0 = not such a model (normal path), -1 = not visible, else the level for
 * nr_draw_far in pass D. */
int nr_far_level(const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], void *mesh)
{
    NrMesh *m = mesh;
    if (nr_far_off || !(m->col & 2) || m->skin || m->dyn || m->crown || m->bb || !m->box.nv || m->np > 128 ||
        projection_type != 0 || nr_nostatic || nr_light_probe || ge_probe_mode || (gx_dbg & (0x400 | 0x40000)) ||
        nr_dumping() || !nr_switches_loaded) {
        return 0;
    }
    f32 k = power_of_two(-m->frac), lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
        lo[a] = m->box.bmin[a] * k;
        hi[a] = m->box.bmax[a] * k;
    }
    nr_backdrop = backdrop_box(mv, lo, hi);
    if (nr_backdrop) { /* with its own fog: the normal path (nr_draw) */
        nr_backdrop = 0;
        return 0;
    }
    int level = nr_far_box(mv, lo, hi);
    nr_backdrop = 0;
    if (level <= 0) {
        nr_far_culled += level < 0;
        return level;
    }
    if (re4_occl_scenery_hidden(v, pm, lo, hi)) {
        nr_far_culled++;
        return -1;
    }
    if (!m->vc) {
        nr_first_draw(m);
    }
    return nr_packet_build(m, level) ? level : 0;
}
void nr_draw_far(const f32 v[3][4], const f32 pm[3][4], const f32 mv[3][4], void *mesh, u32 color, int cull, int level)
{
    static const u32 *run_end; /* the GE list right after the last model here: its state still stands */
    static int run_cull, run_vertex_color;
    NrMesh *m = mesh;
    frame_begin();
    imm_leave();
    if (gu_list->current != run_end || run_cull != cull || (color & 0xFFFFFFu) != 0xFFFFFFu) {
        if (nr_billboard_queue_count) {
            nr_billboard_flush();
        }
        glue_gx_view_model(v, pm);
        GXLoadPosMtxImm(mv, 0);
        GXSetCurrentMtx(0);
        nr_model_state(0, cull, -1);
        nr_model_blend(0);
        if (proj_dirty | vp_dirty) {
            apply_view_slow();
        }
        dl_matrices(m->frac); /* the view matrix */
        ge_light_count = -1;
        ge_lighting_on = -1;
        ge_ambient = 0x12345678u;
        ge_diff_bad = 1;
        nr_baked_lighting(color);
        run_vertex_color = nr_color_material_on;
    } else if (run_vertex_color) {
        /* the model before turned the colour material off after its list: without it this one drew without its baked colours
         * (bright, bluish houses that flickered in rooms whose cut has a smaller colour factor than the baked one) */
        sceGuColorMaterial(GU_AMBIENT);
        nr_color_material_on = 1;
    }
    ge_clut_pre();
    nr_dxt_bound = 0;
    ScePspFMatrix4 g;
    dl_model_matrix(&g, ge_view_id ? mv : pm, power_of_two(15 - m->frac));
    ge_matrix43(0x3A, GU_MODEL, &g);
    m->packet_seen = geometry_stamp(level);
    sceGuCallList(m->packet[level].list);
    ge_tex_dxt = m->dxt;
    if (csh_model(m, pm, mv)) {
        for (u32 i = 0; i < m->np; i++) {
            if (m->ent[i]) {
                csh_part(m, i, m->draw[NR_LEVELS * i + level], 0);
            }
        }
        csh_model_end();
    }
    if (nr_color_material_on) {
        sceGuColorMaterial(0);
        nr_color_material_on = 0;
    }
    sceGuDisable(GU_ALPHA_TEST);
    nr_forget();
    model_shadow_valid = 0;
    matrix_epoch++;
    nr_model_done();
    kick();
    run_end = (color & 0xFFFFFFu) == 0xFFFFFFu ? gu_list->current : 0;
    run_cull = cull;
    u32 tris = m->packet[level].tris;
    nr_level_draws[level] += m->packet[level].parts;
    nr_level_tris[level] += tris;
    nr_level_own_parts[level] += m->packet[level].own;
    stat_tris += tris;
    nr_frame_tris += tris;
    nr_frame_tri_total += tris;
    osd_model_tri_count += tris;
    nr_instances++;
    nr_far_models++;
    stat_draws++;
    sun_shadow_record(m, pm, mv);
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
} nr_shadow_queue[NR_SHQ];
