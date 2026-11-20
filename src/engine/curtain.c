/* curtain.c - see curtain.h */
#include "curtain.h"
#include "engine.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NCEL 11
static Image g_cel[NCEL], g_banner, g_bar;
static int g_loaded;
static CurtainState g_st = CURTAIN_OPEN;
static double g_t;              /* 0..1 through the current move */
static double g_clock;          /* seconds, for the bar's stripes */
static int g_loading; static double g_prog;

static int copy_img(Image *dst, const Image *src, int sx, int sy, int w, int h) {
    dst->w = w; dst->h = h;
    dst->rgba = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!dst->rgba) return -1;
    for (int y = 0; y < h; y++) memcpy(dst->rgba + (size_t)y * w * 4, src->rgba + ((size_t)(sy + y) * src->w + sx) * 4, (size_t)w * 4);
    return 0;
}
int curtain_load(void) {
    if (g_loaded) return 0;
    int cols = 0, rows = 0;
    const Image *a = eng_image("IMAGE_CURTAIN_ANIM", &cols, &rows);
    const Image *b = eng_image("IMAGE_DIALOG_BANNER_LOADING", NULL, NULL), *w = eng_image("IMAGE_WAIT_BAR", NULL, NULL);
    if (!a || cols != NCEL || !b || !w) return -1;
    int cw = a->w / NCEL;       /* one image per cel: the strip (4422 px) is wider than the Vita's largest texture (4096) */
    for (int i = 0; i < NCEL; i++) if (copy_img(&g_cel[i], a, i * cw, 0, cw, a->h) != 0) return -1;
    if (copy_img(&g_banner, b, 0, 0, b->w, b->h) != 0 || copy_img(&g_bar, w, 0, 0, w->w, w->h) != 0) return -1;
    g_loaded = 1;
    return 0;
}
void curtain_free(void) {
    for (int i = 0; i < NCEL; i++) { free(g_cel[i].rgba); g_cel[i].rgba = NULL; }
    free(g_banner.rgba); free(g_bar.rgba); g_banner.rgba = g_bar.rgba = NULL;
    g_loaded = 0;
}
void curtain_close(void) {
    if (g_st == CURTAIN_CLOSED || g_st == CURTAIN_CLOSING) return;
    g_t = g_st == CURTAIN_OPENING ? 1 - g_t : 0;     /* reverses from where it is */
    g_st = CURTAIN_CLOSING;
}
void curtain_open(void) {
    if (g_st == CURTAIN_OPEN || g_st == CURTAIN_OPENING) return;
    g_t = g_st == CURTAIN_CLOSING ? 1 - g_t : 0;
    g_st = CURTAIN_OPENING;
    g_loading = 0;
}
void curtain_set_closed(void) { g_st = CURTAIN_CLOSED; g_t = 1; }
CurtainState curtain_state(void) { return g_st; }
void curtain_loading(int on, double progress) { g_loading = on; g_prog = progress < 0 ? 0 : progress > 1 ? 1 : progress; }
void curtain_tick(double dt) {
    g_clock += dt;
    if (g_st != CURTAIN_CLOSING && g_st != CURTAIN_OPENING) return;
    g_t += dt / CURTAIN_MOVE_S;
    if (g_t < 1) return;
    g_t = 1;
    g_st = g_st == CURTAIN_CLOSING ? CURTAIN_CLOSED : CURTAIN_OPEN;
}
void curtain_draw(Painter *p) {
    if (g_st == CURTAIN_OPEN || !g_loaded) return;
    /* cel 0 is closed, cel NCEL-1 almost open: closing walks NCEL-1 -> 0, opening 0 -> NCEL-1, then nothing */
    double t = g_st == CURTAIN_CLOSED ? 1 : g_st == CURTAIN_CLOSING ? g_t : 1 - g_t;
    int cel = (int)((1 - t) * NCEL); if (cel > NCEL - 1) cel = NCEL - 1; if (cel < 0) cel = 0;
    if (g_st == CURTAIN_OPENING && g_t >= 1) return;
    const Image *c = &g_cel[cel];
    char key[24]; snprintf(key, sizeof key, "curtain:%d", cel);
    /* the quarters: top-left as drawn, top-right mirrored, the bottom half mirrored vertically (the cord meets itself along the middle). 402x302 cels
     * on an 800x600 screen: the halves overlap by 2 pixels in the middle */
    for (int q = 0; q < 4; q++) {
        int fh = q & 1, fv = q >> 1;
        GfxQuad gq; memset(&gq, 0, sizeof gq);
        gq.sw = c->w; gq.sh = c->h; gq.dw = (float)c->w; gq.dh = (float)c->h;
        gq.dx = fh ? (float)(800 - c->w) : 0; gq.dy = fv ? (float)(600 - c->h) : 0;
        gq.r = gq.g = gq.b = gq.a = 255; gq.blend = GFX_BLEND_ALPHA;
        gq.flip = (fh ? GFX_FLIP_H : 0) | (fv ? GFX_FLIP_V : 0);
        if (q == 0) p->blit(p, key, c, 0, 0, c->w, c->h, 0, 0, NULL);
        else if (p->draw_quad) p->draw_quad(p, key, c, &gq);
    }
    if (g_st == CURTAIN_CLOSED && g_loading) {
        /* the loading banner over the cord and a striped bar under it that fills with the progress. TODO(verify): the original's layout (no
         * reference frame of the loaded state yet) */
        int bx = 400 - g_banner.w / 2, by = 300 - g_banner.h - 14;
        p->blit(p, "curtain:banner", &g_banner, 0, 0, g_banner.w, g_banner.h, bx, by, NULL);
        int w = 240, h = g_bar.h, x = 400 - w / 2, y = 318;
        p->fill(p, x - 3, y - 3, w + 6, h + 6, (Rgba){40, 20, 10, 255});
        p->fill(p, x - 1, y - 1, w + 2, h + 2, (Rgba){240, 200, 90, 255});
        p->fill(p, x, y, w, h, (Rgba){30, 15, 10, 255});
        int fill = (int)(w * g_prog + 0.5), off = (int)(g_clock * 24) % g_bar.w;     /* the stripes move */
        for (int xx = -off; xx < fill; xx += g_bar.w) {
            int sx = xx < 0 ? -xx : 0, dx = x + (xx < 0 ? 0 : xx), sw = g_bar.w - sx;
            if (dx + sw > x + fill) sw = x + fill - dx;
            if (sw > 0) p->blit(p, "curtain:bar", &g_bar, sx, 0, sw, h, dx, y, NULL);
        }
    }
}
