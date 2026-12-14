#ifndef NT_RESOLVER_H
#define NT_RESOLVER_H

#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * nt_resolver.h — Dynamic Runtime Symbol & Global Resolver for GameMaker Runner
 *
 * Eliminates all hardcoded binary addresses, object IDs, and variable slot IDs.
 * Scans the loaded executable's PT_LOAD segments (supports both non-PIE and PIE
 * Linux x86-64 ELF binaries) using immutable GameMaker engine string anchors,
 * C++ RTTI typeinfo, and control-flow/instruction decoding.
 * ============================================================================ */

typedef struct NTAddrs {
    /* Memory & C++ runtime */
    uintptr_t yyalloc;
    uintptr_t yyfree;
    uintptr_t yyrealloc;
    uintptr_t op_delete;
    uintptr_t mem_file_str;
    uintptr_t obj_file_str;

    /* CObjectGM */
    uintptr_t cobj_add_instance;
    uintptr_t cobj_remove_instance;
    uintptr_t cobj_clear_instances;
    uintptr_t cobj_find_event;

    /* RTree & collision callbacks */
    uintptr_t rtree_vtable;
    uintptr_t rtree_ctor;
    uintptr_t rtree_dtor_base;
    uintptr_t rtree_dtor_del;
    uintptr_t rtree_insert;
    uintptr_t rtree_remove;
    uintptr_t rtree_search;
    uintptr_t rtree_search_line;
    uintptr_t on_rtree_overlap;
    uintptr_t cb_place_free;
    uintptr_t cb_instance_place;
    uintptr_t cb_place_empty;
    uintptr_t cb_collision_shape;
    uintptr_t cb_collision_line;
    uintptr_t g_target_obj_id;
    uintptr_t get_rtree;
    uintptr_t update_rtree;

    /* Spatial queries & bbox/collision helpers */
    uintptr_t distance_to_object;
    uintptr_t instance_position;     /* Command_CollisionPoint (0x21738f0) */
    uintptr_t instance_position_cmd; /* Command_InstancePosition (0x21759b0) */
    uintptr_t collision_ellipse_cmd;
    uintptr_t compute_bbox;
    uintptr_t collision_point;
    uintptr_t collision_ellipse;
    uintptr_t ds_list_add_rval;
    uintptr_t yygetint32;
    uintptr_t find_var_slot;

    /* Global DoCollision pair array & stamp */
    uintptr_t g_overlap_counter;
    uintptr_t g_colpair_count;
    uintptr_t g_colpair_cap;
    uintptr_t g_colpair_ptr;
    uintptr_t g_current_stamp;

    /* g_InstanceHash & static initializer patch sites */
    uintptr_t insthash_init_mask_imm;
    uintptr_t insthash_init_alloc_imm;
    uintptr_t insthash_init_mem_imm;
    uintptr_t g_insthash_buckets;
    uintptr_t g_insthash_mask;

    /* Global object hash, room, pending/marked arrays */
    uintptr_t g_objhash_ptr;
    uintptr_t g_runroom;
    uintptr_t g_pending1_arr;
    uintptr_t g_pending1_cnt;
    uintptr_t g_pending2_arr;
    uintptr_t g_pending2_cnt;
    uintptr_t g_marked_cnt;
    uintptr_t g_delayed_destroy_cnt;
    uintptr_t g_has_marked_active;
    uintptr_t g_has_marked_deactive;

    /* Instance lifecycle & with-iterators */
    uintptr_t yyerror;
    uintptr_t yyerror_not_inst_str;
    uintptr_t perform_event;
    uintptr_t instance_number;
    uintptr_t instance_destroy;
    uintptr_t mark_for_deletion;
    uintptr_t with_iter_obj;
    uintptr_t with_iter_new;
    uintptr_t with_iter_del;
    uintptr_t yyfree_1arg;

    /* CSprite::PreciseCollision (Tier 5) */
    uintptr_t precise_collision;
    uintptr_t g_epsilon;

    /* CRoom::RemoveMarkedInstances >= 251 full-RTree rebuild threshold sites */
    uintptr_t rebuild_thresh_imm1;
    uintptr_t rebuild_thresh_imm2;

    /* ComputeBBox & UpdateInstanceRTree fast-path helpers */
    uintptr_t g_prof_enabled;
    uintptr_t g_sprite_count;
    uintptr_t g_sprite_array;
    uintptr_t g_collision_compat_mode;
    uintptr_t update_inst_rtree;
    uintptr_t g_rtrees;
    uintptr_t g_always_in_rtree;
    uintptr_t g_physics_rtree_skip;
} NTAddrs;

typedef struct MemSeg {
    uintptr_t start;
    uintptr_t end;
    uint32_t  flags; /* PF_R=4, PF_W=2, PF_X=1 */
} MemSeg;

typedef struct ExeImage {
    MemSeg segs[16];
    int    seg_cnt;
    uintptr_t exec_start, exec_end;
    uintptr_t ro_start, ro_end;
    uintptr_t rw_start, rw_end;
} ExeImage;

static int ntr_phdr_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    /* Main executable has empty dlpi_name */
    if (info->dlpi_name && info->dlpi_name[0] != '\0') return 0;
    ExeImage *img = (ExeImage *)data;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        uintptr_t s = (uintptr_t)info->dlpi_addr + (uintptr_t)ph->p_vaddr;
        uintptr_t e = s + (uintptr_t)ph->p_memsz;
        uintptr_t fe = s + (uintptr_t)ph->p_filesz;
        if (img->seg_cnt < 16) {
            img->segs[img->seg_cnt].start = s;
            img->segs[img->seg_cnt].end   = e;
            img->segs[img->seg_cnt].flags = ph->p_flags;
            img->seg_cnt++;
        }
        if ((ph->p_flags & PF_X) && (ph->p_flags & PF_R)) {
            if (!img->exec_start || (fe - s) > (img->exec_end - img->exec_start)) {
                img->exec_start = s;
                img->exec_end   = fe;
            }
        } else if ((ph->p_flags & PF_R) && !(ph->p_flags & PF_W)) {
            if (!img->ro_start || (fe - s) > (img->ro_end - img->ro_start)) {
                img->ro_start = s;
                img->ro_end   = fe;
            }
        } else if ((ph->p_flags & PF_R) && (ph->p_flags & PF_W)) {
            if (!img->rw_start || (e - s) > (img->rw_end - img->rw_start)) {
                img->rw_start = s;
                img->rw_end   = e;
            }
        }
    }
    return 1;
}

static inline int ntr_in_exec(const ExeImage *img, uintptr_t a) {
    return a >= img->exec_start && a < img->exec_end;
}
static inline int ntr_in_ro(const ExeImage *img, uintptr_t a) {
    return a >= img->ro_start && a < img->ro_end;
}
static inline int ntr_in_rw(const ExeImage *img, uintptr_t a) {
    return a >= img->rw_start && a < img->rw_end;
}
static inline int ntr_in_any_ro_or_rw(const ExeImage *img, uintptr_t a) {
    return ntr_in_ro(img, a) || ntr_in_rw(img, a);
}

static uintptr_t ntr_find_bytes(uintptr_t start, uintptr_t end, const void *needle, size_t nlen) {
    if (!start || end <= start || nlen == 0 || (size_t)(end - start) < nlen) return 0;
    void *p = memmem((const void *)start, (size_t)(end - start), needle, nlen);
    return p ? (uintptr_t)p : 0;
}

/* Find exact NUL-terminated string in RO (optionally preceded by NUL so substrings don't match) */
static uintptr_t ntr_find_cstr(const ExeImage *img, const char *s) {
    size_t len = strlen(s);
    if (len == 0 || !img->ro_start) return 0;
    uintptr_t cur = img->ro_start;
    while (cur < img->ro_end) {
        uintptr_t p = ntr_find_bytes(cur, img->ro_end, s, len + 1);
        if (!p) return 0;
        if (p == img->ro_start || ((const uint8_t *)p)[-1] == '\0') return p;
        cur = p + 1;
    }
    return 0;
}

static uintptr_t ntr_find_u64_in_ro(const ExeImage *img, uint64_t val) {
    uintptr_t p = ntr_find_bytes(img->ro_start, img->ro_end, &val, 8);
    if (!p && img->rw_start) p = ntr_find_bytes(img->rw_start, img->rw_end, &val, 8);
    return p;
}

/* ---- Minimal x86-64 instruction length & operand decoder (for runner .text scanning) ---- */
typedef struct X64Insn {
    int       len;
    uint8_t   op;         /* primary opcode (or 2nd byte if 0x0F escaped) */
    uint8_t   is_0f;
    uint8_t   rex;
    uint8_t   has_modrm;
    uint8_t   modrm;
    uintptr_t branch_dst; /* target of E8 call, E9 jmp, EB jmp, 0F 8x jcc */
    int       is_call;
    int       is_jmp;
    int       is_ret;
    uintptr_t rip_target; /* target of [rip + disp32] */
    int       has_rip;
    uint64_t  imm;        /* immediate operand if present */
    int       imm_size;   /* 1, 2, 4, 8 bytes */
} X64Insn;

