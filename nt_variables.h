#ifndef NT_VARIABLES_H
#define NT_VARIABLES_H

/* YYVarsMap is a Robin Hood table on both runners. Never retain a bucket or
 * RValue across a callback. The game can rehash a map or change a team. */
static inline const YYVarsMap *live_map(void *inst) {
    return *(const YYVarsMap *const *)((const uint8_t *)inst + 0x48);
}

static inline const RValue *combat_lookup(void *inst, int32_t id) {
    if (!inst || (uint32_t)id >= INT32_MAX) return NULL;
    const YYVarsMap *map = live_map(inst);
    if (!map || !map->buckets || map->size <= 0 || map->mask != map->size - 1) return NULL;
    uint32_t key = (uint32_t)id + 1, mask = map->mask;
    uint32_t index = key & mask;
    for (uint32_t probe = 0; probe <= mask; ++probe) {
        const YYVarBucket *entry = &map->buckets[index];
        uint32_t k = entry->key;
        if (k == key) return entry->val;
        if (!k || probe > ((index - k) & mask)) break;
        index = (index + 1) & mask;
    }
    return NULL;
}

static inline int cinst_get_real_var(void *inst, int32_t id, double *out) {
    const RValue *v = combat_lookup(inst, id);
    if (!v || (v->kind & 0xffffffu)) return 0;
    *out = v->val;
    return 1;
}

/* Probe both live home buckets together so the CPU can overlap their
 * independent loads. Displaced entries use the full lookup. */
static inline int combat_real_pair(void *a, void *b, int32_t id, double *x, double *y) {
    if ((uint32_t)id >= INT32_MAX) return 0;
    const YYVarsMap *ma = live_map(a), *mb = live_map(b);
    if (!ma || !mb || !ma->buckets || !mb->buckets || ma->size <= 0 || mb->size <= 0 ||
        ma->mask != ma->size - 1 || mb->mask != mb->size - 1) return 0;
    int32_t key = id + 1;
    const YYVarBucket *ba = &ma->buckets[key & ma->mask], *bb = &mb->buckets[key & mb->mask];
    const RValue *va = __builtin_expect(ba->key == key, 1) ? ba->val : combat_lookup(a, id);
    const RValue *vb = __builtin_expect(bb->key == key, 1) ? bb->val : combat_lookup(b, id);
    if (!va || !vb || ((va->kind | vb->kind) & 0xffffffu)) return 0;
    *x = va->val;
    *y = vb->val;
    return 1;
}
#endif
