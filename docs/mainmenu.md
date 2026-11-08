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
   800x600 -> 725x544). Done, see "Step 5 result".

## Step 2 result: positions (ground truth `reference/native/menu.png`, 800x600, idle menu, profile "Lex")
Method (`make findpos`, src/pc/findpos.c):
- Each image is composited over `IMAGE_MM_BG` (plus the images already placed) at every position and compared with
  the screenshot.
- "within 12" is the share of the image's visible pixels within 12 levels of the screenshot.
- An image that matches nearly as well somewhere else is reported AMBIGUOUS and not used.

| element | image | x, y | match | notes |
|---|---|---|---|---|
| background | `IMAGE_MM_BG` | 0, 0 | 71% of the screen | **includes the speech bubble, its tail, "Welcome Back," and the ornaments**: painted into the art, not drawn |
| logo | `IMAGE_MM_LOGO` 623x189 | 88, -1 | 100%, mean error 1.8 | y = -1 is what matches best |
| tome (locked) | `IMAGE_MM_TOME` 185x156 | 320, 444 | 59% | covered by the padlock and Lex's body |
| padlock on the tome | `IMAGE_MM_LOCKED_LEFT` 83x72 | 380, 520 | 100% | |
| padlock on the tent (mini-games) | `IMAGE_MM_LOCKED_LEFT` | 90, 379 | 98% | |
| padlock on the colosseum (arena) | `IMAGE_MM_LOCKED_RIGHT` 84x72 | 503, 277 | 96% | |
| profile name "Lex" | `FONT_SMALL` (Humanst521BT10), colour (107,39,2) | pen 386, baseline 192 | ink overlap 0.95 | `FONT_MEDIUM` fits 0.88; centring rule unknown (one sample) |
| "(Click here to change users)" | `FONT_MEDIUM` (Humanst521BT11), colour (200,2,2) | pen 313, baseline 212 | ink width 176 = StringWidth 176 | centred on x 401 (bubble 286..516); 1 px underline at y 215 over the full width |
| Lex | `images/pam/mmlex.pam` (labels idle, welcome, adventure, arena, ...) | 290, 269 (animation origin) | fit, docs/pam.md Checkpoint 3 | drawn and looping idle since the C player (docs/pam.md Checkpoint 4) |

Not in this state, so no position yet:
- The `MM_*` caption images (ADVENTURE, ARENA, MINIGAMES, HIGHSCORES, OPTIONS, QUITGAME, 16-27 px tall) and
  `MM_SCROLL`/`MM_SCROLLBACK`: the tooltip scroll, shown on hover.
- `MM_TOME_TEXT`, `MM_FILM_REEL*` (Clips and Giggles, unlocked later), `MM_ADV_COMPLETE`, `MM_EXP_PACK_AVAILABLE`,
  `MM_REALLY_QUIT_*` (quit dialog), `TS_*` (title screen).

**Hover images, estimated against the background, TODO(verify) with hover screenshots.** Each `_OVER` image is a
highlighted copy of a building in the background, so matching it against the background gives its likely position:
- `MM_ADVENTURE_OVER` 133,228 (46%); `MM_ARENA_OVER` 484,228 (54%); `MM_MINI_OVER` 45,313 (48%);
- `MM_OPTIONS_OVER` 26,477 (43%); `MM_QUIT_OVER` 628,478 (57%); `MM_HS_OVER` 581,356 (28%, weakest);
- `MM_TOME_OVER`: the book is not in the background; same size as `MM_TOME`, so probably 320,444.

Pixels never seen in a screenshot are guesses. Hit areas use the hover images' alpha, TODO(verify).

## Step 3 result: the menu drawn (src/screens/mainmenu.c, `make menushot`)
- `build/mainmenu.png`: idle menu, profile "Lex", fresh profile (mini-games, arena and tome locked). Against the
  native screenshot **89.9% of pixels are within 12 levels** (`build/mainmenu_diff.png`, red = differs).
  - Lex accounts for the large red area (mmlex.pam is not drawn: no PAM reader yet).
  - Thin red edges along the buildings and the painted-in "Welcome Back," come from the JPEG 2000 background:
    OpenJPEG's decode differs slightly at sharp edges from the original decoder. Positions are unaffected.
  - The name and the link are not red: font, position and colour match.
  - `make test` checks the match stays at 88% or more (only when the screenshot is present).
- `build/mainmenu_hover_<button>.png`: each unlocked building with its `_OVER` image at the estimated position. Locked
  ones show no change.
- Hit test: the `_OVER` image's alpha (tome, quit, options, hall of fame, mini-games, arena, adventure, front first)
  and the link's text box. Locked buttons are not hit. Unlock flags come from the profile keys `UnlockedMiniGames`,
  `UnlockedArena` and `UnlockedBestiary` (exe strings; tome = bestiary is TODO(verify)).

