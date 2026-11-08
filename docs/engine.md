# What the C++ engine did (evidence from the scripts and data)

## Window size: 800x600
- `scripts/common.lua`, main chunk: `gAppWidth = 800`, `gAppHeight = 600` (tools/pseudo.py on common.luc, lines 4-5).
  The scripts set it themselves; the engine does not need to provide it.
- Full-screen backgrounds are 800x600: `images/mainmenu/mainmenu_bg` (JPEG 2000, converted in the overlay),
  `images/hof/background.jpg`, `images/minigames/tentbackground.jpg`, `images/minigames/miniUI_introbg`.
- Scripts hard-code coordinates inside that frame, e.g. Tutorial `FillRect(0, 567, 288, gAppHeight - 567)`,
  `FillRect(285, 283 + 253, gAppWidth - 285, gAppHeight - 536)`. `main.lua`'s `LoadInitialResources` creates
  `gAppWidth x gAppHeight` overlay images.
- `properties/config.xml` holds only game constants (bonus chances, letter values), no display settings.
- Vita screen 960x544: 800x600 must be scaled (to 725x544, or cropped). Decide with the renderer.

## The main menu is not in the scripts
- No script mentions any image of the `TitleAndMM` resource group (`IMAGE_MM_*`, `IMAGE_TS_*`, `IMAGE_FILM_REEL`).
  The 301 `IMAGE_*` names the scripts use are battle, map, book, treasure and mini-game art.
- `GameApp` (scripts/GameApp.lua) is an empty subclass of `LuaApp`. `LuaApp` only wraps C++ widgets
  (`CreateLuaWidget`, `CreateLuaButtonWidget`, ...) and sets `gApp`/`gCApp`.
- So the title screen and main menu (layout, buttons, mouse-over states, "Welcome back" user box) were C++ code in
  the game executable, which is not in the pak.
- The C++ menu called back into Lua; these entry points exist in `main.lua`:
  - `StartMinigameFromMainMenu(class_name)`, `NeedsIntroCutscene()`, `NeedsMMExpansionExpansion(num)`;
  - `GetNumMiniGames`, `GetMiniGameImageStr`, `GetArenaBossNameFromStageNum`;
  - `EXPANSION_MM_EXTRA_BUTTONS`.
- Boot functions the engine called (main.lua): `LoadRequiredScripts()` (returns the script count, the highest book
  number and the resource groups to load), then `LoadInitialResources()` (needs `gCApp:GetImage`, image
  `Create`/`GetGraphics`/`Clear`/`Palletize`, `g:SetColor`/`FillRect`).
- Reference for the layout: `reference/sheets/` (not in git) holds frames of a recording of the original game, with
  the title/main menu visible. The exe's strings give the menu text but no positions (no layout file exists for the
  main menu, docs/engine_api.md), so positions come from matching the menu images against those frames.

## Engine surface used by the scripts (counted with tools/pseudo.py, call sites)
- graphics `g:`: SetColor 269, DrawImage 195, SetColorizeImages 171, SetDrawMode 92, SetFont 86,
  WriteWordWrapped 77, DrawImageCel 54, FillRect 53, DrawString 45, PushState/PopState 39, SetClipRect 15, ...
- `gCApp:`: BreakupString 62, PlaySample 52, PlaySong 17, GetWidgetManager 16, GetImage 16, ... (about 60 methods).
- widget `mCObj:`: SetState 41, SetButtonState 39, GetState 32, GetWidth 18, ... (about 100 methods).
- images: GetCelHeight 112, GetCelWidth 108, GetHeight 9, GetWidth 7, GetNumCels 3.
- fonts: StringWidth, GetAscent, GetHeight (docs/fonts.md).
- `profile.Set/Get/KeyExists/Save/Delete`, `sexy.NextRand` 126, `sexy.NumToCommaStr`, `sexy.PlaySample`, PopAnim calls.

## Boot (src/engine, `make boot`; step 1 of docs/mainmenu.md)
Order, inferred from the exe strings (`scripts\main.lua`, `main.LoadRequiredScripts`, `main.LoadInitialResources`) and
`ClassLink.lua` (`CreateLinkedObject(className, cobj)`), TODO(verify):
1. Run `scripts/main.lua`.
2. Call `main.LoadRequiredScripts()`. It returns a count, the highest book number (3), and 8 (manifest, group) pairs
   to load: `properties/DefaultTreasures.xml`, `tiles.xml`, `Book1..3.xml`, `InitialMiniGames.xml`,
   `Book2/3Treasures.xml`. These manifests hold the IMAGE_* ids that resources.xml lacks (tiles, book maps, treasure
   titles, mini-game art); loading them is still to do.
3. `CreateLinkedObject("GameApp", app)`: GameApp:new -> LuaApp.Init sets `gApp` and `gCApp` (SETMEMBER).
4. Call `main.LoadInitialResources()`: scratch images via `gCApp:GetImage("!__...")`, then every startup script's
   `LoadResources`.

Status:
- All four steps run: 0 failed steps.
- The only native reached that we lack is `sexy.LoadPAMFile` (PAM animations, no reader yet). It returns nil, and the
  scripts do not check the result at boot. Since the Vita menu step it is a deliberate logged stub (`sexy.LoadPAMFile`).
- Two script-level findings, both resolved by the engine rather than patched:
  - the case-insensitive global reads (`setprot` 'i', docs/natives.md);
  - `main.LoadResources`, named in the exe, which no script defines. The engine must have checked before calling it;
    we do not call it.
