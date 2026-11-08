# Engine API from the executable's strings

The source is the owner's `strings` dumps of the exe (`build/exe_strings_ascii.txt`, `build/exe_strings_utf16.txt`).
They are not in git and must never be. No disassembly was done. `tools/exe_api.py` reruns the comparison
(`make exe-api`, needs the dumps and `make pseudo`).

Limits of the method:
- The dump has a 6-character minimum, so names of 5 characters or fewer cannot be judged either way.
- The compiler keeps one copy of each string, so a name in the exe proves the engine uses that name, not which
  class owns it.

## Product and version
- **Bookworm Adventures Deluxe**, PopCap Games, Inc.
  - Executable `WinBAD.exe`, FileVersion/ProductVersion **1.0.1.100**, "Copyright (C) 2000-2006".
  - Games Explorer release date 2006-11-28.
  - Registry key `PopCap\WinBAD`.
- This is the original Bookworm Adventures, not Volume 2: Book 1's chapters (Ancient Greece, Island of the Cyclopes,
  Wandering Rocks) are in `scripts/books/Book1.lua`.
- The UTF-16 dump also has a launcher's strings (`bookwormadventures.exe`, `%FAILED_TO_EXTRACT_GAME%`,
  `partner.xml`, CD check). The version block appears twice.

## Script calls compared with the exe

| receiver | names the scripts call | call sites | in exe | not in exe |
|---|---:|---:|---:|---|
| graphics `g:` | 25 | 1184 | 25 | - |
| app `gCApp:` | 61 | 368 | 61 | - |
| widget `mCObj:` | 116 | 406 | 109 | `CreateLuaLabelWidget`; 6 names too short to judge: `Draw`, `Done`, `GetX`, `GetY`, `GetID`, `KeyUp` |
| image `IMAGE_*:` | 5 | 223 | 5 | - |
| font `FONT_*:` | 3 | 47 | 3 | - |
| `sexy.*` / `profile.*` | 30 | | 27 | `profile.get`, `profile.set`, `profile.save` (lowercase) |

- **`CreateLuaLabelWidget`** is called only by `common/App.lua`, a class nothing instantiates. GameApp derives from
  `LuaApp`, which uses `CreateLuaTextWidget`. Dead code: the engine does not need it.
- **Lowercase `profile.get/set/save`**:
  - `profile.set` is in `BattleEngine:AddSpelledWord` on the Timed Mode (Arena) path; `get`/`save` are in `cheat.lua`.
  - The exe has only the capitalised `profile.Set/Get/Save`. Either the original also accepted lowercase (3–4 letter
    names are below the dump's limit) or the Arena raised an error there.
  - TODO(verify). Our `profile` should accept both spellings (harmless if the original did not).
- **In the exe, never called by the scripts:**
  - `sexy.DebugDialog`, `sexy.PrintConsole`, `sexy.PrintError`, `sexy.IncResLoadedCount`, `profile.GetName`;
  - the class names `sexy.Graphics`, `sexy.Widget`, `sexy.WidgetContainer`, `sexy.WidgetManager`.
  - Low priority.
- **Correction to the earlier engine list (CLAUDE.md):**
  - `WrapWidget` is Lua (`LuaApp.lua`), not engine.
  - `sexy.GetFilesInDirectory` is on the boot path: `main.LoadRequiredScripts` lists `scripts/packs/*.luc` and
    `scripts/books/*.LUC` with it and compares the results upper-cased with `"DEFAULT.LUC"`, so it returns bare file
    names. TODO(verify) the order (the script sorts them itself).
  - Fonts also register `GetLineSpacing` and `GetLineSpacingOffset` (unused by scripts).
  - Images register `GetCelRect`, `GetNumCols/Rows`, `Create`, `GetGraphics`, `Palletize`, `GetPixel`/`PutPixel`.

## Lua functions the engine calls (45 names)
- **Boot:**
  - `main.LoadRequiredScripts`, `main.LoadResources`, `main.LoadInitialResources`;
  - `main.SetBetaBuild`, `main.SetDisableCheats`, `main.SetTimedMode`.
- **Main menu and hall of fame:**
  - `main.NeedsIntroCutscene`, `main.StartMinigameFromMainMenu`;
  - `main.GetNumMiniGames`, `main.GetMiniGameClass`, `main.GetMiniGameImageStr`, `main.GetInitUnlockedMiniGameResGroups`;
  - `main.GetArena{BossName,ImageStr,Cel}FromStageNum`, `main.GetHOFMiniGameFormatInfo`.
- **Battle:**
  - `gBattleEngine:Draw`, `DrawBottomLayer`, `DrawCreatures`, `DrawTopmostLayer`, `DrawLevelupOverlay`,
    `CreateBonusTiles`, `QuitGame`;
  - `gBattleEngine.mPlayerPtr:CanAttack`, `ChapterInit`;
  - `gTileEngine:Draw`, `ValidWordSpelled`.
- **Book map:** `gBookManager:StartGame`, `MMCutsceneDone`, `AboutToReturnToMM`;
  `gTreasureScreen:ContinueButtonPressed`.
- **Mini-games:** `gMiniGame:Update`, `UpdateF`, `DrawUnderTiles`, `DrawAboveTiles`, `MouseDown`, `TileSelected`,
  `SubmitPressed`, `Cleanup`, `AbandonMiniGame`.
- **Other:** `PAMAnimator.AnimDeleted`, `PAMAnimator.CleanUp`, `TimedMode.CleanupPAMs`, `Book.PlayWarpInSound`,
  `main.NewTimedModeStarted`.
- Every one of these is defined by the scripts.
- The engine also reads globals: `gLinkedObjectTable`, `gBoard`, `gLuaBoard`, `gTilesWide`, `gTilesHigh`.
- The engine loads files itself: `scripts/BattleEngine.lua` via `dofile`, `data/compressed.txt` (dictionary),
  `data/defs.bin`, `properties/config.xml`, `properties/partner.xml`, `sounds/music.mo3`, `data/credits.xml`,
  `data/hof_*.xml`, `data/layout_minihut.xml`, `images/pam/mmlex.pam` (main-menu Lex), `images/pam/lex.pam`.
- Profiles are stored in `users/*.bwa` and `users/data/%s.dat`.

## UI text that exists only in the exe (counts; texts stay out of git)
- **Loading-screen messages:** 28 ("Pretending to work..." style). None is in main.pak. Two of them appear in the
  owner's reference video frames.
- **Main menu tooltips:** 9 (one per button state: Adventure, Arena, Mini-games, Tome of Knowledge, Clips and
  Giggles, with locked variants). None is in main.pak.
- **Main menu labels:**
  - "(Click here to change users)" and "(Add A New User)" are exe-only. The video shows "Welcome Back, <name>" above
    the first.
  - ADVENTURE, MINIGAMES, OPTIONS and WELCOME also occur in the pak, but as resource names or mini-game script
    strings.
- **Options dialog:** 7 labels. **In-game menu:** 6 items. **Quit/profile dialogs:** 6 titles and prompts.
  **Unlock speeches:** 3. **Trial texts:** several. None of these is in main.pak.
- **The main menu has no layout file.** `data/layout_{minihut,bestiary,mp,timed}.xml` use PopCap's widget layout
  format (Bounds, Justification, Align, Data image/text/font), but there is none for the main menu. Its layout was
  hard-coded in the exe.
