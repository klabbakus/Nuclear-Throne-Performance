#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <inttypes.h>
#include "nt_grid_stats.h"
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

/* ---- Constants for the Linux executable identified by NATIVE_SHA256 in the Makefile ---- */
#define TEXT_START 0x00410d80ULL
#define TEXT_END   0x02745890ULL
#define BUILTIN_TABLE_VA 0x032ad330ULL
#define BUILTIN_COUNT    1265

#define MAX_FRAMES   65536
#define MAX_SAMPLES  524288
#define MAX_STACK    8
#define SAMPLE_HZ    2000

typedef struct {
    uint64_t start;
    uint64_t end;
    uint8_t  kind; /* 0=runner, 1=yyc, 2=dynsym, 3=builtin */
    char     name[128];
} SymEntry;

typedef struct {
    uint32_t frame_id;
    uint64_t rip;
    uint64_t callers[MAX_STACK];
    uint8_t  n_callers;
    uint8_t  is_main;
} Sample;

typedef struct {
    double   t_sec;
    double   frame_ms;
    double   swap_ms;
    uint32_t draw_arrays;
    uint32_t draw_elements;
    uint64_t vertices;
    uint32_t bind_tex;
    uint32_t bind_fbo;
    uint32_t blend_chg;
    uint32_t buf_data;
    uint32_t use_prog;
    uint32_t gl_flush;
    uint32_t al_play;
    uint32_t samples;
} FrameRec;

static SymEntry *g_syms = NULL;
static size_t    g_nsyms = 0;

static Sample   *g_samples = NULL;
static _Atomic uint32_t g_sample_idx = 0;

static int g_frame_markers;
static GridStats *g_grid_frames;
static void (*g_take_grid_stats)(GridStats *);
static FrameRec *g_frames = NULL;
static _Atomic uint32_t g_frame_id = 0;
static int       g_builtins_loaded = 0;
static int       g_prof_active = 0;
static double    g_t0 = 0.0;
static double    g_last_frame_t = 0.0;
static uint32_t  g_max_frames = 0;
static double    g_deadline = 0.0;
static int       g_dumped = 0;
static int       g_autostart = 0;

/* ---- YYC runtime types & direct autostart hooks ---- */
typedef struct {
    union {
        double   val;
        int64_t  i64;
        void    *ptr;
    };
    uint32_t flags;
    uint32_t kind; /* 0=REAL, 5=UNDEFINED, 13=BOOL */
} RValue;

typedef void (*YYCEventFn)(void *self, void *other);
typedef RValue *(*YYCScriptFn)(void *self, void *other, RValue *res, int argc, RValue **argv);

#define YYC_TBL_UBERCONT_STEP0   0x03307b08ULL
#define YYC_TBL_VLAMBEER_STEP0   0x03308288ULL
#define YYC_TBL_MENUBTN_STEP0    0x03302570ULL
#define YYC_TBL_CHARSEL_STEP1    0x032fc990ULL
#define YYC_TBL_GOBUTTON_STEP1   0x032fff18ULL
#define YYC_TBL_GAMECONT_STEP0   0x032ff900ULL
#define YYC_TBL_CMN_CHAT_ADD     0x032e0208ULL

#define FN_SCR_MAIN_MENU_MAKE    0x0148bcd0ULL
#define FN_SCR_START_GAME        0x016631f0ULL
#define FN_SCR_CHAR_SELECT       0x01257c70ULL
#define FN_DP_TEXT_SEND          0x005a14b0ULL

static YYCEventFn  g_orig_uber_step     = NULL;
static YYCEventFn  g_orig_vlambeer_step = NULL;
static YYCEventFn  g_orig_menubtn_step  = NULL;
static YYCEventFn  g_orig_charsel_step1 = NULL;
static YYCEventFn  g_orig_go_step1      = NULL;
static YYCEventFn  g_orig_gamecont_step = NULL;
static YYCScriptFn g_orig_cmn_chat_add  = NULL;

static int g_uber_ticks   = 0;
static int g_vlam_done    = 0;
static int g_started_game = 0;
static int g_selected_chr = 0;
static int g_gc_ticks     = 0;
static int g_loaded_bench = 0;
static int g_bench_exit   = 0;
static const char *g_done_path;

static const char *rv_to_cstr(const RValue *rv) {
    if (!rv) return NULL;
    if ((rv->kind & 0xFF) == 1 && rv->ptr) {
        const char *s = *(const char * const *)rv->ptr;
        return s;
    }
    return NULL;
}

static RValue *hook_cmn_chat_add(void *self, void *other, RValue *res, int argc, RValue **argv) {
    if (argc >= 1 && argv && argv[0]) {
        const char *s = rv_to_cstr(argv[0]);
        if (s && s[0]) {
            uint32_t fid = atomic_load_explicit(&g_frame_id, memory_order_relaxed);
            fprintf(stderr, "[CHAT f=%u] %s\n", fid, s);
            if (strstr(s, "BENCH_DONE")) {
                g_bench_exit = 1;
            }
        }
    }
    if (g_orig_cmn_chat_add) return g_orig_cmn_chat_add(self, other, res, argc, argv);
    return res;
}

