/* vmbench.c - microbenchmarks of the script VM on hand-assembled bytecode (no game data needed): instructions per second, the cost of a native call,
 * a Lua call, global and field reads, and method lookups through __index chains (the class pattern of the game's scripts). `make bench`; tools/bench_ab.py compares two builds. */
#define _POSIX_C_SOURCE 200809L
#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts); return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9; }
#define INS(op, a, b, c) ((uint32_t)(op) | ((uint32_t)(c) << 6) | ((uint32_t)(b) << 15) | ((uint32_t)(a) << 24))
#define INSBX(op, a, bx) ((uint32_t)(op) | ((uint32_t)(bx) << 6) | ((uint32_t)(a) << 24))
#define INSSBX(op, a, sbx) INSBX(op, a, (sbx) + 131071)
#define K(i) (250 + (i))
enum { OP_MOVE = 0, OP_LOADK = 1, OP_GETGLOBAL = 5, OP_GETTABLE = 6, OP_SETTABLE = 9, OP_SELF = 11, OP_ADD = 12, OP_LEN = 20, OP_JMP = 22, OP_CALL = 27, OP_RETURN = 29, OP_FORLOOP = 30, OP_GETMEMBER = 42 };

static int nop(VM *L, Value *a, int n) { (void)L; (void)a; (void)n; return 0; }
static void setmeta(Table *t, Table *mt) {
#ifdef BENCH_OLD
    t->meta = mt;
#else
    vm_setmeta(t, mt);
#endif
}
/* for i = 1, N do <body> end; constants: k[0] = 0, k[1] = N, k[2] = 1, then ks[]. Registers 0..3 are the loop's, the body uses 4.. */
static Value loop_fn(VM *L, double n, const uint32_t *body, int nbody, const char **ks, int nks) {
    Proto *p = vm_newproto();
    p->src = vm_cstr("=bench"); p->maxstack = 12;
    p->nk = 3 + nks; p->k = (Value *)calloc((size_t)p->nk, sizeof(Value));
    p->k[0] = vnum(0); p->k[1] = vnum(n); p->k[2] = vnum(1);
    for (int i = 0; i < nks; i++) p->k[3 + i] = vstr(vm_cstr(ks[i]));
    p->ncode = nbody + 6; p->code = (uint32_t *)malloc((size_t)p->ncode * 4);
    p->nline = 0; p->line = NULL; p->p = (Proto **)calloc(1, sizeof(Proto *));
    int o = 0;
    p->code[o++] = INSBX(OP_LOADK, 0, 0); p->code[o++] = INSBX(OP_LOADK, 1, 1); p->code[o++] = INSBX(OP_LOADK, 2, 2);
    p->code[o++] = INSSBX(OP_JMP, 0, nbody);
    for (int i = 0; i < nbody; i++) p->code[o++] = body[i];
    p->code[o++] = INSSBX(OP_FORLOOP, 0, -(nbody + 1));
    p->code[o++] = INS(OP_RETURN, 0, 1, 0);
    Value f; f.t = T_LFUNC; f.v.c = vm_closure(p);
    (void)L; return f;
}
static double g_base;     /* ns per iteration of the empty loop */
static void run(VM *L, const char *name, const uint32_t *body, int nbody, const char **ks, int nks, const char *note) {
    const double n = 1e6; double best = 1e9; unsigned long long insn = 0;
    Value f = loop_fn(L, n, body, nbody, ks, nks);
    table_sets(L, L->registry, "bench_fn", f);
    for (int rep = 0; rep < 40; rep++) {
        Value *s = L->top; s[0] = f; L->top = s + 1;
        unsigned long long i0 = L->insn_count; double t0 = now_s();
        if (vm_pcall(L, s, 0) < 0) { printf("%-34s ERROR %s\n", name, L->errmsg); L->top = s; return; }
        double dt = now_s() - t0; insn = L->insn_count - i0; L->top = s;
        if (dt < best) best = dt;
    }
    double ns = best * 1e9 / n;
    if (nbody == 0) g_base = ns;
    printf("%-34s %7.1f ns/iteration  %6.1f ns over the empty loop  %6.1f M insn/s  %s\n", name, ns, ns - g_base, (double)insn / best / 1e6, note);
}

