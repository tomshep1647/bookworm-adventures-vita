/* canvas.c - see canvas.h */
#include <math.h>
#include "canvas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int canvas_init(Canvas *c, int w, int h) {
    memset(c, 0, sizeof *c);
    c->px = (unsigned char *)calloc((size_t)w * (size_t)h, 4);
    if (!c->px) return -1;
    c->w = w; c->h = h;
    canvas_clear_clip(c);
    return 0;
}
void canvas_free(Canvas *c) { free(c->px); free(c->ops); memset(c, 0, sizeof *c); }
void canvas_set_deferrable(Canvas *c, int on) { if (!on) canvas_materialize(c); c->defer_ok = on; }
static CanvasOp *rec(Canvas *c, int kind) {
    if (c->nops == c->capops) {
        int nc = c->capops ? c->capops * 2 : 64;
        CanvasOp *no = (CanvasOp *)realloc(c->ops, sizeof *no * (size_t)nc);
        if (!no) { canvas_materialize(c); return NULL; }              /* out of memory: draw at once */
        c->ops = no; c->capops = nc;
    }
    CanvasOp *o = &c->ops[c->nops++];
    memset(o, 0, sizeof *o);
    o->kind = kind; o->cx0 = c->cx0; o->cy0 = c->cy0; o->cx1 = c->cx1; o->cy1 = c->cy1;
    return o;
}
static void fill_px(Canvas *c, Rgba col) {
    size_t n = (size_t)c->w * (size_t)c->h;
    if (col.r == col.g && col.g == col.b && col.b == col.a) { memset(c->px, col.r, n * 4); return; }   /* transparent or white: one memset */
    unsigned char px[4] = {col.r, col.g, col.b, col.a};
    for (size_t i = 0; i < n; i++) memcpy(c->px + i * 4, px, 4);
}
void (*canvas_materialize_hook)(const Canvas *c);
void canvas_materialize(Canvas *c) {
    if (!c->deferred) return;
    if (canvas_materialize_hook) canvas_materialize_hook(c);
    c->deferred = 0;
    int k0 = c->cx0, k1 = c->cy0, k2 = c->cx1, k3 = c->cy1;
    fill_px(c, c->base);
    for (int i = 0; i < c->nops; i++) {
        const CanvasOp *o = &c->ops[i];
        c->cx0 = o->cx0; c->cy0 = o->cy0; c->cx1 = o->cx1; c->cy1 = o->cy1;
        if (o->kind == COP_FILL) canvas_fill_rect(c, o->dx, o->dy, o->dw, o->dh, o->col, CANVAS_NORMAL);
        else if (o->kind == COP_BLIT) canvas_blit_scaled(c, &o->img, o->sx, o->sy, o->sw, o->sh, o->dx, o->dy, o->dw, o->dh, o->has_tint ? &o->col : NULL, CANVAS_NORMAL);
        else canvas_blit_quad(c, &o->img, &o->q);
    }
    c->nops = 0;
    c->cx0 = k0; c->cy0 = k1; c->cx1 = k2; c->cy1 = k3;
}
void canvas_clear_clip(Canvas *c) { c->cx0 = 0; c->cy0 = 0; c->cx1 = c->w; c->cy1 = c->h; }
void canvas_set_clip(Canvas *c, int x, int y, int w, int h) {
    c->cx0 = x < 0 ? 0 : x; c->cy0 = y < 0 ? 0 : y;
    c->cx1 = x + w > c->w ? c->w : x + w; c->cy1 = y + h > c->h ? c->h : y + h;
    if (c->cx1 < c->cx0) c->cx1 = c->cx0;
    if (c->cy1 < c->cy0) c->cy1 = c->cy0;
}
void canvas_clear(Canvas *c, Rgba col) {
    if (c->defer_ok) { c->deferred = 1; c->nops = 0; c->base = col; return; }   /* a recording starts: no pixels written yet */
    fill_px(c, col);
}

