#ifndef NT_COMBAT_H
#define NT_COMBAT_H

/* YYC dispatch calls one direction at a time. Never drop a pair here. In
 * particular, another event may have changed either team since grid search. */
typedef void (*CombatEvent)(void *, void *);
static CombatEvent original_bullet_hit, original_enemy_contact;
static CombatEvent combat_eb4_hit, combat_idpd_hit;
static const int32_t *combat_team_slot, *combat_size_slot;
static const double *combat_epsilon;
/* Per-projectile-family validation bits (initialized to 0; enabled only for
 * fingerprinted native handlers in install_game_events(), or explicitly by tests). */
static uint8_t combat_bullet_mask = 0;
static int combat_use_ccode = 0;
/* Observed YYGMLFunc->fn slot per validated family (0=EB1/EB2, 1=EB4, 2=IDPD),
 * re-checked once per DoCollision pass to catch in-place handler table edits.
 * Contract: CObjectGM* replacements trigger rebuild_obj_registry(); in-place
 * YYGMLFunc->fn edits are detected on the next DoCollision pass; in-place
 * CEvent->m_pCode rewrites on unchanged CObjectGM* are not performed by stock
 * GMS2.3+ and require calling rebuild_obj_registry(). */
static const uintptr_t *combat_fn_slot[3];
static uint8_t combat_defer[4096];

static void combat_bullet_hit(void *self, void *other);

static void combat_reset_fn_slots(void) {
    combat_fn_slot[0] = NULL;
    combat_fn_slot[1] = NULL;
    combat_fn_slot[2] = NULL;
}

static inline int bullet_family_validated(uint8_t kind) {
    if (kind == BULLET_KIND_EB1 || kind == BULLET_KIND_EB2) return original_bullet_hit != NULL;
    if (kind == BULLET_KIND_EB4)  return combat_eb4_hit != NULL;
    if (kind == BULLET_KIND_IDPD) return combat_idpd_hit != NULL;
    return 0;
}

static inline uint8_t combat_live_slot_mask(void) {
    uint8_t live = BULLET_MASK_ALL;
    if (!original_bullet_hit) {
        live &= (uint8_t)~BULLET_MASK_EB1;
    } else if (combat_fn_slot[0]) {
        uintptr_t fn = 0;
        memcpy(&fn, combat_fn_slot[0], sizeof(fn));
        if (fn != (uintptr_t)combat_bullet_hit && fn != (uintptr_t)original_bullet_hit)
            live &= (uint8_t)~BULLET_MASK_EB1;
    }
    if (!combat_eb4_hit) {
        live &= (uint8_t)~BULLET_MASK_EB4;
    } else if (combat_fn_slot[1]) {
        uintptr_t fn = 0;
        memcpy(&fn, combat_fn_slot[1], sizeof(fn));
        if (fn != (uintptr_t)combat_eb4_hit)
            live &= (uint8_t)~BULLET_MASK_EB4;
    }
    if (!combat_idpd_hit) {
        live &= (uint8_t)~BULLET_MASK_IDPD;
    } else if (combat_fn_slot[2]) {
        uintptr_t fn = 0;
        memcpy(&fn, combat_fn_slot[2], sizeof(fn));
        if (fn != (uintptr_t)combat_idpd_hit)
            live &= (uint8_t)~BULLET_MASK_IDPD;
    }
    return live;
}

