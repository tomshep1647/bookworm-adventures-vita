/* menuapp.c - see menuapp.h. Controls: touch = mouse (finger down hovers, lifting over the same button activates),
 * D-pad moves between unlocked items, Cross activates, Start quits (handled by the platform poll as GFX_EV_QUIT). */
#include "menuapp.h"
#include "applog.h"
#include "canvas.h"
#include "engine.h"
#include "fastpath.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include "swfb.h"
#include "mainmenu.h"
#include <stdio.h>
#include <string.h>

#define W 800
#define H 600
#define STAT_FRAMES 300
#define MAX_STAT_LINES 24      /* one line per 300 frames; stop logging after this many (the log is size-checked) */
#define TEX_BUDGET (64ul * 1024 * 1024)   /* SDL gives textures all free CDRAM, about 106 MB (docs/vita.md, Texture memory); the menu needs about 9 MB */

static int g_quit;
static const MenuAppCfg *g_cfg;

static void eng_to_log(const char *line) { log_line("engine: %s", line); }
static double clock_now(void) { return g_cfg->now(); }

int menuapp_battle_enabled = 1;   /* tests/vitamenu.c turns it off: it taps Adventure twice to check input, not to play */
static int g_want_battle;     /* Adventure was activated: the next frame starts the first battle (map and loading screen skipped) */
static void activate(int b) {
    if (b < 0) return;
    log_line("activated %s%s", mm_name(b), b == MM_QUIT ? " -> quit" : b == MM_ADVENTURE && menuapp_battle_enabled ? " -> the first battle (map and loading screen skipped)" : " -> not built yet");
    if (b == MM_QUIT) g_quit = 1;   /* TODO(verify): the original asked "really quit?" first (MM_REALLY_QUIT_*, not built) */
    if (b == MM_ADVENTURE && menuapp_battle_enabled) g_want_battle = 1;
}

static int g_debug, g_have_touch, g_tx, g_ty;
void menuapp_toggle_debug(void) { g_debug = !g_debug; log_line("debug mode %s", g_debug ? "ON (crosshair + hit boxes; in battle: a full collection and a heap census every 10 s)" : "off"); }
int menuapp_debug_on(void) { return g_debug; }

/* debug mode only: one log line per finger event (moves only when the target changes) */
static int g_last_target = -2;
static void log_touch(const MainMenu *m, const GfxEvent *ev) {
    const char *what = ev->type == GFX_EV_MOUSE_DOWN ? "down" : ev->type == GFX_EV_MOUSE_UP ? "up" : "move";
    GfxTouchInfo ti;
    gfx_touch_info(&ti);
    int near_item, dist;
    int t = mm_touch_target(m, ev->x, ev->y, &near_item, &dist);
    if (ev->type == GFX_EV_MOUSE_MOVE && (!g_debug || t == g_last_target)) return;
    g_last_target = t;
    if (ev->x == GFX_TOUCH_NONE) return;
    char res[96];
    if (t >= 0) snprintf(res, sizeof res, "HIT %s (box distance %d%s)", mm_name(t), dist, dist > MM_TOUCH_PAD ? ", snapped" : "");
    else snprintf(res, sizeof res, "no item (nearest %s at %d px, snap limit %d)", mm_name(near_item), dist, MM_TOUCH_SNAP);
    log_line("touch %s: raw finger %.4f,%.4f -> screen %d,%d -> game %d,%d -> %s", what, (double)ti.nx, (double)ti.ny, ti.sx, ti.sy, ev->x, ev->y, res);
    if (ev->type == GFX_EV_MOUSE_UP)
        log_line("touch: SDL mouse events seen while a finger was down so far: %lu (0 = no second mapping)", ti.mouse_while_down);
}

