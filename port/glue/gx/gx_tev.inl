/* gx_tev.inl: GX colour channels, texture coordinates and TEV stages, kept for the immediate path. Part of gx.c. */
/* ------------------------------------------------------------------ channels, TEV */
void GXSetNumChans(u8 n)
{
    GX_ENTER();
    channel_count = n;
}
/* channels: COLOR0 0, COLOR1 1, ALPHA0 2, ALPHA1 3, COLOR0A0 4, COLOR1A1 5 */
void GXSetChanMatColor(int ch, GXColor c)
{
    GX_ENTER();
    GXColor *m = &material_colors[ch == 1 || ch == 3 || ch == 5];
    GXColor o = *m;
    if (ch == 2 || ch == 3) {
        m->a = c.a;
    } else if (ch == 0 || ch == 1) {
        m->r = c.r;
        m->g = c.g;
        m->b = c.b;
    } else {
        *m = c;
    }
    if (m->r != o.r || m->g != o.g || m->b != o.b || m->a != o.a) {
        material_generation++;
    }
}
void GXSetChanAmbColor(int ch, GXColor c)
{
    GX_ENTER();
    if (ch == 4 || ch == 0) {
        set_material_color(&ambient_colors[0], c);
    }
    if (ch == 5 || ch == 1) {
        set_material_color(&ambient_colors[1], c);
    }
}
void GXSetChanCtrl(int ch, u8 en, int amb, int mat, u32 mask, int diff, int attn)
{
    GX_ENTER();
    int k = ch == 4 ? 0 : ch == 5 ? 1 : ch;
    if (k == 0 && (channel_material_source[0] != (u8)mat || channel_lighting_on[0] != en ||
                   channel_ambient_source[0] != (u8)amb || channel_light_mask[0] != (u8)mask ||
                   channel_diffuse_fn[0] != (u8)diff || channel_attenuation_fn[0] != (u8)attn)) {
        material_generation++;
    }
    if (k >= 0 && k < 4) {
        channel_material_source[k] = (u8)mat;
        channel_lighting_on[k] = en;
        channel_ambient_source[k] = (u8)amb;
        channel_light_mask[k] = (u8)mask;
        channel_diffuse_fn[k] = (u8)diff;
        channel_attenuation_fn[k] = (u8)attn;
    }
    if (ch == 4) {
        channel_material_source[2] = (u8)mat;
        channel_lighting_on[2] = en;
        channel_ambient_source[2] = (u8)amb;
        channel_light_mask[2] = (u8)mask;
        channel_diffuse_fn[2] = (u8)diff;
        channel_attenuation_fn[2] = (u8)attn;
    }
    if (ch == 5) {
        channel_material_source[3] = (u8)mat;
        channel_lighting_on[3] = en;
        channel_ambient_source[3] = (u8)amb;
        channel_light_mask[3] = (u8)mask;
        channel_diffuse_fn[3] = (u8)diff;
        channel_attenuation_fn[3] = (u8)attn;
    }
}
void GXSetNumTexGens(u8 n)
{
    GX_ENTER();
    tex_gen_count = n;
}
void GXSetTexCoordGen2(int dst, int func, int src, u32 mtx, u8 norm, u32 pt)
{
    GX_ENTER();
    (void)norm;
    (void)pt;
    if (dst >= 0 && dst < 8) {
        tex_gens[dst].func = (u8)func;
        tex_gens[dst].src = (u8)src;
        tex_gens[dst].mtx = (u8)mtx;
    }
}
void GXSetNumTevStages(u8 n)
{
    GX_ENTER();
    tev_stage_count = n ? n : 1;
}
void GXSetTevOrder(int s, int coord, int map, int chan)
{
    GX_ENTER();
    if (s >= 0 && s < 16) {
        tev_stages[s].coord = (u8)coord;
        tev_stages[s].map = (u8)map;
        tev_stages[s].chan = (u8)chan;
    }
}
void GXSetTevColorIn(int s, int a, int b, int c, int d)
{
    GX_ENTER();
    if (s >= 0 && s < 16) {
        tev_stages[s].ca = a;
        tev_stages[s].cb = b;
        tev_stages[s].cc = c;
        tev_stages[s].cd = d;
    }
}
void GXSetTevAlphaIn(int s, int a, int b, int c, int d)
{
    GX_ENTER();
    if (s >= 0 && s < 16) {
        tev_stages[s].aa = a;
        tev_stages[s].ab = b;
        tev_stages[s].ac = c;
        tev_stages[s].ad = d;
    }
}
void GXSetTevColorOp(int s, int op, int bias, int scale, u8 clamp, int out)
{
    GX_ENTER();
    (void)op;
    (void)clamp;
    (void)out;
    if (s >= 0 && s < 16) {
        tev_stages[s].cscale = (u8)scale;
        tev_stages[s].cbias = (u8)bias;
    }
}
void GXSetTevAlphaOp(int s, int op, int bias, int scale, u8 clamp, int out)
{
    GX_ENTER();
    (void)s;
    (void)op;
    (void)bias;
    (void)scale;
    (void)clamp;
    (void)out;
}
/* GXSetTevOp modes: MODULATE 0, DECAL 1, BLEND 2, REPLACE 3, PASSCLR 4 (stage 0 takes the raster colour, later CPREV)
 */
