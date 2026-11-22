/* pamnative.c - the sexy.*PopAnim natives against the owner's real .pam files (main.pak or build/extracted; skipped with "none"):
 * error wording, label lookup, events on the exact tick, clone/delete/AnimDeleted, callback changes, mod files, recursion limit.
 * The listener is a C function registered as the global T.cb, called through the same string-name path the scripts use ("T.cb"). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"
#include "pam.h"
#include "fs.h"

static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL pamnative: %s\n", what); } }

typedef struct { int id, tick; char cmd[48], par[64]; } Ev;
static Ev g_ev[400]; static int g_nev, g_tick, g_deleted[8], g_ndel;
static char g_logs[64][160]; static int g_nlog;
static void log_cap(const char *m) { if (g_nlog < 64) snprintf(g_logs[g_nlog++], sizeof g_logs[0], "%s", m); }
static int logs_have(const char *s) { for (int i = 0; i < g_nlog; i++) if (strstr(g_logs[i], s)) return 1; return 0; }

static int call_native(const char *name, int nargs, const Value *args, Value *ret);
static int g_replay;            /* on STOPPED call PlayPopAnim(g_label, id) again */
static char g_label[64];
static int cb(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 3 || g_nev >= 400) return 0;
    Ev *e = &g_ev[g_nev++];
    e->id = (int)a[0].v.n; e->tick = g_tick;
    snprintf(e->cmd, sizeof e->cmd, "%s", a[1].v.s->s); snprintf(e->par, sizeof e->par, "%s", a[2].v.s->s);
    if (g_replay && strcmp(e->cmd, "STOPPED") == 0) {
        Value args[2] = {vstr(vm_cstr(g_label)), vnum(e->id)};
        call_native("PlayPopAnim", 2, args, NULL);
    }
    return 0;
}
static int cb2(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; g_nev += 1000; return 0; }       /* marks "the other callback ran" */
static int deleted(VM *Lx, Value *a, int n) { (void)Lx; if (n > 0 && g_ndel < 8) g_deleted[g_ndel++] = (int)a[0].v.n; return 0; }

