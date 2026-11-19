/* painter.c - see painter.h */
#include "painter.h"
#include <stdio.h>
#include <string.h>

/* ---- canvas painter ---- */
static void cp_blit(Painter *p, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint) {
    (void)key;
    canvas_blit(((CanvasPainter *)p)->canvas, img, sx, sy, sw, sh, dx, dy, tint, CANVAS_NORMAL);
}
static void cp_fill(Painter *p, int x, int y, int w, int h, Rgba c) {
    canvas_fill_rect(((CanvasPainter *)p)->canvas, x, y, w, h, c, CANVAS_NORMAL);
}
static void cp_quad(Painter *p, const char *key, const Image *img, const GfxQuad *q) {
    (void)key;
    canvas_blit_quad(((CanvasPainter *)p)->canvas, img, q);
}
static void cp_clip(Painter *p, int x, int y, int w, int h) {
    Canvas *c = ((CanvasPainter *)p)->canvas;
    if (w > 0 && h > 0) canvas_set_clip(c, x, y, w, h); else canvas_clear_clip(c);
}
void canvas_painter_init(CanvasPainter *p, Canvas *c) { p->base.blit = cp_blit; p->base.fill = cp_fill; p->base.draw_quad = cp_quad; p->base.clip = cp_clip; p->canvas = c; }
