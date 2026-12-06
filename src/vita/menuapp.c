/* menuapp.c - see menuapp.h. Controls: touch = mouse (finger down hovers, lifting over the same button activates),
 * D-pad moves between unlocked items, Cross activates, Start quits (handled by the platform poll as GFX_EV_QUIT). */
#include "menuapp.h"
#include "applog.h"
#include "canvas.h"
#include "engine.h"
#include "curtain.h"
#include "fastpath.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include "font.h"
#include "swfb.h"
#include "mainmenu.h"
#include "audio.h"
#include "vplayer.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define W 800
#define H 600
#define STAT_FRAMES 300
#define MAX_STAT_LINES 24      /* menu: one line per 300 frames; stop logging after this many */
#define BATTLE_EARLY_WINDOWS 6 /* battle: the first windows are 60 frames (1 s: profile, gc and texture reports hang off them), then one every BATTLE_STAT_SECS */
#define BATTLE_STAT_SECS 10.0
#define SLOW_MENU_FRAME 0.05   /* menu frames whose work takes longer than this get a breakdown line */
#define TEX_BUDGET (64ul * 1024 * 1024)   /* SDL gives textures all free CDRAM, about 106 MB (docs/vita.md, Texture memory); the menu needs about 9 MB */

static int g_quit;
static const MenuAppCfg *g_cfg;

static void eng_to_log(const char *line) { log_line("engine: %s", line); }
static double clock_now(void) { return g_cfg->now(); }

int menuapp_battle_enabled = 1;   /* tests/vitamenu.c turns it off: it taps Adventure twice to check input, not to play */
static double g_quit_at;      /* T30: quit once "Don't leave me!" has played (or after 3 s) */
static int g_want_battle;     /* Adventure was activated: the next frame starts the first battle (map and loading screen skipped) */
static int g_engine_used;
static int g_in_battle;      /* T43: mirrors the loop's in_battle (the debug Square works on the main menu only) */
static char g_debug_gem[32]; static int g_debug_hearts;   /* T36 device runs: the debug start's "hearts=N" (Lex at N hearts: a debug jump to a late chapter starts a level-1 Lex) */  /* T51: the debug start's gem for the whole board */     /* T9: a battle ran and was quit to the main menu: the next Adventure starts a fresh engine (eng_restart) */
static void activate(int b) {
    if (b < 0) return;
    log_line("activated %s%s", mm_name(b), b == MM_QUIT ? " -> Really Quit?" : b == MM_OPTIONS ? " -> the Options dialog" : b == MM_CHANGE_USER ? " -> Select a user" : b == MM_TOME ? " -> the Tome of Knowledge" : b == MM_HALLOFFAME ? " -> the Hall of Fame" : b == MM_ADVENTURE && menuapp_battle_enabled ? " -> the first battle (map and loading screen skipped)" : b == MM_ARENA && menuapp_battle_enabled ? " -> the Arena" : b == MM_CLIPS ? " -> Clips and Giggles" : " -> not built yet");
    if (b == MM_OPTIONS) { eng_options_open("the main menu"); return; }   /* T36 */
    if (b == MM_CHANGE_USER) { eng_users_open(); return; }               /* T38 */
    if (b == MM_TOME) { if (eng_tome_open() != 0) log_line("tome: could not open"); return; }   /* T45 */
    if (b == MM_CLIPS) { if (eng_mp_open() != 0) log_line("clips and giggles: could not open"); return; }   /* the film reel, once the Arena is beaten */
    if (b == MM_MINIGAMES) {      /* T43: the hut once Book 2 is done (profile UnlockedMiniGames); locked, the menu's own scroll says so */
        char o[64]; eng_eval("return profile.Get('UnlockedMiniGames', false)", o, sizeof o);
        if (!strcmp(o, "true")) { if (eng_hut_open() != 0) log_line("hut: could not open"); } else log_line("mini-games: locked (UnlockedMiniGames is %s)", o);
        return;
    }
    if (b == MM_HALLOFFAME) { if (eng_hof_open() != 0) log_line("hof: could not open"); return; }   /* T46 */
    if (b == MM_QUIT) { eng_reallyquit_open(); return; }   /* T37: "Really Quit?" first */
    if (b == MM_ADVENTURE && menuapp_battle_enabled && !g_want_battle) { g_want_battle = 1; curtain_close(); }   /* the battle loads once the curtain is closed */
    if (b == MM_ARENA && menuapp_battle_enabled && !g_want_battle) {      /* T44: the Arena (the colosseum is only clickable once UnlockedArena: Book 3 done) */
        eng_arena = 1; g_want_battle = 1; curtain_close();
    }
}

static int g_debug, g_have_touch, g_tx, g_ty;
static int g_menu_visit;      /* counts the main menu's visits (eng_menu_announce once per visit) */
void menuapp_toggle_debug(void) { g_debug = !g_debug; log_line("debug mode %s", g_debug ? "ON (crosshair + hit boxes; in battle: a full collection and a heap census every 10 s)" : "off"); }
int menuapp_debug_on(void) { return g_debug; }
/* debug mode, Triangle: Lex at a quarter heart, so the enemy's next hit is a defeat (the device loop tests the chapter restart with it). A no-op outside a battle. */
void menuapp_debug_weak_enemy(void) {     /* T15: debug mode, Circle: the enemy to a quarter heart, so the next word kills it */
    char o[200];
    int r = eng_eval("gBattleEngine.mEnemyPtr:SetHealth(0.25, gBattleEngine.mEnemyPtr.mMaxHealth)", o, sizeof o);
    log_line("debug: the enemy set to a quarter heart%s%s", r == 0 ? "" : ": ", r == 0 ? "" : o);
}
void menuapp_debug_unlock_minigames(void) {     /* debug mode, Square on the main menu: the mini-games unlocked (profile UnlockedMiniGames) and the hut open (T43) */
    char o[200];
    if (g_in_battle || g_want_battle) { gfx_post_key(GFX_KEY_SQUARE); return; }   /* in a battle Square stays Attack */
    int r = eng_eval("profile.Set('UnlockedMiniGames', true)", o, sizeof o);
    log_line("debug: mini-games unlocked%s%s; the hut: %s", r == 0 ? "" : ": ", r == 0 ? "" : o, eng_hut_open() == 0 ? "open" : "could not open");
}
void menuapp_debug_low_health(void) {
    char o[200];
    int r = eng_eval("gBattleEngine.mPlayerPtr:SetHealth(0.25, gBattleEngine.mPlayerPtr.mMaxHealth)", o, sizeof o);
    log_line("debug: Lex set to a quarter heart%s%s", r == 0 ? "" : ": ", r == 0 ? "" : o);
}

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

