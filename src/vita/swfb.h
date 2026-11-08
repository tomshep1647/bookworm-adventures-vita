/* swfb.h - software drawing into a 32-bit framebuffer (portable C99).
 * Pixels are uint32 0xAABBGGRR, i.e. bytes R,G,B,A in memory: the Vita's SCE_DISPLAY_PIXELFORMAT_A8B8G8R8 and the
 * same byte order as Image.rgba. Used by the Vita test screen; the PC preview (make vita-preview) runs the same code. */
#ifndef SWFB_H
#define SWFB_H
#include <stdint.h>

typedef struct { uint32_t *px; int w, h, pitch; } Fb;   /* pitch in pixels */

#define FB_RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

void fb_fill(Fb *fb, int x, int y, int w, int h, uint32_t c);
void fb_checker(Fb *fb, int x, int y, int w, int h, int cell, uint32_t c0, uint32_t c1);
/* draw an RGBA image (not premultiplied) scaled (nearest) into the dst rect, alpha blended, clipped */
void fb_blit(Fb *fb, const unsigned char *rgba, int iw, int ih, int dx, int dy, int dw, int dh);
/* 8x8 debug font, scale 1..4; returns the x after the last glyph. Characters outside 32..126 print as '?'. */
int fb_text(Fb *fb, int x, int y, const char *s, uint32_t c, int scale);

#endif
