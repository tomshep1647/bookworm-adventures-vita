# Board rules the scripts do not settle: questions for the owner
Every item is a Board (C++) rule. Nothing here has been implemented from a guess: until you answer, the code does the plain minimum named under "meanwhile" and
logs `board rule: ...` when it is reached. References are the owner's frames in `reference/` and the scripts' call sites.

1. **Adjacency.** Must each tile added to the word touch the previous one (and how: 4 neighbours or 8 including diagonals), or may any tile be added? The scripts only
   ask `TileEngine:CanSelect(t, x, y)` (battle state, not adjacency). *Meanwhile:* any tile may be added (no adjacency check), logged once.
2. **Left-click on a tile that is already in the word.** Nothing, or does it remove it, or add a copy (not possible), or submit when it is the last one? *Meanwhile:* ignored.
3. **Attack button cels 1 and 2** (`button_attack.jpg` has 5 cels; 0 = green, 3 = grey, 4 = "Immune" are clear from frames 04/06 and the scripts). Are 1 and 2 the hover and
   pressed states, and in which order? Does the tile glow (`IMAGE_WORDPOWER_GLOW_*`) show for every selected chain or only for a valid word? (Frame 04 shows it behind "PLA"
   while the Y is still moving.) *Meanwhile:* cel 0 valid, cel 3 otherwise, cel 1 on hover and cel 2 on press as a guess marked `board rule`; glow only when valid.
4. **Attack animation.** Where does the word appear and what moves when Attack is pressed (the owner says the word shows in the middle as the attack plays)? No frame in
   `reference/` shows it. *Meanwhile:* M4 plays the scripts' attack (`AddSpelledWord`, the creatures' pams) and leaves the tiles where they are.
5. **Where selected tiles go.** Frame 04 and `attack_quarter_20` show them leaving the grid into a row at about x 305-450, y 130-175 (blue glow behind). Is the row centred on the screen's middle
   (x 400) and how is it laid out for 2 to 16 letters (spacing, where a long word wraps or shrinks)? *Meanwhile:* centred on x 400 at y 150, one tile width apart, no wrapping (M3 only).
6. **What happens to the grid cell.** Does the cell stay empty until the word is submitted (frame 04: yes, gaps at P, L, A), and do tiles above fall into gaps before then (frame 04's tile Y looks mid-fall)? *Meanwhile:* the cell stays empty until M4.
7. **Right-click on empty space.** Empty space = outside the grid and outside the word row? Does it also clear when a word is mid-submit or during the enemy's turn? *Meanwhile:* clears only while it is the player's turn.
8. **Letter distribution of the first board.** The script side has the per-book letter frequencies (`GetInitialChapterLetterDistro`, `QRand`); what the C++ board does to
   avoid unplayable boards (a minimum of vowels, no duplicates in a row) is not in the scripts. *Meanwhile:* plain draws from the scripts' frequency table.
