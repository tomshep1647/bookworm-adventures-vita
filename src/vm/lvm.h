/* lvm.h - minimal interpreter for the PopCap/LuaPlus-style Lua 5.0 bytecode found in main.pak.
 * Portable C99, no dependencies. Intended to run on PC (SDL2) and PS Vita (VitaSDK).
 * NOTE: no garbage collector yet (objects are never freed). */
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

struct Str { Str *next; uint32_t hash; int len; char s[1]; };

typedef struct { Value k, v; } Node;
struct Table { Value *arr; int asize; Node *node; int cap, used; Table *meta; };   /* arr: keys 0..asize-1 */

struct Proto {
    Str *src; int linedefined, nups, np, is_vararg, maxstack;
    int nk; Value *k;
    int nproto; Proto **p;
    int ncode; uint32_t *code;
    int nline; int *line;
};

struct UpVal { Value *v; Value closed; UpVal *next; };
struct Closure { Proto *p; UpVal **up; int nup; };

#define STACKSZ 262144
#define RBUF 1024
#define MAXFR 400

typedef struct { Proto *p; const uint32_t *pc; Value *limit; } Frame;

struct VM {
    Value *stack, *top;
    Table *globals;
    Table *registry;          /* objects referenced from C (e.g. the file metatable) */
    UpVal *openup;
    jmp_buf *errjmp;
    char errmsg[1024];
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
Proto *vm_load(VM *L, const uint8_t *data, size_t len);
Closure *vm_closure(Proto *p);
Proto *vm_newproto(void);
/* compile the Lua subset used by loadstring (see lcompile.c); NULL + message in err on failure */
Proto *vm_compile(VM *L, const char *src, size_t len, const char *chunkname, char *err, size_t errsz);
/* call value f with nargs args already placed at f+1..; results copied to f[0..]; returns count */
int vm_call(VM *L, Value *f, int nargs);
/* protected call; returns result count or -1 on error (message in L->errmsg) */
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

/* garbage collector */
void vm_gc_collect(VM *L);
size_t vm_gc_bytes(void);
int vm_gc_setparam(int stepmul, int value);

#endif
