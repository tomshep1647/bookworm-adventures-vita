/* lvm.c - see lvm.h */
#define _DEFAULT_SOURCE 1
#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#if !defined(__vita__) && !defined(_WIN32)
#include <dirent.h>
#include <strings.h>
#define LVM_CI_PATHS 1
#endif

const char *vm_script_root = ".";

/* ---------------------------------------------------------------- strings */
#define STRTAB 65536
static Str *strtab[STRTAB];

static uint32_t hash_bytes(const char *s, size_t n) {
    uint32_t h = 2166136261u ^ (uint32_t)n;
    for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return h;
}
Str *vm_str(const char *s, size_t len) {
    uint32_t h = hash_bytes(s, len);
    for (Str *p = strtab[h & (STRTAB - 1)]; p; p = p->next)
        if (p->hash == h && (size_t)p->len == len && memcmp(p->s, s, len) == 0) return p;
    Str *n = (Str *)malloc(sizeof(Str) + len);
    n->hash = h; n->len = (int)len; memcpy(n->s, s, len); n->s[len] = 0;
    n->next = strtab[h & (STRTAB - 1)]; strtab[h & (STRTAB - 1)] = n;
    return n;
}
Str *vm_cstr(const char *s) { return vm_str(s, strlen(s)); }

/* ----------------------------------------------------------------- tables */
Table *vm_newtable(void) { return (Table *)calloc(1, sizeof(Table)); }

static uint32_t hashval(Value k) {
    switch (k.t) {
    case T_NUM: { uint64_t b; double d = k.v.n; if (d == 0) d = 0; memcpy(&b, &d, 8); return (uint32_t)((b ^ (b >> 32)) * 2654435761u); }
    case T_STR: return k.v.s->hash;
    case T_BOOL: return (uint32_t)k.v.b + 1;
    default: return (uint32_t)(((uintptr_t)k.v.u) >> 4) * 2654435761u;
    }
}
static int keyeq(Value a, Value b) {
    if (a.t != b.t) return 0;
    switch (a.t) {
    case T_NUM: return a.v.n == b.v.n;
    case T_BOOL: return a.v.b == b.v.b;
    case T_NIL: return 1;
    default: return a.v.u == b.v.u;
    }
}
static Node *tfind(Table *t, Value k) {
    if (!t->cap) return NULL;
    uint32_t m = (uint32_t)t->cap - 1, i = hashval(k) & m;
    for (;;) {
        Node *n = &t->node[i];
        if (n->k.t == T_NIL) return NULL;
        if (keyeq(n->k, k)) return n;
        i = (i + 1) & m;
    }
}
Value table_get(Table *t, Value k) { Node *n = tfind(t, k); return n ? n->v : NILV; }
Value table_gets(Table *t, const char *k) { return table_get(t, vstr(vm_cstr(k))); }

static void trehash(Table *t) {
    int live = 0;
    for (int i = 0; i < t->cap; i++) if (t->node[i].k.t != T_NIL && t->node[i].v.t != T_NIL) live++;
    int nc = 4; while (nc < live * 2 + 2) nc <<= 1;
    Node *old = t->node; int oc = t->cap;
    t->node = (Node *)calloc((size_t)nc, sizeof(Node)); t->cap = nc; t->used = 0;
    for (int i = 0; i < oc; i++) {
        if (old[i].k.t != T_NIL && old[i].v.t != T_NIL) {
            uint32_t m = (uint32_t)nc - 1, j = hashval(old[i].k) & m;
            while (t->node[j].k.t != T_NIL) j = (j + 1) & m;
            t->node[j] = old[i]; t->used++;
        }
    }
    free(old);
}
void table_set(VM *L, Table *t, Value k, Value v) {
    if (k.t == T_NIL) vm_error(L, "table index is nil");
    if (k.t == T_NUM && k.v.n != k.v.n) vm_error(L, "table index is NaN");
    Node *n = tfind(t, k);
    if (n) { n->v = v; return; }
    if (v.t == T_NIL) return;
    if ((t->used + 1) * 4 > t->cap * 3) trehash(t);
    uint32_t m = (uint32_t)t->cap - 1, i = hashval(k) & m;
    while (t->node[i].k.t != T_NIL) i = (i + 1) & m;
    t->node[i].k = k; t->node[i].v = v; t->used++;
}
void table_sets(VM *L, Table *t, const char *k, Value v) { table_set(L, t, vstr(vm_cstr(k)), v); }
int table_len(Table *t) {
    Value nf = table_gets(t, "n");
    if (nf.t == T_NUM) return (int)nf.v.n;
    int n = 0; while (table_get(t, vnum(n + 1)).t != T_NIL) n++;
    return n;
}
int table_next(Table *t, Value key, Value *ok, Value *ov) {
    int i = 0;
    if (key.t != T_NIL) { Node *n = tfind(t, key); if (!n) return -1; i = (int)(n - t->node) + 1; }
    for (; i < t->cap; i++)
        if (t->node[i].k.t != T_NIL && t->node[i].v.t != T_NIL) { *ok = t->node[i].k; *ov = t->node[i].v; return 1; }
    return 0;
}

/* ------------------------------------------------------------------ misc */
const char *vm_typename(VType t) {
    static const char *n[] = {"nil", "boolean", "number", "string", "table", "function", "function", "userdata", "nil"};
    return n[t];
}
const char *vm_tostr(VM *L, Value v, char *buf, size_t sz) {
    (void)L;
    switch (v.t) {
    case T_NIL: return "nil";
    case T_BOOL: return v.v.b ? "true" : "false";
    case T_NUM: snprintf(buf, sz, "%.14g", v.v.n); return buf;
    case T_STR: return v.v.s->s;
    default: snprintf(buf, sz, "%s: %p", vm_typename(v.t), v.v.u); return buf;
    }
}
static int tonum(Value v, double *out) {
    if (v.t == T_NUM) { *out = v.v.n; return 1; }
    if (v.t == T_STR) { char *e; double d = strtod(v.v.s->s, &e); if (e != v.v.s->s && *e == 0) { *out = d; return 1; } }
    return 0;
}