static int handle(MainMenu *m, const GfxEvent *ev) {
    if (ev->touch) {
        if (ev->x != GFX_TOUCH_NONE) { g_have_touch = 1; g_tx = ev->x; g_ty = ev->y; }   /* the crosshair stays at the last position after a lift */
        if (g_debug) log_touch(m, ev);       /* touch lines only in debug mode (Select): frames with logging took 29-52 ms on the device */
        switch (ev->type) {
        case GFX_EV_MOUSE_MOVE: return mm_touch_move(m, ev->x, ev->y);
        case GFX_EV_MOUSE_DOWN: return mm_touch_down(m, ev->x, ev->y);
        case GFX_EV_MOUSE_UP: return mm_touch_up(m, ev->x, ev->y);
        default: return -1;
        }
    }
    switch (ev->type) {
    case GFX_EV_QUIT: g_quit = 1; return -1;
    case GFX_EV_MOUSE_MOVE: return mm_mouse_move(m, ev->x, ev->y);
    case GFX_EV_MOUSE_DOWN: return mm_mouse_down(m, ev->x, ev->y);
    case GFX_EV_MOUSE_UP: return mm_mouse_up(m, ev->x, ev->y);
    case GFX_EV_KEY:
        switch (ev->key) {
        case GFX_KEY_LEFT: return mm_key(m, MMK_LEFT);
        case GFX_KEY_RIGHT: return mm_key(m, MMK_RIGHT);
        case GFX_KEY_UP: return mm_key(m, MMK_UP);
        case GFX_KEY_DOWN: return mm_key(m, MMK_DOWN);
        case GFX_KEY_ENTER: case GFX_KEY_CROSS: return mm_key(m, MMK_ACTIVATE);
        default: return -1;
        }
    default: return -1;
    }
}

static void log_gc_mem(const char *when) {
    VMGCStats g = vm_gc_stats();
    char mem[240];
    g_cfg->memtext(mem, sizeof mem);
    log_line("%s: gc %lu collections (%lu automatic), total %.1f ms, longest pause %.1f ms, heap %lu KB (peak %lu KB, next at %lu KB)",
             when, g.collections, g.automatic, g.seconds * 1000.0, g.longest * 1000.0,
             (unsigned long)(vm_gc_bytes() / 1024), (unsigned long)(g.peak / 1024), (unsigned long)(g.threshold / 1024));
    log_line("%s: %s", when, mem);
}

/* one line per completed collection, with what asked for it (docs/gc.md). Called by the VM at the end of a collection: it only queues a log line. */
static void gc_event_line(const VMGCEvent *e) {
    const char *why = e->cause == 'A' ? "automatic: hard threshold passed at a VM safepoint (stop-the-world)" : e->cause == 'S' ? "a script called collectgarbage() (stop-the-world)" :
                      e->cause == 'F' ? "freeze after the preload (stop-the-world)" : e->cause == 'I' ? "incremental cycle, sliced at the safe point between frames" : "the host asked for a full collection (stop-the-world)";
    char at[80]; at[0] = 0;
    if (e->src[0]) snprintf(at, sizeof at, ", in %s:%d", e->src, e->line);
    log_line("gc #%lu: %s%s; heap %lu -> %lu KB, %.1f ms of collector work", e->seq, why, at, (unsigned long)(e->before / 1024), (unsigned long)(e->after / 1024), e->seconds * 1000);
}
static void log_gc_pauses(const char *when) {
    EngGcStats es = eng_gc_stats(); VMGCStats g = vm_gc_stats(); char ht[200];
    eng_gc_stats_text(ht, sizeof ht);
    log_line("%s: gc pauses between frames: %lu slices in %lu cycles, longest %.2f ms, total %.0f ms (last cycle %.1f ms in %lu slices); atomic step longest %.2f ms; %s", when, es.slices, es.cycles, es.worst_s * 1000, es.total_s * 1000,
             es.last_cycle_s * 1000, es.last_cycle_slices, g.atomic_longest * 1000, ht);
}

