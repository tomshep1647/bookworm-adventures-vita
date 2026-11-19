/* fastpath.c - Particle:Update and AnimationClass:Update in C (see fastpath.h, docs/fastpath.md).
 *
 * Each native is a line-by-line translation of the function's bytecode (python3 tools/dis.py build/extracted/scripts/Particle.luc -f 59,
 * AnimationClass.luc -f 167); the comments give the source lines. Equivalence rests on guards checked before anything is written:
 *  - every field the function writes, or does arithmetic or an ordered comparison on, is a live field of the object's own table
 *    (so GETMEMBER returns it, SETMEMBER overwrites it in place: no metamethod, no global, no insertion) and is a number where the
 *    bytecode does arithmetic on it (the VM's ADD would coerce strings; those take the Lua path);
 *  - fields that are only tested for truth are read with vm_getmember (exact GETMEMBER: own field, __index chain, then the global);
 *  - math.abs / math.sqrt as seen from the object are the VM's own natives; Particle's prevent_offscreen and AnimationClass's
 *    mRandomize (they call GetCelWidth and sexy.NextRand) take the Lua path.
 * When a guard fails the original Lua function runs instead, with the same arguments. Reads made by the guards are repeated by the
 * Lua path; that only matters for an __index *function* with side effects on these classes, and the scripts have none (their __index are tables).
 * The equivalence test (tests/fasttest.c) runs both on copies of the same objects and compares every field after every call. */
#include "fastpath.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

int fast_enabled = 1;
static FastStats g_st;
FastStats fast_stats(int reset) { FastStats s = g_st; if (reset) memset(&g_st, 0, sizeof g_st); return s; }

enum {
    K_mDone, K_mDelay, K_mDelayStep, K_mRotAngle, K_mRotSpeed, K_mAtTarget, K_mAnim, K_mXOff, K_mVX, K_mVY, K_mGravity, K_mYOff, K_mDX, K_mDY,
    K_mTargetDX, K_mTargetDY, K_mTargetD, K_mDieAfterTarget, K_mResistanceFactor, K_mAlphaFadeRate, K_mColor, K_a, K_Update, K_math, K_abs, K_sqrt,
    K_mPaused, K_mUpdateCnt, K_mStartDelay, K_mRepeatDelayCounter, K_mPulse, K_mPulseDir, K_mPulseIntensity, K_mPulseSpeed, K_mPulseMax, K_mPulseOnce,
    K_mPulseMin, K_mFadeDir, K_mFadeRate, K_mRandomize, K_mPingPong, K_mPingPongDir, K_mCel, K_mMaxCels, K_mRepeat, K_mRepeatDelay,
    K_mImage, K_GetCelWidth, K_GetCelHeight, K_gAppWidth, K_gAppHeight, NK
};
static const char *const knames[NK] = {
    "mDone", "mDelay", "mDelayStep", "mRotAngle", "mRotSpeed", "mAtTarget", "mAnim", "mXOff", "mVX", "mVY", "mGravity", "mYOff", "mDX", "mDY",
    "mTargetDX", "mTargetDY", "mTargetD", "mDieAfterTarget", "mResistanceFactor", "mAlphaFadeRate", "mColor", "a", "Update", "math", "abs", "sqrt",
    "mPaused", "mUpdateCnt", "mStartDelay", "mRepeatDelayCounter", "mPulse", "mPulseDir", "mPulseIntensity", "mPulseSpeed", "mPulseMax", "mPulseOnce",
    "mPulseMin", "mFadeDir", "mFadeRate", "mRandomize", "mPingPong", "mPingPongDir", "mCel", "mMaxCels", "mRepeat", "mRepeatDelay",
    "mImage", "GetCelWidth", "GetCelHeight", "gAppWidth", "gAppHeight"};
