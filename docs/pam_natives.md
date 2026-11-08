# PopAnim natives: what the scripts call, what we do, and the evidence

Scripts: `scripts/PAMAnimator.luc` (every animation goes through it; `make pseudo` -> `build/pseudo/PAMAnimator.lua`), `Arena`, `StunEffect`, `StatsBook`,
`MiniGame` (their own `PAMListener`s). Code: `src/anim/pam.c` (instances) and `src/engine/engine.c` (natives). Tests: `tests/pamtest_c.c` (hand-built files),
`tests/pamnative.c` (natives on the real files), `tests/pamscripts.c` (the real PAMAnimator.luc), all in `make test` and `make test-gc`.
Everything below ran on PC only; nothing here has been seen on the Vita.

**Time.** One `UpdatePopAnim` = one game update = 1/100 s, advancing `fps/100` frames (mmlex 12 fps: a frame every 8.33 ticks, `idle` ends on tick 1400).
Evidence: SexyApp's default frame time is 10 ms (`mFrameTime = 10` in `~/refs/PopCapFramework`, concept only); the scripts' own timers agree (`WHITESCREEN` and
`SCREENRUMBLE` multiply seconds by 100 to get updates); 18 files declare 100 fps. Not seen on the device; if the game overrode the frame time this is wrong.

| script call | what we do | evidence (script/bytecode, exe strings, files) | tested in |
|---|---|---|---|
| `sexy.LoadPAMFile(file, cbStr, id)` (`PAMAnimator.LoadPAMFile`, `Init`) | load the .pam, parts' images eagerly; register under `id`; callback kept as a string | call site `PAMAnimator.lua:141`; ids start at 1000 (`PAM_ID_COUNT`) | pamnative, pamscripts |
| its errors | Lua errors: `No Pam file specified`, `PAM file callback must be a string, not a function pointer`, `Error loading PAM file: "%s". Reason given: %s`; duplicate id logs `WARNING: PAM Id already in use, intended?` and replaces | all four strings are in the exe | pamnative |
| `LoadPAMFile` of a `.txt` | mod file: `SetPamFile "x.pam"` (relative to the .txt) + `Remap "part" "image"` (image name replaced, `(add)` kept, every Remap must match a part) | 4 files in the pak, `StunEffect`/`FreezeEffect`/`PetrifyEffect`/`Charybdis` pass `images/pam/*_arena.txt`; exe: `PopAnim Mod File Error in`, `SetPamFile`; the remapped images exist in `images/pam/images` | pamtest_c, pamnative |
| `sexy.PlayPopAnim(label, id)` -> bool | jump to the label's frame, run from there; true if the label exists (any case), false and no change otherwise | `Play` returns it; `PAMAttackWrapper:SetupPreAttack` uses it to test for an optional `<name>done` label; scripts play `"EFFECT"` while the files say `effect` (so labels are case-insensitive) | pamtest_c, pamnative, pamscripts |
| `sexy.UpdatePopAnim(id)` | one tick | `PAMAnimator.Update` calls it once per update, skipped once `mDone` | pamnative (all 2301 labels on computed ticks) |
| events | on entering a frame (also the frame a Play jumps to): its commands in file order, then, if the frame has the stop flag, hold and `STOPPED`; synchronous inside the native that caused it. Callback `fn(id, command, parameter)`, name as a dotted string | `PAMListener(id, command, parameter)`; the listener upper-cases the command itself; 174 of 190 `offset` commands sit on label+stop frames and `OFFSET` is read from `mXOff` after `Play`, so entry delivery is needed (pamscripts reads `mXOff` right after `Play`) | pamtest_c, pamnative, pamscripts |
| `STOPPED` parameter | the label being played | the listener ignores it (uses `mPlayingFrame`), so not observable; TODO(verify) | pamtest_c |
| idle looping | **not a player rule**: `PAMListener` restarts `idle` (also `idlefear`, `walk`, `stunned`, `effectloop`, ...) when it gets `STOPPED`; `effect` continues into `effectloop` only if `GetPopAnimLabelFrame("effectloop") ~= -1` | bytecode of `PAMListener` | pamscripts (mmlex loops forever; effect with and without `effectloop`) |
| callbacks that call back | `Play`/`Reset`/`Delete` from inside a callback is safe (the operation in progress stops touching the anim); nesting deeper than 8 drops the event with a logged error | `PAMListener` itself calls `Play` from `STOPPED`; 174 label+stop frames make a replaying handler recurse | pamtest_c, pamnative |
| `sexy.ResetPopAnim(id)` | rewind to frame 0, playing, no events | `CreatureBaseClass` calls `Reset()` right before `Play(frame)` | pamtest_c |
| `sexy.GetPopAnimLabelFrame(label, id)` | frame index, -1 if missing, any case | the `== -1` test in `PAMListener` | pamnative |
| `sexy.GetPopAnimFile(id)` | the name given to `LoadPAMFile` | 3 call sites in `BattleEngine` | pamnative |
| `sexy.ChangePopAnimCallback(id, str)` | replace the callback string (a function is an error) | 4 cutscene call sites; same exe error string | pamnative |
| `sexy.SetPopAnimColor(id, {r,g,b,a})` | multiplier on every part, clamped 0..255 | `PAMAnimator.Update` fade; 17,283 colour records in the files use the same rule | pamtest_c |
| `sexy.DeletePopAnim(id)` | free, then call `PAMAnimator.AnimDeleted(id)` | the exe has the name `PAMAnimator.AnimDeleted`; it clears `mAnimMap[id]`; 9 call sites | pamnative, pamscripts (registry entry gone) |
| `sexy.ClonePAM(src, new, cbStr)` | same file, fresh state, new id | `PAMAnimator.Clone`. **Quirk:** it passes `self.mAnimID` and `p.mAnimID` (capital D), which nothing sets (`Init` sets `mAnimId`, `dis.py -f Clone`), so scripts hand it nil ids; we report `ClonePAM of unknown id` and do nothing. What the original did with them is unknown; callers: `Tile` overlays, the altar PAMs in `Book` | pamscripts (documents the quirk) |
| `sexy.DrawPopAnim(g, id, x, y)` | draw into the Graphics object's canvas (a created image), plus its translation; the screen target is not built yet | `PAMAnimator.Draw` | not tested through the natives (the quad drawing is: pamplayer_test) |
| `PAMAnimator.CleanUp`, `TimedMode.CleanupPAMs` | not called by us | names are in the exe (docs/engine_api.md); when the engine calls them is unknown | - |

## Rules settled by this step, and what stays open
- **Settled by the scripts/bytecode:** idle looping (script-driven), what `Play` returns, case-insensitive labels, commands carry their data to Lua as strings, stop = `STOPPED` on
  the main timeline, `Reset` before `Play`, `effect` -> `effectloop`, registry cleanup through `AnimDeleted`.
- **Settled by the files:** remove/append/change semantics (docs/pam.md Checkpoints 2-4; the C player matches the Python reference on all 269 files and 18+ pixel frames).
- **Still TODO(verify):** the 100 Hz tick on the device; synchronous delivery inside `PlayPopAnim` (needed for `OFFSET`, but a delivery at the next update would look the same for most
  scripts); end of the timeline without a stop (10 files; we hold the last frame and send `STOPPED`); sub-sprite stop frames (13, all on the sprite's last frame: we play once and hold,
  not observable from the scripts); the `STOPPED` parameter; the Clone nil-id quirk; what a never-played anim shows.
- **Not an event:** labels. No script receives one; they are only jump targets and lookups, so none is delivered.