int main(void) {
    VM *L = vm_new(); vm_openlibs(L);
    vm_register(L, "nop", nop);
    /* the scripts' class pattern: obj -> metatable {__index = Class} -> Class -> metatable {__index = Base} -> Base */
    Table *base = vm_newtable(), *basemt = vm_newtable(), *cls = vm_newtable(), *clsmt = vm_newtable(), *obj = vm_newtable(), *arr = vm_newtable();
    table_sets(L, L->globals, "Base", vtab(base)); table_sets(L, L->globals, "Class", vtab(cls)); table_sets(L, L->globals, "obj", vtab(obj)); table_sets(L, L->globals, "arr", vtab(arr));
    table_sets(L, basemt, "__index", vtab(base)); table_sets(L, clsmt, "__index", vtab(cls));
    setmeta(cls, basemt); setmeta(obj, clsmt);
    table_sets(L, cls, "UpdateTile", vcf(nop)); table_sets(L, base, "UpdateBase", vcf(nop));
    table_sets(L, obj, "mCounter", vnum(1));
    for (int i = 0; i < 16; i++) table_set(L, arr, vnum(i), vnum(i));
    { static const uint32_t ret[1] = {INS(OP_RETURN, 0, 1, 0)}; Proto *p = vm_newproto(); p->src = vm_cstr("=lf"); p->maxstack = 2; p->k = (Value *)calloc(1, sizeof(Value)); p->p = (Proto **)calloc(1, sizeof(Proto *));
      p->ncode = 1; p->code = (uint32_t *)malloc(4); p->code[0] = ret[0]; Value f; f.t = T_LFUNC; f.v.c = vm_closure(p); table_sets(L, L->globals, "lf", f); }
    static const char *ks[] = {"nop", "obj", "UpdateTile", "UpdateBase", "mCounter", "lf", "arr", "mMissing"};   /* k[3..] */
    enum { KNOP = 3, KOBJ, KTILE, KBASE, KCNT, KLF, KARR, KMISS };
    printf("vmbench: 1,000,000 iterations each, best of 40 (PC, CPU time)\n");
    run(L, "empty loop (FORLOOP)", NULL, 0, ks, 8, "");
    { uint32_t b[] = {INS(OP_MOVE, 4, 3, 0), INS(OP_ADD, 5, 4, K(2)), INS(OP_ADD, 5, 5, 4)}; run(L, "MOVE + 2 ADD", b, 3, ks, 8, "plain dispatch"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KNOP)}; run(L, "global read", b, 1, ks, 8, "GETGLOBAL nop"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KNOP), INS(OP_CALL, 4, 1, 1)}; run(L, "native call", b, 2, ks, 8, "nop(): global read + CALL of an empty C function"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KLF), INS(OP_CALL, 4, 1, 1)}; run(L, "Lua call", b, 2, ks, 8, "lf(): global read + CALL + RETURN"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ)}; run(L, "global read (obj)", b, 1, ks, 8, "baseline for the rows below"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_GETTABLE, 5, 4, K(KCNT))}; run(L, "field read, own field", b, 2, ks, 8, "obj.mCounter"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_SETTABLE, 4, K(KCNT), 3)}; run(L, "field write, own field", b, 2, ks, 8, "obj.mCounter = i"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_GETTABLE, 5, 4, K(KTILE))}; run(L, "method lookup, 1 __index", b, 2, ks, 8, "obj.UpdateTile (in the class)"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_GETTABLE, 5, 4, K(KBASE))}; run(L, "method lookup, 2 __index", b, 2, ks, 8, "obj.UpdateBase (in the base class)"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_GETTABLE, 5, 4, K(KMISS))}; run(L, "missing field, 2 __index", b, 2, ks, 8, "obj.mMissing (nil after the whole chain)"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KOBJ), INS(OP_SELF, 5, 4, K(KTILE)), INS(OP_CALL, 5, 2, 1)}; run(L, "method call, native", b, 3, ks, 8, "obj:UpdateTile()"); }
    { uint32_t b[] = {INSBX(OP_GETGLOBAL, 4, KARR), INS(OP_LEN, 5, 4, 0)}; run(L, "#t", b, 2, ks, 8, "length of a 16-element array"); }
    vm_free(L);
    return 0;
}
