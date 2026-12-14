#ifndef NT_SPATIAL_H
#define NT_SPATIAL_H

/* The two runners have different command signatures. Keep the grid traversal,
 * filtering, and cache invariants identical behind those ABI adapters. */
static int spatial_distance_ready(void) {
    return ADDR_DISTANCE_TO_OBJECT && ADDR_COMPUTE_BBOX && ADDR_YYGETINT32 &&
           ADDR_G_OBJHASH_PTR && ADDR_G_CURRENT_STAMP && ADDR_G_PENDING1_CNT &&
           ADDR_G_PENDING2_CNT && ADDR_G_INSTHASH_MASK && ADDR_G_INSTHASH_BUCKETS;
}

static int spatial_grid_ready(void) {
    /* hook_instance_number reads these even when its own detour is disabled. */
    return ADDR_GET_RTREE && ADDR_UPDATE_RTREE && ADDR_DS_LIST_ADD_RVAL &&
           ADDR_G_OBJHASH_PTR && ADDR_G_RUNROOM && ADDR_G_PENDING1_CNT &&
           ADDR_G_PENDING2_CNT && ADDR_G_PENDING1_ARR && ADDR_G_PENDING2_ARR &&
           ADDR_G_MARKED_CNT && ADDR_G_DELAYED_DESTROY_CNT;
}

typedef struct {
    void *self, *list, *result;
    int32_t oid, layer;
    uint8_t prec, notme, ellipse, fallback;
    uint32_t best_index;
    CellBucket *single;
    float x1, y1, x2, y2;
    float left, top, right, bottom;
    /* Only allocated for list verification. No writes to the game list on replay. */
    void **check;
    size_t count, capacity;
} SpatialQuery;

static inline int spatial_hit(const SpatialQuery *q, void *inst) {
    if ((q->notme && inst == q->self) || (cinst_flags(inst) & 0x100003u)) return 0;
    if (q->layer >= 0 && cinst_rtree_layer(inst) != q->layer) return 0;
    return q->ellipse
        ? gm_collision_ellipse(inst, q->prec, q->x1, q->y1, q->x2, q->y2)
        : gm_collision_point(inst, q->prec, q->x1, q->y1);
}

/* A single exact-type bucket can stop on the first hit when its order is
 * proven. Push and swap removal invalidate the bucket, while object list
 * changes invalidate the version. Never reorder the collision pair buckets. */
static int spatial_bucket_ordered(CellBucket *b, const FastGrid *g, int32_t oid) {
    if (b->count < 2) return 1;
    if (g_obj_vecs[oid].dirty) return 0;
    if (b->order_known && b->order_version == g_obj_ver[oid]) return b->ordered;
    b->order_version = g_obj_ver[oid];
    b->order_known = 1;
    uint32_t previous = 0;
    for (uint32_t i = 0; i < b->count; i++) {
        uint32_t rank = recursive_index(oid, g->items[b->items[i]].inst);
        if (rank == UINT32_MAX || (i && rank <= previous)) {
            b->ordered = 0;
            return 0;
        }
        previous = rank;
    }
    b->ordered = 1;
    return 1;
}

/* Buckets use swap removal and group descendants by type. The runner instead
 * returns the first matching instance in the requested type's recursive list.
 * Only look up vector positions when there is competition for a scalar hit. */
static inline int spatial_visit(SpatialQuery *q, void *inst) {
    if (!spatial_hit(q, inst)) return 0;
    if (!q->list) {
        if (!q->result) {
            q->result = inst;
            q->best_index = UINT32_MAX;
            return 0;
        }
        if (q->best_index == UINT32_MAX)
            q->best_index = recursive_index(q->oid, q->result);
        if (!q->best_index) return 1;
        uint32_t index = recursive_index(q->oid, inst);
        if (index == UINT32_MAX || q->best_index == UINT32_MAX) {
            q->fallback = 1;
            return 1;
        }
        if (index < q->best_index) {
            q->best_index = index;
            q->result = inst;
        }
        return !q->best_index;
    }
    if (q->check) {
        if (q->count < q->capacity) q->check[q->count] = inst;
        q->count++;
    }
    gm_ds_list_add_inst(q->list, inst);
    return 0;
}

/* Each normally sized instance is in every cell of a rectangle. Only its
 * first cell shared with the query may report it. No hit limit, allocation,
 * generation counter, or mutable state shared with nested queries. */
static inline int first_shared_cell(int x, int y, int x0, int y0, int ix, int iy) {
    return (x == x0 || x == ix) && (y == y0 || y == iy);
}

