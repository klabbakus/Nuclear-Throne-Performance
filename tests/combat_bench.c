/* Only for the native executable checked by make bench-combat. Run after the
 * patch constructor, before main or game initialization. Exercise the real YYC
 * events, variable resolver and comparisons with controlled instance maps.
 * Use the real property getters, speed setter and motion_add. Only the
 * @@Other@@ lookup is simulated. No world or graphics context is required. */
#include "../nt_fastcol.c"
#include <assert.h>
#include <time.h>

enum { N = 1024, CALLS = 256 * N, SAMPLES = 8 };
typedef struct {
    uint8_t raw[640];
    YYVarsMap map;
    YYVarBucket buckets[16];
    RValue rv[9];
} Fixture;
static Fixture fixtures[N+1];
static GMHashNode nodes[N];
static GMHashBucket hash_table[N];
static void *vtable[] = {NULL, NULL, (void *)0x21079d0};
/* The runner reads object flags at +0x80 when velocity changes. */
static void *parent[32] = {"EnemyBullet1", NULL}, *child[32] = {"EnemyBullet2", parent};
static void *species[4][32] = {{"a"}, {"b"}, {"c"}, {"d"}};
static unsigned motions;
static uint64_t motion_order;

static void get_other(RValue *result, Fixture *self, Fixture *other) {
    (void)self;
    *result = (RValue){.val = 100000 + (other - fixtures)};
}

static double last_direction, last_force;
static unsigned speed_writes;
typedef void (*MotionFn)(RValue *, Fixture *, Fixture *, int, RValue *);

static void *builtins[6];

static void record_motion(RValue *result, Fixture *self, Fixture *other, int argc, RValue *args) {
    assert(*movement.active == &builtins[3]);
    assert(result->kind == 5 && result->val == 0);
    assert(argc == 2 && args[0].kind == 0 && args[1].kind == 0);
    last_direction = args[0].val;
    last_force = args[1].val;
    ((MotionFn)0x215a8e0)(result, self, other, argc, args);
    ++motions;
    motion_order = motion_order * 31 + (self - fixtures) * N + (other - fixtures);
}

static void *builtins[6] = {NULL, get_other, NULL, NULL, record_motion, NULL};
#define INT_AT(p) (*(int32_t *)(uintptr_t)(p))
#define PTR_AT(p) (*(void **)(uintptr_t)(p))

#define FLOAT_AT(s, off) (*(float *)((s)->raw + (off)))

static int set_speed(Fixture *s, int index, const RValue *value) {
    typedef int (*SpeedFn)(Fixture *, int, const RValue *);
    assert(index == INT32_MIN && value->kind == 0);
    ++speed_writes;
    return ((SpeedFn)0x2197d30)(s, index, value);
}

