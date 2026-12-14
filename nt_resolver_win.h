#ifndef NT_RESOLVER_WIN_H
#define NT_RESOLVER_WIN_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * nt_resolver_win.h — Dynamic Runtime PE64 Symbol & Global Resolver for
 * GameMaker (GMS2.3+ / NTT x86-64 MSVC) Runner
 *
 * Eliminates all hardcoded binary addresses, RVAs, object IDs, and var IDs.
 * Parses the loaded executable's PE64 sections (ASLR-safe) and resolves every
 * engine function and global via immutable GML builtin string anchors and
 * x86-64 control-flow/instruction decoding.
 * ============================================================================ */

typedef struct NTAddrsWin {
    /* Memory & C++ runtime */
    uintptr_t yyalloc;
    uintptr_t yyfree;
    uintptr_t yyrealloc;
    uintptr_t mem_file_str;
    uintptr_t obj_file_str;

    /* CObjectGM */
    uintptr_t cobj_add_instance;
    uintptr_t cobj_remove_instance;
    uintptr_t cobj_clear_instances;
    uintptr_t cobj_find_event;

    /* RTree & collision callbacks */
    uintptr_t get_rtree;
    uintptr_t rtree_ctor;
    uintptr_t rtree_vtable;
    uintptr_t rtree_dtor;             /* MSVC scalar deleting dtor (this, flags) */
    uintptr_t rtree_insert;
    uintptr_t rtree_insert_rect;      /* Called by Insert, UpdateRTree, RebuildAll */
    uintptr_t rtree_remove_rect;      /* Called by RemoveFromRTree, UpdateRTree */
    uintptr_t rtree_search;           /* 5-arg RTree::Search */
    uintptr_t rtree_search_rec;       /* Called by inlined DoCollision */
    uintptr_t rtree_search_line_rec;  /* Called by inlined Command_CollisionLine */
    uintptr_t on_rtree_overlap;
    uintptr_t cb_place_free;
    uintptr_t cb_instance_place;
    uintptr_t cb_place_empty;
    uintptr_t cb_collision_shape;
    uintptr_t cb_collision_line;
    uintptr_t g_target_obj_id;

    /* Spatial queries & bbox/collision helpers */
    uintptr_t distance_to_object;
    uintptr_t collision_point_cmd;
    uintptr_t instance_position_cmd;
    uintptr_t collision_ellipse_cmd;
    uintptr_t compute_bbox;
    uintptr_t update_rtree;           /* UpdateRTree() — flushes dirty moving bboxes into RTree */
    uintptr_t collision_point_precise;
    uintptr_t collision_ellipse_precise;
    uintptr_t precise_collision;      /* CSprite::PreciseCollision_Legacy (16-arg mask overlap) */
    uintptr_t g_epsilon;              /* double g_Epsilon (typically 1e-5) */
    uintptr_t ds_list_add_rval;
    uintptr_t yygetint32;
    uintptr_t find_var_slot;
    uintptr_t find_var_inst;          /* YYObjectBase::FindVar(inst, var_id) */

    /* Global DoCollision pair array & stamp */
    uintptr_t g_overlap_counter;
    uintptr_t g_colpair_count;
    uintptr_t g_colpair_cap;
    uintptr_t g_colpair_ptr;
    uintptr_t g_current_stamp;

    /* g_InstanceHash & static initializer patch sites */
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
    uintptr_t instance_destroy_impl;
    uintptr_t mark_for_deletion;
    uintptr_t with_iter_obj;
    uintptr_t with_iter_new;
    uintptr_t with_iter_del;

    /* CRoom::RemoveMarkedInstances > 250 full-RTree rebuild threshold site */
    uintptr_t rebuild_thresh_imm1;

    /* ComputeBBox & UpdateInstanceRTree fast-path helpers */
    uintptr_t g_prof_enabled;
    uintptr_t g_sprite_count;
    uintptr_t g_sprite_array;
    uintptr_t g_collision_compat_mode;
    uintptr_t update_inst_rtree;
    uintptr_t g_rtrees;
    uintptr_t g_always_in_rtree;
    uintptr_t g_physics_rtree_skip;
} NTAddrsWin;

typedef struct PEImage {
    uintptr_t base;
    uintptr_t image_end;
    uintptr_t text_start, text_end;
    uintptr_t rdata_start, rdata_end;
    uintptr_t data_start, data_end;
} PEImage;

static int pe_parse_main_module(PEImage *img) {
    memset(img, 0, sizeof(*img));
    HMODULE mod = GetModuleHandleA(NULL);
    if (!mod) return 0;
    uintptr_t base = (uintptr_t)mod;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(base + (uintptr_t)dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return 0;

    img->base = base;
    img->image_end = base + (uintptr_t)nt->OptionalHeader.SizeOfImage;

    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        uintptr_t s = base + (uintptr_t)sec[i].VirtualAddress;
        uintptr_t vsz = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
        uintptr_t rsz = sec[i].SizeOfRawData;
        uintptr_t e_virt = s + vsz;
        uintptr_t e_raw = s + (rsz < vsz ? rsz : vsz);
        DWORD ch = sec[i].Characteristics;

        if ((ch & IMAGE_SCN_MEM_EXECUTE) && (ch & IMAGE_SCN_MEM_READ)) {
            if (!img->text_start || (e_raw - s) > (img->text_end - img->text_start)) {
                img->text_start = s;
                img->text_end   = e_raw;
            }
        } else if ((ch & IMAGE_SCN_MEM_READ) && !(ch & IMAGE_SCN_MEM_WRITE)) {
            if (!img->rdata_start || (e_raw - s) > (img->rdata_end - img->rdata_start)) {
                img->rdata_start = s;
                img->rdata_end   = e_raw;
            }
        } else if ((ch & IMAGE_SCN_MEM_READ) && (ch & IMAGE_SCN_MEM_WRITE)) {
            if (!img->data_start || (e_virt - s) > (img->data_end - img->data_start)) {
                img->data_start = s;
                img->data_end   = e_virt;
            }
        }
    }
    return img->text_start && img->rdata_start && img->data_start;
}

static inline int pe_in_text(const PEImage *img, uintptr_t a) {
    return a >= img->text_start && a < img->text_end;
}
static inline int pe_in_rdata(const PEImage *img, uintptr_t a) {
    return a >= img->rdata_start && a < img->rdata_end;
}
static inline int pe_in_data(const PEImage *img, uintptr_t a) {
    return a >= img->data_start && a < img->data_end;
}

/* ---- Compact x86-64 instruction decoder ---- */
typedef struct X64Insn {
    int       len;
    uint8_t   rex;
    uint8_t   op;
    uint8_t   op2;
    uint8_t   modrm;
    int       has_modrm;
    int       has_rip;
    int       is_call;
    int       is_jmp;
    int       is_jcc;
    int       is_ret;
    int       is_lea;
    int       disp_off;
    int       imm_off;
    int       imm_size;
    uintptr_t rip_target;
    uintptr_t branch_target;
    int64_t   imm;
} X64Insn;

