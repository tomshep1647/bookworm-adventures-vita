# Needs the owner (updated 2026-11-20 morning)

## 1. The Vita is still off the network
No ping reply, every vita-agent command times out. Nothing was pressed or rebooted. Please wake it (or tell me what the screen shows) and make sure the
agent plugin is back. Work continued on PC meanwhile.

**Device checks owed once it is back** (all built and tested on PC only):
- T3: the stage change frame after the kill (target: no frame over 50 ms). Last measured on the Vita: 60 ms, before commit c4c00f5.
- T4: screenshots of the Spearman hitting Lex (hearts 3 -> 2.75) and of Lex's death (fade to black and the placeholder line).

## 2. A decision: what happens when Lex is defeated
The original closes a curtain and goes back to the chapter map (C++ in the exe, not built). For now the battle stops and the screen shows
"Lex was defeated. The next screen is not built yet." Options:
- (a) restart the same battle (stage) with full hearts,
- (b) restart the chapter from its first enemy (closest to the original, where you pick the chapter again on the map),
- (c) keep the placeholder until the map screen exists.

## 3. A reference clip, when convenient
The curtain transition between screens (after a defeat, or after a chapter's last enemy): it is a plain fade to black for now.