static Str *K[NK];                 /* interned; kept alive by the registry table "eng_fast" */
static Value g_part, g_anim, g_abs, g_sqrt;   /* zero = nil until installed */   /* originals and math natives (also in the registry) */
Value fast_orig_particle(void) { return g_part; }
Value fast_orig_anim(void) { return g_anim; }

#define KV(i) vstr(K[i])
static int truthy(Value v) { return !(v.t == T_NIL || (v.t == T_BOOL && !v.v.b)); }
static Value *num(Table *t, int k) { Value *p = vm_rawslot(t, K[k]); return p && p->t == T_NUM ? p : NULL; }
static int same_cf(Value a, Value b) { return a.t == T_CFUNC && b.t == T_CFUNC && a.v.f == b.v.f; }
/* the host's Image:GetCelWidth / GetCelHeight natives (fast_set_cel_natives): pure, one number result. NULL = prevent_offscreen always takes the Lua path. */
static CFn g_celw, g_celh;
static int call_on_stack(VM *L, Value fn, const Value *args, int n, int keep);
void fast_set_cel_natives(CFn w, CFn h) { g_celw = w; g_celh = h; }
static int is_cf(Value v, CFn f) { return f && v.t == T_CFUNC && v.v.f == f; }
/* img:GetCelWidth() through the registered native: its one number result */
static double cel_call(VM *L, CFn f, Value img) {
    int r = call_on_stack(L, vcf(f), &img, 1, 1);
    if (r < 1 || L->rbuf[0].t != T_NUM) vm_error(L, "attempt to perform arithmetic on a %s value", r < 1 ? "nil" : vm_typename(L->rbuf[0].t));
    return L->rbuf[0].v.n;
}

/* fn(args) on the VM stack above the native's own frame; results copied to rbuf (what a native returns). Errors propagate as in the Lua path. */
static int call_on_stack(VM *L, Value fn, const Value *args, int n, int keep) {
    Value *f = L->top, *saved = L->top;
    f[0] = fn;
    for (int i = 0; i < n; i++) f[1 + i] = args[i];
    L->top = f + 1 + n;
    int r = vm_call(L, f, n);
    if (keep) { if (r > RBUF) r = RBUF; for (int i = 0; i < r; i++) L->rbuf[i] = f[i]; } else r = 0;
    L->top = saved;
    return r;
}