static void hook_gamecont_step(void *self, void *other) {
    if (g_orig_gamecont_step) g_orig_gamecont_step(self, other);
    if (!g_selected_chr) return;
    g_gc_ticks++;
    if (!g_loaded_bench && g_gc_ticks == 15) {
        g_loaded_bench = 1;
        fprintf(stderr, "[nt_prof] Hook GameCont_Step_0 (in-run tick 15) -> calling dp_text_send(\"/loadtext startup\", false)\n");
        RValue res = { .i64 = 0, .flags = 0, .kind = 5 };
        RValue *a0 = (RValue *)(uintptr_t)0x03387950ULL; /* "/loadtext startup" */
        RValue *a1 = (RValue *)(uintptr_t)0x032420c0ULL; /* false */
        RValue *argv[2] = { a0, a1 };
        ((YYCScriptFn)(uintptr_t)FN_DP_TEXT_SEND)(self, other, &res, 2, argv);
    }
}

static void hook_uber_step(void *self, void *other) {
    if (g_uber_ticks == 0) {
        fprintf(stderr, "[nt_prof] Hook UberCont_Step_0 fired! self=%p\n", self);
    }
    g_uber_ticks++;
    if (g_orig_uber_step) g_orig_uber_step(self, other);
    if (!g_started_game && g_uber_ticks == 15) {
        g_started_game = 1;
        fprintf(stderr, "[nt_prof] Hook UberCont_Step_0 (tick 15) -> calling scrStartGame(new StartConfig())\n");
        typedef RValue *(*CallBuiltinFn)(void *, void *, RValue *, int, uint32_t, RValue **);
        uint32_t sc_id = *(const uint32_t *)(uintptr_t)0x032cb830ULL;
        uint64_t ref = ((uint64_t)((sc_id >> 24) | 0x01000005U) << 32) | (sc_id & 0x00ffffffU);
        RValue sc_ref = { .i64 = (int64_t)ref, .flags = 0, .kind = 0x0f };
        RValue sc_obj = { .i64 = 0, .flags = 0, .kind = 5 };
        RValue *new_argv[1] = { &sc_ref };
        uint32_t new_fn_id = *(const uint32_t *)(uintptr_t)0x032ada68ULL;
        RValue *built = ((CallBuiltinFn)(uintptr_t)0x021b4d30ULL)(self, other, &sc_obj, 1, new_fn_id, new_argv);
        RValue res = { .i64 = 0, .flags = 0, .kind = 5 };
        RValue *sg_argv[1] = { built };
        ((YYCScriptFn)(uintptr_t)FN_SCR_START_GAME)(self, other, &res, 1, sg_argv);
    }
}

static void hook_vlambeer_step(void *self, void *other) {
    if (!g_vlam_done && g_uber_ticks >= 5) {
        g_vlam_done = 1;
        fprintf(stderr, "[nt_prof] Hook Vlambeer_Step_0 -> calling Vlambeer_Alarm_0 (skip splash cleanly)\n");
        ((YYCEventFn)(uintptr_t)0x020136b0ULL)(self, other);
        return;
    }
    if (g_orig_vlambeer_step) g_orig_vlambeer_step(self, other);
}

static void hook_menubtn_step(void *self, void *other) {
    if (g_orig_menubtn_step) g_orig_menubtn_step(self, other);
    if (!g_started_game && g_uber_ticks >= 15) {
        g_started_game = 1;
        fprintf(stderr, "[nt_prof] Hook MainMenuButton_Step_0 -> calling scrStartGame(0)\n");
        RValue res = { .i64 = 0, .flags = 0, .kind = 5 };
        RValue a0  = { .val = 0.0, .flags = 0, .kind = 0 };
        RValue *argv[1] = { &a0 };
        ((YYCScriptFn)(uintptr_t)FN_SCR_START_GAME)(self, other, &res, 1, argv);
    }
}

static void hook_charsel_step1(void *self, void *other) {
    if (g_orig_charsel_step1) g_orig_charsel_step1(self, other);
}

static void hook_go_step1(void *self, void *other) {
    if (g_orig_go_step1) g_orig_go_step1(self, other);
    static int gticks = 0;
    gticks++;
    if (!g_selected_chr && gticks == 15) {
        g_selected_chr = 1;
        fprintf(stderr, "[nt_prof] Hook GoButton_Step_1 (tick 15) -> calling scrCharSelect(0, true)\n");
        RValue res = { .i64 = 0, .flags = 0, .kind = 5 };
        RValue a0  = { .val = 0.0, .flags = 0, .kind = 0 };
        RValue a1  = { .val = 1.0, .flags = 0, .kind = 13 };
        RValue *argv[2] = { &a0, &a1 };
        ((YYCScriptFn)(uintptr_t)FN_SCR_CHAR_SELECT)(self, other, &res, 2, argv);
    }
}

static void hook_show_error(const char *msg, int abort_flag) {
    fprintf(stderr, "\n[nt_prof] === GML ERROR (abort=%d) ===\n%s\n=================================\n",
            abort_flag, msg ? msg : "(null)");
    fflush(stderr);
    _exit(2);
}

