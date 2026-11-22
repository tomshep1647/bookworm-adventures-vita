/* lvm.h - minimal interpreter for the PopCap/LuaPlus-style Lua 5.0 bytecode found in main.pak.
 * Portable C99, no dependencies. Intended to run on PC (SDL2) and PS Vita (VitaSDK).
 * Memory: stop-the-world mark & sweep (see "garbage collector" in lvm.c). The collector state is
 * process-global, so use one VM per process. Objects referenced only from C must be kept in L->registry. */
#ifndef LVM_H
#define LVM_H
#include <stdint.h>
#include <stddef.h>
#include <setjmp.h>

typedef enum { T_NIL = 0, T_BOOL, T_NUM, T_STR, T_TABLE, T_LFUNC, T_CFUNC, T_UDATA, T_NOSELF } VType;

typedef struct VM VM;
typedef struct Str Str;
typedef struct Table Table;
typedef struct Closure Closure;
typedef struct Proto Proto;
typedef struct UpVal UpVal;
struct Value;
/* C function: args at a[0..n-1]; push results with vm_ret*, return result count */
typedef int (*CFn)(VM *L, struct Value *a, int n);

typedef struct Value {
    VType t;
    union { double n; int b; Str *s; Table *h; Closure *c; CFn f; void *u; } v;
} Value;

/* header shared by collectable objects (strings live in the intern table instead) */
typedef struct GCHdr { struct GCHdr *gcnext; uint8_t gctype, marked, frozen; } GCHdr;

struct Str { Str *next; uint32_t hash; int len; uint8_t marked, ci; char s[1]; };   /* ci: cached answer of the two-spellings test (lvm.c str_collides) */

typedef struct { Value k, v; } Node;
struct Table { GCHdr gc; Value *arr; int asize; Node *node; int cap, used; Table *meta;   /* arr: keys 0..asize-1 */
               unsigned char icase, icase_dirty, udata; int site; };   /* udata: an engine object (type() says "userdata", vm_set_userdata) */   /* site: the NEWTABLE that made it (size hints, lvm.c), 0 = none */   /* setprot 'i': case-insensitive string-key reads (lvm.c icase_get) */

struct Proto {
    GCHdr gc;
    Str *src; int linedefined, nups, np, is_vararg, maxstack;
    int nk; Value *k;
    int nproto; Proto **p;
    int ncode; uint32_t *code;
    int nline; int *line;
    double prof_time; unsigned long long prof_insn; unsigned long prof_calls;   /* vm_prof_on: self time, instructions, calls */
    int *site;                  /* per instruction: the NEWTABLE site id (lazily allocated; see "table size hints" in lvm.c) */
};

struct UpVal { GCHdr gc; Value *v; Value closed; UpVal *next; };
struct Closure { GCHdr gc; Proto *p; UpVal **up; int nup; };

#define STACKSZ 262144
#define RBUF 1024
#define MAXFR 400

typedef struct { Closure *cl; Proto *p; const uint32_t *pc; Value *limit; } Frame;

struct VM {
    Value *stack, *top;
    Value *hw;                /* highest stack slot written so far (GC clears stale slots up to here) */
    Table *globals;
    Table *registry;          /* objects referenced from C (e.g. the file metatable) */
    UpVal *openup;
    jmp_buf *errjmp;
    char errmsg[1024];
    char errtrace[512];       /* the Lua call chain at the last error, innermost first ("src:line <- src:line ..."); errmsg is unchanged */
    Value rbuf[RBUF];
    int nret;
    int depth;
    Frame fr[MAXFR];
    unsigned long long insn_count;
};

/* values */
#define NILV ((Value){T_NIL, {0}})
static inline Value vnum(double d) { Value v; v.t = T_NUM; v.v.n = d; return v; }
static inline Value vbool(int b) { Value v; v.t = T_BOOL; v.v.b = b != 0; return v; }
static inline Value vstr(Str *s) { Value v; v.t = T_STR; v.v.s = s; return v; }
static inline Value vtab(Table *h) { Value v; v.t = T_TABLE; v.v.h = h; return v; }
static inline Value vcf(CFn f) { Value v; v.t = T_CFUNC; v.v.f = f; return v; }

VM *vm_new(void);
void vm_free(VM *L);            /* releases the VM and every object it allocated */
Str *vm_str(const char *s, size_t len);
Str *vm_cstr(const char *s);
Table *vm_newtable(void);
Value table_get(Table *t, Value k);
Value table_gets(Table *t, const char *k);
void table_set(VM *L, Table *t, Value k, Value v);
void table_sets(VM *L, Table *t, const char *k, Value v);
int table_len(Table *t);
int table_next(Table *t, Value key, Value *ok, Value *ov);

