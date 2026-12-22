/* on_screen_display.inl: numbers on the screen: fps, triangles, CPU time, room, position. Part of gx.c. */
/* On-screen stats, top left, updated every 30 frames: frames per second, triangles sent to the GE per
 * frame, CPU ms per frame (frame time minus the waits for the GE and the vblank) and GE wait ms. Text: libpspdebug's
 * 8x8 font (msx) as a 4444 texture, one sprite per character, drawn last in the frame's list (frame_begin resets the
 * state shadows). noosd.txt: off. */
static void mesh_forget(void);
extern unsigned char *pG; /* game state (global.h GLOBAL_WK) */
/* the last camera view matrix (gx/screen_filter.inl nr_draw), for the OSD's yaw / pitch */
static f32 osd_camera[12];
/* Picture sharpness 0..SHARP_MAX for the output blur (glue_soften), set in the pause menu: Options, Screen Adjust (the
 * game's brightness slider, option.cpp). 0 = the full half-pixel blur, SHARP_MAX = no blur. Kept in sharp.txt in the
 * game folder. */
#define SHARP_MAX 10
static int sharp_level = 5, sharp_loaded;
static char menu_label[56]; /* a line for the pause menu (bottom centre); empty: none */
static void sharp_file(int write)
{
    char p[192], c[4];
    snprintf(p, sizeof p, "%ssharp.txt", glue_root);
    SceUID f = sceIoOpen(p, write ? PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC : PSP_O_RDONLY, 0777);
    if (f >= 0) {
        if (write) {
            sceIoWrite(f, c, (SceSize)snprintf(c, sizeof c, "%d", sharp_level));
        } else {
            int n = sceIoRead(f, c, sizeof c - 1);
            c[n > 0 ? n : 0] = 0;
            int v = atoi(c);
            sharp_level = v < 0 ? 0 : v > SHARP_MAX ? SHARP_MAX : v;
        }
        sceIoClose(f);
    }
    sharp_loaded = 1;
}
/* option.cpp: the slider's value, and left / right on it (step -1 / +1; saved when it changes) */
int glue_sharpness(int step)
{
    if (!sharp_loaded) {
        sharp_file(0);
    }
    int v = sharp_level + step;
    v = v < 0 ? 0 : v > SHARP_MAX ? SHARP_MAX : v;
    if (v != sharp_level) {
        sharp_level = v;
        sharp_file(1);
    }
    return sharp_level;
}
/* option.cpp, Screen Adjust, SCREEN INFO: these numbers on? toggle: switch first; off is kept as noosd.txt in the game
 * folder */
