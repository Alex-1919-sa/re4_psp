/* model_culling.inl: which model parts are in view: boxes against the view volume, clipping decision. Part of gx.c. */
/* frustum + distance test of a static part's box (view space through the GX position matrix, the GX projection):
 * 1 = all eight corners outside one plane. The GE clips only at the near plane and drops a triangle with a vertex
 * outside its 4096-pixel window, so parts out of view are not sent at all. */
f32 glue_dl_far = 60000.0f;
f32 glue_scenery_far;      /* sceneryfar.txt: render-only kindid 2 cap; zero disables */
#define dl_far glue_dl_far /* draw distance (game units, view depth) */
f32 glue_dl_far_prop = 45000.0f;
/* RE4 Lite: shorter for parts under 12000 units (trees, rocks, props) */
#define dl_far_prop glue_dl_far_prop
static f32 dl_lod2_dist = 20000.0f;            /* past this view depth rigid parts draw their far2 stream */
/* was 14000 (60 fps goal: fewer triangles) */ /* RE4 Lite: past this view depth (nearest box corner) big static parts
                                                  use idx_lod */
static f32 dl_lod_dist = 8000.0f;
/* Assignment Ada (r405, r406, r40a): the type-4 fog, as one line, ends at 57..86 m; the game's own ends at 204..412 m. The
 * sky dome (336 m), sea, horizon and mountains lay past that draw distance and were dropped: a flat grey sky. Scenery
 * over 180 m wide has no far limit there. */
static int nr_backdrop; /* the model being tested / drawn is such a backdrop */
/* m: the model's matrix. The box is in the model's own units and these models are placed 100 times larger: without the scale the
 * 672 m dome counted as 6.7 m, was no backdrop, and its tiles whose nearest corner lay past the draw distance were
 * missing: the holes in the sky (user, 2026-12-23) */
static int backdrop_box(const f32 m[3][4], const f32 lo[3], const f32 hi[3])
{
    if (projection_type != 0 || !backdrop_room()) {
        return 0;
    }
    for (int a = 0; a < 3; a += 2) {
        f32 w = hi[a] - lo[a];
        if (w * w * (m[0][a] * m[0][a] + m[1][a] * m[1][a] + m[2][a] * m[2][a]) > 180000.0f * 180000.0f) {
            return 1;
        }
    }
    return 0;
}
static int nr_long_fog; /* the model being drawn has the game's own long fog (mesh_draw.inl: sea) */
/* 1: what lies past fog_ge_end has the fog's colour, so it need not be drawn. Not a sky with its own thin haze and not a
 * backdrop with the long fog: their cells past that distance were dropped, and holes came and went in the sky as the
 * camera turned (user, 2026-12-23: r405, r404) */
static int fog_hides(void)
{
    return fog_ramp_on() && projection_type == 0 && !nr_long_fog &&
           !(model_state_depth == 3 && (!sky_in_solid_fog() || backdrop_room()));
}
static inline f32 far_limit(void) { return nr_backdrop ? 1e9f : fminf(dl_far, dl_far_prop); }
static int box_test(const f32 lo[3], const f32 hi[3], int small, f32 *depth);
/* Support-point AABB test: transform the four side planes once per model,
 * instead of transforming eight corners for every part. Depth remains the
 * nearest corner, so LOD selection retains its original conservative meaning. */
static int box_test_old(const f32 lo[3], const f32 hi[3], int small, f32 *depth)
{
    const f32(*m)[4] = position_matrices[current_position_matrix];
    f32 zmax = m[2][3], zmin = m[2][3];
    for (int k = 0; k < 3; k++) {
        zmax += m[2][k] * (m[2][k] >= 0 ? hi[k] : lo[k]);
        zmin += m[2][k] * (m[2][k] >= 0 ? lo[k] : hi[k]);
    }
    *depth = -zmax;
    if (projection_type != 0 || (gx_dbg & 0x400)) {
        return 0;
    }
    if (zmin > -1.0f + 0.01f || -zmax > (small ? dl_far_prop : dl_far) + 0.01f) {
        return 1;
    }
    for (int p = 0; p < 4; p++) {
        int axis = p / 2;
        f32 sign = (p & 1) ? -1.0f : 1.0f;
        f32 a = sign * proj[axis][axis], b = sign * proj[axis][2] - 1.0f, pl[4];
        for (int k = 0; k < 4; k++) {
            pl[k] = a * m[axis][k] + b * m[2][k];
        }
        f32 d = pl[3], mag = fabsf(d);
        for (int k = 0; k < 3; k++) {
            f32 v = pl[k] * (pl[k] >= 0 ? hi[k] : lo[k]);
            d += v;
            mag += fabsf(v);
        }
        if (d < -(0.01f + mag * 0.000001f)) {
            return 1;
        }
    }
    return 0;
}
/* box_test with a plane mask (step 2 of the CPU plan): bits 0-3 the side planes, 4 the near plane, 5 the far
 * distance. box_need_mask tests a model's whole box once; a plane its box is wholly inside cannot cull any of its
 * parts, so the part loop (nr_submit_rigid) tests only the planes the model box straddles. Mask 0 = depth only. */
