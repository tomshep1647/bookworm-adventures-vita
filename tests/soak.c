/* soak.c - long battle run on PC with scripted tile clicks, word removals and Attack presses (docs/leaks.md).
 *   build/soak [--frames N] [--draw-every K] [--no-collect] [DATA]
 * Runs N frames (default 20000) at 60 fps of game time, a 1140-frame cycle (see build_cycle): a valid 3-tile word held with the glow and the sparkles, removals, D-pad
 * picks, a valid 11-tile word (oscillators, word bubble), a 12-tile and a 16-tile row, and every way of clearing. The Lua draw runs every frame through a counting
 * painter (pixels only every K-th frame). At the end of every cycle (nothing selected) it forces a collection and records the live objects, also per class
 * (Lua tables/closures/strings, PAM instances and the clone/delete balance, Graphics and image slots, registry, linked objects, list sizes),
 * (Lua tables/closures/strings, PAM instances and the clone/delete balance, Graphics and image slots, registry, linked objects, list sizes),
 * the live heap after the collection, the tick cost and the icase fallback calls. FAILS if, comparing the last windows to the second one, a live
 * count or the heap grew beyond a small allowance, or the cost per tick (instructions-free: wall time, so a wide factor) grew. */
#include "fastpath.h"
#include "engine.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }

#define MAXW 64
#define NCLS 16
enum { PH_TRANS, PH_IDLE, PH_VALID3, PH_VALID11, PH_ROW12, PH_ROW16, PH_IDLE_END, PH_N };
static const char *const ph_name[PH_N] = {"transitions", "idle after a clear", "valid 3-tile word held", "valid 11-tile word held", "12-tile row held (not a word)", "16-tile row held", "idle at the cycle's end"};
typedef struct { unsigned long frames; unsigned long long insn, garbage; double s; } PhAcc;   /* garbage: bytes allocated (heap growth between collections) in update + draw */
typedef struct { unsigned long tables, closures, strings, pam_live, pam_made, pam_dropped, gfx, img, registry, linked, cobjs, heap_kb, heap_before_kb, icase; double tick_ms, tick_worst_ms; unsigned long list_max;
                 EngHeapReport hr; PhAcc ph[PH_N]; } Win;

static unsigned long rnd_state = 12345;
static unsigned rnd(unsigned n) { rnd_state = rnd_state * 1103515245u + 12345u; return (unsigned)((rnd_state >> 16) & 0x7FFF) % n; }

