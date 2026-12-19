/* debug_probes.inl: debug probes: holes in the picture, GE time per render list entry. Part of gx.c. */
/* Hole probe (holes.txt next to the EBOOT, read once; "1" = on, "2" = on + self-test that skips every static part
 * nearer than 30000): the clear colour becomes magenta and every gameplay (letterbox) frame the finished draw buffer is
 * scanned for it. */
static int holes_mode = -1;
static int holes_on(void)
{
    if (holes_mode < 0) {
        char b[8] = {0};
        SceUID f = glue_switch_open("holes.txt");
        holes_mode = 0;
        if (f >= 0) {
            sceIoRead(f, b, sizeof b - 1);
            sceIoClose(f);
            holes_mode = atoi(b) > 1 ? 2 : 1;
            glue_log("gx: hole probe on (mode %d)\n", holes_mode);
        }
    }
    return holes_mode;
}
static void holes_scan(void)
{
    static u32 last_log, nlog, nbad, nscan;
    int top;
    int fmt;
    void *fb;
    sceDisplayGetFrameBuf(&fb, &top, &fmt, 0);
    u32 off = ((u32)fb & 0x1FFFFF) == 0 ? RE4_FB_SECOND : 0;
    const u16 *px = (const u16 *)(0x40000000u | ((u32)sceGeEdramGetAddr() + off));
    u32 nl = 0, nh = 0;
    int bx0 = 999, bx1 = -1, by0 = 999, by1 = -1;
    for (int y = 0; y < SCR_H; y++, px += 512) {
        for (int x = 0; x < SCR_W; x++) {
            /* 5650 -> 8888 (r low): magenta = R/B high, G low */
            u32 q = px[x], p = (q & 31) << 3 | ((q >> 5) & 63) << 10 | (q >> 11) << 19;
            if ((p & 255) >= 208 && ((p >> 16) & 255) >= 208 && ((p >> 8) & 255) <= 40) {
                if (y >= SCR_H * 45 / 100) {
                    nl++;
                    if (x < bx0) {
                        bx0 = x;
                    }
                    if (x > bx1) {
                        bx1 = x;
                    }
                    if (y < by0) {
                        by0 = y;
                    }
                    if (y > by1) {
                        by1 = y;
                    }
                } else {
                    nh++;
                }
            }
        }
    }
    nscan++;
    /* nh (sky) is only logged: the fog quad is skipped, so the sky is magenta too */
    if (nl > 30) {
        nbad++;
        if (stat_frames - last_log >= 6) {
            extern int re4_test_player_pos(float *);
            f32 pp[3] = {0, 0, 0};
            re4_test_player_pos(pp);
            glue_log("holes %u %.0f %.0f %.0f %u %u box %d %d %d %d\n", stat_frames, pp[0], pp[1], pp[2], nl, nh, bx0,
                     by0, bx1, by1);
            last_log = stat_frames;
            nlog++;
        }
    }
    if (stat_frames % 120 == 0) {
        glue_log("holes: %u of %u gameplay frames had holes\n", nbad, nscan);
    }
}
unsigned glue_dbg_frame(void) { return gx_dbg_frame; }
unsigned glue_gx_frame(void) { return stat_frames; }
/* gesig.txt (sampled): GE time per render-list entry function. The CPU puts a marker at each
 * change of (OT type, draw function) and at the frame start / end: a NOP whose argument is 0x800000 | buffer << 16 |
 * index. The GE keeps the last word of each command, so a sampling thread reads sceGeGetCmd(0) every ~100 us and
 * charges the time to that marker's label while a list is drawing (stalled at the stall address / idle: own buckets).
 * Logged every 120 frames as "gesig:" lines: OT type, function address (symbolise with the module base), ms per frame.
 * GE SIGNALs were used before: on the device two signals a few commands apart lost an interrupt and the GE hung for
 * good (opening movie start, r100 movie end). */