void GXSetTevOp(int s, int mode)
{
    int prev = s == 0 ? 10 : 0, preva = s == 0 ? 5 : 0;
    switch (mode) {
    case 0:
        GXSetTevColorIn(s, 15, 8, prev, 15);
        GXSetTevAlphaIn(s, 7, 4, preva, 7);
        break;
    case 1:
        GXSetTevColorIn(s, prev, 8, 9, 15);
        GXSetTevAlphaIn(s, 7, 7, 7, preva);
        break;
    case 2:
        GXSetTevColorIn(s, prev, 12, 8, 15);
        GXSetTevAlphaIn(s, 7, 4, preva, 7);
        break;
    case 3:
        GXSetTevColorIn(s, 15, 15, 15, 8);
        GXSetTevAlphaIn(s, 7, 7, 7, 4);
        break;
    default:
        GXSetTevColorIn(s, 15, 15, 15, prev);
        GXSetTevAlphaIn(s, 7, 7, 7, preva);
        break;
    }
}
void GXSetTevColor(int id, GXColor c)
{
    GX_ENTER();
    if (id >= 0 && id < 4) {
        tev_registers[id] = c;
    }
}
void GXSetTevKColor(int id, GXColor c)
{
    GX_ENTER();
    if (id >= 0 && id < 4) {
        tev_konst_colors[id] = c;
    }
}
void GXSetTevKColorSel(int s, int sel)
{
    GX_ENTER();
    if (s >= 0 && s < 16) {
        tev_stages[s].kcsel = sel;
    }
}
void GXSetTevKAlphaSel(int s, int sel)
{
    GX_ENTER();
    if (s >= 0 && s < 16) {
        tev_stages[s].kasel = sel;
    }
}
void GXSetTevSwapMode(int s, int r, int t)
{
    GX_ENTER();
    (void)s;
    (void)r;
    (void)t;
}
void GXSetTevSwapModeTable(int t, int r, int g, int b, int a)
{
    GX_ENTER();
    (void)t;
    (void)r;
    (void)g;
    (void)b;
    (void)a;
}
void GXSetTevDirect(int s)
{
    GX_ENTER();
    (void)s;
}
void GXSetNumIndStages(u8 n)
{
    GX_ENTER();
    (void)n;
}
void GXSetIndTexOrder(int s, int c, int m)
{
    GX_ENTER();
    (void)s;
    (void)c;
    (void)m;
}
void GXSetIndTexCoordScale(int s, int a, int b)
{
    GX_ENTER();
    (void)s;
    (void)a;
    (void)b;
}
void GXSetIndTexMtx(int id, const f32 o[2][3], s8 e)
{
    GX_ENTER();
    (void)id;
    (void)o;
    (void)e;
}
void GXSetTevIndWarp(int s, int i, u8 so, u8 rm, int m)
{
    GX_ENTER();
    (void)s;
    (void)i;
    (void)so;
    (void)rm;
    (void)m;
}
