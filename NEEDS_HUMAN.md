# T3 status (2026-11-19; not a blocker)

The Vita's memory card is back (the owner rebooted). Frames over 50 ms after the Spearman's kill, ran on the Vita (driven by the agent),
build with the canvas and FirstAvailableIndex fixes:
1. 186 ms draw ~3.4 s after the stage change (was 459): BattleEngine:DrawBottomLayer re-renders the arena into the cached image in software.
2. 69 ms at DYING -> RESTART_BATTLE (was 78-109): EndBattle (gravestone particles and animations, WordScroll:Create).
3. 56 ms at the kill (was 52-76): the refill's 10 new tiles (Tile:new and its particles/animations), 39 ms.