#define GE_MARK_MAX 2000
static int ge_marks_on, ge_mark_count, ge_mark_frames;
static u32 ge_mark_labels[2][GE_MARK_MAX], ge_mark_current = 0xFF000001u;
/* draw kind: 0 other 1 static model 2 static clipped 3 skinned 4 immediate 5 old static 6 blob quad 7 osd */
static u8 ge_mark_kinds[2][GE_MARK_MAX], ge_mark_current_kind;
static u32 *ge_mark_times; /* list position right after the last marker */
static u32 ge_mark_acc_labels[96], ge_mark_acc_us[96], ge_mark_acc_count, ge_mark_max;
static u8 ge_mark_acc_kinds[96];
static u32 ge_mark_other_us, ge_mark_stall_us, ge_mark_idle_us, ge_mark_samples;
static void ge_mark_emit(u32 lab)
{
    if (!ge_marks_on || ge_mark_count >= GE_MARK_MAX) {
        return;
    }
    /* nothing since the last one */
    if (ge_mark_count && gu_list->current == ge_mark_times) {
        ge_mark_labels[current_list][ge_mark_count - 1] = lab;
        ge_mark_kinds[current_list][ge_mark_count - 1] = ge_mark_current_kind;
        return;
    }
    ge_mark_labels[current_list][ge_mark_count] = lab;
    ge_mark_kinds[current_list][ge_mark_count] = ge_mark_current_kind;
    /* NOP: the GE only latches it */
    *gu_list->current++ = 0x00800000u | (u32)current_list << 16 | (u32)ge_mark_count++;
    ge_mark_times = gu_list->current;
}
void glue_ge_mark(u32 lab) /* trans_ot.cpp ExecOt: (type << 24) | function address low 24 bits */
{
    if (!ge_marks_on || lab == ge_mark_current) {
        return;
    }
    ge_mark_current = lab;
    if (frame_open) {
        ge_mark_emit(lab);
    }
}
static inline void ge_mark_kind(u8 k)
{
    if (ge_marks_on && k != ge_mark_current_kind) {
        ge_mark_current_kind = k;
        if (frame_open) {
            ge_mark_emit(ge_mark_current);
        }
    }
}
static int ge_mark_thread(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    u32 last = sceKernelGetSystemTimeLow();
    /* bounded: ends after ~5 min of samples; probe only, off on the device */
    for (u32 n = 0; ge_marks_on && n < 3000000u; n++) {
        sceKernelDelayThread(100);
        u32 now = sceKernelGetSystemTimeLow(), dt = now - last, w = sceGeGetCmd(0);
        last = now;
        int s0 = list_qid[0] >= 0 ? sceGeListSync(list_qid[0], 1) : 0,
            s1 = list_qid[1] >= 0 ? sceGeListSync(list_qid[1], 1) : 0;
        ge_mark_samples++;
        if (s0 != 2 && s1 != 2) {
            if (s0 == 3 || s1 == 3) {
                ge_mark_stall_us += dt;
            } else {
                ge_mark_idle_us += dt;
            }
            continue;
        }
        u32 i = w & 0xFFFF, bf = (w >> 16) & 1;
        if ((w >> 24) != 0 || !(w & 0x800000) || i >= GE_MARK_MAX) {
            ge_mark_other_us += dt;
            continue;
        }
        u32 lab = ge_mark_labels[bf][i], k;
        u8 kd = ge_mark_kinds[bf][i];
        for (k = 0; k < ge_mark_acc_count && (ge_mark_acc_labels[k] != lab || ge_mark_acc_kinds[k] != kd); k++) {
        }
        if (k == ge_mark_acc_count) {
            if (k == 96) {
                ge_mark_other_us += dt;
                continue;
            }
            ge_mark_acc_labels[k] = lab;
            ge_mark_acc_kinds[k] = kd;
            ge_mark_acc_us[k] = 0;
            ge_mark_acc_count++;
        }
        ge_mark_acc_us[k] += dt;
    }
    return 0;
}
static void ge_marks_start(void)
{
    ge_marks_on = 1;
    SceUID t = sceKernelCreateThread("re4_gesig", ge_mark_thread, 0x18, 0x1000, 0, 0);
    if (t >= 0) {
        sceKernelStartThread(t, 0, 0);
    }
    glue_log("gx: gesig on (GE time per render-list function, sampled: thread %08x)\n", t);
}
static void ge_marks_collect(void) /* after the GE finished the frame (swap_now): the 120-frame report */
{
    if ((u32)ge_mark_count > ge_mark_max) {
        ge_mark_max = ge_mark_count;
    }
    if (!ge_marks_on) {
        return;
    }
    if (++ge_mark_frames == 120) {
        u32 busy = ge_mark_other_us;
        for (u32 k = 0; k < ge_mark_acc_count; k++) {
            busy += ge_mark_acc_us[k];
        }
        glue_log("gesig: GE busy %u.%u ms a frame, stalled %u.%u, idle %u.%u, unmarked %u.%u (120 frames, %u samples), "
                 "%u labels, %u markers max\n",
                 busy / 120 / 1000, busy / 120 % 1000 / 100, ge_mark_stall_us / 120 / 1000,
                 ge_mark_stall_us / 120 % 1000 / 100, ge_mark_idle_us / 120 / 1000, ge_mark_idle_us / 120 % 1000 / 100,
                 ge_mark_other_us / 120 / 1000, ge_mark_other_us / 120 % 1000 / 100, ge_mark_samples, ge_mark_acc_count,
                 ge_mark_max);
        for (int r = 0; r < 40; r++) {
            u32 best = 0, bk = 0;
            for (u32 k = 0; k < ge_mark_acc_count; k++) {
                if (ge_mark_acc_us[k] > best) {
                    best = ge_mark_acc_us[k];
                    bk = k;
                }
            }
            if (!best) {
                break;
            }
            u32 l = ge_mark_acc_labels[bk];
            glue_log("gesig: type %u kind %u func %08x %u.%02u ms\n", l >> 24, ge_mark_acc_kinds[bk],
                     (l >> 24) >= 0xFE ? l & 0xFFFFFF : 0x08000000u | (l & 0xFFFFFF), best / 120 / 1000,
                     best / 120 % 1000 / 10);
            ge_mark_acc_us[bk] = 0;
        }
        ge_mark_acc_count = ge_mark_frames = ge_mark_max = ge_mark_other_us = ge_mark_stall_us = ge_mark_idle_us =
            ge_mark_samples = 0;
    }
}
#include "gx/ge_list_dump.inl"
