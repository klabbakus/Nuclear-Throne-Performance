#ifndef NT_MOVEMENT_H
#define NT_MOVEMENT_H

/* Numeric path for the inspected enemy collision event. All movement goes
 * through the runner's own direction, motion_add, and speed setter.
 * Keep argument order, float conversion and the post-motion speed limit. */
typedef int (*MovementGetter)(void *, int, RValue *);
typedef void (*MovementBuiltin)(RValue *, void *, void *, int, RValue *);
typedef struct {
    const int32_t *count;
    uintptr_t table, end;
} PropertyTable;
typedef struct {
    uintptr_t code, code_end;
    MovementGetter direct_x, direct_y, direct_speed, direct_friction;
    void **builtins, **active;
    void **globals;
    const int32_t *simplify, *ft, *x, *y, *friction, *speed, *motion_add;
    float (*direction)(float, float, float, float);
    PropertyTable properties;
    void (*write)(void *, int, int, RValue *);
    int (*compare)(const RValue *, const RValue *, double, int);
#ifdef _WIN32
    void **current_self;
#endif
} EnemyMovement;
static EnemyMovement movement;

/* The general property reader unwraps an instance RValue, then invokes
 * the registered builtin getter. Resolve that same table only for the two
 * recognized implementations, and keep the original speed setter. */
static int resolve_getters(const CombatImage *img, uintptr_t reader, PropertyTable *properties) {
#ifdef _WIN32
    const unsigned call = 0x60, length = 0x4f;
    const uint32_t reader_hash = 0xd99e565d, dispatch_hash = 0xf4eb3263;
#else
    const unsigned call = 0x6b, length = 0x48;
    const uint32_t reader_hash = 0x1bcb613c, dispatch_hash = 0x63cb7470;
#endif
    if (!combat_in(reader, call, img->code, img->code_end) ||
        combat_fingerprint(reader, call) != reader_hash) return 0;
    uintptr_t dispatch = combat_ref(reader, call);
    if (!combat_in(dispatch, length, img->code, img->code_end) ||
        combat_fingerprint(dispatch, length) != dispatch_hash) return 0;
#ifdef _WIN32
    uintptr_t count = combat_ref(dispatch, 0x25);
    uintptr_t table = combat_ref(dispatch, 0x37);
#else
    uintptr_t count = combat_ref(dispatch, 0x2a);
    /* The non-PIE ELF uses an absolute indexed operand for the getter. */
    uint32_t table;
    memcpy(&table, (void *)(dispatch + length - 4), sizeof(table));
#endif
    if ((count & 3) || (table & 7) || !combat_in(count, 4, img->data, img->data_end) ||
        !combat_in(table, 8, img->data, img->data_end)) return 0;
    *properties = (PropertyTable){(const int32_t *)count, table, img->data_end};
    return 1;
}

/* The two inspected dispatchers copy numeric arguments into a contiguous
 * array and save/restore the active builtin around the registered function. */
static int resolve_motion_dispatch(const CombatImage *img, uintptr_t fn, EnemyMovement *m) {
#ifdef _WIN32
    const unsigned length = 0xfc, table_ref = 0x48, active_ref = 0xdf;
    const uint32_t hash = 0x439a8114;
#else
    const unsigned length = 0x160, table_ref = 0x24, active_ref = 0x14e;
    const uint32_t hash = 0xeb53e4c2;
#endif
    if (!combat_in(fn, length, img->code, img->code_end) ||
        combat_fingerprint(fn, length) != hash) return 0;
    uintptr_t table = combat_ref(fn, table_ref), active = combat_ref(fn, active_ref);
    if (((table | active) & 7) || !combat_in(table, 8, img->data, img->data_end) ||
        !combat_in(active, 8, img->data, img->data_end)) return 0;
    m->builtins = (void **)table;
    m->active = (void **)active;
    return 1;
}

static int resolve_movement(const CombatImage *img, uintptr_t fn) {
    /* Validate the rest of the event as well as the size-check prefix.
     * Each offset points just past a relative call or a RIP-relative load. */
#ifdef _WIN32
    const size_t length = 0x9fb;
    const uint32_t expected = 0xeae651eb;
    const unsigned refs[] = {0xa3, 0xac, 0xcd, 0x319, 0x365, 0x5bd, 0x932, 0x576,
                             0x4b0, 0x58f, 0x323, 0x9fa, 0x241};
#else
    const size_t length = 0x942;
    const uint32_t expected = 0xecdbd8f6;
    const unsigned refs[] = {0x7f, 0x85, 0xb5, 0x2fe, 0x355, 0x65b, 0x8ac, 0x617,
                             0x523, 0x637, 0x31e, 0x942, 0x26e};
#endif
    if (!combat_in(fn, length, img->code, img->code_end) ||
        combat_fingerprint(fn, length) != expected) return 0;
    uintptr_t ref[sizeof(refs)/sizeof(refs[0])];
    for (size_t i = 0; i < sizeof(refs)/sizeof(refs[0]); ++i) {
        ref[i] = combat_ref(fn, refs[i]);
        if (i >= 8 && !combat_in(ref[i], 1, img->code, img->code_end)) return 0;
    }
    if ((ref[0] & 7) || !combat_in(ref[0], 8, img->data, img->data_end)) return 0;
    EnemyMovement m = {
        .globals = (void **)ref[0],
        .simplify = combat_slot(img, ref[1], "simplifyEnemyCollisions"),
        .ft = combat_slot(img, ref[2], "g_ft"),
        .x = combat_slot(img, ref[3], "x"),
        .y = combat_slot(img, ref[4], "y"),
        .friction = combat_slot(img, ref[5], "friction"),
        .speed = combat_slot(img, ref[6], "speed"),
        .motion_add = combat_slot(img, ref[7], "motion_add"),
        .code = img->code, .code_end = img->code_end, .direction = (void *)ref[8],
        .write = (void *)ref[11], .compare = (void *)ref[12],
    };
    if (!resolve_getters(img, ref[10], &m.properties) || !resolve_motion_dispatch(img, ref[9], &m)) return 0;
    if (!m.simplify || !m.ft || !m.x || !m.y || !m.friction || !m.speed || !m.motion_add) return 0;
#ifdef _WIN32
    uintptr_t current = combat_ref(fn, 0x77);
    if ((current & 7) || !combat_in(current, 8, img->data, img->data_end)) return 0;
    m.current_self = (void **)current;
#endif
    movement = m;
    return 1;
}