static inline int grid_bucket(SpatialQuery *q, const FastGrid *g, const CellBucket *b,
                              int cells, int x, int y, int x0, int y0) {
    for (uint32_t i = 0; i < b->count; i++) {
        uint32_t id = b->items[i];
        const GridHot *it = &g->items[id];
        if (!it->alive || !aabb_overlaps(it, q->left, q->top, q->right, q->bottom)) continue;
        if (cells && (x != x0 || y != y0) &&
            !first_shared_cell(x, y, x0, y0, g->cold[id].cx0, g->cold[id].cy0)) continue;
        if (spatial_visit(q, it->inst)) return 1;
        if (q->single && q->result) {
            if (spatial_bucket_ordered(q->single, g, q->oid)) return 1;
            q->single = NULL;
        }
    }
    return 0;
}

static int spatial_grid_query(SpatialQuery *q) {
    if (q->layer > 0) return 0;
    int x0 = coord_to_cell(q->left), y0 = coord_to_cell(q->top);
    int x1 = coord_to_cell(q->right), y1 = coord_to_cell(q->bottom);
    int64_t cells = (int64_t)(x1 - x0 + 1) * (y1 - y0 + 1);
    if (x1 < x0 || y1 < y0 || cells > 64) return 0;

    /* Updating can register new descendants. Read the type list only afterwards. */
    gm_update_rtree();
    FastGrid *g = spatial_grid();
    if (!g) return 0;
    fastgrid_flush_pending(g);
    uint16_t n = g_obj_desc_cnt[q->oid];
    if (!n) return 0;
    const uint16_t *types = g_obj_desc[q->oid];
    int32_t live = hook_instance_number(q->oid);
    if (live == 0) return 1;
    uint32_t tracked = 0;
    for (uint16_t d = 0; d < n; d++) tracked += g->obj_flat[types[d]].count;
    if (live < 0 || tracked < (uint32_t)live) return 0;

    for (uint16_t d = 0; d < n; d++) {
        uint16_t oid = types[d];
        CellBucket *flat = &g->obj_flat[oid];
        if (!flat->count) continue;
        int exact = !q->list && n == 1 && oid == q->oid;
        if (flat->count <= (q->ellipse ? 16u : 12u)) {
            if (exact) q->single = flat;
            if (grid_bucket(q, g, flat, 0, 0, 0, 0, 0)) return 1;
            continue;
        }
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                uint32_t id = cellmap_get(&g->obj_cells, make_cell_key(oid, x, y));
                if (id && exact && cells == 1 && !g->obj_large[oid].count)
                    q->single = &g->obj_cells.buckets[id];
                if (id && grid_bucket(q, g, &g->obj_cells.buckets[id], 1, x, y, x0, y0))
                    return 1;
            }
        }
        if (grid_bucket(q, g, &g->obj_large[oid], 0, 0, 0, 0, 0)) return 1;
    }
    return 1;
}

static void static_tile_point_query(SpatialQuery *q) {
    BBoxCache *bc = bbox_cache_get(q->oid);
    int x0 = bbox_coord_to_cell(q->left), y0 = bbox_coord_to_cell(q->top);
    int x1 = bbox_coord_to_cell(q->right), y1 = bbox_coord_to_cell(q->bottom);
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            uint32_t id = cellmap_get(&bc->cells, make_cell_key(0, x, y));
            if (!id) continue;
            const CellBucket *b = &bc->cells.buckets[id];
            for (uint32_t i = 0; i < b->count; i++) {
                const BBoxEntry *e = &bc->entries[b->items[i]];
                if (e->l > q->right || e->r < q->left || e->t > q->bottom || e->b < q->top) continue;
                if ((x != x0 || y != y0) &&
                    !first_shared_cell(x, y, x0, y0, bbox_coord_to_cell(fminf(e->l, e->r)),
                                       bbox_coord_to_cell(fminf(e->t, e->b)))) continue;
                if (spatial_visit(q, e->inst)) return;
            }
        }
    }
    for (uint32_t i = 0; i < bc->large.count; i++) {
        const BBoxEntry *e = &bc->entries[bc->large.items[i]];
        if (e->l > q->right || e->r < q->left || e->t > q->bottom || e->b < q->top) continue;
        if (spatial_visit(q, e->inst)) return;
    }
}

/* A list command has side effects. Check its multiset against the unindexed
 * recursive object list using the runner's predicates instead of appending twice. */
static void verify_spatial_list(SpatialQuery *q, void *obj) {
    size_t remaining = q->count;
    int mismatch = remaining > q->capacity;
    for (CListNode *n = *cobj_rec_head(obj); n && !mismatch; n = n->next) {
        if (!n->inst || !spatial_hit(q, n->inst)) continue;
        size_t i = 0;
        while (i < remaining && q->check[i] != n->inst) i++;
        if (i == remaining) mismatch = 1;
        else q->check[i] = q->check[--remaining];
    }
    if (mismatch || remaining)
        nt_log(NT_LOG_TAG " VERIFY MISMATCH %s list(oid=%d)\n",
               q->ellipse ? "ellipse" : "point", q->oid);
}

