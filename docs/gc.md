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
