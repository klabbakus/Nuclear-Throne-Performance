/* Run the hash-checked Windows runner's own input handlers on x86-64 Linux.
 * No game startup, window or input devices. Only synthetic button transitions. */
#include <assert.h>
#include <sys/mman.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static unsigned char *image;
#define GetModuleHandleA(name) ((HMODULE)image)
/* Only the test image's weapon data lookups and action sink are simulated. */
enum { WEP_AUTO = 0xe2df00, WEP_TYPE = 0xe52b60, WEP_COST = 0xe30b00,
       WEP_RADS = 0xe4d7a0, FIRE = 0xbe5bd0 };
static int protect_text(void *site, size_t bytes, DWORD mode, DWORD *old) {
    size_t off = (unsigned char *)site - image;
    assert((off == 0x178faad && bytes == 8) ||
           (bytes == 16 && (off == WEP_AUTO || off == WEP_TYPE || off == WEP_COST ||
                            off == WEP_RADS || off == FIRE)));
    assert((off % 4096) + bytes <= 4096);
    int write = mode == PAGE_EXECUTE_READWRITE;
    assert(write || mode == PAGE_EXECUTE_READ);
    *old = write ? PAGE_EXECUTE_READ : PAGE_EXECUTE_READWRITE;
    return !mprotect(image + off - off % 4096, 4096, PROT_READ | (write ? PROT_WRITE : PROT_EXEC));
}
#define VirtualProtect protect_text
#define FlushInstructionCache(process, site, size) TRUE
#include "../nt_fastcol.c"

typedef void (__attribute__((ms_abi)) *Button)(int, int, int);
typedef void (__attribute__((ms_abi)) *Snapshot)(void);
typedef unsigned char (__attribute__((ms_abi)) *Check)(int, int);
typedef void (__attribute__((ms_abi)) *KeyDown)(int *, int, int);
typedef void (__attribute__((ms_abi)) *KeyUp)(int *);
typedef void (__attribute__((ms_abi)) *ResetMouse)(int);
static short __attribute__((ms_abi)) no_modifiers(int key) { (void)key; return 0; }
static int __attribute__((ms_abi)) cursor(POINT *p) { *p = (POINT){10, 10}; return 1; }

static void load_game(const char *file, PEImage *img) {
    FILE *f = fopen(file, "rb");
    assert(f);
    unsigned char head[4096];
    assert(fread(head, 1, sizeof head, f) == sizeof head);
    const IMAGE_DOS_HEADER *dos = (const void *)head;
    const IMAGE_NT_HEADERS64 *nt = (const void *)(head + dos->e_lfanew);
    size_t size = nt->OptionalHeader.SizeOfImage;
    image = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(image != MAP_FAILED);
    memcpy(image, head, sizeof head);
    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        assert((size_t)sec[i].VirtualAddress + sec[i].SizeOfRawData <= size);
        assert(!fseek(f, sec[i].PointerToRawData, SEEK_SET));
        assert(fread(image + sec[i].VirtualAddress, 1, sec[i].SizeOfRawData, f) == sec[i].SizeOfRawData);
    }
    fclose(f);
    assert(pe_parse_main_module(img));
    *(void **)(image + 0x1caa818) = no_modifiers;
    *(void **)(image + 0x1caa948) = cursor;
    image[0x22f0ba0] = 0; /* normal input, no state restore */
}

static void down(int b) { ((Button)(image + 0x178f9e0))(b, 10, 10); }
static void up(int b)   { ((Button)(image + 0x178fa80))(b, 10, 10); }

static void snapshot(void) {
    /* The outer runner clears per-step edge arrays before snapshot. */
    memset(image + 0x25de240, 0, 512);
    memset(image + 0x25de4d8, 0, 50);
    memset(image + 0x25de4a0, 0, 50);
    ((Snapshot)(image + 0x178f100))();
}

static void sample(unsigned held, unsigned pressed, unsigned released) {
    snapshot();
    for (int b = 1; b <= 5; b++) {
        unsigned mask = 1u << (b - 1);
        assert(((Check)(image + 0x16dcb90))(b, 0) == !!(held & mask));
        assert(((Check)(image + 0x16dcc00))(b, 0) == !!(pressed & mask));
        assert(((Check)(image + 0x16dcc30))(b, 0) == !!(released & mask));
    }
}

