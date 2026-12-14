/* Only run via make test-bbox against the hash-checked Linux runner. Compare
 * both implementations before game initialization, without creating a room. */
#include "../nt_fastcol.c"
#include <assert.h>

__attribute__((constructor))
static void check_native_bounds(void) {
    assert(g_bbox_fast.orig_compute_bbox && bbox_symbols_ready());
    _Alignas(16) uint8_t sprite[512] = {0}, native[1024] = {0}, patched[1024];
    void *sprites[] = {NULL, sprite};
    *(int32_t *)ADDR_G_SPRITE_COUNT = 2;
    *(void ***)ADDR_G_SPRITE_ARRAY = sprites;
    const float bounds[] = {2, 3, 10, 15};
    memcpy(sprite + 0x90, bounds, sizeof(bounds));
    *(int32_t *)(sprite + 0xac) = 4;
    *(int32_t *)(sprite + 0xb0) = 5;
    *(int32_t *)(native + 0xc4) = 1;
    *(int32_t *)(native + 0x194) = -1;

    /* Exercise rotation, flipped and zero scales, fractional coordinates,
     * precise masks, dirty flags and both compatibility modes. */
    for (int i = 0; i < 12000; ++i) {
        *(uint8_t *)ADDR_G_COLLISION_COMPAT_MODE = (i >> 1) & 1;
        *(int32_t *)(sprite + 0xd4) = (i >> 2) & 1;
        *(uint32_t *)(native + 0xb8) = 0x208;
        *(float *)(native + 0xe0) = (i % 21 - 10) * 0.375f;
        *(float *)(native + 0xe4) = (i % 13 - 6) * 0.25f;
        *(float *)(native + 0xe8) = (i & 1) ? (i % 1001 - 500) * 0.324f : 0;
        *(float *)(native + 0xf4) = (i % 199 - 88) * 0.21f;
        *(float *)(native + 0xf8) = (i % 137 - 55) * 0.101f;
        memcpy(patched, native, sizeof(native));
        g_bbox_fast.orig_compute_bbox(native, 0);
        hook_compute_bbox(patched, 0);
        if (memcmp(native, patched, sizeof(native))) {
            fprintf(stderr, "Native ComputeBBox mismatch in case %d\n", i);
            _exit(1);
        }
    }
    fprintf(stderr, "PASS: 12000 matching native ComputeBBox cases\n");
    _exit(0);
}
