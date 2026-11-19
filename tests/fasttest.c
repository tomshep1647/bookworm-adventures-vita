/* fasttest.c - equivalence of the C fast path (src/engine/fastpath.c) and the original Lua functions it replaces.
 * Loads the real Particle.luc and AnimationClass.luc, builds pairs of identical objects from random states that reach every branch
 * (and states that must fail a guard), then calls the original Lua Update on one and the native on the other, tick after tick, and compares
 * the results and every field (deep, numbers bit for bit) after each call. Errors must match too. Also times both paths.
 * Usage: fasttest EXTRACTED_DIR [rounds]. Exit status = number of failures. */
#define _POSIX_C_SOURCE 200809L
#include "lvm.h"
#include "fastpath.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static VM *L;
static int fails;
static unsigned long long rng = 88172645463325252ull;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)(rng >> 11); }
static int pick(int n) { return (int)(rnd() % (unsigned)n); }
static double rnum(double lo, double hi) { return lo + (hi - lo) * (double)(rnd() % 100000) / 100000.0; }

/* sexy.NextRand: a sequence the test resets before each of the paired calls, so both paths see the same numbers */
static unsigned g_nr;
static int nextrand(VM *Lx, Value *a, int n) { (void)a; (void)n; g_nr = g_nr * 1103515245u + 12345u; return vm_ret(Lx, vnum((double)((g_nr >> 8) % 32768))); }
static int color(VM *Lx, Value *a, int n) {   /* stands in for common's Color(r, g, b[, a]) (AnimationClass:Init calls it) */
    Table *t = vm_newtable(); const char *k[4] = {"r", "g", "b", "a"};
    for (int i = 0; i < 4; i++) table_sets(Lx, t, k[i], i < n && a[i].t == T_NUM ? a[i] : vnum(255));
    return vm_ret(Lx, vtab(t));
}
static int celsize(VM *Lx, Value *a, int n) { (void)a; (void)n; return vm_ret(Lx, vnum(24)); }

