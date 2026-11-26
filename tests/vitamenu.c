/* vitamenu.c - the Vita's menu mode on PC: the same gfx_sw backend and menuapp loop, with scripted touch and pad.
 *   build/vitamenu [DATA]     default input/main.pak (the menu part is skipped without it; build/overlay is used)
 * Part 1 (no data needed): letterbox rectangle and touch -> game coordinate mapping, touch event sequences.
 * Part 2: boots the engine, runs 320 frames with a scripted finger and D-pad, checks the log, writes
 *         build/vita-menu.png (the 960x544 frame while the finger is on the boot) and build/vitamenu.log.
 * This runs on PC only; nothing here says anything about the device. */
#include "applog.h"
#include "canvas.h"
#include "engine.h"
#include <sys/stat.h>
#include "fs.h"
#include "gfx.h"
#include "gfx_sw.h"
#include "menuapp.h"
#include "painter.h"
#include "swfb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SW 960
#define SH 544
static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL vitamenu: %s\n", what); } }

static uint32_t g_px[SW * SH];

/* panel coordinates (1920x1088 front panel) of a game pixel, the inverse of the mapping under test */
static void panel_of(int gx, int gy, int *px, int *py) {
    int cx, cy, cw, ch;
    gfxsw_canvas_rect(&cx, &cy, &cw, &ch);
    *px = (cx + gx * cw / 800) * 2 + 1;
    *py = (cy + gy * ch / 600) * 2 + 1;
}

static int drain(GfxEvent *out, int max) {
    int n = 0; GfxEvent e;
    while (gfx_poll(&e) != GFX_EV_NONE) if (n < max) out[n++] = e;
    return n;
}

static void part1(void) {
    gfxsw_set_output(g_px, SW, SH, SW);
    gfxsw_set_touch_range(0, 0, 1919, 1087);
    check(gfx_init("t", 800, 600, SW, SH) == 0, "gfx_init");
    int cx, cy, cw, ch, gx, gy;
    gfxsw_canvas_rect(&cx, &cy, &cw, &ch);
    check(cx == 117 && cy == 0 && cw == 725 && ch == 544, "800x600 on 960x544 is 725x544 at x 117");
    check(gfxsw_to_game(cx, 0, &gx, &gy) && gx == 0 && gy == 0, "canvas top-left is game 0,0");
    check(gfxsw_to_game(cx + cw - 1, ch - 1, &gx, &gy) && gx >= 798 && gx <= 799 && gy >= 598 && gy <= 599, "canvas bottom-right is game ~799,599");
    check(!gfxsw_to_game(116, 100, &gx, &gy) && gx == -1 && gy == -1, "the left bar is outside");
    check(!gfxsw_to_game(842, 100, &gx, &gy), "the right bar is outside");
    check(gfxsw_to_game(480, 272, &gx, &gy) && gx >= 399 && gx <= 401 && gy >= 299 && gy <= 300, "screen centre is game centre");

    GfxEvent ev[16];
    int px, py;
    panel_of(230, 300, &px, &py);
    gfxsw_touch(1, px, py);
    int n = drain(ev, 16);
    check(n == 2 && ev[0].type == GFX_EV_MOUSE_MOVE && ev[1].type == GFX_EV_MOUSE_DOWN, "finger down = move + down");
    check(abs(ev[0].x - 230) <= 2 && abs(ev[0].y - 300) <= 2, "finger down at the library maps to game 230,300 (+-2)");
    gfxsw_touch(1, px + 40, py);
    n = drain(ev, 16);
    check(n == 1 && ev[0].type == GFX_EV_MOUSE_MOVE && ev[0].x > 230, "finger moves = one move");
    gfxsw_touch(0, 0, 0);
    n = drain(ev, 16);
    check(n == 2 && ev[0].type == GFX_EV_MOUSE_UP && ev[0].x > 230 && ev[1].type == GFX_EV_MOUSE_MOVE && ev[1].x == GFX_TOUCH_NONE, "lift = up at the last position, then move off");
    gfxsw_touch(0, 0, 0);
    check(drain(ev, 16) == 0, "no finger, no events");
    gfxsw_touch(1, 100, 500);   /* panel x 100 = screen x 50, in the left bar */
    n = drain(ev, 16);
    check(n == 2 && ev[0].x < 0 && ev[0].touch, "a touch in the left bar is sent with a negative x (not clamped; the menu snaps from there)");
    gfxsw_touch(0, 0, 0); drain(ev, 16);
    gfx_shutdown();
}

