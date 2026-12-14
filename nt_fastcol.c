#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#else
#define _GNU_SOURCE
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "nt_resolver_win.h"
#else
#include "nt_resolver.h"
#endif

/* ============================================================================
 * nt_fastcol — Performance Patch for Nuclear Throne (Linux & Windows x86-64)
 *
 * 100% dynamic runtime resolution (ELF64 on Linux, PE64 on Windows — ASLR-safe,
 * zero hardcoded addresses, object IDs, or variable IDs):
 *   - Fix C:   O(1) CObjectGM::AddInstance / RemoveInstance + ObjVec
 *   - Fix A+B: 32x32 FastGrid + 32B GridHot + collision matrix + same-team/EB2 skip
 *              + NoRebuild bypass for full-room RTree destruction on >=250 kills
 *   - Fix D:   Resize g_InstanceHash 512 -> 131,072 buckets before static ctors
 *   - Fix E:   O(1) exact instance_number(obj_id) with self-verified marked count
 *   - Fix F:   Single-pass contiguous `with (obj)` + pooled buffers + zero-malloc
 *              `with (inst_id)`
 *   - Fix G:   2D Amanatides-Woo DDA grid raycast for collision_line
 *   - Fix H:   O(1) expanding-ring BBoxGridCache for distance_to_object
 *   - Fix I:   O(1) FastGrid + incremental BBoxGridCache for collision_point & instance_position
 *   - Fix J:   FastGrid query for collision_ellipse
 *   - Fix K:   64-bit word-at-a-time CSprite::PreciseCollision + MaskMetaCache
 * ============================================================================ */

/* ---- Dynamically resolved runtime addresses & platform logging ---- */
#ifdef _WIN32
static NTAddrsWin g_a;
static FILE *g_log_fp = NULL;
#define NT_LOG_TAG "[nt_fastcol_win]"

static void nt_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
    if (g_log_fp) {
        va_start(ap, fmt);
        vfprintf(g_log_fp, fmt, ap);
        va_end(ap);
        fflush(g_log_fp);
    }
}
#else
static NTAddrs g_a;
#define NT_LOG_TAG "[nt_fastcol]"
#define nt_log(...) fprintf(stderr, __VA_ARGS__)
#endif

/* Shared dynamically resolved runtime addresses */
#define ADDR_YYALLOC                 (g_a.yyalloc)
#define ADDR_YYFREE                  (g_a.yyfree)
#define ADDR_YYREALLOC               (g_a.yyrealloc)
#define ADDR_MEM_FILE_STR            (g_a.mem_file_str)
#define ADDR_OBJ_FILE_STR            (g_a.obj_file_str)

#define ADDR_COBJ_ADD_INSTANCE       (g_a.cobj_add_instance)
#define ADDR_COBJ_REMOVE_INSTANCE    (g_a.cobj_remove_instance)
#define ADDR_COBJ_CLEAR_INSTANCES    (g_a.cobj_clear_instances)
#define ADDR_COBJ_FIND_EVENT         (g_a.cobj_find_event)

#define ADDR_RTREE_SEARCH            (g_a.rtree_search)
#define ADDR_ON_RTREE_OVERLAP        (g_a.on_rtree_overlap)
#define ADDR_CB_PLACE_FREE           (g_a.cb_place_free)
#define ADDR_CB_INSTANCE_PLACE       (g_a.cb_instance_place)
#define ADDR_CB_PLACE_EMPTY          (g_a.cb_place_empty)
#define ADDR_CB_COLLISION_SHAPE      (g_a.cb_collision_shape)
#define ADDR_CB_COLLISION_LINE       (g_a.cb_collision_line)
#define ADDR_G_TARGET_OBJ_ID         (g_a.g_target_obj_id)
#define ADDR_GET_RTREE               (g_a.get_rtree)
#define ADDR_UPDATE_RTREE            (g_a.update_rtree)

#define ADDR_DISTANCE_TO_OBJECT      (g_a.distance_to_object)
#define ADDR_INSTANCE_POSITION_CMD   (g_a.instance_position_cmd)
#define ADDR_COLLISION_ELLIPSE_CMD   (g_a.collision_ellipse_cmd)
#define ADDR_COMPUTE_BBOX            (g_a.compute_bbox)
#define ADDR_DS_LIST_ADD_RVAL        (g_a.ds_list_add_rval)
#define ADDR_YYGETINT32              (g_a.yygetint32)
#define ADDR_FIND_VAR_SLOT           (g_a.find_var_slot)

#define ADDR_G_OVERLAP_COUNTER       (g_a.g_overlap_counter)
#define ADDR_G_COLPAIR_COUNT         (g_a.g_colpair_count)
#define ADDR_G_COLPAIR_CAP           (g_a.g_colpair_cap)
#define ADDR_G_COLPAIR_PTR           (g_a.g_colpair_ptr)
#define ADDR_G_CURRENT_STAMP         (g_a.g_current_stamp)

#define ADDR_INSTHASH_INIT_ALLOC_IMM (g_a.insthash_init_alloc_imm)
#define ADDR_INSTHASH_INIT_MEM_IMM   (g_a.insthash_init_mem_imm)
#define ADDR_G_INSTHASH_BUCKETS      (g_a.g_insthash_buckets)
#define ADDR_G_INSTHASH_MASK         (g_a.g_insthash_mask)
#define ADDR_G_OBJHASH_PTR           (g_a.g_objhash_ptr)
#define ADDR_G_RUNROOM               (g_a.g_runroom)
#define ADDR_G_PENDING1_ARR          (g_a.g_pending1_arr)
#define ADDR_G_PENDING1_CNT          (g_a.g_pending1_cnt)
#define ADDR_G_PENDING2_ARR          (g_a.g_pending2_arr)
#define ADDR_G_PENDING2_CNT          (g_a.g_pending2_cnt)
#define ADDR_G_MARKED_CNT            (g_a.g_marked_cnt)
#define ADDR_G_DELAYED_DESTROY_CNT   (g_a.g_delayed_destroy_cnt)
#define ADDR_G_HAS_MARKED_ACTIVE     (g_a.g_has_marked_active)
#define ADDR_G_HAS_MARKED_DEACTIVE   (g_a.g_has_marked_deactive)
#define ADDR_YYERROR                 (g_a.yyerror)
#define ADDR_YYERROR_NOT_INST_STR    (g_a.yyerror_not_inst_str)
#define ADDR_PERFORM_EVENT           (g_a.perform_event)
#define ADDR_INSTANCE_NUMBER         (g_a.instance_number)
#define ADDR_MARK_FOR_DELETION       (g_a.mark_for_deletion)
#define ADDR_WITH_ITER_OBJ           (g_a.with_iter_obj)
#define ADDR_WITH_ITER_NEW           (g_a.with_iter_new)
#define ADDR_WITH_ITER_DEL           (g_a.with_iter_del)
#define ADDR_PRECISE_COLLISION       (g_a.precise_collision)
#define ADDR_G_EPSILON               (g_a.g_epsilon)
#define ADDR_REBUILD_THRESH_IMM1     (g_a.rebuild_thresh_imm1)
#define ADDR_G_PROF_ENABLED          (g_a.g_prof_enabled)
#define ADDR_G_SPRITE_COUNT          (g_a.g_sprite_count)
#define ADDR_G_SPRITE_ARRAY          (g_a.g_sprite_array)
#define ADDR_G_COLLISION_COMPAT_MODE (g_a.g_collision_compat_mode)
#define ADDR_UPDATE_INST_RTREE       (g_a.update_inst_rtree)
#define ADDR_G_RTREES                (g_a.g_rtrees)
#define ADDR_G_ALWAYS_IN_RTREE       (g_a.g_always_in_rtree)
#define ADDR_G_PHYSICS_RTREE_SKIP    (g_a.g_physics_rtree_skip)

#ifdef _WIN32
#define ADDR_RTREE_DTOR                (g_a.rtree_dtor)
#define ADDR_RTREE_INSERT_RECT         (g_a.rtree_insert_rect)
#define ADDR_RTREE_REMOVE_RECT         (g_a.rtree_remove_rect)
#define ADDR_RTREE_SEARCH_REC          (g_a.rtree_search_rec)
#define ADDR_RTREE_SEARCH_LINE_REC     (g_a.rtree_search_line_rec)
#define ADDR_COLLISION_POINT_CMD       (g_a.collision_point_cmd)
#define ADDR_COLLISION_POINT_PRECISE   (g_a.collision_point_precise)
#define ADDR_COLLISION_ELLIPSE_PRECISE (g_a.collision_ellipse_precise)
#define ADDR_INSTANCE_DESTROY_IMPL     (g_a.instance_destroy_impl)
#else
#define ADDR_OP_DELETE                 (g_a.op_delete)
#define ADDR_RTREE_VTABLE              (g_a.rtree_vtable)
#define ADDR_RTREE_CTOR                (g_a.rtree_ctor)
#define ADDR_RTREE_DTOR_BASE           (g_a.rtree_dtor_base)
#define ADDR_RTREE_DTOR_DEL            (g_a.rtree_dtor_del)
#define ADDR_RTREE_INSERT              (g_a.rtree_insert)
#define ADDR_RTREE_REMOVE              (g_a.rtree_remove)
#define ADDR_RTREE_SEARCH_LINE         (g_a.rtree_search_line)
#define ADDR_INSTANCE_POSITION         (g_a.instance_position)
#define ADDR_COLLISION_POINT           (g_a.collision_point)
#define ADDR_COLLISION_ELLIPSE         (g_a.collision_ellipse)
#define ADDR_INSTHASH_INIT_MASK_IMM    (g_a.insthash_init_mask_imm)
#define ADDR_INSTANCE_DESTROY          (g_a.instance_destroy)
#define ADDR_YYFREE_1ARG               (g_a.yyfree_1arg)
#define ADDR_REBUILD_THRESH_IMM2       (g_a.rebuild_thresh_imm2)
#endif

/* ---- Runner ABI helpers ---- */
typedef void  (*YYFreeFn)(void *ptr, int unk);
typedef void *(*FindEventFn)(void *obj, int ev_type, int ev_num);
#ifdef _WIN32
typedef void *(*YYAllocFn)(size_t size, const char *file, int line, uint8_t zero);
typedef void *(*YYReallocFn)(void *ptr, size_t size, const char *file, int line, uint8_t unk);
static YYFreeFn orig_yyfree = NULL;
#else
typedef void *(*YYAllocFn)(size_t size, const char *file, int line, int zero);
typedef void *(*YYReallocFn)(void *ptr, size_t size, const char *file, int line, int unk);
typedef void  (*OpDeleteFn)(void *ptr);
#endif

static inline void *gm_alloc(size_t sz) {
    return ((YYAllocFn)(uintptr_t)ADDR_YYALLOC)(sz, (const char *)(uintptr_t)ADDR_OBJ_FILE_STR, 0x7e, 1);
}
static inline void gm_free(void *p) {
    if (!p) return;
#ifdef _WIN32
    if (orig_yyfree) orig_yyfree(p, 0);
    else ((YYFreeFn)(uintptr_t)ADDR_YYFREE)(p, 0);
#else
    ((YYFreeFn)(uintptr_t)ADDR_YYFREE)(p, 0);
#endif
}
static inline void *gm_realloc(void *p, size_t sz) {
    return ((YYReallocFn)(uintptr_t)ADDR_YYREALLOC)(p, sz, (const char *)(uintptr_t)ADDR_MEM_FILE_STR, 0x62, 0);
}
#ifndef _WIN32
static inline void gm_delete(void *p) {
    ((OpDeleteFn)(uintptr_t)ADDR_OP_DELETE)(p);
}
#endif
static inline void *gm_find_event(void *obj, int ev_type, int ev_num) {
    return ((FindEventFn)(uintptr_t)ADDR_COBJ_FIND_EVENT)(obj, ev_type, ev_num);
}

/* ---- CObjectGM / CInstance offsets ---- */
typedef struct CListNode {
    struct CListNode *next; /* +0x00 */
    struct CListNode *prev; /* +0x08 */
    void             *inst; /* +0x10 */
} CListNode;

static inline void *cobj_parent(void *obj)          { return *(void **)((uint8_t *)obj + 0x08); }
static inline CListNode **cobj_head(void *obj)      { return (CListNode **)((uint8_t *)obj + 0x50); }
static inline CListNode **cobj_tail(void *obj)      { return (CListNode **)((uint8_t *)obj + 0x58); }
static inline int32_t *cobj_count(void *obj)        { return (int32_t *)((uint8_t *)obj + 0x60); }
static inline CListNode **cobj_rec_head(void *obj)  { return (CListNode **)((uint8_t *)obj + 0x68); }
static inline CListNode **cobj_rec_tail(void *obj)  { return (CListNode **)((uint8_t *)obj + 0x70); }
static inline int32_t *cobj_rec_count(void *obj)    { return (int32_t *)((uint8_t *)obj + 0x78); }
static inline int32_t cobj_id(void *obj)            { return *(int32_t *)((uint8_t *)obj + 0x94); }

static inline void *cinst_obj(void *inst)           { return *(void **)((uint8_t *)inst + 0x90); }
static inline uint32_t cinst_flags(void *inst)      { return *(uint32_t *)((uint8_t *)inst + 0xb8); }
static inline uint32_t cinst_stamp(void *inst)      { return *(uint32_t *)((uint8_t *)inst + 0x200); }
static inline int32_t cinst_rtree_layer(void *inst) {
    uint32_t fl = cinst_flags(inst);
    if (fl & (1u << 26)) return 2;
    return (int32_t)((fl >> 25) & 1u);
}

/* ---- Hashing helper ---- */
static inline uint64_t mix64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    x ^= x >> 31;
    return x;
}

/* ============================================================================
 * PART 1 (Fix C + Tier-2 ObjVec & Marked-Instance Tracking):
 * O(1) CObjectGM::AddInstance / RemoveInstance + Order-Preserving ObjVec
 * ============================================================================ */
#define MAX_OBJ_TYPES   1024

typedef struct {
    uintptr_t  obj_tag; /* (uintptr_t)obj | (is_rec ? 1 : 0); 0=empty, 2=tombstone */
    uintptr_t  inst;
    CListNode *node;
    uint32_t   vec_idx; /* index into g_obj_vecs[oid] when is_rec==1, else UINT32_MAX */
    uint32_t   _pad;
} NodeMapSlot;

typedef struct {
    NodeMapSlot *slots;
    uint32_t     cap;   /* power of 2 */
    uint32_t     used;
    uint32_t     tomb;
} NodeMap;

static NodeMap g_nodemap = { NULL, 0, 0, 0 };

/* Per-object order-preserving contiguous instance vector (for fast `with (obj)`) */
typedef struct {
    void   **items;      /* CInstance* in exact insertion order; NULL = tombstone */
    uint32_t len;        /* used slots including tombstones */
    uint32_t cap;        /* allocated capacity */
    uint32_t tombstones; /* number of NULL tombstones */
    uint8_t  dirty;      /* fallback rebuild needed */
} ObjVec;

static ObjVec   g_obj_vecs[MAX_OBJ_TYPES];
static void    *g_obj_by_id[MAX_OBJ_TYPES];
static uint32_t g_obj_ver[MAX_OBJ_TYPES];
static uint32_t g_obj_rem_ver[MAX_OBJ_TYPES];
static uint32_t g_col_mat_ver = 1;

/* Per-object tracked marked-for-deletion counts (for O(1) exact instance_number) */
typedef struct {
    uintptr_t inst; /* 0=empty, 2=tombstone */
    void     *obj;  /* direct CObjectGM* at time of marking */
} MarkedSlot;

typedef struct {
    MarkedSlot *slots;
    uint32_t    cap;
    uint32_t    used;
    uint32_t    tomb;
} MarkedSet;

static MarkedSet g_marked_set = { NULL, 0, 0, 0 };
static int32_t   g_obj_marked[MAX_OBJ_TYPES];
static int32_t   g_tracked_marked = 0;

static void marked_set_rehash(uint32_t new_cap) {
    MarkedSlot *old = g_marked_set.slots;
    uint32_t old_cap = g_marked_set.cap;
    MarkedSlot *ns = (MarkedSlot *)calloc(new_cap, sizeof(MarkedSlot));
    uint32_t mask = new_cap - 1;
    uint32_t used = 0;
    if (old) {
        for (uint32_t i = 0; i < old_cap; i++) {
            if (old[i].inst > 2) {
                uint32_t idx = (uint32_t)mix64(old[i].inst) & mask;
                while (ns[idx].inst != 0) idx = (idx + 1) & mask;
                ns[idx] = old[i];
                used++;
            }
        }
        free(old);
    }
    g_marked_set.slots = ns;
    g_marked_set.cap   = new_cap;
    g_marked_set.used  = used;
    g_marked_set.tomb  = 0;
}

static inline int marked_set_insert(void *inst, void *obj) {
    if (!g_marked_set.slots) marked_set_rehash(2048);
    else if ((g_marked_set.used + g_marked_set.tomb) * 10 >= g_marked_set.cap * 6) {
        uint32_t nc = (g_marked_set.used * 10 >= g_marked_set.cap * 4) ? g_marked_set.cap * 2 : g_marked_set.cap;
        marked_set_rehash(nc);
    }
    uintptr_t key = (uintptr_t)inst;
    uint32_t mask = g_marked_set.cap - 1;
    uint32_t idx = (uint32_t)mix64(key) & mask;
    int32_t first_tomb = -1;
    for (;;) {
        uintptr_t cur = g_marked_set.slots[idx].inst;
        if (cur == 0) {
            uint32_t dst = (first_tomb >= 0) ? (uint32_t)first_tomb : idx;
            if (first_tomb >= 0) g_marked_set.tomb--;
            g_marked_set.slots[dst].inst = key;
            g_marked_set.slots[dst].obj  = obj;
            g_marked_set.used++;
            return 1;
        }
        if (cur == 2) {
            if (first_tomb < 0) first_tomb = (int32_t)idx;
        } else if (cur == key) {
            return 0; /* already tracked */
        }
        idx = (idx + 1) & mask;
    }
}

static inline void *marked_set_pop(void *inst) {
    if (!g_marked_set.slots || g_marked_set.used == 0) return NULL;
    uintptr_t key = (uintptr_t)inst;
    uint32_t mask = g_marked_set.cap - 1;
    uint32_t idx = (uint32_t)mix64(key) & mask;
    for (;;) {
        uintptr_t cur = g_marked_set.slots[idx].inst;
        if (cur == 0) return NULL;
        if (cur == key) {
            void *obj = g_marked_set.slots[idx].obj;
            g_marked_set.slots[idx].inst = 2;
            g_marked_set.slots[idx].obj  = NULL;
            g_marked_set.used--;
            g_marked_set.tomb++;
            return obj;
        }
        idx = (idx + 1) & mask;
    }
}

static inline void note_instance_marked(void *inst) {
    if (!inst) return;
    if ((cinst_flags(inst) & 1u) == 0) return;
    void *obj = cinst_obj(inst);
    if (!obj) return;
    if (!marked_set_insert(inst, obj)) return;
    g_tracked_marked++;
    void *cur = obj;
    while (cur) {
        uint32_t cid = (uint32_t)cobj_id(cur);
        if (cid < MAX_OBJ_TYPES) g_obj_marked[cid]++;
        cur = cobj_parent(cur);
    }
}

static inline void unnote_instance_marked(void *inst) {
    if (g_tracked_marked <= 0) return;
    void *mobj = marked_set_pop(inst);
    if (!mobj) return;
    g_tracked_marked--;
    void *cur = mobj;
    while (cur) {
        uint32_t cid = (uint32_t)cobj_id(cur);
        if (cid < MAX_OBJ_TYPES) g_obj_marked[cid]--;
        cur = cobj_parent(cur);
    }
}

static inline void reset_marked_tracking(void) {
    if (g_tracked_marked != 0 || g_marked_set.used != 0 || g_marked_set.tomb > 256) {
        memset(g_obj_marked, 0, sizeof(g_obj_marked));
        g_tracked_marked = 0;
        if (g_marked_set.slots) {
            memset(g_marked_set.slots, 0, g_marked_set.cap * sizeof(MarkedSlot));
            g_marked_set.used = 0;
            g_marked_set.tomb = 0;
        }
    }
}

static inline uint32_t objvec_push(ObjVec *v, void *inst) {
    if (v->len == v->cap) {
        uint32_t nc = v->cap ? v->cap * 2 : 64;
        v->items = (void **)realloc(v->items, nc * sizeof(void *));
        v->cap = nc;
    }
    uint32_t idx = v->len++;
    v->items[idx] = inst;
    return idx;
}

static void nodemap_rehash(uint32_t new_cap) {
    NodeMapSlot *old = g_nodemap.slots;
    uint32_t old_cap = g_nodemap.cap;
    NodeMapSlot *ns = (NodeMapSlot *)calloc(new_cap, sizeof(NodeMapSlot));
    uint32_t mask = new_cap - 1;
    uint32_t used = 0;
    if (old) {
        for (uint32_t i = 0; i < old_cap; i++) {
            if (old[i].obj_tag > 2) {
                uint32_t idx = (uint32_t)mix64(old[i].obj_tag ^ (old[i].inst * 0x9e3779b97f4a7c15ULL)) & mask;
                while (ns[idx].obj_tag != 0) idx = (idx + 1) & mask;
                ns[idx] = old[i];
                used++;
            }
        }
        free(old);
    }
    g_nodemap.slots = ns;
    g_nodemap.cap   = new_cap;
    g_nodemap.used  = used;
    g_nodemap.tomb  = 0;
}

static inline void nodemap_put(void *obj, void *inst, int is_rec, CListNode *node, uint32_t vec_idx) {
    if (!g_nodemap.slots) nodemap_rehash(16384);
    else if ((g_nodemap.used + g_nodemap.tomb) * 10 >= g_nodemap.cap * 6) {
        uint32_t nc = (g_nodemap.used * 10 >= g_nodemap.cap * 4) ? g_nodemap.cap * 2 : g_nodemap.cap;
        nodemap_rehash(nc);
    }
    uintptr_t ot = (uintptr_t)obj | (uintptr_t)(is_rec & 1);
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g_nodemap.cap - 1;
    uint32_t idx = (uint32_t)mix64(ot ^ (ik * 0x9e3779b97f4a7c15ULL)) & mask;
    int32_t first_tomb = -1;
    for (;;) {
        uintptr_t cur = g_nodemap.slots[idx].obj_tag;
        if (cur == 0) {
            uint32_t dst = (first_tomb >= 0) ? (uint32_t)first_tomb : idx;
            if (first_tomb >= 0) g_nodemap.tomb--;
            g_nodemap.slots[dst].obj_tag = ot;
            g_nodemap.slots[dst].inst    = ik;
            g_nodemap.slots[dst].node    = node;
            g_nodemap.slots[dst].vec_idx = vec_idx;
            g_nodemap.used++;
            return;
        }
        if (cur == 2) {
            if (first_tomb < 0) first_tomb = (int32_t)idx;
        } else if (cur == ot && g_nodemap.slots[idx].inst == ik) {
            g_nodemap.slots[idx].node    = node;
            g_nodemap.slots[idx].vec_idx = vec_idx;
            return;
        }
        idx = (idx + 1) & mask;
    }
}

#include "nt_node_order.h"

static inline CListNode *nodemap_pop(void *obj, void *inst, int is_rec, uint32_t *out_vidx) {
    if (out_vidx) *out_vidx = UINT32_MAX;
    if (!g_nodemap.slots) return NULL;
    uintptr_t ot = (uintptr_t)obj | (uintptr_t)(is_rec & 1);
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g_nodemap.cap - 1;
    uint32_t idx = (uint32_t)mix64(ot ^ (ik * 0x9e3779b97f4a7c15ULL)) & mask;
    for (;;) {
        uintptr_t cur = g_nodemap.slots[idx].obj_tag;
        if (cur == 0) return NULL;
        if (cur == ot && g_nodemap.slots[idx].inst == ik) {
            CListNode *n = g_nodemap.slots[idx].node;
            if (out_vidx) *out_vidx = g_nodemap.slots[idx].vec_idx;
            g_nodemap.slots[idx].obj_tag = 2; /* tombstone */
            g_nodemap.slots[idx].inst    = 0;
            g_nodemap.slots[idx].node    = NULL;
            g_nodemap.slots[idx].vec_idx = UINT32_MAX;
            g_nodemap.used--;
            g_nodemap.tomb++;
            return n;
        }
        idx = (idx + 1) & mask;
    }
}

