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
the icase calls per window (x1.5 + 500), or the tick cost (x2 + 0.02 ms; wall time is noisy). `make soak` runs the full 20,000 frames with the per-window table.
