/* Exercise both platforms with a tiny runner fixture. No game process required. */
#include "../nt_fastcol.c"
#ifdef _WIN32
static _Alignas(16) uint8_t tree[128];
static void *get_tree(int idx) { return tree; }
static uint8_t point(void *i, float x, float y, uint8_t prec) { return 1; }
static uint8_t ellipse(void *i, float a, float b, float c, float d, uint8_t prec) { return 1; }
#else
static FakeRTree tree;
static FakeRTree *get_tree(int idx) { return &tree; }
static uint8_t point(void *i, int prec, float x, float y) { return 1; }
static uint8_t ellipse(void *i, int prec, float a, float b, float c, float d) { return 1; }
#endif
#include <assert.h>

enum { HITS = 257 };
static _Alignas(16) uint8_t obj[6][512], inst[2 * HITS + 4][560], room[512];
static CListNode nodes[2 * HITS + 4];
static FastGrid *grid;
static unsigned adds;
static void *seen[HITS];
static void *event(void *p, int type, int id) { return p == obj[1] && id == 2 ? obj : NULL; }
static uint8_t overlap(void *a, void *b) { abort(); }
static void bind_instance(int i, int id) {
    *(int *)(obj[id] + 0x94) = id;
    *(void **)(inst[i] + 0x90) = obj[id];
    g_obj_by_id[id] = obj[id];
    nodes[i].inst = inst[i];
    CListNode *tail = *cobj_rec_tail(obj[id]);
    nodes[i].prev = tail;
    if (tail) tail->next = &nodes[i];
    else *cobj_rec_head(obj[id]) = &nodes[i];
    *cobj_rec_tail(obj[id]) = &nodes[i];
    (*cobj_rec_count(obj[id]))++;
    nodemap_put(obj[id], inst[i], 1, &nodes[i], objvec_push(&g_obj_vecs[id], inst[i]));
}
static void flush(void) {}
static void append(void *list, RValue *r) {
    assert(list == seen && adds < HITS);
    for (unsigned i = 0; i < adds; i++)
        assert(seen[i] != r->ptr);
    seen[adds++] = r->ptr;
}
static int32_t getobj(const RValue *args, int idx) { return 5; }
static void move_instance(void) {
    fastgrid_remove(grid, inst[1]);
    fastgrid_insert(grid, inst[1], 100, 100, 110, 110);
}
static void search(void) {
#ifdef _WIN32
    fastgrid_search_core(grid, 0, 0, 10, 10, NULL, overlap, inst[0]);
#else
    float rect[] = {0, 0, 10, 10};
    hook_rtree_search(&tree, NULL, rect, NULL, overlap, inst[0]);
#endif
}
static void *resize_pairs(void *ptr, size_t size, const char *file, int line, int unk) {
    void *result = realloc(ptr, size);
    assert(result);
    return result;
}
static void test_pair_order(void) {
    /* Start with one previously committed pair. Force multiple growths and
     * check the preexisting entry, input order and nonzero counter offsets. */
    ColPair *arr = malloc(sizeof(ColPair));
    arr[0] = (ColPair){inst[1], inst[0]};
    int count = 1, cap = 1, hits = 7;
    uint32_t overlaps = 3;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&arr;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    ADDR_YYREALLOC = (uintptr_t)resize_pairs;
    for (int i = 0; i < 200; i++) {
        /* Use fresh pointers, independent of the object-list fixtures. */
        static _Alignas(16) uint8_t extra[200][560];
        *(void **)(extra[i] + 0x90) = obj[2];
        fastgrid_insert(grid, extra[i], 1, 1, 6, 6);
    }
    collect_collision_pairs(grid, inst[0], 0, 0, 10, 10, 0, 0, 0, 0, &hits);
    assert(count == 201 && hits == 207 && overlaps == 203 && cap >= count);
    assert(arr[0].instA == inst[1] && arr[0].instB == inst[0]);
    const CellBucket *flat = &grid->obj_flat[2];
    assert(flat->count == 201);
    for (int i = 0; i < 200; i++) {
        assert(arr[i + 1].instA == inst[0]);
        assert(arr[i + 1].instB == grid->items[flat->items[i + 1]].inst);
    }
    free(arr);
}
/* Reference the old row-major visitation rule with a fresh seen array.
 * This intentionally knows nothing about packed cell coordinates or SIMD. */
static void test_grid_order(void) {
    enum { N = 240 };
    static _Alignas(16) uint8_t targets[N][560];
    FastGrid *g = fastgrid_create();
    ColPair pairs[N], *out = pairs;
    int count, cap = N;
    uint32_t overlaps = 0;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&out;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = 0; i < N; ++i) {
            *(void **)(targets[i] + 0x90) = obj[2];
            *(uint32_t *)(targets[i] + 0x200) = i % 9 == 0 ? 5 : 0;
            float x = ((i*13 + pass*3) % 39 - 20) * CELL_SIZE;
            float y = ((i*3 + pass) % 5 - 2) * CELL_SIZE - 0.25f;
            float width = i % 19 == 0 ? 16*CELL_SIZE : (i%16)*CELL_SIZE;
            float height = i % 4 == 0 ? CELL_SIZE : 0;
            if (pass) fastgrid_remove(g, targets[i]);
            fastgrid_insert(g, targets[i], x, y, x + width, y + height);
        }
        for (int col = -21; col < 23; ++col) {
            for (int w = 1; w <= 16; ++w) {
                int row = (col+w)%3 - 1, rows = w%4 + 1;
                float l = col*CELL_SIZE, t = row*CELL_SIZE;
                float r = l + w*CELL_SIZE - 1, b = t + rows*CELL_SIZE - 1;
                count = 0;
                collect_collision_pairs(g, inst[0], l, t, r, b, col, row, col+w-1, row+rows-1, NULL);
                int seen[N+1] = {0}, expected = 0;
                for (int k = 0; k <= w*rows; ++k) {
                    const CellBucket *bucket = &g->obj_large[2];
                    if (k < w*rows) {
                        uint32_t bid = cellmap_get(&g->obj_cells, make_cell_key(2, col+k%w, row+k/w));
                        if (!bid) continue;
                        bucket = &g->obj_cells.buckets[bid];
                    }
                    for (uint32_t slot = 0; slot < bucket->count; ++slot) {
                        uint32_t id = bucket->items[slot];
                        const GridHot *it = &g->items[id];
                        if (seen[id]++ || !aabb_overlaps(it, l, t, r, b) || cinst_stamp(it->inst) == 5)
                            continue;
                        assert(expected < count && out[expected].instA == inst[0]);
                        assert(out[expected++].instB == it->inst);
                    }
                }
                assert(expected == count);
            }
        }
    }
    fastgrid_destroy(g);
    /* Include touching edges, signed zeros, infinities and unordered lanes. */
    const float values[] = {-INFINITY, -1, -0.0f, 0, 1, INFINITY, NAN};
    for (int i = 0; i < 7; ++i)
        for (int j = 0; j < 7; ++j) {
            GridHot it = {.min_x = values[i], .min_y = values[j], .max_x = values[j], .max_y = values[i]};
            for (int k = 0; k < 7; ++k) {
                float v = values[k];
                assert((!pair_separated(&it, _mm_setr_ps(v, v, -v, -v))) == aabb_overlaps(&it, v, v, v, v));
            }
        }
}

static void test_cell_types(void) {
    enum { TYPES = 4, PER_TYPE = 24, N = TYPES * PER_TYPE };
    static _Alignas(16) uint8_t agents[N][560], types[TYPES][512];
    const uint16_t ids[TYPES] = {10, 11, 74, 12};
    FastGrid *g = fastgrid_create();
    ColPair pairs[N], *out = pairs;
    int count, cap = N;
    uint32_t overlaps = 0;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&out;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    g_col_target_cnt[1] = TYPES;
    ++g_col_mat_ver;
    for (int j = 0; j < TYPES; ++j) {
        *(int *)(types[j] + 0x94) = ids[j];
        g_obj_ptrs[ids[j]] = types[j];
        g_col_targets[1][j] = ids[j];
        g_col_mat[1][ids[j]] = 2;
    }
    /* Type 74 aliases type 10. Type 12 only overlaps via a large item.
     * Move the others across zero and across the folded cell boundary. */
    for (int pass = 0; pass < 3; ++pass) {
        float boxes[N][4];
        for (int i = 0; i < N; ++i) {
            int j = i / PER_TYPE;
            *(void **)(agents[i]+0x90) = types[j];
            int x = (int[]){-1, 0, 63, 24}[j] + i % PER_TYPE + pass;
            if (i == N - 1) x = -8;
            float *b = boxes[i];
            b[0] = x * CELL_SIZE; b[1] = -1;
            b[2] = b[0] + (x == -8 ? 32 * CELL_SIZE : 1); b[3] = 0;
            if (pass) fastgrid_remove(g, agents[i]);
            fastgrid_insert(g, agents[i], b[0], b[1], b[2], b[3]);
        }
        for (int col = -2; col < 91; ++col) for (int w = 1; w <= 2; ++w) {
            float l = col * CELL_SIZE, r = (col+w)*CELL_SIZE-1;
            count = 0;
            collect_collision_pairs(g, inst[0], l, w-2, r, 0, col, w-2, col+w-1, 0, NULL);
            int expected = 0;
            for (int i = 0; i < N; ++i) {
                if (boxes[i][0] > r || boxes[i][2] < l) continue;
                assert(expected < count && pairs[expected++].instB == agents[i]);
            }
            assert(count == expected);
        }
    }
    fastgrid_destroy(g);
}

static void test_masks(void) {
    /* Pigeonhole principle guarantees a collision independent of ASLR. */
    static uint8_t masks[MASK_META_CAP + 1][16];
    static _Alignas(16) uint8_t a[256], b[256];
    uint8_t *first[MASK_META_CAP] = {0}, *ma = NULL, *mb = NULL;
    for (int i = 0; i <= MASK_META_CAP; i++) {
        masks[i][0] = 0x81;
        size_t k = get_mask_meta(masks[i], 1, 8, 1) - g_mask_meta;
        if (first[k]) {
            ma = first[k];
            mb = masks[i];
            break;
        }
        first[k] = masks[i];
    }
    assert(ma && mb);
    mb[0] = 255;
    memset(g_mask_meta, 0, sizeof g_mask_meta);
    *(uint8_t **)(a + 0x48) = ma;
    *(uint8_t **)(b + 0x48) = mb;
    *(float *)(a + 0x98) = 7;
    *(int *)(a + 0xa0) = *(int *)(b + 0xa0) = 1;
    float ba[] = {0, 0, 7, 0};
    for (int i = 0; i < 8; i++) {
        float bb[] = {i, 0, i, 0};
        int hit = hook_precise_collision(a, 0, ba, 0, 0, 1, 1, 0, b, 0, bb, i, 0, 1, 1, 0);
        assert(hit == (i == 0 || i == 7));
    }
}
static void test_lists(void) {
    for (int i = 0; i < HITS; i++) {
        bind_instance(i + 2, 3);
        fastgrid_insert(grid, inst[i + 2], 62, 62, 66, 66);
        int j = HITS + i + 2;
        bind_instance(j, 4);
        float box[] = {62, 62, 66, 66};
        memcpy(inst[j] + 0x128, box, sizeof(box));
    }
    g_is_static_tile[4] = 1;
    g_verify_instnum = 1;
    for (int oid = 3; oid <= 4; oid++) {
        adds = 0;
#ifdef _WIN32
        hook_collision_point(NULL, 64, 64, oid, 1, 0, seen);
#else
        hook_instance_position(NULL, oid, 1, 0, seen, 64, 64);
#endif
        assert(adds == HITS);
    }
    adds = 0;
    SpatialQuery q = {
        .ellipse = 1, .oid = 3, .layer = -1, .list = seen, .x1 = 60, .y1 = 60, .x2 = 68, .y2 = 68};
    assert(spatial_query(&q) && adds == HITS);
    g_verify_instnum = 0;
}
static void test_scalar_order(void) {
    SpatialQuery warm = {.oid=3, .layer=-1, .x1=66, .y1=66, .x2=66, .y2=66};
    assert(spatial_query(&warm) && warm.result == inst[2]);
    assert(warm.single && warm.single->ordered && warm.single->order_known);
    // Relocate the oldest instance out and back, moving it to the last
    // bucket slot while preserving its place in the runner's recursive list.
    fastgrid_remove(grid, inst[2]);
    fastgrid_insert(grid, inst[2], 500, 500, 510, 510);
    fastgrid_remove(grid, inst[2]);
    fastgrid_insert(grid, inst[2], 62, 62, 66, 66);
    for (int ellipse = 0; ellipse <= 1; ellipse++) {
        SpatialQuery q = {.oid=3, .layer=-1, .ellipse=ellipse, .x1=66, .y1=66, .x2=66, .y2=66};
        SpatialQuery exclude = q, dirty = q, missing = q;
        assert(spatial_query(&q) && q.result == inst[2]);
        exclude.notme = 1;
        exclude.self = inst[2];
        assert(spatial_query(&exclude) && exclude.result == inst[3]);
        g_obj_vecs[3].dirty = 1;
        assert(!spatial_query(&dirty));
        g_obj_vecs[3].dirty = 0;
        nodemap_update_vidx(obj[3], inst[2], UINT32_MAX);
        assert(!spatial_query(&missing));
        nodemap_update_vidx(obj[3], inst[2], 0);
    }
    SpatialQuery boundary = {.oid=3, .layer=-1, .x1=64, .y1=64, .x2=64, .y2=64};
    assert(spatial_query(&boundary) && boundary.result == inst[2] && !boundary.single);
}
static void test_distance(void) {
    int a = 2 * HITS + 2, b = a + 1;
    bind_instance(a, 5);
    bind_instance(b, 5);
    float box[] = {20, 0, 21, 1};
    memcpy(inst[b] + 0x128, box, sizeof(box));
    RValue rv = {0};
    g_is_static_tile[5] = 1;
    hook_distance_to_object(&rv, inst[0], NULL, 1, NULL);
    assert(rv.val == 0);
    *(uint32_t *)(inst[a] + 0xb8) = 1;
    hook_distance_to_object(&rv, inst[0], NULL, 1, NULL);
    assert(rv.val == 20);
    *(uint32_t *)(inst[b] + 0xb8) = 1;
    hook_distance_to_object(&rv, inst[0], NULL, 1, NULL);
    assert(rv.val == 1000000);
}

