/* menuinput.c - the menu's input rules on PC: finger -> game mapping (letterbox, no clamping), touch hit areas and snapping, spatial D-pad
 * navigation, stick + key repeat. Part 1 needs no data. Part 2 uses the real hover images (main.pak or loose files) and is skipped
 * without them. The expected values in the tables were derived by hand from the geometry printed with MENUINPUT_PRINT=1. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "engine.h"
#include "fs.h"
#include "mainmenu.h"
#include "gfx.h"
#include "gfx_util.h"
#include "padrep.h"
#include "applog.h"

void gfxsw_set_output(uint32_t *px, int w, int h, int pitch);
void gfxsw_set_touch_range(int minx, int miny, int maxx, int maxy);
void gfxsw_touch(int down, int px, int py);
int gfxsw_to_game(int sx, int sy, int *gx, int *gy);
int gfx_init(const char *title, int lw, int lh, int ww, int wh);

static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL menuinput: %s\n", what); } }
static uint32_t g_px[960 * 544];

static int drain(GfxEvent *out, int max) { int n = 0; GfxEvent e; while (gfx_poll(&e) != GFX_EV_NONE) if (n < max) out[n++] = e; return n; }

/* the SDL backend's finger mapping (gfxu_finger_to_game), derived from the screen size and the logical size, not hard-coded */
static void part_finger(void) {
    int sx, sy, gx, gy, cx, cy, cw, ch;
    gfxu_letterbox(960, 544, 800, 600, &cx, &cy, &cw, &ch);
    check(cx == 117 && cy == 0 && cw == 725 && ch == 544, "canvas rectangle 725x544 at x 117");
    gfxu_finger_to_game(0.5f, 0.5f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
    check(sx == 480 && sy == 272 && abs(gx - 400) <= 1 && abs(gy - 300) <= 1, "raw (0.5, 0.5) -> screen 480,272, game about 400,300");
    gfxu_finger_to_game((float)cx / 960, 0, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
    check(gx == 0, "raw x 117/960 -> game x 0");
    gfxu_finger_to_game((float)(cx + cw) / 960, 1, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
    check(gx == 800 && gy == 600, "raw x (117+725)/960 -> game x 800, raw y 1 -> 600");
    gfxu_finger_to_game(0.0f, 0.5f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
    check(gx < 0, "left bar -> game x < 0");
    gfxu_finger_to_game(0.8390f, 0.9844f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
    check(sx == 805 && sy == 535 && gx == 759 && gy == 590, "raw (0.8390, 0.9844) -> screen 805,535 -> game 759,590 (the old code gave 671,590)");
    {   /* Widescreen 15%: 725 -> 832 wide at x 64 (the owner's choice); 100%+ is capped at the whole screen */
        int x, y, w, h;
        gfxu_fit(15, 960, 544, 800, 600, &x, &y, &w, &h);
        check(x == 64 && w == 832 && y == 0 && h == 544, "widescreen 15%: canvas 832x544 at x 64");
        gfxu_fit(100, 960, 544, 800, 600, &x, &y, &w, &h);
        check(x == 0 && w == 960, "widescreen 100%: capped at the screen");
        gfxu_finger_to_game_fit(15, 480.0f / 960, 0.5f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
        check(gx == 400 && gy == 300, "widescreen 15%: the centre -> game 400,300");
        gfxu_finger_to_game_fit(15, 64.0f / 960, 0.0f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
        check(gx == 0 && gy == 0, "widescreen 15%: the canvas's left edge -> game 0");
        gfxu_finger_to_game_fit(15, 30.0f / 960, 0.5f, 960, 544, 800, 600, &sx, &sy, &gx, &gy);
        check(gx < 0, "widescreen 15%: the bar -> outside the game");
    }
}

static void part_mapping(void) {
    gfxsw_set_output(g_px, 960, 544, 960);
    gfxsw_set_touch_range(0, 0, 1919, 1087);
    gfx_init("t", 800, 600, 960, 544);
    GfxEvent ev[8];
    /* screen (60,272) is in the left bar (canvas starts at x 117): game x = floor((60-117)*800/725) = -63 */
    gfxsw_touch(1, 120, 544);
    int n = drain(ev, 8);
    check(n == 2 && ev[0].touch == 1 && ev[1].touch == 1, "touch events carry touch = 1");
    check(ev[0].x == -63 && ev[0].y == 300, "a finger in the left bar maps to game x -63 (not clamped, not -1)");
    gfxsw_touch(0, 0, 0);
    n = drain(ev, 8);
    check(n == 2 && ev[0].type == GFX_EV_MOUSE_UP && ev[0].x == -63 && ev[1].x == GFX_TOUCH_NONE && ev[1].touch == 1, "lift = up at the last position, then NONE");
    gfxsw_touch(1, 1919, 1087);                       /* bottom-right corner of the panel = screen 959,543: right bar */
    n = drain(ev, 8);
    check(n == 2 && ev[0].x >= 800, "the panel's bottom-right corner is right of the canvas");
    check(ev[0].y >= 598 && ev[0].y <= 600, "... at the canvas bottom");
    gfxsw_touch(0, 0, 0); drain(ev, 8);
    gfxsw_touch(1, 960, 544);                         /* screen centre: game centre */
    n = drain(ev, 8);
    check(n == 2 && abs(ev[0].x - 400) <= 1 && abs(ev[0].y - 300) <= 1, "panel centre = game centre");
    GfxTouchInfo ti; gfx_touch_info(&ti);
    check(ti.sx == 480 && ti.sy == 272 && ti.gx == ev[0].x && ti.mouse_while_down == 0 && ti.down, "touch info: screen 480,272, game = event, no mouse events");
    gfxsw_touch(0, 0, 0); drain(ev, 8);
}

static void part_repeat(void) {
    PadRep r; memset(&r, 0, sizeof r);
    check(padrep_update(&r, PADREP_RIGHT, 10.0) == PADREP_RIGHT, "press fires at once");
    check(padrep_update(&r, PADREP_RIGHT, 10.2) == 0, "no repeat before the delay");
    check(padrep_update(&r, PADREP_RIGHT, 10.41) == PADREP_RIGHT, "first repeat after 0.40 s");
    check(padrep_update(&r, PADREP_RIGHT, 10.45) == 0, "then quiet");
    check(padrep_update(&r, PADREP_RIGHT, 10.54) == PADREP_RIGHT, "repeat every 0.12 s");
    check(padrep_update(&r, 0, 10.6) == 0, "release fires nothing");
    check(padrep_update(&r, PADREP_RIGHT, 10.7) == PADREP_RIGHT, "a new press fires at once again");
    check(padrep_update(&r, PADREP_RIGHT | PADREP_DOWN, 10.8) == PADREP_DOWN, "a second direction fires on its own edge");
    {   /* stick, centred: calibrate, then dead zone 44 to press, 32 to release */
        PadStick st; memset(&st, 0, sizeof st);
        double t = 0;
        for (; t < 0.6; t += 0.016) check(padstick_update(&st, 128, 128, t) == 0, "no direction while calibrating");
        check(st.calibrated && st.cx == 128 && st.cy == 128, "centred stick calibrates to 128,128");
        check(padstick_update(&st, 128 + 44, 128, t) == 0 && padstick_update(&st, 128 + 45, 128, t) == PADREP_RIGHT, "press threshold 44");
        check(padstick_update(&st, 128 + 33, 128, t) == PADREP_RIGHT && padstick_update(&st, 128 + 32, 128, t) == 0, "hysteresis: stays down to 33, releases at 32");
        check(padstick_update(&st, 128 + 40, 128, t) == 0, "after release, 40 does not press again (needs 45)");
        check(padstick_update(&st, 0, 128, t) == PADREP_LEFT && padstick_update(&st, 128, 0, t) == PADREP_UP && padstick_update(&st, 128, 255, t) == PADREP_DOWN, "stick axes");
        check(padstick_update(&st, 128, 128, t) == 0 && padstick_update(&st, 255, 200, t) == PADREP_RIGHT && padstick_update(&st, 128, 128, t) == 0 && padstick_update(&st, 100, 255, t) == PADREP_DOWN, "diagonal: the stronger axis wins");
    }
    {   /* the reported bug: a stick resting right of centre (here 128+60, which the old fixed dead zone of 48 read as RIGHT forever) */
        PadStick st; memset(&st, 0, sizeof st);
        PadRep rp; memset(&rp, 0, sizeof rp);
        double t = 0; unsigned fired = 0;
        for (; t < 0.6; t += 0.016) { int jx = 188 + (int)(t * 100) % 3 - 1; fired |= padrep_update(&rp, padstick_update(&st, jx, 133, t), t); }   /* a little noise */
        check(st.calibrated && st.cx >= 187 && st.cx <= 189 && st.cy == 133, "resting position 188,133 is measured");
        check(fired == 0, "a stick resting off-centre fires nothing while calibrating");
        for (; t < 5.0; t += 0.016) fired |= padrep_update(&rp, padstick_update(&st, 188 + (int)(t * 100) % 3 - 1, 133, t), t);
        check(fired == 0, "...and nothing afterwards: the highlight does not drift");
        check(padstick_update(&st, 188 + 46, 133, t) == PADREP_RIGHT, "a real push right of the measured centre still counts");
        check(padstick_update(&st, 188, 133, t) == 0 && padstick_update(&st, 188 - 46, 133, t) == PADREP_LEFT, "and left of it");
        /* pushing and holding: one move at once, the next after 0.40 s, then every ~0.12 s */
        PadStick s2; memset(&s2, 0, sizeof s2); PadRep r3; memset(&r3, 0, sizeof r3);
        double u = 0;
        for (; u < 0.6; u += 0.016) padrep_update(&r3, padstick_update(&s2, 188, 133, u), u);
        int moves = 0; double t0 = u, first = -1, second = -1;
        for (; u < t0 + 1.0; u += 0.016) if (padrep_update(&r3, padstick_update(&s2, 188 + 80, 133, u), u) & PADREP_RIGHT) { if (!moves++) first = u - t0; else if (moves == 2) second = u - t0; }
        check(first >= 0 && first < 0.02 && second >= 0.40 && second < 0.43 && moves >= 6 && moves <= 7, "held push: first move at once, repeat after 0.40 s, then ~0.12 s");
    }
    {   /* a stick being moved during the first 0.5 s is not taken as the resting position */
        PadStick st; memset(&st, 0, sizeof st);
        double t = 0;
        for (; t < 0.6; t += 0.016) padstick_update(&st, 250, 128, t);
        check(!st.calibrated, "a stick held hard right from the start is not taken as the resting position");
        PadStick s3; memset(&s3, 0, sizeof s3);
        for (t = 0; t < 0.6; t += 0.016) padstick_update(&s3, 128 + (int)(t * 300), 128, t);      /* sweeping */
        check(!s3.calibrated, "a sweeping stick does not calibrate");
        for (; t < 2.4; t += 0.016) padstick_update(&s3, 130, 126, t);                            /* then released: a clean window follows */
        check(s3.calibrated && s3.cx == 130 && s3.cy == 126, "it calibrates once the stick rests");
    }
    PadRep r2; memset(&r2, 0, sizeof r2);
    padrep_update(&r2, PADREP_UP, 0); int fires = 0;
    for (double t = 0.01; t < 1.5; t += 0.016) fires += padrep_update(&r2, PADREP_UP, t) ? 1 : 0;
    check(fires >= 8 && fires <= 10, "a 1.5 s hold at 60 fps repeats about 9 times after the first press");
}

/* synthetic 3x3 grid, centres 100 apart: 0 1 2 / 3 4 5 / 6 7 8 */
static void part_nav_pure(void) {
    int cx[9], cy[9], ok[9];
    for (int i = 0; i < 9; i++) { cx[i] = 100 + 100 * (i % 3); cy[i] = 100 + 100 * (i / 3); ok[i] = 1; }
    static const struct { int from, dir, to; } T[] = {
        {4, MMK_LEFT, 3}, {4, MMK_RIGHT, 5}, {4, MMK_UP, 1}, {4, MMK_DOWN, 7},
        {0, MMK_RIGHT, 1}, {0, MMK_DOWN, 3}, {2, MMK_LEFT, 1}, {8, MMK_UP, 5},
        {2, MMK_RIGHT, 0}, {0, MMK_LEFT, 2}, {6, MMK_DOWN, 0}, {1, MMK_UP, 7}, {5, MMK_RIGHT, 3},   /* wrap on the same row/column */
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        char w[80]; snprintf(w, sizeof w, "grid %d dir %d -> %d", T[i].from, T[i].dir, T[i].to);
        check(mm_nav_pick(cx, cy, ok, 9, T[i].from, T[i].dir) == T[i].to, w);
    }
    ok[4] = 0;
    check(mm_nav_pick(cx, cy, ok, 9, 3, MMK_RIGHT) == 5, "grid: a locked centre is skipped (3 right -> 5)");
    check(mm_nav_pick(cx, cy, ok, 9, -1, MMK_DOWN) == 0, "no current item: the first selectable one");
    int one_ok[9] = {0, 0, 0, 0, 0, 1, 0, 0, 0};
    check(mm_nav_pick(cx, cy, one_ok, 9, 5, MMK_LEFT) == 5, "a single item stays put (no dead end, no crash)");
}

static void quiet(const char *l) { (void)l; }
static int rect(int b, int *x, int *y, int *w, int *h) { return mm_item_rect(b, x, y, w, h); }

static void part_data(const char *data) {
    char err[400];
    eng_set_log(quiet);
    if (eng_init(data, err, sizeof err) != 0) { printf("menuinput: data part skipped (%s)\n", err); return; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    eng_boot();
    eng_set_log(NULL);
    MainMenu m; mm_init(&m, "Lex"); mm_read_profile(&m);        /* fresh profile: mini-games, arena and tome locked */
    int x, y, w, h;
    if (getenv("MENUINPUT_PRINT"))
        for (int b = 0; b < MM_COUNT; b++) if (rect(b, &x, &y, &w, &h)) printf("item %-11s box x %d..%d y %d..%d centre %d,%d unlocked %d\n", mm_name(b), x, x + w - 1, y, y + h - 1, x + w / 2, y + h / 2, m.unlocked[b]);
    for (int b = 0; b < MM_COUNT; b++) check(rect(b, &x, &y, &w, &h) == (b != MM_COUNT), "every item has a box");
    int near_item, dist;

    /* centre of every unlocked item is a hit on itself, at distance 0 */
    for (int b = 0; b < MM_COUNT; b++) {
        if (!m.unlocked[b]) continue;
        rect(b, &x, &y, &w, &h);
        char s[80]; snprintf(s, sizeof s, "tap %s box centre", mm_name(b));
        int t = mm_touch_target(&m, x + w / 2, y + h / 2, &near_item, &dist);
        check(t >= 0 && dist == 0, s);
    }
    /* edges: 8 px outside the box is a hit, 30 px outside snaps, 60 px selects nothing (tested on Options: bottom-left, nothing near) */
    rect(MM_OPTIONS, &x, &y, &w, &h);
    int cy = y + h / 2;
    check(mm_touch_target(&m, x - 8, cy, &near_item, &dist) == MM_OPTIONS && dist == 8, "options: 8 px left of the box is a hit");
    check(mm_touch_target(&m, x - MM_TOUCH_PAD, cy, NULL, NULL) == MM_OPTIONS, "options: exactly the pad (12 px) is a hit");
    check(mm_touch_target(&m, x - 30, cy, &near_item, &dist) == MM_OPTIONS && dist == 30, "options: 30 px left snaps");
    check(mm_touch_target(&m, x - 41, cy, &near_item, &dist) == -1 && near_item == MM_OPTIONS && dist == 41, "options: 41 px left selects nothing, nearest reported");
    check(mm_touch_target(&m, -63, 560, &near_item, &dist) >= -1, "a finger in the letterbox bar does not crash");
    check(mm_touch_target(&m, GFX_TOUCH_NONE, GFX_TOUCH_NONE, NULL, NULL) == -1, "finger gone selects nothing");
    /* locked items are never selected: the tome is locked in a fresh profile, tap its centre */
    int ox, oy, ow, oh;
    check(!m.unlocked[MM_TOME], "fresh profile: tome locked");
    rect(MM_TOME, &ox, &oy, &ow, &oh);
    int t = mm_touch_target(&m, ox + ow / 2, oy + oh / 2, &near_item, &dist);
    check(t != MM_TOME && near_item != MM_TOME, "tapping the locked tome selects something else or nothing");
    /* activation: down and up on the same snapped item activates; sliding off cancels */
    rect(MM_ADVENTURE, &x, &y, &w, &h);
    mm_touch_down(&m, x + w / 2, y + h / 2);
    check(mm_touch_up(&m, x + w / 2 + 5, y + h / 2) == MM_ADVENTURE, "down and up on adventure activates it");
    mm_touch_down(&m, x + w / 2, y + h / 2);
    check(mm_touch_up(&m, GFX_TOUCH_NONE, GFX_TOUCH_NONE) == -1, "lifting after the finger was lost activates nothing");
    /* the mouse stays pixel-exact: a point just outside the artwork's alpha, inside the touch pad, is no mouse hit */
    rect(MM_QUIT, &x, &y, &w, &h);
    check(mm_hit(&m, x - 8, y + h / 2) != MM_QUIT, "mouse: 8 px outside the quit box is not a hit (pixel-exact on PC)");
    check(mm_touch_target(&m, x - 8, y + h / 2, NULL, NULL) == MM_QUIT, "touch: the same point is a hit");

    /* D-pad navigation on the real layout (fresh profile; centres from MENUINPUT_PRINT=1): start item + direction -> expected item.
     * Hand-checked: Options/Quit down wrap to the link at the top, the link up wraps to the bottom row, Options right goes to Quit on its own row. */
    static const struct { int from, dir, to; } N[] = { {MM_ADVENTURE, MMK_LEFT, MM_OPTIONS}, {MM_ADVENTURE, MMK_RIGHT, MM_CHANGE_USER}, {MM_ADVENTURE, MMK_UP, MM_CHANGE_USER}, {MM_ADVENTURE, MMK_DOWN, MM_OPTIONS},
        {MM_CHANGE_USER, MMK_LEFT, MM_ADVENTURE}, {MM_CHANGE_USER, MMK_RIGHT, MM_HALLOFFAME}, {MM_CHANGE_USER, MMK_UP, MM_OPTIONS}, {MM_CHANGE_USER, MMK_DOWN, MM_ADVENTURE},
        {MM_HALLOFFAME, MMK_LEFT, MM_ADVENTURE}, {MM_HALLOFFAME, MMK_RIGHT, MM_QUIT}, {MM_HALLOFFAME, MMK_UP, MM_CHANGE_USER}, {MM_HALLOFFAME, MMK_DOWN, MM_QUIT},
        {MM_OPTIONS, MMK_LEFT, MM_QUIT}, {MM_OPTIONS, MMK_RIGHT, MM_QUIT}, {MM_OPTIONS, MMK_UP, MM_ADVENTURE}, {MM_OPTIONS, MMK_DOWN, MM_CHANGE_USER},
        {MM_QUIT, MMK_LEFT, MM_HALLOFFAME}, {MM_QUIT, MMK_RIGHT, MM_OPTIONS}, {MM_QUIT, MMK_UP, MM_HALLOFFAME}, {MM_QUIT, MMK_DOWN, MM_CHANGE_USER}, };
    for (size_t i = 0; i < sizeof N / sizeof N[0]; i++) {
        char s[100]; snprintf(s, sizeof s, "nav %s %s -> %s", mm_name(N[i].from), (const char *[]){"left", "right", "up", "down"}[N[i].dir], mm_name(N[i].to));
        check(mm_nav(&m, N[i].from, N[i].dir) == N[i].to, s);
    }
    /* every unlocked item is reachable from the start, and none is a dead end */
    int seen[MM_COUNT] = {0}, stack[MM_COUNT], sp = 0, start = mm_default_focus(&m);
    check(start == MM_ADVENTURE, "the D-pad starts on adventure");
    stack[sp++] = start; seen[start] = 1;
    while (sp) {
        int c = stack[--sp];
        for (int d = 0; d < 4; d++) { int n = mm_nav(&m, c, d); check(n >= 0 && m.unlocked[n], "nav lands on an unlocked item"); if (n >= 0 && !seen[n]) { seen[n] = 1; stack[sp++] = n; } }
    }
    for (int b = 0; b < MM_COUNT; b++) if (m.unlocked[b]) { char s[60]; snprintf(s, sizeof s, "%s is reachable by the D-pad", mm_name(b)); check(seen[b], s); }
    for (int b = 0; b < MM_COUNT; b++) m.unlocked[b] = 1;        /* fully unlocked profile too */
    memset(seen, 0, sizeof seen); sp = 0; stack[sp++] = start; seen[start] = 1;
    while (sp) {
        int c = stack[--sp];
        for (int d = 0; d < 4; d++) { int n = mm_nav(&m, c, d); if (n >= 0 && !seen[n]) { seen[n] = 1; stack[sp++] = n; } }
    }
    for (int b = 0; b < MM_COUNT; b++) { char s[60]; snprintf(s, sizeof s, "unlocked profile: %s is reachable", mm_name(b)); check(seen[b], s); }
}

int main(int argc, char **argv) {
    part_finger();
    part_mapping();
    part_repeat();
    part_nav_pure();
    const char *data = argc > 1 ? argv[1] : "input/main.pak";
    FILE *f = fopen(data, "rb");
    if (f) { fclose(f); part_data(data); }
    else printf("menuinput: data part skipped (%s not found)\n", data);
    printf("menuinput: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
