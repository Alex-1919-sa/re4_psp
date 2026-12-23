/* screenshot.inl: screenshots: TGA for scripted runs, PNG for the player. Part of gx.c. */
/* Two lists: GXCopyDisp closes the frame's list without waiting; the GE draws it while the CPU runs
 * the next frame's game logic. The wait and the swap come at the next frame's first draw, or at the next present when
 * no draw came (loading). */
static void *late_free[256];
static int late_free_count;
static int swap_deferred;
static int swap_hold; /* this frame is not shown (present.inl) */
static u32 osd_ge_us; /* CPU time spent waiting for the GE (swap_now, frame_end) */
u32 glue_vsync_us;    /* io.c VIWaitForRetrace */
static struct re4_frame_stats swap_stats;
/* last swap-to-swap interval (gx/render_options.inl nr_budget_frame: no draw-distance growth while under 30 fps) */
static u32 swap_dt_us;
extern u32 glue_shot_req;
extern int glue_shot_user;
extern u32 glue_shotf[16];
extern int glue_shotf_n;
/* trisdump ID frame (gx/model_renderer.inl): on the dump frame every mesh draw is painted flat in its draw index (full
 * fog in that colour, blend off; 5650: r5 = index low 5 bits, g6 = next 6, b5 = 31 as the marker) and nothing else
 * draws; the swap counts the pixels per index (`tvis`): visible draws. The frame itself shows the ID colours. */
static int nr_draw_id_on, nr_draw_id_ready;
static u32 nr_draw_id_count;

static const u8 *finished_draw_buffer(void) { return (const u8 *)(0x44000000u + (u32)gx_draw_fb); }

