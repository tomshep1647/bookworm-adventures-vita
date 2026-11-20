# Needs the owner (updated 2026-11-20 morning)

## 1. The Vita is back (thanks)
Device runs this morning: T4 and T5 ran on the Vita (driven by the agent): Spearman and Warrior both played to the end, the enemies' attacks took Lex's
hearts down, no missing natives. T3 now meets its target on the Vita: the stage-change frame was 46.4 ms (one run).

## 2. A decision: what happens when Lex is defeated
The original closes a curtain and goes back to the chapter map (C++ in the exe, not built). For now the battle stops and the screen shows
"Lex was defeated. The next screen is not built yet." Options:
- (a) restart the same battle (stage) with full hearts,
- (b) restart the chapter from its first enemy (closest to the original, where you pick the chapter again on the map),
- (c) keep the placeholder until the map screen exists.

## 3. A reference clip, when convenient
The curtain transition between screens (after a defeat, or after a chapter's last enemy): it is a plain fade to black for now.