static void test_bounds_updates(void) {
    // Includes both sides of zero, exact cell boundaries and subpixel input.
    for (int i = -65536; i <= 65536; i++) {
        float v = i / 16.0f;
        assert(coord_to_cell(v) == (int32_t)floorf(v / CELL_SIZE));
        assert(bbox_coord_to_cell(v) == (int32_t)floorf(v / (1 << BBOX_CELL_SHIFT)));
    }
    assert(coord_to_cell(NAN) == 0 && coord_to_cell(INFINITY) == 0);
    assert(coord_to_cell(-1.1e7f) == 0 && coord_to_cell(1.1e7f) == 0);
    void *p = inst[0];
    uint32_t id = imap_find(grid, p);
    const uint32_t ver = grid->active_obj_ver;
    fastgrid_remove(grid, p);
    fastgrid_insert(grid, p, 0, 0, 10, 10);
    assert(!grid->pending_inst && imap_find(grid, p) == id && grid->active_obj_ver == ver);
    fastgrid_remove(grid, p);
    fastgrid_insert(grid, p, 0.25f, 0, 10, 10);
    assert(grid->items[id].min_x == 0.25f && grid->active_obj_ver == ver);
    // Geometry alone must never suppress a solid-layer change.
    *(uint32_t *)(inst[0]+0xb8) = 0x20;
    fastgrid_remove(grid, p);
    fastgrid_insert(grid, p, 0.25f, 0, 10, 10);
    assert(grid->items[imap_find(grid,p)].is_solid);
    *(uint32_t *)(inst[0]+0xb8) = 0;
    fastgrid_remove(grid, p);
    fastgrid_insert(grid, p, -0.5f, 0, 10, 10);
    assert(grid->cold[imap_find(grid,p)].cx0 == -1);
    fastgrid_remove(grid, p);
    fastgrid_insert(grid, p, 0, 0, 10, 10);
#ifdef NT_GRID_DIAGNOSTICS
    GridStats stats;
    nt_take_grid_stats_v5(&stats);
    assert(stats.unchanged == 1 && stats.same_cells == 1 && stats.reinserts == 5);
    assert(stats.queries == 2 && stats.pairs == 1);
    nt_take_grid_stats_v5(&stats);
    assert(stats.inserts == 0 && stats.reinserts == 0 && stats.pairs == 0);
#endif
    // Keep the mapping through large-list and object-type changes, even for
    // an insert without a preceding remove. A real deletion must release it.
    uint32_t free_before = grid->free_cnt;
    *(void **)(inst[0] + 0x90) = obj[3];
    fastgrid_insert(grid, p, 0, 0, 4096, 4096);
    assert(imap_find(grid, p) == id && grid->all_large.count == 1);
    assert(!grid->obj_flat[1].count && grid->obj_flat[3].count == 2);
    fastgrid_remove(grid, p);
    *(void **)(inst[0] + 0x90) = obj[1];
    fastgrid_insert(grid, p, 0, 0, 10, 10);
    assert(imap_find(grid, p) == id && !grid->all_large.count);
    assert(grid->obj_flat[1].count == 1 && grid->obj_flat[3].count == 1);
    assert(grid->free_cnt == free_before);
    fastgrid_remove(grid, p);
    fastgrid_flush_pending(grid);
    assert(!imap_find(grid, p) && grid->free_cnt == free_before + 1);
    fastgrid_insert(grid, p, 0, 0, 10, 10);
    assert(imap_find(grid, p) == id && grid->free_cnt == free_before);
}

static unsigned forwarded;
static void *last_self, *last_other;
static void record_event(void *self, void *other) {
    ++forwarded;
    last_self = self;
    last_other = other;
}

static void test_combat(void) {
    _Alignas(16) uint8_t a[560] = {0}, b[560] = {0};
    void *base[] = {"EnemyBullet1", NULL}, *child[] = {"EnemyBullet2", base};
    void *target[] = {"enemy", NULL};
    *(void **)(a + 0x90) = child;
    *(void **)(b + 0x90) = target;
    RValue x = {.val = 1}, y = {.val = 1};
    YYVarBucket av[8] = {[3] = {.key = 3, .val = &x}};
    YYVarBucket bv[8] = {[3] = {.key = 11}, [4] = {.key = 3, .val = &y}};
    YYVarsMap ma = {8, 1, 7, 6, av}, mb = {8, 2, 7, 6, bv};
    *(void **)(a + 0x48) = &ma;
    *(void **)(b + 0x48) = &mb;
    int32_t slot = 2;
    double epsilon = 1e-5;
    combat_size_slot = combat_team_slot = &slot;
    combat_epsilon = &epsilon;
    original_bullet_hit = original_enemy_contact = record_event;
    /* A team key can wrap to zero and move again as the map grows. */
    slot = 6;
    av[7] = (YYVarBucket){.key=7, .val=&x};
    bv[7] = (YYVarBucket){.key=15};
    bv[0] = (YYVarBucket){.key=7, .val=&y};
    combat_bullet_hit(a, b);
    bv[1] = bv[0];
    bv[0] = (YYVarBucket){.key=23};
    combat_bullet_hit(a, b);
    assert(!forwarded);
    y.val = 4;
    combat_bullet_hit(a, b);
    y.val = 1;
    bv[1].key = 0;
    combat_bullet_hit(a, b);
    assert(forwarded == 2);
    forwarded = 0;
    slot = 2;
    combat_bullet_hit(a, b);
    assert(!forwarded);
    x.val = 2;  /* reflection between events */
    combat_bullet_hit(a, b);
    assert(forwarded == 1 && last_self == a && last_other == b);
    x.val = 1;
    *(uint32_t *)(b + 0xb8) = 0x20;
    combat_bullet_hit(a, b);
    *(uint32_t *)(b + 0xb8) = 0;
    child[1] = NULL;
    combat_bullet_hit(a, b);
    child[1] = base;
    combat_bullet_hit(b, a);
    y.kind = 7;
    combat_bullet_hit(a, b);
    y.kind = 0;
    bv[4].val = NULL;
    combat_bullet_hit(a, b);
    bv[4].val = &y;
    x.val = y.val = INFINITY;
    combat_bullet_hit(a, b);
    assert(forwarded == 7);

    forwarded = 0;
    x.val = 3; y.val = 1;
    combat_enemy_contact(a, b);
    assert(!forwarded);
    combat_enemy_contact(b, a);
    assert(forwarded == 1 && last_self == b && last_other == a);
    x.val = 1;
    combat_enemy_contact(a, b);
    combat_enemy_contact(b, a);
    memset(combat_defer, 0, sizeof(combat_defer));
    x.val = 1.000001;
    combat_enemy_contact(a, b);
    epsilon = 1e-8;
    /* The failed lookup only defers checks. Original dispatch stays live. */
    for (int i = 0; i < 15; i++) combat_enemy_contact(a, b);
    assert(forwarded == 19);
    combat_enemy_contact(a, b);
    assert(forwarded == 19);
    *(void **)(b + 0x90) = child;
    combat_enemy_contact(a, b);
    *(void **)(b + 0x90) = target;
    y.kind = 7;
    combat_enemy_contact(a, b);
    memset(combat_defer, 0, sizeof(combat_defer));
    y.kind = 0;
    mb.buckets = NULL;
    combat_enemy_contact(a, b);
    memset(combat_defer, 0, sizeof(combat_defer));
    mb.buckets = bv;
    slot = -1;
    combat_enemy_contact(a, b);
    assert(forwarded == 23);
#ifdef NT_GRID_DIAGNOSTICS
    GridStats stats;
    nt_take_grid_stats_v5(&stats);
    assert(stats.eb2_calls == 10 && stats.eb2_skips == 3);
    assert(stats.contact_calls == 25 && stats.contact_skips == 2);
#endif
    original_bullet_hit = original_enemy_contact = NULL;
    combat_size_slot = combat_team_slot = NULL;
    combat_epsilon = NULL;
}

static uint8_t test_truth(const RValue *v) { return v->i32 != 0; }
static uint64_t step_keys[8];
static int step_count;
static RValue *test_add(void *self, void *other, RValue *out, int argc, int id, RValue **args) {
    assert(self && other && argc == 2 && id == 12 && args[0]->kind == 15 && args[1]->kind == 10);
    assert(step_count < 8);
    step_keys[step_count++] = args[1]->i64;
    return out;
}

static void test_step_order(void) {
    _Alignas(16) uint8_t frame[1536] = {0}, actors[7][256] = {{0}};
    uint8_t *base = frame + 768;
    SWithIterator *it = (SWithIterator *)base;
    void **self = (void **)(base + STEP_SELF), **other = (void **)(base + STEP_OTHER);
    int slot = 12;
    step_dispatch = (StepDispatch){.add = &slot, .truth = test_truth, .invoke = test_add};
    void *seq[] = {NULL, actors[6], actors[5], actors[4], actors[3], actors[2], actors[1]};
    *it = (SWithIterator){.buf = seq, .cur = seq + 7};
    *self = actors[0];
    *other = frame;
    for (int i = 0; i < 7; i++) {
        *(int *)(actors[i] + 0xbc) = 100000 + i;
        *(int *)(actors[i] + 0xc0) = i == 2 || i == 4 ? 8 : 7;
    }
    *(RValue *)(base + STEP_LIST) = (RValue){.kind=15, .i64=0x2000001000002c4LL};
    *(RValue *)(base + STEP_INDEX) = (RValue){.kind=15, .i64=0x100000000000007LL};
    *(RValue *)(base + STEP_FLAG) = (RValue){.kind=7, .i32=1};
    *(RValue *)(base + STEP_PACKED) = (RValue){.kind=10, .i64=(19LL<<32) + 100000};
    step_begin(it);
    assert(step_next(it, self, other) && *self == actors[2]);
    assert(step_count == 1 && step_keys[0] == (19ULL<<32) + 100001);
    *(RValue *)(base + STEP_INDEX) = (RValue){.kind=15, .i64=0x100000000000008LL};
    *(RValue *)(base + STEP_FLAG) = (RValue){.kind=7};
    assert(!step_next(it, self, other));
    assert(step_count == 4 && step_keys[1] == (19ULL<<32) + 100003);
    assert(step_keys[2] == (19ULL<<32) + 100005 && step_keys[3] == (19ULL<<32) + 100006);
    /* A new pass must delegate the first encounter of type 7 again. */
    step_pass = UINT32_MAX;
    step_begin(it);
    it->cur = seq + 7;
    *self = actors[2];
    assert(step_next(it, self, other) && *self == actors[1] && step_count == 4);
    /* Unknown local type and a different frame both fall back. */
    *(RValue *)(base + STEP_FLAG) = (RValue){.kind=5};
    assert(step_next(it, self, other) && *self == actors[2]);
    assert(step_next(it, self, self) && *self == actors[3]);
    step_dispatch = (StepDispatch){0};
    step_iter = NULL;
}

static void test_dense_changes(void) {
    enum { N = 132 };
    static _Alignas(16) uint8_t actors[N][560];
    FastGrid *g = fastgrid_create();
    ColPair pairs[N], *out = pairs;
    int count, cap = N;
    uint32_t overlaps = 0;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&out;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    for (int i = 0; i < N; i++) {
        *(void **)(actors[i] + 0x90) = obj[2];
        fastgrid_insert(g, actors[i], 1, 1, 4, 4);
        if (i < 59) continue;
        count = 0;
        collect_collision_pairs(g, inst[0], 4, 4, 8, 8, 0, 0, 0, 0, NULL);
        assert(count == i+1);
        for (int j = 0; j <= i; j++) assert(out[j].instB == actors[j]);
    }
    CellBucket *bucket = &g->obj_cells.buckets[cellmap_get(&g->obj_cells, make_cell_key(2, 0, 0))];
    assert(bucket->bounds_valid && bucket->blocks);
    fastgrid_remove(g, actors[7]);
    fastgrid_insert(g, actors[7], 10, 10, 12, 12);
    assert(!bucket->bounds_valid);
    count = 0;
    collect_collision_pairs(g, inst[0], 4, 4, 8, 8, 0, 0, 0, 0, NULL);
    assert(count == N-1 && out[7].instB == actors[8]);
    fastgrid_remove(g, actors[1]);
    fastgrid_flush_pending(g);
    assert(!bucket->bounds_valid);
    count = 0;
    collect_collision_pairs(g, inst[0], 4, 4, 8, 8, 0, 0, 0, 0, NULL);
    assert(count == N-2 && out[1].instB == actors[N-1]);
    fastgrid_destroy(g);
}

#ifdef _WIN32
static void *test_alloc(size_t bytes, const char *file, int line, uint8_t zero) { return calloc(1, bytes); }
static void test_free(void *p, int unused) { free(p); }
#endif
static void test_singleton_with(void) {
#ifdef _WIN32
    ADDR_YYALLOC = (uintptr_t)test_alloc;
    ADDR_YYFREE = (uintptr_t)test_free;
#endif
    void *self = room, *other = obj[1];
    RValue target = {.kind = 15, .i64 = INT64_C(0x100000000000001)};
    SWithIterator first, nested;
    ObjVec *v = &g_obj_vecs[1];
    assert(v->len == 1 && v->items[0] == inst[0]);
    uint32_t *flags = (uint32_t *)(inst[0] + 0xb8);
    uint32_t saved = *flags;
    *flags = 4;
    assert(hook_with_iter_new(&first, &self, &other, &target) == 1);
    assert(self == inst[0] && other == room && first.buf && !first.buf[0]);
    assert(hook_with_iter_new(&nested, &self, &other, &target) == 1);
    assert(self == inst[0] && other == inst[0] && nested.buf && !nested.buf[0]);
#ifdef _WIN32
    assert(nested.buf != first.buf);
#else
    assert(first.buf == &g_single_null_sentinel && nested.buf == first.buf);
#endif
    v->items[0] = NULL;
    assert(!iter_next(&nested, &self));
    hook_with_iter_del(&nested, &self, &other);
    assert(self == inst[0] && other == room && !iter_next(&first, &self));
    hook_with_iter_del(&first, &self, &other);
    assert(self == room && other == obj[1]);
    assert(!hook_with_iter_new(&first, &self, &other, &target) && !first.buf);
    v->items[0] = inst[0];
    *flags = 5;
    assert(!hook_with_iter_new(&first, &self, &other, &target) && !first.buf);
    assert(self == room && other == obj[1]);
    *flags = saved;
}