static int ntr_decode_x64(uintptr_t pc, X64Insn *out) {
    const uint8_t *p = (const uint8_t *)pc;
    memset(out, 0, sizeof(*out));
    int i = 0;
    int has_66 = 0, has_f2 = 0, has_f3 = 0;
    uint8_t rex = 0;

    while (i < 6) {
        uint8_t b = p[i];
        if (b == 0x66) { has_66 = 1; i++; }
        else if (b == 0xf2) { has_f2 = 1; i++; }
        else if (b == 0xf3) { has_f3 = 1; i++; }
        else if (b == 0x2e || b == 0x3e || b == 0x26 || b == 0x36 ||
                 b == 0x64 || b == 0x65 || b == 0x67 || b == 0xf0) { i++; }
        else break;
    }
    if ((p[i] & 0xf0) == 0x40) { rex = p[i++]; }
    out->rex = rex;

    uint8_t op = p[i++];
    out->op = op;
    int two_byte = 0;
    int three_byte = 0;
    if (op == 0x0f) {
        two_byte = 1;
        op = p[i++];
        out->op2 = op;
        if (op == 0x38 || op == 0x3a) {
            three_byte = 1;
            op = p[i++];
        }
    }

    int need_modrm = 0;
    int imm_sz = 0;

    if (!two_byte) {
        switch (op) {
            case 0x90: case 0x99: case 0x98: case 0xc3: case 0xc9: case 0xcc:
            case 0xf8: case 0xf9: case 0xfc: case 0xfd:
                if (op == 0xc3) out->is_ret = 1;
                break;
            case 0x50: case 0x51: case 0x52: case 0x53: case 0x54: case 0x55: case 0x56: case 0x57:
            case 0x58: case 0x59: case 0x5a: case 0x5b: case 0x5c: case 0x5d: case 0x5e: case 0x5f:
                break;
            case 0xb0: case 0xb1: case 0xb2: case 0xb3: case 0xb4: case 0xb5: case 0xb6: case 0xb7:
                imm_sz = 1; break;
            case 0xb8: case 0xb9: case 0xba: case 0xbb: case 0xbc: case 0xbd: case 0xbe: case 0xbf:
                imm_sz = (rex & 8) ? 8 : (has_66 ? 2 : 4); break;
            case 0x04: case 0x0c: case 0x14: case 0x1c: case 0x24: case 0x2c: case 0x34: case 0x3c:
            case 0x6a: case 0xa8: case 0xcd:
                imm_sz = 1; break;
            case 0x05: case 0x0d: case 0x15: case 0x1d: case 0x25: case 0x2d: case 0x35: case 0x3d:
            case 0x68: case 0xa9:
                imm_sz = has_66 ? 2 : 4; break;
            case 0xc2:
                out->is_ret = 1; imm_sz = 2; break;
            case 0xeb:
                out->is_jmp = 1; imm_sz = 1; break;
            case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: case 0x75: case 0x76: case 0x77:
            case 0x78: case 0x79: case 0x7a: case 0x7b: case 0x7c: case 0x7d: case 0x7e: case 0x7f:
                out->is_jcc = 1; imm_sz = 1; break;
            case 0xe8:
                out->is_call = 1; imm_sz = 4; break;
            case 0xe9:
                out->is_jmp = 1; imm_sz = 4; break;
            case 0x8d:
                out->is_lea = 1; need_modrm = 1; break;
            case 0x80: case 0x83: case 0xc0: case 0xc1: case 0xc6: case 0x6b:
                need_modrm = 1; imm_sz = 1; break;
            case 0x81: case 0xc7: case 0x69:
                need_modrm = 1; imm_sz = has_66 ? 2 : 4; break;
            case 0xf6: case 0xf7: {
                need_modrm = 1;
                uint8_t reg = (p[i] >> 3) & 7;
                if (reg == 0 || reg == 1) imm_sz = (op == 0xf6) ? 1 : (has_66 ? 2 : 4);
                break;
            }
            case 0xfe: case 0xff: {
                need_modrm = 1;
                uint8_t reg = (p[i] >> 3) & 7;
                if (op == 0xff && reg == 2) out->is_call = 1;
                if (op == 0xff && reg == 4) out->is_jmp = 1;
                break;
            }
            case 0xa0: case 0xa1: case 0xa2: case 0xa3:
                imm_sz = 8; break;
            case 0xa4: case 0xa5: case 0xa6: case 0xa7: case 0xaa: case 0xab: case 0xac: case 0xad: case 0xae: case 0xaf:
                break;
            default:
                need_modrm = 1;
                break;
        }
    } else if (!three_byte) {
        if (op >= 0x80 && op <= 0x8f) {
            out->is_jcc = 1; imm_sz = 4;
        } else if (op == 0x0b || op == 0x31 || op == 0xa2 || (op >= 0xc8 && op <= 0xcf)) {
            /* no modrm */
        } else {
            need_modrm = 1;
            if (op == 0xba || op == 0x70 || op == 0x71 || op == 0x72 || op == 0x73 ||
                op == 0xa4 || op == 0xac || op == 0xc2 || op == 0xc4 || op == 0xc5 || op == 0xc6) {
                imm_sz = 1;
            }
        }
    } else {
        need_modrm = 1;
        if (out->op2 == 0x3a) imm_sz = 1;
    }

    (void)has_f2; (void)has_f3;

    if (need_modrm) {
        uint8_t m = p[i++];
        out->modrm = m;
        out->has_modrm = 1;
        uint8_t mod = (m >> 6) & 3;
        uint8_t rm  = m & 7;
        if (mod != 3 && rm == 4) i++; /* SIB */
        if (mod == 0 && rm == 5) {
            out->has_rip = 1;
            out->disp_off = i;
            i += 4;
        } else if (mod == 1) {
            out->disp_off = i;
            i += 1;
        } else if (mod == 2) {
            out->disp_off = i;
            i += 4;
        } else if (mod == 0 && rm == 4) {
            uint8_t sib = p[i - 1];
            if ((sib & 7) == 5) { out->disp_off = i; i += 4; }
        }
    }

    if (imm_sz > 0) {
        out->imm_off = i;
        out->imm_size = imm_sz;
        if (imm_sz == 1) out->imm = *(const int8_t *)(p + i);
        else if (imm_sz == 2) out->imm = *(const int16_t *)(p + i);
        else if (imm_sz == 4) out->imm = *(const int32_t *)(p + i);
        else if (imm_sz == 8) out->imm = *(const int64_t *)(p + i);
        i += imm_sz;
    }

    out->len = i;
    if (out->has_rip) {
        int32_t disp = *(const int32_t *)(p + out->disp_off);
        out->rip_target = pc + (uintptr_t)i + (intptr_t)disp;
    }
    if ((out->is_call || out->is_jmp || out->is_jcc) && !out->has_modrm && imm_sz > 0) {
        out->branch_target = pc + (uintptr_t)i + (intptr_t)out->imm;
    }
    return i;
}

/* ---- Byte/string scanning helpers ---- */
static uintptr_t pe_find_cstr(const PEImage *img, const char *s) {
    size_t n = strlen(s);
    const uint8_t *base = (const uint8_t *)img->rdata_start;
    size_t len = img->rdata_end - img->rdata_start;
    if (n + 1 > len) return 0;
    for (size_t i = 0; i + n + 1 <= len; i++) {
        if (base[i] == (uint8_t)s[0] && memcmp(base + i, s, n + 1) == 0) {
            if (i == 0 || base[i - 1] == 0) return img->rdata_start + i;
        }
    }
    return 0;
}

/* Find MSVC GML builtin handler registered via `lea str(%rip), %rcx` + `lea fn(%rip), %rdx` */
static uintptr_t pe_find_gml_builtin(const PEImage *img, const char *name) {
    uintptr_t str_va = pe_find_cstr(img, name);
    if (!str_va) return 0;
    const uint8_t *t = (const uint8_t *)img->text_start;
    size_t len = img->text_end - img->text_start;
    for (size_t i = 0; i + 7 <= len; i++) {
        /* 48 8d 0d <rel32>  = lea rel(%rip), %rcx */
        if (t[i] == 0x48 && t[i + 1] == 0x8d && t[i + 2] == 0x0d) {
            int32_t rel = *(const int32_t *)(t + i + 3);
            if (img->text_start + i + 7 + (intptr_t)rel == str_va) {
                /* Search nearby (-24..+24) for 48 8d 15 <rel32> (lea fn(%rip), %rdx) */
                size_t lo = (i > 24) ? (i - 24) : 0;
                size_t hi = (i + 24 + 7 <= len) ? (i + 24) : (len - 7);
                for (size_t j = lo; j <= hi; j++) {
                    if (t[j] == 0x48 && t[j + 1] == 0x8d && t[j + 2] == 0x15) {
                        int32_t r2 = *(const int32_t *)(t + j + 3);
                        uintptr_t fn = img->text_start + j + 7 + (intptr_t)r2;
                        if (pe_in_text(img, fn)) return fn;
                    }
                }
            }
        }
    }
    return 0;
}

/* Collect up to max_out direct `call rel32` targets inside a function */
static int pe_collect_calls(const PEImage *img, uintptr_t fn, size_t max_bytes,
                            uintptr_t *out, int max_out) {
    int cnt = 0;
    uintptr_t pc = fn, end = fn + max_bytes;
    if (end > img->text_end) end = img->text_end;
    while (pc < end && cnt < max_out) {
        if (*(const uint8_t *)pc == 0xcc && *(const uint8_t *)(pc + 1) == 0xcc) break;
        X64Insn ins;
        int l = ntr_decode_x64(pc, &ins);
        if (l <= 0) break;
        if (ins.is_call && !ins.has_modrm && pe_in_text(img, ins.branch_target)) {
            out[cnt++] = ins.branch_target;
        }
        pc += (uintptr_t)l;
    }
    return cnt;
}

