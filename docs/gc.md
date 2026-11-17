# Garbage collector trigger (src/vm/lvm.c)

## Policy (unchanged in substance, now measured)
Automatic collections are growth based. After each collection the next one is due when the accounted heap reaches
`pause`% of what survived, with a floor of `GC_MIN_THRESHOLD` (1 MB). Default pause is 200: the heap may double
between collections. The first collection is at `GC_FIRST_THRESHOLD` (4 MB), because before it there is no live
size to grow from. `collectgarbage("setpause", n)` changes the factor. Before the first collection it now leaves the
4 MB start alone; previously it reset the threshold to the 1 MB floor.

## The "3802 automatic collections" on the Vita were a printf bug, not the GC
- vmtest printed `heap: %zu KB ..., %zu KB ...; %lu automatic collections`.
- VitaSDK's newlib printf has no `%z`. An unknown conversion is printed as text ("zu") and consumes no argument.
  So `%lu` printed the first argument: the heap size in KB (about 3.7 MB live, peak about 4 MB).
- On PC the same run reports 1 automatic collection. All `%zu` are gone, and `make test` greps src/ and tests/ for
  any `%z` format.
- The real device numbers come from the next log, which now has a separate `gc:` line. TODO(verify) on the Vita.

## Counters
- `VMGCStats` now separates `automatic` (threshold-triggered) from `collections` (all, including
  `collectgarbage()` and `vm_gc_collect`).
- It also reports `peak` and the next `threshold`.
- If the host sets `vm_gc_clock`, it reports `seconds` and `longest`. The VM itself still has no clock dependency.

## Measurements (PC, x86-64, -O2, CPU time; the Vita will be several times slower)
Workloads:
- **Load:** all 621 scripts' main chunks in one VM. Live heap 3.6 MB.
- **Churn:** after the load, the game's own `DupTable` copies a 2000-entry table 2000 times and drops every copy.
  That is about 58 MB of garbage on top of the 3.6 MB live heap: steady allocation, like a running game.
  `vmtest ROOT LIST 2000 [pause]`.

| pause | load: automatic GCs | churn: automatic GCs | churn: time collecting / total | mean per GC | churn peak heap |
|------:|----:|----:|-------------------:|--------:|--------:|
| 110 | 1 | 167 | 86 ms / 158 ms (55%) | 0.52 ms | 4.1 MB |
| 150 | 1 | 34  | 23 ms / 97 ms (23%)  | 0.68 ms | 5.5 MB |
| **200** | **1** | **17** | **15 ms / 100 ms (15%)** | **0.9 ms** | **7.4 MB** |
| 300 | 1 | 8   | 9-11 ms / 96-107 ms (10%) | 1.1-1.4 ms | 11.0 MB |
| 400 | 1 | 5   | 7 ms / 95 ms (7%)    | 1.4 ms  | 14.7 MB |

Reading the table:
- The load phase needs one collection at any factor.
- Under churn, the factor trades collection count against peak memory.
- The cost of one collection follows the live heap (about 3.6 MB to mark), not the factor. So no factor shortens
  an individual pause.