/* ---- AnimationClass:Update (AnimationClass.lua:167-276) ---- */
static int anim_native(VM *L, Value *a, int n);
static void anim_run(VM *L, Value self) {
    Table *s;
    Value *uc, *sd, *rdc, *rdl, *pdir, *pint, *pspd, *pmax, *pmin, *fd, *frate, *dl, *cel, *mc, *ppd, *done, *ca = NULL;
    if (!fast_enabled || self.t != T_TABLE) goto slow;
    s = self.v.h;
    if (!(uc = num(s, K_mUpdateCnt)) || !(sd = num(s, K_mStartDelay)) || !(rdc = num(s, K_mRepeatDelayCounter)) || !(rdl = num(s, K_mRepeatDelay)) ||
        !(pdir = num(s, K_mPulseDir)) || !(pint = num(s, K_mPulseIntensity)) || !(pspd = num(s, K_mPulseSpeed)) || !(pmax = num(s, K_mPulseMax)) ||
        !(pmin = num(s, K_mPulseMin)) || !(fd = num(s, K_mFadeDir)) || !(frate = num(s, K_mFadeRate)) || !(dl = num(s, K_mDelay)) ||
        !(cel = num(s, K_mCel)) || !(mc = num(s, K_mMaxCels)) || !(ppd = num(s, K_mPingPongDir)) || !(done = vm_rawslot(s, K[K_mDone])))
        goto slow;
    if (fd->v.n != 0) { Value c = vm_getmember(L, self, KV(K_mColor)); if (c.t != T_TABLE || !(ca = num(c.v.h, K_a))) goto slow; }
    if (truthy(vm_getmember(L, self, KV(K_mRandomize)))) goto slow;          /* 271: sexy.NextRand() */
    g_st.anim_fast++;

    if (truthy(vm_getmember(L, self, KV(K_mPaused)))) return;               /* 169 */
    uc->v.n = uc->v.n + 1;                                                   /* 172 */
    if (0 < sd->v.n) { sd->v.n = sd->v.n - 1; return; }                      /* 173-176 */
    if (0 < rdc->v.n) { rdc->v.n = rdc->v.n - 1; if (0 < rdc->v.n) return; } /* 179-183 */
    if (truthy(vm_getmember(L, self, KV(K_mPulse)))) {                       /* 187-203 */
        if (pdir->v.n == 1) {
            pint->v.n = pint->v.n + pspd->v.n;
            if (pmax->v.n <= pint->v.n) { *pint = *pmax; if (!truthy(vm_getmember(L, self, KV(K_mPulseOnce)))) *pdir = vnum(0); }
        } else {
            pint->v.n = pint->v.n - pspd->v.n;
            if (pint->v.n <= pmin->v.n) { *pint = *pmin; if (!truthy(vm_getmember(L, self, KV(K_mPulseOnce)))) *pdir = vnum(1); }
        }
    }
    if (!(fd->v.n == 0)) {                                                   /* 207-216 */
        ca->v.n = ca->v.n + frate->v.n * fd->v.n;
        if (ca->v.n <= 0) { *ca = vnum(0); *fd = vnum(0); }
        else if (255 <= ca->v.n) { *ca = vnum(255); *fd = vnum(0); }
    }
    if (0 < dl->v.n && !truthy(*done)) {                                     /* 219 */
        double x = uc->v.n, y = dl->v.n;
        if (x - floor(x / y) * y == 0) {                                     /* 221: the VM's MOD */
            int pp = truthy(vm_getmember(L, self, KV(K_mPingPong)));
            double inc = 1;                                                  /* 225-227 */
            if (pp && ppd->v.n == 0) inc = -1;
            cel->v.n = cel->v.n + inc;                                       /* 230 */
            int hit = (!pp || ppd->v.n == 1) ? mc->v.n <= cel->v.n : cel->v.n < 0;   /* 231-236 */
            if (hit) {
                int rep = truthy(vm_getmember(L, self, KV(K_mRepeat)));
                if (rep && !pp) { *cel = vnum(0); *rdc = *rdl; }              /* 240-242 */
                else if (pp && ppd->v.n == 1) {                              /* 243-252 */
                    cel->v.n = cel->v.n - 2;
                    if (cel->v.n < 0) *cel = vnum(0);
                    if (!rep) *done = vbool(1); else { *rdc = *rdl; *ppd = vnum(0); }
                } else if (pp && ppd->v.n == 0) {                            /* 254-263 */
                    *cel = vnum(1);
                    if (mc->v.n <= cel->v.n) *cel = vnum(0);
                    if (!rep) *done = vbool(1); else { *ppd = vnum(1); *rdc = *rdl; }
                } else { cel->v.n = cel->v.n - inc; *done = vbool(1); }      /* 265-266 */
            }
        }
    }
    return;
slow:
    g_st.anim_slow++;
    call_on_stack(L, g_anim, &self, 1, 0);
}
static int anim_native(VM *L, Value *a, int n) { anim_run(L, n > 0 ? a[0] : NILV); return 0; }