void vm_error(VM *L, const char *fmt, ...) {
    char msg[800]; va_list ap; va_start(ap, fmt); vsnprintf(msg, sizeof msg, fmt, ap); va_end(ap);
    if (L->depth > 0) {
        Frame *f = &L->fr[L->depth - 1];
        int idx = (int)(f->pc - f->p->code) - 1; if (idx < 0) idx = 0;
        int line = (f->p->line && idx < f->p->nline) ? f->p->line[idx] : 0;
        const char *src = f->p->src ? f->p->src->s : "?"; if (*src == '@') src++;
        snprintf(L->errmsg, sizeof L->errmsg, "%s:%d: %s", src, line, msg);
    } else snprintf(L->errmsg, sizeof L->errmsg, "%s", msg);
    if (L->errjmp) longjmp(*L->errjmp, 1);
    fprintf(stderr, "unprotected error: %s\n", L->errmsg); abort();
}

/* ---------------------------------------------------------------- loader */
typedef struct { const uint8_t *d; size_t n, p; VM *L; } Rd;
static void need(Rd *r, size_t k) { if (r->p + k > r->n) vm_error(r->L, "bad bytecode (truncated)"); }
static int rb(Rd *r) { need(r, 1); return r->d[r->p++]; }
static int32_t ri(Rd *r) { need(r, 4); int32_t v; memcpy(&v, r->d + r->p, 4); r->p += 4; return v; }
static uint32_t ru(Rd *r) { return (uint32_t)ri(r); }
static double rn(Rd *r) { need(r, 8); double v; memcpy(&v, r->d + r->p, 8); r->p += 8; return v; }
static Str *rs(Rd *r) {
    uint32_t n = ru(r); if (n == 0) return NULL; need(r, n);
    Str *s = vm_str((const char *)r->d + r->p, n - 1); r->p += n; return s;
}
static Proto *rfunc(Rd *r, Str *parent) {
    Proto *p = (Proto *)calloc(1, sizeof(Proto));
    p->src = rs(r); if (!p->src) p->src = parent; ri(r); ri(r);
    p->nups = rb(r); p->np = rb(r); p->is_vararg = rb(r); p->maxstack = rb(r);
    int n = ri(r); p->nline = n; p->line = (int *)malloc((size_t)(n + 1) * sizeof(int));
    for (int i = 0; i < n; i++) p->line[i] = ri(r);
    n = ri(r); for (int i = 0; i < n; i++) { rs(r); ri(r); ri(r); }   /* locvars (debug only) */
    n = ri(r); for (int i = 0; i < n; i++) rs(r);                     /* upvalue names */
    n = ri(r); p->nk = n; p->k = (Value *)calloc((size_t)n + 1, sizeof(Value));
    for (int i = 0; i < n; i++) {
        int t = rb(r);
        switch (t) {
        case 0: p->k[i] = NILV; break;
        case 1: p->k[i] = vbool(rb(r)); break;
        case 3: p->k[i] = vnum(rn(r)); break;
        case 4: p->k[i] = vnum((double)ri(r)); break;
        case 5: { Str *s = rs(r); p->k[i] = vstr(s ? s : vm_cstr("")); break; }
        default: vm_error(r->L, "bad constant tag %d", t);
        }
    }
    n = ri(r); p->nproto = n; p->p = (Proto **)calloc((size_t)n + 1, sizeof(Proto *));
    for (int i = 0; i < n; i++) p->p[i] = rfunc(r, p->src);
    n = ri(r); p->ncode = n; p->code = (uint32_t *)malloc((size_t)(n + 1) * 4);
    for (int i = 0; i < n; i++) p->code[i] = ru(r);
    return p;
}
Proto *vm_load(VM *L, const uint8_t *data, size_t len) {
    Rd r = {data, len, 0, L};
    static const uint8_t hdr[15] = {0x1b, 'L', 'u', 'a', 0x56, 1, 1, 4, 4, 4, 6, 8, 9, 9, 8};
    if (len < 23 || memcmp(data, hdr, 15) != 0) vm_error(L, "not a PopCap Lua bytecode file");
    r.p = 23;
    return rfunc(&r, NULL);
}
Closure *vm_closure(Proto *p) {
    Closure *c = (Closure *)calloc(1, sizeof(Closure));
    c->p = p; c->nup = p->nups; c->up = (UpVal **)calloc((size_t)p->nups + 1, sizeof(UpVal *));
    return c;
}

/* ------------------------------------------------------------- upvalues */
static UpVal *findupval(VM *L, Value *level) {
    UpVal **pp = &L->openup, *p;
    while ((p = *pp) != NULL && p->v >= level) { if (p->v == level) return p; pp = &p->next; }
    UpVal *uv = (UpVal *)calloc(1, sizeof(UpVal));
    uv->v = level; uv->next = *pp; *pp = uv;
    return uv;
}
static void closeupvals(VM *L, Value *level) {
    UpVal *uv;
    while ((uv = L->openup) != NULL && uv->v >= level) { uv->closed = *uv->v; uv->v = &uv->closed; L->openup = uv->next; }
}

/* ------------------------------------------------------------ metatables */
static Value gettm(Table *mt, const char *name) { return mt ? table_gets(mt, name) : NILV; }
/* safe scratch area above both L->top and the running frame's registers */
static Value *scratch(VM *L) {
    Value *lim = L->depth ? L->fr[L->depth - 1].limit : L->stack;
    return L->top > lim ? L->top : lim;
}

