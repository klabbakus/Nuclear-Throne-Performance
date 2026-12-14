/* Native microbenchmark. Include one implementation so both versions can be
 * compiled against this identical fixture with -I/path/to/version. */
#include "nt_fastcol.c"
#include <time.h>
#include <assert.h>

enum { N = 1024, DENSE = 48 };
static FakeRTree tree;
static _Alignas(16) uint8_t obj[3][512], inst[N + DENSE][560], room[512];
static void *get_event(void *p, int type, int id) { return id == 1 ? obj : NULL; }
static FakeRTree *get_tree(int idx) { return &tree; }
static void flush(void) {}
static uint8_t overlap(void *a, void *b) { abort(); }
static uint8_t point(void *i, int prec, float x, float y) {
    float *p = (float *)((uint8_t *)i + 0x128);
    return x >= p[0] && y >= p[1] && x <= p[2] && y <= p[3];
}
static void append(void *list, RValue *r) { ++*(unsigned *)list; }
static void add(int i, int id, float x, float y, float side) {
    *(int *)(obj[id] + 0x94) = id;
    *(void **)(inst[i] + 0x90) = obj[id];
    g_obj_by_id[id] = obj[id];
    (*cobj_rec_count(obj[id]))++;
    nodemap_put(obj[id], inst[i], 1, NULL, objvec_push(&g_obj_vecs[id], inst[i]));
    float box[] = {x, y, x + side, y + side};
    memcpy(inst[i] + 0x128, box, sizeof(box));
    fastgrid_insert(tree.grid, inst[i], x, y, x + side, y + side);
}
static double now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}
static void bench_updates(void) {
    const int offsets[] = {0, 4, CELL_SIZE};
    enum { STEPS = 1500 };
    for (int i = 0; i < N; i++)
        add(i, 1, (i % 32) * CELL_SIZE, (i / 32) * CELL_SIZE, 10);
    for (int trial = 0; trial < 8; trial++) {
        for (int mode = 0; mode < 3; mode++) {
            double begin = now_ns();
            for (int step = 1; step <= STEPS; step++) {
                for (int i = 0; i < N; i++) {
                    int k = (i * 187) % N;
                    float x = (k % 32) * CELL_SIZE + (step & 1) * offsets[mode];
                    float y = (k / 32) * CELL_SIZE;
                    fastgrid_remove(tree.grid, inst[k]);
                    fastgrid_insert(tree.grid, inst[k], x, y, x + 10, y + 10);
                }
            }
            double elapsed = now_ns() - begin;
            assert(tree.grid->obj_flat[1].count == N && !tree.grid->pending_inst);
            for (int i = 0; i < N; i++) {
                uint32_t id = imap_find(tree.grid, inst[i]);
                assert(id && tree.grid->items[id].inst == inst[i]);
                assert(tree.grid->cold[id].cx0 == i % 32 && tree.grid->cold[id].cy0 == i / 32);
            }
            if (trial) printf("%.2f%c", elapsed / (STEPS * N), mode == 2 ? '\n' : ' ');
        }
    }
}
int main(int argc, char **argv) {
    int count = 0, cap = N, stamp = 5, zero = 0, overlaps = 0;
    void *rp = room;
    ColPair pairs[N], *arr = pairs;
    ADDR_COBJ_FIND_EVENT = (uintptr_t)get_event;
    ADDR_G_CURRENT_STAMP = (uintptr_t)&stamp;
    ADDR_ON_RTREE_OVERLAP = (uintptr_t)overlap;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&arr;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    ADDR_G_PENDING1_CNT = ADDR_G_PENDING2_CNT = ADDR_G_MARKED_CNT = ADDR_G_DELAYED_DESTROY_CNT =
        (uintptr_t)&zero;
    ADDR_G_RUNROOM = (uintptr_t)&rp;
    ADDR_GET_RTREE = (uintptr_t)get_tree;
    ADDR_UPDATE_RTREE = (uintptr_t)flush;
    ADDR_DS_LIST_ADD_RVAL = (uintptr_t)append;
    ADDR_COLLISION_POINT = (uintptr_t)point;
    hook_rtree_ctor(&tree, 0);
    if (argc == 2 && !strcmp(argv[1], "--updates")) {
        bench_updates();
        fastgrid_destroy(tree.grid);
        return 0;
    }
    for (int i = 0; i < N; i++)
        add(i, 1, (i % 32) * 12, (i / 32) * 12, 48);
    for (int i = N; i < N + DENSE; i++)
        add(i, 2, 30, 30, 4);
    for (int trial = 0; trial < 8; trial++) {
        unsigned hits = 0, entries = 0, total = 0;
        double a = now_ns();
        for (unsigned i = 0; i < 1000000; i++) {
            float x = (i * 17) % 512, y = (i * 73) % 512;
            hits += hook_instance_position(NULL, 1, 1, 0, NULL, x, y) != NULL;
        }
        double b = now_ns();
        for (int i = 0; i < 50000; i++)
            hook_instance_position(NULL, 2, 1, 0, &entries, 32, 32);
        double c = now_ns();
        for (unsigned i = 0; i < 100000; i++) {
            int k = i % N;
            float rect[4];
            memcpy(rect, inst[k] + 0x128, sizeof(rect));
            count = 0;
            hook_rtree_search(&tree, NULL, rect, NULL, overlap, inst[k]);
            total += count;
        }
        double d = now_ns();
        assert(entries == DENSE * 50000);
        if (trial)
            printf("%.2f %.2f %.2f %u %u %u\n", (b - a) / 1000000, (c - b) / 50000, (d - c) / 100000, hits,
                   entries, total);
    }
    fastgrid_destroy(tree.grid);
}