static uint8_t event_bullet_skip_mask(void *ev, uint8_t kind) {
    /* Guard unvalidated/disabled families BEFORE dereferencing CEvent or CCode. */
    if (!combat_use_ccode || !ev || !bullet_family_validated(kind)) return 0;
    const void *code = *(const void *const *)ev;
    if (!code) return 0;
    /* GameMaker YYC CCode layout (verified identical on Linux ELF64 & Windows PE64):
     * +0x10: int32_t m_kind (1 or 2 for YYC/code; 3 for const)
     * +0x90: YYGMLFunc *m_pFunc (NULL for VM bytecode)
     * +0x9c: int32_t m_flags (1 for script call, !=1 for 2-arg object event)
     * m_pFunc + 0x08: native YYC event function pointer */
    const uint8_t *cb = (const uint8_t *)code;
    int32_t m_kind = 0, m_flags = 0;
    const void *m_func = NULL;
    memcpy(&m_kind, cb + 0x10, sizeof(m_kind));
    if (m_kind != 1 && m_kind != 2) return 0;
    memcpy(&m_func, cb + 0x90, sizeof(m_func));
    if (!m_func) return 0;
    memcpy(&m_flags, cb + 0x9c, sizeof(m_flags));
    if (m_flags == 1) return 0;
    const uintptr_t *slot = (const uintptr_t *)((const uint8_t *)m_func + 0x08);
    uintptr_t fn = 0;
    memcpy(&fn, slot, sizeof(fn));
    int fidx = -1;
    uint8_t bit = 0;
    if (kind == BULLET_KIND_EB1 || kind == BULLET_KIND_EB2) {
        if (fn && (fn == (uintptr_t)combat_bullet_hit || fn == (uintptr_t)original_bullet_hit)) {
            fidx = 0; bit = BULLET_MASK_EB1;
        }
    } else if (kind == BULLET_KIND_EB4) {
        if (fn == (uintptr_t)combat_eb4_hit) {
            fidx = 1; bit = BULLET_MASK_EB4;
        }
    } else if (kind == BULLET_KIND_IDPD) {
        if (fn == (uintptr_t)combat_idpd_hit) {
            fidx = 2; bit = BULLET_MASK_IDPD;
        }
    }
    if (fidx < 0) return 0;
    if (!combat_fn_slot[fidx]) combat_fn_slot[fidx] = slot;
    else if (combat_fn_slot[fidx] != slot) return 0;
    return bit;
}

/* Resolve YYC {name, function, name_record} entries in writable game data.
 * Restrict these game-specific shortcuts to the inspected compiled branches,
 * including their relative calls and variable references. A changed build,
 * foreign function pointer or ambiguous table leaves the original in place. */
typedef struct {
    uintptr_t code, code_end, strings, strings_end, data, data_end;
} CombatImage;

static int combat_in(uintptr_t p, size_t n, uintptr_t first, uintptr_t end) {
    return p >= first && p < end && n <= end - p;
}

static int combat_name(const CombatImage *img, uintptr_t p, const char *name) {
    size_t n = strlen(name) + 1;
    return combat_in(p, n, img->strings, img->strings_end) && !memcmp((void *)p, name, n);
}

static uint32_t combat_fingerprint(uintptr_t address, size_t len) {
    const uint8_t *fn = (const uint8_t *)address;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < len; i++) hash = (hash ^ fn[i]) * 16777619u;
    return hash;
}

static uintptr_t *combat_entry(const CombatImage *img, const char *name, size_t len, uint32_t fingerprint) {
    uintptr_t *match = NULL;
    for (uintptr_t p = img->data; combat_in(p, 24, img->data, img->data_end); p += 8) {
        uintptr_t *entry = (uintptr_t *)p;
        if (!combat_in(entry[1], len, img->code, img->code_end) ||
            (entry[2] & 7) || !combat_in(entry[2], 16, img->data, img->data_end) ||
            !combat_name(img, entry[0], name) ||
            !combat_name(img, *(uintptr_t *)entry[2], name)) continue;
        if (match) return NULL;
        if (combat_fingerprint(entry[1], len) != fingerprint) return NULL;
        match = entry + 1;
    }
    return match;
}

/* Offsets below end at the next instruction in the fingerprinted prefix.
 * Read the runner's live YYC indices even if initialized after library load. */
static uintptr_t combat_ref(uintptr_t fn, unsigned next) {
    int32_t disp;
    memcpy(&disp, (void *)(fn + next - 4), sizeof(disp));
    return fn + next + disp;
}

