/* ticksched.c - see ticksched.h */
#include "ticksched.h"
#include <math.h>
#include <string.h>

void ticksched_reset(TickSched *s) { s->units = 0; s->frac = 0; }

int ticksched_advance(TickSched *s, double dt, int max_ticks) {
    if (!(dt > 0)) dt = 0;                                    /* negative or NaN: no time passed */
    if (dt > 3600) dt = 3600;
    double fr = dt * 60.0, whole = floor(fr + 0.5);
    if (whole >= 1 && fabs(fr - whole) <= TS_SNAP) {           /* whole 60 Hz frames: exact */
        s->units += (long)whole * TS_FRAME;
        s->snapped++;
    } else {
        double u = dt * TS_UNITS + s->frac, w = floor(u + 1e-9);
        s->frac = u - w > 0 ? u - w : 0;
        s->units += (long)w;
        s->unsnapped++;
    }
    long due = s->units / TS_TICK;
    int run = due > max_ticks ? max_ticks : (int)due;
    if (due > run) { s->dropped += (unsigned long)(due - run); s->units = 0; s->frac = 0; }
    else s->units -= (long)run * TS_TICK;
    s->ticks += (unsigned long)run;
    return run;
}

void ticksched_giveback(TickSched *s, int n) {
    if (n <= 0) return;
    s->units += (long)n * TS_TICK;
    s->ticks -= (unsigned long)n;
}