static Value vm_index(VM *L, Value obj, Value key) {
    for (int loop = 0; loop < 100; loop++) {
        Value h;
        if (obj.t == T_TABLE) {
            Value v = table_get(obj.v.h, key);
            if (v.t != T_NIL) return v;
            h = gettm(obj.v.h->meta, "__index");
            if (h.t == T_NIL) return NILV;
        } else if (obj.t == T_STR) {
            Value st = table_gets(L->globals, "string");
            if (st.t != T_TABLE) return NILV;
            return table_get(st.v.h, key);
        } else {
            char kb[64]; const char *ks = key.t == T_STR ? key.v.s->s : vm_tostr(L, key, kb, sizeof kb);
            vm_error(L, "attempt to index a %s value (key '%s')", vm_typename(obj.t), ks);
            return NILV;
        }
        if (h.t == T_LFUNC || h.t == T_CFUNC) {
            Value *old = L->top, *f = scratch(L); f[0] = h; f[1] = obj; f[2] = key; L->top = f + 3;
            int n = vm_call(L, f, 2); L->top = old; return n > 0 ? f[0] : NILV;
        }
        obj = h;
    }
    vm_error(L, "loop in gettable");
    return NILV;
}
static void vm_setindex(VM *L, Value obj, Value key, Value val) {
    for (int loop = 0; loop < 100; loop++) {
        Value h;
        if (obj.t == T_TABLE) {
            Table *t = obj.v.h;
            if (t->meta == NULL || table_get(t, key).t != T_NIL) { table_set(L, t, key, val); return; }
            h = gettm(t->meta, "__newindex");
            if (h.t == T_NIL) { table_set(L, t, key, val); return; }
        } else {
            char kb[64]; const char *ks = key.t == T_STR ? key.v.s->s : vm_tostr(L, key, kb, sizeof kb);
            vm_error(L, "attempt to index a %s value (key '%s')", vm_typename(obj.t), ks);
            return;
        }
        if (h.t == T_LFUNC || h.t == T_CFUNC) {
            Value *old = L->top, *f = scratch(L); f[0] = h; f[1] = obj; f[2] = key; f[3] = val; L->top = f + 4;
            vm_call(L, f, 3); L->top = old; return;
        }
        obj = h;
    }
}

static int rawequal(Value a, Value b) { return keyeq(a, b); }
static int isfalse(Value v) { return v.t == T_NIL || (v.t == T_BOOL && !v.v.b); }

/* ------------------------------------------------------------------ call */
static int luaV_exec(VM *L, Closure *cl, Value *base, int nargs);

int vm_call(VM *L, Value *f, int nargs) {
    if (f->t == T_TABLE) {
        Value h = gettm(f->v.h->meta, "__call");
        if (h.t == T_NIL) vm_error(L, "attempt to call a table value");
        memmove(f + 2, f + 1, (size_t)nargs * sizeof(Value)); f[1] = f[0]; f[0] = h; nargs++;
    }
    if (f->t == T_LFUNC) return luaV_exec(L, f->v.c, f + 1, nargs);
    if (f->t == T_CFUNC) {
        L->top = f + 1 + nargs;
        int n = f->v.f(L, f + 1, nargs);
        for (int i = 0; i < n; i++) f[i] = L->rbuf[i];
        return n;
    }
    vm_error(L, "attempt to call a %s value", vm_typename(f->t));
    return 0;
}
int vm_pcall(VM *L, Value *f, int nargs) {
    jmp_buf jb, *old = L->errjmp; int olddepth = L->depth; Value *oldtop = L->top;
    L->errjmp = &jb;
    if (setjmp(jb) == 0) { int n = vm_call(L, f, nargs); L->errjmp = old; return n; }
    L->errjmp = old; L->depth = olddepth; closeupvals(L, f); L->top = oldtop;
    return -1;
}
int vm_ret(VM *L, Value v) { L->rbuf[0] = v; return 1; }

/* ----------------------------------------------------------- interpreter */
#define GA(i) (((i) >> 24) & 0xff)
#define GB(i) (((i) >> 15) & 0x1ff)
#define GC(i) (((i) >> 6) & 0x1ff)
#define GBX(i) (((i) >> 6) & 0x3ffff)
#define GSBX(i) ((int)GBX(i) - 131071)
#define RKB(i) (GB(i) >= 250 ? k + (GB(i) - 250) : base + GB(i))
#define RKC(i) (GC(i) >= 250 ? k + (GC(i) - 250) : base + GC(i))

static int arith_num(VM *L, Value *v, double *d) {
    if (tonum(*v, d)) return 1;
    vm_error(L, "attempt to perform arithmetic on a %s value", vm_typename(v->t));
    return 0;
}
static int lessthan(VM *L, Value *a, Value *b, int orequal) {
    if (a->t == T_NUM && b->t == T_NUM) return orequal ? a->v.n <= b->v.n : a->v.n < b->v.n;
    if (a->t == T_STR && b->t == T_STR) { int c = strcmp(a->v.s->s, b->v.s->s); return orequal ? c <= 0 : c < 0; }
    vm_error(L, "attempt to compare %s with %s", vm_typename(a->t), vm_typename(b->t));
    return 0;
}

