# Bookworm Adventures Deluxe for PS Vita

A native PS Vita port of **Bookworm Adventures Deluxe** (PopCap, 2006), the first Bookworm Adventures, not Volume 2.

The original source code was never released. This project is a new engine written from scratch in C. It runs the game's
own compiled Lua scripts on a custom Lua 5.0 interpreter and draws the game's own art, animations and fonts on the Vita.

**No game files are included.** You need your own copy of the PC game. The build reads the data from it on your PC,
and the game reads it at runtime on your Vita.

## Status

- **Adventure mode:** all three books with every chapter, the map, the treasure hall, potions, gems, treasures and
  level-ups. The story dialogs and the cutscenes play too.
- **Extra modes:** the mini-games, the Arena, the Tome of Knowledge, Clips and Giggles and the Hall of Fame.
- **Menus:** the main menu, Options, users and the credits.
- **Controls:** touch, or the D-pad and buttons (see below).
- **Optional extras in Options:**
  - Widescreen: a 15% horizontal stretch to fill more of the 16:9 screen.
  - Extra Effects: screen shake on big hits.

Played through Book 1 and into Book 2 on a real Vita (firmware 3.65). Later chapters have only run through the
automated tests, so expect the odd bug there.

## What you need

- **A hacked Vita:** HENkaku or h-encore with taiHEN. No extra plugins are needed.
- **Your own copy of Bookworm Adventures Deluxe for Windows:** it must be the original 2006 release, not Volume 2.
  From its install folder you need `main.pak`, `BookwormAdventures.exe` and the cutscene files `intro.swf`,
  `Book2Intro.swf`, `Book3Intro.swf` and `Book3End.swf`.
- **A Linux PC, or WSL2 on Windows,** to build the VPK and convert the data.

## Building

1. **Install the tools on the PC:**
   ```sh
   # Ubuntu / Debian
   sudo apt install build-essential python3 libopenjp2-tools ffmpeg libsdl2-dev
   ```
   You also need [VitaSDK](https://vitasdk.org) with its `sdl2` package, installed with `vdpm`.
2. **Copy your game files** into `input/`: `main.pak`, `BookwormAdventures.exe` and the four `.swf` files.
3. **Build:**
   ```sh
   make extract     # unpack main.pak into build/extracted
   make overlay     # convert what the Vita can't read directly (JPEG 2000 images, the tracker music, text from the exe)
   make cutscenes   # render the Flash cutscenes to H.264 videos
   make test        # optional: the test suite
   make vita        # build/vita/bookworm-test.vpk
   ```

What each step makes:
- **`make extract`** writes the pak's files into `build/extracted`.
- **`make overlay`** writes PNGs, OGG music and a text file into `build/overlay`. It needs `ffmpeg` with libopenmpt
  (Ubuntu's build has it).
- **`make cutscenes`** writes H.264 videos into `build/overlay`.
- **`make vita`** writes the VPK. If `BookwormAdventures.exe` is in `input/`, the app's icon and LiveArea are made
  from the game's own art.

## Installing

1. Install `build/vita/bookworm-test.vpk` with VitaShell.
2. Copy to the Vita (VitaShell's FTP or USB mode works):
   - `input/main.pak` to `ux0:data/bookworm/main.pak`
   - the contents of `build/overlay/` to `ux0:data/bookworm/overlay/`
3. Launch **Bookworm Adventures Deluxe** from the LiveArea.

Saves and the log are kept in `ux0:data/bookworm/`. If something goes wrong, `ux0:data/bookworm/log.txt` says what
happened.

## Controls

| | |
|---|---|
| Touch | Everything, as with the mouse on PC |
| D-pad / left stick | Move between letter tiles, potions and buttons |
| Cross | Pick a tile / press a button |
| Square | Attack (on the map: continue) |
| Circle | Remove the last letter (on the map: back to the main menu) |
| Triangle | Clear the word (on the map: Options) |
| L | Scramble |
| R | Close a hint; next page in the Hall of Fame |
| Start | Quit the app |
| Select | Debug mode for testing; leave it off when playing |

## How it works

| Part | Where | What it does |
|---|---|---|
| Lua VM | `src/vm/` | Runs the game's compiled LuaPlus 5.0 bytecode, including PopCap's extra opcodes, with a garbage collector. Portable C99. |
| Data | `src/res/` | Reads `main.pak` in place, and decodes images and the game's resource manifest. |
| Engine | `src/engine/` | Provides the services the scripts expected from the original C++ exe: drawing, fonts, sound, input, profiles, and the screens that were C++ (main menu, options, Hall of Fame, ...). |
| Animations | `src/anim/` | A player for PopCap's `.pam` animation format. |
| Graphics | `src/gfx/` | SDL2 on PC and on the Vita (GXM). |

More detail is in [`docs/`](docs/):
- [`docs/opcodes.md`](docs/opcodes.md): the bytecode format
- [`docs/pam.md`](docs/pam.md): the animation format
- [`docs/natives.md`](docs/natives.md): the script library semantics
- [`docs/engine_api.md`](docs/engine_api.md): the engine API

A PC build of the same app runs with `make game` (needs `libsdl2-dev`). It reads its data from `build/pcdata`.

## Legal

This is an independent fan project, not affiliated with or endorsed by PopCap Games or Electronic Arts.
*Bookworm Adventures* is their trademark, and all game content belongs to them. This repository contains only original
code. Use it only with a copy of the game you own, and please don't share the converted game data.

The code is released under the [MIT licence](LICENSE). `third_party/stb` contains Sean Barrett's stb libraries
(public domain / MIT).