/* ---- Independent bullet broad-phase, reflection, override, CCode & replacement fixtures ---- */
static void fake_eb4_fn(void *a, void *b)     { (void)a; (void)b; }
static void fake_idpd_fn(void *a, void *b)    { (void)a; (void)b; }
static void fake_foreign_fn(void *a, void *b) { (void)a; (void)b; }

static void *eb2_ev_parent, *eb2_ev_child, *eb2_ev_b4, *eb2_ev_idpd, *eb2_ev_refl;
static void *eb2_changed_base;
/* Native-shaped GameMaker YYC CCode + YYGMLFunc fixtures so the production decoder
 * runs across every bullet regression test. */
static _Alignas(16) uint8_t eb2_code_shared[176], eb2_code_b4[176], eb2_code_idpd[176];
static _Alignas(16) uint8_t eb2_code_b4_override[176], eb2_code_par_override[176], eb2_code_replaced_b4[176];
static void *eb2_func_eb1[3], *eb2_func_b4[3], *eb2_func_idpd[3];
static void *eb2_func_b4_ov[3], *eb2_func_par_ov[3], *eb2_func_rep_b4[3];
static void *eb2_cevent_parent[2], *eb2_cevent_child[2], *eb2_cevent_b4[2], *eb2_cevent_idpd[2];
static void *eb2_cevent_b4_override[2], *eb2_cevent_par_override[2], *eb2_cevent_eb2_override[2], *eb2_cevent_replaced[2];
static int eb2_b4_has_event = 1;
static int eb2_hitme_id = 202;

static void init_mock_ccode(uint8_t *ccode, void **func_entry, const char *name, void *fn) {
    memset(ccode, 0, 176);
    func_entry[0] = (void *)name;
    func_entry[1] = fn;
    func_entry[2] = NULL;
    *(int32_t *)(ccode + 0x10) = 1;          /* m_kind = YYC */
    *(void **)(ccode + 0x90)   = func_entry; /* m_pFunc */
    *(int32_t *)(ccode + 0x9c) = 0;          /* m_flags = event (not script) */
}

static void *eb2_find_event(void *p, int type, int id) {
    if (type != 4) return NULL;
    if (p == eb2_ev_b4 && p && p == eb2_changed_base && (id == eb2_hitme_id || id == 212))
        return eb2_cevent_replaced;
    if (p == eb2_ev_b4 && id == 210) return eb2_b4_has_event ? eb2_cevent_b4_override : NULL;
    if (p == eb2_ev_parent && id == 211) return eb2_cevent_par_override;
    if (p == eb2_ev_child  && id == 211) return eb2_cevent_eb2_override;
    if (p == eb2_ev_parent && (id == eb2_hitme_id || id == 212)) return eb2_cevent_parent;
    if (p == eb2_ev_child  && (id == eb2_hitme_id || id == 212)) return eb2_cevent_child;
    if (p == eb2_ev_b4     && (id == eb2_hitme_id || id == 212)) return eb2_b4_has_event ? eb2_cevent_b4 : NULL;
    if (p == eb2_ev_idpd   && (id == eb2_hitme_id || id == 212)) return eb2_cevent_idpd;
    if (p == eb2_ev_refl && (id == 200 || id == 201 || id == 204 || id == 205 ||
                             id == 220 || id == 221 || id == 224 || id == 225))
        return eb2_ev_refl;
    return NULL;
}
static int32_t eb2_var_slot(const char *name) { return !strcmp(name, "team") ? 2 : -1; }

static int replay_target_hits = 0;
static void replay_record_hit(void *self, void *other) {
    (void)self; (void)other;
    replay_target_hits++;
}

static void dispatch_replay_pair(void *a, void *b, void *proj, void *refl, void *target,
                                 RValue *proj_team, int *reflected) {
    if ((a == proj && b == refl) || (a == refl && b == proj)) {
        proj_team->val = 2.0; /* Slash reflects bullet to player team */
        (*reflected)++;
    } else if ((a == proj && b == target) || (a == target && b == proj)) {
        double tp = 0.0, tt = 0.0;
        if (!cinst_get_real_var(proj, 2, &tp) || !cinst_get_real_var(target, 2, &tt) ||
            !isfinite(tp) || !isfinite(tt) || tp != tt) {
            replay_record_hit(proj, target);
        }
    }
}

typedef struct {
    uintptr_t find_ev, find_var, cp_ptr, cp_cnt, cp_cap, ov_cnt, stamp;
    int32_t team_cache;
    int verify_instnum;
    CombatEvent orig_bh, eb4_hit, idpd_hit;
    const double *eps;
    uint8_t bmask;
    int use_ccode;
    const uintptr_t *fn_slot[3];
} BulletTestEnv;

/* Shared base object definitions for OIDs 200..205 across independent bullet tests. */
static _Alignas(16) uint8_t bt_o_parent[512], bt_o_eb2[512], bt_o_hitme[512], bt_o_refl[512], bt_o_b4[512], bt_o_idpd[512];

static void bullet_init_base_objs(void) {
    memset(bt_o_parent, 0, sizeof(bt_o_parent)); memset(bt_o_eb2, 0, sizeof(bt_o_eb2));
    memset(bt_o_hitme, 0, sizeof(bt_o_hitme));   memset(bt_o_refl, 0, sizeof(bt_o_refl));
    memset(bt_o_b4, 0, sizeof(bt_o_b4));         memset(bt_o_idpd, 0, sizeof(bt_o_idpd));
    *(const char **)bt_o_parent = "EnemyBullet1"; *(int32_t *)(bt_o_parent + 0x94) = 200;
    *(const char **)bt_o_eb2    = "EnemyBullet2"; *(void **)(bt_o_eb2 + 8) = bt_o_parent; *(int32_t *)(bt_o_eb2 + 0x94) = 201;
    *(const char **)bt_o_hitme  = "hitme";        *(int32_t *)(bt_o_hitme + 0x94) = 202;
    *(const char **)bt_o_refl   = "Slash";        *(int32_t *)(bt_o_refl + 0x94) = 203;
    *(const char **)bt_o_b4     = "EnemyBullet4"; *(int32_t *)(bt_o_b4 + 0x94) = 204;
    *(const char **)bt_o_idpd   = "IDPDBullet";   *(int32_t *)(bt_o_idpd + 0x94) = 205;
    eb2_hitme_id = 202;
    eb2_ev_parent = bt_o_parent; eb2_ev_child = bt_o_eb2;
    eb2_ev_b4 = bt_o_b4; eb2_ev_idpd = bt_o_idpd; eb2_ev_refl = bt_o_refl;
}

static void reset_obj_registry(void) {
    memset(g_obj_ptrs, 0, sizeof(g_obj_ptrs));
    g_known_obj_cnt = 0;
    rebuild_obj_registry();
}

static void bullet_env_enter(BulletTestEnv *s, ColPair **arr, int32_t *count, int32_t *cap,
                             int32_t *stamp, int32_t *overlaps, const double *eps) {
    s->find_ev = ADDR_COBJ_FIND_EVENT; s->find_var = ADDR_FIND_VAR_SLOT;
    s->cp_ptr = ADDR_G_COLPAIR_PTR; s->cp_cnt = ADDR_G_COLPAIR_COUNT;
    s->cp_cap = ADDR_G_COLPAIR_CAP; s->ov_cnt = ADDR_G_OVERLAP_COUNTER;
    s->stamp = ADDR_G_CURRENT_STAMP; s->team_cache = g_var_team_id_cached;
    s->verify_instnum = g_verify_instnum;
    s->orig_bh = original_bullet_hit; s->eb4_hit = combat_eb4_hit; s->idpd_hit = combat_idpd_hit;
    s->eps = combat_epsilon; s->bmask = combat_bullet_mask; s->use_ccode = combat_use_ccode;
    memcpy(s->fn_slot, combat_fn_slot, sizeof(s->fn_slot));

    reset_obj_registry();
    bullet_init_base_objs();
    init_mock_ccode(eb2_code_shared,       eb2_func_eb1,    "EB1_hitme",    (void *)record_event);
    init_mock_ccode(eb2_code_b4,           eb2_func_b4,     "EB4_hitme",    (void *)fake_eb4_fn);
    init_mock_ccode(eb2_code_idpd,         eb2_func_idpd,   "IDPD_hitme",   (void *)fake_idpd_fn);
    init_mock_ccode(eb2_code_b4_override,  eb2_func_b4_ov,  "EB4_custom",   (void *)fake_foreign_fn);
    init_mock_ccode(eb2_code_par_override, eb2_func_par_ov, "EB1_override", (void *)fake_foreign_fn);
    init_mock_ccode(eb2_code_replaced_b4,  eb2_func_rep_b4, "EB4_replaced", (void *)fake_foreign_fn);

    eb2_cevent_parent[0]       = eb2_code_shared;
    eb2_cevent_child[0]        = eb2_code_shared;
    eb2_cevent_b4[0]           = eb2_code_b4;
    eb2_cevent_idpd[0]         = eb2_code_idpd;
    eb2_cevent_b4_override[0]  = eb2_code_b4_override;
    eb2_cevent_par_override[0] = eb2_code_par_override;
    eb2_cevent_eb2_override[0] = eb2_code_par_override;
    eb2_cevent_replaced[0]     = eb2_code_replaced_b4;
    eb2_b4_has_event = 1;
    eb2_changed_base = NULL;

    ADDR_COBJ_FIND_EVENT = (uintptr_t)eb2_find_event;
    ADDR_FIND_VAR_SLOT   = (uintptr_t)eb2_var_slot;
    ADDR_G_COLPAIR_PTR   = (uintptr_t)arr;
    ADDR_G_COLPAIR_COUNT = (uintptr_t)count;
    ADDR_G_COLPAIR_CAP   = (uintptr_t)cap;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)overlaps;
    ADDR_G_CURRENT_STAMP = (uintptr_t)stamp;
    g_var_team_id_cached = -2;
    original_bullet_hit  = record_event;
    combat_eb4_hit       = fake_eb4_fn;
    combat_idpd_hit      = fake_idpd_fn;
    combat_epsilon       = eps;
    combat_use_ccode     = 1;
    combat_reset_fn_slots();
}

static void bullet_env_leave(const BulletTestEnv *s) {
    g_verify_instnum = s->verify_instnum;
    ADDR_COBJ_FIND_EVENT = s->find_ev; ADDR_FIND_VAR_SLOT = s->find_var;
    ADDR_G_COLPAIR_PTR = s->cp_ptr; ADDR_G_COLPAIR_COUNT = s->cp_cnt;
    ADDR_G_COLPAIR_CAP = s->cp_cap; ADDR_G_OVERLAP_COUNTER = s->ov_cnt;
    ADDR_G_CURRENT_STAMP = s->stamp; g_var_team_id_cached = s->team_cache;
    original_bullet_hit = s->orig_bh; combat_eb4_hit = s->eb4_hit; combat_idpd_hit = s->idpd_hit;
    combat_epsilon = s->eps; combat_bullet_mask = s->bmask; combat_use_ccode = s->use_ccode;
    memcpy(combat_fn_slot, s->fn_slot, sizeof(combat_fn_slot));
}