void vm_error(VM *L, const char *fmt, ...);
/* optional: called when a global read finds nothing (after the case fallback for names spelled two ways); a non-nil result is used. The engine resolves
 * resource constants in another case there (ArtemisBow asks for IMAGE_TREASURE_1_1_sml, the manifest says TREASURE_1_1_SML). */
extern Value (*vm_global_miss)(VM *L, Str *name);
Proto *vm_load(VM *L, const uint8_t *data, size_t len);
Closure *vm_closure(Proto *p);
Proto *vm_newproto(void);
/* compile the Lua subset used by loadstring (see lcompile.c); NULL + message in err on failure */
Proto *vm_compile(VM *L, const char *src, size_t len, const char *chunkname, char *err, size_t errsz);
/* call value f with nargs args already placed at f+1..; results copied to f[0..]; returns count */
int vm_call(VM *L, Value *f, int nargs);
/* protected call; returns result count or -1 on error (message in L->errmsg) */
/* exact bytecode semantics for C fast paths: GETTABLE (obj[key] with __index and the case fallback), GETMEMBER (op 42: self's field, else the global);
 * vm_rawslot: the slot of a live (non-nil) string key in t's own hash part, or NULL. A store through it is what SETTABLE/SETMEMBER do for a live field
 * (store numbers and booleans only: other values need the collector's barrier). The pointer is valid until the next insertion into t. */
Value vm_gettable(VM *L, Value obj, Value key);
Value vm_getmember(VM *L, Value self, Value key);
void vm_setmember(VM *L, Value self, Value key, Value v);   /* SETMEMBER (op 41) */
Value *vm_rawslot(Table *t, Str *key);
int vm_pcall(VM *L, Value *f, int nargs);
void vm_register(VM *L, const char *name, CFn fn);
void vm_openlibs(VM *L);
int vm_ret(VM *L, Value v);   /* convenience: set single return value */
const char *vm_typename(VType t);
const char *vm_tostr(VM *L, Value v, char *buf, size_t bufsz);
int vm_loadfile_hook(VM *L, const char *path, Value *out_fn); /* provided by host (optional) */
extern const char *vm_script_root;
#define VM_MAXSEARCH 32
extern const char *vm_searchpath[VM_MAXSEARCH];   /* NULL-terminated prefixes for dofile/require/getclass */
extern const char *vm_write_root;                  /* base for io.open writes; NULL = vm_script_root */
/* File reads. Every read the scripts cause (dofile/require/getclass, io.open in a read mode with a relative path)
 * goes through vm_readfile(rel), rel relative to vm_script_root with '/' separators. If the host sets
 * vm_read_hook it is used instead of the file system (e.g. to read from main.pak); it returns a malloc'd buffer
 * (the VM frees it) or NULL if the file does not exist. The hook must not call back into the VM. */
extern unsigned char *(*vm_read_hook)(const char *rel, size_t *len);
unsigned char *vm_readfile(const char *rel, size_t *len);

/* garbage collector: full collection now; bytes currently allocated; pause/stepmul parameters (returns old value;
 * value <= 0 only reads). A collection starts automatically when allocation since the last one passes pause% of
 * the memory that survived it (default 200 = memory may double). Collections only happen at interpreter safepoints
 * or in vm_gc_collect, never inside a C function's own work. */
void vm_gc_collect(VM *L);
size_t vm_gc_bytes(void);
/* after each collection the next one is due at max(pause% of the live heap, live + headroom). Default headroom 0 (the PC tests keep their numbers); the battle sets 24 MB. */
extern size_t vm_gc_headroom;
void vm_gc_set_headroom(size_t bytes);
int vm_gc_setparam(int stepmul, int value);
/* collections: all (automatic + vm_gc_collect/collectgarbage); automatic: triggered by the growth threshold;
 * peak: highest heap size seen (bytes, as accounted by the VM); threshold: heap size of the next automatic one */
