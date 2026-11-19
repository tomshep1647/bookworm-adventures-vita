# T3 in progress (paused at the usage limit, 2026-11-19)

Not a blocker, a status note. Remaining frames over 50 ms after the Spearman's kill (Vita log, agent-driven):
1. ~456 ms draw ~3.5 s after the stage change: BattleEngine:DrawBottomLayer re-renders the arena into the cached image
   (!__ARENA_STATIC_BG_CACHED_IMAGE) in software: sexy.DrawPopAnim 337 ms + two DrawImageCel ~50 ms. canvas_blit_quad does two float
   divisions per pixel, canvas_blit_scaled a software integer divide per pixel (Vita has no hardware divide). Next: integer/DDA fast paths.
2. ~71 ms update at DYING -> RESTART_BATTLE (EndBattle): common.FirstAvailableIndex is O(n^2) over the gravestone's ~158 particles,
   WordScroll:Create (software canvas), Particle/AnimationClass constructors.
3. ~42-52 ms update at ATTACK -> DYING: the refill's 10 new tiles (Tile:new builds ~180 particles / 190 animations).