static int luaV_exec(VM *L, Closure *cl, Value *base, int nargs) {
    Proto *p = cl->p;
    Value *k = p->k;
    const uint32_t *pc = p->code;
    int i;
    if (L->depth >= MAXFR - 1) vm_error(L, "stack overflow (call depth)");
    if (base + p->maxstack + 64 >= L->stack + STACKSZ) vm_error(L, "stack overflow");
    L->fr[L->depth].p = p; L->fr[L->depth].pc = pc; L->fr[L->depth].limit = base + p->maxstack; L->depth++;
    if (p->is_vararg) {
        Table *arg = vm_newtable();
        int extra = nargs > p->np ? nargs - p->np : 0;
        for (i = 0; i < extra; i++) table_set(L, arg, vnum(i + 1), base[p->np + i]);
        table_sets(L, arg, "n", vnum(extra));
        for (i = nargs; i < p->np; i++) base[i] = NILV;
        base[p->np] = vtab(arg);
    } else for (i = nargs; i < p->np; i++) base[i] = NILV;

    for (;;) {
        uint32_t ins = *pc++;
        L->fr[L->depth - 1].pc = pc;
        L->insn_count++;
        Value *ra = base + GA(ins);
        switch (ins & 63) {
        case 0: *ra = base[GB(ins)]; break;                                  /* MOVE */
        case 1: *ra = k[GBX(ins)]; break;                                    /* LOADK */
        case 2: *ra = vbool(GB(ins)); if (GC(ins)) pc++; break;              /* LOADBOOL */
        case 3: { int b = GB(ins); for (Value *q = ra; q <= base + b; q++) *q = NILV; break; } /* LOADNIL */
        case 4: *ra = *cl->up[GB(ins)]->v; break;                            /* GETUPVAL */
        case 5: case 37: *ra = vm_index(L, vtab(L->globals), k[GBX(ins)]); break;    /* GETGLOBAL */
        case 6: { Value key = *RKC(ins); *ra = vm_index(L, base[GB(ins)], key); break; } /* GETTABLE */
        case 36: { Value key = *RKC(ins); *ra = vm_index(L, base[GB(ins)], key); break; } /* GETTABLE_K */
        case 7: case 39: vm_setindex(L, vtab(L->globals), k[GBX(ins)], *ra); break;  /* SETGLOBAL */
        case 8: *cl->up[GB(ins)]->v = *ra; break;                            /* SETUPVAL */
        case 9: case 38: case 40: { Value key = *RKB(ins), val = *RKC(ins); vm_setindex(L, *ra, key, val); break; } /* SETTABLE */
        case 10: *ra = vtab(vm_newtable()); break;                           /* NEWTABLE */
        case 11: { Value obj = base[GB(ins)]; Value key = *RKC(ins); ra[1] = obj; *ra = vm_index(L, obj, key); break; } /* SELF */
        case 12: case 13: case 14: case 15: case 17: {                       /* ADD SUB MUL DIV MOD */
            double x, y; arith_num(L, RKB(ins), &x); arith_num(L, RKC(ins), &y);
            double r;
            switch (ins & 63) {
            case 12: r = x + y; break; case 13: r = x - y; break; case 14: r = x * y; break;
            case 15: r = x / y; break; default: r = x - floor(x / y) * y; break;
            }
            *ra = vnum(r); break;
        }
        case 16: { double x, y; arith_num(L, RKB(ins), &x); arith_num(L, RKC(ins), &y); *ra = vnum(pow(x, y)); break; } /* POW */
        case 18: { double x; arith_num(L, &base[GB(ins)], &x); *ra = vnum(-x); break; }  /* UNM */
        case 19: *ra = vbool(isfalse(base[GB(ins)])); break;                  /* NOT */
        case 20: {                                                            /* LEN */
            Value v = base[GB(ins)];
            if (v.t == T_STR) *ra = vnum(v.v.s->len);
            else if (v.t == T_TABLE) *ra = vnum(table_len(v.v.h));
            else vm_error(L, "attempt to get length of a %s value", vm_typename(v.t));
            break;
        }
        case 21: {                                                            /* CONCAT */
            int b = GB(ins), c = GC(ins); size_t total = 0; char nb[32];
            for (i = b; i <= c; i++) {
                Value *v = &base[i];
                if (v->t == T_STR) total += (size_t)v->v.s->len;
                else if (v->t == T_NUM) { snprintf(nb, sizeof nb, "%.14g", v->v.n); total += strlen(nb); }
                else vm_error(L, "attempt to concatenate a %s value", vm_typename(v->t));
            }
            char *buf = (char *)malloc(total + 1); size_t o = 0;
            for (i = b; i <= c; i++) {
                Value *v = &base[i];
                if (v->t == T_STR) { memcpy(buf + o, v->v.s->s, (size_t)v->v.s->len); o += (size_t)v->v.s->len; }
                else { snprintf(nb, sizeof nb, "%.14g", v->v.n); size_t l = strlen(nb); memcpy(buf + o, nb, l); o += l; }
            }
            *ra = vstr(vm_str(buf, total)); free(buf); break;
        }
        case 22: pc += GSBX(ins); break;                                      /* JMP */
        case 23: case 24: case 25: {                                          /* EQ LT LE */
            Value *x = RKB(ins), *y = RKC(ins); int res;
            if ((ins & 63) == 23) res = rawequal(*x, *y);
            else res = lessthan(L, x, y, (ins & 63) == 25);
            if (res != (int)GA(ins)) pc++; else pc += GSBX(*pc) + 1;
            break;
        }
        case 26: {                                                            /* TEST */
            Value *rbv = &base[GB(ins)];
            if (isfalse(*rbv) == (int)GC(ins)) pc++; else { *ra = *rbv; pc += GSBX(*pc) + 1; }
            break;
        }
        case 27: case 28: case 44: case 45: {                                 /* CALL TAILCALL CALL_S TAILCALL_S */
            int b = GB(ins), c = GC(ins), n;
            int op = (int)(ins & 63);
            if (b != 0) { n = b - 1; L->top = ra + b; } else n = (int)(L->top - (ra + 1));
            if ((op == 44 || op == 45) && ra[1].t == T_NOSELF) { memmove(ra + 1, ra + 2, (size_t)(n - 1) * sizeof(Value)); n--; L->top--; }
            int nres = vm_call(L, ra, n);
            if (op == 28 || op == 45) {                                       /* tail call: return all results */
                closeupvals(L, base);
                for (i = 0; i < nres; i++) base[-1 + i] = ra[i];
                L->depth--; return nres;
            }
            if (c == 0) L->top = ra + nres; else for (i = nres; i < c - 1; i++) ra[i] = NILV;
            break;
        }
        case 29: {                                                            /* RETURN */
            int b = GB(ins), n = b ? b - 1 : (int)(L->top - ra);
            closeupvals(L, base);
            for (i = 0; i < n; i++) base[-1 + i] = ra[i];
            L->depth--; return n;
        }
        case 30: {                                                            /* FORLOOP */
            double idx = ra[0].v.n + ra[2].v.n, lim = ra[1].v.n, step = ra[2].v.n;
            if (ra[0].t != T_NUM || ra[1].t != T_NUM || ra[2].t != T_NUM) vm_error(L, "'for' initial value/limit/step must be a number");
            ra[0].v.n = idx;
            if (step > 0 ? idx <= lim : idx >= lim) { pc += GSBX(ins); ra[3] = vnum(idx); }
            break;
        }
        case 32:                                                              /* TFORPREP */
            if (ra->t == T_TABLE) { ra[1] = *ra; *ra = table_gets(L->globals, "next"); }
            pc += GSBX(ins); break;
        case 31: {                                                            /* TFORLOOP */
            Value *cb = ra + 3;
            cb[2] = ra[2]; cb[1] = ra[1]; cb[0] = ra[0];
            L->top = cb + 3;
            int nres = vm_call(L, cb, 2);
            for (i = nres; i < (int)GC(ins); i++) cb[i] = NILV;
            if (cb->t == T_NIL) pc++; else { cb[-1] = cb[0]; pc += GSBX(*pc) + 1; }
            break;
        }
        case 33: case 34: {                                                   /* SETLIST SETLISTO */
            int bx = (int)GBX(ins), n;
            if ((ins & 63) == 33) n = bx % 32 + 1; else n = (int)(L->top - ra) - 1;
            int off = bx - bx % 32;
            for (i = 1; i <= n; i++) table_set(L, ra->v.h, vnum(off + i), ra[i]);
            break;
        }
        case 35: closeupvals(L, ra); break;                                   /* CLOSE */
        case 48: {                                                            /* CLOSURE */
            Proto *np = p->p[GBX(ins)];
            Closure *nc = vm_closure(np);
            for (i = 0; i < np->nups; i++, pc++) {
                uint32_t d = *pc;
                if ((d & 63) == 0) nc->up[i] = findupval(L, base + GB(d));
                else nc->up[i] = cl->up[GB(d)];
            }
            ra->t = T_LFUNC; ra->v.c = nc; break;
        }
        /* --- LuaPlus extensions: member access relative to `self` (R0) --- */
        case 41: vm_setindex(L, base[0], k[GBX(ins)], *ra); break;           /* SETMEMBER */
        case 42: {                                                            /* GETMEMBER (self field, else global) */
            Value key = k[GBX(ins)];
            Value v = vm_index(L, base[0], key);
            if (v.t == T_NIL) v = vm_index(L, vtab(L->globals), key);
            *ra = v; break;
        }
        case 43: {                                                            /* SELF_R0 */
            Value key = *RKC(ins);
            Value v = vm_index(L, base[0], key);
            if (v.t != T_NIL) { ra[1] = base[0]; }
            else { v = vm_index(L, vtab(L->globals), key); ra[1].t = T_NOSELF; }
            *ra = v; break;
        }
        case 46: { double x; arith_num(L, &base[GB(ins)], &x); *ra = vnum(x < 0 ? ceil(x) : floor(x)); break; } /* INTCAST */
        default:
            vm_error(L, "unsupported opcode %d", (int)(ins & 63));
        }
    }
}

