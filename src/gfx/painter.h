/* painter.h - what the screens draw with. Two implementations behind one small interface:
 *   canvas painter: software, into a Canvas (PNG screenshots, the native-screenshot diff, tests);
 *   gfx painter:    GPU path through gfx.h: each image is uploaded once as an RGBA texture (the mask is already folded
 *                   into alpha by the image loader) and drawn as a quad. Textures live in a cache keyed by image id with
 *                   a per-scene memory budget.
 * A draw names the image by a key (the resources.xml id, or "font:ID:layer" for a font sheet) and passes the decoded
 * Image too: the software painter blits it, the GPU painter only reads it on a cache miss (upload). Portable C99. */
#ifndef PAINTER_H
#define PAINTER_H
#include "canvas.h"
#include "gfx.h"

typedef struct Painter Painter;
struct Painter {
    /* draw the sx,sy,sw,sh part of img with its top-left at dx,dy; tint multiplies the texels (NULL = none) */
    void (*blit)(Painter *p, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint);
    void (*fill)(Painter *p, int x, int y, int w, int h, Rgba c);
    /* (named draw_quad: newlib on the Vita #defines `quad`) scaled/rotated/tinted/additive quad (the .pam animations); the canvas painter does it in software, the GPU painter through gfx_draw_quad */
    void (*draw_quad)(Painter *p, const char *key, const Image *img, const GfxQuad *q);
    /* optional (NULL = no clipping): clip everything drawn after it to x,y,w,h; w <= 0 turns it off */
    void (*clip)(Painter *p, int x, int y, int w, int h);
};

typedef struct { Painter base; Canvas *canvas; } CanvasPainter;
void canvas_painter_init(CanvasPainter *p, Canvas *c);
/* Draw the sx,sy,sw,sh part of a deferred canvas (canvas.h) at dx,dy by replaying its recorded ops through p, instead of uploading its pixels.
 * Returns 0 (nothing drawn) if c is not deferred. Each op keeps its recorded clip, intersected with the destination rect; the painter's clip is
 * off afterwards. Source images get the texture key "cvop:<pixel address>". Differences from drawing the rasterized canvas: semi-transparent
 * pixels blend straight onto the screen instead of onto the canvas's transparent base first (the canvas darkens them), and filtering is the
 * painter's. TODO(verify) against the original. */
int canvas_replay(const Canvas *c, Painter *p, int sx, int sy, int sw, int sh, int dx, int dy);
int canvas_replay_scaled(const Canvas *c, Painter *p, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh);   /* stretched; 0 = not possible, draw from the pixels */

/* ---- GPU painter ---- */
#define PG_MAX_TEX 512
typedef struct {
    char key[64];
    GfxTexture *tex;
    int w, h;
    unsigned long bytes, last_used;     /* last_used = frame number */
    char scene[24];
} PgEntry;
typedef struct {
    unsigned long textures, bytes, budget, peak_bytes;     /* resident now; budget of the current scene */
    unsigned long uploads, hits, evictions, over_budget;   /* over_budget: draws that had to exceed it (all textures in use) */
    double upload_ms;                                       /* time spent in uploads, needs pg_clock */
    char scene[24];
} PgStats;
typedef struct {
    Painter base;
    PgEntry e[PG_MAX_TEX];
    int n;
    char scene[24];
    unsigned long budget, bytes, peak, frame;
    unsigned long uploads, hits, evictions, over_budget;
    double upload_ms;
    double (*clock)(void);               /* optional, seconds */
} GfxPainter;
void gfx_painter_init(GfxPainter *p, double (*clock)(void));
void gfx_painter_free(GfxPainter *p);                        /* destroys every texture */
/* start a scene: textures of other scenes are destroyed, the budget applies from now on */
void gfx_painter_scene(GfxPainter *p, const char *name, unsigned long budget_bytes);
void gfx_painter_frame(GfxPainter *p);                       /* call once per frame (LRU clock) */
PgStats gfx_painter_stats(const GfxPainter *p);
/* GPU-only extras for the animations: draw a cached texture with scale, rotation and modulation */
void gfx_painter_quad(GfxPainter *p, const char *key, const Image *img, const GfxQuad *q);

#endif