static void setup(void) {
    memset(fixtures, 0, sizeof(fixtures));
    INT_AT(0x33b9760) = 9;
    PTR_AT(0x33b9778 + 5*32) = (void *)0x2197100; /* x */
    PTR_AT(0x33b9778 + 6*32) = (void *)0x2197120; /* y */
    PTR_AT(0x33b9778 + 7*32) = (void *)0x2197240; /* friction */
    PTR_AT(0x33b9778 + 8*32) = (void *)0x2197220; /* speed */
    PTR_AT(0x33b9780 + 8*32) = set_speed;
    INT_AT(0x33b9788 + 8*32) = 1;
    INT_AT(0x329b338) = 0; /* simplifyEnemyCollisions */
    INT_AT(0x328e008) = 1; /* g_ft */
    INT_AT(combat_size_slot) = 2;
    INT_AT(combat_team_slot) = 3;
    INT_AT(0x328ded8) = 4; /* g_current_frame */
    INT_AT(0x329e0c8) = 5; /* x */
    INT_AT(0x329e0d8) = 6; /* y */
    INT_AT(0x329e228) = 7; /* friction */
    INT_AT(0x329e238) = 8; /* speed */
    INT_AT(0x32b03e8) = 0; /* @@Other@@ */
    INT_AT(0x32b06b8) = 1; /* motion_add */
    PTR_AT(0x33bd790) = builtins;
    PTR_AT(0x35f9ed0) = &fixtures[N];
    INT_AT(ADDR_G_INSTHASH_MASK) = N-1;
    PTR_AT(ADDR_G_INSTHASH_BUCKETS) = hash_table;
    for (int i = 0; i <= N; ++i) {
        Fixture *s = &fixtures[i];
        PTR_AT(s) = vtable;
        PTR_AT(s->raw + 0x48) = &s->map;
        INT_AT(s->raw + 0x7c) = 1;
        s->map = (YYVarsMap){16, 9, 15, 12, s->buckets};
        for (int k = 0; k < 9; ++k)
            s->buckets[k+1] = (YYVarBucket){.val = &s->rv[k], .key = k+1};
        s->rv[1].val = s->rv[3].val = s->rv[4].val = s->rv[6].val = s->rv[8].val = 1;
        FLOAT_AT(s, 0xf4) = (float)(i % 32);
        FLOAT_AT(s, 0xf8) = (float)(i / 32);
        FLOAT_AT(s, 0x114) = 0.1f;
        if (i == N) break;
        nodes[i] = (GMHashNode){.key = 100000 + i, .val = s};
        hash_table[(100000+i) & (N-1)].head = &nodes[i];
        INT_AT(s->raw + 0xb8) = 4;
    }
}

static void check_movement(void) {
    Fixture *a = fixtures, *b = fixtures + 1, *g = fixtures + N;
    const double rates[] = {0.25, 0.5, 0.75, 1, 1.25, 2, 0.3333333333333333};
    const double sizes[] = {0, 0.000009, 0.000011, -1, 1};
    const double speeds[] = {-3, 0, 3.99999, 4, 4.000011, 8, 15, 20, 64};
    unsigned clamps = 0, cases = 0;
    assert(movement.active == (void **)0x33bd840 && movement.builtins == (void **)0x33bd790);
    *movement.active = builtins; /* Outer call must survive both dispatch paths. */
    PTR_AT(a->raw + 0x90) = species[0];
    PTR_AT(b->raw + 0x90) = species[1];
    for (unsigned i = 0; i < 7*5*9*2*32; ++i) {
        double ft = rates[i%7], initial = speeds[i/35%9];
        g->rv[0] = (RValue){.kind = i & 1 ? 13 : 0, .val = i/315%2};
        g->rv[1].val = ft;
        a->rv[2].val = 1 + sizes[i/7%5];
        b->rv[2].val = 1;
        FLOAT_AT(a, 0xf4) = (int)(i%31) - 15.5;
        FLOAT_AT(a, 0xf8) = (int)(i%61) * 0.325 - 10;
        FLOAT_AT(b, 0xf4) = i%17 ? 7.7 : FLOAT_AT(a, 0xf4);
        FLOAT_AT(b, 0xf8) = i%17 ? -0.5 : FLOAT_AT(a, 0xf8);
        FLOAT_AT(a, 0x114) = (i%37) * 0.031;
        FLOAT_AT(a, 0x110) = initial;
        FLOAT_AT(a, 0x120) = (float)initial;
        FLOAT_AT(a, 0x124) = 0;
        uint8_t before[640], expected[640];
        memcpy(before, a->raw, sizeof(before));
        motions = speed_writes = 0;
        original_enemy_contact(a, b);
        memcpy(expected, a->raw, sizeof(expected));
        double speed = FLOAT_AT(a, 0x110), dir = last_direction, force = last_force;
        unsigned calls = motions, writes = speed_writes;
        clamps += writes;
        memcpy(a->raw, before, sizeof(before));
        motions = speed_writes = 0;
        last_direction = last_force = 0;
        assert(try_enemy_movement(a, b));
        assert(*movement.active == builtins);
        if (calls != motions || writes != speed_writes || memcmp(expected, a->raw, sizeof(expected)) ||
            (calls && (memcmp(&dir, &last_direction, 8) || memcmp(&force, &last_force, 8)))) {
            fprintf(stderr, "Movement mismatch at %u ft %.17g, calls %u/%u, writes %u/%u, "
                    "speed %.17g/%.17g, dir %.17g/%.17g, force %.17g/%.17g\n",
                    i, ft, calls, motions, writes, speed_writes, speed, FLOAT_AT(a, 0x110),
                    dir, last_direction, force, last_force);
            abort();
        }
        ++cases;
    }
    assert(clamps > 0);
    a->rv[2].val = b->rv[2].val;
    motions = speed_writes = 0;
    g->rv[1].val = 0;
    assert(!try_enemy_movement(a, b));
    g->rv[1].val = 1;
    g->rv[0].kind = 5;
    assert(!try_enemy_movement(a, b));
    g->rv[0] = (RValue){0};
    assert(movement.direct_speed && movement.direct_friction);
    /* Changing the registered getter after warmup must invalidate the shortcut. */
    PTR_AT(0x33b9778 + 8*32) = movement.direct_friction;
    assert(!try_enemy_movement(a, b));
    PTR_AT(0x33b9778 + 8*32) = movement.direct_speed;
    builtins[4] = NULL;
    assert(!try_enemy_movement(a, b));
    builtins[4] = record_motion;
    *movement.builtins = NULL;
    assert(!try_enemy_movement(a, b));
    *movement.builtins = builtins;
    assert(*movement.active == builtins);
    *movement.active = NULL;
    INT_AT(0x33b9760) = 8; /* speed getter unavailable */
    assert(!try_enemy_movement(a, b));
    assert(!motions && !speed_writes);
    fprintf(stderr, "Matched %u contact events with %u speed clamps\n", cases, clamps);
}

