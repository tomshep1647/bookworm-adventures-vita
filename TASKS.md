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
Status: ran on the Vita (driven by the agent), 2026-11-22, --chapter --start 1:1: all six enemies, END_CHAPTER, the map, no missing natives.

## T10. Between chapters: the map, the hall of treasure, chapter 2 (next, from the owner's answer 2026-11-21)
The owner: after a won chapter the game goes to the map, where you select the next chapter; then the hall of treasure, where you pick 3
treasures (after chapter 1 there is just 1); then chapter 2 begins. Both screens are scripts (BookManager + Book: the map;
TreasureScreen: the hall); the C++ made the widgets, the Back/Options/Continue buttons and the screen switches.
Steps: (1) the win runs the scripts' ReturnToChapterSelect and the curtain opens onto the map; (2) chapter selection and Continue on the
map (pad + Cross); (3) the hall of treasure; (4) chapter 2 starts behind the curtain with the profile carried over.
BookManager:SetupChapter only goes to the hall when the profile has more than 3 treasures: confirmed by the owner (2026-11-26: "no treasure room until you have more than 3 treasures").
Check: headless test wins chapter 1, reaches the map, continues, and chapter 2's first enemy appears; device screenshots of the map.
Status: steps 1, 2 and 4 done on PC (attack_test T10; docs/battle_plan.md 16). Ran on the Vita (driven by the agent), 2026-11-22: the map after chapter 1
(chapters 1 and 2 ticked from earlier runs, chapter 3 selected), Continue, chapter 3 started in 6.5 s. Owed: step 3 (the hall of treasure; never reached so far).

## T8. Save and load the profile
The profile lives in memory only (profile:Save is a stub). Write it to ux0:data/bookworm (PC: build/), load it at start.
Check: a test saves, restarts the engine and reads the same values; on the Vita XP/level survive closing the app.
Status: done on PC (attack_test T8; docs/battle_plan.md 17). Ran on the Vita (driven by the agent), 2026-11-22: a new launch loaded
ux0:data/bookworm/profile.dat and Adventure opened chapter 3 (chapters 1 and 2 done in earlier runs). Owed: XP/level surviving a close from the home screen.

## T11. XP through chapter 1
In our runs Lex's XP stays 0 through the whole chapter (XPLevel 1). AllowXPBar is unset because the tutorial is skipped; find what awards XP in the scripts
and whether it depends on that, then match the original (a level-up after a few enemies, reference/09 and 10).
Check: headless chapter run ends with XP > 0 (or a level-up); device screenshot of the XP bar.
Status: not a bug. As in the original, XP is off through chapter 1: Book1:OnPanComplete opens the XP dialog on the pan to chapter 2's fourth enemy (enemy
type 1) and its callback sets AllowXPBar; our skipped dialog fires it, and the next kill gives XP (attack_test T11, PC).

## T9. The battle menu
The Menu button only logs. Build the pause menu the scripts expect (resume, quit to the main menu); reference/14 and 15 show it.
Check: X on Menu opens it, resume and quit work; device screenshots.
Status: done. Built from the pak's dialog parts (box, "Menu" / "Are you sure?" titles, dialog buttons); the game pauses under it; Options is grey (not built);
Quit saves the profile, closes the curtain and returns to the main menu, and Adventure starts a fresh engine. attack_test T9. Ran on the Vita (driven by the
agent, --menu): open, Circle, Quit -> are you sure -> YES, the main menu, Adventure: chapter 3 again in 5.6 s, no errors. Placement and fonts are guesses
(reference/14 and 15 are battle frames from Volume 2, not the menu): NEEDS_HUMAN asks for a frame. Owed: the Options screen.

## T12. Enemy attack descriptions (the owner, 2026-11-22)
The panel right of the grid shows the enemy's attack symbols without their descriptions; the original writes each attack's name/description next to its
symbol (reference/16 shows the layout). Find what draws that text (scripts or C++) and draw it.
Check: PC frame and device screenshot of the panel next to reference/16.
Status: done. Cause: our WriteWordWrapped read its last argument (true) as "measure only" and drew nothing; it now means "centre vertically in the
height" (TODO(verify)). The enemy's summary box: measuring (GetWordWrappedHeight) and drawing now share one wrap, and any text taller than its box is
logged ("text overruns its box"); no overrun in any Book 1 enemy on PC. The owner still saw a slight overrun: the measured height was lines x spacing; it is now
SexyApp's (ascent - padding + descent + spacing per extra line), so the box is ~8 px taller and the last line's descenders fit. Ran on the Vita (driven by the agent): the boss's panel with both attacks named.