int glue_osd_on(int toggle)
{
    if (toggle) {
        char p[192];
        snprintf(p, sizeof p, "%snoosd.txt", glue_root);
        osd_on = !osd_on;
        if (osd_on) {
            sceIoRemove(p);
        } else {
            SceUID f = sceIoOpen(p, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
            if (f >= 0) {
                sceIoClose(f);
            }
        }
    }
    return osd_on;
}
static void osd_draw(void)
{
    ge_ext_gen++; /* nr_model_state: depth / fog / blend no longer known */
    ge_mark_kind(7);
    extern u8 msx[];
    static u16 font[128 * 64] __attribute__((aligned(16)));
    static char text[56], text2[56];
    static u32 t_last, n, tris0, ge0, vs0, dt, built;
    if (!built) {
        built = 1;
        for (int c = 32; c < 128; c++) { /* chars 32..127: 16 per row of 8x8 cells */
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    font[((c - 32) / 16 * 8 + y) * 128 + (c - 32) % 16 * 8 + x] =
                        msx[c * 8 + y] & (0x80 >> x) ? 0xFFFF : 0x0000;
                }
            }
        }
    }
    u32 now = sceKernelGetSystemTimeLow();
    if (t_last) {
        dt += now - t_last;
    }
    t_last = now;
    if (++n == 30) {
        u32 ge = osd_ge_us - ge0, vs = glue_vsync_us - vs0, fr = dt / 30;
        u32 cpu = fr > (ge + vs) / 30 ? fr - (ge + vs) / 30 : 0;
        snprintf(text, sizeof text, "%2u.%u fps %6u tri CPU %2u.%u GE wait %2u.%u r%03x", fr ? 10000000u / fr / 10 : 0,
                 fr ? 10000000u / fr % 10 : 0, (stat_tris - tris0) / 30, cpu / 1000, cpu / 100 % 10, ge / 30 / 1000,
                 ge / 30 / 100 % 10,
                 pG ? *(u16 *)(pG + 0x4F9C) : 0u); /* room (stage << 8 | room), for Dolphin comparisons */
        extern int re4_test_player_pos(float *);
        f32 pp[3] = {0, 0, 0};
        re4_test_player_pos(pp);
        /* the camera looks down -z of the view matrix: yaw 0 = +z, 90 = +x */
        const f32(*cv)[4] = (const f32(*)[4])osd_camera;
        snprintf(text2, sizeof text2, "x %6d y %6d z %6d yaw %4d pitch %3d", (int)pp[0], (int)pp[1], (int)pp[2],
                 (int)(atan2f(-cv[2][0], -cv[2][2]) * 57.29578f),
                 (int)(asinf(-cv[2][1] < -1.0f  ? -1.0f
                             : -cv[2][1] > 1.0f ? 1.0f
                                                : -cv[2][1]) *
                       57.29578f));
        if (stat_frames % 120 < 30) {
            glue_log("osd: %s | %s | tri nr %u me %u\n", text, text2, osd_model_tri_count / 30, osd_me_tri_count / 30);
        }
        osd_model_tri_count = osd_me_tri_count = 0;
        n = 0;
        dt = 0;
        tris0 = stat_tris;
        ge0 = osd_ge_us;
        vs0 = glue_vsync_us;
    }
    /* line 3: menu_label, bottom centre, also with the stats off */
    const char *line[3] = {osd_on ? text : "", osd_on ? text2 : "", menu_label};
    int len = (int)strlen(line[0]), len3 = (int)strlen(line[2]);
    if (!len && !len3) {
        return;
    }
    const s16 lx = (s16)((SCR_W - len3 * 8) / 2), ly = 226;
    struct V {
        u16 u, v;
        s16 x, y, z;
    } *v = sceGuGetMemory((u32)(3 * 56 + 2) * 2 * sizeof(struct V));
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_COLOR_LOGIC_OP);
    sceGuDepthMask(1);
    sceGuPixelMask(0);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuColor(0xA0000000); /* dark band behind the text */
    int len2 = (int)strlen(line[1]), lmax = len > len2 ? len : len2;
    v[0] = (struct V){0, 0, 0, 0, 0};
    v[1] = (struct V){0, 0, (s16)(len ? lmax * 8 + 4 : 0), len2 ? 22 : 12, 0};
    v[2] = (struct V){0, 0, (s16)(lx - 4), (s16)(ly - 3), 0};
    v[3] = (struct V){0, 0, (s16)(len3 ? lx + len3 * 8 + 4 : lx - 4), (s16)(ly + 11), 0};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 4, 0, v);
    v += 4;
    sceGuEnable(GU_TEXTURE_2D);
    ge_tex_mode(GU_PSM_4444, 0, 0);
    sceGuTexImage(0, 128, 64, 128, font);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuTexFlush();
    sceGuColor(0xFFFFFFFF);
    int nc = 0;
    /* line 1: fps, tris, CPU, GE, room; line 2: player position, camera yaw / pitch */
    for (int l = 0; l < 3; l++) {
        const char *t = line[l];
        const s16 x0 = l == 2 ? lx : 2, y0 = l == 2 ? ly : (s16)(2 + l * 10);
        for (int i = 0; t[i] && i < 55; i++, nc++) {
            int c = (u8)t[i] < 32 || (u8)t[i] > 127 ? '?' : t[i];
            u16 u = (u16)((c - 32) % 16 * 8), w = (u16)((c - 32) / 16 * 8);
            v[nc * 2] = (struct V){u, w, (s16)(x0 + i * 8), y0, 0};
            v[nc * 2 + 1] = (struct V){(u16)(u + 8), (u16)(w + 8), (s16)(x0 + 8 + i * 8), (s16)(y0 + 8), 0};
        }
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, nc * 2, 0, v);
    menu_label[0] = 0; /* the menu sets it again every frame it is open */
    shadows_reset();
    mesh_forget();
}
