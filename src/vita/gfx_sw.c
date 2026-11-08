/* gfx_sw.c - software backend for gfx.h, see gfx_sw.h */
#include "gfx_sw.h"
#include "gfx.h"
#include <stdlib.h>
#include <string.h>

struct GfxTexture { unsigned char *px; int w, h; };

static uint32_t *g_out;
static int g_ow, g_oh, g_opitch;
static int g_lw, g_lh;                 /* logical size */
static int g_cx, g_cy, g_cw, g_ch;     /* canvas rect in the output */
static void (*g_present)(void *, const uint32_t *);
static void *g_present_user;
static int g_tminx = 0, g_tminy = 0, g_tmaxx = 1919, g_tmaxy = 1087;

void gfxsw_set_output(uint32_t *px, int w, int h, int pitch) { g_out = px; g_ow = w; g_oh = h; g_opitch = pitch; }
void gfxsw_set_present(void (*present)(void *, const uint32_t *), void *user) { g_present = present; g_present_user = user; }
void gfxsw_set_touch_range(int minx, int miny, int maxx, int maxy) {
    if (maxx > minx && maxy > miny) { g_tminx = minx; g_tminy = miny; g_tmaxx = maxx; g_tmaxy = maxy; }
}

int gfx_init(const char *title, int lw, int lh, int ww, int wh) {
    (void)title; (void)ww; (void)wh;
    if (!g_out || lw <= 0 || lh <= 0) return -1;
    g_lw = lw; g_lh = lh;
    /* fit inside the output keeping the aspect ratio */
    if ((long)g_ow * lh <= (long)g_oh * lw) { g_cw = g_ow; g_ch = (int)((long)lh * g_ow / lw); }
    else { g_ch = g_oh; g_cw = (int)((long)lw * g_oh / lh); }
    g_cx = (g_ow - g_cw) / 2; g_cy = (g_oh - g_ch) / 2;
    return 0;
}
void gfx_shutdown(void) { g_out = NULL; }
void gfx_set_title(const char *title) { (void)title; }
void gfxsw_canvas_rect(int *x, int *y, int *w, int *h) { *x = g_cx; *y = g_cy; *w = g_cw; *h = g_ch; }