/* Collect unique RIP-relative targets in data/rdata/text inside a function */
static int pe_collect_rips(const PEImage *img, uintptr_t fn, size_t max_bytes,
                           int want_data, int want_rdata, int want_text,
                           uintptr_t *out, int max_out) {
    int cnt = 0;
    uintptr_t pc = fn, end = fn + max_bytes;
    if (end > img->text_end) end = img->text_end;
    while (pc < end && cnt < max_out) {
        if (*(const uint8_t *)pc == 0xcc && *(const uint8_t *)(pc + 1) == 0xcc) break;
        X64Insn ins;
        int l = ntr_decode_x64(pc, &ins);
        if (l <= 0) break;
        if (ins.has_rip) {
            uintptr_t tgt = ins.rip_target;
            int ok = (want_data && pe_in_data(img, tgt)) ||
                     (want_rdata && pe_in_rdata(img, tgt)) ||
                     (want_text && pe_in_text(img, tgt));
            if (ok) {
                int dup = 0;
                for (int k = 0; k < cnt; k++) if (out[k] == tgt) { dup = 1; break; }
                if (!dup) out[cnt++] = tgt;
            }
        }
        pc += (uintptr_t)l;
    }
    return cnt;
}

/* Walk backwards from a code address to find its 16-byte-aligned function entry (preceded by CC padding) */
static uintptr_t pe_find_func_start(const PEImage *img, uintptr_t pc, size_t max_back) {
    uintptr_t lo = (pc > img->text_start + max_back) ? (pc - max_back) : img->text_start;
    uintptr_t cur = pc & ~(uintptr_t)0xf;
    while (cur > lo) {
        if (*(const uint8_t *)(cur - 1) == 0xcc) return cur;
        cur -= 16;
    }
    return 0;
}

/* Scan a window of .text for RIP-relative references to target_va */
static int pe_find_rip_refs(const PEImage *img, uintptr_t scan_start, uintptr_t scan_end,
                            uintptr_t target_va, uintptr_t *out, int max_out) {
    int cnt = 0;
    if (scan_start < img->text_start) scan_start = img->text_start;
    if (scan_end > img->text_end) scan_end = img->text_end;
    const uint8_t *p = (const uint8_t *)scan_start;
    size_t len = scan_end - scan_start;
    for (size_t i = 1; i + 4 <= len && cnt < max_out; i++) {
        int32_t rel = *(const int32_t *)(p + i);
        if (scan_start + i + 4 + (intptr_t)rel == target_va) {
            uint8_t prev = p[i - 1];
            if (prev == 0xe8 || prev == 0xe9 || (prev & 0xc7) == 0x05) {
                out[cnt++] = scan_start + i;
            }
        }
    }
    return cnt;
}