static void patch_jump_prof(uintptr_t target_va, void *hook_fn) {
    long page_sz = sysconf(_SC_PAGESIZE);
    uintptr_t page_start = target_va & ~(uintptr_t)(page_sz - 1);
    size_t len = ((target_va + 16) > (page_start + (uintptr_t)page_sz)) ? (size_t)(page_sz * 2) : (size_t)page_sz;
    if (mprotect((void *)page_start, len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return;
    uint8_t *p = (uint8_t *)target_va;
    uint64_t dst = (uint64_t)(uintptr_t)hook_fn;
    p[0] = 0x48; p[1] = 0xb8;
    memcpy(p + 2, &dst, 8);
    p[10] = 0xff; p[11] = 0xe0;
    __builtin___clear_cache((char *)p, (char *)(p + 12));
    mprotect((void *)page_start, len, PROT_READ | PROT_EXEC);
}

static void install_autostart_hooks(void) {
    patch_jump_prof(0x021a5740ULL, (void *)hook_show_error);
    void **slot_uber = (void **)(uintptr_t)(YYC_TBL_UBERCONT_STEP0 + 8);
    void **slot_vlam = (void **)(uintptr_t)(YYC_TBL_VLAMBEER_STEP0 + 8);
    void **slot_mbtn = (void **)(uintptr_t)(YYC_TBL_MENUBTN_STEP0  + 8);
    void **slot_csel = (void **)(uintptr_t)(YYC_TBL_CHARSEL_STEP1  + 8);
    void **slot_go   = (void **)(uintptr_t)(YYC_TBL_GOBUTTON_STEP1 + 8);
    void **slot_gc   = (void **)(uintptr_t)(YYC_TBL_GAMECONT_STEP0 + 8);
    void **slot_chat = (void **)(uintptr_t)(YYC_TBL_CMN_CHAT_ADD   + 8);

    g_orig_uber_step     = (YYCEventFn)(*slot_uber);
    g_orig_vlambeer_step = (YYCEventFn)(*slot_vlam);
    g_orig_menubtn_step  = (YYCEventFn)(*slot_mbtn);
    g_orig_charsel_step1 = (YYCEventFn)(*slot_csel);
    g_orig_go_step1      = (YYCEventFn)(*slot_go);
    g_orig_gamecont_step = (YYCEventFn)(*slot_gc);
    g_orig_cmn_chat_add  = (YYCScriptFn)(*slot_chat);

    *slot_uber = (void *)hook_uber_step;
    *slot_vlam = (void *)hook_vlambeer_step;
    *slot_mbtn = (void *)hook_menubtn_step;
    *slot_csel = (void *)hook_charsel_step1;
    *slot_go   = (void *)hook_go_step1;
    *slot_gc   = (void *)hook_gamecont_step;
    *slot_chat = (void *)hook_cmn_chat_add;
    fprintf(stderr, "[nt_prof] Installed YYC autostart hooks (uber=%p vlam=%p go=%p gc=%p chat=%p)\n",
            (void *)g_orig_uber_step, (void *)g_orig_vlambeer_step,
            (void *)g_orig_go_step1, (void *)g_orig_gamecont_step, (void *)g_orig_cmn_chat_add);
}

static pthread_t g_main_thread;
static uintptr_t g_main_stack_lo = 0;
static uintptr_t g_main_stack_hi = 0;

/* Per-frame live counters (reset at glXSwapBuffers) */
static _Atomic uint32_t c_draw_arrays   = 0;
static _Atomic uint32_t c_draw_elements = 0;
static _Atomic uint64_t c_vertices      = 0;
static _Atomic uint32_t c_bind_tex      = 0;
static _Atomic uint32_t c_bind_fbo      = 0;
static _Atomic uint32_t c_blend_chg     = 0;
static _Atomic uint32_t c_buf_data      = 0;
static _Atomic uint32_t c_use_prog      = 0;
static _Atomic uint32_t c_gl_flush      = 0;
static _Atomic uint32_t c_al_play       = 0;
static _Atomic uint32_t c_frame_samples = 0;

static char g_out_dir[512] = "out";

static double now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int sym_cmp(const void *a, const void *b) {
    const SymEntry *sa = (const SymEntry *)a;
    const SymEntry *sb = (const SymEntry *)b;
    if (sa->start < sb->start) return -1;
    if (sa->start > sb->start) return 1;
    return 0;
}

static const SymEntry *find_sym(uint64_t addr) {
    if (!g_syms || g_nsyms == 0) return NULL;
    size_t lo = 0, hi = g_nsyms;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (g_syms[mid].end <= addr) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < g_nsyms && addr >= g_syms[lo].start && addr < g_syms[lo].end) {
        return &g_syms[lo];
    }
    return NULL;
}

static void load_symbols(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "[nt_prof] WARNING: cannot open symbols file %s\n", path);
        return;
    }
    size_t cap = 36000;
    g_syms = (SymEntry *)calloc(cap, sizeof(SymEntry));
    char line[512];
    if (fgets(line, sizeof(line), f) == NULL) {
        fclose(f);
        return;
    }
    while (fgets(line, sizeof(line), f)) {
        if (g_nsyms >= cap) {
            cap *= 2;
            g_syms = (SymEntry *)realloc(g_syms, cap * sizeof(SymEntry));
        }
        char *p = line;
        char *t1 = strchr(p, '\t'); if (!t1) continue; *t1 = 0;
        char *t2 = strchr(t1 + 1, '\t'); if (!t2) continue; *t2 = 0;
        char *t3 = strchr(t2 + 1, '\t'); if (!t3) continue; *t3 = 0;
        char *t4 = strchr(t3 + 1, '\t'); if (!t4) continue; *t4 = 0;
        char *t5 = strchr(t4 + 1, '\t'); if (!t5) continue; *t5 = 0;
        char *nm = t5 + 1;
        size_t nlen = strlen(nm);
        while (nlen > 0 && (nm[nlen - 1] == '\n' || nm[nlen - 1] == '\r')) nm[--nlen] = 0;

        SymEntry *e = &g_syms[g_nsyms++];
        e->start = strtoull(p, NULL, 16);
        e->end   = strtoull(t1 + 1, NULL, 16);
        const char *kind = t3 + 1;
        if (strncmp(kind, "yyc", 3) == 0) e->kind = 1;
        else if (strcmp(kind, "dynsym") == 0) e->kind = 2;
        else e->kind = 0;
        strncpy(e->name, nm, sizeof(e->name) - 1);
        e->name[sizeof(e->name) - 1] = 0;
    }
    fclose(f);
    qsort(g_syms, g_nsyms, sizeof(SymEntry), sym_cmp);
    fprintf(stderr, "[nt_prof] Loaded %zu symbols from %s\n", g_nsyms, path);
}