static inline void unlink_node(CListNode **head, CListNode **tail, int32_t *count, CListNode *n) {
    if (n->prev) n->prev->next = n->next;
    else         *head = n->next;
    if (n->next) n->next->prev = n->prev;
    else         *tail = n->prev;
    gm_free(n);
    (*count)--;
}

static void hook_cobj_add_instance(void *obj, void *inst) {
    /* 1. Direct instance list (+0x50/+0x58/+0x60) */
    (*cobj_count(obj))++;
    CListNode *n = (CListNode *)gm_alloc(sizeof(CListNode));
    n->inst = inst;
    n->next = NULL;
    CListNode *tail = *cobj_tail(obj);
    if (tail) {
        tail->next = n;
        n->prev = tail;
        *cobj_tail(obj) = n;
    } else {
        n->prev = NULL;
        *cobj_head(obj) = n;
        *cobj_tail(obj) = n;
    }
    nodemap_put(obj, inst, 0, n, UINT32_MAX);

    /* 2. Recursive instance list up parent chain (+0x68/+0x70/+0x78) */
    void *cur = obj;
    while (cur) {
        (*cobj_rec_count(cur))++;
        CListNode *rn = (CListNode *)gm_alloc(sizeof(CListNode));
        rn->inst = inst;
        rn->next = NULL;
        CListNode *rtail = *cobj_rec_tail(cur);
        if (rtail) {
            rtail->next = rn;
            rn->prev = rtail;
            *cobj_rec_tail(cur) = rn;
        } else {
            rn->prev = NULL;
            *cobj_rec_head(cur) = rn;
            *cobj_rec_tail(cur) = rn;
        }
        uint32_t cid = (uint32_t)cobj_id(cur);
        uint32_t vidx = UINT32_MAX;
        if (cid < MAX_OBJ_TYPES) {
            g_obj_by_id[cid] = cur;
            g_obj_ver[cid]++;
            if (!g_obj_vecs[cid].dirty) {
                vidx = objvec_push(&g_obj_vecs[cid], inst);
            }
        }
        nodemap_put(cur, inst, 1, rn, vidx);
        cur = cobj_parent(cur);
    }

    if ((cinst_flags(inst) & 1u) != 0) {
        note_instance_marked(inst);
    }
}

static inline void remove_from_list_o1(void *obj, void *inst, int is_rec,
                                       CListNode **head, CListNode **tail, int32_t *count) {
    if (!*head) return;
    uint32_t vidx = UINT32_MAX;
    CListNode *n = nodemap_pop(obj, inst, is_rec, &vidx);
    if (is_rec) {
        uint32_t cid = (uint32_t)cobj_id(obj);
        if (cid < MAX_OBJ_TYPES) {
            g_obj_ver[cid]++;
            g_obj_rem_ver[cid]++;
        }
        if (cid < MAX_OBJ_TYPES && !g_obj_vecs[cid].dirty) {
            ObjVec *v = &g_obj_vecs[cid];
            if (vidx < v->len && v->items[vidx] == inst) {
                v->items[vidx] = NULL;
                v->tombstones++;
                if (v->tombstones == v->len) {
                    v->len = 0;
                    v->tombstones = 0;
                }
            } else {
                v->dirty = 1;
            }
        }
    }
    if (n && n->inst == inst && *count > 0) {
        /* Validate doubly-linked invariant in O(1) before unlinking */
        int ok = (n->prev ? (n->prev->next == n) : (*head == n)) &&
                 (n->next ? (n->next->prev == n) : (*tail == n));
        if (ok) {
            unlink_node(head, tail, count, n);
            return;
        }
    }
    /* Safe fallback: linear scan if node wasn't tracked */
    for (CListNode *cur = *head; cur; cur = cur->next) {
        if (cur->inst == inst) {
            unlink_node(head, tail, count, cur);
            return;
        }
    }
}

static void hook_cobj_remove_instance(void *obj, void *inst) {
    if (!obj) return;
    unnote_instance_marked(inst);
    remove_from_list_o1(obj, inst, 0, cobj_head(obj), cobj_tail(obj), cobj_count(obj));
    void *cur = obj;
    while (cur) {
        remove_from_list_o1(cur, inst, 1, cobj_rec_head(cur), cobj_rec_tail(cur), cobj_rec_count(cur));
        cur = cobj_parent(cur);
    }
}

/* Hook CObjectGM::ClearInstances — keeps nodemap, ObjVec & marked counts clean on room transitions */
#ifdef _WIN32
typedef void (*CObjClearFn)(void *obj);
static CObjClearFn orig_cobj_clear_instances = NULL;
#endif

static void hook_cobj_clear_instances(void *obj) {
    if (!obj) return;
    CListNode *n = *cobj_head(obj);
    while (n) {
        CListNode *nxt = n->next;
        if (n->inst) {
            unnote_instance_marked(n->inst);
            nodemap_pop(obj, n->inst, 0, NULL);
        }
#ifndef _WIN32
        gm_free(n);
#endif
        n = nxt;
    }
    CListNode *rn = *cobj_rec_head(obj);
    while (rn) {
        CListNode *nxt = rn->next;
        if (rn->inst) {
            nodemap_pop(obj, rn->inst, 1, NULL);
        }
#ifndef _WIN32
        gm_free(rn);
#endif
        rn = nxt;
    }
#ifndef _WIN32
    *cobj_head(obj) = NULL;
    *cobj_tail(obj) = NULL;
    *cobj_count(obj) = 0;
    *cobj_rec_head(obj) = NULL;
    *cobj_rec_tail(obj) = NULL;
    *cobj_rec_count(obj) = 0;
#endif

    uint32_t oid = (uint32_t)cobj_id(obj);
    if (oid < MAX_OBJ_TYPES) {
        g_obj_ver[oid]++;
        g_obj_rem_ver[oid]++;
        g_obj_vecs[oid].len = 0;
        g_obj_vecs[oid].tombstones = 0;
        g_obj_vecs[oid].dirty = 1;
        g_obj_marked[oid] = 0;
    }
#ifdef _WIN32
    if (orig_cobj_clear_instances) {
        orig_cobj_clear_instances(obj);
    }
#endif
}

/* ============================================================================
 * PART 2 (Fix A + B + Tier-4 GridHot/32px + TeamSkip):
 * Collision-Matrix-Aware O(1) Spatial Hash Grid
 * ============================================================================ */
#define CELL_SHIFT       5    /* 32x32 px cells (4x fewer items/cell in L30 swarms!) */
#define CELL_SIZE        (1 << CELL_SHIFT)
#define CELL_SIZE_F      ((float)CELL_SIZE)
#define BBOX_CELL_SHIFT  6    /* 64x64 px cells for static-tile BBoxGridCache */
#define MAX_INLINE_CELLS 16   /* Covers up to 128x128 sprites (Explosions!) without obj_large fallback */

typedef struct RValue {
    union {
        double   val;
        int32_t  i32;
        int64_t  i64;
        void    *ptr;
    };
    uint32_t flags; /* +0x08 */
    uint32_t kind;  /* +0x0c */
} RValue;

/* GameMaker CInstance::m_yyvarsMap (Robin Hood hash table at inst + 0x48) */
typedef struct {
    RValue  *val;  /* +0x00 */
    int32_t  pad;  /* +0x08 */
    int32_t  key;  /* +0x0c ((var_id + 1) & 0x7fffffff) */
} YYVarBucket;

typedef struct {
    int32_t      size;    /* +0x00 (power of 2) */
    int32_t      count;   /* +0x04 */
    int32_t      mask;    /* +0x08 (size - 1) */
    int32_t      max_l;   /* +0x0c */
    YYVarBucket *buckets; /* +0x10 */
} YYVarsMap;

/* Zero-side-effect live Robin Hood lookup matching 0x2107ae5..0x2107b53 */
#include "nt_variables.h"

/* Projectile family classification kinds and validation mask bits */
enum {
    BULLET_KIND_NONE = 0,
    BULLET_KIND_EB1  = 1,
    BULLET_KIND_EB2  = 2,
    BULLET_KIND_EB4  = 3,
    BULLET_KIND_IDPD = 4
};
enum {
    BULLET_MASK_EB1  = 1u << 0,
    BULLET_MASK_EB4  = 1u << 1,
    BULLET_MASK_IDPD = 1u << 2,
    BULLET_MASK_ALL  = BULLET_MASK_EB1 | BULLET_MASK_EB4 | BULLET_MASK_IDPD
};

/* Dynamically discovered object flags by CObjectGM->m_pName (+0x00) — zero hardcoded IDs! */
static uint8_t  g_bullet_kind[MAX_OBJ_TYPES];
static uint8_t  g_is_hitme_desc[MAX_OBJ_TYPES];
static uint8_t  g_is_static_tile[MAX_OBJ_TYPES];
static int32_t  g_var_team_id_cached = -2; /* -2=unqueried, -1=not found, >=0=slot */

typedef int32_t (*FindVarSlotFn)(const char *name);

static inline const char *cobj_name(void *obj) {
    return obj ? *(const char *const *)obj : NULL;
}

static inline int32_t get_var_team_id(void) {
    if (__builtin_expect(g_var_team_id_cached != -2, 1)) return g_var_team_id_cached;
    if (!ADDR_FIND_VAR_SLOT) { g_var_team_id_cached = -1; return -1; }
    int32_t id = ((FindVarSlotFn)(uintptr_t)ADDR_FIND_VAR_SLOT)("team");
    if (id >= 0) g_var_team_id_cached = id;
    return id;
}

/* Global lazy collision matrix derived 100% from GameMaker's CObjectGM::FindEvent */
static void    *g_obj_ptrs[MAX_OBJ_TYPES];
static uint16_t g_known_objs[MAX_OBJ_TYPES];
static uint16_t g_known_obj_cnt = 0;
static uint8_t  g_col_mat[MAX_OBJ_TYPES][MAX_OBJ_TYPES]; /* 0=unk, 1=no, 2=yes */
static uint16_t g_col_targets[MAX_OBJ_TYPES][MAX_OBJ_TYPES];
static uint16_t g_col_target_cnt[MAX_OBJ_TYPES];
/* Reflector-guarded same-team friendly-fire filter (validated bullet vs hitme, no reverse event) */
static uint8_t  g_team_skip[MAX_OBJ_TYPES][MAX_OBJ_TYPES];
static uint8_t  g_is_eb2_reflector[MAX_OBJ_TYPES];
static uint16_t g_eb2_reflectors[MAX_OBJ_TYPES];
static uint16_t g_eb2_reflector_cnt = 0;
/* Descendant list for each object_id (includes self + all child object_ids) */
static uint16_t g_obj_desc[MAX_OBJ_TYPES][MAX_OBJ_TYPES];
static uint16_t g_obj_desc_cnt[MAX_OBJ_TYPES];
static uint8_t  g_obj_is_desc[MAX_OBJ_TYPES][MAX_OBJ_TYPES];

static inline int same_event_code(void *ev1, void *ev2) {
    if (!ev1 || !ev2) return 0;
    if (ev1 == ev2) return 1;
    void *c1 = *(void **)ev1, *c2 = *(void **)ev2;
    return c1 && c1 == c2;
}

/* Defined in nt_combat.h once native handler validation pointers are declared. */
static uint8_t event_bullet_skip_mask(void *ev, uint8_t kind);
static void combat_reset_fn_slots(void);

static void classify_obj_type(uint16_t oid, void *obj_ptr) {
    const char *nm = cobj_name(obj_ptr);
    if (nm) {
        if (!strcmp(nm, "EnemyBullet1")) {
            g_bullet_kind[oid] = BULLET_KIND_EB1;
        } else if (!strcmp(nm, "EnemyBullet2")) {
            void *par = cobj_parent(obj_ptr);
            const char *pnm = par ? cobj_name(par) : NULL;
            if (pnm && !strcmp(pnm, "EnemyBullet1"))
                g_bullet_kind[oid] = BULLET_KIND_EB2;
        } else if (!strcmp(nm, "EnemyBullet4")) {
            g_bullet_kind[oid] = BULLET_KIND_EB4;
        } else if (!strcmp(nm, "IDPDBullet")) {
            g_bullet_kind[oid] = BULLET_KIND_IDPD;
        }
        if (!strcmp(nm, "Floor") || !strcmp(nm, "Wall") || !strcmp(nm, "Top") ||
            !strcmp(nm, "TopSmall") || !strcmp(nm, "InvisiWall")) {
            g_is_static_tile[oid] = 1;
        }
    }
    /* Record oid as descendant of itself and every ancestor in its parent chain. */
    void *anc = obj_ptr;
    int guard = 0;
    while (anc && guard++ < 32) {
        const char *anm = cobj_name(anc);
        int32_t aid = cobj_id(anc);
        if (anm && !strcmp(anm, "hitme") && aid >= 0 && aid < MAX_OBJ_TYPES) {
            g_is_hitme_desc[oid] = 1;
        }
        if (aid >= 0 && aid < MAX_OBJ_TYPES && !g_obj_is_desc[aid][oid]) {
            g_obj_is_desc[aid][oid] = 1;
            g_obj_desc[aid][g_obj_desc_cnt[aid]++] = oid;
        }
        void *par = cobj_parent(anc);
        if (par == anc) break;
        anc = par;
    }
}

static void link_obj_pair(uint16_t a, uint16_t b) {
    void *aptr = g_obj_ptrs[a];
    void *bptr = g_obj_ptrs[b];
    if (!aptr || !bptr) return;
    void *ev_ab = gm_find_event(aptr, 4, (int)b);
    void *ev_ba = gm_find_event(bptr, 4, (int)a);
    int has_ab = (ev_ab != NULL);
    int has_ba = (ev_ba != NULL);
    if (g_bullet_kind[a] && has_ba && !g_is_eb2_reflector[b]) {
        g_is_eb2_reflector[b] = 1;
        g_eb2_reflectors[g_eb2_reflector_cnt++] = b;
        g_col_mat_ver++;
    }
    if (g_bullet_kind[b] && has_ab && !g_is_eb2_reflector[a]) {
        g_is_eb2_reflector[a] = 1;
        g_eb2_reflectors[g_eb2_reflector_cnt++] = a;
        g_col_mat_ver++;
    }
    if (has_ab || has_ba) {
        if (g_col_mat[a][b] != 2) {
            g_col_mat[a][b] = 2;
            g_col_targets[a][g_col_target_cnt[a]++] = b;
            g_col_mat_ver++;
        }
        if (b != a && g_col_mat[b][a] != 2) {
            g_col_mat[b][a] = 2;
            g_col_targets[b][g_col_target_cnt[b]++] = a;
            g_col_mat_ver++;
        }
        uint8_t tskip = 0;
        if (!has_ba && g_is_hitme_desc[b]) tskip = event_bullet_skip_mask(ev_ab, g_bullet_kind[a]);
        if (!tskip && !has_ab && g_is_hitme_desc[a]) tskip = event_bullet_skip_mask(ev_ba, g_bullet_kind[b]);
        if (g_team_skip[a][b] != tskip) g_col_mat_ver++;
        g_team_skip[a][b] = tskip;
        g_team_skip[b][a] = tskip;
    } else {
        g_col_mat[a][b] = 1;
        g_col_mat[b][a] = 1;
        if (g_team_skip[a][b]) g_col_mat_ver++;
        g_team_skip[a][b] = 0;
        g_team_skip[b][a] = 0;
    }
}

/* Rebuild all derived object metadata, descendant lists, collision links, skip masks,
 * and reflectors in stable registration order after an object definition replacement. */
static void rebuild_obj_registry(void) {
    memset(g_bullet_kind,      0, sizeof(g_bullet_kind));
    memset(g_is_static_tile,   0, sizeof(g_is_static_tile));
    memset(g_is_hitme_desc,    0, sizeof(g_is_hitme_desc));
    memset(g_obj_desc_cnt,     0, sizeof(g_obj_desc_cnt));
    memset(g_obj_is_desc,      0, sizeof(g_obj_is_desc));
    memset(g_col_target_cnt,   0, sizeof(g_col_target_cnt));
    memset(g_col_mat,          0, sizeof(g_col_mat));
    memset(g_team_skip,        0, sizeof(g_team_skip));
    memset(g_is_eb2_reflector, 0, sizeof(g_is_eb2_reflector));
    g_eb2_reflector_cnt = 0;
    combat_reset_fn_slots();

    for (uint16_t i = 0; i < g_known_obj_cnt; i++) {
        uint16_t id = g_known_objs[i];
        if (id < MAX_OBJ_TYPES && g_obj_ptrs[id])
            classify_obj_type(id, g_obj_ptrs[id]);
    }
    for (uint16_t i = 0; i < g_known_obj_cnt; i++) {
        uint16_t a = g_known_objs[i];
        if (a >= MAX_OBJ_TYPES || !g_obj_ptrs[a]) continue;
        for (uint16_t j = 0; j <= i; j++) {
            uint16_t b = g_known_objs[j];
            if (b < MAX_OBJ_TYPES && g_obj_ptrs[b])
                link_obj_pair(a, b);
        }
    }
    g_col_mat_ver++;
}

static void register_obj_type(uint16_t oid, void *obj_ptr) {
    if (oid >= MAX_OBJ_TYPES || !obj_ptr) return;
    if (g_obj_ptrs[oid] == obj_ptr) return;
    int is_new = (g_obj_ptrs[oid] == NULL);
    g_obj_ptrs[oid] = obj_ptr;
    if (is_new) {
        g_known_objs[g_known_obj_cnt++] = oid;
        classify_obj_type(oid, obj_ptr);
        for (uint16_t i = 0; i < g_known_obj_cnt; i++) {
            uint16_t other = g_known_objs[i];
            if (other < MAX_OBJ_TYPES && g_obj_ptrs[other])
                link_obj_pair(oid, other);
        }
    } else {
        rebuild_obj_registry();
    }
}

/* ---- Cell Bucket Pool (stable bucket_id across hash rehashes) ---- */
typedef struct {
    uint32_t *items;
    uint32_t  count;
    uint32_t  cap;
    uint32_t  order_version;
    uint32_t  team_gen;
    uint32_t  cell_all_bid;
    uint32_t  cell_active_slot;
    uint8_t   uniform_team, refl_free;
    uint8_t   order_known, ordered, bounds_valid;
    struct DenseBlock *blocks;
} CellBucket;

typedef struct {
    uint32_t obj_bid;
    uint16_t obj_id;
    uint16_t pad;
} CellObjRef;

typedef struct {
    CellObjRef *objs;
    uint32_t    count;
    uint32_t    cap;
} CellObjList;

typedef struct {
    uint64_t key; /* 0 = empty */
    uint32_t bucket_id;
} CellHashSlot;

typedef struct {
    CellHashSlot *slots;
    uint32_t      cap;
    uint32_t      used;
    CellBucket   *buckets;
    uint32_t      nbuckets;
    uint32_t      bcap;
} CellMap;

static void cellmap_init(CellMap *m, uint32_t init_cap) {
    m->slots    = (CellHashSlot *)calloc(init_cap, sizeof(CellHashSlot));
    m->cap      = init_cap;
    m->used     = 0;
    m->bcap     = 1024;
    m->nbuckets = 1; /* 0 reserved as invalid */
    m->buckets  = (CellBucket *)calloc(m->bcap, sizeof(CellBucket));
}

static void cellmap_free(CellMap *m) {
    if (m->buckets) {
        for (uint32_t i = 1; i < m->nbuckets; i++) {
            free(m->buckets[i].blocks);
            free(m->buckets[i].items);
        }
        free(m->buckets);
    }
    free(m->slots);
    memset(m, 0, sizeof(*m));
}

static void cellmap_rehash(CellMap *m, uint32_t new_cap) {
    CellHashSlot *ns = (CellHashSlot *)calloc(new_cap, sizeof(CellHashSlot));
    uint32_t mask = new_cap - 1;
    for (uint32_t i = 0; i < m->cap; i++) {
        if (m->slots[i].key != 0) {
            uint32_t idx = (uint32_t)mix64(m->slots[i].key) & mask;
            while (ns[idx].key != 0) idx = (idx + 1) & mask;
            ns[idx] = m->slots[i];
        }
    }
    free(m->slots);
    m->slots = ns;
    m->cap   = new_cap;
}

static inline uint64_t make_cell_key(uint16_t oid, int32_t cx, int32_t cy) {
    uint64_t ux = (uint64_t)((uint32_t)(cx + 524288) & 0xFFFFFU);
    uint64_t uy = (uint64_t)((uint32_t)(cy + 524288) & 0xFFFFFU);
    uint64_t k  = ((uint64_t)(oid + 1) << 40) | (ux << 20) | uy;
    return k ? k : 1;
}

static inline uint32_t cellmap_get(const CellMap *m, uint64_t key) {
    uint32_t mask = m->cap - 1;
    uint32_t idx = (uint32_t)mix64(key) & mask;
    for (;;) {
        uint64_t k = m->slots[idx].key;
        if (k == 0) return 0;
        if (k == key) return m->slots[idx].bucket_id;
        idx = (idx + 1) & mask;
    }
}

static inline uint32_t cellmap_get_or_create(CellMap *m, uint64_t key) {
    if (m->used * 10 >= m->cap * 6) cellmap_rehash(m, m->cap * 2);
    uint32_t mask = m->cap - 1;
    uint32_t idx = (uint32_t)mix64(key) & mask;
    for (;;) {
        uint64_t k = m->slots[idx].key;
        if (k == 0) {
            if (m->nbuckets >= m->bcap) {
                uint32_t nb = m->bcap * 2;
                m->buckets = (CellBucket *)realloc(m->buckets, nb * sizeof(CellBucket));
                memset(m->buckets + m->bcap, 0, (nb - m->bcap) * sizeof(CellBucket));
                m->bcap = nb;
            }
            uint32_t bid = m->nbuckets++;
            m->slots[idx].key       = key;
            m->slots[idx].bucket_id = bid;
            m->used++;
            return bid;
        }
        if (k == key) return m->slots[idx].bucket_id;
        idx = (idx + 1) & mask;
    }
}

static inline uint32_t bucket_push(CellBucket *b, uint32_t item_id) {
    if (b->count >= b->cap) {
        if (b->blocks) {
            free(b->blocks);
            b->blocks = NULL;
        }
        b->cap = b->cap ? b->cap * 2 : 8;
        b->items = (uint32_t *)realloc(b->items, b->cap * sizeof(uint32_t));
    }
    b->bounds_valid = 0;
    b->order_known = 0;
    uint32_t slot = b->count++;
    b->items[slot] = item_id;
    return slot;
}

/* ---- Split GridHot (32 bytes = half cache line!) & GridCold (Insert/Remove only) ---- */
typedef struct {
    void    *inst;          /* +0x00 (8B) */
    float    min_x, min_y;  /* +0x08 (8B) */
    float    max_x, max_y;  /* +0x10 (8B) */
    uint32_t last_seen_gen; /* +0x18 (4B) */
    uint16_t obj_id;        /* +0x1c (2B) */
    uint8_t  is_solid:1, alive:1, cached_bounds:1;
    uint8_t  origin;        /* low four bits of each minimum cell coordinate */
} GridHot;

typedef struct {
    int32_t  cx0, cy0, cx1, cy1;
    uint8_t  n_cells;   /* 0..4, or 0xFF for large list */
    uint32_t obj_bid[MAX_INLINE_CELLS];
    uint32_t obj_slot[MAX_INLINE_CELLS];
    uint32_t all_bid[MAX_INLINE_CELLS];
    uint32_t all_slot[MAX_INLINE_CELLS];
    uint32_t sol_bid[MAX_INLINE_CELLS];
    uint32_t sol_slot[MAX_INLINE_CELLS];
    uint32_t obj_flat_slot;
    uint32_t large_obj_slot;
    uint32_t large_all_slot;
    uint32_t large_sol_slot;
} GridCold;

_Static_assert(sizeof(GridHot) == 32, "GridHot must be 32 bytes for shift indexing & cache density");