static int ntr_decode_x64(uintptr_t pc, X64Insn *out) {
    memset(out, 0, sizeof(*out));
    const uint8_t *p = (const uint8_t *)pc;
    int i = 0;
    int has_66 = 0;
    /* Legacy prefixes */
    while (i < 10) {
        uint8_t b = p[i];
        if (b == 0x66) { has_66 = 1; i++; }
        else if (b == 0xf2 || b == 0xf3 || b == 0x2e || b == 0x3e ||
                 b == 0x26 || b == 0x36 || b == 0x64 || b == 0x65 ||
                 b == 0x67 || b == 0xf0) { i++; }
        else break;
    }
    /* REX prefix */
    if ((p[i] & 0xf0) == 0x40) {
        out->rex = p[i++];
    }
    int rex_w = (out->rex & 0x08) != 0;

    uint8_t op = p[i++];
    int is_0f = 0;
    if (op == 0x0f) {
        is_0f = 1;
        op = p[i++];
        if (op == 0x38 || op == 0x3a) {
            uint8_t op3 = p[i++];
            out->is_0f = 2;
            out->op = op3;
            /* 3-byte opcode with ModRM (+ imm8 if 0x3a) */
            out->has_modrm = 1;
            out->modrm = p[i++];
            goto decode_modrm;
        }
    }
    out->is_0f = (uint8_t)is_0f;
    out->op = op;

    if (!is_0f) {
        /* Single-byte opcodes without ModRM */
        if ((op >= 0x50 && op <= 0x5f) || op == 0x90 || op == 0x98 || op == 0x99 ||
            op == 0xc9 || op == 0xcc || op == 0xf4 || op == 0xf8 || op == 0xf9 ||
            op == 0xfc || op == 0xfd || op == 0xa4 || op == 0xa5 || op == 0xaa || op == 0xab) {
            out->len = i;
            return i;
        }
        if (op == 0xc3 || op == 0xcb) { out->is_ret = 1; out->len = i; return i; }
        if (op == 0xc2) { out->is_ret = 1; out->len = i + 2; return out->len; }
        if (op == 0x6a || op == 0xcd || (op >= 0x70 && op <= 0x7f) || op == 0xeb ||
            op == 0x04 || op == 0x0c || op == 0x14 || op == 0x1c || op == 0x24 ||
            op == 0x2c || op == 0x34 || op == 0x3c || op == 0xa8) {
            int8_t s8 = (int8_t)p[i];
            out->imm = (uint64_t)(uint8_t)p[i];
            out->imm_size = 1;
            i += 1;
            if (op == 0xeb) { out->is_jmp = 1; out->branch_dst = pc + (uintptr_t)i + (intptr_t)s8; }
            out->len = i;
            return i;
        }
        if (op == 0xe8 || op == 0xe9) {
            int32_t rel;
            memcpy(&rel, p + i, 4);
            i += 4;
            out->branch_dst = pc + (uintptr_t)i + (intptr_t)rel;
            if (op == 0xe8) out->is_call = 1; else out->is_jmp = 1;
            out->len = i;
            return i;
        }
        if (op == 0x68 || op == 0x05 || op == 0x0d || op == 0x15 || op == 0x1d ||
            op == 0x25 || op == 0x2d || op == 0x35 || op == 0x3d || op == 0xa9) {
            int isz = (has_66 && !rex_w) ? 2 : 4;
            if (isz == 4) { uint32_t v; memcpy(&v, p + i, 4); out->imm = v; }
            else          { uint16_t v; memcpy(&v, p + i, 2); out->imm = v; }
            out->imm_size = isz;
            i += isz;
            out->len = i;
            return i;
        }
        if (op >= 0xb0 && op <= 0xb7) {
            out->imm = p[i]; out->imm_size = 1; i += 1; out->len = i; return i;
        }
        if (op >= 0xb8 && op <= 0xbf) {
            int isz = rex_w ? 8 : (has_66 ? 2 : 4);
            if (isz == 8)      { uint64_t v; memcpy(&v, p + i, 8); out->imm = v; }
            else if (isz == 4) { uint32_t v; memcpy(&v, p + i, 4); out->imm = v; }
            else               { uint16_t v; memcpy(&v, p + i, 2); out->imm = v; }
            out->imm_size = isz;
            i += isz;
            out->len = i;
            return i;
        }
        /* Everything else in 1-byte map has ModRM */
        out->has_modrm = 1;
        out->modrm = p[i++];
        goto decode_modrm;
    } else {
        /* 0x0F two-byte map */
        if (op >= 0x80 && op <= 0x8f) {
            int32_t rel;
            memcpy(&rel, p + i, 4);
            i += 4;
            out->branch_dst = pc + (uintptr_t)i + (intptr_t)rel;
            out->len = i;
            return i;
        }
        if (op == 0x0b || op == 0x31 || op == 0x77 || op == 0xa2 || (op >= 0xc8 && op <= 0xcf)) {
            out->len = i; return i;
        }
        out->has_modrm = 1;
        out->modrm = p[i++];
        goto decode_modrm;
    }

decode_modrm:;
    uint8_t mod = (out->modrm >> 6) & 3;
    uint8_t reg = (out->modrm >> 3) & 7;
    uint8_t rm  = out->modrm & 7;
    int rip_disp_off = -1;
    if (mod != 3 && rm == 4) {
        uint8_t sib = p[i++];
        if (mod == 0 && (sib & 7) == 5) i += 4;
    }
    if (mod == 0 && rm == 5) {
        rip_disp_off = i;
        i += 4;
    } else if (mod == 1) {
        i += 1;
    } else if (mod == 2) {
        i += 4;
    }

    /* Trailing immediate bytes for ModRM instructions */
    int imm_sz = 0;
    if (out->is_0f == 0) {
        if (op == 0x80 || op == 0x82 || op == 0x83 || op == 0xc0 || op == 0xc1 ||
            op == 0xc6 || op == 0x6b) {
            imm_sz = 1;
        } else if (op == 0x81 || op == 0xc7 || op == 0x69) {
            imm_sz = (has_66 && !rex_w) ? 2 : 4;
        } else if (op == 0xf6 && (reg == 0 || reg == 1)) {
            imm_sz = 1;
        } else if (op == 0xf7 && (reg == 0 || reg == 1)) {
            imm_sz = (has_66 && !rex_w) ? 2 : 4;
        }
    } else if (out->is_0f == 1) {
        if (op == 0x70 || op == 0x71 || op == 0x72 || op == 0x73 || op == 0xa4 ||
            op == 0xac || op == 0xba || op == 0xc2 || op == 0xc4 || op == 0xc5 || op == 0xc6) {
            imm_sz = 1;
        }
    } else if (out->is_0f == 2) {
        /* 0F 3A always has imm8 */
        if (p[i - 1] || 1) {
            /* check if escape was 0x3a */
            const uint8_t *q = p;
            while (q < p + i - 2) { if (q[0] == 0x0f && q[1] == 0x3a) { imm_sz = 1; break; } q++; }
        }
    }

    if (imm_sz == 1) { out->imm = p[i]; out->imm_size = 1; i += 1; }
    else if (imm_sz == 2) { uint16_t v; memcpy(&v, p + i, 2); out->imm = v; out->imm_size = 2; i += 2; }
    else if (imm_sz == 4) { uint32_t v; memcpy(&v, p + i, 4); out->imm = v; out->imm_size = 4; i += 4; }

    if (rip_disp_off >= 0) {
        int32_t disp;
        memcpy(&disp, p + rip_disp_off, 4);
        out->has_rip = 1;
        out->rip_target = pc + (uintptr_t)i + (intptr_t)disp;
    }

    out->len = i;
    return i;
}

/* Walk backwards from a code address to the start of its function (looks for 16-byte aligned prologue after ret/nop/jmp) */
static uintptr_t ntr_find_func_start(const ExeImage *img, uintptr_t addr, size_t max_back) {
    uintptr_t lo = (addr > img->exec_start + max_back) ? (addr - max_back) : img->exec_start;
    uintptr_t p = addr & ~(uintptr_t)0xf;
    while (p >= lo) {
        const uint8_t *b = (const uint8_t *)p;
        /* Common System V x86-64 function prologues at 16-byte boundary */
        int is_prol = (b[0] == 0x55) || (b[0] == 0x53) ||
                      (b[0] == 0x41 && b[1] >= 0x54 && b[1] <= 0x57) ||
                      (b[0] == 0x48 && b[1] == 0x83 && b[2] == 0xec) ||
                      (b[0] == 0x48 && b[1] == 0x81 && b[2] == 0xec);
        if (is_prol && p > img->exec_start) {
            uint8_t prev = b[-1];
            if (prev == 0x90 || prev == 0xc3 || prev == 0xcc || prev == 0x00) {
                return p;
            }
        }
        if (p < 16) break;
        p -= 16;
    }
    return 0;
}

/* Find GML builtin function registered via Function_Add(name_str, fn_ptr, ...)
 * Iterates over ALL NUL-terminated occurrences of `name` (handles linker tail-merged strings too). */
