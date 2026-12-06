/* battle.c - headless battle driver: boot, Adventure click (eng_battle_start), N seconds of game time, a PNG of the frame.
 *   build/battle [--secs N] [--png build/battle.png] [--cursor] [DATA]
 * Used for the milestone screenshots and as the log of which natives the battle still lacks. */
#include "engine.h"
#include "fastpath.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include "curtain.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static const char *g_data; static CanvasPainter *g_cp;
static Canvas *g_cv; static const char *g_restart_png;
static void restart_progress(double p) {
    printf("restart: loading %.0f%%\n", p * 100); curtain_loading(1, p);
    if (g_restart_png && p > 0.4 && p < 0.5) { canvas_clear(g_cv, (Rgba){0, 0, 0, 255}); curtain_draw(&g_cp->base); canvas_write_png(g_cv, g_restart_png); printf("restart: loading screen in %s\n", g_restart_png); }
}
/* Lex lost: the chapter restarts behind the closed curtain (as the Vita app does), then the curtain opens */
static void maybe_restart(void) {
    char swf[160];
    if (eng_cutscene_take(swf, sizeof swf)) { printf("cutscene: %s (the PC driver does not play it: over at once)\n", swf); eng_cutscene_done(); }
    if (eng_battle_quit_wanted() && eng_minigame_back_to_hut()) {   /* T43: an unlocked mini-game ended: the hut again (the Vita app shows the menu, then the hut) */
        curtain_open(); printf("hof: back from the mini-game: %s\n", eng_hof_after_game() == 0 ? "open" : "FAILED"); eng_battle_quit_reset(); return;   /* T46 */
    }
    if (eng_battle_quit_wanted()) printf("quit: back to the main menu (T9); Adventure again: a fresh engine\n");   /* the Vita app shows the main menu here */
    else if (!eng_battle_restart_wanted()) return;
    char err[400];
    if (eng_restart(g_data, restart_progress, err, sizeof err) != 0) { printf("restart: FAILED: %s\n", err); exit(1); }
    eng_set_painter(&g_cp->base);
    eng_battle_preload(&g_cp->base);
    restart_progress(1);
    curtain_open();
    printf("restart: the chapter restarted, the curtain opens\n");
}
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }

