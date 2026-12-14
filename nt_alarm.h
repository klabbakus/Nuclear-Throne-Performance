#ifndef NT_ALARM_H
#define NT_ALARM_H

/* ft_proc_alarms_for compensates for a runner tick by adding one to each
 * positive alarm. It does not fire alarms. Restrict this shortcut to the
 * iterator advance in that loop, after the game's first instance. */
enum { ALARM_SLOTS = 12 };
static struct {
    uintptr_t advance, code, code_end;
    PropertyTable properties;
    void (*write)(void *, int, int, RValue *);
    const int32_t *slot;
    MovementGetter getter;
    uintptr_t setter;
} alarm_dispatch;
static int disable_alarms;

static void install_alarms(const CombatImage *img, uintptr_t next) {
#ifdef _WIN32
    const unsigned size=0x4c6, advance=0x3f6, read_id=0x244, write_id=0x3d7;
    const unsigned read=0x24d, truth=0x2d5, write=0x3e0;
    const uint32_t hash=0x929535fa;
#else
    const unsigned size=0x406, advance=0x34a, read_id=0x23c, write_id=0x312;
    const unsigned read=0x25e, truth=0x298, write=0x32b;
    const uint32_t hash=0x90dda912;
#endif
    if (disable_alarms) return;
    uintptr_t *entry = combat_entry(img, "gml_Script_ft_proc_alarms_for", size, hash);
    if (!entry || combat_ref(*entry, advance) != next ||
        combat_ref(*entry, truth) != (uintptr_t)step_dispatch.truth ||
        !combat_in(combat_ref(*entry, write), 1, img->code, img->code_end) ||
        !resolve_getters(img, combat_ref(*entry, read), &alarm_dispatch.properties)) return;
    alarm_dispatch.code = img->code;
    alarm_dispatch.code_end = img->code_end;
    alarm_dispatch.write = (void *)combat_ref(*entry, write);
    uintptr_t slot = combat_ref(*entry, read_id);
    if (slot != combat_ref(*entry, write_id)) return;
    alarm_dispatch.slot = combat_slot(img, slot, "alarm");
    if (alarm_dispatch.slot) alarm_dispatch.advance = *entry + advance;
}

static int alarm_code(uintptr_t fn, size_t size, uint32_t hash) {
    return combat_in(fn, size, alarm_dispatch.code, alarm_dispatch.code_end) &&
           combat_fingerprint(fn, size) == hash;
}

/* The getter and setter are registered after library load. Check both
 * wrappers and the underlying indexed accessors before reading +0x138. */
static int alarm_bind(MovementGetter getter, uintptr_t setter) {
    uintptr_t get = (uintptr_t)getter;
#ifdef _WIN32
    if (!alarm_code(get, 0x2e, 0x2a940742) ||
        !alarm_code(combat_ref(get, 0x1a), 0x16, 0xdc524157) ||
        !alarm_code(setter, 0x5d, 0xd591b808) ||
        !alarm_code(combat_ref(setter, 0x50), 0x11, 0x41e3cce4)) return 0;
#else
    if (!alarm_code(get, 0x24, 0x58fc6362) ||
        !alarm_code(combat_ref(get, 0x18), 0x15, 0x75e181ef) ||
        !alarm_code(setter, 0x4e, 0x2a1482fa) ||
        !alarm_code(combat_ref(setter, 0x44), 0x10, 0xa10d304f)) return 0;
#endif
    /* Both runners use real > 0.5. The getter always returns an integer. */
    RValue zero = {0}, one = {.val=1}, negative = {.val=-1};
    if (step_dispatch.truth(&zero) || step_dispatch.truth(&negative) ||
        !step_dispatch.truth(&one)) return 0;
    alarm_dispatch.getter = getter;
    alarm_dispatch.setter = setter;
    return 1;
}

static int alarm_ready(int id) {
    uintptr_t p = property_entry(&alarm_dispatch.properties, id);
    if (!p) return 0;
    MovementGetter get = *(const MovementGetter *)p;
    if (!get) return 0;
    uintptr_t set = *(const uintptr_t *)(p + 8);
    return (get == alarm_dispatch.getter && set == alarm_dispatch.setter) ||
           alarm_bind(get, set);
}

static inline const int32_t *alarm_values(void *self) {
    return (const int32_t *)((const uint8_t *)self + 0x138);
}

/* In verification mode let YYC update every timer and check the resulting
 * twelve integers when the same loop comes back for its next instance. */
static uint8_t alarm_verify_next(SWithIterator *it, void **self) {
    static SWithIterator *pending;
    static void *instance;
    static int32_t expected[ALARM_SLOTS];
    if (it == pending && *self == instance) {
        GRID_COUNT(alarm_checked, 1);
        if (memcmp(expected, alarm_values(*self), sizeof(expected))) {
            nt_log(NT_LOG_TAG " VERIFY MISMATCH alarm update\n");
        }
    }
    pending = NULL;
    if (!iter_next(it, self)) return 0;
    if (*(const int32_t *)((const uint8_t *)*self + 0x7c) != 1) return 1;
    const int32_t *values = alarm_values(*self);
    for (int k = 0; k < ALARM_SLOTS; ++k) {
        if (values[k] == INT32_MAX) return 1;
        expected[k] = values[k] + (values[k] > 0);
    }
    pending = it;
    instance = *self;
    return 1;
}

static __attribute__((noinline)) uint8_t alarm_next(SWithIterator *it, void **self) {
    int id = *alarm_dispatch.slot;
    if (!alarm_ready(id)) return iter_next(it, self);
    if (g_verify_instnum) return alarm_verify_next(it, self);
    while (iter_next(it, self)) {
        if (*(const int32_t *)((const uint8_t *)*self + 0x7c) != 1) return 1;
        GRID_COUNT(alarm_scanned, 1);
        const int32_t *values = alarm_values(*self);
        for (int k = 0; k < ALARM_SLOTS; ++k) {
            if (values[k] <= 0) continue;
            /* Add in double, including INT32_MAX. Keep the runner's integer
             * conversion, write checks and setter in ascending slot order. */
            RValue incremented = {.val = (double)values[k] + 1.0};
            alarm_dispatch.write(*self, id, k, &incremented);
            GRID_COUNT(alarm_writes, 1);
        }
    }
    return 0;
}
#endif
