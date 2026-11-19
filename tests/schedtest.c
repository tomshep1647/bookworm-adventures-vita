/* schedtest.c - the 100 Hz update schedule over display frames (src/engine/ticksched.c, docs/ticks.md). No game data needed.
 * Exit status = number of failed checks. */
#include "ticksched.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int pass, fail;
static void check(int ok, const char *what) { if (ok) pass++; else { fail++; printf("FAIL %s\n", what); } }
static unsigned long long rng = 0x9E3779B97F4A7C15ull;
static double urand(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (double)(rng >> 11) / 9007199254740992.0; }

/* the accumulator this replaces (battle.inc before this change), for comparison */
static int old_advance(double *acc, double dt) {
    *acc += dt; int due = (int)(*acc / 0.01), run = due > 3 ? 3 : due;
    if (due > run) *acc = 0; else *acc -= run * 0.01;
    return run;
}

/* frames with the given frame times: 1 if every frame ran exactly the 1,2,2 pattern of a clean 60 Hz clock */
static int pattern_ok(const double *dts, int n, unsigned long *ticks_out) {
    TickSched s; memset(&s, 0, sizeof s);
    static const int want[3] = {1, 2, 2};
    int ok = 1;
    for (int i = 0; i < n; i++) if (ticksched_advance(&s, dts[i], 3) != want[i % 3]) ok = 0;
    if (ticks_out) *ticks_out = s.ticks;
    return ok && s.dropped == 0;
}

#define N 600000
static double dts[N];

int main(void) {
    unsigned long t;
    for (int i = 0; i < N; i++) dts[i] = 1.0 / 60;
    check(pattern_ok(dts, N, &t) && t == N / 3 * 5, "exact 1/60 s frames: 1,2,2 every frame, 5 updates per 3 frames exactly");

    for (int i = 0; i < N; i++) dts[i] = 1.0 / 60 + (urand() - 0.5) * 0.003;     /* +-1.5 ms of jitter */
    check(pattern_ok(dts, N, &t) && t == N / 3 * 5, "60 Hz with +-1.5 ms jitter: the same schedule, frame for frame");
    {   /* the old accumulator under the same jitter: 3-frame windows (sliding) that do not hold exactly 5 updates. A clean 60 Hz schedule has none;
         * each one is an uneven step in motion (1,1 or 2,2,2 in a row). */
        int old_bad = 0, new_bad = 0, ro[3] = {0}, rn[3] = {0}; double acc = 0; TickSched s; memset(&s, 0, sizeof s);
        for (int i = 0; i < N; i++) {
            ro[i % 3] = old_advance(&acc, dts[i]); rn[i % 3] = ticksched_advance(&s, dts[i], 3);
            if (i >= 2) { if (ro[0] + ro[1] + ro[2] != 5) old_bad++; if (rn[0] + rn[1] + rn[2] != 5) new_bad++; }
        }
        printf("schedtest: 60 Hz with +-1.5 ms jitter, 3-frame windows without exactly 5 updates: old float accumulator %d of %d (%.1f%%), now %d\n", old_bad, N - 2, 100.0 * old_bad / (N - 2), new_bad);
        check(new_bad == 0, "jitter: every 3-frame window holds 5 updates"); }

    for (int i = 0; i < N; i++) dts[i] = (i % 3 == 0 ? 16 : 17) / 1000.0;            /* SDL_GetTicks: whole milliseconds */
    check(pattern_ok(dts, N, &t), "whole-millisecond frame times (16, 17, 17): the same schedule");

    for (int i = 0; i < N; i++) dts[i] = 1001.0 / 60000.0;                         /* 59.94 Hz */
    check(pattern_ok(dts, N, &t), "59.94 Hz: the same schedule (the game runs 0.1% slow, evenly)");

    {   TickSched s; memset(&s, 0, sizeof s);
        int a = ticksched_advance(&s, 2.0 / 60, 3), b = ticksched_advance(&s, 1.0 / 60, 3);
        check(a == 3 && b == 2 && s.units == 0, "a frame that took two vsyncs: 3 updates, then 2 (10 + 5 units = 5 updates)"); }

    {   TickSched s; memset(&s, 0, sizeof s); int ok = 1;
        for (int i = 0; i < 1000000; i++) if (ticksched_advance(&s, 0.02, 3) != 2) ok = 0;
        check(ok && s.ticks == 2000000 && s.snapped == 0, "0.02 s steps (build/battle): 2 updates each, never snapped"); }

    {   TickSched s; memset(&s, 0, sizeof s);
        for (int i = 0; i < 144000; i++) ticksched_advance(&s, 1.0 / 144, 3);
        check(labs((long)s.ticks - 100000) <= 1, "144 Hz for 1000 s: 100000 updates (+-1)"); }

    {   TickSched s; memset(&s, 0, sizeof s);
        int r = ticksched_advance(&s, 0.25, 3);
        check(r == 3 && s.dropped == 22 && s.units == 0, "a 250 ms frame (15 frames, 25 updates owed): 3 updates, the other 22 dropped, nothing owed");
        r = ticksched_advance(&s, 1.0 / 60, 3);
        check(r == 1, "after a drop the schedule restarts at 1,2,2"); }

    {   TickSched s; memset(&s, 0, sizeof s);
        check(ticksched_advance(&s, -1, 3) == 0 && ticksched_advance(&s, NAN, 3) == 0 && ticksched_advance(&s, 0, 3) == 0 && s.units == 0, "negative, NaN and zero frame times add nothing");
        ticksched_advance(&s, 1.0 / 60, 3); ticksched_reset(&s);
        check(s.units == 0 && ticksched_advance(&s, 1.0 / 60, 3) == 1, "reset: nothing owed, the next frame runs 1"); }

    {   /* giveback: a frame that ran only 1 of its 2 updates runs the other in the next frame; nothing is lost, the 5-per-3-frames rate holds */
        TickSched s; memset(&s, 0, sizeof s); ticksched_reset(&s);
        int total = 0;
        for (int f = 0; f < 30; f++) {
            int run = ticksched_advance(&s, 1.0 / 60, 3);
            if (f == 10 && run > 1) { ticksched_giveback(&s, run - 1); run = 1; }
            total += run;
        }
        check(total == 50 && s.dropped == 0, "giveback: the deferred update runs in a later frame (50 updates in 30 frames, none dropped)");
    }
    printf("schedtest: %d passed, %d failed\n", pass, fail);
    return fail;
}
