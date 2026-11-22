/* fxtest.c - the valid-word effects animate (docs/battle_data.md "Word effects"): a recording painter sees what the scripts draw frame by frame.
 *   build/fxtest [DATA]       needs input/main.pak
 * Checks: SetColor(Color table) is honoured; with a valid word the word-power glow pulses between ~30 and ~128 (additive, colour-modulated), the sparkle strips advance
 * their cels and fade (alpha < 255, additive), nothing of the kind is drawn for an empty word, and the Attack button's glow PAM loops while the word is valid and stands
 * still when it is not. */
#include "engine.h"
#include "fs.h"
#include "gfx.h"
#include "painter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL fxtest: %s\n", what); } }

typedef struct { Painter base; CanvasPainter cp; int on;
    int glow_n, glow_add, glow_rmin, glow_rmax, glow_rvals[256], glow_nr;
    int spark_n, spark_add, spark_fading, spark_sx[64], spark_nsx, spark_alpha_min, spark_cw;
} Rec;
static void rec_blit(Painter *p, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint) {
    Rec *r = (Rec *)p; r->cp.base.blit(&r->cp.base, key, img, sx, sy, sw, sh, dx, dy, tint);
}
static void rec_fill(Painter *p, int x, int y, int w, int h, Rgba c) { Rec *r = (Rec *)p; r->cp.base.fill(&r->cp.base, x, y, w, h, c); }
static void rec_quad(Painter *p, const char *key, const Image *img, const GfxQuad *q) {
    Rec *r = (Rec *)p;
    if (r->on) {
        if (strstr(key, "WORDPOWER_GLOW")) {
            r->glow_n++;
            if (q->blend == GFX_BLEND_ADD) r->glow_add++;
            if (q->blend == GFX_BLEND_ADD && strstr(key, "_SMALL")) {     /* the _SMALL images are drawn at the full pulse value (the big ones at half) */
                if (r->glow_nr == 0 || q->r < r->glow_rmin) r->glow_rmin = q->r;
                if (r->glow_nr == 0 || q->r > r->glow_rmax) r->glow_rmax = q->r;
                if (r->glow_nr < 256) r->glow_rvals[r->glow_nr++] = q->r;
            }
        } else if (strstr(key, "SPARKLE")) {
            r->spark_n++;
            if (q->blend == GFX_BLEND_ADD) r->spark_add++;
            if (q->a < 255) { r->spark_fading++; if (q->a < r->spark_alpha_min) r->spark_alpha_min = q->a; }
            int seen = 0;
            for (int i = 0; i < r->spark_nsx; i++) if (r->spark_sx[i] == q->sx) seen = 1;
            if (!seen && r->spark_nsx < 64) r->spark_sx[r->spark_nsx++] = q->sx;
            r->spark_cw = q->sw;
        }
    }
    r->cp.base.draw_quad(&r->cp.base, key, img, q);
}
static void rec_reset(Rec *r) { int on = r->on; Painter b = r->base; CanvasPainter cp = r->cp; memset(r, 0, sizeof *r); r->base = b; r->cp = cp; r->on = on; r->spark_alpha_min = 255; }
static void click(int x, int y, int b) { eng_battle_mouse_move(x, y); eng_battle_mouse(x, y, b, 1); eng_battle_mouse(x, y, b, 0); }
static Canvas g_c;
static Rec g_r;
static void frames(int n) { for (int i = 0; i < n; i++) { eng_battle_update(1.0 / 60); canvas_clear(&g_c, (Rgba){0, 0, 0, 255}); eng_battle_draw(&g_r.base); } }

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : "input/main.pak";
    char err[300];
    if (eng_init(data, err, sizeof err) != 0) { printf("fxtest: skipped (%s)\n", err); return 0; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    eng_boot();
    eng_battle_fix_board("DSBTUBRRAOJUUTIA");
    eng_cp_autoskip = 1;     /* T26: dialogs skip themselves */
    if (eng_battle_start() != 0) { printf("FAIL fxtest: battle start\n"); return 1; }
    canvas_init(&g_c, 800, 600);
    canvas_painter_init(&g_r.cp, &g_c);
    g_r.base.blit = rec_blit; g_r.base.fill = rec_fill; g_r.base.draw_quad = rec_quad;
    eng_set_painter(&g_r.base);
    eng_battle_preload(&g_r.base);

    unsigned char col[4];
    eng_test_set_color_table(10, 20, 300, 40, col);
    check(col[0] == 10 && col[1] == 20 && col[2] == 255 && col[3] == 40, "SetColor(Color table): r g b a read from the table, clamped to 255");
    eng_test_set_color_table(255, 255, 255, 128, col);
    check(col[3] == 128, "SetColor(Color table): alpha 128 kept (a fading particle)");

    frames(400);                                          /* the battle intro: input is refused for the first seconds */
    rec_reset(&g_r); g_r.on = 1;
    frames(120);
    check(g_r.glow_n == 0 && g_r.spark_n == 0, "an empty word draws no word-power glow and no sparkles");
    click(425, 330, 1); frames(20); click(325, 380, 1); frames(20); click(325, 330, 1); frames(10);
    char w[64]; int v, l; int n = eng_battle_word(w, sizeof w, &v, &l);
    check(n == 3 && v && l, "BUD is a valid word with the Attack button lit");
    rec_reset(&g_r); g_r.on = 1;
    frames(150);                                          /* 2.5 s */
    check(g_r.glow_add > 100, "glow images are drawn additively (draw mode 1): many quads");
    check(g_r.glow_nr > 40 && g_r.glow_rmin >= 25 && g_r.glow_rmin <= 80 && g_r.glow_rmax >= 100 && g_r.glow_rmax <= 130, "glow brightness (colour modulation) pulses between ~30 and ~128: seen min/max follow TileEngine.mWPBrightness");
    int distinct = 0;
    for (int i = 0; i < g_r.glow_nr; i++) { int d = 1; for (int j = 0; j < i; j++) if (g_r.glow_rvals[j] == g_r.glow_rvals[i]) d = 0; distinct += d; }
    check(distinct >= 20, "glow brightness takes many distinct values (a ramp, not a constant)");
    int up = 0, down = 0;
    for (int i = 1; i < g_r.glow_nr; i++) { if (g_r.glow_rvals[i] > g_r.glow_rvals[i - 1]) up++; else if (g_r.glow_rvals[i] < g_r.glow_rvals[i - 1]) down++; }
    check(up > 10 && down > 10, "glow brightness rises and falls within 2.5 s");
    check(g_r.spark_n > 20, "sparkle strips (WP_SPARKLE_*) are drawn for a valid word");
    check(g_r.spark_add == g_r.spark_n, "every sparkle is drawn additively");
    check(g_r.spark_fading > 10 && g_r.spark_alpha_min < 200, "sparkles fade: alpha below 255 reaches the draw call (min seen below 200)");
    check(g_r.spark_nsx >= 5 && g_r.spark_cw > 0, "sparkle cels advance: several different 14-cel strip cels drawn");
    int aligned = 1; for (int i = 0; i < g_r.spark_nsx; i++) if (g_r.spark_sx[i] % g_r.spark_cw) aligned = 0;
    check(aligned, "sparkle cels are whole strip cells (source x is a multiple of the cel width)");

    int f0, st0, nf; int ok = eng_attack_fx_state(&f0, &st0, &nf);
    check(ok && nf == 79, "the Attack glow PAM (fx_attackbutton.pam, 79 frames) exists once a word was valid");
    int prev = f0, wraps = 0, moves = 0, stopped_seen = 0;
    for (int i = 0; i < 6 * 60; i++) {                    /* 6 s: longer than one 3.95 s cycle */
        frames(1);
        int f, st; eng_attack_fx_state(&f, &st, &nf);
        if (f != prev) moves++;
        if (f < prev) wraps++;
        if (st) stopped_seen = 1;
        prev = f;
    }
    check(moves > 100 && wraps >= 1 && !stopped_seen, "the Attack glow keeps playing while the word is valid and repeats after its 79 frames");
    click(700, 200, 3); frames(30);                       /* right click: all tiles back, the word is gone */
    n = eng_battle_word(w, sizeof w, &v, &l);
    check(n == 0 && !l, "the word is cleared and the Attack button dims");
    int fa, sa; eng_attack_fx_state(&fa, &sa, &nf);
    frames(90);
    int fb; eng_attack_fx_state(&fb, &sa, &nf);
    check(fa == fb, "the Attack glow stands still while the button is dim");
    rec_reset(&g_r); g_r.on = 1; frames(60);
    check(g_r.glow_n == 0, "no word-power glow after the word is gone");

    printf("fxtest: %d passed, %d failed\n", g_pass, g_fail);
    canvas_free(&g_c);
    eng_shutdown();
    return g_fail ? 1 : 0;
}
