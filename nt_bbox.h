#ifndef NT_BBOX_H
#define NT_BBOX_H

#include <emmintrin.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

/* Fast path for GameMaker's CInstance::ComputeBBox + UpdateInstanceRTree.
 *
 * Eliminates the unconditional skeleton-mask / skeleton-animation checks,
 * redundant Sprite_Get calls, 8x isnan/isinf PLT calls, 4x lrint PLT calls,
 * and repeated cosf/sinf calls for shared/unchanged bullet angles (via an
 * exact-bit L1 direct-mapped cache). When FastGrid owns the instance's RTree,
 * fuses UpdateInstanceRTree directly into a prefetched FastGrid upsert instead
 * of doing separate RemoveRect + InsertRect round-trips.
 *
 * Any unusual state (GM profiler active, skeleton sprite/mask/anim, 9-slice
 * sprite, non-finite coordinates, or out-of-int32-range compat rounding) falls
 * back untouched to the original ComputeBBox trampoline. */

typedef void (*BBoxOrigFn)(void *inst, uint8_t update_rtree);
typedef void (*UpdateInstRTreeFn)(void *inst, const float *old_bbox);

typedef struct {
    uint32_t ang_bits; /* 0 = empty (0.0f / -0.0f never enter rotated path) */
    float    cos_v;
    float    sin_v;
} BBoxTrigEntry;

enum { BBOX_TRIG_CACHE_SIZE = 1024 };

typedef struct {
    BBoxOrigFn        orig_compute_bbox;
    UpdateInstRTreeFn orig_update_inst_rtree;
    const uint8_t    *prof_enabled;
    const int32_t    *sprite_count;
    void *const *const *sprite_array;
    const uint8_t    *compat_mode;
    void *const      *rtrees;
    const uint8_t    *always_in_rtree;
    const uint8_t    *physics_rtree_skip;
    int               fastgrid_active;
    BBoxTrigEntry     trig_cache[BBOX_TRIG_CACHE_SIZE];
} BBoxFastState;

static BBoxFastState g_bbox_fast;
static int disable_bbox_opt = 0;

/* The profiler bypass is mandatory. The three tree globals are optional
 * because a missing one delegates the entire tree update to the runner. */
static inline int bbox_symbols_ready(void) {
    return ADDR_COMPUTE_BBOX && ADDR_UPDATE_INST_RTREE && ADDR_G_PROF_ENABLED &&
           ADDR_G_SPRITE_COUNT && ADDR_G_SPRITE_ARRAY && ADDR_G_COLLISION_COMPAT_MODE;
}

static inline void *bbox_sprite_get(const BBoxFastState *st, int32_t idx) {
    if (idx < 0 || !st->sprite_count || !st->sprite_array) return NULL;
    if (idx >= *st->sprite_count) return NULL;
    void *const *arr = *st->sprite_array;
    return arr ? arr[idx] : NULL;
}

static inline int32_t bbox_round_sd_i32(float v) {
    /* Matches both Linux lrint((double)v) and Windows MSVC cvtsd2si under
     * the active MXCSR rounding mode, with zero PLT overhead. */
    return _mm_cvtsd_si32(_mm_set_sd((double)v));
}

static inline int bbox_in_i32_range(float v) {
    /* Stay comfortably below 2^31 so neither cvtsd2si nor (v - 1) can overflow. */
    return isfinite(v) && v > -2147483520.0f && v < 2147483520.0f;
}

static inline void bbox_trig_deg(BBoxFastState *st, float ang, float *out_cos, float *out_sin) {
    uint32_t bits;
    memcpy(&bits, &ang, sizeof(bits));
    uint32_t slot = ((bits * 2654435761u) >> 22) & (BBOX_TRIG_CACHE_SIZE - 1u);
    BBoxTrigEntry *e = &st->trig_cache[slot];
    if (__builtin_expect(e->ang_bits == bits, 1)) {
        *out_cos = e->cos_v;
        *out_sin = e->sin_v;
        return;
    }
    /* Exact float constants from runner .rodata/.rdata: 0x40490fdb / 0x43340000 */
    const float pi_f = 3.1415927410125732f;
    float rad = (ang * pi_f) / 180.0f;
    float c = cosf(rad);
    float s = sinf(rad);
    e->ang_bits = bits;
    e->cos_v = c;
    e->sin_v = s;
    *out_cos = c;
    *out_sin = s;
}

static inline int bbox_rtree_index(uint32_t flags) {
    if (flags & 0x4000000u) return 2;
    return (int)((flags >> 25) & 1u);
}

static inline FastGrid *bbox_peek_fastgrid(void *rt) {
    if (!rt) return NULL;
#ifdef _WIN32
    return rt_find_grid(rt);
#else
    return ((FakeRTree *)rt)->grid;
#endif
}

static inline FastGrid *bbox_acquire_fastgrid(void *rt) {
    if (!rt) return NULL;
#ifdef _WIN32
    return rt_get_or_create_grid(rt);
#else
    return ((FakeRTree *)rt)->grid;
#endif
}

