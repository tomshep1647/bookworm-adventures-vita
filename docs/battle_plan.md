# Battle plan: the first battle on PC

Goal: Chapter 1 of Book 1, the Trojan Warrior, playable in the SDL2 window. Planning only; nothing here has been built or run.
Evidence: `build/pseudo` (rough pseudo-Lua, so line order and some operands are unreliable), docs/engine_api.md, docs/pam_natives.md,
docs/mainmenu.md, `src/engine/engine.c` (what is registered today). Everything about the C++ side is **inferred from the scripts'
call sites**, not observed, and is marked TODO(verify).

**Stage correction.** In `books/Book1.lua` chapter 1 runs TrojanSpearman, **TrojanWarrior**, WarHound, TrojanCaptain, Alexander,
Polydamas. The Warrior is stage 2; stage 1 is the Spearman. `Book:LoadChapterResources` starts at `profile CurrentStage` when `InGame`
is true, so we can start on the Warrior by setting both keys, but a normal first battle is the Spearman. Both use the same
scripts (`PAMBasedEnemy`, `PAMAttackWrapper`, `DamageEffect`), so the plan builds the Spearman first and gets the Warrior for free.
Decision for the owner: milestone target = Spearman (stage 1) or Warrior (stage 2)?

## 1. From the Adventure click to the first battle
Today `mainmenu` only logs "not built yet" on Adventure. Order, from the bytecode and the exe's list of Lua entry points:

1. **Click** (C++ in the original). `main.NeedsIntroCutscene` decides about the intro movie; we skip it and go on (`gBookManager:MMCutsceneDone` is the hook it would end in).
2. **Create `gBookManager`** (C++ calls the registered constructor `BookManager.NewCObject`, then `Init`). `Book1` is built by `Init` (`AddChapter`, `AddEnemy`, `ChapterConnect`).
3. **`SelectBookNumber(book, true, true)`**: `Book:LoadChapterSelScreenResources` loads the map art; with exactly one open chapter (fresh profile) it also calls `SelectChapter(1)`. C++: the menu-to-map transition (no script calls one; the scripts only call `DoCSToMMTransition` for the way back), frame 02 `world map`.
4. **Map screen** (Lua draws it, C++ hosts the buttons: `mCObj:SetButtonState/PositionButton/GetButtonY`, 40 sites). Click on a chapter -> `Book:MouseUp/ClickedChapter`; Continue -> `BookManager:ContinueButtonPressed` (Lex warp animation + `SOUND_LEX_WARPOUT`) -> `SetupChapter` -> `gCApp:DoCSToGameTransition()`.
5. **C++ at the transition** (curtain closes, loading screen, frame 03 / `native/loadingscreen.png`: 28 messages in the exe, red progress bar), then it calls **`gBookManager:StartGame`** -> `Book:StartGame(chapter)`.
6. **`Book:LoadChapterResources`**: `GetChapterScripts` (a `loadstring` of `__Book1GetChapterScripts(n)` from `packs/Book1`), `dofile` of each creature script, `PAMAnimator:new` for every `GetInitialChapterResources()` pam, then **`gCApp:StartLoadChapterResources(continuing, list)`**. The list entries carry `mType` (2 = pam), `mString`, `mStrParameter` (callback), `mIntParameter` (pam id).
7. After it returns: stage number, `chapter.mStageSetupPtrs`, `gBattleEngine:SetupCombatants` (player, enemy, `SetState(BE_IDLE)`), `InitChapterStart` (arena fore/mid-ground pams play `"stage<n>"`, `main.LoadLexData`, `mEnemyPtr:ChapterInit`), `gTileEngine:ComputePipCels`, `profile InGame/CurrentStage`, `enemy:PlaySong`, then `ProcessCutScenes`.
8. Then the engine's frame loop: C++ calls `gBattleEngine:Draw...`, `gTileEngine:Draw`, `Update/UpdateF`, and forwards mouse to `gLuaBoard:Mouse*` -> `gBattleEngine:Mouse*`.

**What our C side must do**, not in any script:
- Create `gBoard`, `gTileEngine`, `gBattleEngine` (+ `ArrowHint*`, `StatsBook`) inside `StartLoadChapterResources`. Evidence: `Book:StartGame` takes the "continue from checkpoint" branch if `gBoard ~= nil`, and the code after `StartLoadChapterResources` already calls `gBoard:`, so Board must not exist before and must exist after. TODO(verify).
- Load the resources of the list (images, pams, sounds) and show the loading screen. Whether the load is synchronous is unknown; `ChapterLoadThreadProc` is called by `BookManager` but no script defines it on `Book`. We load synchronously.
- Publish `gLinkedObjectTable[obj]` (Lex uses `.DirLeft/.DirUp/.DirDown` on it), `gTilesWide/gTilesHigh`, `gBoard`, `gLuaBoard`.
- **Shortcut for the first milestones:** skip steps 3-4 (map, Lex warp) and call `SelectBookNumber(1,true,true)` then `StartGame()` straight from the menu; the map is its own later milestone. TODO(verify) that the open-chapter shortcut runs clean.

## 2. What the battle needs that we do not have
Counts are **static call sites** in about 30 battle-related script files plus `tiles/ effects/ attacks/ defenses/` (an upper bound for the
first battle; not executed counts). "Have" is `engine.c` as of commit 0bc12f2.