**Decision: keep 200** (factor 2, Lua's own default):
- 17 collections per 58 MB of garbage, and a peak of about 2x the live heap. That is cheap on a Vita (about 365 MB
  of user RAM is listed as free).
- Higher factors save little total time but double or quadruple the peak.

What will matter on the device is the length of one pause, not the count. At 0.6-1 ms on PC, a full collection of
the 3.6 MB heap may take tens of ms on the Vita: a dropped frame when it happens mid-battle.

The VM check now runs the churn phase on the device (2000 rounds), so the log reports the real per-collection time.
If it is too long, the options in order are:
1. Collect at a quiet moment, e.g. between turns: `collectgarbage()` from the game loop.
2. An incremental collector, which is more work.

## Stress test
`make test-gc` (collection at every safepoint, ASan/UBSan/LSan) passes. It now also runs one churn round:
2002 collections with the full heap live, about 5 s extra, about 65 s total.

## Battle on the Vita, build 08659b7: diagnosis and fix (PC measurements; device numbers pending)
Owner's log: menu 60 fps, battle Lua update ~261 ms per frame (worst 272), draw 8.5 ms, frame ~275 ms, first battle frame 735 ms, 119 automatic collections (longest 37 ms, 4.4 s total).
- **Spiral.** `eng_battle_update` ran `floor(dt / 10 ms)` ticks with `dt` capped at 0.25 s: a 275 ms frame owed 25 ticks, 25 ticks of ~10 ms made the next frame 250+ ms. Not a loading accumulator (the clock was reset after load), a plain
  fixed-timestep catch-up. **Fix:** at most 3 ticks per frame, the rest of the owed time is dropped (`g_tick_acc = 0`), the clock is reset after the load and the preload. (The accumulator is now in whole 1/300 s units with 60 Hz frames snapped: docs/ticks.md.)
- **The real cost: one tick took ~10 ms.** Profile on PC (instruction counter plus a per-function timer, `build/battle --prof`): `Tile:Update` was 88% of a 0.272 ms tick with only 528 instructions per tick, so the time was in
  natives: the case-insensitive name fallback. Every write to `_G` (`gUpdateCnt`, once per tick) marked the lowercase index of `_G` dirty, and the next missed global read rebuilt it for ~3000 globals:
  **802 index rebuilds in 802 ticks, 0 successful finds**, allocating a table of thousands of entries each time (that is also where the 119 collections came from).
  **Fix:** (1) the index is marked dirty only when a *new* key is added, (2) `_G` uses the fallback only for names the scripts spell two ways (`spell_collides`; the evidence was exactly those names), other flagged tables keep it.
  Result on PC: 0.272 -> 0.027 ms per tick, 0 map builds, 30 s of game time with no automatic collection. Expected on the Vita (~37x slower than PC): ~1 ms per tick.
- **GC threshold:** next collection at `max(2 x live, live + headroom)`; the battle sets the headroom to 24 MB (`vm_gc_set_headroom`, default 0 so the PC suite keeps its numbers). One collection runs after the preload (scene change) while nothing is running.
  Collections "between turns" come with the turn logic (M5): `vm_gc_collect` from the main loop is safe there (all C-held values are in the registry).
- **Preload:** `eng_battle_preload` decodes and uploads the listed images (word-power glows, sparkles, buttons, tile base) and draws one full frame before the loop starts.
- **Log lines to read on the device:** `battle ticks:` (ticks per frame, dropped, cost per tick, icase map builds, gc), `lua profile` (top 10 by self time, one 60-frame window), `battle: preload took`, `preload:` lines.

## Pause versus headroom, frozen code, safe points (PC measurements from tests/soak.c; Vita pending)
Battle soak, 4.3 MB live (1.6 MB of it loaded code), ~3 KB of garbage per frame, no forced collections. "Headroom" = garbage allowed before the next collection:

| headroom | collections in 20,000 frames | longest pause | mean pause | total GC time |
|---:|---:|---:|---:|---:|
| 1-2 MB (the 2x rule gives ~4 MB) | 11 | 6.5-6.8 ms | 2.5 ms | 27 ms |
| 4 MB | 11 | 8.1 ms | 3.1 ms | 34 ms |
| 8 MB | 8 | 9.2 ms | 3.5 ms | 28 ms |
| 16 MB | 6 | 9.4 ms | 3.9 ms | 23 ms |
| 24 MB | 5 | 7.8 ms | 3.5 ms | 18 ms |

- A pause is about 2.4 ms of marking the live heap plus about 0.1-0.3 ms per MB of garbage freed. So a bigger headroom makes fewer but slightly longer pauses; total GC time falls.
  The Vita measured 37 ms for one collection (~10x the PC's 3.5 ms mean at that headroom), so expect ~25 ms at 4 MB of garbage and ~35 ms at 8 MB. Either way a pause is one to three dropped frames;
  the choice is how often (8 MB: about every 25 s at 3-5 KB per frame; 2 MB: every ~6 s at ~12 ms). TODO(verify) on the device.
- **Chosen:** collect at a safe point when the heap has grown 8 MB since the last collection (`EngSoftHeadroom`, `eng_gc_step()` called by the loop after present, so never in the middle of a tick).
  The VM's own threshold (live + 24 MB, `vm_gc_set_headroom`) stays as a backstop. The log line `battle live:` and the worst-frame line (cause `gc`) show the real pause.
- **Frozen code (`vm_gc_freeze`, called after the preload):** protos (code, constants, line info) and their strings move to a permanent list that marking and sweeping skip; protos only point at strings and child
  protos, so nothing can hide from the collector. 1.6 MB of the 4.3 MB live heap. Effect on PC: mean pause 3.7 -> 3.5 ms (-5%), because marking was never the main cost; the garbage's sweep is. Frozen bytes
  do not count towards the 2x growth rule. `make test` / `make test-gc` run the churn on frozen code (GC at every safepoint under ASan).
- Freezing the **tables** too is not safe without a write barrier (a frozen class table can be given a new object), so it is not done.

## Incremental collector (PC measurements; Vita pending)
Why: on the Vita (build 2c7fea8) one stop-the-world collection took 43 ms with almost no garbage and 111 ms at the 8 MB soft limit. Marking alone is far over a frame, so sweeping lazily would not have been enough.
- **Design** (lvm.c, "garbage collector"): tri-colour mark & sweep with two whites, as Lua 5.1. A cycle is mark (a few objects per step), one atomic step (roots again, flip the white),
  string sweep (64 buckets at a time), object sweep (a few objects per step). Forward write barriers in `table_set` (key and value), `vm_setmeta`, SETUPVAL and when an upvalue closes.
  The stack, `rbuf` and open upvalues have no barrier; the atomic step marks them again. Objects made during the mark are white (freed by the same cycle if dead); `vm_str` revives a dead string it finds again.
- **Rule for C code (new):** never assign `t->meta` directly: `vm_setmeta(t, mt)`. All other table writes already go through `table_set`.
- **Who drives it:** `eng_gc_step()` between frames (after present). A cycle starts when the heap has grown `EngSoftHeadroom` (8 MB, unchanged) since the last one; each frame then gets one slice of
  `EngGcSlice` = 2 ms (`vm_gc_step(L, seconds)`: 64 work units, look at the clock, repeat). A slice is bounded by time, not by work, so a slower CPU gets more slices, not longer ones.
  What cannot be split: one chunk of 64 units plus the atomic step.
- **Unchanged:** `vm_gc_collect`, `collectgarbage()`, the freeze and the hard threshold (live + 24 MB, at a VM safepoint) are full stop-the-world collections. If a cycle is running they finish it and run a whole one.
- **Pause distribution, PC, 20,000 soak frames, 17 cycles, no forced collections** (`build/soak --soft --no-collect [--stw] [--slice-ms N]`):

| collector | pauses | longest | mean | total | <0.5 | 0.5-1 | 1-2 | 2-4 ms |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| stop-the-world at 8 MB (before) | 17 | 3.54 ms | 2.96 ms | 50 ms | 0 | 0 | 0 | 17 |
| incremental, 2 ms slice (chosen) | 43 | 2.05 ms | 1.64 ms | 71 ms | 1 | 8 | 8 | 26 (all 2.00-2.05) |
| incremental, 1 ms slice | 82 | 1.07 ms | 0.90 ms | 74 ms | 10 | 7 | 65 | 0 |
| incremental, 0.5 ms slice | 138 | 0.71 ms | 0.47 ms | 65 ms | 17 | 121 | 0 | 0 |

  Atomic step: 0.003-0.016 ms, 0 units drained in the soak (315 units, 0.7 ms under ASan with a collector step at every safepoint). Overshoot past the slice: 0.05-0.2 ms (one 64-unit chunk).
  Total collector time is 1.3-1.4x the stop-the-world total (the clock is read every chunk, and a cycle that spans frames also marks what was made meanwhile).
- **Expected on the Vita (projection, not measured):** the same 111 ms of work becomes ~55 slices of 2 ms over about one second, every ~27 s. A slice should be 2 ms plus one chunk; with the device 15-30x slower
  than this PC for collector work, a chunk is 1-4 ms, so slices of 3-6 ms. If the log shows slices over 8 ms, lower `GC_CHUNK` (lvm.c) or `EngGcSlice`. TODO(verify) with the log lines below.
- **Tests:** `make test-gc` now also builds vmtest, vmcall and the soak with `-DLVM_GC_STRESS_INC=7` (7 units of collector work at every safepoint, ASan/UBSan): 2902 cycles interleaved with 5000 soak frames,
  no use-after-free. The soak fails if a 2 ms slice takes more than 8 ms. The existing full-collection stress (`LVM_GC_STRESS`) is unchanged.
- **Found by that run:** `eng_battle_draw` kept a pointer into the Graphics slot array across script calls that can realloc it (fixed in its own commit).

## Which collections run, and the "4th collection" of the 2c7fea8 log
Every collection now leaves a record (`VMGCEvent`: cause, heap before/after, time, the Lua function running), and the Vita log gets one line each: `gc #N: <cause>, in file:line; heap A -> B KB, T ms`.
Reproduced on PC through the Vita loop (`build/vitamenu DATA --battle-debug`):
1. `collectgarbage()` in BookManager.lua:1018 (StartGame), 2. `collectgarbage()` in BattleEngine.lua:3109 (InitChapterStart), 3. the freeze after the preload.
- Those three are in every run before the first battle frame. None is "automatic": that counter only counts the VM's own hard threshold.
- **The 4th collection of the 2c7fea8 log was the 8 MB soft limit firing in `eng_gc_step`** (also not "automatic"). Nothing else in that build calls the collector. It went unexplained because the
  per-window log lines stop after 24 windows, and its time fits: 43 ms + 8 MB at 8.5 ms/MB = 111 ms (the "11 ms per MB" figure assumed it ran at the 10.1 MB exit heap; it ran at ~12 MB,
  and the heap then grew back to 10.1 MB by exit). Inferred from the code and the PC run; the device log itself was not available. TODO(verify): the next log shows `gc #4: incremental cycle ...`.
- Log lines to read on the device: `gc #N`, `battle: gc pauses between frames: N slices in M cycles, longest X ms ... <0.5 ms: a, 0.5-1 ms: b, ...` (also at exit).
