#ifndef NT_PAIRS_H
#define NT_PAIRS_H

static int g_verify_instnum = 0;

static inline int eb2_overlaps_reflector(const FastGrid *g, float x0, float y0, float x1, float y1) {
    const GridHot *items = g->items;
    for (uint16_t r = 0; r < g_eb2_reflector_cnt; r++) {
        const CellBucket *rb = &g->obj_flat[g_eb2_reflectors[r]];
        for (uint32_t i = 0; i < rb->count; i++) {
            const GridHot *rit = &items[rb->items[i]];
            if (aabb_overlaps(rit, x0, y0, x1, y1)) return 1;
        }
    }
    return 0;
}

/* Check a sample of broad-phase searches against all live grid records,
 * independent of cell membership, cached target lists and visit stamps.
 * The engine's original R-tree is unavailable once the grid replaces it. */
static __attribute__((noinline)) void verify_pairs(
    const FastGrid *g, void *self, uint16_t oid, float x0, float y0, float x1, float y1,
    int32_t first, uint32_t stamp, int has_team, int32_t team_var, double team,
    uint8_t allow_mask, int check_b_refl) {
    const ColPair *pairs = *(ColPair **)(uintptr_t)ADDR_G_COLPAIR_PTR;
    int32_t end = *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_COUNT;
    uint8_t *seen = calloc(g->item_cnt, 1);
    if (!seen) return;
    int mismatch = 0;
    for (int32_t i = first; i < end; i++) {
        uint32_t id = imap_find(g, pairs[i].instB);
        if (!id || seen[id] || pairs[i].instA != self) mismatch = 1;
        else seen[id] = 1;
    }
    for (uint32_t id = 1; id < g->item_cnt && !mismatch; id++) {
        const GridHot *it = &g->items[id];
        int expected = it->alive && it->inst != self && g_col_mat[oid][it->obj_id] == 2 &&
                       aabb_overlaps(it, x0, y0, x1, y1) && cinst_stamp(it->inst) != stamp;
        uint8_t ts = g_team_skip[oid][it->obj_id];
        if (expected && has_team && !it->is_solid && (ts & allow_mask)) {
            double other;
            if (cinst_get_real_var(it->inst, team_var, &other) &&
                isfinite(team) && isfinite(other) && team == other &&
                (!check_b_refl || !eb2_overlaps_reflector(g, it->min_x, it->min_y, it->max_x, it->max_y)))
                expected = 0;
        }
        if (expected != seen[id]) mismatch = 1;
    }
    free(seen);
    if (mismatch) {
        nt_log(NT_LOG_TAG " VERIFY MISMATCH collision pairs(oid=%u)\n", (unsigned)oid);
    }
}

/* This path calls no game callbacks between hits. Publish the new count once
 * per rectangle, and keep the original insertion order and growth policy. */
typedef struct {
    ColPair *array;
    int32_t count, cap;
} PairWriter;

static inline void write_pair(PairWriter *out, void *a, void *b) {
    if (__builtin_expect(out->count >= out->cap, 0)) {
        out->cap = (out->cap > 31 ? out->cap : 32) * 2;
        out->array = gm_realloc(out->array, (size_t)out->cap * sizeof(ColPair));
        *(ColPair **)(uintptr_t)ADDR_G_COLPAIR_PTR = out->array;
        *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_CAP = out->cap;
    }
    out->array[out->count++] = (ColPair){a, b};
}

/* SSE2 is part of the x86-64 ABI. Negate both maxima to express all
 * four scalar rejections with a single ordered greater-than comparison.
 * Equality and unordered coordinates still pass the corresponding test. */
#include <xmmintrin.h>
static inline int pair_separated(const GridHot *it, __m128 extent) {
    __m128 bounds = _mm_loadu_ps(&it->min_x);
    __m128 signed_bounds = _mm_xor_ps(bounds, _mm_setr_ps(0, 0, -0.0f, -0.0f));
    return _mm_movemask_ps(_mm_cmpgt_ps(signed_bounds, extent));
}

/* Per-DoCollision-pass 1B/item stamp & exact-integer team cache.
 * No GML callbacks or grid edits run during DoCollision broad-phase, so both
 * cached integer teams and observed stamps stay exact for the current pass. */
static inline uint8_t encode_team_code(double t) {
    if (!(t >= 0.0 && t <= 124.0)) return 126u;
    int iv = (int)t;
    if ((double)iv != t) return 126u;
    return (uint8_t)(iv + 1);
}

