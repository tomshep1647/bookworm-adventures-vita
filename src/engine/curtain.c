/* curtain.c - see curtain.h */
#include "curtain.h"
#include "engine.h"
#include "fs.h"
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NCEL 11
static Image g_cel[NCEL], g_banner, g_dialog, g_tip;    /* T39: the dialog box art and the tip line (rendered at close time) */
static char *g_tips; static int g_ntips, g_tipno; static const char *g_tipline[128]; static unsigned long g_tipseed;
static int g_loaded;
static CurtainState g_st = CURTAIN_OPEN;
static double g_t;              /* 0..1 through the current move */
static double g_clock;          /* seconds */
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
    const Image *b = eng_image("IMAGE_DIALOG_BANNER_LOADING", NULL, NULL), *w = eng_image("IMAGE_DIALOG", NULL, NULL);
    if (!a || cols != NCEL || !b || !w) return -1;
    int cw = a->w / NCEL;       /* one image per cel: the strip (4422 px) is wider than the Vita's largest texture (4096) */
    for (int i = 0; i < NCEL; i++) if (copy_img(&g_cel[i], a, i * cw, 0, cw, a->h) != 0) return -1;
    if (copy_img(&g_banner, b, 0, 0, b->w, b->h) != 0 || copy_img(&g_dialog, w, 0, 0, w->w, w->h) != 0) return -1;
    {   /* T39: the tip lines (the exe's strings, extracted into the overlay by tools/exe_loadtips.py; none: no line) */
        size_t n = 0; unsigned char *t = fs_read("properties/loadingtips.txt", &n);
        if (t) {
            g_tips = (char *)malloc(n + 1);         /* a terminated copy for strtok */
            if (g_tips) { memcpy(g_tips, t, n); g_tips[n] = 0; }
            free(t);
            if (!g_tips) n = 0;
            for (char *q = g_tips ? strtok(g_tips, "\r\n") : NULL; q && g_ntips < 128; q = strtok(NULL, "\r\n")) if (*q) g_tipline[g_ntips++] = q;
        }
        g_tipseed = (unsigned long)time(NULL);
    }
    g_loaded = 1;
    return 0;
}
void curtain_free(void) {
    for (int i = 0; i < NCEL; i++) { free(g_cel[i].rgba); g_cel[i].rgba = NULL; }
    free(g_banner.rgba); free(g_dialog.rgba); free(g_tip.rgba); g_banner.rgba = g_dialog.rgba = g_tip.rgba = NULL;
    free(g_tips); g_tips = NULL; g_ntips = 0;
    g_loaded = 0;
}
/* T39: one tip line, rendered now (the engine and its fonts are alive when a curtain starts closing; they may not be while it is closed: eng_restart) */
typedef struct { Image *dst; Rgba col; } TipCtx;
static void tip_blit(void *ctx, const Image *sh, int sx, int sy, int sw, int shh, int dx, int dy) {
    TipCtx *t = (TipCtx *)ctx;
    for (int y = 0; y < shh; y++) for (int x = 0; x < sw; x++) {
        int X = dx + x, Y = dy + y;
        if (X < 0 || Y < 0 || X >= t->dst->w || Y >= t->dst->h || sx + x >= sh->w || sy + y >= sh->h) continue;
        const unsigned char *s = sh->rgba + ((size_t)(sy + y) * sh->w + sx + x) * 4;
        unsigned char *d = t->dst->rgba + ((size_t)Y * t->dst->w + X) * 4;
        int a = s[3] * t->col.a / 255;
        if (a <= d[3]) continue;                   /* glyphs barely overlap: keep the stronger coverage */
        d[0] = (unsigned char)(s[0] * t->col.r / 255); d[1] = (unsigned char)(s[1] * t->col.g / 255); d[2] = (unsigned char)(s[2] * t->col.b / 255); d[3] = (unsigned char)a;
    }
}
static void tip_render(void) {
    free(g_tip.rgba); g_tip.rgba = NULL; g_tip.w = g_tip.h = 0;
    if (!g_ntips) return;
    const Font *f = eng_font("FONT_MEDIUM");
    if (!f) return;
    g_tipseed = g_tipseed * 1103515245u + 12345u;
    g_tipno = (int)((g_tipseed >> 16) % (unsigned long)g_ntips);
    const char *line = g_tipline[g_tipno];
    int w = font_string_width(f, line) + 4, h = font_height(f) + 4;
    g_tip.rgba = (unsigned char *)calloc((size_t)w * (size_t)h, 4);
    if (!g_tip.rgba) return;
    g_tip.w = w; g_tip.h = h;
    TipCtx t = {&g_tip, {26, 18, 8, 255}};
    font_draw(f, line, 2, 2 + font_ascent(f), tip_blit, &t);
}
void curtain_close(void) {
    if (g_st == CURTAIN_CLOSED || g_st == CURTAIN_CLOSING) return;
    if (g_loaded) tip_render();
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
static void nine(Painter *p, const Image *im, int x, int y, int w, int h) {   /* corners kept (cropped if the box is small), the middles stretched */
    int cw = im->w / 3, ch = im->h / 3, mw = im->w - 2 * cw, mh = im->h - 2 * ch;
    int top = ch < h / 2 ? ch : h / 2, bot = top, left = cw < w / 2 ? cw : w / 2, right = left;
    int sxs[3] = {0, cw, cw + mw}, sws[3] = {cw, mw, cw}, sys[3] = {0, ch, ch + mh}, shs[3] = {ch, mh, ch};
    int dxs[3] = {x, x + left, x + w - right}, dws[3] = {left, w - left - right, right}, dys[3] = {y, y + top, y + h - bot}, dhs[3] = {top, h - top - bot, bot};
    for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++) {
        GfxQuad q; memset(&q, 0, sizeof q);
        q.sx = sxs[c] + (c == 2 ? cw - dws[2] : 0); q.sy = sys[r] + (r == 2 ? ch - dhs[2] : 0);
        q.sw = c == 1 ? sws[1] : dws[c]; q.sh = r == 1 ? shs[1] : dhs[r];
        q.dx = (float)dxs[c]; q.dy = (float)dys[r]; q.dw = (float)dws[c]; q.dh = (float)dhs[r];
        q.r = q.g = q.b = q.a = 255; q.blend = GFX_BLEND_ALPHA;
        if (q.sw > 0 && q.sh > 0 && q.dw > 0 && q.dh > 0 && p->draw_quad) p->draw_quad(p, "curtain:dialog", im, &q);
    }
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
        /* T39: the loading dialog, measured on the owner's frame reference/native/loadingscreen.png: IMAGE_DIALOG nine-sliced (its ribbon over x 227..570
         * from y 212, the frame x 252..548 down to y 377), IMAGE_DIALOG_BANNER_LOADING centred at (398,235), a tip line centred at (397,297), the bar
         * x 294..504, y 310..330: red (255,0,0) over white, no frame. TODO(verify) the tip's font (FONT_MEDIUM) and how often the original changed it. */
        nine(p, &g_dialog, 213, 207, 375, 182);      /* the art has ~36 px of margin inside its corners at this size: the frame lands on x 252..548 */
        p->blit(p, "curtain:banner", &g_banner, 0, 0, g_banner.w, g_banner.h, 398 - g_banner.w / 2, 235 - g_banner.h / 2, NULL);
        if (g_tip.rgba) { char k[24]; snprintf(k, sizeof k, "curtain:tip:%d", g_tipno); p->blit(p, k, &g_tip, 0, 0, g_tip.w, g_tip.h, 397 - g_tip.w / 2, 297 - g_tip.h / 2, NULL); }   /* a key per line: the painter caches by key */
        int x = 294, y = 310, w = 210, h = 20, fill = (int)(w * g_prog + 0.5);
        p->fill(p, x, y, w, h, (Rgba){255, 255, 255, 255});
        if (fill > 0) p->fill(p, x, y, fill, h, (Rgba){255, 0, 0, 255});
    }
}