## T13. Status-effect turn counters on Lex (the owner, 2026-11-22)
An affliction on Lex (e.g. the boss's burn in chapter 1) shows a small number next to its symbol: the turns left. Different enemies give different numbers
of turns/stacks. Find where the scripts keep the count (status effect objects) and draw it the way the original does.
Check: headless run with a burn on Lex: the number shows and counts down per turn; device screenshot.
Status: done. The scripts draw it (EffectAnimDraw); ours lacked DrawString with a number and GetColorizedAlpha. Ran on the Vita (driven by the agent):
the burn icon with its 2.

## T14. The boss battle animation glitch (the owner, 2026-11-22)
On one device run the boss battle's animation was wrong: the owner says the intro's revolving text was flipped. That text is drawn with DrawImageRotated(F)
(added in T10, direction and centre guessed): check its arguments and SexyApp's rotation convention.
Status: fixed (positive angles turn counter-clockwise, as the ring's formula needs); PC frame checked. The device capture missed the ring (3 s between shots).

## T15. A better device loop
The agent plays poorly (stale board reads, long words it cannot finish in time; fixed: the board is re-read each turn, the old app is closed before
installing). Add debug-mode shortcuts so a device run can jump to a given enemy or the chapter's end instead of playing every turn.
Status: done (--start C:E, --quick; docs/vita_agent.md). PC: attack_test T15. Ran on the Vita (driven by the agent), 2026-11-22: --start 1:5 --quick:
enemy 5, the boss, the chapter's end, the map, Continue, chapter 2 started (restart 6.2 s), no missing natives.

## T16. Later chapters: errors found by the --start sweep (2026-11-22)
Chapter 4 enemy 1: missing CObj:ScrambleUseNormalForDisabled. Chapter 6 enemy 1: missing CObj:MaxAlpha. Chapter 7 enemies 2-6: one enemy class is not
loaded (script errors every frame); check whether this is only a --start artifact (the chapter's earlier enemies load it) or real.
Check: the sweep (build/battle --start C:E for Book 1) shows no MISSING and no FAIL.
Status: done on PC. `python3 -P tools/sweep.py` starts every Book 1 enemy (60 battles) plus one run through the Hydra's 7 heads: 0 problems. Fixed: engine objects
report type() "userdata" as LuaPlus's C++ objects did, so common.DeepCopy no longer copies an image into a bare table (Manticore, Harpy Witch: an effect's copied
text image lost GetCelHeight); CObj:ScrambleUseNormalForDisabled and tile:MaxAlpha (the chapter 4 and 6 tutorials). Chapter 7 is one boss battle, the heads in
turn (the owner): 7:2+ was only a --start artifact.

## T17. No way out of a stun (the owner, 2026-11-22) [done]
A stunned Lex cannot select tiles; UpdateState waits for mPlayerPtr.mScrambled (BattleEngine.lua:2790). The owner: a stun just skips a turn, and Scramble only
comes with chapter 4 (Circe's island). So: while Scramble is grey and a status effect on Lex forbids attacking (both creatures idle), his turn is skipped by
itself after 1.2 s (mScrambled set, no tiles change; the delay TODO(verify)). Scramble itself is built too (CanScrambleTiles, gBattleEngine:Scramble, all tiles
replaced, ScrambleComplete; gBoard:Scramble) for chapter 4 on. attack_test T17. Ran on the Vita (driven by the agent): chapter 3's stun skipped.
Revised (the owner, 2026-11-22): the stun screen ("Stunned! You lose one turn! (Click here to continue.)") stays until dismissed; nothing happens by itself.
A click/tap on the grid or Cross skips the turn and keeps the letters; Scramble (lit from chapter 4) skips it and re-deals. attack_test T17; the device
loop presses Cross on it. Ran on the Vita (driven by the agent), --start 3:1 --short: three stuns, each up ~45 s until Cross, then dismissed; no errors.
Owed: the scramble's own animation; the tap path on the device (tested on PC only). The owner (2026-11-22): the stun mechanic is right.

## T18. Polyphemus's tile smash did nothing (the owner, 2026-11-22) [done]
Every tile attack (smash, lock, fire, poison, steal, vowel-to-consonant) asks gBoard:GetRandomizedTiles(); it was missing. Added (all tiles, shuffled), and
tile:Hilite. attack_test T18. Ran on the Vita (driven by the agent): two tile attacks, a smashed tile with its 2.

## T19. Lag in chapter 2 (the owner, 2026-11-22; from the device log)
Frame times average 17-18 ms, but many 10 s windows have 5-37 frames over 25 ms. Two kinds: (1) "other ~16.7 ms": the frame's work (update ~1.5 + draw ~8 +
present ~6.5 ms) is just over the 16.7 ms budget in chapter 2's arena, so the frame waits a whole extra vblank (33 ms): a steady stutter; (2) single updates
of 40-68 ms (stage changes and attacks, as in T3). Next: profile chapter 2's draw (the arena's layers) and why present takes 6-7 ms; aim for < 14 ms of work.
Check: a device run of chapter 2 with fewer than 1 frame in 100 over 25 ms.
Status: ran on the Vita (driven by the agent), 2026-11-22, --start 2:1 --short, ~4000 frames: work ~10.5 ms a frame (update 1.8 + draw 8.5), 0-5 frames over
25 ms per 600 (at most 0.8%): the check passes. Left: one 114 ms update when the tutorial's treasure curtain was decoded mid-play (now preloaded while the
profile has not opened it; PC: no decode during play, the device profile has opened it since, so not re-seen there), and the stage change's 40-60 ms updates
(as T3). The 11-tile word's sparkles cost up to 15 ms of update per frame (chapter 6): the next thing to look at if frames drop with long words.
Profile on the Vita (2026-11-22, the app profiles the first 8+ tile word window): PROTOPLANET (11 tiles), 20 frames, update avg 8.0 worst 22 ms a frame.
Top: Tile:Update (Tile.lua:937) 69.5 ms in 704 calls, but only 66 Lua instructions a call: the time is in the natives it calls, mostly our C fast path
for each tile's ~19 AnimationClass animations and its sparkle particles (docs/fastpath.md); then Tile:Draw 45 ms, AnimationClass:Draw 37 ms, PAMAnimator
draws 28 ms. Next: time the fast path per call on the device (vmbench-style), skip animations that do not change, or batch the sparkle particles.