static inline int item_is_stamped(FastGrid *g, uint32_t id, void *inst, uint32_t cur_stamp) {
    uint8_t fm = g->item_frame[id];
    if (fm & 0x80u) return 1;
    if (__builtin_expect(cinst_stamp(inst) == cur_stamp, 0)) {
        g->item_frame[id] = (uint8_t)(fm | 0x80u);
        return 1;
    }
    return 0;
}

static inline uint8_t item_team_code(FastGrid *g, uint32_t id, void *inst, int32_t var_team) {
    uint8_t fm = g->item_frame[id];
    uint8_t tc = fm & 0x7fu;
    if (__builtin_expect(tc != 0, 1)) return tc;
    double val;
    tc = cinst_get_real_var(inst, var_team, &val) ? encode_team_code(val) : 126u;
    g->item_frame[id] = (uint8_t)((fm & 0x80u) | tc);
    return tc;
}

static inline int item_same_team(FastGrid *g, uint32_t id, const GridHot *it,
                                 int do_team_skip, int32_t var_team, double teamA, uint8_t codeA) {
    if (it->is_solid) return 0;
    if (__builtin_expect(codeA >= 1u && codeA <= 125u, 1)) {
        uint8_t cb = item_team_code(g, id, it->inst, var_team);
        if (cb != codeA) return 0;
        return do_team_skip == 1 || !eb2_overlaps_reflector(g, it->min_x, it->min_y, it->max_x, it->max_y);
    }
    if (!isfinite(teamA)) return 0;
    double teamB;
    return cinst_get_real_var(it->inst, var_team, &teamB) && isfinite(teamB) && teamA == teamB &&
           (do_team_skip == 1 || !eb2_overlaps_reflector(g, it->min_x, it->min_y, it->max_x, it->max_y));
}

static inline int bucket_skip_same_team(FastGrid *g, CellBucket *b, int do_team_skip,
                                        int32_t var_team, uint8_t codeA, uint32_t gen) {
    if (!do_team_skip || codeA == 0 || codeA >= 126u || b->count < 8) return 0;
    if (b->team_gen != gen) {
        /* First visit this pass: avoid eager team reads on cold 1-visit buckets. */
        b->team_gen = gen;
        b->uniform_team = 254u;
        return 0;
    }
    if (__builtin_expect(b->uniform_team == 254u, 0)) {
        const GridHot *items = g->items;
        const uint32_t *ids = b->items;
        uint32_t cnt = b->count;
        uint8_t first = 0;
        uint8_t refl_free = 1;
        int check_refl = (do_team_skip == 2);
        for (uint32_t i = 0; i < cnt; i++) {
            uint32_t id = ids[i];
            const GridHot *it = &items[id];
            if (it->is_solid) { first = 0; break; }
            uint8_t tc = item_team_code(g, id, it->inst, var_team);
            if (tc == 0 || tc >= 126u) { first = 0; break; }
            if (i == 0) first = tc;
            else if (tc != first) { first = 0; break; }
            if (check_refl && eb2_overlaps_reflector(g, it->min_x, it->min_y, it->max_x, it->max_y)) {
                refl_free = 0;
            }
        }
        b->uniform_team = first;
        b->refl_free = check_refl ? refl_free : (g->eb2_refl_active ? 0 : 1);
    }
    return b->uniform_team == codeA && (do_team_skip == 1 || b->refl_free);
}

#include "nt_dense.h"

/* Allow broad-phase same-team bullet skip only when the verified combat hit
 * handler is active, epsilon > 0, and the bullet does not overlap any active
 * reflector (slashes, shields, deflectors, etc.). When no reflector exists in
 * the grid, skip without per-item reflector checks; otherwise check spatially
 * for ALL skippable bullet types (IDPDBullet, EnemyBullet1, EnemyBullet2, EnemyBullet4). */
