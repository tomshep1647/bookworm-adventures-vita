# Mini-games (T43): the contract and the plan (2026-11-24)

Three games, all scripts (scripts/MiniGames/: MiniGame base, LetterRip, LinkNSpell, WordMaster, with their *Data files). What the C++ did around them
is read from the call sites below; anything not seen there is marked TODO(verify) in the code.

## Two ways in
- **Adventure: map nodes.** Each book registers its mini-games as chapters of the map (Book1: `t:AddMiniGame(1, "LetterRip", 276, 206, ...)`,
  2 WordMaster, 3 LinkNSpell; header and map text, and the five prizes, e.g. Letter Rip: HealthItem x5). They share `Book.mChapters` with the
  real chapters (mIsMiniGame = true; mChapterNumber 100 + n: Letter Rip is 100 in Book 1, seen in a PC run). A click on a node is
  `Book:ClickedChapter(chapter)` (Book:MouseUp; a mini-game only when mMiniGameEnabled), which warps Lex there at once. The pad (ours) only moves the
  selection: it clears every chapter's mSelected (SelectChapter never does; Book:SetupChapter does after it) and calls SelectChapter(num, is_minigame);
  Cross is Continue, which warps straight into a selected mini-game. A won chapter enables the mini-game it names (`mEnablesMiniGame`, BattleEngine,
  profile EnabledMiniGames); playing it disables it again (BookManager:ChapterCompleted).
- **Main menu: the hut** ("unlocked mode", after Book 2): main.StartMinigameFromMainMenu, MINIGAME_REG_TABLE (book1_init: class + menu button image),
  laid out by data/layout_minihut.xml (Lex, Moxie, a dialog box with IMAGE_MINIMENU_TITLE, "Welcome back, <name>!", "Choose a mini-game to continue!").

## The chain from the map
`BookManager:ContinueButtonPressed` -> for a mini-game the Lex warp at once (for a real chapter while a mini-game waits, first
`Book:PromptToPlayMiniGame()`: DoYesNoDialog "skip Moxie's mini-game?", profile MiniGamePrompting) -> `SetupChapter` ->
`gCApp:DoCSToGameTransition()` (ours: curtain, eng_restart) -> `BookManager:StartGame` -> `Book:StartGame(chapter)` -> for a mini-game:
**`gCApp:StartMiniGame(class, pool_x, pool_y, pool_dx, pool_dy, cols, rows, default_pool, hide_tiles_on_pause)`** (values from the class's
`GetSetupData()`, kept in chapter.mMiniGameParamTable; Word Master: 75, 437, 0, 0, 13, 2, "A..Z", false). The C++ then made the board with that
tile pool and called **`gBoard:InitMiniGame(class)`** (Board.lua: `gMiniGame = <class>:new()`, `gMiniGame:InitMiniGame(unpack(mClassParams))`).
`MiniGame:InitMiniGame` loads its resources (StartLoadChapterResources: MiniGameCommon, moxie.pam, Lex.pam), turns the Attack button into Submit
(`ChangeAttackBtnImage(IMAGE_MINICOMMON_BTN_SUBMIT)`, `SetAttackBtnPos(277, 550)`, disabled until a valid word).

## What the C++ must provide (beyond the battle's board, which the games reuse: GridGetTile, ValidateWord, SetAttackDisabled, overlays)
- the mini-game CObj: `SlideTile` (12 sites), `CloneTile` (5), `DeleteTile` (3); the tile pool laid out from StartMiniGame's arguments.
- callbacks into gMiniGame: Update, UpdateF(frac), DrawUnderTiles / DrawAboveTiles / DrawOverlay (g), MouseDown / MouseMove, TileSelected,
  CanSelectTile (TileEngine asks it), TileFinishedMoving, AboutToDeleteTile, SubmitPressed, Cleanup.
- gCApp: StartMiniGame, AddBonusText / UpdateBonusText / DrawBonusText / RemoveAllBonusText (floating score text), DoYesNoDialog, DoGenericDialog,
  UnlockedMiniGameComplete, DoHighScoreScreenFromMG; already there: PlaySample(MinTime), PlaySongWhenDone, NumToCommaStr, DoPointerCursor.
