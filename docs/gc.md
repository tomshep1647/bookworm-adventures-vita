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
  fixed-timestep catch-up. **Fix:** at most 3 ticks per frame, the rest of the owed time is dropped (`g_tick_acc = 0`), the clock is reset after the load and the preload.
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