static void enrich_builtins(void) {
    if (g_builtins_loaded) return;
    g_builtins_loaded = 1;
    if (!g_syms) return;
    typedef struct { const char *name; void *fn; } BuiltinPair;
    const BuiltinPair *tbl = (const BuiltinPair *)(uintptr_t)BUILTIN_TABLE_VA;
    int updated = 0;
    for (int i = 0; i < BUILTIN_COUNT; i++) {
        uint64_t fn = (uint64_t)(uintptr_t)tbl[i].fn;
        const char *nm = tbl[i].name;
        if (!nm || fn < TEXT_START || fn >= TEXT_END) continue;
        /* Binary search exact or containing FDE */
        SymEntry *e = (SymEntry *)find_sym(fn);
        if (e && e->kind == 0 && e->start == fn) {
            snprintf(e->name, sizeof(e->name), "builtin:%s", nm);
            e->kind = 3;
            updated++;
        }
    }
    fprintf(stderr, "[nt_prof] Enriched %d runtime GML builtins\n", updated);
}

static void sigprof_handler(int sig, siginfo_t *info, void *uctx) {
    (void)sig;
    (void)info;
    if (!g_prof_active || !g_samples) return;

    ucontext_t *uc = (ucontext_t *)uctx;
    uint64_t rip = (uint64_t)uc->uc_mcontext.gregs[REG_RIP];
    uint64_t rsp = (uint64_t)uc->uc_mcontext.gregs[REG_RSP];

    uint32_t idx = atomic_fetch_add_explicit(&g_sample_idx, 1, memory_order_relaxed);
    if (idx >= MAX_SAMPLES) return;

    uint32_t fid = atomic_load_explicit(&g_frame_id, memory_order_relaxed);
    atomic_fetch_add_explicit(&c_frame_samples, 1, memory_order_relaxed);

    Sample *s = &g_samples[idx];
    s->frame_id = fid;
    s->rip = rip;
    s->n_callers = 0;
    int is_main = pthread_equal(pthread_self(), g_main_thread) ? 1 : 0;
    s->is_main = (uint8_t)is_main;

    if (is_main && g_main_stack_lo && rsp >= g_main_stack_lo && rsp + 8 <= g_main_stack_hi) {
        uintptr_t limit = rsp + 2048; /* scan top 256 qwords of stack */
        if (limit > g_main_stack_hi) limit = g_main_stack_hi;
        uint64_t last_start = 0;
        const SymEntry *leaf = find_sym(rip);
        if (leaf) last_start = leaf->start;
        for (uintptr_t p = rsp; p + 8 <= limit && s->n_callers < MAX_STACK; p += 8) {
            uint64_t val = *(const uint64_t *)p;
            if (val >= TEXT_START + 6 && val < TEXT_END) {
                /* Verify return address is immediately preceded by an x86-64 CALL instruction */
                const uint8_t *code = (const uint8_t *)(uintptr_t)val;
                int is_call = (code[-5] == 0xE8) ||
                              (code[-2] == 0xFF && (code[-1] & 0x38) == 0x10) ||
                              (code[-3] == 0xFF && (code[-2] & 0x38) == 0x10) ||
                              (code[-4] == 0xFF && (code[-3] & 0x38) == 0x10) ||
                              (code[-6] == 0xFF && (code[-5] & 0x38) == 0x10);
                if (!is_call) continue;
                const SymEntry *se = find_sym(val - 1);
                if (se && se->start != last_start) {
                    int dup = 0;
                    for (uint8_t k = 0; k < s->n_callers; k++) {
                        if (s->callers[k] == se->start) { dup = 1; break; }
                    }
                    if (!dup) {
                        s->callers[s->n_callers++] = se->start;
                        last_start = se->start;
                    }
                }
            }
        }
    }
}

static void capture_main_stack(void) {
    g_main_thread = pthread_self();
    pthread_attr_t attr;
    if (pthread_getattr_np(g_main_thread, &attr) == 0) {
        void *addr = NULL;
        size_t sz = 0;
        if (pthread_attr_getstack(&attr, &addr, &sz) == 0 && addr && sz) {
            g_main_stack_lo = (uintptr_t)addr;
            g_main_stack_hi = (uintptr_t)addr + sz;
        }
        pthread_attr_destroy(&attr);
    }
}

static void start_profiler_timer(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = sigprof_handler;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, NULL);

    struct itimerval it;
    long usec = 1000000L / SAMPLE_HZ;
    it.it_interval.tv_sec = 0;
    it.it_interval.tv_usec = usec;
    it.it_value.tv_sec = 0;
    it.it_value.tv_usec = usec;
    g_prof_active = 1;
    setitimer(ITIMER_PROF, &it, NULL);
}

static void stop_profiler_timer(void) {
    g_prof_active = 0;
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    setitimer(ITIMER_PROF, &it, NULL);
}