static void test_eb2_broadphase(void) {
    /* Production mask must start disabled (0) until explicitly validated. */
    assert(combat_bullet_mask == 0);
    bullet_init_base_objs();

    static _Alignas(16) uint8_t i_eb2[560], i_same[560], i_diff[560], i_solid[560], i_refl[560];
    memset(i_eb2, 0, sizeof(i_eb2)); memset(i_same, 0, sizeof(i_same));
    memset(i_diff, 0, sizeof(i_diff)); memset(i_solid, 0, sizeof(i_solid)); memset(i_refl, 0, sizeof(i_refl));
    RValue t1 = {.val = 1.0}, t2 = {.val = 2.0};
    YYVarBucket b1[4] = {[3] = {.key = 3, .val = &t1}};
    YYVarBucket b2[4] = {[3] = {.key = 3, .val = &t2}};
    YYVarsMap m1 = {4, 1, 3, 2, b1}, m2 = {4, 1, 3, 2, b2};
    *(void **)(i_eb2 + 0x90)   = bt_o_eb2;   *(void **)(i_eb2 + 0x48)   = &m1;
    *(void **)(i_same + 0x90)  = bt_o_hitme; *(void **)(i_same + 0x48)  = &m1;
    *(void **)(i_diff + 0x90)  = bt_o_hitme; *(void **)(i_diff + 0x48)  = &m2;
    *(void **)(i_solid + 0x90) = bt_o_hitme; *(void **)(i_solid + 0x48) = &m1; *(uint32_t *)(i_solid + 0xb8) = 0x20u;
    *(void **)(i_refl + 0x90)  = bt_o_refl;

    ColPair pairs[16], *arr = pairs;
    int32_t count = 0, cap = 16, stamp = 5, overlaps = 0;
    double eps = 1e-5;
    BulletTestEnv env;
    bullet_env_enter(&env, &arr, &count, &cap, &stamp, &overlaps, &eps);

    FastGrid *g = fastgrid_create();
    fastgrid_insert(g, i_eb2, 0, 0, 10, 10);
    fastgrid_insert(g, i_same, 0, 0, 10, 10);
    fastgrid_insert(g, i_diff, 0, 0, 10, 10);
    fastgrid_insert(g, i_solid, 0, 0, 10, 10);

    /* With default combat_bullet_mask == 0, nothing is skipped early. */
    g_verify_instnum = 1;
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 3);

    /* Explicitly enable validated bullet families in the fixture. */
    combat_bullet_mask = BULLET_MASK_ALL;
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 2 && !g->eb2_refl_active);
    assert((pairs[0].instB == i_diff && pairs[1].instB == i_solid) ||
           (pairs[0].instB == i_solid && pairs[1].instB == i_diff));

    /* Distant reflector (200,200) does not touch i_eb2: still skipped from both sides. */
    fastgrid_insert(g, i_refl, 200, 200, 210, 210);
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 2 && g->eb2_refl_active);
    count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 0);

    /* Overlapping reflector disables broad-phase skip from BOTH query directions. */
    fastgrid_remove(g, i_refl);
    fastgrid_insert(g, i_refl, 5, 5, 15, 15);
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 4 && g->eb2_refl_active);
    count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == i_eb2);

    /* Removing the reflector re-enables skip; disabling original_bullet_hit disables skip. */
    fastgrid_remove(g, i_refl);
    fastgrid_flush_pending(g);
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 2 && !g->eb2_refl_active);
    original_bullet_hit = NULL;
    count = 0;
    collect_collision_pairs(g, i_eb2, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 3);
    original_bullet_hit = record_event;

    /* Uniform same-team bucket (>=8 items) skips on repeated visits, breaks on reflector/near/NaN/flip. */
    static _Alignas(16) uint8_t swarm[8][560];
    memset(swarm, 0, sizeof(swarm));
    for (int i = 0; i < 8; i++) {
        *(void **)(swarm[i] + 0x90) = bt_o_eb2;
        *(void **)(swarm[i] + 0x48) = &m1;
        fastgrid_insert(g, swarm[i], 0, 0, 10, 10);
    }
    stamp++;
    for (int pass = 0; pass < 3; pass++) {
        count = 0;
        collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 0);
    }
    fastgrid_insert(g, i_refl, 0, 0, 10, 10);
    for (int pass = 0; pass < 3; pass++) {
        count = 0;
        collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 9);
    }
    fastgrid_remove(g, i_refl);
    fastgrid_flush_pending(g);

    /* Exact finite equality: 1.0 vs 1.000001 must NOT be rejected at eps=1e-8 or 1e-5. */
    RValue t_near = {.val = 1.000001}, t_nan = {.val = NAN}, t_big = {.val = 500.0};
    YYVarBucket b_near[4] = {[3] = {.key = 3, .val = &t_near}};
    YYVarBucket b_nan[4]  = {[3] = {.key = 3, .val = &t_nan}};
    YYVarBucket b_big[4]  = {[3] = {.key = 3, .val = &t_big}};
    YYVarsMap m_near = {4, 1, 3, 2, b_near}, m_nan = {4, 1, 3, 2, b_nan}, m_big = {4, 1, 3, 2, b_big};
    *(void **)(swarm[0] + 0x48) = &m_near;
    eps = 1e-8; stamp++; count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == swarm[0]);
    eps = 1e-5; stamp++; count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == swarm[0]);

    *(void **)(swarm[0] + 0x48) = &m_nan; *(void **)(i_same + 0x48) = &m_nan;
    stamp++; count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 9);
    *(void **)(swarm[0] + 0x48) = &m_big; *(void **)(i_same + 0x48) = &m_big;
    stamp++; count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 8);
    *(void **)(i_same + 0x48) = &m1; *(void **)(swarm[0] + 0x48) = &m2;
    stamp++; count = 0;
    collect_collision_pairs(g, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == swarm[0]);

    fastgrid_destroy(g);
    bullet_env_leave(&env);
}

/* Exercise ALL 4 projectile types under BOTH natural emission orders (target-before-reflector
 * and reflector-before-target), comparing ordered pairs and callback outcomes between shortcut
 * enabled vs disabled, plus forced reflector-first replay. */
static void test_bullet_reflection_orders(void) {
    ColPair pairs[16], *arr = pairs;
    int32_t count = 0, cap = 16, stamp = 20, overlaps = 0;
    double eps = 1e-5;
    BulletTestEnv env;
    bullet_env_enter(&env, &arr, &count, &cap, &stamp, &overlaps, &eps);
    combat_bullet_mask = BULLET_MASK_ALL;

    RValue t1 = {.val = 1.0};
    YYVarBucket b1[4] = {[3] = {.key = 3, .val = &t1}};
    YYVarsMap m1 = {4, 1, 3, 2, b1};

    /* Order 1 uses OIDs 200..205 (target 202 registered before reflector 203).
     * Order 2 uses fresh OIDs 220..225 where reflector 223 is registered BEFORE target 222! */
    static _Alignas(16) uint8_t o2_par[512], o2_eb2[512], o2_hitme[512], o2_refl[512], o2_b4[512], o2_idpd[512];
    memset(o2_par, 0, sizeof(o2_par)); memset(o2_eb2, 0, sizeof(o2_eb2));
    memset(o2_hitme, 0, sizeof(o2_hitme)); memset(o2_refl, 0, sizeof(o2_refl));
    memset(o2_b4, 0, sizeof(o2_b4)); memset(o2_idpd, 0, sizeof(o2_idpd));
    *(const char **)o2_par   = "EnemyBullet1"; *(int32_t *)(o2_par + 0x94)   = 220;
    *(const char **)o2_eb2   = "EnemyBullet2"; *(void **)(o2_eb2 + 8) = o2_par; *(int32_t *)(o2_eb2 + 0x94) = 221;
    *(const char **)o2_hitme = "hitme";        *(int32_t *)(o2_hitme + 0x94) = 222;
    *(const char **)o2_refl  = "Slash";        *(int32_t *)(o2_refl + 0x94)  = 223;
    *(const char **)o2_b4    = "EnemyBullet4"; *(int32_t *)(o2_b4 + 0x94)    = 224;
    *(const char **)o2_idpd  = "IDPDBullet";   *(int32_t *)(o2_idpd + 0x94)  = 225;

    for (int order = 0; order < 2; order++) {
        void *bullet_objs[4];
        void *o_hitme, *o_refl;
        if (order == 0) {
            eb2_hitme_id = 202;
            eb2_ev_parent = bt_o_parent; eb2_ev_child = bt_o_eb2;
            eb2_ev_b4 = bt_o_b4; eb2_ev_idpd = bt_o_idpd; eb2_ev_refl = bt_o_refl;
            /* Explicitly register target BEFORE reflector to exercise target-first emission order. */
            register_obj_type(202, bt_o_hitme);
            register_obj_type(203, bt_o_refl);
            bullet_objs[0] = bt_o_parent; bullet_objs[1] = bt_o_eb2;
            bullet_objs[2] = bt_o_b4;     bullet_objs[3] = bt_o_idpd;
            o_hitme = bt_o_hitme; o_refl = bt_o_refl;
        } else {
            eb2_hitme_id = 222;
            eb2_ev_parent = o2_par; eb2_ev_child = o2_eb2;
            eb2_ev_b4 = o2_b4; eb2_ev_idpd = o2_idpd; eb2_ev_refl = o2_refl;
            /* Explicitly register reflector BEFORE target to exercise reflector-first emission order. */
            register_obj_type(223, o2_refl);
            register_obj_type(222, o2_hitme);
            bullet_objs[0] = o2_par; bullet_objs[1] = o2_eb2;
            bullet_objs[2] = o2_b4;  bullet_objs[3] = o2_idpd;
            o_hitme = o2_hitme; o_refl = o2_refl;
        }

        static _Alignas(16) uint8_t i_same[560], i_refl[560], proj[560];
        memset(i_same, 0, sizeof(i_same)); memset(i_refl, 0, sizeof(i_refl));
        *(void **)(i_same + 0x90) = o_hitme; *(void **)(i_same + 0x48) = &m1;
        *(void **)(i_refl + 0x90) = o_refl;

        for (int bi = 0; bi < 4; bi++) {
            FastGrid *gb = fastgrid_create();
            memset(proj, 0, sizeof(proj));
            RValue pteam = {.val = 1.0};
            YYVarBucket pb[4] = {[3] = {.key = 3, .val = &pteam}};
            YYVarsMap pm = {4, 1, 3, 2, pb};
            *(void **)(proj + 0x90) = bullet_objs[bi];
            *(void **)(proj + 0x48) = &pm;
            fastgrid_insert(gb, proj, 0, 0, 10, 10);
            fastgrid_insert(gb, i_same, 0, 0, 10, 10);

            /* Without reflector: skipped when enabled, emitted when disabled. */
            combat_bullet_mask = BULLET_MASK_ALL; stamp++; count = 0;
            collect_collision_pairs(gb, proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            assert(count == 0);
            combat_bullet_mask = 0; stamp++; count = 0;
            collect_collision_pairs(gb, proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            assert(count == 1 && pairs[0].instB == i_same);

            /* With overlapping reflector: compare EXACT ordered pairs and emitted-order callback
             * outcomes between shortcut enabled and shortcut disabled! */
            fastgrid_insert(gb, i_refl, 0, 0, 10, 10);
            ColPair en_pairs[4], dis_pairs[4];
            int en_cnt, dis_cnt, en_hits, dis_hits, refl_cnt;

            pteam.val = 1.0;
            combat_bullet_mask = BULLET_MASK_ALL; stamp++; count = 0;
            collect_collision_pairs(gb, proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            en_cnt = count; memcpy(en_pairs, pairs, (size_t)en_cnt * sizeof(ColPair));
            pteam.val = 1.0; refl_cnt = 0; replay_target_hits = 0;
            for (int k = 0; k < en_cnt; k++)
                dispatch_replay_pair(en_pairs[k].instA, en_pairs[k].instB, proj, i_refl, i_same, &pteam, &refl_cnt);
            en_hits = replay_target_hits;
            assert(en_cnt == 2 && refl_cnt == 1);

            pteam.val = 1.0;
            combat_bullet_mask = 0; stamp++; count = 0;
            collect_collision_pairs(gb, proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            dis_cnt = count; memcpy(dis_pairs, pairs, (size_t)dis_cnt * sizeof(ColPair));
            pteam.val = 1.0; refl_cnt = 0; replay_target_hits = 0;
            for (int k = 0; k < dis_cnt; k++)
                dispatch_replay_pair(dis_pairs[k].instA, dis_pairs[k].instB, proj, i_refl, i_same, &pteam, &refl_cnt);
            dis_hits = replay_target_hits;

            /* Enabled and disabled must emit IDENTICAL ordered pairs and callback outcomes! */
            assert(en_cnt == dis_cnt && en_hits == dis_hits);
            for (int k = 0; k < en_cnt; k++)
                assert(en_pairs[k].instA == dis_pairs[k].instA && en_pairs[k].instB == dis_pairs[k].instB);
            if (order == 0) {
                /* Target registered before reflector: emitted order fires target first (0 hits),
                 * while forced reflector-first replay verifies the target receives the hit. */
                assert(en_pairs[0].instB == i_same && en_pairs[1].instB == i_refl && en_hits == 0);
                pteam.val = 1.0; refl_cnt = 0; replay_target_hits = 0;
                dispatch_replay_pair(en_pairs[1].instA, en_pairs[1].instB, proj, i_refl, i_same, &pteam, &refl_cnt);
                dispatch_replay_pair(en_pairs[0].instA, en_pairs[0].instB, proj, i_refl, i_same, &pteam, &refl_cnt);
                assert(refl_cnt == 1 && replay_target_hits == 1);
            } else {
                /* Reflector registered before target: natural emitted order already fires reflection first! */
                assert(en_pairs[0].instB == i_refl && en_pairs[1].instB == i_same && en_hits == 1);
            }

            /* Direction B: same-team target queries projectile while reflector overlaps projectile. */
            pteam.val = 1.0;
            combat_bullet_mask = BULLET_MASK_ALL; stamp++; count = 0;
            collect_collision_pairs(gb, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            assert(count == 1 && pairs[0].instB == proj);
            pteam.val = 1.0; refl_cnt = 0; replay_target_hits = 0;
            dispatch_replay_pair(proj, i_refl, proj, i_refl, i_same, &pteam, &refl_cnt);
            dispatch_replay_pair(pairs[0].instA, pairs[0].instB, proj, i_refl, i_same, &pteam, &refl_cnt);
            assert(refl_cnt == 1 && replay_target_hits == 1);

            fastgrid_destroy(gb);
        }
    }
    eb2_hitme_id = 202;
    eb2_ev_parent = bt_o_parent; eb2_ev_child = bt_o_eb2;
    eb2_ev_b4 = bt_o_b4; eb2_ev_idpd = bt_o_idpd; eb2_ev_refl = bt_o_refl;
    bullet_env_leave(&env);
}

/* Verify target-specific overrides, inherited parent overrides, replaced base events,
 * per-family validation masks, and real CCode->m_pFunc->fn identity verification. */
static void test_bullet_overrides_and_ccode(void) {
    ColPair pairs[16], *arr = pairs;
    int32_t count = 0, cap = 16, stamp = 60, overlaps = 0;
    double eps = 1e-5;
    BulletTestEnv env;
    bullet_env_enter(&env, &arr, &count, &cap, &stamp, &overlaps, &eps);
    combat_bullet_mask = BULLET_MASK_ALL;

    RValue t1 = {.val = 1.0};
    YYVarBucket b1[4] = {[3] = {.key = 3, .val = &t1}};
    YYVarsMap m1 = {4, 1, 3, 2, b1};

    static _Alignas(16) uint8_t o_custom[512], o_inh_ov[512], o_normal[512];
    static _Alignas(16) uint8_t i_custom[560], i_inh_ov[560], i_normal[560], b4_proj[560], eb2_proj[560];
    memset(o_custom, 0, sizeof(o_custom)); memset(o_inh_ov, 0, sizeof(o_inh_ov)); memset(o_normal, 0, sizeof(o_normal));
    memset(i_custom, 0, sizeof(i_custom)); memset(i_inh_ov, 0, sizeof(i_inh_ov)); memset(i_normal, 0, sizeof(i_normal));
    memset(b4_proj, 0, sizeof(b4_proj));   memset(eb2_proj, 0, sizeof(eb2_proj));
    *(const char **)o_custom = "CustomTarget";            *(void **)(o_custom + 8) = bt_o_hitme; *(int32_t *)(o_custom + 0x94) = 210;
    *(const char **)o_inh_ov = "InheritedOverrideTarget"; *(void **)(o_inh_ov + 8) = bt_o_hitme; *(int32_t *)(o_inh_ov + 0x94) = 211;
    *(const char **)o_normal = "NormalEnemy";             *(void **)(o_normal + 8) = bt_o_hitme; *(int32_t *)(o_normal + 0x94) = 212;
    *(void **)(i_custom + 0x90) = o_custom; *(void **)(i_custom + 0x48) = &m1;
    *(void **)(i_inh_ov + 0x90) = o_inh_ov; *(void **)(i_inh_ov + 0x48) = &m1;
    *(void **)(i_normal + 0x90) = o_normal; *(void **)(i_normal + 0x48) = &m1;
    *(void **)(b4_proj  + 0x90) = bt_o_b4;  *(void **)(b4_proj  + 0x48) = &m1;
    *(void **)(eb2_proj + 0x90) = bt_o_eb2; *(void **)(eb2_proj + 0x48) = &m1;

    /* 1. Distinct forward override (EnemyBullet4 -> CustomTarget 210): never skipped. */
    FastGrid *gc = fastgrid_create();
    fastgrid_insert(gc, b4_proj, 0, 0, 10, 10);
    fastgrid_insert(gc, i_custom, 0, 0, 10, 10);
    assert(!same_event_code(gm_find_event(bt_o_b4, 4, 202), gm_find_event(bt_o_b4, 4, 210)));
    for (int dir = 0; dir < 2; dir++) {
        for (int enabled = 0; enabled < 2; enabled++) {
            combat_bullet_mask = enabled ? BULLET_MASK_ALL : 0;
            stamp++; count = 0;
            collect_collision_pairs(gc, dir ? i_custom : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
            assert(count == 1 && pairs[0].instB == (dir ? b4_proj : i_custom));
        }
    }
    combat_bullet_mask = BULLET_MASK_ALL;
    fastgrid_destroy(gc);

    /* 2. Inherited parent override (EnemyBullet1 -> EnemyBullet2 -> 211): never skipped. */
    FastGrid *gi = fastgrid_create();
    fastgrid_insert(gi, eb2_proj, 0, 0, 10, 10);
    fastgrid_insert(gi, i_inh_ov, 0, 0, 10, 10);
    assert(!same_event_code(gm_find_event(bt_o_parent, 4, 202), gm_find_event(bt_o_eb2, 4, 211)));
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gi, dir ? i_inh_ov : eb2_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 1 && pairs[0].instB == (dir ? eb2_proj : i_inh_ov));
    }
    fastgrid_destroy(gi);

    /* 3. Ordinary child hitme (212): skipped when validated, emitted if family bit cleared. */
    FastGrid *gn = fastgrid_create();
    fastgrid_insert(gn, b4_proj, 0, 0, 10, 10);
    fastgrid_insert(gn, eb2_proj, 0, 0, 10, 10);
    fastgrid_insert(gn, i_normal, 0, 0, 10, 10);
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gn, dir ? i_normal : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 0);
    }
    combat_bullet_mask = BULLET_MASK_EB1;
    stamp++; count = 0;
    collect_collision_pairs(gn, i_normal, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == b4_proj);
    combat_bullet_mask = BULLET_MASK_ALL;
    /* In-place YYGMLFunc->fn edit is detected on the next DoCollision pass in both directions. */
    eb2_func_b4[1] = (void *)fake_foreign_fn;
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gn, dir ? i_normal : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 1 && pairs[0].instB == (dir ? b4_proj : i_normal));
    }
    eb2_func_b4[1] = (void *)fake_eb4_fn;
    fastgrid_destroy(gn);

    /* 4. Real YYC CCode->m_pFunc->fn validation path (including invalid kinds/flags/VM/in-place mutation). */
    static _Alignas(16) uint8_t mock_ccode[176];
    void *mock_func[3] = { "fn", NULL, NULL };
    void *mock_ev[2] = { mock_ccode, NULL };
    combat_reset_fn_slots();
    combat_use_ccode = 1;
    original_bullet_hit = record_event;
    combat_eb4_hit = fake_eb4_fn;
    combat_idpd_hit = fake_idpd_fn;
    memset(mock_ccode, 0, sizeof(mock_ccode));
    *(int32_t *)(mock_ccode + 0x10) = 1;           /* m_kind = YYC */
    *(void **)(mock_ccode + 0x90)   = mock_func;   /* m_pFunc */
    *(int32_t *)(mock_ccode + 0x9c) = 0;           /* m_flags = event (not script) */

    mock_func[1] = (void *)combat_bullet_hit;
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB1)  == BULLET_MASK_EB1);
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB2)  == BULLET_MASK_EB1);
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4)  == 0);
    mock_func[1] = (void *)original_bullet_hit;
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB2)  == BULLET_MASK_EB1);
    mock_func[1] = (void *)fake_eb4_fn;
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4)  == BULLET_MASK_EB4);
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB1)  == 0);
    mock_func[1] = (void *)fake_idpd_fn;
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_IDPD) == BULLET_MASK_IDPD);
    mock_func[1] = (void *)fake_foreign_fn;
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB1)  == 0);
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4)  == 0);
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_IDPD) == 0);
    mock_func[1] = (void *)fake_eb4_fn;
    *(int32_t *)(mock_ccode + 0x10) = 3; /* const node */
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4) == 0);
    *(int32_t *)(mock_ccode + 0x10) = 1;
    *(int32_t *)(mock_ccode + 0x9c) = 1; /* script call */
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4) == 0);
    *(int32_t *)(mock_ccode + 0x9c) = 0;
    *(void **)(mock_ccode + 0x90) = NULL; /* VM bytecode */
    assert(event_bullet_skip_mask(mock_ev, BULLET_KIND_EB4) == 0);

    bullet_env_leave(&env);
}

