/* Swap-submission cadence; actual scanout still depends on display scheduling.
 * Keep this independent of PSP headers so interval accounting can be checked on host. */
#ifndef RE4_FRAME_STATS_H
#define RE4_FRAME_STATS_H
#include <stdint.h>
#include <string.h>
#define RE4_FRAME_BINS 128
struct re4_frame_stats {
    uint32_t last_us, last_vblank, ready, count, min_us, max_us;
    uint32_t over_budget, late_vblank, missed_vblanks, fast_vblank;
    uint64_t total_us;
    uint32_t hist[RE4_FRAME_BINS];
};
static void re4_frame_stats_sample(struct re4_frame_stats *s, uint32_t us, uint32_t vb)
{
    if (s->ready) {
        uint32_t dt = us - s->last_us, dv = vb - s->last_vblank;
        uint32_t bin = dt / 1000;
        if (!s->count || dt < s->min_us) {
            s->min_us = dt;
        }
        if (dt > s->max_us) {
            s->max_us = dt;
        }
        s->count++;
        s->total_us += dt;
        /* NTSC PSP cadence is approximately 33.37 ms for two vblanks. */
        if (dt > 34000) {
            s->over_budget++;
        }
        if (dv > 2) {
            s->late_vblank++;
            s->missed_vblanks += dv - 2;
        }
        if (dv < 2) {
            s->fast_vblank++;
        }
        s->hist[bin < RE4_FRAME_BINS ? bin : RE4_FRAME_BINS - 1]++;
    }
    s->last_us = us;
    s->last_vblank = vb;
    s->ready = 1;
}
/* Millisecond histogram upper bound; overflow uses the measured maximum. */
static uint32_t re4_frame_stats_percentile(const struct re4_frame_stats *s, uint32_t pct)
{
    uint32_t target = (s->count * pct + 99) / 100, n = 0;
    if (!target) {
        return 0;
    }
    for (uint32_t i = 0; i < RE4_FRAME_BINS; ++i) {
        n += s->hist[i];
        if (n >= target) {
            return i == RE4_FRAME_BINS - 1 ? s->max_us : (i + 1) * 1000;
        }
    }
    return s->max_us;
}
static void re4_frame_stats_reset_window(struct re4_frame_stats *s)
{
    uint32_t us = s->last_us, vb = s->last_vblank, ready = s->ready;
    memset(s, 0, sizeof *s);
    s->last_us = us;
    s->last_vblank = vb;
    s->ready = ready;
}
#endif
