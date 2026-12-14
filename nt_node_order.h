#ifndef NT_NODE_ORDER_H
#define NT_NODE_ORDER_H

/* Lookup used by both vector maintenance and scalar collision tie-breaking. */
static inline NodeMapSlot *nodemap_recursive(void *obj, void *inst) {
    if (!g_nodemap.slots) return NULL;
    uintptr_t ot = (uintptr_t)obj | 1u;
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g_nodemap.cap - 1;
    uint32_t idx = (uint32_t)mix64(ot ^ (ik * 0x9e3779b97f4a7c15ULL)) & mask;
    for (;;) {
        uintptr_t cur = g_nodemap.slots[idx].obj_tag;
        if (cur == 0) return NULL;
        if (cur == ot && g_nodemap.slots[idx].inst == ik) {
            return &g_nodemap.slots[idx];
        }
        idx = (idx + 1) & mask;
    }
}

static inline void nodemap_update_vidx(void *obj, void *inst, uint32_t vec_idx) {
    NodeMapSlot *slot = nodemap_recursive(obj, inst);
    if (slot) slot->vec_idx = vec_idx;
}

static inline uint32_t recursive_index(int32_t oid, void *inst) {
    const ObjVec *v = &g_obj_vecs[oid];
    if (v->dirty || !g_obj_by_id[oid]) return UINT32_MAX;
    NodeMapSlot *slot = nodemap_recursive(g_obj_by_id[oid], inst);
    if (!slot || slot->vec_idx >= v->len || v->items[slot->vec_idx] != inst)
        return UINT32_MAX;
    return slot->vec_idx;
}
#endif
