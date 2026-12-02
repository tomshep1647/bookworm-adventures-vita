/* gfx_sw.c - software backend for gfx.h, see gfx_sw.h */
#include "gfx_sw.h"
#include "gfx.h"
#include "gfx_util.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct GfxTexture { unsigned char *px; int w, h; };

static uint32_t *g_out;
static int g_ow, g_oh, g_opitch;
static int g_lw, g_lh;                 /* logical size */
static int g_cx, g_cy, g_cw, g_ch;     /* canvas rect in the output */
static void (*g_present)(void *, const uint32_t *);
static void *g_present_user;
static uint32_t blend(uint32_t d, unsigned r, unsigned g, unsigned b, unsigned a);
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
    gfxu_letterbox(g_ow, g_oh, lw, lh, &g_cx, &g_cy, &g_cw, &g_ch);
    return 0;
}
static int g_stretch;
void gfx_set_stretch(int percent) { g_stretch = percent > 0 ? percent : 0; if (g_lw > 0) gfxu_fit(g_stretch, g_ow, g_oh, g_lw, g_lh, &g_cx, &g_cy, &g_cw, &g_ch); }
int gfx_stretched(void) { return g_stretch; }
void gfx_shutdown(void) { g_out = NULL; }
void gfx_set_title(const char *title) { (void)title; }
const char *gfx_describe(void) { return "software backend (no GPU; PC test suite)"; }
static int g_clip;
void gfx_end_canvas(void) { g_clip = 0; }
void gfx_draw_screen(GfxTexture *t, int x, int y) {
    if (!t) return;
    for (int j = 0; j < t->h; j++) {
        int py = y + j;
        if (py < 0 || py >= g_oh) continue;
        uint32_t *row = g_out + (size_t)py * (size_t)g_opitch;
        for (int i = 0; i < t->w; i++) {
            int px = x + i;
            const unsigned char *p = t->px + ((size_t)j * (size_t)t->w + (size_t)i) * 4;
            if (px >= 0 && px < g_ow && p[3]) row[px] = blend(row[px], p[0], p[1], p[2], p[3]);
        }
    }
}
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
static int g_kx0, g_ky0, g_kx1, g_ky1;     /* gfx_set_clip, in output pixels */
void gfx_set_clip(int x, int y, int w, int h) {
    g_clip = w > 0 && h > 0;
    if (g_clip) { g_kx0 = mapx(x); g_ky0 = mapy(y); g_kx1 = mapx(x + w); g_ky1 = mapy(y + h); }
}
static void clip_out(int *x0, int *y0, int *x1, int *y1) {
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    if (*x1 > g_ow) *x1 = g_ow;
    if (*y1 > g_oh) *y1 = g_oh;
    if (!g_clip) return;
    if (*x0 < g_kx0) *x0 = g_kx0;
    if (*y0 < g_ky0) *y0 = g_ky0;
    if (*x1 > g_kx1) *x1 = g_kx1;
    if (*y1 > g_ky1) *y1 = g_ky1;
}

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
    clip_out(&x0, &y0, &x1, &y1);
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
    int cx0 = x0, cx1 = x1, cy0 = y0, cy1 = y1;
    clip_out(&cx0, &cy0, &cx1, &cy1);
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