## T20. Gem tiles in play (the owner asked, 2026-11-22)
Gems unlock after chapter 5 (AllowGems). The damage bonus is tested (attack_test); their spawn on long words, look and effects (poison, heal, freeze...) are not
seen in a real game yet. Check on PC with a profile that has gems on (chapter 6+), then a device screenshot of a gem on the board and its effect.
Status: PC: the free Amethyst and a Crystal from an 11-letter word appear; LUNG with both did 1.75 and poisoned the Griffon. Ran on the Vita (driven by the
agent), --start 6:1: gem tiles on the board after long words, overkill gems, no errors (GetFallTarget added for the first gem's hint arrow). Owed: each gem's
own effect seen on the device.

## T22. Level-up froze the battle (found on the Vita, 2026-11-22) [done on PC]
After a kill that filled the XP bar, gBoard:DoLevelUp was missing and the battle hung. Added: the board's level-up mode (DoLevelUp, AllowTooltips); in it
the engine calls gBattleEngine:UpdateLevelupOverlay per update and DrawLevelupOverlay per frame (both exe strings, no script calls them); a click or Cross
dismisses it. attack_test T22. The device loop presses Cross on it. Ran on the Vita (driven by the agent): the level-up screen after a kill in
chapter 6 (Level 4, Defense Increased). Owed: the device loop's Cross on it (the run ended at that kill).

## T23. The overkill zoom (found on the Vita, 2026-11-22) [done on PC]
Lex:HandleOverkill calls gBoard:SetZoomCoords/DoZoom (missing: the overkill gem and banner never came). Added the zoom (whole frame scaled toward the
anchor; in 0.3 s, hold 1.4 s, out 0.4 s, x1.35: all TODO(verify)), DoingZoomEffect/GetZoomValue, and the callbacks ZoomInComplete/ZoomEffectComplete.
attack_test T23. Ran on the Vita (driven by the agent): two overkill zooms in chapter 6, no errors (no frame caught mid-zoom).
Owed: a clip of the original's overkill (NEEDS_HUMAN) to match the zoom. The owner (2026-11-22) saw a "Decimated" overkill on the Vita: overkill gives a
gem tile whose strength depends on how far the damage went past the enemy's health (the script's OVERKILL_TABLE).

## T24. Books 2 and 3 (2026-11-22) [fights done on PC and the Vita]
A debug start can pick the book (PC: --book N with --start; Vita: debug_start.txt "BOOK:CHAPTER:ENEMY"). tools/sweep.py --book N: book 1 60 fights, book 2 48,
book 3 45, all start and fight without errors. Fixed: Book 3's enemies name their .pam without the extension (LoadPAMFile now tries .pam, then .txt); the
board is made with the battle screen (StartLoadChapterResources), before the first enemy, as the Sphinx (book 2 ch. 4) reads all 16 tiles when created.
Note: the Sphinx places the riddle's letters on random cells checked against a snapshot of the old letters, so a later letter can overwrite an earlier one
(seen: SKY without the S). That is the script's own logic, kept. TODO(verify) in the original.
Also fixed (found on the Vita, Book 3 ch. 1): a status icon replacing another copies its row as `sa.my` (written mY); two-letter names spelled two ways now read
case-insensitively on a miss like the longer ones (attack_test T24). Ran on the Vita (driven by the agent): Book 2 ch. 1 (enemy killed in 2 turns) and Book 3
ch. 1 (enemy killed in 3 turns; a later run lost to it with 3-letter words and the chapter restarted), no errors after the fix.
Owed: the books' maps and the book-to-book flow (Book 1's end -> Book 2), the Sphinx's riddle answering, the other special fights.