/* ---- Particle:Update(prevent_offscreen) (Particle.lua:59-130) ---- */
static int ret_b(VM *L, int b) { return vm_ret(L, vbool(b)); }
static int part_native(VM *L, Value *a, int n) {
    Table *s, *an;
    Value self, anim, img = NILV, *done, *att, *dly, *dstp, *rot, *rsp, *vx, *vy, *grav, *dx, *dy, *tdx, *tdy, *td, *res, *afr, *xo, *yo, *ca = NULL, *aw = NULL, *ah = NULL;
    int offs = 0;
    int why = PW_OTHER;
    if (!fast_enabled || n < 1 || a[0].t != T_TABLE) goto slow;
    offs = n > 1 && truthy(a[1]);                                            /* 99-106 run only with prevent_offscreen */
    if (offs && !g_celw) { why = PW_OFFSCREEN; goto slow; }   /* 99-106: prevent_offscreen calls the image's GetCelWidth/Height */
    self = a[0]; s = self.v.h;
    if (!(done = vm_rawslot(s, K[K_mDone])) || !(att = vm_rawslot(s, K[K_mAtTarget])) || !(dly = num(s, K_mDelay)) || !(dstp = num(s, K_mDelayStep)) ||
        !(rot = num(s, K_mRotAngle)) || !(rsp = num(s, K_mRotSpeed)) || !(vx = num(s, K_mVX)) || !(vy = num(s, K_mVY)) || !(grav = num(s, K_mGravity)) ||
        !(dx = num(s, K_mDX)) || !(dy = num(s, K_mDY)) || !(tdx = num(s, K_mTargetDX)) || !(tdy = num(s, K_mTargetDY)) || !(td = num(s, K_mTargetD)) ||
        !(res = num(s, K_mResistanceFactor)) || !(afr = num(s, K_mAlphaFadeRate))) { why = PW_FIELDS; goto slow; }
    anim = vm_getmember(L, self, KV(K_mAnim));
    if (anim.t != T_TABLE) { why = PW_ANIM; goto slow; }
    an = anim.v.h;
    if (!(xo = num(an, K_mXOff)) || !(yo = num(an, K_mYOff))) { why = PW_ANIM; goto slow; }
    if (0 < afr->v.n) { Value c = vm_gettable(L, anim, KV(K_mColor)); if (c.t != T_TABLE || !(ca = num(c.v.h, K_a))) { why = PW_COLOR; goto slow; } }
    if (offs) {   /* 100-103 read mAnim.mImage, call its GetCelWidth/GetCelHeight and compare with the globals gAppWidth/gAppHeight: all checked here, before any write
                   * (the writes above line 99 touch none of them); the natives must be the host's own (pure, one number), the globals plain numbers */
        img = vm_gettable(L, anim, KV(K_mImage));
        if (img.t != T_TABLE || !is_cf(vm_gettable(L, img, KV(K_GetCelWidth)), g_celw) || !is_cf(vm_gettable(L, img, KV(K_GetCelHeight)), g_celh) ||
            !(aw = num(L->globals, K_gAppWidth)) || !(ah = num(L->globals, K_gAppHeight)) || L->globals->meta) { why = PW_OFFSCREEN; goto slow; }
    }
    {   Value m = vm_getmember(L, self, KV(K_math));
        if (m.t != T_TABLE || !same_cf(vm_gettable(L, m, KV(K_abs)), g_abs) || !same_cf(vm_gettable(L, m, KV(K_sqrt)), g_sqrt)) { why = PW_MATH; goto slow; } }
    g_st.part_fast++; if (offs) g_st.part_offscreen_c++;

    if (truthy(*done)) return ret_b(L, 1);                                   /* 61 */
    if (0 < dly->v.n) dly->v.n = dly->v.n - dstp->v.n;                       /* 62 */
    if (0 < dly->v.n) return ret_b(L, 0);                                    /* 63 */
    rot->v.n = rot->v.n + rsp->v.n;                                          /* 65 */
    if (!truthy(*att)) {                                                     /* 67-93 */
        xo->v.n = xo->v.n + vx->v.n;
        vy->v.n = vy->v.n + grav->v.n;
        yo->v.n = yo->v.n + vy->v.n;
        dx->v.n = dx->v.n + vx->v.n;
        dy->v.n = dy->v.n + vy->v.n;
        if ((0 < tdx->v.n && tdx->v.n <= fabs(dx->v.n)) || (0 < tdy->v.n && tdy->v.n <= fabs(dy->v.n))) {   /* 75-81 */
            *att = vbool(1);
            if (truthy(vm_getmember(L, self, KV(K_mDieAfterTarget)))) return ret_b(L, 1);
        }
        if (0 < td->v.n) {                                                   /* 83-92 */
            double xs = dx->v.n * dx->v.n, ys = dy->v.n * dy->v.n;
            if (td->v.n <= sqrt(xs + ys)) { *att = vbool(1); if (truthy(vm_getmember(L, self, KV(K_mDieAfterTarget)))) return ret_b(L, 1); }
        }
    }
    vx->v.n = vx->v.n * res->v.n;                                            /* 96 */
    vy->v.n = vy->v.n * res->v.n;                                            /* 97 */
    if (offs && (xo->v.n + cel_call(L, g_celw, img) < 0 || aw->v.n < xo->v.n || ah->v.n < yo->v.n || yo->v.n + cel_call(L, g_celh, img) < 0)) {   /* 99-106 */
        g_st.part_offscreen_done++;
        *done = vbool(1); return ret_b(L, 1);
    }
    if (0 < afr->v.n && 0 < ca->v.n) {                                       /* 111-119 */
        ca->v.n = ca->v.n - afr->v.n;
        if (ca->v.n <= 0) { *ca = vnum(0); *done = vbool(1); return ret_b(L, 1); }
    }
    {   /* 122: self.mAnim:Update(); slots are not used after this call (a Lua Update may insert into these tables) */
        Value u = vm_gettable(L, anim, KV(K_Update));
        if (u.t == T_CFUNC && u.v.f == anim_native) anim_run(L, anim);
        else call_on_stack(L, u, &anim, 1, 0);
    }
    anim = vm_getmember(L, self, KV(K_mAnim));                               /* 124-126 */
    if (truthy(vm_gettable(L, anim, KV(K_mDone)))) { vm_setmember(L, self, KV(K_mDone), vbool(1)); return ret_b(L, 1); }
    return ret_b(L, 0);                                                      /* 129 */
slow:
    g_st.part_slow++; g_st.part_why[why]++;
    return call_on_stack(L, g_part, a, n, 1);
}

