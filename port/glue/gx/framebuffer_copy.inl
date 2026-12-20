/* framebuffer_copy.inl: GX frame buffer copies and the filters that need one. Part of gx.c. */
void GXSetDispCopySrc(u16 l, u16 t, u16 w, u16 h)
{
    GX_ENTER();
    (void)l;
    (void)t;
    if (w) {
        efb_width = w;
    }
    if (h) {
        efb_height = h;
    }
}
void GXSetDispCopyDst(u16 w, u16 h)
{
    GX_ENTER();
    (void)w;
    (void)h;
}
u32 GXSetDispCopyYScale(f32 y)
{
    GX_ENTER();
    return (u32)(efb_height * y);
}
void GXSetDispCopyGamma(int g)
{
    GX_ENTER();
    (void)g;
}
void GXSetCopyFilter(u8 aa, const u8 sp[12][2], u8 vf, const u8 vfil[7])
{
    GX_ENTER();
    (void)aa;
    (void)sp;
    (void)vf;
    (void)vfil;
}
void GXSetPixelFmt(int p, int z)
{
    GX_ENTER();
    (void)p;
    (void)z;
}
void GXSetDither(u8 d)
{
    GX_ENTER();
    (void)d;
}
void GXSetDstAlpha(u8 e, u8 a)
{
    GX_ENTER();
    (void)e;
    (void)a;
}
static u16 efb_copy_src[4], efb_copy_dst[3];
static u8 efb_copy_mip;
void GXSetTexCopySrc(u16 l, u16 t, u16 w, u16 h)
{
    GX_ENTER();
    efb_copy_src[0] = l;
    efb_copy_src[1] = t;
    efb_copy_src[2] = w;
    efb_copy_src[3] = h;
}
void GXSetTexCopyDst(u16 w, u16 h, int f, u8 m)
{
    GX_ENTER();
    efb_copy_dst[0] = w;
    efb_copy_dst[1] = h;
    efb_copy_dst[2] = (u16)f;
    efb_copy_mip = m;
}
/* EFB -> texture copies are not done: remember the destinations, so draws that sample one are skipped (they would
 * sample stale memory: the codec's video windows) */
static const void *copy_dst[8];
/* frame of the last copy to each destination: the buffer may be freed and reused by a texture later */
static u32 copy_frame[8];
static const void *efb_copy_owner; /* the destination whose copy the target holds */
static u32 efb_copy_frame = ~0u, efb_copies_made;
static void imm_batch_flush(void);
static int ge_mode_valid;
/* colour copies (formats 4/5/6: RGB565 / RGB5A3 / RGBA8) are drawn into the VRAM target: the draw buffer as a texture,
 * one sprite mapping the EFB source rectangle (through the frame's EFB -> screen mapping: the letterbox band or the
 * full frame) onto the target, outside the screen black. imm_bind then binds the target for the destination. Alpha
 * copies (A8: filter03's depth-of-field mask) need destination alpha, which the 5650 framebuffer does not have:
 * skipped. */
/* off (user). The menus' shimmer units only drew the unwarped copy back over itself, and the PSP crashed in the
 * map at the 79th copy (3 of 3 runs; none without copies). efbcopy.txt turns them on.
 * later: on for the codec only (glue_codec_copy): there the copy brightens and tints the portraits. The crash fits
 * the sceGuGetMemory stall bug (list_mem), called twice below. */
