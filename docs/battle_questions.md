# Board rules the scripts do not settle: questions for the owner
Every item is a Board (C++) rule. Nothing here has been implemented from a guess: until you answer, the code does the plain minimum named under "meanwhile" and
logs `board rule: ...` when it is reached. References are the owner's frames in `reference/` and the scripts' call sites.

1. ~~Adjacency~~ **Answered by the readme:** any tile from anywhere in the grid, no connection needed; a word needs 3+ letters.
2. ~~Left-click on a spelled letter~~ **Answered by the readme:** removes that letter and every tile to its right. **Still open:** the readme says right-click returns *all* tiles to the grid; the owner described right-click on a tile as removing just that tile and right-click on empty space as clearing all. Which is it (maybe right-click on a tile in the word = remove that one)? *Meanwhile:* right-click anywhere clears all (the readme), left-click on a spelled letter truncates.
3. **Attack button cels 1 and 2** (`button_attack.jpg` has 5 cels; 0 = green, 3 = grey, 4 = "Immune" are clear from frames 04/06 and the scripts). Are 1 and 2 the hover and
   pressed states, and in which order? Does the tile glow (`IMAGE_WORDPOWER_GLOW_*`) show for every selected chain or only for a valid word? (Frame 04 shows it behind "PLA"
   while the Y is still moving.) *Meanwhile:* cel 0 valid, cel 3 otherwise, cel 1 on hover and cel 2 on press as a guess marked `board rule`; glow only when valid.
4. **Attack animation.** Where does the word appear and what moves when Attack is pressed (the owner says the word shows in the middle as the attack plays)? No frame in
   `reference/` shows it. *Meanwhile (M5):* the scripts play the attack (Lex's attack PAM, the stars, the enemy's flinch and hearts); *T1 (the owner, from the original):* the word disappears when Attack is
   pressed and is not on screen during Lex's attack. Do the tiles fly or fade, and do new tiles drop in during the attack or after it?
5. **Where selected tiles go.** Frame 04 and `attack_quarter_20` show them leaving the grid into a row at about x 305-450, y 130-175 (blue glow behind). Is the row centred on the screen's middle
   (x 400) and how is it laid out for 2 to 16 letters (spacing, where a long word wraps or shrinks)? *Meanwhile:* centred on x 400 at y 150, one tile width apart, no wrapping (M3 only).
6. **What happens to the grid cell.** *M6:* after Lex's attack the remaining tiles of each column fall into the gaps (eased like gravity, 0.3 s) and new tiles fall in
   from above the grid, clipped at its top edge. Is that the original's motion, and do new tiles arrive during the attack or after it? Does the cell stay empty until the word is submitted (frame 04: yes, gaps at P, L, A), and do tiles above fall into gaps before then (frame 04's tile Y looks mid-fall)? *Meanwhile:* the cell stays empty until M4.
7. **Right-click on empty space.** Empty space = outside the grid and outside the word row? Does it also clear when a word is mid-submit or during the enemy's turn? *Meanwhile:* clears only while it is the player's turn.
8. **Letter distribution of the first board.** The script side has the per-book letter frequencies (`GetInitialChapterLetterDistro`, `QRand`); what the C++ board does to
   avoid unplayable boards (a minimum of vowels, no duplicates in a row) is not in the scripts. *Meanwhile:* plain draws from the scripts' frequency table.

## What the data (scripts + readme) does not settle
9. **Letter frequencies / board generation.** *M6:* the refill after an attack draws each new tile's letter from the same placeholder weights, one letter at a time
   **2026-11-23 (T32):** no longer a placeholder draw: English letter frequency x 100 plus the treasures' `GetExtraLetterFreq` (the exe calls it; Hope of
   Qua adds 600 for Q, so the exe's table sums to ~10,000), a vowel balance aiming at ~40%, the scripts' forced tutorial boards first. The exe's own table and
   board rule are still unknown (an open question).
   **T34:** the exe's table is now used (tools/exe_letterfreq.py -> the overlay, not in git). Still unknown: the board rule (our vowel balance stays) and
   whether a nearby 2/3/4-per-letter row is a per-letter cap.
   (`draw_letter` in battle.inc, high bits of the scripts' NextRand generator), with no vowel rule; TODO(verify) everything about it. No script or readme text. *Now:* a placeholder draw (Scrabble weights, at least 5 vowels with Y counted as the scripts' VOWELS list does); is Y a vowel for the original's board rule, and is there a minimum at all? The C++ chose letters (and avoided bad boards?). `GetInitialChapterLetterDistro` only returns a forced 16-letter string for tutorials. *Meanwhile:* the M2 board is a fixed test board copied from the reference frame.
10. ~~Rounding~~ **Settled by the scripts (M5):** `GetFullWordValue` does `int(math.round(sum))` and our `math.round` is half up (11.5 -> 12), which the readme's
   "rounded up" agrees with for quarter values. `math.round` itself is a PopCap native, TODO(verify) its half-way case. Old text: The readme says letter values are tallied and rounded up; `TileEngine:GetWordValue` returns the float sum and the only `math.ceil` found in the battle scripts is for bonus words. Is the rounding in `AddSpelledWord`/`DamageEffect` or in the C++ (`ValidWordSpelled` gets the length)? To check by reading `ValidWordSpelled`/`AddSpelledWord` before M4.
11. **Letter values.** Not in any script (readme only). Do you want them taken from the readme (done) or measured from tile pips in frames? The pips (bronze/silver/gold) are consistent with the readme's groups.
12. **Name map of treasures.** The readme's names (Bow of Zyx, Arch of Xyzzy, Hand of Hercules, ...) vs the pak's class names (ArtemisBow, ArchOfApollo, ...): a table is needed for the Treasure Room; five pak treasures (FatesCoin, WanderersCharm, HopeOfQua, ...) are not in the readme at all.
13. **Topaz tile.** In the pak and absent from the readme; what spawns it (Arena only? a mini-game?) is not visible in the data we dumped. To trace through `TopazTile` users.
14. **Start-of-game profile defaults** (the keys a new profile has: XP, XPLevel, Health, MaxHealth ... ): set to level 1, 3 hearts, XP 0 from frame 04/06 and the scripts' reads; nothing says what else the C++ created. Logged as `profile default:`.
15. **Dialogs** (`convpanel.*`, 26 names): C++ in the original. Callbacks the scripts register never fire in our build, so intro dialogs are skipped; anything that waits for one stays waiting. What the panel draws (portrait, text box, page turns) needs native screenshots.
16. **Effect parameters in the data dump** are read from default instances; per-creature meaning of each number comes from the field names (`field_gloss`) and `ctor_args`, which is heuristic. Do you want a hand-checked table for the first chapters' enemies before M5 (the enemy turn)?
17. **Selected tile motion.** I used 0.15 s linear slides to the row and back; the original used `SlideTile(..., 0.05, ...)`-style speeds in the mini-games (the 0.05 and 0.1 values there may be a fraction per update). A native screenshot sequence of one tile being added would settle it.
18. **Lit Attack glow.** Frame 04 shows a halo around the green Attack button; we draw `fx_attackbutton.pam` at the button's top-left minus (32, 10). Is that the halo, and is the hover cel the lighter green?
