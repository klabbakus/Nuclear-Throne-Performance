/* Compile with -I pointing at either version. Use the same positions and
 * stamps in both builds. Trial 0 checks order outside the timed batches. */
#include "nt_fastcol.c"
#include <time.h>
#include <assert.h>

enum { CAP = 32768 };
static _Alignas(16) uint8_t agents[CAP][560], object[512];
static ColPair pairs[CAP];
static uint32_t seed = 1234567;
static uint32_t sample(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}
static void *get_event(void *p, int type, int id) { return id == 1 ? object : NULL; }
static uint8_t overlap(void *a, void *b) { abort(); }
static double now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

int main(void) {
    int count = 0, cap = CAP, stamp = 5, overlaps = 0;
    ColPair *arr = pairs;
    ADDR_COBJ_FIND_EVENT = (uintptr_t)get_event;
    ADDR_G_CURRENT_STAMP = (uintptr_t)&stamp;
    ADDR_ON_RTREE_OVERLAP = (uintptr_t)overlap;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&arr;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    *(int *)(object + 0x94) = 1;

    /* Aligned large boxes, clustered enemies, small items with a larger
     * query, and uniformly distributed small boxes. */
    const int counts[] = {1024, 4096, CAP, CAP};
    const int areas[] = {1024, 288, 700, 1024};
    for (int m = 0; m < 4; ++m) {
        FakeRTree tree = {0};
        hook_rtree_ctor(&tree, 0);
        int n = counts[m], area = areas[m];
        for (int i = 0; i < n; ++i) {
            float x = (int)(sample() % area) - area/2;
            float y = (int)(sample() % area) - area/2;
            float side = m == 1 ? 12 + sample() % 18 : m == 2 ? 4 : 8;
            if (!m) { x = (i%32)*12; y = (i/32)*12; side = 48; }
            float box[] = {x, y, x + side, y + side};
            *(void **)(agents[i] + 0x90) = object;
            memcpy(agents[i] + 0x128, box, sizeof(box));
            if (i%3 == 1) *(int *)(agents[i] + 0x200) = stamp;
            fastgrid_insert(tree.grid, agents[i], x, y, x + side, y + side);
        }
        unsigned reference = 0;
        for (int trial = 0; trial < 6; ++trial) {
            unsigned hits = 0;
            uint64_t check = 0;
            int reps = trial ? 65536 : n;
            double start = now_ns();
            for (int i = 0; i < reps; ++i) {
                int k = (i*187) % n;
                float rect[4];
                memcpy(rect, agents[k] + 0x128, sizeof(rect));
                if (m == 2) { rect[2] += 12; rect[3] += 12; }
                count = 0;
                hook_rtree_search(&tree, NULL, rect, NULL, overlap, agents[k]);
                if (!trial) for (int j = 0; j < count; ++j)
                    check = 31*check + ((uintptr_t)pairs[j].instB - (uintptr_t)agents);
                hits += count;
            }
            double elapsed = now_ns() - start;
            if (!trial) reference = hits;
            else assert(hits == reference * (reps / n));
            printf("%d %d %.2f %u %llu\n", m, trial, elapsed / reps, hits, (unsigned long long)check);
        }
        fastgrid_destroy(tree.grid);
    }
}