static double cpu_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return 1e9 * t.tv_sec + t.tv_nsec;
}

static double batch(CombatEvent fn, int bullet) {
    motions = 0;
    motion_order = 0;
    for (unsigned i = 0; i < N; ++i) {
        memset(fixtures[i].raw + 0x10c, 0, 0x1c);
        FLOAT_AT(&fixtures[i], 0x114) = 0.1f;
    }
    double start = cpu_ns();
    for (unsigned i = 0; i < CALLS; i++) {
        unsigned a = i & (N-1), b = ((i*173+31) & (N-1)) ^ (a >> 8);
        if (bullet) { a &= ~1u; b |= 1u; }
        fn(&fixtures[a], &fixtures[b]);
    }
    return (cpu_ns() - start) / CALLS;
}

static int compare_times(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *sample) {
    qsort(sample, SAMPLES, sizeof(double), compare_times);
    return (sample[SAMPLES/2-1] + sample[SAMPLES/2]) * 0.5;
}

/* Run the actual YYC loop on both sides. Disabling only the alarm return
 * address keeps object enumeration and the engine setter identical. */
static void check_alarms(void) {
    typedef RValue *(*Script)(void *, void *, RValue *, int, RValue **);
    Script run = (Script)0xfde160;
    uintptr_t advance = alarm_dispatch.advance;
    assert(advance == 0xfde4aa && (uintptr_t)alarm_dispatch.slot == 0x329e268);
    INT_AT(0x33b9760) = 10;
    INT_AT(alarm_dispatch.slot) = 9;
    PTR_AT(0x33b9778 + 9*32) = (void *)0x2197330;
    PTR_AT(0x33b9780 + 9*32) = (void *)0x2197df0;
    INT_AT(0x33b9788 + 9*32) = 1;
    assert(alarm_ready(9) && !alarm_ready(10) && !alarm_ready(-1));
    PTR_AT(0x33b9778 + 9*32) = (void *)0x2197100;
    assert(!alarm_ready(9));
    PTR_AT(0x33b9778 + 9*32) = (void *)0x2197330;
    PTR_AT(0x33b9780 + 9*32) = set_speed;
    assert(!alarm_ready(9));
    PTR_AT(0x33b9780 + 9*32) = (void *)0x2197df0;
    assert(alarm_ready(9));

    enum { TYPE=197 };
    RValue type = {.kind=15, .i64=INT64_C(0x100000000000000) + TYPE};
    RValue *args[] = {&type};
    g_obj_by_id[TYPE] = species[0];
    int32_t before[N][ALARM_SLOTS], expected[N][ALARM_SLOTS];
    const int32_t values[] = {INT32_MIN, -2, -1, 0, 1, 2, 99, INT32_MAX-1, INT32_MAX};
    for (int i = 0; i < N; ++i) {
        Fixture *s = &fixtures[i];
        PTR_AT(s->raw + 0x90) = species[0];
        INT_AT(s->raw + 0xc0) = TYPE;
        if (i % 23 == 0) INT_AT(s->raw + 0xb8) = 5; /* marked */
        objvec_push(&g_obj_vecs[TYPE], s);
        for (int k = 0; k < ALARM_SLOTS; ++k)
            before[i][k] = values[(i+k) % 9];
    }
    double timings[2][SAMPLES];
    for (int trial = -2; trial < 2*SAMPLES; ++trial) {
        int fast = trial == -1 || trial%4 == 1 || trial%4 == 2;
        alarm_dispatch.advance = fast ? advance : 0;
        for (int i = 0; i < N; ++i) {
            if (trial >= 0) {
                for (int k = 0; k < ALARM_SLOTS; ++k)
                    before[i][k] = k == 1 && i%3 == 0 ? 1 : -1;
            }
            memcpy(fixtures[i].raw + 0x138, before[i], sizeof(before[i]));
        }
        RValue result = {.kind=5};
        int repeats = trial < 0 ? 1 : 64;
        double start = cpu_ns();
        for (int j = 0; j < repeats; ++j)
            run(fixtures, fixtures+1, &result, 1, args);
        if (trial >= 0) timings[fast][trial/2] = (cpu_ns()-start)/(N*repeats);
        assert(result.kind == 5);
        for (int i = 0; i < N; ++i) {
            const int32_t *actual = alarm_values(&fixtures[i]);
            if (trial == -2) memcpy(expected[i], actual, sizeof(expected[i]));
            else if (trial == -1) assert(!memcmp(expected[i], actual, sizeof(expected[i])));
            else assert(actual[1] == (i%3 ? -1 : (i%23 ? 1+repeats : 1)));
        }
    }
    alarm_dispatch.advance = advance;
    fprintf(stderr, "Matched %d alarm slots, sparse fixture original %.2f ns, patched %.2f ns per entry\n",
            N * ALARM_SLOTS, median(timings[0]), median(timings[1]));
}

