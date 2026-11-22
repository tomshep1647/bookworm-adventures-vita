/* lvm.c - see lvm.h */
#define _DEFAULT_SOURCE 1
#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <ctype.h>
#if !defined(__vita__) && !defined(_WIN32)
#include <dirent.h>
#include <strings.h>
#define LVM_CI_PATHS 1
#endif

const char *vm_script_root = ".";

/* ------------------------------------------------------- garbage collector
 * Incremental mark & sweep (tri-colour, two whites, as in Lua 5.1); the scripts use no weak tables and no __gc.
 * - Tables, closures, prototypes and upvalues carry a GCHdr and are linked on G.all; strings are swept
 *   from the intern table.
 * - Roots: globals, the registry (objects held from C), rbuf, open upvalues, the running frames, and the VM
 *   stack below the live boundary max(L->top, innermost frame limit). Stack slots above the boundary are
 *   cleared in every cycle's atomic step, so no stale slot can ever point at freed memory.
 * - A cycle: PAUSE -> PROPAGATE (mark, a few objects per step) -> one atomic step (roots again, drain, flip the
 *   white) -> SWEEPSTR (intern table, a few buckets per step) -> SWEEP (G.all, a few objects per step) -> PAUSE.
 * - Invariant while marking: a black object never points at a white one. The mutator keeps it with forward
 *   barriers: a collectable value or key written into a black table (table_set), a metatable given to a black
 *   table (vm_setmeta), a value written to or closed into a black upvalue are marked on the spot. The stack,
 *   rbuf and open upvalues have no barrier: the atomic step marks them again. New objects are born white
 *   (the current white), so garbage made during the mark is still freed by this cycle; while sweeping, the
 *   current white is the *next* cycle's, so nothing born or resurrected (vm_str) during the sweep is freed.
 * - Work happens only in vm_gc_step (a host calls it between frames), at interpreter safepoints when the hard
 *   threshold is passed (NEWTABLE, CONCAT, CLOSURE, CALL, TFORLOOP: a full collection), or in vm_gc_collect /
 *   collectgarbage() (full: finishes a running cycle, then runs a whole one). C functions therefore never see
 *   objects disappear in the middle of their own work; values they keep across a call back into Lua must live
 *   on the VM stack, and every table write must go through table_set / vm_setmeta (the barrier is there). */
/* Automatic collections are growth based: after each collection the next one is due when the heap reaches
 * pause% of what survived (pause 200 = the heap may double), never below GC_MIN_THRESHOLD. Measurements: docs/gc.md. */
#ifndef GC_MIN_THRESHOLD
#define GC_MIN_THRESHOLD (1u << 20)
#endif
#ifndef GC_FIRST_THRESHOLD
#define GC_FIRST_THRESHOLD (4u << 20)     /* before the first collection there is no live size to grow from */
#endif
enum { GCT_TABLE = 1, GCT_CLOSURE, GCT_PROTO, GCT_UPVAL };
enum { GCS_PAUSE = 0, GCS_PROPAGATE, GCS_SWEEPSTR, GCS_SWEEP };
/* colours in `marked`: one of the two whites, 0 = gray (on the gray stack), GC_BLACK. Strings are never gray; GC_SFROZEN = permanent string */
#define GC_WHITES 3
#define GC_BLACK 4
#define GC_SFROZEN 8
#define GC_CHUNK 64                       /* work units between two looks at the clock in vm_gc_step */
#define GC_NOCLOCK_UNITS 512              /* work per vm_gc_step call when the host gave no clock */
static struct {
    GCHdr *all;
    size_t total, threshold;            /* bytes allocated now; next automatic collection at */
    int pause, stepmul;                 /* collectgarbage("setpause"/"setstepmul"); stepmul is kept for the API */
    unsigned long ncollect, nauto;      /* all collections; those triggered by the threshold */
    size_t live_last, freed_last, peak;
    double seconds, longest;
    GCHdr **gray; size_t ngray, capgray;
    GCHdr *frozen; size_t frozen_bytes; unsigned long nfrozen;   /* vm_gc_freeze: protos (and their strings) that marking and sweeping skip */
    unsigned long ntab, nclo, nstr;     /* live objects by kind (incremental, for the leak report) */
    int state; uint8_t white;           /* GCS_*; the current white (1 or 2) */
    GCHdr **sweep; int sweepb;          /* SWEEP: cursor in G.all; SWEEPSTR: next intern bucket */
    size_t cyc_before; double cyc_s;    /* this cycle: heap when it started, time worked so far */
    unsigned long nsteps, ninc; double step_s, step_longest, atomic_longest; unsigned long atomic_units;
    VMGCEvent ev[VM_GC_EVENTS]; unsigned long nev;
} G = { .threshold = GC_FIRST_THRESHOLD, .pause = 200, .stepmul = 200, .white = 1 };
double (*vm_gc_clock)(void);
void (*vm_gc_event_hook)(const VMGCEvent *e);

static void gc_account(long bytes) {
    if (bytes < 0 && (size_t)(-bytes) > G.total) G.total = 0; else G.total = (size_t)((long)G.total + bytes);
    if (G.total > G.peak) G.peak = G.total;
}
void vm_gc_track(long bytes) { gc_account(bytes); }
static void *gc_new(size_t sz, int type) {
    GCHdr *o = (GCHdr *)calloc(1, sz);
    if (!o) { fprintf(stderr, "lvm: out of memory\n"); abort(); }
    o->gctype = (uint8_t)type; o->marked = G.white; o->gcnext = G.all; G.all = o; G.total += sz;
    if (type == GCT_TABLE) G.ntab++; else if (type == GCT_CLOSURE) G.nclo++;
    if (G.total > G.peak) G.peak = G.total;
    return o;
}
static void gc_full(VM *L, int cause);
#if defined(LVM_GC_STRESS)
#define GC_STEP(L) do { G.nauto++; gc_full(L, 'A'); } while (0)     /* test builds: a full collection at every safepoint (make test-gc) */
#elif defined(LVM_GC_STRESS_INC)
static int gc_work(VM *L, long units);
#define GC_STEP(L) gc_work(L, LVM_GC_STRESS_INC + 0 > 0 ? LVM_GC_STRESS_INC : 1)                                 /* test builds: one unit of incremental work at every safepoint: cycles never stop, every barrier is exercised */
#else
#define GC_STEP(L) do { if (G.total >= G.threshold) { G.nauto++; gc_full(L, 'A'); } } while (0)
#endif
/* note a stack slot as written, so a later collection knows how far to clear */
static void touch(VM *L, Value *p) { if (p > L->hw) L->hw = p; }

static size_t proto_bytes(Proto *p) {
    return sizeof(Proto) + (size_t)p->nk * sizeof(Value) + (size_t)p->nproto * sizeof(Proto *) +
           (size_t)p->ncode * 4 + (size_t)p->nline * sizeof(int);
}
static void gc_free(GCHdr *o) {
    if (o->gctype == GCT_TABLE) G.ntab--; else if (o->gctype == GCT_CLOSURE) G.nclo--;
    switch (o->gctype) {
    case GCT_TABLE: { Table *t = (Table *)o;
        gc_account(-(long)(sizeof(Table) + (size_t)t->cap * sizeof(Node) + (size_t)t->asize * sizeof(Value)));
        free(t->node); free(t->arr); break; }
    case GCT_CLOSURE: { Closure *c = (Closure *)o;
        gc_account(-(long)(sizeof(Closure) + (size_t)(c->nup + 1) * sizeof(UpVal *))); free(c->up); break; }
    case GCT_PROTO: { Proto *p = (Proto *)o;
        gc_account(-(long)proto_bytes(p)); free(p->k); free(p->p); free(p->code); free(p->line); free(p->site); break; }
    case GCT_UPVAL: gc_account(-(long)sizeof(UpVal)); break;
    }
    free(o);
}
static void gc_markobj(GCHdr *o) {
    if (!o || !(o->marked & GC_WHITES) || o->frozen) return;
    o->marked = 0;                                       /* gray */
    if (G.ngray == G.capgray) {
        G.capgray = G.capgray ? G.capgray * 2 : 1024;
        G.gray = (GCHdr **)realloc(G.gray, G.capgray * sizeof(GCHdr *));
        if (!G.gray) { fprintf(stderr, "lvm: out of memory (gc)\n"); abort(); }
    }
    G.gray[G.ngray++] = o;
}
#define gc_markstr(s) do { if ((s)->marked & GC_WHITES) (s)->marked = GC_BLACK; } while (0)     /* frozen strings have no white bit: they stay */
static void gc_markvalue(Value v) {
    switch (v.t) {
    case T_STR: gc_markstr(v.v.s); break;
    case T_TABLE: gc_markobj(&v.v.h->gc); break;
    case T_LFUNC: gc_markobj(&v.v.c->gc); break;
    default: break;
    }
}
/* forward barriers (see the top of this section); nothing to do unless a mark is in progress and the holder is already black */
#define gc_barrier(holder, val) do { if (G.state == GCS_PROPAGATE && (holder)->marked == GC_BLACK) gc_markvalue(val); } while (0)
/* blackens one gray object; returns its cost in work units */
static long gc_traverse(GCHdr *o) {
    o->marked = GC_BLACK;
    switch (o->gctype) {
    case GCT_TABLE: { Table *t = (Table *)o;
        if (t->meta) gc_markobj(&t->meta->gc);
        for (int i = 0; i < t->asize; i++) gc_markvalue(t->arr[i]);
        /* dead entries (nil value) keep their key only for pointer comparison; it is never dereferenced */
        for (int i = 0; i < t->cap; i++) if (t->node[i].v.t != T_NIL) { gc_markvalue(t->node[i].k); gc_markvalue(t->node[i].v); }
        return 1 + (t->asize + 2 * t->cap) / 16; }
    case GCT_CLOSURE: { Closure *c = (Closure *)o;
        gc_markobj(&c->p->gc);
        for (int i = 0; i < c->nup; i++) if (c->up[i]) gc_markobj(&c->up[i]->gc);
        return 1; }
    case GCT_PROTO: { Proto *p = (Proto *)o;
        if (p->src) gc_markstr(p->src);
        for (int i = 0; i < p->nk; i++) gc_markvalue(p->k[i]);
        for (int i = 0; i < p->nproto; i++) if (p->p[i]) gc_markobj(&p->p[i]->gc);
        return 1 + p->nk / 16; }
    case GCT_UPVAL: gc_markvalue(*((UpVal *)o)->v); return 1;
    }
    return 1;
}
#define STRTAB 65536
static Str *strtab[STRTAB];

