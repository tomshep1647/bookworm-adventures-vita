# Cost creep and leaks in the battle loop (PC measurements; device numbers pending)

Owner's Vita log (build 3637b51): over ~1300 frames the tick cost went 1.4 -> 2.0 ms avg, icase fallback calls per window 2450 -> 4700, heap +4.9 KB per frame.

## What was measured (`build/soak`, tests/soak.c, PC, not the Vita)
20,000 frames at 60 fps of game time, a 240-frame cycle on the fixed board: spell B-U-D, Attack (82 presses), spell again, remove the 2nd
letter, random clicks, return all. Every 1000 frames: one forced collection, then the live counts.
- Lua tables 4023, closures 1748, strings 12444: **identical in every window** (also after 82 Attack presses).
- PAM instances: 49 live, 49 made, 0 deleted (no Clone/Delete traffic in the battle so far), Graphics slots 14, image slots 637, registry 24, linked objects 21.
- Live heap after a collection: 4298 KB in every window. Garbage between collections: ~3 KB per frame (that is the Vita's "+4.9 KB per frame": allocation, not a leak).
- Tick cost: 0.04-0.07 ms on PC, **no trend** (run-to-run noise is +-30%). icase fallback calls per 1000 frames: ~25,000-40,000, flat.
- **Conclusion:** the PC build does not accumulate anything. Whatever made the Vita's cost grow is not a live-object leak in the VM or the engine. Candidates that PC cannot show
  (the soak draws through the software painter, not the GPU painter): the GPU painter's textures and uploads, malloc fragmentation or cache behaviour on the Vita as garbage
  fills towards the collection threshold, and gameplay that differs from the script (more tiles in the word, more effects). The Vita log now has the numbers to tell these apart (below).
- Not covered: the enemy's turn and damage (M5, not built); only the player's side runs.

## Counters on the Vita (one set per 60-frame window, `battle live:` / `battle lists:` lines)
`pam` live/made/deleted, Lua tables/closures/strings (incremental, free), Graphics and image slots, registry size, linked objects, textures (count, KB, uploads, evictions),
safe-point collections (count, worst, total), frozen KB; `battle lists:` = the biggest array-like members of gBattleEngine/gLuaBoard/gTileEngine (particles, floating images, ...).
How to read them: if tables/closures/strings, slots, linked, pam or a list size rise steadily, that is a leak and the name says where. If they stay flat while tick cost rises, look at
`heap` (garbage fill), `textures`/`uploads` (GPU painter) and `icase` calls.

## PC soak in `make test`
`build/soak --frames 8000 --soft --quiet` (scripts/run_vmtest.sh) fails on growth of any live count (small allowances), the PAM Clone/Delete balance, the live heap after collection,
the icase calls per window (x1.5 + 500), or the tick cost (x2 + 0.02 ms; wall time is noisy). `make soak` runs the full 20,000 frames with the per-cycle table.
The script and the checks were extended later: see "The extended soak" below (the 240-frame B-U-D cycle described above is the old one).

## Vita log of build 2c7fea8: "10.1 MB at exit vs 3.98 MB after preload" and "tick 1.5 -> 2.4 ms after clicks"
Read from the code and reproduced on PC. The device log itself was not available here, only the owner's numbers; the two device checks are listed at the end.

**Verdict: neither a partial collection nor retained data. The exit figure was never collected.**
- Build 2c7fea8 has no exit collection. `log_gc_mem("at exit")` printed `vm_gc_bytes()` as it stood: live data plus all garbage since the last collection.
  The 3.98 MB figure is printed right after `vm_gc_freeze`, which starts with a full collection. The two numbers measure different things.
- There is no partial mode: `vm_gc_collect` is always a full stop-the-world mark and sweep. Frozen code (1.6 MB) is counted in both figures.
- With the 8 MB soft limit the heap is a sawtooth from live to live + 8 MB. PC, same loop without forced collections (`build/soak --soft --no-collect`):
  4.3 MB after each collection, up to 12.5 MB before the next, one collection per ~1150 frames. 10.1 MB is 6.1 MB into that ramp.
- The PC soak did not disagree: its 4298 KB was measured after a forced collection. Its new "before the collection" column shows 12.4 MB at the same moment.

**Tick cost: work done while a valid word is up, not accumulation.** Update cost per frame in VM instructions (exact, repeatable), cycle 2 -> cycle 17:

| phase | insn/frame | vs idle | garbage KB/frame (update + draw) |
|---|---:|---:|---:|
| idle board, nothing selected | 2699 -> 2692 | 1.0 | 5.1 |
| valid 3-tile word held | 3505 -> 3502 | 1.3 | 5.7 |
| valid 11-tile word held | 23534 -> 23586 | 8.7 | 7.1 |
| 12-tile row, not a word | 2691 -> 2699 | 1.0 | 5.7 |
| 16-tile row | 2692 -> 2697 | 1.0 | 5.1 |
| idle again after the clears | 2682 -> 2688 | 1.0 | 5.1 |

- Selected tiles alone cost nothing extra. A **valid** word turns on `mAllowWPDisplay`, and `Tile:Update` then runs every sparkle particle of every word tile each tick
  (`TileEngine:ValidWordSpelled`: 2 particles per tile at 3 letters, 12 per tile from 11 letters: 132 particles, plus oscillators from 8 letters).
- The cost returns to the idle value as soon as the word is cleared or stops being valid (`Tile:Selected(false)` clears the flag), and it is the same in cycle 17 as in cycle 2.
- 1.5 -> 2.4 ms on the device is x1.6: between the 3-tile and the 11-tile figure, i.e. a valid word of middling length. TODO(verify) with the debug lines below.
- **Not a leak, but a real cost:** an 11-tile valid word is 8.7x the idle update in instructions (4.3x in PC wall time). From the device's 1.5 ms idle tick that predicts
  6-13 ms per tick, at 1.67 ticks per frame: over the 16.7 ms frame. Long valid words will drop frames on the Vita until the VM or that path is faster. Since then: docs/fastpath.md (23,534 -> 4,580 insn/frame).

**Leak hunt result (PC): none found, nothing to fix.** Over 17 cycles with the extended script (below), after a full collection at the end of each cycle:
- Tables 4023/4027 (alternating by 4 between odd and even cycles, no trend), closures 1748, strings 12444/12445, live heap 4298/4299 KB.
- PAM 49 live, 49 made, 0 deleted; Graphics slots 14, image slots 637, registry 24, linked objects 21.
- Per class (top 16 of 54): identical every cycle except "(plain)" 1881/1884. Largest: plain tables 1881, AnimationClass 330, Particle 303, JLPulse 65, PAMAnimator 49.
- Garbage is ~7 KB per frame over the cycle (5.1 idle; the earlier "~3 KB" was with the Lua draw on every 4th frame only). At 60 fps that is one 8 MB collection every ~19 s.

## The extended soak (`make soak`, tests/soak.c)
One 1140-frame cycle on the fixed board OUTSTANDINGBUDAE, 17 cycles in 20,000 frames:
- B-U-D (valid, 3 tiles) held 2 s with Attack pressed: glow PAM loop, word-power glow, sparkles.
- Click on the 2nd spelled letter, random cells, D-pad + Cross picks, Circle (last tile back), right-click (all back).
- O-U-T-S-T-A-N-D-I-N-G (valid, 11 tiles) held 2.5 s with Attack: medium sparkles, oscillators, word bubble. Circle x3, Triangle (all back).
- 12 tiles that are no word, then all 16; a click on the first letter returns everything.
- The Lua draw runs every frame through a counting painter (pixels every 4th frame). The run fails unless glow and sparkle quads were drawn in both valid phases
  (20,000 frames: 3-tile word 19,134 glow quads and 8,135 sparkles; 11-tile word 84,150 and 287,472) and every expected word state was reached.
- At each cycle end: full collection, live counts, per-class census (`eng_heap_report`), cost per phase. Fails on growth of any count, of any class in the top 16
  (against the larger of cycles 2 and 3), of the live heap, of any phase's instructions per frame (3%), or if the idle board costs more after the words than before.
- `make test` runs 8000 frames (6 cycles, ~12 s). Not covered still: the enemy's turn and damage (M5, not built).

## Debug mode on the Vita (Select; build after 2c7fea8)
- In battle, every 10 s at the safe point after present: one full collection, then two log lines.
  `debug gc (battle frame N): heap X KB before, Y KB live after a full collection (T ms; ...); tables, closures, strings; pam; linked; registry` and
  `debug gc classes: Name=count ...` (live tables per class, top 16). The pause shows up as that frame's `gc` time.
- At exit the log now has both: `at exit (no collection yet ...)` and `at exit, after a full collection ...` with the same census.
- Ran on PC through the Vita loop (`build/vitamenu DATA --battle-debug`, in `make test`): 4298 KB live at 10 s, 20 s and exit. **Not yet run on the Vita.**
- What to check on the device: (1) `Y KB live` stays near 4 MB across reports and at exit: confirms the verdict. A steady rise would be a real leak, and the class line names it.
  (2) Hold a valid word, then clear it: `cost per tick` in the next `battle ticks:` window should fall back to ~1.5 ms.