static inline uint8_t team_skip_mask(FastGrid *g, uint64_t want_ver, uint16_t oidA,
                                     float rx0, float ry0, float rx1, float ry1, int *check_b_refl) {
    if (__builtin_expect(g->eb2_refl_ver != want_ver, 0)) {
        uint8_t active = 0;
        for (uint16_t r = 0; r < g_eb2_reflector_cnt; r++) {
            if (g->obj_flat[g_eb2_reflectors[r]].count > 0) {
                active = 1;
                break;
            }
        }
        g->eb2_refl_active = active;
        g->eb2_refl_ver = want_ver;
    }
    *check_b_refl = 0;
    if (!combat_epsilon || !(*combat_epsilon > 0)) return 0u;
    uint8_t mask = combat_bullet_mask & g->frame_slot_mask;
    if (!original_bullet_hit) mask &= (uint8_t)~BULLET_MASK_EB1;
    if (!combat_eb4_hit)      mask &= (uint8_t)~BULLET_MASK_EB4;
    if (!combat_idpd_hit)     mask &= (uint8_t)~BULLET_MASK_IDPD;
    if (!mask) return 0u;
    if (!g->eb2_refl_active) return mask;
    if (g_bullet_kind[oidA])
        return eb2_overlaps_reflector(g, rx0, ry0, rx1, ry1) ? 0u : mask;
    *check_b_refl = 1;
    return mask;
}

static inline int32_t resolve_team_var_id(void) {
    if (combat_team_slot && *combat_team_slot >= 0) return *combat_team_slot;
    return get_var_team_id();
}

typedef struct {
    FastGrid *g;
    void     *instA;
    uint64_t  want_ver;
    uint16_t  oidA;
    float     rx0, ry0, rx1, ry1;
    int       state; /* 0 = uninitialized, 1 = has_teamA, -1 = disabled/unavailable */
    uint8_t   allow_mask;
    int       check_b_refl;
    int32_t   var_team;
    double    teamA;
    uint8_t   codeA;
} TeamSkipCtx;

static inline int resolve_team_skip_for_target(TeamSkipCtx *ctx, uint8_t ts) {
    if (!ts) return 0;
    if (__builtin_expect(ctx->state == 0, 0)) {
        ctx->allow_mask = team_skip_mask(ctx->g, ctx->want_ver, ctx->oidA,
                                         ctx->rx0, ctx->ry0, ctx->rx1, ctx->ry1,
                                         &ctx->check_b_refl);
        if (!(ctx->g->cached_team_skip[ctx->oidA] & ctx->allow_mask) ||
            (cinst_flags(ctx->instA) & 0x20u)) {
            ctx->state = -1;
            return 0;
        }
        ctx->var_team = resolve_team_var_id();
        if (ctx->var_team >= 0 && cinst_get_real_var(ctx->instA, ctx->var_team, &ctx->teamA)) {
            ctx->codeA = encode_team_code(ctx->teamA);
            ctx->state = 1;
        } else {
            ctx->state = -1;
            return 0;
        }
    }
    if (ctx->state < 0 || !(ts & ctx->allow_mask)) return 0;
    return ctx->check_b_refl ? 2 : 1;
}

static inline void scan_cell_bucket_single(
    FastGrid *g, CellBucket *b, PairWriter *writer, void *instA,
    uint32_t cur_stamp, uint32_t cache_gen, int do_team_skip,
    const TeamSkipCtx *tctx, __m128 extent, float rx0, float ry0, float rx1, float ry1) {
    if (bucket_skip_same_team(g, b, do_team_skip, tctx->var_team, tctx->codeA, cache_gen)) return;
    const GridHot *items = g->items;
    const uint32_t *ids = b->items;
    uint32_t cnt = b->count;
    GRID_COUNT(candidates, cnt);
    uint32_t start_id = 0;
    if (cnt >= DENSE_MIN && dense_enabled)
        start_id = collect_dense(g, b, writer, instA, cur_stamp, do_team_skip,
                                 tctx->var_team, tctx->teamA, tctx->codeA, 0, 0, rx0, ry0, rx1, ry1);
    for (uint32_t i = start_id; i < cnt; i++) {
        uint32_t id = ids[i];
        const GridHot *it = &items[id];
        if (pair_separated(it, extent)) continue;
        void *instB = it->inst;
        if (instB == instA || item_is_stamped(g, id, instB, cur_stamp)) continue;
        if (do_team_skip && item_same_team(g, id, it, do_team_skip, tctx->var_team, tctx->teamA, tctx->codeA)) continue;
        write_pair(writer, instA, instB);
    }
}