/* ---- GPU path pieces on the software backend: quads and the texture cache ---- */
static uint32_t px_at(int sx, int sy) { return g_px[sy * SW + sx]; }
static void part1b(void) {
    gfxsw_set_output(g_px, SW, SH, SW);
    gfx_init("t", 800, 600, SW, SH);
    unsigned char white[4 * 4 * 4], half[4 * 4 * 4];
    for (int i = 0; i < 16; i++) { memset(white + i * 4, 255, 4); half[i * 4] = 255; half[i * 4 + 1] = 0; half[i * 4 + 2] = 0; half[i * 4 + 3] = 255; }
    GfxTexture *tw = gfx_texture_create(4, 4, white), *tr = gfx_texture_create(4, 4, half);
    gfx_clear(0, 0, 0);
    int cx, cy, cw, ch;
    gfxsw_canvas_rect(&cx, &cy, &cw, &ch);
    /* scale: 4x4 texel quad drawn 80x80 game px covers 80*725/800 = 72 screen px */
    GfxQuad q = {0, 0, 4, 4, 100, 100, 80, 80, 0, 0, 0, 255, 255, 255, 255, GFX_BLEND_ALPHA, 0};
    gfx_draw_quad(tw, &q);
    int sx = cx + 100 * cw / 800 + 10, sy = 100 * ch / 600 + 10;
    check(px_at(sx, sy) == 0xFFFFFFFFu, "quad: white texel at the scaled position");
    check(px_at(cx + 100 * cw / 800 - 3, sy) == 0xFF000000u, "quad: nothing left of the dst rect");
    /* modulation: red (255,0,0) tint on white gives red; alpha 128 over black gives half */
    gfx_clear(0, 0, 0);
    q.r = 255; q.g = 0; q.b = 0; q.a = 128;
    gfx_draw_quad(tw, &q);
    uint32_t p = px_at(sx, sy);
    check((p & 255) >= 126 && (p & 255) <= 129 && ((p >> 8) & 255) == 0 && ((p >> 16) & 255) == 0, "quad: colour and alpha modulation (red at 50%)");
    /* additive: red texture added twice onto black saturates at 255 per pass of full alpha, twice 128 -> ~255 */
    gfx_clear(0, 0, 0);
    q.r = q.g = q.b = 255; q.a = 128; q.blend = GFX_BLEND_ADD;
    gfx_draw_quad(tr, &q); gfx_draw_quad(tr, &q);
    p = px_at(sx, sy);
    check((p & 255) >= 253 && ((p >> 8) & 255) == 0, "quad: additive blend accumulates (2 x 50% red = full red)");
    q.blend = GFX_BLEND_ALPHA; q.a = 255;
    gfx_draw_quad(tr, &q);
    /* rotation 90 degrees clockwise about the rect centre keeps a square covering the same area; around its
     * top-left corner it moves the square left of x=100 */
    gfx_clear(0, 0, 0);
    q.r = q.g = q.b = 255; q.angle = 3.14159265f / 2; q.cx = 0; q.cy = 0;
    gfx_draw_quad(tw, &q);
    check(px_at(cx + 60 * cw / 800, sy) == 0xFFFFFFFFu && px_at(cx + 110 * cw / 800, sy) == 0xFF000000u,
          "quad: 90 degrees clockwise around the top-left corner swings the square to the left of it");
    gfx_clear(0, 0, 0);
    q.cx = 40; q.cy = 40;
    gfx_draw_quad(tw, &q);
    check(px_at(sx, sy) == 0xFFFFFFFFu, "quad: 90 degrees around the centre covers the same square");
    gfx_texture_destroy(tw); gfx_texture_destroy(tr);

    /* texture cache: key, one upload, hits, per-scene budget with LRU eviction */
    GfxPainter gp;
    gfx_painter_init(&gp, NULL);
    gfx_painter_scene(&gp, "a", 3 * 4 * 100 * 100);          /* room for three 100x100 images */
    Image im = {100, 100, (unsigned char *)calloc(1, 100 * 100 * 4)};
    const char *keys[] = {"IMAGE_A", "IMAGE_B", "IMAGE_C", "IMAGE_D"};
    for (int f = 0; f < 3; f++) { gfx_painter_frame(&gp); for (int i = 0; i < 3; i++) gp.base.blit(&gp.base, keys[i], &im, 0, 0, 100, 100, i * 100, 0, NULL); }
    PgStats st = gfx_painter_stats(&gp);
    check(st.uploads == 3 && st.hits == 6 && st.textures == 3 && st.bytes == 120000, "cache: three images uploaded once each, then drawn from cache");
    gfx_painter_frame(&gp);
    gp.base.blit(&gp.base, "IMAGE_B", &im, 0, 0, 100, 100, 0, 0, NULL);
    gp.base.blit(&gp.base, "IMAGE_C", &im, 0, 0, 100, 100, 0, 0, NULL);
    gp.base.blit(&gp.base, "IMAGE_D", &im, 0, 0, 100, 100, 0, 0, NULL);   /* over budget: evicts A, the least recently used */
    st = gfx_painter_stats(&gp);
    check(st.evictions == 1 && st.textures == 3 && st.bytes == 120000 && st.over_budget == 0, "cache: LRU eviction keeps to the budget");
    gp.base.blit(&gp.base, "IMAGE_A", &im, 0, 0, 100, 100, 0, 0, NULL);   /* A again, A is in use now, B C D too: nothing evictable */
    st = gfx_painter_stats(&gp);
    check(st.over_budget == 1 && st.textures == 4, "cache: when every texture is in use the budget is exceeded and counted");
    gfx_painter_scene(&gp, "b", 1000000);
    st = gfx_painter_stats(&gp);
    check(st.textures == 0 && st.bytes == 0, "cache: a new scene drops the old scene's textures");
    free(im.rgba);
    gfx_painter_free(&gp);
    gfx_shutdown();
}

