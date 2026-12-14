#ifndef NT_DENSE_H
#define NT_DENSE_H
#include <emmintrin.h>

/* Cache only full groups of 16 for crowded per-object cells. Build once
 * after the last edit, on the first search. Each lane follows bucket order.
 * Plain arrays keep this safe with allocators that only promise 8 alignment. */
typedef struct DenseBlock {
    float left[16], top[16], right[16], bottom[16];
    uint8_t origin[16];
} DenseBlock;

static int dense_enabled = 1;
enum { DENSE_MIN = 48 };

static __attribute__((noinline)) int build_dense(CellBucket *b, GridHot *items) {
    if (!b->blocks) {
        b->blocks = malloc((b->cap / 16) * sizeof(DenseBlock));
        if (!b->blocks) return 0;
    }
    for (unsigned k = 0; k < b->count/16; k++) {
        DenseBlock *block = b->blocks + k;
        for (int j = 0; j < 16; j += 4) {
            const uint32_t *ids = b->items + k*16 + j;
            __m128 a = _mm_loadu_ps(&items[ids[0]].min_x);
            __m128 c = _mm_loadu_ps(&items[ids[1]].min_x);
            __m128 d = _mm_loadu_ps(&items[ids[2]].min_x);
            __m128 e = _mm_loadu_ps(&items[ids[3]].min_x);
            _MM_TRANSPOSE4_PS(a, c, d, e);
            _mm_storeu_ps(block->left+j, a);
            _mm_storeu_ps(block->top+j, c);
            _mm_storeu_ps(block->right+j, d);
            _mm_storeu_ps(block->bottom+j, e);
            for (int i = 0; i < 4; i++) {
                block->origin[j+i] = items[ids[i]].origin;
                items[ids[i]].cached_bounds = 1;
            }
        }
    }
    GRID_COUNT(dense_rebuilt, b->count / 16 * 16);
    b->bounds_valid = 1;
    return 1;
}

static inline __m128i dense_reject(const DenseBlock *p, int j, __m128 l, __m128 t, __m128 r, __m128 b) {
    __m128 x = _mm_or_ps(_mm_cmpgt_ps(_mm_loadu_ps(p->left+j), r),
                         _mm_cmplt_ps(_mm_loadu_ps(p->right+j), l));
    __m128 y = _mm_or_ps(_mm_cmpgt_ps(_mm_loadu_ps(p->top+j), b),
                         _mm_cmplt_ps(_mm_loadu_ps(p->bottom+j), t));
    return _mm_castps_si128(_mm_or_ps(x, y));
}

/* Test bounds before fetching scattered instances. The remaining tail
 * uses the individual pair test, including when cache allocation failed. */
static __attribute__((noinline)) unsigned collect_dense(
        FastGrid *g, CellBucket *bucket, PairWriter *writer, void *instA,
        uint32_t stamp, int team_skip, int var_team, double team, uint8_t codeA,
        unsigned mask, unsigned cell, float x0, float y0, float x1, float y1) {
    GridHot *items = g->items;
    if (!bucket->bounds_valid && !build_dense(bucket, items)) return 0;
    __m128 l = _mm_set1_ps(x0), t = _mm_set1_ps(y0), r = _mm_set1_ps(x1), b = _mm_set1_ps(y1);
    __m128i axes = _mm_set1_epi8((char)mask), tag = _mm_set1_epi8((char)cell);
    unsigned groups = bucket->count / 16;
    GRID_COUNT(dense_tested, groups * 16);
    for (unsigned k = 0; k < groups; k++) {
        const DenseBlock *p = bucket->blocks + k;
        __m128i low = _mm_packs_epi32(dense_reject(p, 0, l,t,r,b), dense_reject(p, 4, l,t,r,b));
        __m128i high = _mm_packs_epi32(dense_reject(p, 8, l,t,r,b), dense_reject(p, 12, l,t,r,b));
        __m128i origins = _mm_loadu_si128((const __m128i *)p->origin);
        __m128i first = _mm_cmpeq_epi8(_mm_and_si128(origins, axes), tag);
        GRID_COUNT(duplicates, 16 - __builtin_popcount(_mm_movemask_epi8(first)));
        unsigned hits = _mm_movemask_epi8(_mm_andnot_si128(_mm_packs_epi16(low, high), first));
        GRID_COUNT(dense_passed, __builtin_popcount(hits));
        while (hits) {
            unsigned i = k*16 + __builtin_ctz(hits);
            hits &= hits-1;
            uint32_t id = bucket->items[i];
            const GridHot *it = items + id;
            void *instB = it->inst;
            if (instB == instA || item_is_stamped(g, id, instB, stamp)) continue;
            if (team_skip && item_same_team(g, id, it, team_skip, var_team, team, codeA)) continue;
            write_pair(writer, instA, instB);
        }
    }
    return groups * 16;
}
#endif