static void *desc_hits[16];
static int desc_hit_cnt = 0;
static uint8_t record_desc_hit(void *cand, void *ctx) {
    (void)ctx;
    if (desc_hit_cnt < 16) desc_hits[desc_hit_cnt++] = cand;
    return 1;
}

/* Verify object replacement preserves target & descendant ordering, handles removed/restored
 * events, rejects replaced unknown base events, and refreshes already-registered children
 * when a parent changes ancestry. */
static void test_obj_replacement_hierarchy(void) {
    ColPair pairs[16], *arr = pairs;
    int32_t count = 0, cap = 16, stamp = 90, overlaps = 0;
    double eps = 1e-5;
    BulletTestEnv env;
    bullet_env_enter(&env, &arr, &count, &cap, &stamp, &overlaps, &eps);
    combat_bullet_mask = BULLET_MASK_ALL;

    RValue t1 = {.val = 1.0}, t2 = {.val = 2.0};
    YYVarBucket b1[4] = {[3] = {.key = 3, .val = &t1}};
    YYVarBucket b2[4] = {[3] = {.key = 3, .val = &t2}};
    YYVarsMap m1 = {4, 1, 3, 2, b1}, m2 = {4, 1, 3, 2, b2};

    /* Register own child 212 under hitme (202) so this fixture is 100% standalone. */
    static _Alignas(16) uint8_t o_child[512];
    memset(o_child, 0, sizeof(o_child));
    *(const char **)o_child = "NormalEnemy";
    *(void **)(o_child + 8) = bt_o_hitme;
    *(int32_t *)(o_child + 0x94) = 212;
    register_obj_type(202, bt_o_hitme);
    register_obj_type(212, o_child);
    assert(g_is_hitme_desc[212] == 1);

    static _Alignas(16) uint8_t i_same[560], b4_proj[560], idpd_proj[560], eb2_proj[560];
    static _Alignas(16) uint8_t rep1[512], rep2[512], rep3[512], rep4[512];
    memset(i_same, 0, sizeof(i_same)); memset(b4_proj, 0, sizeof(b4_proj));
    memset(idpd_proj, 0, sizeof(idpd_proj)); memset(eb2_proj, 0, sizeof(eb2_proj));
    memcpy(rep1, bt_o_b4, sizeof(rep1)); memcpy(rep2, bt_o_b4, sizeof(rep2));
    memcpy(rep3, bt_o_b4, sizeof(rep3)); memcpy(rep4, bt_o_b4, sizeof(rep4));
    *(void **)(i_same + 0x90)    = bt_o_hitme; *(void **)(i_same + 0x48)    = &m1;
    *(void **)(b4_proj + 0x90)   = bt_o_b4;    *(void **)(b4_proj + 0x48)   = &m2;
    *(void **)(idpd_proj + 0x90) = bt_o_idpd;  *(void **)(idpd_proj + 0x48) = &m2;
    *(void **)(eb2_proj + 0x90)  = bt_o_eb2;   *(void **)(eb2_proj + 0x48)  = &m1;

    FastGrid *gr = fastgrid_create();
    fastgrid_insert(gr, i_same, 0, 0, 10, 10);
    fastgrid_insert(gr, b4_proj, 0, 0, 10, 10);
    fastgrid_insert(gr, idpd_proj, 0, 0, 10, 10);

    /* 1. Unchanged replacement under same ID must preserve target order (EB4 before IDPD). */
    stamp++; count = 0;
    collect_collision_pairs(gr, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 2 && pairs[0].instB == b4_proj && pairs[1].instB == idpd_proj);

    eb2_ev_b4 = rep1; eb2_b4_has_event = 1;
    *(void **)(b4_proj + 0x90) = rep1;
    register_obj_type(204, rep1);
    stamp++; count = 0;
    collect_collision_pairs(gr, i_same, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 2 && pairs[0].instB == b4_proj && pairs[1].instB == idpd_proj);

    fastgrid_remove(gr, idpd_proj);
    fastgrid_flush_pending(gr);
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gr, dir ? i_same : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 1 && pairs[0].instB == (dir ? b4_proj : i_same));
    }

    /* 2. Removed events on replacement -> 0 pairs; restored events -> 1 pair in both directions. */
    fastgrid_remove(gr, b4_proj);
    eb2_ev_b4 = rep2; eb2_b4_has_event = 0;
    *(void **)(b4_proj + 0x90) = rep2;
    fastgrid_insert(gr, b4_proj, 0, 0, 10, 10);
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gr, dir ? i_same : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 0);
    }
    fastgrid_remove(gr, b4_proj);
    eb2_ev_b4 = rep3; eb2_b4_has_event = 1;
    *(void **)(b4_proj + 0x90) = rep3;
    fastgrid_insert(gr, b4_proj, 0, 0, 10, 10);
    for (int dir = 0; dir < 2; dir++) {
        stamp++; count = 0;
        collect_collision_pairs(gr, dir ? i_same : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 1 && pairs[0].instB == (dir ? b4_proj : i_same));
    }

    /* 3. Same named family, but base event code replaced with unknown handler -> never skipped! */
    fastgrid_remove(gr, b4_proj);
    eb2_ev_b4 = rep4;
    eb2_changed_base = rep4;
    assert(!same_event_code(gm_find_event(rep4, 4, 202), eb2_cevent_b4));
    *(void **)(b4_proj + 0x90) = rep4;
    *(void **)(b4_proj + 0x48) = &m1; /* same team as i_same */
    fastgrid_insert(gr, b4_proj, 0, 0, 10, 10);
    for (int dir = 0; dir < 2; dir++) {
        combat_bullet_mask = BULLET_MASK_ALL; stamp++; count = 0;
        collect_collision_pairs(gr, dir ? i_same : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        int en_cnt = count;
        combat_bullet_mask = 0; stamp++; count = 0;
        collect_collision_pairs(gr, dir ? i_same : b4_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
        assert(count == 1 && en_cnt == 1);
    }
    combat_bullet_mask = BULLET_MASK_ALL;

    /* 4. Parent 202 replaced and moved under NewRoot (213), repointing existing child 212:
     *    child 212 loses stale hitme flag, joins 213's descendant list, targeted search on 213
     *    finds both 202 and 212 in stable order, and EB2 query emits pair for 212. */
    static _Alignas(16) uint8_t parent2[512], new_root[512], i_child[560];
    memset(parent2, 0, sizeof(parent2)); memset(new_root, 0, sizeof(new_root)); memset(i_child, 0, sizeof(i_child));
    *(int32_t *)(new_root + 0x94) = 213; *(const char **)new_root = "NewRoot";
    memcpy(parent2, bt_o_hitme, sizeof(parent2));
    *(const char **)parent2 = "OtherParent";
    *(void **)(parent2 + 8) = new_root;
    *(void **)(o_child + 8) = parent2;
    *(void **)(i_child + 0x90) = o_child; *(void **)(i_child + 0x48) = &m1;
    fastgrid_remove(gr, b4_proj);
    fastgrid_remove(gr, i_same);
    *(void **)(i_same + 0x90) = parent2;
    fastgrid_insert(gr, i_same, 0, 0, 10, 10);
    fastgrid_insert(gr, i_child, 0, 0, 10, 10);

    assert(g_is_hitme_desc[202] == 0 && g_is_hitme_desc[212] == 0);
    assert(g_obj_is_desc[213][202] == 1 && g_obj_is_desc[213][212] == 1);

    /* Verify targeted descendant search on NewRoot (213) finds both parent2 (202) and child (212) in order. */
    int32_t tgt_oid = 213;
    uintptr_t saved_cb = ADDR_CB_COLLISION_SHAPE, saved_tgt = ADDR_G_TARGET_OBJ_ID;
    ADDR_CB_COLLISION_SHAPE = (uintptr_t)record_desc_hit;
    ADDR_G_TARGET_OBJ_ID = (uintptr_t)&tgt_oid;
    desc_hit_cnt = 0;
    fastgrid_search_core(gr, 0, 0, 10, 10, NULL, record_desc_hit, NULL);
    assert(desc_hit_cnt == 2 && desc_hits[0] == i_same && desc_hits[1] == i_child);
    ADDR_CB_COLLISION_SHAPE = saved_cb; ADDR_G_TARGET_OBJ_ID = saved_tgt;

    /* Remove parent2 instance and query EB2 against child 212 (no longer hitme -> must emit 1 pair). */
    fastgrid_remove(gr, i_same);
    fastgrid_flush_pending(gr);
    fastgrid_insert(gr, eb2_proj, 0, 0, 10, 10);
    stamp++; count = 0;
    collect_collision_pairs(gr, eb2_proj, 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 1 && pairs[0].instB == i_child);

    fastgrid_destroy(gr);
    bullet_env_leave(&env);
}

/* Differential test at 250 and 251 removals comparing ordered instance pairs and
 * first-hit-destroys-source outcomes (environment-independent). */
static void test_bulk_delete_order(void) {
    static _Alignas(16) uint8_t targets[256][560];
    memset(targets, 0, sizeof(targets));
    for (int i = 1; i <= 254; i++) *(void **)(targets[i] + 0x90) = obj[2];

    ColPair pairs[16], *arr = pairs;
    int32_t count = 0, cap = 16, stamp = 5, overlaps = 0;
    uintptr_t sp = ADDR_G_COLPAIR_PTR, sc = ADDR_G_COLPAIR_COUNT, sk = ADDR_G_COLPAIR_CAP, so = ADDR_G_OVERLAP_COUNTER, ss = ADDR_G_CURRENT_STAMP;
    ADDR_G_COLPAIR_PTR = (uintptr_t)&arr; ADDR_G_COLPAIR_COUNT = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP = (uintptr_t)&cap; ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;
    ADDR_G_CURRENT_STAMP = (uintptr_t)&stamp;

    /* 250 removals (below the 251 bulk-rebuild threshold): incremental swap-remove leaves 253, 252, 251. */
    FastGrid *g250 = fastgrid_create();
    for (int i = 1; i <= 253; i++) fastgrid_insert(g250, targets[i], 0, 0, 10, 10);
    for (int i = 1; i <= 250; i++) fastgrid_remove(g250, targets[i]);
    fastgrid_flush_pending(g250);
    count = 0;
    collect_collision_pairs(g250, inst[0], 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 3);
    assert(pairs[0].instB == targets[253] && pairs[1].instB == targets[252] && pairs[2].instB == targets[251]);
    void *first_hit_250 = pairs[0].instB;
    assert(first_hit_250 == targets[253]);
    fastgrid_destroy(g250);

    /* 251 removals (at the bulk-rebuild threshold): compare incremental removal vs creation-order rebuild. */
    FastGrid *g_inc = fastgrid_create();
    for (int i = 1; i <= 254; i++) fastgrid_insert(g_inc, targets[i], 0, 0, 10, 10);
    for (int i = 1; i <= 251; i++) fastgrid_remove(g_inc, targets[i]);
    fastgrid_flush_pending(g_inc);
    count = 0;
    collect_collision_pairs(g_inc, inst[0], 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 3);
    assert(pairs[0].instB == targets[254] && pairs[1].instB == targets[253] && pairs[2].instB == targets[252]);
    void *first_hit_inc = pairs[0].instB;

    /* Fresh grid populated in survivor creation order (default behavior with NoRebuild off). */
    FastGrid *g_reb = fastgrid_create();
    for (int i = 252; i <= 254; i++) fastgrid_insert(g_reb, targets[i], 0, 0, 10, 10);
    count = 0;
    collect_collision_pairs(g_reb, inst[0], 0, 0, 10, 10, 0, 0, 0, 0, NULL);
    assert(count == 3);
    assert(pairs[0].instB == targets[252] && pairs[1].instB == targets[253] && pairs[2].instB == targets[254]);
    void *first_hit_reb = pairs[0].instB;

    /* First-hit-destroys-source outcome differs between incremental removal and creation-order rebuild. */
    assert(first_hit_inc != first_hit_reb);

    fastgrid_destroy(g_inc);
    fastgrid_destroy(g_reb);
    ADDR_G_COLPAIR_PTR = sp; ADDR_G_COLPAIR_COUNT = sc; ADDR_G_COLPAIR_CAP = sk;
    ADDR_G_OVERLAP_COUNTER = so; ADDR_G_CURRENT_STAMP = ss;
}

static int g_test_orig_bbox_calls = 0;
static int g_test_orig_upd_rtree_calls = 0;
static float g_test_orig_upd_old_bbox[4];

static void mock_orig_compute_bbox(void *inst_p, uint8_t update_rtree) {
    (void)inst_p;
    (void)update_rtree;
    g_test_orig_bbox_calls++;
}

static void mock_orig_update_inst_rtree(void *inst_p, const float *old_bbox) {
    (void)inst_p;
    g_test_orig_upd_rtree_calls++;
    if (old_bbox) memcpy(g_test_orig_upd_old_bbox, old_bbox, sizeof(g_test_orig_upd_old_bbox));
}

static void test_bbox_gates(void) {
    uintptr_t *required[] = {&ADDR_COMPUTE_BBOX, &ADDR_UPDATE_INST_RTREE,
        &ADDR_G_PROF_ENABLED, &ADDR_G_SPRITE_COUNT, &ADDR_G_SPRITE_ARRAY,
        &ADDR_G_COLLISION_COMPAT_MODE};
    enum { N = sizeof(required) / sizeof(required[0]) };
    uintptr_t saved[N];
    for (int i = 0; i < N; ++i) {
        saved[i] = *required[i];
        *required[i] = 1;
    }
    assert(bbox_symbols_ready());
    for (int i = 0; i < N; ++i) {
        *required[i] = 0;
        assert(!bbox_symbols_ready());
        *required[i] = 1;
    }
    for (int i = 0; i < N; ++i) *required[i] = saved[i];
}

static void test_fast_bbox(void) {
    static _Alignas(16) uint8_t spr_norm[256], spr_prec[256], spr_skel_col[256], spr_skel_type[256], spr_ns[256];
    static _Alignas(16) uint8_t ns_data[256];
    static _Alignas(16) uint8_t obj_ok[512], obj_no10[512], obj_no28[512];
    static _Alignas(16) uint8_t it_buf[560];
    memset(spr_norm, 0, sizeof(spr_norm));
    memset(spr_prec, 0, sizeof(spr_prec));
    memset(spr_skel_col, 0, sizeof(spr_skel_col));
    memset(spr_skel_type, 0, sizeof(spr_skel_type));
    memset(spr_ns, 0, sizeof(spr_ns));
    memset(ns_data, 0, sizeof(ns_data));
    memset(obj_ok, 0, sizeof(obj_ok));
    memset(obj_no10, 0, sizeof(obj_no10));
    memset(obj_no28, 0, sizeof(obj_no28));
    memset(it_buf, 0, sizeof(it_buf));

    /* Normal sprite: bbox [2, 3, 10, 15], origin (4, 5), col_type=0 */
    *(float *)(spr_norm + 0x90) = 2.0f;
    *(float *)(spr_norm + 0x94) = 3.0f;
    *(float *)(spr_norm + 0x98) = 10.0f;
    *(float *)(spr_norm + 0x9c) = 15.0f;
    *(int32_t *)(spr_norm + 0xac) = 4;
    *(int32_t *)(spr_norm + 0xb0) = 5;
    *(int32_t *)(spr_norm + 0xd4) = 0;

    /* Precise sprite: bbox [0, 0, 7, 7], origin (4, 4), col_type=1 */
    *(float *)(spr_prec + 0x90) = 0.0f;
    *(float *)(spr_prec + 0x94) = 0.0f;
    *(float *)(spr_prec + 0x98) = 7.0f;
    *(float *)(spr_prec + 0x9c) = 7.0f;
    *(int32_t *)(spr_prec + 0xac) = 4;
    *(int32_t *)(spr_prec + 0xb0) = 4;
    *(int32_t *)(spr_prec + 0xd4) = 1;

    /* Special sprites that must fall back to orig_compute_bbox */
    *(int32_t *)(spr_skel_col + 0xd4) = 3;
    *(int32_t *)(spr_skel_type + 0xcc) = 2;
    ns_data[0x98] = 1;
    *(void **)(spr_ns + 0x78) = ns_data;

    void *spr_arr[6] = { NULL, spr_norm, spr_prec, spr_skel_col, spr_skel_type, spr_ns };
    void *const *spr_arr_ptr = spr_arr;
    int32_t spr_cnt = 6;
    uint8_t prof_en = 0, compat = 0, always_rt = 0, phys_skip = 0;

#ifdef _WIN32
    uint8_t rt_storage[64] = {0};
    FastGrid *fg = rt_get_or_create_grid(rt_storage);
    void *rt0 = rt_storage;
#else
    FakeRTree rt_storage;
    hook_rtree_ctor(&rt_storage, 0);
    FastGrid *fg = rt_storage.grid;
    void *rt0 = &rt_storage;
#endif
    void *rt_arr[3] = { rt0, NULL, NULL };

    *(int32_t *)(obj_ok + 0x94) = 60;
    *(uint32_t *)(obj_ok + 0x80) = 0x38u;   /* bit 0x10 + 0x28 */
    *(int32_t *)(obj_no10 + 0x94) = 61;
    *(uint32_t *)(obj_no10 + 0x80) = 0x28u; /* missing 0x10 */
    *(int32_t *)(obj_no28 + 0x94) = 62;
    *(uint32_t *)(obj_no28 + 0x80) = 0x10u; /* missing 0x28 */

    BBoxFastState saved_bbox = g_bbox_fast;
    int saved_disable = disable_bbox_opt;
    memset(&g_bbox_fast, 0, sizeof(g_bbox_fast));
    disable_bbox_opt = 0;
    g_bbox_fast.orig_compute_bbox      = mock_orig_compute_bbox;
    g_bbox_fast.orig_update_inst_rtree = mock_orig_update_inst_rtree;
    g_bbox_fast.prof_enabled           = &prof_en;
    g_bbox_fast.sprite_count           = &spr_cnt;
    g_bbox_fast.sprite_array           = &spr_arr_ptr;
    g_bbox_fast.compat_mode            = &compat;
    g_bbox_fast.rtrees                 = rt_arr;
    g_bbox_fast.always_in_rtree        = &always_rt;
    g_bbox_fast.physics_rtree_skip     = &phys_skip;
    g_bbox_fast.fastgrid_active        = 1;

    g_test_orig_bbox_calls = 0;
    g_test_orig_upd_rtree_calls = 0;

    /* Helper lambda-style setup on it_buf */
    *(void **)(it_buf + 0x90) = obj_ok;
    *(uint32_t *)(it_buf + 0xb8) = 0x8u; /* dirty */
    *(int32_t *)(it_buf + 0xc4) = 1;     /* spr_norm */
    *(int32_t *)(it_buf + 0x194) = -1;   /* no mask override */
    *(float *)(it_buf + 0xe0) = 2.0f;    /* xscale */
    *(float *)(it_buf + 0xe4) = 1.5f;    /* yscale */
    *(float *)(it_buf + 0xe8) = 0.0f;    /* angle */
    *(float *)(it_buf + 0xf4) = 100.25f; /* x */
    *(float *)(it_buf + 0xf8) = 200.5f;  /* y */

    /* 1. Unrotated compat=0 */
    hook_compute_bbox(it_buf, 0);
    assert(g_test_orig_bbox_calls == 0);
    assert((*(uint32_t *)(it_buf + 0xb8) & (0x200u | 0x8u)) == 0u);
    {
        float *b = (float *)(it_buf + 0x128);
        /* sl=2, xorig=4, xs=2, x=100.25 => nl = -4 + 100.25 = 96.25; w=9 => nr = 96.25 + 18 = 114.25 */
        /* st=3, yorig=5, ys=1.5, y=200.5 => nt = -3 + 200.5 = 197.5; h=13 => nb = 197.5 + 19.5 = 217.0 */
        assert(b[0] == 96.25f && b[1] == 197.5f && b[2] == 114.25f && b[3] == 217.0f);
    }

    /* 2. Unrotated negative scale (swaps left/right and top/bottom) + compat=1 rounding */
    compat = 1;
    *(float *)(it_buf + 0xe0) = -2.0f;
    *(float *)(it_buf + 0xe4) = -1.5f;
    *(uint32_t *)(it_buf + 0xb8) = 0x8u;
    hook_compute_bbox(it_buf, 0);
    assert(g_test_orig_bbox_calls == 0);
    {
        float *b = (float *)(it_buf + 0x128);
        /* nl_raw = -2*-2 + 100.25 = 104.25 -> lrint=104; nr_raw = 104.25 + 9*-2 = 86.25 -> lrint=86
         * swap => [86, 104]; compat -1 => [86, 103]
         * nt_raw = -2*-1.5 + 200.5 = 203.5 -> lrint=204; nb_raw = 203.5 + 13*-1.5 = 184.0 -> lrint=184
         * swap => [184, 204]; compat -1 => [184, 203] */
        assert(b[0] == 86.0f && b[1] == 184.0f && b[2] == 103.0f && b[3] == 203.0f);
    }

    /* 3. Mask override selects spr_prec (col_type=1 => sets 0x200) */
    compat = 0;
    *(int32_t *)(it_buf + 0x194) = 2; /* spr_prec */
    *(float *)(it_buf + 0xe0) = 1.0f;
    *(float *)(it_buf + 0xe4) = 1.0f;
    *(float *)(it_buf + 0xf4) = 50.0f;
    *(float *)(it_buf + 0xf8) = 60.0f;
    hook_compute_bbox(it_buf, 0);
    assert((*(uint32_t *)(it_buf + 0xb8) & 0x200u) == 0x200u);
    {
        float *b = (float *)(it_buf + 0x128);
        assert(b[0] == 46.0f && b[1] == 56.0f && b[2] == 54.0f && b[3] == 64.0f);
    }

    /* 4. Rotated sprite (both compat=0 and compat=1, negative scale, trig cache hit) */
    *(int32_t *)(it_buf + 0x194) = -1;
    *(int32_t *)(it_buf + 0xc4) = 1;
    const float test_angs[] = { 30.0f, 90.0f, 135.0f, 180.0f, -45.0f, 270.0f, 30.0f };
    for (int cm = 0; cm <= 1; cm++) {
        compat = (uint8_t)cm;
        for (size_t ai = 0; ai < sizeof(test_angs) / sizeof(test_angs[0]); ai++) {
            float ang = test_angs[ai];
            float xs = (ai & 1) ? -1.5f : 1.25f;
            float ys = (ai & 2) ? -0.75f : 2.0f;
            float x = 123.5f, y = -45.25f;
            *(float *)(it_buf + 0xe0) = xs;
            *(float *)(it_buf + 0xe4) = ys;
            *(float *)(it_buf + 0xe8) = ang;
            *(float *)(it_buf + 0xf4) = x;
            *(float *)(it_buf + 0xf8) = y;
            hook_compute_bbox(it_buf, 0);
            assert(g_test_orig_bbox_calls == 0);
            /* Compute reference */
            float xmin = (2.0f - 4.0f) * xs, xmax = ((10.0f - 4.0f) + 1.0f) * xs;
            float ymin = (3.0f - 5.0f) * ys, ymax = ((15.0f - 5.0f) + 1.0f) * ys;
            float rad = (ang * 3.1415927410125732f) / 180.0f;
            float c = cosf(rad), s = sinf(rad);
            float ax0 = xmax * c, ax1 = xmin * c, bx0 = ymax * s, bx1 = ymin * s;
            float rl = (x + (ax1 > ax0 ? ax0 : ax1)) + (bx1 > bx0 ? bx0 : bx1);
            float rr = (x + (ax1 > ax0 ? ax1 : ax0)) + (bx1 > bx0 ? bx1 : bx0);
            float cy0 = ymax * c, cy1 = ymin * c, dy0 = xmax * s, dy1 = xmin * s;
            float rt_v = (y + (cy1 > cy0 ? cy0 : cy1)) - (dy1 > dy0 ? dy1 : dy0);
            float rb = (y + (cy1 > cy0 ? cy1 : cy0)) - (dy1 > dy0 ? dy0 : dy1);
            if (cm) {
                rl = (float)bbox_round_sd_i32(rl);
                rr = (float)(bbox_round_sd_i32(rr) - 1);
                rt_v = (float)bbox_round_sd_i32(rt_v);
                rb = (float)(bbox_round_sd_i32(rb) - 1);
            }
            float *b = (float *)(it_buf + 0x128);
            assert(b[0] == rl && b[1] == rt_v && b[2] == rr && b[3] == rb);
        }
    }
    compat = 0;

    /* 5. spr == NULL sets {x,y,x,y}, clears 0x200|0x8, does NOT call UpdateInstanceRTree */
    *(int32_t *)(it_buf + 0xc4) = -1;
    *(int32_t *)(it_buf + 0x194) = -1;
    *(uint32_t *)(it_buf + 0xb8) = 0x208u;
    *(float *)(it_buf + 0xf4) = 12.0f;
    *(float *)(it_buf + 0xf8) = 34.0f;
    hook_compute_bbox(it_buf, 1);
    assert(g_test_orig_bbox_calls == 0 && g_test_orig_upd_rtree_calls == 0);
    assert(imap_find(fg, it_buf) == 0);
    assert((*(uint32_t *)(it_buf + 0xb8) & (0x200u | 0x8u)) == 0u);
    {
        float *b = (float *)(it_buf + 0x128);
        assert(b[0] == 12.0f && b[1] == 34.0f && b[2] == 12.0f && b[3] == 34.0f);
    }

    /* 6. All fallback triggers route to orig_compute_bbox without mutating state */
    *(int32_t *)(it_buf + 0xc4) = 1;
    *(float *)(it_buf + 0xe0) = 1.0f;
    *(float *)(it_buf + 0xe4) = 1.0f;
    *(float *)(it_buf + 0xe8) = 0.0f;
    prof_en = 1; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 1); prof_en = 0;
    disable_bbox_opt = 1; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 2); disable_bbox_opt = 0;
    *(void **)(it_buf + 0xa8) = spr_norm; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 3); *(void **)(it_buf + 0xa8) = NULL;
    *(void **)(it_buf + 0xa0) = spr_norm; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 4); *(void **)(it_buf + 0xa0) = NULL;
    *(int32_t *)(it_buf + 0xc4) = 3; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 5); /* col_type==3 */
    *(int32_t *)(it_buf + 0xc4) = 4; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 6); /* spr_type==2 */
    *(int32_t *)(it_buf + 0xc4) = 5; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 7); /* nineslice */
    *(int32_t *)(it_buf + 0xc4) = 1;
    *(float *)(it_buf + 0xf4) = NAN; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 8);
    *(float *)(it_buf + 0xf4) = INFINITY; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 9);
    *(float *)(it_buf + 0xf4) = 10.0f;
    *(float *)(it_buf + 0xe8) = NAN; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 10);
    *(float *)(it_buf + 0xe8) = 0.0f;
    compat = 1; *(float *)(it_buf + 0xf4) = 1e20f; hook_compute_bbox(it_buf, 0); assert(g_test_orig_bbox_calls == 11); compat = 0;
    *(float *)(it_buf + 0xf4) = 20.0f;

    *(float *)(it_buf + 0xe8) = 30.0f;
    *(float *)(spr_norm + 0x98) = NAN;
    uint8_t before[sizeof(it_buf)];
    memcpy(before, it_buf, sizeof(before));
    hook_compute_bbox(it_buf, 1);
    assert(g_test_orig_bbox_calls == 12 && !memcmp(before, it_buf, sizeof(before)));
    *(float *)(spr_norm + 0x98) = 10.0f;
    *(float *)(it_buf + 0xe8) = 0.0f;

    /* 7. Fused UpdateInstanceRTree -> FastGrid upsert & guards */
    /* Destroyed & not in RTree => skipped */
    *(uint32_t *)(it_buf + 0xb8) = 0x1u | 0x8u;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == 0);

    /* obj missing 0x10 => skipped */
    *(void **)(it_buf + 0x90) = obj_no10;
    *(uint32_t *)(it_buf + 0xb8) = 0x8u;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == 0);

    /* obj missing 0x28, non-solid, always_in_rtree=0 => skipped; always_in_rtree=1 => inserted */
    *(void **)(it_buf + 0x90) = obj_no28;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == 0);
    always_rt = 1;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) != 0 && (*(uint32_t *)(it_buf + 0xb8) & 0x8000u) != 0);
    fastgrid_remove(fg, it_buf);
    fastgrid_flush_pending(fg);
    always_rt = 0;

    /* physics skip flag */
    *(void **)(it_buf + 0x90) = obj_ok;
    *(uint32_t *)(it_buf + 0xb8) = 0x200000u | 0x8u;
    phys_skip = 1;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == 0);
    phys_skip = 0;

    /* rt->searching != 0 skips update */
    *(uint32_t *)(it_buf + 0xb8) = 0x8u;
    *((uint8_t *)rt0 + 0x08) = 1;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == 0);
    *((uint8_t *)rt0 + 0x08) = 0;

    /* Normal fused insert -> unchanged -> same_cells -> solid flip -> cross-cell -> destroyed-already-in-rtree */
    *(float *)(it_buf + 0xf4) = 20.0f;
    *(float *)(it_buf + 0xf8) = 20.0f;
    hook_compute_bbox(it_buf, 1);
    uint32_t id = imap_find(fg, it_buf);
    assert(id != 0 && (*(uint32_t *)(it_buf + 0xb8) & 0x8000u) != 0);
    assert(fg->items[id].min_x == 18.0f && fg->items[id].is_solid == 0);

    /* Unchanged bbox */
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == id && fg->items[id].min_x == 18.0f);

    /* Stationary solid toggle (same bbox, flags |= 0x20) MUST update solid_cells! */
    *(uint32_t *)(it_buf + 0xb8) |= 0x20u;
    hook_compute_bbox(it_buf, 1);
    assert(fg->items[id].is_solid == 1);
    uint32_t sbid = cellmap_get(&fg->solid_cells, make_cell_key(0, coord_to_cell(18.0f), coord_to_cell(18.0f)));
    assert(sbid != 0 && fg->solid_cells.buckets[sbid].count == 1);

    /* Small move within same cell updates bounds in place */
    *(float *)(it_buf + 0xf4) = 22.0f;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == id && fg->items[id].min_x == 20.0f);

    /* Cross-cell move updates buckets & cell_objs */
    *(float *)(it_buf + 0xf4) = 300.0f;
    *(float *)(it_buf + 0xf8) = 300.0f;
    hook_compute_bbox(it_buf, 1);
    assert(imap_find(fg, it_buf) == id && fg->items[id].min_x == 298.0f);

    /* Already in RTree (0x8000) + marked destroyed (0x1): vanilla still updates RTree */
    *(uint32_t *)(it_buf + 0xb8) |= 0x1u;
    *(float *)(it_buf + 0xf4) = 302.0f;
    hook_compute_bbox(it_buf, 1);
    assert(fg->items[id].min_x == 300.0f);

    /* Null RTree slot falls back to orig_update_inst_rtree */
    *(uint32_t *)(it_buf + 0xb8) = (1u << 25) | 0x8u; /* rt_idx = 1 -> rt_arr[1] == NULL */
    hook_compute_bbox(it_buf, 1);
    assert(g_test_orig_upd_rtree_calls == 1);

    /* A partial set of tree globals must use the original update with
     * the previous bounds, even if the instance belongs to a known tree. */
    g_bbox_fast.physics_rtree_skip = NULL;
    *(uint32_t *)(it_buf + 0xb8) = 0x8u;
    *(float *)(it_buf + 0xf4) = 312.0f;
    float previous[4];
    memcpy(previous, it_buf + 0x128, sizeof(previous));
    hook_compute_bbox(it_buf, 1);
    assert(g_test_orig_upd_rtree_calls == 2);
    assert(!memcmp(previous, g_test_orig_upd_old_bbox, sizeof(previous)));
    assert(fg->items[id].min_x == 300.0f);