static const int32_t *combat_slot(const CombatImage *img, uintptr_t slot, const char *name) {
    if ((slot & 7) || !combat_in(slot - 8, 12, img->data, img->data_end) ||
        !combat_name(img, *(uintptr_t *)(slot - 8), name)) return NULL;
    return (const int32_t *)slot;
}

#include "nt_movement.h"
static int disable_movement;

static int is_scorpion_bullet(void *obj) {
    const char *name = cobj_name(obj);
    if (!name) return 0;
    const char *parent = cobj_name(cobj_parent(obj));
    if (!parent) return 0;
    /* Object names live in immutable runner data. Only cache classification,
     * and recheck both identities in case an object was replaced. */
    static const char *child_name, *parent_name;
    if (name == child_name && parent == parent_name) return 1;
    if (strcmp(name, "EnemyBullet2") || strcmp(parent, "EnemyBullet1")) return 0;
    child_name = name;
    parent_name = parent;
    return 1;
}

static void combat_bullet_hit(void *self, void *other) {
    if (self && other && is_scorpion_bullet(cinst_obj(self))) {
        GRID_COUNT(eb2_calls, 1);
        double a, b;
        int32_t id = *combat_team_slot;
        /* The target is usually colder than the repeated projectile.
         * Start its lookup first. Re-read both teams after every callback. */
        if (!((cinst_flags(self) | cinst_flags(other)) & 0x20u) &&
            cinst_get_real_var(other, id, &b) && cinst_get_real_var(self, id, &a) &&
            a == b && isfinite(a) && *combat_epsilon > 0) {
            GRID_COUNT(eb2_skips, 1);
            return;
        }
    }
    original_bullet_hit(self, other);
}

static void combat_enemy_contact(void *self, void *other) {
    GRID_COUNT(contact_calls, 1);
    if (movement.globals && self && other) {
        if (!try_enemy_movement(self, other)) original_enemy_contact(self, other);
        return;
    }
    /* Both paths through simplifyEnemyCollisions return before motion when
     * self.size > other.size. Equal sizes still require BOTH directions. */
    void *a_obj = self ? cinst_obj(self) : NULL;
    void *b_obj = other ? cinst_obj(other) : NULL;
    if (a_obj && b_obj && a_obj != b_obj) {
        /* After an unproductive probe, route the next few contacts for this
         * directional type combination straight to YYC. Aliasing only loses
         * an optimization opportunity. Never cache sizes or skip decisions. */
        size_t key = (((uintptr_t)a_obj >> 3) * 131u + ((uintptr_t)b_obj >> 3)) & 4095u;
        if (combat_defer[key]) {
            --combat_defer[key];
        } else {
            double a, b;
            int32_t id = *combat_size_slot;
            if (combat_real_pair(self, other, id, &a, &b) &&
                isfinite(a) && isfinite(b) && *combat_epsilon >= 0 && a - b > *combat_epsilon) {
                GRID_COUNT(contact_skips, 1);
                return;
            }
            combat_defer[key] = 15;
        }
    }
    original_enemy_contact(self, other);
}