typedef struct {
    uintptr_t inst; /* 0=empty, 1=tombstone */
    uint32_t  item_id;
} InstSlot;

typedef struct {
    GridHot    *items;      /* hot 32B array — ONLY array touched during Search! */
    GridCold   *cold;       /* cold cell backpointers — ONLY touched on Insert/Remove! */
    uint32_t    item_cnt;   /* 1-based, 0 unused */
    uint32_t    item_cap;
    uint32_t   *free_ids;
    uint32_t    free_cnt;
    uint32_t    free_cap;

    InstSlot   *inst_map;
    uint32_t    imap_cap;
    uint32_t    imap_used;
    uint32_t    imap_tomb;

    CellMap     obj_cells;   /* keyed by (obj_id, cx, cy) — O(1) DoCollision & obj queries */
    CellMap     all_cells;   /* keyed by (0, cx, cy)      — general GML queries */
    CellMap     solid_cells; /* keyed by (0, cx, cy)      — O(1) place_free (solid only!) */

    CellBucket  obj_flat[MAX_OBJ_TYPES];  /* flat list of all items per obj_id */
    CellBucket  obj_large[MAX_OBJ_TYPES]; /* items spanning >4 cells per obj_id */
    CellBucket  all_large;                /* all items spanning >4 cells */
    CellBucket  solid_large;              /* solid items spanning >4 cells */

    /* 1-slot deferred remove coalescer for UpdateInst(Remove + Insert in same cell) */
    void       *pending_inst;
    uint32_t    pending_id;

    /* Per-oidA active colliding target cache (avoids scanning ~250 empty target types!) */
    uint32_t    active_obj_ver;
    uint64_t    cached_target_ver[MAX_OBJ_TYPES];
    uint8_t     cached_team_skip[MAX_OBJ_TYPES];
    uint16_t    cached_target_cnt[MAX_OBJ_TYPES];
    uint16_t    cached_target_cap[MAX_OBJ_TYPES];
    uint16_t   *cached_targets[MAX_OBJ_TYPES];

    uint64_t    eb2_refl_ver;
    uint8_t     eb2_refl_active;

    /* Per-DoCollision-pass 1B/item cache: bit7=stamped, bits0..6=int team code */
    uint8_t    *item_frame;
    uint32_t    frame_cache_stamp;
    uint32_t    frame_cache_gen;
    uint8_t     frame_cache_valid;
    uint8_t     frame_slot_mask;

    uint64_t    cell_types[64*64];
    CellObjList *cell_objs;   /* per-all_cells-bucket exact list of non-empty (oid, obid) */
    uint32_t     cell_objs_cap;
    uint8_t      cell_objs_disabled; /* allocation failed, use the primary bucket maps */
    uint32_t    search_gen;
    int         search_depth;
} FastGrid;

static FastGrid *fastgrid_create(void) {
    FastGrid *g = (FastGrid *)calloc(1, sizeof(FastGrid));
    g->item_cap = 2048;
    g->item_cnt = 1;
    g->items    = (GridHot  *)calloc(g->item_cap, sizeof(GridHot));
    g->cold     = (GridCold *)calloc(g->item_cap, sizeof(GridCold));
    g->item_frame = (uint8_t *)calloc(g->item_cap, 1);
    g->imap_cap = 4096;
    g->inst_map = (InstSlot *)calloc(g->imap_cap, sizeof(InstSlot));
    cellmap_init(&g->obj_cells, 8192);
    cellmap_init(&g->all_cells, 4096);
    cellmap_init(&g->solid_cells, 1024);
    return g;
}

static void fastgrid_destroy(FastGrid *g) {
    if (!g) return;
    free(g->items);
    free(g->cold);
    free(g->item_frame);
    free(g->free_ids);
    free(g->inst_map);
    cellmap_free(&g->obj_cells);
    cellmap_free(&g->all_cells);
    cellmap_free(&g->solid_cells);
    for (int i = 0; i < MAX_OBJ_TYPES; i++) {
        free(g->obj_flat[i].items);
        free(g->obj_large[i].items);
        free(g->cached_targets[i]);
    }
    free(g->all_large.items);
    free(g->solid_large.items);
    if (g->cell_objs) {
        for (uint32_t i = 0; i < g->cell_objs_cap; i++) free(g->cell_objs[i].objs);
        free(g->cell_objs);
    }
    free(g);
}

static void imap_rehash(FastGrid *g, uint32_t nc) {
    InstSlot *ns = (InstSlot *)calloc(nc, sizeof(InstSlot));
    uint32_t mask = nc - 1;
    uint32_t used = 0;
    for (uint32_t i = 0; i < g->imap_cap; i++) {
        if (g->inst_map[i].inst > 1) {
            uint32_t idx = (uint32_t)mix64(g->inst_map[i].inst) & mask;
            while (ns[idx].inst != 0) idx = (idx + 1) & mask;
            ns[idx] = g->inst_map[i];
            used++;
        }
    }
    free(g->inst_map);
    g->inst_map  = ns;
    g->imap_cap  = nc;
    g->imap_used = used;
    g->imap_tomb = 0;
}

static inline uint32_t imap_find(const FastGrid *g, void *inst) {
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g->imap_cap - 1;
    uint32_t idx = (uint32_t)mix64(ik) & mask;
    for (;;) {
        uintptr_t cur = g->inst_map[idx].inst;
        if (cur == 0) return 0;
        if (cur == ik) return g->inst_map[idx].item_id;
        idx = (idx + 1) & mask;
    }
}

static inline void imap_put(FastGrid *g, void *inst, uint32_t item_id) {
    if ((g->imap_used + g->imap_tomb) * 10 >= g->imap_cap * 6) {
        uint32_t nc = (g->imap_used * 10 >= g->imap_cap * 4) ? g->imap_cap * 2 : g->imap_cap;
        imap_rehash(g, nc);
    }
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g->imap_cap - 1;
    uint32_t idx = (uint32_t)mix64(ik) & mask;
    int32_t first_tomb = -1;
    for (;;) {
        uintptr_t cur = g->inst_map[idx].inst;
        if (cur == 0) {
            uint32_t dst = (first_tomb >= 0) ? (uint32_t)first_tomb : idx;
            if (first_tomb >= 0) g->imap_tomb--;
            g->inst_map[dst].inst    = ik;
            g->inst_map[dst].item_id = item_id;
            g->imap_used++;
            return;
        }
        if (cur == 1) {
            if (first_tomb < 0) first_tomb = (int32_t)idx;
        } else if (cur == ik) {
            g->inst_map[idx].item_id = item_id;
            return;
        }
        idx = (idx + 1) & mask;
    }
}

static inline uint32_t imap_pop(FastGrid *g, void *inst) {
    uintptr_t ik = (uintptr_t)inst;
    uint32_t mask = g->imap_cap - 1;
    uint32_t idx = (uint32_t)mix64(ik) & mask;
    for (;;) {
        uintptr_t cur = g->inst_map[idx].inst;
        if (cur == 0) return 0;
        if (cur == ik) {
            uint32_t id = g->inst_map[idx].item_id;
            g->inst_map[idx].inst    = 1; /* tombstone */
            g->inst_map[idx].item_id = 0;
            g->imap_used--;
            g->imap_tomb++;
            return id;
        }
        idx = (idx + 1) & mask;
    }
}

#include "nt_grid_stats.h"
#include "nt_combat.h"
#include "nt_grid_coords.h"

static inline void cell_objs_add(FastGrid *g, uint32_t abid, uint16_t oid, uint32_t obid) {
    if (g->cell_objs_disabled) return;
    if (abid >= g->cell_objs_cap) {
        uint32_t nc = g->cell_objs_cap ? g->cell_objs_cap : 1024;
        while (nc <= abid) nc *= 2;
        CellObjList *lists = realloc(g->cell_objs, (size_t)nc * sizeof(*lists));
        if (!lists) { g->cell_objs_disabled = 1; return; }
        g->cell_objs = lists;
        memset(g->cell_objs + g->cell_objs_cap, 0, (size_t)(nc - g->cell_objs_cap) * sizeof(CellObjList));
        g->cell_objs_cap = nc;
    }
    CellObjList *cl = &g->cell_objs[abid];
    if (cl->count >= cl->cap) {
        uint32_t nc = cl->cap ? cl->cap * 2 : 8;
        CellObjRef *refs = realloc(cl->objs, (size_t)nc * sizeof(*refs));
        if (!refs) { g->cell_objs_disabled = 1; return; }
        cl->objs = refs;
        cl->cap = nc;
    }
    uint32_t slot = cl->count++;
    cl->objs[slot].obj_bid = obid;
    cl->objs[slot].obj_id  = oid;
    cl->objs[slot].pad     = 0;
    CellBucket *ob = &g->obj_cells.buckets[obid];
    ob->cell_all_bid     = abid;
    ob->cell_active_slot = slot;
}

static inline void cell_objs_remove(FastGrid *g, uint32_t obid) {
    if (g->cell_objs_disabled) return;
    CellBucket *ob = &g->obj_cells.buckets[obid];
    uint32_t abid = ob->cell_all_bid;
    if (!abid || abid >= g->cell_objs_cap) return;
    CellObjList *cl = &g->cell_objs[abid];
    uint32_t slot = ob->cell_active_slot;
    if (slot < cl->count) {
        uint32_t last_idx = --cl->count;
        if (slot < last_idx) {
            CellObjRef moved = cl->objs[last_idx];
            cl->objs[slot] = moved;
            g->obj_cells.buckets[moved.obj_bid].cell_active_slot = slot;
        }
    }
    ob->cell_all_bid     = 0;
    ob->cell_active_slot = 0;
}

static void fastgrid_detach_buckets(FastGrid *g, uint32_t id) {
    GridHot  *it = &g->items[id];
    GridCold *cd = &g->cold[id];
    uint16_t oid = it->obj_id;

    /* 1. Unlink from obj_flat[oid] */
    {
        CellBucket *fb = &g->obj_flat[oid];
        uint32_t slot = cd->obj_flat_slot;
        fb->order_known = 0;
        uint32_t last = fb->items[--fb->count];
        if (slot < fb->count) {
            fb->items[slot] = last;
            g->cold[last].obj_flat_slot = slot;
        }
        if (fb->count == 0) g->active_obj_ver++;
    }

    /* 2. Unlink from cell buckets or large lists */
    if (cd->n_cells == 0xFF) {
        CellBucket *lb = &g->obj_large[oid];
        uint32_t slot = cd->large_obj_slot;
        uint32_t last = lb->items[--lb->count];
        if (slot < lb->count) {
            lb->items[slot] = last;
            g->cold[last].large_obj_slot = slot;
        }
        CellBucket *ab = &g->all_large;
        slot = cd->large_all_slot;
        last = ab->items[--ab->count];
        if (slot < ab->count) {
            ab->items[slot] = last;
            g->cold[last].large_all_slot = slot;
        }
        if (it->is_solid) {
            CellBucket *sb = &g->solid_large;
            slot = cd->large_sol_slot;
            last = sb->items[--sb->count];
            if (slot < sb->count) {
                sb->items[slot] = last;
                g->cold[last].large_sol_slot = slot;
            }
        }
    } else {
        for (uint8_t k = 0; k < cd->n_cells; k++) {
            uint32_t obid = cd->obj_bid[k];
            uint32_t oslot = cd->obj_slot[k];
            CellBucket *ob = &g->obj_cells.buckets[obid];
            ob->bounds_valid = 0;
            ob->order_known = 0;
            uint32_t last = ob->items[--ob->count];
            if (oslot < ob->count) {
                ob->items[oslot] = last;
                GridCold *lcd = &g->cold[last];
                for (uint8_t j = 0; j < lcd->n_cells; j++) {
                    if (lcd->obj_bid[j] == obid) { lcd->obj_slot[j] = oslot; break; }
                }
            }
            if (ob->count == 0) cell_objs_remove(g, obid);

            uint32_t abid = cd->all_bid[k];
            uint32_t aslot = cd->all_slot[k];
            CellBucket *ab = &g->all_cells.buckets[abid];
            last = ab->items[--ab->count];
            if (aslot < ab->count) {
                ab->items[aslot] = last;
                GridCold *lcd = &g->cold[last];
                for (uint8_t j = 0; j < lcd->n_cells; j++) {
                    if (lcd->all_bid[j] == abid) { lcd->all_slot[j] = aslot; break; }
                }
            }

            if (it->is_solid) {
                uint32_t sbid = cd->sol_bid[k];
                uint32_t sslot = cd->sol_slot[k];
                CellBucket *sb = &g->solid_cells.buckets[sbid];
                last = sb->items[--sb->count];
                if (sslot < sb->count) {
                    sb->items[sslot] = last;
                    GridCold *lcd = &g->cold[last];
                    for (uint8_t j = 0; j < lcd->n_cells; j++) {
                        if (lcd->sol_bid[j] == sbid) { lcd->sol_slot[j] = sslot; break; }
                    }
                }
            }
        }
    }
}

static void fastgrid_unlink_item(FastGrid *g, uint32_t id) {
    fastgrid_detach_buckets(g, id);
    GridHot *it = &g->items[id];
    it->alive = 0;
    it->inst  = NULL;
    g->item_frame[id] = 0;
    if (g->free_cnt >= g->free_cap) {
        g->free_cap = g->free_cap ? g->free_cap * 2 : 1024;
        g->free_ids = (uint32_t *)realloc(g->free_ids, g->free_cap * sizeof(uint32_t));
    }
    g->free_ids[g->free_cnt++] = id;
}

static inline void fastgrid_flush_pending(FastGrid *g) {
    if (g->pending_inst) {
        uint32_t pid = g->pending_id;
        void *pinst = g->pending_inst;
        g->pending_inst = NULL;
        g->pending_id   = 0;
        imap_pop(g, pinst);
        fastgrid_unlink_item(g, pid);
    }
}

static void fastgrid_remove(FastGrid *g, void *inst) {
    g->frame_cache_valid = 0;
    if (g->pending_inst) {
        if (g->pending_inst == inst) return;
        fastgrid_flush_pending(g);
    }
    uint32_t id = imap_find(g, inst);
    if (!id) return;
    /* Defer actual unlink by 1 op to coalesce UpdateInst(Remove + Insert in same cell) */
    g->pending_inst = inst;
    g->pending_id   = id;
}

static void fastgrid_insert(FastGrid *g, void *inst, float min_x, float min_y, float max_x, float max_y) {
    if (!inst) return;
    g->frame_cache_valid = 0;

    void *obj = cinst_obj(inst);
    uint16_t oid = 0;
    if (obj) {
        int32_t raw_id = cobj_id(obj);
        if (raw_id >= 0 && raw_id < MAX_OBJ_TYPES) {
            oid = (uint16_t)raw_id;
            register_obj_type(oid, obj);
        }
    }
    uint8_t solid = (cinst_flags(inst) & 0x20U) ? 1 : 0;

    GRID_COUNT(inserts, 1);

    uint32_t existing;
    if (g->pending_inst == inst) {
        existing = g->pending_id;
        g->pending_inst = NULL;
        g->pending_id   = 0;
    } else {
        if (g->pending_inst) fastgrid_flush_pending(g);
        existing = imap_find(g, inst);
    }

    int32_t cx0, cy0, cx1, cy1;
    if (existing) {
        GRID_COUNT(reinserts, 1);
        if (reuse_existing_bounds(g, existing, oid, solid, min_x, min_y, max_x, max_y)) return;

        cx0 = coord_to_cell(min_x);
        cy0 = coord_to_cell(min_y);
        cx1 = coord_to_cell(max_x);
        cy1 = coord_to_cell(max_y);

        /* Ultra-fast in-place update: existing instance stayed in the exact same grid cells! */
        GridHot  *pit = &g->items[existing];
        GridCold *pcd = &g->cold[existing];
        if (pit->alive && pit->obj_id == oid && pit->is_solid == solid &&
            pcd->cx0 == cx0 && pcd->cy0 == cy0 && pcd->cx1 == cx1 && pcd->cy1 == cy1) {
            GRID_COUNT(same_cells, 1);
            /* Only a previous dense scan can have copied these bounds. */
            if (pit->cached_bounds) {
                pit->cached_bounds = 0;
                if (pcd->n_cells != 0xFF) {
                    for (uint8_t k = 0; k < pcd->n_cells; ++k)
                        g->obj_cells.buckets[pcd->obj_bid[k]].bounds_valid = 0;
                }
            }
            pit->min_x = min_x;
            pit->min_y = min_y;
            pit->max_x = max_x;
            pit->max_y = max_y;
            return;
        }
    } else {
        cx0 = coord_to_cell(min_x);
        cy0 = coord_to_cell(min_y);
        cx1 = coord_to_cell(max_x);
        cy1 = coord_to_cell(max_y);
    }

    /* A relocation changes buckets but keeps the same instance-to-id mapping. */
    uint32_t id;
    if (existing) {
        id = existing;
        fastgrid_detach_buckets(g, id);
    } else if (g->free_cnt > 0) {
        id = g->free_ids[--g->free_cnt];
    } else {
        if (g->item_cnt >= g->item_cap) {
            uint32_t nc = g->item_cap * 2;
            g->items = (GridHot  *)realloc(g->items, nc * sizeof(GridHot));
            g->cold  = (GridCold *)realloc(g->cold,  nc * sizeof(GridCold));
            g->item_frame = (uint8_t *)realloc(g->item_frame, nc);
            g->item_cap = nc;
        }
        id = g->item_cnt++;
    }
    g->item_frame[id] = 0;

    GridHot  *it = &g->items[id];
    GridCold *cd = &g->cold[id];
    it->inst          = inst;
    it->min_x         = min_x;
    it->min_y         = min_y;
    it->max_x         = max_x;
    it->max_y         = max_y;
    it->last_seen_gen = 0;
    it->obj_id        = oid;
    it->is_solid      = solid;
    it->alive         = 1;
    it->cached_bounds = 0;
    it->origin        = grid_cell_tag(cx0, cy0);
    cd->cx0           = cx0;
    cd->cy0           = cy0;
    cd->cx1           = cx1;
    cd->cy1           = cy1;

    if (g->obj_flat[oid].count == 0) g->active_obj_ver++;
    cd->obj_flat_slot = bucket_push(&g->obj_flat[oid], id);

    int64_t span = (int64_t)(cx1 - cx0 + 1) * (int64_t)(cy1 - cy0 + 1);

    if (span <= 0 || span > MAX_INLINE_CELLS) {
        GRID_COUNT(large_inserts, 1);
        cd->n_cells = 0xFF;
        cd->large_obj_slot = bucket_push(&g->obj_large[oid], id);
        cd->large_all_slot = bucket_push(&g->all_large, id);
        if (solid) cd->large_sol_slot = bucket_push(&g->solid_large, id);
    } else {
        uint8_t k = 0;
        for (int32_t cy = cy0; cy <= cy1; cy++) {
            for (int32_t cx = cx0; cx <= cx1; cx++) {
                uint32_t obid = cellmap_get_or_create(&g->obj_cells, make_cell_key(oid, cx, cy));
                cd->obj_bid[k]  = obid;
                cd->obj_slot[k] = bucket_push(&g->obj_cells.buckets[obid], id);

                uint32_t abid = cellmap_get_or_create(&g->all_cells, make_cell_key(0, cx, cy));
                cd->all_bid[k]  = abid;
                cd->all_slot[k] = bucket_push(&g->all_cells.buckets[abid], id);

                if (cd->obj_slot[k] == 0) {
                    g->cell_types[grid_type_index(cx, cy)] |= UINT64_C(1) << (oid & 63);
                    cell_objs_add(g, abid, oid, obid);
                }

                if (solid) {
                    uint32_t sbid = cellmap_get_or_create(&g->solid_cells, make_cell_key(0, cx, cy));
                    cd->sol_bid[k]  = sbid;
                    cd->sol_slot[k] = bucket_push(&g->solid_cells.buckets[sbid], id);
                }
                k++;
            }
        }
        cd->n_cells = k;
    }

    if (!existing) imap_put(g, inst, id);
}

/* ---- Direct fast pair append matching GameMaker's OnRTreeOverlap (0x2170b70) ---- */
typedef struct {
    void *instA;
    void *instB;
} ColPair;

static inline int aabb_overlaps(const GridHot *it, float rx0, float ry0, float rx1, float ry1) {
    /* Exact inverse of RTree::Search ucomiss > rejections (handles NaN identically) */
    if (rx0 > it->max_x) return 0;
    if (it->min_x > rx1) return 0;
    if (ry0 > it->max_y) return 0;
    if (it->min_y > ry1) return 0;
    return 1;
}

/* ---- RTree struct layout & platform hook wrappers ---- */
typedef struct {
    float min_x, min_y, max_x, max_y;
    void *child;
    void *inst;
} RTreeBranch;

#ifdef _WIN32
/* Windows MSVC Sentinel Root + Lazy FastGrid Registry:
 * MSVC inlines RTree::Ctor into InitRTrees/RebuildAllRTrees, and inlines
 * RTree::Search/SearchLine root checks into DoCollision & Command_CollisionLine.
 * By mapping each live RTree* -> FastGrid* in g_rt_map and pointing rt->m_root
 * (+0x20) at g_sentinel_root (m_count=1, m_level=1, huge bbox), every inlined
 * root check cleanly delegates into our hooked SearchRecursive / SearchLineRecursive. */
typedef struct {
    int32_t m_count;
    int32_t m_level;
    float   min_x;
    float   min_y;
    float   max_x;
    float   max_y;
    void   *m_child;
    void   *m_data;
} SentinelRootNode;

static SentinelRootNode g_sentinel_root = {
    1, 1,
    -1.0e15f, -1.0e15f, 1.0e15f, 1.0e15f,
    (void *)(uintptr_t)0x1, NULL
};

#define MAX_RTREE_SLOTS 16
typedef struct {
    void     *rt;
    FastGrid *grid;
    void     *orig_root;
} RTreeEntry;

static RTreeEntry g_rt_map[MAX_RTREE_SLOTS];

static inline FastGrid *rt_find_grid(void *rt) {
    if (!rt) return NULL;
    for (int i = 0; i < MAX_RTREE_SLOTS; i++) {
        if (g_rt_map[i].rt == rt) return g_rt_map[i].grid;
    }
    return NULL;
}

static FastGrid *rt_get_or_create_grid(void *rt) {
    if (!rt) return NULL;
    for (int i = 0; i < MAX_RTREE_SLOTS; i++) {
        if (g_rt_map[i].rt == rt) {
            *(void **)((uint8_t *)rt + 0x20) = &g_sentinel_root;
            return g_rt_map[i].grid;
        }
    }
    for (int i = 0; i < MAX_RTREE_SLOTS; i++) {
        if (g_rt_map[i].rt == NULL) {
            FastGrid *g = fastgrid_create();
            g_rt_map[i].rt        = rt;
            g_rt_map[i].grid      = g;
            g_rt_map[i].orig_root = *(void **)((uint8_t *)rt + 0x20);
            *(void **)((uint8_t *)rt + 0x20) = &g_sentinel_root;
            return g;
        }
    }
    return NULL;
}

static void rt_destroy_grid(void *rt) {
    if (!rt) return;
    for (int i = 0; i < MAX_RTREE_SLOTS; i++) {
        if (g_rt_map[i].rt == rt) {
            *(void **)((uint8_t *)rt + 0x20) = g_rt_map[i].orig_root;
            fastgrid_destroy(g_rt_map[i].grid);
            g_rt_map[i].rt        = NULL;
            g_rt_map[i].grid      = NULL;
            g_rt_map[i].orig_root = NULL;
            return;
        }
    }
}

typedef void *(*RTreeDtorFn)(void *rt, uint32_t flags);
static RTreeDtorFn orig_rtree_dtor = NULL;

static void *hook_rtree_dtor(void *rt, uint32_t flags) {
    rt_destroy_grid(rt);
    return orig_rtree_dtor ? orig_rtree_dtor(rt, flags) : rt;
}

static uint8_t hook_rtree_insert_rect(void *rt, const RTreeBranch *branch, void **pRoot, int level) {
    (void)pRoot; (void)level;
    if (!rt || !branch || !branch->inst) return 0;
    FastGrid *g = rt_get_or_create_grid(rt);
    if (!g) return 0;
    fastgrid_insert(g, branch->inst, branch->min_x, branch->min_y, branch->max_x, branch->max_y);
    return 0;
}

