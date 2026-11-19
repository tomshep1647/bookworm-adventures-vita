# T3: a decision for the owner (2026-11-19)

Ran on the Vita (driven by the agent), the kill window now: the kill itself has no slow frame (the refill went from ~40 ms to 4.8 ms with a
pool of tiles made ahead). Still over 50 ms:
1. ~105 ms draw ~3.3 s after the stage change (was 459): the scripts re-render the arena into the cached image !__ARENA_STATIC_BG_CACHED_IMAGE,
   which we rasterize in software (DrawPopAnim 63 ms, DrawImageCel ~35 ms, Clear). The per-pixel loops are already division-free.
2. ~87 ms frame at DYING -> RESTART_BATTLE (was 78-109): EndBattle's Lua, ~59 ms, mostly creating ~260 AnimationClass and ~160 Particle
   objects for the gravestone (plain table construction in our VM), plus a catch-up update in the same frame.

Two ways forward for 1 (pick one):
 a. Draw created images on the GPU: record what the scripts draw into a created image and replay it through the GPU painter when it is
    drawn to the screen (rasterize in software only if the pixels are read). Removes the cost entirely; touches the image/painter design.
 b. Keep software, make it ~2x faster with NEON blending. Smaller change; may still land near 50 ms.
For 2: speed up table construction in the VM (preallocate field storage for constructor-like functions), which changes pairs() order for
those objects (already different from the original game's), or split work across frames (changes game timing). Recommendation: 1a, then VM
table preallocation for 2.