static int copy_make(const void *dst)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    if (!(efb_copies | glue_codec_copy) || !efb_copy_vram_offset || !frame_open ||
        (efb_copy_dst[2] != 4 && efb_copy_dst[2] != 5 && efb_copy_dst[2] != 6) || !efb_copy_src[2] ||
        !efb_copy_src[3]) {
        return 0;
    }
    imm_batch_flush(); /* the immediate draws before the copy are in it */
    int lb = (letterbox_now || letterbox_prev) && !(gx_dbg & 0x100000);
    f32 sx = (f32)SCR_W / efb_width, sy = lb ? (f32)SCR_H / (efb_height - 111) : (f32)SCR_H / efb_height,
        yo = lb ? 56.0f : 0.0f;
    f32 u0 = efb_copy_src[0] * sx, u1 = (efb_copy_src[0] + efb_copy_src[2]) * sx, v0 = (efb_copy_src[1] - yo) * sy,
        v1 = (efb_copy_src[1] + efb_copy_src[3] - yo) * sy;
    f32 x0 = 0, x1 = EFB_COPY_WIDTH, y0 = 0,
        y1 = EFB_COPY_HEIGHT; /* clip to the screen: the target outside it stays black */
    if (u0 < 0) {
        x0 = -u0 / (u1 - u0) * EFB_COPY_WIDTH;
        u0 = 0;
    }
    if (u1 > SCR_W) {
        x1 = EFB_COPY_WIDTH - (u1 - SCR_W) / (u1 - u0) * EFB_COPY_WIDTH;
        u1 = SCR_W;
    }
    if (v0 < 0) {
        y0 = -v0 / (v1 - v0) * EFB_COPY_HEIGHT;
        v0 = 0;
    }
    if (v1 > SCR_H) {
        y1 = EFB_COPY_HEIGHT - (v1 - SCR_H) / (v1 - v0) * EFB_COPY_HEIGHT;
        v1 = SCR_H;
    }
    SYNC_MARK("screen copy");
    void *tgt = (void *)efb_copy_vram_offset;
    sceGuDrawBufferList(GU_PSM_5650, tgt, EFB_COPY_STRIDE);
    sceGuOffset(2048 - EFB_COPY_WIDTH / 2, 2048 - EFB_COPY_HEIGHT / 2);
    sceGuViewport(2048, 2048, EFB_COPY_WIDTH, EFB_COPY_HEIGHT);
    sceGuScissor(0, 0, EFB_COPY_WIDTH, EFB_COPY_HEIGHT);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDepthMask(GU_TRUE);
    sceGuPixelMask(0);
    /* 10-byte vertices as the GE reads TEXTURE_16BIT | VERTEX_16BIT (a pad field made them 12: the second
     * vertex came out as (0, EFB_COPY_WIDTH), a zero-width sprite, so the target was never cleared) */
    struct S {
        s16 u, v;
        s16 x, y, z;
    } *q = sceGuGetMemory(2 * sizeof(struct S));
    q[0] = (struct S){0, 0, 0, 0, 0};
    q[1] = (struct S){0, 0, EFB_COPY_WIDTH, EFB_COPY_HEIGHT, 0};
    sceGuDisable(GU_TEXTURE_2D);
    sceGuSendCommandi(211, (GU_COLOR_BUFFER_BIT << 8) | 1); /* clear mode: the target black */
    sceGuColor(0);
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, 0, q);
    sceGuSendCommandi(211, 0);
    struct F {
        f32 u, v;
        f32 x, y, z;
    } *f = sceGuGetMemory(2 * sizeof(struct F));
    f[0] = (struct F){u0, v0, x0, y0, 0};
    f[1] = (struct F){u1, v1, x1, y1, 0};
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(RE4_FB_PSM, 0, 0);
    sceGuTexImage(0, 512, 512, RE4_FB_STRIDE, (void *)(0x04000000u + (u32)gx_draw_fb));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, f);
    sceGuTexFlush();
    sceGuEnable(GU_DITHER);
    sceGuDrawBufferList(RE4_FB_PSM, gx_draw_fb, RE4_FB_STRIDE);
    sceGuDepthBuffer((void *)RE4_FB_DEPTH, RE4_FB_STRIDE);
    sceGuOffset(2048 - RE4_FB_WIDTH / 2, 2048 - RE4_FB_HEIGHT / 2);
    vp_dirty = proj_dirty = 1; /* viewport, scissor and every shadowed GE state again */
    shadows_reset();
    mesh_forget();
    ge_mode_valid = 0;
    efb_copy_owner = dst;
    efb_copy_frame = stat_frames;
    efb_copies_made++;
    return 1;
}
/* filter00's contrast, clamped: frame + k max(0, frame - bias). a colour curve on the frame itself, no copy (the
 * half-size copy blended over the frame made the picture soft on the PSP; user). The frame is bound_textures as a
 * 32-bit CLUT texture whose index is one colour channel, drawn 1:1 onto itself once per channel, the other channels
 * masked. 32-pixel strips: the texture cache. The curve stays in memory while the GE may read it: four tables, a new
 * one only when the values change. 0: not done */
