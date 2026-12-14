#ifndef NT_MOUSE_H
#define NT_MOUSE_H

/* The Windows runner stores held, pressed and released separately. Mouse-up
 * clears pressed even if no input update has seen the preceding mouse-down.
 * Leave that bit alone. The stock snapshot consumes and clears it each step.
 * Do not change held, released, focus resets or the game's action checks. */
enum { MOUSE_CLEAR_SIZE = 8 };

static uint8_t *mouse_tap_site(const PEImage *img) {
    static const uint8_t stores[] = {
        0x46,0x88,0x8c,0x10,0x08,0x53,0x60,0x02,      /* held = 0 */
        0x46,0x88,0x8c,0x10,0x18,0x53,0x60,0x02,      /* pressed = 0 */
        0x42,0xc6,0x84,0x10,0x10,0x53,0x60,0x02,0x01 /* released = 1 */
    };
    /* Check the complete down/up handlers and the snapshot routine, including
     * the code that clears pending edges. Decline unfamiliar or ambiguous code. */
    const uintptr_t end = img->text_end;
    uintptr_t p = img->text_start;
    uint8_t *match = NULL;
    while (combat_in(p, sizeof stores, img->text_start, end)) {
        const uint8_t *found = memchr((void *)p, stores[0], end - p - sizeof stores + 1);
        if (!found) break;
        p = (uintptr_t)found + 1;
        if (memcmp(found, stores, sizeof stores)) continue;
        if (match || (uintptr_t)found - img->text_start < 0x9a5) return NULL;
        const uintptr_t down = (uintptr_t)found - 0xc5;
        const uintptr_t snapshot = (uintptr_t)found - 0x9a5;
        if (!combat_in(down, 0x14b, img->text_start, end) ||
            combat_fingerprint(down, 0x14b) != 0x49b39a34u ||
            combat_fingerprint(snapshot, 0x739) != 0xeb4f908cu) return NULL;
        match = (uint8_t *)found + MOUSE_CLEAR_SIZE;
    }
    return match;
}

static int install_mouse_taps(void) {
    PEImage img;
    if (!pe_parse_main_module(&img)) return 0;
    uint8_t *site = mouse_tap_site(&img);
    if (!site) return 0;
    DWORD old;
    if (!VirtualProtect(site, MOUSE_CLEAR_SIZE, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memset(site, 0x90, MOUSE_CLEAR_SIZE);
    BOOL flushed = FlushInstructionCache(GetCurrentProcess(), site, MOUSE_CLEAR_SIZE);
    DWORD ignored;
    BOOL restored = VirtualProtect(site, MOUSE_CLEAR_SIZE, old, &ignored);
    if (!flushed || !restored)
        nt_log(NT_LOG_TAG " MouseTaps cache flush=%d protection restore=%d\n", flushed, restored);
    return 1;
}

#endif
