/* soak.c - long battle run on PC with scripted tile clicks, word removals and Attack presses (docs/leaks.md).
 *   build/soak [--frames N] [--draw-every K] [DATA]
 * Runs N frames (default 20000) at 60 fps of game time. At every window of 1000 frames it forces a collection and records the live objects
 * (Lua tables/closures/strings, PAM instances and the clone/delete balance, Graphics and image slots, registry, linked objects, list sizes),
 * the live heap after the collection, the tick cost and the icase fallback calls. FAILS if, comparing the last windows to the second one, a live
 * count or the heap grew beyond a small allowance, or the cost per tick (instructions-free: wall time, so a wide factor) grew. */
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
typedef struct { unsigned long tables, closures, strings, pam_live, pam_made, pam_dropped, gfx, img, registry, linked, cobjs, heap_kb, icase; double tick_ms, tick_worst_ms; unsigned long list_max; } Win;

static unsigned long rnd_state = 12345;
static unsigned rnd(unsigned n) { rnd_state = rnd_state * 1103515245u + 12345u; return (unsigned)((rnd_state >> 16) & 0x7FFF) % n; }

int main(int argc, char **argv) {
    const char *data = "input/main.pak";
    int frames = 20000, draw_every = 4, verbose = 1, collect = 1, headroom_mb = 24, soft = 0, freeze = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--draw-every") && i + 1 < argc) draw_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--headroom") && i + 1 < argc) headroom_mb = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--soft")) soft = 1;                      /* collect at the soft limit between frames (eng_gc_step), like the Vita loop */
        else if (!strcmp(argv[i], "--no-freeze")) freeze = 0;
        else if (!strcmp(argv[i], "--quiet")) verbose = 0;
        else if (!strcmp(argv[i], "--no-collect")) collect = 0;      /* leave the garbage: does the cost follow the heap between collections? (the heap column then includes garbage) */
        else data = argv[i];
    }
    char err[400];
    vm_gc_clock = now_s;
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    eng_boot();
    eng_battle_fix_board("DSBTUBRRAOJUUTIA");
    if (eng_battle_start() != 0) { fprintf(stderr, "battle start failed\n"); return 1; }
    Canvas c; canvas_init(&c, 800, 600);
    CanvasPainter cp; canvas_painter_init(&cp, &c);
    eng_set_painter(&cp.base);
    eng_gc_set_freeze(freeze);
    eng_battle_preload(&cp.base);
    vm_gc_set_headroom((size_t)headroom_mb << 20);
    static Win w[MAXW]; int nw = 0;
    vm_stats_reset(); eng_battle_stats(1);
    int attacks = 0, clicks = 0, clears = 0;
    for (int f = 1; f <= frames; f++) {
        eng_battle_update(1.0 / 60);
        if (soft) eng_gc_step();
        if (draw_every > 0 && f % draw_every == 0) { canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_battle_draw(&cp.base); }
        {   /* a 240-frame cycle on the fixed board DSBTUBRRAOJUUTIA: spell B-U-D, press Attack, spell it again, remove the 2nd letter, spell more, return all;
             * random cells are clicked while it is half built (adds, double adds, nothing) */
            int ph = f < 400 ? -1 : f % 240,   /* the first 6 s: the battle intro, input is refused */ cell = -1, button = 1, ex = 0, ey = 0;
            if (ph == 10) cell = 2; else if (ph == 30) cell = 4; else if (ph == 50) cell = 0;
            else if (ph == 80) { char wb[64]; int v, l, n = eng_battle_word(wb, sizeof wb, &v, &l); if (n == 3 && v && l) { eng_battle_key(GFX_KEY_ENTER); attacks++; } }
            else if (ph == 110) { ex = 390; ey = 150; }                       /* click the 2nd spelled letter: it and the ones after it go back */
            else if (ph == 130) cell = 7; else if (ph == 140) cell = 9; else if (ph == 150) cell = 13;
            else if (ph == 190) { ex = 700; ey = 200; button = 3; }          /* right click: everything back */
            else if (ph == 5) { ex = 700; ey = 200; button = 3; }
            else if (ph >= 160 && ph < 190 && f % 12 == 0) cell = (int)rnd(16);   /* random cells while a word is half built */
            if (cell >= 0) { ex = 301 + (cell % 4) * 50 + 24; ey = 309 + (cell / 4) * 50 + 21; }
            if (ex) { eng_battle_mouse_move(ex, ey); eng_battle_mouse(ex, ey, button, 1); eng_battle_mouse(ex, ey, button, 0); if (cell >= 0) clicks++; else clears++; }
        }
        if (f % 1000 == 0 && nw < MAXW) {
            if (collect) eng_gc_collect();             /* live heap after a full collection: what is really held */
            EngLive e = eng_live_counts(); EngBattleStats bs = eng_battle_stats(1); VMStats vs = vm_stats();
            Win *p = &w[nw++];
            p->tables = e.tables; p->closures = e.closures; p->strings = e.strings; p->pam_live = e.pam_live; p->pam_made = e.pam_made; p->pam_dropped = e.pam_dropped;
            p->gfx = e.gfx_slots; p->img = e.img_slots; p->registry = e.registry; p->linked = e.linked; p->cobjs = e.cobjs;
            p->heap_kb = (unsigned long)(vm_gc_bytes() / 1024); p->icase = vs.icase_calls;
            p->tick_ms = bs.ticks ? bs.tick_s * 1000 / (double)bs.ticks : 0; p->tick_worst_ms = bs.tick_worst_s * 1000;
            p->list_max = e.nlist ? e.list[0].n : 0;
            vm_stats_reset();
            if (verbose) {
                printf("frame %5d: tables %lu closures %lu strings %lu | pam live %lu (made %lu dropped %lu) | gfx %lu img %lu registry %lu linked %lu cobj %lu | heap %lu KB | tick avg %.4f worst %.3f ms | icase %lu",
                       f, p->tables, p->closures, p->strings, p->pam_live, p->pam_made, p->pam_dropped, p->gfx, p->img, p->registry, p->linked, p->cobjs, p->heap_kb, p->tick_ms, p->tick_worst_ms, p->icase);
                for (int i = 0; i < e.nlist && i < 3; i++) printf(" %s=%lu", e.list[i].name, e.list[i].n);
                printf("\n");
            }
        }
    }
    { VMGCStats g = vm_gc_stats(); printf("gc (hard headroom %d MB, %s, freeze %s, forced collections %s): %lu collections (%lu automatic), longest %.2f ms, mean %.2f ms, total %.0f ms; %lu KB frozen\n", headroom_mb, soft ? "soft 8 MB at safe points" : "no soft limit", freeze ? "on" : "off", collect ? "on" : "off", g.collections, g.automatic, g.longest * 1000, g.collections ? g.seconds * 1000 / (double)g.collections : 0, g.seconds * 1000, (unsigned long)(vm_gc_frozen_bytes() / 1024)); }
    printf("soak: %d frames, %d clicks, %d attacks, %d clears/removals, %d missing native(s)\n", frames, clicks, attacks, clears, eng_missing_count());
    int bad = 0;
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
    } else printf("FAIL soak: need at least 4 windows (use --frames 4000 or more)\n"), bad++;
    printf(bad ? "soak: FAILED (%d)\n" : "soak: ok (%d)\n", bad);
    canvas_free(&c);
    eng_shutdown();
    return bad ? 1 : 0;
}