## T25. From Book 1's end into Book 2 (2026-11-22) [done]
Medusa's death runs the Cassandra cutscene (its listener string "Book1.CutscenePAMListener" names Book1.CutScenePAMListener: dotted callback names now resolve
ignoring case on a miss; the dialogs' callbacks "gBookManager.mSelectedBook:Cue..." now resolve: call_named walks a.b:m). When the book's final chapter is won
(BookManager:ChapterCompleted moves the profile's CurrentBook on) the map runs gBookManager:DoEndOfBookSequence (exe string): the stats scene, drawn as the
map widget's overlay; Cross (or a click) goes on to NextBookCutsceneDone: the next book's map, then its first fight. TODO(verify) the moment the C++ called it.
Debug: --prior-done (PC) / BOOK:CHAPTER:ENEMY:1 (Vita) marks the book's earlier chapters done. attack_test T25. Ran on the Vita (driven by the agent),
--chapter --start 1:10:6:1 --quick: Medusa, the cutscene, the map, "You have completed Book 1!" with the profile's stats, Book 2's map, Book 2 ch. 1
(Port of Alexandria, the Cutthroat; the Medusa Bust treasure carried over), no errors. Owed: the book intro cutscenes (Book2Intro.swf is not in the pak:
the scripts fall back to the curtain), Book 2/3's ends; the conversation panel (every story dialog is skipped so far).

## T26. The conversation panel (2026-11-22) [done, layout to match]
convpanel.* built (was: every dialog skipped): panels and pages with the speaker's inner/continue colours and portrait (IMAGE_TUT_PIC_*), paged by a click or
Cross, the callbacks (finished, generic completion, inactive; update, draw, started, disappearing) as the scripts set them; New() drops the old panel's callbacks;
Activate() on a showing panel keeps the page (the chapter 2 tutorial re-activates it every update). Drawn over the battle and the map; the board waits.
build/battle skips dialogs unless --dialogs (the older tests assume it); attack_test T26. The device loop reads them through (Cross). Ran on the Vita (driven
by the agent): chapter 6's Hephaestus dialog (4 pages), read through, the free gem and the fight followed. Layout, fonts and colours are guesses: NEEDS_HUMAN 8.
Also found on the way: the Vita's profile had finished Book 1, so a start found no open chapter (now: the first book with one), and a debug start reopens its
chapter.

## T32. The letters (2026-11-23) [done on PC; the exe's table owed]
The placeholder (Scrabble counts) replaced: base weights = English letter frequency x 100 (the exe's table is not in the data; Hope of Qua's +600 for Q says
the scale is ~10,000), plus the enabled treasures' bonuses through gTileEngine:GetExtraLetterFreq (as the exe called it), a vowel balance aiming at ~40%
(ours), and the scripts' forced boards first (GetInitialChapterLetterDistro: chapter 2's and chapter 4's tutorials). The Vita seeds the generator from the
clock (the tests keep the fixed seed). TODO(verify) the exe's table and board rule: NEEDS_HUMAN 11 asks whether reading the table out of the exe is OK.

## Layout from the owner's frames (2026-11-22/23)
- T26 the dialog: matched to reference/native/TextBox.png (band, portrait, outlined text, "Click anywhere to continue"). PC frames checked; Vita owed.
- T9 the battle menu: matched to reference/native/InGameMenu.png (nine-slice box, stretched buttons, no dimming). PC checked; Vita owed. Options lit in the
  original: ours stays grey until the Options screen exists.
- T23 the overkill zoom: the owner: slow zoom in, slow motion during Lex's attack, quick zoom out after: in 1.2 s, half speed until the attack and the death
  are over, out 0.25 s. Vita owed.
- T31 the intro loading screen: built (reference/native/IntroScreen.png): curtain, logo + Deluxe, Lex (lex.pam "eat") eating LOADING on TS_TILE tiles with
  CHOMP; drawn before the blocking boot, eaten after it (~1.9 s). PC frames checked (VITAMENU_SHOT); Vita owed.

## T30. Sound and music (the owner, 2026-11-22) [done; the owner's ears owed]
docs/audio.md. The mixer (src/audio/), SDL audio on PC and Vita, the 13 gCApp sound methods and sexy.PlaySample; music = the module's subsongs rendered
to OGG (make overlay; uploaded to ux0:data/bookworm/overlay/music/), the scripts' MUSIC_* positions mapped in module order. audiotest in make test.
Ran on the Vita (driven by the agent): the device opens (44.1 kHz stereo); the boss music, the win-boss and win-level jingles, the map music after them,
the next battle's music, as the log shows; frame times unchanged. Not heard: NEEDS_HUMAN 9 (the menu song guess, effects, balance).
Owed: the PC SDL game (src/pc/game.c) has no sound yet; an options volume.
The owner (2026-11-22): sound seems great. Added the C++ screens' sounds (eng_play_sound; logged as "sound: ..."): TILE_SELECT on each tile picked (no
sound on removing; no rising pitch); the main menu's items say their names when highlighted (MM_ADVENTURE, MM_HS, ...; not the starting highlight; locked
items silent); Quit plays MM_DONTLEAVE, then quits (the original: on YES to "really quit?", not built). Ran on the Vita (driven by the agent): the voices
as the highlight moved, Quit -> "Don't leave me!" -> the app closed 1 s later. Other C++ sounds, per the owner: CHOMP = the intro loading screen (T31);
CHACHING = the mini-games' full-row prize; the buzzer (SUBMIT_FAILED) maybe mini-game or arena; TEXT_BLIP probably dialog text.

## T31. The intro loading screen (the owner, 2026-11-22)
Before the main menu the original shows a loading screen: Lex chomps across the word "loading", its letters spaced out on a slight squiggle, with the
CHOMP sound. Find its art (images, a .pam?) and build it in place of our plain start (the curtain then opens onto the menu, T27). A frame or clip of the
original's would help.

## T29. The hall of treasure (T10 step 3, 2026-11-22) [done]
TreasureScreen widget (DoTreasureTransition -> Setup/SlideIn; Update/Draw/DrawOverlay; clicks -> MouseDown with SexyApp's button numbers 0 left / 1 right;
Continue -> ContinueButtonPressed + SlideOut; DoChapterTransition starts the chapter). Fixed: profile.GetTableSize returns (size, ok): SetupChapter tests both,
so the hall was never chosen. Pad: D-pad steps through the treasures, Cross picks/drops, Square = Continue. PC: the Vita's profile (4 treasures after
chapter 5) -> the Treasure Room, three picks, Continue -> chapter 6. Owed: (1) ContinueButtonPressed takes its timed-mode branch because our gBoard
outlives the battle: fixed, gBoard is cleared when the map comes up; (2) a test in attack_test (needs a profile with 4+ treasures; the tests cannot make
one yet); (3) done: ran on the Vita (driven by the agent), --chapter --start 1:5:7 --quick: Cerberus, Hephaestus's dialog, the map, the Treasure Room
(5 treasures), three picked with the pad, Enter, chapter 6; (4) Back to the map. The hall was dark at first: we drew gTreasureScreen:DrawOverlay every
frame, a black fill at alpha 160 meant for under a dialog; no longer drawn.

