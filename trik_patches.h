#ifndef TRIK_PATCHES_H
#define TRIK_PATCHES_H

/* Record the exact bytes that we change so cleanup can return ownership
 * to the runner. Includes YYC handler slots and the optional mouse fix. */
typedef struct {
    void *site;
    size_t size;
    unsigned char before[16], after[16];
} TrikPatch;
static TrikPatch trik_patches[40];
static unsigned trik_count;
static int trik_failed;

static int trik_write(void *site, const void *bytes, size_t size) {
    DWORD old;
    if (!VirtualProtect(site, size, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy(site, bytes, size);
    FlushInstructionCache(GetCurrentProcess(), site, size);
    VirtualProtect(site, size, old, &old);
    return 1;
}

static int trik_patch(void *site, const void *bytes, size_t size) {
    if (trik_count < ARRAYSIZE(trik_patches) && size <= sizeof trik_patches[0].before) {
        TrikPatch *p = &trik_patches[trik_count];
        p->site = site;
        p->size = size;
        memcpy(p->before, site, size);
        memcpy(p->after, bytes, size);
        if (trik_write(site, bytes, size)) {
            ++trik_count;
            return 1;
        }
    }
    trik_failed = 1;
    return 0;
}

static int trik_restore(void) {
    /* Never unload code if another patch has chained onto one of our hooks. */
    for (unsigned i = 0; i < trik_count; ++i) {
        TrikPatch *p = &trik_patches[i];
        if (memcmp(p->site, p->after, p->size)) return 0;
    }
    while (trik_count) {
        TrikPatch *p = &trik_patches[trik_count - 1];
        if (!trik_write(p->site, p->before, p->size)) return 0;
        --trik_count;
    }
    return 1;
}

#endif