/* ------------------------------------------------------------- base lib */
void vm_register(VM *L, const char *name, CFn fn) { table_sets(L, L->globals, name, vcf(fn)); }
static void reg(VM *L, Table *t, const char *name, CFn fn) { table_sets(L, t, name, vcf(fn)); }

static int b_print(VM *L, Value *a, int n) {
    char b[64];
    for (int i = 0; i < n; i++) { if (i) putchar('\t'); fputs(vm_tostr(L, a[i], b, sizeof b), stdout); }
    putchar('\n'); return 0;
}
static int b_type(VM *L, Value *a, int n) { if (!n) vm_error(L, "bad argument to type"); return vm_ret(L, vstr(vm_cstr(a[0].t == T_NOSELF ? "nil" : vm_typename(a[0].t)))); }
static int b_tostring(VM *L, Value *a, int n) { char b[64]; if (!n) vm_error(L, "bad argument to tostring"); return vm_ret(L, vstr(vm_cstr(vm_tostr(L, a[0], b, sizeof b)))); }
static int b_tonumber(VM *L, Value *a, int n) {
    double d;
    if (n >= 2 && a[1].t == T_NUM && a[0].t == T_STR) { char *e; long v = strtol(a[0].v.s->s, &e, (int)a[1].v.n); return vm_ret(L, (e != a[0].v.s->s && !*e) ? vnum((double)v) : NILV); }
    if (n >= 1 && tonum(a[0], &d)) return vm_ret(L, vnum(d));
    return vm_ret(L, NILV);
}
static int b_next(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'next' (table expected)");
    Value k, v; int r = table_next(a[0].v.h, n > 1 ? a[1] : NILV, &k, &v);
    if (r < 0) vm_error(L, "invalid key to 'next'");
    if (r == 0) return vm_ret(L, NILV);
    L->rbuf[0] = k; L->rbuf[1] = v; return 2;
}
static int b_pairs(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'pairs' (table expected)");
    L->rbuf[0] = table_gets(L->globals, "next"); L->rbuf[1] = a[0]; L->rbuf[2] = NILV; return 3;
}
static int ipairs_aux(VM *L, Value *a, int n) {
    (void)n; double i = a[1].v.n + 1; Value v = table_get(a[0].v.h, vnum(i));
    if (v.t == T_NIL) return vm_ret(L, NILV);
    L->rbuf[0] = vnum(i); L->rbuf[1] = v; return 2;
}
static int b_ipairs(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'ipairs' (table expected)");
    L->rbuf[0] = vcf(ipairs_aux); L->rbuf[1] = a[0]; L->rbuf[2] = vnum(0); return 3;
}
static int b_rawget(VM *L, Value *a, int n) { (void)n; return vm_ret(L, table_get(a[0].v.h, a[1])); }
static int b_rawset(VM *L, Value *a, int n) { (void)n; table_set(L, a[0].v.h, a[1], a[2]); return vm_ret(L, a[0]); }
static int b_rawequal(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vbool(rawequal(a[0], a[1]))); }
static int b_setmetatable(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'setmetatable' (table expected)");
    a[0].v.h->meta = (n > 1 && a[1].t == T_TABLE) ? a[1].v.h : NULL;
    return vm_ret(L, a[0]);
}
static int b_getmetatable(VM *L, Value *a, int n) {
    if (n >= 1 && a[0].t == T_TABLE && a[0].v.h->meta) return vm_ret(L, vtab(a[0].v.h->meta));
    return vm_ret(L, NILV);
}
static int b_unpack(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'unpack' (table expected)");
    int cnt = table_len(a[0].v.h); if (cnt >= RBUF) vm_error(L, "too many results to unpack");
    for (int i = 0; i < cnt; i++) L->rbuf[i] = table_get(a[0].v.h, vnum(i + 1));
    return cnt;
}
static int b_error(VM *L, Value *a, int n) { char b[64]; vm_error(L, "%s", n ? vm_tostr(L, a[0], b, sizeof b) : "error"); return 0; }
static int b_assert(VM *L, Value *a, int n) {
    if (n < 1 || isfalse(a[0])) { char b[64]; vm_error(L, "%s", n > 1 ? vm_tostr(L, a[1], b, sizeof b) : "assertion failed!"); }
    L->nret = n; for (int i = 0; i < n; i++) L->rbuf[i] = a[i]; return n;
}
static int b_pcall(VM *L, Value *a, int n) {
    if (n < 1) vm_error(L, "bad argument #1 to 'pcall'");
    Value *f = L->top; for (int i = 0; i < n; i++) f[i] = a[i]; L->top = f + n;
    int r = vm_pcall(L, f, n - 1);
    if (r < 0) { L->rbuf[0] = NILV; L->rbuf[1] = vstr(vm_cstr(L->errmsg)); return 2; }
    L->rbuf[0] = vbool(1); for (int i = 0; i < r; i++) L->rbuf[i + 1] = f[i];
    L->top = f; return r + 1;
}
/* The game was written for Windows (case-insensitive). On case-sensitive hosts, resolve each path
 * component ignoring case. On Vita (FAT) and Windows the OS already does this. */