static void install_step(const CombatImage *img);
static void install_game_events(int enable_step, int enable_enemy, int enable_bullet) {
    combat_bullet_mask = 0;
    combat_eb4_hit = NULL;
    combat_idpd_hit = NULL;
    combat_use_ccode = 0;
    combat_reset_fn_slots();
    if (!enable_enemy && !enable_bullet && !enable_step) return;
#ifdef _WIN32
    PEImage exe;
    if (!pe_parse_main_module(&exe)) return;
    CombatImage img = {exe.text_start, exe.text_end, exe.rdata_start, exe.rdata_end,
                       exe.data_start, exe.data_end};
    const unsigned size_ref = 0x211, team_ref = 0xe5, epsilon_ref = 0x236, hit_epsilon_ref = 0x107;
    uintptr_t *enemy  = combat_entry(&img, "gml_Object_enemy_Collision_enemy", 0x258, 0xeffd32b8);
    uintptr_t *bullet = combat_entry(&img, "gml_Object_EnemyBullet1_Collision_hitme", 0x160, 0x4cbd211f);
    uintptr_t *eb4    = combat_entry(&img, "gml_Object_EnemyBullet4_Collision_hitme", 0x152, 0x915830cb);
    uintptr_t *idpd   = combat_entry(&img, "gml_Object_IDPDBullet_Collision_hitme",   0x152, 0xf4660637);
    uintptr_t *hit    = combat_entry(&img, "gml_Script_scrEnemyCanHit", 0x11a, 0x431de497);
    const unsigned hit_call = 0x150, eb4_call = 0x142, idpd_call = 0x142;
#else
    ExeImage exe = {0};
    dl_iterate_phdr(ntr_phdr_cb, &exe);
    /* The supplied ELF places strings in the executable LOAD segment. */
    CombatImage img = {exe.exec_start, exe.exec_end, exe.exec_start, exe.exec_end,
                       exe.rw_start, exe.rw_end};
    const unsigned size_ref = 0x235, team_ref = 0xcd, epsilon_ref = 0x25e, hit_epsilon_ref = 0xf5;
    uintptr_t *enemy  = combat_entry(&img, "gml_Object_enemy_Collision_enemy", 0x27f, 0x4b9cd79b);
    uintptr_t *bullet = combat_entry(&img, "gml_Object_EnemyBullet1_Collision_hitme", 0x1ef, 0xc8466063);
    uintptr_t *eb4    = combat_entry(&img, "gml_Object_EnemyBullet4_Collision_hitme", 0x1cc, 0xd45ee3d9);
    uintptr_t *idpd   = combat_entry(&img, "gml_Object_IDPDBullet_Collision_hitme",   0x1cc, 0xa912c72f);
    uintptr_t *hit    = combat_entry(&img, "gml_Script_scrEnemyCanHit", 0x114, 0xe0056a49);
    const unsigned hit_call = 0x1df, eb4_call = 0x1bc, idpd_call = 0x1bc;
#endif
    if (enable_step) install_step(&img);
    if (enable_enemy && enemy) {
        uintptr_t eps = combat_ref(*enemy, epsilon_ref);
        combat_size_slot = combat_slot(&img, combat_ref(*enemy, size_ref), "size");
        if (combat_size_slot && !(eps & 7) && combat_in(eps, 8, img.data, img.data_end)) {
            combat_epsilon = (const double *)eps;
            if (!disable_movement) resolve_movement(&img, *enemy);
            original_enemy_contact = (CombatEvent)*enemy;
            *enemy = (uintptr_t)combat_enemy_contact;
        }
    }
    if (hit) {
        uintptr_t eps = combat_ref(*hit, hit_epsilon_ref);
        combat_team_slot = combat_slot(&img, combat_ref(*hit, team_ref), "team");
        if (enable_bullet && combat_team_slot && !(eps & 7) &&
            combat_in(eps, 8, img.data, img.data_end) &&
            (!combat_epsilon || (uintptr_t)combat_epsilon == eps)) {
            combat_epsilon = (const double *)eps;
            if (bullet && combat_ref(*bullet, hit_call) == *hit) {
                original_bullet_hit = (CombatEvent)*bullet;
                *bullet = (uintptr_t)combat_bullet_hit;
                combat_bullet_mask |= BULLET_MASK_EB1;
            }
            if (eb4 && combat_ref(*eb4, eb4_call) == *hit) {
                combat_eb4_hit = (CombatEvent)*eb4;
                combat_bullet_mask |= BULLET_MASK_EB4;
            }
            if (idpd && combat_ref(*idpd, idpd_call) == *hit) {
                combat_idpd_hit = (CombatEvent)*idpd;
                combat_bullet_mask |= BULLET_MASK_IDPD;
            }
            if (combat_bullet_mask) combat_use_ccode = 1;
        }
    }
}
#endif