static unsigned bloom_calls;
static void check_draw(void *self, int sprite, float frame, float x, float y, float sx,
                       float sy, float angle, uint32_t blend, float alpha) {
    assert(self == &fixtures[bloom_calls++]);
    RValue rv[BLOOM_FIELDS] = {0};
    for (int i = 0; i < BLOOM_FIELDS; ++i)
        bloom.getter[i](self, INT32_MIN, &rv[i]);
    double (*real)(RValue *) = (void *)0x21a3190;
    assert(sprite == (int)real(&rv[0]) && frame == -1.0f);
    assert(x == rv[1].val && y == rv[2].val);
    assert(sx == (float)(rv[3].val * 2) && sy == (float)(rv[4].val * 2));
    assert(angle == rv[5].val && blend == (uint32_t)rv[6].val);
    assert(alpha == (float)(rv[7].val * 0.1));
}

static void check_bloom(void) {
    const uintptr_t getters[] = {0x21975a0, 0x2197100, 0x2197120, 0x21977c0,
                                 0x21977e0, 0x2197800, 0x2197840, 0x2197820};
    assert((uintptr_t)bloom.draw == 0x2138f10 && bloom.advance[0] == 0x12d225a);
    INT_AT(0x33b9760) = 10 + BLOOM_FIELDS;
    for (int i = 0; i < BLOOM_FIELDS; ++i) {
        INT_AT(bloom.slot[i]) = i + 10;
        PTR_AT(0x33b9778 + (i+10)*32) = (void *)getters[i];
    }
    assert(bloom_ready());
    void *list[N+1] = {0}, *self = NULL;
    for (int i = 0; i < N; ++i) {
        Fixture *s = &fixtures[i];
        list[N-i] = s;
        INT_AT(s->raw + 0xc4) = i;
        FLOAT_AT(s, 0xe0) = -0.75f + i / 137.0f;
        FLOAT_AT(s, 0xe4) = 0.3f + i / 99.0f;
        FLOAT_AT(s, 0xe8) = i / 4.0f;
        FLOAT_AT(s, 0xec) = i / 1023.0f;
        INT_AT(s->raw + 0xf0) = 0xffffff - 13*i;
    }
    BloomDraw original = bloom.draw;
    bloom.draw = check_draw;
    SWithIterator it = {.buf=list, .cur=list+N+1};
    assert(!bloom_next(&it, &self) && bloom_calls == N && it.cur == list);
    it.cur = list+N+1;
    PTR_AT(0x33b9778 + 10*32) = (void *)getters[1];
    assert(bloom_next(&it, &self) && self == &fixtures[0]);
    PTR_AT(0x33b9778 + 10*32) = (void *)getters[0];
    assert(bloom_ready());
    INT_AT(fixtures[1].raw + 0xc4) = -1;
    INT_AT(fixtures[2].raw + 0x7c) = 0;
    assert(bloom_next(&it, &self) && self == &fixtures[1]);
    assert(bloom_next(&it, &self) && self == &fixtures[2] && bloom_calls == N);
    bloom.draw = original;
    fprintf(stderr, "Matched %u bloom draws against native getters and checked fallbacks\n", bloom_calls);
}