/* ---- Aggregation & Report Dump ---- */
typedef struct {
    uint64_t key;
    uint32_t self_all;
    uint32_t self_slow;
    uint32_t incl_all;
    uint32_t incl_slow;
    char     name[160];
} AggRow;

static AggRow *g_agg = NULL;
static size_t  g_nagg = 0, g_agg_cap = 0;

static void resolve_name(uint64_t addr, char *buf, size_t sz) {
    const SymEntry *se = find_sym(addr);
    if (se) {
        snprintf(buf, sz, "%s", se->name);
        return;
    }
    Dl_info dli;
    if (dladdr((void *)(uintptr_t)addr, &dli) && dli.dli_fname) {
        const char *bn = strrchr(dli.dli_fname, '/');
        bn = bn ? bn + 1 : dli.dli_fname;
        if (dli.dli_sname) {
            snprintf(buf, sz, "%s!%s", bn, dli.dli_sname);
        } else {
            snprintf(buf, sz, "%s+0x%lx", bn, (unsigned long)((uintptr_t)addr - (uintptr_t)dli.dli_fbase));
        }
        return;
    }
    snprintf(buf, sz, "unknown_0x%lx", (unsigned long)addr);
}

static uint64_t canonical_key(uint64_t addr) {
    const SymEntry *se = find_sym(addr);
    if (se) return se->start;
    Dl_info dli;
    if (dladdr((void *)(uintptr_t)addr, &dli) && dli.dli_saddr) {
        return (uint64_t)(uintptr_t)dli.dli_saddr;
    }
    return addr & ~0xFFFULL;
}

static AggRow *get_agg(uint64_t key, uint64_t sample_addr) {
    for (size_t i = 0; i < g_nagg; i++) {
        if (g_agg[i].key == key) return &g_agg[i];
    }
    if (g_nagg >= g_agg_cap) {
        g_agg_cap = g_agg_cap ? g_agg_cap * 2 : 2048;
        g_agg = (AggRow *)realloc(g_agg, g_agg_cap * sizeof(AggRow));
    }
    AggRow *r = &g_agg[g_nagg++];
    memset(r, 0, sizeof(*r));
    r->key = key;
    resolve_name(sample_addr, r->name, sizeof(r->name));
    return r;
}

static int cmp_self_slow(const void *a, const void *b) {
    const AggRow *ra = (const AggRow *)a, *rb = (const AggRow *)b;
    if (rb->self_slow != ra->self_slow) return (rb->self_slow > ra->self_slow) ? 1 : -1;
    if (rb->self_all != ra->self_all) return (rb->self_all > ra->self_all) ? 1 : -1;
    return 0;
}

static int cmp_incl_slow(const void *a, const void *b) {
    const AggRow *ra = (const AggRow *)a, *rb = (const AggRow *)b;
    if (rb->incl_slow != ra->incl_slow) return (rb->incl_slow > ra->incl_slow) ? 1 : -1;
    if (rb->incl_all != ra->incl_all) return (rb->incl_all > ra->incl_all) ? 1 : -1;
    return 0;
}