| group | names / sites | have | missing, by weight |
|---|---|---|---|
| graphics `g:` | 22 / 684 | 13 names (all the common ones) | `WriteWordWrapped` 30, `DrawImageBox` 7, `DrawImageRotated` 4 (+`F` 2), `DrawImageTiled` 3, `SetScale` 3, `PolyFillAA` 2, `DrawImageMirror`, `GetColorizeImages`, `GetColorizedAlpha` |
| app `gCApp:` | 50 / 180 | `GetImage`, 13 audio names as silent stubs | 36 names / 102 sites. Real: `StartLoadChapterResources`, `DoCurtainTransition` 4 + `DoingCurtainTransition` 8, `DoCSToGameTransition`, `AddDialog`/`DoGenericDialog` 7, `GetWordWrappedHeight`, `BreakupString`, `ReturnToChapterSelect`, `DoGameToMMTransition`. Stub: `Is3DAccelerated` 15 (return a constant), `MakeTooltip/RemoveTooltip/EnableTooltips` 16, `RegistryRead/Write` 14 (in memory), `ClearUpdateBacklog` 5, `ShowingConversationPanel`, `MakeGrayscale/Sepia`, the hydra/arena/stats-book ones (not this battle) |
| `gBoard:` (C++ Board) | 31 / ~146 | none | grid + tile ops: `GridGetTile` 12, `GetRandomizedTiles` 10, `DeselectAllTiles` 6, `RehupMouse` 11, `ValidateWord` 3, `CheckIfWordStillValid`, `GetRandomizedAdjacentTiles`, `Scramble`; buttons: `SetAttackDisabled` 17, `SetScrambleDisabled` 16, `ChangeAttackBtnImage`, `SetAttackBtnPos`, `EnableAttackBtnPAM`; overlays: `Add/RemoveOverlayCallback` 22, `DrawArrowHintsAboveOverlay`; `IsPaused` 6, `DoLevelUp` 3, zoom (`DoZoom`, `GetZoomValue`... 7, boss only) |
| tiles via `gTileEngine.mCObj:` and tile pointers | ~14 names / ~40 | none | `SlideTile` 12, `CreateTile` 2, `DeleteTile` 6, `CloneTile`; `ptr:` `Select`, `GetX/GetY`, `IsMoving/IsFalling/GetFallTarget`, `MaxAlpha`, `LuaSetScale`; `mCObj:` on a tile `IsHilited` 4, `GetRow/GetCol` |
| widgets via `mCObj:` | 83 / 215 in total, mostly the generic `LuaApp/LuaWidget` factory (`CreateLua*Widget`, mouse and key callbacks) | none | battle: `BattleEngine.mCObj:SetState/GetState` 39 (+ `Bounce`), `TileEngine.mCObj:GetState`; the Lua widget base (`LuaWidget.new(theCObj)`, `AddWidget`, `Resize`, `MarkDirty`, `SetVisible`, `SetDisabled`); map: `SetButtonState` 21 and the BookManager set (milestone 0 only) |
| `sexy.` | 19 / 144 | 17 names | `sexy.PlaySample` 9 (silent stub), `GetOffsetRectFromImage` 1. `NextRand` 91 is done |
| `profile.` | 7 / 388 | all (in memory) | `Save` writes nothing yet; fine for now |
| `IMAGE_/FONT_` | 8 names / 126 | all | - |
| sound | 28 `PlaySample` + 10 `PlaySong` sites | stubs | no OGG decoder, no `music.mo3` decoder. Silent until after the battle works |
| engine-side logic | - | - | the **dictionary** (`data/compressed.txt`, decoding is in docs/resources.md) behind `gBoard:ValidateWord` and the `is_valid` flag; the **Lua hook callers**: `Tile:Draw/Update/CanSelect/Selected/Hilited`, `TileEngine:TileXChanged/YChanged/CanSelect/TileStartedMoving/TileStoppedMoving/SubmitPressed/ValidWordSpelled/DeselectedAllTiles` |
| PAM to the screen | - | PAM draws into an image only | `sexy.DrawPopAnim` to the frame target (arena backdrops, Lex, enemy) |

## 3. Milestone ladder (each step is a PNG from a proposed `make battleshot`, which does not exist yet, plus the live window)
| # | you see | compare with | new work |
|---|---|---|---|
| 0 | Adventure click -> curtain -> loading bar -> black battle (log shows the steps in section 1, no map yet) | `03_loading`, `native/loadingscreen` | `gCApp` transition and load natives, object creation, loading screen |
| 1 | empty background: arena fore/mid-ground, panels, health bars, no creatures | `native/battle`, `04_battle_ch1...` (minus creatures) | `DrawPopAnim` to screen, the missing `g:` calls, `BattleEngine:Draw*` layers |
| 2 | Lex and the enemy: engage animation, then both idle; the intro text bubble if the enemy has one | `04` | creature scripts running, `gBattleEngine.mCObj` state, `WriteWordWrapped`, dialogs |
| 3 | the 4x4 letter tiles fall in and rest in the grid | `04`, `22_gem_tiles_board` | C++ Board and TileEngine: grid, `CreateTile`, `SlideTile` physics, the hook calls into `Tile` |
| 4 | tile selection: hover/press, chain of adjacent tiles, tiles lit, the word shows; deselect | `04` | hit testing, adjacency, `CanSelect`, `Select`, drag, Best-words scroll. **Needs the input design (section 5)** |
| 5 | word validation: valid and invalid word colouring, Attack button enabled only for a valid word | `04`, `06` | dictionary, `ValidateWord`, `ValidWordSpelled`, Attack button images/PAM |
| 6 | an attack: tiles fly, Lex attacks, the enemy flinches, health bar drops, damage text and word bubble | `06_attack_word_quarter`, `bursts/attack_quarter_*`, `21_overkill_whomped` | `SubmitTiles`, `AddSpelledWord`, `PAMAttackWrapper`, tile refill, floating text |
| 7 | the enemy's turn: it attacks Lex (damage, flinch), the board comes back, the player's turn returns | `20_stunned_dialog` for the stun variant only | enemy turn state machine, `DamageEffect`, `CanAttack` |
| 8 | victory: the enemy dies, XP/victory banner, stage 2 set up (or return to menu for now) | `09_levelup_banner`, `10_levelup_bar_full` | `EndBattle`, `OnVictoryComplete`, `SetupNextStage`; level-up and treasures stay out |

Each step ends with `make test` green and a commit. Steps 1-3 are drawable on the existing canvas painter; steps 4-8 are state machines and
need the scripts' own logging. Out of scope for the milestone: items and potions, the scramble button's effects, tutorials (see risks), boss
intros, the map screen, treasure room, Arena, mini-games, sound.

## 4. Risks and guessed engine behaviour
1. **The C++ Board is a black box.** Only its Lua hooks are visible: how tiles fall and settle, adjacency (8 neighbours?), whether clicking the previous tile deselects, drag versus click-click, refill order, how the `is_valid` flag and `GetRandomizedTiles` are produced. Frames and the video are the only evidence; every rule goes in as TODO(verify). No disassembly unless the owner asks.
2. **A first-time profile runs a tutorial.** `TileEngine:CanSelect` returns false while `IntroTutorial` is active and `profile NeedsIntroTileHelp` is set; chapter 1 stage 1 also has stage tutorials (`Tutorial.NeedsStageTutorial`). The milestone sets the flags that skip them (names from the scripts, still TODO(verify)), and tutorial mode becomes a later milestone.
3. **Load order and `gBoard`** (section 1): getting the creation order wrong silently takes the checkpoint branch.
4. **Timing.** Scripts assume 100 updates per second (docs/pam_natives.md, unverified on a device); `ClearUpdateBacklog` suggests the original catches up after stalls. Pace updates from a clock, not from vblank.
5. **Text layout.** `WriteWordWrapped` (30 sites), `GetWordWrappedHeight`, `BreakupString`: wrapping, justification and line spacing are guessed from the frames; fonts are done (docs/fonts.md).
6. **Draw modes.** `SetDrawMode` additive (formula is TODO(verify) in docs/mainmenu.md), colourize, rotated and mirrored images, `PolyFillAA` (use unknown).
7. **Quirks already known:** `ClonePAM` gets nil ids (affects tile overlay and altar pams, not this battle); a never-played pam's first frame is undefined.
8. **Memory and speed on the Vita** (not measured): Lua runs on a Cortex-A9; the first battle loads all creature pams eagerly plus the arena art. Add a texture-budget line to the log at milestone 1, and keep the GC log. The PC build proves logic only.
9. **JPEG 2000 backgrounds** use the PNG overlay (`make overlay`); edge pixels differ slightly from the original decoder.

