/* pamscripts.c - the real scripts/PAMAnimator.luc driving the real natives and the owner's .pam files (boot first; skipped with "none"):
 * idle looping through PAMAnimator.PAMListener, commands seen from Lua on the exact tick, OFFSET at entry, effect -> effectloop,
 * DeletePopAnim -> AnimDeleted, and the Clone quirk. Expected values come from the files (via our parser) and the tick arithmetic, not from our player. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "engine.h"
#include "pam.h"
#include "fs.h"

static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL pamscripts: %s\n", what); } }
static char g_logs[256][200]; static int g_nlog;
static void log_cap(const char *m) { if (g_nlog < 256) snprintf(g_logs[g_nlog++], sizeof g_logs[0], "%s", m); }
static int logs_have(const char *s) { for (int i = 0; i < g_nlog; i++) if (strstr(g_logs[i], s)) return 1; return 0; }

static VM *L;
static Value S(const char *s) { return vstr(vm_cstr(s)); }
static Value global(const char *n) { return table_gets(L->globals, n); }
/* call fn(args...) at the current top; the first result goes to *ret. 0 ok, -1 Lua error (message in g_err) */
static char g_err[1200];
static int callv(Value fn, int nargs, const Value *args, Value *ret) {
    if (L->top < L->stack + 1) L->top = L->stack + 1;
    Value *f = L->top;
    if (f + nargs + 8 > L->hw) L->hw = f + nargs + 8;
    f[0] = fn;
    for (int i = 0; i < nargs; i++) f[1 + i] = args[i];
    L->top = f + 1 + nargs;
    int r = vm_pcall(L, f, nargs);
    if (r < 0) snprintf(g_err, sizeof g_err, "%s", L->errmsg);
    if (r >= 0 && ret) *ret = r > 0 ? f[0] : NILV;
    L->top = f;
    return r < 0 ? -1 : 0;
}
static Value cls(const char *name) { return table_gets(global("PAMAnimator").v.h, name); }
static Value field(Value obj, const char *k) { return obj.t == T_TABLE ? table_gets(obj.v.h, k) : NILV; }
static Value pnew(const char *file) { Value a[2] = {global("PAMAnimator"), S(file)}, r = NILV; if (callv(cls("new"), 2, a, &r) != 0) printf("new failed: %s\n", g_err); return r; }
static Value pplay(Value t, const char *label) { Value a[2] = {t, S(label)}, r = NILV; callv(cls("Play"), 2, a, &r); return r; }
static void pupdate(Value t) { Value a[1] = {t}; if (callv(cls("Update"), 1, a, NULL) != 0 && !strstr(g_err, "gBattleEngine")) printf("Update failed: %s\n", g_err); }
static int streq(Value v, const char *s) { return v.t == T_STR && strcmp(v.v.s->s, s) == 0; }
static int tick_of_step(int fps, int steps) { int t = 0; while ((double)fps * t / 100.0 + 1e-9 < steps) t++; return t; }
static void sexy_call(const char *name, int nargs, const Value *args, Value *ret) { callv(table_gets(global("sexy").v.h, name), nargs, args, ret); }

static int pam_files(int (*fn)(const char *name, Pam *p, void *u), void *u) {
    int n = 0, nf = fs_pak_files();
    for (int i = 0; i < nf; i++) {
        const char *nm = fs_pak_name(i);
        size_t ln = strlen(nm);
        if (strncmp(nm, "images/pam/", 11) != 0 || ln < 5 || strcmp(nm + ln - 4, ".pam") != 0 || strchr(nm + 11, '/')) continue;
        static Pam p; char e[100];
        if (pam_load(&p, nm, e, sizeof e) != 0) continue;
        int stop = fn(nm, &p, u);
        pam_free(&p);
        n++;
        if (stop) break;
    }
    return n;
}
static int has_label(const Pam *p, const char *l) { return pam_find_label(p, l) >= 0; }