### Native screenshots still needed (800x600, mouse resting, same profile unless noted)
1. **Hover each unlocked building**: Adventure (library), Hall of Fame (trophies), Options (toolbox), Quit (boot).
   This shows the `_OVER` position, the tooltip scroll + caption, and Lex's reaction.
2. **Hover each locked one**: tent (mini-games), colosseum (arena), tome. This shows the locked tooltip text and
   placement.
3. **Hover "(Click here to change users)"**: the link's hover colour or underline.
4. **Mouse button held down** on Adventure: whether a pressed state exists.
5. **After clicking Quit**: the "really quit" dialog (`MM_REALLY_QUIT_BANNER`/`_WEEPY`).
6. **After clicking Options**: the options dialog.
7. **After clicking the link**: the user list dialog.
8. **The same menu with a longer profile name** (10+ letters): confirms the name's font and centring.
9. **A profile with mini-games, arena and tome unlocked** (later in the game): idle + hover on those three, plus the
   film reel if "Clips and Giggles" is unlocked. This places them and checks the unlock keys.
10. Optional: 3-4 idle frames a second apart, for checking Lex's animation once the PAM reader exists.

## Step 4 result: the SDL2 window (src/pc/game.c, `make game`)
- Boots the game as in step 1, then shows the menu in an 800x600 window. The window is resizable; SDL letterboxes the
  canvas and reports the mouse in game pixels. The software path costs about 2 ms per frame on PC.
- **Mouse:** hover highlights unlocked buildings and the link. A click activates on release over the same button.
  Locked buildings do nothing.
- **Keys:** Left/Right/Up/Down/Tab move a selection over the unlocked buttons in screen order, Enter/Space activate,
  Esc closes. This is our addition for the Vita pad; whether the original had keys is TODO(verify).
