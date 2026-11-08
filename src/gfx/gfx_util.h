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
/* screen pixel -> game pixel through that rect; returns 0 and (-1,-1) outside the canvas */
static inline int gfxu_to_game(int sx, int sy, int cx, int cy, int cw, int ch, int lw, int lh, int *gx, int *gy) {
    int x = sx - cx, y = sy - cy;
    if (cw <= 0 || ch <= 0 || x < 0 || y < 0 || x >= cw || y >= ch) { *gx = -1; *gy = -1; return 0; }
    *gx = (int)((long)x * lw / cw);
    *gy = (int)((long)y * lh / ch);
    return 1;
}

#define GFXU_QN 64
typedef struct { GfxEvent q[GFXU_QN]; int head, tail; } GfxuQueue;
static inline void gfxu_push(GfxuQueue *q, int type, int key, int x, int y, int button) {
    int next = (q->tail + 1) % GFXU_QN;
    if (next == q->head) return;           /* full: drop */
    GfxEvent e = {type, key, x, y, button};
    q->q[q->tail] = e; q->tail = next;
}
static inline int gfxu_pop(GfxuQueue *q, GfxEvent *ev) {
    if (q->head == q->tail) { memset(ev, 0, sizeof *ev); return GFX_EV_NONE; }
    *ev = q->q[q->head]; q->head = (q->head + 1) % GFXU_QN;
    return ev->type;
}
/* touch state machine: first finger only. Feed it down/move/up with the finger's game position. */
typedef struct { int down, lx, ly; } GfxuTouch;
static inline void gfxu_touch(GfxuQueue *q, GfxuTouch *t, int down, int gx, int gy) {
    if (down) {
        t->lx = gx; t->ly = gy;
        gfxu_push(q, GFX_EV_MOUSE_MOVE, 0, gx, gy, 0);
        if (!t->down) gfxu_push(q, GFX_EV_MOUSE_DOWN, 0, gx, gy, 1);
    } else if (t->down) {
        gfxu_push(q, GFX_EV_MOUSE_UP, 0, t->lx, t->ly, 1);
        gfxu_push(q, GFX_EV_MOUSE_MOVE, 0, -1, -1, 0);
    }
    t->down = down;
}
#endif