## T28. The Sphinx's riddles (the owner, 2026-11-22) [done]
The owner: answering just needs the answer on the 4x4. The exe calls gBattleEngine:GetCreaturePuzzleWord, so the C++ board used it: after the battle start,
each refill and scramble, the answer's missing letters go onto tiles whose letters it can spare (puzzle_ensure; "riddle: the answer is now X" is logged).
The board is logged at each of Lex's turns ("board now:"). attack_test T28 (all answers spellable, the fight is won). Ran on the Vita (driven by the agent),
--start 2:4:1: the riddle dialog, SKY, WALL, FIST, TRUTH, WATER (1-3 letters placed each time), the Sphinx died, Sinbad's dialog. Device loop: spells the
answer; retries a turn whose taps came during an intro.

## T27. The curtain at startup (the owner, 2026-11-22)
The original plays the curtain animation when the game starts, before the main menu appears. Ours shows the menu at once. Add the curtain opening onto the
menu at startup (curtain.c already does the battle's).
Status: built (Vita app: the curtain starts closed and opens as the menu loop starts). The agent cannot catch it (the boot is detected through the log, after
the opening). Owed: the owner's look; whether the original showed the loading banner/bar on the closed curtain first. reference/11 (labelled the treasure
room) is in fact the curtain opening over the main menu: the menu shows through between the halves.

## T21. The sea's animation in chapter 3 is broken (the owner, 2026-11-22) [done]
Chapter 3's arena (The Wandering Rocks, the ship's deck): the sea's animation is wrong. Find the arena script and what draws/moves the sea (layers, offsets,
tiled or scrolled images), compare with the original's behaviour, fix. Ask the owner what exactly looks wrong if it is not obvious from frames.
Check: PC frames over a few seconds; device screenshots.
Status: checked on PC, cause not found yet. The sea is MG1-3.pam: image Oceanswell3 (1000x150) three times in a sprite that bobs over 50 frames; each stage
label moves the group 400 px left (the foreground FG1-3 moves 800: parallax), stages 4 and 6 add an additive lightning sprite. Our frames match the file:
stage 1 shows no swell (as reference/08), stage 2 its rising slope at the right edge, and the bob runs. Asked the owner what looks wrong (NEEDS_HUMAN 7).
The owner: the animation does not finish; towards its end it skips, in the sail. Causes (both in our player): (1) the arena replays each 10-frame stage segment
on STOPPED and every replay restarted the sprites in it; now a top-level sprite on screen keeps its own frame count across play() jumps; (2) the 40-frame sail
sits inside the 60- and 32-frame ship sprites and restarted at every ship loop (the 32-frame one never showed its last 8 frames); now a looping child that spans
its parent's loop keeps running. Running instances only; single-frame draws unchanged. pamnative T21 (sea, sail in stages 2 and 3; fail before, pass after).
TODO(verify) these are the engine's rules. The owner (2026-11-22): the sail looks good. [done]

## The close-out tasks (2026-11-23). "From the owner": NEEDS_HUMAN close-out list letters/numbers.
- T33. Vita checks of the 2026-11-22/23 work (intro, dialog, menu, overkill, letters, hall). Needs: the Vita charged; D14.
- T34. The letter table from the exe [done 2026-11-23]: tools/exe_letterfreq.py finds it by shape in the game image behind the CD-protect wrapper (26 u32, fixed
  point << 8, in rows with a small header holding the float 0.1) and writes build/overlay/properties/letterfreq.txt (make overlay; uploaded to the Vita's
  overlay); battle.inc reads it, English frequencies if absent. Its Q weight matches Hope of Qua's +600. One row nearby holds a different 2/3/4 value per
  letter (2 for J K Q X Z): maybe a per-letter cap on the board, TODO(verify), not used. The vowel balance stays ours. Ran on the Vita (driven by the agent):
  the log says the exe's table was read; a battle to the kill and the stage change passed.
- T35. Long words on the Vita [done 2026-11-23]. Measured first (ran on the Vita, driven by the agent): with a 10-tile word on screen the update is 5-7 ms a
  frame (worst 19.6), which fits; the stutter was sound: each effect was decoded on its first play on the game thread (PlaySample 20-86 ms, one 288 ms
  attack tick). Now a low-priority thread decodes every effect from start-up (audio_prefetch_step, audio_sdl_prefetch; fs_read takes a lock, fs_set_lock;
  a play during its decode waits in audio_tick). Two Vita crashes on the way (dumps read with psp2_core_parse): the heap (128 MB, newlib) filled because
  ~500 SOUND_ ids decoded ~160 files once per id (37 MB and counting) and stb_vorbis buffers kept up to 2x slack; now ids with the same file share one
  decode and buffers are trimmed: 159 effects, 11.7 MB, all decoded before the first battle (~11 s); heap ~99 MB of 128 in battle. dict_load survives a
  failed malloc. Result on the Vita: no slow PlaySample left, worst attack tick 36 ms (image loads), no crash through a kill and the stage change.
  Left: the stage change's 40-90 ms frames (image loads/decodes during play, T3) and 'before battle start' memory now logged.