static uintptr_t ntr_find_builtin_fn(const ExeImage *img, const char *name) {
    size_t len = strlen(name);
    if (len == 0 || !img->ro_start) return 0;

    uintptr_t s_cur = img->ro_start;
    while (s_cur < img->ro_end) {
        uintptr_t str_va = ntr_find_bytes(s_cur, img->ro_end, name, len + 1);
        if (!str_va) break;
        s_cur = str_va + 1;

        /* Pattern 1 (non-PIE): bf <u32 str_va> ... be <u32 fn_va> ... e8 <rel32> */
        if (str_va <= 0xffffffffULL) {
            uint8_t pat[5];
            pat[0] = 0xbf;
            uint32_t sv = (uint32_t)str_va;
            memcpy(pat + 1, &sv, 4);
            uintptr_t cur = img->exec_start;
            while (cur < img->exec_end) {
                uintptr_t hit = ntr_find_bytes(cur, img->exec_end, pat, 5);
                if (!hit) break;
                uintptr_t pc = hit + 5;
                uintptr_t fn_cand = 0;
                for (int k = 0; k < 8 && pc < hit + 32 && pc < img->exec_end; k++) {
                    X64Insn ins;
                    int l = ntr_decode_x64(pc, &ins);
                    if (l <= 0) break;
                    if (!ins.is_0f && ins.op == 0xbe && ins.imm_size == 4 && ntr_in_exec(img, (uintptr_t)ins.imm)) {
                        fn_cand = (uintptr_t)ins.imm;
                    } else if (ins.is_call && fn_cand && ntr_in_exec(img, ins.branch_dst)) {
                        return fn_cand;
                    }
                    pc += (uintptr_t)l;
                }
                cur = hit + 1;
            }
        }

        /* Pattern 2 (PIE): 48 8d 3d <rip_rel str_va> ... 48 8d 35 <rip_rel fn_va> ... e8 <rel32> */
        uintptr_t cur = img->exec_start;
        const uint8_t lea_rdi[3] = { 0x48, 0x8d, 0x3d };
        while (cur < img->exec_end) {
            uintptr_t hit = ntr_find_bytes(cur, img->exec_end, lea_rdi, 3);
            if (!hit || hit + 7 > img->exec_end) break;
            int32_t disp;
            memcpy(&disp, (const void *)(hit + 3), 4);
            if (hit + 7 + (intptr_t)disp == str_va) {
                uintptr_t pc = hit + 7;
                uintptr_t fn_cand = 0;
                for (int k = 0; k < 8 && pc < hit + 40 && pc < img->exec_end; k++) {
                    X64Insn ins;
                    int l = ntr_decode_x64(pc, &ins);
                    if (l <= 0) break;
                    if (!ins.is_0f && ins.op == 0x8d && ins.has_rip && ((ins.modrm >> 3) & 7) == 6 &&
                        ntr_in_exec(img, ins.rip_target)) {
                        fn_cand = ins.rip_target;
                    } else if (ins.is_call && fn_cand && ntr_in_exec(img, ins.branch_dst)) {
                        return fn_cand;
                    }
                    pc += (uintptr_t)l;
                }
            }
            cur = hit + 1;
        }
    }
    return 0;
}

/* Collect direct calls (and optionally tail jmps) in a function */
static int ntr_collect_calls(const ExeImage *img, uintptr_t fn, size_t max_bytes,
                             int include_jmp, uintptr_t *out, int max_out) {
    if (!fn || !ntr_in_exec(img, fn)) return 0;
    int cnt = 0;
    uintptr_t pc = fn;
    uintptr_t end = fn + max_bytes;
    if (end > img->exec_end) end = img->exec_end;
    while (pc < end && cnt < max_out) {
        X64Insn ins;
        int l = ntr_decode_x64(pc, &ins);
        if (l <= 0) break;
        if (ins.is_call && ntr_in_exec(img, ins.branch_dst)) {
            out[cnt++] = ins.branch_dst;
        } else if (include_jmp && ins.is_jmp && ntr_in_exec(img, ins.branch_dst)) {
            /* Exclude local short/intra-function jumps */
            if (ins.branch_dst < fn || ins.branch_dst >= fn + max_bytes) {
                out[cnt++] = ins.branch_dst;
            }
        }
        pc += (uintptr_t)l;
    }
    return cnt;
}

/* Collect RIP-relative RW/RO data accesses in a function */
static int ntr_collect_rips(const ExeImage *img, uintptr_t fn, size_t max_bytes,
                            int rw_only, uintptr_t *out, int max_out) {
    if (!fn || !ntr_in_exec(img, fn)) return 0;
    int cnt = 0;
    uintptr_t pc = fn;
    uintptr_t end = fn + max_bytes;
    if (end > img->exec_end) end = img->exec_end;
    while (pc < end && cnt < max_out) {
        X64Insn ins;
        int l = ntr_decode_x64(pc, &ins);
        if (l <= 0) break;
        if (ins.has_rip) {
            if (rw_only ? ntr_in_rw(img, ins.rip_target) : ntr_in_any_ro_or_rw(img, ins.rip_target)) {
                out[cnt++] = ins.rip_target;
            }
        }
        pc += (uintptr_t)l;
    }
    return cnt;
}

/* Check if an instruction loads a code address into %r8 (SysV arg 5 = RTree Search/SearchLine callback) */
static inline uintptr_t ntr_extract_r8_code_ptr(const ExeImage *img, const X64Insn *ins) {
    /* mov $imm32, %r8d -> REX.B (0x41) + 0xb8 */
    if (!ins->is_0f && (ins->rex & 1) && ins->op == 0xb8 && ins->imm_size == 4 &&
        ntr_in_exec(img, (uintptr_t)ins->imm)) {
        return (uintptr_t)ins->imm;
    }
    /* lea disp(%rip), %r8 -> REX.R (0x4c) + 0x8d + ModRM reg=0 rm=5 */
    if (!ins->is_0f && (ins->rex & 4) && ins->op == 0x8d && ins->has_rip &&
        ((ins->modrm >> 3) & 7) == 0 && ntr_in_exec(img, ins->rip_target)) {
        return ins->rip_target;
    }
    return 0;
}

/* Find callback passed in %r8 to `call target_fn` inside caller_fn */
static uintptr_t ntr_find_cb_before_call(const ExeImage *img, uintptr_t caller, size_t max_bytes,
                                         uintptr_t call_target) {
    if (!caller || !call_target) return 0;
    uintptr_t pc = caller;
    uintptr_t end = caller + max_bytes;
    if (end > img->exec_end) end = img->exec_end;
    uintptr_t last_r8 = 0;
    while (pc < end) {
        X64Insn ins;
        int l = ntr_decode_x64(pc, &ins);
        if (l <= 0) break;
        uintptr_t r8p = ntr_extract_r8_code_ptr(img, &ins);
        if (r8p) {
            last_r8 = r8p;
        } else if (ins.is_call) {
            if (ins.branch_dst == call_target && last_r8) return last_r8;
            last_r8 = 0;
        }
        pc += (uintptr_t)l;
    }
    return 0;
}

/* Follow a 1-hop or 2-hop builtin wrapper to find a callee that calls `target_call` */
static uintptr_t ntr_find_callee_calling(const ExeImage *img, uintptr_t root, size_t root_sz,
                                         uintptr_t target_call, int depth) {
    uintptr_t calls[32];
    int n = ntr_collect_calls(img, root, root_sz, 1, calls, 32);
    for (int i = 0; i < n; i++) {
        if (calls[i] == target_call) return root;
    }
    if (depth <= 0) return 0;
    for (int i = 0; i < n; i++) {
        /* Skip duplicate calls */
        int dup = 0;
        for (int j = 0; j < i; j++) if (calls[j] == calls[i]) { dup = 1; break; }
        if (dup) continue;
        uintptr_t r = ntr_find_callee_calling(img, calls[i], 0x500, target_call, depth - 1);
        if (r) return r;
    }
    return 0;
}

/* ============================================================================
 * Master Resolver: populates NTAddrs purely via runtime introspection
 * ============================================================================ */