/* ---- part 2 ---- */
static int g_frame, g_saved;
static int g_px_lib[2], g_px_boot[2], g_px_opt[2], g_px_link[2], g_opt_saved, g_rq_saved, g_um_saved;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static void memtext(char *b, size_t n) { snprintf(b, n, "memory: (PC test, not measured)"); }
static void poll(void) {
    g_frame++;
    /* frames 5..9 finger on the library, 10 lifted (activates Adventure); 20..29 finger on the boot (hover, saved);
     * 30 lifted away from it (no activation); 40 D-pad Right, 41 Cross; 330 Start */
    if (g_frame >= 5 && g_frame < 10) gfxsw_touch(1, g_px_lib[0], g_px_lib[1]);
    else if (g_frame >= 20 && g_frame < 30) gfxsw_touch(1, g_px_boot[0], g_px_boot[1]);
    else if (g_frame == 30) gfxsw_touch(1, 100, 500);
    else gfxsw_touch(0, 0, 0);
    if (g_frame == 40) gfxsw_key(GFX_KEY_RIGHT);   /* the main menu is touch only (the owner, 2026-11-25): the pad does nothing there */
    if (g_frame == 41) gfxsw_key(GFX_KEY_ENTER);
    /* T36: frames 100..104 finger on the Options toolbox, 105 lifted (opens Options; frame 130 saved); then the pad: Up, Up (Show Letter Values), Cross (off),
     * Up, Up (Music Volume), Left (0.6), Circle (closes and saves) */
    if (g_frame >= 100 && g_frame < 105) gfxsw_touch(1, g_px_opt[0], g_px_opt[1]);
    static const int okeys[] = {GFX_KEY_UP, GFX_KEY_UP, GFX_KEY_CROSS, GFX_KEY_UP, GFX_KEY_UP, GFX_KEY_LEFT, GFX_KEY_CIRCLE};
    if (g_frame >= 140 && g_frame < 140 + 7) gfxsw_key(okeys[g_frame - 140]);
    /* T38: 150..154 finger on "(Click here to change users)", 155 lifted (Select a user; frame 160 saved); Square (NEW), Enter (blank: the exe's
     * complaint), "Ann", Enter (added, picked), Cross (OK: now Ann); 180..184 the link again, Triangle (DELETE Ann?), Left (YES), Cross (deleted: Lex
     * again); Triangle, Left, Cross: Lex deleted too, no user left: Welcome; "Bo", Enter: Bo is the user */
    if (g_frame >= 150 && g_frame < 155) gfxsw_touch(1, g_px_link[0], g_px_link[1]);
    if (g_frame >= 180 && g_frame < 185) gfxsw_touch(1, g_px_link[0], g_px_link[1]);
    if (g_frame == 162) gfxsw_key(GFX_KEY_SQUARE);
    if (g_frame == 163 || g_frame == 166) gfxsw_key(GFX_KEY_ENTER);
    if (g_frame == 164) gfxsw_text("Ann");
    if (g_frame == 170 || g_frame == 191) gfxsw_key(GFX_KEY_CROSS);
    if (g_frame == 188) gfxsw_key(GFX_KEY_TRIANGLE);
    if (g_frame == 190) gfxsw_key(GFX_KEY_LEFT);
    if (g_frame == 193) gfxsw_key(GFX_KEY_TRIANGLE);
    if (g_frame == 194) gfxsw_key(GFX_KEY_LEFT);
    if (g_frame == 195) gfxsw_key(GFX_KEY_CROSS);
    if (g_frame == 196) gfxsw_text("Bo");
    if (g_frame == 197) gfxsw_key(GFX_KEY_ENTER);
    /* T37: frames 200..204 finger on the boot, 205 lifted (Really Quit?; frame 220 saved); 230 Cross on Play! (closes); 300..304 the boot again (after the 300-frame statistics); 320 Left (Quit),
     * 321 Cross: Quit (no sound device here: the app quits at once) */
    if (g_frame >= 200 && g_frame < 205) gfxsw_touch(1, g_px_boot[0], g_px_boot[1]);
    if (g_frame >= 300 && g_frame < 305) gfxsw_touch(1, g_px_boot[0], g_px_boot[1]);
    if (g_frame == 230 || g_frame == 321) gfxsw_key(GFX_KEY_CROSS);
    if (g_frame == 320) gfxsw_key(GFX_KEY_LEFT);
    if (g_frame == 330) gfxsw_quit();
}
static int g_presents;
static void present(void *u, const uint32_t *px) {
    (void)u;
    g_presents++;
    {   /* VITAMENU_SHOT="N[,M...]": save those presents to build/vitamenu_shot_N.png (the intro's frames come first, T31) */
        const char *e = getenv("VITAMENU_SHOT");
        for (const char *q = e; q && *q; ) {
            int n = atoi(q);
            if (n == g_presents) {
                char path[64]; snprintf(path, sizeof path, "build/vitamenu_shot_%d.png", n);
                Canvas c; memset(&c, 0, sizeof c); c.px = (unsigned char *)(uintptr_t)px; c.w = SW; c.h = SH; c.cx1 = SW; c.cy1 = SH;
                canvas_write_png(&c, path);
            }
            q = strchr(q, ','); if (q) q++;
        }
    }
    if ((g_frame == 160 || g_frame == 165) && !(g_um_saved & (g_frame == 160 ? 1 : 2))) {   /* T38: Select a user; New User with the blank-name complaint */
        Canvas c; memset(&c, 0, sizeof c); c.px = (unsigned char *)(uintptr_t)px; c.w = SW; c.h = SH; c.cx1 = SW; c.cy1 = SH;
        canvas_write_png(&c, g_frame == 160 ? "build/vita-users.png" : "build/vita-newuser.png"); g_um_saved |= g_frame == 160 ? 1 : 2;
    }
    if (g_frame == 220 && !g_rq_saved) {        /* T37: Really Quit? over the menu */
        Canvas c; memset(&c, 0, sizeof c); c.px = (unsigned char *)(uintptr_t)px; c.w = SW; c.h = SH; c.cx1 = SW; c.cy1 = SH;
        canvas_write_png(&c, "build/vita-reallyquit.png"); g_rq_saved = 1;
    }
    if (g_frame == 130 && !g_opt_saved) {       /* T36: the Options dialog over the menu */
        Canvas c; memset(&c, 0, sizeof c); c.px = (unsigned char *)(uintptr_t)px; c.w = SW; c.h = SH; c.cx1 = SW; c.cy1 = SH;
        canvas_write_png(&c, "build/vita-options.png"); g_opt_saved = 1;
    }
    if (g_frame == 28 && !g_saved) {
        Canvas c; memset(&c, 0, sizeof c); c.px = (unsigned char *)(uintptr_t)px; c.w = SW; c.h = SH; c.cx1 = SW; c.cy1 = SH;
        canvas_write_png(&c, "build/vita-menu.png");
        g_saved = 1;
    }
}