static f32 view_planes[4][4], view_planes_abs[4][3];
static inline void box_planes(const f32 (*m)[4])
{
    static u32 epoch;
    static int slot = -1;
    if (epoch == box_test_epoch && slot == current_position_matrix) {
        return;
    }
    epoch = box_test_epoch;
    slot = current_position_matrix;
    for (int p = 0; p < 4; p++) {
        int axis = p / 2;
        f32 sign = (p & 1) ? -1.0f : 1.0f;
        f32 a = sign * proj[axis][axis], b = sign * proj[axis][2] - 1.0f;
        for (int k = 0; k < 4; k++) {
            view_planes[p][k] = a * m[axis][k] + b * m[2][k];
        }
        for (int k = 0; k < 3; k++) {
            view_planes_abs[p][k] = fabsf(view_planes[p][k]);
        }
    }
}
static inline __attribute__((always_inline)) int box_test_mask(const f32 lo[3], const f32 hi[3], int small, f32 *depth,
                                                               u32 mask)
{
    /* A/B: the support-point test */
    if (__builtin_expect(re4_r2off & 0x10000, 0)) {
        return box_test_old(lo, hi, small, depth);
    }
    const f32(*m)[4] = position_matrices[current_position_matrix];
    /* centre / half-extent form, straight line (the support-point selects compiled to FPU<->GPR moves, device
     * cpusamp: box_test 0.6 ms a frame); the same tests up to rounding at the plane, the same 0.01 tolerance */
    f32 c0 = (lo[0] + hi[0]) * 0.5f, c1 = (lo[1] + hi[1]) * 0.5f, c2 = (lo[2] + hi[2]) * 0.5f;
    f32 e0 = (hi[0] - lo[0]) * 0.5f, e1 = (hi[1] - lo[1]) * 0.5f, e2 = (hi[2] - lo[2]) * 0.5f;
    f32 zc = m[2][0] * c0 + m[2][1] * c1 + m[2][2] * c2 + m[2][3];
    f32 zr = fabsf(m[2][0]) * e0 + fabsf(m[2][1]) * e1 + fabsf(m[2][2]) * e2;
    f32 zmax = zc + zr, zmin = zc - zr;
    *depth = -zmax;
    if (!mask || projection_type != 0 || (gx_dbg & 0x400)) {
        return 0;
    }
    if ((mask & 16) && zmin > -1.0f + 0.01f) {
        return 1;
    }
    if ((mask & 32) && -zmax > (small ? dl_far_prop : dl_far) + 0.01f) {
        return 1;
    }
    if (!(mask & 15)) {
        return 0;
    }
    box_planes(m);
    for (int p = 0; p < 4; p++) {
        if (!(mask & (1u << p))) {
            continue;
        }
        f32 d = view_planes[p][0] * c0 + view_planes[p][1] * c1 + view_planes[p][2] * c2 + view_planes[p][3];
        f32 r = view_planes_abs[p][0] * e0 + view_planes_abs[p][1] * e1 + view_planes_abs[p][2] * e2;
        if (d + r < -0.01f - (fabsf(d) + r) * 0.000001f) {
            return 1;
        }
    }
    return 0;
}
static int box_test(const f32 lo[3], const f32 hi[3], int small, f32 *depth)
{
    return box_test_mask(lo, hi, small, depth, 63);
}
/* the tests a part inside the box lo..hi still needs (box_test_mask's mask): a plane the whole box is inside (with
 * margin) is dropped */
