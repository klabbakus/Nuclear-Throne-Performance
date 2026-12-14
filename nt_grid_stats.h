#ifndef NT_GRID_STATS_H
#define NT_GRID_STATS_H

/* Linux diagnostic build only. The normal libraries have no counter updates. */
typedef struct {
    uint64_t inserts, reinserts, unchanged, same_cells, large_inserts;
    uint64_t bbox_calls, queries, candidates, duplicates, large_candidates, pairs;
    uint64_t eb2_calls, eb2_skips, contact_calls, contact_skips, contact_moves;
    uint64_t step_checked, step_reused, dense_rebuilt, dense_tested, dense_passed;
    uint64_t alarm_checked, alarm_scanned, alarm_writes;
} GridStats;

#ifdef NT_GRID_DIAGNOSTICS
static GridStats nt_grid_stats;
#define GRID_COUNT(field, n) (nt_grid_stats.field += (uint64_t)(n))

/* Pulled on the render thread at each buffer swap by nt_prof.so. */
void nt_take_grid_stats_v5(GridStats *out) {
    *out = nt_grid_stats;
    nt_grid_stats = (GridStats){0};
}
#else
#define GRID_COUNT(field, n) ((void)0)
#endif
#endif