/* ---- install ---- */
static uint32_t code_hash(const Proto *p) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < p->ncode; i++) for (int b = 0; b < 4; b++) { h ^= (p->code[i] >> (8 * b)) & 0xff; h *= 16777619u; }
    return h;
}
/* what the natives were translated from: the method's first line, parameter count, instruction count and FNV-1a of the code */
static int is_orig(Value f, int line, int np, int ncode, uint32_t hash, uint32_t *got) {
    if (f.t != T_LFUNC) return 0;
    const Proto *p = f.v.c->p;
    *got = code_hash(p);
    return p->linedefined == line && p->np == np && p->ncode == ncode && *got == hash;
}
#define PART_HASH 0x38032e53u
#define ANIM_HASH 0x9a477011u
int fast_install(VM *L, char *msg, size_t msgsz) {
    Value P = table_gets(L->globals, "Particle"), A = table_gets(L->globals, "AnimationClass"), M = table_gets(L->globals, "math");
    if (g_part.t != T_NIL) { snprintf(msg, msgsz, "fast path: already installed"); return 2; }
    if (P.t != T_TABLE || A.t != T_TABLE || M.t != T_TABLE) { snprintf(msg, msgsz, "fast path: not installed (Particle/AnimationClass/math not loaded)"); return 0; }
    Value pu = table_gets(P.v.h, "Update"), au = table_gets(A.v.h, "Update"), ab = table_gets(M.v.h, "abs"), sq = table_gets(M.v.h, "sqrt");
    uint32_t hp = 0, ha = 0;
    int okp = is_orig(pu, 59, 2, 174, PART_HASH, &hp), oka = is_orig(au, 167, 1, 215, ANIM_HASH, &ha);
    if (!okp || !oka || ab.t != T_CFUNC || sq.t != T_CFUNC) {
        snprintf(msg, msgsz, "fast path: not installed (Particle.Update %s, hash %08lx; AnimationClass.Update %s, hash %08lx; math natives %s)", okp ? "ok" : "differs", (unsigned long)hp,
                 oka ? "ok" : "differs", (unsigned long)ha, ab.t == T_CFUNC && sq.t == T_CFUNC ? "ok" : "replaced");
        return 0;
    }
    Table *reg = vm_newtable();
    table_sets(L, L->registry, "eng_fast", vtab(reg));
    for (int i = 0; i < NK; i++) { K[i] = vm_cstr(knames[i]); table_set(L, reg, vnum(i), vstr(K[i])); }
    table_sets(L, reg, "particle", pu); table_sets(L, reg, "anim", au);
    g_part = pu; g_anim = au; g_abs = ab; g_sqrt = sq;
    table_sets(L, P.v.h, "Update", vcf(part_native));
    table_sets(L, A.v.h, "Update", vcf(anim_native));
    snprintf(msg, msgsz, "fast path: Particle.Update and AnimationClass.Update run in C (originals kept for guard failures)");
    return 2;
}