static u32 box_need_mask(const f32 lo[3], const f32 hi[3])
{
    if (projection_type != 0 || (gx_dbg & 0x400) || (re4_r2off & 0x10000)) {
        return 63;
    }
    const f32(*m)[4] = position_matrices[current_position_matrix];
    f32 c0 = (lo[0] + hi[0]) * 0.5f, c1 = (lo[1] + hi[1]) * 0.5f, c2 = (lo[2] + hi[2]) * 0.5f;
    f32 e0 = (hi[0] - lo[0]) * 0.5f, e1 = (hi[1] - lo[1]) * 0.5f, e2 = (hi[2] - lo[2]) * 0.5f;
    f32 zc = m[2][0] * c0 + m[2][1] * c1 + m[2][2] * c2 + m[2][3];
    f32 zr = fabsf(m[2][0]) * e0 + fabsf(m[2][1]) * e1 + fabsf(m[2][2]) * e2;
    u32 need = 0;
    if (zc + zr > -1.0f) {
        need |= 16; /* a part could reach past the near plane */
    }
    if (-(zc - zr) > far_limit()) {
        need |= 32; /* a part could lie past the draw distance */
    }
    box_planes(m);
    for (int p = 0; p < 4; p++) {
        f32 d = view_planes[p][0] * c0 + view_planes[p][1] * c1 + view_planes[p][2] * c2 + view_planes[p][3];
        f32 r = view_planes_abs[p][0] * e0 + view_planes_abs[p][1] * e1 + view_planes_abs[p][2] * e2;
        if (d - r < (fabsf(d) + r) * 0.0001f + 1.0f) {
            need |= 1u << p; /* not wholly inside with margin */
        }
    }
    return need;
}

static inline int clip_on(void);
static inline int clip_on_box(const GeometryEntry *e);
static inline int clip_near_ok(void);

/* Guard-band clip (RE4 Lite, r101 ground holes). The GE clips only at the near plane and drops a whole triangle whose
 * vertex lands outside its 4096-pixel window, so a big ground triangle under or beside the camera vanishes (flat fog
 * grey showing through). Offline splitting (gemodel.py SPLIT) fixes the small triangles; a part that would grow over 3x
 * stays whole, and the triangles of such parts with an edge over CLIP_EDGE (view units: 4.7 x the 400 near plane of
 * gameplay frames; shorter edges cannot be dropped) are listed once per part (part_big). Every frame those few are
 * tested against the pyramid |ndc x| <= 0.9 x window, |ndc y| <= 0.9 x window; one with a vertex outside is clipped
 * against its four side planes (homogeneous, so triangles behind the camera go too) and drawn from a pool vertex list.
 * A triangle inside the pyramid stays inside after the GE's own near clip (convex). Only gameplay frames (near plane
 * 400) clip. gxdbg 0x40000 turns it off. */
#define CLIP_EDGE 1800.0f
#define CLIP_MAXNEW 8192
#define CLIP_GRP4 16 /* coarse group: 4 groups */
/* long triangles per group sphere (spatially sorted, part_big) */
#define CLIP_GRP 4
/* the guard band only matters when an edge of CLIP_EDGE view units can cover more than the GE's 4096-pixel window
 * (+-2048: 1808 px of the edge's length leaves room for its position): CLIP_EDGE x fx / near, fx = proj[0][0] x 240
 * half-screen pixels. A normal view stays below (the offline split at SPLIT = CLIP_EDGE already keeps the edges short);
 * aim zoom / the scope go above. */
static inline int clip_near_ok(void)
{
    f32 zn = proj[2][3] / (proj[2][2] - 1.0f);
    if (zn < near_plane_min) {
        zn = near_plane_min;
    }
    return CLIP_EDGE * proj[0][0] * 240.0f / zn > 1808.0f;
}
static inline int clip_on(void)
{
    return !(gx_dbg & 0x40000) && projection_type == 0 && (letterbox_now || letterbox_prev);
}
/* the clipper for this part: always for a part the offline split left whole (flag 0x20), else only when an edge can
 * reach the window */
static inline int clip_on_box(const GeometryEntry *e) { return clip_on() && ((e->h->flags & 0x20) || clip_near_ok()); }

/* GE lighting (RE4 Lite: the 4 strongest game lights per draw). The GE lights in "world" space, which here is the GX
 * camera space (GU_VIEW is the identity, GU_MODEL the GX position matrix), the space the game's light positions are in.
 * GX light = colour x a0 x spot(a1, a2) / (k0 + k1 d + k2 d^2) x N.L; the GE has no brightness factor, so a0 is folded
 * into the attenuation constants. gxdbg 0x20 goes back to the colour-only estimate. */
/* ex: its share of the ambient when it is not one of the four (colour x falloff at the part x 0.5 for the average N.L)
 */   /* att: the distance attenuation at the part's centre (0..1), for the one-colour estimate of rigid parts */
typedef struct {
    f32 pos[3], dir[3], c, l, q, cut;
    u32 col;
    u8 spot, slot;
    f32 att, ex[3];
} GeLight;