static inline uintptr_t property_entry(const PropertyTable *properties, int id) {
    if ((unsigned)id >= 10000u || id >= *properties->count) return 0;
    uintptr_t p = properties->table + 32u * (unsigned)id;
    return p <= properties->end - 16 ? p : 0;
}

static inline MovementGetter movement_getter(int id) {
    uintptr_t p = property_entry(&movement.properties, id);
    return p ? *(const MovementGetter *)p : NULL;
}

/* Only these complete getter bodies load a float with no side effects.
 * Validate lazily after registration. Recheck all four identities on each
 * contact so replacing a getter returns control to the game's event. */
static __attribute__((noinline)) int movement_bind_fields(MovementGetter x, MovementGetter y,
                                                          MovementGetter speed, MovementGetter friction) {
#ifdef _WIN32
    const size_t length = 27;
    const uint32_t hash[] = {0x8eec9a1e, 0x3770e902, 0x9b1820f3, 0x638f35f7};
#else
    const size_t length = 26;
    const uint32_t hash[] = {0x73040235, 0x51182ab1, 0xcc41812c, 0xe3fba468};
#endif
    MovementGetter getter[] = {x, y, speed, friction};
    for (unsigned i = 0; i < 4; ++i) {
        uintptr_t fn = (uintptr_t)getter[i];
        if (!combat_in(fn, length, movement.code, movement.code_end) ||
            combat_fingerprint(fn, length) != hash[i]) return 0;
    }
    movement.direct_x = x;
    movement.direct_y = y;
    movement.direct_speed = speed;
    movement.direct_friction = friction;
    return 1;
}

static inline float movement_field(void *inst, unsigned offset) {
    return *(const float *)((const uint8_t *)inst + offset);
}

static inline int movement_run(void *self, void *other, double ft, int simplified) {
    if (*(int32_t *)((uint8_t *)self + 0x7c) != 1 ||
        *(int32_t *)((uint8_t *)other + 0x7c) != 1) return 0;
    MovementGetter x = movement_getter(*movement.x), y = movement_getter(*movement.y);
    MovementGetter friction_get = movement_getter(*movement.friction);
    MovementGetter speed_get = movement_getter(*movement.speed);
    if (!x || x != movement.direct_x || y != movement.direct_y ||
        speed_get != movement.direct_speed || friction_get != movement.direct_friction) {
        if (!movement_bind_fields(x, y, speed_get, friction_get)) return 0;
    }
    if (simplified) {
        RValue speed = {.val = movement_field(self, 0x110)}, threshold = {.val = 4};
        if (movement.compare(&speed, &threshold, *combat_epsilon, 1) > 0) {
            GRID_COUNT(contact_skips, 1);
            return 1;
        }
    }
    uint8_t *table = *movement.builtins;
    if (!table) return 0;
    void *entry = table + 24u * (size_t)*movement.motion_add;
    MovementBuiltin apply = *(MovementBuiltin *)((uint8_t *)entry + 8);
    if (!apply) return 0;
    RValue args[2] = {
        {.val = movement.direction(movement_field(other, 0xf4), movement_field(other, 0xf8),
                                   movement_field(self, 0xf4), movement_field(self, 0xf8))},
        {.val = ft * ft}
    };
    RValue result = {.kind = 5};
    GRID_COUNT(contact_moves, 1);
    void *saved = *movement.active;
    *movement.active = entry;
    apply(&result, self, other, 2, args);
    *movement.active = saved;

    /* friction and speed are numeric builtins. Read them after motion_add.
     * Once motion has been applied we must never dispatch the event again. */
    double friction = movement_field(self, 0x114);
    RValue limit = {.val = 16.0 * ft + (friction / ft) * (ft - 1.0) / 2.0};
    RValue speed = {.val = movement_field(self, 0x110)};
    if (movement.compare(&speed, &limit, *combat_epsilon, 1) > 0)
        movement.write(self, *movement.speed, INT32_MIN, &limit);
    return 1;
}

static int try_enemy_movement(void *self, void *other) {
    double a, b;
    if (!combat_real_pair(self, other, *combat_size_slot, &a, &b) ||
        !isfinite(a) || !isfinite(b) || !(*combat_epsilon >= 0)) return 0;
    if (a - b > *combat_epsilon) {
        GRID_COUNT(contact_skips, 1);
        return 1;
    }
    void *globals = *movement.globals;
    double ft;
    if (!globals || !cinst_get_real_var(globals, *movement.ft, &ft) ||
        !(ft >= 0.0625 && ft <= 4.0) || *movement.motion_add < 0) return 0;
    const RValue *option = combat_lookup(globals, *movement.simplify);
    if (!option || (option->kind != 0 && option->kind != 13) ||
        (option->val != 0.0 && option->val != 1.0)) return 0;
#ifdef _WIN32
    void *saved = *movement.current_self;
    *movement.current_self = self;
#endif
    int done = movement_run(self, other, ft, option->val != 0);
#ifdef _WIN32
    *movement.current_self = saved;
#endif
    return done;
}
#endif