/* ---- common.FirstAvailableIndex(t) (common.lua:270-282) ----
 *   local lIndex = -1; for key, val in t do if key == lIndex + 1 then lIndex = lIndex + 1 else return lIndex + 1 end end; return lIndex + 1
 * The first gap in the keys 0, 1, 2, ... as `next` visits them. Called by common.Append for every new particle and animation, so creating the
 * gravestone's ~160 particles walked the list ~160 times in bytecode (T3: ~17 ms of the stage change on the Vita). Here the walk is table_next, which is
 * what the global `next` (the iterator TFORPREP installs for a table) does; the guard checks `next` is still the VM's own. Anything else: the original. */
static Value g_fai, g_next;
static int fai_native(VM *L, Value *a, int n) {
    if (!fast_enabled || n < 1 || a[0].t != T_TABLE || !same_cf(table_gets(L->globals, "next"), g_next)) return call_on_stack(L, g_fai, a, n, 1);
    double idx = -1;
    Value k = NILV, ok, ov;
    while (table_next(a[0].v.h, k, &ok, &ov) > 0) {
        k = ok;
        if (ok.t == T_NUM && ok.v.n == idx + 1) idx = idx + 1;
        else return vm_ret(L, vnum(idx + 1));
    }
    return vm_ret(L, vnum(idx + 1));
}
#define FAI_HASH 0xa521c35du
int fast_install_fai(VM *L, char *msg, size_t msgsz) {
    Value C = table_gets(L->globals, "common"), nx = table_gets(L->globals, "next");
    if (g_fai.t != T_NIL) { snprintf(msg, msgsz, "fast path: FirstAvailableIndex already installed"); return 1; }
    if (C.t != T_TABLE || nx.t != T_CFUNC) { snprintf(msg, msgsz, "fast path: FirstAvailableIndex not installed (common or next missing)"); return 0; }
    Value f = table_gets(C.v.h, "FirstAvailableIndex");
    uint32_t h = 0;
    if (!is_orig(f, 270, 1, 16, FAI_HASH, &h)) { snprintf(msg, msgsz, "fast path: FirstAvailableIndex not installed (bytecode differs, hash %08lx)", (unsigned long)h); return 0; }
    table_sets(L, L->registry, "eng_fast_fai", f);
    g_fai = f; g_next = nx;
    table_sets(L, C.v.h, "FirstAvailableIndex", vcf(fai_native));
    snprintf(msg, msgsz, "fast path: common.FirstAvailableIndex runs in C");
    return 1;
}
Value fast_orig_fai(void) { return g_fai; }
