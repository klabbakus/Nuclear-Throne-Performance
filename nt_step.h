#ifndef NT_STEP_H
#define NT_STEP_H

/* The first with-loop of event_perform_step_for_gameobjects only builds
 * a list. No step callbacks run until the list is sorted. Learn membership
 * and the high 32 order bits from the runner's first visit to each type.
 * The low 32 bits always come from the current instance. */
typedef struct {
    uintptr_t begin, advance;
    const int32_t *add;
    RValue *(*invoke)(void *, void *, RValue *, int, int, RValue **);
    uint8_t (*truth)(const RValue *);
} StepDispatch;
static StepDispatch step_dispatch;

typedef struct {
    uint32_t pass, order;
    uint8_t included;
} StepType;
static StepType step_types[MAX_OBJ_TYPES];
static uint32_t step_pass;
static SWithIterator *step_iter;

static void step_begin(SWithIterator *iter) {
    step_iter = iter;
    if (!++step_pass) {
        memset(step_types, 0, sizeof(step_types));
        step_pass = 1;
    }
}

static inline uint8_t iter_next(SWithIterator *it, void **self) {
    if (!it->buf) return 0;
    void *next = *--it->cur;
    if (!next) return 0;
    *self = next;
    return 1;
}

/* The built-in object_index and id getters use these fields on ordinary
 * instances. Named special instances stay on the original path. */
static inline int step_type(void *self) {
    return *(const int32_t *)((uint8_t *)self + 0xc0);
}
static inline uint32_t step_id(void *self) {
    return *(const uint32_t *)((uint8_t *)self + 0xbc);
}

/* Offsets from the iterator to YYC locals in the fingerprinted routine.
 * Only access them for the exact caller, same iterator and matching frame. */
#ifdef _WIN32
enum { STEP_SELF=0x98, STEP_OTHER=0xa0, STEP_FLAG=-0x248, STEP_LIST=-0x1c0,
       STEP_PACKED=-0x38, STEP_INDEX=-0x88 };
#else
enum { STEP_SELF=0x1d0, STEP_OTHER=0x1c8, STEP_FLAG=0x60, STEP_LIST=0xd0,
       STEP_PACKED=0x170, STEP_INDEX=0x120 };
#endif

static __attribute__((noinline)) uint8_t step_next(SWithIterator *it, void **self, void **other) {
    uintptr_t base = (uintptr_t)it;
    const RValue *flag = (const RValue *)(base + STEP_FLAG);
    const RValue *packed = (const RValue *)(base + STEP_PACKED);
    RValue *list = (RValue *)(base + STEP_LIST);
    const RValue *index = (const RValue *)(base + STEP_INDEX);
    if ((uintptr_t)self != base + STEP_SELF || (uintptr_t)other != base + STEP_OTHER ||
        !*self || *step_dispatch.add < 0 || flag->kind != 7 || (unsigned)flag->i32 > 1 ||
        list->kind != 15 || (uint64_t)list->i64 >> 32 != 0x2000001) return iter_next(it, self);
    int oid = step_type(*self);
    if ((unsigned)oid >= MAX_OBJ_TYPES || index->kind != 15 || index->i32 != oid ||
        (uint64_t)index->i64 >> 32 != 0x1000000 || step_id(*self) < 100000)
        return iter_next(it, self);
    int included = step_dispatch.truth(flag);
    if (included && (packed->kind != 10 || (uint32_t)packed->i32 != step_id(*self)))
        return iter_next(it, self);
    uint32_t order = included ? (uint64_t)packed->i64 >> 32 : 0;
    StepType *entry = &step_types[oid];
    GRID_COUNT(step_checked, g_verify_instnum && entry->pass == step_pass);
    if (g_verify_instnum && entry->pass == step_pass &&
        (entry->included != included || entry->order != order)) {
        nt_log(NT_LOG_TAG " VERIFY MISMATCH step order for type %d\n", oid);
    }
    *entry = (StepType){step_pass, order, included};
    /* In verification mode let YYC assemble every key and compare each
     * repeated type against the prediction instead of shortcutting it. */
    if (g_verify_instnum) return iter_next(it, self);
    while (iter_next(it, self)) {
        int type = step_type(*self);
        if ((unsigned)type >= MAX_OBJ_TYPES || step_types[type].pass != step_pass ||
            *(void **)((uint8_t *)*self + 0x28) || step_id(*self) < 100000) return 1;
        GRID_COUNT(step_reused, 1);
        if (!step_types[type].included) continue;
        RValue key = {.kind=10, .i64=(int64_t)(((uint64_t)step_types[type].order << 32) | step_id(*self))};
        RValue result = {.kind=5};
        RValue *args[] = {list, &key};
        step_dispatch.invoke(*self, *other, &result, 2, *step_dispatch.add, args);
    }
    return 0;
}

#include "nt_alarm.h"
#include "nt_bloom.h"

/* Other callers use the exact three operations of the fingerprinted
 * next routine, including advancing the cursor to its null sentinel. */
static uint8_t hook_iter_next(SWithIterator *it, void **self, void **other) {
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    if (caller == alarm_dispatch.advance) return alarm_next(it, self);
    if (caller == step_dispatch.advance && step_iter == it)
        return step_next(it, self, other);
    if (caller >= bloom.advance[0] && caller <= bloom.advance[3] &&
        (caller == bloom.advance[0] || caller == bloom.advance[1] ||
         caller == bloom.advance[2] || caller == bloom.advance[3])) return bloom_next(it, self);
    return iter_next(it, self);
}

static int patch_jump(uintptr_t target_va, void *hook_fn);
static void install_step(const CombatImage *img) {
#ifdef _WIN32
    const unsigned size=0xb11, next_size=0x21, begin=0x5a9, advance=0xaef;
    const unsigned add=0xab4, invoke=0xad5, truth=0x8d6;
    const uint32_t hash=0x48a892c7, next_hash=0xc0982ae5;
#else
    const unsigned size=0xaf9, next_size=0x28, begin=0x5a5, advance=0xad4;
    const unsigned add=0xa9d, invoke=0xab7, truth=0x88a;
    const uint32_t hash=0xe94f40db, next_hash=0xedb6a283;
#endif
    uintptr_t *entry = combat_entry(img, "gml_Script_event_perform_step_for_gameobjects", size, hash);
    if (!entry || combat_ref(*entry, begin) != ADDR_WITH_ITER_NEW) return;
    uintptr_t next = combat_ref(*entry, advance);
    uintptr_t call = combat_ref(*entry, invoke), test = combat_ref(*entry, truth);
    const int32_t *slot = combat_slot(img, combat_ref(*entry, add), "ds_list_add");
    if (!slot || !combat_in(call, 1, img->code, img->code_end) ||
        !combat_in(test, 1, img->code, img->code_end) ||
        !combat_in(next, next_size, img->code, img->code_end) ||
        combat_fingerprint(next, next_size) != next_hash) return;
    if (!patch_jump(next, hook_iter_next)) {
        step_dispatch = (StepDispatch){*entry+begin, *entry+advance, slot, (void *)call, (void *)test};
        install_alarms(img, next);
        install_bloom(img, next);
    }
}
#endif