/* everything the collector cannot see being changed: called when a cycle starts and again in its atomic step */
static void gc_markroots(VM *L, int clear) {
    Value *bound = L->top;
    if (L->depth > 0 && L->fr[L->depth - 1].limit > bound) bound = L->fr[L->depth - 1].limit;
    if (bound > L->stack + STACKSZ) bound = L->stack + STACKSZ;
    if (clear) {      /* live stack: everything below the boundary is kept (conservatively); everything above is cleared */
        for (Value *p = bound; p <= L->hw && p < L->stack + STACKSZ; p++) *p = NILV;
        L->hw = bound;
    }
    gc_markobj(&L->globals->gc);
    gc_markobj(&L->registry->gc);
    for (Value *p = L->stack; p < bound; p++) gc_markvalue(*p);
    for (int i = 0; i < RBUF; i++) gc_markvalue(L->rbuf[i]);
    for (int i = 0; i < L->depth; i++) { if (L->fr[i].cl) gc_markobj(&L->fr[i].cl->gc); gc_markobj(&L->fr[i].p->gc); }
    for (UpVal *uv = L->openup; uv; uv = uv->next) { gc_markobj(&uv->gc); gc_markvalue(*uv->v); }
}
static void gc_event(VM *L, int cause, double secs) {
    VMGCEvent *e = &G.ev[G.nev % VM_GC_EVENTS];
    memset(e, 0, sizeof *e);
    e->seq = ++G.nev; e->cause = (char)cause; e->before = G.cyc_before; e->after = G.total; e->seconds = secs; e->insn = L->insn_count;
    if (L->depth > 0) {      /* the Lua function that was running (collectgarbage() callers, automatic collections) */
        Frame *f = &L->fr[L->depth - 1]; int idx = (int)(f->pc - f->p->code) - 1;
        const char *src = f->p->src ? f->p->src->s : "?"; if (*src == '@') src++;
        size_t sl = strlen(src); if (sl > sizeof e->src - 1) src += sl - (sizeof e->src - 1);
        snprintf(e->src, sizeof e->src, "%s", src);
        e->line = (f->p->line && idx >= 0 && idx < f->p->nline) ? f->p->line[idx] : 0;
    }
    if (vm_gc_event_hook) vm_gc_event_hook(e);
}
static void gc_cycle_done(void) {
    G.state = GCS_PAUSE;
    G.ncollect++;
    G.live_last = G.total; G.freed_last = G.cyc_before > G.total ? G.cyc_before - G.total : 0;
    size_t base = G.total - G.frozen_bytes;             /* frozen code is never marked or swept: it does not count towards the growth */
    size_t next = G.total + base / 100 * (size_t)G.pause - base;   /* = live + pause% growth of what can be collected */
    if (next < G.total + vm_gc_headroom) next = G.total + vm_gc_headroom;    /* threshold = max(pause% of live, live + headroom) */
    G.threshold = next > GC_MIN_THRESHOLD ? next : GC_MIN_THRESHOLD;
}
/* Up to `units` of collector work. Returns 1 when the cycle it worked on is complete (state PAUSE). The atomic step is a call of its own. */
static int gc_work(VM *L, long units) {
    if (G.state == GCS_PAUSE) {
        G.cyc_before = G.total; G.cyc_s = 0;
        G.ngray = 0;
        gc_markroots(L, 0);
        G.state = GCS_PROPAGATE;
        units -= 8;
    }
    if (G.state == GCS_PROPAGATE) {
        while (units > 0 && G.ngray > 0) units -= gc_traverse(G.gray[--G.ngray]);
        if (G.ngray > 0 || units <= 0) return 0;
        /* atomic: what changed without a barrier, then whatever that reaches */
        double t0 = vm_gc_clock ? vm_gc_clock() : 0;
        unsigned long au = 0;
        gc_markroots(L, 1);
        while (G.ngray > 0) au += (unsigned long)gc_traverse(G.gray[--G.ngray]);
        G.white ^= GC_WHITES;                            /* from here on new objects survive this cycle's sweep */
        G.state = GCS_SWEEPSTR; G.sweepb = 0;
        if (au > G.atomic_units) G.atomic_units = au;
        if (vm_gc_clock) { double dt = vm_gc_clock() - t0; if (dt > G.atomic_longest) G.atomic_longest = dt; }
        return 0;
    }
    uint8_t dead = G.white ^ GC_WHITES;
    if (G.state == GCS_SWEEPSTR) {
        while (units > 0 && G.sweepb < STRTAB) {
            int end = G.sweepb + 64 < STRTAB ? G.sweepb + 64 : STRTAB;
            for (int b = G.sweepb; b < end; b++) {
                Str **pp = &strtab[b];
                while (*pp) {
                    Str *x = *pp;
                    if (x->marked & dead) { *pp = x->next; gc_account(-(long)(sizeof(Str) + (size_t)x->len)); G.nstr--; free(x); units--; }
                    else { if (!(x->marked & GC_SFROZEN)) x->marked = G.white; pp = &x->next; }
                }
            }
            G.sweepb = end; units -= 2;
        }
        if (G.sweepb < STRTAB) return 0;
        G.state = GCS_SWEEP; G.sweep = &G.all;
        if (units <= 0) return 0;
    }
    while (units > 0 && *G.sweep) {
        GCHdr *o = *G.sweep;
        if (o->marked & dead) { *G.sweep = o->gcnext; gc_free(o); units -= 2; }
        else { o->marked = G.white; G.sweep = &o->gcnext; units--; }
    }
    if (*G.sweep) return 0;
    G.sweep = NULL;
    gc_cycle_done();
    return 1;
}
static void gc_full(VM *L, int cause) {
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    size_t before = G.total;
    if (G.state != GCS_PAUSE) while (!gc_work(L, 1L << 20)) { }      /* a running cycle keeps what died after it was marked: finish it, then do a whole one */
    while (!gc_work(L, 1L << 20)) { }
    G.cyc_before = before; G.freed_last = before > G.total ? before - G.total : 0;
    double dt = vm_gc_clock ? vm_gc_clock() - t0 : 0;
    G.seconds += dt; if (dt > G.longest) G.longest = dt;
    gc_event(L, cause, dt);
}
void vm_gc_collect(VM *L) { gc_full(L, 'H'); }
int vm_gc_state(void) { return G.state; }
/* A slice of incremental work: until `budget_s` seconds have passed (vm_gc_clock set; looked at every GC_CHUNK units) or, without a clock, GC_NOCLOCK_UNITS.
 * Starts a cycle when none is running. Returns 1 when a cycle was completed by this call. Call it where nothing from C is in flight (between frames). */
int vm_gc_step(VM *L, double budget_s) {
    double t0 = vm_gc_clock ? vm_gc_clock() : 0, dt = 0;
    int done = 0;
    if (vm_gc_clock) { do { done = gc_work(L, GC_CHUNK); dt = vm_gc_clock() - t0; } while (!done && dt < budget_s); }
    else done = gc_work(L, GC_NOCLOCK_UNITS);
    G.nsteps++; G.step_s += dt; G.cyc_s += dt; if (dt > G.step_longest) G.step_longest = dt;
    if (done) { G.ninc++; gc_event(L, 'I', G.cyc_s); }
    return done;
}
int vm_gc_events(VMGCEvent *out, int max) {
    int n = (int)(G.nev < VM_GC_EVENTS ? G.nev : VM_GC_EVENTS); if (n > max) n = max;
    for (int i = 0; i < n; i++) out[i] = G.ev[(G.nev - (unsigned long)n + (unsigned long)i) % VM_GC_EVENTS];
    return n;
}
size_t vm_gc_headroom;
void vm_gc_set_headroom(size_t bytes) { vm_gc_headroom = bytes; if (G.threshold < G.total + bytes) G.threshold = G.total + bytes; }
size_t vm_gc_bytes(void) { return G.total; }
size_t vm_gc_frozen_bytes(void) { return G.frozen_bytes; }
int vm_gc_soft_due(size_t headroom) { return G.total >= G.live_last + headroom; }
size_t vm_gc_freeze(VM *L) {
    gc_full(L, 'F');                                     /* only live prototypes may become permanent; leaves the collector paused */
    size_t before = G.frozen_bytes;
    GCHdr **pp = &G.all;
    while (*pp) {
        GCHdr *o = *pp;
        if (o->gctype != GCT_PROTO) { pp = &o->gcnext; continue; }
        Proto *p = (Proto *)o;
        *pp = o->gcnext; o->gcnext = G.frozen; G.frozen = o; o->frozen = 1; G.nfrozen++;
        G.frozen_bytes += proto_bytes(p);
        if (p->src && p->src->marked != GC_SFROZEN) { p->src->marked = GC_SFROZEN; G.frozen_bytes += sizeof(Str) + (size_t)p->src->len; }
        for (int i = 0; i < p->nk; i++) if (p->k[i].t == T_STR && p->k[i].v.s->marked != GC_SFROZEN) { p->k[i].v.s->marked = GC_SFROZEN; G.frozen_bytes += sizeof(Str) + (size_t)p->k[i].v.s->len; }
    }
    /* the threshold now ignores the frozen part */
    size_t base = G.total - G.frozen_bytes, next = G.total + base / 100 * (size_t)G.pause - base;
    if (next < G.total + vm_gc_headroom) next = G.total + vm_gc_headroom;
    G.threshold = next > GC_MIN_THRESHOLD ? next : GC_MIN_THRESHOLD;
    return G.frozen_bytes - before;
}
int vm_gc_setparam(int stepmul, int value) {
    int *prm = stepmul ? &G.stepmul : &G.pause, old = *prm;
    if (value > 0) { *prm = value; if (!stepmul && G.ncollect > 0) {   /* before any collection: keep GC_FIRST_THRESHOLD */
         size_t next = G.live_last / 100 * (size_t)value; G.threshold = next > GC_MIN_THRESHOLD ? next : GC_MIN_THRESHOLD; } }
    return old;
}
/* free everything: all collectable objects, all strings, the GC's own buffers, the stack and the VM */
void vm_free(VM *L) {
    while (G.all) { GCHdr *o = G.all; G.all = o->gcnext; gc_free(o); }
    while (G.frozen) { GCHdr *o = G.frozen; G.frozen = o->gcnext; gc_free(o); }
    for (int b = 0; b < STRTAB; b++) while (strtab[b]) { Str *x = strtab[b]; strtab[b] = x->next; free(x); }
    free(G.gray);
    int pause = G.pause, stepmul = G.stepmul;
    memset(&G, 0, sizeof G);
    G.threshold = GC_FIRST_THRESHOLD; G.pause = pause; G.stepmul = stepmul; G.white = 1;
    free(L->stack); free(L);
}
VMObjCounts vm_obj_counts(void) { VMObjCounts c; c.tables = G.ntab; c.closures = G.nclo; c.strings = G.nstr; return c; }
VMGCStats vm_gc_stats(void) {
    VMGCStats s;
    s.collections = G.ncollect; s.automatic = G.nauto; s.live_after_last = G.live_last; s.freed_last = G.freed_last;
    s.peak = G.peak; s.threshold = G.threshold; s.seconds = G.seconds; s.longest = G.longest;
    s.steps = G.nsteps; s.incremental = G.ninc; s.step_seconds = G.step_s; s.step_longest = G.step_longest;
    s.atomic_longest = G.atomic_longest; s.atomic_units = G.atomic_units;
    return s;
}

/* ---------------------------------------------------------------- strings */
static uint32_t hash_bytes(const char *s, size_t n) {
    uint32_t h = 2166136261u ^ (uint32_t)n;
    for (size_t i = 0; i < n; i++) { h ^= (uint8_t)s[i]; h *= 16777619u; }
    return h;
}
Str *vm_str(const char *s, size_t len) {
    uint32_t h = hash_bytes(s, len);
    for (Str *p = strtab[h & (STRTAB - 1)]; p; p = p->next)
        if (p->hash == h && (size_t)p->len == len && memcmp(p->s, s, len) == 0) {
            if (G.state >= GCS_SWEEPSTR && (p->marked & (G.white ^ GC_WHITES))) p->marked = G.white;   /* dead but not swept yet: it is in use again */
            return p;
        }
    Str *n = (Str *)malloc(sizeof(Str) + len);
    if (!n) { fprintf(stderr, "lvm: out of memory\n"); abort(); }
    n->hash = h; n->len = (int)len; n->marked = G.white; n->ci = 0; memcpy(n->s, s, len); n->s[len] = 0;
    n->next = strtab[h & (STRTAB - 1)]; strtab[h & (STRTAB - 1)] = n;
    gc_account((long)(sizeof(Str) + len));
    G.nstr++;
    return n;
}
Str *vm_cstr(const char *s) { return vm_str(s, strlen(s)); }
/* Names the VM itself looks up all the time: interned once (vm_new) and permanent, so a metamethod lookup is one pointer-keyed probe instead of
 * hashing and interning "__index" again on every miss. */
static Str *S_index, *S_newindex, *S_call, *S_n, *S_next, *S_string;
static Str *perm_str(const char *s) { Str *x = vm_cstr(s); x->marked = GC_SFROZEN; return x; }
static void perm_names(void) {
    S_index = perm_str("__index"); S_newindex = perm_str("__newindex"); S_call = perm_str("__call");
    S_n = perm_str("n"); S_next = perm_str("next"); S_string = perm_str("string");
}

/* ----------------------------------------------------------------- tables */
/* The game's Lua dialect is 0-based (constructors, varargs, #t, t[#t] = v appends; see docs/natives.md),
 * so a table has an array part for the integer keys 0..asize-1, kept in order for pairs()/next(), and an
 * open-addressing hash part for everything else. Invariant: the hash never holds an integer key in
 * [0, asize] (a key equal to asize grows the array instead), which keeps table_len() trivial. */