static FILE *fopen_ci(const char *path) {
    FILE *f = fopen(path, "rb");
    if (f) return f;
#ifdef LVM_CI_PATHS
    char cur[1200]; size_t cl = 0; const char *p = path;
    if (*p == '/') { cur[cl++] = '/'; p++; }
    cur[cl] = 0;
    while (*p) {
        char comp[300]; size_t n = 0;
        while (*p && *p != '/' && n < sizeof comp - 1) comp[n++] = *p++;
        comp[n] = 0; while (*p == '/') p++;
        if (!n) continue;
        DIR *d = opendir(cl ? cur : "."); if (!d) return NULL;
        struct dirent *e; char match[300]; int found = 0;
        while ((e = readdir(d)) != NULL) {
            if (strcmp(e->d_name, comp) == 0) { snprintf(match, sizeof match, "%s", e->d_name); found = 1; break; }
            if (!found && strcasecmp(e->d_name, comp) == 0) { snprintf(match, sizeof match, "%s", e->d_name); found = 2; }
        }
        closedir(d);
        if (!found) return NULL;
        if (cl && cur[cl - 1] != '/') cur[cl++] = '/';
        size_t ml = strlen(match); if (cl + ml + 1 >= sizeof cur) return NULL;
        memcpy(cur + cl, match, ml + 1); cl += ml;
    }
    return fopen(cur, "rb");
#else
    return NULL;
#endif
}
const char *vm_searchpath[8] = {"", "common/", NULL};   /* prefixes relative to vm_script_root */
static FILE *open_script(const char *norm) {
    char path[1200];
    size_t nl = strlen(norm);
    for (int s = 0; s < 8 && (s == 0 || vm_searchpath[s - 1]); s++) {
        const char *pre = vm_searchpath[s] ? vm_searchpath[s] : NULL; if (!pre) break;
        FILE *fp;
        snprintf(path, sizeof path, "%s/%s%s", vm_script_root, pre, norm); if ((fp = fopen_ci(path))) return fp;
        snprintf(path, sizeof path, "%s/%s%s.luc", vm_script_root, pre, norm); if ((fp = fopen_ci(path))) return fp;
        if (nl > 4 && strcmp(norm + nl - 4, ".lua") == 0) {      /* the game asks for .lua, the pak holds compiled .luc */
            snprintf(path, sizeof path, "%s/%s%.*sc", vm_script_root, pre, (int)(nl - 1), norm);
            if ((fp = fopen_ci(path))) return fp;
        }
    }
    return NULL;
}
static int b_dofile(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to 'dofile'");
    char norm[800]; strncpy(norm, a[0].v.s->s, sizeof norm - 1); norm[sizeof norm - 1] = 0;
    for (char *c = norm; *c; c++) if (*c == '\\') *c = '/';
    FILE *fp = open_script(norm);
    if (!fp) vm_error(L, "cannot open %s", norm);
    fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz); if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { fclose(fp); vm_error(L, "read error"); }
    fclose(fp);
    Proto *p = vm_load(L, buf, (size_t)sz); free(buf);
    Value *f = scratch(L); f->t = T_LFUNC; f->v.c = vm_closure(p); Value *old = L->top; L->top = f + 1;
    int r = vm_call(L, f, 0); L->top = old; return r > 0 ? (L->rbuf[0] = f[0], 1) : 0;
}

