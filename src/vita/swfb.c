/* swfb.c - see swfb.h */
#include "swfb.h"

extern const unsigned char *font8x8_glyphs(void);   /* font8x8.c: 256 glyphs, 8 bytes each, bit 7 = leftmost */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void fb_fill(Fb *fb, int x, int y, int w, int h, uint32_t c) {
    int x0 = clampi(x, 0, fb->w), x1 = clampi(x + w, 0, fb->w), y0 = clampi(y, 0, fb->h), y1 = clampi(y + h, 0, fb->h);
    for (int j = y0; j < y1; j++) {
        uint32_t *row = fb->px + (long)j * fb->pitch;
        for (int i = x0; i < x1; i++) row[i] = c;
    }
}

void fb_checker(Fb *fb, int x, int y, int w, int h, int cell, uint32_t c0, uint32_t c1) {
    int x0 = clampi(x, 0, fb->w), x1 = clampi(x + w, 0, fb->w), y0 = clampi(y, 0, fb->h), y1 = clampi(y + h, 0, fb->h);
    for (int j = y0; j < y1; j++) {
        uint32_t *row = fb->px + (long)j * fb->pitch;
        for (int i = x0; i < x1; i++) row[i] = (((i - x) / cell + (j - y) / cell) & 1) ? c1 : c0;
    }
}

void fb_blit(Fb *fb, const unsigned char *rgba, int iw, int ih, int dx, int dy, int dw, int dh) {
    if (dw <= 0 || dh <= 0 || iw <= 0 || ih <= 0) return;
    int x0 = clampi(dx, 0, fb->w), x1 = clampi(dx + dw, 0, fb->w), y0 = clampi(dy, 0, fb->h), y1 = clampi(dy + dh, 0, fb->h);
    for (int j = y0; j < y1; j++) {
        int sy = (int)((long)(j - dy) * ih / dh);
        const unsigned char *srow = rgba + (long)sy * iw * 4;
        uint32_t *row = fb->px + (long)j * fb->pitch;
        for (int i = x0; i < x1; i++) {
            const unsigned char *s = srow + (long)((long)(i - dx) * iw / dw) * 4;
            unsigned a = s[3];
            if (a == 0) continue;
            if (a == 255) { row[i] = FB_RGB(s[0], s[1], s[2]); continue; }
            uint32_t d = row[i];
            unsigned r = (s[0] * a + (d & 0xFF) * (255 - a) + 127) / 255;
            unsigned g = (s[1] * a + ((d >> 8) & 0xFF) * (255 - a) + 127) / 255;
            unsigned b = (s[2] * a + ((d >> 16) & 0xFF) * (255 - a) + 127) / 255;
            row[i] = FB_RGB(r, g, b);
        }
    }
}

int fb_text(Fb *fb, int x, int y, const char *s, uint32_t c, int scale) {
    const unsigned char *font = font8x8_glyphs();
    if (scale < 1) scale = 1;
    for (; *s; s++, x += 8 * scale) {
        unsigned ch = (unsigned char)*s;
        if (ch < 32 || ch > 126) ch = '?';
        const unsigned char *g = font + ch * 8;
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b)) fb_fill(fb, x + b * scale, y + r * scale, scale, scale, c);
    }
    return x;
}