static int draw_contrast_filter(f32 k, int bias)
{
    if (!RE4_FB32 || !frame_open) {
        return 0;
    }
    static u32 __attribute__((aligned(64))) curve[4][256];
    static int cur, last_k = -1, last_bias;
    int ki = (int)(k * 256.0f + 0.5f);
    if (ki != last_k || bias != last_bias) {
        cur = (cur + 1) & 3;
        last_k = ki;
        last_bias = bias;
        for (int i = 0; i < 256; i++) {
            int o = i + (i > bias ? (ki * (i - bias)) >> 8 : 0);
            if (o > 255) {
                o = 255;
            }
            curve[cur][i] = (u32)o * 0x01010101u;
        }
        sceKernelDcacheWritebackRange(curve[cur], sizeof curve[cur]);
    }
    imm_batch_flush();
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_BLEND);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDisable(GU_DITHER);
    sceGuDepthMask(GU_TRUE);
    ge_clut_pre();
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(32, curve[cur]);
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(GU_PSM_T32, 0, 0);
    sceGuTexImage(0, 512, 512, RE4_FB_STRIDE, (void *)(0x04000000u + (u32)gx_draw_fb));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    struct Q {
        s16 u, v, x, y, z;
    } *q = sceGuGetMemory(2 * (SCR_W / 32) * sizeof(struct Q));
    for (int i = 0; i < SCR_W / 32; i++) {
        s16 x = (s16)(i * 32);
        q[2 * i] = (struct Q){x, 0, x, 0, 0};
        q[2 * i + 1] = (struct Q){(s16)(x + 32), SCR_H, (s16)(x + 32), SCR_H, 0};
    }
    for (int c = 0; c < 3; c++) {
        sceGuClutMode(GU_PSM_8888, 8 * c, 0xff, 0);
        sceGuPixelMask(~(0xffu << (8 * c)));
        sceGuTexFlush();
        sceGuTexSync();
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2 * (SCR_W / 32), 0, q);
    }
    sceGuPixelMask(0);
    sceGuTexFlush();
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_DITHER);
    shadows_reset();
    mesh_forget();
    return 1;
}
void GXCopyTex(void *dst, u8 clear)
{
    GX_ENTER();
    int made = copy_make(dst);
    /* GX clears the copied EFB rectangle. Without the copy, what the game drew there only for it stayed on screen:
     * TexRender's 128 x 128 particle corner (the white wedge in r100's sky, 2026-12-20) */
    if (clear && !made && frame_open && efb_copy_src[2] && efb_copy_src[3]) {
        imm_batch_flush();
        if (clear_pending) {
            frame_clear();
        }
        int lb = (letterbox_now || letterbox_prev) && !(gx_dbg & 0x100000);
        f32 sx = (f32)SCR_W / efb_width, sy = lb ? (f32)SCR_H / (efb_height - 111) : (f32)SCR_H / efb_height,
            yo = lb ? 56.0f : 0.0f;
        int x0 = (int)(efb_copy_src[0] * sx), x1 = (int)((efb_copy_src[0] + efb_copy_src[2]) * sx + 0.5f),
            y0 = (int)((efb_copy_src[1] - yo) * sy), y1 = (int)((efb_copy_src[1] + efb_copy_src[3] - yo) * sy + 0.5f);
        x0 = x0 < 0 ? 0 : x0;
        y0 = y0 < 0 ? 0 : y0;
        x1 = x1 > SCR_W ? SCR_W : x1;
        y1 = y1 > SCR_H ? SCR_H : y1;
        if (x1 > x0 && y1 > y0) {
            ge_ext_gen++;
            sceGuEnable(GU_SCISSOR_TEST);
            sceGuScissor(x0, y0, x1, y1);
            sceGuPixelMask(0);
            sceGuClearColor(clear_color);
            sceGuClearDepth(clear_depth);
            sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT | GU_FAST_CLEAR_BIT);
            vp_dirty = 1; /* the game's scissor back at the next draw */
        }
    }
    /* a copy not made (depth / intensity formats) overwrites the GameCube buffer: the colour copy is gone. The game's
     * effects share one temp buffer (TmpBuf.cpp): filter03's depth copy came after IdShimmerTrans' colour copy, and its
     * five blur passes drew the frame back over itself, shifted (the r102 ghost) */
    if (!made && dst == efb_copy_owner) {
        efb_copy_owner = 0;
    }
    for (int i = 0; i < 8; i++) {
        if (copy_dst[i] == dst) {
            copy_frame[i] = stat_frames;
            return;
        }
        if (!copy_dst[i]) {
            copy_dst[i] = dst;
            copy_frame[i] = stat_frames;
            glue_log("gx: GXCopyTex destination %p (%s) src %u %u %u %u dst %u x %u fmt %u mip %u clear %u from %08x\n",
                     dst, made ? "copied" : "not copied", efb_copy_src[0], efb_copy_src[1], efb_copy_src[2],
                     efb_copy_src[3], efb_copy_dst[0], efb_copy_dst[1], efb_copy_dst[2], efb_copy_mip, clear,
                     (u32)__builtin_return_address(0));
            return;
        }
    }
}
void GXClearBoundingBox(void) { GX_ENTER(); }
void GXInvalidateVtxCache(void) { GX_ENTER(); }
void GXInvalidateTexAll(void) { GX_ENTER(); }