Table *vm_newtable(void) { return (Table *)gc_new(sizeof(Table), GCT_TABLE); }
void vm_set_userdata(Table *t) { t->udata = 1; }
void vm_setmeta(Table *t, Table *mt) { t->meta = mt; if (mt) gc_barrier(&t->gc, vtab(mt)); }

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
/* integer index of a key, or -1 */
static int intkey(Value k) {
    if (k.t != T_NUM) return -1;
    double d = k.v.n;
    if (d < 0 || d >= 2147483647.0) return -1;
    int i = (int)d;
    return (double)i == d ? i : -1;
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
Value table_get(Table *t, Value k) {
    int i = intkey(k);
    if (i >= 0 && i < t->asize) return t->arr[i];
    Node *n = tfind(t, k); return n ? n->v : NILV;
}
/* the slot of a string key (strings are interned: a pointer comparison), or NULL. The common case of every field, method and global access. */
static inline Value *tget_str(const Table *t, const Str *s) {
    if (!t->cap) return NULL;
    uint32_t m = (uint32_t)t->cap - 1, i = s->hash & m;
    for (;;) {
        Node *n = &t->node[i];
        if (n->k.t == T_STR) { if (n->k.v.s == s) return &n->v; }
        else if (n->k.t == T_NIL) return NULL;
        i = (i + 1) & m;
    }
}
Value table_gets(Table *t, const char *k) { return table_get(t, vstr(vm_cstr(k))); }

/* ---- table size hints (T3: the Vita spent most of the stage change growing the ~40-field tables of ~400 new objects, 5 rehashes and
 * reallocations each). Every NEWTABLE instruction gets a site id; a table remembers its site, and when it rehashes the site's hint is raised to
 * the new hash size (at most 64 slots). The next table made there starts with that size. Only the hash part; the bytecode's own size operands
 * are 0 at these sites. Effect on behaviour: pairs()/next() order of string-keyed tables can differ (it already differs from the original game's
 * hash order); nothing else. Ids index a global array, so a freed function leaves no dangling pointer. */
#define SITE_MAXLOG 6
static unsigned char *g_site_hint; static int g_nsite, g_capsite;
static int site_id(Proto *p, int pcidx) {
    if (!p->site) { p->site = (int *)calloc((size_t)p->ncode, sizeof(int)); if (!p->site) return 0; }
    if (!p->site[pcidx]) {
        if (g_nsite + 1 >= g_capsite) {
            int nc = g_capsite ? g_capsite * 2 : 1024;
            unsigned char *nh = (unsigned char *)realloc(g_site_hint, (size_t)nc);
            if (!nh) return 0;
            memset(nh + g_capsite, 0, (size_t)(nc - g_capsite)); g_site_hint = nh; g_capsite = nc;
        }
        p->site[pcidx] = ++g_nsite;
    }
    return p->site[pcidx];
}
static Table *newtable_at(Proto *p, int pcidx) {
    Table *t = vm_newtable();
    int id = site_id(p, pcidx);
    t->site = id;
    unsigned h = id ? g_site_hint[id] : 0;
    if (h) {
        t->node = (Node *)calloc((size_t)1 << h, sizeof(Node));
        if (t->node) { t->cap = 1 << h; gc_account((long)t->cap * (long)sizeof(Node)); }
    }
    return t;
}
static void trehash(Table *t) {
    int live = 0;
    for (int i = 0; i < t->cap; i++) if (t->node[i].k.t != T_NIL && t->node[i].v.t != T_NIL) live++;
    int nc = 4; while (nc < live * 2 + 2) nc <<= 1;
    if (t->site) { unsigned lg = 0; while ((1 << lg) < nc) lg++; if (lg > SITE_MAXLOG) lg = SITE_MAXLOG; if (lg > g_site_hint[t->site]) g_site_hint[t->site] = (unsigned char)lg; }
    Node *old = t->node; int oc = t->cap;
    t->node = (Node *)calloc((size_t)nc, sizeof(Node)); t->cap = nc; t->used = 0;
    for (int i = 0; i < oc; i++) {
        if (old[i].k.t != T_NIL && old[i].v.t != T_NIL) {
            uint32_t m = (uint32_t)nc - 1, j = hashval(old[i].k) & m;
            while (t->node[j].k.t != T_NIL) j = (j + 1) & m;
            t->node[j] = old[i]; t->used++;
        }
    }
    gc_account((long)nc * (long)sizeof(Node) - (long)oc * (long)sizeof(Node));
    free(old);
}
static void hset(VM *L, Table *t, Value k, Value v) {
    Node *n = tfind(t, k);
    if (n) { n->v = v; return; }
    if (v.t == T_NIL) return;
    (void)L;
    if ((t->used + 1) * 4 > t->cap * 3) trehash(t);
    uint32_t m = (uint32_t)t->cap - 1, i = hashval(k) & m;
    while (t->node[i].k.t != T_NIL) i = (i + 1) & m;
    t->node[i].k = k; t->node[i].v = v; t->used++;
}
/* grow the array part so that index `need` fits, moving hash entries that now belong in it */
static void agrow(Table *t, int need) {
    int na = t->asize ? t->asize : 4;
    while (na <= need) na *= 2;
    Value *a = (Value *)realloc(t->arr, (size_t)na * sizeof(Value));
    for (int i = t->asize; i < na; i++) a[i] = NILV;
    gc_account((long)(na - t->asize) * (long)sizeof(Value));
    int old = t->asize; t->arr = a; t->asize = na;
    if (t->used) {
        for (int i = 0; i < t->cap; i++) {
            Node *n = &t->node[i]; int ik;
            if (n->v.t != T_NIL && (ik = intkey(n->k)) >= old && ik < na) { a[ik] = n->v; n->v = NILV; }
        }
    }
    /* keep the invariant: the key equal to asize must not stay in the hash */
    while (t->asize > 0 && t->used) {
        Node *n = tfind(t, vnum(t->asize));
        if (!n || n->v.t == T_NIL) break;
        agrow(t, t->asize);
    }
}
void table_set(VM *L, Table *t, Value k, Value v) {
    if (k.t == T_NIL) vm_error(L, "table index is nil");
    if (t->icase && k.t == T_STR && table_get(t, k).t == T_NIL) t->icase_dirty = 1;   /* a NEW key: rebuild the lowercase index before its next use (updates of existing keys, like gUpdateCnt every tick, change nothing) */
    if (k.t == T_NUM && k.v.n != k.v.n) vm_error(L, "table index is NaN");
    if (G.state == GCS_PROPAGATE && t->gc.marked == GC_BLACK) { gc_markvalue(k); gc_markvalue(v); }   /* forward barrier: a black table must not point at white */
    int i = intkey(k);
    if (i >= 0) {
        if (i < t->asize) { t->arr[i] = v; return; }
        if (i == t->asize && v.t != T_NIL) { agrow(t, i); t->arr[i] = v; return; }
    }
    hset(L, t, k, v);
}
void table_sets(VM *L, Table *t, const char *k, Value v) { table_set(L, t, vstr(vm_cstr(k)), v); }
/* element count for the 0-based dialect: an explicit numeric "n" field wins (5.0's getn convention, used by
 * vararg tables); otherwise a border j with t[j-1] ~= nil and t[j] == nil, found by binary search. */
int table_len(Table *t) {
    const Value *nf = tget_str(t, S_n);
    if (nf && nf->t == T_NUM) return (int)nf->v.n;
    int n = t->asize;
    if (n == 0 || t->arr[0].t == T_NIL) return 0;
    if (t->arr[n - 1].t != T_NIL) return n;          /* t[asize] is never in the hash (invariant) */
    int lo = 0, hi = n - 1;                          /* arr[lo] set, arr[hi] nil */
    while (hi - lo > 1) { int m = (lo + hi) / 2; if (t->arr[m].t == T_NIL) hi = m; else lo = m; }
    return hi;
}
/* traversal: array part in index order, then the hash part */
int table_next(Table *t, Value key, Value *ok, Value *ov) {
    int i = 0, h = 0;
    if (key.t != T_NIL) {
        int ik = intkey(key);
        if (ik >= 0 && ik < t->asize) i = ik + 1;
        else { Node *n = tfind(t, key); if (!n) return -1; i = t->asize; h = (int)(n - t->node) + 1; }
    }
    for (; i < t->asize; i++)
        if (t->arr[i].t != T_NIL) { *ok = vnum(i); *ov = t->arr[i]; return 1; }
    for (; h < t->cap; h++)
        if (t->node[h].k.t != T_NIL && t->node[h].v.t != T_NIL) { *ok = t->node[h].k; *ov = t->node[h].v; return 1; }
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
/* string -> number as Lua 5.0's luaO_str2d: decimal or 0x hex, surrounding whitespace allowed */
static int str2d(const char *s, double *out) {
    char *e; double d = strtod(s, &e);
    if (e == s) return 0;
    if (*e == 'x' || *e == 'X') d = (double)strtoul(s, &e, 16);
    while (isspace((unsigned char)*e)) e++;
    if (*e != 0) return 0;
    *out = d; return 1;
}
static int tonum(Value v, double *out) {
    if (v.t == T_NUM) { *out = v.v.n; return 1; }
    if (v.t == T_STR) return str2d(v.v.s->s, out);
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
    if (L->depth > 0) {     /* a re-raise with no frames (on the way out of a pcall) keeps the trace of the original error */
        int o = 0; L->errtrace[0] = 0;
        for (int d = L->depth - 1; d >= 0 && o < (int)sizeof L->errtrace - 80; d--) {
            Frame *f = &L->fr[d];
            if (!f->p) continue;
            int idx = (int)(f->pc - f->p->code) - 1; if (idx < 0) idx = 0;
            int line = (f->p->line && idx < f->p->nline) ? f->p->line[idx] : 0;
            const char *src = f->p->src ? f->p->src->s : "?"; if (*src == '@') src++;
            o += snprintf(L->errtrace + o, sizeof L->errtrace - (size_t)o, "%s%s:%d", o ? " <- " : "", src, line);
        }
    }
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
static void spell_note(const char *s, size_t len);
static Str *rs(Rd *r) {
    uint32_t n = ru(r); if (n == 0) return NULL; need(r, n);
    Str *s = vm_str((const char *)r->d + r->p, n - 1); r->p += n; return s;
}
static Proto *rfunc(Rd *r, Str *parent) {
    Proto *p = vm_newproto();
    p->src = rs(r); if (!p->src) p->src = parent; p->linedefined = ri(r); ri(r);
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
        case 5: { Str *s = rs(r); p->k[i] = vstr(s ? s : vm_cstr("")); if (s) spell_note(s->s, (size_t)s->len); break; }
        default: vm_error(r->L, "bad constant tag %d", t);
        }
    }
    n = ri(r); p->nproto = n; p->p = (Proto **)calloc((size_t)n + 1, sizeof(Proto *));
    for (int i = 0; i < n; i++) p->p[i] = rfunc(r, p->src);
    n = ri(r); p->ncode = n; p->code = (uint32_t *)malloc((size_t)(n + 1) * 4);
    for (int i = 0; i < n; i++) p->code[i] = ru(r);
    gc_account((long)(proto_bytes(p) - sizeof(Proto)));
    return p;
}
Proto *vm_load(VM *L, const uint8_t *data, size_t len) {
    Rd r = {data, len, 0, L};
    static const uint8_t hdr[15] = {0x1b, 'L', 'u', 'a', 0x56, 1, 1, 4, 4, 4, 6, 8, 9, 9, 8};
    if (len < 23 || memcmp(data, hdr, 15) != 0) vm_error(L, "not a PopCap Lua bytecode file");
    r.p = 23;
    return rfunc(&r, NULL);
}
Proto *vm_newproto(void) { return (Proto *)gc_new(sizeof(Proto), GCT_PROTO); }
Closure *vm_closure(Proto *p) {
    Closure *c = (Closure *)gc_new(sizeof(Closure), GCT_CLOSURE);
    c->p = p; c->nup = p->nups; c->up = (UpVal **)calloc((size_t)p->nups + 1, sizeof(UpVal *));
    gc_account((long)((size_t)(p->nups + 1) * sizeof(UpVal *)));
    return c;
}

/* ------------------------------------------------------------- upvalues */
static UpVal *findupval(VM *L, Value *level) {
    UpVal **pp = &L->openup, *p;
    while ((p = *pp) != NULL && p->v >= level) { if (p->v == level) return p; pp = &p->next; }
    UpVal *uv = (UpVal *)gc_new(sizeof(UpVal), GCT_UPVAL);
    uv->v = level; uv->next = *pp; *pp = uv;
    return uv;
}
static void closeupvals(VM *L, Value *level) {
    UpVal *uv;
    while ((uv = L->openup) != NULL && uv->v >= level) { uv->closed = *uv->v; uv->v = &uv->closed; L->openup = uv->next; gc_barrier(&uv->gc, uv->closed); }   /* the stack slot it pointed at is about to die */
}

/* ------------------------------------------------------------ metatables */
static Value gettm(Table *mt, Str *name) { const Value *v = mt ? tget_str(mt, name) : NULL; return v ? *v : NILV; }
/* safe scratch area above both L->top and the running frame's registers */
static Value *scratch(VM *L) {
    Value *lim = L->depth ? L->fr[L->depth - 1].limit : L->stack;
    Value *f = L->top > lim ? L->top : lim;
    touch(L, f + 8);                      /* callers write a few slots from f before calling */
    return f;
}

/* setprot(t, "...i..."): string keys of t are found case-insensitively when the exact key is missing.
 * Flags with 'i': "li" (_G, main.lua), "lid" and "lidw" (constant tables such as ORIGINAL_LETTER_BONUSES).
 * Evidence (docs/natives.md): the shipped scripts read gTileOverlayPAMS, gEffectPAMS, gTIleWidth and gUpdatecnt,
 * which are only ever written as gTileOverlayPAMs, gEffectPAMs, gTileWidth, gUpdateCnt; four effects do it in
 * LoadResources, which runs at every start, so the original must have resolved them. Only _G gets "i"
 * Reads only: no global is written under two spellings.
 * The lowercase index is rebuilt after any string-key write to the table (table_set sets icase_dirty).
 * TODO(verify) the exact rule. */
/* Names the shipped scripts spell two ways (mAltarPAMs / mAltarPAMS, mAnimId / mAnimID, mStageNum / mStagenum, ...): collected from the string
 * constants of every loaded chunk. A read of such a name that finds nothing retries ignoring case (icase_get), on any table. Evidence: Book:Init
 * creates self.mAltarPAMs but reads and fills self.mAltarPAMS on every start, and the book's altar fire works in the shipped game, so the original
 * resolved it; the same for the mAnimID read in PAMAnimator:Clone (docs/pam_natives.md), and `sa.my` for mY in CreatureBaseClass (a status icon replacing
 * another keeps its row: Book 3's first enemy, found on the Vita). Only names that occur in two spellings are affected, only
 * on a miss. setprot(t, "...i...") tables (the globals) keep their wider rule. TODO(verify) the original's exact rule (whole-table case-insensitivity?). */
typedef struct { char *low, *first; int collide, mixed; } Spell;
static Spell *spell_tab; static int spell_cap, spell_n;
static uint32_t spell_hash(const char *s) { uint32_t h = 2166136261u; for (; *s; s++) { h ^= (uint8_t)tolower((unsigned char)*s); h *= 16777619u; } return h; }
static char *spell_dup(const char *s) { size_t n = strlen(s) + 1; char *d = (char *)malloc(n); if (d) memcpy(d, s, n); return d; }
static Spell *spell_find(const char *low) {
    if (!spell_cap) return NULL;
    uint32_t m = (uint32_t)spell_cap - 1, i = spell_hash(low) & m;
    while (spell_tab[i].low) { if (strcmp(spell_tab[i].low, low) == 0) return &spell_tab[i]; i = (i + 1) & m; }
    return NULL;
}
static void spell_note(const char *s, size_t len) {
    if (len < 2 || len > 60 || !(isalpha((unsigned char)s[0]) || s[0] == '_')) return;   /* 2: CreatureBaseClass copies a replaced status icon's row as `sa.my` (written mY) */
    char low[64]; int upper = 0, lower = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '_')) return;                 /* identifier-like only (no text, no words with spaces) */
        if (isupper(c)) upper = 1; else if (islower(c)) lower = 1;
        low[i] = (char)tolower(c);
    }
    low[len] = 0;
    int mixed = upper && lower;                                /* two spellings count as a collision only if one of them has mixed case (words like "awful"/"AWFUL" are not names) */
    Spell *e = spell_find(low);
    if (e) {
        if (mixed) e->mixed = 1;
        if (e->mixed && strcmp(e->first, s) != 0 && !e->collide) {
            e->collide = 1;                                    /* a name just became two-spelled: forget every string's cached answer (rare: only while scripts load) */
            for (int b = 0; b < STRTAB; b++) for (Str *x = strtab[b]; x; x = x->next) x->ci = 0;
        }
        return;
    }
    if ((spell_n + 1) * 2 > spell_cap) {
        int nc = spell_cap ? spell_cap * 2 : 1024; Spell *nt = (Spell *)calloc((size_t)nc, sizeof *nt);
        for (int i = 0; i < spell_cap; i++) if (spell_tab[i].low) {
            uint32_t m = (uint32_t)nc - 1, j = spell_hash(spell_tab[i].low) & m;
            while (nt[j].low) j = (j + 1) & m;
            nt[j] = spell_tab[i];
        }
        free(spell_tab); spell_tab = nt; spell_cap = nc;
    }
    uint32_t m = (uint32_t)spell_cap - 1, j = spell_hash(low) & m;
    while (spell_tab[j].low) j = (j + 1) & m;
    spell_tab[j].low = spell_dup(low); spell_tab[j].first = spell_dup(s); spell_tab[j].collide = 0; spell_tab[j].mixed = mixed; spell_n++;
}
static int spell_collides(const Str *k) {
    if (!spell_n || k->len < 2 || k->len > 60) return 0;
    char low[64];
    for (int i = 0; i <= k->len; i++) low[i] = (char)tolower((unsigned char)k->s[i]);
    Spell *e = spell_find(low);
    return e && e->collide;
}
/* the same answer, remembered in the string (ci: 0 = not asked yet, 1 = no, 2 = yes): the lowercase copy and its hash were computed on every missed lookup */
static inline int str_collides(Str *k) { if (!k->ci) k->ci = spell_collides(k) ? 2 : 1; return k->ci == 2; }
static VMStats g_stats;
VMStats vm_stats(void) { return g_stats; }
void vm_stats_reset(void) { memset(&g_stats, 0, sizeof g_stats); }
static Value icase_get(VM *L, Table *t, Str *key) {
    g_stats.icase_calls++;
    if (t->cap <= 256) {      /* object-sized table (setprot(obj) objects): a scan is cheaper than keeping a lowercase index */
        g_stats.icase_scan_nodes += (unsigned long)t->cap;
        for (int i = 0; i < t->cap; i++) {
            Node *n = &t->node[i];
            if (n->k.t == T_STR && n->k.v.s->len == key->len && n->v.t != T_NIL && strcasecmp(n->k.v.s->s, key->s) == 0) { g_stats.icase_found++; return n->v; }
        }
        return NILV;
    }
    Value maps = table_gets(L->registry, "__icase_maps");      /* table -> its lowercase index (a few tables only) */
    if (maps.t != T_TABLE) { maps = vtab(vm_newtable()); table_sets(L, L->registry, "__icase_maps", maps); }
    Value mv = table_get(maps.v.h, vtab(t));
    Table *map;
    if (mv.t != T_TABLE || t->icase_dirty) {
        g_stats.icase_map_builds++;
        map = vm_newtable();
        table_set(L, maps.v.h, vtab(t), vtab(map));
        Value k = NILV, ok, ov;
        char low[256];
        while (table_next(t, k, &ok, &ov)) {
            k = ok;
            if (ok.t != T_STR || ok.v.s->len >= (int)sizeof low) continue;
            for (int i = 0; i <= ok.v.s->len; i++) low[i] = (char)tolower((unsigned char)ok.v.s->s[i]);
            if (table_gets(map, low).t == T_NIL) table_sets(L, map, low, ok);
        }
        t->icase_dirty = 0;
    } else map = mv.v.h;
    char low[256];
    if (key->len >= (int)sizeof low) return NILV;
    for (int i = 0; i <= key->len; i++) low[i] = (char)tolower((unsigned char)key->s[i]);
    Value real = table_gets(map, low);
    return real.t == T_STR ? table_get(t, real) : NILV;
}