/* Isolated clicks, with release exactly on the boundary processed after
 * the snapshot. No sleeps or claim about the distribution of real clicks. */
static void phase_sweep(int patched) {
    int observed = 0;
    for (int offset = 0; offset < 100; ++offset) {
        int released = offset + 40 < 100;
        down(1);
        if (released) up(1);
        snapshot();
        observed += !!((Check)(image + 0x16dcc00))(1, 0);
        if (!released) up(1);
        sample(0, 0, released ? 0 : 1);
        sample(0, 0, 0);
    }
    printf("%s, 40 ms clicks at 100 ms per step, %d/100 phases detected\n",
           patched ? "Patched" : "Stock", observed);
    assert(observed == (patched ? 100 : 40));
}

static void check_keyboard(void) {
    int keys[] = {'W', 'A', 'S', 'D', 'E', ' ', 'Z'};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        int k = keys[i];
        ((int *)(image + 0x25de590))[k] = k; /* identity binding */
        ((KeyDown)(image + 0x178f840))(&k, 0, 0);
        ((KeyUp)(image + 0x178f960))(&k);
        sample(0, 0, 0);
        assert(!image[0x25de140 + k] && image[0x25de340 + k] && image[0x25de240 + k]);
        sample(0, 0, 0);
        assert(!image[0x25de340 + k] && !image[0x25de240 + k]);
    }
}

static void exercise(int patched) {
    sample(0, 0, 0);
    check_keyboard();
    phase_sweep(patched);
    down(1); up(1);
    ((ResetMouse)(image + 0x16dca50))(0);
    sample(0, 0, 0);
    for (int b = 1; b <= 5; b++) {
        unsigned bit = 1u << (b - 1);
        down(b); up(b);
        sample(0, patched ? bit : 0, bit);
        sample(0, 0, 0);
        down(b);
        sample(bit, bit, 0);
        sample(bit, 0, 0);
        up(b);
        sample(0, 0, bit);
        sample(0, 0, 0);
    }
    down(1); down(2); up(1);
    sample(2, patched ? 3 : 2, 1);
    up(2);
    sample(0, 0, 2);
    down(1); up(1); down(1); up(1);
    sample(0, patched ? 1 : 0, 1);
    sample(0, 0, 0);
    down(2); up(2); down(2);
    sample(2, 2, 2);
    up(2);
    sample(0, 0, 2);
    sample(0, 0, 0);
}

/* Test the actual scrKeyContNext and scrPlayerStepShootImpl scripts. Model
 * the caller's two comparisons (key_fire == 1 and key_fire == 2). The
 * synthetic player has a nonautomatic melee action and sufficient resources.
 * The outer player step, cooldown progression and effects are not simulated. */
typedef RValue *(__attribute__((ms_abi)) *Script)(void *, void *, RValue *, int, RValue **);
enum { WEAPON, RACE, READY, RELOAD, CLICKED, INFAMMO, PROP_COUNT };
static RValue props[PROP_COUNT];
static unsigned actions;

static RValue *__attribute__((ms_abi)) property(void *self, int id) {
    (void)self;
    assert(id >= 0 && id < PROP_COUNT);
    return &props[id];
}

static RValue *__attribute__((ms_abi)) lookup(void *self, void *other, RValue *result,
                                             int argc, RValue **args) {
    (void)self; (void)other;
    assert(argc == 1 && args[0]->val == 92);
    *result = (RValue){0};
    return result;
}

static RValue *__attribute__((ms_abi)) record_action(void *self, void *other, RValue *result,
                                                    int argc, RValue **args) {
    (void)self; (void)other; (void)args;
    assert(argc == 0 && props[READY].val == 1);
    actions++;
    return result;
}

static int action_step(int previous, int active, double remaining) {
    static void *vtable[] = { NULL, property, property };
    static void **player = vtable;
    RValue a = {.val = previous}, b = {.val = active}, result = {.kind = 5};
    RValue *args[] = { &a, &b };
    ((Script)(image + 0xc86010))(&player, &player, &result, 2, args);
    double state = result.val;
    props[READY].val = remaining == 0;
    props[RELOAD].val = remaining;
    a.val = state == 1;
    b.val = state == 2;
    result = (RValue){.kind = 5};
    ((Script)(image + 0xd2d730))(&player, &player, &result, 2, args);
    return (int)state;
}