- **Activation:** logged to the console. Quit closes (the original's "really quit?" dialog is not built). Adventure and
  the others print "not built yet": the book map, dialogs and mini-games come later; nothing is faked.
- `build/game --selftest` pushes scripted SDL mouse and key events through the dummy video driver. It checks hover,
  click, press-and-slide-off, locked buttons, keyboard selection, Enter and Esc (10 checks), and runs in `make test`.
- Verified here: the self-test, and that the window opens on WSLg (ran until a timeout, no errors). How it looks and
  feels in the window is for the owner to confirm.

## Lex layering and the comparison outside his box
- **Draw order in the original (owner's observation of the native screen):** background, then the buildings, then Lex,
  then the tome (book). Lex is above the background and buildings but below the book. When the PAM reader exists, draw
  `mmlex.pam` between the buildings and the book (the book and its padlock stay on top).
- **Comparison excluding Lex** (`make menushot`, `build/mainmenu_diff_nolex.png`, not in git): Lex's box is the differing
  group at screen point (400,400): x 303..490, y 279..552. Outside it **94.20%** of pixels are within 12 levels
  (24,844 of 428,488 differ). The other differing regions are the painted-in bubble text and ornaments, building and
  tree edges, and a strip along the bottom edge (y 532..599); likely JPEG 2000 decoder differences, TODO(verify).
  The box is measured from the diff, not from Lex's art.

## Step 5 result: the menu on the Vita test app (src/vita/menuapp.c, gfx_sw.c; build `make vita`)
Built and tested on PC (`build/vitamenu`, in `make test`); **not yet run on the device**.
- **Mode:** the app starts in the menu. Holding L while launching gives the old test screen (image viewer, Triangle = VM check).
- **Drawing:** `src/vita/gfx_sw.c` implements `gfx.h` in software (nearest-neighbour). The menu still draws to the 800x600
  canvas; `gfx_draw` scales it into the 960x544 buffer, which the app copies to the framebuffer on vblank.
- **Screen:** 800x600 -> 725x544 at x 117..841, black bars 117 px wide left and right.
- **Touch mapping:** front panel (range read from `sceTouchGetPanelInfo`, expected 0..1919 x 0..1087) -> screen pixel
  `sx = (tx - minx) * 960 / (maxx - minx + 1)` (same for y with 544) -> game pixel `gx = (sx - 117) * 800 / 725`,
  `gy = sy * 600 / 544`. A touch in a bar becomes (-1,-1) (hits nothing). Finger down = hover + press; lifting over the
  same button activates (as the mouse does); after lifting the hover is cleared. Only the first finger is used.
- **Pad:** D-pad = Left/Right/Up/Down selection (unlocked items only), Cross = activate, Start = quit. No auto-repeat.
- **Stubs:** `sexy.LoadPAMFile` returns nil and logs `stub native sexy:LoadPAMFile (STUBBED ...)` once; Quit activation exits.
- **Log lines:** boot summary, `after boot` / `after 300 frames` / `at exit` GC (collections, total and longest pause, heap) and
  memory lines, and one `menu frames 1..300:` line with work and frame time average/worst. "work" = input + menu draw +
  scaling + text; "frame" includes the vblank wait, so it will read ~16.7 ms if work fits. Every frame redraws the whole menu
  (worst case on purpose; the menu does not need that).
- On PC the 300 frames cost 2.2 ms average work. The Cortex-A9 figure is for the owner's log.

## Step 6 result: GPU drawing on the Vita (owner's log of build 26761a5: software path = work avg 236 ms, ~4 fps)
Built, and tested on PC (`make test`: 36 checks on the software backend, 15 in the SDL self-test); **not yet run on the device**.
- **Backends behind `gfx.h`:** `src/gfx/gfx_sdl.c` (SDL2 renderer: GXM on the Vita, whatever SDL picks on PC) and
  `src/vita/gfx_sw.c` (pure software, only for the PC test suite). The Vita VPK links only the SDL one.
- **Install (done on this machine):** `$VITASDK/bin/vdpm install sdl2` (SDL 2.32.8 for the Vita; no libshacccg needed for SDL's renderer).
- **Frame model:** the game draws into an 800x600 render-target texture; `gfx_end_canvas` draws it to the screen with linear
  (bilinear) filtering, letterboxed 725x544 at x 117; the bars are cleared black and carry the build-ID label
  (`gfx_draw_screen`, 1:1 screen pixels). If a renderer had no render targets the backend falls back to viewport + scale
  (`gfx_describe` says which one is in use; the Vita log line `gfx:` shows it).
- **Painter (`src/gfx/painter.h`):** `mm_paint` draws the menu through a `Painter` (image id + decoded Image + rect + tint).
  The canvas painter is the old software path (screenshots, diff vs the native screenshot, tests). The GPU painter uploads
  each image once as an RGBA texture (the mask was folded into alpha by `image.c` at load), keeps it in a cache keyed by
  id (`IMAGE_*`, `font:FONT_X:layer` for glyph sheets) and draws quads. `gfx_painter_scene(name, budget)` sets the per-scene
  budget (menu: 24 MB, it needs about 3 MB on PC by the self-test's count); a scene change destroys the old scene's textures;
  over budget, least-recently-used textures not drawn this frame are evicted, and draws that cannot be made to fit are counted.
- **For the animations:** `gfx_draw_quad` takes scale (dst size), rotation around a pivot, RGB modulation, alpha, and
  alpha or additive blending (`gfx_painter_quad` goes through the cache). Checked on the software backend (scale, modulation,
  additive accumulation, rotation about a corner and the centre) and run through SDL's software renderer in the self-test;
  the additive formula is SDL's ADD (dst + src*alpha), TODO(verify) against SexyApp's additive mode.
- **Input:** touch = SDL finger events mapped by us (same letterbox math as the mouse, `gfx_util.h`): finger x,y are 0..1 over
  the 960x544 screen -> `sx = x*960` -> `gx = (sx-117)*800/725`, `gy = sy*600/544`; bars give (-1,-1). SDL's touch-to-mouse
  emulation is off. The pad is read with sceCtrl in `main.c` and posted with `gfx_post_key`. TODO(verify) on the device that
  SDL's finger coordinates cover the whole screen as assumed.
- **Clocks:** `main.c` sets ARM 444, bus 222, GPU 222, GPU crossbar 166 MHz and logs the values before and after.
- **Log:** `gfx:` line (renderer), clocks, then one line per 300 frames (work avg/worst, paint avg, frame time with vblank;
  at most 24 lines), `after 300 frames:` GC, memory and `textures` lines (resident, MB of budget, uploads and their time,
  cache hits, evictions), the same at exit. The CPU copy of each image stays in RAM too (hit tests need the alpha), so
  texture memory is extra, not a move.
- **Not done:** no GPU-time measurement (SDL gives none; `frame` includes the vblank wait, so ~16.7 ms means "keeps up").

## Step 7: touch and D-pad input (PC tests pass; **not yet run on the device**)
Owner report on b7bf3b2: taps only register near the middle of a sprite. Diagnosis from the code and SDL's source (no device data yet):
- **(a) too strict, yes, the main cause.** `mm_hit` tested the hover image's alpha >= 128 at one pixel: right for a mouse, far too exact for a
  fingertip. **(c) also true**: the hit area was the alpha shape, not even its bounding box.
- **(b) mapping, probably fine, to be confirmed by the log.** SDL's Vita backend (`SDL_vitatouch.c`) normalizes the finger with
  `sceTouchGetPanelInfo` active area to 0..1, and `gfx_sdl.c` multiplies by the renderer output (960x544), then removes the letterbox
  (x 117, 725 wide) and scales to 800x600: the code path is consistent. `SDL_HINT_TOUCH_MOUSE_EVENTS=0` is set before `SDL_Init`, so no
  second (mouse) mapping should exist. The new log proves both (below). One real flaw was fixed: a finger in a black bar used to map to (-1,-1)
  and hit nothing; touch positions are now not clamped (x < 0 or >= 800), so a tap beside the canvas still snaps.
- **Fix:** touch uses each unlocked item's tight box (alpha >= 128 bounding box; the link's text box). Within `MM_TOUCH_PAD` = 12 game px of
  it is a hit, else the nearest item within `MM_TOUCH_SNAP` = 40 is taken; an alpha-exact hit always wins; locked items never. The mouse
  (PC) stays pixel-exact (`mm_hit`). Activation is still "lift on the item that was pressed".
- **D-pad:** `mm_nav`: nearest unlocked item ahead, forward distance + 3 x sideways offset (an item less than 20 px ahead is level, not
  ahead); with nothing ahead it wraps to the opposite edge (items within 60 px of it), the one most in line. Fresh profile: Adventure R/U -> link,
  L/D -> Options; link L/D -> Adventure, R -> Hall of Fame, U -> Options (wrap); Hall of Fame L -> Adventure, R/D -> Quit, U -> link; Options
  L/R -> Quit, U -> Adventure, D -> link (wrap); Quit L/U -> Hall of Fame, R -> Options (wrap), D -> link (wrap). Focus starts on Adventure
  (the first press with nothing selected selects it). Left stick (dead zone 48 of 128, stronger axis wins) and key repeat (0.40 s, then 0.12 s) are in `src/vita/padrep.h`.
- **Touch debug mode, Select:** crosshair at the last mapped finger position (stays after lifting), green = tight box, yellow = touch area
  (box + 12), white = D-pad focus. Log lines: `touch down|up: raw finger nx,ny -> screen sx,sy -> game gx,gy -> HIT item (box distance d[, snapped])`
  or `no item (nearest item at d px, snap limit 40)`; moves are logged only in debug mode and when the target changes. After each lift:
  `SDL mouse events seen while a finger was down so far: n` (must be 0). At start: `front touch panel ...: active area ... display area ...`.
- Tests: `tests/menuinput.c` (`make test`): letterbox/touch mapping incl. bars, key repeat and stick, a grid and the real item layout
  (centres, 8/12/30/41 px edge taps, locked tome, mouse pixel-exact vs touch generous, a start-item x direction table, reachability).

## Step 7b: touch mapping fix (owner's log of 6e1ba62-dirty: 75 of 75 touch lines had screen = raw x 800, raw y 600, game = screen)
- **Cause (found, reproduced on PC):** `SDL_GetRendererOutputSize` returns the render target's size while a target is set, and the 800x600 canvas is the target during a
  frame, so `sx = raw * 800`, `sy = raw * 600` and the letterbox maths became the identity. The same state also makes SDL's renderer event watcher rewrite
  event positions into target coordinates when events are pushed with a target active.
- **Fix (`src/gfx/gfx_sdl.c`, `gfx_util.h`):** the screen size is read with the target unset; `gfx_poll` pumps events with the renderer in its neutral screen state
  (target, viewport, scale) and restores it; the mapping is `gfxu_finger_to_game`: `sx = raw x * screen w` (960), `sy = raw y * screen h` (544), then through the
  letterbox rectangle derived from screen and logical size (725x544 at x 117): `gx = (sx - 117) * 800 / 725`, `gy = sy * 600 / 544`. Nothing is hard-coded.
- **Tests:** `game --selftest` runs in a 960x544 window with the canvas target active: raw (0.5, 0.5) -> about (400, 300), raw 117/960 -> 0, raw (117+725)/960 -> 800,
  taps in both bars hit nothing, and the mouse path too (the old backend fails 11 of these 23 checks, the log's symptom exactly: raw 0.12 -> screen 97). `menuinput`
  checks `gfxu_finger_to_game`. Raw (0.8390, 0.9844) maps to game x 759, y 590 by the formula (the task text said "near 744"; 744 does not follow from the formula).
  The selftest posts events with `SDL_PeepEvents`, i.e. exact raw values; the neutral-state pumping in `gfx_poll` itself is only verifiable on the device.
- **Logging:** touch lines are written only in debug mode (Select); frames containing touch logging took 29-52 ms.
- Not yet run on the device.
