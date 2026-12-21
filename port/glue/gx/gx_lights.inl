/* gx_lights.inl: GX light objects and the native lights of a model. Part of gx.c. */
/* ------------------------------------------------------------------ lights
 * The game's GXLightObj (0x40 bytes) is filled through these calls and loaded into slots with GXLoadLightObjImm. The
 * fields sit where the GameCube SDK puts them: colour +0x0C, angle attenuation a0..a2 +0x10, distance attenuation
 * k0..k2 +0x1C, position +0x28 (camera space), direction +0x34. dl_draw picks the 4 strongest of a draw's slots for the
 * GE (ge_lights, RE4 Lite: GE lighting with 4 lights); material() keeps the old colour-only estimate for the draws the
 * GE does not light (immediate draws, gxdbg 0x20). */
#define LO_COL 0x0C
#define LO_A 0x10
#define LO_K 0x1C
#define LO_POS 0x28
#define LO_DIR 0x34
static inline f32 *light_obj_float(void *l, int o) { return (f32 *)((u8 *)l + o); }
void GXInitLightAttn(void *l, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2)
{
    GX_ENTER();
    f32 *a = light_obj_float(l, LO_A), *k = light_obj_float(l, LO_K);
    a[0] = a0;
    a[1] = a1;
    a[2] = a2;
    k[0] = k0;
    k[1] = k1;
    k[2] = k2;
}
void GXInitLightAttnK(void *l, f32 k0, f32 k1, f32 k2)
{
    GX_ENTER();
    f32 *k = light_obj_float(l, LO_K);
    k[0] = k0;
    k[1] = k1;
    k[2] = k2;
}
void GXInitLightSpot(void *l, f32 c, int f) /* the SDK's spot functions as a0..a2 */
{
    GX_ENTER();
    f32 *a = light_obj_float(l, LO_A);
    if (c <= 0.0f || c > 90.0f) {
        f = 0;
    }
    f32 cr = cosf(c * 3.14159265f / 180.0f), d = (1.0f - cr) * (1.0f - cr);
    switch (f) {
    case 1:
        a[0] = -1000.0f * cr;
        a[1] = 1000.0f;
        a[2] = 0;
        break;
    case 2:
        a[0] = -cr / (1.0f - cr);
        a[1] = 1.0f / (1.0f - cr);
        a[2] = 0;
        break;
    case 3:
        a[0] = 0;
        a[1] = -cr / (1.0f - cr);
        a[2] = 1.0f / (1.0f - cr);
        break;
    case 4:
        a[0] = cr * (cr - 2.0f) / d;
        a[1] = 2.0f / d;
        a[2] = -1.0f / d;
        break;
    case 5:
        a[0] = -4.0f * cr / d;
        a[1] = 4.0f * (1.0f + cr) / d;
        a[2] = -4.0f / d;
        break;
    case 6:
        a[0] = 1.0f - 2.0f * cr * cr / d;
        a[1] = 4.0f * cr / d;
        a[2] = -2.0f / d;
        break;
    default:
        a[0] = 1.0f;
        a[1] = 0;
        a[2] = 0;
        break;
    }
}
/* reference distance r, brightness b there */
void GXInitLightDistAttn(void *l, f32 r, f32 b, int f)
{
    GX_ENTER();
    f32 *k = light_obj_float(l, LO_K);
    if (r < 0.0f || b <= 0.0f || b >= 1.0f) {
        f = 0;
    }
    switch (f) {
    case 1:
        k[0] = 1.0f;
        k[1] = (1.0f - b) / (b * r);
        k[2] = 0;
        break;
    case 2:
        k[0] = 1.0f;
        k[1] = 0.5f * (1.0f - b) / (b * r);
        k[2] = 0.5f * (1.0f - b) / (b * r * r);
        break;
    case 3:
        k[0] = 1.0f;
        k[1] = 0;
        k[2] = (1.0f - b) / (b * r * r);
        break;
    default:
        k[0] = 1.0f;
        k[1] = 0;
        k[2] = 0;
        break;
    }
}
void GXInitLightPos(void *l, f32 x, f32 y, f32 z)
{
    GX_ENTER();
    f32 *p = light_obj_float(l, LO_POS);
    p[0] = x;
    p[1] = y;
    p[2] = z;
}
void GXInitLightDir(void *l, f32 x, f32 y, f32 z)
{
    GX_ENTER();
    f32 *p = light_obj_float(l, LO_DIR);
    p[0] = x;
    p[1] = y;
    p[2] = z;
}
void GXInitLightColor(void *l, GXColor c)
{
    GX_ENTER();
    if (l) {
        *(GXColor *)((u8 *)l + LO_COL) = c;
    }
}
static GXColor light_col[8];
static u8 light_obj[8][0x40]; /* the objects as loaded into the slots */
/* game/trans_lit.cpp NatLight */
typedef struct {
    f32 pos[3], dir[3], a[3], k[3];
    u8 r, g, b, pad;
} NatLight;
static NatLight native_lights[8];
static f32 native_light_view[3][4];
NatLight *glue_nat_lights(void) { return native_lights; }
static int native_lights_on; /* the lights came from glue_lights_native (world space) */
/* dl_draw's light selection, valid until a slot is loaded again */
static int selected_light_count = -1;
void GXLoadLightObjImm(void *l, u32 id)
{
    GX_ENTER();
    selected_light_count = -1;
    for (int n = 0; n < 8; n++) {
        if (id & (1u << n)) {
            set_material_color(&light_col[n], *(const GXColor *)((const u8 *)l + LO_COL));
            memcpy(light_obj[n], l, 0x40);
        }
    }
    native_lights_on = 0;
}
/* GXSetChanCtrl without the call overhead (channel 0..3) */
static void chan_set(int k, u8 en, int amb, int mat, u32 mask, int diff, int attn)
{
    if (k == 0 && (channel_material_source[0] != (u8)mat || channel_lighting_on[0] != en ||
                   channel_ambient_source[0] != (u8)amb || channel_light_mask[0] != (u8)mask ||
                   channel_diffuse_fn[0] != (u8)diff || channel_attenuation_fn[0] != (u8)attn)) {
        material_generation++;
    }
    channel_material_source[k] = (u8)mat;
    channel_lighting_on[k] = en;
    channel_ambient_source[k] = (u8)amb;
    channel_light_mask[k] = (u8)mask;
    channel_diffuse_fn[k] = (u8)diff;
    channel_attenuation_fn[k] = (u8)attn;
}
/* Native model lights: game/trans_lit.cpp LightSetModel hands its lights in world space with the
 * attenuation the GX light objects would get, plus the channel setup, in one call instead of ~12 GX calls a model.
 * lights_select reads them (no view round trip: world space as is when the view is split, else through the camera v).
 * Any GXLoadLightObjImm goes back to the GX slots. gxdbg 0x80000000: the game's GX path (A/B). */
