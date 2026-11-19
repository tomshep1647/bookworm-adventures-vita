/* ticksched.h - the battle's fixed 100 Hz updates over display frames (docs/ticks.md). Portable C99, no dependencies.
 * Time is counted in whole units of 1/300 s (300 = lcm(60, 100)): one update is 3 units, one 60 Hz frame 5. A frame time within
 * TS_SNAP of a whole number of 60 Hz frames counts as exactly that many frames, so clock jitter cannot change the schedule: at 60 Hz
 * (and at the Vita's 59.94 Hz) the updates per frame are always 1, 2, 2, 1, 2, 2, ... Other frame times are converted to units, the
 * fraction of a unit carried to the next frame. */
#ifndef TICKSCHED_H
#define TICKSCHED_H

#define TS_UNITS 300           /* units per second */
#define TS_TICK 3              /* units per update (100 Hz) */
#define TS_FRAME 5             /* units per 60 Hz frame */
#define TS_SNAP 0.1            /* snap tolerance, in 60 Hz frames (1.7 ms) */

typedef struct { long units; double frac; unsigned long ticks, dropped, snapped, unsnapped; } TickSched;
void ticksched_reset(TickSched *s);                       /* units owed = 0 (after a load: nothing is owed) */
/* adds dt seconds; returns the updates to run now (0..max_ticks). If more were owed, the excess is dropped and nothing stays owed
 * (a slow frame must not make the next one slower). */
int ticksched_advance(TickSched *s, double dt, int max_ticks);
/* n of the updates ticksched_advance returned were not run (the frame stopped early after a very slow update): they are owed again and run in
 * the next frames, within the usual cap (T3: a 48 ms update plus the frame's second update and its draw made a 60 ms frame) */
void ticksched_giveback(TickSched *s, int n);
#endif
