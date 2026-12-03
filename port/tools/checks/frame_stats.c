/* Host check: cc -std=c99 -Wall -Wextra -Werror port/tools/checks/frame_stats.c -o /tmp/re4-frame-stats && /tmp/re4-frame-stats */
#include <assert.h>
#include "../../glue/frame_stats.h"
int main(void) {
    struct re4_frame_stats s = {0};
    re4_frame_stats_sample(&s, UINT32_MAX - 100, UINT32_MAX - 1);
    re4_frame_stats_sample(&s, 33232, 0);
    assert(s.count == 1 && s.min_us == 33333 && s.total_us == 33333);
    assert(!s.late_vblank && !s.fast_vblank && !s.over_budget);
    re4_frame_stats_sample(&s, 83232, 3);
    assert(s.late_vblank == 1 && s.missed_vblanks == 1 && s.over_budget == 1);
    assert(re4_frame_stats_percentile(&s, 95) == 51000);
    re4_frame_stats_reset_window(&s);
    assert(!s.count && s.last_us == 83232 && s.ready);
    re4_frame_stats_sample(&s, 233232, 12);
    assert(s.max_us == 150000 && re4_frame_stats_percentile(&s, 95) == 150000);
    assert(s.missed_vblanks == 7);
    re4_frame_stats_reset_window(&s);
    re4_frame_stats_sample(&s, 243232, 12);
    assert(s.fast_vblank == 1 && !s.late_vblank);
}