/* ---- general quad: inverse-mapped, nearest, per output pixel ---- */
static uint32_t add_px(uint32_t d, unsigned r, unsigned g, unsigned b, unsigned a) {
    unsigned dr = d & 255, dg = (d >> 8) & 255, db = (d >> 16) & 255;
    dr += r * a / 255; dg += g * a / 255; db += b * a / 255;
    if (dr > 255) dr = 255;
    if (dg > 255) dg = 255;
    if (db > 255) db = 255;
    return 0xFF000000u | (db << 16) | (dg << 8) | dr;
}
void gfx_draw_quad(GfxTexture *t, const GfxQuad *q) {
    if (!t || q->sw <= 0 || q->sh <= 0 || q->dw <= 0 || q->dh <= 0 || !g_lw) return;
    float sxs = (float)g_cw / (float)g_lw, sys = (float)g_ch / (float)g_lh;     /* game -> output scale */
    float ca = cosf(q->angle), sa = sinf(q->angle);
    float pvx = q->dx + q->cx, pvy = q->dy + q->cy;                              /* pivot in game pixels */
    /* bounding box of the rotated rect in game pixels */
    float xs[4] = {q->dx, q->dx + q->dw, q->dx, q->dx + q->dw}, ys[4] = {q->dy, q->dy, q->dy + q->dh, q->dy + q->dh};
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int i = 0; i < 4; i++) {
        float rx = pvx + (xs[i] - pvx) * ca - (ys[i] - pvy) * sa, ry = pvy + (xs[i] - pvx) * sa + (ys[i] - pvy) * ca;
        if (rx < minx) minx = rx;
        if (rx > maxx) maxx = rx;
        if (ry < miny) miny = ry;
        if (ry > maxy) maxy = ry;
    }
    int x0 = g_cx + (int)floorf(minx * sxs), x1 = g_cx + (int)ceilf(maxx * sxs), y0 = g_cy + (int)floorf(miny * sys), y1 = g_cy + (int)ceilf(maxy * sys);
    clip_out(&x0, &y0, &x1, &y1);
    for (int py = y0; py < y1; py++) {
        uint32_t *row = g_out + (size_t)py * (size_t)g_opitch;
        for (int px = x0; px < x1; px++) {
            float gx = ((float)(px - g_cx) + 0.5f) / sxs, gy = ((float)(py - g_cy) + 0.5f) / sys;   /* pixel centre in game px */
            float rx = gx - pvx, ry = gy - pvy;
            float ux = pvx + rx * ca + ry * sa - q->dx, uy = pvy - rx * sa + ry * ca - q->dy;       /* inverse rotation */
            if (ux < 0 || uy < 0 || ux >= q->dw || uy >= q->dh) continue;
            int u = q->sx + (int)(ux * (float)q->sw / q->dw), v = q->sy + (int)(uy * (float)q->sh / q->dh);
            if (u < 0 || v < 0 || u >= t->w || v >= t->h) continue;
            const unsigned char *p = t->px + ((size_t)v * (size_t)t->w + (size_t)u) * 4;
            unsigned a = p[3] * q->a / 255, r = p[0] * q->r / 255, g = p[1] * q->g / 255, b = p[2] * q->b / 255;
            row[px] = q->blend == GFX_BLEND_ADD ? add_px(row[px], r, g, b, a) : blend(row[px], r, g, b, a);
        }
    }
}

/* ---- input ---- */
static GfxuQueue g_q;
static GfxuTouch g_touch;
static GfxTouchInfo g_tinfo;
void gfx_touch_info(GfxTouchInfo *out) { *out = g_tinfo; out->down = g_touch.down; }
int gfx_poll(GfxEvent *ev) { return gfxu_pop(&g_q, ev); }
void gfx_post_key(int key) { gfxu_push(&g_q, GFX_EV_KEY, key, 0, 0, 0); }
void gfx_post_quit(void) { gfxu_push(&g_q, GFX_EV_QUIT, 0, 0, 0, 0); }

int gfxsw_to_game(int sx, int sy, int *gx, int *gy) { return gfxu_to_game(sx, sy, g_cx, g_cy, g_cw, g_ch, g_lw, g_lh, gx, gy); }
void gfxsw_touch(int down, int px, int py) {
    int gx = -1, gy = -1;
    if (down) {
        int sx = (int)((long)(px - g_tminx) * g_ow / (g_tmaxx - g_tminx + 1));
        int sy = (int)((long)(py - g_tminy) * g_oh / (g_tmaxy - g_tminy + 1));
        gfxu_to_game_free(sx, sy, g_cx, g_cy, g_cw, g_ch, g_lw, g_lh, &gx, &gy);
        g_tinfo.nx = (float)(px - g_tminx) / (float)(g_tmaxx - g_tminx + 1); g_tinfo.ny = (float)(py - g_tminy) / (float)(g_tmaxy - g_tminy + 1);
        g_tinfo.sx = sx; g_tinfo.sy = sy; g_tinfo.gx = gx; g_tinfo.gy = gy;
    }
    gfxu_touch(&g_q, &g_touch, down, gx, gy);
}
void gfxsw_key(int key) { gfx_post_key(key); }
static char g_text[256]; static int g_text_len, g_text_on;
void gfx_text_input(int on) { g_text_len = 0; g_text[0] = 0; g_text_on = on; }
int gfx_text_take(char *out, int outsz) {
    int n = g_text_len < outsz - 1 ? g_text_len : outsz - 1;
    if (n < 0) n = 0;
    memcpy(out, g_text, (size_t)n); out[n] = 0; g_text_len = 0; g_text[0] = 0;
    return n;
}
void gfxsw_text(const char *utf8) {    /* typed text, as SDL_TEXTINPUT would bring it (only while text input is on) */
    size_t l = strlen(utf8);
    if (g_text_on && g_text_len + (int)l < (int)sizeof g_text) { memcpy(g_text + g_text_len, utf8, l); g_text_len += (int)l; g_text[g_text_len] = 0; }
}
void gfxsw_quit(void) { gfx_post_quit(); }
/* T47: no video in the software backend (the PC test app skips the cutscenes) */
GfxTexture *gfx_video_texture(int w, int h) { (void)w; (void)h; return NULL; }
void gfx_video_update(GfxTexture *t, const unsigned char *y, int ypitch, const unsigned char *uv, int uvpitch) { (void)t; (void)y; (void)ypitch; (void)uv; (void)uvpitch; }