static void check_actions(void) {
    const unsigned slots[PROP_COUNT] = {
        0x2386d30, 0x238b180, 0x239b590, 0x239b560, 0x23859c0, 0x2387ce0
    };
    /* Relocate the runner's indirect call dispatcher for its RValue arrays. */
    *(void **)(image + 0x1caab90) = image + 0x19a5e50;
    for (int i = 0; i < PROP_COUNT; i++) *(int *)(image + slots[i]) = i;
    props[WEAPON].val = 92;
    props[RACE].val = props[INFAMMO].val = 1;
    const unsigned lookups[] = { WEP_AUTO, WEP_TYPE, WEP_COST, WEP_RADS };
    for (size_t i = 0; i < sizeof lookups / sizeof lookups[0]; i++)
        assert(!patch_jump((uintptr_t)(image + lookups[i]), lookup));
    assert(!patch_jump((uintptr_t)(image + FIRE), record_action));

    for (int r = 1; r <= 16; ++r) {
        actions = 0;
        int state = action_step(0, 1, r);
        assert(state == 1 && actions == 0 && props[CLICKED].val == (r < 15));
        for (int t = r - 1; t > 0; --t) state = action_step(state, 0, t);
        assert(actions == 0);
        state = action_step(state, 0, 0);
        action_step(state, 0, 0);
        assert(actions == (unsigned)(r < 15) && props[CLICKED].val == 0);
    }
    puts("A single press buffered at reload 1..14 and was ignored at 15..16. No early or duplicate action.");

    actions = 0;
    int state = action_step(0, 1, 4);
    state = action_step(state, 0, 3);
    state = action_step(state, 1, 2);
    state = action_step(state, 0, 1);
    state = action_step(state, 0, 0);
    action_step(state, 0, 0);
    assert(actions == 1);
    puts("Two distinct presses during cooldown produced only one pending action.");

    /* Two complete clicks on adjacent snapshots. Both presses survive the
     * mouse fix. The game still sees a continuous hold. */
    actions = 0;
    state = 0;
    for (int i = 0; i < 2; i++) {
        down(1); up(1);
        sample(0, 1, 1);
        state = action_step(state, ((Check)(image + 0x16dcc00))(1, 0), 0);
        assert(state == i + 1 && actions == 1);
    }
    sample(0, 0, 0);
    state = action_step(state, 0, 0);
    assert(state == 3 && actions == 1);
    assert(action_step(state, 1, 0) == 1 && actions == 2);
    puts("Two adjacent active samples became press then hold. A released sample rearmed the action.");

    /* A second tap just inside the buffer window after one outside it. */
    actions = 0;
    state = action_step(0, 1, 15);
    state = action_step(state, 1, 14);
    assert(state == 2 && props[CLICKED].val == 0);
    for (int t = 13; t >= 0; --t) state = action_step(state, 0, t);
    assert(actions == 0);
    puts("Adjacent active samples at 15 then 14 produced no buffered action.");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    PEImage img;
    load_game(argv[1], &img);
    uint8_t *site = mouse_tap_site(&img);
    assert(site == image + 0x178faad);
    image[0x178f100] ^= 1;
    assert(mouse_tap_site(&img) == NULL);
    image[0x178f100] ^= 1;
    image[0x178f9e0] ^= 1;
    assert(mouse_tap_site(&img) == NULL);
    image[0x178f9e0] ^= 1;
    size_t len = img.text_end - img.text_start;
    assert(!mprotect((void *)img.text_start, len, PROT_READ | PROT_EXEC));
    exercise(0);
    puts("Stock runner lost all five same-step button taps.");
    assert(install_mouse_taps());
    assert(!install_mouse_taps());
    exercise(1);
    puts("Patched runner preserved each tap for one step. Holds, releases and simultaneous buttons passed.");
    puts("Mouse reset cleared pending input. Both runners preserved the tested keyboard taps.");
    check_actions();
    assert(!munmap(image, img.image_end - img.base));
}
