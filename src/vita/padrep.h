/* padrep.h - D-pad / left-stick direction handling with key repeat (header-only, portable C99, tested on PC in tests/menuinput.c).
 * The app reads the pad each frame, builds a direction mask (padstick_update for the stick, plus the D-pad bits), and padrep_update returns the directions to fire now:
 * a press fires at once, then again after PADREP_DELAY s, then every PADREP_RATE s while held. */
#ifndef PADREP_H
#define PADREP_H
enum { PADREP_LEFT = 1, PADREP_RIGHT = 2, PADREP_UP = 4, PADREP_DOWN = 8 };
#define PADREP_DELAY 0.40
#define PADREP_RATE 0.12
/* Left stick (0..255 per axis, nominal centre 128). Real sticks rest off-centre, so the resting position is measured over the first
 * PADSTICK_CAL_S seconds (mean of the samples; a window whose samples spread more than PADSTICK_CAL_SPREAD, i.e. the stick was being moved, is
 * thrown away and measured again). Until then the stick gives no direction. Dead zone 0.35 of full travel (127) from the measured centre to
 * press, 0.25 to release (hysteresis), so a stick hovering at the edge does not flicker. The result is a direction mask for padrep_update,
 * which makes moves edge-triggered with a delayed repeat. */
#define PADSTICK_PRESS 44         /* 0.35 * 127 */
#define PADSTICK_RELEASE 32       /* 0.25 * 127 */
#define PADSTICK_CAL_S 0.5
#define PADSTICK_CAL_SPREAD 16

typedef struct { unsigned held; double next[4]; } PadRep;

typedef struct { int calibrated, n, cx, cy, minx, maxx, miny, maxy; long sx, sy; double t0; unsigned dirs; } PadStick;

#define PADSTICK_MAX_OFFSET 64    /* a resting position further than this from 128 is a held stick, not a drifting one */
static inline int abs_i(int v) { return v < 0 ? -v : v; }
static inline void padstick_restart(PadStick *s, double now) {
    s->n = 0; s->sx = s->sy = 0; s->minx = s->miny = 255; s->maxx = s->maxy = 0; s->t0 = now;
}
/* the direction mask for this sample; call every frame */
static inline unsigned padstick_update(PadStick *s, int lx, int ly, double now) {
    if (!s->calibrated) {
        if (s->n == 0) padstick_restart(s, now);
        s->n++; s->sx += lx; s->sy += ly;
        if (lx < s->minx) s->minx = lx;
        if (lx > s->maxx) s->maxx = lx;
        if (ly < s->miny) s->miny = ly;
        if (ly > s->maxy) s->maxy = ly;
        if (now - s->t0 >= PADSTICK_CAL_S) {
            if (s->maxx - s->minx > PADSTICK_CAL_SPREAD || s->maxy - s->miny > PADSTICK_CAL_SPREAD) padstick_restart(s, now);   /* it moved: measure again */
            else {
                int cx = (int)(s->sx / s->n), cy = (int)(s->sy / s->n);
                if (abs_i(cx - 128) > PADSTICK_MAX_OFFSET || abs_i(cy - 128) > PADSTICK_MAX_OFFSET) padstick_restart(s, now);   /* held at the edge, not resting */
                else { s->cx = cx; s->cy = cy; s->calibrated = 1; }
            }
        }
        return 0;
    }
    int dx = lx - s->cx, dy = ly - s->cy;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    int lim = s->dirs ? PADSTICK_RELEASE : PADSTICK_PRESS;       /* hysteresis: easier to stay pressed than to start */
    if (ax <= lim && ay <= lim) { s->dirs = 0; return 0; }
    /* the stronger axis wins, so a diagonal push does not fire two directions */
    unsigned d = ax >= ay ? (dx < 0 ? PADREP_LEFT : PADREP_RIGHT) : (dy < 0 ? PADREP_UP : PADREP_DOWN);
    if (!s->dirs && (ax >= ay ? ax : ay) <= PADSTICK_PRESS) { return 0; }
    s->dirs = d;
    return d;
}
static inline unsigned padrep_update(PadRep *r, unsigned mask, double now) {
    unsigned fire = 0;
    for (int i = 0; i < 4; i++) {
        unsigned bit = 1u << i;
        if (mask & bit) {
            if (!(r->held & bit)) { fire |= bit; r->next[i] = now + PADREP_DELAY; }
            else if (now >= r->next[i]) { fire |= bit; r->next[i] += PADREP_RATE; if (r->next[i] <= now) r->next[i] = now + PADREP_RATE; }
        }
    }
    r->held = mask;
    return fire;
}
#endif