static uint8_t hook_rtree_remove_rect(void *rt, const float *rect, void **pInst, void **pRoot) {
    (void)rect; (void)pRoot;
    if (!rt || !pInst || !*pInst) return 0;
    FastGrid *g = rt_find_grid(rt);
    if (g) fastgrid_remove(g, *pInst);
    return 0;
}
#else
typedef struct {
    void     *vtable;    /* +0x00 */
    uint8_t   searching; /* +0x08 */
    uint8_t   pad[7];
    FastGrid *grid;      /* +0x10 */
    uint64_t  pad2;      /* +0x18 */
    void     *root;      /* +0x20 */
    float     pi;        /* +0x28 */
} FakeRTree;

static uint8_t g_dummy_root[256] __attribute__((aligned(16)));

static void hook_rtree_ctor(FakeRTree *self, int pool_size) {
    (void)pool_size;
    self->vtable    = (void *)(uintptr_t)ADDR_RTREE_VTABLE;
    self->searching = 0;
    self->grid      = fastgrid_create();
    self->pad2      = 0;
    self->root      = g_dummy_root;
    self->pi        = 3.14159265f;
}

static void hook_rtree_dtor_base(FakeRTree *self) {
    self->vtable = (void *)(uintptr_t)ADDR_RTREE_VTABLE;
    if (self->grid) {
        fastgrid_destroy(self->grid);
        self->grid = NULL;
    }
}

static void hook_rtree_dtor_del(FakeRTree *self) {
    hook_rtree_dtor_base(self);
    gm_delete(self);
}

static uint8_t hook_rtree_insert(FakeRTree *self, const RTreeBranch *branch, void **pRoot, int level) {
    (void)pRoot;
    (void)level;
    if (!self || !self->grid || !branch || !branch->inst) return 0;
    fastgrid_insert(self->grid, branch->inst, branch->min_x, branch->min_y, branch->max_x, branch->max_y);
    return 0; /* no root split */
}

static uint8_t hook_rtree_remove(FakeRTree *self, const float *rect, void **pInst, void **pRoot) {
    (void)rect;
    (void)pRoot;
    if (!self || !self->grid || !pInst || !*pInst) return 0;
    fastgrid_remove(self->grid, *pInst);
    return 0; /* 0 = found & removed (no root-bbox retry needed) */
}
#endif

#include "nt_bbox.h"
#include "nt_pairs.h"

typedef uint8_t (*RTreeSearchCb)(void *candidate, void *ctx);