- T36. Options [done 2026-11-23 but Credits]: src/engine/options.inc, from the main menu's toolbox and the battle menu's Options. Laid out on options.png
  (all five boxes where the frame has them; Fullscreen, Custom Cursors, 3-D Acceleration greyed: PC only). Music / Sound -> the mixer; Show Letter Values ->
  the tile pips (the exe's CanShowTilePips / SetShowTilePips); Disable tooltips saved (tooltips are not drawn yet); saved in ux0:data/bookworm/options.txt.
  Ran on the Vita (driven by the agent, scripts/vita_agent/menu_check.sh): opened from the menu, letter values off, music up, closed and saved; the next
  battle had no pips. Tests: vitamenu (main menu), attack_test T9/T36 (battle menu). Owed: the Options dialog's Credits button (the credits themselves are built: see T36b), the map's menu, the original's default volumes.
- T36b. The credits [built 2026-11-26]: src/engine/credits.inc, run by gCApp:DoEndGame after Book 3. data/credits.xml's 14 pages (backgrounds, creatures,
  names, columns), the exe's layout (banner at y 112, the 0,195 800x215 band opening from a line, "(Click anywhere to skip.)"), the Credits Theme
  (position 78 = subsong 8). Ours, TODO(verify) (no clip): fonts, where names and creatures stand, the fight. attack_test T36. Ran on the Vita
  (driven by the agent, 2026-11-26): Book 3's Codex -> the ending dialogs -> Book3End -> the credits; the owner: "credits look great".