static inline void scan_cell_bucket_multi(
    FastGrid *g, CellBucket *b, PairWriter *writer, void *instA,
    uint32_t cur_stamp, uint32_t cache_gen, int do_team_skip,
    const TeamSkipCtx *tctx, unsigned mask, unsigned cell,
    __m128 extent, float rx0, float ry0, float rx1, float ry1) {
    if (bucket_skip_same_team(g, b, do_team_skip, tctx->var_team, tctx->codeA, cache_gen)) return;
    const GridHot *items = g->items;
    const uint32_t *ids = b->items;
    uint32_t cnt = b->count;
    GRID_COUNT(candidates, cnt);
    uint32_t start_id = 0;
    if (cnt >= DENSE_MIN && dense_enabled)
        start_id = collect_dense(g, b, writer, instA, cur_stamp, do_team_skip,
                                 tctx->var_team, tctx->teamA, tctx->codeA, mask, cell, rx0, ry0, rx1, ry1);
    for (uint32_t i = start_id; i < cnt; i++) {
        uint32_t id = ids[i];
        const GridHot *it = &items[id];
        int duplicate = (it->origin & mask) != cell;
        GRID_COUNT(duplicates, duplicate);
        if (pair_separated(it, extent) | duplicate) continue;
        void *instB = it->inst;
        if (instB == instA || item_is_stamped(g, id, instB, cur_stamp)) continue;
        if (do_team_skip && item_same_team(g, id, it, do_team_skip, tctx->var_team, tctx->teamA, tctx->codeA)) continue;
        write_pair(writer, instA, instB);
    }
}

static inline void scan_pair_list(
    FastGrid *g, CellBucket *list, PairWriter *writer, void *instA,
    uint32_t cur_stamp, uint32_t cache_gen, int do_team_skip,
    const TeamSkipCtx *tctx, __m128 extent, int large) {
    if (!list->count || bucket_skip_same_team(g, list, do_team_skip, tctx->var_team, tctx->codeA, cache_gen)) return;
    const GridHot *items = g->items;
    if (large) GRID_COUNT(large_candidates, list->count);
    GRID_COUNT(candidates, list->count);
    for (uint32_t i = 0; i < list->count; i++) {
        uint32_t id = list->items[i];
        const GridHot *it = &items[id];
        if (pair_separated(it, extent)) continue;
        void *instB = it->inst;
        if (instB == instA || item_is_stamped(g, id, instB, cur_stamp)) continue;
        if (do_team_skip && item_same_team(g, id, it, do_team_skip, tctx->var_team, tctx->teamA, tctx->codeA)) continue;
        write_pair(writer, instA, instB);
    }
}

enum { QUERY_CELL_LIMIT = 4, QUERY_TYPE_LIMIT = 16 };
typedef struct {
    uint16_t oid;
    uint32_t bids[QUERY_CELL_LIMIT];
} QueryBucketRow;

typedef struct {
    QueryBucketRow rows[QUERY_TYPE_LIMIT];
    uint64_t type_bits;
    unsigned count;
} QueryBucketIndex;

static inline const uint32_t *query_bucket_ids(const QueryBucketIndex *index, uint16_t oid) {
    if (index->type_bits & (UINT64_C(1) << (oid & 63))) {
        for (unsigned i = 0; i < index->count; ++i)
            if (index->rows[i].oid == oid) return index->rows[i].bids;
    }
    return NULL;
}

/* Return false before emitting any pairs if the optional index is unavailable
 * or the query exceeds its capacity. Bucket positions follow row-major order. */
static inline int gather_query_buckets(QueryBucketIndex *index, const FastGrid *g,
                                        uint16_t source, int32_t x0, int32_t y0,
                                        int32_t x1, int32_t y1) {
    if (g->cell_objs_disabled) return 0;
    index->count = 0;
    index->type_bits = 0;
    unsigned cell = 0;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x, ++cell) {
            if (cell >= QUERY_CELL_LIMIT) return 0;
            uint32_t id = cellmap_get(&g->all_cells, make_cell_key(0, x, y));
            if (!id) continue;
            if (id >= g->cell_objs_cap) return 0;
            const CellObjList *list = &g->cell_objs[id];
            for (uint32_t k = 0; k < list->count; ++k) {
                const CellObjRef *ref = &list->objs[k];
                uint16_t oid = ref->obj_id;
                if (g_col_mat[source][oid] != 2) continue;
                unsigned i = 0;
                while (i < index->count && index->rows[i].oid != oid) ++i;
                if (i == index->count) {
                    if (i == QUERY_TYPE_LIMIT) return 0;
                    index->rows[i] = (QueryBucketRow){.oid = oid};
                    ++index->count;
                    index->type_bits |= UINT64_C(1) << (oid & 63);
                }
                index->rows[i].bids[cell] = ref->obj_bid;
            }
        }
    }
    return 1;
}

