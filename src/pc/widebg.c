/* widebg.c - widescreen scene preview (PC tool; docs/widescreen.md). Draws one arena scene (the sky image, the midground and foreground .pam at a stage
 * label) three times into one PNG: as the original (800 wide), plain-stretched to 1059, and spread to 1059 (props keep most of their width).
 * Usage: widebg DATAROOT OUT.png SKY MG.pam FG.pam LABEL [PROP_S [WIDE_PX]]
 *   SKY: the sky image's path under DATAROOT without extension (e.g. images/arenas/Book1/Sky), or - for none; MG/FG: names under images/pam/, or -.
 * Output goes to build/ (git-ignored: it is made from the game's art). */
#include "pam.h"
#include "canvas.h"
#include "image.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SW 800
#define SH 285
#define WW 1059

static PamAnim *load(const char *name, const char *label) {
    if (!name || !strcmp(name, "-")) return NULL;
    char rel[300], err[200];
    snprintf(rel, sizeof rel, "images/pam/%s", name);
    PamAnim *a = pam_anim_load(rel, NULL, NULL, err, sizeof err);
    if (!a) { fprintf(stderr, "%s: %s\n", rel, err); return NULL; }
    if (!pam_anim_play(a, label)) fprintf(stderr, "%s: no label %s (frame 0)\n", name, label);
    pam_anim_run(a, 1.0);           /* a second in: water and flames have moved off their first frame */
    return a;
}

/* one scene into the band at y0; wd NULL = the original */
static void scene(Canvas *c, CanvasPainter *cp, int y0, const Image *sky, PamAnim *mg, PamAnim *fg, const PamWiden *wd) {
    int w = wd ? WW : SW;
    canvas_set_clip(c, 0, y0, w, SH);
    if (sky) {
        if (wd) canvas_blit_scaled(c, sky, 0, 0, sky->w, sky->h, 0, y0, (int)(sky->w * wd->k + 0.5f), sky->h, NULL, 0);
        else canvas_blit(c, sky, 0, 0, sky->w, sky->h, 0, y0, NULL, 0);
    }
    PamAnim *layers[2] = {mg, fg};
    for (int i = 0; i < 2; i++) {
        if (!layers[i]) continue;
        if (wd) pam_anim_draw_widened(layers[i], &cp->base, 0, (float)y0, wd, NULL);
        else pam_anim_draw(layers[i], &cp->base, 0, (float)y0, NULL);
    }
    canvas_clear_clip(c);
}

int main(int argc, char **argv) {
    char err[200], warn[200];
    if (argc < 7) { fprintf(stderr, "usage: widebg DATAROOT OUT.png SKY MG.pam FG.pam LABEL [PROP_S [WIDE_PX]]\n"); return 2; }
    if (fs_mount(argv[1], err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    float k = (float)WW / SW;
    float prop_s = argc > 7 ? (float)atof(argv[7]) : 1.10f;
    float wide_px = argc > 8 ? (float)atof(argv[8]) : 500.0f;
    Image sky; int have_sky = 0;
    if (strcmp(argv[3], "-") != 0) {
        if (img_load(&sky, argv[3], err, sizeof err, warn, sizeof warn) == 0) have_sky = 1;
        else fprintf(stderr, "%s: %s\n", argv[3], err);
    }
    PamAnim *mg = load(argv[4], argv[6]), *fg = load(argv[5], argv[6]);
    Canvas c;
    if (canvas_init(&c, WW, SH * 3 + 8) != 0) return 1;
    canvas_clear(&c, (Rgba){40, 40, 40, 255});
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    PamWiden plain = {k, k, 0, 0}, spread = {k, prop_s, wide_px, 0};
    scene(&c, &cp, 0, have_sky ? &sky : NULL, mg, fg, NULL);
    scene(&c, &cp, SH + 4, have_sky ? &sky : NULL, mg, fg, &plain);
    scene(&c, &cp, 2 * SH + 8, have_sky ? &sky : NULL, mg, fg, &spread);
    int rc = canvas_write_png(&c, argv[2]);
    if (rc != 0) fprintf(stderr, "%s: could not write\n", argv[2]);
    if (mg) pam_anim_free(mg);
    if (fg) pam_anim_free(fg);
    if (have_sky) img_free(&sky);
    canvas_free(&c);
    return rc != 0;
}
