/* Exercise the actual bridge lookup and installer in a private PE image.
 * Only the OS, mod registry and native tree rebuild are simulated. */
#include <assert.h>
#include <stdint.h>
#include <sys/mman.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static unsigned char *image;
static unsigned rebuilds;
static int registered, reject_once;
static int protect(void *site, size_t size, DWORD mode, DWORD *old) {
    (void)site; (void)size; (void)mode;
    if (reject_once) { reject_once = 0; return 0; }
    *old = PAGE_EXECUTE_READ;
    return 1;
}
#define GetModuleHandleA(name) ((HMODULE)image)
#define GetModuleFileNameA(m,p,n) snprintf(p,n,"nuclearthrone.exe")
#define GetEnvironmentVariableA(n,b,s) 0
#define VirtualProtect protect
#define VirtualAlloc(addr,n,type,mode) malloc(n)
#define VirtualFree(addr,n,type) free(addr)
static int flush_ok(void) { return 1; }
#define FlushInstructionCache(process,site,n) flush_ok()
static void rebuild(uint8_t reset);
#define TRIK_REBUILD_CALL(fn) rebuild(0)
#include "../nt_fastcol.c"
#include "../trik_bridge.h"
#include "win_image.h"

static RValue *exists(void *self, void *other, RValue *r, int n, RValue **args) {
    *r = (RValue){.kind=13, .val=registered};
    return r;
}
static double query(const char *mod, const char *script) {
    const char *type = "mod";
    RValue a = {.ptr=&type,.kind=1}, b = {.ptr=&mod,.kind=1}, c = {.ptr=&script,.kind=1};
    RValue *args[] = {&a, &b, &c}, r;
    return trik_query(NULL, NULL, &r, 3, args)->val;
}
static void *no_events(void *obj, int type, int id) { return NULL; }
static void rebuild(uint8_t reset) {
    assert(!reset);
    ++rebuilds;
}
int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    PEImage img;
    read_image(argv[1], &img, 1);
    trik_register_bridge();
    assert(original_script_exists && !trik_active && !trik_count && !g_tramp_page);
    free((void *)original_script_exists);
    original_script_exists = exists;
    assert(query("trik mode","trik_enable_v1") == 0);
    assert(query("trik mode","trik_disable_v1") == 0);
    registered = 1;
    assert(query("allskills","trik_enable_v1") == 1);
    assert(query("trik mode","init") == 1);
    assert(!trik_active && !trik_count && !g_tramp_page && !rebuilds);
    nt_resolve_addrs_win(&g_a);
    assert(g_a.rebuild_all_rtrees && ADDR_G_OBJHASH_PTR);
    /* Keep the native routine's fingerprint intact, intercept the actual call. */
    static _Alignas(16) uint8_t obj[512], tree[128];
    *(int *)(obj + 0x94) = 7;
    CListNode direct = {0}, rec = {0};
    *cobj_head(obj) = *cobj_tail(obj) = &direct;
    *cobj_rec_head(obj) = *cobj_rec_tail(obj) = &rec;
    *cobj_count(obj) = *cobj_rec_count(obj) = 1;
    GMHashNode node = {.val=obj,.key=7};
    GMHashBucket bucket = {&node,&node};
    GMObjHash hash = {&bucket,0};
    *(GMObjHash **)ADDR_G_OBJHASH_PTR = &hash;
    size_t size = img.image_end - img.base;
    unsigned char *original = malloc(size);
    memcpy(original, image, size);
    if (argc == 3) {
        reject_once = 1;
        assert(query("trik mode","trik_enable_v1") == 1);
        assert(!trik_active && !trik_count && !trik_failed && !rebuilds);
        assert(!memcmp(original, image, size));
        puts("PASS: failed activation restored all changes, retrying in the same process");
    }
    void **root = (void **)(tree + 0x20);
    *root = tree;
    for (unsigned cycle = 0; cycle < 3; ++cycle) {
        /* Change the room's instance between activations, reusing its object ID. */
        static _Alignas(16) uint8_t rooms[3][560];
        direct.inst = rec.inst = rooms[cycle];
        *(void **)(rooms[cycle] + 0x90) = obj;
        registered = 1;
        assert(query("trik mode","trik_enable_v1") == 2);
        assert(trik_active && trik_count && trik_grid && rebuilds == 2 * cycle + 1);
        assert(g_obj_vecs[7].len == 1 && g_obj_vecs[7].items[0] == rooms[cycle]);
        assert(recursive_index(7, rooms[cycle]) == 0);
        if (cycle) assert(recursive_index(7, rooms[cycle - 1]) == UINT32_MAX);
        assert(query("trik mode","trik_enable_v1") == 2 && rebuilds == 2 * cycle + 1);
        assert(rt_get_or_create_grid(tree) && *root == &g_sentinel_root);
        ADDR_COBJ_FIND_EVENT = (uintptr_t)no_events;
        register_obj_type(7, obj);
        assert(g_known_obj_cnt == 1 && g_obj_ptrs[7] == obj);
        BBoxCache *bc = bbox_cache_get(7);
        assert(bc && bc->count == 1 && bc->entries[0].inst == rooms[cycle]);
        *(uint32_t *)(rooms[cycle] + 0xb8) = 1;
        note_instance_marked(rooms[cycle]);
        assert(g_tracked_marked == 1);
        /* Cleanup may arrive after NTT removes the script from its registry. */
        registered = cycle % 2;
        assert(query("trik mode","trik_disable_v1") == 2);
        assert(!trik_active && !trik_count && !trik_grid && rebuilds == 2 * cycle + 2);
        assert(!g_obj_by_id[7] && !g_nodemap.slots && !g_tracked_marked && !g_marked_set.slots);
        assert(!g_known_obj_cnt && !g_obj_ptrs[7] && !g_col_mat[7][7]);
        assert(!g_tramp_page && !g_tramp_used && !bc->entries && !bc->cells.slots);
        assert(*root == tree && !memcmp(original, image, size));
        registered = 0;
        assert(query("trik mode","trik_enable_v1") == 0 && !trik_active);
    }
    free(original);
    munmap(image, size);
    puts("PASS: inactive bridge, opt-in, duplicate load, three room changes, unload and PE restoration");
}