/* src over dst; dst alpha is kept at least as opaque as before (the screen is opaque) */
static inline void blend(unsigned char *d, unsigned r, unsigned g, unsigned b, unsigned a, int mode) {
    if (a == 0) return;
    if (mode == CANVAS_ADDITIVE) {
        unsigned x;
        x = d[0] + r * a / 255; d[0] = (unsigned char)(x > 255 ? 255 : x);
        x = d[1] + g * a / 255; d[1] = (unsigned char)(x > 255 ? 255 : x);
        x = d[2] + b * a / 255; d[2] = (unsigned char)(x > 255 ? 255 : x);
        return;
    }
    if (a == 255) { d[0] = (unsigned char)r; d[1] = (unsigned char)g; d[2] = (unsigned char)b; d[3] = 255; return; }
    unsigned ia = 255 - a;
    d[0] = (unsigned char)((r * a + d[0] * ia + 127) / 255);
    d[1] = (unsigned char)((g * a + d[1] * ia + 127) / 255);
    d[2] = (unsigned char)((b * a + d[2] * ia + 127) / 255);
    d[3] = (unsigned char)(a + d[3] * ia / 255);
}

void canvas_fill_rect(Canvas *c, int x, int y, int w, int h, Rgba col, int mode) {
    if (c->deferred) {
        if (mode != CANVAS_NORMAL) canvas_materialize(c);
        else { CanvasOp *o = rec(c, COP_FILL); if (o) { o->dx = x; o->dy = y; o->dw = w; o->dh = h; o->col = col; return; } }
    }
    int x0 = x < c->cx0 ? c->cx0 : x, y0 = y < c->cy0 ? c->cy0 : y;
    int x1 = x + w > c->cx1 ? c->cx1 : x + w, y1 = y + h > c->cy1 ? c->cy1 : y + h;
    for (int j = y0; j < y1; j++)
        for (int i = x0; i < x1; i++) blend(c->px + ((size_t)j * c->w + i) * 4, col.r, col.g, col.b, col.a, mode);
}

void canvas_blit_scaled(Canvas *c, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh,
                        const Rgba *tint, int mode) {
    if (!img || !img->rgba || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || (tint && tint->a == 0)) return;
    if (c->deferred) {
        if (mode != CANVAS_NORMAL) canvas_materialize(c);
        else {
            CanvasOp *o = rec(c, COP_BLIT);
            if (o) { o->img = *img; o->sx = sx; o->sy = sy; o->sw = sw; o->sh = sh; o->dx = dx; o->dy = dy; o->dw = dw; o->dh = dh; o->has_tint = tint != NULL; if (tint) o->col = *tint; return; }
        }
    }
    /* clamp the source rect to the image */
    if (sx < 0 || sy < 0 || sx + sw > img->w || sy + sh > img->h) {
        if (sx < 0 || sy < 0 || sx >= img->w || sy >= img->h) return;
        if (sx + sw > img->w) sw = img->w - sx;
        if (sy + sh > img->h) sh = img->h - sy;
    }
    int x0 = dx < c->cx0 ? c->cx0 : dx, y0 = dy < c->cy0 ? c->cy0 : dy;
    int x1 = dx + dw > c->cx1 ? c->cx1 : dx + dw, y1 = dy + dh > c->cy1 ? c->cy1 : dy + dh;
    unsigned tr = tint ? tint->r : 255, tg = tint ? tint->g : 255, tb = tint ? tint->b : 255, ta = tint ? tint->a : 255;
    if (x0 >= x1) return;
    /* u = sx + (i - dx) * sw / dw, stepped (the Vita has no hardware divide: one division per pixel made this ~30x slower there than on PC).
     * Exact: the same integer quotient as the division, since i - dx >= 0. */
    const int uq = sw / dw, ur = sw % dw;
    const int k0 = x0 - dx, u0 = sx + (int)((long)k0 * sw / dw), r0 = (int)((long)k0 * sw % dw);
    for (int j = y0; j < y1; j++) {
        int v = sy + (int)((long)(j - dy) * sh / dh);
        const unsigned char *srow = img->rgba + (size_t)v * img->w * 4;
        unsigned char *drow = c->px + (size_t)j * c->w * 4;
        int u = u0, rem = r0;
        if (sw == dw) {                                   /* unscaled: u steps by 1 */
            for (int i = x0; i < x1; i++, u++) {
                const unsigned char *s = srow + (size_t)u * 4;
                unsigned a = s[3];
                if (tint) a = a * ta / 255;
                if (!a) continue;
                if (tint) blend(drow + (size_t)i * 4, s[0] * tr / 255, s[1] * tg / 255, s[2] * tb / 255, a, mode);
                else blend(drow + (size_t)i * 4, s[0], s[1], s[2], a, mode);
            }
            continue;
        }
        for (int i = x0; i < x1; i++, u += uq, rem += ur) {
            if (rem >= dw) { rem -= dw; u++; }
            const unsigned char *s = srow + (size_t)u * 4;
            unsigned a = s[3];
            if (tint) a = a * ta / 255;
            if (!a) continue;
            if (tint) blend(drow + (size_t)i * 4, s[0] * tr / 255, s[1] * tg / 255, s[2] * tb / 255, a, mode);
            else blend(drow + (size_t)i * 4, s[0], s[1], s[2], a, mode);
        }
    }
}

