/* vitamenu.c - the Vita's menu mode on PC: the same gfx_sw backend and menuapp loop, with scripted touch and pad.
 *   build/vitamenu [DATA]     default input/main.pak (the menu part is skipped without it; build/overlay is used)
 * Part 1 (no data needed): letterbox rectangle and touch -> game coordinate mapping, touch event sequences.
 * Part 2: boots the engine, runs 320 frames with a scripted finger and D-pad, checks the log, writes
 *         build/vita-menu.png (the 960x544 frame while the finger is on the boot) and build/vitamenu.log.
 * This runs on PC only; nothing here says anything about the device. */
#include "applog.h"
#include "canvas.h"
#include "fs.h"
#include "gfx.h"
#include "gfx_sw.h"
#include "menuapp.h"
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
static Fb g_fb = {g_px, SW, SH, SW};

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
    check(n == 2 && ev[0].type == GFX_EV_MOUSE_UP && ev[0].x > 230 && ev[1].type == GFX_EV_MOUSE_MOVE && ev[1].x == -1, "lift = up at the last position, then move off");
    gfxsw_touch(0, 0, 0);
    check(drain(ev, 16) == 0, "no finger, no events");
    gfxsw_touch(1, 100, 500);   /* panel x 100 = screen x 50, in the left bar */
    n = drain(ev, 16);
    check(n == 2 && ev[0].x == -1 && ev[0].y == -1, "a touch in the bar is sent as -1,-1");
    gfxsw_touch(0, 0, 0); drain(ev, 16);
    gfx_shutdown();
}

/* ---- part 2 ---- */
static int g_frame, g_saved;
static int g_px_lib[2], g_px_boot[2];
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
    if (g_frame == 40) gfxsw_key(GFX_KEY_RIGHT);
    if (g_frame == 41) gfxsw_key(GFX_KEY_ENTER);
    if (g_frame == 330) gfxsw_quit();
}
static void present(void *u, const uint32_t *px) {
    (void)u;
    if (g_frame == 28 && !g_saved) {
        Canvas c = {(unsigned char *)(uintptr_t)px, SW, SH, 0, 0, SW, SH};
        canvas_write_png(&c, "build/vita-menu.png");
        g_saved = 1;
    }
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
    gfx_shutdown();
    gfxsw_set_output(g_px, SW, SH, SW);
    MenuAppCfg cfg = {data, "test-build-id-0123456789", &g_fb, now_s, memtext, poll, "build/overlay", 0};
    /* menuapp mounts the data itself; the overlay is the PC one unless the data folder has its own */
    int rc = menuapp_run(&cfg);
    check(rc == 0, "menuapp_run returned 0");
    check(g_frame == 330, "quit came from the Start event at frame 330");
    check(count_lines("build/vitamenu.log", "activated adventure") == 1, "tap on the library activated adventure once");
    check(count_lines("build/vitamenu.log", "activated quit") == 0, "finger on the boot lifted elsewhere did not quit");
    check(count_lines("build/vitamenu.log", "activated options") == 1, "D-pad Right from nothing, Cross: Options (as on PC)");
    check(count_lines("build/vitamenu.log", "activated ") == 2, "nothing else activated");
    check(count_lines("build/vitamenu.log", "JPEG 2000 not supported") == 0, "all menu images loaded (overlay)");
    check(count_lines("build/vitamenu.log", "STUBBED") == 1, "sexy.LoadPAMFile stub logged once");
    check(count_lines("build/vitamenu.log", "menu frames 1..300:") == 1, "frame statistics logged");
    check(count_lines("build/vitamenu.log", "after 300 frames: gc") == 1, "GC statistics logged");
    check(g_saved, "hover frame saved");
    printf("vitamenu: %d passed, %d failed (build/vita-menu.png, build/vitamenu.log)\n", g_pass, g_fail);
    return g_fail != 0;
}
