#ifndef NT_YYC_H
#define NT_YYC_H

#include <stdint.h>
#include <string.h>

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

#endif