void canvas_blit(Canvas *c, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint, int mode) {
    canvas_blit_scaled(c, img, sx, sy, sw, sh, dx, dy, sw, sh, tint, mode);
}

void canvas_blit_quad(Canvas *c, const Image *img, const GfxQuad *q) {
    if (!img || !img->rgba || q->sw <= 0 || q->sh <= 0 || q->dw <= 0 || q->dh <= 0 || q->a == 0) return;   /* alpha 0 draws nothing (pam parts fading in/out) */
    if (c->deferred) {
        if (q->blend != GFX_BLEND_ALPHA) canvas_materialize(c);
        else { CanvasOp *o = rec(c, COP_QUAD); if (o) { o->img = *img; o->q = *q; return; } }
    }
    if (q->flip) {         /* mirrored source (the curtain): unrotated, sampled at pixel centres like the general path */
        int mode = q->blend == GFX_BLEND_ADD ? CANVAS_ADDITIVE : CANVAS_NORMAL;
        int x0 = (int)floorf(q->dx), x1 = (int)ceilf(q->dx + q->dw), y0 = (int)floorf(q->dy), y1 = (int)ceilf(q->dy + q->dh);
        if (x0 < c->cx0) x0 = c->cx0;
        if (y0 < c->cy0) y0 = c->cy0;
        if (x1 > c->cx1) x1 = c->cx1;
        if (y1 > c->cy1) y1 = c->cy1;
        const float kx = (float)q->sw / q->dw, ky = (float)q->sh / q->dh;
        for (int py = y0; py < y1; py++) {
            float uy = (float)py + 0.5f - q->dy;
            if (uy < 0 || uy >= q->dh) continue;
            int iv = (int)(uy * ky); if (iv >= q->sh) iv = q->sh - 1;
            int v = q->sy + (q->flip & GFX_FLIP_V ? q->sh - 1 - iv : iv);
            if (v < 0 || v >= img->h) continue;
            for (int px = x0; px < x1; px++) {
                float ux = (float)px + 0.5f - q->dx;
                if (ux < 0 || ux >= q->dw) continue;
                int iu = (int)(ux * kx); if (iu >= q->sw) iu = q->sw - 1;
                int u = q->sx + (q->flip & GFX_FLIP_H ? q->sw - 1 - iu : iu);
                if (u < 0 || u >= img->w) continue;
                const unsigned char *sp = img->rgba + ((size_t)v * (size_t)img->w + (size_t)u) * 4;
                unsigned a = q->a == 255 ? sp[3] : sp[3] * q->a / 255;
                if (!a) continue;
                unsigned char *d = c->px + ((size_t)py * (size_t)c->w + (size_t)px) * 4;
                blend(d, sp[0] * q->r / 255, sp[1] * q->g / 255, sp[2] * q->b / 255, a, mode);
            }
        }
        return;
    }
    float ca = cosf(q->angle), sa = sinf(q->angle);
    float pvx = q->dx + q->cx, pvy = q->dy + q->cy;
    float xs[4] = {q->dx, q->dx + q->dw, q->dx, q->dx + q->dw}, ys[4] = {q->dy, q->dy, q->dy + q->dh, q->dy + q->dh};
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (int i = 0; i < 4; i++) {
        float rx = pvx + (xs[i] - pvx) * ca - (ys[i] - pvy) * sa, ry = pvy + (xs[i] - pvx) * sa + (ys[i] - pvy) * ca;
        if (rx < minx) minx = rx;
        if (rx > maxx) maxx = rx;
        if (ry < miny) miny = ry;
        if (ry > maxy) maxy = ry;
    }
    int x0 = (int)floorf(minx), x1 = (int)ceilf(maxx), y0 = (int)floorf(miny), y1 = (int)ceilf(maxy);
    if (x0 < c->cx0) x0 = c->cx0;
    if (y0 < c->cy0) y0 = c->cy0;
    if (x1 > c->cx1) x1 = c->cx1;
    if (y1 > c->cy1) y1 = c->cy1;
    int mode = q->blend == GFX_BLEND_ADD ? CANVAS_ADDITIVE : CANVAS_NORMAL;
    /* the inverse rotation is affine in px: stepped per pixel, and the scale is a precomputed factor (no division per pixel: the Vita has no hardware
     * divide and VDIV is slow; this loop drew the arena cache in ~340 ms there). Rounding may differ from the per-pixel form in the last float bit. */
    const float kx = (float)q->sw / q->dw, ky = (float)q->sh / q->dh;
    const int full = q->r == 255 && q->g == 255 && q->b == 255;
    if (q->angle == 0) {   /* unrotated (most parts of a static arena): ca = 1 and sa = 0 exactly, so ux steps by exactly 1 and uy is constant per row; the
                            * pixels with 0 <= ux < dw are found once per row, and without horizontal scale u steps by 1 (the same values as the loop below) */
        for (int py = y0; py < y1; py++) {
            float rx = (float)x0 + 0.5f - pvx, ry = (float)py + 0.5f - pvy;
            float ux = pvx + rx * ca + ry * sa - q->dx, uy = pvy - rx * sa + ry * ca - q->dy;
            if (uy < 0 || uy >= q->dh) continue;
            int v = q->sy + (int)(uy * ky);
            if (v < 0 || v >= img->h) continue;
            int i = 0, n = x1 - x0;
            while (i < n && ux < 0) { ux += 1.0f; i++; }                  /* the same float steps as the general loop */
            const unsigned char *srow = img->rgba + (size_t)v * (size_t)img->w * 4;
            unsigned char *d = c->px + ((size_t)py * (size_t)c->w + (size_t)(x0 + i)) * 4;
            if (kx == 1.0f) {
                /* ux = ux_i + k exactly (whole steps from a value >= 0), so ux < dw holds for k < ceil(dw - ux_i); u = sx + (int)ux_i + k */
                int u = q->sx + (int)ux, end = i + (int)ceilf(q->dw - ux);
                if (end > n) end = n;
                if (u < 0) { d += 4 * -u; i += -u; u = 0; }                /* a negative u is skipped by the general loop as well */
                if (end - i > img->w - u) end = i + (img->w - u);
                for (; i < end; i++, u++, d += 4) {
                    const unsigned char *s = srow + (size_t)u * 4;
                    unsigned a = q->a == 255 ? s[3] : s[3] * q->a / 255;
                    if (!a) continue;
                    if (full) blend(d, s[0], s[1], s[2], a, mode);
                    else blend(d, s[0] * q->r / 255, s[1] * q->g / 255, s[2] * q->b / 255, a, mode);
                }
            } else {
                for (; i < n && ux < q->dw; i++, ux += 1.0f, d += 4) {
                    int u = q->sx + (int)(ux * kx);
                    if (u < 0 || u >= img->w) continue;
                    const unsigned char *s = srow + (size_t)u * 4;
                    unsigned a = q->a == 255 ? s[3] : s[3] * q->a / 255;
                    if (!a) continue;
                    if (full) blend(d, s[0], s[1], s[2], a, mode);
                    else blend(d, s[0] * q->r / 255, s[1] * q->g / 255, s[2] * q->b / 255, a, mode);
                }
            }
        }
        return;
    }
    for (int py = y0; py < y1; py++) {
        float rx = (float)x0 + 0.5f - pvx, ry = (float)py + 0.5f - pvy;
        float ux = pvx + rx * ca + ry * sa - q->dx, uy = pvy - rx * sa + ry * ca - q->dy;     /* inverse rotation at the row's first pixel */
        unsigned char *d = c->px + ((size_t)py * (size_t)c->w + (size_t)x0) * 4;
        for (int px = x0; px < x1; px++, ux += ca, uy -= sa, d += 4) {
            if (ux < 0 || uy < 0 || ux >= q->dw || uy >= q->dh) continue;
            int u = q->sx + (int)(ux * kx), v = q->sy + (int)(uy * ky);
            if (u < 0 || v < 0 || u >= img->w || v >= img->h) continue;
            const unsigned char *s = img->rgba + ((size_t)v * (size_t)img->w + (size_t)u) * 4;
            unsigned a = q->a == 255 ? s[3] : s[3] * q->a / 255;
            if (!a) continue;
            if (full) blend(d, s[0], s[1], s[2], a, mode);
            else blend(d, s[0] * q->r / 255, s[1] * q->g / 255, s[2] * q->b / 255, a, mode);
        }
    }
}