/* string / table / math (subset) */
static int s_len(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vnum(a[0].v.s->len)); }
static int s_sub(VM *L, Value *a, int n) {
    if (n < 2 || a[0].t != T_STR) vm_error(L, "bad argument to 'sub'");
    int l = a[0].v.s->len, i = (int)a[1].v.n, j = n > 2 ? (int)a[2].v.n : -1;
    if (i < 0) { i = l + i + 1; if (i < 1) i = 1; } else if (i == 0) i = 1;
    if (j < 0) j = l + j + 1; else if (j > l) j = l;
    if (i > j) return vm_ret(L, vstr(vm_cstr("")));
    return vm_ret(L, vstr(vm_str(a[0].v.s->s + i - 1, (size_t)(j - i + 1))));
}
static int s_byte(VM *L, Value *a, int n) {
    int i = n > 1 ? (int)a[1].v.n : 1, l = a[0].v.s->len; if (i < 0) i = l + i + 1;
    if (i < 1 || i > l) return 0;
    return vm_ret(L, vnum((uint8_t)a[0].v.s->s[i - 1]));
}
static int s_char(VM *L, Value *a, int n) {
    char b[256]; if (n > 255) n = 255; for (int i = 0; i < n; i++) b[i] = (char)(int)a[i].v.n;
    return vm_ret(L, vstr(vm_str(b, (size_t)n)));
}
static int s_upper(VM *L, Value *a, int n) {
    (void)n; Str *s = a[0].v.s; char *b = (char *)malloc((size_t)s->len + 1);
    for (int i = 0; i < s->len; i++) b[i] = (char)((s->s[i] >= 'a' && s->s[i] <= 'z') ? s->s[i] - 32 : s->s[i]);
    Str *r = vm_str(b, (size_t)s->len); free(b); return vm_ret(L, vstr(r));
}
static int s_lower(VM *L, Value *a, int n) {
    (void)n; Str *s = a[0].v.s; char *b = (char *)malloc((size_t)s->len + 1);
    for (int i = 0; i < s->len; i++) b[i] = (char)((s->s[i] >= 'A' && s->s[i] <= 'Z') ? s->s[i] + 32 : s->s[i]);
    Str *r = vm_str(b, (size_t)s->len); free(b); return vm_ret(L, vstr(r));
}
static int s_rep(VM *L, Value *a, int n) {
    (void)n; int c = (int)a[1].v.n; Str *s = a[0].v.s; if (c < 0) c = 0;
    char *b = (char *)malloc((size_t)s->len * (size_t)c + 1);
    for (int i = 0; i < c; i++) memcpy(b + (size_t)i * (size_t)s->len, s->s, (size_t)s->len);
    Str *r = vm_str(b, (size_t)s->len * (size_t)c); free(b); return vm_ret(L, vstr(r));
}
static int s_format(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to 'format'");
    const char *f = a[0].v.s->s; char out[2048]; size_t o = 0; int ai = 1;
    while (*f && o < sizeof out - 64) {
        if (*f != '%') { out[o++] = *f++; continue; }
        f++; if (*f == '%') { out[o++] = '%'; f++; continue; }
        char spec[32]; int sl = 0; spec[sl++] = '%';
        while (*f && strchr("-+ #0123456789.", *f) && sl < 28) spec[sl++] = *f++;
        char conv = *f++; spec[sl] = 0;
        if (ai >= n) vm_error(L, "bad argument #%d to 'format' (no value)", ai + 1);
        char tmp[512];
        switch (conv) {
        case 'd': case 'i': { strcat(spec, "d"); snprintf(tmp, sizeof tmp, spec, (int)a[ai].v.n); break; }
        case 'u': case 'x': case 'X': case 'o': case 'c': { char cs[2] = {conv, 0}; strcat(spec, cs); snprintf(tmp, sizeof tmp, spec, (unsigned)a[ai].v.n); break; }
        case 'e': case 'E': case 'f': case 'g': case 'G': { char cs[2] = {conv, 0}; strcat(spec, cs); snprintf(tmp, sizeof tmp, spec, a[ai].v.n); break; }
        case 's': { char b[64]; const char *s = vm_tostr(L, a[ai], b, sizeof b); strcat(spec, "s"); snprintf(tmp, sizeof tmp, spec, s); break; }
        default: vm_error(L, "invalid option '%%%c' to 'format'", conv); tmp[0] = 0;
        }
        ai++; size_t l = strlen(tmp); if (o + l < sizeof out) { memcpy(out + o, tmp, l); o += l; }
    }
    return vm_ret(L, vstr(vm_str(out, o)));
}
static int t_getn(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vnum(table_len(a[0].v.h))); }
static int t_setn(VM *L, Value *a, int n) { (void)n; table_sets(L, a[0].v.h, "n", a[1]); return 0; }
static int t_insert(VM *L, Value *a, int n) {
    Table *t = a[0].v.h; int len = 0; while (table_get(t, vnum(len + 1)).t != T_NIL) len++;
    if (n == 2) { table_set(L, t, vnum(len + 1), a[1]); return 0; }
    int pos = (int)a[1].v.n; for (int i = len; i >= pos; i--) table_set(L, t, vnum(i + 1), table_get(t, vnum(i)));
    table_set(L, t, vnum(pos), a[2]); return 0;
}
static int t_remove(VM *L, Value *a, int n) {
    Table *t = a[0].v.h; int len = 0; while (table_get(t, vnum(len + 1)).t != T_NIL) len++;
    if (len == 0) return 0;
    int pos = n > 1 ? (int)a[1].v.n : len; Value r = table_get(t, vnum(pos));
    for (int i = pos; i < len; i++) table_set(L, t, vnum(i), table_get(t, vnum(i + 1)));
    table_set(L, t, vnum(len), NILV); return vm_ret(L, r);
}
static int t_foreach(VM *L, Value *a, int n) {
    (void)n; Value k = NILV, v;
    while (table_next(a[0].v.h, k, &k, &v) > 0) {
        Value *f = L->top; f[0] = a[1]; f[1] = k; f[2] = v; L->top = f + 3;
        int r = vm_call(L, f, 2); L->top = f; if (r > 0 && f[0].t != T_NIL) return vm_ret(L, f[0]);
    }
    return 0;
}
static int t_foreachi(VM *L, Value *a, int n) {
    (void)n; int len = table_len(a[0].v.h);
    for (int i = 1; i <= len; i++) {
        Value *f = L->top; f[0] = a[1]; f[1] = vnum(i); f[2] = table_get(a[0].v.h, vnum(i)); L->top = f + 3;
        int r = vm_call(L, f, 2); L->top = f; if (r > 0 && f[0].t != T_NIL) return vm_ret(L, f[0]);
    }
    return 0;
}
static int less_default(VM *L, Value *x, Value *y) { return lessthan(L, x, y, 0); }
static int t_sort(VM *L, Value *a, int n) {
    Table *t = a[0].v.h; int len = table_len(t); if (len < 2) return 0;
    Value *arr = (Value *)malloc((size_t)len * sizeof(Value));
    for (int i = 0; i < len; i++) arr[i] = table_get(t, vnum(i + 1));
    for (int i = 1; i < len; i++) {                      /* insertion sort (stable, fine for small lists) */
        Value key = arr[i]; int j = i - 1;
        while (j >= 0) {
            int lt;
            if (n > 1 && a[1].t != T_NIL) { Value *f = L->top; f[0] = a[1]; f[1] = key; f[2] = arr[j]; L->top = f + 3; int r = vm_call(L, f, 2); L->top = f; lt = r > 0 && !isfalse(f[0]); }
            else lt = less_default(L, &key, &arr[j]);
            if (!lt) break;
            arr[j + 1] = arr[j]; j--;
        }
        arr[j + 1] = key;
    }
    for (int i = 0; i < len; i++) table_set(L, t, vnum(i + 1), arr[i]);
    free(arr); return 0;
}
#define MATH1(name, expr) static int m_##name(VM *L, Value *a, int n) { (void)n; double x = a[0].v.n; return vm_ret(L, vnum(expr)); }
MATH1(abs, fabs(x)) MATH1(floor, floor(x)) MATH1(ceil, ceil(x)) MATH1(sqrt, sqrt(x))
MATH1(sin, sin(x)) MATH1(cos, cos(x)) MATH1(tan, tan(x)) MATH1(exp, exp(x)) MATH1(log, log(x))
MATH1(asin, asin(x)) MATH1(acos, acos(x)) MATH1(atan, atan(x)) MATH1(round, floor(x + 0.5))
static int m_min(VM *L, Value *a, int n) { double r = a[0].v.n; for (int i = 1; i < n; i++) if (a[i].v.n < r) r = a[i].v.n; return vm_ret(L, vnum(r)); }
static int m_max(VM *L, Value *a, int n) { double r = a[0].v.n; for (int i = 1; i < n; i++) if (a[i].v.n > r) r = a[i].v.n; return vm_ret(L, vnum(r)); }
static int m_mod(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vnum(fmod(a[0].v.n, a[1].v.n))); }
static int m_pow(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vnum(pow(a[0].v.n, a[1].v.n))); }
static int m_random(VM *L, Value *a, int n) {
    double r = (double)rand() / ((double)RAND_MAX + 1.0);
    if (n == 0) return vm_ret(L, vnum(r));
    if (n == 1) return vm_ret(L, vnum(floor(r * a[0].v.n) + 1));
    return vm_ret(L, vnum(floor(r * (a[1].v.n - a[0].v.n + 1)) + a[0].v.n));
}
static int m_randomseed(VM *L, Value *a, int n) { (void)L; (void)n; srand((unsigned)a[0].v.n); return 0; }