GfxTexture *gfx_texture_create(int w, int h, const unsigned char *rgba) {
    GfxTexture *t = (GfxTexture *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    if (!t->px) { free(t); return NULL; }
    t->w = w; t->h = h;
    if (rgba) memcpy(t->px, rgba, (size_t)w * (size_t)h * 4);
    return t;
}
void gfx_texture_update(GfxTexture *t, const unsigned char *rgba) { if (t) memcpy(t->px, rgba, (size_t)t->w * (size_t)t->h * 4); }
void gfx_texture_destroy(GfxTexture *t) { if (t) { free(t->px); free(t); } }

/* logical -> output, rounding the edges so adjacent rects meet */
static int mapx(int x) { return g_cx + (int)((long)x * g_cw / g_lw); }
static int mapy(int y) { return g_cy + (int)((long)y * g_ch / g_lh); }

void gfx_clear(unsigned char r, unsigned char g, unsigned char b) {
    uint32_t c = 0xFF000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) | r;
    for (int y = 0; y < g_oh; y++) { uint32_t *row = g_out + (size_t)y * (size_t)g_opitch; for (int x = 0; x < g_ow; x++) row[x] = c; }
}
static uint32_t blend(uint32_t d, unsigned r, unsigned g, unsigned b, unsigned a) {
    if (a >= 255) return 0xFF000000u | (b << 16) | (g << 8) | r;
    unsigned dr = d & 255, dg = (d >> 8) & 255, db = (d >> 16) & 255, ia = 255 - a;
    return 0xFF000000u | (((db * ia + b * a) / 255) << 16) | (((dg * ia + g * a) / 255) << 8) | ((dr * ia + r * a) / 255);
}
void gfx_fill_rect(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    int x0 = mapx(x), y0 = mapy(y), x1 = mapx(x + w), y1 = mapy(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_ow) x1 = g_ow;
    if (y1 > g_oh) y1 = g_oh;
    for (int py = y0; py < y1; py++) {
        uint32_t *row = g_out + (size_t)py * (size_t)g_opitch;
        for (int px = x0; px < x1; px++) row[px] = blend(row[px], r, g, b, a);
    }
}
void gfx_draw(GfxTexture *t, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    if (!t || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    int x0 = mapx(dx), y0 = mapy(dy), x1 = mapx(dx + dw), y1 = mapy(dy + dh);
    int ow = x1 - x0, oh = y1 - y0;
    if (ow <= 0 || oh <= 0) return;
    int cx0 = x0 < 0 ? 0 : x0, cx1 = x1 > g_ow ? g_ow : x1, cy0 = y0 < 0 ? 0 : y0, cy1 = y1 > g_oh ? g_oh : y1;
    if (cx0 >= cx1 || cy0 >= cy1) return;
    static int *xs; static int xcap;       /* source column for each output column of this call */
    if (cx1 - cx0 > xcap) { free(xs); xcap = cx1 - cx0; xs = (int *)malloc(sizeof(int) * (size_t)xcap); if (!xs) { xcap = 0; return; } }
    for (int px = cx0; px < cx1; px++) {
        int u = sx + (int)(((long)(px - x0) * 2 + 1) * sw / ((long)ow * 2));   /* sample at the pixel centre */
        xs[px - cx0] = u < 0 ? 0 : u >= t->w ? t->w - 1 : u;
    }
    for (int py = cy0; py < cy1; py++) {
        int v = sy + (int)(((long)(py - y0) * 2 + 1) * sh / ((long)oh * 2));
        if (v < 0) v = 0;
        if (v >= t->h) v = t->h - 1;
        const unsigned char *src = t->px + (size_t)v * (size_t)t->w * 4;
        uint32_t *row = g_out + (size_t)py * (size_t)g_opitch;
        for (int px = cx0; px < cx1; px++) {
            const unsigned char *p = src + (size_t)xs[px - cx0] * 4;
            row[px] = p[3] == 255 ? (0xFF000000u | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0])
                                  : blend(row[px], p[0], p[1], p[2], p[3]);
        }
    }
}
void gfx_present(void) { if (g_present) g_present(g_present_user, g_out); }

/* ---- input ---- */
#define QN 64
static GfxEvent g_q[QN];
static int g_qh, g_qt;
static void push(int type, int key, int x, int y, int button) {
    int next = (g_qt + 1) % QN;
    if (next == g_qh) return;              /* full: drop (a frame polls many times over this) */
    GfxEvent e = {type, key, x, y, button};
    g_q[g_qt] = e; g_qt = next;
}
int gfx_poll(GfxEvent *ev) {
    if (g_qh == g_qt) { memset(ev, 0, sizeof *ev); return GFX_EV_NONE; }
    *ev = g_q[g_qh]; g_qh = (g_qh + 1) % QN;
    return ev->type;
}

int gfxsw_to_game(int sx, int sy, int *gx, int *gy) {
    int x = sx - g_cx, y = sy - g_cy;
    if (x < 0 || y < 0 || x >= g_cw || y >= g_ch) { *gx = -1; *gy = -1; return 0; }
    *gx = (int)((long)x * g_lw / g_cw);
    *gy = (int)((long)y * g_lh / g_ch);
    return 1;
}
void gfxsw_touch(int down, int px, int py) {
    static int was_down, lx = -1, ly = -1;
    if (down) {
        int sx = (int)((long)(px - g_tminx) * g_ow / (g_tmaxx - g_tminx + 1));
        int sy = (int)((long)(py - g_tminy) * g_oh / (g_tmaxy - g_tminy + 1));
        gfxsw_to_game(sx, sy, &lx, &ly);
        push(GFX_EV_MOUSE_MOVE, 0, lx, ly, 0);
        if (!was_down) push(GFX_EV_MOUSE_DOWN, 0, lx, ly, 1);
    } else if (was_down) {
        push(GFX_EV_MOUSE_UP, 0, lx, ly, 1);
        push(GFX_EV_MOUSE_MOVE, 0, -1, -1, 0);
    }
    was_down = down;
}
void gfxsw_key(int key) { push(GFX_EV_KEY, key, 0, 0, 0); }
void gfxsw_quit(void) { push(GFX_EV_QUIT, 0, 0, 0, 0); }
