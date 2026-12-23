/* gx_texture_objects.inl: GX texture and palette objects. Part of gx.c. */
void GXInitTexObj(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip)
{
    GX_ENTER();
    TexObj *t = obj;
    memset(obj, 0, 0x20);
    /* levels wanted: GXInitTexObjLOD's max_lod narrows it */
    t->lv = mip ? 8 : 1;
    t->img = image;
    t->w = w;
    t->h = h;
    t->fmt = (u8)fmt;
    t->ws = (u8)ws;
    t->wt = (u8)wt;
}
/* no GX_ENTER: the object only, no GX state (id_sys.cpp, for each HUD quad: the open batch stays) */
void GXInitTexObjWrapMode(void *obj, int ws, int wt)
{
    ((TexObj *)obj)->ws = (u8)ws;
    ((TexObj *)obj)->wt = (u8)wt;
}
void GXInitTexObjCI(void *obj, void *image, u16 w, u16 h, int fmt, int ws, int wt, u8 mip, u32 tlut)
{
    GX_ENTER();
    GXInitTexObj(obj, image, w, h, fmt, ws, wt, mip);
    TexObj *t = obj;
    t->ci = 1;
    t->tlut = tlut;
}
void GXInitTexObjLOD(void *o, int a, int b, f32 c, f32 d, f32 e, u8 f, u8 g, int h)
{
    GX_ENTER();
    TexObj *t = o;
    (void)c;
    (void)f;
    (void)g;
    (void)h;
    /* the header's stamped filter / bias words (texPalette.c, texture.cpp) */
    if ((u32)a == TEX_STAMP) {
        union {
            f32 f;
            u32 u;
        } x = {e};
        t->key = (u32)b;
        t->desc = x.u;
    }
    if (t->lv > 1) {
        int n = (int)d + 1;
        t->lv = n < 1 ? 1 : n > 8 ? 8 : n;
    }
}
/* the GameCube returns the physical address and its callers (Espgen42/45 noise) add 0x80000000 for the cached mirror:
 * return img - 0x80000000 so that sum is img again. Returning img made it 0x8A..., a kernel address: an address-load
 * exception on the PSP (the ROOM 102 "hang"; PPSSPP does not enforce user/kernel). */
void *GXGetTexObjData(void *obj)
{
    GX_ENTER();
    return (void *)((u32)((TexObj *)obj)->img - 0x80000000u);
}
void GXInitTlutObj(void *obj, void *lut, int fmt, u16 n)
{
    GX_ENTER();
    TlutObj *t = obj;
    memset(obj, 0, 12);
    t->lut = lut;
    t->fmt = (u8)fmt;
    t->n = n;
}
void GXLoadTlut(void *obj, u32 name)
{
    GX_ENTER();
    if (name < 32) {
        tluts[name] = *(TlutObj *)obj;
    }
}
void GXLoadTexObj(void *obj, int id)
{
    GX_ENTER();
    if (id >= 0 && id < 8) {
        bound_textures[id] = *(TexObj *)obj;
        bound_texture_valid[id] = 1;
    }
}

static inline u32 rgba(u32 r, u32 g, u32 b, u32 a) { return a << 24 | b << 16 | g << 8 | r; }

/* Fixed-point mesh exponents fit in the normal float range. */
static inline f32 power_of_two(int exponent)
{
    union {
        u32 bits;
        f32 value;
    } scale;
    scale.bits = (u32)(127 + exponent) << 23;
    return scale.value;
}
static inline u16 read_be16(const u8 *p) { return (u16)(p[0] << 8 | p[1]); }

static int pow2(int v)
{
    int p = 8;
    while (p < v) {
        p <<= 1;
    }
    return p;
}