int main(int argc, char **argv) {
    const char *data = "input/main.pak", *png = "build/battle.png";
    double secs = 2; int prof = 0, dialogs = 0;
    const char *evals[16]; int nev = 0, dump = 0; const char *dump_path = NULL, *script = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--secs") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--prof")) prof = 1;
        else if (!strcmp(argv[i], "--slow-tick") && i + 1 < argc) eng_slow_tick_ms = atof(argv[++i]);
        else if (!strcmp(argv[i], "--slow-prof")) eng_slow_tick_prof = 1;
        else if (!strcmp(argv[i], "--restart-png") && i + 1 < argc) g_restart_png = argv[++i];     /* the loading screen during a chapter restart */
        else if (!strcmp(argv[i], "--mat-trace")) eng_materialize_trace = 1;     /* log every created image that stops recording */
        else if (!strcmp(argv[i], "--slow-native") && i + 1 < argc) { eng_slow_native_ms = atof(argv[++i]); eng_materialize_log_ms = eng_slow_native_ms; }   /* log natives slower than MS (default 20) */
        else if (!strcmp(argv[i], "--cursor")) eng_cursor_overlay = 1;      /* the Vita's D-pad cursor frame */
        else if (!strcmp(argv[i], "--board") && i + 1 < argc) eng_battle_fix_board(argv[++i]);
        else if (!strcmp(argv[i], "--start") && i + 1 < argc) sscanf(argv[++i], "%d:%d", &eng_debug_chapter, &eng_debug_stage);   /* T15: CHAPTER:ENEMY, e.g. 1:6 = the boss */
        else if (!strcmp(argv[i], "--book") && i + 1 < argc) eng_debug_book = atoi(argv[++i]);   /* with --start: the book (1-3) */
        else if (!strcmp(argv[i], "--prior-done")) eng_debug_prior_done = 1;
        else if (!strcmp(argv[i], "--arena")) eng_arena = 2;                            /* T44: the Arena (timed mode), debug: CurrentBook 4 */               /* with --start: the book's earlier chapters done */
        else if (!strcmp(argv[i], "--dialogs")) dialogs = 1;                                /* T26: show the conversation panels (default: they skip themselves) */
        else if (!strcmp(argv[i], "--profile") && i + 1 < argc) eng_profile_file = argv[++i];     /* T8: read at boot, written on profile.Save and at exit */
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else if (!strcmp(argv[i], "--dump-data") && i + 1 < argc) { dump = 1; dump_path = argv[++i]; }
        else if (!strcmp(argv[i], "--eval") && i + 1 < argc && nev < 16) evals[nev++] = argv[++i];
        else if (!strcmp(argv[i], "--png") && i + 1 < argc) png = argv[++i];
        else data = argv[i];
    }
    char err[400];
    vm_gc_clock = now_s;
    eng_cp_autoskip = !dialogs;
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    int failed = eng_boot();
    printf("boot: %d failed step(s), %d missing native(s)\n", failed, eng_missing_count());
    if (dump) {      /* data only: the battle is started (creatures read the player) but nothing is drawn */
        if (eng_battle_start() != 0) { fprintf(stderr, "battle start failed\n"); return 1; }
        int dr = eng_dump_data(dump_path);
        printf("dump: %s (%s), %d missing native(s)\n", dump_path, dr == 0 ? "ok" : "FAILED", eng_missing_count());
        eng_shutdown();
        return dr ? 1 : 0;
    }
    int rc = eng_battle_start();
    printf("battle start: %s, %d missing native(s)\n", rc == 0 ? "ok" : "FAILED", eng_missing_count());
    Canvas c;
    canvas_init(&c, 800, 600);
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    eng_set_painter(&cp.base);
    eng_battle_preload(&cp.base);
    g_data = data; g_cp = &cp; g_cv = &c;
    if (curtain_load() != 0) printf("curtain: images missing\n");
    if (prof) { vm_prof_reset(); vm_stats_reset(); vm_prof_on = 1; }
    double prof_t0 = now_s();
    for (double t = 0; t < secs; t += 0.02) eng_battle_update(0.02);
    if (prof) {
        vm_prof_on = 0;
        double wall = now_s() - prof_t0;
        EngBattleStats bs = eng_battle_stats(1);
        VMStats st = vm_stats();
        printf("profile: %.2f s of game time in %.3f s wall: %lu ticks, %.3f ms per tick (worst %.3f), natives %lu calls %.1f%% of the time, icase: %lu calls %lu nodes scanned %lu map builds %lu found\n",
               secs, wall, bs.ticks, bs.ticks ? bs.tick_s * 1000 / (double)bs.ticks : 0, bs.tick_worst_s * 1000, st.native_calls, wall > 0 ? 100 * st.native_s / wall : 0,
               st.icase_calls, st.icase_scan_nodes, st.icase_map_builds, st.icase_found);
        VMGCStats gs = vm_gc_stats();
        printf("gc: %lu collections (%lu automatic), longest %.2f ms, total %.1f ms, heap %lu KB, next at %lu KB\n", gs.collections, gs.automatic, gs.longest * 1000, gs.seconds * 1000, (unsigned long)(vm_gc_bytes() / 1024), (unsigned long)(gs.threshold / 1024));
        VMProfRow rows[10];
        int n = vm_prof_top(rows, 10);
        for (int i = 0; i < n; i++) printf("  #%d %-48.48s:%-5d self %.3f ms/tick  %llu insn/tick  %.1f calls/tick\n", i + 1, rows[i].src, rows[i].line,
               bs.ticks ? rows[i].self_s * 1000 / (double)bs.ticks : 0, bs.ticks ? rows[i].insn / bs.ticks : 0, bs.ticks ? (double)rows[i].calls / (double)bs.ticks : 0);
    }
    if (script) {      /* input as a list of commands: click X Y [BUTTON] | key NAME | wait SECS | word | eval LUA (no ';')  (separated by ;) */
        static char buf[20000]; if (strlen(script) >= sizeof buf) { fprintf(stderr, "script too long (%lu chars, max %lu)\n", (unsigned long)strlen(script), (unsigned long)sizeof buf - 1); return 1; } snprintf(buf, sizeof buf, "%s", script);
        char *next;
        for (char *cmd = buf; cmd && *cmd; cmd = next) {     /* not strtok: the engine uses it */
            next = strchr(cmd, ';');
            if (next) *next++ = 0;
            int x, y, b = 1, ca; double w; char nm[32];
            if (sscanf(cmd, " click %d %d %d", &x, &y, &b) >= 2) { eng_battle_mouse_move(x, y); eng_battle_mouse(x, y, b, 1); eng_battle_mouse(x, y, b, 0); }
            else if (sscanf(cmd, " move %d %d", &x, &y) == 2) eng_battle_mouse_move(x, y);
            else if (sscanf(cmd, " repeat %d", &x) == 1) {     /* repeat N CODE: run a Lua chunk N times (profiling object creation; the subset has no loops) */
                const char *code = strchr(strstr(cmd, "repeat") + 7, ' ');
                char o[400]; double t0 = now_s();
                for (int i = 0; code && i < x; i++) eng_eval(code + 1, o, sizeof o);
                printf("repeat: %d x %s: %.2f us each (%s)\n", x, code ? code + 1 : "?", x > 0 ? (now_s() - t0) * 1e6 / x : 0.0, o);
            }
            else if (sscanf(cmd, " play %lf", &w) == 1) {     /* update and draw at 60 Hz for SECS; prints frames whose draw or update took > 4x the median-ish */
                for (double t = 0; t < w; t += 1.0 / 60) {
                    double t0 = now_s(); eng_battle_update(1.0 / 60); double t1 = now_s();
                    canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_battle_draw(&cp.base); double t2 = now_s();
                    if ((t2 - t1) > 0.0095 || (t1 - t0) > 0.002) printf("play: slow frame at %.2f s: update %.1f ms, draw %.1f ms, state %s\n", t, (t1 - t0) * 1000, (t2 - t1) * 1000, eng_battle_state_name());
                }
            }
            else if (sscanf(cmd, " wait %lf", &w) == 1) for (double t = 0; t < w; t += 0.02) { eng_battle_update(0.02); maybe_restart(); }
            else if (sscanf(cmd, " key %31s", nm) == 1) {
                static const struct { const char *n; int k; } keys[] = {{"enter", GFX_KEY_ENTER}, {"4", GFX_KEY_4}, {"backspace", GFX_KEY_BACKSPACE}, {"square", GFX_KEY_SQUARE},
                    {"circle", GFX_KEY_CIRCLE}, {"triangle", GFX_KEY_TRIANGLE}, {"cross", GFX_KEY_CROSS}, {"left", GFX_KEY_LEFT}, {"right", GFX_KEY_RIGHT}, {"up", GFX_KEY_UP}, {"down", GFX_KEY_DOWN}, {"l", GFX_KEY_L}, {"space", GFX_KEY_SPACE}};
                for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) if (!strcmp(nm, keys[i].n)) eng_battle_key(keys[i].k);
            } else if (!strncmp(cmd + strspn(cmd, " "), "eval ", 5)) { const char *code = cmd + strspn(cmd, " ") + 5; char o[400]; eng_eval(code, o, sizeof o); printf("eval: %s => %s\n", code, o);
            } else if (sscanf(cmd, " setcolor %d %d %d %d", &x, &y, &b, &ca) == 4) { unsigned char o[4]; eng_test_set_color_table(x, y, b, ca, o); printf("setcolor: %d %d %d %d\n", o[0], o[1], o[2], o[3]);
            } else if (!strncmp(cmd + strspn(cmd, " "), "fx", 2)) { int f, st, nf; if (eng_attack_fx_state(&f, &st, &nf)) printf("fx: frame %d of %d stopped %d\n", f, nf, st); else printf("fx: none\n");
            } else if (sscanf(cmd, " dict %31s", nm) == 1) printf("dict: %s => %d\n", nm, eng_dict_check(nm));
            else if (!strcmp(cmd + strspn(cmd, " "), "tome")) printf("tome: open %s\n", eng_tome_open() == 0 ? "ok" : "FAILED");   /* T45: the Tome over the engine */
            else if (!strcmp(cmd + strspn(cmd, " "), "clips")) printf("clips: open %s\n", eng_mp_open() == 0 ? "ok" : "FAILED");   /* Clips and Giggles */
            else if (!strcmp(cmd + strspn(cmd, " "), "hut")) printf("hut: open %s\n", eng_hut_open() == 0 ? "ok" : "FAILED");   /* T43: the mini-games menu */
            else if (sscanf(cmd, " hutpng %31s", nm) == 1) { eng_hut_update(0.5); canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_hut_draw(&cp.base); canvas_write_png(&c, nm); printf("hutpng: %s\n", nm); }
            else if (sscanf(cmd, " hutkey %31s", nm) == 1 || sscanf(cmd, " hutclick %d %d", &x, &y) == 2) {
                if (!strncmp(cmd + strspn(cmd, " "), "hutkey", 6)) eng_hut_key(!strcmp(nm, "right") ? GFX_KEY_RIGHT : !strcmp(nm, "down") ? GFX_KEY_DOWN : !strcmp(nm, "cross") ? GFX_KEY_CROSS : !strcmp(nm, "circle") ? GFX_KEY_CIRCLE : GFX_KEY_OTHER);
                else { eng_hut_mouse(x, y, 1); eng_hut_mouse(x, y, 0); }
                if (eng_hut_picked()) {      /* the host's part: the curtain, then a fresh engine runs the game */
                    if (eng_restart(g_data, NULL, err, sizeof err) != 0) { printf("hut: the game's start FAILED: %s\n", err); exit(1); }
                    eng_set_painter(&cp.base); eng_battle_preload(&cp.base); curtain_open();
                    printf("hut: the mini-game started\n");
                } else printf("hut: open %d\n", eng_hut_active());
            }
            else if (!strcmp(cmd + strspn(cmd, " "), "hof")) printf("hof: open %s\n", eng_hof_open() == 0 ? "ok" : "FAILED");   /* T46: the Hall of Fame */
            else if (sscanf(cmd, " hofpng %31s", nm) == 1) { canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_hof_draw(&cp.base); canvas_write_png(&c, nm); printf("hofpng: %s\n", nm); }
            else if (sscanf(cmd, " hofkey %31s", nm) == 1 || sscanf(cmd, " hofclick %d %d", &x, &y) == 2) {
                if (!strncmp(cmd + strspn(cmd, " "), "hofkey", 6)) eng_hof_key(!strcmp(nm, "right") ? GFX_KEY_RIGHT : !strcmp(nm, "left") ? GFX_KEY_LEFT : !strcmp(nm, "down") ? GFX_KEY_DOWN : !strcmp(nm, "up") ? GFX_KEY_UP : !strcmp(nm, "cross") ? GFX_KEY_CROSS : !strcmp(nm, "circle") ? GFX_KEY_CIRCLE : !strcmp(nm, "r") ? GFX_KEY_R : !strcmp(nm, "l") ? GFX_KEY_L : GFX_KEY_OTHER);
                else { eng_hof_mouse(x, y, 1); eng_hof_mouse(x, y, 0); }
                if (eng_hof_picked()) {      /* Play Again: as the hut's pick */
                    if (eng_restart(g_data, NULL, err, sizeof err) != 0) { printf("hof: the game's start FAILED: %s\n", err); exit(1); }
                    eng_set_painter(&cp.base); eng_battle_preload(&cp.base); curtain_open();
                    printf("hof: Play Again: the mini-game started\n");
                } else printf("hof: open %d\n", eng_hof_active());
            }
            else if (sscanf(cmd, " tomepng %31s", nm) == 1) { for (int k = 0; k < 30; k++) eng_tome_update(); canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_tome_draw(&cp.base); canvas_write_png(&c, nm); printf("tomepng: %s\n", nm); }
            else if (sscanf(cmd, " tomekey %31s", nm) == 1) { eng_tome_key(!strcmp(nm, "down") ? GFX_KEY_DOWN : !strcmp(nm, "up") ? GFX_KEY_UP : !strcmp(nm, "right") ? GFX_KEY_RIGHT : !strcmp(nm, "circle") ? GFX_KEY_CIRCLE : !strcmp(nm, "cross") ? GFX_KEY_CROSS : GFX_KEY_OTHER); printf("tomekey: %s (open %d)\n", nm, eng_tome_active()); }
            else if (sscanf(cmd, " tomeclick %d %d", &x, &y) == 2) { eng_tome_mouse(x, y, 1); eng_tome_mouse(x, y, 0); printf("tomeclick: %d %d\n", x, y); }
            else if (sscanf(cmd, " png %31s", nm) == 1) { canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_battle_draw(&cp.base); canvas_write_png(&c, nm); printf("png: %s (state %s)\n", nm, eng_battle_state_name()); }
            else if (strstr(cmd, "frame")) { canvas_clear(&c, (Rgba){0, 0, 0, 255}); eng_battle_draw(&cp.base); int bh = 0, nd = eng_battle_word_drawn(&bh); printf("frame: word row tiles drawn %d%s\n", nd, nd && bh ? " behind the creatures" : ""); }
            else if (strstr(cmd, "focus")) printf("focus: %s cell %d\n", eng_battle_focus_name(), eng_battle_cursor());
            else if (strstr(cmd, "profon")) { vm_prof_reset(); vm_stats_reset(); vm_prof_on = 1; eng_battle_stats(1); }
            else if (strstr(cmd, "profoff")) {      /* the Lua functions that took the most time since profon, and the worst update */
                vm_prof_on = 0;
                EngBattleStats bs = eng_battle_stats(1);
                printf("prof: %lu ticks, worst tick %.2f ms\n", bs.ticks, bs.tick_worst_s * 1000);
                VMProfRow rows[12]; int nr = vm_prof_top(rows, 12);
                for (int i = 0; i < nr; i++) printf("prof: #%d %-48.48s:%-5d self %.2f ms total, %llu insn, %lu calls\n", i + 1, rows[i].src, rows[i].line, rows[i].self_s * 1000, rows[i].insn, (unsigned long)rows[i].calls);
            }
            else if (!strcmp(cmd + strspn(cmd, " "), "fast")) { FastStats f = fast_stats(1); printf("fast: particles %lu C / %lu Lua (offscreen %lu, fields %lu, anim %lu, color %lu, math %lu, other %lu), anims %lu C / %lu Lua\n",
                f.part_fast, f.part_slow, f.part_why[PW_OFFSCREEN], f.part_why[PW_FIELDS], f.part_why[PW_ANIM], f.part_why[PW_COLOR], f.part_why[PW_MATH], f.part_why[PW_OTHER], f.anim_fast, f.anim_slow); }
            else if (strstr(cmd, "cursor")) printf("cursor: %d\n", eng_battle_cursor());
            else if (!strncmp(cmd, "spell ", 6) || strstr(cmd, " spell ")) { const char *w = strstr(cmd, "spell ") + 6; char wb[40]; sscanf(w, "%39s", wb); printf("spell: %s (%d tiles)\n", wb, eng_battle_spell(wb)); }
            else if (strstr(cmd, "spellanswer")) { char wb[40] = ""; eng_battle_puzzle_word(wb, sizeof wb); printf("spell: %s (%d tiles)\n", wb, wb[0] ? eng_battle_spell(wb) : 0); }
            else if (strstr(cmd, "arenastep")) printf("arenastep: %s\n", eng_test_arena_step());
            else if (strstr(cmd, "nextarena")) { eng_arena = 2; printf("nextarena: the next start is the Arena\n"); }   /* T44: a quit, then the colosseum again */
            else if (strstr(cmd, "autoword")) { char aw[16]; int n = eng_battle_autoword(aw, sizeof aw); printf("autoword: %s (%d tiles)\n", n ? aw : "-", n); }
            else if (strstr(cmd, "live")) { EngLive el = eng_live_counts(); printf("live: tables %lu closures %lu strings %lu pam %lu linked %lu registry %lu\n", el.tables, el.closures, el.strings, el.pam_live, el.linked, el.registry); }
            else if (strstr(cmd, "board")) { char bd[17]; eng_battle_board(bd); printf("board: %s\n", bd); }
            else if (strstr(cmd, "word")) { char wb[64]; int v, l, n = eng_battle_word(wb, sizeof wb, &v, &l); printf("word: tiles=%d text=%s valid=%d attack_lit=%d\n", n, wb, v, l); }
        }
    }
    for (int i = 0; i < nev; i++) { char o[400]; eng_eval(evals[i], o, sizeof o); printf("eval %s => %s\n", evals[i], o); }
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    eng_battle_draw(&cp.base);
    canvas_write_png(&c, png);
    printf("wrote %s after %.1f s of game time, %d missing native(s)\n", png, secs, eng_missing_count());
    canvas_free(&c);
    curtain_free();
    eng_shutdown();
    return rc ? 1 : 0;
}