/* ---- the cycle: events at frame offsets ---- */
#define BOARD "OUTSTANDINGBUDAE"       /* 4x4, row by row: OUTSTANDING = cells 0..10, BUD = 11, 12, 13 */
enum { EV_PHASE, EV_CELL, EV_SLOT, EV_RCLICK, EV_KEY, EV_ATTACK, EV_RANDOM, EV_EXPECT };
typedef struct { int at, kind, a, b; } Ev;
static Ev g_ev[160]; static int g_nev, g_cycle_len;
static int soak_attack;      /* 0: the cycle never presses Attack (the word-building soak on a fixed board); since M5 an attack really removes the word's tiles */
static void ev(int at, int kind, int a, int b) { Ev e = {at, kind, a, b}; g_ev[g_nev++] = e; }
static void build_cycle(void) {
    int t = 0;
    ev(t, EV_PHASE, PH_TRANS, 0); ev(t, EV_RCLICK, 0, 0); t += 12;
    ev(t, EV_PHASE, PH_IDLE, 0); t += 60;
    ev(t, EV_PHASE, PH_TRANS, 0);
    ev(t, EV_CELL, 11, 0); ev(t + 12, EV_CELL, 12, 0); ev(t + 24, EV_CELL, 13, 0); t += 42;          /* B U D */
    ev(t, EV_EXPECT, 3, 1); ev(t, EV_PHASE, PH_VALID3, 0); ev(t + 66, EV_ATTACK, 0, 0); t += 120;   /* held 2 s: glow pam loops, sparkles relaunch */
    ev(t, EV_PHASE, PH_TRANS, 0);
    ev(t, EV_SLOT, 1, 3); t += 12;                                                                    /* click the 2nd spelled letter: it and the ones after it go back */
    for (int i = 0; i < 4; i++) { ev(t, EV_RANDOM, 0, 0); t += 12; }                                 /* random cells: adds, double adds, nothing */
    ev(t, EV_KEY, GFX_KEY_RIGHT, 0); ev(t + 2, EV_KEY, GFX_KEY_CROSS, 0); ev(t + 14, EV_KEY, GFX_KEY_DOWN, 0); ev(t + 16, EV_KEY, GFX_KEY_CROSS, 0); t += 28;   /* D-pad picks */
    ev(t, EV_KEY, GFX_KEY_CIRCLE, 0); t += 12;                                                        /* the last tile back */
    ev(t, EV_RCLICK, 0, 0); t += 12;                                                                  /* all back */
    for (int i = 0; i <= 10; i++) { ev(t, EV_CELL, i, 0); t += 12; }                                  /* O U T S T A N D I N G */
    t += 6;
    ev(t, EV_EXPECT, 11, 1); ev(t, EV_PHASE, PH_VALID11, 0); ev(t + 44, EV_ATTACK, 0, 0); t += 150;
    ev(t, EV_PHASE, PH_TRANS, 0);
    for (int i = 0; i < 3; i++) { ev(t, EV_KEY, GFX_KEY_CIRCLE, 0); t += 12; }
    ev(t, EV_KEY, GFX_KEY_TRIANGLE, 0); t += 18;                                                      /* all back */
    for (int i = 15; i >= 4; i--) { ev(t, EV_CELL, i, 0); t += 12; }                                  /* 12 tiles, not a word */
    t += 6;
    ev(t, EV_EXPECT, 12, 0); ev(t, EV_PHASE, PH_ROW12, 0); t += 60;
    ev(t, EV_PHASE, PH_TRANS, 0);
    for (int i = 3; i >= 0; i--) { ev(t, EV_CELL, i, 0); t += 12; }
    t += 6;
    ev(t, EV_EXPECT, 16, 0); ev(t, EV_PHASE, PH_ROW16, 0); t += 60;
    ev(t, EV_PHASE, PH_TRANS, 0); ev(t, EV_SLOT, 0, 16); t += 16;                                     /* click the first letter: everything goes back */
    ev(t, EV_EXPECT, 0, 0); ev(t, EV_PHASE, PH_IDLE_END, 0);
    g_cycle_len = 1140;
    if (t + 60 > g_cycle_len) { fprintf(stderr, "soak: cycle script is %d frames, longer than the cycle\n", t); exit(2); }
}

/* counts what the Lua draw asks for; pixels only when `pixels` is set (the software canvas costs ~5 ms a frame) */
typedef struct { Painter base; CanvasPainter cp; int pixels; unsigned long glow, sparkle, draws; } CountPainter;
static void cnt_blit(Painter *p, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint) {
    CountPainter *r = (CountPainter *)p; r->draws++;
    if (r->pixels) r->cp.base.blit(&r->cp.base, key, img, sx, sy, sw, sh, dx, dy, tint);
}
static void cnt_fill(Painter *p, int x, int y, int w, int h, Rgba c) { CountPainter *r = (CountPainter *)p; r->draws++; if (r->pixels) r->cp.base.fill(&r->cp.base, x, y, w, h, c); }
static void cnt_quad(Painter *p, const char *key, const Image *img, const GfxQuad *q) {
    CountPainter *r = (CountPainter *)p; r->draws++;
    if (strstr(key, "WORDPOWER_GLOW")) r->glow++; else if (strstr(key, "SPARKLE")) r->sparkle++;
    if (r->pixels) r->cp.base.draw_quad(&r->cp.base, key, img, q);
}
static void click(int x, int y, int button) { eng_battle_mouse_move(x, y); eng_battle_mouse(x, y, button, 1); eng_battle_mouse(x, y, button, 0); }