__attribute__((constructor)) static void bench_events(void) {
    assert(original_bullet_hit && original_enemy_contact);
    setup();
    assert(movement.globals);
    check_bloom();
    setup();
    check_alarms();
    setup();
    check_movement();
    setup();
    const char *names[] = {"same-team EB2", "mixed crowd", "one species", "equal sizes, mixed species"};
    for (int m = 0; m < 4; ++m) {
        for (int i = 0; i < N; i++) {
            fixtures[i].rv[2].val = m == 1 ? 1 + (i % 4) : 1;
            PTR_AT(fixtures[i].raw + 0x90) = m == 0 && !(i & 1) ? child : species[m == 2 ? 0 : i%4];
        }
        CombatEvent events[] = {m ? original_enemy_contact : original_bullet_hit,
                                m ? combat_enemy_contact : combat_bullet_hit};
        batch(events[0], m == 0);
        uint8_t positions[N][0x1c];
        for (int i = 0; i < N; i++) memcpy(positions[i], fixtures[i].raw + 0x10c, 0x1c);
        uint64_t expected_order = motion_order;
        unsigned expected = motions;
        assert(expected == (m == 0 ? 0 : m == 1 ? CALLS * 5 / 8 : CALLS));
        double sample[2][SAMPLES];
        for (int i = 0; i < 2*SAMPLES; i++) {
            int fast = i % 4 == 1 || i % 4 == 2;
            sample[fast][i/2] = batch(events[fast], m == 0);
            assert(motions == expected && motion_order == expected_order);
            for (int j = 0; j < N; ++j)
                assert(!memcmp(positions[j], fixtures[j].raw + 0x10c, 0x1c));
        }
        fprintf(stderr, "%-28s original %6.2f ns   patched %6.2f ns   motion_add %u/%d\n",
                names[m], median(sample[0]), median(sample[1]), expected, CALLS);
    }
    _exit(0);
}
