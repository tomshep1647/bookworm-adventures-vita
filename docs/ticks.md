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
**Vita, build f44779c (owner's log):** "N of 60 frames on the 60 Hz grid" swung between 22 and 57 although the average frame was 16.68 ms (59.94 Hz).
A measurement artifact, two parts:
- *The clock was read at the wrong point.* `dt` was "now" at the start of the update minus the same point one frame earlier. Between the vblank and that point
  the loop runs the GC slice (up to 2 ms, only while a cycle is active), the log flush (7-19 ms every 5 s), input handling (a D-pad pick runs Lua), polling and the
  stat lines. Whenever that tail differed by more than 1.7 ms between two frames, both frames fell off the grid, even though the vblanks themselves were regular.
  GC cycles come and go, so the count swung with them.
- *Snapped frames are not what matters.* An unsnapped frame still adds its exact time (the fraction is carried), so most windows still held 5 updates; the
  count measured clock jitter, not uneven motion.

**Fix (menuapp.c):** the frame clock is now the time between the last two returns from `gfx_present` (it blocks on the vblank), so the work after present no
longer moves it. The `battle ticks:` line reports the frame-time spread (`dt min..max`), the snapped count, and the direct measure: sliding 3-frame windows
holding exactly 5 updates. TODO(verify) on the Vita: dt within a few tenths of a ms of 16.68, nearly all windows even. If present turns out not to block on the
vblank (SDL's GXM display queue), `sceDisplayGetVcount` would be the next clock to try.

**The 291 ms menu frame (f44779c log, frame 1509, ~34 s into the menu):** not explained by the code paths that run there. The menu runs no Lua (so no GC);
its images are decoded on first draw but are small (the over images take 0.4-0.7 ms each on PC, the 800x600 background 6 ms); the stat lines are written at
frame 1500, not 1509. Candidates left: a log write stalling on the card (the menu wrote each line synchronously, and SD cards can stall for hundreds of ms
on a write), a first-time texture upload, or the system. The menu now logs through the background writer (so a card stall cannot hold a frame) and every menu
frame over 50 ms gets a `slow menu frame` line splitting it into stat lines/log, pad poll, events, Lex update, paint (with texture uploads and their time),
compose and present. TODO(verify): the next log names the part, or shows no slow frame at all.

## Very slow updates (T3, 2026-11-19)
When one update takes longer than 25 ms (the stage change's EndBattle: ~48 ms on the Vita), the frame stops there and gives the rest of its
updates back to the schedule (`ticksched_giveback`): they run in the next frames within the usual cap of 3, so no game time is lost; only the
frame that was already slow is not made slower. Test: tests/schedtest.c ("giveback").