/* ---- PNG writer: RGB, filter 0, zlib stream of stored blocks ---- */
static unsigned long crc_table[256];
static void crc_init(void) {
    for (unsigned long n = 0; n < 256; n++) {
        unsigned long c = n;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crc_table[n] = c;
    }
}
static unsigned long crc(unsigned long c, const unsigned char *b, size_t n) {
    c ^= 0xFFFFFFFFUL;
    for (size_t i = 0; i < n; i++) c = crc_table[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}
static void be32(unsigned char *p, unsigned long v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static void chunk(FILE *f, const char *type, const unsigned char *data, size_t n) {
    unsigned char hdr[8];
    be32(hdr, (unsigned long)n); memcpy(hdr + 4, type, 4);
    fwrite(hdr, 1, 8, f);
    if (n) fwrite(data, 1, n, f);
    /* the CRC covers the type and the data */
    unsigned long c = crc(0, (const unsigned char *)type, 4);
    if (n) c = crc(c, data, n);
    unsigned char t[4];
    be32(t, c);
    fwrite(t, 1, 4, f);
}

int canvas_write_png(const Canvas *c, const char *path) {
    canvas_materialize((Canvas *)c);
    crc_init();
    size_t raw_n = (size_t)c->h * (1 + (size_t)c->w * 3);
    unsigned char *raw = (unsigned char *)malloc(raw_n);
    if (!raw) return -1;
    for (int y = 0; y < c->h; y++) {
        unsigned char *r = raw + (size_t)y * (1 + (size_t)c->w * 3);
        r[0] = 0;
        for (int x = 0; x < c->w; x++) memcpy(r + 1 + x * 3, c->px + ((size_t)y * c->w + x) * 4, 3);
    }
    size_t nblocks = (raw_n + 65534) / 65535;
    size_t z_n = 2 + raw_n + nblocks * 5 + 4;
    unsigned char *z = (unsigned char *)malloc(z_n);
    if (!z) { free(raw); return -1; }
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    unsigned long s1 = 1, s2 = 0;
    for (size_t i = 0; i < raw_n; i++) { s1 = (s1 + raw[i]) % 65521; s2 = (s2 + s1) % 65521; }
    for (size_t pos = 0; pos < raw_n; pos += 65535) {
        size_t n = raw_n - pos < 65535 ? raw_n - pos : 65535;
        z[o++] = pos + n == raw_n ? 1 : 0;
        z[o++] = (unsigned char)n; z[o++] = (unsigned char)(n >> 8);
        z[o++] = (unsigned char)~n; z[o++] = (unsigned char)(~n >> 8);
        memcpy(z + o, raw + pos, n); o += n;
    }
    be32(z + o, (s2 << 16) | s1); o += 4;
    FILE *f = fopen(path, "wb");
    if (!f) { free(raw); free(z); return -1; }
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    unsigned char ihdr[13];
    be32(ihdr, (unsigned long)c->w); be32(ihdr + 4, (unsigned long)c->h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, o);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw); free(z);
    return 0;
}