#ifdef _WIN32
    rt_destroy_grid(rt_storage);
#else
    hook_rtree_dtor_base(&rt_storage);
#endif
    g_bbox_fast = saved_bbox;
    disable_bbox_opt = saved_disable;
}

static void test_cell_objs_and_lazy_team(void) {
    /* 1. cell_objs 0->1->2->1->0->1 lifecycle & swap-remove integrity */
    enum { NTYPES = 20, NINST = 24 };
    static _Alignas(16) uint8_t objs[NTYPES][512], items_buf[NINST][560], query_obj[512], query_inst[560];
    memset(objs, 0, sizeof(objs));
    memset(items_buf, 0, sizeof(items_buf));
    memset(query_obj, 0, sizeof(query_obj));
    memset(query_inst, 0, sizeof(query_inst));

    FastGrid *g = fastgrid_create();
    ColPair pairs[64], *out = pairs;
    int32_t count = 0, cap = 64;
    uint32_t overlaps = 0;
    uintptr_t sv_cnt = ADDR_G_COLPAIR_COUNT, sv_cap = ADDR_G_COLPAIR_CAP,
              sv_ptr = ADDR_G_COLPAIR_PTR, sv_ov = ADDR_G_OVERLAP_COUNTER;
    ADDR_G_COLPAIR_COUNT   = (uintptr_t)&count;
    ADDR_G_COLPAIR_CAP     = (uintptr_t)&cap;
    ADDR_G_COLPAIR_PTR     = (uintptr_t)&out;
    ADDR_G_OVERLAP_COUNTER = (uintptr_t)&overlaps;

    /* Use dedicated object IDs 300..320 */
    const uint16_t qoid = 300;
    *(int32_t *)(query_obj + 0x94) = qoid;
    *(void **)(query_inst + 0x90) = query_obj;
    g_obj_ptrs[qoid] = query_obj;
    g_col_target_cnt[qoid] = 0;

    for (int t = 0; t < NTYPES; t++) {
        uint16_t oid = (uint16_t)(301 + t);
        *(int32_t *)(objs[t] + 0x94) = oid;
        g_obj_ptrs[oid] = objs[t];
        g_col_mat[qoid][oid] = 2;
        g_col_targets[qoid][g_col_target_cnt[qoid]++] = oid;
    }
    ++g_col_mat_ver;

    /* Insert 5 types into cell (0,0), add duplicate to type 0, then remove in reverse/middle order */
    for (int t = 0; t < 5; t++) {
        *(void **)(items_buf[t] + 0x90) = objs[t];
        fastgrid_insert(g, items_buf[t], 10.0f, 10.0f, 20.0f, 20.0f);
    }
    *(void **)(items_buf[5] + 0x90) = objs[0];
    fastgrid_insert(g, items_buf[5], 12.0f, 12.0f, 22.0f, 22.0f);
    uint32_t abid0 = cellmap_get(&g->all_cells, make_cell_key(0, 0, 0));
    assert(abid0 != 0 && g->cell_objs[abid0].count == 5);

    /* Remove one of type 0's two instances: count in cell_objs stays 5 */
    fastgrid_remove(g, items_buf[0]);
    fastgrid_flush_pending(g);
    assert(g->cell_objs[abid0].count == 5);

    /* Remove middle type 2: cell_objs shrinks 5 -> 4 via swap-remove */
    fastgrid_remove(g, items_buf[2]);
    fastgrid_flush_pending(g);
    assert(g->cell_objs[abid0].count == 4);

    /* Remove remaining type 0 + types 4, 1, 3 -> cell_objs reaches 0 */
    fastgrid_remove(g, items_buf[5]);
    fastgrid_remove(g, items_buf[4]);
    fastgrid_remove(g, items_buf[1]);
    fastgrid_remove(g, items_buf[3]);
    fastgrid_flush_pending(g);
    assert(g->cell_objs[abid0].count == 0);

    /* 2. Cell-first overflow (>16 active colliding types in one cell) + exact target order + verify_pairs */
    for (int t = 0; t < NTYPES; t++) {
        *(void **)(items_buf[t] + 0x90) = objs[t];
        fastgrid_insert(g, items_buf[t], 10.0f, 10.0f, 20.0f, 20.0f);
    }
    assert(g->cell_objs[abid0].count == NTYPES);
    g_verify_instnum = 1;
    count = 0;
    collect_collision_pairs(g, query_inst, 8.0f, 8.0f, 22.0f, 22.0f, 0, 0, 0, 0, NULL);
    assert(count == NTYPES);
    for (int t = 0; t < NTYPES; t++) assert(pairs[t].instB == items_buf[t]);

    /* 3. Cell-first fast path (<=16 types) + multi-cell dedup + mixed large item order */
    for (int t = 4; t < NTYPES; t++) fastgrid_remove(g, items_buf[t]);
    fastgrid_flush_pending(g);
    assert(g->cell_objs[abid0].count == 4);
    /* Put type 1 spanning 2x2 cells (0,0)-(1,1), and add a large item of type 2 */
    fastgrid_insert(g, items_buf[1], 28.0f, 28.0f, 40.0f, 40.0f); /* direct upsert (no remove!) */
    *(void **)(items_buf[20] + 0x90) = objs[2];
    fastgrid_insert(g, items_buf[20], 0.0f, 0.0f, 32.0f * CELL_SIZE, 32.0f * CELL_SIZE);
    assert(g->all_large.count == 1);
    count = 0;
    collect_collision_pairs(g, query_inst, 0.0f, 0.0f, 60.0f, 60.0f, 0, 0, 1, 1, NULL);
    /* Exact targets[] order: type 0 (items_buf[0]), type 1 (items_buf[1], deduped once!),
     * type 2 (items_buf[2] from cell, then items_buf[20] from obj_large), type 3 (items_buf[3]) */
    assert(count == 5);
    assert(pairs[0].instB == items_buf[0]);
    assert(pairs[1].instB == items_buf[1]);
    assert(pairs[2].instB == items_buf[2]);
    assert(pairs[3].instB == items_buf[20]);
    assert(pairs[4].instB == items_buf[3]);

    /* Switching to cell-first lookup must not change the first hit for a
     * small type. Insert its right-cell member before its left-cell member. */
    *(void **)(items_buf[21] + 0x90) = objs[0];
    fastgrid_insert(g, items_buf[0], 40, 10, 48, 20);
    fastgrid_insert(g, items_buf[21], 10, 10, 20, 20);
    count = 0;
    collect_collision_pairs(g, query_inst, 0, 0, 60, 25, 0, 0, 1, 0, NULL);
    assert(count == 5 && pairs[0].instB == items_buf[0] && pairs[1].instB == items_buf[21]);
    /* Large and ordinary members of the same small type also retain flat order. */
    *(void **)(items_buf[22] + 0x90) = objs[2];
    fastgrid_insert(g, items_buf[22], 8, 8, 12, 12);
    count = 0;
    collect_collision_pairs(g, query_inst, 0, 0, 25, 25, 0, 0, 0, 0, NULL);
    assert(count == 5 && pairs[1].instB == items_buf[2] &&
           pairs[2].instB == items_buf[20] && pairs[3].instB == items_buf[22]);
    fastgrid_remove(g, items_buf[22]);
    fastgrid_remove(g, items_buf[21]);
    fastgrid_insert(g, items_buf[0], 10, 10, 20, 20);

    /* 4. Direct upsert (same_cells) invalidates dense cache bounds_valid */
    fastgrid_remove(g, items_buf[20]);
    fastgrid_flush_pending(g);
    uint32_t obid0 = cellmap_get(&g->obj_cells, make_cell_key(301, 0, 0));
    uint32_t id0 = imap_find(g, items_buf[0]);
    assert(obid0 != 0 && id0 != 0);
    g->items[id0].cached_bounds = 1;
    g->obj_cells.buckets[obid0].bounds_valid = 1;
    fastgrid_insert(g, items_buf[0], 11.0f, 11.0f, 21.0f, 21.0f); /* direct same_cells upsert */
    assert(g->items[id0].cached_bounds == 0);
    assert(g->obj_cells.buckets[obid0].bounds_valid == 0);
    assert(g->items[id0].min_x == 11.0f);

    /* 4b. Lazy teamA skip on cell-first path (n_targets >= 3):
     * - cell with only non-team-skip target emits it even with no team var
     * - cell with team-skip target skips same-team non-solid, emits diff-team & solid */
    {
        static _Alignas(16) uint8_t ti_same[560], ti_diff[560], ti_solid[560];
        memset(ti_same, 0, sizeof(ti_same));
        memset(ti_diff, 0, sizeof(ti_diff));
        memset(ti_solid, 0, sizeof(ti_solid));
        RValue tv1 = {.val = 1.0}, tv2 = {.val = 2.0};
        YYVarBucket tb1[4] = {[3] = {.key = 3, .val = &tv1}};
        YYVarBucket tb2[4] = {[3] = {.key = 3, .val = &tv2}};
        YYVarsMap tm1 = {4, 1, 3, 2, tb1}, tm2 = {4, 1, 3, 2, tb2};
        *(void **)(ti_same  + 0x90) = objs[1]; *(void **)(ti_same  + 0x48) = &tm1;
        *(void **)(ti_diff  + 0x90) = objs[1]; *(void **)(ti_diff  + 0x48) = &tm2;
        *(void **)(ti_solid + 0x90) = objs[1]; *(void **)(ti_solid + 0x48) = &tm1;
        *(uint32_t *)(ti_solid + 0xb8) = 0x20u;

        double eps = 1e-5;
        int32_t tslot = 2;
        const int32_t *sv_tslot = combat_team_slot;
        const double *sv_eps = combat_epsilon;
        CombatEvent sv_orig_bh = original_bullet_hit;
        uint8_t sv_cmask = combat_bullet_mask;
        uint8_t sv_ts = g_team_skip[qoid][302];
        combat_team_slot = &tslot;
        combat_epsilon = &eps;
        original_bullet_hit = (CombatEvent)(uintptr_t)1;
        combat_bullet_mask = BULLET_MASK_EB1;
        g_team_skip[qoid][302] = BULLET_MASK_EB1;
        ++g_col_mat_ver;
        g->frame_cache_valid = 0;

        /* Place team-skip targets in cell (5,5) */
        fastgrid_insert(g, ti_same,  5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 12.0f, 5 * CELL_SIZE + 12.0f);
        fastgrid_insert(g, ti_diff,  5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 12.0f, 5 * CELL_SIZE + 12.0f);
        fastgrid_insert(g, ti_solid, 5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 4.0f, 5 * CELL_SIZE + 12.0f, 5 * CELL_SIZE + 12.0f);

        *(void **)(query_inst + 0x48) = &tm1;
        count = 0;
        collect_collision_pairs(g, query_inst, 5 * CELL_SIZE, 5 * CELL_SIZE, 5 * CELL_SIZE + 20.0f, 5 * CELL_SIZE + 20.0f, 5, 5, 5, 5, NULL);
        /* ti_same skipped, ti_diff & ti_solid emitted */
        assert(count == 2);
        assert((pairs[0].instB == ti_diff && pairs[1].instB == ti_solid) ||
               (pairs[0].instB == ti_solid && pairs[1].instB == ti_diff));

        /* Empty cell (9,9) with query_inst having NULL vars map succeeds cleanly */
        *(void **)(query_inst + 0x48) = NULL;
        count = 0;
        collect_collision_pairs(g, query_inst, 9 * CELL_SIZE, 9 * CELL_SIZE, 9 * CELL_SIZE + 20.0f, 9 * CELL_SIZE + 20.0f, 9, 9, 9, 9, NULL);
        assert(count == 0);

        fastgrid_remove(g, ti_same);
        fastgrid_remove(g, ti_diff);
        fastgrid_remove(g, ti_solid);
        fastgrid_flush_pending(g);
        g_team_skip[qoid][302] = sv_ts;
        combat_bullet_mask = sv_cmask;
        original_bullet_hit = sv_orig_bh;
        combat_epsilon = sv_eps;
        combat_team_slot = sv_tslot;
        ++g_col_mat_ver;
    }

    /* Compare indexed and ordinary lookup, including a type above the
     * flat-list cutoff and a large-only hit from another cell. */
    static _Alignas(16) uint8_t many[18][560];
    for (int i = 0; i < 18; ++i) {
        *(void **)(many[i] + 0x90) = objs[0];
        float x = i == 17 ? 0 : (i % 3) * 17.0f;
        fastgrid_insert(g, many[i], x, 8, i == 17 ? 1024 : x + 12, 12);
    }
    const int columns[] = {0, 0, 5};
    const int ends[] = {0, 1, 5};
    for (int k = 0; k < 3; ++k) {
        int left = columns[k], right = ends[k];
        ColPair indexed[64];
        count = 0;
        collect_collision_pairs(g, query_inst, left*CELL_SIZE, 0, (right+1)*CELL_SIZE-1, 25,
                                left, 0, right, 0, NULL);
        int n = count;
        assert(n > 0 && (k != 2 || (n == 1 && pairs[0].instB == many[17])));
        memcpy(indexed, pairs, n * sizeof(*pairs));
        g->cell_objs_disabled = 1;
        count = 0;
        collect_collision_pairs(g, query_inst, left*CELL_SIZE, 0, (right+1)*CELL_SIZE-1, 25,
                                left, 0, right, 0, NULL);
        assert(count == n && !memcmp(indexed, pairs, n * sizeof(*pairs)));
        g->cell_objs_disabled = 0;
    }

    /* 5. Clean up test object IDs & restore global pointers */
    g_verify_instnum = 0;
    for (int t = 0; t < NTYPES; t++) {
        uint16_t oid = (uint16_t)(301 + t);
        g_col_mat[qoid][oid] = 0;
        g_obj_ptrs[oid] = NULL;
    }
    g_col_target_cnt[qoid] = 0;
    g_obj_ptrs[qoid] = NULL;
    ++g_col_mat_ver;
    ADDR_G_COLPAIR_COUNT   = sv_cnt;
    ADDR_G_COLPAIR_CAP     = sv_cap;
    ADDR_G_COLPAIR_PTR     = sv_ptr;
    ADDR_G_OVERLAP_COUNTER = sv_ov;
    fastgrid_destroy(g);
}

