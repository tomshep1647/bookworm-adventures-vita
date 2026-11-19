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

int canvas_replay(const Canvas *c, Painter *p, int sx, int sy, int sw, int sh, int dx, int dy) {
    if (!c->deferred) return 0;
    if (sx < 0) { dx -= sx; sw += sx; sx = 0; }
    if (sy < 0) { dy -= sy; sh += sy; sy = 0; }
    if (sx + sw > c->w) sw = c->w - sx;
    if (sy + sh > c->h) sh = c->h - sy;
    if (sw <= 0 || sh <= 0) return 1;
    int ox = dx - sx, oy = dy - sy;
    if (c->base.a) p->fill(p, dx, dy, sw, sh, c->base);
    char key[48];
    for (int i = 0; i < c->nops; i++) {
        const CanvasOp *o = &c->ops[i];
        int x0 = o->cx0 > sx ? o->cx0 : sx, y0 = o->cy0 > sy ? o->cy0 : sy;          /* the op's clip within the part drawn, in canvas pixels */
        int x1 = o->cx1 < sx + sw ? o->cx1 : sx + sw, y1 = o->cy1 < sy + sh ? o->cy1 : sy + sh;
        if (x1 <= x0 || y1 <= y0) continue;
        if (p->clip) p->clip(p, x0 + ox, y0 + oy, x1 - x0, y1 - y0);
        if (o->kind == COP_FILL) { p->fill(p, o->dx + ox, o->dy + oy, o->dw, o->dh, o->col); continue; }
        snprintf(key, sizeof key, "cvop:%p", (const void *)o->img.rgba);
        if (o->kind == COP_BLIT && o->dw == o->sw && o->dh == o->sh) { p->blit(p, key, &o->img, o->sx, o->sy, o->sw, o->sh, o->dx + ox, o->dy + oy, o->has_tint ? &o->col : NULL); continue; }
        GfxQuad q;
        if (o->kind == COP_QUAD) q = o->q;
        else {
            memset(&q, 0, sizeof q);
            q.sx = o->sx; q.sy = o->sy; q.sw = o->sw; q.sh = o->sh; q.dx = (float)o->dx; q.dy = (float)o->dy; q.dw = (float)o->dw; q.dh = (float)o->dh;
            q.r = o->has_tint ? o->col.r : 255; q.g = o->has_tint ? o->col.g : 255; q.b = o->has_tint ? o->col.b : 255; q.a = o->has_tint ? o->col.a : 255;
            q.blend = GFX_BLEND_ALPHA;
        }
        q.dx += (float)ox; q.dy += (float)oy;
        if (p->draw_quad) p->draw_quad(p, key, &o->img, &q);
    }
    if (p->clip) p->clip(p, 0, 0, 0, 0);
    return 1;
}