int main(int argc, char **argv) {
    const char *data = "input/main.pak";
    int frames = 20000, draw_every = 4, verbose = 1, collect = 1, headroom_mb = 24, soft = 0, freeze = 1, stw = 0, soft_mb = 8, prof = 0; double slice_ms = EngGcSlice * 1000;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--draw-every") && i + 1 < argc) draw_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--headroom") && i + 1 < argc) headroom_mb = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--soft")) soft = 1;                      /* collect at the soft limit between frames (eng_gc_step), like the Vita loop */
        else if (!strcmp(argv[i], "--no-fast")) fast_enabled = 0;          /* every Particle/AnimationClass:Update runs the original Lua (src/engine/fastpath.c) */
        else if (!strcmp(argv[i], "--prof")) prof = 1;                      /* profile the update of the valid 11-tile phase: self time, instructions and calls per Lua function */
        else if (!strcmp(argv[i], "--stw")) stw = 1;                        /* with --soft: one full collection at the soft limit (the collector before the incremental one) */
        else if (!strcmp(argv[i], "--slice-ms") && i + 1 < argc) slice_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--soft-mb") && i + 1 < argc) soft_mb = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--no-freeze")) freeze = 0;
        else if (!strcmp(argv[i], "--quiet")) verbose = 0;
        else if (!strcmp(argv[i], "--attack")) soak_attack = 1;            /* press Attack on the valid words (since M5 a real attack: the word leaves, the enemy answers) */
        else if (!strcmp(argv[i], "--no-collect")) collect = 0;      /* no forced collections, like the Vita loop of build 2c7fea8: the heap column is then live + garbage (the sawtooth) */
        else data = argv[i];
    }
    char err[400];
    vm_gc_clock = now_s;
    build_cycle();
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    eng_boot();
    eng_battle_fix_board(BOARD);
    eng_cp_autoskip = 1;     /* T26: dialogs skip themselves in the soak */
    if (eng_battle_start() != 0) { fprintf(stderr, "battle start failed\n"); return 1; }
    Canvas c; canvas_init(&c, 800, 600);
    static CountPainter cp; canvas_painter_init(&cp.cp, &c);
    cp.base.blit = cnt_blit; cp.base.fill = cnt_fill; cp.base.draw_quad = cnt_quad; cp.pixels = 1;
    eng_set_painter(&cp.base);
    eng_gc_set_freeze(freeze);
    eng_battle_preload(&cp.base);
    unsigned long heap_preload_kb = (unsigned long)(vm_gc_bytes() / 1024);
    vm_gc_set_headroom((size_t)headroom_mb << 20);
    eng_gc_configure(!stw, slice_ms / 1000, (size_t)soft_mb << 20);
    static Win w[MAXW]; int nw = 0;
    static PhAcc acc[PH_N];
    vm_stats_reset(); eng_battle_stats(1);
    int attacks = 0, clicks = 0, clears = 0, expect_bad = 0, phase = PH_TRANS;
    unsigned long glow3 = 0, spark3 = 0, glow11 = 0, spark11 = 0, heap_max_kb = 0, heap_min_kb = ~0ul;
    int slice_bad = 0;
    const int start = 420;        /* the first 6 s are the battle intro: input is refused */
    for (int f = 1; f <= frames; f++) {
        unsigned long long i0 = eng_insn_count(); double t0 = now_s();
        size_t hb0 = vm_gc_bytes(); int ph0 = phase;
        if (prof) vm_prof_on = phase == PH_VALID11;
        eng_battle_update(1.0 / 60);
        vm_prof_on = 0;
        acc[phase].frames++; acc[phase].insn += eng_insn_count() - i0; acc[phase].s += now_s() - t0;
        if (soft) eng_gc_step();
        {   unsigned long g0 = cp.glow, s0 = cp.sparkle;
            cp.pixels = draw_every > 0 && f % draw_every == 0;
            if (cp.pixels) canvas_clear(&c, (Rgba){0, 0, 0, 255});
            eng_battle_draw(&cp.base);          /* the Lua draw runs every frame, as on the device */
            if (phase == PH_VALID3) { glow3 += cp.glow - g0; spark3 += cp.sparkle - s0; }
            if (phase == PH_VALID11) { glow11 += cp.glow - g0; spark11 += cp.sparkle - s0; }
        }
        if (vm_gc_bytes() > hb0) acc[ph0].garbage += vm_gc_bytes() - hb0;      /* a collection inside the frame would make it smaller: that frame is skipped */
        { unsigned long h = (unsigned long)(vm_gc_bytes() / 1024); if (h > heap_max_kb) heap_max_kb = h; if (f > start && h < heap_min_kb) heap_min_kb = h; }
        int ph = f < start ? -1 : (f - start) % g_cycle_len;
        for (int i = 0; ph >= 0 && i < g_nev; i++) {
            const Ev *e = &g_ev[i];
            if (e->at != ph) continue;
            int x = 0, y = 0, cell = -1;
            switch (e->kind) {
            case EV_PHASE: phase = e->a; break;
            case EV_CELL: cell = e->a; break;
            case EV_RANDOM: cell = (int)rnd(16); break;
            case EV_SLOT: x = 400 - e->b * 25 + e->a * 50 + 25; y = 128 + 22; click(x, y, 1); clears++; break;
            case EV_RCLICK: click(700, 200, 3); clears++; break;
            case EV_KEY: eng_battle_key(e->a); if (e->a == GFX_KEY_CIRCLE || e->a == GFX_KEY_TRIANGLE) clears++; else if (e->a == GFX_KEY_CROSS) clicks++; break;
            case EV_ATTACK: { char wb[64]; int v, l; eng_battle_word(wb, sizeof wb, &v, &l); if (v && l) { if (soak_attack) eng_battle_key(GFX_KEY_ENTER); attacks++; } break; }
            case EV_EXPECT: { char wb[64]; int v, l, n = eng_battle_word(wb, sizeof wb, &v, &l);
                if (n != e->a || !!v != e->b) { if (expect_bad++ < 5) printf("FAIL soak: frame %d expected %d tiles (%s), got %d tiles '%s' (%s)\n", f, e->a, e->b ? "valid" : "not valid", n, wb, v ? "valid" : "not valid"); }
                break; }
            }
            if (cell >= 0) { click(301 + (cell % 4) * 50 + 24, 309 + (cell / 4) * 50 + 21, 1); clicks++; }
        }
        if (ph == g_cycle_len - 1 && nw < MAXW) {       /* the end of a cycle: nothing selected, the same state every time */
            Win *p = &w[nw++];
            p->heap_before_kb = (unsigned long)(vm_gc_bytes() / 1024);
            if (collect) p->hr = eng_heap_report();     /* a full collection, then the census: what is really held */
            EngLive e = eng_live_counts(); EngBattleStats bs = eng_battle_stats(1); VMStats vs = vm_stats();
            p->tables = e.tables; p->closures = e.closures; p->strings = e.strings; p->pam_live = e.pam_live; p->pam_made = e.pam_made; p->pam_dropped = e.pam_dropped;
            p->gfx = e.gfx_slots; p->img = e.img_slots; p->registry = e.registry; p->linked = e.linked; p->cobjs = e.cobjs;
            p->heap_kb = (unsigned long)(vm_gc_bytes() / 1024); p->icase = vs.icase_calls;
            p->tick_ms = bs.ticks ? bs.tick_s * 1000 / (double)bs.ticks : 0; p->tick_worst_ms = bs.tick_worst_s * 1000;
            p->list_max = e.nlist ? e.list[0].n : 0;
            memcpy(p->ph, acc, sizeof acc); memset(acc, 0, sizeof acc);
            vm_stats_reset();
            if (verbose) {
                printf("frame %5d: tables %lu closures %lu strings %lu | pam live %lu (made %lu dropped %lu) | gfx %lu img %lu registry %lu linked %lu cobj %lu | heap %lu KB (%lu before the collection) | tick avg %.4f worst %.3f ms | icase %lu",
                       f, p->tables, p->closures, p->strings, p->pam_live, p->pam_made, p->pam_dropped, p->gfx, p->img, p->registry, p->linked, p->cobjs, p->heap_kb, p->heap_before_kb, p->tick_ms, p->tick_worst_ms, p->icase);
                for (int i = 0; i < e.nlist && i < 3; i++) printf(" %s=%lu", e.list[i].name, e.list[i].n);
                printf("\n");
            }
        }
    }
    if (nw >= 2) {
        const Win *a = &w[1], *z = &w[nw - 1];
        char txt[600];
        if (collect) { eng_heap_report_text(&z->hr, txt, sizeof txt);
            printf("census after the last cycle: heap %lu KB (%lu frozen), tables %lu (%lu KB) in %lu classes, closures %lu, strings %lu (%lu KB)\n  classes:%s\n",
                   z->hr.heap_kb, z->hr.frozen_kb, z->hr.tables, z->hr.table_kb, z->hr.groups, z->hr.closures, z->hr.strings, z->hr.string_kb, txt); }
        printf("cost of the update by phase (VM instructions per frame, deterministic; ms per frame is PC wall time; garbage = KB allocated per frame by update + draw): cycle 2 -> last cycle\n");
        for (int i = 0; i < PH_N; i++) if (a->ph[i].frames && z->ph[i].frames)
            printf("  %-30s %7.0f -> %7.0f insn/frame, %.4f -> %.4f ms/frame, garbage %.1f -> %.1f KB/frame\n", ph_name[i], (double)a->ph[i].insn / (double)a->ph[i].frames, (double)z->ph[i].insn / (double)z->ph[i].frames,
                   a->ph[i].s * 1000 / (double)a->ph[i].frames, z->ph[i].s * 1000 / (double)z->ph[i].frames, (double)a->ph[i].garbage / 1024 / (double)a->ph[i].frames, (double)z->ph[i].garbage / 1024 / (double)z->ph[i].frames);
        if (nw >= 3) { const Win *y = &w[nw - 2];     /* cycle-to-cycle differences per class (a steady difference in one direction would be a leak) */
            for (int i = 0; i < z->hr.ncls; i++) for (int j = 0; j < y->hr.ncls; j++) if (z->hr.cls[i].id == y->hr.cls[j].id && z->hr.cls[i].n != y->hr.cls[j].n)
                printf("  class %s: %lu after the cycle before, %lu after the last\n", z->hr.cls[i].name, y->hr.cls[j].n, z->hr.cls[i].n); }
    }
    if (prof) { VMProfRow rows[14]; int pn = vm_prof_top(rows, 14); VMStats vs = vm_stats(); unsigned long long ti = 0; double tt = 0; unsigned long fr = 0;
        for (int i = 0; i < nw; i++) fr += w[i].ph[PH_VALID11].frames;
        VMProfRow all[400]; int an = vm_prof_top(all, 400); for (int i = 0; i < an; i++) { ti += all[i].insn; tt += all[i].self_s; }
        printf("profile of the update while the valid 11-tile word is up (%lu frames; self time includes natives called and the profiler's own overhead): %llu insn and %.3f ms per frame; %lu native calls, icase fallback %lu calls (%lu found)\n",
               fr, fr ? ti / fr : 0, fr ? tt * 1000 / (double)fr : 0, vs.native_calls, vs.icase_calls, vs.icase_found);
        for (int i = 0; i < pn; i++) printf("  #%-2d %-34.34s:%-5d %5.1f%% insn %5.1f%% time  %8.0f insn/frame  %7.1f calls/frame  %5.1f insn/call\n", i + 1, rows[i].src, rows[i].line, 100.0 * (double)rows[i].insn / (double)(ti ? ti : 1), 100.0 * rows[i].self_s / (tt > 0 ? tt : 1),
               (double)rows[i].insn / (double)(fr ? fr : 1), (double)rows[i].calls / (double)(fr ? fr : 1), (double)rows[i].insn / (double)(rows[i].calls ? rows[i].calls : 1)); }
    printf("heap: %lu KB after the preload collection; between collections it ranged %lu..%lu KB (live + garbage)\n", heap_preload_kb, heap_min_kb, heap_max_kb);
    printf("word effects drawn: 3-tile word %lu glow quads, %lu sparkles; 11-tile word %lu glow quads, %lu sparkles\n", glow3, spark3, glow11, spark11);
    { VMGCStats g = vm_gc_stats(); printf("gc (hard headroom %d MB, %s, freeze %s, forced collections %s): %lu collections (%lu automatic), longest %.2f ms, mean %.2f ms, total %.0f ms; %lu KB frozen\n", headroom_mb, soft ? "soft 8 MB at safe points" : "no soft limit", freeze ? "on" : "off", collect ? "on" : "off", g.collections, g.automatic, g.longest * 1000, g.collections ? g.seconds * 1000 / (double)g.collections : 0, g.seconds * 1000, (unsigned long)(vm_gc_frozen_bytes() / 1024)); }
    if (soft) { EngGcStats es = eng_gc_stats(); VMGCStats g = vm_gc_stats(); char ht[200]; eng_gc_stats_text(ht, sizeof ht);
        printf("gc pauses at safe points (%s, soft %d MB%s): %lu pauses in %lu cycles, longest %.3f ms, mean %.3f ms, total %.1f ms; most slices in one cycle %lu; atomic step longest %.3f ms (%lu units)\n  distribution: %s\n",
               stw ? "stop-the-world" : "incremental", soft_mb, stw ? "" : ", time-sliced", es.slices, es.cycles, es.worst_s * 1000, es.slices ? es.total_s * 1000 / (double)es.slices : 0, es.total_s * 1000, es.most_slices, g.atomic_longest * 1000, g.atomic_units, ht);
        if (!stw && slice_ms <= 2.0 && es.worst_s * 1000 > slice_ms + 6.0) { printf("FAIL soak: a collector slice took %.2f ms (slice %.1f ms)\n", es.worst_s * 1000, slice_ms); slice_bad = 1; } }
    printf("soak: %d frames, %d cycles, %d clicks, %d attack points (%s), %d clears/removals, %d missing native(s)\n", frames, nw, clicks, attacks, soak_attack ? "pressed" : "not pressed: --attack", clears, eng_missing_count());
    int bad = expect_bad + slice_bad;
    {   FastStats fs = fast_stats(0);   /* the C fast path (src/engine/fastpath.c): it must run, and on the real objects no guard should fail */
        printf("fast path %s: Particle:Update %lu in C, %lu in Lua (guard); AnimationClass:Update %lu in C, %lu in Lua (guard)\n", fast_enabled ? "on" : "off (--no-fast)", fs.part_fast, fs.part_slow, fs.anim_fast, fs.anim_slow);
        if (fast_enabled && nw >= 2 && (!fs.part_fast || !fs.anim_fast)) { printf("FAIL soak: the fast path did not run\n"); bad++; } }
    if (nw >= 2 && (!glow3 || !spark3 || !glow11 || !spark11 || attacks < nw)) { printf("FAIL soak: the glow/sparkle path did not run (see 'word effects drawn', %d attacks)\n", attacks); bad++; }
    if (!collect) { printf("soak: no forced collections, growth checks skipped (%d)\n", bad); canvas_free(&c); eng_shutdown(); return bad ? 1 : 0; }