int main(void) {
    test_step_order();
    test_combat();
    int count = 0, cap = 8, stamp = 5, zero = 0, overlaps = 0;
    void *rp = room;
    ColPair pairs[8], *arr = pairs;
    ADDR_COBJ_FIND_EVENT = (uintptr_t)event;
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
    ADDR_YYGETINT32 = (uintptr_t)getobj;
#ifdef _WIN32
    grid = rt_get_or_create_grid(tree);
    ADDR_COLLISION_POINT_PRECISE = (uintptr_t)point;
    ADDR_COLLISION_ELLIPSE_PRECISE = (uintptr_t)ellipse;
#else
    hook_rtree_ctor(&tree, 0);
    grid = tree.grid;
    ADDR_COLLISION_POINT = (uintptr_t)point;
    ADDR_COLLISION_ELLIPSE = (uintptr_t)ellipse;
#endif
    bind_instance(0, 1);
    test_singleton_with();
    bind_instance(1, 2);
    fastgrid_insert(grid, inst[0], 0, 0, 10, 10);
    /* Keep an unrelated type active so version 4 -> 5 used to alias. */
    *(int *)(obj[3] + 0x94) = 3;
    *(void **)(inst[2] + 0x90) = obj[3];
    fastgrid_insert(grid, inst[2], 100, 100, 110, 110);
    fastgrid_insert(grid, inst[1], 0, 0, 10, 10);
    fastgrid_remove(grid, inst[1]);
    search();
    assert(count == 0);
    g_verify_instnum = 1;
    fastgrid_insert(grid, inst[1], 0, 0, 10, 10);
    search();
    assert(count == 1 && pairs[0].instB == inst[1]);
    g_verify_instnum = 0;
    test_bounds_updates();
    test_masks();
    test_lists();
    test_scalar_order();
    ADDR_UPDATE_RTREE = (uintptr_t)move_instance;
#ifdef _WIN32
    assert(hook_collision_ellipse(NULL, 100, 100, 110, 110, 2, 1, 0, NULL) == inst[1]);
#else
    assert(hook_collision_ellipse(NULL, 2, 1, 0, NULL, 100, 100, 110, 110) == inst[1]);
#endif
    test_distance();
    test_pair_order();
    test_grid_order();
    test_dense_changes();
    test_bulk_delete_order();
    test_cell_types();
    test_eb2_broadphase();
    test_bullet_reflection_orders();
    test_bullet_overrides_and_ccode();
    test_obj_replacement_hierarchy();
    test_bbox_gates();
    test_fast_bbox();
    test_cell_objs_and_lazy_team();
    ADDR_G_OBJHASH_PTR = ADDR_G_PENDING1_ARR = ADDR_G_PENDING2_ARR = 1;
    ADDR_G_INSTHASH_MASK = ADDR_G_INSTHASH_BUCKETS = ADDR_COMPUTE_BBOX = ADDR_DISTANCE_TO_OBJECT = 1;
    assert(spatial_grid_ready() && spatial_distance_ready());
    ADDR_UPDATE_RTREE = 0;
    assert(!spatial_grid_ready());
    ADDR_UPDATE_RTREE = 1;
    ADDR_G_PENDING1_CNT = 0;
    assert(!spatial_grid_ready() && !spatial_distance_ready());
#ifdef _WIN32
    rt_destroy_grid(tree);
    assert(!rt_find_grid(tree));
#else
    hook_rtree_dtor_base(&tree);
#endif
    puts("PASS: step list, dense cell changes, combat events, grid updates, target cache, pair growth and order, mask alias, dense lists, moving ellipse, deleted tiles, "
         "resolver gates");
    return 0;
}