/* ---- part 3 (build/vitamenu DATA --battle-debug): the battle loop with the debug mode on, on a fake 60 fps clock ---- */
static double g_fake_t;
/* T31's intro loop (before the menu loop) reads the clock but never calls poll: until the first poll, each read advances 1/60 s, or the intro never ends */
static double fake_now(void) { g_fake_t += g_frame == 0 ? 1.0 / 60 : 1e-6; return g_fake_t; }
static void poll_battle(void) {
    g_frame++; g_fake_t = g_frame / 60.0;
    if (g_frame >= 5 && g_frame < 10) gfxsw_touch(1, g_px_lib[0], g_px_lib[1]); else gfxsw_touch(0, 0, 0);   /* 10: lifted, Adventure -> the battle */
    if (g_frame == 15) menuapp_toggle_debug();                                                                  /* Select */
    /* D-pad spells BUD on the fixed board DSBT/UBRR/AOJU/UTIA once the battle has settled: right (shows the cursor on D), right, right, cross (B; the cursor
     * jumps right to T), down, left x3 (R, R, U), cross (U; it jumps to D above), cross (D) */
    static const int keys[] = {GFX_KEY_RIGHT, GFX_KEY_RIGHT, GFX_KEY_RIGHT, GFX_KEY_CROSS, GFX_KEY_DOWN, GFX_KEY_LEFT, GFX_KEY_LEFT, GFX_KEY_LEFT, GFX_KEY_CROSS, GFX_KEY_CROSS};
    if (g_frame >= 700 && g_frame < 700 + 20 && (g_frame - 700) % 2 == 0) gfxsw_key(keys[(g_frame - 700) / 2]);
    if (g_frame == 1100) gfxsw_key(GFX_KEY_TRIANGLE);                                                            /* clear: the valid word goes */
    if (g_frame == 1500) gfxsw_quit();
}
static void present_none(void *u, const uint32_t *px) { (void)u; (void)px; }
/* the KB value after `key` on the n-th line containing `needle` (-1 if there is none) */
static long line_value(const char *path, const char *needle, int nth, const char *key) {
    FILE *f = fopen(path, "r"); char buf[1600]; long v = -1; int n = 0;
    if (!f) return -1;
    while (fgets(buf, sizeof buf, f)) if (strstr(buf, needle) && ++n == nth) { const char *k = strstr(buf, key); if (k) v = atol(k + strlen(key)); break; }
    fclose(f);
    return v;
}

