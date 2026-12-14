#ifndef NT_BLOOM_H
#define NT_BLOOM_H

/* Four scrDrawBloom loops draw one sprite per ordinary instance. Keep the
 * first draw, iterator setup, blend modes and renderer under game control. */
enum { BLOOM_LOOPS = 4, BLOOM_FIELDS = 8 };
typedef void (*BloomDraw)(void *, int, float, float, float, float, float, float, uint32_t, float);
static struct {
    uintptr_t advance[BLOOM_LOOPS], code, end;
    PropertyTable properties;
    const int32_t *slot[BLOOM_FIELDS];
    MovementGetter getter[BLOOM_FIELDS];
    BloomDraw draw;
} bloom;
static int disable_bloom;

static void install_bloom(const CombatImage *img, uintptr_t next) {
#ifdef _WIN32
    const unsigned advance[] = {0xe9f7, 0xf5d7, 0x12dd7, 0x141d7};
    const unsigned draws[] = {0xe9b6, 0xf596, 0x12d96, 0x14196};
    const unsigned fields[] = {0xe6a5, 0xe6ec, 0xe733, 0xe77a, 0xe7c1, 0xe809, 0xe851, 0xe899};
    const unsigned read = 0xe6b1;
    const uint32_t hash = 0x40784b86;
#else
    const unsigned advance[] = {0x16d0a, 0x17f74, 0x1d62a, 0x1f544};
    const unsigned draws[] = {0x16ca9, 0x17f13, 0x1d5c9, 0x1f4e3};
    const unsigned fields[] = {0x167cc, 0x16826, 0x16880, 0x168da, 0x16934, 0x16989, 0x169e3, 0x16a3d};
    const unsigned read = 0x167ec;
    const uint32_t hash = 0xe1a53a75;
#endif
    const char *names[] = {"sprite_index", "x", "y", "image_xscale", "image_yscale",
                           "image_angle", "image_blend", "image_alpha"};
    if (disable_bloom) return;
    uintptr_t *entry = combat_entry(img, "gml_Script_scrDrawBloom", advance[3], hash);
    if (!entry || !resolve_getters(img, combat_ref(*entry, read), &bloom.properties)) return;
    uintptr_t draw = combat_ref(*entry, draws[0]);
    if (!combat_in(draw, 1, img->code, img->code_end)) return;
    for (unsigned i = 0; i < BLOOM_LOOPS; ++i)
        if (combat_ref(*entry, advance[i]) != next || combat_ref(*entry, draws[i]) != draw) return;
    for (unsigned i = 0; i < BLOOM_FIELDS; ++i) {
        bloom.slot[i] = combat_slot(img, combat_ref(*entry, fields[i]), names[i]);
        if (!bloom.slot[i]) return;
    }
    bloom.draw = (BloomDraw)draw;
    bloom.code = img->code;
    bloom.end = img->code_end;
    for (unsigned i = 0; i < BLOOM_LOOPS; ++i) bloom.advance[i] = *entry + advance[i];
}

/* The renderer does not dispatch script callbacks inside these loops.
 * Check the live property bindings once per loop, never cache field values. */
static int bloom_ready(void) {
#ifdef _WIN32
    static const unsigned lengths[] = {33, 27, 27, 27, 27, 27, 30, 27};
    static const uint32_t hashes[] = {0x462cd457, 0x8eec9a1e, 0x3770e902, 0x2b4f96ca,
                                      0x2f7793ae, 0xa0b1d412, 0x64b50f01, 0x31f28bf6};
#else
    static const unsigned lengths[] = {32, 26, 26, 26, 26, 26, 25, 26};
    static const uint32_t hashes[] = {0x242d268f, 0x73040235, 0x51182ab1, 0xc1349d39,
                                      0x28c6e245, 0xb19500c1, 0x1bf31001, 0xac37174d};
#endif
    for (unsigned i = 0; i < BLOOM_FIELDS; ++i) {
        uintptr_t p = property_entry(&bloom.properties, *bloom.slot[i]);
        if (!p) return 0;
        MovementGetter get = *(const MovementGetter *)p;
        if (!get) return 0;
        if (get == bloom.getter[i]) continue;
        if (!combat_in((uintptr_t)get, lengths[i], bloom.code, bloom.end) ||
            combat_fingerprint((uintptr_t)get, lengths[i]) != hashes[i]) return 0;
        bloom.getter[i] = get;
    }
    return 1;
}

static inline int bloom_draw(void *self) {
    const uint8_t *base = self;
    if (*(const int32_t *)(base + 0x7c) != 1) return 0;
    int sprite = *(const int32_t *)(base + 0xc4);
    if (sprite < 0) return 0;
    bloom.draw(self, sprite, -1.0f, movement_field(self, 0xf4), movement_field(self, 0xf8),
               (float)(2.0 * movement_field(self, 0xe0)), (float)(2.0 * movement_field(self, 0xe4)),
               movement_field(self, 0xe8), *(const uint32_t *)(base + 0xf0),
               (float)(0.1 * movement_field(self, 0xec)));
    return 1;
}

static __attribute__((noinline)) uint8_t bloom_next(SWithIterator *it, void **self) {
    if (!bloom_ready()) return iter_next(it, self);
    while (iter_next(it, self))
        if (!bloom_draw(*self)) return 1;
    return 0;
}
#endif