Value (*vm_global_miss)(VM *L, Str *name);
static Value vm_index_gen(VM *L, Value obj, Value key);
/* table[string]: own field, then the case fallback, then the __index chain while it consists of tables (the scripts' class pattern). Anything else: vm_index_gen. */
static inline Value vm_index(VM *L, Value obj, Value key) {
    if (obj.t == T_TABLE && key.t == T_STR) {
        Table *t = obj.v.h; Str *s = key.v.s;
        for (int loop = 0; loop < 100; loop++) {
            const Value *p = tget_str(t, s);
            if (p && p->t != T_NIL) return *p;
            if ((t->icase && t != L->globals) || str_collides(s)) { Value v = icase_get(L, t, s); if (v.t != T_NIL) return v; }
            if (t == L->globals && vm_global_miss) { Value v = vm_global_miss(L, s); if (v.t != T_NIL) return v; }
            if (!t->meta) return NILV;
            p = tget_str(t->meta, S_index);
            if (!p || p->t == T_NIL) return NILV;
            if (p->t != T_TABLE) break;                        /* a function handler (or an error): the general path repeats this table's lookup and goes on */
            t = p->v.h;
        }
        obj = vtab(t);
    }
    return vm_index_gen(L, obj, key);
}
static Value vm_index_gen(VM *L, Value obj, Value key) {
    for (int loop = 0; loop < 100; loop++) {
        Value h;
        if (obj.t == T_TABLE) {
            Value v = table_get(obj.v.h, key);
            if (v.t != T_NIL) return v;
            if (key.t == T_STR && ((obj.v.h->icase && obj.v.h != L->globals) || str_collides(key.v.s))) { v = icase_get(L, obj.v.h, key.v.s); if (v.t != T_NIL) return v; }
            h = gettm(obj.v.h->meta, S_index);
            if (h.t == T_NIL) return NILV;
        } else if (obj.t == T_STR) {
            Value st = table_get(L->globals, vstr(S_string));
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
static void vm_setindex_gen(VM *L, Value obj, Value key, Value val);
/* table[string] = v where the field already holds a value: overwrite the slot (what table_set would do after two more lookups). Everything else: vm_setindex_gen. */
static inline void vm_setindex(VM *L, Value obj, Value key, Value val) {
    if (obj.t == T_TABLE && key.t == T_STR) {
        Value *p = tget_str(obj.v.h, key.v.s);
        if (p && p->t != T_NIL) { gc_barrier(&obj.v.h->gc, val); *p = val; return; }
    }
    vm_setindex_gen(L, obj, key, val);
}
static void vm_setindex_gen(VM *L, Value obj, Value key, Value val) {
    for (int loop = 0; loop < 100; loop++) {
        Value h;
        if (obj.t == T_TABLE) {
            Table *t = obj.v.h;
            if (t->meta == NULL || table_get(t, key).t != T_NIL) { table_set(L, t, key, val); return; }
            h = gettm(t->meta, S_newindex);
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

/* SETMEMBER target. A bare name assigned inside a method is a field of self (537 names in the scripts) or a
 * global (10 names: gApp, gCApp, gBattleEngine, CHEATED, ...). The original engine's rule is unknown and
 * cannot be "self has a live value" alone: 60 members (mEnemyPtr, mWinner, ...) are initialised to nil
 * before their first bare assignment, and gApp/gCApp are "declared" as nil globals. So: a live value on
 * self wins, then a live global, then PopCap's naming convention (m + uppercase = member). This matches
 * every SETMEMBER name in the 621 scripts. TODO(verify) against the engine. */
static int member_is_self(VM *L, Value self, Value key) {
    if (self.t != T_TABLE || key.t != T_STR) return 0;
    if (vm_index(L, self, key).t != T_NIL) return 1;
    if (table_get(L->globals, key).t != T_NIL) return 0;
    const char *s = key.v.s->s;
    return s[0] == 'm' && s[1] >= 'A' && s[1] <= 'Z';
}

/* public forms of the two lookups (for C fast paths that must behave exactly like the bytecode): GETTABLE and GETMEMBER (op 42) */
Value vm_gettable(VM *L, Value obj, Value key) { return vm_index(L, obj, key); }
Value vm_getmember(VM *L, Value self, Value key) { Value v = vm_index(L, self, key); return v.t != T_NIL ? v : vm_index(L, vtab(L->globals), key); }
void vm_setmember(VM *L, Value self, Value key, Value v) {   /* op 41 */
    if (self.t == T_TABLE && key.t == T_STR) { Value *slot = tget_str(self.v.h, key.v.s); if (slot && slot->t != T_NIL) { gc_barrier(&self.v.h->gc, v); *slot = v; return; } }
    if (member_is_self(L, self, key)) vm_setindex(L, self, key, v); else vm_setindex(L, vtab(L->globals), key, v);
}
Value *vm_rawslot(Table *t, Str *key) { Value *p = tget_str(t, key); return p && p->t != T_NIL ? p : NULL; }

static int rawequal(Value a, Value b) { return keyeq(a, b); }
static int isfalse(Value v) { return v.t == T_NIL || (v.t == T_BOOL && !v.v.b); }

/* ------------------------------------------------------------------ call */
static int luaV_exec_inner(VM *L, Closure *cl, Value *base, int nargs);
int vm_prof_on;
double vm_slow_native_s;
void (*vm_slow_native_cb)(VM *L, CFn f, double seconds);
static Proto *prof_cur; static double prof_last_t; static unsigned long long prof_last_i;
static void prof_flush(VM *L) {
    double t = vm_gc_clock ? vm_gc_clock() : 0;
    if (prof_cur) { prof_cur->prof_time += t - prof_last_t; prof_cur->prof_insn += L->insn_count - prof_last_i; }
    prof_last_t = t; prof_last_i = L->insn_count;
}
static int luaV_exec(VM *L, Closure *cl, Value *base, int nargs) {
    if (!vm_prof_on) return luaV_exec_inner(L, cl, base, nargs);
    Proto *caller = prof_cur;
    prof_flush(L);
    prof_cur = cl->p; cl->p->prof_calls++;
    int r = luaV_exec_inner(L, cl, base, nargs);
    prof_flush(L);
    prof_cur = caller;
    return r;
}

int vm_call(VM *L, Value *f, int nargs) {
    touch(L, f + 2 + nargs);
    if (f->t == T_TABLE) {
        Value h = gettm(f->v.h->meta, S_call);
        if (h.t == T_NIL) vm_error(L, "attempt to call a table value");
        memmove(f + 2, f + 1, (size_t)nargs * sizeof(Value)); f[1] = f[0]; f[0] = h; nargs++;
    }
    if (f->t == T_LFUNC) return luaV_exec(L, f->v.c, f + 1, nargs);
    if (f->t == T_CFUNC) {
        L->top = f + 1 + nargs;
        int timed = vm_gc_clock && (vm_prof_on || vm_slow_native_s > 0);
        double nt0 = timed ? vm_gc_clock() : 0;
        CFn fn = f->v.f;
        int n = fn(L, f + 1, nargs);
        g_stats.native_calls++;
        if (timed) {
            double dt = vm_gc_clock() - nt0;
            if (vm_prof_on) g_stats.native_s += dt;
            if (vm_slow_native_s > 0 && dt > vm_slow_native_s && vm_slow_native_cb) vm_slow_native_cb(L, fn, dt);
        }
        touch(L, f + n);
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
    if (vm_prof_on) { prof_cur = NULL; prof_last_i = L->insn_count; }   /* an error skipped the exits: attribution restarts */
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

static int luaV_exec_inner(VM *L, Closure *cl, Value *base, int nargs) {
    Proto *p = cl->p;
    Value *k = p->k;
    const uint32_t *pc = p->code;
    int i;
    if (L->depth >= MAXFR - 1) vm_error(L, "stack overflow (call depth)");
    if (base + p->maxstack + 64 >= L->stack + STACKSZ) vm_error(L, "stack overflow");
    Frame *const fr = &L->fr[L->depth];
    fr->cl = cl; fr->p = p; fr->pc = pc; fr->limit = base + p->maxstack; L->depth++;
    touch(L, base + p->maxstack);
    if (p->is_vararg) {
        Table *arg = vm_newtable();
        int extra = nargs > p->np ? nargs - p->np : 0;
        for (i = 0; i < extra; i++) table_set(L, arg, vnum(i), base[p->np + i]);     /* 0-based: arg[0] */
        table_sets(L, arg, "n", vnum(extra));
        for (i = nargs; i < p->np; i++) base[i] = NILV;
        base[p->np] = vtab(arg);
    } else for (i = nargs; i < p->np; i++) base[i] = NILV;

    for (;;) {
        uint32_t ins = *pc++;
        fr->pc = pc;                                     /* for error messages, debug.getinfo and the collector's event records */
        L->insn_count++;
        Value *ra = base + GA(ins);
        switch (ins & 63) {
        case 0: *ra = base[GB(ins)]; break;                                  /* MOVE */
        case 1: *ra = k[GBX(ins)]; break;                                    /* LOADK */
        case 2: *ra = vbool(GB(ins)); if (GC(ins)) pc++; break;              /* LOADBOOL */
        case 3: { int b = GB(ins); for (Value *q = ra; q <= base + b; q++) *q = NILV; break; } /* LOADNIL */
        case 4: *ra = *cl->up[GB(ins)]->v; break;                            /* GETUPVAL */
        case 5: *ra = vm_index(L, vtab(L->globals), k[GBX(ins)]); break;    /* GETGLOBAL */
        case 6: { Value key = *RKC(ins); *ra = vm_index(L, base[GB(ins)], key); break; } /* GETTABLE */
        case 36: {                                                            /* GETTABLE_K / static call */
            /* Always emitted just before a call to R(A), right after a MOVE that staged the first argument.
             * When that MOVE targeted A+2 (3255 of 3341 sites: `T.f(x, ...)`), the compiler reserved A..A+1
             * as for SELF and this op moves the staged argument down into A+1. When it targeted A+1
             * (`X.base.F(self, ...)`, the other 86) the argument is already in place. Derived from the
             * callees' use of their first parameter; see docs/opcodes.md. TODO(verify) against the engine. */
            Value key = *RKC(ins);
            int pre = (pc - 2 >= p->code) ? (int)pc[-2] : -1;
            *ra = vm_index(L, base[GB(ins)], key);
            if (pre != -1 && (pre & 63) == 0 && GA((uint32_t)pre) == GA(ins) + 2) ra[1] = ra[2];
            break;
        }
        case 7: case 37: case 39: vm_setindex(L, vtab(L->globals), k[GBX(ins)], *ra); break;  /* SETGLOBAL; 37 = the second form for ALLCAPS names (WORD_MASTER_TT = 0) */
        case 8: { UpVal *uv = cl->up[GB(ins)]; *uv->v = *ra; gc_barrier(&uv->gc, *ra); break; }   /* SETUPVAL */
        case 9: case 38: case 40: { Value key = *RKB(ins), val = *RKC(ins); vm_setindex(L, *ra, key, val); break; } /* SETTABLE */
        case 10: *ra = vtab(newtable_at(p, (int)(pc - 1 - p->code))); GC_STEP(L); break;   /* NEWTABLE (safepoint; size hint per site) */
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
            *ra = vstr(vm_str(buf, total)); free(buf);
            GC_STEP(L);                                   /* safepoint */
            break;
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
            GC_STEP(L);                                   /* safepoint: args are below L->top */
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
            if (ra->t == T_TABLE) { ra[1] = *ra; *ra = table_get(L->globals, vstr(S_next)); }
            pc += GSBX(ins); break;
        case 31: {                                                            /* TFORLOOP */
            /* Lua 5.0: R(A+2..A+2+C) := R(A)(R(A+1), R(A+2)); C+1 loop variables, R(A+2) is also the control */
            int nvar = (int)GC(ins) + 1;
            Value *cb = ra + nvar + 2;
            cb[0] = ra[0]; cb[1] = ra[1]; cb[2] = ra[2];
            L->top = cb + 3;
            int nres = vm_call(L, cb, 2);
            for (i = 0; i < nvar; i++) ra[2 + i] = i < nres ? cb[i] : NILV;
            if (ra[2].t == T_NIL) pc++; else pc += GSBX(*pc) + 1;
            GC_STEP(L);                                   /* safepoint (iterators allocate) */
            break;
        }
        case 33: case 34: {                                                   /* SETLIST SETLISTO */
            int bx = (int)GBX(ins), n;
            if ((ins & 63) == 33) n = bx % 32 + 1; else n = (int)(L->top - ra) - 1;
            int off = bx - bx % 32;
            for (i = 1; i <= n; i++) table_set(L, ra->v.h, vnum(off + i - 1), ra[i]);   /* 0-based constructors */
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
            ra->t = T_LFUNC; ra->v.c = nc;
            GC_STEP(L);                                   /* safepoint */
            break;
        }
        /* --- LuaPlus extensions: member access relative to `self` (R0) --- */
        case 41: {                                                            /* SETMEMBER (bare name in a method) */
            Value key = k[GBX(ins)];
            if (base[0].t == T_TABLE && key.t == T_STR) {                     /* a live field of self: member_is_self would say yes and vm_setindex would overwrite it */
                Value *slot = tget_str(base[0].v.h, key.v.s);
                if (slot && slot->t != T_NIL) { gc_barrier(&base[0].v.h->gc, *ra); *slot = *ra; break; }
            }
            if (member_is_self(L, base[0], key)) vm_setindex(L, base[0], key, *ra);
            else vm_setindex(L, vtab(L->globals), key, *ra);
            break;
        }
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
static int b_type(VM *L, Value *a, int n) { if (!n) vm_error(L, "bad argument to type"); return vm_ret(L, vstr(vm_cstr(a[0].t == T_NOSELF ? "nil" : (a[0].t == T_TABLE && a[0].v.h->udata) ? "userdata" : vm_typename(a[0].t)))); }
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
    L->rbuf[0] = table_get(L->globals, vstr(S_next)); L->rbuf[1] = a[0]; L->rbuf[2] = NILV; return 3;
}
static int ipairs_aux(VM *L, Value *a, int n) {
    (void)n; double i = a[1].v.n + 1; Value v = table_get(a[0].v.h, vnum(i));   /* starts at 0 (control -1) */
    if (v.t == T_NIL) return vm_ret(L, NILV);
    L->rbuf[0] = vnum(i); L->rbuf[1] = v; return 2;
}
static int b_ipairs(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'ipairs' (table expected)");
    L->rbuf[0] = vcf(ipairs_aux); L->rbuf[1] = a[0]; L->rbuf[2] = vnum(-1); return 3;
}
static int b_rawget(VM *L, Value *a, int n) { (void)n; return vm_ret(L, table_get(a[0].v.h, a[1])); }
static int b_rawset(VM *L, Value *a, int n) { (void)n; table_set(L, a[0].v.h, a[1], a[2]); return vm_ret(L, a[0]); }
static int b_rawequal(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vbool(rawequal(a[0], a[1]))); }
static int b_setmetatable(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'setmetatable' (table expected)");
    vm_setmeta(a[0].v.h, (n > 1 && a[1].t == T_TABLE) ? a[1].v.h : NULL);
    return vm_ret(L, a[0]);
}
static int b_getmetatable(VM *L, Value *a, int n) {
    if (n >= 1 && a[0].t == T_TABLE && a[0].v.h->meta) return vm_ret(L, vtab(a[0].v.h->meta));
    return vm_ret(L, NILV);
}
static int b_unpack(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to 'unpack' (table expected)");
    int cnt = table_len(a[0].v.h); if (cnt >= RBUF) vm_error(L, "too many results to unpack");
    for (int i = 0; i < cnt; i++) L->rbuf[i] = table_get(a[0].v.h, vnum(i));   /* 0-based */
    return cnt;
}
static int b_error(VM *L, Value *a, int n) { char b[64]; vm_error(L, "%s", n ? vm_tostr(L, a[0], b, sizeof b) : "error"); return 0; }
static int b_assert(VM *L, Value *a, int n) {
    if (n < 1 || isfalse(a[0])) { char b[64]; vm_error(L, "%s", n > 1 ? vm_tostr(L, a[1], b, sizeof b) : "assertion failed!"); }
    L->nret = n; for (int i = 0; i < n; i++) L->rbuf[i] = a[i]; return n;
}
static int b_pcall(VM *L, Value *a, int n) {
    if (n < 1) vm_error(L, "bad argument #1 to 'pcall'");
    Value *f = L->top; touch(L, f + n); for (int i = 0; i < n; i++) f[i] = a[i]; L->top = f + n;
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
const char *vm_searchpath[VM_MAXSEARCH] = {"", "common/", NULL};   /* prefixes relative to vm_script_root */
const char *vm_write_root = NULL;                                   /* io.open(..., "w") base; NULL = script root */

static void normpath(char *dst, size_t dsz, const char *src) {
    snprintf(dst, dsz, "%s", src);
    for (char *c = dst; *c; c++) if (*c == '\\') *c = '/';
}
unsigned char *(*vm_read_hook)(const char *rel, size_t *len) = NULL;

static unsigned char *read_all(FILE *fp, size_t *len) {
    unsigned char *buf = NULL; long sz;
    if (fseek(fp, 0, SEEK_END) == 0 && (sz = ftell(fp)) >= 0 && fseek(fp, 0, SEEK_SET) == 0 &&
        (buf = (unsigned char *)malloc((size_t)sz + 1)) != NULL) {
        if (fread(buf, 1, (size_t)sz, fp) == (size_t)sz) { buf[sz] = 0; *len = (size_t)sz; }
        else { free(buf); buf = NULL; }
    }
    fclose(fp);
    return buf;
}
unsigned char *vm_readfile(const char *rel, size_t *len) {
    size_t dummy; if (!len) len = &dummy;
    if (vm_read_hook) return vm_read_hook(rel, len);
    char path[1200]; snprintf(path, sizeof path, "%s/%s", vm_script_root, rel);
    FILE *fp = fopen_ci(path);
    return fp ? read_all(fp, len) : NULL;
}
/* rel is relative to vm_script_root; also try REL.luc and REL.lua -> REL.luc (the pak holds compiled .luc) */
static unsigned char *try_open(const char *rel, size_t *len) {
    char path[1200]; unsigned char *b; size_t nl = strlen(rel);
    if ((b = vm_readfile(rel, len))) return b;
    snprintf(path, sizeof path, "%s.luc", rel); if ((b = vm_readfile(path, len))) return b;
    if (nl > 4 && strcmp(rel + nl - 4, ".lua") == 0) {
        snprintf(path, sizeof path, "%.*sc", (int)(nl - 1), rel);
        if ((b = vm_readfile(path, len))) return b;
    }
    return NULL;
}
static unsigned char *open_script(const char *norm, size_t *len) {
    char rel[1200];
    for (int s = 0; s < VM_MAXSEARCH && vm_searchpath[s]; s++) {
        snprintf(rel, sizeof rel, "%s%s", vm_searchpath[s], norm);
        unsigned char *b = try_open(rel, len); if (b) return b;
    }
    return NULL;
}
/* takes ownership of buf */
static Proto *load_buf(VM *L, unsigned char *buf, size_t sz) {
    jmp_buf jb, *old = L->errjmp; L->errjmp = &jb;
    if (setjmp(jb)) { L->errjmp = old; free(buf); if (old) longjmp(*old, 1); abort(); }
    Proto *p = vm_load(L, buf, sz);
    L->errjmp = old; free(buf); return p;
}
/* run proto p with nargs arguments taken from args; results land in L->rbuf, count returned */
static int run_proto(VM *L, Proto *p, Value *args, int nargs) {
    Value *f = scratch(L), *old = L->top;
    touch(L, f + 1 + nargs);
    f->t = T_LFUNC; f->v.c = vm_closure(p);
    for (int i = 0; i < nargs; i++) f[1 + i] = args[i];
    L->top = f + 1 + nargs;
    int r = vm_call(L, f, nargs);
    if (r > RBUF) r = RBUF;
    for (int i = 0; i < r; i++) L->rbuf[i] = f[i];
    L->top = old; return r;
}
static int b_dofile(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to `dofile' (string expected)");
    char norm[800]; normpath(norm, sizeof norm, a[0].v.s->s);
    size_t len; unsigned char *buf = open_script(norm, &len);
    if (!buf) vm_error(L, "cannot open %s", norm);
    return run_proto(L, load_buf(L, buf, len), NULL, 0);
}
/* require as in Lua 5.0: _LOADED[name] caches the result; the file is found through the templates in the
 * global LUA_PATH (main.lua sets "scripts/?;?;../LuaApp/scripts/?"), then through vm_searchpath. */
static int b_require(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to `require' (string expected)");
    Value lv = table_gets(L->globals, "_LOADED");
    if (lv.t != T_TABLE) { lv = vtab(vm_newtable()); table_sets(L, L->globals, "_LOADED", lv); }
    Value cached = table_get(lv.v.h, a[0]);
    if (!isfalse(cached)) return vm_ret(L, cached);
    char norm[800]; normpath(norm, sizeof norm, a[0].v.s->s);
    unsigned char *buf = NULL; size_t len = 0;
    Value pv = table_gets(L->globals, "LUA_PATH");
    if (pv.t == T_STR) {
        const char *t = pv.v.s->s;
        while (*t && !buf) {
            const char *e = strchr(t, ';'); size_t tl = e ? (size_t)(e - t) : strlen(t);
            char tmpl[600], cand[1200]; size_t o = 0;
            snprintf(tmpl, sizeof tmpl, "%.*s", (int)tl, t);
            for (const char *q = tmpl; *q && o < sizeof cand - 1; q++) {
                if (*q == '?') { size_t nl = strlen(norm); if (o + nl >= sizeof cand) break; memcpy(cand + o, norm, nl); o += nl; }
                else cand[o++] = *q;
            }
            cand[o] = 0; for (char *c = cand; *c; c++) if (*c == '\\') *c = '/';
            if (strncmp(cand, "../", 3) != 0) buf = try_open(cand, &len);
            t = e ? e + 1 : t + tl;
        }
    }
    if (!buf) buf = open_script(norm, &len);
    if (!buf) vm_error(L, "could not load package `%s'", norm);
    Proto *p = load_buf(L, buf, len);
    table_set(L, lv.v.h, a[0], vbool(1));
    Value name = a[0];
    int r = run_proto(L, p, &name, 1);
    if (r > 0 && L->rbuf[0].t != T_NIL) table_set(L, lv.v.h, name, L->rbuf[0]);
    return vm_ret(L, table_get(lv.v.h, name));
}
/* loadstring(s [, chunkname]): bytecode chunks are loaded as-is; source goes through the subset compiler
 * in lcompile.c (the only source the game generates). Returns nil, message on failure. */
static int b_loadstring(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to `loadstring' (string expected)");
    Str *s = a[0].v.s; Proto *p;
    if (s->len > 4 && memcmp(s->s, "\033Lua", 4) == 0) p = vm_load(L, (const uint8_t *)s->s, (size_t)s->len);
    else {
        char err[300], cname[200];
        snprintf(cname, sizeof cname, "%s", n > 1 && a[1].t == T_STR ? a[1].v.s->s : s->s);   /* 5.0: chunk name = source */
        p = vm_compile(L, s->s, (size_t)s->len, cname, err, sizeof err);
        if (!p) { L->rbuf[0] = NILV; L->rbuf[1] = vstr(vm_cstr(err)); return 2; }
    }
    Value f; f.t = T_LFUNC; f.v.c = vm_closure(p);
    return vm_ret(L, f);
}
/* getclass(name): returns the class table a script defined as global `name` (each class file does
 * `X.base = getclass("Base"); setmetatable(X, X.base.mt)`). All 11 base classes asked for are script
 * globals. Scripts are loaded in directory order by main.lua, so a derived class can come before its
 * base: if the global is missing, load "name.lua" through the search path first. TODO(verify) whether
 * the engine loads on demand or relies on load order. */
static int b_getclass(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to `getclass' (string expected)");
    Value c = table_get(L->globals, a[0]);
    if (c.t != T_TABLE) {
        char rel[300]; snprintf(rel, sizeof rel, "%s.lua", a[0].v.s->s);
        size_t len; unsigned char *buf = open_script(rel, &len);
        if (buf) { run_proto(L, load_buf(L, buf, len), NULL, 0); c = table_get(L->globals, a[0]); }
    }
    if (c.t != T_TABLE) vm_error(L, "getclass: unknown class `%s'", a[0].v.s->s);
    return vm_ret(L, c);
}
/* setprot(t [, flags]): PopCap table-protection switch. Flags seen: "li", "lid", "lidw", "" and none.
 * main.lua starts with setprot(_G, "li") and then creates new globals, and setprot(DRAWMODE) is followed
 * by DRAWMODE.NORMAL = 0, so it cannot forbid inserts; nothing in the scripts depends on it raising an
 * error. 'i' makes reads case-insensitive (see icase_get, evidence there); l, d, w are not implemented (no script
 * depends on them raising errors). TODO(verify) */
static int b_setprot(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to `setprot' (table expected)");
    if (n > 1 && a[1].t == T_STR) {
        /* main.LoadInitialResources does setprot(_G, ""), deletes a global, then setprot(_G): an unprotect/restore
         * pair. 'i' therefore stays on once set; battle code (LockTileEffect, FreezeEffect) still needs it later.
         * The icase index maps are kept in the registry, so a flagged table lives as long as the VM. */
        if (strchr(a[1].v.s->s, 'i')) { a[0].v.h->icase = 1; a[0].v.h->icase_dirty = 1; }
    }
    return 0;
}
/* collectgarbage([opt [, arg]]): main.lua calls collectgarbage("setstepmul", 50) (a 5.1-style option),
 * other scripts call collectgarbage() for a full collection between screens. */
static int b_collectgarbage(VM *L, Value *a, int n) {
    const char *opt = (n > 0 && a[0].t == T_STR) ? a[0].v.s->s : "collect";
    int arg = (n > 1 && a[1].t == T_NUM) ? (int)a[1].v.n : 0;
    if (!strcmp(opt, "count")) return vm_ret(L, vnum((double)vm_gc_bytes() / 1024.0));
    if (!strcmp(opt, "setstepmul") || !strcmp(opt, "setpause")) return vm_ret(L, vnum(vm_gc_setparam(opt[3] == 's' && opt[4] == 't', arg)));
    gc_full(L, 'S');                        /* "collect", "step", a 5.0-style numeric limit, or nothing */
    return vm_ret(L, vnum(0));
}

/* debug.getinfo(level | function): only source information is needed by the scripts. The base-class
 * constructors use debug.getinfo(2).short_src to find which subclass file called them. Level 1 is the
 * Lua function calling getinfo; C functions do not get levels in this VM. */
static void chunkid(char *out, size_t sz, const char *src) {
    if (*src == '=') snprintf(out, sz, "%s", src + 1);
    else if (*src == '@') {
        size_t l = strlen(++src);
        if (l + 1 > sz) snprintf(out, sz, "...%s", src + l - (sz - 4)); else snprintf(out, sz, "%s", src);
    } else snprintf(out, sz, "[string \"%.40s\"]", src);
}
static int db_getinfo(VM *L, Value *a, int n) {
    Proto *p = NULL; int cur = -1, isc = 0;
    if (n >= 1 && a[0].t == T_NUM) {
        int level = (int)a[0].v.n;
        if (level == 0) isc = 1;
        else if (level < 0 || level > L->depth) return vm_ret(L, NILV);
        else {
            Frame *f = &L->fr[L->depth - level]; p = f->p;
            int idx = (int)(f->pc - p->code) - 1;
            cur = (p->line && idx >= 0 && idx < p->nline) ? p->line[idx] : -1;
        }
    } else if (n >= 1 && a[0].t == T_LFUNC) p = a[0].v.c->p;
    else if (n >= 1 && a[0].t == T_CFUNC) isc = 1;
    else vm_error(L, "bad argument #1 to `getinfo' (function or level expected)");
    Table *t = vm_newtable(); char sid[64];
    const char *src = isc ? "=[C]" : (p->src ? p->src->s : "=?");
    chunkid(sid, sizeof sid, src);
    table_sets(L, t, "source", vstr(vm_cstr(src)));
    table_sets(L, t, "short_src", vstr(vm_cstr(sid)));
    table_sets(L, t, "what", vstr(vm_cstr(isc ? "C" : (p->linedefined == 0 ? "main" : "Lua"))));
    table_sets(L, t, "linedefined", vnum(isc ? -1 : p->linedefined));
    table_sets(L, t, "currentline", vnum(cur));
    table_sets(L, t, "nups", vnum(isc ? 0 : p->nups));
    return vm_ret(L, vtab(t));
}

/* io: the scripts open files to test existence, read .lore text with f:lines() and (debug editor only)
 * write files. A file is a table {__file = <VFile*>} with methods close/write/lines/read. Reads (mode "r"/"rb")
 * load the whole file through vm_readfile (so they work from the pak) and are served from memory; an absolute
 * path is read from the file system directly. Writes and "+" modes use a FILE* relative to vm_write_root.
 * Like the Windows original in text mode, "\r\n" is read as "\n" unless the mode has "b". */
typedef struct { FILE *fp; unsigned char *buf; size_t len, pos; } VFile;
static int vf_getc(VFile *f) {
    if (!f->buf) return f->fp ? fgetc(f->fp) : EOF;
    return f->pos < f->len ? f->buf[f->pos++] : EOF;
}
static VFile *checkfile(VM *L, Value *a, int n, const char *fn) {
    if (n < 1 || a[0].t != T_TABLE) vm_error(L, "bad argument #1 to `%s' (file expected)", fn);
    Value u = table_gets(a[0].v.h, "__file");
    if (u.t != T_UDATA) vm_error(L, "attempt to use a closed file");
    return (VFile *)u.v.u;
}
static int f_close(VM *L, Value *a, int n) {
    VFile *f = checkfile(L, a, n, "close");
    if (f->fp) fclose(f->fp);
    free(f->buf); free(f);
    table_sets(L, a[0].v.h, "__file", NILV); return vm_ret(L, vbool(1));
}
static int f_write(VM *L, Value *a, int n) {
    VFile *f = checkfile(L, a, n, "write"); char b[64];
    if (!f->fp) { L->rbuf[0] = NILV; L->rbuf[1] = vstr(vm_cstr("file not open for writing")); return 2; }
    for (int i = 1; i < n; i++) {
        if (a[i].t == T_STR) fwrite(a[i].v.s->s, 1, (size_t)a[i].v.s->len, f->fp);
        else if (a[i].t == T_NUM) fputs(vm_tostr(L, a[i], b, sizeof b), f->fp);
        else vm_error(L, "bad argument #%d to `write' (string expected, got %s)", i + 1, vm_typename(a[i].t));
    }
    return vm_ret(L, vbool(1));
}
static int read_line(VM *L, Value file, VFile *f) {
    size_t cap = 256, len = 0; char *b = (char *)malloc(cap); int c;
    while ((c = vf_getc(f)) != EOF && c != '\n') { if (len + 1 >= cap) b = (char *)realloc(b, cap *= 2); b[len++] = (char)c; }
    if (c == EOF && len == 0) { free(b); return vm_ret(L, NILV); }
    if (len && b[len - 1] == '\r' && isfalse(table_gets(file.v.h, "__binary"))) len--;
    Str *s = vm_str(b, len); free(b); return vm_ret(L, vstr(s));
}
static int f_lines_iter(VM *L, Value *a, int n) { return read_line(L, a[0], checkfile(L, a, n, "lines")); }
static int f_lines(VM *L, Value *a, int n) {
    checkfile(L, a, n, "lines");
    /* C functions have no upvalues here, so the file goes in the generic-for state slot */
    L->rbuf[0] = vcf(f_lines_iter); L->rbuf[1] = a[0]; L->rbuf[2] = NILV; return 3;
}
static int f_read(VM *L, Value *a, int n) {
    VFile *f = checkfile(L, a, n, "read");
    const char *fmt = (n > 1 && a[1].t == T_STR) ? a[1].v.s->s : "*l";
    if (!strncmp(fmt, "*a", 2)) {
        if (f->buf) { Str *s = vm_str((const char *)f->buf + f->pos, f->len - f->pos); f->pos = f->len; return vm_ret(L, vstr(s)); }
        size_t cap = 4096, len = 0, r; char *b = (char *)malloc(cap);
        while (f->fp && (r = fread(b + len, 1, cap - len, f->fp)) > 0) { len += r; if (len == cap) b = (char *)realloc(b, cap *= 2); }
        Str *s = vm_str(b, len); free(b); return vm_ret(L, vstr(s));
    }
    if (!strncmp(fmt, "*n", 2)) {
        double d;
        if (f->buf) {   /* buf is NUL-terminated (vm_readfile) */
            char *end; d = strtod((const char *)f->buf + f->pos, &end);
            if (end == (char *)f->buf + f->pos) return vm_ret(L, NILV);
            f->pos = (size_t)((unsigned char *)end - f->buf); return vm_ret(L, vnum(d));
        }
        return vm_ret(L, f->fp && fscanf(f->fp, "%lf", &d) == 1 ? vnum(d) : NILV);
    }
    return read_line(L, a[0], f);
}
static int io_open(VM *L, Value *a, int n) {
    if (n < 1 || a[0].t != T_STR) vm_error(L, "bad argument #1 to `open' (string expected)");
    const char *mode = (n > 1 && a[1].t == T_STR) ? a[1].v.s->s : "r";
    char norm[800], path[1200]; normpath(norm, sizeof norm, a[0].v.s->s);
    FILE *fp = NULL; unsigned char *buf = NULL; size_t len = 0;
    int absolute = norm[0] == '/' || strchr(norm, ':') != NULL;
    if (mode[0] == 'r' && !strchr(mode, '+')) {
        if (absolute) { FILE *t = fopen_ci(norm); if (t) buf = read_all(t, &len); }
        else buf = vm_readfile(norm, &len);
    } else {
        char fm[8]; snprintf(fm, sizeof fm, "%c%s", mode[0], strchr(mode, '+') ? "+b" : "b");
        if (absolute) snprintf(path, sizeof path, "%s", norm);
        else snprintf(path, sizeof path, "%s/%s", vm_write_root ? vm_write_root : vm_script_root, norm);
        fp = fopen(path, fm);
    }
    if (!fp && !buf) { L->rbuf[0] = NILV; L->rbuf[1] = vstr(vm_cstr(norm)); L->rbuf[2] = NILV; return 2; }
    VFile *vf = (VFile *)calloc(1, sizeof *vf);
    if (!vf) { if (fp) fclose(fp); free(buf); vm_error(L, "out of memory"); }
    vf->fp = fp; vf->buf = buf; vf->len = len;
    Table *f = vm_newtable(); Value u; u.t = T_UDATA; u.v.u = vf;
    table_sets(L, f, "__file", u);
    if (strchr(mode, 'b')) table_sets(L, f, "__binary", vbool(1));
    vm_setmeta(f, table_gets(L->registry, "FILE*").v.h);
    return vm_ret(L, vtab(f));
}
static int io_close(VM *L, Value *a, int n) { return f_close(L, a, n); }

/* string / table / math (subset) */
static const char *checkstr(VM *L, Value *a, int n, int i, const char *fn);
static int s_len(VM *L, Value *a, int n) { (void)n; return vm_ret(L, vnum(a[0].v.s->len)); }
/* PopCap's string library is 0-based, C++ style (verified from call sites, see docs/natives.md):
 *   string.sub(s, start0 [, length])  like std::string::substr   e.g. sub(s, i, 1) is the character at i
 *   string.byte(s [, index0])         default index 0
 *   string.find(...)                  Lua 5.0 patterns, but init and returned positions are 0-based
 * Out-of-range handling is not observable in the scripts: negative start is treated as 0, a missing or
 * negative length means "to the end", and a start past the end gives "". TODO(verify) those edges. */
static int s_sub(VM *L, Value *a, int n) {
    checkstr(L, a, n, 0, "sub");
    int l = a[0].v.s->len, i = (n > 1 && a[1].t == T_NUM) ? (int)a[1].v.n : 0;
    int cnt = (n > 2 && a[2].t == T_NUM) ? (int)a[2].v.n : -1;
    if (i < 0) i = 0;
    if (i >= l) return vm_ret(L, vstr(vm_cstr("")));
    if (cnt < 0 || cnt > l - i) cnt = l - i;
    return vm_ret(L, vstr(vm_str(a[0].v.s->s + i, (size_t)cnt)));
}
static int s_byte(VM *L, Value *a, int n) {
    checkstr(L, a, n, 0, "byte");
    int i = (n > 1 && a[1].t == T_NUM) ? (int)a[1].v.n : 0, l = a[0].v.s->len;
    if (i < 0 || i >= l) return 0;
    return vm_ret(L, vnum((uint8_t)a[0].v.s->s[i]));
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
/* --- Lua 5.0 pattern matching (port of lstrlib.c; string.find is the only user in the scripts) --- */
#define L_ESC '%'
#define PAT_SPECIALS "^$*+?.([%-"
#define MAXCAPTURES 32
#define CAP_UNFINISHED (-1)
#define CAP_POSITION (-2)
typedef struct {
    const char *src_init, *src_end; VM *L; int level;
    struct { const char *init; ptrdiff_t len; } capture[MAXCAPTURES];
} MatchState;
static const char *pmatch(MatchState *ms, const char *s, const char *p);
static int uch(char c) { return (unsigned char)c; }
static int check_capture(MatchState *ms, int l) {
    l -= '1';
    if (l < 0 || l >= ms->level || ms->capture[l].len == CAP_UNFINISHED) vm_error(ms->L, "invalid capture index");
    return l;
}
static int capture_to_close(MatchState *ms) {
    int level = ms->level;
    for (level--; level >= 0; level--) if (ms->capture[level].len == CAP_UNFINISHED) return level;
    vm_error(ms->L, "invalid pattern capture"); return 0;
}
static const char *classend(MatchState *ms, const char *p) {
    switch (*p++) {
    case L_ESC: if (*p == '\0') vm_error(ms->L, "malformed pattern (ends with `%%')"); return p + 1;
    case '[':
        if (*p == '^') p++;
        do { if (*p == '\0') vm_error(ms->L, "malformed pattern (missing `]')"); if (*(p++) == L_ESC && *p != '\0') p++; } while (*p != ']');
        return p + 1;
    default: return p;
    }
}
static int match_class(int c, int cl) {
    int res;
    switch (tolower(cl)) {
    case 'a': res = isalpha(c); break; case 'c': res = iscntrl(c); break; case 'd': res = isdigit(c); break;
    case 'l': res = islower(c); break; case 'p': res = ispunct(c); break; case 's': res = isspace(c); break;
    case 'u': res = isupper(c); break; case 'w': res = isalnum(c); break; case 'x': res = isxdigit(c); break;
    default: return cl == c;
    }
    if (isupper(cl)) res = !res;
    return res;
}
static int matchbracketclass(int c, const char *p, const char *ec) {
    int sig = 1;
    if (*(p + 1) == '^') { sig = 0; p++; }
    while (++p < ec) {
        if (*p == L_ESC) { p++; if (match_class(c, uch(*p))) return sig; }
        else if (*(p + 1) == '-' && p + 2 < ec) { p += 2; if (uch(*(p - 2)) <= c && c <= uch(*p)) return sig; }
        else if (uch(*p) == c) return sig;
    }
    return !sig;
}
static int singlematch(int c, const char *p, const char *ep) {
    switch (*p) {
    case '.': return 1;
    case L_ESC: return match_class(c, uch(*(p + 1)));
    case '[': return matchbracketclass(c, p, ep - 1);
    default: return uch(*p) == c;
    }
}
static const char *matchbalance(MatchState *ms, const char *s, const char *p) {
    if (*p == 0 || *(p + 1) == 0) vm_error(ms->L, "unbalanced pattern");
    if (s >= ms->src_end || *s != *p) return NULL;
    int b = *p, e = *(p + 1), cont = 1;
    while (++s < ms->src_end) {
        if (*s == e) { if (--cont == 0) return s + 1; }
        else if (*s == b) cont++;
    }
    return NULL;
}
static const char *max_expand(MatchState *ms, const char *s, const char *p, const char *ep) {
    ptrdiff_t i = 0;
    while (s + i < ms->src_end && singlematch(uch(*(s + i)), p, ep)) i++;
    while (i >= 0) { const char *res = pmatch(ms, s + i, ep + 1); if (res) return res; i--; }
    return NULL;
}
static const char *min_expand(MatchState *ms, const char *s, const char *p, const char *ep) {
    for (;;) {
        const char *res = pmatch(ms, s, ep + 1);
        if (res) return res;
        if (s < ms->src_end && singlematch(uch(*s), p, ep)) s++; else return NULL;
    }
}
static const char *start_capture(MatchState *ms, const char *s, const char *p, int what) {
    int level = ms->level; const char *res;
    if (level >= MAXCAPTURES) vm_error(ms->L, "too many captures");
    ms->capture[level].init = s; ms->capture[level].len = what; ms->level = level + 1;
    if ((res = pmatch(ms, s, p)) == NULL) ms->level--;
    return res;
}
static const char *end_capture(MatchState *ms, const char *s, const char *p) {
    int l = capture_to_close(ms); const char *res;
    ms->capture[l].len = s - ms->capture[l].init;
    if ((res = pmatch(ms, s, p)) == NULL) ms->capture[l].len = CAP_UNFINISHED;
    return res;
}
static const char *match_capture(MatchState *ms, const char *s, int l) {
    l = check_capture(ms, l); size_t len = (size_t)ms->capture[l].len;
    if ((size_t)(ms->src_end - s) >= len && memcmp(ms->capture[l].init, s, len) == 0) return s + len;
    return NULL;
}
static const char *pmatch(MatchState *ms, const char *s, const char *p) {
init:
    switch (*p) {
    case '(':
        if (*(p + 1) == ')') return start_capture(ms, s, p + 2, CAP_POSITION);
        return start_capture(ms, s, p + 1, CAP_UNFINISHED);
    case ')': return end_capture(ms, s, p + 1);
    case L_ESC:
        switch (*(p + 1)) {
        case 'b': s = matchbalance(ms, s, p + 2); if (!s) return NULL; p += 4; goto init;
        case 'f': {
            p += 2;
            if (*p != '[') vm_error(ms->L, "missing `[' after `%%f' in pattern");
            const char *ep = classend(ms, p); char prev = (s == ms->src_init) ? '\0' : *(s - 1);
            char cur = (s < ms->src_end) ? *s : '\0';
            if (matchbracketclass(uch(prev), p, ep - 1) || !matchbracketclass(uch(cur), p, ep - 1)) return NULL;
            p = ep; goto init;
        }
        default:
            if (isdigit(uch(*(p + 1)))) { s = match_capture(ms, s, *(p + 1)); if (!s) return NULL; p += 2; goto init; }
            goto dflt;
        }
    case '\0': return s;
    case '$':
        if (*(p + 1) == '\0') return (s == ms->src_end) ? s : NULL;
        goto dflt;
    default: dflt: {
        const char *ep = classend(ms, p);
        int m = s < ms->src_end && singlematch(uch(*s), p, ep);
        switch (*ep) {
        case '?': { const char *res; if (m && (res = pmatch(ms, s + 1, ep + 1)) != NULL) return res; p = ep + 1; goto init; }
        case '*': return max_expand(ms, s, p, ep);
        case '+': return m ? max_expand(ms, s + 1, p, ep) : NULL;
        case '-': return min_expand(ms, s, p, ep);
        default: if (!m) return NULL; s++; p = ep; goto init;
        }
    }
    }
}
static Value capture_value(MatchState *ms, int i) {
    if (ms->capture[i].len == CAP_UNFINISHED) vm_error(ms->L, "unfinished capture");
    if (ms->capture[i].len == CAP_POSITION) return vnum((double)(ms->capture[i].init - ms->src_init));   /* 0-based */
    return vstr(vm_str(ms->capture[i].init, (size_t)ms->capture[i].len));
}
static int posrelat(int pos, int len) { return pos >= 0 ? pos : len + pos + 1; }
static const char *checkstr(VM *L, Value *a, int n, int i, const char *fn) {
    if (i >= n || a[i].t != T_STR) vm_error(L, "bad argument #%d to `%s' (string expected, got %s)", i + 1, fn, i < n ? vm_typename(a[i].t) : "no value");
    return a[i].v.s->s;
}
/* string.find(s, pattern [, init0 [, plain]]) - Lua 5.0 matching (including the implicit plain search when
 * the pattern has no special characters) with PopCap's 0-based positions. Evidence: "Cerberus (Boss)" is
 * cut with sub(name, 0, find(name, "(Boss)") - 2), which only yields "Cerberus" if "(Boss)" is a capture
 * pattern and the result is 0-based; "BOOK1.luc" -> sub(name, 4, find(name, ".luc") - 4) == "1". */
static int s_find(VM *L, Value *a, int n) {
    const char *s = checkstr(L, a, n, 0, "find"), *p = checkstr(L, a, n, 1, "find");
    int l1 = a[0].v.s->len, l2 = a[1].v.s->len;
    int init0 = n > 2 && a[2].t == T_NUM ? (int)a[2].v.n : 0;            /* PopCap: 0-based init */
    int init = posrelat(init0 >= 0 ? init0 + 1 : init0, l1) - 1;
    if (init < 0) init = 0; else if (init > l1) init = l1;
    if ((n > 3 && !isfalse(a[3])) || strpbrk(p, PAT_SPECIALS) == NULL) {
        for (int i = init; i + l2 <= l1; i++)
            if (memcmp(s + i, p, (size_t)l2) == 0) { L->rbuf[0] = vnum(i); L->rbuf[1] = vnum(i + l2 - 1); return 2; }
    } else {
        MatchState ms; int anchor = (*p == '^') ? (p++, 1) : 0;
        const char *s1 = s + init;
        ms.L = L; ms.src_init = s; ms.src_end = s + l1;
        do {
            const char *res; ms.level = 0;
            if ((res = pmatch(&ms, s1, p)) != NULL) {
                if (ms.level + 2 > RBUF) vm_error(L, "too many captures");
                /* 0-based start (verified); end = 0-based last character, unverified (no script reads it) */
                L->rbuf[0] = vnum((double)(s1 - s)); L->rbuf[1] = vnum((double)(res - s - 1));
                for (int i = 0; i < ms.level; i++) L->rbuf[2 + i] = capture_value(&ms, i);
                return ms.level + 2;
            }
        } while (s1++ < ms.src_end && !anchor);
    }
    return vm_ret(L, NILV);
}
/* string.tonum(s): PopCap addition. Call sites pass a string and test the result against nil, so it is
 * taken to be tonumber() for strings. TODO(verify) */
static int s_tonum(VM *L, Value *a, int n) {
    double d; if (n >= 1 && tonum(a[0], &d)) return vm_ret(L, vnum(d));
    return vm_ret(L, NILV);
}
/* string.addslashes(s): PopCap addition, only used by the debug property editor (DProps_Editor) when it
 * writes values back out as Lua source. Implemented as PHP's addslashes: backslash before ' " \ and NUL. */
static int s_addslashes(VM *L, Value *a, int n) {
    checkstr(L, a, n, 0, "addslashes"); Str *s = a[0].v.s;
    char *b = (char *)malloc((size_t)s->len * 2 + 1); size_t o = 0;
    for (int i = 0; i < s->len; i++) {
        char c = s->s[i];
        if (c == '\'' || c == '"' || c == '\\') { b[o++] = '\\'; b[o++] = c; }
        else if (c == 0) { b[o++] = '\\'; b[o++] = '0'; }
        else b[o++] = c;
    }
    Str *r = vm_str(b, o); free(b); return vm_ret(L, vstr(r));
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
static Table *checktab(VM *L, Value *a, int n, int i, const char *fn) {
    if (i >= n || a[i].t != T_TABLE) vm_error(L, "bad argument #%d to `%s' (table expected, got %s)", i + 1, fn, i < n ? vm_typename(a[i].t) : "no value");
    return a[i].v.h;
}
/* luaL_setn as in 5.0 for tables without a sizes table: update an existing numeric "n" field */
static void setn(VM *L, Table *t, int n) { if (table_gets(t, "n").t == T_NUM) table_sets(L, t, "n", vnum(n)); }
/* Lua 5.0's luaL_setn/getn: if the table has an "n" field it is updated/read; otherwise the size lives in a separate table (here registry.__sizes), so the table
 * gets no "n" key. TileEngine's gTileTable is walked with pairs() and calls CanPurify on every value: an "n" key would be a number there (the original did not have one). */
static Table *sizes_table(VM *L) {
    Value v = table_gets(L->registry, "__sizes");
    if (v.t == T_TABLE) return v.v.h;
    Table *t = vm_newtable();
    table_sets(L, L->registry, "__sizes", vtab(t));
    return t;
}
static int t_getn(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "getn");
    if (table_gets(t, "n").t == T_NUM) return vm_ret(L, vnum(table_len(t)));
    Value sz = table_get(sizes_table(L), vtab(t));
    return vm_ret(L, sz.t == T_NUM ? sz : vnum(table_len(t)));
}
static int t_setn(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "setn");
    if (table_gets(t, "n").t == T_NUM) table_sets(L, t, "n", n > 1 ? a[1] : NILV);
    else table_set(L, sizes_table(L), vtab(t), n > 1 ? a[1] : NILV);
    return 0;
}
static int t_insert(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "insert"); int len = table_len(t);
    if (n <= 2) { table_set(L, t, vnum(len), n > 1 ? a[1] : NILV); setn(L, t, len + 1); return 0; }   /* 0-based append */
    int pos = (int)a[1].v.n; for (int i = len - 1; i >= pos; i--) table_set(L, t, vnum(i + 1), table_get(t, vnum(i)));
    table_set(L, t, vnum(pos), a[2]); setn(L, t, len + 1); return 0;
}
static int remove_at(VM *L, Table *t, int pos) {
    int len = table_len(t);
    if (len == 0) return 0;
    Value r = table_get(t, vnum(pos));
    for (int i = pos; i < len - 1; i++) table_set(L, t, vnum(i), table_get(t, vnum(i + 1)));
    table_set(L, t, vnum(len - 1), NILV); setn(L, t, len - 1);
    return vm_ret(L, r);
}
static int t_remove(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "remove");
    return remove_at(L, t, n > 1 ? (int)a[1].v.n : table_len(t) - 1);
}
/* table.removeidx(t, i): PopCap addition. Every call site (17 files) removes element i inside a
 * `for i = 0, #t - 1` loop and then does i = i - 1, so it shifts the later elements down like
 * table.remove(t, i) (0-based). The result is never used. */
static int t_removeidx(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "removeidx");
    if (n < 2 || a[1].t != T_NUM) vm_error(L, "bad argument #2 to `removeidx' (number expected)");
    return remove_at(L, t, (int)a[1].v.n);
}
/* table.contains(t, key) / table.rawcontains(t, key): PopCap additions. Despite the name these test for a
 * KEY: the 98 call sites pass field names ("mOwningClass", "CObjDeleted", "__index") or global names with
 * _G ("gBoard", "SOUND_POISON"). contains follows __index (inherited class fields count), rawcontains does
 * not; that is the only reading under which both need to exist. TODO(verify) the __index part. */
static int t_contains(VM *L, Value *a, int n) {
    if (n < 2 || a[0].t != T_TABLE || a[1].t == T_NIL) return vm_ret(L, vbool(0));
    return vm_ret(L, vbool(vm_index(L, a[0], a[1]).t != T_NIL));
}
static int t_rawcontains(VM *L, Value *a, int n) {
    if (n < 2 || a[0].t != T_TABLE || a[1].t == T_NIL) return vm_ret(L, vbool(0));
    return vm_ret(L, vbool(table_get(a[0].v.h, a[1]).t != T_NIL));
}
/* foreach/foreachi/sort call back into Lua, so their working values live on the VM stack (above the
 * arguments, below L->top) where the garbage collector can see them, never only in C locals. */
static int t_foreach(VM *L, Value *a, int n) {
    checktab(L, a, n, 0, "foreach");
    Value *st = L->top; touch(L, st + 4); st[0] = NILV; L->top = st + 1;      /* st[0]: iteration key */
    Value v;
    while (table_next(a[0].v.h, st[0], &st[0], &v) > 0) {
        Value *f = st + 1; f[0] = a[1]; f[1] = st[0]; f[2] = v; L->top = f + 3;
        int r = vm_call(L, f, 2); L->top = st + 1;
        if (r > 0 && f[0].t != T_NIL) return vm_ret(L, f[0]);
    }
    return 0;
}
static int t_foreachi(VM *L, Value *a, int n) {
    int len = table_len(checktab(L, a, n, 0, "foreachi"));
    for (int i = 0; i < len; i++) {                          /* 0-based */
        Value *f = L->top; f[0] = a[1]; f[1] = vnum(i); f[2] = table_get(a[0].v.h, vnum(i)); L->top = f + 3;
        int r = vm_call(L, f, 2); L->top = f; if (r > 0 && f[0].t != T_NIL) return vm_ret(L, f[0]);
    }
    return 0;
}
static int t_sort(VM *L, Value *a, int n) {
    Table *t = checktab(L, a, n, 0, "sort"); int len = table_len(t); if (len < 2) return 0;
    Value *arr = L->top;
    if (arr + len + 64 >= L->stack + STACKSZ) vm_error(L, "table too large to sort");
    touch(L, arr + len + 4);
    for (int i = 0; i < len; i++) arr[i] = table_get(t, vnum(i));   /* 0-based */
    L->top = arr + len;
    int usecmp = n > 1 && a[1].t != T_NIL;
    for (int i = 1; i < len; i++) {                      /* insertion sort (stable, fine for small lists) */
        Value *key = arr + len; *key = arr[i]; L->top = key + 1; int j = i - 1;
        while (j >= 0) {
            int lt;
            if (usecmp) { Value *f = key + 1; f[0] = a[1]; f[1] = *key; f[2] = arr[j]; L->top = f + 3; int r = vm_call(L, f, 2); L->top = key + 1; lt = r > 0 && !isfalse(f[0]); }
            else lt = lessthan(L, key, &arr[j], 0);
            if (!lt) break;
            arr[j + 1] = arr[j]; j--;
        }
        arr[j + 1] = *key;
    }
    for (int i = 0; i < len; i++) table_set(L, t, vnum(i), arr[i]);
    L->top = arr; return 0;
}
/* bit.band etc.: used by common.URLEncode (bit.band(byte / 16, 15)). Operands are 32-bit integers. */
static uint32_t toint32(VM *L, Value *a, int n, int i) {
    if (i >= n || a[i].t != T_NUM) vm_error(L, "bad argument #%d to bit function (number expected)", i + 1);
    double d = a[i].v.n; return (uint32_t)(int64_t)d;
}
static int bit_band(VM *L, Value *a, int n) { uint32_t r = toint32(L, a, n, 0); for (int i = 1; i < n; i++) r &= toint32(L, a, n, i); return vm_ret(L, vnum((int32_t)r)); }
static int bit_bor(VM *L, Value *a, int n) { uint32_t r = toint32(L, a, n, 0); for (int i = 1; i < n; i++) r |= toint32(L, a, n, i); return vm_ret(L, vnum((int32_t)r)); }
static int bit_bxor(VM *L, Value *a, int n) { uint32_t r = toint32(L, a, n, 0); for (int i = 1; i < n; i++) r ^= toint32(L, a, n, i); return vm_ret(L, vnum((int32_t)r)); }
static int bit_bnot(VM *L, Value *a, int n) { return vm_ret(L, vnum((int32_t)~toint32(L, a, n, 0))); }
static int bit_lshift(VM *L, Value *a, int n) { return vm_ret(L, vnum((int32_t)(toint32(L, a, n, 0) << (toint32(L, a, n, 1) & 31)))); }
static int bit_rshift(VM *L, Value *a, int n) { return vm_ret(L, vnum((int32_t)(toint32(L, a, n, 0) >> (toint32(L, a, n, 1) & 31)))); }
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
    vm_register(L, "assert", b_assert); vm_register(L, "pcall", b_pcall); vm_register(L, "dofile", b_dofile); vm_register(L, "require", b_require);
    vm_register(L, "loadstring", b_loadstring); vm_register(L, "getclass", b_getclass); vm_register(L, "setprot", b_setprot);
    vm_register(L, "collectgarbage", b_collectgarbage);
    table_sets(L, L->globals, "_LOADED", vtab(vm_newtable()));
    Table *db = vm_newtable(); table_sets(L, L->globals, "debug", vtab(db)); reg(L, db, "getinfo", db_getinfo);
    Table *io = vm_newtable(); table_sets(L, L->globals, "io", vtab(io)); reg(L, io, "open", io_open); reg(L, io, "close", io_close);
    Table *fm = vm_newtable(), *fmi = vm_newtable(); table_sets(L, fm, "__index", vtab(fmi)); table_sets(L, L->registry, "FILE*", vtab(fm));
    reg(L, fmi, "close", f_close); reg(L, fmi, "write", f_write); reg(L, fmi, "lines", f_lines); reg(L, fmi, "read", f_read);
    Table *s = vm_newtable(); table_sets(L, L->globals, "string", vtab(s));
    reg(L, s, "len", s_len); reg(L, s, "sub", s_sub); reg(L, s, "byte", s_byte); reg(L, s, "char", s_char);
    reg(L, s, "upper", s_upper); reg(L, s, "lower", s_lower); reg(L, s, "rep", s_rep); reg(L, s, "format", s_format);
    reg(L, s, "find", s_find); reg(L, s, "tonum", s_tonum); reg(L, s, "addslashes", s_addslashes);
    Table *t = vm_newtable(); table_sets(L, L->globals, "table", vtab(t));
    reg(L, t, "getn", t_getn); reg(L, t, "setn", t_setn); reg(L, t, "insert", t_insert); reg(L, t, "remove", t_remove);
    reg(L, t, "foreach", t_foreach); reg(L, t, "foreachi", t_foreachi); reg(L, t, "sort", t_sort);
    reg(L, t, "contains", t_contains); reg(L, t, "rawcontains", t_rawcontains); reg(L, t, "removeidx", t_removeidx);
    Table *bt = vm_newtable(); table_sets(L, L->globals, "bit", vtab(bt));
    reg(L, bt, "band", bit_band); reg(L, bt, "bor", bit_bor); reg(L, bt, "bxor", bit_bxor); reg(L, bt, "bnot", bit_bnot);
    reg(L, bt, "lshift", bit_lshift); reg(L, bt, "rshift", bit_rshift);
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
    L->top = L->stack + 1; L->hw = L->top;
    perm_names();
    L->globals = vm_newtable();
    L->registry = vm_newtable();
    table_sets(L, L->globals, "_G", vtab(L->globals));
    return L;
}

int vm_prof_top(VMProfRow *out, int max) {
    int n = 0;
    for (int li = 0; li < 2; li++) for (GCHdr *o = li ? G.all : G.frozen; o; o = o->gcnext) {   /* frozen prototypes and the later ones */
        if (o->gctype != GCT_PROTO) continue;
        Proto *p = (Proto *)o;
        if (!p->prof_calls) continue;
        int at;
        if (n < max) at = n++;
        else if (p->prof_time > out[max - 1].self_s) at = max - 1;
        else continue;
        out[at].src = p->src ? p->src->s : "?"; out[at].line = p->linedefined; out[at].self_s = p->prof_time; out[at].insn = p->prof_insn; out[at].calls = p->prof_calls;
        while (at > 0 && out[at].self_s > out[at - 1].self_s) { VMProfRow t = out[at]; out[at] = out[at - 1]; out[at - 1] = t; at--; }
    }
    return n;
}
void vm_prof_reset(void) {
    for (int li = 0; li < 2; li++) for (GCHdr *o = li ? G.all : G.frozen; o; o = o->gcnext) if (o->gctype == GCT_PROTO) { Proto *p = (Proto *)o; p->prof_time = 0; p->prof_insn = 0; p->prof_calls = 0; }
}

/* heap census: see lvm.h. A small open-addressing map from class to count; when it is full the rest is counted under one overflow group (cls = the map itself is
 * never a Table, so (const Table *)-1 marks it). */
#define CENSUS_SLOTS 1024
int vm_gc_census(VMCensus *tot, VMClassCount *out, int max) {
    static VMClassCount map[CENSUS_SLOTS]; static unsigned char used[CENSUS_SLOTS];
    VMClassCount over = {(const Table *)-1, 0, 0};
    int nused = 0, n = 0;
    memset(map, 0, sizeof map); memset(used, 0, sizeof used); memset(tot, 0, sizeof *tot);
    for (GCHdr *o = G.all; o; o = o->gcnext) {
        if (o->gctype == GCT_CLOSURE) { tot->closures++; tot->closure_bytes += sizeof(Closure) + (size_t)(((Closure *)o)->nup + 1) * sizeof(UpVal *); continue; }
        if (o->gctype == GCT_UPVAL) { tot->upvals++; continue; }
        if (o->gctype == GCT_PROTO) { tot->protos++; tot->proto_bytes += proto_bytes((Proto *)o); continue; }
        Table *t = (Table *)o;
        size_t b = sizeof(Table) + (size_t)t->cap * sizeof(Node) + (size_t)t->asize * sizeof(Value);
        tot->tables++; tot->table_bytes += b;
        const Table *cls = t->meta;
        if (cls) { Value v = table_gets(t->meta, "__index"); if (v.t == T_TABLE) cls = v.v.h; }
        size_t h = ((size_t)cls >> 4) % CENSUS_SLOTS;
        while (used[h] && map[h].cls != cls) h = (h + 1) % CENSUS_SLOTS;
        if (!used[h]) { if (nused >= CENSUS_SLOTS - 1) { over.n++; over.bytes += b; continue; } used[h] = 1; nused++; map[h].cls = cls; }
        map[h].n++; map[h].bytes += b;
    }
    for (int b = 0; b < STRTAB; b++) for (Str *x = strtab[b]; x; x = x->next) { tot->strings++; tot->string_bytes += sizeof(Str) + (size_t)x->len; }
    tot->groups = (unsigned long)nused + (over.n ? 1 : 0);
    for (int i = 0; i <= CENSUS_SLOTS; i++) {
        VMClassCount c;
        if (i == CENSUS_SLOTS) { if (!over.n) break; c = over; } else { if (!used[i]) continue; c = map[i]; }
        int at;
        if (n < max) at = n++;
        else if (c.n > out[max - 1].n) at = max - 1;
        else continue;
        out[at] = c;
        while (at > 0 && (out[at].n > out[at - 1].n || (out[at].n == out[at - 1].n && out[at].cls < out[at - 1].cls))) { VMClassCount x = out[at]; out[at] = out[at - 1]; out[at - 1] = x; at--; }
    }
    return n;
}