/* A false return always means no result was emitted. */
static int spatial_query(SpatialQuery *q) {
    if ((uint32_t)q->oid >= MAX_OBJ_TYPES ||
        *(const int32_t *)(uintptr_t)ADDR_G_PENDING1_CNT ||
        *(const int32_t *)(uintptr_t)ADDR_G_PENDING2_CNT) return 0;
    q->left   = (q->x1 < q->x2 ? q->x1 : q->x2) - 1.0f;
    q->right  = (q->x1 > q->x2 ? q->x1 : q->x2) + 1.0f;
    q->top    = (q->y1 < q->y2 ? q->y1 : q->y2) - 1.0f;
    q->bottom = (q->y1 > q->y2 ? q->y1 : q->y2) + 1.0f;
    void *obj = NULL;
    if (g_verify_instnum && q->list) {
        obj = gm_find_object_by_id(q->oid);
        if (!obj || *cobj_rec_count(obj) < 0) return 0;
        q->capacity = (size_t)*cobj_rec_count(obj) + 1;
        q->check = malloc(q->capacity * sizeof(void *));
        if (!q->check) return 0;
    }
    int handled = spatial_grid_query(q);
    if (!handled && !q->ellipse && is_static_tile_obj(q->oid)) {
        static_tile_point_query(q);
        handled = 1;
    }
    if (q->check) {
        if (handled) verify_spatial_list(q, obj);
        free(q->check);
        q->check = NULL;
    }
    return handled && !q->fallback;
}

static void *verified_result(const SpatialQuery *q, void *original) {
    if (q->result != original)
        nt_log(NT_LOG_TAG " VERIFY MISMATCH %s(oid=%d) fast=%p orig=%p\n",
               q->ellipse ? "ellipse" : "point", q->oid, q->result, original);
    return original;
}

#ifdef _WIN32
static void *hook_collision_point(void *self, float x, float y, int32_t oid,
                                  uint8_t prec, uint8_t notme, void *list) {
#define ORIGINAL_POINT() orig_collision_point(self, x, y, oid, prec, notme, list)
#else
static void *hook_instance_position(void *self, int32_t oid, uint8_t prec, uint8_t notme,
                                    void *list, float x, float y) {
#define ORIGINAL_POINT() orig_instance_position(self, oid, prec, notme, list, x, y)
#endif
    SpatialQuery q = {.self=self, .oid=oid, .layer=-1, .list=list, .prec=prec, .notme=notme,
                      .x1=x, .y1=y, .x2=x, .y2=y};
    if (!spatial_query(&q)) return ORIGINAL_POINT();
    if (g_verify_instnum && !list) return verified_result(&q, ORIGINAL_POINT());
    return q.result;
#undef ORIGINAL_POINT
}

#ifdef _WIN32
static void *hook_instance_position(float x, float y, int32_t layer, int32_t oid, void *list) {
#define ORIGINAL_POSITION() orig_instance_position(x, y, layer, oid, list)
#else
static void *hook_instance_pos_cmd(int32_t layer, int32_t oid, void *list, float x, float y) {
#define ORIGINAL_POSITION() orig_instance_pos_cmd(layer, oid, list, x, y)
#endif
    SpatialQuery q = {.oid=oid, .layer=layer, .list=list, .prec=1, .x1=x, .y1=y, .x2=x, .y2=y};
    if (!spatial_query(&q)) return ORIGINAL_POSITION();
    if (g_verify_instnum && !list) return verified_result(&q, ORIGINAL_POSITION());
    return q.result;
#undef ORIGINAL_POSITION
}

#ifdef _WIN32
static void *hook_collision_ellipse(void *self, float x1, float y1, float x2, float y2,
                                    int32_t oid, uint8_t prec, uint8_t notme, void *list) {
#define ORIGINAL_ELLIPSE() orig_collision_ellipse(self, x1, y1, x2, y2, oid, prec, notme, list)
#else
static void *hook_collision_ellipse(void *self, int32_t oid, uint8_t prec, uint8_t notme,
                                    void *list, float x1, float y1, float x2, float y2) {
#define ORIGINAL_ELLIPSE() orig_collision_ellipse(self, oid, prec, notme, list, x1, y1, x2, y2)
#endif
    SpatialQuery q = {.self=self, .oid=oid, .layer=-1, .list=list, .prec=prec, .notme=notme,
                      .ellipse=1, .x1=x1, .y1=y1, .x2=x2, .y2=y2};
    if (!spatial_query(&q)) return ORIGINAL_ELLIPSE();
    if (g_verify_instnum && !list) return verified_result(&q, ORIGINAL_ELLIPSE());
    return q.result;
#undef ORIGINAL_ELLIPSE
}
#endif