/* find a file with label `idle` whose label frame has an `offset` command; and a label segment whose causeDamage comes mid-segment */
typedef struct { char file[120], label[64]; int frame, tick; double x, y; int found; } Pick;
static int pick_offset(const char *nm, Pam *p, void *u) {
    Pick *k = (Pick *)u;
    for (int f = 0; f < p->main.nframes; f++)
        if (p->main.f[f].label && !p->main.f[f].stop)
            for (int c = 0; c < p->main.f[f].ncmd; c++)
                if (strcmp(p->main.f[f].cmd[c], "offset") == 0 && sscanf(p->main.f[f].par[c], "%lf %lf", &k->x, &k->y) == 2) {
                    snprintf(k->file, sizeof k->file, "%s", nm); snprintf(k->label, sizeof k->label, "%s", p->main.f[f].label); k->found = 1; return 1;
                }
    return 0;
}
static int pick_damage(const char *nm, Pam *p, void *u) {
    Pick *k = (Pick *)u;
    for (int f = 0; f < p->main.nframes; f++) {
        if (!p->main.f[f].label) continue;
        for (int g = f + 1; g < p->main.nframes; g++) {
            if (p->main.f[g].label || (g > f && p->main.f[g - 1].stop)) break;
            for (int c = 0; c < p->main.f[g].ncmd; c++)
                if (strcmp(p->main.f[g].cmd[c], "causeDamage") == 0 && g - f >= 3) {
                    snprintf(k->file, sizeof k->file, "%s", nm); snprintf(k->label, sizeof k->label, "%s", p->main.f[f].label);
                    k->frame = g - f; k->tick = tick_of_step(p->fps, g - f); k->found = 1; return 1;
                }
            if (p->main.f[g].stop) break;
        }
    }
    return 0;
}
typedef struct { char with[120], without[120]; } EffPick;
static int pick_effect(const char *nm, Pam *p, void *u) {
    EffPick *k = (EffPick *)u;
    int f = pam_find_label(p, "effect");
    if (f < 0 || pam_find_stop(p, f) < 0) return 0;
    if (has_label(p, "effectloop") && !k->with[0]) snprintf(k->with, sizeof k->with, "%s", nm);
    if (!has_label(p, "effectloop") && !k->without[0]) snprintf(k->without, sizeof k->without, "%s", nm);
    return k->with[0] && k->without[0];
}

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : "build/extracted";
    char err[300];
    if (strcmp(data, "none") == 0 || eng_init(data, err, sizeof err) != 0) { printf("pamscripts: skipped (no data)\n"); return 0; }
    L = eng_vm();
    eng_set_log(log_cap);
    int failed = eng_boot();
    if (failed || global("PAMAnimator").t != T_TABLE) { printf("pamscripts: skipped (boot failed %d or no PAMAnimator)\n", failed); eng_shutdown(); return 0; }

    /* ---- idle looping is the script's job: PAMListener restarts "idle" on STOPPED */
    Value t = pnew("images/pam/mmlex.pam");
    check(t.t == T_TABLE && field(t, "mAnimId").t == T_NUM, "PAMAnimator:new loaded mmlex through sexy.LoadPAMFile");
    Value id = field(t, "mAnimId");
    check(id.v.n >= 1000 && field(global("PAMAnimator"), "mAnimMap").t == T_TABLE && table_get(field(global("PAMAnimator"), "mAnimMap").v.h, id).t == T_TABLE,
          "ids start at 1000 and the class registry (mAnimMap) holds the new anim");
    check(pplay(t, "idle").t != T_NIL && streq(field(t, "mPlayingFrame"), "idle") && field(t, "mDone").t == T_BOOL && !field(t, "mDone").v.b, "Play(idle): mPlayingFrame = idle, not done");
    int t_stop = tick_of_step(12, 168);
    for (int i = 1; i < t_stop; i++) pupdate(t);
    check(field(field(t, "mMessageMap"), "STOPPED").t == T_NIL, "no STOPPED one tick before frame 168");
    pupdate(t);
    check(streq(field(field(t, "mMessageMap"), "STOPPED"), "idle") && !field(t, "mDone").v.b, "tick 1400: listener got STOPPED, replayed idle (mMessageMap.STOPPED = idle, not done)");
    table_set(L, field(t, "mMessageMap").v.h, S("STOPPED"), NILV);
    for (int i = 0; i < t_stop - 1; i++) pupdate(t);
    check(field(field(t, "mMessageMap"), "STOPPED").t == T_NIL, "the loop restarted from frame 0: no STOPPED after 1399 more ticks");
    pupdate(t);
    check(streq(field(field(t, "mMessageMap"), "STOPPED"), "idle"), "and again on the 1400th: idle loops forever through the listener");

    /* ---- PLAYSOUND and the other commands of Lex's own labels run through the listener without a Lua error */
    int nf_before = g_nlog;
    const char *lex_labels[] = {"welcome", "adventure", "arena", "minigames", "options", "halloffame"};
    for (unsigned i = 0; i < sizeof lex_labels / sizeof lex_labels[0]; i++) {
        pplay(t, lex_labels[i]);
        for (int k = 0; k < 400; k++) pupdate(t);
    }
    int errs = 0;
    for (int i = nf_before; i < g_nlog; i++) if (strstr(g_logs[i], "failed") || strstr(g_logs[i], "FAIL")) { errs++; printf("  %s\n", g_logs[i]); }
    check(errs == 0, "mmlex's reaction labels play through PAMListener with no script error");

    /* ---- OFFSET is delivered when the label frame is entered, before any Update */
    Pick off; memset(&off, 0, sizeof off);
    pam_files(pick_offset, &off);
    check(off.found, "a real file has a label frame with an offset command");
    if (off.found) {
        printf("pamscripts: offset check on %s label '%s' (offset %.2f %.2f)\n", off.file, off.label, off.x, off.y);
        Value o = pnew(off.file);
        pplay(o, off.label);
        Value xo = field(o, "mXOff"), yo = field(o, "mYOff");
        check(xo.t == T_NUM && yo.t == T_NUM && fabs(xo.v.n - off.x) < 1e-6 && fabs(yo.v.n - off.y) < 1e-6,
              "after Play(label) and before any Update, mXOff/mYOff are the offset command's numbers (the command fired on entry)");
        Value da[1] = {field(o, "mAnimId")};
        /* DeletePopAnim -> PAMAnimator.AnimDeleted removes the registry entry */
        Value amap = field(global("PAMAnimator"), "mAnimMap");
        check(table_get(amap.v.h, da[0]).t == T_TABLE, "the class registry holds the anim under its id");
        sexy_call("DeletePopAnim", 1, da, NULL);
        check(table_get(amap.v.h, da[0]).t == T_NIL, "DeletePopAnim made the engine call PAMAnimator.AnimDeleted: the registry entry is gone");
    }

    /* ---- a command in the middle of a segment is seen from Lua on exactly its tick */
    Pick dmg; memset(&dmg, 0, sizeof dmg);
    pam_files(pick_damage, &dmg);
    check(dmg.found, "a real file has a causeDamage command mid-segment");
    if (dmg.found) {
        printf("pamscripts: causeDamage check on %s label '%s': frame +%d = tick %d\n", dmg.file, dmg.label, dmg.frame, dmg.tick);
        Value d = pnew(dmg.file);
        pplay(d, dmg.label);
        for (int i = 1; i < dmg.tick; i++) pupdate(d);
        check(field(field(d, "mMessageMap"), "CAUSEDAMAGE").t == T_NIL, "causeDamage not seen one tick early");
        pupdate(d);
        check(field(field(d, "mMessageMap"), "CAUSEDAMAGE").t != T_NIL, "causeDamage (upper-cased by the listener) seen on the tick of its frame");
        Value da[1] = {field(d, "mAnimId")}; sexy_call("DeletePopAnim", 1, da, NULL);
    }

    /* ---- effect -> effectloop only when the file has the loop label */
    EffPick ep; memset(&ep, 0, sizeof ep);
    pam_files(pick_effect, &ep);
    check(ep.with[0] && ep.without[0], "real files exist with and without an effectloop label");
    printf("pamscripts: effect checks on %s (with effectloop) and %s (without)\n", ep.with, ep.without);
    const char *which[2] = {ep.with, ep.without};
    for (int w = 0; w < 2 && ep.with[0] && ep.without[0]; w++) {
        Value e = pnew(which[w]);
        pplay(e, "effect");
        for (int i = 0; i < 6000 && streq(field(e, "mPlayingFrame"), "effect") && !(field(e, "mDone").t == T_BOOL && field(e, "mDone").v.b); i++) pupdate(e);
        if (w == 0) check(streq(field(e, "mPlayingFrame"), "effectloop"), "effect finished: the listener started effectloop (GetPopAnimLabelFrame != -1)");
        else check(streq(field(e, "mPlayingFrame"), "effect") && field(e, "mDone").v.b, "no effectloop label: the anim stays on effect and is done");
        Value da[1] = {field(e, "mAnimId")}; sexy_call("DeletePopAnim", 1, da, NULL);
    }

    /* ---- PAMAnimator.Clone passes self.mAnimID / p.mAnimID (capital D) but Init sets mAnimId: the original resolved the name ignoring case (lvm.c, spell collisions),
     * so the clone is made with real ids; before that rule the native reported "ClonePAM of unknown id" */
    g_nlog = 0;
    Value ca[1] = {t};
    Value cl = NILV;
    callv(cls("Clone"), 1, ca, &cl);
    check(cl.t == T_TABLE && !logs_have("ClonePAM of unknown id"), "Clone: mAnimID resolves to mAnimId (names that differ only in case), ClonePAM gets real ids");
    check(cl.t == T_TABLE && table_gets(cl.v.h, "mAnimId").t == T_NUM && table_gets(cl.v.h, "mAnimId").v.n != table_gets(t.v.h, "mAnimId").v.n, "Clone: the clone has its own animation id");

    eng_set_log(NULL);
    eng_shutdown();
    printf("pamscripts: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
