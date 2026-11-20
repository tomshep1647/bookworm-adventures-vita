/* canvas.h - software RGBA canvas: the engine draws here, a backend presents it (SDL window, Vita display, PNG file).
 * Portable C99, no dependencies. Pixels are bytes R G B A, not premultiplied, like Image.
 *
 * Blending follows SexyApp's two draw modes: normal (alpha blend) and additive. "Colorize" multiplies the source
 * pixel by the current colour (fonts are white glyphs tinted this way). TODO(verify): SexyApp's exact rounding.
 */
#ifndef CANVAS_H
#define CANVAS_H
#include "image.h"
#include "gfx.h"                 /* GfxQuad only */

typedef struct { unsigned char r, g, b, a; } Rgba;
/* a recorded draw (deferred canvases, see canvas_set_deferrable) */
enum { COP_FILL, COP_BLIT, COP_QUAD };
typedef struct {
    int kind;
    Image img;                       /* by value: the pixels must stay alive and unchanged until the canvas is materialized or replayed */
    int sx, sy, sw, sh, dx, dy, dw, dh, has_tint;
    Rgba col;                        /* fill colour, or the tint */
    GfxQuad q;
    int cx0, cy0, cx1, cy1;          /* the canvas clip when it was recorded */
} CanvasOp;
typedef struct {
    unsigned char *px;
    int w, h;
    int cx0, cy0, cx1, cy1;          /* clip rect, x0/y0 inclusive, x1/y1 exclusive */
    /* deferred drawing: a deferrable canvas starts recording at canvas_clear; normal-mode draws are kept as ops (no pixels written) until the
     * pixels are needed (canvas_materialize) or the ops are replayed through a GPU painter (canvas_replay in painter.h). Additive draws
     * materialize first. Not deferred: every call draws at once, as before. */
    int defer_ok, deferred;
    Rgba base;                       /* the clear colour the recording started from */
    CanvasOp *ops;
    int nops, capops;
} Canvas;

enum { CANVAS_NORMAL = 0, CANVAS_ADDITIVE = 1 };

int canvas_init(Canvas *c, int w, int h);
void canvas_free(Canvas *c);
void canvas_set_clip(Canvas *c, int x, int y, int w, int h);   /* intersected with the canvas */
void canvas_clear_clip(Canvas *c);
void canvas_clear(Canvas *c, Rgba color);
void canvas_fill_rect(Canvas *c, int x, int y, int w, int h, Rgba color, int mode);
/* draw a source rect of img with its top-left at dx,dy; tint multiplies the source (NULL = none) */
void canvas_blit(Canvas *c, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint, int mode);
/* same, stretched to dw x dh (nearest neighbour) */
void canvas_blit_scaled(Canvas *c, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh,
                        const Rgba *tint, int mode);
/* general quad, same geometry and blending as gfx_draw_quad (gfx.h): src rect into the dst rect, rotated by angle around the pivot,
 * nearest neighbour sampled at pixel centres; r,g,b multiply the texel, a multiplies alpha; GFX_BLEND_ADD = additive */
void canvas_blit_quad(Canvas *c, const Image *img, const GfxQuad *q);
/* deferred drawing (see Canvas). The caller must keep every source image's pixels alive and unchanged while recorded; draws whose source can
 * change (another canvas) must call canvas_materialize on the target first. */
void canvas_set_deferrable(Canvas *c, int on);
extern void (*canvas_materialize_hook)(const Canvas *c);   /* debugging: called when a recording canvas is rasterized (T3) */
void canvas_materialize(Canvas *c);        /* rasterize the recorded ops into px; the canvas stops recording until the next clear */
/* write an 8-bit RGB PNG (stored deflate blocks, no compression). Returns 0. */
int canvas_write_png(const Canvas *c, const char *path);

#endif