static int first_line(const char *path, const char *needle) {   /* 1-based line number of the first line containing needle, 1 << 30 if none */
    FILE *f = fopen(path, "r"); char buf[1600]; int n = 0;
    if (!f) return 1 << 30;
    while (fgets(buf, sizeof buf, f)) { n++; if (strstr(buf, needle)) { fclose(f); return n; } }
    fclose(f);
    return 1 << 30;
}
static int count_lines(const char *path, const char *needle) {
    FILE *f = fopen(path, "r"); char buf[1200]; int n = 0;
    if (!f) return -1;
    while (fgets(buf, sizeof buf, f)) if (strstr(buf, needle)) n++;
    fclose(f);
    return n;
}

int main(int argc, char **argv) {
    part1();
    part1b();
    const char *data = argc > 1 ? argv[1] : "input/main.pak";
    FILE *f = fopen(data, "rb");
    if (!f) { printf("vitamenu: %d passed, %d failed (menu loop skipped: %s not found)\n", g_pass, g_fail, data); return g_fail != 0; }
    fclose(f);
    log_start("build/vitamenu.log", "vitamenu test");
    gfxsw_set_output(g_px, SW, SH, SW);
    gfxsw_set_present(present, NULL);
    gfx_init("t", 800, 600, SW, SH);          /* only to compute the touch positions; menuapp inits it again */
    panel_of(230, 300, &g_px_lib[0], &g_px_lib[1]);
    panel_of(700, 530, &g_px_boot[0], &g_px_boot[1]);
    panel_of(90, 525, &g_px_opt[0], &g_px_opt[1]);      /* T36: the Options toolbox */
    panel_of(401, 206, &g_px_link[0], &g_px_link[1]);   /* T38: (Click here to change users) */
    gfx_shutdown();
    gfxsw_set_output(g_px, SW, SH, SW);
    if (argc > 2 && !strcmp(argv[2], "--battle-debug")) {
        const char *lg = "build/vitamenu-battle.log";
        log_start(lg, "vitamenu battle debug test");
        gfxsw_set_present(present_none, NULL);
        MenuAppCfg bcfg = {data, "test-build-id-0123456789", fake_now, memtext, poll_battle, "build/overlay", 0, NULL};
        g_pass = g_fail = 0;
        eng_battle_fix_board("DSBTUBRRAOJUUTIA");
        check(menuapp_run(&bcfg) == 0, "menuapp_run returned 0");
        check(count_lines(lg, "word: BUD (3 tiles) -> valid") == 1, "the D-pad spelled BUD (cursor skips picked tiles)");
        int vwl = count_lines(lg, "valid word BUD (3 tiles) on screen");
        check(vwl >= 6 && count_lines(lg, "/ 0 Lua, anims") >= vwl, "valid-word lines: one per 60 frames while BUD is up, particles and anims in C, none in Lua");
        check(count_lines(lg, "battle frames 302..") == 1 && count_lines(lg, "battle frames 903..") == 0, "after the first 6 windows of 60 frames, one stats window per 10 s");
        check(count_lines(lg, "3-frame windows with exactly 5 updates") >= 7, "the schedule's evenness is in every battle ticks line");
        check(count_lines(lg, "log flush (timer)") >= 1 && count_lines(lg, "log flush (") == count_lines(lg, "bytes in") && count_lines(lg, "log flush (") == count_lines(lg, "(background thread)"),
              "every flush is written by the background thread");
        check(count_lines(lg, "dictionary: ") == 1 && first_line(lg, "dictionary: ") < first_line(lg, "battle: preload took"), "the dictionary is decoded during the preload, before the first frame");
        int n = count_lines(lg, "debug gc (battle frame");
        check(n >= 2, "debug mode: a full collection and a census at least twice in 24 s of battle");
        check(count_lines(lg, "debug gc classes:") == n, "debug mode: a class line per census");
        long a = line_value(lg, "debug gc (battle frame", 1, "before, "), b = line_value(lg, "debug gc (battle frame", n, "before, ");
        check(a > 1000 && b > 1000 && labs(a - b) <= 64, "debug mode: the live heap after a full collection is the same at the first and the last census (+-64 KB)");
        check(count_lines(lg, "at exit, after a full collection (battle frame") == 1, "the exit line reports the heap after a real collection");
        long e = line_value(lg, "at exit, after a full collection (battle frame", 1, "before, ");
        check(e > 1000 && labs(e - b) <= 64, "the live heap at exit equals the last census (+-64 KB)");
        printf("vitamenu battle debug: %d passed, %d failed; live heap %ld KB at the first census, %ld KB at the last, %ld KB at exit (%s)\n", g_pass, g_fail, a, b, e, lg);
        return g_fail != 0;
    }
    MenuAppCfg cfg = {data, "test-build-id-0123456789", now_s, memtext, poll, "build/overlay", 0, NULL};
    /* menuapp mounts the data itself; the overlay is the PC one unless the data folder has its own */
    menuapp_battle_enabled = 0;     /* this test is about the menu input */
    eng_options_file = "build/vitamenu_options.txt"; remove(eng_options_file);    /* T36 */
    mkdir("build/vitamenu_users", 0755); remove("build/vitamenu_users/users.txt"); remove("build/vitamenu_users/user_416e6e.dat"); remove("build/vitamenu_users/user_426f.dat"); remove("build/vitamenu_users/profile.dat");
    eng_users_dir = "build/vitamenu_users";                                          /* T38 */
    int rc = menuapp_run(&cfg);
    check(rc == 0, "menuapp_run returned 0");
    check(g_frame >= 321 && g_frame < 330, "quit came from Quit in Really Quit? at frame 321 (not the Start at 330)");
    check(count_lines("build/vitamenu.log", "activated adventure") == 1, "tap on the library activated adventure; D-pad Right + Enter on the main menu did nothing (touch only)");
    check(count_lines("build/vitamenu.log", "activated quit") == 2, "finger on the boot lifted elsewhere did nothing; two taps on it opened Really Quit? twice");
    check(count_lines("build/vitamenu.log", "really quit: open") == 2 && count_lines("build/vitamenu.log", "really quit: Play! (back to the menu)") == 1
          && count_lines("build/vitamenu.log", "really quit: Quit") == 1 && count_lines("build/vitamenu.log", "quit: Don't leave me!") == 1,
          "T37: Play! went back to the menu; Quit (after Left) said goodbye and quit");
    check(g_rq_saved, "Really Quit? frame saved (build/vita-reallyquit.png)");
    check(count_lines("build/vitamenu.log", "activated options") == 1, "the tap on the toolbox opened Options (and D-pad Right from nothing did not land on it)");
    check(count_lines("build/vitamenu.log", "activated ") == 6, "nothing else activated");
    /* T38: the users */
    check(count_lines("build/vitamenu.log", "users: 1 (current Lex") == 1, "a first start makes the user Lex");
    check(count_lines("build/vitamenu.log", "activated changeuser") == 2 && count_lines("build/vitamenu.log", "users: Select a user") == 2, "the link opened Select a user twice");
    check(count_lines("build/vitamenu.log", "users: added Ann (user_416e6e.dat)") == 1 && count_lines("build/vitamenu.log", "users: now Ann") == 1
          && count_lines("build/vitamenu.log", "user: Ann") == 1, "NEW + Ann + Enter added Ann; OK switched to Ann and the menu shows her");
    check(count_lines("build/vitamenu.log", "users: deleted Ann") == 1 && count_lines("build/vitamenu.log", "users: now Lex") == 1
          && count_lines("build/vitamenu.log", "user: Lex") == 1, "DELETE, YES removed Ann and went back to Lex");
    {   FILE *uf = fopen("build/vitamenu_users/users.txt", "r"); char ub[300] = ""; size_t un = uf ? fread(ub, 1, sizeof ub - 1, uf) : 0; if (uf) fclose(uf); ub[un] = 0;
        check(strstr(ub, "current\tBo") && strstr(ub, "Bo\tuser_426f.dat") && !strstr(ub, "Ann") && !strstr(ub, "Lex"), "users.txt: Bo, the only user"); }
    check(count_lines("build/vitamenu.log", "users: no user left: Welcome") == 1 && count_lines("build/vitamenu.log", "users: now Bo") == 1
          && count_lines("build/vitamenu.log", "user: Bo") == 1, "deleting the last user asked for a name (Welcome); Bo became the user");
    check(g_um_saved == 3, "users frames saved (build/vita-users.png, build/vita-newuser.png)");
    /* T36: the Options dialog */
    check(count_lines("build/vitamenu.log", "options: open (from the main menu)") == 1, "Options opened over the main menu");
    check(count_lines("build/vitamenu.log", "options: letter values hidden") == 1, "Up, Up, Cross turned Show Letter Values off");
    check(count_lines("build/vitamenu.log", "options: Music Volume 0.6") == 1, "Up, Up, Left took the music from 0.7 to 0.6");
    check(count_lines("build/vitamenu.log", "options: closed (back to the main menu)") == 1, "Circle closed it");
    {   FILE *of = fopen("build/vitamenu_options.txt", "r"); char ob[200] = ""; size_t on = of ? fread(ob, 1, sizeof ob - 1, of) : 0; if (of) fclose(of); ob[on] = 0;
        check(strstr(ob, "music 0.600") && strstr(ob, "pips 0") && strstr(ob, "sfx 1.000"), "the settings were saved on close"); }
    check(g_opt_saved, "Options frame saved (build/vita-options.png)");
    check(count_lines("build/vitamenu.log", "JPEG 2000 not supported") == 0, "all menu images loaded (overlay)");
    check(count_lines("build/vitamenu.log", "STUBBED") == 0, "no stubbed natives are reached at boot (LoadPAMFile is real now)");
    check(count_lines("build/vitamenu.log", "frames 1..300:") == 1, "frame statistics logged");
    check(count_lines("build/vitamenu.log", "after 300 frames: gc") == 1, "GC statistics logged");
    check(count_lines("build/vitamenu.log", "after 300 frames: textures scene 'mainmenu'") == 1, "texture memory logged");
    check(count_lines("build/vitamenu.log", "0 evictions, 0 over budget") >= 1, "the menu fits its texture budget");
    check(g_saved, "hover frame saved");
    printf("vitamenu: %d passed, %d failed (build/vita-menu.png, build/vitamenu.log)\n", g_pass, g_fail);
    return g_fail != 0;
}
