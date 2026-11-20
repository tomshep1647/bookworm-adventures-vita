/* canvastest.c - deferred canvases (canvas.h): recording then materializing gives exactly the pixels of drawing at once, and replaying the
 * ops through a painter gives the same screen as drawing the rasterized canvas when the sources are opaque. No game data. Exit status = failures. */
#include "canvas.h"
#include "painter.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static unsigned g_r = 12345;
static int pick(int n) { g_r = g_r * 1103515245u + 12345u; return (int)((g_r >> 8) % (unsigned)n); }
static Image mkimg(int w, int h, int opaque) {
    Image im; im.w = w; im.h = h; im.rgba = (unsigned char *)malloc((size_t)w * h * 4);
    for (int i = 0; i < w * h * 4; i++) im.rgba[i] = (unsigned char)pick(256);
    if (opaque) for (int i = 0; i < w * h; i++) im.rgba[i * 4 + 3] = (unsigned char)(pick(3) ? 255 : 0);   /* opaque or fully transparent */
    return im;
}
/* one random draw on c (the same sequence for both canvases: the caller resets the generator) */
static int g_exact;     /* replay checks: only draws whose sampling cannot depend on the offset (no scale, no rotation) */
static void draw(Canvas *c, Image *imgs, int nimg, int opaque_only) {
    int k = pick(opaque_only ? 3 : 4);
    if (pick(5) == 0) canvas_set_clip(c, pick(60) - 10, pick(60) - 10, 20 + pick(80), 20 + pick(80)); else canvas_clear_clip(c);
    Image *im = &imgs[pick(nimg)];
    if (k == 0) { Rgba col = {(unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)(opaque_only ? 255 : pick(256))};
                  canvas_fill_rect(c, pick(100) - 20, pick(100) - 20, pick(60), pick(60), col, CANVAS_NORMAL); }
    else if (k == 1) { int sw = 1 + pick(im->w), sh = 1 + pick(im->h); Rgba t = {255, 255, 255, 255};
                       canvas_blit_scaled(c, im, pick(im->w - sw + 1), pick(im->h - sh + 1), sw, sh, pick(100) - 20, pick(100) - 20,
                                          pick(2) || g_exact ? sw : 1 + pick(90), pick(2) || g_exact ? sh : 1 + pick(90), opaque_only || pick(2) ? NULL : &t, CANVAS_NORMAL); }
    else if (k == 2) { GfxQuad q; memset(&q, 0, sizeof q);
                       q.sx = 0; q.sy = 0; q.sw = im->w; q.sh = im->h; q.dx = (float)(pick(100) - 20); q.dy = (float)(pick(100) - 20);
                       q.dw = (float)(pick(2) || g_exact ? im->w : 5 + pick(60)); q.dh = (float)(pick(2) || g_exact ? im->h : 5 + pick(60));
                       q.angle = pick(2) || g_exact ? 0.0f : (float)pick(628) / 100.0f; q.cx = q.dw / 2; q.cy = q.dh / 2;
                       q.r = q.g = q.b = 255; q.a = (unsigned char)(opaque_only ? 255 : pick(256)); q.blend = GFX_BLEND_ALPHA;
                       canvas_blit_quad(c, im, &q); }
    else { Rgba col = {(unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)pick(256)};   /* additive: forces materialize */
           canvas_fill_rect(c, pick(100), pick(100), pick(40), pick(40), col, CANVAS_ADDITIVE); }
}

