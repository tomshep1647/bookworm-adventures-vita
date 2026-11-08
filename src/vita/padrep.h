/* padrep.h - D-pad / left-stick direction handling with key repeat (header-only, portable C99, tested on PC in tests/menuinput.c).
 * The app reads the pad each frame, builds a direction mask (padrep_dirs), and padrep_update returns the directions to fire now:
 * a press fires at once, then again after PADREP_DELAY s, then every PADREP_RATE s while held. */
#ifndef PADREP_H
#define PADREP_H
enum { PADREP_LEFT = 1, PADREP_RIGHT = 2, PADREP_UP = 4, PADREP_DOWN = 8 };
#define PADREP_DELAY 0.40
#define PADREP_RATE 0.12
#define PADREP_DEAD 48            /* left stick: 0..255, centre ~128; further than this from the centre counts as a press */

typedef struct { unsigned held; double next[4]; } PadRep;

/* stick -> direction mask. The stronger axis wins, so a diagonal push does not fire two directions. */
static inline unsigned padrep_stick(int lx, int ly) {
    int dx = lx - 128, dy = ly - 128;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    if (ax <= PADREP_DEAD && ay <= PADREP_DEAD) return 0;
    if (ax >= ay) return dx < 0 ? PADREP_LEFT : PADREP_RIGHT;
    return dy < 0 ? PADREP_UP : PADREP_DOWN;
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
