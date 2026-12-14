#ifndef TRIK_BRIDGE_H
#define TRIK_BRIDGE_H

#include "nt_pe.h"
#include "nt_yyc.h"
#include "nt_rvalue.h"

/* NTT doesn't expose GameMaker's external_define to mods. Reserve two
 * successful queries for scripts in this one mod. Other queries keep
 * their original result, including queries when the mod isn't loaded. */
typedef RValue *(*ScriptExists)(void *, void *, RValue *, int, RValue **);
static ScriptExists original_script_exists;
/* Linked into version.dll alongside the proxy, never called at attach. */
extern int trik_switch(int enable);

static int trik_string(const RValue *arg, const char *expected) {
    if (!arg || (arg->kind & 0xffffffu) != 1 || !arg->ptr) return 0;
    const char *str = *(const char *const *)arg->ptr;
    return str && !strcmp(str, expected);
}

static RValue *trik_query(void *self, void *other, RValue *result, int argc, RValue **args) {
    RValue *r = original_script_exists(self, other, result, argc, args);
    if (argc != 3 || !args || !r || !trik_string(args[0], "mod") ||
        !trik_string(args[1], "trik mode")) return r;
    int enable = trik_string(args[2], "trik_enable_v1");
    if (!enable && !trik_string(args[2], "trik_disable_v1")) return r;
    unsigned kind = r->kind & 0xffffffu;
    int exists = ((kind == 0 || kind == 13) && r->val == 1) || (kind == 7 && r->i32 == 1);
    if ((exists || !enable) && trik_switch(enable))
        *r = (RValue){.val = 2};
    return r;
}

static void trik_register_bridge(void) {
    PEImage exe;
    if (!pe_parse_main_module(&exe)) return;
    CombatImage img = {exe.text_start, exe.text_end, exe.rdata_start, exe.rdata_end,
                       exe.data_start, exe.data_end};
    uintptr_t *entry = combat_entry(&img, "gml_Script_ref_mod_script_exists", 0x5e0, 0xee2446d8);
    if (!entry) return;

    /* YYC binds this method by direct address. The fingerprinted prefix
     * begins with three 5-byte stack stores, all position independent. */
    unsigned char *target = (unsigned char *)*entry;
    unsigned char *stub = VirtualAlloc(NULL, 32, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!stub) return;
    unsigned char jump[14] = {0xff, 0x25, 0, 0, 0, 0};
    uintptr_t resume = *entry + 15, query = (uintptr_t)trik_query;
    memcpy(stub, target, 15);
    memcpy(jump + 6, &resume, 8);
    memcpy(stub + 15, jump, sizeof jump);
    DWORD old;
    if (!VirtualProtect(stub, 32, PAGE_EXECUTE_READ, &old) ||
        !FlushInstructionCache(GetCurrentProcess(), stub, 32) ||
        !VirtualProtect(target, sizeof jump, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(stub, 0, MEM_RELEASE);
        return;
    }
    original_script_exists = (ScriptExists)stub;
    memcpy(jump + 6, &query, 8);
    memcpy(target, jump, sizeof jump);
    FlushInstructionCache(GetCurrentProcess(), target, sizeof jump);
    VirtualProtect(target, sizeof jump, old, &old);
}
#endif
