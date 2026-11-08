# Main menu plan

The main menu was C++ in `WinBAD.exe` (docs/engine.md, docs/engine_api.md), so we rebuild it in C. It uses the
`TitleAndMM` images, our fonts, and the Lua hooks the original called. There is no layout file and no disassembly,
so the evidence is:

- **Images (resources.xml `TitleAndMM`):**
  - `MM_BG` (800x600) and `MM_LOGO`;
  - buttons with mouse-over images: `MM_ADVENTURE`/`_OVER`, `MM_ARENA`/`_OVER`, `MM_MINIGAMES`/`MM_MINI_OVER`,
    `MM_HIGHSCORES`/`MM_HS_OVER`, `MM_OPTIONS`/`_OVER`, `MM_QUITGAME`/`MM_QUIT_OVER`, `MM_TOME`/`_OVER`,
    `MM_FILM_REEL_OVER`/`_DOWN`;
  - `MM_LOCKED_LEFT`/`_RIGHT`, `MM_SCROLL`, `MM_SCROLLBACK`, `MM_TOME_TEXT`, `MM_ADV_COMPLETE`,
    `MM_REALLY_QUIT_*`.
- **Text (exe strings):**
  - button captions ADVENTURE, HALLOFFAME, MINIGAMES, OPTIONS;
  - 9 tooltips, with locked variants;
  - "Welcome Back," + name + "(Click here to change users)";
  - the quit dialog text.
- **Unlock state (exe strings + scripts):** profile keys `UnlockedMiniGames`, `UnlockedArena`, `UnlockedBestiary`;
  `main.NeedsIntroCutscene`, `main.NeedsMMExpansionExpansion`, `EXPANSION_MM_EXTRA_BUTTONS`.
- **Layout:** the owner's reference frames (`reference/sheets/`, not in git). They show:
  - the logo at the top centre, the welcome bubble under it;
  - the library (Adventure) left of centre, with the scroll + tooltip below it;
  - the purple tent (mini-games) left, the colosseum (Arena) right, the trophies (hall of fame) right;
  - the toolbox (options) bottom left, the boot (quit) bottom right, the book (Tome) bottom centre;
  - Lex (`images/pam/mmlex.pam`) in the middle.

## Steps (each one committed, each with something to look at)
1. **Engine boot, headless.**
   - `src/engine/`: VM + resource globals (`IMAGE_*`/`FONT_*`/`SOUND_*` objects with the image and font methods),
     `profile` (accepting the lowercase aliases too, TODO(verify)), `sexy` (`GetFilesInDirectory`, `NextRand`, ...),
     and the app object.
   - Boot order:
     1. run `scripts/main.lua`;
     2. call `main.LoadRequiredScripts()`;
     3. load the resource groups it returns;
     4. `CreateLinkedObject("GameApp", app)`;
     5. call `main.LoadInitialResources()`.
   - The order is inferred from the exe strings and the call sites, TODO(verify).
   - An unknown native logs its name once and returns nil.
   - **You see:** a boot log listing every step, every native the scripts reached that we lack, and any script
     error with file:line.
2. **Menu positions from the reference frames.**
   - Find each menu image in a frame by template matching at the frame's scale (about 0.45 of 800x600).
   - Record x/y in 800x600 coordinates with the match score as evidence.
   - **You see:** a PNG of the frame with the found rectangles drawn on it (kept in build/, not in git).
3. **Menu screen on the canvas.**
   - Background, logo, buttons, locked padlocks, welcome bubble with the profile name.
   - The scroll with caption + tooltip for the hovered button.
   - Hover images and click areas from the images' alpha.
   - Lex waits for the PAM reader; a still frame or nothing until then.
   - **You see:** `build/mainmenu.png`, plus PNGs with each button hovered.
4. **SDL2 window** (needs `sudo apt install libsdl2-dev`). It presents the canvas scaled to the window; mouse hover,
   click and keyboard (arrows/Enter/Esc) drive the menu. Adventure calls into the scripts (`gBookManager:StartGame`
   path); anything not yet supported is logged, not faked.
5. The Vita app stays unchanged until the menu works on PC; then the same canvas goes to the Vita screen (scaled
   800x600 -> 725x544).