static void dump_report(void) {
    if (g_dumped) return;
    g_dumped = 1;
    stop_profiler_timer();
    mkdir(g_out_dir, 0755);

    uint32_t nframes = atomic_load(&g_frame_id);
    if (nframes > MAX_FRAMES) nframes = MAX_FRAMES;
    uint32_t nsamples = atomic_load(&g_sample_idx);
    if (nsamples > MAX_SAMPLES) nsamples = MAX_SAMPLES;

    double slow_thresh_ms = 35.0;
    const char *env_thresh = getenv("NT_PROF_SLOW_MS");
    if (env_thresh && atof(env_thresh) > 0) slow_thresh_ms = atof(env_thresh);

    /* Write frames.csv */
    char fpath[600];
    snprintf(fpath, sizeof(fpath), "%s/frames.csv", g_out_dir);
    FILE *ff = fopen(fpath, "w");
    uint32_t slow_frames = 0;
    double max_ms = 0.0, sum_ms = 0.0, sum_slow_ms = 0.0;
    if (ff) {
        fprintf(ff, "frame,t_sec,frame_ms,swap_ms,cpu_ms,draw_arrays,draw_elements,vertices,bind_tex,bind_fbo,blend_chg,buf_data,use_prog,gl_flush,al_play,samples\n");
        for (uint32_t i = 0; i < nframes; i++) {
            FrameRec *fr = &g_frames[i];
            double cpu_ms = fr->frame_ms - fr->swap_ms;
            if (cpu_ms < 0) cpu_ms = 0;
            fprintf(ff, "%u,%.4f,%.3f,%.3f,%.3f,%u,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u\n",
                    i, fr->t_sec, fr->frame_ms, fr->swap_ms, cpu_ms,
                    fr->draw_arrays, fr->draw_elements, (unsigned long long)fr->vertices,
                    fr->bind_tex, fr->bind_fbo, fr->blend_chg, fr->buf_data,
                    fr->use_prog, fr->gl_flush, fr->al_play, fr->samples);
            sum_ms += fr->frame_ms;
            if (fr->frame_ms > max_ms) max_ms = fr->frame_ms;
            if (fr->frame_ms >= slow_thresh_ms) {
                slow_frames++;
                sum_slow_ms += fr->frame_ms;
            }
        }
        fclose(ff);
    }

    if (g_grid_frames) {
        char path[600];
        snprintf(path, sizeof(path), "%s/grid.csv", g_out_dir);
        FILE *grid = fopen(path, "w");
        if (grid) {
            fprintf(grid, "frame,inserts,reinserts,unchanged,same_cells,large_inserts,patch_bbox_calls,"
                          "queries,candidates,duplicates,large_candidates,pairs,eb2_calls,eb2_skips,contact_calls,contact_skips,contact_moves,"
                          "step_checked,step_reused,dense_rebuilt,dense_tested,dense_passed,alarm_checked,alarm_scanned,alarm_writes\n");
            for (uint32_t i = 0; i < nframes; i++) {
                const GridStats *m = &g_grid_frames[i];
                fprintf(grid, "%u,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                              ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                              ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                              ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64
                              ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
                        i, m->inserts, m->reinserts, m->unchanged, m->same_cells, m->large_inserts,
                        m->bbox_calls, m->queries, m->candidates, m->duplicates, m->large_candidates, m->pairs,
                        m->eb2_calls, m->eb2_skips, m->contact_calls, m->contact_skips, m->contact_moves,
                        m->step_checked, m->step_reused, m->dense_rebuilt, m->dense_tested, m->dense_passed,
                        m->alarm_checked, m->alarm_scanned, m->alarm_writes);
            }
            fclose(grid);
        }
    }

    /* Aggregate samples */
    uint32_t total_slow_samples = 0;
    for (uint32_t i = 0; i < nsamples; i++) {
        Sample *s = &g_samples[i];
        int is_slow = (s->frame_id < nframes && g_frames[s->frame_id].frame_ms >= slow_thresh_ms);
        if (is_slow) total_slow_samples++;

        uint64_t k = canonical_key(s->rip);
        AggRow *r = get_agg(k, s->rip);
        r->self_all++;
        r->incl_all++;
        if (is_slow) { r->self_slow++; r->incl_slow++; }

        for (uint8_t c = 0; c < s->n_callers; c++) {
            uint64_t ck = s->callers[c];
            if (ck == k) continue;
            AggRow *cr = get_agg(ck, ck);
            cr->incl_all++;
            if (is_slow) cr->incl_slow++;
        }
    }

    char rpath[600];
    snprintf(rpath, sizeof(rpath), "%s/profile_report.txt", g_out_dir);
    FILE *rf = fopen(rpath, "w");
    if (!rf) return;

    fprintf(rf, "=== Nuclear Throne Native + OpenGL Profile Report ===\n");
    fprintf(rf, "Frames recorded: %u | Avg frame: %.2f ms | Max frame: %.2f ms\n",
            nframes, nframes ? sum_ms / nframes : 0.0, max_ms);
    fprintf(rf, "Slow frames (>= %.1f ms): %u (avg %.2f ms)\n",
            slow_thresh_ms, slow_frames, slow_frames ? sum_slow_ms / slow_frames : 0.0);
    fprintf(rf, "CPU samples: %u total | %u during slow frames (at %d Hz)\n\n",
            nsamples, total_slow_samples, SAMPLE_HZ);

    /* Top 10 slowest frames */
    fprintf(rf, "--- Top 15 Slowest Frames ---\n");
    fprintf(rf, "%6s %8s %8s %8s %7s %9s %6s %6s %6s %6s %5s\n",
            "frame", "total_ms", "cpu_ms", "swap_ms", "draws", "verts", "fbo", "blend", "tex", "buf", "al");
    /* Simple selection of top 15 */
    uint8_t *used = (uint8_t *)calloc(nframes + 1, 1);
    for (int top = 0; top < 15 && top < (int)nframes; top++) {
        int best = -1;
        for (uint32_t i = 0; i < nframes; i++) {
            if (!used[i] && (best == -1 || g_frames[i].frame_ms > g_frames[best].frame_ms)) best = (int)i;
        }
        if (best == -1) break;
        used[best] = 1;
        FrameRec *fr = &g_frames[best];
        fprintf(rf, "%6d %8.2f %8.2f %8.2f %7u %9llu %6u %6u %6u %6u %5u\n",
                best, fr->frame_ms, fr->frame_ms - fr->swap_ms, fr->swap_ms,
                fr->draw_arrays + fr->draw_elements, (unsigned long long)fr->vertices,
                fr->bind_fbo, fr->blend_chg, fr->bind_tex, fr->buf_data, fr->al_play);
    }
    free(used);

    uint32_t denom_slow = total_slow_samples ? total_slow_samples : (nsamples ? nsamples : 1);
    uint32_t denom_all  = nsamples ? nsamples : 1;

    qsort(g_agg, g_nagg, sizeof(AggRow), cmp_self_slow);
    fprintf(rf, "\n--- Top 35 SELF (Leaf) CPU Hotspots (Slow Frames vs All) ---\n");
    fprintf(rf, "%7s %7s %7s %7s  %s\n", "slow%", "slow#", "all%", "all#", "function");
    for (size_t i = 0; i < g_nagg && i < 35; i++) {
        AggRow *r = &g_agg[i];
        if (r->self_all == 0) continue;
        fprintf(rf, "%6.2f%% %7u %6.2f%% %7u  %s\n",
                100.0 * r->self_slow / denom_slow, r->self_slow,
                100.0 * r->self_all / denom_all, r->self_all,
                r->name);
    }

    qsort(g_agg, g_nagg, sizeof(AggRow), cmp_incl_slow);
    fprintf(rf, "\n--- Top 35 INCLUSIVE (On-Stack) CPU Hotspots (Slow Frames vs All) ---\n");
    fprintf(rf, "%7s %7s %7s %7s  %s\n", "slow%", "slow#", "all%", "all#", "function");
    for (size_t i = 0; i < g_nagg && i < 35; i++) {
        AggRow *r = &g_agg[i];
        if (r->incl_all == 0) continue;
        fprintf(rf, "%6.2f%% %7u %6.2f%% %7u  %s\n",
                100.0 * r->incl_slow / denom_slow, r->incl_slow,
                100.0 * r->incl_all / denom_all, r->incl_all,
                r->name);
    }

    fprintf(rf, "\n--- Top 35 GML-ONLY (YYC / Builtin) Hotspots (Inclusive, Slow Frames) ---\n");
    fprintf(rf, "%7s %7s %7s %7s  %s\n", "slow%", "slow#", "all%", "all#", "gml_function");
    int shown = 0;
    for (size_t i = 0; i < g_nagg && shown < 35; i++) {
        AggRow *r = &g_agg[i];
        if (r->incl_all == 0) continue;
        if (strncmp(r->name, "gml_", 4) == 0 || strncmp(r->name, "builtin:", 8) == 0) {
            fprintf(rf, "%6.2f%% %7u %6.2f%% %7u  %s\n",
                    100.0 * r->incl_slow / denom_slow, r->incl_slow,
                    100.0 * r->incl_all / denom_all, r->incl_all,
                    r->name);
            shown++;
        }
    }

    fclose(rf);

    /* Write raw samples.bin for phase-by-phase Python analysis */
    char spath[600];
    snprintf(spath, sizeof(spath), "%s/samples.bin", g_out_dir);
    FILE *sf = fopen(spath, "wb");
    if (sf) {
        fwrite(g_samples, sizeof(Sample), nsamples, sf);
        fclose(sf);
    }

    fprintf(stderr, "[nt_prof] Wrote report to %s, %s, and %s (%u samples)\n", rpath, fpath, spath, nsamples);
}

