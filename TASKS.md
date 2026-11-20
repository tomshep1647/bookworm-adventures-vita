# Autonomous task list (work in order; one commit per task)

Done means: make test, make test-gc and make vita pass, the change was run on the
Vita with the agent (scripts/vita_agent_test.sh), and the result is committed.

## [done] T1. Submitted word leaves the display on Attack
Check what the original scripts do with the word row on submit (mSubmittedTilePtrs)
and match it. If the original keeps the tiles visible, write the script evidence in
NEEDS_HUMAN.md instead of changing it.
Check: attack_test asserts the word row is empty from the frame after Attack.

## [done] T2. Controller focus on Attack, Scramble and Menu
Down from the bottom grid row goes to Attack; left/right moves between Scramble,
Attack and Menu; up returns to the nearest grid tile. Focused button gets the same
pulsing yellow frame as the grid cursor. X activates it. Square stays a direct submit.
Check: unit tests for focus movement, including an invalid word (Attack greys out).

## [done] T3. Stage-change hitch
After a kill, no frame over 50 ms: preload the next enemy's images during the death
sequence. Report why 7640 particle updates fell back to Lua after the stage change and
whether the C fast path can cover them. Implement or stub Graphics:PolyFillAA and say
what it draws.
Check: Vita log after killing the Spearman shows no frame over 50 ms in that window.

## [done] T4. M7 enemy turn
Run the enemy's attack end to end: animation, damage to Lex, Lex's hearts, Lex death.
Check: attack_test case where the enemy hits Lex and a heart drops; no MISSING native
lines left unexplained; Vita screenshots of the enemy attack.

## [done] T5. M8 victory and the Warrior
Kill, "RIP" marker, stage transition, Warrior fight start to finish.
Check: headless test plays Spearman then Warrior to the end; Vita run shows both.

## T6. Finish the curtain and the defeat restart
- Loading screen: place the banner and bar from a screenshot of the original's closed curtain (NEEDS_HUMAN asks for one). Until then leave as is.
- Curtain speed (0.6 s per move): check against the original when a clip exists.
- Remove the temporary T3 diagnostics that are no longer needed (keep --mat-trace and VITA_SLOW_PROF, they are cheap).
Check: device screenshot of the loading screen next to the owner's frame.

## T7. Chapter 1 end to end
Play every enemy of chapter 1 (Spearman, Warrior, Hound, Captain, Archer, the boss), find what breaks (missing natives, stuck states,
boss intro, item/treasure drops), and fix it. The chapter's end ("Chapter won" placeholder today) goes to whatever the scripts do next.
Check: headless test plays the whole chapter; Vita run reaches the chapter's end.

## T8. Save and load the profile
The profile lives in memory only (profile:Save is a stub). Write it to ux0:data/bookworm (PC: build/), load it at start.
Check: a test saves, restarts the engine and reads the same values; on the Vita XP/level survive closing the app.

## T9. The battle menu
The Menu button only logs. Build the pause menu the scripts expect (resume, quit to the main menu); reference/14 and 15 show it.
Check: X on Menu opens it, resume and quit work; device screenshots.

## Needs the owner (do not attempt, write NEEDS_HUMAN.md and stop)
Reference clips from the original game, Vita config or plugin changes, any decision
between two designs.