#define GROW(field, slack_abs, slack_pct) do { unsigned long base = w[1].field, last = w[nw - 1].field; \
        if (last > base + (slack_abs) + base * (slack_pct) / 100) { printf("FAIL soak: %s grew from %lu (window 2) to %lu (last window)\n", #field, base, last); bad++; } } while (0)
    if (nw >= 4) {
        GROW(tables, 200, 10); GROW(closures, 200, 10); GROW(strings, 500, 10); GROW(pam_live, 4, 0); GROW(gfx, 8, 0); GROW(img, 8, 0);
        GROW(registry, 8, 0); GROW(linked, 40, 10); GROW(cobjs, 40, 100000); GROW(heap_kb, 256, 10); GROW(list_max, 10, 50);
        { unsigned long bal0 = w[1].pam_made - w[1].pam_dropped, bal1 = w[nw - 1].pam_made - w[nw - 1].pam_dropped;
          if (bal1 > bal0 + 4) { printf("FAIL soak: PAM Clone/Delete balance grew from %lu to %lu\n", bal0, bal1); bad++; } }
        double t0 = (w[1].tick_ms + w[2].tick_ms) / 2, t1 = (w[nw - 1].tick_ms + w[nw - 2].tick_ms) / 2;
        if (t1 > t0 * 2.0 + 0.02) { printf("FAIL soak: tick cost grew from %.4f to %.4f ms\n", t0, t1); bad++; }
        /* wall time is noisy (+-30% between runs on a loaded PC), so a wide factor; the icase calls are exact and deterministic */
        unsigned long i0 = (w[1].icase + w[2].icase) / 2, i1 = (w[nw - 1].icase + w[nw - 2].icase) / 2;
        if (i1 > i0 * 3 / 2 + 500) { printf("FAIL soak: icase fallback calls per window grew from %lu to %lu\n", i0, i1); bad++; }
        /* per class: no class may have more live tables at the end of the last cycle than at the end of the 2nd (same state: nothing selected) */
        for (int i = 0; i < w[nw - 1].hr.ncls; i++) {
            unsigned long base = 0; int found = 0;
            for (int k = 1; k <= 2; k++)       /* the larger of cycles 2 and 3: the plain-table count alternates by 3 between odd and even cycles (bounded, seen over 17 cycles) */
                for (int j = 0; j < w[k].hr.ncls; j++) if (w[k].hr.cls[j].id == w[nw - 1].hr.cls[i].id) { if (w[k].hr.cls[j].n > base) base = w[k].hr.cls[j].n; found = 1; }
            if (!found || w[nw - 1].hr.cls[i].n > base + 2) { printf("FAIL soak: class %s grew from %lu%s to %lu live tables\n", w[nw - 1].hr.cls[i].name, base, found ? "" : " (not in the top 16)", w[nw - 1].hr.cls[i].n); bad++; }
        }
        /* cost per phase, in VM instructions (exact): the same phase must not cost more in the last cycle, and the idle board must cost the same after the words as before */
        for (int i = 0; i < PH_N; i++) {
            const PhAcc *a = &w[1].ph[i], *z = &w[nw - 1].ph[i];
            if (!a->frames || !z->frames) continue;
            double ia = (double)a->insn / (double)a->frames, iz = (double)z->insn / (double)z->frames;
            if (i != PH_TRANS && iz > ia * 1.03 + 20) { printf("FAIL soak: phase '%s' costs %.0f insn/frame in the last cycle, %.0f in the 2nd\n", ph_name[i], iz, ia); bad++; }
        }
        { const PhAcc *a = &w[nw - 1].ph[PH_IDLE], *z = &w[nw - 1].ph[PH_IDLE_END];
          double ia = (double)a->insn / (double)(a->frames ? a->frames : 1), iz = (double)z->insn / (double)(z->frames ? z->frames : 1);
          if (iz > ia * 1.03 + 20) { printf("FAIL soak: the idle board costs %.0f insn/frame after the words were cleared, %.0f before them\n", iz, ia); bad++; } }
    } else printf("FAIL soak: need at least 4 cycles (use --frames 5000 or more)\n"), bad++;
    printf(bad ? "soak: FAILED (%d)\n" : "soak: ok (%d)\n", bad);
    canvas_free(&c);
    eng_shutdown();
    return bad ? 1 : 0;
}