/* ---- OpenGL / GLX / OpenAL Hooks ---- */
typedef unsigned int GLenum;
typedef int          GLint;
typedef int          GLsizei;
typedef unsigned int GLuint;
typedef long         GLsizeiptr;

void glXSwapBuffers(void *dpy, unsigned long drawable) {
    static void (*real_fn)(void *, unsigned long) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glXSwapBuffers");

    if (!g_builtins_loaded) {
        capture_main_stack();
        enrich_builtins();
        g_t0 = now_sec();
        g_last_frame_t = g_t0;
        start_profiler_timer();
    }

    double t_before_swap = now_sec();
    real_fn(dpy, drawable);
    double t_after_swap = now_sec();
    double frame_ms = (t_after_swap - g_last_frame_t) * 1000.0;

    uint32_t fid = atomic_fetch_add_explicit(&g_frame_id, 1, memory_order_relaxed);
    if (fid < MAX_FRAMES && g_frames) {
        if (g_grid_frames) g_take_grid_stats(&g_grid_frames[fid]);
        FrameRec *fr = &g_frames[fid];
        fr->t_sec         = t_after_swap - g_t0;
        fr->frame_ms      = frame_ms;
        fr->swap_ms       = (t_after_swap - t_before_swap) * 1000.0;
        fr->draw_arrays   = atomic_exchange_explicit(&c_draw_arrays, 0, memory_order_relaxed);
        fr->draw_elements = atomic_exchange_explicit(&c_draw_elements, 0, memory_order_relaxed);
        fr->vertices      = atomic_exchange_explicit(&c_vertices, 0, memory_order_relaxed);
        fr->bind_tex      = atomic_exchange_explicit(&c_bind_tex, 0, memory_order_relaxed);
        fr->bind_fbo      = atomic_exchange_explicit(&c_bind_fbo, 0, memory_order_relaxed);
        fr->blend_chg     = atomic_exchange_explicit(&c_blend_chg, 0, memory_order_relaxed);
        fr->buf_data      = atomic_exchange_explicit(&c_buf_data, 0, memory_order_relaxed);
        fr->use_prog      = atomic_exchange_explicit(&c_use_prog, 0, memory_order_relaxed);
        fr->gl_flush      = atomic_exchange_explicit(&c_gl_flush, 0, memory_order_relaxed);
        fr->al_play       = atomic_exchange_explicit(&c_al_play, 0, memory_order_relaxed);
        fr->samples       = atomic_exchange_explicit(&c_frame_samples, 0, memory_order_relaxed);
    }
    g_last_frame_t = t_after_swap;
    /* stdout and stderr go to the same unbuffered benchmark pipe. A GML
     * marker between two swaps belongs to the next frame to be presented. */
    if (g_frame_markers) fprintf(stderr, "[nt_frame] %u %.3f\n", fid, frame_ms);

    if (!g_bench_exit && g_done_path && (fid & 15) == 0 && access(g_done_path, F_OK) == 0) {
        g_bench_exit = 1;
    }

    int complete = g_bench_exit || (g_max_frames && fid + 1 >= g_max_frames);
    if (complete || (g_deadline > 0.0 && t_after_swap >= g_deadline)) {
        if (!complete) fprintf(stderr, "[benchmark] Time limit reached (saving partial profile)\n");
        fprintf(stderr, "[nt_prof] Auto-exiting after %u frames (%.2fs)\n",
                fid + 1, t_after_swap - g_t0);
        dump_report();
        _exit(0);
    }
}