static Table *global_table(const char *name) {
    VM *L = eng_vm();
    Value v = table_gets(L->globals, name);
    return v.t == T_TABLE ? v.v.h : NULL;
}
/* call sexy.NAME(args...) like a script would; returns 0, or -1 with the Lua error message in g_err */
static char g_err[1200];
static int call_native(const char *name, int nargs, const Value *args, Value *ret) {
    VM *L = eng_vm();
    Value fn = table_gets(global_table("sexy"), name);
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
static Value S(const char *s) { return vstr(vm_cstr(s)); }
static int load(const char *file, const char *cbname, int id) {
    Value a[3] = {S(file), cbname ? S(cbname) : NILV, vnum(id)};
    return call_native("LoadPAMFile", 3, a, NULL);
}
static int play(const char *label, int id) { Value a[2] = {S(label), vnum(id)}, r; return call_native("PlayPopAnim", 2, a, &r) == 0 && r.t == T_BOOL && r.v.b; }
static void update(int id) { Value a[1] = {vnum(id)}; g_tick++; call_native("UpdatePopAnim", 1, a, NULL); }
static int label_frame(const char *label, int id) { Value a[2] = {S(label), vnum(id)}, r; call_native("GetPopAnimLabelFrame", 2, a, &r); return r.t == T_NUM ? (int)r.v.n : -999; }
static void del(int id) { Value a[1] = {vnum(id)}; call_native("DeletePopAnim", 1, a, NULL); }

/* the tick at which frame `steps` after a Play is reached: smallest t with floor(fps * t / 100 + eps) >= steps (the arithmetic, not our code) */
static int tick_of_step(int fps, int steps) { int t = 0; while ((double)fps * t / 100.0 + 1e-9 < steps) t++; return t; }

/* T21: chapter 3's sea (MG1-3.pam): the swell sprite (50 frames) inside 10-frame stage segments that the arena replays on STOPPED must keep cycling */
static void sea_replay(void *u, PamAnim *a, const char *c, const char *p) { (void)u; if (strcmp(c, "STOPPED") == 0) pam_anim_play(a, p); }
static float g_sea_dy; static int g_sea_seen;
static void sea_quad(Painter *pt, const char *key, const Image *img, const GfxQuad *q) {
    (void)pt; (void)img;
    if (!g_sea_seen && key && strstr(key, "ceanswell")) { g_sea_dy = q->dy; g_sea_seen = 1; }
}
static int sea_positions(void) {          /* distinct y of the first swell copy over 6 s of stage 2, -1 if the file is missing */
    char e[200];
    PamAnim *a = pam_anim_load("images/pam/MG1-3.pam", sea_replay, NULL, e, sizeof e);
    if (!a) return -1;
    pam_anim_play(a, "stage2");
    Painter pt; memset(&pt, 0, sizeof pt); pt.draw_quad = sea_quad;
    float ys[700]; int ny = 0;
    for (int t = 0; t < 600; t++) {
        pam_anim_tick(a);
        g_sea_seen = 0; pam_anim_draw(a, &pt, 0, 0, NULL);
        if (!g_sea_seen) continue;
        int dup = 0; for (int i = 0; i < ny; i++) if (ys[i] == g_sea_dy) dup = 1;
        if (!dup) ys[ny++] = g_sea_dy;
    }
    pam_anim_free(a);
    return ny;
}

/* T21: the 40-frame sail inside FG1-3's 60-frame ship sprite (stage 1) must repeat every 40 frames, not jump back when the ship loops */
static int g_sail_seen; static float g_sail_x, g_sail_y, g_sail_a;
static void sail_quad(Painter *pt, const char *key, const Image *img, const GfxQuad *q) {
    (void)pt; (void)img;
    if (!g_sail_seen && key && strstr(key, "sail2") && q->dx < 700) {   /* the ship on screen (the next stage's waits at x 800) */ g_sail_x = q->dx; g_sail_y = q->dy; g_sail_a = q->angle; g_sail_seen = 1; }
}
static int sail_period_ok(const char *stage, int *bad) {       /* 1: every sample equals the one 40 frames later; -1 if the file is missing */
    char e[200];
    PamAnim *a = pam_anim_load("images/pam/FG1-3.pam", sea_replay, NULL, e, sizeof e);
    if (!a) return -1;
    pam_anim_play(a, stage);
    Painter pt; memset(&pt, 0, sizeof pt); pt.draw_quad = sail_quad;
    static float sx[400], sy[400], sa[400]; int ns = 0, last = -1;
    for (int t = 0; t < 3000 && ns < 400; t++) {
        pam_anim_tick(a);
        if (a->clock == last) continue;
        last = a->clock;
        g_sail_seen = 0; pam_anim_draw(a, &pt, 0, 0, NULL);
        if (!g_sail_seen) continue;
        sx[ns] = g_sail_x; sy[ns] = g_sail_y; sa[ns] = g_sail_a; ns++;
    }
    pam_anim_free(a);
    *bad = 0;
    for (int i = 0; i + 40 < ns; i++) if (sx[i] != sx[i + 40] || sy[i] != sy[i + 40] || sa[i] != sa[i + 40]) (*bad)++;
    if (ns <= 200) printf("sail: only %d samples\n", ns);
    return ns > 200 && *bad == 0;
}

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : "build/extracted";
    char err[300];
    if (strcmp(data, "none") == 0 || eng_init(data, err, sizeof err) != 0) { printf("pamnative: skipped (no data)\n"); return 0; }
    if (!fs_exists("images/pam/mmlex.pam")) { printf("pamnative: skipped (no images/pam/mmlex.pam)\n"); eng_shutdown(); return 0; }
    eng_set_log(log_cap);
    VM *L = eng_vm();
    Table *T = vm_newtable();
    table_sets(L, T, "cb", vcf(cb)); table_sets(L, T, "cb2", vcf(cb2));
    table_sets(L, L->globals, "T", vtab(T));
    Table *PA = vm_newtable();
    table_sets(L, PA, "AnimDeleted", vcf(deleted));
    table_sets(L, L->globals, "PAMAnimator", vtab(PA));

    /* ---- errors, with the exe's wording */
    Value a3[3] = {NILV, S("T.cb"), vnum(1)};
    check(call_native("LoadPAMFile", 3, a3, NULL) < 0 && strstr(g_err, "No Pam file specified"), "nil file: 'No Pam file specified'");
    Value a4[3] = {S("images/pam/mmlex.pam"), vcf(cb), vnum(1)};
    check(call_native("LoadPAMFile", 3, a4, NULL) < 0 && strstr(g_err, "callback must be a string, not a function pointer"), "function callback: 'must be a string, not a function pointer'");
    check(load("images/pam/nope.pam", "T.cb", 1) < 0 && strstr(g_err, "Error loading PAM file: \"images/pam/nope.pam\". Reason given:"), "missing file: 'Error loading PAM file ... Reason given'");
    Value a5[3] = {S("images/pam/mmlex.pam"), S("T.cb"), S("x")};
    check(call_native("LoadPAMFile", 3, a5, NULL) < 0, "non-number id is an error");

    /* ---- load, labels (case-insensitive), file name */
    check(load("images/pam/mmlex.pam", "T.cb", 5000) == 0, "LoadPAMFile(mmlex)");
    check(label_frame("welcome", 5000) == 169 && label_frame("WELCOME", 5000) == 169 && label_frame("nope", 5000) == -1, "GetPopAnimLabelFrame: exact, any case, -1 when missing");
    Value fa[1] = {vnum(5000)}, fr;
    call_native("GetPopAnimFile", 1, fa, &fr);
    check(fr.t == T_STR && strcmp(fr.v.s->s, "images/pam/mmlex.pam") == 0, "GetPopAnimFile returns the name it was loaded with");
    check(play("IDLE", 5000) && !play("nope", 5000), "PlayPopAnim: true for a label (any case), false for a missing one");
    check(g_nev == 0, "idle's first frame has no command (no event yet)");

    /* ---- STOPPED on the exact tick: mmlex idle stops at frame 168, 12 fps = 0.12 frames per 1/100 s tick */
    g_tick = 0; g_nev = 0;
    int t_stop = tick_of_step(12, 168), first_stop = -1;
    for (int t = 1; t <= t_stop + 5 && first_stop < 0; t++) { update(5000); if (g_nev > 0) first_stop = g_tick; }
    check(first_stop == t_stop && g_nev == 1 && strcmp(g_ev[0].cmd, "STOPPED") == 0 && strcmp(g_ev[0].par, "idle") == 0 && g_ev[0].id == 5000,
          "idle: STOPPED(5000, 'idle') on tick 1400");
    g_nev = 0; for (int i = 0; i < 50; i++) update(5000);
    check(g_nev == 0, "after STOPPED the anim holds: updates send nothing");

    /* ---- every real file, every label: the events are exactly the commands from the label's frame to its stop, then STOPPED, on the computed ticks */
    int files = 0, labels = 0, bad = 0, withcmd = 0;
    int nf = fs_pak_files();
    for (int i = 0; i < (nf ? nf : 0) && bad < 5; i++) {
        const char *nm = fs_pak_name(i);
        size_t ln = strlen(nm);
        if (strncmp(nm, "images/pam/", 11) != 0 || ln < 5 || strcmp(nm + ln - 4, ".pam") != 0 || strchr(nm + 11, '/')) continue;
        if (!(files % 1 == 0)) continue;
        Pam p;
        char e2[100];
        if (pam_load(&p, nm, e2, sizeof e2) != 0) { check(0, nm); bad++; continue; }
        files++;
        if (load(nm, "T.cb", 6000) != 0) { check(0, "load"); bad++; pam_free(&p); continue; }
        for (int f = 0; f < p.main.nframes; f++) {
            if (!p.main.f[f].label) continue;
            labels++;
            g_nev = 0; g_tick = 0;
            /* expected: entering frame f, then each following frame until a stop (or the end), commands in order, then STOPPED */
            Ev want[400]; int nw = 0, k = f, end_hit = 0;
            for (;;) {
                int at = tick_of_step(p.fps, k - f);
                for (int c = 0; c < p.main.f[k].ncmd && nw < 399; c++) { snprintf(want[nw].cmd, 48, "%s", p.main.f[k].cmd[c]); snprintf(want[nw].par, 64, "%s", p.main.f[k].par[c]); want[nw++].tick = at; }
                if (p.main.f[k].stop) { snprintf(want[nw].cmd, 48, "STOPPED"); want[nw++].tick = at; break; }
                if (k + 1 >= p.main.nframes) { snprintf(want[nw].cmd, 48, "STOPPED"); want[nw++].tick = tick_of_step(p.fps, k + 1 - f); end_hit = 1; break; }
                k++;
            }
            (void)end_hit;
            play(p.main.f[f].label, 6000);
            int last_tick = want[nw - 1].tick;
            for (int t = 1; t <= last_tick + 2; t++) update(6000);
            int ok = g_nev == nw;
            for (int q = 0; ok && q < nw; q++) {
                ok = strcmp(g_ev[q].cmd, want[q].cmd) == 0 && g_ev[q].tick == want[q].tick;
                if (ok && strcmp(want[q].cmd, "STOPPED") != 0) ok = strncmp(g_ev[q].par, want[q].par, 63) == 0;
            }
            if (nw > 1) withcmd++;
            if (!ok) { bad++; printf("FAIL pamnative: %s label '%s': %d events, wanted %d\n", nm, p.main.f[f].label, g_nev, nw); break; }
        }
        pam_free(&p);
        del(6000);
    }
    check(bad == 0, "events match the file for every label");
    printf("pamnative: %d files, %d labels checked (%d with commands before the stop)\n", files, labels, withcmd);
    check(files == 0 || withcmd > 100, "many labels carry commands");
    (void)withcmd;

    /* ---- clone, delete -> PAMAnimator.AnimDeleted(id), unknown ids */
    Value c3[3] = {vnum(5000), vnum(5001), S("T.cb")};
    call_native("ClonePAM", 3, c3, NULL);
    check(label_frame("welcome", 5001) == 169, "ClonePAM: the clone knows the file's labels");
    g_ndel = 0; del(5000);
    check(g_ndel == 1 && g_deleted[0] == 5000, "DeletePopAnim calls PAMAnimator.AnimDeleted(id)");
    check(label_frame("welcome", 5000) == -1 && label_frame("welcome", 5001) == 169, "the deleted id is gone, the clone stays");
    g_ndel = 0; del(424242);
    check(g_ndel == 0, "deleting an unknown id does nothing");

    /* ---- ChangePopAnimCallback, duplicate id warning, colour */
    g_nev = 0; g_replay = 0;
    play("idle", 5001);
    Value cc[2] = {vnum(5001), S("T.cb2")};
    call_native("ChangePopAnimCallback", 2, cc, NULL);
    for (int t = 0; t < 1450; t++) update(5001);
    check(g_nev >= 1000 && g_nev < 2000, "ChangePopAnimCallback: events go to the new function (cb2 ran once)");
    Value bad_cc[2] = {vnum(5001), vcf(cb)};
    check(call_native("ChangePopAnimCallback", 2, bad_cc, NULL) < 0 && strstr(g_err, "must be a string"), "ChangePopAnimCallback with a function is an error");
    g_nlog = 0;
    check(load("images/pam/mmlex.pam", "T.cb", 5001) == 0 && logs_have("PAM Id already in use"), "duplicate id: the exe's warning is logged and the old anim is replaced");
    Table *col = vm_newtable();
    table_sets(L, col, "r", vnum(255)); table_sets(L, col, "g", vnum(128)); table_sets(L, col, "b", vnum(0)); table_sets(L, col, "a", vnum(200));
    Value sc[2] = {vnum(5001), vtab(col)};
    check(call_native("SetPopAnimColor", 2, sc, NULL) == 0, "SetPopAnimColor accepts {r,g,b,a}");

    /* ---- mod files through LoadPAMFile: the four in the pak load, every Remap matches a part, every remapped image exists */
    const char *mods[] = {"images/pam/3Charybdis_arena.txt", "images/pam/grid_frozen_arena.txt", "images/pam/grid_petrify_arena.txt", "images/pam/grid_stunned_arena.txt"};
    for (int i = 0; i < 4; i++) {
        Pam p; char e3[160];
        int rc = pam_load(&p, mods[i], e3, sizeof e3);
        check(rc == 0 && p.missing_images == 0, mods[i]);
        if (rc == 0) pam_free(&p);
        check(load(mods[i], "T.cb", 7000 + i) == 0, "LoadPAMFile accepts the mod file");
    }

    /* ---- recursion: a label that is a stop frame, whose STOPPED handler plays it again, ends at the depth limit with a logged error */
    {
        const char *stoplabel = NULL; const char *stopfile = NULL; static Pam q; int found = 0;
        for (int i = 0; i < nf && !found; i++) {
            const char *nm = fs_pak_name(i);
            size_t ln = strlen(nm);
            if (strncmp(nm, "images/pam/", 11) != 0 || ln < 5 || strcmp(nm + ln - 4, ".pam") != 0 || strchr(nm + 11, '/')) continue;
            char e2[100];
            if (pam_load(&q, nm, e2, sizeof e2) != 0) continue;
            for (int f = 0; f < q.main.nframes && !found; f++) if (q.main.f[f].label && q.main.f[f].stop) { found = 1; snprintf(g_label, sizeof g_label, "%s", q.main.f[f].label); stopfile = nm; }
            pam_free(&q);
        }
        (void)stoplabel;
        check(found, "a real file has a label on a stop frame");
        if (found) {
            load(stopfile, "T.cb", 8000);
            g_nev = 0; g_replay = 1; g_nlog = 0;
            play(g_label, 8000);
            int stopped = 0; for (int i = 0; i < g_nev; i++) stopped += strcmp(g_ev[i].cmd, "STOPPED") == 0;
            check(stopped == PAM_MAX_CB_DEPTH && logs_have("nesting deeper than"), "self-replaying STOPPED handler stops at the depth limit with a logged error");
            g_replay = 0;
        }
    }
    eng_set_log(NULL);
    {   int ny = sea_positions();
        char msg[200]; snprintf(msg, sizeof msg, "T21: chapter 3's sea swell keeps cycling across the stage segment's replays (%d positions in 6 s; one 10-frame segment gives 10)", ny);
        if (ny >= 0) check(ny > 20, msg);
        static const char *const st[2] = {"stage2", "stage3"}, *const ship[2] = {"60", "32"};
        for (int i = 0; i < 2; i++) {
            int bad = 0, ok = sail_period_ok(st[i], &bad);
            snprintf(msg, sizeof msg, "T21: chapter 3's 40-frame sail repeats every 40 frames inside the %s-frame ship sprite (%s; %d samples off)", ship[i], st[i], bad);
            if (ok >= 0) check(ok == 1, msg);
        }
    }
    eng_shutdown();
    printf("pamnative: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