static void draw_id_count(void)
{
#if RE4_FB32
    const u32 *fb = (const u32 *)finished_draw_buffer();
#define IDP_565(c) (((c) >> 3 & 31) | ((c) >> 10 & 63) << 5 | ((c) >> 19 & 31) << 11)
#else
    const u16 *fb = (const u16 *)finished_draw_buffer();
#define IDP_565(c) (c)
#endif
    static u32 cnt[2048];
    memset(cnt, 0, sizeof cnt);
    for (int y = 0; y < RE4_FB_HEIGHT; y++) { /* the OSD is not drawn on the ID frame */
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = IDP_565(fb[y * RE4_FB_STRIDE + x]);
            if ((c >> 11) == 31) {
                cnt[(c & 31) | ((c >> 5) & 63) << 5]++;
            }
        }
    }
    for (u32 i = 1; i < 2048 && i <= nr_draw_id_count; i++) {
        glue_log("tvis %u %u\n", i, cnt[i]);
    }
}
/* test: finished draw buffer (5650, the one not on display) to a 24-bit TGA */
static void shot_write(void)
{
    const u8 *fb = finished_draw_buffer();
    char path[160];
    snprintf(path, sizeof path, "%sshot_%05u.tga", glue_root, glue_shot_req);
    SceUID f = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    glue_shot_req = 0;
    if (f < 0) {
        return;
    }
    static u8 row[RE4_FB_WIDTH * 3];
    u8 h[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, RE4_FB_WIDTH & 255, RE4_FB_WIDTH >> 8, RE4_FB_HEIGHT, 1, 24, 0x20};
    h[14] = RE4_FB_HEIGHT & 255;
    h[15] = RE4_FB_HEIGHT >> 8;
    sceIoWrite(f, h, 18);
    for (int y = 0; y < RE4_FB_HEIGHT; y++) {
#if RE4_FB32
        /* 8888: r 0-7, g 8-15, b 16-23; TGA rows are b, g, r */
        const u32 *p = (const u32 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = p[x];
            row[x * 3] = (u8)(c >> 16);
            row[x * 3 + 1] = (u8)(c >> 8);
            row[x * 3 + 2] = (u8)c;
        }
#else
        /* 5650: r 0-4, g 5-10, b 11-15 */
        const u16 *p = (const u16 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
        for (int x = 0; x < RE4_FB_WIDTH; x++) {
            u32 c = p[x];
            row[x * 3] = (u8)((c >> 11) << 3);
            row[x * 3 + 1] = (u8)(((c >> 5) & 63) << 2);
            row[x * 3 + 2] = (u8)((c & 31) << 3);
        }
#endif
        sceIoWrite(f, row, sizeof row);
    }
    sceIoClose(f);
    glue_log("gx: captured presented frame %u\n", stat_frames);
}
/* SELECT + Circle (io.c): the finished draw buffer as <root>shot_rNNN_NN.png (room, first free number). Stored, not
 * compressed: no memory needed */
extern unsigned char *pG;
static void shot_png(void)
{
    enum { ROW = RE4_FB_WIDTH * 3 + 1, ROWS = 8 };
    /* one IDAT: length, type, stored blocks (one a row), zlib header / adler, crc */
    static u8 buf[8 + ROWS * (5 + ROW) + 2 + 4 + 4];
    static u32 next;
    const u8 *fb = finished_draw_buffer();
    char path[160];
    SceUID f;
    glue_shot_user = 0;
    for (;; next++) {
        snprintf(path, sizeof path, "%sshot_r%03x_%02u.png", glue_root, pG ? *(u16 *)(pG + 0x4F9C) : 0u,
                 (unsigned)next);
        if ((f = sceIoOpen(path, PSP_O_RDONLY, 0)) < 0) {
            break;
        }
        sceIoClose(f);
    }
    f = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f < 0) {
        glue_log("shot: cannot write %s (%08x)\n", path, f);
        return;
    }
#define BE32(p, v)               \
    do {                         \
        u32 v_ = (v);            \
        (p)[0] = (u8)(v_ >> 24); \
        (p)[1] = (u8)(v_ >> 16); \
        (p)[2] = (u8)(v_ >> 8);  \
        (p)[3] = (u8)v_;         \
    } while (0)
    static const u8 sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    u8 ih[25] = {0,
                 0,
                 0,
                 13,
                 'I',
                 'H',
                 'D',
                 'R',
                 0,
                 0,
                 RE4_FB_WIDTH >> 8,
                 RE4_FB_WIDTH & 255,
                 0,
                 0,
                 RE4_FB_HEIGHT >> 8,
                 RE4_FB_HEIGHT & 255,
                 8,
                 2};
    u8 ie[12] = {0, 0, 0, 0, 'I', 'E', 'N', 'D'};
    BE32(ih + 21, crc32(0, ih + 4, 17));
    BE32(ie + 8, crc32(0, ie + 4, 4));
    int ok = sceIoWrite(f, sig, 8) == 8 && sceIoWrite(f, ih, 25) == 25;
    u32 ad = adler32(0, 0, 0);
    for (int y = 0; ok && y < RE4_FB_HEIGHT;) {
        u8 *o = buf + 8;
        if (!y) {
            *o++ = 0x78;
            *o++ = 0x01;
        }
        for (int k = 0; k < ROWS && y < RE4_FB_HEIGHT; k++, y++) {
            o[0] = y == RE4_FB_HEIGHT - 1;
            o[1] = ROW & 255;
            o[2] = ROW >> 8;
            o[3] = ~ROW & 255;
            o[4] = (~ROW >> 8) & 255;
            u8 *r = o + 5;
            *r++ = 0; /* no filter */
#if RE4_FB32
            const u32 *p = (const u32 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
            for (int x = 0; x < RE4_FB_WIDTH; x++) {
                u32 c = p[x];
                *r++ = (u8)c;
                *r++ = (u8)(c >> 8);
                *r++ = (u8)(c >> 16);
            }
#else
            const u16 *p = (const u16 *)(fb + y * RE4_FB_STRIDE * RE4_FB_BPP);
            for (int x = 0; x < RE4_FB_WIDTH; x++) {
                u32 c = p[x];
                *r++ = (u8)((c & 31) << 3);
                *r++ = (u8)(((c >> 5) & 63) << 2);
                *r++ = (u8)((c >> 11) << 3);
            }
#endif
            ad = adler32(ad, o + 5, ROW);
            o = r;
        }
        if (y == RE4_FB_HEIGHT) {
            BE32(o, ad);
            o += 4;
        }
        u32 n = (u32)(o - buf) - 8;
        BE32(buf, n);
        memcpy(buf + 4, "IDAT", 4);
        BE32(o, crc32(0, buf + 4, n + 4));
        ok = sceIoWrite(f, buf, n + 12) == (int)n + 12;
    }
    ok = ok && sceIoWrite(f, ie, 12) == 12;
#undef BE32
    sceIoClose(f);
    glue_log("shot: %s %s\n", path, ok ? "written" : "NOT complete (memory stick full?)");
    next++;
}