static void hook_compute_bbox(void *inst, uint8_t update_rtree) {
    BBoxFastState *st = &g_bbox_fast;
    if (__builtin_expect(!inst, 0)) return;
    if (__builtin_expect(disable_bbox_opt || (st->prof_enabled && *st->prof_enabled), 0)) {
        st->orig_compute_bbox(inst, update_rtree);
        return;
    }

    uint8_t *p = (uint8_t *)inst;

    /* Bail to original if instance already holds a skeleton mask or animation. */
    if (__builtin_expect(*(void *const *)(p + 0xa8) != NULL ||
                         *(void *const *)(p + 0xa0) != NULL, 0)) {
        st->orig_compute_bbox(inst, update_rtree);
        return;
    }

    uint32_t flags = *(const uint32_t *)(p + 0xb8);

    /* Hide L3/DRAM latency of inst_map lookup while computing bbox math below. */
    FastGrid *prefetched_g = NULL;
    void *prefetched_rt = NULL;
    int fuse_update = update_rtree && st->fastgrid_active && st->rtrees &&
                      st->always_in_rtree && st->physics_rtree_skip;
    if (fuse_update) {
        prefetched_rt = st->rtrees[bbox_rtree_index(flags)];
        prefetched_g = bbox_peek_fastgrid(prefetched_rt);
        if (prefetched_g && prefetched_g->inst_map && prefetched_g->imap_cap) {
            uint32_t slot = (uint32_t)mix64((uintptr_t)inst) & (prefetched_g->imap_cap - 1u);
            __builtin_prefetch(&prefetched_g->inst_map[slot], 0, 1);
        }
    }

    int32_t mask_idx = *(const int32_t *)(p + 0x194);
    int32_t eff_idx  = (mask_idx >= 0) ? mask_idx : *(const int32_t *)(p + 0xc4);
    void *spr = bbox_sprite_get(st, eff_idx);

    float old_bbox[4];
    memcpy(old_bbox, p + 0x128, sizeof(old_bbox));

    float x = *(const float *)(p + 0xf4);
    float y = *(const float *)(p + 0xf8);

    if (__builtin_expect(!spr, 0)) {
        if (!isfinite(x) || !isfinite(y)) {
            st->orig_compute_bbox(inst, update_rtree);
            return;
        }
        float nb_arr[4] = { x, y, x, y };
        memcpy(p + 0x128, nb_arr, sizeof(nb_arr));
        *(uint32_t *)(p + 0xb8) = flags & ~(0x200u | 0x8u);
        return;
    }

    const uint8_t *sp = (const uint8_t *)spr;
    int32_t col_type = *(const int32_t *)(sp + 0xd4);
    int32_t spr_type = *(const int32_t *)(sp + 0xcc);
    void *nineslice  = *(void *const *)(sp + 0x78);
    if (__builtin_expect(col_type == 3 || spr_type == 2 ||
                         (nineslice && *((const uint8_t *)nineslice + 0x98) != 0), 0)) {
        st->orig_compute_bbox(inst, update_rtree);
        return;
    }

    float xs  = *(const float *)(p + 0xe0);
    float ys  = *(const float *)(p + 0xe4);
    float ang = *(const float *)(p + 0xe8);

    float sl = *(const float *)(sp + 0x90);
    float st_top = *(const float *)(sp + 0x94);
    float sr = *(const float *)(sp + 0x98);
    float sb = *(const float *)(sp + 0x9c);
    float xorig = (float)(*(const int32_t *)(sp + 0xac));
    float yorig = (float)(*(const int32_t *)(sp + 0xb0));

    /* A rotated min/max can silently discard a NaN endpoint. Check before
     * selecting corners so the original sees the unmodified instance. */
    if (__builtin_expect(!isfinite(sl) || !isfinite(st_top) || !isfinite(sr) ||
                         !isfinite(sb) || !isfinite(xs) || !isfinite(ys) ||
                         !isfinite(ang), 0)) {
        st->orig_compute_bbox(inst, update_rtree);
        return;
    }

    int compat = (st->compat_mode && *st->compat_mode != 0);
    float nl, nt, nr, nb;

    if (ang == 0.0f) {
        float w = (sr - sl) + 1.0f;
        float h = (sb - st_top) + 1.0f;
        nl = (sl - xorig) * xs + x;
        nr = nl + w * xs;
        if (compat) {
            if (!bbox_in_i32_range(nl) || !bbox_in_i32_range(nr)) {
                st->orig_compute_bbox(inst, update_rtree);
                return;
            }
            nl = (float)bbox_round_sd_i32(nl);
            nr = (float)bbox_round_sd_i32(nr);
        }
        if (nl > nr) { float t = nl; nl = nr; nr = t; }

        nt = (st_top - yorig) * ys + y;
        nb = nt + h * ys;
        if (compat) {
            if (!bbox_in_i32_range(nt) || !bbox_in_i32_range(nb)) {
                st->orig_compute_bbox(inst, update_rtree);
                return;
            }
            nt = (float)bbox_round_sd_i32(nt);
            nb = (float)bbox_round_sd_i32(nb);
        }
        if (nt > nb) { float t = nt; nt = nb; nb = t; }

        if (compat) {
            nr -= 1.0f;
            nb -= 1.0f;
        }
    } else {
        float xlo_s = (sl < sr) ? sl : sr;
        float xhi_s = (sl < sr) ? sr : sl;
        float xmin = (xlo_s - xorig) * xs;
        float xmax = ((xhi_s - xorig) + 1.0f) * xs;

        float ylo_s = (st_top < sb) ? st_top : sb;
        float yhi_s = (st_top < sb) ? sb : st_top;
        float ymin = (ylo_s - yorig) * ys;
        float ymax = ((yhi_s - yorig) + 1.0f) * ys;

        float c, s;
        bbox_trig_deg(st, ang, &c, &s);

        float ax0 = xmax * c;
        float ax1 = xmin * c;
        float bx0 = ymax * s;
        float bx1 = ymin * s;
        float ax_min = (ax1 > ax0) ? ax0 : ax1;
        float ax_max = (ax1 > ax0) ? ax1 : ax0;
        float bx_min = (bx1 > bx0) ? bx0 : bx1;
        float bx_max = (bx1 > bx0) ? bx1 : bx0;

        /* Match exact runner addition association: (x + ax) + bx */
        nl = (x + ax_min) + bx_min;
        nr = (x + ax_max) + bx_max;
        if (compat) {
            if (!bbox_in_i32_range(nl) || !bbox_in_i32_range(nr)) {
                st->orig_compute_bbox(inst, update_rtree);
                return;
            }
            nl = (float)bbox_round_sd_i32(nl);
            nr = (float)(bbox_round_sd_i32(nr) - 1);
        }

        float cy0 = ymax * c;
        float cy1 = ymin * c;
        float dy0 = xmax * s;
        float dy1 = xmin * s;
        float cy_min = (cy1 > cy0) ? cy0 : cy1;
        float cy_max = (cy1 > cy0) ? cy1 : cy0;
        float dy_min = (dy1 > dy0) ? dy0 : dy1;
        float dy_max = (dy1 > dy0) ? dy1 : dy0;

        /* Match exact runner subtraction association: (y + cy) - dy */
        nt = (y + cy_min) - dy_max;
        nb = (y + cy_max) - dy_min;
        if (compat) {
            if (!bbox_in_i32_range(nt) || !bbox_in_i32_range(nb)) {
                st->orig_compute_bbox(inst, update_rtree);
                return;
            }
            nt = (float)bbox_round_sd_i32(nt);
            nb = (float)(bbox_round_sd_i32(nb) - 1);
        }
    }

    if (__builtin_expect(!isfinite(nl) || !isfinite(nt) || !isfinite(nr) || !isfinite(nb), 0)) {
        st->orig_compute_bbox(inst, update_rtree);
        return;
    }

    float new_bbox[4] = { nl, nt, nr, nb };
    memcpy(p + 0x128, new_bbox, sizeof(new_bbox));

    uint32_t new_flags = (col_type == 1) ? (flags | 0x200u) : (flags & ~0x200u);
    new_flags &= ~0x8u;
    *(uint32_t *)(p + 0xb8) = new_flags;

    if (!update_rtree) return;

    /* Fast fused UpdateInstanceRTree when FastGrid owns the target RTree. */
    if (fuse_update) {
        if (!(new_flags & 0x8000u) && (new_flags & 0x100003u)) return;
        void *obj = *(void *const *)(p + 0x90);
        if (!obj) return;
        void *rt = prefetched_rt ? prefetched_rt : st->rtrees[bbox_rtree_index(new_flags)];
        if (__builtin_expect(!rt, 0)) {
            st->orig_update_inst_rtree(inst, old_bbox);
            return;
        }
        if (*((const uint8_t *)rt + 0x08) != 0) return; /* rt->searching */
        uint32_t obj_flags = *(const uint32_t *)((const uint8_t *)obj + 0x80);
        if (!(obj_flags & 0x10u)) return;
        if (!((obj_flags & 0x28u) || (new_flags & 0x20u) || *st->always_in_rtree)) return;
        if ((new_flags & 0x200000u) && *st->physics_rtree_skip) return;

        FastGrid *g = prefetched_g ? prefetched_g : bbox_acquire_fastgrid(rt);
        if (__builtin_expect(!g, 0)) {
            st->orig_update_inst_rtree(inst, old_bbox);
            return;
        }
#ifdef _WIN32
        *(void **)((uint8_t *)rt + 0x20) = &g_sentinel_root;
#endif

        float min_x = (nl < nr) ? nl : nr;
        float max_x = (nl < nr) ? nr : nl;
        float min_y = (nt < nb) ? nt : nb;
        float max_y = (nt < nb) ? nb : nt;
        fastgrid_insert(g, inst, min_x, min_y, max_x, max_y);
        *(uint32_t *)(p + 0xb8) = new_flags | 0x8000u;
        return;
    }

    st->orig_update_inst_rtree(inst, old_bbox);
}

#endif