static inline uint8_t collect_collision_pairs(
    FastGrid *g, void *instA, float rx0, float ry0, float rx1, float ry1,
    int32_t cx0, int32_t cy0, int32_t cx1, int32_t cy1, int *hit_count) {
    const __m128 extent = _mm_setr_ps(rx1, ry1, -rx0, -ry0);
    GRID_COUNT(queries, 1);
    void *objA_ptr = cinst_obj(instA);
    if (!objA_ptr) return 1;
    int32_t raw_a = cobj_id(objA_ptr);
    if (raw_a < 0 || raw_a >= MAX_OBJ_TYPES) return 1;
    uint16_t oidA = (uint16_t)raw_a;
    register_obj_type(oidA, objA_ptr);

    uint16_t n_all_targets = g_col_target_cnt[oidA];
    if (n_all_targets == 0) return 1;

    /* Preserve every bit of both independent generations. */
    uint64_t want_ver = ((uint64_t)g_col_mat_ver << 32) | g->active_obj_ver;
    if (__builtin_expect(g->cached_target_ver[oidA] != want_ver, 0)) {
        uint16_t ac = 0;
        uint8_t team_skip = 0;
        const uint16_t *all_t = g_col_targets[oidA];
        for (uint16_t t = 0; t < n_all_targets; t++) {
            uint16_t oidB = all_t[t];
            if (g->obj_flat[oidB].count > 0) {
                if (ac >= g->cached_target_cap[oidA]) {
                    uint16_t nc = g->cached_target_cap[oidA] ? (uint16_t)(g->cached_target_cap[oidA] * 2) : 16;
                    g->cached_targets[oidA] = (uint16_t *)realloc(g->cached_targets[oidA], (size_t)nc * sizeof(uint16_t));
                    g->cached_target_cap[oidA] = nc;
                }
                g->cached_targets[oidA][ac++] = oidB;
                team_skip |= g_team_skip[oidA][oidB];
            }
        }
        g->cached_target_cnt[oidA] = ac;
        g->cached_team_skip[oidA] = team_skip;
        g->cached_target_ver[oidA] = want_ver;
    }
    uint16_t n_targets = g->cached_target_cnt[oidA];
    static uint32_t verify_seq;
    int32_t first = -1;
    if (__builtin_expect(g_verify_instnum, 0) && (verify_seq++ & 255u) == 0)
        first = *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_COUNT;
    if (n_targets == 0 && first < 0) return 1;

    PairWriter writer = {*(ColPair **)(uintptr_t)ADDR_G_COLPAIR_PTR,
                         *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_COUNT,
                         *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_CAP};
    int32_t start = writer.count;
    uint32_t cur_stamp = *(const uint32_t *)(uintptr_t)ADDR_G_CURRENT_STAMP;
    if (__builtin_expect(!g->frame_cache_valid || g->frame_cache_stamp != cur_stamp, 0)) {
        g->frame_cache_stamp = cur_stamp;
        g->frame_cache_valid = 1;
        g->frame_slot_mask = combat_live_slot_mask();
        if (!++g->frame_cache_gen) {
            g->frame_cache_gen = 1;
            for (uint32_t bi = 1; bi < g->obj_cells.nbuckets; bi++) g->obj_cells.buckets[bi].team_gen = 0;
            for (uint32_t oi = 0; oi < MAX_OBJ_TYPES; oi++) {
                g->obj_flat[oi].team_gen = 0;
                g->obj_large[oi].team_gen = 0;
            }
        }
        memset(g->item_frame, 0, g->item_cnt);
    }
    uint32_t cache_gen = g->frame_cache_gen;

    const uint16_t *targets = g->cached_targets[oidA];
    int single_cell = (cx0 == cx1 && cy0 == cy1);
    int64_t query_cells = single_cell ? 1 : (int64_t)(cx1 - cx0 + 1) * (int64_t)(cy1 - cy0 + 1);

    /* Lazily fetch instA's live team & reflector state ONLY when a non-empty
     * candidate bucket for a team-skippable target type is actually reached. */
    TeamSkipCtx tctx = {
        g, instA, want_ver, oidA, rx0, ry0, rx1, ry1,
        g->cached_team_skip[oidA] ? 0 : -1,
        0, 0, -1, 0.0, 0
    };

    /* The index only replaces bucket lookups. Both paths use the same
     * emission policy, including flat-list order for small target types. */
    QueryBucketIndex index;
    int small_query = n_targets >= 3 && query_cells >= 1 && query_cells <= QUERY_CELL_LIMIT;
    int indexed = small_query && gather_query_buckets(&index, g, oidA, cx0, cy0, cx1, cy1);
    uint64_t possible = UINT64_MAX;
    if (!indexed && small_query) {
        possible = 0;
        for (int32_t cy = cy0; cy <= cy1; cy++)
            for (int32_t cx = cx0; cx <= cx1; cx++)
                possible |= g->cell_types[grid_type_index(cx, cy)];
    }
    for (uint16_t t = 0; t < n_targets; t++) {
        uint16_t oidB = targets[t];
        uint32_t flat_cnt = g->obj_flat[oidB].count;
        if (flat_cnt == 0) continue;
        uint8_t ts = g_team_skip[oidA][oidB];
        const uint32_t *bids = indexed ? query_bucket_ids(&index, oidB) : NULL;
        if (indexed && !bids && !g->obj_large[oidB].count) continue;

        /* If target object type has few instances (or query rect is huge), scan flat list directly */
        if (flat_cnt <= 16 || query_cells > 64 || query_cells <= 0 || (int64_t)flat_cnt <= query_cells * 2) {
            int do_team_skip = resolve_team_skip_for_target(&tctx, ts);
            scan_pair_list(g, &g->obj_flat[oidB], &writer, instA, cur_stamp, cache_gen,
                           do_team_skip, &tctx, extent, 0);
            continue;
        }

        /* Leave flat scans alone. Larger items have no individual cell bits. */
        if (!(possible & (UINT64_C(1) << (oidB & 63))) && !g->obj_large[oidB].count)
            continue;

        /* Spatial hash query for oidB — single-cell fast path avoids last_seen_gen writes! */
        int scan_cells = !indexed || bids != NULL;
        if (scan_cells && single_cell) {
            uint32_t bid = bids ? bids[0] : cellmap_get(&g->obj_cells, make_cell_key(oidB, cx0, cy0));
            if (bid) {
                CellBucket *b = &g->obj_cells.buckets[bid];
                if (b->count) {
                    int do_team_skip = resolve_team_skip_for_target(&tctx, ts);
                    scan_cell_bucket_single(g, b, &writer, instA, cur_stamp, cache_gen,
                                            do_team_skip, &tctx, extent, rx0, ry0, rx1, ry1);
                }
            }
        } else if (scan_cells) {
            int ci = 0;
            for (int32_t cy = cy0; cy <= cy1; cy++) {
                for (int32_t cx = cx0; cx <= cx1; cx++) {
                    uint32_t bid = bids ? bids[ci++] : cellmap_get(&g->obj_cells, make_cell_key(oidB, cx, cy));
                    if (!bid) continue;
                    CellBucket *b = &g->obj_cells.buckets[bid];
                    if (!b->count) continue;
                    const unsigned mask = (cx != cx0 ? 15u : 0u) | (cy != cy0 ? 240u : 0u);
                    const unsigned cell = grid_cell_tag(cx, cy) & mask;
                    int do_team_skip = resolve_team_skip_for_target(&tctx, ts);
                    scan_cell_bucket_multi(g, b, &writer, instA, cur_stamp, cache_gen,
                                           do_team_skip, &tctx, mask, cell, extent, rx0, ry0, rx1, ry1);
                }
            }
        }

        /* Also check large instances of oidB */
        if (__builtin_expect(g->all_large.count != 0, 0)) {
            CellBucket *lb = &g->obj_large[oidB];
            if (lb->count) {
                int do_team_skip = resolve_team_skip_for_target(&tctx, ts);
                scan_pair_list(g, lb, &writer, instA, cur_stamp, cache_gen, do_team_skip, &tctx, extent, 1);
            }
        }
    }
    if (writer.count != start) {
        GRID_COUNT(pairs, writer.count - start);
        *(int32_t *)(uintptr_t)ADDR_G_COLPAIR_COUNT = writer.count;
        *(uint32_t *)(uintptr_t)ADDR_G_OVERLAP_COUNTER += (uint32_t)(writer.count - start);
        if (hit_count) *hit_count += writer.count - start;
    }
    if (__builtin_expect(first >= 0, 0)) {
        if (tctx.state == 0 && g->cached_team_skip[oidA])
            resolve_team_skip_for_target(&tctx, g->cached_team_skip[oidA]);
        verify_pairs(g, instA, oidA, rx0, ry0, rx1, ry1, first, cur_stamp,
                     tctx.state > 0, tctx.var_team, tctx.teamA, tctx.allow_mask, tctx.check_b_refl);
    }
    return 1;
}
#endif