static void modal_event(const GfxEvent *ev, void (*mouse)(int, int, int), void (*key)(int)) {   /* T36/T37: a dialog over the main menu takes the input */
    if (ev->type == GFX_EV_MOUSE_MOVE) mouse(ev->x, ev->y, -1);
    else if (ev->type == GFX_EV_MOUSE_DOWN && (ev->touch || ev->button == 1)) mouse(ev->x, ev->y, 1);
    else if (ev->type == GFX_EV_MOUSE_UP && (ev->touch || ev->button == 1)) mouse(ev->x, ev->y, 0);
    else if (ev->type == GFX_EV_KEY) key(ev->key);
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
    case GFX_EV_KEY: return -1;      /* the owner (2026-11-25): the main menu is touch only (the D-pad and stick navigation never worked well); dialogs keep the pad */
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
    if (eng_audio_on) {          /* T35: effects decoded (by the prefetch thread or on a play), plays that waited for the prefetch, decodes on the game thread */
        AudioStats a = audio_stats();
        log_line("%s: audio: %lu effects decoded (%d KB, %.0f ms decoding), %lu on the game thread, %lu plays waited for the prefetch (%lu dropped)",
                 when, a.decoded, a.cache_kb, a.decode_ms, a.sync_decodes, a.deferred, a.deferred_dropped);
    }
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

/* the update schedule as the frames saw it (docs/ticks.md): frame-time spread and sliding 3-frame windows holding exactly 5 updates (a steady 60 Hz display
 * gives 1,2,2: every window holds 5; a window with 4 or 6 is a visible uneven step, unless a frame really took two vblanks) */
typedef struct { double dt_min, dt_max; int r[3], n, even, windows; } BEven;
static void ev_reset(BEven *e) { memset(e, 0, sizeof *e); }
static void ev_add(BEven *e, double dt, int ran) {
    if (dt > 0) { if (e->dt_min == 0 || dt < e->dt_min) e->dt_min = dt; if (dt > e->dt_max) e->dt_max = dt; }
    e->r[e->n % 3] = ran; e->n++;
    if (e->n >= 3) { e->windows++; if (e->r[0] + e->r[1] + e->r[2] == 5) e->even++; }
}

/* while a valid word is on screen (the expensive phase: glow, sparkles, particles): one extra line per 60 frames, or when the word changes or goes */
typedef struct { int frames, first; double up_sum, up_worst; unsigned long ticks; FastStats f0; char word[64]; int tiles; } VWord;
static int g_vw_prof;      /* 1: the Lua profiler runs for this long-word window (once per run), 2: done */
static void vw_emit(VWord *v, int last) {
    FastStats f = fast_stats(0);
    if (g_vw_prof == 1) {     /* T19: where a long valid word's update time goes (the glow, the sparkles; up to 15 ms a frame with 11 tiles) */
        vm_prof_on = 0; g_vw_prof = 2;
        VMProfRow rows[12]; int pn = vm_prof_top(rows, 12);
        VMStats vs = vm_stats();
        log_line("lua profile, valid word %s (%d tiles), frames %d..%d: %lu native calls, %.0f ms in natives", v->word, v->tiles, v->first, last, vs.native_calls, vs.native_s * 1000);
        for (int pi = 0; pi < pn; pi++) log_line("  #%d %.60s:%d self %.1f ms, %llu insn, %lu calls", pi + 1, rows[pi].src, rows[pi].line, rows[pi].self_s * 1000, rows[pi].insn, rows[pi].calls);
        vm_prof_reset();
    }
    log_line("valid word %s (%d tiles) on screen, battle frames %d..%d: update avg %.2f worst %.2f ms per frame, %.2f updates per frame (%.2f ms each); fast path in these frames: particles %lu C / %lu Lua, anims %lu C / %lu Lua",
             v->word, v->tiles, v->first, last, v->up_sum * 1000 / v->frames, v->up_worst * 1000, (double)v->ticks / v->frames, v->ticks ? v->up_sum * 1000 / (double)v->ticks : 0,
             f.part_fast - v->f0.part_fast, f.part_slow - v->f0.part_slow, f.anim_fast - v->f0.anim_fast, f.anim_slow - v->f0.anim_slow);
    v->frames = 0;
}
static void vw_frame(VWord *v, double up, int ran, int frameno) {
    char w[64]; int valid = 0;
    int n = eng_battle_word(w, sizeof w, &valid, NULL);
    if (v->frames && (!valid || strcmp(w, v->word))) vw_emit(v, frameno - 1);
    if (!valid) return;
    if (!v->frames) {
        v->f0 = fast_stats(0); snprintf(v->word, sizeof v->word, "%s", w); v->tiles = n; v->first = frameno; v->up_sum = v->up_worst = 0; v->ticks = 0;
        if (n >= 8 && !g_vw_prof && !vm_prof_on) { vm_prof_reset(); vm_stats_reset(); vm_prof_on = 1; g_vw_prof = 1; }
    }
    v->frames++; v->up_sum += up; if (up > v->up_worst) v->up_worst = up; v->ticks += (unsigned long)(ran > 0 ? ran : 0);
    if (v->frames == 60) vw_emit(v, frameno);
}

/* one frame of the loading screen: the closed curtain, the banner and the bar at `progress` (drawn between the blocking load steps) */
static GfxPainter *g_lgp; static GfxTexture *g_llab;
/* ---- T47: a cutscene (images/cutscenes/NAME.swf in the game's terms: ours plays NAME.mp4 from the overlay, made by make cutscenes). Its own frame loop: the
 * video stretched over the game's 800x600 (the films are 640x480: x1.25); Cross or a tap jumps to the next scene (the film's "...start" labels, NAME.labels),
 * Circle skips the rest. TODO(verify): how the original's player let the player skip, and whether it drew the cinematic bars and the book's title. ---- */
static void play_cutscene(const char *swf) {
    const char *ovl = fs_overlay_path(), *dot = strrchr(swf, '.');
    char base[256], mp4[300], lab[300], err[200];
    snprintf(base, sizeof base, "%s/%.*s", ovl ? ovl : "", dot ? (int)(dot - swf) : (int)strlen(swf), swf);
    snprintf(mp4, sizeof mp4, "%s.mp4", base); snprintf(lab, sizeof lab, "%s.labels", base);
    double starts[32]; int ns = 0;
    FILE *lf = fopen(lab, "r");
    if (lf) { char line[128]; double t; char name[64]; while (ns < 32 && fgets(line, sizeof line, lf)) if (sscanf(line, "%lf %63s", &t, name) == 2 && strstr(name, "start") && t > 0.05) starts[ns++] = t; fclose(lf); }
    VPlayer *v = vplayer_open(mp4, err, sizeof err);
    if (!v) { log_line("cutscene: %s not played: %s", swf, err); return; }
    log_line("cutscene: playing %s (%d scene starts)", mp4, ns);
    double t0 = g_cfg->now(), last = t0, nowt = t0;
    int skipped = 0, nexts = 0;
    for (;;) {
        if (g_cfg->poll) g_cfg->poll();
        GfxEvent ev; int next = 0, stop = 0;
        while (gfx_poll(&ev) != GFX_EV_NONE) {
            if (ev.type == GFX_EV_QUIT) { g_quit = 1; stop = 1; }
            else if (ev.type == GFX_EV_MOUSE_DOWN && (ev.touch || ev.button == 1)) next = 1;
            else if (ev.type == GFX_EV_KEY && (ev.key == GFX_KEY_CROSS || ev.key == GFX_KEY_ENTER || ev.key == GFX_KEY_SPACE)) next = 1;
            else if (ev.type == GFX_EV_KEY && (ev.key == GFX_KEY_CIRCLE || ev.key == GFX_KEY_ESCAPE)) stop = 1;
        }
        if (stop) { skipped = 1; break; }
        if (next) {
            double t = vplayer_time(v); int i = 0;
            while (i < ns && starts[i] <= t + 0.3) i++;
            nexts++;
            if (i >= ns) { log_line("cutscene: Cross at %.1f s: the last scene, the film ends", t); skipped = 1; break; }
            log_line("cutscene: Cross at %.1f s: on to the scene at %.1f s", t, starts[i]);
            vplayer_seek(v, starts[i]);
        }
        GfxTexture *tex = NULL; int w = 0, h = 0;
        if (!vplayer_frame(v, &tex, &w, &h)) break;
        nowt = g_cfg->now(); eng_audio_tick(nowt - last); last = nowt;
        gfx_clear(0, 0, 0);
        if (tex) gfx_draw(tex, 0, 0, w, h, 0, 0, 800, 600);
        gfx_end_canvas();
        gfx_present();
        if (nowt - t0 > 900) break;          /* a safety net */
    }
    vplayer_close(v);
    log_line("cutscene: %s after %.1f s (%d skip(s))", skipped ? "stopped" : "over", g_cfg->now() - t0, nexts);
}
static void loading_frame(double progress) {
    if (!g_lgp) return;
    curtain_set_closed();
    curtain_loading(1, progress);
    curtain_tick(1.0 / 60);          /* the stripes move a little each step */
    gfx_painter_frame(g_lgp);
    gfx_clear(0, 0, 0);
    curtain_draw(&g_lgp->base);
    gfx_end_canvas();
    if (g_llab) gfx_draw_screen(g_llab, 4, 4);
    gfx_present();
}
/* ---- T31: the intro loading screen (the owner's frame: reference/native/IntroScreen.png) ----
 * The closed curtain; the game's logo (IMAGE_MM_LOGO) with "Deluxe" (IMAGE_TS_DELUXE) under it at the top; the letters L O A D I N G on title tiles
 * (IMAGE_TS_TILE) along the bottom on a slight squiggle; Lex (lex.pam, "eat") chomping through them from the left, each with the CHOMP sound (the owner).
 * Our load is one blocking step (eng_boot, ~2.4 s on the Vita), so the screen is drawn before it and Lex eats the word after it; then the curtain opens
 * onto the menu (T27). Positions from the frame (D at x 378, I 426, N 478, G 540; tops 470-482), the rest of the row and Lex's anchor by extension.
 * TODO(verify) the timing and Lex's place against the original's motion. */
#include "pam.h"
#define INTRO_N 7
static const char INTRO_WORD[INTRO_N + 1] = "LOADING";
static const int INTRO_X[INTRO_N] = {218, 272, 325, 378, 426, 478, 540}, INTRO_Y[INTRO_N] = {478, 470, 476, 478, 480, 470, 474};
static PamAnim *g_intro_lex;
typedef struct { Painter *p; const Font *f; const char *fid; } MText;
static void mtext_blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    MText *t = (MText *)ctx; char key[64] = "font"; static const Rgba black = {0, 0, 0, 255};
    for (int i = 0; i < t->f->nlayers; i++) if (&t->f->layer[i].img == img) { snprintf(key, sizeof key, "font:%s:%d", t->fid, i); break; }
    t->p->blit(t->p, key, img, sx, sy, sw, sh, dx, dy, &black);
}
static void menuapp_text(Painter *pt, const Font *f, const char *fid, const char *s, int x, int y) {   /* black text, y = the baseline */
    MText t = {pt, f, fid}; font_draw(f, s, x, y, mtext_blit, &t);
}
static void intro_draw(Painter *pt, double eaten) {       /* eaten: tiles gone so far (fractional: Lex moves between tiles) */
    curtain_set_closed(); curtain_loading(0, 0); curtain_draw(pt);
    int cols = 1;
    const Image *logo = eng_image("IMAGE_MM_LOGO", NULL, NULL), *dlx = eng_image("IMAGE_TS_DELUXE", NULL, NULL), *tile = eng_image("IMAGE_TS_TILE", &cols, NULL);
    if (logo) pt->blit(pt, "IMAGE_MM_LOGO", logo, 0, 0, logo->w, logo->h, 400 - logo->w / 2, 72, NULL);
    if (dlx) pt->blit(pt, "IMAGE_TS_DELUXE", dlx, 0, 0, dlx->w, dlx->h, 398 - dlx->w / 2, 72 + (logo ? logo->h : 140) - 30, NULL);
    const Font *f = eng_font("FONT_TILE");
    for (int i = (int)eaten; i < INTRO_N; i++) {
        if (tile) pt->blit(pt, "IMAGE_TS_TILE", tile, 0, 0, tile->w / (cols < 1 ? 1 : cols), tile->h, INTRO_X[i], INTRO_Y[i], NULL);
        if (f) {
            char ch[2] = {INTRO_WORD[i], 0};
            int tw = tile ? tile->w / (cols < 1 ? 1 : cols) : 48, th = tile ? tile->h : 48;
            (void)th;    /* the image is 67 px with its shadow; the tile face is the top ~48: centre the capital (~28 of FONT_TILE's ascent 36) there */
            int x = INTRO_X[i] + (tw - font_string_width(f, ch)) / 2, y = INTRO_Y[i] + 38;
            menuapp_text(pt, f, "FONT_TILE", ch, x, y);
        }
    }
    if (g_intro_lex) {
        double fx = eaten < INTRO_N ? INTRO_X[0] + (INTRO_X[INTRO_N - 1] - INTRO_X[0]) * eaten / (INTRO_N - 1) : INTRO_X[INTRO_N - 1] + 60;
        pam_anim_draw(g_intro_lex, pt, (float)(fx - 311), 215.f, NULL);     /* his body ends ~13 px left of the next tile (the frame: Lex at 280-365, D at 378) */
    }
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
    /* T31: the screen, the sound and the curtain before the blocking boot, so the intro shows while it loads */
    if (gfx_init("Bookworm Adventures (rebuild)", W, H, 960, 544) != 0) { log_line("gfx_init failed"); return -1; }
    gfx_set_stretch(eng_options_widescreen() ? GFX_WIDESCREEN_PCT : 0);
    log_line("gfx: %s", gfx_describe());
    static GfxPainter gp;
    gfx_painter_init(&gp, cfg->now);
    gfx_painter_scene(&gp, "intro", TEX_BUDGET);
    if (cfg->audio_open) {      /* T30: the game's sound (the mixer: src/audio/) */
        char ai[200]; int ar = cfg->audio_open(ai, sizeof ai);
        eng_audio_on = ar == 0;
        log_line("%s", ai[0] ? ai : ar == 0 ? "audio: on" : "audio: FAILED");
    } else log_line("audio: off (no device in this host)");
    log_line("curtain: %s", curtain_load() == 0 ? "images copied (11 cels, banner, wait bar)" : "images MISSING (no curtain)");
    {   char pe[200]; g_intro_lex = pam_anim_load("images/pam/lex.pam", NULL, NULL, pe, sizeof pe);
        if (g_intro_lex) pam_anim_play(g_intro_lex, "eat"); else log_line("intro: lex.pam not loaded: %s", pe); }
    gfx_painter_frame(&gp); gfx_clear(0, 0, 0); intro_draw(&gp.base, 0); gfx_end_canvas(); gfx_present();
    eng_text_input_hook = gfx_text_input; eng_text_take_hook = gfx_text_take;   /* T38: the New User name (the Vita's system keyboard) */
    if (eng_users_dir) eng_users_load();   /* T38: the current user's profile file, before the boot reads it */
    int failed = eng_boot();
    log_line("boot: %d failed step(s), %d missing native(s), %.2f s", failed, eng_missing_count(), cfg->now() - t0);
    log_gc_mem("after boot");
    {   /* Lex eats LOADING, a tile every INTRO_TILE_S, CHOMP on each */
        const double INTRO_TILE_S = 0.22;
        double ts = cfg->now(), last = ts; int chomped = 0;
        while (!g_quit) {
            double now = cfg->now(), eaten = (now - ts) / INTRO_TILE_S;
            if (g_intro_lex) { pam_anim_run(g_intro_lex, now - last); if (g_intro_lex->stopped) pam_anim_play(g_intro_lex, "eat"); }
            last = now;
            while (chomped < INTRO_N && eaten >= chomped + 1) { eng_play_sound("SOUND_CHOMP"); chomped++; }
            gfx_painter_frame(&gp); gfx_clear(0, 0, 0); intro_draw(&gp.base, eaten); gfx_end_canvas(); gfx_present();
            eng_audio_tick(1.0 / 60);
            if (eaten >= INTRO_N + 1.5) break;
            GfxEvent ev; while (gfx_poll(&ev) != GFX_EV_NONE) if (ev.type == GFX_EV_QUIT) g_quit = 1;
        }
        if (g_intro_lex) { pam_anim_free(g_intro_lex); g_intro_lex = NULL; }
        log_line("intro: Lex ate LOADING in %.2f s", cfg->now() - ts);
    }

    MainMenu m;
    mm_init(&m, eng_users_current_name());   /* T38: the current user (users.inc) */
    mm_read_profile(&m);
    log_line("menu: unlocks (tome %d, mini-games %d, arena %d, clips %d)", m.unlocked[MM_TOME], m.unlocked[MM_MINIGAMES], m.unlocked[MM_ARENA], m.unlocked[MM_CLIPS]);
    log_line("Lex animation (mmlex.pam): %s", mm_load_anim(&m) == 0 ? "loaded" : "NOT loaded, menu has no Lex");
    m.focus = -1;                      /* touch only: no pad focus on the main menu (the owner, 2026-11-25) */
    m.voiced = m.focus;                /* T30: the starting highlight is not announced (only a highlight the player moves to) */
    log_line("first focus: %s", mm_name(m.focus));
    gfx_painter_scene(&gp, "mainmenu", TEX_BUDGET);
    int lh1, lh2;
    char id1[16], id2[16];
    snprintf(id1, sizeof id1, "%.13s", cfg->build);
    snprintf(id2, sizeof id2, "%.13s", strlen(cfg->build) > 13 ? cfg->build + 13 : "");
    GfxTexture *lab = label("bookworm-vita", "build", id1, id2, &lh1);
    GfxTexture *hint = label("Start: quit", "", "", "", &lh2);
    g_lgp = &gp; g_llab = lab;

    double sum_work = 0, worst_work = 0, sum_frame = 0, worst_frame = 0, sum_draw = 0;
    int worst_work_at = 0, frames = 0, win_frames = 0, stat_lines = 0, win_start = 1;
    double frame_start = cfg->now(), last_anim = frame_start;
    eng_music_menu();                          /* T30: the main menu's song (the C++ played it; the scripts only play map, battle and jingles) */
    curtain_set_closed(); curtain_open();      /* T27: the original opens the curtain onto the main menu at startup (the owner, 2026-11-22). TODO(verify) its timing */
    log_line("menu loop: start (the curtain opens onto the menu)");
    log_flush("menu loop");
    log_set_buffered(5.0);        /* the menu too: lines go to the card from the writer thread (applog.c), so no menu frame waits on the card */
    int in_battle = 0, bframes = 0, bwin = 0, bstat_lines = 0;
    double dbg_gc_t = 0;
    double bwin_start_t = 0;
    BFrame pf; memset(&pf, 0, sizeof pf);
    BWin bw; memset(&bw, 0, sizeof bw);
    BEven bev; ev_reset(&bev);
    VWord vw; memset(&vw, 0, sizeof vw);
    double pres_prev = 0, pres_prev2 = 0;
    while (!g_quit && (cfg->max_frames == 0 || frames < cfg->max_frames)) {
        double lg_top = log_spent();
        if (in_battle && pf.valid) {      /* close the previous frame: top of loop to top of loop, so the tail (stat lines, log flush) is counted */
            double now0 = cfg->now();
            bframe_close(&bw, &pf, now0, bframes);
            if (bframes == 1 || (bstat_lines < BATTLE_EARLY_WINDOWS && bw.n == 60) || now0 - bwin_start_t >= BATTLE_STAT_SECS) {
                bstat_lines++;
                {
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
                    log_line("battle ticks: %.2f per frame (cap 3), %lu dropped, cost per tick avg %.2f ms worst %.2f ms; frame clock (read after present): dt %.2f..%.2f ms, %lu of %lu frames snapped to whole 60 Hz frames, %d of %d 3-frame windows with exactly 5 updates; icase fallback %lu calls %lu map builds; gc %lu automatic, longest %.1f ms, total %.0f ms, heap %lu KB; fast path: particles %lu C / %lu Lua, anims %lu C / %lu Lua",
                             bs.frames ? (double)bs.ticks / (double)bs.frames : 0, bs.dropped, bs.ticks ? bs.tick_s * 1000 / (double)bs.ticks : 0, bs.tick_worst_s * 1000,
                             bev.dt_min * 1000, bev.dt_max * 1000, bs.snapped, bs.frames, bev.even, bev.windows,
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
                if (eng_gc_stats().slices) log_gc_pauses("battle");
                bwin = 0;
                bw_reset(&bw);
                ev_reset(&bev);
                bwin_start_t = now0;
            }
            pf.valid = 0;
            frame_start = now0;
        }
        double t_top = cfg->now(), lg_frame0 = log_spent();
        cfg->poll();
        double t_poll = cfg->now();
        GfxEvent ev;
        if (in_battle) {
            char cs[200];
            if (eng_cutscene_take(cs, sizeof cs)) {      /* T47: a film the scripts asked for (a book's end): played, then their callback */
                log_flush("cutscene");
                play_cutscene(cs);
                eng_cutscene_done();
                frame_start = cfg->now(); last_anim = frame_start;
                pres_prev = pres_prev2 = cfg->now();
                continue;
            }
            while (gfx_poll(&ev) != GFX_EV_NONE) {
                if (ev.type == GFX_EV_QUIT) g_quit = 1;
                else if (ev.type == GFX_EV_MOUSE_MOVE) { eng_tip_pointer = !ev.touch; eng_battle_mouse_move(ev.x, ev.y); }
                else if (ev.type == GFX_EV_MOUSE_DOWN) eng_battle_mouse(ev.x, ev.y, ev.touch ? 1 : ev.button, 1);
                else if (ev.type == GFX_EV_MOUSE_UP) eng_battle_mouse(ev.x, ev.y, ev.touch ? 1 : ev.button, 0);
                else if (ev.type == GFX_EV_KEY) eng_battle_key(ev.key);
            }
        }
        else while (gfx_poll(&ev) != GFX_EV_NONE) { if (ev.type == GFX_EV_QUIT) g_quit = 1; else if (eng_menu_credits_active()) { if (ev.type == GFX_EV_MOUSE_UP || (ev.type == GFX_EV_KEY && (ev.key == GFX_KEY_CROSS || ev.key == GFX_KEY_CIRCLE || ev.key == GFX_KEY_ENTER || ev.key == GFX_KEY_SPACE))) eng_menu_credits_input(); } else if (eng_menu_cp_active()) modal_event(&ev, eng_menu_cp_mouse, eng_menu_cp_key); else if (eng_hof_active()) modal_event(&ev, eng_hof_mouse, eng_hof_key); else if (eng_hut_active()) modal_event(&ev, eng_hut_mouse, eng_hut_key); else if (eng_tome_active()) modal_event(&ev, eng_tome_mouse, eng_tome_key); else if (eng_users_active()) modal_event(&ev, eng_users_mouse, eng_users_key); else if (eng_reallyquit_active()) modal_event(&ev, eng_reallyquit_mouse, eng_reallyquit_key); else if (eng_options_active()) modal_event(&ev, eng_options_mouse, eng_options_key); else if (!g_want_battle) activate(handle(&m, &ev)); }   /* no menu input while the curtain closes */
        if (g_quit) break;
        if (g_want_battle && !in_battle && curtain_state() == CURTAIN_CLOSED) {
            g_want_battle = 0;
            {   char cs[200];                           /* T47: a film owed before the adventure (a new adventure's intro, or a book's intro not seen yet) */
                if (eng_intro_cutscene(cs, sizeof cs)) { log_flush("cutscene"); play_cutscene(cs); }
            }
            loading_frame(0.0);
            double bs = cfg->now();
            log_line("battle: starting (menu textures are dropped, scene 'battle')");
            gfx_painter_scene(&gp, "battle", TEX_BUDGET);        /* TODO: base the budget on the texprobe measurement (docs/vita.md) */
            eng_set_painter(&gp.base);
            eng_cursor_overlay = 1;                             /* the D-pad cursor frame over the board (ours; the original had a mouse) */
#ifndef VITA_SLOW_PROF
#define VITA_SLOW_PROF 0
#endif
            eng_slow_tick_prof = VITA_SLOW_PROF;
            if (VITA_SLOW_PROF) eng_slow_native_ms = 1;     /* with the profiler: natives over 1 ms are logged too */      /* make vita VITA_SLOW_PROF=2 (T3 diagnostics): 2 profiles the updates of the attack, death and stage change (slows them); a slow one prints its top functions */
            loading_frame(0.1);
            {   /* T15: a debug start, "CHAPTER:ENEMY" in <data>/debug_start.txt (the device loop uploads it, then deletes it) */
                char dp[300]; snprintf(dp, sizeof dp, "%s/debug_start.txt", cfg->data);
                FILE *df = fopen(dp, "r");
                if (df) {
                    int c = 0, e = 0;
                    int b = 0, pd = 0, nr = fscanf(df, "%d:%d:%d:%d", &c, &e, &b, &pd);   /* CHAPTER:ENEMY, BOOK:CHAPTER:ENEMY, or BOOK:CHAPTER:ENEMY:1 (earlier chapters done) */
                    if (nr >= 3) { int bk = c; c = e; e = b; b = bk; } else b = 1;
                    if (nr >= 2) { eng_debug_chapter = c; eng_debug_stage = e; eng_debug_book = b; eng_debug_prior_done = nr == 4 && pd; log_line("debug start: %s says chapter %d, enemy %d (book %d%s)", dp, c, e, b, nr == 4 && pd ? ", earlier chapters done" : ""); }
                    else {
                        char l0[32] = ""; rewind(df);
                        if (fgets(l0, sizeof l0, df) && !strncmp(l0, "arena", 5)) { eng_arena = 2; log_line("debug start: %s says the Arena (CurrentBook raised to 4: every boss)", dp); }   /* T44 */
                        else log_line("debug start: %s not understood (want CHAPTER:ENEMY or arena)", dp);
                    }
                    char ln[64];   /* T51: a line "gem=Amethyst" (Amethyst Crystal Diamond Emerald Garnet Ruby Sapphire; TopazTile is never loaded: only cheat.luc names it): every tile gets that gem once the battle is up */
                    while (fgets(ln, sizeof ln, df)) if (!strncmp(ln, "gem=", 4)) { sscanf(ln + 4, "%31[A-Za-z]", g_debug_gem); log_line("debug start: every tile a %s gem", g_debug_gem); }
                                            else if (!strncmp(ln, "hearts=", 7)) { g_debug_hearts = (int)strtol(ln + 7, NULL, 10); log_line("debug start: Lex at %d hearts", g_debug_hearts); }
                    fclose(df);
                }
            }
            log_gc_mem("before battle start");   /* T35: the heap before the battle's load peak (a crash there: the dictionary's malloc failed) */
            int rc;
            if (g_engine_used) {      /* T9: back from the battle menu's Quit: a fresh engine with the profile carried over (eng_restart starts the battle) */
                char rerr[400];
                rc = eng_restart(cfg->data, loading_frame, rerr, sizeof rerr);
                if (rc != 0) log_line("battle: fresh engine FAILED: %s", rerr);
                eng_set_painter(&gp.base);
            } else rc = eng_battle_start();
            loading_frame(0.6);
            log_line("battle: start %s in %.2f s, %d missing native(s)", rc == 0 ? "ok" : "FAILED", cfg->now() - bs, eng_missing_count());
            log_gc_mem("after battle start");
            if (rc != 0) { g_quit = 1; break; }
            if (g_debug_hearts > 0) {   /* the debug start's hearts: Lex's health and maximum */
                char code[120], o[200];
                snprintf(code, sizeof code, "gBattleEngine.mPlayerPtr:SetHealth(%d, %d)", g_debug_hearts, g_debug_hearts);
                log_line("debug start: Lex at %d hearts%s%s", g_debug_hearts, eng_eval(code, o, sizeof o) == 0 ? "" : ": ", o);
                g_debug_hearts = 0;
            }
            if (g_debug_gem[0]) {   /* T51: the debug start's gem on all 16 tiles (as attack_test does: Tile:AddAttribute(<Gem>Tile)) */
                char code[200], o[200]; int fails = 0;   /* one statement per tile: loadstring compiles a subset of Lua (a loop with locals did not compile) */
                for (int t = 0; t < 16; t++) {
                    snprintf(code, sizeof code, "gTileTable[gBoard:GridGetTile(%d, %d)]:AddAttribute(%sTile)", t % 4, t / 4, g_debug_gem);
                    if (eng_eval(code, o, sizeof o) != 0) { if (!fails++) log_line("debug start: gem on tile %d FAILED: %s", t, o); }
                }
                log_line("debug start: %s gems on the board (%d of 16 failed)", g_debug_gem, fails);
                g_debug_gem[0] = 0;
            }
            {   double ps = cfg->now();
                eng_battle_preload(&gp.base);
                log_line("battle: preload took %.2f s", cfg->now() - ps);
                log_gc_mem("after preload");
                log_tex("after preload", &gp);
                vm_stats_reset();
            }
            loading_frame(1.0);
            curtain_open();             /* opens onto the fight (the battle draws and moves it from here) */
            in_battle = 1; g_in_battle = 1;
            log_flush("battle start");
            log_set_buffered(5.0);
            bw_reset(&bw);
            frame_start = cfg->now(); last_anim = frame_start; bwin_start_t = frame_start;
            pres_prev = pres_prev2 = frame_start;
            ev_reset(&bev); memset(&vw, 0, sizeof vw);
            continue;
        }
        if (in_battle) {
            double a = cfg->now();
            double lg_a = log_spent();
            PgStats sf0 = gfx_painter_stats(&gp);
            unsigned long ld_n0; double ld_ms0; eng_load_stats(&ld_n0, &ld_ms0);
            /* the frame clock: the time between the last two returns from present (vblank-locked), not "now" at the start of the update, which moves with
             * whatever ran since the vblank (a 2 ms gc slice, input handling, a log hand-off) and pushed frames off the 60 Hz grid (docs/ticks.md) */
            double fdt = pres_prev - pres_prev2;
            int ran = eng_battle_update(fdt);
            ev_add(&bev, fdt, ran);
            if (eng_battle_quit_wanted()) {         /* T9: Quit To Main Menu was confirmed and the curtain is closed: the main menu, the curtain opens on it */
                log_line("battle: quit to the main menu after %d battle frames", bframes);
                log_flush("quit to menu");
                in_battle = 0; g_in_battle = 0; g_engine_used = 1; pf.valid = 0; g_menu_visit++;
                mm_read_profile(&m); log_line("menu: unlocks read again (tome %d, mini-games %d, arena %d, clips %d)", m.unlocked[MM_TOME], m.unlocked[MM_MINIGAMES], m.unlocked[MM_ARENA], m.unlocked[MM_CLIPS]);   /* a book finished in this session opens its item now */   /* the menu again: its announcements are checked again */
                gfx_painter_scene(&gp, "mainmenu", TEX_BUDGET);     /* the battle's textures go; the menu's upload again */
                eng_cursor_overlay = 0;
                m.focus = -1;                                   /* touch only (the owner) */
                if (eng_minigame_back_to_hut()) { eng_battle_quit_reset(); if (eng_hof_after_game() != 0) log_line("hof: could not open"); }   /* T43/T46: after an unlocked mini-game: the Hall of Fame's Mini-Games page */
                curtain_open();
                log_set_buffered(5.0);
                frame_start = cfg->now(); last_anim = frame_start;
                continue;
            }
            if (eng_battle_restart_wanted()) {      /* Lex lost: the chapter restarts behind the closed curtain (the owner, 2026-11-20) */
                double rs = cfg->now();
                log_line("battle: a fresh engine for the next battle (Lex lost: the same chapter; a map Continue: the chosen chapter)");
                log_flush("restart");
                gfx_painter_scene(&gp, "restart", TEX_BUDGET);     /* drops every battle texture: a new VM reuses created-image keys */
                char rerr[400];
                if (eng_restart(cfg->data, loading_frame, rerr, sizeof rerr) != 0) { log_line("restart FAILED: %s", rerr); g_quit = 1; break; }
                gfx_painter_scene(&gp, "battle", TEX_BUDGET);
                eng_set_painter(&gp.base);
                eng_cursor_overlay = 1;
                eng_slow_tick_prof = VITA_SLOW_PROF;
                eng_battle_preload(&gp.base);
                loading_frame(1.0);
                curtain_open();
                log_line("battle: chapter restarted in %.2f s, %d missing native(s)", cfg->now() - rs, eng_missing_count());
                log_gc_mem("after restart");
                log_set_buffered(5.0);
                pres_prev = pres_prev2 = cfg->now();
                continue;
            }
            double b = cfg->now();
            double lg_b = log_spent();
            vw_frame(&vw, b - a - (lg_b - lg_a), ran, bframes + 1);
            gfx_painter_frame(&gp);
            gfx_clear(0, 0, 0);
            eng_battle_draw(&gp.base);
            double c = cfg->now();
            gfx_set_stretch(eng_options_widescreen() ? GFX_WIDESCREEN_PCT : 0);   /* Options can change it in a battle too */
            gfx_end_canvas();
            if (!gfx_stretched()) {           /* the bars are too thin for them when stretched (the battle: seen on the Vita 2026-12-06) */
                gfx_draw_screen(lab, 4, 4);
                gfx_draw_screen(hint, 4, 544 - 20);
            }
            gfx_present();
            double end = cfg->now();
            pres_prev2 = pres_prev; pres_prev = end;
            double g0 = cfg->now();
            eng_gc_step();               /* safe point: between frames, nothing from C in flight */
            if (g_debug && end - dbg_gc_t >= 10.0) {      /* debug mode (Select): a full collection every 10 s and what is alive after it (docs/leaks.md); the pause counts as this frame's gc */
                dbg_gc_t = end;
                log_heap_report("debug gc", bframes);
            }
            double gc_t = cfg->now() - g0;
            if (end - a > 0.040) {       /* T3: a slow battle frame, with what loaded in it (image decodes, pam loads, texture uploads) */
                PgStats sf1 = gfx_painter_stats(&gp);
                unsigned long ld_n1; double ld_ms1; eng_load_stats(&ld_n1, &ld_ms1);
                log_line("slow battle frame %d: %.1f ms = update %.1f + draw %.1f + present %.1f; loads in it: %lu (%.1f ms), texture uploads %lu (%.1f ms); state %s",
                         bframes + 1, (end - a) * 1000, (b - a) * 1000, (c - b) * 1000, (end - c) * 1000, ld_n1 - ld_n0, ld_ms1 - ld_ms0,
                         sf1.uploads - sf0.uploads, sf1.upload_ms - sf0.upload_ms, eng_battle_state_name());
            }
            log_tick();                  /* flushes the buffered log when 5 s are due; counted in this frame's tail */
            pf.valid = 1; pf.ft = frame_start; pf.a = a; pf.b = b; pf.c = c; pf.end = end; pf.lg0 = lg_top; pf.lgup = lg_b - lg_a; pf.gc = gc_t;
            bframes++; bwin++;
            continue;
        }

        double a = cfg->now();
        PgStats ps0 = gfx_painter_stats(&gp);
        mm_update(&m, a - last_anim);
        last_anim = a;
        double t_upd = cfg->now();
        gfx_painter_frame(&gp);
        gfx_clear(0, 0, 0);
        if (eng_menu_credits_active()) { eng_menu_credits_tick(1.0 / 60); eng_menu_credits_draw(&gp.base); }   /* the Options' Credits */
        else if (eng_tome_active()) {                     /* T45: the Tome over the whole screen (also the Arena's scoreboard and Clips and Giggles) */
            char cs[200];
            if (eng_cutscene_take(cs, sizeof cs)) { log_flush("cutscene"); play_cutscene(cs); eng_cutscene_done(); continue; }   /* Clips and Giggles: a film */
            eng_tome_update(); eng_tome_draw(&gp.base);
        }
        else if (eng_hof_active()) eng_hof_draw(&gp.base);   /* T46 */
        else if (eng_hut_active()) { eng_hut_update(1.0 / 60); eng_hut_draw(&gp.base); }   /* T43: the mini-games menu */
        else mm_paint(&m, &gp.base);
        if ((eng_hut_picked() || eng_hof_picked()) && !g_want_battle) { g_want_battle = 1; curtain_close(); }   /* T43: a game from the hut: the battle path starts it (unlocked mode) */
        {   /* the menu's announcements (Lex: what a finished book unlocked): once per visit, when the curtain is open */
            static int announced_visit = -1;
            if (!in_battle && curtain_state() == CURTAIN_OPEN && announced_visit != g_menu_visit) { announced_visit = g_menu_visit; if (eng_menu_announce()) log_line("main menu: Lex announces what opened"); }
            if (eng_menu_cp_active()) { eng_menu_cp_tick(1.0 / 60); eng_menu_cp_draw(&gp.base); }
        }
        eng_options_draw(&gp.base);      /* T36 */
        eng_reallyquit_draw(&gp.base);   /* T37 */
        eng_users_tick(); eng_users_draw(&gp.base);   /* T38 */
        if (eng_users_take_switched()) {  /* another user: their name and unlocks on the menu; the next game starts a fresh engine with their profile */
            snprintf(m.name, sizeof m.name, "%s", eng_users_current_name());
            mm_read_profile(&m);
            g_engine_used = 1;
            log_line("user: %s", m.name);
        }
        if (eng_reallyquit_take_quit() && g_quit_at <= 0) {   /* "Don't leave me!" (the owner: on Quit in "Really Quit?"), then quit when it ends */
            log_line("quit: Don't leave me!");
            if (eng_play_sound("SOUND_MM_DONTLEAVE")) g_quit_at = cfg->now() + 3.0; else g_quit = 1;
        }
        if (g_debug) mm_debug_paint(&m, &gp.base, g_have_touch, g_tx, g_ty);
        curtain_tick(1.0 / 60);          /* one 60 Hz frame (the menu is vblank-locked) */
        eng_audio_tick(1.0 / 60);
        if (g_quit_at > 0 && (!eng_sound_playing("SOUND_MM_DONTLEAVE") || cfg->now() > g_quit_at)) g_quit = 1;
        curtain_draw(&gp.base);
        double b = cfg->now();
        {   /* the Options "Widescreen" box (the owner, 2026-12-01); logged on each change: the device scripts map their taps by it */
            static int last_wide = -1;
            int w = eng_options_widescreen();
            gfx_set_stretch(w ? GFX_WIDESCREEN_PCT : 0);
            if (w != last_wide) { log_line("display: widescreen (stretched) %s %d%%", w ? "on" : "off", w ? GFX_WIDESCREEN_PCT : 0); last_wide = w; }
        }
        gfx_end_canvas();                                     /* bilinear canvas -> screen, letterboxed or stretched */
        if (!gfx_stretched()) {                               /* the bars are too thin for them when stretched */
            gfx_draw_screen(lab, 4, 4);                       /* build ID in the left bar */
            gfx_draw_screen(hint, 4, 544 - 20);
        }
        double work_end = cfg->now();
        gfx_present();                  /* waits for vblank, so frame time is capped at 16.7 ms */
        double end = cfg->now();

        frames++; win_frames++;
        /* "work" = input + painting + submitting; "frame" = loop to loop including the vblank wait */
        double work = work_end - frame_start, frame = end - frame_start;
        if (work > SLOW_MENU_FRAME) {      /* which part: the f44779c log had one 291 ms menu frame (frame 1509) and nothing to say why (docs/ticks.md) */
            PgStats ps1 = gfx_painter_stats(&gp);
            log_line("slow menu frame %d: work %.1f ms = since last frame %.1f (stat lines, log) + pad/touch poll %.1f + events %.1f + Lex update %.1f + paint %.1f (texture uploads %lu, %.1f ms) + compose %.1f; log calls in it %.1f ms; present %.1f ms",
                     frames, work * 1000, (t_top - frame_start) * 1000, (t_poll - t_top) * 1000, (a - t_poll) * 1000, (t_upd - a) * 1000, (b - t_upd) * 1000,
                     ps1.uploads - ps0.uploads, ps1.upload_ms - ps0.upload_ms, (work_end - b) * 1000, (log_spent() - lg_frame0) * 1000, (end - work_end) * 1000);
        }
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
        log_tick();
    }
    log_line("loop: end after %d menu frames and %d battle frames", frames, bframes);
    log_set_buffered(0);          /* flushes the rest */
    (void)bwin_start_t;
    log_gc_mem("at exit (no collection yet: live + garbage since the last one)");
    log_gc_pauses("at exit");
    if (in_battle) log_heap_report("at exit, after a full collection", bframes);
    log_tex("at exit", &gp);
    gfx_painter_free(&gp);
    curtain_free();
    gfx_texture_destroy(lab);
    gfx_texture_destroy(hint);
    mm_free(&m);
    gfx_shutdown();
    eng_shutdown();
    return 0;
}