static void nt_resolve_addrs(NTAddrs *a) {
    memset(a, 0, sizeof(*a));
    ExeImage img;
    memset(&img, 0, sizeof(img));
    dl_iterate_phdr(ntr_phdr_cb, &img);
    if (!img.exec_start) return;
    /* Classic non-PIE ELF puts .text and .rodata in one PF_R|PF_X PT_LOAD segment */
    if (!img.ro_start) {
        img.ro_start = img.exec_start;
        img.ro_end   = img.exec_end;
    }

    /* --- 1. Core GML builtin entrypoints --- */
    uintptr_t f_obj_get_name   = ntr_find_builtin_fn(&img, "object_get_name");
    uintptr_t f_var_global_get = ntr_find_builtin_fn(&img, "variable_global_get");
    uintptr_t f_inst_num       = ntr_find_builtin_fn(&img, "instance_number");
    uintptr_t f_inst_destroy   = ntr_find_builtin_fn(&img, "instance_destroy");
    uintptr_t f_col_point      = ntr_find_builtin_fn(&img, "collision_point");
    uintptr_t f_inst_pos       = ntr_find_builtin_fn(&img, "instance_position");
    uintptr_t f_dist_to_obj    = ntr_find_builtin_fn(&img, "distance_to_object");
    uintptr_t f_col_ellipse    = ntr_find_builtin_fn(&img, "collision_ellipse");
    uintptr_t f_col_circle     = ntr_find_builtin_fn(&img, "collision_circle");
    uintptr_t f_col_rect       = ntr_find_builtin_fn(&img, "collision_rectangle");
    uintptr_t f_col_line       = ntr_find_builtin_fn(&img, "collision_line");
    uintptr_t f_place_free     = ntr_find_builtin_fn(&img, "place_free");
    uintptr_t f_place_empty    = ntr_find_builtin_fn(&img, "place_empty");
    uintptr_t f_inst_place     = ntr_find_builtin_fn(&img, "instance_place");

    /* --- 2. g_ObjHash & Object_GetName --- */
    uintptr_t fn_obj_get_name = 0;
    if (f_obj_get_name) {
        uintptr_t calls[8];
        int nc = ntr_collect_calls(&img, f_obj_get_name, 0x60, 0, calls, 8);
        if (nc >= 2) {
            fn_obj_get_name = calls[1];
            uintptr_t rips[4];
            if (ntr_collect_rips(&img, fn_obj_get_name, 0x30, 1, rips, 4) >= 1) {
                a->g_objhash_ptr = rips[0];
            }
        }
    }

    /* --- 3. Code_Variable_Find_Slot (for dynamic var_team lookup) --- */
    if (f_var_global_get) {
        uintptr_t calls[8];
        int nc = ntr_collect_calls(&img, f_var_global_get, 0x60, 0, calls, 8);
        if (nc >= 2) a->find_var_slot = calls[1];
    }

    /* --- 4. YYGetInt32 & Command_InstanceNumber & global room/pending/insthash ptrs --- */
    if (f_inst_num) {
        uintptr_t calls[8];
        int nc = ntr_collect_calls(&img, f_inst_num, 0x80, 0, calls, 8);
        if (nc >= 2) {
            a->yygetint32      = calls[0];
            a->instance_number = calls[1];
        }
    }
    if (a->instance_number) {
        uintptr_t rips[16];
        int nr = ntr_collect_rips(&img, a->instance_number, 0x200, 1, rips, 16);
        /* Expected order in Command_InstanceNumber:
         * [0]=g_RunRoom, [1]=g_ObjHash, [2]=g_Pending1_Cnt, [3]=g_Pending1_Arr,
         * [4]=g_Pending2_Cnt, [5]=g_Pending2_Arr, [6]=g_InstHash_Mask, [7]=g_InstHash_Buckets */
        if (nr >= 8) {
            a->g_runroom          = rips[0];
            if (!a->g_objhash_ptr) a->g_objhash_ptr = rips[1];
            a->g_pending1_cnt     = rips[2];
            a->g_pending1_arr     = rips[3];
            a->g_pending2_cnt     = rips[4];
            a->g_pending2_arr     = rips[5];
            a->g_insthash_mask    = rips[6];
            a->g_insthash_buckets = rips[7];
        }
    }

    /* --- 5. Command_InstanceDestroy, MarkInstanceForDeletion, YYError, PerformEvent, g_MarkedCnt --- */
    if (f_inst_destroy) {
        uintptr_t calls[16];
        int nc = ntr_collect_calls(&img, f_inst_destroy, 0xc0, 0, calls, 16);
        /* Inside the iterator loop, the call with target < f_inst_destroy (close by) is Command_InstanceDestroy */
        for (int i = 0; i < nc; i++) {
            if (calls[i] < f_inst_destroy && f_inst_destroy - calls[i] < 0x1000) {
                a->instance_destroy = calls[i];
                break;
            }
        }
    }
    if (a->instance_destroy) {
        /* First tail jmp outside Command_InstanceDestroy is MarkInstanceForDeletion */
        uintptr_t pc = a->instance_destroy;
        uintptr_t end = pc + 0xc0;
        if (end > img.exec_end) end = img.exec_end;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_jmp && ntr_in_exec(&img, ins.branch_dst) &&
                (ins.branch_dst < a->instance_destroy || ins.branch_dst >= a->instance_destroy + 0x100)) {
                a->mark_for_deletion = ins.branch_dst;
                break;
            }
            pc += (uintptr_t)l;
        }
    }
    if (a->mark_for_deletion) {
        uintptr_t pc = a->mark_for_deletion;
        uintptr_t end = pc + 0x90;
        if (end > img.exec_end) end = img.exec_end;
        uintptr_t last_str = 0;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_call && !a->perform_event && ntr_in_exec(&img, ins.branch_dst)) {
                a->perform_event = ins.branch_dst;
            } else if (!ins.is_0f && ins.op == 0xff && ins.has_rip && ((ins.modrm >> 3) & 7) == 0 &&
                       ntr_in_rw(&img, ins.rip_target)) {
                /* incl g_MarkedCnt(%rip) */
                a->g_marked_cnt = ins.rip_target;
                a->g_delayed_destroy_cnt = ins.rip_target + 4;
            } else if (!ins.is_0f && ins.op == 0xc6 && ins.has_rip && ins.imm == 1 &&
                       ntr_in_rw(&img, ins.rip_target)) {
                /* movb $1, g_HasMarkedActive / g_HasMarkedDeactive */
                if (!a->g_has_marked_active) a->g_has_marked_active = ins.rip_target;
                else if (!a->g_has_marked_deactive) a->g_has_marked_deactive = ins.rip_target;
            } else if (!ins.is_0f && ins.op == 0xbf && ins.imm_size == 4 && ntr_in_ro(&img, (uintptr_t)ins.imm)) {
                last_str = (uintptr_t)ins.imm;
            } else if (!ins.is_0f && ins.op == 0x8d && ins.has_rip && ntr_in_ro(&img, ins.rip_target)) {
                last_str = ins.rip_target;
            } else if (ins.is_jmp && ntr_in_exec(&img, ins.branch_dst) && last_str) {
                a->yyerror_not_inst_str = last_str;
                a->yyerror = ins.branch_dst;
            }
            pc += (uintptr_t)l;
        }
    }

    /* --- 6. RTree RTTI -> vtable -> DtorBase, DtorDel, OpDelete, YYFree, Ctor, YYRealloc, MemFileStr --- */
    uintptr_t rtti_str = ntr_find_cstr(&img, "5RTreeIP9CInstanceffLi6ELi2EE");
    if (rtti_str) {
        uintptr_t ti_name_slot = ntr_find_u64_in_ro(&img, (uint64_t)rtti_str);
        if (ti_name_slot >= 8) {
            uintptr_t ti_va = ti_name_slot - 8;
            uintptr_t vt_ti_slot = ntr_find_u64_in_ro(&img, (uint64_t)ti_va);
            if (vt_ti_slot) {
                a->rtree_vtable = vt_ti_slot + 8;
                const uint64_t *vt = (const uint64_t *)a->rtree_vtable;
                if (ntr_in_exec(&img, (uintptr_t)vt[0])) a->rtree_dtor_base = (uintptr_t)vt[0];
                if (ntr_in_exec(&img, (uintptr_t)vt[1])) a->rtree_dtor_del  = (uintptr_t)vt[1];
            }
        }
    }
    if (a->rtree_dtor_del) {
        /* Inside RTree_DtorDel: first call = YYFree, tail jmp = operator delete (stop before EH landing pad!) */
        uintptr_t pc = a->rtree_dtor_del;
        uintptr_t end = pc + 0x80;
        if (end > img.exec_end) end = img.exec_end;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_call && !a->yyfree && ntr_in_exec(&img, ins.branch_dst)) {
                a->yyfree = ins.branch_dst;
            } else if (ins.is_jmp && ntr_in_exec(&img, ins.branch_dst) &&
                       (ins.branch_dst < a->rtree_dtor_del || ins.branch_dst >= a->rtree_dtor_del + 0x80)) {
                a->op_delete = ins.branch_dst;
                break;
            }
            pc += (uintptr_t)l;
        }
    }
    if (a->rtree_vtable && a->rtree_dtor_base && a->rtree_dtor_del) {
        /* Scan .text for reference to rtree_vtable outside dtor_base/dtor_del -> RTree::Ctor */
        uint32_t vt32 = (uint32_t)a->rtree_vtable;
        uintptr_t cur = img.exec_start;
        while (cur < img.exec_end) {
            uintptr_t hit = ntr_find_bytes(cur, img.exec_end, &vt32, 4);
            if (!hit) break;
            uintptr_t fn = ntr_find_func_start(&img, hit, 0x40);
            if (fn && fn != a->rtree_dtor_base && fn != a->rtree_dtor_del) {
                a->rtree_ctor = fn;
                break;
            }
            cur = hit + 4;
        }
    }
    if (a->rtree_ctor) {
        /* Inside RTree_Ctor: 2nd call is YYRealloc, string arg before it is MEM_FILE_STR */
        uintptr_t pc = a->rtree_ctor;
        uintptr_t end = pc + 0x70;
        if (end > img.exec_end) end = img.exec_end;
        int cidx = 0;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (!ins.is_0f && ins.op == 0xba && ins.imm_size == 4 && ntr_in_ro(&img, (uintptr_t)ins.imm)) {
                a->mem_file_str = (uintptr_t)ins.imm;
            } else if (ins.is_call && ntr_in_exec(&img, ins.branch_dst)) {
                cidx++;
                if (cidx == 2) { a->yyrealloc = ins.branch_dst; break; }
            }
            pc += (uintptr_t)l;
        }
    }

    /* --- 7. RTree::Remove & RTree::Insert (RTree::Remove immediately follows RTree::DtorDel, calls Insert) --- */
    if (a->rtree_dtor_del) {
        /* RTree::Remove starts right after RTree::DtorDel (within +0x100 bytes), and calls RTree::RemoveRec then RTree::Insert */
        uintptr_t p = (a->rtree_dtor_del + 0x60 + 15) & ~(uintptr_t)0xf;
        while (p < a->rtree_dtor_del + 0x120 && p < img.exec_end) {
            const uint8_t *b = (const uint8_t *)p;
            if (b[0] == 0x55 && b[1] == 0x41 && b[2] == 0x57) {
                a->rtree_remove = p;
                uintptr_t calls[8];
                int nc = ntr_collect_calls(&img, p, 0x90, 0, calls, 8);
                if (nc >= 2) a->rtree_insert = calls[1];
                break;
            }
            p += 16;
        }
    }

    /* --- 8. GetRTree, RTree::Search, and RTree callbacks (PlaceFree, PlaceEmpty, InstancePlace) --- */
    if (f_place_free) {
        uintptr_t calls[8];
        int nc = ntr_collect_calls(&img, f_place_free, 0x80, 1, calls, 8);
        uintptr_t cmd_pf = (nc >= 3) ? calls[2] : 0;
        if (cmd_pf) {
            /* Inside Command_PlaceFree: find `mov $cb, %r8d` right before `call RTree::Search`; previous call is GetRTree! */
            uintptr_t pc = cmd_pf;
            uintptr_t end = pc + 0x2a0;
            if (end > img.exec_end) end = img.exec_end;
            uintptr_t prev_call = 0, last_r8 = 0;
            while (pc < end) {
                X64Insn ins;
                int l = ntr_decode_x64(pc, &ins);
                if (l <= 0) break;
                uintptr_t r8p = ntr_extract_r8_code_ptr(&img, &ins);
                if (r8p) {
                    last_r8 = r8p;
                } else if (ins.is_call && ntr_in_exec(&img, ins.branch_dst)) {
                    if (last_r8 && prev_call) {
                        a->get_rtree     = prev_call;
                        a->rtree_search  = ins.branch_dst;
                        a->cb_place_free = last_r8;
                        break;
                    }
                    prev_call = ins.branch_dst;
                    last_r8 = 0;
                }
                pc += (uintptr_t)l;
            }
        }
    }
    if (f_place_empty && a->rtree_search) {
        uintptr_t cmd_pe = ntr_find_callee_calling(&img, f_place_empty, 0x80, a->rtree_search, 1);
        if (cmd_pe) a->cb_place_empty = ntr_find_cb_before_call(&img, cmd_pe, 0x260, a->rtree_search);
    }
    if (f_inst_place && a->rtree_search) {
        uintptr_t cmd_ip = ntr_find_callee_calling(&img, f_inst_place, 0x80, a->rtree_search, 2);
        if (cmd_ip) a->cb_instance_place = ntr_find_cb_before_call(&img, cmd_ip, 0x260, a->rtree_search);
    }
    if (f_col_rect && a->rtree_search) {
        uintptr_t cmd_cr = ntr_find_callee_calling(&img, f_col_rect, 0x320, a->rtree_search, 3);
        if (cmd_cr) a->cb_collision_shape = ntr_find_cb_before_call(&img, cmd_cr, 0x400, a->rtree_search);
    }
    if (!a->cb_collision_shape && f_col_circle && a->rtree_search) {
        uintptr_t cmd_cc = ntr_find_callee_calling(&img, f_col_circle, 0x320, a->rtree_search, 3);
        if (cmd_cc) a->cb_collision_shape = ntr_find_cb_before_call(&img, cmd_cc, 0x400, a->rtree_search);
    }

    /* --- 9. RTree::SearchLine, CB_CollisionLine, g_TargetObjId --- */
    if (f_col_line && a->get_rtree) {
        /* Follow F_CollisionLine -> helper(s) -> function calling GetRTree; after GetRTree, next call with callback arg is RTree::SearchLine */
        uintptr_t cmd_cl = ntr_find_callee_calling(&img, f_col_line, 0x320, a->get_rtree, 3);
        if (!cmd_cl && a->cb_collision_shape) {
            /* Fallback: scan near get_rtree for a function referencing RTree::SearchLine */
        }
        if (cmd_cl) {
            uintptr_t pc = cmd_cl;
            uintptr_t end = pc + 0x500;
            if (end > img.exec_end) end = img.exec_end;
            int saw_get_rtree = 0;
            uintptr_t last_cb = 0;
            while (pc < end) {
                X64Insn ins;
                int l = ntr_decode_x64(pc, &ins);
                if (l <= 0) break;
                uintptr_t r8p = ntr_extract_r8_code_ptr(&img, &ins);
                if (r8p) {
                    last_cb = r8p;
                } else if (ins.is_call) {
                    if (ins.branch_dst == a->get_rtree) {
                        saw_get_rtree = 1;
                        last_cb = 0;
                    } else if (saw_get_rtree && last_cb && ins.branch_dst != a->rtree_search &&
                               ntr_in_exec(&img, ins.branch_dst)) {
                        a->rtree_search_line = ins.branch_dst;
                        a->cb_collision_line = last_cb;
                        break;
                    } else {
                        last_cb = 0;
                    }
                }
                pc += (uintptr_t)l;
            }
        }
    }
    if (a->cb_collision_line) {
        uintptr_t rips[4];
        if (ntr_collect_rips(&img, a->cb_collision_line, 0x60, 1, rips, 4) >= 1) {
            a->g_target_obj_id = rips[0];
        }
    } else if (a->cb_collision_shape) {
        uintptr_t rips[4];
        if (ntr_collect_rips(&img, a->cb_collision_shape, 0x60, 1, rips, 4) >= 1) {
            a->g_target_obj_id = rips[0];
        }
    }

    /* --- 10. OnRTreeOverlap -> FindEvent, g_OverlapCounter, g_ColPair*, g_CurrentStamp --- */
    if (a->rtree_search) {
        /* Scan calls to RTree::Search in .text; the one passing a callback != PlaceFree/Empty/InstPlace/ColShape
         * whose body starts with `incl [rip+...]` and calls a function twice is OnRTreeOverlap! */
        uintptr_t cur = img.exec_start;
        while (cur < img.exec_end) {
            const uint8_t *p = (const uint8_t *)cur;
            if (p[0] == 0xe8 && cur + 5 <= img.exec_end) {
                int32_t rel;
                memcpy(&rel, p + 1, 4);
                if (cur + 5 + (intptr_t)rel == a->rtree_search) {
                    /* Look backwards up to 24 bytes for `mov $cb, %r8d` (41 B8) or `lea cb(%rip), %r8` (4C 8D 05) */
                    uintptr_t cb = 0;
                    uintptr_t scan = (cur > img.exec_start + 28) ? (cur - 28) : img.exec_start;
                    while (scan < cur) {
                        const uint8_t *q = (const uint8_t *)scan;
                        if (q[0] == 0x41 && q[1] == 0xb8 && scan + 6 <= cur) {
                            uint32_t imm;
                            memcpy(&imm, q + 2, 4);
                            if (ntr_in_exec(&img, (uintptr_t)imm)) cb = (uintptr_t)imm;
                        } else if (q[0] == 0x4c && q[1] == 0x8d && q[2] == 0x05 && scan + 7 <= cur) {
                            int32_t d;
                            memcpy(&d, q + 3, 4);
                            uintptr_t t = scan + 7 + (intptr_t)d;
                            if (ntr_in_exec(&img, t)) cb = t;
                        }
                        scan++;
                    }
                    if (cb && cb != a->cb_place_free && cb != a->cb_place_empty &&
                        cb != a->cb_instance_place && cb != a->cb_collision_shape) {
                        /* Verify cb has `incl [rip]` + calls same function (FindEvent) twice + calls YYRealloc */
                        uintptr_t ccalls[12];
                        int ncc = ntr_collect_calls(&img, cb, 0x120, 0, ccalls, 12);
                        if (ncc >= 3 && ccalls[0] == ccalls[1] &&
                            (!a->yyrealloc || ccalls[2] == a->yyrealloc)) {
                            a->on_rtree_overlap = cb;
                            a->cobj_find_event  = ccalls[0];
                            if (!a->yyrealloc) a->yyrealloc = ccalls[2];
                            uintptr_t rips[12];
                            int nr = ntr_collect_rips(&img, cb, 0x100, 1, rips, 12);
                            if (nr >= 5) {
                                a->g_overlap_counter = rips[0];
                                a->g_current_stamp   = rips[1];
                                a->g_colpair_count   = rips[2];
                                a->g_colpair_cap     = rips[3];
                                a->g_colpair_ptr     = rips[4];
                            }
                            break;
                        }
                    }
                }
            }
            cur++;
        }
    }

    /* --- 11. CObjectGM::AddInstance, RemoveInstance, ClearInstances, YYAlloc, OBJ_FILE_STR --- */
    if (a->cobj_find_event) {
        /* AddInstance & RemoveInstance live right after FindEvent in CObjectGM.cpp (within +0x600 bytes) */
        uintptr_t p = (a->cobj_find_event + 0x10) & ~(uintptr_t)0xf;
        uintptr_t lim = a->cobj_find_event + 0x800;
        if (lim > img.exec_end) lim = img.exec_end;
        while (p < lim) {
            const uint8_t *b = (const uint8_t *)p;
            /* Function prologue at 16-byte boundary */
            if ((b[0] == 0x41 && b[1] >= 0x54 && b[1] <= 0x57) || b[0] == 0x55 || b[0] == 0x53) {
                /* Check for `incl 0x60(%reg)` (ff 43 60 / ff 47 60 / 41 ff 46 60) + `mov $0x18, %edi` */
                int has_inc60 = 0, has_dec60 = 0, has_sz18 = 0;
                uintptr_t call_fn = 0, str_arg = 0;
                uintptr_t pc = p;
                for (int k = 0; k < 56 && pc < p + 0xe0 && pc < img.exec_end; k++) {
                    X64Insn ins;
                    int l = ntr_decode_x64(pc, &ins);
                    if (l <= 0) break;
                    if (!ins.is_0f && ins.op == 0xff && ins.has_modrm) {
                        uint8_t rg = (ins.modrm >> 3) & 7;
                        if (l >= 3 && ((const uint8_t *)pc)[l - 1] == 0x60) {
                            if (rg == 0) has_inc60 = 1;
                            if (rg == 1) has_dec60 = 1;
                        }
                    } else if (!ins.is_0f && ins.op == 0xbf && ins.imm == 0x18) {
                        has_sz18 = 1;
                    } else if (!ins.is_0f && ins.op == 0xbe && ins.imm_size == 4 && ntr_in_ro(&img, (uintptr_t)ins.imm)) {
                        str_arg = (uintptr_t)ins.imm;
                    } else if (ins.is_call && ntr_in_exec(&img, ins.branch_dst) && !call_fn) {
                        call_fn = ins.branch_dst;
                    }
                    if (ins.is_ret) break;
                    pc += (uintptr_t)l;
                }
                if (has_inc60 && has_sz18 && call_fn && !a->cobj_add_instance) {
                    a->cobj_add_instance = p;
                    a->yyalloc           = call_fn;
                    if (str_arg) a->obj_file_str = str_arg;
                } else if (has_dec60 && (!a->yyfree || call_fn == a->yyfree) && !a->cobj_remove_instance) {
                    a->cobj_remove_instance = p;
                    if (!a->yyfree && call_fn) a->yyfree = call_fn;
                }
            }
            p += 16;
        }
    }
    if (fn_obj_get_name && a->g_objhash_ptr) {
        /* Object_ClearAll lives within +0x1000 of Object_GetName: loads g_ObjHash and calls CObjectGM::ClearInstances on node->val */
        uintptr_t p = (fn_obj_get_name + 0x40) & ~(uintptr_t)0xf;
        uintptr_t lim = fn_obj_get_name + 0x1000;
        if (lim > img.exec_end) lim = img.exec_end;
        while (p < lim) {
            const uint8_t *b = (const uint8_t *)p;
            if (b[0] == 0x41 && b[1] == 0x57) {
                uintptr_t rips[4];
                if (ntr_collect_rips(&img, p, 0x20, 1, rips, 4) >= 1 && rips[0] == a->g_objhash_ptr) {
                    uintptr_t calls[4];
                    int nc = ntr_collect_calls(&img, p, 0x70, 0, calls, 4);
                    if (nc == 1 && calls[0] < p && p - calls[0] < 0x5000) {
                        a->cobj_clear_instances = calls[0];
                        break;
                    }
                }
            }
            p += 16;
        }
    }

    /* --- 12. Spatial queries: F_DistanceToObject, Command_InstancePosition, Command_CollisionEllipse --- */
    if (f_dist_to_obj) {
        a->distance_to_object = f_dist_to_obj;
        /* Inside F_DistanceToObject: ComputeBBox is called twice back-to-back near +0xc0..+0x100 */
        uintptr_t calls[16];
        int nc = ntr_collect_calls(&img, f_dist_to_obj, 0x120, 0, calls, 16);
        for (int i = 1; i < nc; i++) {
            if (calls[i] == calls[i - 1] && calls[i] != a->yygetint32) {
                /* Skip CInstanceHash iterator calls (which are near 0x2250...) — ComputeBBox is near CInstance (lower addr) */
                if (!a->compute_bbox || calls[i] < a->compute_bbox) {
                    a->compute_bbox = calls[i];
                }
            }
        }
    }
    if (f_col_point && a->g_runroom && a->g_objhash_ptr) {
        /* Follow F_CollisionPoint (up to 3 hops) to Command_CollisionPoint (0x21738f0: 5 int args, mov %r8, %r14) */
        uintptr_t c1[20];
        int n1 = ntr_collect_calls(&img, f_col_point, 0x2c0, 1, c1, 20);
        for (int i = 0; i < n1 && !a->instance_position; i++) {
            uintptr_t c2[20];
            int n2 = 0;
            c2[n2++] = c1[i];
            n2 += ntr_collect_calls(&img, c1[i], 0x260, 1, c2 + 1, 19);
            for (int j = 0; j < n2 && !a->instance_position; j++) {
                uintptr_t cands[20];
                int nc = 0;
                cands[nc++] = c2[j];
                nc += ntr_collect_calls(&img, c2[j], 0x200, 1, cands + 1, 19);
                for (int k = 0; k < nc; k++) {
                    /* Verify 5-arg signature (saves %r8 = list_out) before matching globals */
                    const uint8_t *fb = (const uint8_t *)cands[k];
                    if (!fb) continue;
                    int saves_r8 = (memmem(fb, 32, "\x4d\x89\xc6", 3) != NULL ||
                                    memmem(fb, 32, "\x49\x89\xc6", 3) != NULL ||
                                    memmem(fb, 32, "\x4c\x89\xc3", 3) != NULL ||
                                    memmem(fb, 32, "\x4c\x89\xc5", 3) != NULL);
                    if (!saves_r8) continue;
                    uintptr_t rips[8];
                    int nr = ntr_collect_rips(&img, cands[k], 0x160, 1, rips, 8);
                    if (nr >= 4 && rips[0] == a->g_runroom && rips[1] == a->g_objhash_ptr &&
                        rips[2] == a->g_insthash_mask && rips[3] == a->g_insthash_buckets) {
                        uintptr_t ic[8];
                        int nic = ntr_collect_calls(&img, cands[k], 0x100, 0, ic, 8);
                        if (nic >= 2) {
                            a->instance_position = cands[k];
                            a->collision_point   = ic[0];
                            a->ds_list_add_rval  = ic[1];
                            break;
                        }
                    }
                }
            }
        }
    }
    if (f_inst_pos && a->g_runroom && a->g_objhash_ptr) {
        /* Follow F_InstancePosition to Command_InstancePosition (0x21759b0: 3 int + 2 float args) */
        uintptr_t c1[20];
        int n1 = ntr_collect_calls(&img, f_inst_pos, 0x2c0, 1, c1, 20);
        for (int i = 0; i < n1 && !a->instance_position_cmd; i++) {
            if (c1[i] == a->instance_position) continue;
            uintptr_t rips[8];
            int nr = ntr_collect_rips(&img, c1[i], 0x160, 1, rips, 8);
            if (nr >= 4 && rips[0] == a->g_runroom && rips[1] == a->g_objhash_ptr &&
                rips[2] == a->g_insthash_mask && rips[3] == a->g_insthash_buckets) {
                a->instance_position_cmd = c1[i];
                break;
            }
        }
    }
    if (f_col_ellipse && a->g_runroom && a->g_objhash_ptr) {
        uintptr_t c1[16];
        int n1 = ntr_collect_calls(&img, f_col_ellipse, 0x140, 1, c1, 16);
        for (int i = 0; i < n1 && !a->collision_ellipse_cmd; i++) {
            uintptr_t c2[16];
            int n2 = ntr_collect_calls(&img, c1[i], 0x240, 1, c2, 16);
            for (int j = 0; j < n2; j++) {
                uintptr_t rips[8];
                int nr = ntr_collect_rips(&img, c2[j], 0x180, 1, rips, 8);
                if (nr >= 4 && rips[0] == a->g_runroom && rips[1] == a->g_objhash_ptr &&
                    rips[2] == a->g_insthash_mask && rips[3] == a->g_insthash_buckets) {
                    uintptr_t ic[8];
                    int nic = ntr_collect_calls(&img, c2[j], 0x100, 0, ic, 8);
                    if (nic >= 2 && (!a->ds_list_add_rval || ic[1] == a->ds_list_add_rval)) {
                        a->collision_ellipse_cmd = c2[j];
                        a->collision_ellipse     = ic[0];
                        if (!a->ds_list_add_rval) a->ds_list_add_rval = ic[1];
                        break;
                    }
                }
            }
        }
    }

    /* --- 13. g_InstanceHash static constructor patch sites (Fix D) --- */
    if (a->g_insthash_mask && a->g_insthash_buckets) {
        /* Scan .text for `48 c7 05 <disp32 to g_insthash_mask> ff 01 00 00` (movq $0x1ff, g_InstHash_Mask(%rip)) */
        const uint8_t pat[3] = { 0x48, 0xc7, 0x05 };
        uintptr_t cur = img.exec_start;
        while (cur < img.exec_end) {
            uintptr_t hit = ntr_find_bytes(cur, img.exec_end, pat, 3);
            if (!hit || hit + 11 > img.exec_end) break;
            int32_t disp;
            uint32_t imm;
            memcpy(&disp, (const void *)(hit + 3), 4);
            memcpy(&imm,  (const void *)(hit + 7), 4);
            if (imm == 0x1ffu && hit + 11 + (intptr_t)disp == a->g_insthash_mask) {
                a->insthash_init_mask_imm = hit + 7;
                /* Scan next 64 bytes for `bf 00 20 00 00` (alloc size 0x2000) and `ba 00 20 00 00` (memset size 0x2000) */
                uintptr_t pc = hit + 11;
                uintptr_t lim = hit + 80;
                if (lim > img.exec_end) lim = img.exec_end;
                while (pc < lim) {
                    X64Insn ins;
                    int l = ntr_decode_x64(pc, &ins);
                    if (l <= 0) break;
                    if (!ins.is_0f && ins.op == 0xbf && ins.imm == 0x2000 && !a->insthash_init_alloc_imm) {
                        a->insthash_init_alloc_imm = pc + 1;
                    } else if (!ins.is_0f && ins.op == 0xba && ins.imm == 0x2000 && !a->insthash_init_mem_imm) {
                        a->insthash_init_mem_imm = pc + 1;
                    }
                    pc += (uintptr_t)l;
                }
                break;
            }
            cur = hit + 1;
        }
    }

    /* --- 14. SWithIterator (Fix F): WithIter_New, WithIter_Obj, WithIter_Del --- */
    if (a->yyfree) {
        /* WithIter_New contains `3d 9f 86 01 00` (cmp $99999, %eax) followed within 40 bytes by `e9 <jmp WithIter_Obj>` */
        const uint8_t cmp_99999[5] = { 0x3d, 0x9f, 0x86, 0x01, 0x00 };
        uintptr_t cur = img.exec_start;
        while (cur < img.exec_end) {
            uintptr_t hit = ntr_find_bytes(cur, img.exec_end, cmp_99999, 5);
            if (!hit || hit + 48 > img.exec_end) break;
            uintptr_t pc = hit + 5;
            uintptr_t jmp_dst = 0;
            for (int k = 0; k < 16 && pc < hit + 48; k++) {
                X64Insn ins;
                int l = ntr_decode_x64(pc, &ins);
                if (l <= 0) break;
                if (ins.is_jmp && ntr_in_exec(&img, ins.branch_dst) && ins.branch_dst < hit &&
                    hit - ins.branch_dst < 0x1000) {
                    jmp_dst = ins.branch_dst;
                    break;
                }
                pc += (uintptr_t)l;
            }
            if (jmp_dst) {
                uintptr_t fn_new = ntr_find_func_start(&img, hit, 0x180);
                if (fn_new) {
                    /* Verify WithIter_Del exists within +0x400 of fn_new and calls YYFree */
                    uintptr_t p = (fn_new + 0x180) & ~(uintptr_t)0xf;
                    uintptr_t lim = fn_new + 0x500;
                    if (lim > img.exec_end) lim = img.exec_end;
                    while (p < lim) {
                        const uint8_t *b = (const uint8_t *)p;
                        if (b[0] == 0x41 && b[1] == 0x57) {
                            uintptr_t calls[4];
                            int nc = ntr_collect_calls(&img, p, 0x40, 0, calls, 4);
                            if (nc == 1 && calls[0] == a->yyfree) {
                                a->with_iter_new = fn_new;
                                a->with_iter_obj = jmp_dst;
                                a->with_iter_del = p;
                                break;
                            }
                        }
                        p += 16;
                    }
                    if (a->with_iter_del) break;
                }
            }
            cur = hit + 1;
        }
        /* Find 7-byte 1-arg YYFree thunk: `31 f6 e9 <rel32 to yyfree>` at 16-byte boundary */
        uintptr_t p = (img.exec_start + 15) & ~(uintptr_t)0xf;
        while (p + 7 <= img.exec_end) {
            const uint8_t *b = (const uint8_t *)p;
            if (b[0] == 0x31 && b[1] == 0xf6 && b[2] == 0xe9) {
                int32_t rel;
                memcpy(&rel, b + 3, 4);
                if (p + 7 + (intptr_t)rel == a->yyfree) {
                    a->yyfree_1arg = p;
                    break;
                }
            }
            p += 16;
        }
    }

    /* ------------------------------------------------------------------------
     * 10. CSprite::PreciseCollision_Legacy & g_Epsilon (Tier 5)
     *     CB_PlaceFree's last direct call is Collision_Instance_Instance.
     *     Inside Collision_Instance_Instance, two nearby direct calls (>0x80000
     *     away, separated by <0x2000) are PreciseCollision_Legacy & _New.
     * ------------------------------------------------------------------------ */
    if (a->cb_place_free) {
        uintptr_t col_ii = 0;
        uintptr_t pc = a->cb_place_free;
        uintptr_t end = pc + 0xa0;
        if (end > img.exec_end) end = img.exec_end;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_call && ntr_in_exec(&img, ins.branch_dst)) col_ii = ins.branch_dst;
            if (ins.is_ret) break;
            pc += (uintptr_t)l;
        }
        if (col_ii) {
            uintptr_t ii_calls[32];
            int nii = ntr_collect_calls(&img, col_ii, 0x480, 0, ii_calls, 32);
            for (int i = 0; i + 1 < nii; i++) {
                uintptr_t c1 = ii_calls[i];
                uintptr_t c2 = ii_calls[i + 1];
                uintptr_t d1 = (c1 > col_ii) ? (c1 - col_ii) : (col_ii - c1);
                if (d1 > 0x40000 && c2 > c1 && (c2 - c1) < 0x2000) {
                    a->precise_collision = c1;
                    break;
                }
            }
        }
    }
    if (a->precise_collision) {
        uintptr_t drips[8];
        int nd = ntr_collect_rips(&img, a->precise_collision, 0x1a0, 1, drips, 8);
        for (int i = 0; i < nd; i++) {
            double v = *(const double *)drips[i];
            if (v > 0.0 && v < 0.01) {
                a->g_epsilon = drips[i];
                break;
            }
        }
    }

    /* UpdateRTree(): called inside Command_CollisionEllipse / Command_PlaceFree right
     * before GetRTree, and its direct call is ComputeBBox (0x210c1c0). */
    if (a->get_rtree && a->compute_bbox) {
        uintptr_t roots[3] = { a->collision_ellipse_cmd, f_place_free, f_place_empty };
        for (int r = 0; r < 3 && !a->update_rtree; r++) {
            if (!roots[r]) continue;
            uintptr_t c1[48];
            int n1 = ntr_collect_calls(&img, roots[r], 0x700, 1, c1, 48);
            for (int j = 0; j < n1 && !a->update_rtree; j++) {
                if (c1[j] == a->compute_bbox || c1[j] == a->get_rtree) continue;
                uintptr_t uc[8];
                int nu = ntr_collect_calls(&img, c1[j], 0x140, 0, uc, 8);
                if (nu == 1 && uc[0] == a->compute_bbox) {
                    a->update_rtree = c1[j];
                    break;
                }
            }
        }
    }

    /* CRoom::RemoveMarkedInstances: when g_MarkedCount >= 251 (0xfb), GameMaker
     * destroys and rebuilds all RTrees from scratch. Locate both 0xfb immediates
     * dynamically from references to g_marked_cnt so FastGrid can unlink in O(1). */
    if (a->g_marked_cnt) {
        uintptr_t lo = img.exec_start;
        if (a->mark_for_deletion && a->mark_for_deletion > img.exec_start + 0x400000)
            lo = a->mark_for_deletion - 0x400000;
        uintptr_t hi = img.exec_end;
        if (a->mark_for_deletion && a->mark_for_deletion + 0x400000 < hi)
            hi = a->mark_for_deletion + 0x400000;
        uintptr_t found1 = 0, found2 = 0;
        int matches = 0;
        for (uintptr_t p = lo; p + 24 <= hi; p++) {
            /* mov g_marked_cnt(%rip), %r15d (`44 8b 3d disp32`) followed by
             * cmp $0xfb, %r15d (`41 81 ff fb 00 00 00`) */
            const uint8_t *b = (const uint8_t *)p;
            if (b[0] != 0x44 || b[1] != 0x8b || b[2] != 0x3d) continue;
            int32_t disp;
            memcpy(&disp, b + 3, 4);
            if ((uintptr_t)(p + 7 + disp) != a->g_marked_cnt) continue;
            if (b[7] != 0x41 || b[8] != 0x81 || b[9] != 0xff) continue;
            uint32_t imm1;
            memcpy(&imm1, b + 10, 4);
            if (imm1 != 0xfbu) continue;
            /* Confirm matching second cmp $0xfb, %r15d followed by call + zeroing g_marked_cnt */
            uintptr_t second = 0;
            uintptr_t s_end = (p + 0x380 < hi) ? (p + 0x380) : hi;
            for (uintptr_t q = p + 0x100; q + 26 <= s_end; q++) {
                const uint8_t *qb = (const uint8_t *)q;
                if (qb[0] != 0x41 || qb[1] != 0x81 || qb[2] != 0xff) continue;
                uint32_t imm2;
                memcpy(&imm2, qb + 3, 4);
                if (imm2 != 0xfbu || qb[7] != 0x7c) continue;
                /* Confirm `movl $0, g_marked_cnt(%rip)` (`c7 05 disp32 00 00 00 00`) right after */
                for (uintptr_t r = q + 9; r + 10 <= q + 26 && r + 10 <= s_end; r++) {
                    const uint8_t *rb = (const uint8_t *)r;
                    if (rb[0] == 0xc7 && rb[1] == 0x05) {
                        int32_t zdisp;
                        uint32_t zval;
                        memcpy(&zdisp, rb + 2, 4);
                        memcpy(&zval, rb + 6, 4);
                        if ((uintptr_t)(r + 10 + zdisp) == a->g_marked_cnt && zval == 0) {
                            second = q + 3;
                            break;
                        }
                    }
                }
                if (second) break;
            }
            if (second) {
                found1 = p + 10;
                found2 = second;
                matches++;
            }
        }
        if (matches == 1) {
            a->rebuild_thresh_imm1 = found1;
            a->rebuild_thresh_imm2 = found2;
        }
    }

    /* ComputeBBox + UpdateInstanceRTree fast-path globals & helpers */
    if (a->compute_bbox) {
        uintptr_t sprite_get = 0;
        int saw_mask_disp = 0;
        uintptr_t pc = a->compute_bbox, end = pc + 0x980;
        if (end > img.exec_end) end = img.exec_end;
        uintptr_t cmp_addrs[16];
        int cmp_cnts[16];
        int n_cmp = 0;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            uintptr_t off = pc - a->compute_bbox;
            if (!a->g_prof_enabled && off < 0x60 && ins.has_rip && !ins.is_0f &&
                ins.op == 0x80 && ins.imm_size == 1 && ins.imm == 0 && ntr_in_rw(&img, ins.rip_target)) {
                a->g_prof_enabled = ins.rip_target;
            }
            if (!sprite_get && off < 0x90) {
                if (!saw_mask_disp && l >= 6) {
                    const uint8_t *ib = (const uint8_t *)pc;
                    for (int k = 0; k + 4 <= l; k++) {
                        uint32_t d;
                        memcpy(&d, ib + k, 4);
                        if (d == 0x194u) { saw_mask_disp = 1; break; }
                    }
                } else if (saw_mask_disp && ins.is_call && !ins.has_modrm && ntr_in_exec(&img, ins.branch_dst)) {
                    sprite_get = ins.branch_dst;
                }
            }
            if (off >= 0x200 && off < 0x800 && ins.has_rip && !ins.is_0f &&
                ins.op == 0x80 && ins.imm_size == 1 && ins.imm == 0 &&
                ins.rip_target != a->g_prof_enabled && ntr_in_rw(&img, ins.rip_target)) {
                int idx = -1;
                for (int k = 0; k < n_cmp; k++) {
                    if (cmp_addrs[k] == ins.rip_target) { idx = k; break; }
                }
                if (idx >= 0) cmp_cnts[idx]++;
                else if (n_cmp < 16) { cmp_addrs[n_cmp] = ins.rip_target; cmp_cnts[n_cmp++] = 1; }
            }
            if (!a->update_inst_rtree && off >= 0x600 && ins.is_call && !ins.has_modrm &&
                ntr_in_exec(&img, ins.branch_dst) && a->rtree_insert) {
                uintptr_t cand = ins.branch_dst;
                int has_flag = 0;
                uintptr_t fl_end = (cand + 0x60 < img.exec_end) ? (cand + 0x60) : img.exec_end;
                for (uintptr_t q = cand; q + 4 <= fl_end; q++) {
                    uint32_t v;
                    memcpy(&v, (const uint8_t *)q, 4);
                    if (v == 0x100003u) { has_flag = 1; break; }
                }
                if (has_flag) {
                    uintptr_t uc[16];
                    int nu = ntr_collect_calls(&img, cand, 0x300, 0, uc, 16);
                    for (int k = 0; k < nu; k++) {
                        if (uc[k] == a->rtree_insert) { a->update_inst_rtree = cand; break; }
                    }
                }
            }
            pc += (uintptr_t)l;
        }
        int compat_hits = 0;
        uintptr_t compat_cand = 0;
        for (int k = 0; k < n_cmp; k++) {
            if (cmp_cnts[k] >= 4) { compat_cand = cmp_addrs[k]; compat_hits++; }
        }
        if (compat_hits == 1) a->g_collision_compat_mode = compat_cand;

        if (sprite_get) {
            uintptr_t spc = sprite_get, send = spc + 0x30;
            if (send > img.exec_end) send = img.exec_end;
            while (spc < send) {
                X64Insn ins;
                int l = ntr_decode_x64(spc, &ins);
                if (l <= 0) break;
                if (!a->g_sprite_count && ins.has_rip && !ins.is_0f &&
                    (ins.op == 0x39 || ins.op == 0x3b) && ntr_in_rw(&img, ins.rip_target)) {
                    a->g_sprite_count = ins.rip_target;
                }
                if (!a->g_sprite_array && ins.has_rip && !ins.is_0f &&
                    ins.op == 0x8b && (ins.rex & 8) && ntr_in_rw(&img, ins.rip_target)) {
                    a->g_sprite_array = ins.rip_target;
                }
                if (ins.is_ret) break;
                spc += (uintptr_t)l;
            }
        }

        if (a->update_inst_rtree) {
            uintptr_t upc = a->update_inst_rtree, uend = upc + 0x130;
            if (uend > img.exec_end) uend = img.exec_end;
            while (upc < uend) {
                X64Insn ins;
                int l = ntr_decode_x64(upc, &ins);
                if (l <= 0) break;
                uintptr_t uoff = upc - a->update_inst_rtree;
                if (!a->g_rtrees && uoff >= 0x40 && uoff < 0xa0 && l >= 8) {
                    const uint8_t *ub = (const uint8_t *)upc;
                    if (ub[0] == 0x4e && ub[1] == 0x8b && (ub[2] & 0xc7) == 0x04 && (ub[3] & 0xc7) == 0xc5) {
                        uint32_t disp;
                        memcpy(&disp, ub + 4, 4);
                        if (ntr_in_rw(&img, (uintptr_t)disp)) a->g_rtrees = (uintptr_t)disp;
                    }
                }
                if (uoff >= 0x90 && uoff < 0x120 && ins.has_rip && !ins.is_0f &&
                    ins.op == 0x8a && ntr_in_rw(&img, ins.rip_target)) {
                    if (!a->g_always_in_rtree) a->g_always_in_rtree = ins.rip_target;
                    else if (!a->g_physics_rtree_skip && ins.rip_target != a->g_always_in_rtree)
                        a->g_physics_rtree_skip = ins.rip_target;
                }
                upc += (uintptr_t)l;
            }
        }
    }
}