/* one full collection, then the census: heap before and after, object counts, live tables per class, the engine's own counters */
static void log_heap_report(const char *when, int frame) {
    EngHeapReport r = eng_heap_report();
    EngLive el = eng_live_counts();
    char cls[400];
    eng_heap_report_text(&r, cls, sizeof cls);
    log_line("%s (battle frame %d): heap %lu KB before, %lu KB live after a full collection (%.1f ms; %lu KB of it frozen code); tables %lu (%lu KB) in %lu classes, closures %lu, strings %lu (%lu KB); pam %lu (made %lu, deleted %lu), linked objects %lu, registry %lu",
             when, frame, r.heap_before_kb, r.heap_kb, r.collect_ms, r.frozen_kb, r.tables, r.table_kb, r.groups, r.closures, r.strings, r.string_kb,
             el.pam_live, el.pam_made, el.pam_dropped, el.linked, el.registry);
    log_line("%s classes:%s", when, cls);
}

/* a small static text label (debug font) as a texture, drawn 1:1 in the screen's black bars */
static GfxTexture *label(const char *line1, const char *line2, const char *line3, const char *line4, int *h_out) {
    enum { LW = 112, LH = 52 };
    static uint32_t px[LW * LH];
    memset(px, 0, sizeof px);                          /* transparent */
    Fb fb = {px, LW, LH, LW};
    const char *lines[4] = {line1, line2, line3, line4};
    for (int i = 0; i < 4; i++)
        if (lines[i] && lines[i][0]) fb_text(&fb, 0, i * 12, lines[i], i < 2 ? FB_RGB(200, 200, 200) : FB_RGB(255, 255, 255), 1);
    *h_out = LH;
    return gfx_texture_create(LW, LH, (const unsigned char *)px);
}

static void log_tex(const char *when, const GfxPainter *gp) {
    PgStats s = gfx_painter_stats(gp);
    log_line("%s: textures scene '%s': %lu resident, %.2f MB of %.0f MB budget (peak %.2f MB), %lu uploads (%.1f ms total), %lu draws from cache, %lu evictions, %lu over budget",
             when, s.scene, s.textures, (double)s.bytes / 1048576.0, (double)s.budget / 1048576.0, (double)s.peak_bytes / 1048576.0,
             s.uploads, s.upload_ms, s.hits, s.evictions, s.over_budget);
}

/* ---- battle frame accounting: one frame = top of loop to top of loop. Components: update (Lua, net of log writes made inside it), draw, present,
 * log (time inside log_line/log_flush during the frame), other (event polling and everything else, e.g. the window's stat lines). ---- */
typedef struct { int valid; double ft, a, b, c, end, lg0, lgup, gc; } BFrame;
typedef struct { double total, up, dr, pr, lg, gc, other; const char *cause; } BComp;
typedef struct { int n, worst_no, slow, slow_log; double sum_up, worst_up, sum_dr, worst_dr, sum_pr, worst_pr, sum_fr, lg_win0; unsigned long fl0; BComp worst; } BWin;
static void bw_reset(BWin *w) { memset(w, 0, sizeof *w); w->lg_win0 = log_spent(); w->fl0 = log_flush_count(); }
static void bframe_close(BWin *w, const BFrame *f, double now0, int frameno) {
    BComp c;
    double lg = log_spent() - f->lg0;
    c.total = now0 - f->ft;
    double up = f->b - f->a, dr = f->c - f->b, pr = f->end - f->c;
    double lg_out = lg - f->lgup;
    c.up = up - f->lgup; if (c.up < 0) c.up = 0;
    c.dr = dr; c.pr = pr; c.lg = lg; c.gc = f->gc;
    c.other = c.total - c.up - dr - pr - lg - c.gc; if (c.other < 0) c.other = 0;
    (void)lg_out;
    c.cause = "update"; double m = c.up;
    if (c.dr > m) { m = c.dr; c.cause = "draw"; }
    if (c.pr > m) { m = c.pr; c.cause = "present"; }
    if (c.lg > m) { m = c.lg; c.cause = "log"; }
    if (c.gc > m) { m = c.gc; c.cause = "gc"; }
    if (c.other > m) { m = c.other; c.cause = "other"; }
    w->n++;
    w->sum_up += up; w->sum_dr += dr; w->sum_pr += pr; w->sum_fr += c.total;
    if (up > w->worst_up) w->worst_up = up;
    if (dr > w->worst_dr) w->worst_dr = dr;
    if (pr > w->worst_pr) w->worst_pr = pr;
    if (c.total > 0.025) { w->slow++; if (c.cause[0] == 'l') w->slow_log++; }
    if (c.total > w->worst.total) { w->worst = c; w->worst_no = frameno; }
}