static uint8_t fastgrid_search_core(FastGrid *g, float rx0, float ry0, float rx1, float ry1,
                                    int *hit_count, RTreeSearchCb cb, void *ctx) {
    if (!g) return 1;
    if (g->pending_inst) fastgrid_flush_pending(g);

    int32_t cx0 = coord_to_cell(rx0);
    int32_t cy0 = coord_to_cell(ry0);
    int32_t cx1 = coord_to_cell(rx1);
    int32_t cy1 = coord_to_cell(ry1);
    uintptr_t cb_addr = (uintptr_t)cb;

    /* ========================================================================
     * FAST PATH 1: DoCollision (cb == OnRTreeOverlap @ 0x2170b70)
     * Only visit target object types where can_collide[objA][objB] == true!
     * ======================================================================== */
    if (cb_addr == ADDR_ON_RTREE_OVERLAP && ctx != NULL) {
        return collect_collision_pairs(g, ctx, rx0, ry0, rx1, ry1, cx0, cy0, cx1, cy1, hit_count);
    }

    /* ========================================================================
     * FAST PATH 2: place_free (cb == 0x2176cb0) — SOLID instances ONLY!
     * Avoids scanning 10,000 non-solid ToxicGas / EnemyBullet2 in the same cell!
     * ======================================================================== */
    if (cb && cb_addr == ADDR_CB_PLACE_FREE) {
        int depth = g->search_depth++;
        uint32_t gen = (depth == 0) ? (++g->search_gen) : 0;
        uint32_t nested_seen[128];
        uint32_t nested_cnt = 0;
        uint8_t ret = 1;
        for (int32_t cy = cy0; cy <= cy1 && ret; cy++) {
            for (int32_t cx = cx0; cx <= cx1 && ret; cx++) {
                uint32_t bid = cellmap_get(&g->solid_cells, make_cell_key(0, cx, cy));
                if (!bid) continue;
                const CellBucket *b = &g->solid_cells.buckets[bid];
                for (uint32_t i = 0; i < b->count; i++) {
                    uint32_t id = b->items[i];
                    GridHot *it = &g->items[id];
                    if (!it->alive) continue;
                    if (depth == 0) {
                        if (it->last_seen_gen == gen) continue;
                        it->last_seen_gen = gen;
                    } else {
                        int dup = 0;
                        for (uint32_t k = 0; k < nested_cnt; k++) if (nested_seen[k] == id) { dup = 1; break; }
                        if (dup) continue;
                        if (nested_cnt < 128) nested_seen[nested_cnt++] = id;
                    }
                    if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                    if (hit_count) (*hit_count)++;
                    if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                }
            }
        }
        if (ret) {
            for (uint32_t i = 0; i < g->solid_large.count; i++) {
                const GridHot *it = &g->items[g->solid_large.items[i]];
                if (!it->alive) continue;
                if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                if (hit_count) (*hit_count)++;
                if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
            }
        }
        g->search_depth--;
        return ret;
    }

    /* ========================================================================
     * FAST PATH 3: place_meeting / instance_place / collision_circle/rect/line
     * Filter directly to target object_id and its descendants!
     * ======================================================================== */
    if (cb && ADDR_G_TARGET_OBJ_ID && (cb_addr == ADDR_CB_INSTANCE_PLACE ||
        cb_addr == ADDR_CB_PLACE_EMPTY || cb_addr == ADDR_CB_COLLISION_SHAPE)) {
        int32_t target_id = *(const int32_t *)(uintptr_t)ADDR_G_TARGET_OBJ_ID;
        if (target_id >= 0 && target_id < MAX_OBJ_TYPES) {
            uint16_t ndesc = g_obj_desc_cnt[target_id];
            if (ndesc == 0) return 1;
            int depth = g->search_depth++;
            uint32_t gen = (depth == 0) ? (++g->search_gen) : 0;
            uint32_t nested_seen[128];
            uint32_t nested_cnt = 0;
            int64_t qcells = (int64_t)(cx1 - cx0 + 1) * (int64_t)(cy1 - cy0 + 1);
            uint8_t ret = 1;
            const uint16_t *descs = g_obj_desc[target_id];
            for (uint16_t d = 0; d < ndesc && ret; d++) {
                uint16_t oidB = descs[d];
                uint32_t fcnt = g->obj_flat[oidB].count;
                if (fcnt == 0) continue;
                if (fcnt <= 16 || qcells > 64 || (int64_t)fcnt <= qcells * 2) {
                    const uint32_t *ids = g->obj_flat[oidB].items;
                    for (uint32_t i = 0; i < fcnt; i++) {
                        const GridHot *it = &g->items[ids[i]];
                        if (!it->alive || !aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                        if (hit_count) (*hit_count)++;
                        if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                    }
                    continue;
                }
                for (int32_t cy = cy0; cy <= cy1 && ret; cy++) {
                    for (int32_t cx = cx0; cx <= cx1 && ret; cx++) {
                        uint32_t bid = cellmap_get(&g->obj_cells, make_cell_key(oidB, cx, cy));
                        if (!bid) continue;
                        const CellBucket *b = &g->obj_cells.buckets[bid];
                        for (uint32_t i = 0; i < b->count; i++) {
                            uint32_t id = b->items[i];
                            GridHot *it = &g->items[id];
                            if (!it->alive) continue;
                            if (depth == 0) {
                                if (it->last_seen_gen == gen) continue;
                                it->last_seen_gen = gen;
                            } else {
                                int dup = 0;
                                for (uint32_t k = 0; k < nested_cnt; k++) if (nested_seen[k] == id) { dup = 1; break; }
                                if (dup) continue;
                                if (nested_cnt < 128) nested_seen[nested_cnt++] = id;
                            }
                            if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                            if (hit_count) (*hit_count)++;
                            if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                        }
                    }
                }
                if (ret) {
                    const CellBucket *lb = &g->obj_large[oidB];
                    for (uint32_t i = 0; i < lb->count; i++) {
                        const GridHot *it = &g->items[lb->items[i]];
                        if (!it->alive || !aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                        if (hit_count) (*hit_count)++;
                        if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                    }
                }
            }
            g->search_depth--;
            return ret;
        }
    }

    /* ========================================================================
     * GENERAL PATH: GML spatial queries (all / specific instance ID)
     * Uses all_cells + all_large; re-entrancy safe.
     * ======================================================================== */
    int depth = g->search_depth++;
    uint32_t gen = (depth == 0) ? (++g->search_gen) : 0;
    int64_t query_cells = (int64_t)(cx1 - cx0 + 1) * (int64_t)(cy1 - cy0 + 1);
    uint8_t ret = 1;

    if (query_cells > 256) {
        /* Huge query rect: scan all alive items directly (no duplicates possible) */
        for (uint32_t id = 1; id < g->item_cnt; id++) {
            const GridHot *it = &g->items[id];
            if (!it->alive) continue;
            if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
            if (hit_count) (*hit_count)++;
            if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
        }
        g->search_depth--;
        return ret;
    }

    /* Stack dedup buffer only if nested/re-entrant (depth > 0) */
    uint32_t nested_seen[256];
    uint32_t nested_cnt = 0;

    for (int32_t cy = cy0; cy <= cy1 && ret; cy++) {
        for (int32_t cx = cx0; cx <= cx1 && ret; cx++) {
            uint32_t bid = cellmap_get(&g->all_cells, make_cell_key(0, cx, cy));
            if (!bid) continue;
            const CellBucket *b = &g->all_cells.buckets[bid];
            for (uint32_t i = 0; i < b->count; i++) {
                uint32_t id = b->items[i];
                GridHot *it = &g->items[id];
                if (!it->alive) continue;
                if (depth == 0) {
                    if (it->last_seen_gen == gen) continue;
                    it->last_seen_gen = gen;
                } else {
                    int dup = 0;
                    for (uint32_t k = 0; k < nested_cnt; k++) {
                        if (nested_seen[k] == id) { dup = 1; break; }
                    }
                    if (dup) continue;
                    if (nested_cnt < 256) nested_seen[nested_cnt++] = id;
                }
                if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
                if (hit_count) (*hit_count)++;
                if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
            }
        }
    }

    if (ret) {
        for (uint32_t i = 0; i < g->all_large.count; i++) {
            const GridHot *it = &g->items[g->all_large.items[i]];
            if (!it->alive) continue;
            if (!aabb_overlaps(it, rx0, ry0, rx1, ry1)) continue;
            if (hit_count) (*hit_count)++;
            if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
        }
    }

    g->search_depth--;
    return ret;
}

#ifdef _WIN32
/* Hook 5-arg RTree::Search(rt, a_min[2], a_max[2], cb, ctx) -> returns hit_count */
static int hook_rtree_search(void *rt, const float *a_min, const float *a_max,
                             RTreeSearchCb cb, void *ctx) {
    if (!rt || !a_min || !a_max) return 0;
    FastGrid *g = rt_find_grid(rt);
    if (!g) return 0;
    int hit_count = 0;
    fastgrid_search_core(g, a_min[0], a_min[1], a_max[0], a_max[1], &hit_count, cb, ctx);
    return hit_count;
}

/* Hook 6-arg RTree::SearchRecursive(rt, node, rect[4], &hit_count, cb, ctx) */
static uint8_t hook_rtree_search_rec(void *rt, void *node, const float *rect,
                                     int *hit_count, RTreeSearchCb cb, void *ctx) {
    (void)node;
    if (!rt || !rect) return 1;
    FastGrid *g = rt_find_grid(rt);
    if (!g) return 1;
    return fastgrid_search_core(g, rect[0], rect[1], rect[2], rect[3], hit_count, cb, ctx);
}
#else
static uint8_t hook_rtree_search(FakeRTree *self, void *root, const float *rect,
                                 int *hit_count, RTreeSearchCb cb, void *ctx) {
    (void)root;
    if (!self || !self->grid || !rect) return 1;
    return fastgrid_search_core(self->grid, rect[0], rect[1], rect[2], rect[3], hit_count, cb, ctx);
}
#endif

/* ============================================================================
 * PART 2.5 (Tier-2 Fixes D, E, F):
 *   D. Resize g_InstanceHash (512 -> 131,072 buckets)
 *   E. O(1) exact instance_number (0x21757b0)
 *   F. Fast contiguous single-pass `with (obj)` + pooled buffers + zero-malloc
 *      single-instance `with (inst_id)`
 * ============================================================================ */
typedef struct GMHashNode {
    struct GMHashNode *prev; /* +0x00 */
    struct GMHashNode *next; /* +0x08 */
    int32_t            key;  /* +0x10 */
    int32_t            pad;  /* +0x14 */
    void              *val;  /* +0x18 */
} GMHashNode;

typedef struct GMHashBucket {
    GMHashNode *head; /* +0x00 */
    GMHashNode *tail; /* +0x08 */
} GMHashBucket;

typedef struct GMObjHash {
    GMHashBucket *buckets; /* +0x00 */
    int32_t       mask;    /* +0x08 */
} GMObjHash;

typedef struct SWithIterator {
    void  *orig_self;  /* +0x00 */
    void  *orig_other; /* +0x08 */
    void **buf;        /* +0x10 */
    void **cur;        /* +0x18 */
} SWithIterator;


static inline void *gm_find_instance_by_id(int32_t id) {
    int32_t mask = *(int32_t *)(uintptr_t)ADDR_G_INSTHASH_MASK;
    GMHashBucket *buckets = *(GMHashBucket **)(uintptr_t)ADDR_G_INSTHASH_BUCKETS;
    if (!buckets) return NULL;
    GMHashNode *n = buckets[id & mask].head;
    while (n) {
        if (n->key == id) return n->val;
        n = n->next;
    }
    return NULL;
}

static inline void *gm_find_object_by_id(int32_t id) {
    if ((uint32_t)id < MAX_OBJ_TYPES && g_obj_by_id[id]) {
        return g_obj_by_id[id];
    }
    GMObjHash *oh = *(GMObjHash **)(uintptr_t)ADDR_G_OBJHASH_PTR;
    if (!oh || !oh->buckets) return NULL;
    GMHashNode *n = oh->buckets[id & oh->mask].head;
    while (n) {
        if (n->key == id) {
            if ((uint32_t)id < MAX_OBJ_TYPES && n->val) g_obj_by_id[id] = n->val;
            return n->val;
        }
        n = n->next;
    }
    return NULL;
}

static inline int inst_is_obj_or_child(void *inst, int32_t target_obj_id) {
    void *o = cinst_obj(inst);
    while (o) {
        if (cobj_id(o) == target_obj_id) return 1;
        o = cobj_parent(o);
    }
    return 0;
}

/* Exact slow-path matching runner 0x21757b0 instruction-for-instruction */
static int32_t instance_number_exact_obj(int32_t obj_id, void *obj) {
    int32_t count = 0;
    for (CListNode *n = *cobj_rec_head(obj); n && n->inst; n = n->next) {
        if ((cinst_flags(n->inst) & 0x140003u) == 0u) count++;
    }
    int32_t p1 = *(int32_t *)(uintptr_t)ADDR_G_PENDING1_CNT;
    if (p1 > 0) {
        void **arr = *(void ***)(uintptr_t)ADDR_G_PENDING1_ARR;
        for (int32_t i = 0; i < p1; i++) {
            void *inst = arr[i];
            if (inst_is_obj_or_child(inst, obj_id) && (cinst_flags(inst) & 0x100003u) == 0u) {
                count++;
            }
        }
    }
    int32_t p2 = *(int32_t *)(uintptr_t)ADDR_G_PENDING2_CNT;
    if (p2 > 0) {
        void **arr = *(void ***)(uintptr_t)ADDR_G_PENDING2_ARR;
        for (int32_t i = 0; i < p2; i++) {
            void *inst = arr[i];
            uint32_t fl = cinst_flags(inst);
            if ((fl & 0x80000u) && inst_is_obj_or_child(inst, obj_id) && (fl & 0x100003u) == 0u) {
                count++;
            }
        }
    }
    return count;
}

static int32_t hook_instance_number(int32_t id) {
    void *room = *(void **)(uintptr_t)ADDR_G_RUNROOM;
    if (!room) return 0;

    if (id == -3) { /* all */
        int32_t count = 0;
        for (void *p = *(void **)((uint8_t *)room + 0x90); p; p = *(void **)((uint8_t *)p + 0x1a0)) {
            if ((cinst_flags(p) & 0x100003u) == 0u) count++;
        }
        return count;
    }

    if (id > 99999) {
        void *inst = gm_find_instance_by_id(id);
        return (inst && (cinst_flags(inst) & 0x100003u) == 0u) ? 1 : 0;
    }

    void *obj = gm_find_object_by_id(id);
    if (!obj) return 0;

    int32_t gm_marked = *(int32_t *)(uintptr_t)ADDR_G_MARKED_CNT;
    if (gm_marked == 0) {
        reset_marked_tracking();
    }

    /* Fast O(1) path when no pending/delayed/deactivated instances exist */
    if (*(int32_t *)(uintptr_t)ADDR_G_PENDING1_CNT == 0 &&
        *(int32_t *)(uintptr_t)ADDR_G_PENDING2_CNT == 0 &&
        *(int32_t *)(uintptr_t)ADDR_G_DELAYED_DESTROY_CNT == 0 &&
        *(int32_t *)((uint8_t *)room + 0xb8) == 0 &&
        (uint32_t)id < MAX_OBJ_TYPES) {
        int32_t fast_res = -1;
        if (gm_marked == 0) {
            fast_res = *cobj_rec_count(obj);
        } else if (gm_marked == g_tracked_marked) {
            fast_res = *cobj_rec_count(obj) - g_obj_marked[id];
        }
        if (fast_res >= 0) {
            if (__builtin_expect(g_verify_instnum, 0)) {
                int32_t exact = instance_number_exact_obj(id, obj);
                if (fast_res != exact) {
                    nt_log(NT_LOG_TAG " VERIFY MISMATCH instance_number(%d): fast=%d exact=%d (gm_marked=%d tracked=%d rec=%d om=%d)\n",
                           id, fast_res, exact, gm_marked, g_tracked_marked, *cobj_rec_count(obj), g_obj_marked[id]);
                    return exact;
                }
            }
            return fast_res;
        }
    }

    return instance_number_exact_obj(id, obj);
}

/* Hook 0x2178030 (MarkInstanceForDeletion) — exact 1:1 replacement + tracking */
typedef void (*PerformEventFn)(void *self, void *other, int ev_type, int ev_num);
typedef void (*YYErrorFn)(const char *fmt, ...);

static void hook_mark_for_deletion(void *inst) {
    if (*(int32_t *)((uint8_t *)inst + 0x7c) != 1) {
        ((YYErrorFn)(uintptr_t)ADDR_YYERROR)((const char *)(uintptr_t)ADDR_YYERROR_NOT_INST_STR);
        return;
    }
    uint32_t *pflags = (uint32_t *)((uint8_t *)inst + 0xb8);
    if ((*pflags & 0x80u) != 0u) return;
    *pflags |= 0x80u;
    ((PerformEventFn)(uintptr_t)ADDR_PERFORM_EVENT)(inst, inst, 1, 0);
    ((PerformEventFn)(uintptr_t)ADDR_PERFORM_EVENT)(inst, inst, 12, 0);
    *pflags |= 1u;
    (*(int32_t *)(uintptr_t)ADDR_G_MARKED_CNT)++;
    note_instance_marked(inst);
    if ((*pflags & 2u) == 0u)
        *(uint8_t *)(uintptr_t)ADDR_G_HAS_MARKED_ACTIVE = 1;
    else
        *(uint8_t *)(uintptr_t)ADDR_G_HAS_MARKED_DEACTIVE = 1;
}

#ifdef _WIN32
typedef void (*InstanceDestroyImplFn)(void *self, void *other, int32_t id, uint8_t exec_ev, uint8_t force);
static InstanceDestroyImplFn orig_instance_destroy_impl = NULL;

static void hook_instance_destroy_impl(void *self, void *other, int32_t id, uint8_t exec_ev, uint8_t force) {
    orig_instance_destroy_impl(self, other, id, exec_ev, force);
    if (!exec_ev) {
        if (id == -1 && self) note_instance_marked(self);
        else if (id == -2 && other) note_instance_marked(other);
        else if (id > 99999) {
            void *inst = gm_find_instance_by_id(id);
            if (inst) note_instance_marked(inst);
        }
    }
}
#else
/* Hook Instance_Destroy via trampoline */
typedef void (*InstanceDestroyFn)(void *inst, int exec_ev, int a3);
static InstanceDestroyFn orig_instance_destroy = NULL;

static void hook_instance_destroy(void *inst, int exec_ev, int a3) {
    orig_instance_destroy(inst, exec_ev, a3);
    if (inst && (cinst_flags(inst) & 1u) != 0u) {
        note_instance_marked(inst);
    }
}
#endif

/* ---- Fix F: Pooled With-Iterator Buffers + Single-Pass Contiguous Scan ---- */
#define WITH_POOL_SLOTS 16
typedef struct {
    void   **buf;
    uint32_t cap;
    uint8_t  in_use;
} WithPoolSlot;

static WithPoolSlot g_with_pool[WITH_POOL_SLOTS];
static uintptr_t    g_with_pool_lo = UINTPTR_MAX;
static uintptr_t    g_with_pool_hi = 0;
static void *const  g_single_null_sentinel = NULL;

static inline void **with_pool_acquire(uint32_t need) {
    for (int i = 0; i < WITH_POOL_SLOTS; i++) {
        if (!g_with_pool[i].in_use) {
            g_with_pool[i].in_use = 1;
            if (g_with_pool[i].cap < need) {
                uint32_t nc = g_with_pool[i].cap ? g_with_pool[i].cap : 64;
                while (nc < need) nc *= 2;
                void **old_buf = g_with_pool[i].buf;
                /* Clear slot pointer BEFORE freeing old_buf so concurrent YYFree
                 * on worker threads can never match a recycled pointer. */
                __atomic_store_n(&g_with_pool[i].buf, (void **)NULL, __ATOMIC_RELEASE);
                if (old_buf) free(old_buf);
                void **nb = (void **)malloc((size_t)nc * sizeof(void *));
                if (!nb) {
                    g_with_pool[i].cap = 0;
                    g_with_pool[i].in_use = 0;
                    return (void **)gm_alloc((size_t)need * sizeof(void *));
                }
                uintptr_t a = (uintptr_t)nb;
                if (a < __atomic_load_n(&g_with_pool_lo, __ATOMIC_RELAXED))
                    __atomic_store_n(&g_with_pool_lo, a, __ATOMIC_RELEASE);
                if (a > __atomic_load_n(&g_with_pool_hi, __ATOMIC_RELAXED))
                    __atomic_store_n(&g_with_pool_hi, a, __ATOMIC_RELEASE);
                g_with_pool[i].cap = nc;
                __atomic_store_n(&g_with_pool[i].buf, nb, __ATOMIC_RELEASE);
            }
            return g_with_pool[i].buf;
        }
    }
    return (void **)gm_alloc((size_t)need * sizeof(void *));
}

static inline int with_pool_release(void **buf) {
    if (buf == (void **)&g_single_null_sentinel) return 1;
    uintptr_t a  = (uintptr_t)buf;
    uintptr_t lo = __atomic_load_n(&g_with_pool_lo, __ATOMIC_ACQUIRE);
    uintptr_t hi = __atomic_load_n(&g_with_pool_hi, __ATOMIC_ACQUIRE);
    if (__builtin_expect(a >= lo && a <= hi, 0)) {
        for (int i = 0; i < WITH_POOL_SLOTS; i++) {
            if (__atomic_load_n(&g_with_pool[i].buf, __ATOMIC_ACQUIRE) == buf) {
                g_with_pool[i].in_use = 0;
                return 1;
            }
        }
    }
    return 0;
}

#ifdef _WIN32
/* Hook YYFree so ~SWithIterator() early-exit paths cleanly release pooled buffers. */
static void hook_yyfree(void *ptr, int unk) {
    if (__builtin_expect(!ptr, 0)) return;
    if (__builtin_expect(ptr == (void *)&g_single_null_sentinel, 0)) return;
    uintptr_t a  = (uintptr_t)ptr;
    uintptr_t lo = __atomic_load_n(&g_with_pool_lo, __ATOMIC_ACQUIRE);
    uintptr_t hi = __atomic_load_n(&g_with_pool_hi, __ATOMIC_ACQUIRE);
    if (__builtin_expect(a >= lo && a <= hi, 0)) {
        if (with_pool_release((void **)ptr)) return;
    }
    orig_yyfree(ptr, unk);
}
#else
static void hook_yyfree_1arg(void *ptr) {
    if (__builtin_expect(!ptr, 0)) return;
    if (__builtin_expect(ptr == (void *)&g_single_null_sentinel, 0)) return;
    uintptr_t a  = (uintptr_t)ptr;
    uintptr_t lo = __atomic_load_n(&g_with_pool_lo, __ATOMIC_ACQUIRE);
    uintptr_t hi = __atomic_load_n(&g_with_pool_hi, __ATOMIC_ACQUIRE);
    if (__builtin_expect(a >= lo && a <= hi, 0)) {
        if (with_pool_release((void **)ptr)) return;
    }
    gm_free(ptr);
}
#endif

static void objvec_rebuild(void *obj, uint32_t oid) {
    ObjVec *v = &g_obj_vecs[oid];
    int32_t est = *cobj_rec_count(obj);
    if (est < 0) est = 0;
    if ((uint32_t)est > v->cap) {
        uint32_t nc = v->cap ? v->cap : 64;
        while (nc < (uint32_t)est) nc *= 2;
        v->items = (void **)realloc(v->items, nc * sizeof(void *));
        v->cap = nc;
    }
    uint32_t w = 0;
    for (CListNode *n = *cobj_rec_head(obj); n && n->inst; n = n->next) {
        if (w == v->cap) {
            uint32_t nc = v->cap ? v->cap * 2 : 64;
            v->items = (void **)realloc(v->items, nc * sizeof(void *));
            v->cap = nc;
        }
        v->items[w] = n->inst;
        nodemap_update_vidx(obj, n->inst, w);
        w++;
    }
    v->len = w;
    v->tombstones = 0;
    v->dirty = 0;
    if (oid < MAX_OBJ_TYPES) g_obj_rem_ver[oid]++;
}

static void objvec_compact(void *obj, ObjVec *v) {
    uint32_t cid = (uint32_t)cobj_id(obj);
    if (cid < MAX_OBJ_TYPES) g_obj_rem_ver[cid]++;
    uint32_t w = 0;
    uint32_t len = v->len;
    void **items = v->items;
    for (uint32_t i = 0; i < len; i++) {
        void *inst = items[i];
        if (inst) {
            if (w != i) {
                items[w] = inst;
                nodemap_update_vidx(obj, inst, w);
            }
            w++;
        }
    }
    v->len = w;
    v->tombstones = 0;
}

typedef int32_t (*WithIterObjFn)(SWithIterator *iter, void **out_self, void **out_other, int32_t obj_id);
typedef int32_t (*WithIterNewFn)(SWithIterator *iter, void **out_self, void **out_other, const RValue *target);

static WithIterObjFn orig_with_iter_obj = NULL;
static WithIterNewFn orig_with_iter_new = NULL;

/* A singleton snapshot only needs the end marker. The returned instance
 * lives in out_self, independent of later object list edits or nested withs. */
static inline int32_t with_single(SWithIterator *iter, void **out_self, void **out_other, void *inst) {
    if (!inst || (cinst_flags(inst) & 0x100007u) != 4u) return 0;
    iter->buf = (void **)&g_single_null_sentinel;
    iter->cur = iter->buf + 1;
    *out_other = iter->orig_self;
    *out_self = inst;
    return 1;
}

static int32_t hook_with_iter_obj(SWithIterator *iter, void **out_self, void **out_other, int32_t obj_id) {
    /* Fast path when pending arrays are empty (99.9% of calls) */
    if (__builtin_expect(
            *(int32_t *)(uintptr_t)ADDR_G_PENDING1_CNT == 0 &&
            *(int32_t *)(uintptr_t)ADDR_G_PENDING2_CNT == 0 &&
            (uint32_t)obj_id < MAX_OBJ_TYPES, 1)) {
        void *obj = gm_find_object_by_id(obj_id);
        if (!obj) return 0;

        ObjVec *v = &g_obj_vecs[obj_id];
        if (__builtin_expect(v->dirty || (v->len == 0 && *cobj_rec_count(obj) > 0), 0)) {
            objvec_rebuild(obj, (uint32_t)obj_id);
        }
        uint32_t len = v->len;
        if (len == 0) return 0;

        if (__builtin_expect(len > 256 && v->tombstones * 2 >= len, 0)) {
            objvec_compact(obj, v);
            len = v->len;
            if (len == 0) return 0;
        }

        /* Includes the Player search in scrRadAttract during solo play. */
        if (len == 1) return with_single(iter, out_self, out_other, v->items[0]);
        void **buf = with_pool_acquire(len);
        void **out = buf;
        void *prev = NULL;
        uint32_t count = 0;
        void **items = v->items;

        for (uint32_t i = 0; i < len; i++) {
            if (i + 8 < len && items[i + 8]) {
                __builtin_prefetch((const uint8_t *)items[i + 8] + 0xb8, 0, 0);
            }
            void *inst = items[i];
            if (!inst) continue;
            if ((cinst_flags(inst) & 0x100007u) == 4u) {
                *out++ = prev; /* buf[0] = NULL, buf[1] = inst_0, ... */
                prev = inst;
                count++;
            }
        }

        if (count == 0) {
            if (!with_pool_release(buf)) gm_free(buf);
            return 0;
        }

        iter->buf  = buf;
        iter->cur  = out;
        *out_other = iter->orig_self;
        *out_self  = prev;
        return (int32_t)count;
    }

    return orig_with_iter_obj(iter, out_self, out_other, obj_id);
}

#include "nt_step.h"

static int32_t hook_with_iter_new(SWithIterator *iter, void **out_self, void **out_other, const RValue *target) {
    if ((uintptr_t)__builtin_return_address(0) == step_dispatch.begin) step_begin(iter);
    uint32_t kind = target->kind & 0xffffffu;
    int ok = 0;
    int32_t id = -1;
    if (kind == 0u) {
        id = (int32_t)target->val;
        ok = (id >= 0);
    } else if (kind == 7u) {
        id = target->i32;
        ok = (id >= 0);
    } else if (kind == 15u) {
        int64_t tag = target->i64 >> 32;
        if (tag == 0x4000001LL || tag == 0x1000000LL) {
            id = target->i32;
            ok = (id >= 0);
        }
    }
    if (__builtin_expect(ok, 1)) {
        iter->orig_self  = *out_self;
        iter->orig_other = *out_other;
        iter->buf        = NULL;
        iter->cur        = NULL;
        if (id > 99999) {
            /* Single-instance `with (inst_id)` — O(1) lookup + zero malloc! */
            return with_single(iter, out_self, out_other, gm_find_instance_by_id(id));
        }
        return hook_with_iter_obj(iter, out_self, out_other, id);
    }
    return orig_with_iter_new(iter, out_self, out_other, target);
}

/* Hook 0x21b7360 (YYGML_DeleteWithIterator) — exact replacement supporting pool */
static void hook_with_iter_del(SWithIterator *iter, void **out_self, void **out_other) {
    if (iter->buf) {
        if (!with_pool_release(iter->buf)) {
            gm_free(iter->buf);
        }
        iter->buf = NULL;
    }
    *out_self  = iter->orig_self;
    *out_other = iter->orig_other;
}

/* ============================================================================
 * PART 2.75 (Tier-3 Fixes G, H, I):
 *   G. RTree::SearchLine (0x2179a70) — exact 2D DDA grid raycast for collision_line
 *      (also fixes fidelity bug where SearchLine was reading empty g_dummy_root!)
 *   H. F_DistanceToObject (0x215ab60) — O(1) expanding-ring BBoxGridCache +
 *      packed float4 scan (eliminates Throne II 0-1 NothingSpiral O(N_proj*N_Floor))
 *   I. Command_InstancePosition (0x21738f0) — O(1) single-cell lookup for
 *      position_meeting / instance_position / collision_point on static tiles
 * ============================================================================ */
typedef void      (*DSListAddRValFn)(void *list, RValue *rv);
typedef int32_t   (*YYGetInt32Fn)(const RValue *args, int idx);
typedef void      (*UpdateRTreeFn)(void);
typedef void      (*DistanceToObjFn)(RValue *res, void *self, void *other, int argc, RValue *args);
#ifdef _WIN32
typedef void      (*ComputeBBoxFn)(void *inst, uint8_t force);
typedef uint8_t   (*CollisionPointPreciseFn)(void *inst, float x, float y, uint8_t prec);
typedef uint8_t   (*CollisionEllipsePreciseFn)(void *inst, float x1, float y1, float x2, float y2, uint8_t prec);
typedef void     *(*GetRTreeFn)(int idx);
typedef void     *(*CollisionPointCmdFn)(void *self, float x, float y, int32_t obj_id, uint8_t prec, uint8_t notme, void *list_out);
typedef void     *(*InstancePosCmdFn)(float x, float y, int32_t rtree_layer, int32_t obj_id, void *list_out);
typedef void     *(*CollisionEllipseCmdFn)(void *self, float x1, float y1, float x2, float y2, int32_t obj_id, uint8_t prec, uint8_t notme, void *list_out);

static DistanceToObjFn       orig_distance_to_object = NULL;
static CollisionPointCmdFn   orig_collision_point    = NULL;
static InstancePosCmdFn      orig_instance_position  = NULL;
static CollisionEllipseCmdFn orig_collision_ellipse  = NULL;

static inline void gm_compute_bbox(void *inst, uint8_t force) {
    GRID_COUNT(bbox_calls, 1);
    ((ComputeBBoxFn)(uintptr_t)ADDR_COMPUTE_BBOX)(inst, force);
}
static inline uint8_t gm_collision_point(void *inst, uint8_t prec, float x, float y) {
    return ((CollisionPointPreciseFn)(uintptr_t)ADDR_COLLISION_POINT_PRECISE)(inst, x, y, prec);
}
static inline uint8_t gm_collision_ellipse(void *inst, uint8_t prec, float x1, float y1, float x2, float y2) {
    return ((CollisionEllipsePreciseFn)(uintptr_t)ADDR_COLLISION_ELLIPSE_PRECISE)(inst, x1, y1, x2, y2, prec);
}
static inline void *gm_get_rtree(int idx) {
    return ((GetRTreeFn)(uintptr_t)ADDR_GET_RTREE)(idx);
}
#else
typedef void      (*ComputeBBoxFn)(void *inst, int force);
typedef uint8_t   (*CollisionPointFn)(void *inst, int prec, float x, float y);
typedef uint8_t   (*CollisionEllipseFn)(void *inst, int prec, float x1, float y1, float x2, float y2);
typedef FakeRTree*(*GetRTreeFn)(int idx);
typedef void     *(*InstancePosFn)(void *self, int32_t obj_id, uint8_t prec, uint8_t notme, void *list_out, float x, float y);
typedef void     *(*InstancePosCmdFn)(int32_t rtree_layer, int32_t obj_id, void *list_out, float x, float y);
typedef void     *(*CollisionEllipseCmdFn)(void *self, int32_t obj_id, uint8_t prec, uint8_t notme, void *list_out, float x1, float y1, float x2, float y2);

static DistanceToObjFn       orig_distance_to_object = NULL;
static InstancePosFn         orig_instance_position  = NULL;
static InstancePosCmdFn      orig_instance_pos_cmd   = NULL;
static CollisionEllipseCmdFn orig_collision_ellipse  = NULL;

static inline void gm_compute_bbox(void *inst, int force) {
    GRID_COUNT(bbox_calls, 1);
    ((ComputeBBoxFn)(uintptr_t)ADDR_COMPUTE_BBOX)(inst, force);
}
static inline uint8_t gm_collision_point(void *inst, int prec, float x, float y) {
    return ((CollisionPointFn)(uintptr_t)ADDR_COLLISION_POINT)(inst, prec, x, y);
}
static inline uint8_t gm_collision_ellipse(void *inst, int prec, float x1, float y1, float x2, float y2) {
    return ((CollisionEllipseFn)(uintptr_t)ADDR_COLLISION_ELLIPSE)(inst, prec, x1, y1, x2, y2);
}
static inline FakeRTree *gm_get_rtree(int idx) {
    return ((GetRTreeFn)(uintptr_t)ADDR_GET_RTREE)(idx);
}
#endif
static inline void gm_update_rtree(void) {
    if (ADDR_UPDATE_RTREE) ((UpdateRTreeFn)(uintptr_t)ADDR_UPDATE_RTREE)();
}
static inline void gm_ds_list_add_inst(void *list, void *inst) {
    RValue rv;
    rv.ptr   = inst;
    rv.flags = 0;
    rv.kind  = 3; /* VALUE_OBJECT / REF matching 0x2173b64 */
    ((DSListAddRValFn)(uintptr_t)ADDR_DS_LIST_ADD_RVAL)(list, &rv);
}
static inline int32_t gm_yyget_int32(const RValue *args, int idx) {
    return ((YYGetInt32Fn)(uintptr_t)ADDR_YYGETINT32)(args, idx);
}

static inline void cinst_read_bbox(void *inst, float *l, float *t, float *r, float *b) {
    const float *fp = (const float *)((const uint8_t *)inst + 0x128);
    *l = fp[0];
    *t = fp[1];
    *r = fp[2];
    *b = fp[3];
}

/* ---- Fix G: RTree::SearchLine (0x2179a70) with 2D DDA grid raycast ---- */
static inline int ray_overlaps_aabb(const GridHot *it, float rx, float ry, float dx, float dy) {
    /* Exact match to GameMaker's RTree::SearchLine (0x2179ab0..0x2179b94), eps=1.0f */
    float max_x_eps = it->max_x + 1.0f;
    if (rx >= max_x_eps) return 0;
    float x1 = rx + dx;
    if (it->min_x > x1) return 0;

    float y1 = ry + dy;
    float y_lo = (ry < y1) ? ry : y1;
    float max_y_eps = it->max_y + 1.0f;
    if (y_lo >= max_y_eps) return 0;
    float y_hi = (ry > y1) ? ry : y1;
    if (it->min_y > y_hi) return 0;

    float cx0 = rx, cy0 = ry;
    float cx1 = x1, cy1 = y1;
    if (it->min_x > cx0) {
        if (cx1 != cx0) cy0 = cy0 + (it->min_x - cx0) * (cy1 - cy0) / (cx1 - cx0);
        cx0 = it->min_x;
    }
    if (cx1 > it->max_x) {
        if (cx1 != cx0) cy1 = cy1 + (it->max_x - cx1) * (cy1 - cy0) / (cx1 - cx0);
    }
    if (it->min_y > cy0 && it->min_y > cy1) return 0;
    if (cy0 >= max_y_eps && cy1 >= max_y_eps) return 0;
    return 1;
}

static inline uint8_t search_line_visit_cell(FastGrid *g, const CellMap *cmap, uint16_t key_oid,
                                             int32_t cx, int32_t cy,
                                             float rx, float ry, float dx, float dy,
                                             int depth, uint32_t gen,
                                             uint32_t *nested_seen, uint32_t *nested_cnt,
                                             int *hit_count, RTreeSearchCb cb, void *ctx) {
    uint32_t bid = cellmap_get(cmap, make_cell_key(key_oid, cx, cy));
    if (!bid) return 1;
    const CellBucket *b = &cmap->buckets[bid];
    for (uint32_t i = 0; i < b->count; i++) {
        uint32_t id = b->items[i];
        GridHot *it = &g->items[id];
        if (!it->alive) continue;
        if (depth == 0) {
            if (it->last_seen_gen == gen) continue;
            it->last_seen_gen = gen;
        } else {
            int dup = 0;
            for (uint32_t k = 0; k < *nested_cnt; k++) if (nested_seen[k] == id) { dup = 1; break; }
            if (dup) continue;
            if (*nested_cnt < 256) nested_seen[(*nested_cnt)++] = id;
        }
        if (!ray_overlaps_aabb(it, rx, ry, dx, dy)) continue;
        if (hit_count) (*hit_count)++;
        if (cb && !cb(it->inst, ctx)) return 0;
    }
    return 1;
}

/* 2D Amanatides-Woo DDA traversal with exact +1.0f boundary coverage */
static uint8_t search_line_dda(FastGrid *g, const CellMap *cmap, uint16_t key_oid,
                               float rx, float ry, float dx, float dy,
                               int depth, uint32_t gen,
                               uint32_t *nested_seen, uint32_t *nested_cnt,
                               int *hit_count, RTreeSearchCb cb, void *ctx) {
    float x1 = rx + dx;
    float y1 = ry + dy;
    float y_lo = (ry < y1) ? ry : y1;
    float y_hi = (ry > y1) ? ry : y1;

    int32_t cx_lo = coord_to_cell(rx - 1.0f);
    int32_t cx_hi = coord_to_cell(x1);
    int32_t cy_lo = coord_to_cell(y_lo - 1.0f);
    int32_t cy_hi = coord_to_cell(y_hi);

    /* Short or nearly axis-aligned segments: tiny strip scan (fast & exact) */
    if ((cx_hi - cx_lo) <= 2 || (cy_hi - cy_lo) <= 2) {
        for (int32_t cy = cy_lo; cy <= cy_hi; cy++) {
            for (int32_t cx = cx_lo; cx <= cx_hi; cx++) {
                if (!search_line_visit_cell(g, cmap, key_oid, cx, cy, rx, ry, dx, dy,
                                            depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
                    return 0;
            }
        }
        return 1;
    }

    /* Long diagonal segment: 2D DDA stepping across 64x64 cells */
    int32_t cx = coord_to_cell(rx);
    int32_t cy = coord_to_cell(ry);
    int32_t end_cx = cx_hi;
    int32_t end_cy = coord_to_cell(y1);

    /* Endpoint -1.0f boundary neighbors if starting near cell border */
    if (cx_lo < cx) {
        if (!search_line_visit_cell(g, cmap, key_oid, cx - 1, cy, rx, ry, dx, dy,
                                    depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
            return 0;
    }
    if (coord_to_cell(ry - 1.0f) < cy) {
        if (!search_line_visit_cell(g, cmap, key_oid, cx, cy - 1, rx, ry, dx, dy,
                                    depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
            return 0;
    }

    int32_t step_y = (dy >= 0.0f) ? 1 : -1;
    float inv_dx = 1.0f / dx; /* dx > 0 guaranteed here since cx_hi - cx_lo > 2 */
    float inv_dy = 1.0f / fabsf(dy);
    float t_delta_x = CELL_SIZE_F * inv_dx;
    float t_delta_y = CELL_SIZE_F * inv_dy;
    float next_x_b = (float)((cx + 1) * CELL_SIZE);
    float next_y_b = (dy >= 0.0f) ? (float)((cy + 1) * CELL_SIZE) : (float)(cy * CELL_SIZE);
    float t_max_x = (next_x_b - rx) * inv_dx;
    float t_max_y = fabsf(next_y_b - ry) * inv_dy;

    int max_steps = (cx_hi - cx_lo) + (cy_hi - cy_lo) + 8;
    for (int s = 0; s <= max_steps; s++) {
        if (!search_line_visit_cell(g, cmap, key_oid, cx, cy, rx, ry, dx, dy,
                                    depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
            return 0;
        if (cx == end_cx && cy == end_cy) break;

        if (t_max_x < t_max_y) {
            /* If near a corner, also visit adjacent Y cell for +1.0f eps safety */
            if (t_max_y - t_max_x < 0.02f) {
                if (!search_line_visit_cell(g, cmap, key_oid, cx, cy + step_y, rx, ry, dx, dy,
                                            depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
                    return 0;
            }
            cx++;
            t_max_x += t_delta_x;
        } else {
            if (t_max_x - t_max_y < 0.02f) {
                if (!search_line_visit_cell(g, cmap, key_oid, cx + 1, cy, rx, ry, dx, dy,
                                            depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
                    return 0;
            }
            cy += step_y;
            t_max_y += t_delta_y;
        }
    }

    /* Check bottom-edge -1.0f neighbor at end_cy if dy < 0 */
    if (coord_to_cell(y1 - 1.0f) < end_cy) {
        if (!search_line_visit_cell(g, cmap, key_oid, end_cx, end_cy - 1, rx, ry, dx, dy,
                                    depth, gen, nested_seen, nested_cnt, hit_count, cb, ctx))
            return 0;
    }
    return 1;
}

static uint8_t fastgrid_search_line_core(FastGrid *g, const float *ray4,
                                         int *hit_count, RTreeSearchCb cb, void *ctx) {
    if (!g || !ray4) return 1;
    if (g->pending_inst) fastgrid_flush_pending(g);

    float rx = ray4[0], ry = ray4[1], dx = ray4[2], dy = ray4[3];
    if (dx < 0.0f) {
        rx += dx;
        ry += dy;
        dx = -dx;
        dy = -dy;
    }

    int depth = g->search_depth++;
    uint32_t gen = (depth == 0) ? (++g->search_gen) : 0;
    uint32_t nested_seen[256];
    uint32_t nested_cnt = 0;
    uint8_t ret = 1;

    if (cb && (uintptr_t)cb == ADDR_CB_COLLISION_LINE && ADDR_G_TARGET_OBJ_ID &&
        ADDR_G_INSTHASH_MASK && ADDR_G_INSTHASH_BUCKETS) {
        int32_t target_id = *(const int32_t *)(uintptr_t)ADDR_G_TARGET_OBJ_ID;
        if (target_id > 99999) {
            void *inst = gm_find_instance_by_id(target_id);
            if (inst) {
                uint32_t id = imap_find(g, inst);
                if (id) {
                    const GridHot *it = &g->items[id];
                    if (it->alive && ray_overlaps_aabb(it, rx, ry, dx, dy)) {
                        if (hit_count) (*hit_count)++;
                        if (cb && !cb(it->inst, ctx)) ret = 0;
                    }
                }
            }
            g->search_depth--;
            return ret;
        }
        if (target_id >= 0 && target_id < MAX_OBJ_TYPES) {
            uint16_t ndesc = g_obj_desc_cnt[target_id];
            const uint16_t *descs = g_obj_desc[target_id];
            for (uint16_t d = 0; d < ndesc && ret; d++) {
                uint16_t oidB = descs[d];
                uint32_t fcnt = g->obj_flat[oidB].count;
                if (fcnt == 0) continue;
                if (fcnt <= 24) {
                    const uint32_t *ids = g->obj_flat[oidB].items;
                    for (uint32_t i = 0; i < fcnt; i++) {
                        const GridHot *it = &g->items[ids[i]];
                        if (!it->alive || !ray_overlaps_aabb(it, rx, ry, dx, dy)) continue;
                        if (hit_count) (*hit_count)++;
                        if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                    }
                    continue;
                }
                ret = search_line_dda(g, &g->obj_cells, oidB, rx, ry, dx, dy,
                                      depth, gen, nested_seen, &nested_cnt, hit_count, cb, ctx);
                if (ret) {
                    const CellBucket *lb = &g->obj_large[oidB];
                    for (uint32_t i = 0; i < lb->count; i++) {
                        const GridHot *it = &g->items[lb->items[i]];
                        if (!it->alive || !ray_overlaps_aabb(it, rx, ry, dx, dy)) continue;
                        if (hit_count) (*hit_count)++;
                        if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
                    }
                }
            }
            g->search_depth--;
            return ret;
        }
    }

    /* General path (target_id == -3 all, or unknown cb) */
    ret = search_line_dda(g, &g->all_cells, 0, rx, ry, dx, dy,
                          depth, gen, nested_seen, &nested_cnt, hit_count, cb, ctx);
    if (ret) {
        for (uint32_t i = 0; i < g->all_large.count; i++) {
            const GridHot *it = &g->items[g->all_large.items[i]];
            if (!it->alive || !ray_overlaps_aabb(it, rx, ry, dx, dy)) continue;
            if (hit_count) (*hit_count)++;
            if (cb && !cb(it->inst, ctx)) { ret = 0; break; }
        }
    }
    g->search_depth--;
    return ret;
}

#ifdef _WIN32
static uint8_t hook_rtree_search_line_rec(void *rt, void *node, const float *ray4,
                                          int *hit_count, RTreeSearchCb cb, void *ctx) {
    (void)node;
    if (!rt || !ray4) return 1;
    return fastgrid_search_line_core(rt_find_grid(rt), ray4, hit_count, cb, ctx);
}
#else
static uint8_t hook_rtree_search_line(FakeRTree *self, void *root, const float *ray4,
                                      int *hit_count, RTreeSearchCb cb, void *ctx) {
    (void)root;
    if (!self || !self->grid || !ray4) return 1;
    return fastgrid_search_line_core(self->grid, ray4, hit_count, cb, ctx);
}
#endif

/* ---- Shared Static-Tile BBoxGridCache (for distance_to_object & instance_position) ---- */
typedef struct {
    float l, t, r, b;
    void *inst;
} BBoxEntry;

typedef struct {
    int32_t    oid;
    uint32_t   ver;
    uint32_t   rem_ver;
    uint32_t   synced_vlen;
    uint32_t   built_stamp;
    uint8_t    needs_post_create_refresh;
    uint32_t   count;
    uint32_t   cap;
    BBoxEntry *entries;
    CellMap    cells;
    CellBucket large;
    uint32_t   last_used;
} BBoxCache;

#define BBOX_CACHE_SLOTS 4
static BBoxCache g_bbox_cache[BBOX_CACHE_SLOTS];
static uint32_t  g_bbox_cache_lru = 0;

/* Static tile objects in Nuclear Throne (discovered dynamically by name).
 * NOTE: Floor has child FloorExplo (created when explosions destroy walls!),
 * which is also a 100% static tile included in Floor's recursive CObjectGM list. */
static inline int is_static_tile_obj(int32_t oid) {
    if ((uint32_t)oid >= MAX_OBJ_TYPES) return 0;
    if (!g_is_static_tile[oid]) {
        void *cobj = g_obj_by_id[oid] ? g_obj_by_id[oid] : gm_find_object_by_id(oid);
        if (cobj) {
            const char *nm = cobj_name(cobj);
            if (nm && (!strcmp(nm, "Floor") || !strcmp(nm, "FloorExplo") || !strcmp(nm, "Wall") ||
                       !strcmp(nm, "Top") || !strcmp(nm, "TopSmall") || !strcmp(nm, "InvisiWall"))) {
                g_is_static_tile[oid] = 1;
            }
        }
    }
    return g_is_static_tile[oid];
}

static void bbox_cache_reset_cells(BBoxCache *bc) {
    if (bc->cells.slots) {
        /* Clear hash table & reset bucket counts without freeing bucket arrays */
        memset(bc->cells.slots, 0, bc->cells.cap * sizeof(CellHashSlot));
        bc->cells.used = 0;
        for (uint32_t i = 1; i < bc->cells.nbuckets; i++) {
            bc->cells.buckets[i].count = 0;
        }
        bc->cells.nbuckets = 1;
    } else {
        cellmap_init(&bc->cells, 2048);
    }
    bc->large.count = 0;
}

static inline void bbox_cache_insert_entry(BBoxCache *bc, void *inst) {
    uint32_t fl = cinst_flags(inst);
    if (fl & 0x100003u) return;
    if (fl & 8u) gm_compute_bbox(inst, 1);

    if (bc->count >= bc->cap) {
        uint32_t nc = bc->cap ? bc->cap * 2 : 512;
        bc->entries = (BBoxEntry *)realloc(bc->entries, (size_t)nc * sizeof(BBoxEntry));
        bc->cap = nc;
    }

    float l, t, r, b;
    cinst_read_bbox(inst, &l, &t, &r, &b);
    uint32_t idx = bc->count++;
    bc->entries[idx].l    = l;
    bc->entries[idx].t    = t;
    bc->entries[idx].r    = r;
    bc->entries[idx].b    = b;
    bc->entries[idx].inst = inst;

    float x0 = (l < r) ? l : r;
    float x1 = (l > r) ? l : r;
    float y0 = (t < b) ? t : b;
    float y1 = (t > b) ? t : b;
    int32_t cx0 = bbox_coord_to_cell(x0);
    int32_t cy0 = bbox_coord_to_cell(y0);
    int32_t cx1 = bbox_coord_to_cell(x1);
    int32_t cy1 = bbox_coord_to_cell(y1);
    int64_t span = (int64_t)(cx1 - cx0 + 1) * (int64_t)(cy1 - cy0 + 1);
    if (span <= 0 || span > 16) {
        bucket_push(&bc->large, idx);
    } else {
        for (int32_t cy = cy0; cy <= cy1; cy++) {
            for (int32_t cx = cx0; cx <= cx1; cx++) {
                uint32_t bid = cellmap_get_or_create(&bc->cells, make_cell_key(0, cx, cy));
                bucket_push(&bc->cells.buckets[bid], idx);
            }
        }
    }
}

static BBoxCache *bbox_cache_get(int32_t oid) {
    uint32_t cur_ver     = g_obj_ver[oid];
    uint32_t cur_rem_ver = g_obj_rem_ver[oid];
    uint32_t cur_stamp   = ADDR_G_CURRENT_STAMP ? *(const uint32_t *)(uintptr_t)ADDR_G_CURRENT_STAMP : 0;

    int slot = -1;
    int lru_slot = 0;
    uint32_t min_lru = UINT32_MAX;
    for (int i = 0; i < BBOX_CACHE_SLOTS; i++) {
        if (g_bbox_cache[i].oid == oid && g_bbox_cache[i].cells.slots != NULL) {
            slot = i;
            break;
        }
        if (g_bbox_cache[i].cells.slots == NULL) {
            lru_slot = i;
            min_lru = 0;
        } else if (g_bbox_cache[i].last_used < min_lru) {
            min_lru = g_bbox_cache[i].last_used;
            lru_slot = i;
        }
    }
    if (slot >= 0) {
        BBoxCache *bc = &g_bbox_cache[slot];
        bc->last_used = ++g_bbox_cache_lru;
        if (bc->ver == cur_ver) {
            if (!bc->needs_post_create_refresh) return bc;
            if (bc->built_stamp == cur_stamp) {
                if (bc->count == 0 || (cinst_flags(bc->entries[bc->count - 1].inst) & 8u) == 0) {
                    return bc;
                }
            }
        } else if (bc->rem_ver == cur_rem_ver && !g_obj_vecs[oid].dirty &&
                   bc->synced_vlen <= g_obj_vecs[oid].len &&
                   (!bc->needs_post_create_refresh || bc->built_stamp == cur_stamp)) {
            /* Append-only O(delta) incremental sync (e.g. FloorExplo creating Floor tiles!) */
            ObjVec *v = &g_obj_vecs[oid];
            for (uint32_t i = bc->synced_vlen; i < v->len; i++) {
                void *inst = v->items[i];
                if (inst) bbox_cache_insert_entry(bc, inst);
            }
            bc->synced_vlen = v->len;
            bc->ver = cur_ver;
            bc->built_stamp = cur_stamp;
            bc->needs_post_create_refresh = 1;
            return bc;
        }
    } else {
        slot = lru_slot;
    }

    BBoxCache *bc = &g_bbox_cache[slot];
    int is_post_refresh = (bc->oid == oid && bc->ver == cur_ver && bc->built_stamp != cur_stamp && bc->cells.slots != NULL);
    bc->oid         = oid;
    bc->ver         = cur_ver;
    bc->rem_ver     = cur_rem_ver;
    bc->built_stamp = cur_stamp;
    bc->needs_post_create_refresh = is_post_refresh ? 0 : 1;
    bc->last_used   = ++g_bbox_cache_lru;
    bc->count       = 0;
    bc->synced_vlen = 0;
    bbox_cache_reset_cells(bc);

    void *cobj = g_obj_by_id[oid];
    if (!cobj) {
        cobj = gm_find_object_by_id(oid);
        if (!cobj) return bc;
        g_obj_by_id[oid] = cobj;
    }

    ObjVec *v = &g_obj_vecs[oid];
    if (v->dirty || (v->len == 0 && *cobj_rec_count(cobj) > 0)) {
        objvec_rebuild(cobj, (uint32_t)oid);
        bc->rem_ver = g_obj_rem_ver[oid];
    }

    uint32_t vlen = v->len;
    if (vlen > bc->cap) {
        uint32_t nc = vlen + 256;
        bc->entries = (BBoxEntry *)realloc(bc->entries, (size_t)nc * sizeof(BBoxEntry));
        bc->cap = nc;
    }

    for (uint32_t i = 0; i < vlen; i++) {
        void *inst = v->items[i];
        if (inst) bbox_cache_insert_entry(bc, inst);
    }
    bc->synced_vlen = vlen;
    return bc;
}

static inline float bbox_dist_sq(float sl, float st, float sr, float sb,
                                 float il, float it, float ir, float ib) {
    float dx = 0.0f;
    if (sr < il)      dx = il - sr;
    else if (ir < sl) dx = sl - ir;
    float dy = 0.0f;
    if (sb < it)      dy = it - sb;
    else if (ib < st) dy = st - ib;
    return dx * dx + dy * dy;
}

/* ---- Fix H: F_DistanceToObject (0x215ab60) ---- */
static void hook_distance_to_object(RValue *res, void *self, void *other, int argc, RValue *args) {
    (void)argc;
    int32_t obj_arg = gm_yyget_int32(args, 0);

    /* Delegate rare `all` (-3) or when pending instance lists are non-empty */
    int32_t p1 = *(const int32_t *)(uintptr_t)ADDR_G_PENDING1_CNT;
    int32_t p2 = *(const int32_t *)(uintptr_t)ADDR_G_PENDING2_CNT;
    if (obj_arg == -3 || p1 > 0 || p2 > 0) {
        orig_distance_to_object(res, self, other, argc, args);
        return;
    }

    res->kind = 0;
    res->val  = 1000000.0;
    if (!self) return;

    if (obj_arg == -1) return; /* self == self always skipped -> 1000000.0 */

    /* Single-instance query: other (-2) or specific instance ID (>= 100000) */
    if (obj_arg == -2 || obj_arg > 99999) {
        void *inst = (obj_arg == -2) ? other : gm_find_instance_by_id(obj_arg);
        if (!inst || inst == self || (cinst_flags(inst) & 0x100003u)) return;
        if (cinst_flags(self) & 8u) gm_compute_bbox(self, 1);
        if (cinst_flags(inst) & 8u) gm_compute_bbox(inst, 1);
        float sl, st, sr, sb, il, it, ir, ib;
        cinst_read_bbox(self, &sl, &st, &sr, &sb);
        cinst_read_bbox(inst, &il, &it, &ir, &ib);
        float d = sqrtf(bbox_dist_sq(sl, st, sr, sb, il, it, ir, ib));
        if ((double)d < 1000000.0) res->val = (double)d;
        return;
    }

    if (obj_arg < 0 || obj_arg >= MAX_OBJ_TYPES) {
        orig_distance_to_object(res, self, other, argc, args);
        return;
    }

    if (cinst_flags(self) & 8u) gm_compute_bbox(self, 1);
    float sl, st, sr, sb;
    cinst_read_bbox(self, &sl, &st, &sr, &sb);
    float best_sq = 1e12f; /* 1,000,000^2 */

    if (is_static_tile_obj(obj_arg)) {
        BBoxCache *bc = bbox_cache_get(obj_arg);
        if (!bc || bc->count == 0) goto done_dist;

        /* 1. Check any oversized entries first */
        for (uint32_t i = 0; i < bc->large.count; i++) {
            const BBoxEntry *e = &bc->entries[bc->large.items[i]];
            if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
            float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
            if (d2 < best_sq) {
                best_sq = d2;
                if (d2 == 0.0f) { res->val = 0.0; goto verify_dist; }
            }
        }

        /* 2. Expanding Chebyshev ring search on 64x64 cell grid (O(1) on overlap!) */
        int32_t cx0 = bbox_coord_to_cell(sl < sr ? sl : sr);
        int32_t cx1 = bbox_coord_to_cell(sl > sr ? sl : sr);
        int32_t cy0 = bbox_coord_to_cell(st < sb ? st : sb);
        int32_t cy1 = bbox_coord_to_cell(st > sb ? st : sb);

        /* Ring 0: cells directly overlapped by self's bbox */
        for (int32_t cy = cy0; cy <= cy1; cy++) {
            for (int32_t cx = cx0; cx <= cx1; cx++) {
                uint32_t bid = cellmap_get(&bc->cells, make_cell_key(0, cx, cy));
                if (!bid) continue;
                const CellBucket *cb = &bc->cells.buckets[bid];
                for (uint32_t i = 0; i < cb->count; i++) {
                    const BBoxEntry *e = &bc->entries[cb->items[i]];
                    if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
                    float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
                    if (d2 < best_sq) {
                        best_sq = d2;
                        if (d2 == 0.0f) { res->val = 0.0; goto verify_dist; }
                    }
                }
            }
        }

        /* Rings r = 1..5 (up to 320px radius): exact lower bound = (r * 64)^2 */
        for (int32_t r = 1; r <= 5; r++) {
            int32_t xlo = cx0 - r, xhi = cx1 + r;
            int32_t ylo = cy0 - r, yhi = cy1 + r;
            /* Top and bottom edges of ring r */
            for (int32_t cx = xlo; cx <= xhi; cx++) {
                uint32_t bid = cellmap_get(&bc->cells, make_cell_key(0, cx, ylo));
                if (bid) {
                    const CellBucket *cb = &bc->cells.buckets[bid];
                    for (uint32_t i = 0; i < cb->count; i++) {
                        const BBoxEntry *e = &bc->entries[cb->items[i]];
                        if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
                        float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
                        if (d2 < best_sq) best_sq = d2;
                    }
                }
                bid = cellmap_get(&bc->cells, make_cell_key(0, cx, yhi));
                if (bid) {
                    const CellBucket *cb = &bc->cells.buckets[bid];
                    for (uint32_t i = 0; i < cb->count; i++) {
                        const BBoxEntry *e = &bc->entries[cb->items[i]];
                        if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
                        float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
                        if (d2 < best_sq) best_sq = d2;
                    }
                }
            }
            /* Left and right edges of ring r (excluding corners) */
            for (int32_t cy = ylo + 1; cy < yhi; cy++) {
                uint32_t bid = cellmap_get(&bc->cells, make_cell_key(0, xlo, cy));
                if (bid) {
                    const CellBucket *cb = &bc->cells.buckets[bid];
                    for (uint32_t i = 0; i < cb->count; i++) {
                        const BBoxEntry *e = &bc->entries[cb->items[i]];
                        if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
                        float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
                        if (d2 < best_sq) best_sq = d2;
                    }
                }
                bid = cellmap_get(&bc->cells, make_cell_key(0, xhi, cy));
                if (bid) {
                    const CellBucket *cb = &bc->cells.buckets[bid];
                    for (uint32_t i = 0; i < cb->count; i++) {
                        const BBoxEntry *e = &bc->entries[cb->items[i]];
                        if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
                        float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
                        if (d2 < best_sq) best_sq = d2;
                    }
                }
            }
            float lb = (float)(r * 64);
            if (best_sq <= lb * lb) {
                res->val = (double)sqrtf(best_sq);
                goto verify_dist;
            }
        }

        /* 3. Fallback (>320px away from nearest tile): fast contiguous float4 scan (no sqrt inside loop!) */
        const BBoxEntry *ents = bc->entries;
        uint32_t cnt = bc->count;
        for (uint32_t i = 0; i < cnt; i++) {
            const BBoxEntry *e = &ents[i];
            if (e->inst == self || (cinst_flags(e->inst) & 0x100003u)) continue;
            float d2 = bbox_dist_sq(sl, st, sr, sb, e->l, e->t, e->r, e->b);
            if (d2 < best_sq) best_sq = d2;
        }
        if (best_sq < 1e12f) res->val = (double)sqrtf(best_sq);
        goto verify_dist;
    }

    /* Non-static object: fast contiguous ObjVec scan with single sqrtf at end */
    {
        void *cobj = g_obj_by_id[obj_arg];
        if (!cobj) {
            cobj = gm_find_object_by_id(obj_arg);
            if (!cobj) goto done_dist;
            g_obj_by_id[obj_arg] = cobj;
        }
        ObjVec *v = &g_obj_vecs[obj_arg];
        if (v->dirty || (v->len == 0 && *cobj_rec_count(cobj) > 0)) {
            objvec_rebuild(cobj, (uint32_t)obj_arg);
        }
        for (uint32_t i = 0; i < v->len; i++) {
            void *inst = v->items[i];
            if (!inst || inst == self) continue;
            uint32_t fl = cinst_flags(inst);
            if (fl & 0x100003u) continue;
            if (fl & 8u) gm_compute_bbox(inst, 1);
            float il, it, ir, ib;
            cinst_read_bbox(inst, &il, &it, &ir, &ib);
            float d2 = bbox_dist_sq(sl, st, sr, sb, il, it, ir, ib);
            if (d2 < best_sq) {
                best_sq = d2;
                if (d2 == 0.0f) { res->val = 0.0; goto verify_dist; }
            }
        }
        if (best_sq < 1e12f) res->val = (double)sqrtf(best_sq);
    }

verify_dist:
    if (g_verify_instnum) {
        static int d_mismatch = 0;
        RValue orig_res;
        orig_res.val = 0; orig_res.flags = 0; orig_res.kind = 0;
        orig_distance_to_object(&orig_res, self, other, argc, args);
        if (fabs(res->val - orig_res.val) > 1e-2 && d_mismatch < 20) {
            nt_log(NT_LOG_TAG " VERIFY MISMATCH distance_to_object(oid=%d): fast=%.4f orig=%.4f\n",
                   obj_arg, res->val, orig_res.val);
            d_mismatch++;
        }
    }
done_dist:
    return;
}

static inline FastGrid *spatial_grid(void) {
#ifdef _WIN32
    return rt_find_grid(gm_get_rtree(0));
#else
    FakeRTree *rt = gm_get_rtree(0);
    return rt ? rt->grid : NULL;
#endif
}

#include "nt_spatial.h"

/* ============================================================================
 * PART 2.85 (Tier-5 Fix K): Word-at-a-Time CSprite::PreciseCollision
 *
 * GameMaker's 1:1 unrotated CSprite::PreciseCollision loops column-major
 * pixel-by-pixel, recomputing floating-point stride & bounds checks on EVERY
 * pixel (~45 cycles/pixel). Under heavy explosion overlap (Sniper deaths,
 * Explosion/SmallExplosion/GreenExplosion/MeatExplosion/PopoExplosion storms),
 * that loop consumes 70%+ of total CPU time.
 *
 * This hook clamps the overlap rectangle to both masks' bounds ONCE, then
 * intersects 56 pixels per iteration in row-major order using 64-bit MSB
 * bit-vector operations (bswap64 + shift + AND) — 100% bit-exact with the
 * original function (verifiable via NT_FASTCOL_VERIFY=1).
 * ============================================================================ */
typedef uint8_t (*PreciseCollisionFn)(
    void *sprA, int32_t imgA, const float *bboxA,
    float xA, float yA, float xscaleA, float yscaleA, float angleA,
    void *sprB, int32_t imgB, const float *bboxB,
    float xB, float yB, float xscaleB, float yscaleB, float angleB);

static PreciseCollisionFn orig_precise_collision = NULL;

typedef struct {
    const uint8_t *data;
    uint32_t       stride;
    int32_t        w, h;
    int32_t        ibl, ibt, ibr, ibb;
    int32_t        xorig, yorig;
    size_t         total_bytes;
} SpriteMaskInfo;

static inline int extract_sprite_mask(const void *spr_v, int32_t img, SpriteMaskInfo *out) {
    const uint8_t *spr = (const uint8_t *)spr_v;
    float bl = *(const float *)(spr + 0x90);
    float bt = *(const float *)(spr + 0x94);
    float br = *(const float *)(spr + 0x98);
    float bb = *(const float *)(spr + 0x9c);
    int32_t ibl = (int32_t)bl;
    int32_t ibt = (int32_t)bt;
    int32_t ibr = (int32_t)br;
    int32_t ibb = (int32_t)bb;
    /* Guard: require integer-valued sprite bbox bounds (true for all normal GM sprites) */
    if (__builtin_expect(bl != (float)ibl || bt != (float)ibt || br != (float)ibr || bb != (float)ibb, 0)) {
        return 0;
    }
    int32_t w = (int32_t)(br - bl + 1.0f);
    int32_t h = (int32_t)(bb - bt + 1.0f);
    uint32_t stride = (uint32_t)(w + 7) >> 3;

    const uint8_t *data = NULL;
    void *mask_arr = *(void *const *)(spr + 0x10);
    uint8_t sep = *(const uint8_t *)(spr + 0xdc);
    if (mask_arr) {
        int32_t idx = 0;
        if (sep) {
            int32_t n = *(const int32_t *)(spr + 0x08);
            if (n <= 0) return 0;
            if (__builtin_expect((uint32_t)img < (uint32_t)n, 1)) idx = img;
            else { idx = img % n; if (idx < 0) idx += n; }
        }
        data = *(const uint8_t *const *)((const uint8_t *)mask_arr + (size_t)idx * 16 + 8);
    } else {
        const uint8_t *base = *(const uint8_t *const *)(spr + 0x48);
        if (base) {
            if (sep) {
                int32_t mc = *(const int32_t *)(spr + 0xc0);
                if (mc <= 0) return 0;
                int32_t idx;
                if (__builtin_expect((uint32_t)img < (uint32_t)mc, 1)) idx = img;
                else { idx = img % mc; if (idx < 0) idx += mc; }
                data = base + (size_t)idx * (size_t)stride * (size_t)h;
            } else {
                data = base;
            }
        }
    }

    if (data && (w <= 0 || h <= 0 || stride == 0)) return 0;

    out->data        = data;
    out->stride      = stride;
    out->w           = w;
    out->h           = h;
    out->ibl         = ibl;
    out->ibt         = ibt;
    out->ibr         = ibr;
    out->ibb         = ibb;
    out->xorig       = *(const int32_t *)(spr + 0xac);
    out->yorig       = *(const int32_t *)(spr + 0xb0);
    out->total_bytes = data ? ((size_t)stride * (size_t)h) : 0;
    return 1;
}

/* Per-mask tight non-empty content bounds cache (exact: every bit outside
 * [min_x..max_x] x [min_y..max_y] is proven 0; is_empty=1 iff zero 1-bits). */
#define MASK_META_CAP  2048
#define MASK_META_MASK (MASK_META_CAP - 1)
typedef struct {
    const uint8_t *data;
    uint32_t       stride;
    int32_t        w, h;
    int32_t        min_x, min_y, max_x, max_y;
    uint8_t        is_empty;
    uint8_t        is_full; /* 1 iff every pixel in [0..w-1]x[0..h-1] is 1 */
} MaskMeta;

static MaskMeta g_mask_meta[MASK_META_CAP];

static inline const MaskMeta *get_mask_meta(const uint8_t *data, uint32_t stride, int32_t w, int32_t h) {
    uint64_t hk = (uintptr_t)data ^ ((uint64_t)stride << 48) ^ ((uint64_t)(uint32_t)h << 32);
    MaskMeta *mm = &g_mask_meta[(uint32_t)mix64(hk) & MASK_META_MASK];
    if (__builtin_expect(mm->data == data && mm->stride == stride && mm->w == w && mm->h == h, 1)) {
        return mm;
    }
    int32_t min_x = w, max_x = -1, min_y = h, max_y = -1;
    uint64_t total_set = 0;
    for (int32_t y = 0; y < h; y++) {
        const uint8_t *row = data + (size_t)y * stride;
        int row_any = 0;
        for (uint32_t b = 0; b < stride; b++) {
            uint8_t v = row[b];
            if (b + 1 == stride) {
                int rem = w & 7;
                if (rem != 0) v &= (uint8_t)(0xFFu << (8 - rem));
            }
            if (!v) continue;
            row_any = 1;
            total_set += (uint64_t)__builtin_popcount((unsigned)v);
            int32_t bx0 = (int32_t)(b * 8u) + (__builtin_clz((unsigned)v) - 24);
            int32_t bx1 = (int32_t)(b * 8u) + (7 - __builtin_ctz((unsigned)v));
            if (bx0 < min_x) min_x = bx0;
            if (bx1 > max_x) max_x = bx1;
        }
        if (row_any) {
            if (y < min_y) min_y = y;
            max_y = y;
        }
    }
    mm->data     = data;
    mm->stride   = stride;
    mm->w        = w;
    mm->h        = h;
    mm->is_empty = (max_x < 0) ? 1 : 0;
    mm->is_full  = (!mm->is_empty && total_set == (uint64_t)w * (uint64_t)h) ? 1 : 0;
    mm->min_x    = min_x;
    mm->min_y    = min_y;
    mm->max_x    = max_x;
    mm->max_y    = max_y;
    return mm;
}

static inline uint64_t load_msb56(const uint8_t *base, size_t off, size_t total, uint32_t bit_shift) {
    if (__builtin_expect(off + 8 <= total, 1)) {
        uint64_t v;
        memcpy(&v, base + off, 8);
        return __builtin_bswap64(v) << bit_shift;
    }
    uint64_t v = 0;
    size_t rem = (off < total) ? (total - off) : 0;
    if (rem > 8) rem = 8;
    for (size_t i = 0; i < rem; i++) {
        v |= (uint64_t)base[off + i] << (56 - i * 8);
    }
    return v << bit_shift;
}

static uint8_t hook_precise_collision(
    void *sprA, int32_t imgA, const float *bboxA,
    float xA, float yA, float xscaleA, float yscaleA, float angleA,
    void *sprB, int32_t imgB, const float *bboxB,
    float xB, float yB, float xscaleB, float yscaleB, float angleB)
{
    if (__builtin_expect(!sprA || !sprB, 0)) return 0;
    if (*(const int32_t *)((const uint8_t *)sprA + 0xa0) <= 0) return 0;
    if (*(const int32_t *)((const uint8_t *)sprB + 0xa0) <= 0) return 0;
    if (xscaleA == 0.0f || yscaleA == 0.0f || xscaleB == 0.0f || yscaleB == 0.0f) return 0;

    double eps = ADDR_G_EPSILON ? *(const double *)(uintptr_t)ADDR_G_EPSILON : 1e-5;
    float sc_hi = (float)(1.0 + eps);
    float sc_lo = (float)(1.0 - eps);
    int is_scaled = (xscaleA > sc_hi || xscaleA < sc_lo || yscaleA > sc_hi || yscaleA < sc_lo ||
                     xscaleB > sc_hi || xscaleB < sc_lo || yscaleB > sc_hi || yscaleB < sc_lo);
    int is_rot    = ((double)angleA > eps || (double)angleA < -eps ||
                     (double)angleB > eps || (double)angleB < -eps);
    if (__builtin_expect(is_scaled || is_rot, 0)) {
        return orig_precise_collision(sprA, imgA, bboxA, xA, yA, xscaleA, yscaleA, angleA,
                                      sprB, imgB, bboxB, xB, yB, xscaleB, yscaleB, angleB);
    }

    float fl = (bboxA[0] > bboxB[0]) ? bboxA[0] : bboxB[0];
    float ft = (bboxA[1] > bboxB[1]) ? bboxA[1] : bboxB[1];
    float fr = (bboxA[2] < bboxB[2]) ? bboxA[2] : bboxB[2];
    float fb = (bboxA[3] < bboxB[3]) ? bboxA[3] : bboxB[3];
    int32_t wx0 = (int32_t)fl;
    int32_t wx1 = (int32_t)fr;
    int32_t wy0 = (int32_t)ft;
    int32_t wy1 = (int32_t)fb;
    if (wx0 > wx1 || wy0 > wy1) return 0;

    SpriteMaskInfo mA, mB;
    if (__builtin_expect(!extract_sprite_mask(sprA, imgA, &mA) || !extract_sprite_mask(sprB, imgB, &mB), 0)) {
        return orig_precise_collision(sprA, imgA, bboxA, xA, yA, xscaleA, yscaleA, angleA,
                                      sprB, imgB, bboxB, xB, yB, xscaleB, yscaleB, angleB);
    }

    int32_t rxA = (int32_t)lrint((double)xA);
    int32_t ryA = (int32_t)lrint((double)yA);
    int32_t rxB = (int32_t)lrint((double)xB);
    int32_t ryB = (int32_t)lrint((double)yB);

    uint8_t hit = 0;
    /* The second direct-mapped lookup can evict A. Consume A before looking up B. */
    int a_solid = !mA.data, b_solid = !mB.data;
    if (mA.data) {
        const MaskMeta *mmA = get_mask_meta(mA.data, mA.stride, mA.w, mA.h);
        a_solid = mmA->is_full;
        if (mmA->is_empty) { hit = 0; goto precise_done; }
        int32_t lo = rxA - mA.xorig + mA.ibl + mmA->min_x;
        int32_t hi = rxA - mA.xorig + mA.ibl + mmA->max_x;
        if (lo > wx0) wx0 = lo;
        if (hi < wx1) wx1 = hi;
        lo = ryA - mA.yorig + mA.ibt + mmA->min_y;
        hi = ryA - mA.yorig + mA.ibt + mmA->max_y;
        if (lo > wy0) wy0 = lo;
        if (hi < wy1) wy1 = hi;
    }
    if (mB.data) {
        const MaskMeta *mmB = get_mask_meta(mB.data, mB.stride, mB.w, mB.h);
        b_solid = mmB->is_full;
        if (mmB->is_empty) { hit = 0; goto precise_done; }
        int32_t lo = rxB - mB.xorig + mB.ibl + mmB->min_x;
        int32_t hi = rxB - mB.xorig + mB.ibl + mmB->max_x;
        if (lo > wx0) wx0 = lo;
        if (hi < wx1) wx1 = hi;
        lo = ryB - mB.yorig + mB.ibt + mmB->min_y;
        hi = ryB - mB.yorig + mB.ibt + mmB->max_y;
        if (lo > wy0) wy0 = lo;
        if (hi < wy1) wy1 = hi;
    }

    if (wx0 <= wx1 && wy0 <= wy1) {
        if (a_solid && b_solid) {
            hit = 1;
        } else {
            int32_t ow = wx1 - wx0 + 1;
            int32_t oh = wy1 - wy0 + 1;
            if (!a_solid && !b_solid) {
                uint32_t ax0 = (uint32_t)(wx0 - rxA + mA.xorig - mA.ibl);
                uint32_t ay0 = (uint32_t)(wy0 - ryA + mA.yorig - mA.ibt);
                uint32_t bx0 = (uint32_t)(wx0 - rxB + mB.xorig - mB.ibl);
                uint32_t by0 = (uint32_t)(wy0 - ryB + mB.yorig - mB.ibt);
                uint32_t sA  = mA.stride;
                uint32_t sB  = mB.stride;
                size_t   tA  = mA.total_bytes;
                size_t   tB  = mB.total_bytes;

                if (__builtin_expect(ow <= 56, 1)) {
                    uint64_t cmask  = (~0ULL) << (64 - ow);
                    uint32_t shA    = ax0 & 7u;
                    uint32_t shB    = bx0 & 7u;
                    size_t   offA   = (size_t)ay0 * sA + (ax0 >> 3);
                    size_t   offB   = (size_t)by0 * sB + (bx0 >> 3);
                    /* Check middle row first — circular sprites (explosions!) hit on row 1! */
                    if (oh > 2) {
                        int32_t mid = oh >> 1;
                        uint64_t wA = load_msb56(mA.data, offA + (size_t)mid * sA, tA, shA);
                        uint64_t wB = load_msb56(mB.data, offB + (size_t)mid * sB, tB, shB);
                        if ((wA & wB & cmask) != 0) { hit = 1; goto precise_done; }
                    }
                    /* Hoist buffer-end check outside loop for branchless 3-cycle-per-row scan */
                    if (__builtin_expect(offA + (size_t)(oh - 1) * sA + 8 <= tA &&
                                         offB + (size_t)(oh - 1) * sB + 8 <= tB, 1)) {
                        const uint8_t *pA = mA.data + offA;
                        const uint8_t *pB = mB.data + offB;
                        for (int32_t dy = 0; dy < oh; dy++) {
                            uint64_t vA, vB;
                            memcpy(&vA, pA, 8);
                            memcpy(&vB, pB, 8);
                            if (((__builtin_bswap64(vA) << shA) & (__builtin_bswap64(vB) << shB) & cmask) != 0) {
                                hit = 1;
                                break;
                            }
                            pA += sA;
                            pB += sB;
                        }
                    } else {
                        for (int32_t dy = 0; dy < oh; dy++) {
                            uint64_t wA = load_msb56(mA.data, offA, tA, shA);
                            uint64_t wB = load_msb56(mB.data, offB, tB, shB);
                            if ((wA & wB & cmask) != 0) { hit = 1; break; }
                            offA += sA;
                            offB += sB;
                        }
                    }
                } else {
                    for (int32_t dy = 0; dy < oh && !hit; dy++) {
                        size_t rA = (size_t)(ay0 + (uint32_t)dy) * sA;
                        size_t rB = (size_t)(by0 + (uint32_t)dy) * sB;
                        for (int32_t bit = 0; bit < ow; bit += 56) {
                            int32_t chunk = ow - bit;
                            if (chunk > 56) chunk = 56;
                            uint64_t cmask = (~0ULL) << (64 - chunk);
                            uint32_t curA  = ax0 + (uint32_t)bit;
                            uint32_t curB  = bx0 + (uint32_t)bit;
                            uint64_t wA    = load_msb56(mA.data, rA + (curA >> 3), tA, curA & 7u);
                            uint64_t wB    = load_msb56(mB.data, rB + (curB >> 3), tB, curB & 7u);
                            if ((wA & wB & cmask) != 0) { hit = 1; break; }
                        }
                    }
                }
            } else {
                const SpriteMaskInfo *m = !a_solid ? &mA : &mB;
                int32_t rx = !a_solid ? rxA : rxB;
                int32_t ry = !a_solid ? ryA : ryB;
                uint32_t mx0 = (uint32_t)(wx0 - rx + m->xorig - m->ibl);
                uint32_t my0 = (uint32_t)(wy0 - ry + m->yorig - m->ibt);
                uint32_t sM  = m->stride;
                size_t   tM  = m->total_bytes;
                if (__builtin_expect(ow <= 56, 1)) {
                    uint64_t cmask = (~0ULL) << (64 - ow);
                    uint32_t shM   = mx0 & 7u;
                    size_t   offM  = (size_t)my0 * sM + (mx0 >> 3);
                    if (oh > 2) {
                        int32_t mid = oh >> 1;
                        if ((load_msb56(m->data, offM + (size_t)mid * sM, tM, shM) & cmask) != 0) {
                            hit = 1;
                            goto precise_done;
                        }
                    }
                    if (__builtin_expect(offM + (size_t)(oh - 1) * sM + 8 <= tM, 1)) {
                        const uint8_t *pM = m->data + offM;
                        for (int32_t dy = 0; dy < oh; dy++) {
                            uint64_t vM;
                            memcpy(&vM, pM, 8);
                            if (((__builtin_bswap64(vM) << shM) & cmask) != 0) { hit = 1; break; }
                            pM += sM;
                        }
                    } else {
                        for (int32_t dy = 0; dy < oh; dy++) {
                            if ((load_msb56(m->data, offM, tM, shM) & cmask) != 0) { hit = 1; break; }
                            offM += sM;
                        }
                    }
                } else {
                    for (int32_t dy = 0; dy < oh && !hit; dy++) {
                        size_t rM = (size_t)(my0 + (uint32_t)dy) * sM;
                        for (int32_t bit = 0; bit < ow; bit += 56) {
                            int32_t chunk = ow - bit;
                            if (chunk > 56) chunk = 56;
                            uint64_t cmask = (~0ULL) << (64 - chunk);
                            uint32_t curM  = mx0 + (uint32_t)bit;
                            uint64_t wM    = load_msb56(m->data, rM + (curM >> 3), tM, curM & 7u);
                            if ((wM & cmask) != 0) { hit = 1; break; }
                        }
                    }
                }
            }
        }
    }
precise_done:

    if (__builtin_expect(g_verify_instnum, 0)) {
        static int p_mismatch = 0;
        uint8_t orig_hit = orig_precise_collision(sprA, imgA, bboxA, xA, yA, xscaleA, yscaleA, angleA,
                                                  sprB, imgB, bboxB, xB, yB, xscaleB, yscaleB, angleB);
        if (hit != orig_hit && p_mismatch < 20) {
            nt_log(NT_LOG_TAG " VERIFY MISMATCH PreciseCollision: fast=%u orig=%u (ow=%d oh=%d mA=%p mB=%p)\n",
                   hit, orig_hit, wx1 - wx0 + 1, wy1 - wy0 + 1, (const void *)mA.data, (const void *)mB.data);
            p_mismatch++;
        }
    }
    return hit;
}

/* ============================================================================
 * PART 3: Safe x86-64 Inline Detour, Trampoline Installer & Unified Init
 * ============================================================================ */
static uint8_t *g_tramp_page = NULL;
static size_t   g_tramp_used = 0;

static void *make_trampoline(uintptr_t target_va, size_t copy_len) {
    if (!g_tramp_page) {
#ifdef _WIN32
        g_tramp_page = (uint8_t *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        if (!g_tramp_page) return NULL;
#else
        g_tramp_page = (uint8_t *)mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
                                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (g_tramp_page == MAP_FAILED) {
            g_tramp_page = NULL;
            return NULL;
        }
#endif
    }
    /* Align stub to 16 bytes */
    g_tramp_used = (g_tramp_used + 15u) & ~15u;
    if (g_tramp_used + copy_len + 16 > 4096) return NULL;
    uint8_t *stub = g_tramp_page + g_tramp_used;
    memcpy(stub, (const void *)target_va, copy_len);
    uint64_t ret_va = (uint64_t)(target_va + copy_len);
    /* Zero-register-clobber indirect jump: jmp qword ptr [rip + 0]; dq ret_va (14 bytes) */
    stub[copy_len + 0] = 0xff;
    stub[copy_len + 1] = 0x25;
    stub[copy_len + 2] = 0x00;
    stub[copy_len + 3] = 0x00;
    stub[copy_len + 4] = 0x00;
    stub[copy_len + 5] = 0x00;
    memcpy(stub + copy_len + 6, &ret_va, 8);
    g_tramp_used += copy_len + 14;
#ifdef _WIN32
    FlushInstructionCache(GetCurrentProcess(), stub, copy_len + 14);
#else
    __builtin___clear_cache((char *)stub, (char *)(stub + copy_len + 14));
#endif
    return (void *)stub;
}

static void *make_trampoline_auto(uintptr_t target_va) {
    if (!target_va) return NULL;
    size_t steal = 0;
    while (steal < 12 && steal < 28) {
        X64Insn ins;
        int l = ntr_decode_x64(target_va + steal, &ins);
        if (l <= 0 || ins.has_rip || ins.is_call || ins.is_jmp || ins.is_ret) return NULL;
        steal += (size_t)l;
    }
    if (steal < 12 || steal > 32) return NULL;
    return make_trampoline(target_va, steal);
}

#ifdef _WIN32
/* YYFree on MSVC x64 starts with `test %rcx, %rcx; je ret` (48 85 c9 0f 84 <rel32> or
 * 48 85 c9 74 <rel8>). Since hook_yyfree already returns on !ptr, we skip that null guard
 * and build the trampoline from the instructions immediately following it. */
static void *make_trampoline_yyfree(uintptr_t yyfree_va) {
    if (!yyfree_va) return NULL;
    const uint8_t *p = (const uint8_t *)yyfree_va;
    size_t skip = 0;
    if (p[0] == 0x48 && p[1] == 0x85 && p[2] == 0xc9) {
        if (p[3] == 0x0f && p[4] == 0x84) skip = 9;
        else if (p[3] == 0x74)            skip = 5;
    }
    if (skip == 0) return make_trampoline_auto(yyfree_va);
    size_t copy_len = 0;
    while (skip + copy_len < 12 && copy_len < 24) {
        X64Insn ins;
        int l = ntr_decode_x64(yyfree_va + skip + copy_len, &ins);
        if (l <= 0 || ins.has_rip || ins.is_call || ins.is_jmp || ins.is_ret) return NULL;
        copy_len += (size_t)l;
    }
    if (skip + copy_len < 12 || copy_len == 0 || copy_len > 28) return NULL;
    return make_trampoline(yyfree_va + skip, copy_len);
}
#endif

static int patch_jump(uintptr_t target_va, void *hook_fn) {
#ifdef _WIN32
    DWORD old_prot = 0;
    if (!VirtualProtect((LPVOID)target_va, 16, PAGE_EXECUTE_READWRITE, &old_prot)) {
        return -1;
    }
#else
    long page_sz = sysconf(_SC_PAGESIZE);
    uintptr_t page_start = target_va & ~(uintptr_t)(page_sz - 1);
    size_t len = ((target_va + 16) > (page_start + (uintptr_t)page_sz)) ? (size_t)(page_sz * 2) : (size_t)page_sz;
    if (mprotect((void *)page_start, len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        perror("[nt_fastcol] mprotect RWX failed");
        return -1;
    }
#endif

    uint8_t *p = (uint8_t *)target_va;
    uint64_t dst = (uint64_t)(uintptr_t)hook_fn;
    /* movabs $dst, %rax; jmp *%rax  (12 bytes) */
    p[0] = 0x48;
    p[1] = 0xb8;
    memcpy(p + 2, &dst, 8);
    p[10] = 0xff;
    p[11] = 0xe0;

#ifdef _WIN32
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)target_va, 12);
    VirtualProtect((LPVOID)target_va, 16, old_prot, &old_prot);
#else
    __builtin___clear_cache((char *)p, (char *)(p + 12));
    mprotect((void *)page_start, len, PROT_READ | PROT_EXEC);
#endif
    return 0;
}

static inline uint32_t read_u32_unaligned(uintptr_t addr) {
    uint32_t v;
    memcpy(&v, (const void *)addr, sizeof(v));
    return v;
}

static inline void write_u32_unaligned(uintptr_t addr, uint32_t v) {
    memcpy((void *)addr, &v, sizeof(v));
}

static int patch_insthash_size(void) {
#ifdef _WIN32
    if (!ADDR_INSTHASH_INIT_ALLOC_IMM || !ADDR_INSTHASH_INIT_MEM_IMM ||
        !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK) {
        return 0;
    }
    /* Only resize BEFORE CRT static ctors allocate g_InstanceHash! */
    if (*(void **)(uintptr_t)ADDR_G_INSTHASH_BUCKETS != NULL) return 0;
    uint32_t cur_mask  = read_u32_unaligned(ADDR_G_INSTHASH_MASK);
    uint32_t cur_alloc = read_u32_unaligned(ADDR_INSTHASH_INIT_ALLOC_IMM);
    uint32_t cur_mem   = read_u32_unaligned(ADDR_INSTHASH_INIT_MEM_IMM);
    if (cur_mask != 0x1ffu || cur_alloc != 0x2000u || cur_mem != 0x2000u) {
        return 0;
    }
    uintptr_t lo = (ADDR_INSTHASH_INIT_ALLOC_IMM < ADDR_INSTHASH_INIT_MEM_IMM)
                 ? ADDR_INSTHASH_INIT_ALLOC_IMM : ADDR_INSTHASH_INIT_MEM_IMM;
    uintptr_t hi = (ADDR_INSTHASH_INIT_ALLOC_IMM > ADDR_INSTHASH_INIT_MEM_IMM)
                 ? (ADDR_INSTHASH_INIT_ALLOC_IMM + 4) : (ADDR_INSTHASH_INIT_MEM_IMM + 4);
    DWORD old_prot = 0;
    if (!VirtualProtect((LPVOID)lo, (SIZE_T)(hi - lo), PAGE_EXECUTE_READWRITE, &old_prot)) {
        return 0;
    }
    write_u32_unaligned(ADDR_G_INSTHASH_MASK,         0x0001ffffu);
    write_u32_unaligned(ADDR_INSTHASH_INIT_ALLOC_IMM, 0x00200000u);
    write_u32_unaligned(ADDR_INSTHASH_INIT_MEM_IMM,   0x00200000u);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)lo, (SIZE_T)(hi - lo));
    VirtualProtect((LPVOID)lo, (SIZE_T)(hi - lo), old_prot, &old_prot);
    return 1;
#else
    if (!ADDR_INSTHASH_INIT_MASK_IMM || !ADDR_INSTHASH_INIT_ALLOC_IMM || !ADDR_INSTHASH_INIT_MEM_IMM) {
        return 0;
    }
    uint32_t cur_mask  = read_u32_unaligned(ADDR_INSTHASH_INIT_MASK_IMM);
    uint32_t cur_alloc = read_u32_unaligned(ADDR_INSTHASH_INIT_ALLOC_IMM);
    uint32_t cur_mem   = read_u32_unaligned(ADDR_INSTHASH_INIT_MEM_IMM);
    if (cur_mask != 0x1ffu || cur_alloc != 0x2000u || cur_mem != 0x2000u) {
        nt_log(NT_LOG_TAG " g_InstanceHash ctor mismatch (0x%x/0x%x/0x%x), skipping resize\n",
               cur_mask, cur_alloc, cur_mem);
        return 0;
    }
    long page_sz = sysconf(_SC_PAGESIZE);
    uintptr_t lo = ADDR_INSTHASH_INIT_MASK_IMM;
    uintptr_t hi = ADDR_INSTHASH_INIT_MEM_IMM + 4;
    if (ADDR_INSTHASH_INIT_ALLOC_IMM < lo) lo = ADDR_INSTHASH_INIT_ALLOC_IMM;
    if (ADDR_INSTHASH_INIT_ALLOC_IMM + 4 > hi) hi = ADDR_INSTHASH_INIT_ALLOC_IMM + 4;
    uintptr_t page_start = lo & ~(uintptr_t)(page_sz - 1);
    size_t mlen = (size_t)(((hi - page_start) + (uintptr_t)page_sz - 1) & ~(uintptr_t)(page_sz - 1));
    if (mprotect((void *)page_start, mlen, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        perror("[nt_fastcol] mprotect insthash ctor failed");
        return 0;
    }
    write_u32_unaligned(ADDR_INSTHASH_INIT_MASK_IMM,  0x0001ffffu);
    write_u32_unaligned(ADDR_INSTHASH_INIT_ALLOC_IMM, 0x00200000u);
    write_u32_unaligned(ADDR_INSTHASH_INIT_MEM_IMM,   0x00200000u);
    __builtin___clear_cache((char *)lo, (char *)hi);
    mprotect((void *)page_start, mlen, PROT_READ | PROT_EXEC);
    return 1;
#endif
}

static int patch_rtree_rebuild_threshold(void) {
#ifdef _WIN32
    if (!ADDR_REBUILD_THRESH_IMM1) return 0;
    if (read_u32_unaligned(ADDR_REBUILD_THRESH_IMM1) != 0xfau) return 0;
    DWORD old_prot = 0;
    if (!VirtualProtect((LPVOID)ADDR_REBUILD_THRESH_IMM1, 4, PAGE_EXECUTE_READWRITE, &old_prot)) return 0;
    write_u32_unaligned(ADDR_REBUILD_THRESH_IMM1, 0x7fffffffu);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)ADDR_REBUILD_THRESH_IMM1, 4);
    VirtualProtect((LPVOID)ADDR_REBUILD_THRESH_IMM1, 4, old_prot, &old_prot);
    return 1;
#else
    if (!ADDR_REBUILD_THRESH_IMM1 || !ADDR_REBUILD_THRESH_IMM2) return 0;
    uint32_t v1 = read_u32_unaligned(ADDR_REBUILD_THRESH_IMM1);
    uint32_t v2 = read_u32_unaligned(ADDR_REBUILD_THRESH_IMM2);
    if (v1 != 0xfbu || v2 != 0xfbu) return 0;
    long page_sz = sysconf(_SC_PAGESIZE);
    uintptr_t lo = ADDR_REBUILD_THRESH_IMM1 < ADDR_REBUILD_THRESH_IMM2 ? ADDR_REBUILD_THRESH_IMM1 : ADDR_REBUILD_THRESH_IMM2;
    uintptr_t hi = (ADDR_REBUILD_THRESH_IMM1 > ADDR_REBUILD_THRESH_IMM2 ? ADDR_REBUILD_THRESH_IMM1 : ADDR_REBUILD_THRESH_IMM2) + 4;
    uintptr_t page_start = lo & ~(uintptr_t)(page_sz - 1);
    size_t mlen = (size_t)(((hi - page_start) + (uintptr_t)page_sz - 1) & ~(uintptr_t)(page_sz - 1));
    if (mprotect((void *)page_start, mlen, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return 0;
    write_u32_unaligned(ADDR_REBUILD_THRESH_IMM1, 0x7fffffffu);
    write_u32_unaligned(ADDR_REBUILD_THRESH_IMM2, 0x7fffffffu);
    __builtin___clear_cache((char *)lo, (char *)hi);
    mprotect((void *)page_start, mlen, PROT_READ | PROT_EXEC);
    return 1;
#endif
}

static int env_is_1(const char *name) {
#ifdef _WIN32
    char buf[16];
    DWORD n = GetEnvironmentVariableA(name, buf, sizeof(buf));
    return (n > 0 && buf[0] == '1');
#else
    const char *v = getenv(name);
    return (v && v[0] == '1');
#endif
}

static int is_nt_exe_name(void) {
#ifdef _WIN32
    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(NULL, path, sizeof(path));
    if (n == 0 || n >= MAX_PATH) return 0;
    const char *base = strrchr(path, '\\');
    const char *slash = strrchr(path, '/');
    if (slash && (!base || slash > base)) base = slash;
    base = base ? (base + 1) : path;
    char low[MAX_PATH];
    size_t i = 0;
    for (; base[i] && i + 1 < sizeof(low); i++) {
        char c = base[i];
        low[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
    }
    low[i] = '\0';
    if (strstr(low, "nuclearthrone") || strstr(low, "nuclear_throne") ||
        !strcmp(low, "runner.exe") || !strcmp(low, "runner")) {
        return 1;
    }
#else
    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return 0;
    exe[n] = 0;
    const char *base = strrchr(exe, '/');
    base = base ? (base + 1) : exe;
    /* Match nuclearthrone, NuclearThrone, nuclearthrone-*, runner, etc. (never bash/sh/chmod/stdbuf) */
    if (strcasestr(base, "nuclearthrone") || strcasestr(base, "nuclear_throne") ||
        !strcasecmp(base, "runner")) return 1;
#endif
    return env_is_1("NT_FASTCOL_FORCE");
}

static void nt_fastcol_init_common(void) {
    int enable_c       = !env_is_1("NT_FASTCOL_NO_REMOVE_OPT");
    int enable_ab      = !env_is_1("NT_FASTCOL_NO_GRID_OPT");
    int enable_hash    = !env_is_1("NT_FASTCOL_NO_HASH_OPT");
    int enable_instnum = !env_is_1("NT_FASTCOL_NO_INSTNUM_OPT");
    int enable_with    = !env_is_1("NT_FASTCOL_NO_WITH_OPT");
    int enable_spatial = !env_is_1("NT_FASTCOL_NO_SPATIAL_OPT");
    int enable_precise = !env_is_1("NT_FASTCOL_NO_PRECISE_OPT");
    if (env_is_1("NT_FASTCOL_VERIFY")) g_verify_instnum = 1;

    /* Per-feature safety gates: only activate a subsystem if all its required symbols resolved */
    if (!ADDR_COBJ_ADD_INSTANCE || !ADDR_COBJ_REMOVE_INSTANCE || !ADDR_COBJ_CLEAR_INSTANCES ||
        !ADDR_YYALLOC || !ADDR_YYFREE || !ADDR_OBJ_FILE_STR) {
        enable_c = 0;
    }
#ifdef _WIN32
    if (!ADDR_RTREE_SEARCH_LINE_REC || !ADDR_RTREE_DTOR || !ADDR_RTREE_INSERT_RECT || !ADDR_RTREE_REMOVE_RECT ||
        !ADDR_RTREE_SEARCH || !ADDR_RTREE_SEARCH_REC || !ADDR_ON_RTREE_OVERLAP ||
        !ADDR_COBJ_FIND_EVENT || !ADDR_YYREALLOC || !ADDR_MEM_FILE_STR ||
        !ADDR_G_OVERLAP_COUNTER || !ADDR_G_COLPAIR_COUNT || !ADDR_G_COLPAIR_CAP ||
        !ADDR_G_COLPAIR_PTR || !ADDR_G_CURRENT_STAMP) {
        enable_ab = 0;
    }
    if (!ADDR_INSTHASH_INIT_ALLOC_IMM || !ADDR_INSTHASH_INIT_MEM_IMM ||
        !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK) {
        enable_hash = 0;
    }
    if (!enable_c || !ADDR_INSTANCE_NUMBER || !ADDR_INSTANCE_DESTROY_IMPL || !ADDR_MARK_FOR_DELETION ||
        !ADDR_G_RUNROOM || !ADDR_G_OBJHASH_PTR || !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK ||
        !ADDR_G_PENDING1_ARR || !ADDR_G_PENDING1_CNT || !ADDR_G_PENDING2_ARR || !ADDR_G_PENDING2_CNT ||
        !ADDR_G_MARKED_CNT || !ADDR_G_DELAYED_DESTROY_CNT || !ADDR_G_HAS_MARKED_ACTIVE ||
        !ADDR_G_HAS_MARKED_DEACTIVE || !ADDR_YYERROR || !ADDR_YYERROR_NOT_INST_STR || !ADDR_PERFORM_EVENT) {
        enable_instnum = 0;
    }
    if (!enable_c || !ADDR_WITH_ITER_OBJ || !ADDR_WITH_ITER_NEW || !ADDR_WITH_ITER_DEL ||
        !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK || !ADDR_G_OBJHASH_PTR ||
        !ADDR_G_PENDING1_CNT || !ADDR_G_PENDING2_CNT || !ADDR_G_RUNROOM) {
        enable_with = 0;
    }
#else
    if (!ADDR_RTREE_SEARCH_LINE || !ADDR_RTREE_VTABLE || !ADDR_RTREE_CTOR || !ADDR_RTREE_DTOR_BASE || !ADDR_RTREE_DTOR_DEL ||
        !ADDR_RTREE_INSERT || !ADDR_RTREE_REMOVE || !ADDR_RTREE_SEARCH || !ADDR_ON_RTREE_OVERLAP ||
        !ADDR_COBJ_FIND_EVENT || !ADDR_YYREALLOC || !ADDR_OP_DELETE || !ADDR_MEM_FILE_STR ||
        !ADDR_G_OVERLAP_COUNTER || !ADDR_G_COLPAIR_COUNT || !ADDR_G_COLPAIR_CAP ||
        !ADDR_G_COLPAIR_PTR || !ADDR_G_CURRENT_STAMP) {
        enable_ab = 0;
    }
    if (!ADDR_INSTHASH_INIT_MASK_IMM || !ADDR_INSTHASH_INIT_ALLOC_IMM || !ADDR_INSTHASH_INIT_MEM_IMM) {
        enable_hash = 0;
    }
    if (!enable_c || !ADDR_INSTANCE_NUMBER || !ADDR_INSTANCE_DESTROY || !ADDR_MARK_FOR_DELETION ||
        !ADDR_G_RUNROOM || !ADDR_G_OBJHASH_PTR || !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK ||
        !ADDR_G_PENDING1_ARR || !ADDR_G_PENDING1_CNT || !ADDR_G_PENDING2_ARR || !ADDR_G_PENDING2_CNT ||
        !ADDR_G_MARKED_CNT || !ADDR_G_DELAYED_DESTROY_CNT || !ADDR_G_HAS_MARKED_ACTIVE ||
        !ADDR_G_HAS_MARKED_DEACTIVE || !ADDR_YYERROR || !ADDR_YYERROR_NOT_INST_STR || !ADDR_PERFORM_EVENT) {
        enable_instnum = 0;
    }
    if (!enable_c || !ADDR_WITH_ITER_OBJ || !ADDR_WITH_ITER_NEW || !ADDR_WITH_ITER_DEL ||
        !ADDR_YYFREE_1ARG || !ADDR_G_INSTHASH_BUCKETS || !ADDR_G_INSTHASH_MASK ||
        !ADDR_G_OBJHASH_PTR || !ADDR_G_MARKED_CNT || !ADDR_G_DELAYED_DESTROY_CNT ||
        !ADDR_G_PENDING1_CNT || !ADDR_G_PENDING2_CNT || !ADDR_G_RUNROOM) {
        enable_with = 0;
    }
#endif
    if (!enable_c) enable_spatial = 0;

    if (enable_c) {
#ifdef _WIN32
        orig_cobj_clear_instances = (CObjClearFn)make_trampoline_auto(ADDR_COBJ_CLEAR_INSTANCES);
        if (orig_cobj_clear_instances) {
            patch_jump(ADDR_COBJ_ADD_INSTANCE,    (void *)hook_cobj_add_instance);
            patch_jump(ADDR_COBJ_REMOVE_INSTANCE, (void *)hook_cobj_remove_instance);
            patch_jump(ADDR_COBJ_CLEAR_INSTANCES, (void *)hook_cobj_clear_instances);
        } else {
            enable_c = 0;
            enable_instnum = 0;
            enable_with = 0;
            enable_spatial = 0;
        }
#else
        patch_jump(ADDR_COBJ_ADD_INSTANCE,    (void *)hook_cobj_add_instance);
        patch_jump(ADDR_COBJ_REMOVE_INSTANCE, (void *)hook_cobj_remove_instance);
        patch_jump(ADDR_COBJ_CLEAR_INSTANCES, (void *)hook_cobj_clear_instances);
#endif
    }

    int has_search_line = 0;
    int has_no_rebuild = 0;
    if (enable_ab) {
#ifdef _WIN32
        orig_rtree_dtor = (RTreeDtorFn)make_trampoline_auto(ADDR_RTREE_DTOR);
        if (orig_rtree_dtor) {
            patch_jump(ADDR_RTREE_DTOR,        (void *)hook_rtree_dtor);
            patch_jump(ADDR_RTREE_INSERT_RECT, (void *)hook_rtree_insert_rect);
            patch_jump(ADDR_RTREE_REMOVE_RECT, (void *)hook_rtree_remove_rect);
            patch_jump(ADDR_RTREE_SEARCH,      (void *)hook_rtree_search);
            patch_jump(ADDR_RTREE_SEARCH_REC,  (void *)hook_rtree_search_rec);
            if (ADDR_RTREE_SEARCH_LINE_REC) {
                patch_jump(ADDR_RTREE_SEARCH_LINE_REC, (void *)hook_rtree_search_line_rec);
                has_search_line = 1;
            }
            /* Bulk-deletion RTree rebuild bypass is opt-in until survivor ordering matches. */
            if (env_is_1("NT_FASTCOL_NO_REBUILD")) {
                has_no_rebuild = patch_rtree_rebuild_threshold();
            }
        } else {
            enable_ab = 0;
        }
#else
        patch_jump(ADDR_RTREE_CTOR,       (void *)hook_rtree_ctor);
        patch_jump(ADDR_RTREE_DTOR_BASE,  (void *)hook_rtree_dtor_base);
        patch_jump(ADDR_RTREE_DTOR_DEL,   (void *)hook_rtree_dtor_del);
        patch_jump(ADDR_RTREE_INSERT,     (void *)hook_rtree_insert);
        patch_jump(ADDR_RTREE_REMOVE,     (void *)hook_rtree_remove);
        patch_jump(ADDR_RTREE_SEARCH,     (void *)hook_rtree_search);
        if (ADDR_RTREE_SEARCH_LINE) {
            patch_jump(ADDR_RTREE_SEARCH_LINE, (void *)hook_rtree_search_line);
            has_search_line = 1;
        }
        /* Bulk-deletion RTree rebuild bypass is opt-in until survivor ordering matches. */
        if (env_is_1("NT_FASTCOL_NO_REBUILD")) {
            has_no_rebuild = patch_rtree_rebuild_threshold();
        }
#endif
    }

    if (enable_hash) {
        enable_hash = patch_insthash_size();
    }

    if (enable_instnum) {
#ifdef _WIN32
        orig_instance_destroy_impl = (InstanceDestroyImplFn)make_trampoline_auto(ADDR_INSTANCE_DESTROY_IMPL);
        if (orig_instance_destroy_impl) {
            patch_jump(ADDR_INSTANCE_DESTROY_IMPL, (void *)hook_instance_destroy_impl);
            patch_jump(ADDR_MARK_FOR_DELETION,     (void *)hook_mark_for_deletion);
            patch_jump(ADDR_INSTANCE_NUMBER,       (void *)hook_instance_number);
        } else {
            enable_instnum = 0;
        }
#else
        orig_instance_destroy = (InstanceDestroyFn)make_trampoline_auto(ADDR_INSTANCE_DESTROY);
        if (orig_instance_destroy) {
            patch_jump(ADDR_INSTANCE_DESTROY,  (void *)hook_instance_destroy);
            patch_jump(ADDR_MARK_FOR_DELETION, (void *)hook_mark_for_deletion);
            patch_jump(ADDR_INSTANCE_NUMBER,   (void *)hook_instance_number);
        } else {
            enable_instnum = 0;
        }
#endif
    }

    if (enable_with) {
#ifdef _WIN32
        orig_yyfree        = (YYFreeFn)make_trampoline_yyfree(ADDR_YYFREE);
        orig_with_iter_obj = (WithIterObjFn)make_trampoline_auto(ADDR_WITH_ITER_OBJ);
        orig_with_iter_new = (WithIterNewFn)make_trampoline_auto(ADDR_WITH_ITER_NEW);
        if (orig_yyfree && orig_with_iter_obj && orig_with_iter_new) {
            patch_jump(ADDR_YYFREE,        (void *)hook_yyfree);
            patch_jump(ADDR_WITH_ITER_OBJ, (void *)hook_with_iter_obj);
            patch_jump(ADDR_WITH_ITER_NEW, (void *)hook_with_iter_new);
            patch_jump(ADDR_WITH_ITER_DEL, (void *)hook_with_iter_del);
        } else {
            orig_yyfree = NULL;
            enable_with = 0;
        }
#else
        orig_with_iter_obj = (WithIterObjFn)make_trampoline_auto(ADDR_WITH_ITER_OBJ);
        orig_with_iter_new = (WithIterNewFn)make_trampoline_auto(ADDR_WITH_ITER_NEW);
        if (orig_with_iter_obj && orig_with_iter_new) {
            patch_jump(ADDR_WITH_ITER_OBJ, (void *)hook_with_iter_obj);
            patch_jump(ADDR_WITH_ITER_NEW, (void *)hook_with_iter_new);
            patch_jump(ADDR_WITH_ITER_DEL, (void *)hook_with_iter_del);
            patch_jump(ADDR_YYFREE_1ARG,   (void *)hook_yyfree_1arg);
        } else {
            enable_with = 0;
        }
#endif
    }

    int sp_dist = 0, sp_pt = 0, sp_pos = 0, sp_ell = 0;
    if (enable_spatial) {
        const int use_grid = enable_ab && spatial_grid_ready();
        if (spatial_distance_ready()) {
            orig_distance_to_object = (DistanceToObjFn)make_trampoline_auto(ADDR_DISTANCE_TO_OBJECT);
            if (orig_distance_to_object) {
                patch_jump(ADDR_DISTANCE_TO_OBJECT, (void *)hook_distance_to_object);
                sp_dist = 1;
            }
        }
#ifdef _WIN32
        const int use_point = use_grid && ADDR_G_CURRENT_STAMP && ADDR_COMPUTE_BBOX &&
                              ADDR_COLLISION_POINT_PRECISE;
        if (ADDR_COLLISION_POINT_CMD && use_point) {
            orig_collision_point = (CollisionPointCmdFn)make_trampoline_auto(ADDR_COLLISION_POINT_CMD);
            if (orig_collision_point) {
                patch_jump(ADDR_COLLISION_POINT_CMD, (void *)hook_collision_point);
                sp_pt = 1;
            }
        }
        if (ADDR_INSTANCE_POSITION_CMD && use_point) {
            orig_instance_position = (InstancePosCmdFn)make_trampoline_auto(ADDR_INSTANCE_POSITION_CMD);
            if (orig_instance_position) {
                patch_jump(ADDR_INSTANCE_POSITION_CMD, (void *)hook_instance_position);
                sp_pos = 1;
            }
        }
        if (use_grid && ADDR_COLLISION_ELLIPSE_CMD && ADDR_COLLISION_ELLIPSE_PRECISE) {
            orig_collision_ellipse = (CollisionEllipseCmdFn)make_trampoline_auto(ADDR_COLLISION_ELLIPSE_CMD);
            if (orig_collision_ellipse) {
                patch_jump(ADDR_COLLISION_ELLIPSE_CMD, (void *)hook_collision_ellipse);
                sp_ell = 1;
            }
        }
#else
        const int use_point = use_grid && ADDR_G_CURRENT_STAMP && ADDR_COMPUTE_BBOX &&
                              ADDR_COLLISION_POINT;
        if (ADDR_INSTANCE_POSITION && use_point) {
            orig_instance_position = (InstancePosFn)make_trampoline_auto(ADDR_INSTANCE_POSITION);
            if (orig_instance_position) {
                patch_jump(ADDR_INSTANCE_POSITION, (void *)hook_instance_position);
                sp_pt = 1;
            }
        }
        if (ADDR_INSTANCE_POSITION_CMD && use_point) {
            orig_instance_pos_cmd = (InstancePosCmdFn)make_trampoline_auto(ADDR_INSTANCE_POSITION_CMD);
            if (orig_instance_pos_cmd) {
                patch_jump(ADDR_INSTANCE_POSITION_CMD, (void *)hook_instance_pos_cmd);
                sp_pos = 1;
            }
        }
        if (use_grid && ADDR_COLLISION_ELLIPSE_CMD && ADDR_COLLISION_ELLIPSE) {
            orig_collision_ellipse = (CollisionEllipseCmdFn)make_trampoline_auto(ADDR_COLLISION_ELLIPSE_CMD);
            if (orig_collision_ellipse) {
                patch_jump(ADDR_COLLISION_ELLIPSE_CMD, (void *)hook_collision_ellipse);
                sp_ell = 1;
            }
        }
#endif
        enable_spatial = (sp_dist || sp_pt || sp_pos || sp_ell);
    }

    disable_movement = env_is_1("NT_FASTCOL_NO_MOVEMENT_OPT");
    dense_enabled    = !env_is_1("NT_FASTCOL_NO_DENSE_OPT");
    int enable_step  = enable_with && !env_is_1("NT_FASTCOL_NO_STEP_OPT");
    disable_alarms   = env_is_1("NT_FASTCOL_NO_ALARM_OPT");
    disable_bloom    = env_is_1("NT_FASTCOL_NO_BLOOM_OPT");
    install_game_events(enable_step, !env_is_1("NT_FASTCOL_NO_ENEMY_OPT"), !env_is_1("NT_FASTCOL_NO_EB2_OPT"));

    int has_precise = 0;
    if (enable_precise && ADDR_PRECISE_COLLISION) {
        orig_precise_collision = (PreciseCollisionFn)make_trampoline_auto(ADDR_PRECISE_COLLISION);
        if (orig_precise_collision) {
            patch_jump(ADDR_PRECISE_COLLISION, (void *)hook_precise_collision);
            has_precise = 1;
        }
    }

    int has_fast_bbox = 0;
    disable_bbox_opt = env_is_1("NT_FASTCOL_NO_BBOX");
    if (!disable_bbox_opt && bbox_symbols_ready()) {
        BBoxOrigFn orig_bbox = (BBoxOrigFn)make_trampoline_auto(ADDR_COMPUTE_BBOX);
        if (orig_bbox) {
            memset(&g_bbox_fast, 0, sizeof(g_bbox_fast));
            g_bbox_fast.orig_compute_bbox      = orig_bbox;
            g_bbox_fast.orig_update_inst_rtree = (UpdateInstRTreeFn)(uintptr_t)ADDR_UPDATE_INST_RTREE;
            g_bbox_fast.prof_enabled           = (const uint8_t *)(uintptr_t)ADDR_G_PROF_ENABLED;
            g_bbox_fast.sprite_count           = (const int32_t *)(uintptr_t)ADDR_G_SPRITE_COUNT;
            g_bbox_fast.sprite_array           = (void *const *const *)(uintptr_t)ADDR_G_SPRITE_ARRAY;
            g_bbox_fast.compat_mode            = (const uint8_t *)(uintptr_t)ADDR_G_COLLISION_COMPAT_MODE;
            g_bbox_fast.rtrees                 = (void *const *)(uintptr_t)ADDR_G_RTREES;
            g_bbox_fast.always_in_rtree        = (const uint8_t *)(uintptr_t)ADDR_G_ALWAYS_IN_RTREE;
            g_bbox_fast.physics_rtree_skip     = (const uint8_t *)(uintptr_t)ADDR_G_PHYSICS_RTREE_SKIP;
            g_bbox_fast.fastgrid_active        = enable_ab;
            has_fast_bbox = patch_jump(ADDR_COMPUTE_BBOX, (void *)hook_compute_bbox) == 0;
            if (!has_fast_bbox) nt_log(NT_LOG_TAG " ComputeBBox installation failed, using runner bounds\n");
        }
    }

    nt_log(NT_LOG_TAG " Portable Active (O1_Remove=%d, FastGrid=%d, SearchLine=%d, NoRebuild=%d, InstHash128K=%d, O1_InstNum=%d, FastWith=%d, Spatial=%d/%d/%d/%d, FastMask=%d, FastBBox=%d, TeamVar=%d, EB2=%d, EnemyContact=%d, Movement=%d, StepList=%d, Alarms=%d, Bloom=%d, Dense=%d, Verify=%d)\n",
           enable_c, enable_ab, has_search_line, has_no_rebuild, enable_hash, enable_instnum, enable_with,
           sp_dist, sp_pt, sp_pos, sp_ell, has_precise, has_fast_bbox, ADDR_FIND_VAR_SLOT ? 1 : 0,
           !!original_bullet_hit, !!original_enemy_contact, !!movement.globals, !!step_dispatch.begin,
           !!alarm_dispatch.advance, !!bloom.advance[0], dense_enabled, g_verify_instnum);
}

#ifdef _WIN32
#ifdef NT_MOUSE_TAPS
#include "nt_mouse.h"
#endif
void nt_fastcol_win_init(void) {
    if (!is_nt_exe_name()) return;
    int want_dump = env_is_1("NT_FASTCOL_DUMP_ADDRS");
    int want_log  = env_is_1("NT_FASTCOL_LOG") || want_dump || env_is_1("NT_FASTCOL_VERIFY");
    if (want_log) g_log_fp = fopen("nt_fastcol.log", "w");
    nt_resolve_addrs_win(&g_a);
    if (want_dump) {
        nt_dump_addrs_win(&g_a, stderr);
        if (g_log_fp) nt_dump_addrs_win(&g_a, g_log_fp);
    }
    nt_fastcol_init_common();
#ifdef NT_MOUSE_TAPS
    nt_log(NT_LOG_TAG " MouseTaps=%d\n", install_mouse_taps());
#endif
}
#else
__attribute__((constructor))
static void nt_fastcol_init(void) {
    if (!is_nt_exe_name()) return;
    nt_resolve_addrs(&g_a);
    if (env_is_1("NT_FASTCOL_DUMP_ADDRS")) nt_dump_addrs(&g_a);
    nt_fastcol_init_common();
}
#endif