static void nt_dump_addrs(const NTAddrs *a) {
    fprintf(stderr,
        "[nt_fastcol] Resolved addresses:\n"
        "  yyalloc=0x%lx yyfree=0x%lx yyrealloc=0x%lx op_delete=0x%lx\n"
        "  mem_file_str=0x%lx obj_file_str=0x%lx\n"
        "  cobj_add=0x%lx cobj_rem=0x%lx cobj_clr=0x%lx cobj_find_evt=0x%lx\n"
        "  rtree_vt=0x%lx ctor=0x%lx dtor_b=0x%lx dtor_d=0x%lx ins=0x%lx rem=0x%lx srch=0x%lx srch_ln=0x%lx\n"
        "  on_ov=0x%lx cb_pf=0x%lx cb_ip=0x%lx cb_pe=0x%lx cb_sh=0x%lx cb_ln=0x%lx tgt_oid=0x%lx get_rt=0x%lx\n"
        "  dist_obj=0x%lx inst_pos=0x%lx col_ell_cmd=0x%lx bbox=0x%lx col_pt=0x%lx col_ell=0x%lx ds_add=0x%lx geti32=0x%lx find_var=0x%lx\n"
        "  ov_cnt=0x%lx cp_cnt=0x%lx cp_cap=0x%lx cp_ptr=0x%lx stamp=0x%lx\n"
        "  ih_mask_imm=0x%lx ih_alloc_imm=0x%lx ih_mem_imm=0x%lx ih_bkt=0x%lx ih_msk=0x%lx\n"
        "  objhash=0x%lx runroom=0x%lx p1_arr=0x%lx p1_cnt=0x%lx p2_arr=0x%lx p2_cnt=0x%lx\n"
        "  marked=0x%lx ddest=0x%lx has_ma=0x%lx has_md=0x%lx\n"
        "  yyerr=0x%lx yyerr_str=0x%lx perf_evt=0x%lx inst_num=0x%lx inst_des=0x%lx mark_del=0x%lx\n"
        "  with_obj=0x%lx with_new=0x%lx with_del=0x%lx yyfree1=0x%lx\n"
        "  precise_col=0x%lx g_epsilon=0x%lx inst_pos_cmd=0x%lx upd_rt=0x%lx reb1=0x%lx reb2=0x%lx\n"
        "  prof_en=0x%lx spr_cnt=0x%lx spr_arr=0x%lx col_compat=0x%lx upd_inst_rt=0x%lx rtrees=0x%lx always_rt=0x%lx phys_rt=0x%lx\n",
        (unsigned long)a->yyalloc, (unsigned long)a->yyfree, (unsigned long)a->yyrealloc, (unsigned long)a->op_delete,
        (unsigned long)a->mem_file_str, (unsigned long)a->obj_file_str,
        (unsigned long)a->cobj_add_instance, (unsigned long)a->cobj_remove_instance, (unsigned long)a->cobj_clear_instances, (unsigned long)a->cobj_find_event,
        (unsigned long)a->rtree_vtable, (unsigned long)a->rtree_ctor, (unsigned long)a->rtree_dtor_base, (unsigned long)a->rtree_dtor_del,
        (unsigned long)a->rtree_insert, (unsigned long)a->rtree_remove, (unsigned long)a->rtree_search, (unsigned long)a->rtree_search_line,
        (unsigned long)a->on_rtree_overlap, (unsigned long)a->cb_place_free, (unsigned long)a->cb_instance_place, (unsigned long)a->cb_place_empty,
        (unsigned long)a->cb_collision_shape, (unsigned long)a->cb_collision_line, (unsigned long)a->g_target_obj_id, (unsigned long)a->get_rtree,
        (unsigned long)a->distance_to_object, (unsigned long)a->instance_position, (unsigned long)a->collision_ellipse_cmd,
        (unsigned long)a->compute_bbox, (unsigned long)a->collision_point, (unsigned long)a->collision_ellipse,
        (unsigned long)a->ds_list_add_rval, (unsigned long)a->yygetint32, (unsigned long)a->find_var_slot,
        (unsigned long)a->g_overlap_counter, (unsigned long)a->g_colpair_count, (unsigned long)a->g_colpair_cap, (unsigned long)a->g_colpair_ptr, (unsigned long)a->g_current_stamp,
        (unsigned long)a->insthash_init_mask_imm, (unsigned long)a->insthash_init_alloc_imm, (unsigned long)a->insthash_init_mem_imm,
        (unsigned long)a->g_insthash_buckets, (unsigned long)a->g_insthash_mask,
        (unsigned long)a->g_objhash_ptr, (unsigned long)a->g_runroom, (unsigned long)a->g_pending1_arr, (unsigned long)a->g_pending1_cnt,
        (unsigned long)a->g_pending2_arr, (unsigned long)a->g_pending2_cnt,
        (unsigned long)a->g_marked_cnt, (unsigned long)a->g_delayed_destroy_cnt, (unsigned long)a->g_has_marked_active, (unsigned long)a->g_has_marked_deactive,
        (unsigned long)a->yyerror, (unsigned long)a->yyerror_not_inst_str, (unsigned long)a->perform_event,
        (unsigned long)a->instance_number, (unsigned long)a->instance_destroy, (unsigned long)a->mark_for_deletion,
        (unsigned long)a->with_iter_obj, (unsigned long)a->with_iter_new, (unsigned long)a->with_iter_del, (unsigned long)a->yyfree_1arg,
        (unsigned long)a->precise_collision, (unsigned long)a->g_epsilon, (unsigned long)a->instance_position_cmd, (unsigned long)a->update_rtree,
        (unsigned long)a->rebuild_thresh_imm1, (unsigned long)a->rebuild_thresh_imm2,
        (unsigned long)a->g_prof_enabled, (unsigned long)a->g_sprite_count, (unsigned long)a->g_sprite_array,
        (unsigned long)a->g_collision_compat_mode, (unsigned long)a->update_inst_rtree,
        (unsigned long)a->g_rtrees, (unsigned long)a->g_always_in_rtree, (unsigned long)a->g_physics_rtree_skip);
}

#endif /* NT_RESOLVER_H */