int menuapp_run(const MenuAppCfg *cfg) {
    g_cfg = cfg;
    g_quit = 0;
    vm_gc_clock = clock_now;
    vm_gc_event_hook = gc_event_line;
    eng_set_log(eng_to_log);

    double t0 = cfg->now();
    char err[400];
    if (eng_init(cfg->data, err, sizeof err) != 0) { log_line("eng_init failed: %s", err); return -1; }
    if (!fs_overlay_path() && cfg->overlay) fs_set_overlay(cfg->overlay);
    if (fs_pak_path())
        log_line("pak: %s, %d files, index %lu KB in memory", fs_pak_path(), fs_pak_files(), (unsigned long)(fs_pak_index_bytes() / 1024));
    else log_line("no main.pak: loose files from %s", fs_root());
    if (fs_overlay_path()) log_line("overlay: %s, %d files (served before the pak)", fs_overlay_path(), fs_overlay_files());
    else log_line("overlay: none (the JPEG 2000 images, e.g. the menu background, will not load)");
    int failed = eng_boot();
    log_line("boot: %d failed step(s), %d missing native(s), %.2f s", failed, eng_missing_count(), cfg->now() - t0);
    log_gc_mem("after boot");

    MainMenu m;
    mm_init(&m, "Lex");                /* TODO: the real profile (users/NAME.dat) and its name */
    mm_read_profile(&m);
    log_line("Lex animation (mmlex.pam): %s", mm_load_anim(&m) == 0 ? "loaded" : "NOT loaded, menu has no Lex");
    m.focus = mm_default_focus(&m);    /* D-pad starts on Adventure; the first touch or mouse move clears it */
    log_line("first focus: %s", mm_name(m.focus));
    if (gfx_init("Bookworm Adventures (rebuild)", W, H, 960, 544) != 0) { log_line("gfx_init failed"); return -1; }
    log_line("gfx: %s", gfx_describe());
    static GfxPainter gp;
    gfx_painter_init(&gp, cfg->now);
    gfx_painter_scene(&gp, "mainmenu", TEX_BUDGET);
    int lh1, lh2;
    char id1[16], id2[16];
    snprintf(id1, sizeof id1, "%.13s", cfg->build);
    snprintf(id2, sizeof id2, "%.13s", strlen(cfg->build) > 13 ? cfg->build + 13 : "");
    GfxTexture *lab = label("bookworm-vita", "build", id1, id2, &lh1);
    GfxTexture *hint = label("Start: quit", "", "", "", &lh2);

    double sum_work = 0, worst_work = 0, sum_frame = 0, worst_frame = 0, sum_draw = 0;
    int worst_work_at = 0, frames = 0, win_frames = 0, stat_lines = 0, win_start = 1;
    double frame_start = cfg->now(), last_anim = frame_start;
    log_line("menu loop: start");
    int in_battle = 0, bframes = 0, bwin = 0, bstat_lines = 0;
    double dbg_gc_t = 0;
    double bwin_start_t = 0;
    BFrame pf; memset(&pf, 0, sizeof pf);
    BWin bw; memset(&bw, 0, sizeof bw);
    while (!g_quit && (cfg->max_frames == 0 || frames < cfg->max_frames)) {
        double lg_top = log_spent();
        if (in_battle && pf.valid) {      /* close the previous frame: top of loop to top of loop, so the tail (stat lines, log flush) is counted */
            double now0 = cfg->now();
            bframe_close(&bw, &pf, now0, bframes);
            if (bw.n == 60 || bframes == 1) {
                if (bstat_lines++ < MAX_STAT_LINES) {
                    EngBattleStats bs = eng_battle_stats(1);
                    VMStats vs = vm_stats();
                    VMGCStats gs = vm_gc_stats();
                    log_line("battle frames %d..%d: Lua update avg %.2f worst %.2f ms, draw (Lua + painter) avg %.2f worst %.2f ms, present avg %.2f worst %.2f ms, frame (top to top) avg %.2f worst %.2f ms%s",
                             bframes - bw.n + 1, bframes, bw.sum_up * 1000 / bw.n, bw.worst_up * 1000, bw.sum_dr * 1000 / bw.n, bw.worst_dr * 1000,
                             bw.sum_pr * 1000 / bw.n, bw.worst_pr * 1000, bw.sum_fr * 1000 / bw.n, bw.worst.total * 1000, bframes == 1 ? "  [first frame]" : "");
                    log_line("worst frame #%d %.1f ms = update %.1f + draw %.1f + present %.1f + log %.1f + gc %.1f + other %.1f; cause: %s; %d frames over 25 ms (%d caused by log); log in window: %.1f ms in %lu flushes (worst %.1f ms), %d lines pending",
                             bw.worst_no, bw.worst.total * 1000, bw.worst.up * 1000, bw.worst.dr * 1000, bw.worst.pr * 1000, bw.worst.lg * 1000, bw.worst.gc * 1000, bw.worst.other * 1000,
                             bw.worst.cause, bw.slow, bw.slow_log, (log_spent() - bw.lg_win0) * 1000, log_flush_count() - bw.fl0, log_flush_worst() * 1000, log_pending());
                    {   /* leak report: what is alive now (docs/leaks.md). Counters are incremental, so this is cheap. */
                        EngLive el = eng_live_counts();
                        PgStats ps = gfx_painter_stats(&gp);
                        unsigned long gn; double gt, gw;
                        eng_gc_step_stats(&gn, &gt, &gw);
                        log_line("battle live: pam %lu (made %lu, deleted %lu), lua tables %lu closures %lu strings %lu, gfx slots %lu, image slots %lu, registry %lu, linked objects %lu; textures %lu (%lu KB, %lu uploads, %lu evictions); gc at the safe point: %lu cycles (longest slice %.1f ms, total %.0f ms), frozen %lu KB",
                                 el.pam_live, el.pam_made, el.pam_dropped, el.tables, el.closures, el.strings, el.gfx_slots, el.img_slots, el.registry, el.linked,
                                 ps.textures, ps.bytes / 1024, ps.uploads, ps.evictions, gn, gw * 1000, gt * 1000, (unsigned long)(vm_gc_frozen_bytes() / 1024));
                        char lst[200]; lst[0] = 0;
                        for (int li = 0; li < el.nlist && li < 4; li++) { size_t o = strlen(lst); snprintf(lst + o, sizeof lst - o, " %s=%lu", el.list[li].name, el.list[li].n); }
                        if (lst[0]) log_line("battle lists:%s", lst);
                    }
                    FastStats fst = fast_stats(0);
                    log_line("battle ticks: %.2f per frame (cap 3), %lu of %lu frames on the 60 Hz grid, %lu dropped, cost per tick avg %.2f ms worst %.2f ms; icase fallback %lu calls %lu map builds; gc %lu automatic, longest %.1f ms, total %.0f ms, heap %lu KB; fast path: particles %lu C / %lu Lua, anims %lu C / %lu Lua",
                             bs.frames ? (double)bs.ticks / (double)bs.frames : 0, bs.snapped, bs.frames, bs.dropped, bs.ticks ? bs.tick_s * 1000 / (double)bs.ticks : 0, bs.tick_worst_s * 1000,
                             vs.icase_calls, vs.icase_map_builds, gs.automatic, gs.longest * 1000, gs.seconds * 1000, (unsigned long)(vm_gc_bytes() / 1024),
                             fst.part_fast, fst.part_slow, fst.anim_fast, fst.anim_slow);
                }
                if (bstat_lines == 3) {      /* one profile window: frames ~120..180, then off */
                    vm_prof_reset(); vm_stats_reset(); vm_prof_on = 1;
                } else if (bstat_lines == 4 && vm_prof_on) {
                    vm_prof_on = 0;
                    VMProfRow rows[10];
                    int pn = vm_prof_top(rows, 10);
                    VMStats vs2 = vm_stats();
                    log_line("lua profile (60 frames, self time incl. natives called, with the profiler's own overhead): %lu native calls, %.0f ms in natives", vs2.native_calls, vs2.native_s * 1000);
                    for (int pi = 0; pi < pn; pi++) log_line("  #%d %.60s:%d self %.1f ms, %llu insn, %lu calls", pi + 1, rows[pi].src, rows[pi].line, rows[pi].self_s * 1000, rows[pi].insn, rows[pi].calls);
                    vm_prof_reset();
                }
                if (bstat_lines == 2 || bstat_lines == 6) { log_gc_mem(bstat_lines == 2 ? "battle after 60 frames" : "battle after 300 frames"); log_tex("battle", &gp); }
                if (bstat_lines <= MAX_STAT_LINES && eng_gc_stats().slices) log_gc_pauses("battle");
                bwin = 0;
                bw_reset(&bw);
            }
            pf.valid = 0;
            frame_start = now0;
        }
        cfg->poll();
        GfxEvent ev;
        if (in_battle) {
            while (gfx_poll(&ev) != GFX_EV_NONE) {
                if (ev.type == GFX_EV_QUIT) g_quit = 1;
                else if (ev.type == GFX_EV_MOUSE_MOVE) eng_battle_mouse_move(ev.x, ev.y);
                else if (ev.type == GFX_EV_MOUSE_DOWN) eng_battle_mouse(ev.x, ev.y, ev.touch ? 1 : ev.button, 1);
                else if (ev.type == GFX_EV_MOUSE_UP) eng_battle_mouse(ev.x, ev.y, ev.touch ? 1 : ev.button, 0);
                else if (ev.type == GFX_EV_KEY) eng_battle_key(ev.key);
            }
        }
        else while (gfx_poll(&ev) != GFX_EV_NONE) activate(handle(&m, &ev));
        if (g_quit) break;
        if (g_want_battle && !in_battle) {
            g_want_battle = 0;
            double bs = cfg->now();
            log_line("battle: starting (menu textures are dropped, scene 'battle')");
            gfx_painter_scene(&gp, "battle", TEX_BUDGET);        /* TODO: base the budget on the texprobe measurement (docs/vita.md) */
            eng_set_painter(&gp.base);
            eng_cursor_overlay = 1;                             /* the D-pad cursor frame over the board (ours; the original had a mouse) */
            int rc = eng_battle_start();
            log_line("battle: start %s in %.2f s, %d missing native(s)", rc == 0 ? "ok" : "FAILED", cfg->now() - bs, eng_missing_count());
            log_gc_mem("after battle start");
            if (rc != 0) { g_quit = 1; break; }
            {   double ps = cfg->now();
                eng_battle_preload(&gp.base);
                log_line("battle: preload took %.2f s", cfg->now() - ps);
                log_gc_mem("after preload");
                log_tex("after preload", &gp);
                vm_stats_reset();
            }
            in_battle = 1;
            log_flush("battle start");
            log_set_buffered(5.0);
            bw_reset(&bw);
            frame_start = cfg->now(); last_anim = frame_start; bwin_start_t = frame_start;
            continue;
        }
        if (in_battle) {
            double a = cfg->now();
            double lg_a = log_spent();
            eng_battle_update(a - last_anim);
            last_anim = a;
            double b = cfg->now();
            double lg_b = log_spent();
            gfx_painter_frame(&gp);
            gfx_clear(0, 0, 0);
            eng_battle_draw(&gp.base);
            double c = cfg->now();
            gfx_end_canvas();
            gfx_draw_screen(lab, 4, 4);
            gfx_draw_screen(hint, 4, 544 - 20);
            gfx_present();
            double end = cfg->now();
            double g0 = cfg->now();
            eng_gc_step();               /* safe point: between frames, nothing from C in flight */
            if (g_debug && end - dbg_gc_t >= 10.0) {      /* debug mode (Select): a full collection every 10 s and what is alive after it (docs/leaks.md); the pause counts as this frame's gc */
                dbg_gc_t = end;
                log_heap_report("debug gc", bframes);
            }
            double gc_t = cfg->now() - g0;
            log_tick();                  /* flushes the buffered log when 5 s are due; counted in this frame's tail */
            pf.valid = 1; pf.ft = frame_start; pf.a = a; pf.b = b; pf.c = c; pf.end = end; pf.lg0 = lg_top; pf.lgup = lg_b - lg_a; pf.gc = gc_t;
            bframes++; bwin++;
            continue;
        }

        double a = cfg->now();
        mm_update(&m, a - last_anim);
        last_anim = a;
        gfx_painter_frame(&gp);
        gfx_clear(0, 0, 0);
        mm_paint(&m, &gp.base);
        if (g_debug) mm_debug_paint(&m, &gp.base, g_have_touch, g_tx, g_ty);
        double b = cfg->now();
        gfx_end_canvas();                                     /* bilinear canvas -> screen, letterboxed */
        gfx_draw_screen(lab, 4, 4);                           /* build ID in the left bar */
        gfx_draw_screen(hint, 4, 544 - 20);
        double work_end = cfg->now();
        gfx_present();                  /* waits for vblank, so frame time is capped at 16.7 ms */
        double end = cfg->now();

        frames++; win_frames++;
        /* "work" = input + painting + submitting; "frame" = loop to loop including the vblank wait */
        double work = work_end - frame_start, frame = end - frame_start;
        sum_work += work; sum_frame += frame; sum_draw += b - a;
        if (work > worst_work) { worst_work = work; worst_work_at = frames; }
        if (frame > worst_frame) worst_frame = frame;
        if (win_frames == STAT_FRAMES) {
            if (stat_lines++ < MAX_STAT_LINES) {
                char title[40];
                snprintf(title, sizeof title, "frames %d..%d", win_start, frames);
                log_line("%s: work avg %.2f ms worst %.2f ms (frame %d), paint avg %.2f ms, frame time incl. vblank avg %.2f ms worst %.2f ms%s",
                         title, sum_work * 1000 / STAT_FRAMES, worst_work * 1000, worst_work_at, sum_draw * 1000 / STAT_FRAMES,
                         sum_frame * 1000 / STAT_FRAMES, worst_frame * 1000, win_start == 1 ? "  [window 1 includes the image uploads]" : "");
                if (stat_lines == 1) { log_gc_mem("after 300 frames"); log_tex("after 300 frames", &gp); }
            }
            win_frames = 0; win_start = frames + 1;
            sum_work = sum_frame = sum_draw = worst_work = worst_frame = 0; worst_work_at = 0;
        }
        frame_start = end;
    }
    log_line("loop: end after %d menu frames and %d battle frames", frames, bframes);
    log_set_buffered(0);          /* flushes the rest */
    (void)bwin_start_t;
    log_gc_mem("at exit (no collection yet: live + garbage since the last one)");
    log_gc_pauses("at exit");
    if (in_battle) log_heap_report("at exit, after a full collection", bframes);
    log_tex("at exit", &gp);
    gfx_painter_free(&gp);
    gfx_texture_destroy(lab);
    gfx_texture_destroy(hint);
    mm_free(&m);
    gfx_shutdown();
    eng_shutdown();
    return 0;
}