void vm_openlibs(VM *L) {
    vm_register(L, "print", b_print); vm_register(L, "type", b_type); vm_register(L, "tostring", b_tostring);
    vm_register(L, "tonumber", b_tonumber); vm_register(L, "next", b_next); vm_register(L, "pairs", b_pairs);
    vm_register(L, "ipairs", b_ipairs); vm_register(L, "rawget", b_rawget); vm_register(L, "rawset", b_rawset);
    vm_register(L, "rawequal", b_rawequal); vm_register(L, "setmetatable", b_setmetatable);
    vm_register(L, "getmetatable", b_getmetatable); vm_register(L, "unpack", b_unpack); vm_register(L, "error", b_error);
    vm_register(L, "assert", b_assert); vm_register(L, "pcall", b_pcall); vm_register(L, "dofile", b_dofile); vm_register(L, "require", b_dofile);
    Table *s = vm_newtable(); table_sets(L, L->globals, "string", vtab(s));
    reg(L, s, "len", s_len); reg(L, s, "sub", s_sub); reg(L, s, "byte", s_byte); reg(L, s, "char", s_char);
    reg(L, s, "upper", s_upper); reg(L, s, "lower", s_lower); reg(L, s, "rep", s_rep); reg(L, s, "format", s_format);
    Table *t = vm_newtable(); table_sets(L, L->globals, "table", vtab(t));
    reg(L, t, "getn", t_getn); reg(L, t, "setn", t_setn); reg(L, t, "insert", t_insert); reg(L, t, "remove", t_remove);
    reg(L, t, "foreach", t_foreach); reg(L, t, "foreachi", t_foreachi); reg(L, t, "sort", t_sort);
    Table *m = vm_newtable(); table_sets(L, L->globals, "math", vtab(m));
    reg(L, m, "abs", m_abs); reg(L, m, "floor", m_floor); reg(L, m, "ceil", m_ceil); reg(L, m, "sqrt", m_sqrt);
    reg(L, m, "sin", m_sin); reg(L, m, "cos", m_cos); reg(L, m, "tan", m_tan); reg(L, m, "exp", m_exp);
    reg(L, m, "log", m_log); reg(L, m, "asin", m_asin); reg(L, m, "acos", m_acos); reg(L, m, "atan", m_atan);
    reg(L, m, "round", m_round); reg(L, m, "min", m_min); reg(L, m, "max", m_max); reg(L, m, "mod", m_mod);
    reg(L, m, "pow", m_pow); reg(L, m, "random", m_random); reg(L, m, "randomseed", m_randomseed);
    table_sets(L, m, "pi", vnum(3.14159265358979323846)); table_sets(L, m, "huge", vnum(HUGE_VAL));
}

VM *vm_new(void) {
    VM *L = (VM *)calloc(1, sizeof(VM));
    L->stack = (Value *)calloc(STACKSZ, sizeof(Value));
    L->top = L->stack + 1;
    L->globals = vm_newtable();
    table_sets(L, L->globals, "_G", vtab(L->globals));
    return L;
}
