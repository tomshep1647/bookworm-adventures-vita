/* gfx_util.h - small pieces both gfx backends share (header-only, portable C99): the letterbox rectangle, the
 * screen -> game coordinate mapping, and the event queue. */
#ifndef GFX_UTIL_H
#define GFX_UTIL_H
#include "gfx.h"
#include <string.h>

/* largest rect of aspect lw:lh that fits ow x oh, centred (integer pixels, rounded down).
 * 800x600 in 960x544 -> x 117, y 0, 725 x 544. */
static inline void gfxu_letterbox(int ow, int oh, int lw, int lh, int *x, int *y, int *w, int *h) {
    int cw, ch;
    if ((long)ow * lh <= (long)oh * lw) { cw = ow; ch = (int)((long)lh * ow / lw); }
    else { ch = oh; cw = (int)((long)lw * oh / lh); }
    *w = cw; *h = ch; *x = (ow - cw) / 2; *y = (oh - ch) / 2;
}
/* the canvas rect: letterboxed (4:3 with bars), or stretch = N > 0: the letterboxed width N percent wider, centred, at most the whole output (the owner's
 * Options "Widescreen", 2026-12-02: 15%, 800x600 -> 832x544 at x 64 on the Vita; the full 32% was "a bit much") */
static inline void gfxu_fit(int stretch, int ow, int oh, int lw, int lh, int *x, int *y, int *w, int *h) {
    gfxu_letterbox(ow, oh, lw, lh, x, y, w, h);
    if (stretch > 0) {
        int nw = (int)((long)*w * (100 + stretch) / 100) / 2 * 2;
        if (nw > ow) nw = ow;
        *w = nw; *x = (ow - nw) / 2;
    }
}
/* screen pixel -> game pixel through that rect; returns 0 and (-1,-1) outside the canvas */
static inline int gfxu_to_game(int sx, int sy, int cx, int cy, int cw, int ch, int lw, int lh, int *gx, int *gy) {
    int x = sx - cx, y = sy - cy;
    if (cw <= 0 || ch <= 0 || x < 0 || y < 0 || x >= cw || y >= ch) { *gx = -1; *gy = -1; return 0; }
    *gx = (int)((long)x * lw / cw);
    *gy = (int)((long)y * lh / ch);
    return 1;
}

/* same mapping without the canvas test: positions outside the canvas come out negative or >= lw/lh (floor division) */
static inline long gfxu_floordiv(long a, long b) { long q = a / b; return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q; }
static inline void gfxu_to_game_free(int sx, int sy, int cx, int cy, int cw, int ch, int lw, int lh, int *gx, int *gy) {
    if (cw <= 0 || ch <= 0) { *gx = *gy = GFX_TOUCH_NONE; return; }
    *gx = (int)gfxu_floordiv((long)(sx - cx) * lw, cw);
    *gy = (int)gfxu_floordiv((long)(sy - cy) * lh, ch);
}

/* a finger event (x,y = 0..1 over the whole screen, as SDL reports touch) -> screen pixel -> game pixel, unclamped. ow,oh = the SCREEN size
 * (960x544 on the Vita), never the canvas: the canvas rectangle is derived here from the screen and the logical size. */
static inline void gfxu_finger_to_game_fit(int stretch, float nx, float ny, int ow, int oh, int lw, int lh, int *sx, int *sy, int *gx, int *gy) {
    int cx, cy, cw, ch;
    gfxu_fit(stretch, ow, oh, lw, lh, &cx, &cy, &cw, &ch);
    *sx = (int)(nx * (float)ow); *sy = (int)(ny * (float)oh);
    gfxu_to_game_free(*sx, *sy, cx, cy, cw, ch, lw, lh, gx, gy);
}

static inline void gfxu_finger_to_game(float nx, float ny, int ow, int oh, int lw, int lh, int *sx, int *sy, int *gx, int *gy) {
    gfxu_finger_to_game_fit(0, nx, ny, ow, oh, lw, lh, sx, sy, gx, gy);
}

#define GFXU_QN 64
typedef struct { GfxEvent q[GFXU_QN]; int head, tail; } GfxuQueue;
static inline void gfxu_push(GfxuQueue *q, int type, int key, int x, int y, int button) {
    int next = (q->tail + 1) % GFXU_QN;
    if (next == q->head) return;           /* full: drop */
    GfxEvent e = {type, key, x, y, button, 0};
    q->q[q->tail] = e; q->tail = next;
}
static inline int gfxu_pop(GfxuQueue *q, GfxEvent *ev) {
    if (q->head == q->tail) { memset(ev, 0, sizeof *ev); return GFX_EV_NONE; }
    *ev = q->q[q->head]; q->head = (q->head + 1) % GFXU_QN;
    return ev->type;
}
static inline void gfxu_push_touch(GfxuQueue *q, int type, int x, int y) {
    int next = (q->tail + 1) % GFXU_QN;
    if (next == q->head) return;
    GfxEvent e = {type, 0, x, y, 1, 1};
    q->q[q->tail] = e; q->tail = next;
}
/* touch state machine: first finger only. Feed it down/move/up with the finger's (unclamped) game position. */
typedef struct { int down, lx, ly; } GfxuTouch;
static inline void gfxu_touch(GfxuQueue *q, GfxuTouch *t, int down, int gx, int gy) {
    if (down) {
        t->lx = gx; t->ly = gy;
        gfxu_push_touch(q, GFX_EV_MOUSE_MOVE, gx, gy);
        if (!t->down) gfxu_push_touch(q, GFX_EV_MOUSE_DOWN, gx, gy);
    } else if (t->down) {
        gfxu_push_touch(q, GFX_EV_MOUSE_UP, t->lx, t->ly);
        gfxu_push_touch(q, GFX_EV_MOUSE_MOVE, GFX_TOUCH_NONE, GFX_TOUCH_NONE);
    }
    t->down = down;
}
#endif