## 5. Which milestones need a Vita input design
- **Milestone 4 (and 5): yes, the main one.** A letter chain needs a design for both inputs:
  - *Touch:* drag across tiles to chain (the `Board:MouseDrag` hook suggests the original did) plus tap-per-tile; tile hit areas must be generous like the menu's (docs/mainmenu.md step 7), but the 4x4 tiles are close together, so the radius needs a test on the device; lifting the finger on the last tile versus on the Attack button needs deciding.
  - *D-pad:* a cursor over the grid (D-pad moves it, Cross adds the tile under it, Circle removes the last tile, Triangle = Attack, Square = scramble) is our proposal; the original had no pad. Cursor starts on the tile nearest the last one.
  - Ask the owner to pick or adjust before writing step 4's Vita side; the PC step 4 uses the mouse only.
- **Milestone 2:** tap or Cross to dismiss a speech bubble (`BattleEngine:MouseDown` already skips intros on any click). Trivial.
- **Milestone 6-8:** the Menu/pause button and "continue" buttons reuse the menu's touch snap and D-pad `mm_nav`; nothing new.
- **Milestones 0, 1, 3:** no input.

## 6. Revised ladder and the original's input (owner's description, after the first build round)
Numbering from here on (supersedes sections 3 and 5 where they differ): **M0** Adventure click starts the battle (map and loading screen skipped);
**M1** background, Lex and the Spearman idling (real PAM natives); **M2** the 4x4 board drawn with the real tile images; **M3** selection and word
display; **M4** dictionary validation, shine and attack. The old M5-M8 (damage detail, enemy turn, victory) follow after M4.

**The original's mouse input (owner):** left-click a tile adds it to the word builder; right-click a tile removes it; right-click on empty space
clears the whole word; a valid word shines; submit is the Attack button (owner, confirmed from the frames), not a click on the word.

What the frames and scripts say about it (no native screenshots needed; the reference frames are the ground truth):
- **Word display (M3).** `reference/04_battle_ch1_trojan_warrior.png` (the file name is wrong: it shows the Trojan Spearman, Chapter 1) has the selected tiles P, L, A
  **out of the grid** (empty cells at their places), in a row in the arena at about x 305-450, y 130-175, on a blue glow, plus a tile Y in motion. So selecting a
  tile moves it up into the word row. The scripts never do this for the battle (the C++ board did); only the mini-games do it themselves with
  `gTileEngine.mCObj:SlideTile(ptr, x, targetY, 0.05, true)` and `ptr:Select(false)` to put it back, which is the same motion, TODO(verify) as evidence.