static void nt_resolve_addrs_win(NTAddrsWin *a) {
    memset(a, 0, sizeof(*a));
    PEImage img;
    if (!pe_parse_main_module(&img)) return;

    /* ---- 1. Resolve all GML builtin handlers via string anchors ---- */
    uintptr_t f_obj_get_name   = pe_find_gml_builtin(&img, "object_get_name");
    uintptr_t f_var_global_get = pe_find_gml_builtin(&img, "variable_global_get");
    uintptr_t f_inst_num       = pe_find_gml_builtin(&img, "instance_number");
    uintptr_t f_inst_destroy   = pe_find_gml_builtin(&img, "instance_destroy");
    uintptr_t f_dist_to_obj    = pe_find_gml_builtin(&img, "distance_to_object");
    uintptr_t f_place_free     = pe_find_gml_builtin(&img, "place_free");
    uintptr_t f_place_empty    = pe_find_gml_builtin(&img, "place_empty");
    uintptr_t f_inst_place     = pe_find_gml_builtin(&img, "instance_place");
    uintptr_t f_col_rect       = pe_find_gml_builtin(&img, "collision_rectangle");
    uintptr_t f_col_line       = pe_find_gml_builtin(&img, "collision_line");
    uintptr_t f_col_point      = pe_find_gml_builtin(&img, "collision_point");
    uintptr_t f_inst_pos       = pe_find_gml_builtin(&img, "instance_position");
    uintptr_t f_col_ellipse    = pe_find_gml_builtin(&img, "collision_ellipse");

    a->distance_to_object = f_dist_to_obj;

    /* Engine code window: centered around the GML builtin handlers (±2 MB) */
    uintptr_t eng_anchor = f_inst_num ? f_inst_num : f_place_free;
    uintptr_t eng_lo = (eng_anchor > img.text_start + 0x200000) ? (eng_anchor - 0x200000) : img.text_start;
    uintptr_t eng_hi = (eng_anchor + 0x200000 < img.text_end) ? (eng_anchor + 0x200000) : img.text_end;

    /* ---- 2. object_get_name -> Object_GetName -> g_ObjHash ---- */
    if (f_obj_get_name) {
        uintptr_t calls[8];
        int nc = pe_collect_calls(&img, f_obj_get_name, 0x80, calls, 8);
        if (nc >= 2) {
            uintptr_t obj_get_name = calls[1];
            uintptr_t rips[4];
            if (pe_collect_rips(&img, obj_get_name, 0x60, 1, 0, 0, rips, 4) >= 1) {
                a->g_objhash_ptr = rips[0];
            }
        }
    }

    /* ---- 3. variable_global_get -> Code_Variable_Find_Slot + FindVar ---- */
    if (f_var_global_get) {
        uintptr_t calls[10];
        int nc = pe_collect_calls(&img, f_var_global_get, 0x100, calls, 10);
        /* calls[0]=YYGetString, calls[1]=Code_Variable_Find_Slot, ..., Code_Variable_Get */
        if (nc >= 2) a->find_var_slot = calls[1];
        for (int i = 2; i < nc; i++) {
            /* Code_Variable_Get calls YYObjectBase::FindVar (starts with `48 8b 49 48` = mov 0x48(%rcx), %rcx) */
            uintptr_t sub[8];
            int ns = pe_collect_calls(&img, calls[i], 0x100, sub, 8);
            for (int j = 0; j < ns; j++) {
                const uint8_t *p = (const uint8_t *)sub[j];
                if (p[0] == 0x48 && p[1] == 0x8b && p[2] == 0x49 && p[3] == 0x48) {
                    a->find_var_inst = sub[j];
                    break;
                }
            }
            if (a->find_var_inst) break;
        }
    }

    /* ---- 4. instance_number -> Command_InstanceNumber, g_RunRoom, g_Pending1/2, g_InstHash ---- */
    if (f_inst_num) {
        uintptr_t calls[6];
        int nc = pe_collect_calls(&img, f_inst_num, 0x80, calls, 6);
        if (nc >= 2) {
            if (!a->yygetint32) a->yygetint32 = calls[0];
            a->instance_number = calls[1];
        }
    }
    if (a->instance_number) {
        uintptr_t rips[12];
        int nr = pe_collect_rips(&img, a->instance_number, 0x240, 1, 0, 0, rips, 12);
        /* Order in Command_InstanceNumber:
         * [0] g_RunRoom
         * [1] g_ObjHash
         * [2] g_Pending1_Cnt (0x1425cfadc)
         * [3] g_Pending1_Arr (0x1425cfad0)
         * [4] g_Pending2_Cnt (0x1425cfabc)
         * [5] g_Pending2_Arr (0x1425cfab0) */
        if (nr >= 1) a->g_runroom = rips[0];
        if (nr >= 2 && !a->g_objhash_ptr) a->g_objhash_ptr = rips[1];
        if (nr >= 6) {
            a->g_pending1_cnt = rips[2];
            a->g_pending1_arr = rips[3];
            a->g_pending2_cnt = rips[4];
            a->g_pending2_arr = rips[5];
        }
        /* Tail of Command_InstanceNumber calls FindInstanceById -> g_InstHash_Mask, g_InstHash_Buckets */
        uintptr_t calls[4];
        int nc = pe_collect_calls(&img, a->instance_number, 0x240, calls, 4);
        if (nc >= 1) {
            uintptr_t find_inst = calls[nc - 1];
            uintptr_t hrips[4];
            int nh = pe_collect_rips(&img, find_inst, 0x60, 1, 0, 0, hrips, 4);
            if (nh >= 2) {
                /* Larger address (mask = +8 from buckets) vs smaller (buckets) */
                if (hrips[0] + 8 == hrips[1]) {
                    a->g_insthash_buckets = hrips[0];
                    a->g_insthash_mask    = hrips[1];
                } else if (hrips[1] + 8 == hrips[0]) {
                    a->g_insthash_buckets = hrips[1];
                    a->g_insthash_mask    = hrips[0];
                }
            }
        }
    }

    /* ---- 5. Find g_InstanceHash static constructor (early .text) ---- */
    if (a->g_insthash_buckets) {
        /* Scan first 1 MB of .text for RIP-ref to g_insthash_buckets followed by memset(0x2000) */
        uintptr_t refs[8];
        int nr = pe_find_rip_refs(&img, img.text_start, img.text_start + 0x200000,
                                  a->g_insthash_buckets, refs, 8);
        for (int r = 0; r < nr; r++) {
            uintptr_t ref_pc = refs[r];
            /* Scan ±0x40 around ref_pc for two 0x2000 immediates (mov $0x2000, %ecx / %r8d) */
            uintptr_t lo = (ref_pc > img.text_start + 0x30) ? (ref_pc - 0x30) : img.text_start;
            uintptr_t hi = (ref_pc + 0x30 < img.text_end) ? (ref_pc + 0x30) : img.text_end;
            uintptr_t imms[4];
            int ni = 0;
            uintptr_t pc = lo;
            while (pc < hi && ni < 4) {
                /* Scan bytewise for 0x00002000 preceded by mov imm32 (b9 or 41 b8) */
                const uint8_t *p = (const uint8_t *)pc;
                if (p[0] == 0xb9 && *(const uint32_t *)(p + 1) == 0x2000u) {
                    imms[ni++] = pc + 1;
                    pc += 5;
                    continue;
                }
                if (p[0] == 0x41 && p[1] == 0xb8 && *(const uint32_t *)(p + 2) == 0x2000u) {
                    imms[ni++] = pc + 2;
                    pc += 6;
                    continue;
                }
                pc++;
            }
            if (ni >= 2) {
                a->insthash_init_alloc_imm = imms[0];
                a->insthash_init_mem_imm   = imms[1];
                /* Also extract YYAlloc call right between imms[0] and ref_pc */
                uintptr_t calls[4];
                if (pe_collect_calls(&img, imms[0] - 1, (size_t)(ref_pc - imms[0] + 4), calls, 4) >= 1) {
                    a->yyalloc = calls[0];
                }
                break;
            }
        }
    }

    /* ---- 6. distance_to_object -> ComputeBBox ---- */
    if (f_dist_to_obj) {
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, f_dist_to_obj, 0x160, calls, 16);
        /* ComputeBBox is the LAST pair of consecutive identical calls (target, then self) */
        for (int i = nc - 2; i >= 0; i--) {
            if (calls[i] == calls[i + 1] && calls[i] != a->yygetint32) {
                a->compute_bbox = calls[i];
                break;
            }
        }
    }

    /* ---- 7. place_free / place_empty / instance_place / collision_rectangle / collision_line ---- */
    /* Helper: given a builtin wrapper, find its Command_* (the last call with target in engine range,
     * skipping YYGet* helpers) and extract GetRTree, RTree::Search, and CB_* */
    uintptr_t cmd_place_free = 0, cmd_place_empty = 0, cmd_inst_place = 0, cmd_col_rect = 0, cmd_col_line = 0;

    if (f_place_free) {
        uintptr_t calls[10];
        int nc = pe_collect_calls(&img, f_place_free, 0x100, calls, 10);
        if (nc >= 1) cmd_place_free = calls[nc - 1];
    }
    if (f_place_empty) {
        uintptr_t calls[10];
        int nc = pe_collect_calls(&img, f_place_empty, 0x100, calls, 10);
        if (nc >= 1) cmd_place_empty = calls[nc - 1];
    }
    if (f_inst_place) {
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, f_inst_place, 0x2c0, calls, 16);
        for (int i = 0; i < nc; i++) {
            /* Command_InstancePlace sits near cmd_place_free */
            if (cmd_place_free && calls[i] < cmd_place_free && calls[i] > cmd_place_free - 0x2000) {
                cmd_inst_place = calls[i];
                break;
            }
        }
    }
    if (f_col_rect) {
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, f_col_rect, 0x240, calls, 16);
        for (int i = 0; i < nc; i++) {
            if (cmd_place_free && calls[i] < cmd_place_free && calls[i] > cmd_place_free - 0x3000) {
                cmd_col_rect = calls[i];
                break;
            }
        }
    }
    if (f_col_line) {
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, f_col_line, 0x240, calls, 16);
        for (int i = 0; i < nc; i++) {
            if (cmd_place_free && calls[i] < cmd_place_free && calls[i] > cmd_place_free - 0x4000) {
                cmd_col_line = calls[i];
                break;
            }
        }
    }

    if (cmd_place_free) {
        uintptr_t calls[12];
        int nc = pe_collect_calls(&img, cmd_place_free, 0x1e0, calls, 12);
        /* GetRTree passes $0x400 (`ba 00 04 00 00`) to RTree::Ctor, and is immediately followed by RTree::Search */
        for (int i = 0; i + 1 < nc; i++) {
            const uint8_t *gp = (const uint8_t *)calls[i];
            int has_400 = 0;
            for (int k = 0; k < 0x50; k++) {
                if (gp[k] == 0xba && *(const uint32_t *)(gp + k + 1) == 0x400u) { has_400 = 1; break; }
            }
            if (has_400) {
                uintptr_t sub[6];
                int ns = pe_collect_calls(&img, calls[i], 0x60, sub, 6);
                if (ns >= 2) {
                    a->get_rtree = calls[i];
                    a->rtree_ctor = sub[1];
                    a->rtree_search = calls[i + 1];
                    break;
                }
            }
        }
        uintptr_t cb_rips[4];
        if (pe_collect_rips(&img, cmd_place_free, 0x1e0, 0, 0, 1, cb_rips, 4) >= 1) {
            a->cb_place_free = cb_rips[0];
        }
    }
    if (cmd_place_empty) {
        uintptr_t cb_rips[4];
        if (pe_collect_rips(&img, cmd_place_empty, 0x200, 0, 0, 1, cb_rips, 4) >= 1) {
            a->cb_place_empty = cb_rips[0];
        }
    }
    if (cmd_inst_place) {
        uintptr_t cb_rips[4];
        if (pe_collect_rips(&img, cmd_inst_place, 0x200, 0, 0, 1, cb_rips, 4) >= 1) {
            a->cb_instance_place = cb_rips[0];
        }
    }
    if (cmd_col_rect) {
        uintptr_t cb_rips[4];
        if (pe_collect_rips(&img, cmd_col_rect, 0x240, 0, 0, 1, cb_rips, 4) >= 1) {
            a->cb_collision_shape = cb_rips[0];
        }
    }
    if (cmd_col_line) {
        uintptr_t cb_rips[4];
        if (pe_collect_rips(&img, cmd_col_line, 0x320, 0, 0, 1, cb_rips, 4) >= 1) {
            a->cb_collision_line = cb_rips[0];
        }
        /* Find RTree::SearchLineRecursive: called right after OverlapLine in Command_CollisionLine */
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, cmd_col_line, 0x320, calls, 16);
        for (int i = 0; i < nc; i++) {
            /* SearchLineRecursive calls itself recursively */
            uintptr_t sub[8];
            int ns = pe_collect_calls(&img, calls[i], 0xc0, sub, 8);
            for (int j = 0; j < ns; j++) {
                if (sub[j] == calls[i]) {
                    a->rtree_search_line_rec = calls[i];
                    break;
                }
            }
            if (a->rtree_search_line_rec) break;
        }
    }

    if (a->cb_collision_line) {
        /* CB_CollisionLine reads g_TargetObjId first, and later calls DS_List_Add_RVal */
        uintptr_t drips[6];
        if (pe_collect_rips(&img, a->cb_collision_line, 0x100, 1, 0, 0, drips, 6) >= 1) {
            a->g_target_obj_id = drips[0];
        }
        uintptr_t calls[8];
        int nc = pe_collect_calls(&img, a->cb_collision_line, 0x100, calls, 8);
        if (nc >= 3) a->ds_list_add_rval = calls[nc - 1];
    }

    /* ---- 8. RTree::Ctor -> vtable -> Dtor -> YYFree; RTree::Search -> SearchRec ---- */
    if (a->rtree_ctor) {
        uintptr_t rrips[4];
        if (pe_collect_rips(&img, a->rtree_ctor, 0x80, 0, 1, 0, rrips, 4) >= 1) {
            a->rtree_vtable = rrips[0];
            uintptr_t dtor = *(const uintptr_t *)a->rtree_vtable;
            if (pe_in_text(&img, dtor)) {
                a->rtree_dtor = dtor;
                uintptr_t calls[6];
                if (pe_collect_calls(&img, dtor, 0x90, calls, 6) >= 1) {
                    a->yyfree = calls[0];
                }
            }
        }
    }
    if (a->rtree_search) {
        /* RTree::Search calls RTree::SearchRecursive */
        uintptr_t calls[6];
        int nc = pe_collect_calls(&img, a->rtree_search, 0x140, calls, 6);
        for (int i = 0; i < nc; i++) {
            uintptr_t sub[4];
            int ns = pe_collect_calls(&img, calls[i], 0xc0, sub, 4);
            for (int j = 0; j < ns; j++) {
                if (sub[j] == calls[i]) {
                    a->rtree_search_rec = calls[i];
                    break;
                }
            }
            if (a->rtree_search_rec) break;
        }
    }

    /* ---- 9. Find DoCollision (caller of rtree_search_rec outside Search/SearchRec) -> OnRTreeOverlap ---- */
    if (a->rtree_search_rec) {
        uintptr_t refs[8];
        int nr = pe_find_rip_refs(&img, eng_lo, eng_hi, a->rtree_search_rec, refs, 8);
        for (int i = 0; i < nr; i++) {
            uintptr_t r = refs[i];
            if (r >= a->rtree_search_rec && r < a->rtree_search_rec + 0x150) continue;
            if (r >= a->rtree_search && r < a->rtree_search + 0x200) continue;
            /* Found call inside DoCollision! Scan ±0x100 around r for `lea fn(%rip)` -> OnRTreeOverlap */
            uintptr_t lo = (r > img.text_start + 0xc0) ? (r - 0xc0) : img.text_start;
            uintptr_t trips[4];
            if (pe_collect_rips(&img, lo, 0x120, 0, 0, 1, trips, 4) >= 1) {
                a->on_rtree_overlap = trips[0];
                break;
            }
        }
    }

    /* ---- 10. OnRTreeOverlap -> FindEvent, YYRealloc, mem_file_str, g_Overlap/Stamp/ColPairs ---- */
    if (a->on_rtree_overlap) {
        uintptr_t calls[8];
        int nc = pe_collect_calls(&img, a->on_rtree_overlap, 0x120, calls, 8);
        if (nc >= 3) {
            a->cobj_find_event = calls[0];
            a->yyrealloc       = calls[2];
        }
        uintptr_t drips[8];
        int nd = pe_collect_rips(&img, a->on_rtree_overlap, 0x120, 1, 0, 0, drips, 8);
        /* Order in OnRTreeOverlap:
         * [0] g_OverlapCounter
         * [1] g_CurrentStamp
         * [2] g_ColPairCount
         * [3] g_ColPairCap
         * [4] g_ColPairPtr */
        if (nd >= 5) {
            a->g_overlap_counter = drips[0];
            a->g_current_stamp   = drips[1];
            a->g_colpair_count   = drips[2];
            a->g_colpair_cap     = drips[3];
            a->g_colpair_ptr     = drips[4];
        }
        uintptr_t rrips[4];
        if (pe_collect_rips(&img, a->on_rtree_overlap, 0x120, 0, 1, 0, rrips, 4) >= 1) {
            a->mem_file_str = rrips[0];
        }
    }

    /* ---- 11. Find RTree::Insert, RTree::InsertRect, RTree::RemoveRect from RTree::Ctor callers ---- */
    if (a->rtree_ctor) {
        uintptr_t refs[12];
        int nr = pe_find_rip_refs(&img, eng_lo, eng_hi, a->rtree_ctor, refs, 12);
        for (int i = 0; i < nr; i++) {
            uintptr_t r = refs[i];
            if (r >= a->get_rtree && r < a->get_rtree + 0x80) continue;
            /* Scan forward from ctor call inside RemoveFromRTree / UpdateRTree:
             * RemoveFromRTree calls RemoveRect twice and does NOT call InsertRect.
             * UpdateRTree calls RemoveRect twice AND then calls InsertRect once! */
            uintptr_t calls[12];
            int nc = pe_collect_calls(&img, r + 4, 0x1c0, calls, 12);
            for (int j = 0; j + 2 < nc; j++) {
                /* Pattern in RemoveFromRTree & UpdateRTree: call RemoveRect, call FindNode, call RemoveRect */
                if (calls[j] == calls[j + 2] && calls[j] != calls[j + 1]) {
                    a->rtree_remove_rect = calls[j];
                    if (j + 3 < nc && calls[j + 3] != calls[j] && calls[j + 3] != calls[j + 1]) {
                        /* Check if calls[j+3] is InsertRect (not __security_check_cookie) */
                        uintptr_t cand = calls[j + 3];
                        if (cand > a->rtree_ctor && cand < a->rtree_remove_rect) {
                            a->rtree_insert_rect = cand;
                        }
                    }
                }
            }
            if (a->rtree_remove_rect && a->rtree_insert_rect) break;
        }
    }
    if (a->rtree_insert_rect) {
        /* RTree::Insert sits immediately before RTree::InsertRect and calls it */
        uintptr_t refs[8];
        int nr = pe_find_rip_refs(&img, a->rtree_insert_rect - 0x100, a->rtree_insert_rect,
                                  a->rtree_insert_rect, refs, 8);
        if (nr >= 1) {
            a->rtree_insert = pe_find_func_start(&img, refs[0], 0x80);
        }
    }

    /* ---- 12. instance_destroy -> F_InstanceDestroy_impl -> MarkInstanceForDeletion + globals ---- */
    if (f_inst_destroy) {
        /* F_InstanceDestroy ends with `e9 rel32` (32-bit tail jmp) to F_InstanceDestroy_impl */
        uintptr_t pc = f_inst_destroy, end = f_inst_destroy + 0x80;
        while (pc < end) {
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_jmp && !ins.has_modrm && ins.imm_size == 4 && pe_in_text(&img, ins.branch_target)) {
                a->instance_destroy_impl = ins.branch_target;
                break;
            }
            pc += (uintptr_t)l;
        }
    }
    if (a->instance_destroy_impl) {
        /* Inside F_InstanceDestroy_impl:
         * - `incl g_delayed_destroy_cnt(%rip)` (`ff 05`)
         * - `call MarkInstanceForDeletion`
         * - `call PerformEvent`
         * - `incl g_marked_cnt(%rip)` (`ff 05`) */
        uintptr_t pc = a->instance_destroy_impl, end = pc + 0x160;
        uintptr_t incs[4];
        int ninc = 0;
        uintptr_t last_calls[16];
        int nc = 0;
        while (pc < end) {
            if (*(const uint8_t *)pc == 0xcc && *(const uint8_t *)(pc + 1) == 0xcc) break;
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (*(const uint8_t *)pc == 0xff && *(const uint8_t *)(pc + 1) == 0x05 && ins.has_rip && ninc < 4) {
                incs[ninc++] = ins.rip_target;
            }
            if (ins.is_call && !ins.has_modrm && pe_in_text(&img, ins.branch_target) && nc < 16) {
                last_calls[nc++] = ins.branch_target;
            }
            pc += (uintptr_t)l;
        }
        if (ninc >= 2) {
            a->g_delayed_destroy_cnt = incs[0];
            a->g_marked_cnt          = incs[1];
        }
        /* Find MarkInstanceForDeletion among last_calls: it increments g_marked_cnt and sets two bools */
        for (int i = 0; i < nc; i++) {
            uintptr_t cand = last_calls[i];
            uintptr_t drips[6];
            int nd = pe_collect_rips(&img, cand, 0xa0, 1, 0, 0, drips, 6);
            if (nd >= 3 && drips[0] == a->g_marked_cnt) {
                a->mark_for_deletion     = cand;
                a->g_has_marked_active   = drips[1];
                a->g_has_marked_deactive = drips[2];
                /* Also extract yyerror, yyerror_not_inst_str, perform_event */
                uintptr_t rrips[4];
                if (pe_collect_rips(&img, cand, 0x40, 0, 1, 0, rrips, 4) >= 1) {
                    a->yyerror_not_inst_str = rrips[0];
                }
                /* jmp yyerror in prologue error branch */
                uintptr_t q = cand, qend = cand + 0x40;
                while (q < qend) {
                    X64Insn qi;
                    int ql = ntr_decode_x64(q, &qi);
                    if (ql <= 0) break;
                    if (qi.is_jmp && !qi.has_modrm && pe_in_text(&img, qi.branch_target)) {
                        a->yyerror = qi.branch_target;
                        break;
                    }
                    q += (uintptr_t)ql;
                }
                uintptr_t scalls[6];
                if (pe_collect_calls(&img, cand, 0x90, scalls, 6) >= 1) {
                    a->perform_event = scalls[0];
                }
                break;
            }
        }
    }

    /* ---- 13. collision_point & collision_ellipse -> Command_CollisionPoint / Ellipse + Precise ---- */
    if (f_col_point) {
        uintptr_t calls[12];
        int nc = pe_collect_calls(&img, f_col_point, 0x160, calls, 12);
        for (int i = 0; i < nc; i++) {
            /* Command_CollisionPoint reads g_RunRoom & g_ObjHash and calls PrecisePointCollision */
            uintptr_t drips[4];
            if (pe_collect_rips(&img, calls[i], 0x140, 1, 0, 0, drips, 4) >= 2 &&
                drips[0] == a->g_runroom && drips[1] == a->g_objhash_ptr) {
                a->collision_point_cmd = calls[i];
                uintptr_t sub[6];
                if (pe_collect_calls(&img, calls[i], 0xc0, sub, 6) >= 1) {
                    a->collision_point_precise = sub[0];
                }
                break;
            }
        }
    }
    if (f_inst_pos) {
        uintptr_t calls[16];
        int nc = pe_collect_calls(&img, f_inst_pos, 0x160, calls, 16);
        for (int i = 0; i < nc; i++) {
            uintptr_t drips[4];
            if (pe_collect_rips(&img, calls[i], 0x140, 1, 0, 0, drips, 4) >= 2 &&
                drips[0] == a->g_runroom && drips[1] == a->g_objhash_ptr) {
                a->instance_position_cmd = calls[i];
                break;
            }
        }
    }
    if (f_col_ellipse) {
        /* F_CollisionEllipse calls helper -> Command_CollisionEllipse */
        uintptr_t calls[12];
        int nc = pe_collect_calls(&img, f_col_ellipse, 0x120, calls, 12);
        if (nc >= 1) {
            uintptr_t helper = calls[nc - 1];
            uintptr_t hcalls[12];
            int nh = pe_collect_calls(&img, helper, 0x180, hcalls, 12);
            for (int i = 0; i < nh; i++) {
                uintptr_t drips[4];
                if (pe_collect_rips(&img, hcalls[i], 0x180, 1, 0, 0, drips, 4) >= 2 &&
                    drips[0] == a->g_runroom && drips[1] == a->g_objhash_ptr) {
                    a->collision_ellipse_cmd = hcalls[i];
                    uintptr_t sub[6];
                    if (pe_collect_calls(&img, hcalls[i], 0x120, sub, 6) >= 1) {
                        a->collision_ellipse_precise = sub[0];
                    }
                    break;
                }
            }
        }
    }

    /* ---- 14. CObjectGM::AddInstance, RemoveInstance, ClearInstances ---- */
    if (a->cobj_find_event && a->yyalloc && a->yyfree) {
        /* Scan ±0x2000 around CObjectGM::FindEvent for:
         * - AddInstance: `add $0x50, %rcx` (`48 83 c1 50`) + `incl 0x78(%reg)` (`ff 43 78` or `ff 4X 78`)
         * - RemoveInstance: `add $0x50, %rcx` (`48 83 c1 50`) + `decl 0x78(%reg)` (`ff 4b 78` or `ff 4X 78`)
         * - ClearInstances: clears +0x50, +0x58, +0x60, +0x68 (contains `mov 0x50(%rdi), %rcx` and `mov 0x68(%rdi), %rcx`) */
        uintptr_t lo = (a->cobj_find_event > img.text_start + 0x2000) ? (a->cobj_find_event - 0x2000) : img.text_start;
        uintptr_t hi = (a->cobj_find_event + 0x2000 < img.text_end) ? (a->cobj_find_event + 0x2000) : img.text_end;
        const uint8_t *p = (const uint8_t *)lo;
        size_t len = hi - lo;
        for (size_t i = 0; i + 4 < len; i++) {
            /* `48 83 c1 50` = add $0x50, %rcx */
            if (p[i] == 0x48 && p[i + 1] == 0x83 && p[i + 2] == 0xc1 && p[i + 3] == 0x50) {
                uintptr_t fstart = pe_find_func_start(&img, lo + i, 0x30);
                if (!fstart) continue;
                /* Check next 0x90 bytes for incl 0x78 (ff 40..47 78) vs decl 0x78 (ff 48..4f 78) */
                const uint8_t *q = (const uint8_t *)(lo + i);
                size_t qmax = (len - i > 0x90) ? 0x90 : (len - i);
                for (size_t k = 4; k + 3 <= qmax; k++) {
                    if (q[k] == 0xff && q[k + 2] == 0x78) {
                        if ((q[k + 1] & 0xf8) == 0x40 && !a->cobj_add_instance) {
                            a->cobj_add_instance = fstart;
                            /* Extract obj_file_str from lea in AddInstance */
                            uintptr_t rrips[4];
                            if (pe_collect_rips(&img, fstart, 0x80, 0, 1, 0, rrips, 4) >= 1) {
                                a->obj_file_str = rrips[0];
                            }
                            break;
                        }
                        if ((q[k + 1] & 0xf8) == 0x48 && !a->cobj_remove_instance) {
                            a->cobj_remove_instance = fstart;
                            break;
                        }
                    }
                }
            }
        }
        /* ClearInstances sits right after SLinkList::Add (which AddInstance calls!) */
        if (a->cobj_add_instance) {
            uintptr_t calls[4];
            if (pe_collect_calls(&img, a->cobj_add_instance, 0x30, calls, 4) >= 1) {
                uintptr_t slink_add = calls[0];
                /* Next function after slink_add (within +0x100) that loads 0x50 and 0x68 */
                uintptr_t pc = slink_add + 0x40, end = slink_add + 0x100;
                while (pc < end) {
                    if (*(const uint8_t *)(pc - 1) == 0xcc && *(const uint8_t *)pc != 0xcc) {
                        /* Verify it touches 0x80(%rcx) = 0x12 (`c7 81 80 00 00 00 12 00 00 00`) or 0x50/0x68 */
                        const uint8_t *q = (const uint8_t *)pc;
                        int found50 = 0, found68 = 0;
                        for (int k = 0; k < 0xa0; k++) {
                            if (q[k] == 0x48 && q[k + 1] == 0x8b && q[k + 3] == 0x50) found50 = 1;
                            if (q[k] == 0x48 && q[k + 1] == 0x8b && q[k + 3] == 0x68) found68 = 1;
                        }
                        if (found50 && found68) {
                            a->cobj_clear_instances = pc;
                            break;
                        }
                    }
                    pc++;
                }
            }
        }
    }

    /* ---- 15. YYGML_DeleteWithIterator, YYGML_NewWithIterator, YYGML_NewWithIterator_Obj ---- */
    if (a->yyfree && a->yyalloc && a->g_objhash_ptr) {
        /* Scan ±0x10000 around YYAlloc for:
         * YYGML_DeleteWithIterator: short function (~0x50 bytes) that loads 0x10(%rcx),
         * calls YYFree, zeroes 0x10(%rbx), copies (%rbx)->(%rsi) and 0x8(%rbx)->(%rdi) */
        uintptr_t lo = (a->yyalloc > img.text_start + 0x8000) ? (a->yyalloc - 0x8000) : img.text_start;
        uintptr_t hi = (a->yyalloc + 0x4000 < img.text_end) ? (a->yyalloc + 0x4000) : img.text_end;
        uintptr_t refs[64];
        int nr = pe_find_rip_refs(&img, lo, hi, a->yyfree, refs, 64);
        for (int i = 0; i < nr; i++) {
            uintptr_t fstart = pe_find_func_start(&img, refs[i], 0x40);
            if (!fstart) continue;
            const uint8_t *q = (const uint8_t *)fstart;
            /* Check for `mov 0x10(%rcx), %rcx` (`48 8b 49 10`) AND `movq $0, 0x10(%rbx)` (`48 c7 43 10 00 00 00 00`) */
            int has_ld = 0, has_zero = 0;
            for (int k = 0; k < 0x40; k++) {
                if (q[k] == 0x48 && q[k + 1] == 0x8b && q[k + 2] == 0x49 && q[k + 3] == 0x10) has_ld = 1;
                if (q[k] == 0x48 && q[k + 1] == 0xc7 && q[k + 2] == 0x43 && q[k + 3] == 0x10 &&
                    *(const uint32_t *)(q + k + 4) == 0) has_zero = 1;
            }
            if (has_ld && has_zero) {
                a->with_iter_del = fstart;
                break;
            }
        }
        /* YYGML_NewWithIterator sits within +0x600 of with_iter_del, starts by zeroing 0x10(%rcx) & 0x18(%rcx)
         * and references g_RunRoom + g_InstHash_Buckets + calls with_iter_obj */
        if (a->with_iter_del) {
            uintptr_t pc = a->with_iter_del + 0x40;
            uintptr_t end = a->with_iter_del + 0x600;
            while (pc < end) {
                if (*(const uint8_t *)(pc - 1) == 0xcc && *(const uint8_t *)pc != 0xcc) {
                    uintptr_t drips[8];
                    int nd = pe_collect_rips(&img, pc, 0x320, 1, 0, 0, drips, 8);
                    int has_room = 0, has_hash = 0;
                    for (int k = 0; k < nd; k++) {
                        if (drips[k] == a->g_runroom) has_room = 1;
                        if (drips[k] == a->g_insthash_buckets) has_hash = 1;
                    }
                    if (has_room && has_hash) {
                        a->with_iter_new = pc;
                        /* Find with_iter_obj: direct call inside with_iter_new whose callee loads g_ObjHash */
                        uintptr_t calls[16];
                        int nc = pe_collect_calls(&img, pc, 0x320, calls, 16);
                        for (int k = 0; k < nc; k++) {
                            if (calls[k] == a->yyalloc || calls[k] == a->yyerror) continue;
                            uintptr_t cdrips[4];
                            if (pe_collect_rips(&img, calls[k], 0x40, 1, 0, 0, cdrips, 4) >= 1 &&
                                cdrips[0] == a->g_objhash_ptr) {
                                a->with_iter_obj = calls[k];
                                break;
                            }
                        }
                        break;
                    }
                }
                pc++;
            }
        }
    }

    /* ---- 16. UpdateRTree() & CSprite::PreciseCollision_Legacy + g_Epsilon ---- */
    if (a->compute_bbox) {
        uintptr_t roots[2] = { cmd_place_free, cmd_place_empty };
        for (int r = 0; r < 2 && !a->update_rtree; r++) {
            if (!roots[r]) continue;
            uintptr_t calls[16];
            int nc = pe_collect_calls(&img, roots[r], 0x240, calls, 16);
            for (int i = 0; i < nc && !a->update_rtree; i++) {
                uintptr_t cand = calls[i];
                if (cand == a->compute_bbox || cand == a->get_rtree) continue;
                uintptr_t uc[4];
                int nu = pe_collect_calls(&img, cand, 0x120, uc, 4);
                if (nu == 1 && uc[0] == a->compute_bbox) {
                    a->update_rtree = cand;
                    break;
                }
            }
        }
    }

    if (a->cb_place_free) {
        /* Last direct call before `ret` in CB_PlaceFree is Collision_Instance_Instance */
        uintptr_t col_ii = 0;
        uintptr_t pc = a->cb_place_free, end = pc + 0xa0;
        if (end > img.text_end) end = img.text_end;
        while (pc < end) {
            if (*(const uint8_t *)pc == 0xcc && *(const uint8_t *)(pc + 1) == 0xcc) break;
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            if (ins.is_call && !ins.has_modrm && pe_in_text(&img, ins.branch_target)) {
                col_ii = ins.branch_target;
            }
            if (ins.is_ret) break;
            pc += (uintptr_t)l;
        }
        if (col_ii) {
            /* Inside Collision_Instance_Instance, CSprite::PreciseCollision_Legacy and
             * CSprite::PreciseCollision_New appear as consecutive calls in CSprite (.text) */
            uintptr_t ii_calls[32];
            int nc = pe_collect_calls(&img, col_ii, 0x4c0, ii_calls, 32);
            for (int i = 0; i + 1 < nc; i++) {
                uintptr_t c1 = ii_calls[i], c2 = ii_calls[i + 1];
                uintptr_t d1 = (c1 > col_ii) ? (c1 - col_ii) : (col_ii - c1);
                if (d1 > 0x40000 && c2 > c1 && (c2 - c1) < 0x3000) {
                    a->precise_collision = c1;
                    break;
                }
            }
        }
    }
    if (a->precise_collision) {
        /* First .data double in (0.0, 0.01) referenced by PreciseCollision_Legacy is g_Epsilon */
        uintptr_t drips[8];
        int nd = pe_collect_rips(&img, a->precise_collision, 0x220, 1, 0, 0, drips, 8);
        for (int i = 0; i < nd; i++) {
            double v = *(const double *)drips[i];
            if (v > 0.0 && v < 0.01) {
                a->g_epsilon = drips[i];
                break;
            }
        }
    }

    /* CRoom::RemoveMarkedInstances: `cmpl $0xfa, g_marked_cnt(%rip)` (`81 3d disp32 fa 00 00 00`)
     * followed by `setg` (`0f 9f`) + `jle` (`7e`) + `call ClearAllRTrees`, and later
     * `call RebuildAllRTrees; movl $0, g_marked_cnt(%rip)`. */
    if (a->g_marked_cnt) {
        uintptr_t lo = eng_lo < img.text_start ? img.text_start : eng_lo;
        uintptr_t hi = eng_hi > img.text_end ? img.text_end : eng_hi;
        uintptr_t found = 0;
        int matches = 0;
        for (uintptr_t p = lo; p + 18 <= hi; p++) {
            const uint8_t *b = (const uint8_t *)p;
            if (b[0] != 0x81 || b[1] != 0x3d) continue;
            uint32_t imm;
            memcpy(&imm, b + 6, 4);
            if (imm != 0xfau) continue;
            int32_t disp;
            memcpy(&disp, b + 2, 4);
            if ((uintptr_t)(p + 10 + disp) != a->g_marked_cnt) continue;
            /* Confirm `setg` (`41 0f 9f ..` or `0f 9f ..`) and `jle` (`7e ..`) immediately follow */
            int ok_tail = (b[10] == 0x41 && b[11] == 0x0f && b[12] == 0x9f && b[14] == 0x7e) ||
                          (b[10] == 0x0f && b[11] == 0x9f && b[13] == 0x7e);
            if (!ok_tail) continue;
            /* Confirm matching `movl $0, g_marked_cnt(%rip)` within +0x600 bytes */
            int has_zero = 0;
            uintptr_t z_end = (p + 0x600 < img.text_end) ? (p + 0x600) : img.text_end;
            for (uintptr_t r = p + 0x100; r + 10 <= z_end; r++) {
                const uint8_t *rb = (const uint8_t *)r;
                if (rb[0] == 0xc7 && rb[1] == 0x05) {
                    int32_t zdisp;
                    uint32_t zval;
                    memcpy(&zdisp, rb + 2, 4);
                    memcpy(&zval, rb + 6, 4);
                    if ((uintptr_t)(r + 10 + zdisp) == a->g_marked_cnt && zval == 0) {
                        has_zero = 1;
                        break;
                    }
                }
            }
            if (has_zero) {
                found = p + 6; /* address of 0x000000fa immediate */
                matches++;
            }
        }
        if (matches == 1) a->rebuild_thresh_imm1 = found;
    }

    /* ---- 17. ComputeBBox & UpdateInstanceRTree fast-path helpers ---- */
    if (a->compute_bbox) {
        uintptr_t sprite_get = 0;
        int saw_mask_disp = 0;
        uintptr_t pc = a->compute_bbox, end = pc + 0x900;
        if (end > img.text_end) end = img.text_end;
        uintptr_t cmp_addrs[16];
        int cmp_cnts[16];
        int n_cmp = 0;
        while (pc < end) {
            if (*(const uint8_t *)pc == 0xcc && *(const uint8_t *)(pc + 1) == 0xcc) break;
            X64Insn ins;
            int l = ntr_decode_x64(pc, &ins);
            if (l <= 0) break;
            uintptr_t off = pc - a->compute_bbox;
            if (!a->g_prof_enabled && off < 0x80 && ins.has_rip &&
                ins.op == 0x80 && ins.imm_size == 1 && ins.imm == 0 && pe_in_data(&img, ins.rip_target)) {
                a->g_prof_enabled = ins.rip_target;
            }
            if (!sprite_get && off < 0xc0) {
                if (!saw_mask_disp && l >= 6) {
                    const uint8_t *ib = (const uint8_t *)pc;
                    for (int k = 0; k + 4 <= l; k++) {
                        uint32_t d;
                        memcpy(&d, ib + k, 4);
                        if (d == 0x194u) { saw_mask_disp = 1; break; }
                    }
                } else if (saw_mask_disp && ins.is_call && !ins.has_modrm && pe_in_text(&img, ins.branch_target)) {
                    sprite_get = ins.branch_target;
                }
            }
            if (off >= 0x200 && off < 0x800 && ins.has_rip &&
                (ins.op == 0x38 || ins.op == 0x80) &&
                ins.rip_target != a->g_prof_enabled && pe_in_data(&img, ins.rip_target)) {
                int idx = -1;
                for (int k = 0; k < n_cmp; k++) {
                    if (cmp_addrs[k] == ins.rip_target) { idx = k; break; }
                }
                if (idx >= 0) cmp_cnts[idx]++;
                else if (n_cmp < 16) { cmp_addrs[n_cmp] = ins.rip_target; cmp_cnts[n_cmp++] = 1; }
            }
            if (!a->update_inst_rtree && off >= 0x600 && ins.is_call && !ins.has_modrm &&
                pe_in_text(&img, ins.branch_target) && a->rtree_insert_rect) {
                uintptr_t cand = ins.branch_target;
                int has_flag = 0;
                uintptr_t fl_end = (cand + 0x70 < img.text_end) ? (cand + 0x70) : img.text_end;
                for (uintptr_t q = cand; q + 4 <= fl_end; q++) {
                    uint32_t v;
                    memcpy(&v, (const uint8_t *)q, 4);
                    if (v == 0x100003u) { has_flag = 1; break; }
                }
                if (has_flag) {
                    uintptr_t uc[16];
                    int nu = pe_collect_calls(&img, cand, 0x300, uc, 16);
                    for (int k = 0; k < nu; k++) {
                        if (uc[k] == a->rtree_insert_rect) { a->update_inst_rtree = cand; break; }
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
            if (send > img.text_end) send = img.text_end;
            while (spc < send) {
                X64Insn ins;
                int l = ntr_decode_x64(spc, &ins);
                if (l <= 0) break;
                if (!a->g_sprite_count && ins.has_rip &&
                    (ins.op == 0x39 || ins.op == 0x3b) && pe_in_data(&img, ins.rip_target)) {
                    a->g_sprite_count = ins.rip_target;
                }
                if (!a->g_sprite_array && ins.has_rip &&
                    ins.op == 0x8b && pe_in_data(&img, ins.rip_target)) {
                    a->g_sprite_array = ins.rip_target;
                }
                if (ins.is_ret) break;
                spc += (uintptr_t)l;
            }
        }

        if (a->update_inst_rtree) {
            uintptr_t upc = a->update_inst_rtree, uend = upc + 0x160;
            if (uend > img.text_end) uend = img.text_end;
            uintptr_t rt_rips[16];
            int n_rt = 0;
            while (upc < uend) {
                X64Insn ins;
                int l = ntr_decode_x64(upc, &ins);
                if (l <= 0) break;
                uintptr_t uoff = upc - a->update_inst_rtree;
                if (uoff >= 0x60 && uoff < 0xc0 && ins.has_rip &&
                    (ins.op == 0x8b || ins.is_lea) && pe_in_data(&img, ins.rip_target)) {
                    int dup = 0;
                    for (int k = 0; k < n_rt; k++) if (rt_rips[k] == ins.rip_target) { dup = 1; break; }
                    if (!dup && n_rt < 16) rt_rips[n_rt++] = ins.rip_target;
                }
                if (uoff >= 0xd0 && uoff < 0x160 && ins.has_rip &&
                    ins.op == 0x80 && ins.imm_size == 1 && ins.imm == 0 && pe_in_data(&img, ins.rip_target)) {
                    if (!a->g_always_in_rtree) a->g_always_in_rtree = ins.rip_target;
                    else if (!a->g_physics_rtree_skip && ins.rip_target != a->g_always_in_rtree)
                        a->g_physics_rtree_skip = ins.rip_target;
                }
                upc += (uintptr_t)l;
            }
            for (int k = 0; k < n_rt && !a->g_rtrees; k++) {
                uintptr_t base_r = rt_rips[k];
                int has1 = 0, has2 = 0;
                for (int j = 0; j < n_rt; j++) {
                    if (rt_rips[j] == base_r + 8) has1 = 1;
                    if (rt_rips[j] == base_r + 16) has2 = 1;
                }
                if (has1 && has2) a->g_rtrees = base_r;
            }
        }
    }
}

static void nt_dump_addrs_win(const NTAddrsWin *a, FILE *fp) {
    if (!fp) fp = stderr;
    fprintf(fp, "[nt_fastcol_win] === Dynamic PE64 Resolved Addresses ===\n");
#define DUMP_W(f) fprintf(fp, "  %-26s = 0x%llx\n", #f, (unsigned long long)(a->f))
    DUMP_W(yyalloc);
    DUMP_W(yyfree);
    DUMP_W(yyrealloc);
    DUMP_W(mem_file_str);
    DUMP_W(obj_file_str);
    DUMP_W(cobj_add_instance);
    DUMP_W(cobj_remove_instance);
    DUMP_W(cobj_clear_instances);
    DUMP_W(cobj_find_event);
    DUMP_W(get_rtree);
    DUMP_W(rtree_ctor);
    DUMP_W(rtree_vtable);
    DUMP_W(rtree_dtor);
    DUMP_W(rtree_insert);
    DUMP_W(rtree_insert_rect);
    DUMP_W(rtree_remove_rect);
    DUMP_W(rtree_search);
    DUMP_W(rtree_search_rec);
    DUMP_W(rtree_search_line_rec);
    DUMP_W(on_rtree_overlap);
    DUMP_W(cb_place_free);
    DUMP_W(cb_instance_place);
    DUMP_W(cb_place_empty);
    DUMP_W(cb_collision_shape);
    DUMP_W(cb_collision_line);
    DUMP_W(g_target_obj_id);
    DUMP_W(distance_to_object);
    DUMP_W(collision_point_cmd);
    DUMP_W(instance_position_cmd);
    DUMP_W(collision_ellipse_cmd);
    DUMP_W(compute_bbox);
    DUMP_W(update_rtree);
    DUMP_W(collision_point_precise);
    DUMP_W(collision_ellipse_precise);
    DUMP_W(precise_collision);
    DUMP_W(g_epsilon);
    DUMP_W(ds_list_add_rval);
    DUMP_W(yygetint32);
    DUMP_W(find_var_slot);
    DUMP_W(find_var_inst);
    DUMP_W(g_overlap_counter);
    DUMP_W(g_colpair_count);
    DUMP_W(g_colpair_cap);
    DUMP_W(g_colpair_ptr);
    DUMP_W(g_current_stamp);
    DUMP_W(insthash_init_alloc_imm);
    DUMP_W(insthash_init_mem_imm);
    DUMP_W(g_insthash_buckets);
    DUMP_W(g_insthash_mask);
    DUMP_W(g_objhash_ptr);
    DUMP_W(g_runroom);
    DUMP_W(g_pending1_arr);
    DUMP_W(g_pending1_cnt);
    DUMP_W(g_pending2_arr);
    DUMP_W(g_pending2_cnt);
    DUMP_W(g_marked_cnt);
    DUMP_W(g_delayed_destroy_cnt);
    DUMP_W(g_has_marked_active);
    DUMP_W(g_has_marked_deactive);
    DUMP_W(yyerror);
    DUMP_W(yyerror_not_inst_str);
    DUMP_W(perform_event);
    DUMP_W(instance_number);
    DUMP_W(instance_destroy_impl);
    DUMP_W(mark_for_deletion);
    DUMP_W(with_iter_obj);
    DUMP_W(with_iter_new);
    DUMP_W(with_iter_del);
    DUMP_W(rebuild_thresh_imm1);
    DUMP_W(g_prof_enabled);
    DUMP_W(g_sprite_count);
    DUMP_W(g_sprite_array);
    DUMP_W(g_collision_compat_mode);
    DUMP_W(update_inst_rtree);
    DUMP_W(g_rtrees);
    DUMP_W(g_always_in_rtree);
    DUMP_W(g_physics_rtree_skip);
#undef DUMP_W
    fflush(fp);
}

#endif /* NT_RESOLVER_WIN_H */