- prizes: the end scene (MiniGame:DoEndGameScene: banners "Well done" / "Nice try" / "Winnings", stars) awards the chapter's prizes; gem prizes go
  through profile MiniGameGemAwards (TileEngine:AwardMiniGameGems puts them on the next battle's board).

## Step 1 (done on PC): the scripts' dialogs and the map
src/engine/sdialog.inc: gCApp:DoGenericDialog / DoYesNoDialog (IMAGE_DIALOG box sized to the text, colour codes, OK or YES/NO, the pad); the map's pad cycles
the open chapters and the enabled mini-games (selection only; Cross = Continue); DoCSToGameTransition keeps the mini-game flag (g_minigame) for the restart.
PC run (attack_test T43): chapter 3 won -> the map -> Right selects Letter Rip (100) -> Cross -> the curtain -> "battle: mini-game 100" ->
MISSING App:StartMiniGame (step 2).

## Step 2 (done on PC, 2026-11-25): the host, and Letter Rip played through
src/engine/minigame.inc: gCApp:StartMiniGame lays out the pool (cols x rows at pool_x/y, step gTileWidth + dx), makes Board + TileEngine without a BattleEngine and
calls gLuaBoard:InitMiniGame(class). Tiles: SlideTile (speed read as the fraction of the path per update, TODO(verify)), CloneTile, DeleteTile, Select, IsSelected,
IsMoving, GetX/Y, GetTargetX/Y. A click: gMiniGame:MouseDown, then the Submit button (ChangeAttackBtnImage / SetAttackBtnPos), Menu, or a tile (gTileEngine:CanSelect
-> gMiniGame:TileSelected(t, selected, is_clone)). Frame: gMiniGame:Update, gTileEngine:Update, tiles' Update and motion at 100 Hz, UpdateF; draw DrawUnderTiles,
the tiles (gTileEngine:Draw), DrawAboveTiles, Submit, Menu, DrawOverlay, hints, dialogs, the battle menu, the curtain.
Arrow hints (the tutorial's "Hint!" bubbles) are drawn in mini-games from IMAGE_HINT_ARROW_* (measured on the owner's MiniGame1LetterRip.png); a click closes the
top one and calls its callback. The end: MiniGame:MouseDown -> DoCurtainTransition(true, "gMiniGame:Cleanup") -> ReturnToChapterSelect(true) -> the map (the host
leaves mini-game mode), then the opening's callback MiniGame.DoConvPanel (Moxie's line). attack_test 2v'.
Ran on the Vita (driven by the agent, 2026-11-25, scripts/vita_agent_test.sh --start 100:1 --minigame, a fresh profile): Letter Rip on PLANETS, the welcome, three hints
closed by taps, the countdown, LATENS tapped in and submitted with Square (listed, the first prize lit, the clock at 36), the clock run out, "Well Done!" with two
potions, a tap, the map with Moxie's line. Found there: the clock ran below zero when the debug start skipped enabling the mini-game (fixed: the debug start enables it).
Word Master and Link 'n Spell ran on the Vita too (driven by the agent, 2026-11-25, --start 1:200:1 / 1:300:1 --minigame): Word Master TABER then SHINY (the
second row comes pre-filled with the letters the first guess got right in place) -> "Well Done!", the mystery word, five prizes -> the map; Link 'n Spell AFFIXAL
(seven tiles silver) -> the clock out -> "Nice Try!" with one potion -> the map. No missing native, no script error.
Not yet: the hint's pulse glow; bonus text (unlocked mode); Word Master and Link 'n Spell (next); the hut (unlocked mode).

## Step 6 (done 2026-11-25): the hut and unlocked mode
src/engine/hut.inc: the main menu's tent (profile UnlockedMiniGames) opens the hut, laid out from data/layout_minihut.xml (background, Lex, Moxie, the box,
IMAGE_MINIMENU_TITLE, "Welcome back, <user>!", "Choose a mini-game to continue!"); one button per main.MINIGAME_REG_TABLE entry plus Main Menu, in a 2 x 2 grid in
the background's lower panel (ours, TODO(verify): no frame of the original's hut yet). A game: the curtain, a fresh engine, main.StartMinigameFromMainMenu(class)
(unlocked mode: the "helpful tooltips?" question, score and multipliers); its end: gCApp:UnlockedMiniGameComplete -> the curtain -> gMiniGame:Cleanup ->
gCApp:DoHighScoreScreenFromMG (the high-score screen is not built) -> the hut again. Debug mode (Select) + Square on the main menu unlocks it (device tests).
Ran on the Vita (driven by the agent, scripts/vita_agent_test.sh --hut): the hut, Letter Rip from it (STROLLING, ROLLINGS for 800 points), the clock out, a tap,
the hut again. attack_test 2v5. Not built: the floating bonus text (AddBonusText), the high-score screen.

## Plan (one step per commit, PC test first, then the Vita)
1. [done 2026-11-24, PC] The map picks a mini-game node (pad: the mini-game nodes join the Left/Right cycle with is_minigame = true) and the restart keeps the flag.
2. [done 2026-11-25, PC] gCApp:StartMiniGame + gBoard:InitMiniGame: Letter Rip comes up (board, pool, Submit); missing natives logged, not guessed.
3. [done 2026-11-25, PC; the pad owed] Letter Rip playable: tiles, words, timer, end scene, prize, back to the map. attack_test case.
4. [done 2026-11-25, PC] Word Master (GridGetTile on the pool, tile SetXY, tiles drawn in batches of 16), then Link 'n Spell (no new natives). Each book
   has all three (Book:AddMiniGame(n, ...) numbers them 100 * n: Book 1 = Letter Rip 100, Word Master 200, Link 'n Spell 300). attack_test 2v'' and 2v4.
5. The hut from the main menu (unlocked mode, layout_minihut.xml), high scores.
Layout comes from the scripts and data; frames of the original (NEEDS_HUMAN A4) only refine it.

## The pad (2026-11-25, ours: the original was played with the mouse)
minigame.inc "the pad in a mini-game": a cursor over the live tiles moved by position (the battle's frame), Down past the tiles = Submit (lit) or Menu,
Up back. Cross: dialog / hint / the end scene's click anywhere / the button / a click on the tile; Circle: the word's last letter clicked away
(mSelectedTiles, Word Master's current line); Triangle: the original's right click (MouseDown click_count -1, every game clears the word); Square: Submit.
Greyed tiles (mDisabled) are skipped; the first press lands on the pool, not Word Master's given letter. attack_test 2v6.
Ran on the Vita (driven by the agent, 2026-11-25, `scripts/vita_agent_test.sh --start 1:100:1 --minigame --pad`, buttons only): Letter Rip on SELECTION, Cross on
the welcome and the three hints, Right/Cross picked S L E (the frame moved off each greyed letter), Circle took back E, Triangle cleared, Down to Menu
(Submit grey), Up back, the clock out, Cross on the end scene -> the map.