- **Submit and the shine (M4), confirmed by the owner:** submit is the **Attack button**. It is green and glowing when the word is valid and dim otherwise
  (frame 04: green + halo, with the hint text "click it now"; `native/battle.png`, `06_*` and the bursts: dim grey). In the pak
  `IMAGE_BUTTON_ATTACK` (`images/board/button_attack.jpg`, 1220x60, `cols="5"`) is a strip of **5 cels of 244x60**: 0 green "Attack", 1 a lighter green, 2 a yellow-green,
  3 grey/dim "Attack", 4 red "Immune". The scripts never pick a cel (the C++ Board draws the button); they only call `gBoard:SetAttackDisabled(true,false)` (stun, enemy's
  turn), `ChangeAttackBtnImage(img)` / `ChangeAttackBtnImage()` (Arena only: `IMAGE_TMA_ENEMY_ATTACKING` and back), `EnableAttackBtnPAM(bool)` (the glow: `images/pam/fx_attackbutton.pam`)
  and, for the red cel, `BattleEngine:ClickedImmuneButton` (the C++ calls it when the immune button is clicked; `GetEnemyWordLengthImmunity` says when). So: valid and enabled -> cel 0 plus the fx pam
  glow; invalid or disabled -> cel 3; cels 1 and 2 are most likely hover and pressed (PopCap's usual strip order), TODO(verify, docs/battle_questions.md); cel 4 = immune.
- **The tiles' own glow** is separate: `IMAGE_WORDPOWER_GLOW_LEFT/MIDDLE/RIGHT` (+ `_SMALL`, `_INNER_*`), picked in `Tile.lua` for the first, middle and last tile of the chain,
  drawn additively and pulsing with `TileEngine.mWPBrightness` (30 up to `mWPMaxBrightness`, driven by `TileEngine:Update`): the blue block behind PLA in frame 04.
- **Word in the middle (M3 vs M4).** What the frames show: in frame 04 and in the last burst frame (`attack_quarter_20`: a `Qu` tile has left the grid and floats up into the arena)
  the selected tiles are **out of the grid and in a row in the middle of the arena while the word is being built**, before any submit. The owner's correction says the word appears in the
  middle as the attack animation plays; **no frame in `reference/` shows the attack animation** (`06_attack_word_quarter.png` and the bursts show a dim Attack button and no word
  row; the index text for 06 does not match the image). Until a native screenshot of the attack exists, M3 builds the row from frames 04 / burst 20 and M4's attack animation is
  built from the scripts only; question 5 in docs/battle_questions.md.

**Vita mapping, proposed (for the owner to adjust before M3's Vita build):**

| action | touch | pad |
|---|---|---|
| add a tile | tap it | D-pad moves a cursor over the grid, **✕** adds the tile under it |
| remove a tile | tap a tile that is in the word | **○** removes the last tile (or the one under the cursor if it is in the word) |
| clear the word | **△** only; a touch on empty space does **not** clear (too easy to hit by accident) | **△** |
| submit (attack) | tap the **Attack button**; ignored unless the word is valid | **□**, only when the word is valid |
| scramble | tap the Scramble button | **L** |

Tile hit areas follow the menu's finger rule (docs/mainmenu.md step 7: tight box plus a pad, nearest within a snap limit), re-checked on the device because the tiles are close together.
M3 (selection and word display) needs add/remove/clear and the middle word row; M4 (dictionary validation, the Attack button state and glow, the attack) adds submit and scramble.
Order inside M4: dictionary -> `ValidWordSpelled` -> Attack button cel 0 / 3 and fx pam -> tile glow -> submit -> attack animation (scripts only, see above).

## 7. The readme's rules (owner's `readme.html`, build 1.0.1.100) and what the pak shows
The readme is the owner's own document; below are the rules in our words, with the pak's evidence where it has some (`docs/battle_data.md`, `tools/battle_data.py`).
- **Input and word rules.**
  - Tiles can be taken **from anywhere in the grid; they need not touch** (the readme says so explicitly: "unlike the original Bookworm"). Closes question 1.
  - A word needs at least 3 letters. A valid word sparkles and the Attack button lights.
  - Attack = the button, **Enter** or **4**; potions = **1** health, **2** power-up, **3** purify (a potion does not end the turn).
  - Left-click on a letter of the spelled word removes it **and every tile to its right**. Right-click returns **all** tiles to the grid.
    The owner's description (right-click removes one tile) differs: new question 2 in docs/battle_questions.md.
- **Damage (verified in the pak).** Adjusted word length = sum of letter values, rounded up; base damage in hearts by adjusted length 3..16 =
  0.5, 0.75, 1, 1.5, 2, 2.75, 3.5, 4.5, 5.5, 6.75, 8, 9.5, 11, 13. In the script `gDamageByWordLength` (`TileEngine.luc`, 16 entries, index = length - 1, with 0.25 for lengths 1-2).
  Letter values: A E I O U D G L N R S T 1; B C F H M P 1.25; V W Y 1.5; J K 1.75; X Z 2; Qu 2.75. **Not in any script** (C++ filled `ORIGINAL_LETTER_BONUSES`); our engine fills it from the readme.
  Potions, gems, treasures, attack multipliers and bonus words multiply or add to the base damage.
- **Gems (partly verified).** Percentages in `GEM_BONUS_PCT` (BattleEngine) match the readme: Amethyst 15 (poison 2 turns), Emerald 20 (heal 2 hearts), Sapphire 25 (freeze 1),
  Garnet 30 (weaken 2), Ruby 35 (burn 3), Crystal 50 (purify, shield 1), Diamond 100 (full heal and a potion of each). They add up; counted effects stack as the readme describes.
  Gems are created by words of adjusted length 6+ (`WORD_LENGTH_GEM_SPAWN_CHANCES`: 6 Amethyst, 7 Emerald, 8 Garnet, 9 Sapphire, 10 Ruby, 11 Crystal, 12 Diamond, all 100%).
  The pak also has a **Topaz tile** (`scripts/tiles/TopazTile.luc`, `IMAGE_TILE_TOPAZ_GLOW`) the readme omits.
- **Gating by chapter (book 1).** Lore panel from chapter 3, health potion ch. 3, power-up potion ch. 4, purify ch. 5, Scramble from ch. 4 (it costs a turn), gems after ch. 5,
  XP bar from chapter 2, treasure room after chapter 4. Chapter 1 stage 1 therefore has no lore, no potions and no Scramble: the M2 screenshot shows the lore panel and the
  empty treasure slots because we do not hide them yet (the scripts hide them through the tutorial flags, `docs/battle_questions.md`).
- **Ailments.** Tile: smashed (no damage), locked (unusable), plagued (no damage, spreads); gems immune. Grid: stunned (click the grid, 1 turn), frozen (1 turn), petrified (2 turns).
  Status: poison (constant per turn), bleed (doubles), burn (halves), power down. Purify removes all. All present as effect classes in the pak.
- **Enemy turn.** Each turn the creature counts, chooses an attack by urgency (`docs/battle_data.md`, "Selection"). 155 creatures, 430 attacks, 164 defenses in the Adventure branch.
- **Scoring** (adventure): `(100 x average word length) + level - (10 x deaths)`, letter grades from the readme's table; not needed for the first battle.

## 8. Results: M0, M1, M2 (built together; PC tests green, **not yet run on the Vita**)
Commit 5eab2c2, VPK `bookworm-m2.vpk`. Adventure on the main menu starts the first battle (Trojan Spearman, chapter 1 stage 1) with the map and loading screen skipped.
- **M0, the start (`eng_battle_start`, `src/engine/battle.inc`):** `BookManager` object -> `LoadBookScripts` -> `SelectBookNumber(1, true, false)` -> chapter 1 marked selected ->
  `StartGame`. `gCApp:StartLoadChapterResources` creates `gBoard`, `gTileEngine`, `gBattleEngine` and loads the pams of the list (9 for chapter 1). A fresh profile gets the
  keys the battle reads (level 1, 3 hearts, XP 0; logged as `profile default:`). Skipped on purpose: `BookManager:Setup` and `Book:SelectChapter` (they move the map's buttons).
- **M1, the picture:** `DrawBottomLayer`, `DrawCreatures`, the hearts (`HealthBar:Draw`, called by the C++ in the original: no script calls it), the bottom panel images
  (positions measured with `make findpos` on `reference/native/battle.png`), `Draw`, the buttons, `DrawTopmostLayer`, `DrawOverlay`. Lex and the Spearman idle through the real
  PAM natives. 100 updates/s: `Update` on `gBattleEngine`, `gLuaBoard`, `gTileEngine` and each tile; `UpdateF` once per frame.
- **M2, the board:** 16 tile objects registered as the C++ did (`TileEngine:RegisterTile`), drawn with `TileEngine:Draw(g, false, tile, x, y, ...)` at 301,309 + 50 per cell.
  The letters are a **fixed test board** copied from the reference frame (letter choice is a question), pips come from the letter values (readme).
- **Engine and VM fixes the battle needed (each with its evidence in the code comment):**
  - opcode 37 is a **SETGLOBAL** (`WORD_MASTER_TT = 0`), not a GETGLOBAL;
  - names that the scripts spell two ways (mAltarPAMs/mAltarPAMS, mAnimId/mAnimID, ...) resolve ignoring case on a miss (fixes `Book:Init` and `PAMAnimator:Clone`);
  - `profile.Get(key, flag)` returns nil for a missing key (arg 2 is not a default);
  - `table.setn` no longer creates an `n` field when none exists (Lua 5.0 `luaL_setn`; `gTileTable` is walked with `pairs`);
  - the other manifests (`Book1.xml`, `tiles.xml`, ...) are loaded with `resources.xml` (607 images instead of 370);
  - `DrawImage` takes `Rect` tables (`Rect()` in Common.lua), plus `DrawImageTiled/Box`, `SetScale`, `WriteWordWrapped`, `GetWordWrappedHeight`, created images drawn on the screen;
  - `convpanel.*` (the dialog panel, C++ in the original) is a table of no-ops: **intro dialogs never show and their callbacks never fire**.
- **Still stubbed, logged:** `CObj:SetScrambleVisible/Disabled` and `SetAttackDisabled` are kept as button state; 3 `Tooltip` methods; audio (silent); everything else on the Board (`gBoard:*`)
  logs `MISSING native` once when reached. At this point 2 missing natives are reached in 3 s of play (`App:BreakupString`, `App:GetImage variant (sepia/grayscale)`; the second is built since T4, section 12).
- **Differences from the reference frames:** the lore panel and the empty treasure slots show (the original hides them in chapter 1 stage 1 through the tutorial flags, which we do not run);
  frame 04 also has the tutorial's Hint box. The bottom panel y positions are measured (60-70% of pixels within 12 levels; the rest is covered by UI).

### Native screenshots still needed (800x600 if possible; you can name any as "later")
1. The first seconds after pressing Adventure on a **new profile**, one frame per second (map, Lex warp, curtain, loading, the battle's first frames, the engage animation, any intro dialog box).
2. A battle with **a word in the middle row** that is valid (Attack lit) and one that is not: places the row, the glow and the lit Attack button.
3. **Pressing Attack**: 4-6 frames 0.2 s apart (word flying, Lex attacking, damage text, the enemy flinching).
4. Hover and pressed states of **Attack, Scramble, Menu** and a hovered tile (the tile pops up, tooltip).
5. The **enemy's turn** (an attack on Lex, hearts going down) and the **enemy's death**.
6. The top-left health plate close up (to settle the backdrop's size).

## 9. Results: M3 and M4 (PC tests green; Vita input written but **not run on the device**)
Selection, the word row, the dictionary, the sparkle and the Attack button. No damage, no enemy turn: pressing Attack on a valid word only logs `attack pressed with WORD`.
- **Start state:** the profile is one that has seen chapter 1's tutorial (`SeenStageDialog`, `NeedsIntroTileHelp = false`), so the enemy engages by itself and tiles can be chosen in any order.
  Without it the enemy waits for the intro dialogs (`convpanel`, not built) and `TileEngine:CanSelect` forces the tutorial's letter order (frame 04 is that tutorial).
  Frame 04 stays as the reference for the Warrior's post-fight state, as the owner said (its name plate reads "Trojan Spearman").
- **Rules (readme):** any tile in any order, left-click adds, left-click on a spelled letter removes it and all tiles to its right, right-click returns all, Enter or 4 attacks (only when lit),
  3+ letters, the Qu tile counts as QU. Selected tiles slide (0.15 s, a guess) to a row centred on x 400, tile tops at y 128, 50 px per slot (frame 04); the grid cell stays empty.
  The C++ hooks follow the scripts: `CanSelect(tile, x, y)`, `Tile:Selected(bool)`, `TileStartedMoving/TileXYChanged/TileStoppedMoving`, `ValidWordSpelled(is_valid, n, tiles...)`
  after every change (it starts the sparkle particles, the pulsing glow and Lex's word-power bubble), `DeselectedAllTiles`, hover through `Tile:Hilited`.
- **Dictionary:** `data/compressed.txt` decoded at first use: 167,624 words, 1.6 MB, alphabetical (checked at load), binary search, case-insensitive. Also `gBoard:ValidateWord`.
- **Attack button:** cel 0 (green) when the word is valid, cel 3 (grey) otherwise; cel 1 on hover, 2 pressed (guesses); a glow `fx_attackbutton.pam` is drawn behind the lit button
  (placement guessed, not yet seen in the window: TODO(verify)).
- **Letters:** the board is a **placeholder** draw (Scrabble tile weights, at least 5 vowels counting the scripts' `VOWELS` list A E I O U **Y**), TODO(verify); tests fix the board.
- **PC input:** left/right mouse, Enter or 4, Backspace (removes the last), Esc quits. **Vita input (not on a device yet):** tap a tile to add, tap a spelled letter to remove it and the ones after,
  D-pad moves a cursor over the grid (the tile's hover glow, plus our overlay: a saturated yellow 4 px frame around the tile's edge with a dark 2 px outline outside it
  and a soft additive glow, pulsing 70-100% alpha at 2 Hz on the update clock; `cursor_draw` in battle.inc, on in the Vita app via `eng_cursor_overlay`, `build/battle --cursor`
  on PC; the game's scripts and art are unchanged). The cursor rests only on tiles still on the board (rules in src/engine/gridcur.h, unit test tests/gridcurtest.c):
  a press goes to the nearest tile along the row/column, else to the nearest column/row on that side, else stays (no wrap); when its tile is picked it jumps to the
  nearest tile (last direction first, then reading order); with no tiles left it hides and comes back when one returns; returning tiles do not move it. ✕ adds, ○ removes the last, △ clears all, □ attacks only when lit, L logs "scramble later";
  touch on empty space does nothing. The finger counts as a left click on touch-down (taps).
- **Checks (`make test`):** add three tiles, valid word, Attack lit; click the 2nd and the 1st spelled letter; an invalid word keeps Attack dim; right-click clears; a tile is not added twice;
  Enter, 4 and □ each attack once on a valid word and never on an invalid one; Qu spells QUAIL; dictionary: 3-letter minimum, case-insensitive; the D-pad cursor path.

## 10. Results: M5, the attack (PC tests green; **not run on the Vita**)
Pressing Attack (button, Enter, 4, or □) on a valid word runs the game's own Lua attack; our C supplies only what the C++ Board did and the natives the path reaches.
- **The submit (`do_attack`, battle.inc), from the exe's strings in this order:** `gBattleEngine:CanSubmitTiles()` (its body returns nothing; only an explicit false
  would stop us), `gTileEngine:SubmitPressed(word)`, `gBattleEngine.mSubmittedTilePtrs` = the tile objects in word order (0-based), `gBattleEngine:SubmitTiles(n_tiles, word)`.
  TODO(verify) the order. From there the scripts do everything: `Lex:IsReady` -> `UpdateState` -> `StartAttackSequence` -> `LexDefaultAttack` (its PAM label picked by
  word value, the game's own attack PAMs and star effects play) -> `GetFullWordValue` -> `DamageEffect` -> the enemy's `DecHealth` and heart bar. The enemy's turn follows
  by itself (the Spearman's spear, `DamageEffect` 0.25), then the player's turn returns. When the enemy dies the scripts run its death and start the next stage
  (stage 2, the Trojan Warrior, 2 hearts): `DYING -> RESTART_BATTLE -> IDLE`.
- **What was missing (each found by running the path; logged when reached):**
  - **`BE_UNDEFINED .. BE_MISC`**, the BattleEngine state constants (C++ names in the exe, no script defines them). Without them every `SetState(self.BE_IDLE)` stored nil
    and the state machine never left "undefined", so no attack could ever start. Values = the exe's string order 0..10, TODO(verify) (only distinctness matters).
  - profile default **`OffenseBonusPct = 0`** (`main.LoadLexData` overwrites Lex's 0 with the profile value; nil broke `GetFullWordValue`).
  - **`gArrowHintManager`** (a C++ widget) and its **ArrowHint** objects: Lex's low-health hint fires after the first exchange. Hints are created (so the scripts go on)
    but not drawn; every hint method is a stub logged once. `DirLeft/DirRight/DirUp/DirDown` = 0..3, TODO(verify).
  - tile **`GetRow`/`GetCol`/`IsFalling`**, **`gTileEngine.mCObj:CreateTile/DeleteTile`** (scratch tiles for the best-words scroll after an enemy dies; argument meaning unknown),
    **`Image:GetCelRect`**, **`Graphics:GetColorizeImages`**, silent stubs `sexy.PlaySample` and `Tooltip:SlideActivationRegion`.
  - `DeselectAllTiles` is ignored while a submitted word is in play (the death path calls it mid-attack; it used to put the word back).
- **The word** (TASKS.md T1, the owner, 2026-11-19, from the original game): it disappears when Attack is pressed (not drawn from the next frame) and
  is not on screen during Lex's attack. The tile objects live on (the scripts hold them in `mSubmittedTileTables`) until the BattleEngine leaves `BE_ATTACK`,
  then they are deleted and the board refills (M6); their cells show as gaps meanwhile. Script evidence: no script draws or keeps the submitted tiles. Input is
  ignored while the word is out; Attack is dim. Test: `attack_test.py` (`frame` command: word-row tiles drawn).
- **Damage is the scripts':** `gDamageByWordLength[round(sum of letter values) - 1]` (`math.round` = half up, so question 10 is settled by the script: 11.5 -> 12),
  plus gem bonuses rounded up to a quarter heart, plus `base x OffenseBonusPct`. **Test (`tests/attack_test.py`, `make test`):** computes the expected damage from the readme's
  tables and checks the log line `attack over: WORD did X damage (enemy health A -> B)`: BUD (3 letters, 3.25 -> 3: 0.5), POINTED (7, 7.25 -> 7: 2), DESCRIPTION
  (11, 11.5 -> 12: 6.75), BUD with an Amethyst on the D (0.5 + 15% -> 0.75; its poison then takes 0.25 more on the enemy's turn). The game's `gDamageByWordLength`
  equals the readme's table. The enemy gets 40 hearts in the test so the long words do not kill it.
- **Log lines (Vita):** `attack: WORD (n tiles) submitted ...; enemy health H`, `battle state: A -> B` on every BattleEngine state change, `attack over: WORD did X damage ...`,
  `arrow hint N added`, and `MISSING native ...` / `stub (silent) native ...` once per name when reached.
- **Soak:** `build/soak` no longer presses Attack by default (`--attack` does): the cycle spells on a fixed board, and a real attack takes the tiles away.

## 11. Results: M6, the refill (PC tests green; **not run on the Vita**)
When Lex's attack is over (the BattleEngine leaves `BE_ATTACK`), the word's tiles are deleted as the C++ `DeleteTile` would (`UnregisterTile`, the Lua tile's `Destructor`,
unlinked) and the board refills (`refill` in battle.inc; no script does this, it was the C++ Board):
- **Gravity:** in each column the remaining tiles fall into the gaps, in order; new tiles start stacked above the grid and fall into the top cells. Falls are eased like
  gravity (t^2 over 0.3 s), slides to and from the word row stay linear (0.15 s); both TODO(verify), question 17. While tiles fall, the grid's tiles are clipped at the
  grid's top edge so the new ones come out from behind it (a new `clip` hook on the painters: canvas, SDL GPU, and the Vita-mode software backend).
- **Letters:** a **placeholder** draw, one letter at a time from the same Scrabble weights as the first board (question 9). TODO(verify).
- **Then `gBattleEngine:CreateBonusTiles(new tiles...)`**, as the C++ called it: with the profile's `AllowGems` (not in chapter 1) it puts a gem on one new tile for a long word.
- **Pad focus on the buttons (TASKS.md T2, ours):** grey buttons are skipped (the owner's choice). Down from the bottom grid row (or wherever nothing is below)
  goes to Attack when it is lit, else to the enabled button on that half (Scramble left, Menu right), else the other; Left/Right go to the next enabled button
  (no wrap); Up returns to the grid (Attack: the tile nearest the column the focus left; Scramble: bottom-left; Menu: bottom-right). If the focused button turns
  grey (Attack after the submit, or the word stops being valid) the focus returns to the grid. The focused button gets the cursor's pulsing yellow frame (the
  glow nine-sliced to the button) and Attack shows its hover cel. ✕ activates (Menu and Scramble only log: not built). □ still submits directly wherever the
  focus is. In chapter 1 (Scramble grey) Down goes to Attack with a valid word and to Menu without one. Rules: `gridcur_focus_move` (src/engine/gridcur.h);
  tests: `tests/gridcurtest.c`, `tests/attack_test.py` (T2 lines).
- The D-pad cursor stays on its tile while it falls; with no tiles under it, it moves to the nearest tile (M3 rules).
- **Log:** `refill: N tile(s) fell into gaps, M new tile(s) ...` and the board after the refill on the `attack over:` line.
- **Tests (`tests/attack_test.py`, `make test`):** after DESCRIPTION all 16 cells hold tiles and the 5 unused letters are still there; after JUT (cells 10, 11, 13 of DSBT/UBRR/AOJU/UTIA)
  the board reads `D???/USBT/ABRR/UOIA` (the tiles above the gaps fell one row); **8 turns in a row** on refilled boards (any valid 3-letter word, both sides given
  500 hearts): every attack completes, the board is full after each refill, and after a full collection pams, linked objects and registry entries do not grow
  (tables +90 over 6 turns: the scripts' word history lists).

### What needs a native screenshot or clip from the owner (M5/M6)
1. **Pressing Attack** on a 3-5 letter word: frames 0.1-0.2 s apart from the press until the new tiles have landed. Settles where the word is shown during the attack,
   when the used tiles leave and how (fly, fade, shrink), whether the remaining tiles fall (gravity) or new tiles appear in place, the fall's speed, and whether new tiles
   arrive during or after Lex's attack (questions 4, 6, 17).
2. **The damage text** (if any) over the enemy and the heart bar dropping, same clip.
3. **An arrow hint** (the pointing bubble Lex shows, e.g. after the first exchange or on low health): we create them but draw nothing.
4. **The enemy's death and the walk to stage 2**, to compare with what the scripts now do on their own.
5. **A few fresh boards after attacks** (just the grid), for the letter draw (question 9).

## 12. Results: T4, the enemy's turn (PC tests green; **not yet run on the Vita**: it was off the network, 2026-11-20)
- **The enemy's attack already ran end to end** (state machine `IDLE -> PRE_ATTACK -> ATTACK -> SWAP -> IDLE`, the Spearman's `attack1` PAM, its one attack
  `DamageEffect(0.25)` from TrojanSpearman.lua). attack_test: Lex 3 -> 2.75 hearts after BUD, then the player's turn returns.
- **Lex's hearts were not drawn:** Lex.lua:168 copies `profile.Get("AllowHealthBar")` into `mDisplayHealthBar`, and the key is only set by
  `Tutorial.SaveFirstProfile` (Tutorial.lua:953) when the first tutorial ends. Our profile skips the tutorial, so it now also sets `AllowHealthBar = true`.
  `AllowXPBar` stays unset (a later tutorial step, `Tutorial.XPConvPanelDone`).
- **Lex's death:** `DYING` plays the death sequence, then `EndBattle` calls `gCApp:DoCurtainTransition(true, "gBattleEngine:CurtainCallbackRTCS", 999999)`, and
  the callback calls `gCApp:ReturnToChapterSelect(...)` then reopens the curtain. Built: the curtain as a stand-in fade to black (0.6 s, TODO(verify) art
  and timing; `CURTAIN_ANIM` under cutscenes/ is a candidate), `DoingCurtainTransition()` true while it runs, the callback string called when closed.
  The map screen is not built, so `ReturnToChapterSelect` stops the battle and the screen stays black with one placeholder line of our own text. What a
  defeat should lead to on the Vita is the owner's call (NEEDS_HUMAN.md).
- **Missing natives:** none reached in a turn or through Lex's death. `GetImage(path, tag)` returns a separate copy under the tag plus `is_new`; the
  scripts convert it themselves with the new `gCApp:MakeSepia` (Book.lua, the chapters' mini-maps) and `gCApp:MakeGrayscale` + `img:SetNumCols`
  (BattleEngine, the status icons, timed mode only). Colour weights TODO(verify).

## 13. Results: T5, victory and the Warrior (PC tests green; ran on the Vita, driven by the agent, 2026-11-20)
- **Attack stayed grey for the whole second stage.** After a win, `CreatureBaseClass:Purify` calls `gBoard:SetAttackDisabled(true, false)` when the
  board holds no valid word. In a battle the scripts never call it with false (only the minigames do), so the C++ Board must have recomputed the button
  with the word. Our flag is now cleared at every word change, before `TileEngine:ValidWordSpelled` (TODO(verify), inferred).
- **Overlay callbacks:** `gBoard:AddOverlayCallback("obj:Method")` / `RemoveOverlayCallback` / `HasOverlays` keep a list. The draw calls the
  registered ones (the battle registers `gBattleEngine:DrawOverlay` for the word-power effect of long words) instead of calling DrawOverlay every frame.
  Reached on the Vita with a 10-letter word (they were MISSING).
- **The RIP marker:** the gravestone ("enemy defeated") appears where the enemy fell, and the arena scrolls on to the next enemy (PC frames).
- attack_test plays 9 turns of 3-letter words: Spearman (stage 1) dies, Warrior (stage 2) dies, War Hound (stage 3) arrives, Lex alive, no MISSING native.
- **Vita** (`VITA_SLOW_PROF=2 scripts/vita_agent_test.sh --enemies 2 --short --turns 12`): 6 turns, the Spearman and the Warrior both killed, the
  enemies' attacks took Lex's hearts down by quarters, both stage changes reached IDLE, no MISSING native.
- **Stage-change frame (T3) still over 50 ms on the Vita:** 54 ms without the profiler (update tick 44 ms). With the profiler on, the tick's time is
  `AnimationClass:new` x241 (the gravestone's and scroll's animations), `WordScroll` line 42 (one call, mostly natives) and `Gravestone` line 5.
- **T3 met on the Vita (driven by the agent), one run after commit 7e8f94e + this change:** stage-change frame 46.4 ms (update 39.4: the tick 36.6 ms, was 44).
  The 7.7 ms was `WordScroll:Create` drawing its 800x50 word strip *stretched* into the scroll: `draw_img_scaled` rasterized both created images in
  software. A recording created image drawn into another one (plain, no clip on the target) is now replayed into it: `canvas_replay` unscaled,
  the new `canvas_replay_scaled` stretched (painter.c). PC frame vs before: only the scroll differs, 3,081 pixels at op and tile edges (corner vs
  centre sampling, as for the screen replay); canvastest section 3 checks it. The scroll's look on the Vita is not yet confirmed by a screenshot
  (the stage captures start after it closes).
- Tried and reverted: a small-block allocator in the VM (the tick got slower on the Vita, 51.5 ms): malloc is not where the time goes.
- Diagnostics kept: `--mat-trace` (PC driver) logs every created image that stops recording; DrawImage calls over `eng_materialize_log_ms` (2 ms)
  are logged with image and target; `make vita VITA_SLOW_PROF=2` also logs natives over 1 ms.

## 14. The curtain and the chapter restart (the owner's answers, 2026-11-20)
- **The curtain** (src/engine/curtain.c): the owner: "a closing curtain on the main menu, closed curtains + loading bar, and then opening curtains into the
  fight". Art: `IMAGE_CURTAIN_ANIM` (11 cels of 402x302, the top-left quarter from closed to almost open, gold cord along the bottom), drawn four times
  mirrored (new `GfxQuad.flip`: SDL flip flags; the software painter mirrors the sampling). Matches the owner's frame reference/23 (the lens-shaped
  gap, the cord across the middle). The cels are split into separate images (the strip is 4422 px, over the Vita's 4096 texture limit) and copied, so
  the curtain draws while the engine restarts. Loading screen: `IMAGE_DIALOG_BANNER_LOADING` over the cord and a bar of `IMAGE_WAIT_BAR` stripes filled
  with real progress (TODO(verify) their placement; no frame of it yet). Timing 0.6 s per move, TODO(verify).
- **Menu -> battle:** Adventure closes the curtain over the menu (menu input ignored meanwhile), the battle loads behind it with the bar, then it opens.
- **In battle:** `gCApp:DoCurtainTransition` drives the same curtain; the callback runs once it is closed; `DoingCurtainTransition()` is true while it
  is not open.
- **Defeat = chapter restart** (the owner's choice): `ReturnToChapterSelect(lost)` keeps the curtain closed; the host calls `eng_restart` (profile
  values kept except chapter progress; Health = MaxHealth; a fresh VM after `battle_reset` clears every battle global), preloads, and opens the
  curtain on stage 1. XP: the scripts themselves reset it on the defeat. A chapter won (its last enemy) still stops on a placeholder line.
- **Vita (driven by the agent), `scripts/vita_agent_test.sh --defeat`:** curtain and loading screen from the menu; debug mode (Select) + Triangle sets Lex
  to a quarter heart; the Spearman's hit, the death, the curtain closing, restart in 5.64 s, the curtain opening on a new board with Lex at 3 hearts.
  No memory growth from the restart (malloc 69.6 MB after vs 77.5 MB after the first preload).

## 15. T7: chapter 1 end to end (PC: attack_test; Vita: see the commit)
What broke, in the order the chapter found it:
- **`App:BreakupString`** (Alexander drops a treasure; its altar text): built. Splits at the '#' marks into a 0-based list of `{mStr, mRed}`
  (common.DrawHilitedTextWrapped joins them with colour codes). `WriteWordWrapped` and `GetWordWrappedHeight` now honour `^RRGGBB^` codes (no width,
  they change the colour; TODO(verify) SexyApp's full syntax).
- **Resource names in another case:** treasures/ArtemisBow.lua builds `"IMAGE_TREASURE_" .. book .. "_" .. n .. "_sml"`; the manifest has
  `TREASURE_1_1_SML`. A new VM hook (`vm_global_miss`) lets the engine resolve `IMAGE_/SOUND_/FONT_/MUSIC_` globals in uppercase on a miss.
- **The boss never started:** OnPanComplete shows a pre-boss dialog (Book1, convpanel) whose completion callback (`NextEnemyDialogComplete`) starts the
  boss sequence. The conversation panel now skips each dialog but fires its finished / generic completion / inactive callbacks on the next update.
- **The chapter's end waited for a click:** clicks now also go to the scripts' Board (`gLuaBoard:MouseDown/MouseUp` -> `gBattleEngine`), as the C++
  board did; on the pad, Cross (or Square, Enter) at END_CHAPTER is a click in the middle of the screen. Then the treasure dialog's callback, the
  curtain and `ReturnToChapterSelect(won)`: the placeholder line (what comes next is the owner's call, NEEDS_HUMAN.md).
- **Errors now carry the Lua call chain** (`errtrace`, logged with FAIL): it found the ArtemisBow line at once.

## 16. T10: the map between chapters (the owner's answer, 2026-11-21; PC: attack_test; **not yet run on the Vita**: it was charging)
The owner: after a won chapter the game goes to the map (choose the next chapter), then the hall of treasure (choose 3 treasures; after chapter 1
there is one), then the next chapter. Both screens are scripts (BookManager + Book: the map; TreasureScreen: the hall). What the C++ did and we now do:
- **The screen switch.** `gCApp:ReturnToChapterSelect(won, ...)` keeps its arguments; once the curtain is closed the engine calls
  `gBookManager:ReturnToChapterSelect` with them (Book:EndChapter, BookManager:ChapterCompleted, the next chapter opens and is selected when it is the
  only one), stops updating the battle and opens the curtain on the map: `gBookManager:Update` per 1/100 s tick, `UpdateF` per frame, `Draw(g, 0, 0)`.
- **BookManager:Setup** (LoadBookScripts + the map's component coordinates) is called at battle start instead of LoadBookScripts alone: no script calls it,
  the C++ did when it made the widget; without it the map's Draw found no coordinates.
- **The widget's constants** `ButtonId_Back/Continue/Options` = 0..2 and `State_Normal .. State_MapSlideIn` = 0..4 (the exe's string order; TODO(verify),
  only distinctness matters).
- **The buttons**: SetButtonState(id, visible, enabled), Get/PositionButton, DisableContinueButton; drawn with the UI_BOOK button images (cel 0, the last
  cel when disabled, TODO(verify)). Back and Options sit in the slots the map's frame art has for them: build/findpos on our map frame drawn without them
  matched cel 0 at (36,489) and (662,489) (94% and 92% of pixels within 12 levels). Continue: centred; its y is the scripts'. Back and Options only log.
- **Input on the map**: a click on Continue, or Cross/Enter, calls `ContinueButtonPressed` (when enabled and `CanClickContinue`); Left/Right step through the
  open chapters (Book:MouseUp's test) with `SelectChapter`; other clicks go to `gBookManager:MouseUp` (a click on a chapter's icon).
- **The next chapter**: Lex's warp ends in Book:SetupChapter -> BookManager:SetupChapter -> `gCApp:DoCSToGameTransition`: the curtain closes, the host sees
  `eng_battle_restart_wanted` and calls `eng_restart`, which now carries the **whole profile** (our byte format, `eng_profile_dump`/`eng_profile_load`,
  also the base for T8's save file) and plays `eng_battle_chapter()` (the map's choice). Book:Init reads CompletedChapters from the profile, so the new
  engine knows chapter 1 is done.
- **The hall of treasure** (`mCObj:DoTreasureTransition`) is only reached with more than 3 treasures (BookManager:SetupChapter); it logs "not built"
  for now. The owner remembers it after chapter 1 (NEEDS_HUMAN asks).
- Also needed: `loadstring("NAME = nil")` (Book:EndChapter unloads the chapter's classes this way; the subset compiler now has `Name = exp`),
  Graphics `DrawImageRotated`/`DrawImageRotatedF` (the map's chapter highlight) and `DrawImageMirror`, `CObj:MarkDirty` (no-op).

## 17. T8: the profile file (PC: attack_test; **not yet run on the Vita**: it was charging)
- **Where:** `eng_profile_file`, chosen by the host: the Vita app uses `ux0:data/bookworm/profile.dat`; the PC driver only with `--profile PATH`; the tests'
  other runs have none (memory only, so they stay repeatable).
- **Format:** our own, not the original's (it kept a users folder): a header line `BWVITA-PROFILE 1`, then the bytes of `eng_profile_dump` (section 16).
- **Writing:** the whole file to `NAME.tmp`, then remove + rename (rename does not replace an existing file on every system); a failed write leaves the
  old file. When: every `profile.Save` the scripts make (a defeat, a completed chapter, the tutorial), after each enemy (RESTART_BATTLE -> IDLE or
  END_CHAPTER), when the map comes up, and at engine shutdown (app exit, and each restart). The battle's own `main.SaveUserData(..., false)` keeps the
  profile in memory, so the C++ chose when to write; ours is a choice too, made so that closing the app from the Vita's home screen loses at most the
  current enemy.
- **Reading:** at the end of `eng_boot`, over the boot's defaults. The keys of a battle in progress (CurrentStage, InGame, GridState, PreHPHealth) are
  dropped and Lex gets his full health: a chapter is resumed from its first enemy (TODO: the original's mid-chapter checkpoint, InitSavedGame). A file
  that cannot be read is ignored and never overwritten (the engine plays on with a new profile in memory).
- **Which chapter:** when the saved profile has the chapter done, the battle starts on the first open chapter (the main menu's Adventure starts a battle
  directly; the original went to the map first).
- **Seen along the way:** Lex's XP stays 0 through chapter 1 in our runs (XPLevel 1). The XP bar is enabled by a tutorial step we skip (AllowXPBar,
  section on the profile defaults); whether XP is also not awarded without it needs a look (TASKS.md).