int main(void) {
    int fails = 0, rounds = 400, worst = 0, worst3 = 0;
    Image imgs[4] = {mkimg(16, 16, 0), mkimg(40, 24, 0), mkimg(7, 33, 0), mkimg(64, 64, 0)};
    Image opq[3] = {mkimg(16, 16, 1), mkimg(30, 20, 1), mkimg(50, 40, 1)};
    unsigned saved = g_r; g_r = 777;      /* the block images come from their own sequence: sections 1 and 2 keep the draws they were tuned on */
    Image blk[3] = {mkimg(16, 16, 1), mkimg(32, 20, 1), mkimg(48, 40, 1)};      /* 4x4 blocks of one colour (section 3: a sampling shift of one pixel keeps the colour) */
    g_r = saved;
    for (int k = 0; k < 3; k++)
        for (int y = 0; y < blk[k].h; y++)
            for (int x = 0; x < blk[k].w; x++) memcpy(blk[k].rgba + ((size_t)y * blk[k].w + x) * 4, blk[k].rgba + ((size_t)(y & ~3) * blk[k].w + (x & ~3)) * 4, 4);
    for (int r = 0; r < rounds; r++) {
        /* 1. materialize == immediate, any sources, with additive draws mixed in */
        Canvas a, b;
        canvas_init(&a, 120, 100); canvas_init(&b, 120, 100);
        canvas_set_deferrable(&b, 1);
        Rgba base = {(unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)pick(256), (unsigned char)(pick(2) ? 0 : pick(256))};
        canvas_clear(&a, base); canvas_clear(&b, base);
        int n = 1 + pick(30); unsigned seed = g_r;
        for (int i = 0; i < n; i++) draw(&a, imgs, 4, 0);
        g_r = seed;
        for (int i = 0; i < n; i++) draw(&b, imgs, 4, 0);
        canvas_materialize(&b);
        if (memcmp(a.px, b.px, (size_t)120 * 100 * 4) != 0) { printf("FAIL round %d: deferred then materialized differs from immediate (%d draws)\n", r, n); fails++; }
        canvas_free(&a); canvas_free(&b);

        /* 2. replay == drawing the rasterized canvas, opaque sources, transparent base, at an integer offset onto a random screen */
        Canvas cv, s1, s2;
        canvas_init(&cv, 120, 100); canvas_init(&s1, 200, 160); canvas_init(&s2, 200, 160);
        canvas_set_deferrable(&cv, 1); canvas_clear(&cv, (Rgba){0, 0, 0, 0});
        for (int i = 0; i < 200 * 160 * 4; i++) s1.px[i] = s2.px[i] = (unsigned char)pick(256);
        n = 1 + pick(30); g_exact = r % 2 == 0;
        for (int i = 0; i < n; i++) draw(&cv, opq, 3, 1);
        int ox = pick(80), oy = pick(60), sx = pick(20), sy = pick(20), sw = 60 + pick(60), sh = 50 + pick(50);
        CanvasPainter cp; canvas_painter_init(&cp, &s2);
        if (!canvas_replay(&cv, &cp.base, sx, sy, sw, sh, ox, oy)) { printf("FAIL round %d: not replayed\n", r); fails++; }
        canvas_materialize(&cv);
        Image ci = {cv.w, cv.h, cv.px};
        canvas_blit(&s1, &ci, sx, sy, sw > cv.w - sx ? cv.w - sx : sw, sh > cv.h - sy ? cv.h - sy : sh, ox, oy, NULL, CANVAS_NORMAL);
        int diff = 0;
        for (int i = 0; i < 200 * 160; i++) if (memcmp(s1.px + i * 4, s2.px + i * 4, 4)) diff++;
        /* exact without scale/rotation; otherwise the replay samples scaled blits as quads (pixel centres, not corners) and rotated quads at a shifted origin: up to ~3% of pixels move by one (5% allowed) */
        if (g_exact ? diff != 0 : diff > 200 * 160 / 20) { printf("FAIL round %d: replay differs from the rasterized canvas in %d pixels (%d draws, %s)\n", r, diff, n, g_exact ? "exact" : "scaled/rotated"); fails++; }
        if (!g_exact && diff > worst) worst = diff;
        canvas_free(&cv); canvas_free(&s1); canvas_free(&s2);
        /* 3. stretched replay (canvas_replay_scaled) == drawing the rasterized canvas stretched, unrotated opaque sources, the whole canvas: sampling twice
         *    (rasterize, then stretch) and once (stretched ops) differ along edges only */
        if (g_exact) {
            static unsigned r3 = 4242; unsigned keep = g_r; g_r = r3;     /* its own random sequence (sections 1 and 2 keep theirs) */
            Canvas sv, t1, t2;
            canvas_init(&sv, 120, 100); canvas_init(&t1, 200, 160); canvas_init(&t2, 200, 160);
            canvas_set_deferrable(&sv, 1); canvas_clear(&sv, (Rgba){0, 0, 0, 0});
            for (int i = 0; i < 200 * 160 * 4; i++) t1.px[i] = t2.px[i] = (unsigned char)pick(256);
            n = 1 + pick(20);
            for (int i = 0; i < n; i++) draw(&sv, blk, 3, 1);
            int dw = 60 + pick(130), dh = 50 + pick(100), ddx = pick(30), ddy = pick(30);      /* scales 0.5..1.6 */
            CanvasPainter cp2; canvas_painter_init(&cp2, &t2);
            if (!canvas_replay_scaled(&sv, &cp2.base, 0, 0, 120, 100, ddx, ddy, dw, dh)) { printf("FAIL round %d: stretched replay refused (no rotation)\n", r); fails++; }
            canvas_materialize(&sv);
            Image si = {sv.w, sv.h, sv.px};
            canvas_blit_scaled(&t1, &si, 0, 0, 120, 100, ddx, ddy, dw, dh, NULL, CANVAS_NORMAL);
            /* every pixel of the replay must appear in the rasterized result within one source pixel (canvas_blit_scaled samples at pixel corners, quads at
             * pixel centres: a whole row or column can move by one source pixel, i.e. up to ceil(scale) screen pixels; nothing may be misplaced further) */
            int d3 = 0, rad = (int)ceil((double)(dw > 120 * dh / 100 ? dw / 120.0 : dh / 100.0)); if (rad < 1) rad = 1;
            for (int y = 0; y < 160; y++)
                for (int x = 0; x < 200; x++) {
                    const unsigned char *q2 = t2.px + ((size_t)y * 200 + x) * 4;
                    int ok = 0;
                    for (int yy = y - rad; yy <= y + rad && !ok; yy++)
                        for (int xx = x - rad; xx <= x + rad && !ok; xx++)
                            if (yy >= 0 && yy < 160 && xx >= 0 && xx < 200 && !memcmp(t1.px + ((size_t)yy * 200 + xx) * 4, q2, 4)) ok = 1;
                    if (!ok) d3++;
                }
            if (d3 > dw * dh * 8 / 100) {        /* edges of ops, clips and blocks: up to 6.1% on small downscaled targets (more edge per area) in 400 rounds when written; a misplaced op gives tens of percent */ printf("FAIL round %d: stretched replay: %d of %d pixels found nowhere within one source pixel of the rasterized result (%dx%d)\n", r, d3, dw * dh, dw, dh); fails++; }
            if (d3 * 1000 / (dw * dh) > worst3) worst3 = d3 * 1000 / (dw * dh);
            canvas_free(&sv); canvas_free(&t1); canvas_free(&t2);
            r3 = g_r; g_r = keep;
        }
        if (fails > 5) break;
    }
    printf("canvastest: %d rounds (materialize == immediate; replay == rasterized: exact without scale/rotation, otherwise at most %d of 32000 pixels differed;"
           " stretched replay: at most %d per mille of the stretched area not within one source pixel), %d failed\n", rounds, worst, worst3, fails);
    return fails;
}