- T37. "Really Quit?" [done 2026-11-23]: src/engine/reallyquit.inc, laid out on quit.png (the menu dimmed, IMAGE_MM_REALLY_QUIT_WEEPY, the dialog with
  IMAGE_MM_REALLY_QUIT_BANNER, the exe's line in FONT_MEDIUM (its width matches the frame), Quit / Play! in FONT_LARGE_OUTLINE). Quit says "Don't leave me!" and
  quits when it ends; Play! or Circle goes back. Ran on the Vita (driven by the agent, menu_check.sh): opened, Play! back, Quit -> the sound and the exit;
  the menu behind measured 45% darker. vitamenu covers it. Also: the Makefile now rebuilds every engine binary when an included .inc changes (ENGINC_FILES).
- T38. Users [built 2026-11-23; the Vita keyboard owed]: src/engine/users.inc. Select a user laid out on User_menu.png (FONT_LARGE_OUTLINE title and
  buttons drawn white: the glyphs carry their own outline), NEW (name through gfx_text_input: SDL text input, on the Vita the system keyboard), DELETE with
  the exe's question (the last user too: then Welcome asks for a name), OK switches the profile (users.txt + user_<hex>.dat; Lex keeps profile.dat); the
  next game starts a fresh engine. vitamenu: add Ann, switch, delete her, delete Lex, Welcome -> Bo. Ran on the Vita (driven by the agent): users.txt made
  with Lex -> profile.dat, Select a user and New User drawn; NEW opened the system keyboard (the app kept running; the agent's capture cannot see it, and
  Start reached the app and quit it: now Start does not quit while a dialog is up). Owed: typing a name on the Vita (NEEDS_HUMAN D15), frames of New User
  and the delete question (A3).
- T39. The loading box [done 2026-11-23]: matched to loadingscreen.png (IMAGE_DIALOG nine-sliced, "Loading...", a tip line, the red bar on white). The
  27 tip lines are exe strings: tools/exe_loadtips.py writes them into the overlay (properties/loadingtips.txt, uploaded to the Vita); one is picked at random
  each time the curtain closes and rendered while the engine is alive (eng_restart runs behind the curtain). Ran on the Vita (driven by the agent): the box
  with "Computing optimal number of enemies..." and the bar filling, before the battle.
- T40. The map's Back [done 2026-11-23]: to the main menu (the owner), as the battle menu's Quit (quit_to_main_menu: profile saved, curtain, the host's
  main menu); the map's and the hall's Options open Options (T36); pad (ours): Circle = Back, Triangle = Options. attack_test T40. ("Bookshelf" was a
  misreading: IMAGE_BOOKSHELF_LEFT/RIGHT are the map's slide-in side shelves.) Ran on the Vita (driven by the agent): boss killed, the map, Triangle ->
  Options over it, Circle, Circle -> the main menu. Open: the hall's Back (to the map? no evidence yet).
- T42. Resuming a chapter left mid-way [done on PC 2026-11-25]. The owner (C12): quitting mid-chapter resumes at the same enemy. Quit To Main Menu in a
  battle (or a profile saved with InGame true) keeps the scripts' saved game (CurrentChapter/CurrentStage/InGame, Lex's health); the next Adventure resumes
  there (engine.c profile_resume). A quit from the map, a defeat and the map's Continue start fresh. attack_test 2o3.
- T6b. A defeat goes to the map [done on PC 2026-11-25]. The owner: on death the game returns to the map, the same location is picked, then the hall of
  treasure. ReturnToChapterSelect(lost) now takes the win's road (map_enter; the scripts keep the chapter open); the hall comes up through the scripts'
  SetupChapter, which shows it only with more than 3 treasures (the owner confirmed, 2026-11-26). attack_test 2f'.
  Ran on the Vita (driven by the agent, fresh profile, 2026-11-25): Lex died in chapter 1 -> the map with the scripts' death dialogs (Cassandra: "Dying is only
  a minor setback...", then Lex) -> Cross = Enter! -> chapter 1 again on the Spearman, 3 hearts. T42's resume ran on the Vita too (chapter 2, enemy 2).
- T43. Mini-games: the hut menu, Letter Rip, Link 'n Spell, Word Master (scripts exist; screens, input and the C++ around them do not), the map's mini-game
  arrows, prizes. [started 2026-11-24: no longer waits for A4, the owner: build from the data]. Contract and plan: docs/minigames.md
  (adventure: map nodes -> gCApp:StartMiniGame -> gBoard:InitMiniGame; the hut later). Frames of the original (A4) refine the layout.
- T44. Arena (timed mode) [done 2026-12-06, PC and the Vita; the owner: "you can do the arena"]. Unlocks when Book 3 ends (UnlockedArena; the main menu's
  colosseum). main.SetTimedMode + NewTimedModeStarted (not when TM_InGame: a run left by Quit continues at the same boss), the TimedMode book (-1), bosses from
  scripts/packs/BossList<n> for the books finished, TM_ defaults; enemies attack on their timers (Attack blocked: SetTMEnemyAttacking, IMAGE_TMA_ENEMY_ATTACKING);
  the clock h:mm:ss (ours: the script's divisions give fractions); checkpoints every five bosses (a click / Cross, Moxie's potions, DoTimedModeTSTransition
  -> the hall, EnableBoardForTMCheckpointContinuation -> the fight goes on); the win (DoArenaWinDialog, the exe's text and banner, SetArenaWinStats on later
  wins); Lex's death or the win -> the Game Over scoreboard (StatsBook, layout_timed.xml) -> the main menu; the Hall of Fame's Arena page fills from a run;
  the main menu's announcements (Needs*Dialog: Tome, mini-games, Arena, expansion bosses). Tests: attack_test 2i (a whole run to Dracula; build/battle
  --arena, arenastep, nextarena). Vita: debug_start.txt "arena" (raises CurrentBook to 4: back up the owner's profile). Ran on the Vita (driven by the agent):
  Cassandra's welcome, Polydamas on the clock; the Tome's announcement. Clips and Giggles [built 2026-12-06]: the film reel on the main menu once profile MediaPlayer exists (the Arena's first win runs _DefaultMP), the StatsBook as the
  media player (layout_mp.xml; films through the cutscene host, full screen; songs by position); ran on the Vita (driven by the agent) with a test profile.
  Lex announces it on the menu (NeedsMPDialog). The reel's place on the menu is ours (TODO(verify)).
  TODO(verify) without a reference: the clock, the win dialog's layout, the checkpoint's hall transition, the announcement's look.
- T45. Tome of Knowledge [built 2026-11-23, PC]: src/engine/statsbook.inc hosts the scripts' StatsBook (bestiary mode) from the main menu's tome: the
  C++ widget's list (ClearList, AddLine, AddSecondaryLine, ListClicked, ...) and frame drawn from data/layout_bestiary.xml; the script draws the page (the
  creature's pam, name, hearts, skills, lore, the four counts). The loadstring subset compiler gained field assignment and record constructors (MakeTempEnemy;
  vmcall checks). attack_test T45 (152 lines, the Spearman's page, Circle closes). Ours, TODO(verify) (A6): the list's font and colours, the scroll arrows
  beside the list, the pad (up/down, left/right a page, Circle/Cross = Main Menu). The main menu opens it when UnlockedBestiary is set. Ran on the Vita (driven by the agent, 2026-11-24,
  scripts/vita_agent/tome_check.sh): tapped from the menu, 162 lines, Down picked Alexander (pam, hearts, skill, lore), Right paged to the Chimera,
  Circle back to the menu. Opens with row 0 highlighted and the right page empty (the script's SelectIndex(0) only; TODO(verify) with A6). Opening
  takes 3.5 s on the Vita (one frame: the script's list build + the first page's loads); worth a loading cue or a faster build later.
- T46. Hall of Fame [built 2026-11-25, PC]: src/engine/hof.inc from the owner's frames (reference/native/Hall of Fame/), data/hof_*.xml and the exe (the
  real program is a PE inside BookwormAdventures.exe at 0x911a1): every user's TopWordsEverSpelled with the exe's ten defaults; the power rating
  (avg word length * 100 + XPLevel - 10 * TotalDeaths, grades F..A+++ at 100/200/300 then every 50; written to HOFPower) with the exe's defaults;
  the arena pages from TM_Top10Times / TM_Top10Bonuses and their defaults (the arena itself is left out); the mini-games' Best<Class>Score with ten
  "Adventurer" defaults. From the main menu's podium, and after a game from the hut (Main Menu / Play Again). Side by side with the owner's frames:
  same rows, columns and grades to a pixel or two. attack_test T46. TODO(verify): tie order, Main Menu after a game (ours: the main menu).
- T44 was left out (the owner, 2026-11-25), then started (2026-12-06).
- T47. Book 2 -> 3 and Book 3's ending (DoEndGame, Book3End). The owner put intro.swf, Book2Intro.swf, Book3Intro.swf, Book3End.swf in input/ (2026-11-25):
  Flash 7, 640x480, vector only (shapes, morph shapes, sprites, text; no bitmaps, no sound tags), 30-60 fps, 512-1920 frames. [built 2026-11-25]
  Our renderer tools/swfrender.c (the sandbox refused installing Rust/Java for Ruffle) -> make cutscenes: H.264 640x480 at 30 fps (the Vita's player
  showed 45 fps at 30) + scene labels + a copy of the .swf in the overlay (never git). Engine: gCApp:PlayCutScene -> host -> the scripts' callback; the
  intro before a new adventure (TODO(verify) when the original played it); DoEndGame -> the main menu (credits not built). Vita: SceAvPlayer -> NV12
  texture, 800x600; Cross/tap = next scene, Circle = skip. Ran on the Vita (driven by the agent): intro.mp4 on a new adventure, 21.3 s, then the battle;
  the owner: "intro looks great". Ran on the Vita (driven by the agent, 2026-11-26): Book2Intro after Book 1's Medusa (31.1 s, the file 30.7), Book3Intro
  after Book 2's Twisted Vizier (17.4 s, the file 17.1), Book3End after the Codex, then the credits (T36b).
- T48. The PC window [done 2026-11-23]: `make game` now runs the Vita app's own loop (menuapp: intro, menu, dialogs, battle, curtain) on the SDL backend
  with sound (audio_sdl + the effect prefetch); user data in build/pcdata. --selftest keeps the old scripted menu check. Smoke-tested headless (SDL dummy
  video and audio): boot, users, options, sound device, intro, menu loop; not yet played in a real window.
- T49. The VPK for daily use [done 2026-11-25]: named "Bookworm Adventures Deluxe" (title id BKWM00001 kept: same app and data); icon = the exe's own
  256x256 Windows icon (Lex in a gold ring) scaled to 128; LiveArea = the main menu's background with the logo over its painted "Welcome Back," bubble, and the
  logo as the start button (tools/vita_livearea.sh, at build time into build/, never git; the owner allowed the game's art in the local VPK).
- T50. The scramble animation. Needs: B9.
- T51. Each gem's effect seen on the Vita [done 2026-11-24]: ran on the Vita (driven by the agent), scripts/vita_agent_test.sh --start 6:1 --gem NAME,
  screenshots in build/device/gems/NAME: Amethyst, Crystal, Diamond, Emerald, Garnet, Ruby, Sapphire (the Griffon iced over, a 3-turn freeze counter,
  IMAGE_STATUSTEXT_FROZEN). These are all the gems the game has: packs/default loads those seven and BattleEngine spawns only them. TopazTile.luc is
  never loaded (only cheat.luc names it; on the Vita, gem=Topaz fails with TopazTile nil), so it is not a gem in this game. The device script now gives
  each upload its own transfer state (a cut-off upload had blocked every later one).
- T53. Widescreen scene backgrounds [done on PC 2026-11-24, the owner asked]: all 31 arena scenes (30 chapters + the Arena) widened to 1059 by a plain
  stretch at draw time (pam_draw_widened, sky drawn k wider); "spread" tried and rejected (tiled pieces split). docs/widescreen.md; `make widebg` renders
  every scene (build/widebg_out/sheet_plain.png); pamtest_c checks the quad maths. Not yet used by the battle (that is T52's layout work).
- T52. Widescreen battle layout: the owner chose mockup B10 (docs/widescreen.md); parked until the owner returns to it. Do not start.
Done ones are above; open owner answers: C11 (T29), C12 (T42), C13 (T49).

## Needs the owner (do not attempt, write NEEDS_HUMAN.md and stop)
Reference clips from the original game, Vita config or plugin changes, any decision
between two designs.

## Open from the owner's long play (2026-11-26), for the next session
- BUG: a defeat at Cerberus (Book 1 ch. 5 boss, enemy 7) froze the game. Log build/device/cerberus_log.txt (local, not in git): the enemy's attack
  took Lex to 0 at 2105 s ("battle state: ATTACK -> DYING"), then nothing: no "battle over: ReturnToChapterSelect(Lex lost)"; at 2112 a click was refused
  ("CanSelect said no"); the owner quit at 2179. Defeats in chapter 1 work (attack_test 2f'). Reproduce on PC: --start 5:7 --prior-done, Lex at a
  quarter heart, a short word, wait for Cerberus's reply. Suspects: a boss-only path after DYING (mBossState, Hephaestus's panel, Cerberus's heads).
- Potions on the Vita at Cerberus: the presses reached gBattleEngine:UseItem (log lines "potion: slot N"); the owner's saved profile replayed on PC
  (build/device/owner_profile.dat) drinks fine at below-full health (1 -> 3 hearts, 11 -> 10 potions). The presses at 2103 s came during the enemy's
  attack (CanClickItems says no outside Lex's idle turn, as in the original). Check: at full health a health potion does nothing (5/5 hearts in the
  profile); presses at 2015-2054 s: what state was Lex in (stunned at 2052)? Maybe show why a potion was refused (sound or a log line).
- Installed on the Vita 2026-11-26 (build c346894): smashed tiles count down, Scramble keeps marked tiles. The owner's next session log (2.6 k s): no errors, two chapters won.

## Device checks queued (the Vita offline, 2026-12-02)
- Widescreen: now 15% (6a95671). The owner saw it on the Vita 2026-12-02: "it looks great". The device loop ran with it on (taps follow the log line,
  a battle won). Screen capture still returns frame_unavailable, so the agent has no screenshots.
- The Aegis of Athena: after the owner fights with it, read the 'enemy attack over: Lex health' lines (f3d8019): the script takes 1 heart off each hit,
  so hits of 1 heart or less do nothing; anything larger negated would be a bug.
- Gems: Scramble keeps them without new ones (63194d1); an overkill's gem appears on the board; a won chapter's board (letters + gems) starts the next.
- Not yet stretch-aware: scripts/vita_agent/menu_check.sh and tome_check.sh still tap at the 4:3 positions.

## Tooltips and arrow hints (the owner, 2026-12-06) [done]
- Tooltips (src/engine/tooltip.inc): potions, XP bar, health bars, status icons, gem tiles, the mini-map; the mouse on the PC, the pad's focus (tile, potion)
  on the Vita; Options' "Disable tooltips". Arrow hints now drawn in the battle and on the map too (minigame.inc's drawing, matched to the owner's frame):
  a blocking hint takes the next click, a closeable one closes on a click on its box, R closes the one shown. In headless tests they close themselves (as
  dialogs). Ran on the Vita (driven by the agent): the health potion's tooltip under the pad's focus. The tooltip box's look is ours, TODO(verify).
- Options: Credits from the main menu (credits over the menu). Tome: opens with the first creature's page; the menu re-reads unlocks after a battle.
