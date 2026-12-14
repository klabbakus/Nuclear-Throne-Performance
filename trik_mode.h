#ifndef TRIK_MODE_H
#define TRIK_MODE_H

/* The proxy stays resident across mod unloads. Only the mod's queries
 * on the game thread change the lifetime of the performance hooks. */
static int trik_active, trik_grid;

static void trik_rebuild(void) {
#ifdef TRIK_REBUILD_CALL
    TRIK_REBUILD_CALL(g_a.rebuild_all_rtrees);
#else
    typedef void (*Rebuild)(uint8_t);
    ((Rebuild)g_a.rebuild_all_rtrees)(0);
#endif
}

/* Index instances created before /loadmod in the original list order.
 * In particular, appending a new instance must not hide an older one. */
static void trik_index_existing(GMObjHash *objects) {
    if (!objects || !objects->buckets) return;
    for (int i = 0; i <= objects->mask; ++i) {
        for (GMHashNode *node = objects->buckets[i].head; node; node = node->next) {
            void *obj = node->val;
            if (!obj) continue;
            uint32_t id = (uint32_t)cobj_id(obj);
            if (id >= MAX_OBJ_TYPES) continue;
            g_obj_by_id[id] = obj;
            for (CListNode *n = *cobj_head(obj); n && n->inst; n = n->next) {
                nodemap_put(obj, n->inst, 0, n, UINT32_MAX);
                note_instance_marked(n->inst);
            }
            for (CListNode *n = *cobj_rec_head(obj); n && n->inst; n = n->next) {
                uint32_t index = objvec_push(&g_obj_vecs[id], n->inst);
                nodemap_put(obj, n->inst, 1, n, index);
            }
        }
    }
}

/* Release everything tied to this room or installation. In particular,
 * clear pointers and capacities together before indexing a different room. */
static void trik_reset_state(void) {
    for (int i = 0; i < MAX_OBJ_TYPES; ++i) free(g_obj_vecs[i].items);
    memset(g_obj_vecs, 0, sizeof g_obj_vecs);
    memset(g_obj_by_id, 0, sizeof g_obj_by_id);
    memset(g_obj_ver, 0, sizeof g_obj_ver);
    memset(g_obj_rem_ver, 0, sizeof g_obj_rem_ver);
    free(g_nodemap.slots);
    g_nodemap = (NodeMap){0};
    free(g_marked_set.slots);
    g_marked_set = (MarkedSet){0};
    g_tracked_marked = 0;
    memset(g_obj_marked, 0, sizeof g_obj_marked);

    /* With no known objects, rebuild only clears derived metadata. */
    g_known_obj_cnt = 0;
    memset(g_obj_ptrs, 0, sizeof g_obj_ptrs);
    rebuild_obj_registry();
    g_var_team_id_cached = -2;
    memset(g_mask_meta, 0, sizeof g_mask_meta);
    for (int i = 0; i < BBOX_CACHE_SLOTS; ++i) {
        BBoxCache *bc = &g_bbox_cache[i];
        cellmap_free(&bc->cells);
        free(bc->entries);
        free(bc->large.items);
        free(bc->large.blocks);
    }
    memset(g_bbox_cache, 0, sizeof g_bbox_cache);
    g_bbox_cache_lru = 0;
    memset(&g_bbox_fast, 0, sizeof g_bbox_fast);

    /* A later installation may enable a different subset of features. */
    original_bullet_hit = original_enemy_contact = NULL;
    combat_eb4_hit = combat_idpd_hit = NULL;
    combat_team_slot = combat_size_slot = NULL;
    combat_epsilon = NULL;
    combat_bullet_mask = combat_use_ccode = 0;
    memset(combat_defer, 0, sizeof combat_defer);
    movement = (EnemyMovement){0};
    step_dispatch = (StepDispatch){0};
    step_iter = NULL;
    memset(&alarm_dispatch, 0, sizeof alarm_dispatch);
    memset(&bloom, 0, sizeof bloom);
    g_verify_instnum = 0;

    orig_cobj_clear_instances = NULL;
    orig_rtree_dtor = NULL;
    orig_instance_destroy_impl = NULL;
    orig_with_iter_obj = NULL;
    orig_with_iter_new = NULL;
    orig_distance_to_object = NULL;
    orig_collision_point = NULL;
    orig_instance_position = NULL;
    orig_collision_ellipse = NULL;
    orig_precise_collision = NULL;
    if (g_tramp_page) VirtualFree(g_tramp_page, 0, MEM_RELEASE);
    g_tramp_page = NULL;
    g_tramp_used = 0;
    trik_failed = 0;
}

static int trik_disable(void) {
    if (!trik_active) return 0;
    for (int i = 0; i < MAX_RTREE_SLOTS; ++i)
        if (g_rt_map[i].grid && g_rt_map[i].grid->search_depth) return 0;
    if (!trik_restore()) return 0;
    /* Restore every native root before the original destructors see it.
     * Their old contents are stale. Rebuild them from live instances. */
    for (int i = 0; i < MAX_RTREE_SLOTS; ++i) rt_destroy_grid(g_rt_map[i].rt);
    if (trik_grid) trik_rebuild();
    trik_reset_state();
    nt_log(NT_LOG_TAG " trik mode disabled\n");
    if (g_log_fp) fclose(g_log_fp);
    g_log_fp = NULL;
    trik_grid = trik_active = 0;
    return 1;
}

static int trik_enable(void) {
    if (trik_active) return !trik_failed;
    if (!is_nt_exe_name()) return 0;
    PEImage img;
    if (!pe_parse_main_module(&img)) return 0;
    nt_resolve_addrs_win(&g_a);
    /* Only use the inspected rebuild(false) implementation. It reconstructs
     * all three trees using the current room, including stationary objects. */
    uintptr_t rebuild = g_a.rebuild_all_rtrees;
    if (!combat_in(rebuild, 0x480, img.text_start, img.text_end) ||
        combat_fingerprint(rebuild, 0x480) != 0x21e53535 ||
        !ADDR_G_OBJHASH_PTR || !ADDR_G_RUNROOM) return 0;

    int want_dump = env_is_1("NT_FASTCOL_DUMP_ADDRS");
    if (env_is_1("NT_FASTCOL_LOG") || want_dump || env_is_1("NT_FASTCOL_VERIFY"))
        g_log_fp = fopen("nt_fastcol.log", "w");
    if (want_dump) {
        nt_dump_addrs_win(&g_a, stderr);
        if (g_log_fp) nt_dump_addrs_win(&g_a, g_log_fp);
    }
    trik_active = 1;
    trik_index_existing(*(GMObjHash **)ADDR_G_OBJHASH_PTR);
    int grid = nt_fastcol_init_common();
#ifdef NT_MOUSE_TAPS
    nt_log(NT_LOG_TAG " MouseTaps=%d\n", install_mouse_taps());
#endif
    if (trik_failed || !trik_count) {
        trik_disable();
        return 0;
    }
    trik_grid = grid;
    if (grid) trik_rebuild();
    return 1;
}

int trik_switch(int enable) {
    return enable ? trik_enable() : trik_disable();
}
#endif