void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    static void (*real_fn)(GLenum, GLint, GLsizei) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glDrawArrays");
    atomic_fetch_add_explicit(&c_draw_arrays, 1, memory_order_relaxed);
    if (count > 0) atomic_fetch_add_explicit(&c_vertices, (uint64_t)count, memory_order_relaxed);
    real_fn(mode, first, count);
}

void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
    static void (*real_fn)(GLenum, GLsizei, GLenum, const void *) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glDrawElements");
    atomic_fetch_add_explicit(&c_draw_elements, 1, memory_order_relaxed);
    if (count > 0) atomic_fetch_add_explicit(&c_vertices, (uint64_t)count, memory_order_relaxed);
    real_fn(mode, count, type, indices);
}

void glBindTexture(GLenum target, GLuint texture) {
    static void (*real_fn)(GLenum, GLuint) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glBindTexture");
    atomic_fetch_add_explicit(&c_bind_tex, 1, memory_order_relaxed);
    real_fn(target, texture);
}

void glBindFramebuffer(GLenum target, GLuint framebuffer) {
    static void (*real_fn)(GLenum, GLuint) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glBindFramebuffer");
    atomic_fetch_add_explicit(&c_bind_fbo, 1, memory_order_relaxed);
    real_fn(target, framebuffer);
}

void glBlendFunc(GLenum sfactor, GLenum dfactor) {
    static void (*real_fn)(GLenum, GLenum) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glBlendFunc");
    atomic_fetch_add_explicit(&c_blend_chg, 1, memory_order_relaxed);
    real_fn(sfactor, dfactor);
}

void glBlendFuncSeparate(GLenum sr, GLenum dr, GLenum sa, GLenum da) {
    static void (*real_fn)(GLenum, GLenum, GLenum, GLenum) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glBlendFuncSeparate");
    atomic_fetch_add_explicit(&c_blend_chg, 1, memory_order_relaxed);
    real_fn(sr, dr, sa, da);
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) {
    static void (*real_fn)(GLenum, GLsizeiptr, const void *, GLenum) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glBufferData");
    atomic_fetch_add_explicit(&c_buf_data, 1, memory_order_relaxed);
    real_fn(target, size, data, usage);
}

void glUseProgram(GLuint program) {
    static void (*real_fn)(GLuint) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glUseProgram");
    atomic_fetch_add_explicit(&c_use_prog, 1, memory_order_relaxed);
    real_fn(program);
}

void glFlush(void) {
    static void (*real_fn)(void) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "glFlush");
    atomic_fetch_add_explicit(&c_gl_flush, 1, memory_order_relaxed);
    real_fn();
}

void alSourcePlay(GLuint source) {
    static void (*real_fn)(GLuint) = NULL;
    if (!real_fn) real_fn = dlsym(RTLD_NEXT, "alSourcePlay");
    atomic_fetch_add_explicit(&c_al_play, 1, memory_order_relaxed);
    real_fn(source);
}

/* ---- Constructor / Destructor ---- */
__attribute__((constructor))
static void nt_prof_init(void) {
    /* Only attach to the actual nuclearthrone process, not wrapper shell/bwrap processes! */
    char exe[512];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return;
    exe[n] = 0;
    if (!strstr(exe, "nuclearthrone")) return;

    g_done_path = getenv("NT_PROF_DONE_PATH");
    const char *markers = getenv("NT_PROF_FRAME_MARKERS");
    g_frame_markers = markers && markers[0] == '1';
    g_take_grid_stats = dlsym(RTLD_DEFAULT, "nt_take_grid_stats_v5");
    if (g_take_grid_stats) {
        g_grid_frames = calloc(MAX_FRAMES, sizeof(GridStats));
        Dl_info info;
        if (dladdr((void *)g_take_grid_stats, &info))
            fprintf(stderr, "[nt_prof] Patch base %p\n", info.dli_fbase);
    }
    const char *env_out = getenv("NT_PROF_OUT");
    if (env_out && env_out[0]) {
        strncpy(g_out_dir, env_out, sizeof(g_out_dir) - 1);
    }
    const char *env_syms = getenv("NT_PROF_SYMS");
    if (!env_syms || !env_syms[0]) env_syms = "symbols.tsv";
    const char *env_mf = getenv("NT_PROF_MAX_FRAMES");
    if (env_mf && atoi(env_mf) > 0) g_max_frames = (uint32_t)atoi(env_mf);
    const char *env_ms = getenv("NT_PROF_MAX_SEC");
    /* Leave a short window for flushing reports before the launcher's watchdog. */
    if (env_ms && atof(env_ms) > 0.0) {
        double limit = atof(env_ms);
        g_deadline = now_sec() + limit - (limit > 2.0 ? 1.0 : 0.0);
    }
    const char *env_as = getenv("NT_PROF_AUTOSTART");
    if (env_as && atoi(env_as) > 0) {
        g_autostart = 1;
        install_autostart_hooks();
    }

    g_samples = (Sample *)calloc(MAX_SAMPLES, sizeof(Sample));
    g_frames  = (FrameRec *)calloc(MAX_FRAMES, sizeof(FrameRec));
    load_symbols(env_syms);
    atexit(dump_report);
    fprintf(stderr, "[nt_prof] Initialized for %s (out=%s)\n", exe, g_out_dir);
}

__attribute__((destructor))
static void nt_prof_fini(void) {
    if (g_prof_active) dump_report();
}
