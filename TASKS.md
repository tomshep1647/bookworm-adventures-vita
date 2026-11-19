# Autonomous task list (work in order; one commit per task)

Done means: make test, make test-gc and make vita pass, the change was run on the
Vita with the agent (scripts/vita_agent_test.sh), and the result is committed.

## T1. Submitted word leaves the display on Attack
Check what the original scripts do with the word row on submit (mSubmittedTilePtrs)
and match it. If the original keeps the tiles visible, write the script evidence in
NEEDS_HUMAN.md instead of changing it.
Check: attack_test asserts the word row is empty from the frame after Attack.

## T2. Controller focus on Attack, Scramble and Menu
Down from the bottom grid row goes to Attack; left/right moves between Scramble,
Attack and Menu; up returns to the nearest grid tile. Focused button gets the same
pulsing yellow frame as the grid cursor. X activates it. Square stays a direct submit.
Check: unit tests for focus movement, including an invalid word (Attack greys out).

## T3. Stage-change hitch
After a kill, no frame over 50 ms: preload the next enemy's images during the death
sequence. Report why 7640 particle updates fell back to Lua after the stage change and
whether the C fast path can cover them. Implement or stub Graphics:PolyFillAA and say
what it draws.
Check: Vita log after killing the Spearman shows no frame over 50 ms in that window.

## T4. M7 enemy turn
Run the enemy's attack end to end: animation, damage to Lex, Lex's hearts, Lex death.
Check: attack_test case where the enemy hits Lex and a heart drops; no MISSING native
lines left unexplained; Vita screenshots of the enemy attack.

## T5. M8 victory and the Warrior
Kill, "RIP" marker, stage transition, Warrior fight start to finish.
Check: headless test plays Spearman then Warrior to the end; Vita run shows both.

## Needs the owner (do not attempt, write NEEDS_HUMAN.md and stop)
Reference clips from the original game, Vita config or plugin changes, any decision
between two designs.