static int load(const char *dir, const char *name) {
    char path[1400]; snprintf(path, sizeof path, "%s/scripts/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) { printf("FAIL cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc((size_t)len); if (fread(b, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(b); return -1; } fclose(f);
    Proto *p = vm_load(L, b, (size_t)len); free(b);
    if (!p) { printf("FAIL load %s\n", path); return -1; }
    Value *s = L->top; s->t = T_LFUNC; s->v.c = vm_closure(p); L->top = s + 1;
    int r = vm_pcall(L, s, 0); L->top = s;
    if (r < 0) { printf("FAIL run %s: %s\n", name, L->errmsg); return -1; }
    return 0;
}

/* call fn(args) protected; results (up to 4) or the error message */
typedef struct { int nres; Value res[4]; char err[256]; } Out;
static Out pcall(Value fn, const Value *args, int n) {
    Out o; memset(&o, 0, sizeof o);
    Value *s = L->top; s[0] = fn; for (int i = 0; i < n; i++) s[1 + i] = args[i]; L->top = s + 1 + n;
    int r = vm_pcall(L, s, n);
    if (r < 0) { o.nres = -1; snprintf(o.err, sizeof o.err, "%.200s", L->errmsg); }
    else { o.nres = r; for (int i = 0; i < r && i < 4; i++) o.res[i] = s[i]; }
    L->top = s;
    return o;
}

/* deep comparison of two objects built the same way: same keys, numbers bit-identical (NaN == NaN), tables recursively; functions by identity */
static int veq(Value a, Value b, int depth, char *where, size_t wsz);
static int teq(Table *a, Table *b, int depth, char *where, size_t wsz) {
    if (a == b) return 1;
    if (depth > 4) return 1;
    Value k = NILV, v;
    while (table_next(a, k, &k, &v) > 0) {
        Value w = table_get(b, k);
        if (!veq(v, w, depth + 1, where, wsz)) { { size_t l = strlen(where); char kb[64]; snprintf(where + l, wsz - l, " <- %s", k.t == T_STR ? k.v.s->s : vm_tostr(L, k, kb, sizeof kb)); } return 0; }
    }
    k = NILV;
    while (table_next(b, k, &k, &v) > 0) if (table_get(a, k).t == T_NIL) { snprintf(where, wsz, "key only in the fast object%s%s", k.t == T_STR ? ": " : "", k.t == T_STR ? k.v.s->s : ""); return 0; }
    return 1;
}
static int veq(Value a, Value b, int depth, char *where, size_t wsz) {
    if (a.t != b.t) { snprintf(where, wsz, "type %s vs %s", vm_typename(a.t), vm_typename(b.t)); return 0; }
    switch (a.t) {
    case T_NIL: return 1;
    case T_BOOL: if (a.v.b != b.v.b) { snprintf(where, wsz, "bool %d vs %d", a.v.b, b.v.b); return 0; } return 1;
    case T_NUM: if (memcmp(&a.v.n, &b.v.n, sizeof(double)) != 0 && !(a.v.n != a.v.n && b.v.n != b.v.n)) { snprintf(where, wsz, "number %.17g vs %.17g", a.v.n, b.v.n); return 0; } return 1;
    case T_STR: if (a.v.s != b.v.s) { snprintf(where, wsz, "string"); return 0; } return 1;
    case T_TABLE: return teq(a.v.h, b.v.h, depth, where, wsz);
    case T_CFUNC: if (a.v.f != b.v.f) { snprintf(where, wsz, "native"); return 0; } return 1;
    default: if (a.v.h != b.v.h) { snprintf(where, wsz, "%s identity", vm_typename(a.t)); return 0; } return 1;
    }
}

static Value gl(const char *k) { return table_gets(L->globals, k); }
static void set(Value o, const char *k, Value v) { table_sets(L, o.v.h, k, v); }
static Value newobj(const char *cls) { Value c = gl(cls); Value m = table_gets(c.v.h, "new"); Out o = pcall(m, &c, 1); return o.nres > 0 ? o.res[0] : NILV; }

/* random field values that reach the branches; `odd` makes guard failures (string numbers, nils, an own math table, prevent_offscreen) */
static Value rbool(void) { int r = pick(5); return r == 0 ? NILV : vbool(r > 2); }
typedef struct { const char *k; Value v; } KV;
static int anim_state(KV *s, int odd) {
    int n = 0;
#define S(key, val) (s[n].k = key, s[n].v = val, n++)
    S("mPaused", pick(8) == 0 ? vbool(1) : vbool(0));
    S("mUpdateCnt", vnum(pick(40) - 8));                       /* negative counts tell the VM's MOD from fmod */
    S("mStartDelay", vnum(pick(4) ? 0 : pick(3)));
    S("mRepeatDelayCounter", vnum(pick(3) ? 0 : pick(3)));
    S("mRepeatDelay", vnum(pick(3)));
    S("mPulse", rbool());
    S("mPulseDir", vnum(pick(2)));
    S("mPulseIntensity", vnum(pick(2) ? (double)(15 * pick(18)) : rnum(-10, 270)));
    S("mPulseSpeed", vnum(pick(2) ? (double)(15 * pick(3)) : rnum(0, 40)));
    S("mPulseMax", vnum(pick(2) ? 255 : rnum(100, 255)));
    S("mPulseMin", vnum(pick(2) ? 0 : rnum(0, 100)));
    S("mPulseOnce", rbool());
    S("mFadeDir", vnum(pick(3) - 1));
    S("mFadeRate", vnum(pick(2) ? (double)(5 * pick(4)) : rnum(0, 60)));     /* whole rates land exactly on 0 and 255 */
    S("mDelay", vnum(pick(4)));
    S("mDone", pick(6) == 0 ? vbool(1) : vbool(0));
    S("mRandomize", pick(10) == 0 ? vbool(1) : vbool(0));
    S("mPingPong", rbool());
    S("mPingPongDir", vnum(pick(2)));
    S("mCel", vnum(pick(9) - 1));
    S("mMaxCels", vnum(1 + pick(8)));
    S("mRepeat", rbool());
    if (odd == 1) S("mCel", vstr(vm_cstr("2")));                  /* the VM's ADD coerces numeric strings: the fast path must leave it to Lua */
    if (odd == 2) S("mMaxCels", NILV);                            /* compare with nil: both paths must raise the same error */
    if (odd == 3) S("mFadeRate", vstr(vm_cstr("7")));
#undef S
    return n;
}
static int part_state(KV *s, int odd) {
    int n = 0;
#define S(key, val) (s[n].k = key, s[n].v = val, n++)
    S("mDone", pick(10) == 0 ? vbool(1) : vbool(0));
    S("mDelay", vnum(pick(3) ? 0 : pick(4)));
    S("mDelayStep", vnum(1));
    S("mRotSpeed", vnum(rnum(-0.2, 0.2)));
    S("mAtTarget", pick(6) == 0 ? vbool(1) : vbool(0));
    S("mVX", vnum(pick(2) ? (double)(pick(7) - 3) : rnum(-3, 3))); S("mVY", vnum(pick(2) ? (double)(pick(7) - 3) : rnum(-3, 3)));
    S("mGravity", vnum(pick(2) ? 0 : rnum(0, 0.3)));
    S("mTargetDX", vnum(pick(3) ? 0 : pick(2) ? (double)(1 + pick(12)) : rnum(0, 30))); S("mTargetDY", vnum(pick(3) ? 0 : pick(2) ? (double)(1 + pick(12)) : rnum(0, 30)));
    S("mTargetD", vnum(pick(3) ? 0 : pick(2) ? (double)(5 * (1 + pick(6))) : rnum(0, 40)));
    S("mDieAfterTarget", rbool());
    S("mResistanceFactor", vnum(pick(2) ? 1 : rnum(0.9, 1)));
    S("mAlphaFadeRate", vnum(pick(2) ? 0 : pick(2) ? (double)(5 * (1 + pick(3))) : rnum(0, 30)));
    if (odd == 1) S("mVX", vstr(vm_cstr("1.5")));
    if (odd == 2) S("mTargetDX", NILV);
#undef S
    return n;
}
static void apply(Value o, const KV *s, int n) { for (int i = 0; i < n; i++) set(o, s[i].k, s[i].v); }

/* one pair: Lua path on a, fast path on b, `ticks` calls; returns 0 if identical throughout */
static int run_pair(const char *what, Value fn_lua, Value fn_fast, Value a, Value b, Value arg, int ticks, int round) {
    for (int t = 0; t < ticks; t++) {
        Value aa[2] = {a, arg}, ba[2] = {b, arg};
        unsigned seed = rnd(); g_nr = seed;
        fast_enabled = 0; Out x = pcall(fn_lua, aa, 2);
        g_nr = seed;
        fast_enabled = 1; Out y = pcall(fn_fast, ba, 2);
        char where[512] = "";
        int ok = x.nres == y.nres && (x.nres >= 0 || strcmp(x.err, y.err) == 0);
        for (int i = 0; ok && i < x.nres && i < 4; i++) ok = veq(x.res[i], y.res[i], 0, where, sizeof where);
        if (ok) ok = veq(a, b, 0, where, sizeof where);
        if (!ok) {
            printf("FAIL %s round %d tick %d: %s (results %d/%d%s%s)\n", what, round, t, where, x.nres, y.nres, x.nres < 0 ? ", lua error: " : "", x.nres < 0 ? x.err : "");
            if (y.nres < 0) printf("     fast error: %s\n", y.err);
            return 1;
        }
        if (x.nres < 0) break;                                    /* both raised the same error */
    }
    return 0;
}

static double now_s(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9; }

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: fasttest EXTRACTED_DIR [rounds]\n"); return 2; }
    int rounds = argc > 2 ? atoi(argv[2]) : 4000;
    L = vm_new(); vm_openlibs(L);
    vm_register(L, "Color", color);
    { Table *sx = vm_newtable(); table_sets(L, sx, "NextRand", vcf(nextrand)); table_sets(L, L->globals, "sexy", vtab(sx)); }
    if (load(argv[1], "AnimationClass.luc") || load(argv[1], "Particle.luc")) return 1;
    char msg[256]; int inst = fast_install(L, msg, sizeof msg);
    if (!(argc > 3 && !strcmp(argv[3], "--no-cel"))) fast_set_cel_natives(celsize, celsize);   /* prevent_offscreen in C (the engine registers its Image natives) */
    printf("%s\n", msg);
    if (inst != 2) { printf("FAIL fast path not installed\n"); return 1; }
    Value P = gl("Particle"), A = gl("AnimationClass");
    Value pfast = table_gets(P.v.h, "Update"), afast = table_gets(A.v.h, "Update"), plua = fast_orig_particle(), alua = fast_orig_anim();
    Table *img = vm_newtable(); table_sets(L, img, "GetCelWidth", vcf(celsize)); table_sets(L, img, "GetCelHeight", vcf(celsize));
    table_sets(L, L->registry, "fasttest_img", vtab(img));
    fast_stats(1);
    unsigned long pairs = 0;

    for (int r = 0; r < rounds; r++) {
        KV s[40]; int odd = pick(12) == 0 ? 1 + pick(3) : 0, n, ticks = 1 + pick(120);
        Value pa = NILV, pb = NILV;
        if (r % 2 == 0) {                                          /* AnimationClass alone */
            Value a = newobj("AnimationClass"); table_sets(L, L->registry, "fasttest_a", a);      /* rooted before the next allocation can collect it */
            Value b = newobj("AnimationClass"); table_sets(L, L->registry, "fasttest_b", b);
            n = anim_state(s, odd); apply(a, s, n); apply(b, s, n);
            if (pick(4) == 0) { Value c = table_gets(a.v.h, "mColor"); set(c, "a", vnum(rnum(0, 255))); set(table_gets(b.v.h, "mColor"), "a", table_gets(c.v.h, "a")); }
            fails += run_pair("AnimationClass:Update", alua, afast, a, b, NILV, ticks, r);
        } else {                                                   /* Particle with its AnimationClass */
            pa = newobj("Particle"); table_sets(L, L->registry, "fasttest_a", pa);
            pb = newobj("Particle"); table_sets(L, L->registry, "fasttest_b", pb);
            n = part_state(s, odd == 3 ? 0 : odd); apply(pa, s, n); apply(pb, s, n);
            Value ma = table_gets(pa.v.h, "mAnim"), mb = table_gets(pb.v.h, "mAnim");
            n = anim_state(s, 0); apply(ma, s, n); apply(mb, s, n);
            set(ma, "mRandomize", vbool(0)); set(mb, "mRandomize", vbool(0));
            double ax = rnum(-30, 830), ay = rnum(-30, 630), al = pick(2) ? (double)(15 * pick(18)) : rnum(0, 255);
            set(ma, "mXOff", vnum(ax)); set(mb, "mXOff", vnum(ax)); set(ma, "mYOff", vnum(ay)); set(mb, "mYOff", vnum(ay));
            set(table_gets(ma.v.h, "mColor"), "a", vnum(al)); set(table_gets(mb.v.h, "mColor"), "a", vnum(al));
            set(ma, "mImage", vtab(img)); set(mb, "mImage", vtab(img));
            Value arg = NILV;
            if (odd == 3 || pick(3) == 0) { arg = vbool(1); table_sets(L, L->globals, "gAppWidth", vnum(800)); table_sets(L, L->globals, "gAppHeight", vnum(600)); }   /* prevent_offscreen: in C with the registered natives */
            if (odd == 3 && pick(2)) { Table *im2 = vm_newtable(); table_sets(L, im2, "GetCelWidth", vcf(nextrand)); table_sets(L, im2, "GetCelHeight", vcf(celsize));   /* not the registered native: Lua */
                                       table_sets(L, L->registry, "fasttest_img2", vtab(im2)); set(ma, "mImage", vtab(im2)); set(mb, "mImage", vtab(im2)); }
            if (pick(40) == 0) { Table *m = vm_newtable(); table_sets(L, m, "abs", vcf(celsize)); table_sets(L, m, "sqrt", vcf(celsize)); set(pa, "math", vtab(m)); set(pb, "math", vtab(m)); }   /* an own math table */
            fails += run_pair("Particle:Update", plua, pfast, pa, pb, arg, ticks, r);
        }
        pairs++;
        if (fails > 5) break;
    }
    FastStats st = fast_stats(1);
    printf("fasttest: %lu object pairs, Particle:Update %lu fast / %lu Lua (guard), AnimationClass:Update %lu fast / %lu Lua (guard)\n", pairs, st.part_fast, st.part_slow, st.anim_fast, st.anim_slow);
    if (st.part_fast < 1000 || st.anim_fast < 1000) { printf("FAIL the fast path ran too rarely\n"); fails++; }
    if (st.part_slow == 0 || st.anim_slow == 0) { printf("FAIL no guard failure was exercised\n"); fails++; }
    if (st.part_offscreen_c < (unsigned long)rounds || st.part_offscreen_done < (unsigned long)rounds / 100 || (rounds >= 2000 && st.part_why[PW_OFFSCREEN] == 0)) {   /* scaled: test-gc runs 400 rounds */ printf("FAIL prevent_offscreen was not exercised both ways\n"); fails++; }
    printf("fasttest: Particle:Update(true) (prevent_offscreen) in C: %lu calls, %lu ended off screen; Lua fallbacks by reason: offscreen %lu, fields %lu, anim %lu, color %lu, math %lu, other %lu\n",
           st.part_offscreen_c, st.part_offscreen_done, st.part_why[PW_OFFSCREEN], st.part_why[PW_FIELDS], st.part_why[PW_ANIM], st.part_why[PW_COLOR], st.part_why[PW_MATH], st.part_why[PW_OTHER]);

    {   /* common.FirstAvailableIndex: the original and the C version on random tables (0-based runs with holes, removed entries, string, negative and
         * fractional keys), then with the global next replaced (the C version must defer to the original) */
        static const char *sp[] = {"", "scripts/", "scripts/common/", NULL};      /* common.lua dofile()s common/common.lua */
        vm_script_root = argv[1];
        for (int i = 0; sp[i] || (vm_searchpath[i] = NULL, 0); i++) vm_searchpath[i] = sp[i];
        if (load(argv[1], "common.luc") != 0) { printf("FAIL common.luc did not load\n"); fails++; }
        else {
            char fm[200]; int fi = fast_install_fai(L, fm, sizeof fm);
            printf("%s\n", fm);
            if (fi != 1) { printf("FAIL FirstAvailableIndex not installed\n"); fails++; }
            else {
                Value cm = gl("common"), ffast = table_gets(cm.v.h, "FirstAvailableIndex"), florig = fast_orig_fai();
                int bad = 0, n = 0;
                for (int r = 0; r < 3000 && bad < 3; r++, n++) {
                    Table *t = vm_newtable(); Value tv = vtab(t); table_sets(L, L->registry, "fasttest_fai", tv);
                    int len = pick(40);
                    for (int i = 0; i < len; i++) table_set(L, t, vnum(i), vnum(i));
                    for (int h = pick(4); h > 0; h--) table_set(L, t, vnum(pick(len + 1)), NILV);
                    if (pick(4) == 0) table_sets(L, t, "x", vbool(1));
                    if (pick(5) == 0) table_set(L, t, vnum(-1 - pick(3)), vnum(1));
                    if (pick(6) == 0) table_set(L, t, vnum(pick(10) + 0.5), vnum(1));
                    if (pick(6) == 0) table_set(L, t, vnum(100 + pick(50)), vnum(1));
                    Out x = pcall(florig, &tv, 1), y = pcall(ffast, &tv, 1);
                    if (x.nres != y.nres || x.nres < 1 || x.res[0].t != T_NUM || y.res[0].t != T_NUM || x.res[0].v.n != y.res[0].v.n) {
                        bad++; printf("FAIL FirstAvailableIndex round %d: Lua %g vs C %g\n", r, x.nres > 0 && x.res[0].t == T_NUM ? x.res[0].v.n : -99, y.nres > 0 && y.res[0].t == T_NUM ? y.res[0].v.n : -99);
                    }
                }
                Value oldnext = gl("next");
                table_sets(L, L->globals, "next", vcf(nextrand));   /* a replaced next: both paths must behave the same (here: the same error or result) */
                Value tv = vtab(vm_newtable()); table_sets(L, L->registry, "fasttest_fai", tv);
                Out x = pcall(florig, &tv, 1), y = pcall(ffast, &tv, 1);
                if (x.nres != y.nres || (x.nres < 0 && strcmp(x.err, y.err) != 0)) { bad++; printf("FAIL FirstAvailableIndex with next replaced: %d/%d\n", x.nres, y.nres); }
                table_sets(L, L->globals, "next", oldnext);
                Value nt = NILV; Out e1 = pcall(florig, &nt, 1), e2 = pcall(ffast, &nt, 1);
                if (e1.nres != e2.nres || strcmp(e1.err, e2.err) != 0) { bad++; printf("FAIL FirstAvailableIndex(nil): '%s' vs '%s'\n", e1.err, e2.err); }
                printf("fasttest: FirstAvailableIndex: %d random tables, Lua and C agree%s\n", n, bad ? " NOT" : "");
                fails += bad;
            }
        }
    }

    {   /* timing: a moving, fading sparkle (the valid-word case) for 200,000 updates on each path */
        Value p = newobj("Particle"); table_sets(L, L->registry, "fasttest_t", p);
        Value m = table_gets(p.v.h, "mAnim");
        set(p, "mVX", vnum(0.5)); set(p, "mVY", vnum(-0.3)); set(p, "mResistanceFactor", vnum(0.999)); set(p, "mAlphaFadeRate", vnum(1e-9)); set(p, "mTargetD", vnum(1e12));
        set(m, "mDelay", vnum(3)); set(m, "mMaxCels", vnum(8)); set(m, "mRepeat", vbool(1)); set(m, "mPulse", vbool(1)); set(m, "mPulseSpeed", vnum(2));
        double tl = 0, tf = 0; const int N = 200000;
        for (int pass = 0; pass < 2; pass++) {
            fast_enabled = pass; Value fn = pass ? pfast : plua;
            double t0 = now_s();
            for (int i = 0; i < N; i++) { Value *sp = L->top; sp[0] = fn; sp[1] = p; L->top = sp + 2; vm_call(L, sp, 1); L->top = sp; }
            *(pass ? &tf : &tl) = (now_s() - t0) * 1e9 / N;
        }
        fast_enabled = 1;
        printf("fasttest: one sparkle update %.0f ns in Lua, %.0f ns in C (x%.1f, PC)\n", tl, tf, tf > 0 ? tl / tf : 0);
    }
    printf("fasttest: %s (%d failures)\n", fails ? "FAILED" : "ok", fails);
    vm_free(L);
    return fails;
}