int glue_nat_light(void) { return !(gx_dbg & 0x80000000u); }
/* Warmer model lights (big boss, 2026-12-21): the game's light colours x these (256 = x1), red up, blue down.
 * lwarm.txt "R G B" in the game folder overrides them (read once); "256 256 256" = off. */
static int lwarm[3] = {276, 256, 226}, lwarm_loaded;
static void lwarm_file(void)
{
    char p[160], c[32];
    snprintf(p, sizeof p, "%slwarm.txt", glue_root);
    SceUID f = sceIoOpen(p, PSP_O_RDONLY, 0);
    if (f >= 0) {
        int n = sceIoRead(f, c, sizeof c - 1);
        sceIoClose(f);
        c[n > 0 ? n : 0] = 0;
        int r, g, b;
        if (sscanf(c, "%d %d %d", &r, &g, &b) == 3) {
            lwarm[0] = r, lwarm[1] = g, lwarm[2] = b;
        }
    }
    lwarm_loaded = 1;
}
static inline u8 lwarm_ch(u8 v, int k)
{
    int x = (v * lwarm[k]) >> 8;
    return (u8)(x > 255 ? 255 : x);
}
void glue_lights_native(const NatLight *l, u32 mask, const f32 v[3][4], GXColor amb, GXColor mat, int selflit)
{
    if (__builtin_expect(!lwarm_loaded, 0)) {
        lwarm_file();
    }
    selected_light_count = -1;
    native_lights_on = 1;
    /* trans_lit.cpp writes native_lights in place (glue_nat_lights) */
    if (l != native_lights) {
        memcpy(native_lights, l, sizeof native_lights);
    }
    memcpy(native_light_view, v, sizeof native_light_view);
    for (int n = 0; n < 8; n++) {
        if (mask & (1u << n)) {
            GXColor c = {lwarm_ch(l[n].r, 0), lwarm_ch(l[n].g, 1), lwarm_ch(l[n].b, 2), 0x80};
            set_material_color(&light_col[n], c);
        }
    }
    chan_set(0, 1, selflit, 0, mask, 2, 1);
    chan_set(2, 0, selflit, selflit, 0, 2, 2);
    if (!selflit) {
        set_material_color(&ambient_colors[0], amb);
    }
    set_material_color(&material_colors[0], mat);
}
