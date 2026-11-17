# The 100 Hz update schedule (src/engine/ticksched.c)

The battle updates at a fixed 100 Hz (docs/pam_natives.md); the screen runs at 60 Hz (Vita: 59.94 Hz). `eng_battle_update(dt)` decides how many updates each frame runs.

**Before:** a `double` accumulator: `acc += dt`, run `floor(acc / 0.01)`, subtract. On exact 1/60 s frames that gives 1,2,2 (it loses one update at the start
to rounding). With a measured clock, every frame's jitter moves where the 0.01 boundaries fall. With +-1.5 ms of jitter, 12.2% of 3-frame windows held 4 or 6
updates instead of 5 (tests/schedtest.c), i.e. 1,1 or 2,2,2 in a row: uneven motion.

**Now:** time in whole units of 1/300 s (lcm of 60 and 100): an update is 3 units, a 60 Hz frame 5.
- A frame time within 0.1 frame (1.7 ms) of a whole number of 60 Hz frames counts as exactly that many frames.
  At 60 Hz, at 59.94 Hz, with jitter and with whole-millisecond clocks (16, 17, 17 ms) the schedule is always 1,2,2,1,2,2, ...
- A frame that took two vsyncs owes 10 units: 3 updates, then the pattern goes on.
- Other frame times (144 Hz monitors, `build/battle`'s 0.02 s steps) are converted to units, and the fraction of a unit is carried over.
- Unchanged: at most 3 updates per frame (`BATTLE_MAX_TICKS`); the rest is dropped and nothing stays owed. `eng_battle_reset_clock` after loads.
- At 59.94 Hz the game runs 0.1% slower than real time, evenly, instead of dropping an update every ~17 s.

**Tests:** `tests/schedtest.c` (in `make test`, no game data): the exact pattern for 600,000 frames at 60 Hz, with jitter, at 59.94 Hz and with millisecond clocks;
double frames; 0.02 s steps; 144 Hz totals; the cap and the drop; bad frame times; reset.
**Vita (not run yet):** the `battle ticks:` log line now says how many frames were on the 60 Hz grid. TODO(verify): nearly all of them, when the frame fits in its vsync.