typedef struct {
    unsigned long collections, automatic;
    size_t live_after_last, freed_last, peak, threshold;
    double seconds, longest;            /* full (stop-the-world) collections: time spent, and the longest single one (needs vm_gc_clock) */
    unsigned long steps, incremental;   /* vm_gc_step calls; cycles completed by them */
    double step_seconds, step_longest;  /* time in vm_gc_step, and the longest single call */
    double atomic_longest; unsigned long atomic_units;   /* the one indivisible part of a cycle: longest, and the most work units it had to drain */
} VMGCStats;
/* Incremental collection (see "garbage collector" in lvm.c). vm_gc_step does one slice of work: until budget_s seconds have passed (needs vm_gc_clock;
 * without it a fixed amount of work) and starts a cycle if none is running; returns 1 when that call completed a cycle. vm_gc_state: 0 = no cycle running.
 * Call it where nothing from C is in flight (between frames). vm_gc_collect stays a full collection. */
int vm_gc_step(VM *L, double budget_s);
int vm_gc_state(void);
void vm_setmeta(Table *t, Table *mt);
void vm_set_userdata(Table *t);    /* type(t) reports "userdata": engine objects were C++ userdata in LuaPlus, so scripts' DeepCopy copies them by reference */    /* sets t's metatable (with the collector's write barrier: never assign t->meta directly) */
/* One record per completed collection. cause: 'A' automatic (hard threshold, at a safepoint), 'S' a script called collectgarbage(), 'H' the host called
 * vm_gc_collect, 'F' vm_gc_freeze, 'I' an incremental cycle finished in vm_gc_step. src/line: the Lua function running at that moment ("" = none).
 * The hook is called at the end of each collection and must not call into the VM; vm_gc_events copies the last ones (oldest first). */
#define VM_GC_EVENTS 16
typedef struct { unsigned long seq; char cause; size_t before, after; double seconds; unsigned long long insn; char src[48]; int line; } VMGCEvent;
extern void (*vm_gc_event_hook)(const VMGCEvent *e);
int vm_gc_events(VMGCEvent *out, int max);
/* optional: a host clock in seconds; when set, collections are timed (the VM itself has no clock dependency) */
extern double (*vm_gc_clock)(void);
/* slow natives (off by default): when vm_slow_native_s > 0 and vm_gc_clock is set, a native call that takes longer is reported to vm_slow_native_cb (diagnostics) */
extern double vm_slow_native_s;
extern void (*vm_slow_native_cb)(VM *L, CFn f, double seconds);
VMGCStats vm_gc_stats(void);
typedef struct { unsigned long tables, closures, strings; } VMObjCounts;   /* live now (since the last collection plus what was allocated after) */
VMObjCounts vm_obj_counts(void);
/* Heap census (debugging; call right after vm_gc_collect so only live objects are counted). Tables are grouped by class: the table their metatable's __index
 * points at (or the metatable itself; NULL = no metatable). out[] gets the max biggest groups by count, descending; the return value is the number filled.
 * Frozen prototypes and strings are not in the totals except `strings`/`string_bytes`, which count every interned string. */
typedef struct { const Table *cls; unsigned long n; size_t bytes; } VMClassCount;
typedef struct { unsigned long tables, closures, upvals, protos, strings, groups; size_t table_bytes, closure_bytes, proto_bytes, string_bytes; } VMCensus;
int vm_gc_census(VMCensus *tot, VMClassCount *out, int max);
/* Freeze the loaded code: one collection, then every prototype that is alive (code, constants, line info, and their strings) moves to a permanent list
 * that marking and sweeping skip. Prototypes are immutable and only point at strings and child prototypes, so nothing can hide from the collector.
 * Call after the scripts are loaded. Returns the bytes frozen. The next collection's threshold is computed from the heap without them. */
size_t vm_gc_freeze(VM *L);
size_t vm_gc_frozen_bytes(void);
int vm_gc_soft_due(size_t headroom);      /* 1 if the heap has grown by headroom bytes since the last collection (a host collects at a safe point then) */
void vm_gc_track(long bytes);
/* ---- profiler (off by default; needs vm_gc_clock for times). Self time per Lua function, attributed at call and return, natives included in their caller. ---- */
extern int vm_prof_on;
typedef struct { const char *src; int line; double self_s; unsigned long long insn; unsigned long calls; } VMProfRow;
int vm_prof_top(VMProfRow *out, int max);          /* the max functions with the most self time, descending; returns the count */
void vm_prof_reset(void);
/* counters for the case-insensitive name fallback and the natives (always on; plain increments) */
typedef struct { unsigned long icase_calls, icase_scan_nodes, icase_map_builds, icase_found, native_calls; double native_s; } VMStats;
VMStats vm_stats(void);
void vm_stats_reset(void);   /* internal: account for memory owned by a collectable object (lcompile.c) */

#endif
