# Project: run a PopCap PC game on the PS Vita

## Goal
Make a working PS Vita version of an old 2D PC game from the files of the owner's own copy: **Bookworm Adventures
Deluxe** (the original Bookworm Adventures, not Volume 2; PopCap 2006, `WinBAD.exe` 1.0.1.100). Book 1 is Ancient Greece.
Evidence: docs/engine_api.md. The original source code is gone. The first milestone is **one
playable battle encounter** on a real Vita, not the whole game. Everything built for that encounter is reused for the rest.

The owner's setup: PC with WSL2, a hacked Vita (HENkaku/taiHEN) with the game data on an SD2Vita card (`ux0:`), and
`ur0:data/libshacccg.suprx` installed so vitaGL apps work. The Vita runs firmware 3.65 and is driven from the PC over Wi-Fi with
**vita-agent-use** (installed and paired, setup and commands in `docs/vita_agent.md`): Claude Code installs and launches builds, presses
buttons, taps the screen, takes screenshots and reads the log itself. The owner's hands are needed only for what the agent cannot do (below).

## Rules (read first)
- **Assets are not ours.** `input/`, `build/` and `reference/` are git-ignored. Never commit, upload or bundle anything
  extracted from the pak or the exe (string dumps, text, layouts), nor anything under `reference/` (the owner's video
  frames). Docs may cite names and counts as evidence, never bulk text. Only our own code goes in git. This is for the
  owner's personal use on their own device.
  **One exception (the owner, 2026-11-25):** the locally built VPK may carry the app's icon and LiveArea made from the owner's copy at build time
  (`tools/vita_livearea.sh`: the exe's own icon, the main menu's background and logo, into `build/vita/sce_sys/`). Still never in git or uploaded anywhere.
- **No disassembly of the exe** unless the owner asks. Evidence from it so far comes from string dumps only.
- **Say what is verified.** Distinguish "ran on PC", "ran in the test suite", "ran on the Vita (driven by the agent)" (what Claude Code saw
  through vita-agent-use: screenshots, the log) and "ran on the Vita" as the owner reports it. Never claim more than was seen: a screenshot
  shows a frame, not how it moves or sounds.
- **The device loop, after each change:** build, install and run it on the Vita with `scripts/vita_agent_test.sh` (it builds the VPK,
  installs and launches it, enters the battle, then `scripts/vita_agent/battle_run.py` spells words, attacks until the enemy dies and
  screenshots the attack sequence and the stage change into `build/device/`). Look at the screenshots, read the log, and report what you saw
  labelled "ran on the Vita (driven by the agent)".
- **Send the owner only what needs their hands:** OK prompts on the Vita, reboots, recovery, anything on the original PC game (native
  screenshots and clips), sound, and judgement calls. Never change the Vita's `tai/config.txt`, plugins or system files, and never reboot it,
  without the owner's explicit OK for that change; backups of the config are in `~/vita-backup/`. PS + SELECT on the Vita stops the agent.
- **Evidence over guessing.** When the original behaviour of a script function or engine call is unclear, read the bytecode
  (`tools/dis.py`) and the call sites before inventing semantics. Mark anything inferred with a `TODO(verify)` comment.
- **Small steps, always green.** Run `make test` before saying something works. Commit after each working step.
- Keep `src/vm/` portable C99, no dependencies, `-Wall -Wextra` clean (it must compile with VitaSDK's `arm-vita-eabi-gcc`).
- **No `%z` in printf formats** (Vita newlib prints "zu" literally and shifts every later argument). Cast to
  `unsigned long` and use `%lu`. `make test` fails on any `%z` in src/ or tests/.
- **The script dialect is 0-based.** Tables built by constructors, `#t`, `t[#t] = v`, varargs `arg[0]`, `unpack`, and
  PopCap's `string.sub(s, start0, length)` / `byte` / `find` all count from 0. Anything C hands to Lua (lists, indices,
  string positions) must follow that too. Evidence per native: `docs/natives.md`.
- **GC rooting from C.** A value referenced only from C must live in `L->registry`. Values a native keeps across a call
  back into Lua must sit on the VM stack below `L->top` (see `t_sort`, `t_foreach`); writes above `L->top` need `touch()`.
  Collections only happen at interpreter safepoints, never mid-native. Run `make test-gc` after touching any of this.

## Layout
```
input/            the owner's main.pak (git-ignored)
build/            extracted files and build output (git-ignored)
src/vm/           lvm.c / lvm.h - interpreter for the game's Lua bytecode (portable C99); lcompile.c - loadstring subset
src/res/          fs.c (data access: overlay, then main.pak, then loose files), pak.c (pak reader, index in memory),
                  resources.c (resources.xml), image.c (JPG/PNG/GIF + mask -> RGBA)
src/gfx/          gfx.h drawing/input interface; gfx_sdl.c PC backend
src/engine/       engine.c - natives the exe gave the scripts (resource globals, profile, sexy, app, image, font, graphics);
                  fastpath.c - Particle/AnimationClass:Update in C with guards (docs/fastpath.md); ticksched.c - 100 Hz schedule (docs/ticks.md);
                  gridcur.c - D-pad cursor movement over the grid's tiles (docs/battle_plan.md)
                  included into engine.c: battle.inc (the battle, map, hall), options.inc (Options, T36), reallyquit.inc (T37), users.inc (T38);
                  curtain.c - the curtain and the loading box (T39)
src/anim/         pam.c/pam.h - .pam player: parse, draw list, quad drawing, PamAnim instances (ticks, commands/STOPPED events, labels, mod files), portable C99
src/screens/      mainmenu.c - the main menu (C++ in the original), canvas drawing + input, portable
src/pc/           game.c (SDL2 window), boot.c, menushot.c, findpos.c, fontsheet.c, resview.c (needs libsdl2-dev)
src/vita/         Vita test app: main.c (SceDisplay/SceCtrl), swfb.c + viewer.c (portable software screen), preview_pc.c
                  applog.c (log.txt: open/append/close per line, size-checked; never freopen stdout)
third_party/stb/  stb_image.h (vendored decoder, public domain)
tests/            vmtest.c (load all scripts + run main chunks against stubs), vmcall.c (call real script functions),
                  restest.c (manifest parse + decode every manifest image), paktest.c (pak reader + fs mount),
                  logtest.c (app logger), fasttest.c (C fast path vs the original Lua, field by field), schedtest.c (update schedule), gridcurtest.c (cursor rules), attack_test.py (attack damage vs the readme's tables), pamtest_c.c / pamnative.c / pamscripts.c / pamplayer_test.py (PAM player, natives, real PAMAnimator.luc);
                  with input/main.pak present, make test reruns restest and vmtest from the pak and diffs the results
tools/            unpak.py (pak extractor), luac50.py (bytecode parser module), dis.py (disassembler),
                  pseudo.py (rough pseudo-Lua; `make pseudo` -> build/pseudo), exe_api.py (`make exe-api`),
                  jp2overlay.sh (make overlay: .jp2 -> PNG overlay in build/overlay); exe_letterfreq.py / exe_loadtips.py (make overlay: the letter table and
                  the loading tips from the owner's exe into build/overlay/properties, never into git)
docs/opcodes.md   bytecode format and full opcode table
docs/natives.md   library semantics and the evidence for them (0-based dialect)
docs/resources.md resources.xml, image/mask conventions, what is decoded and what is not
docs/vita.md      Vita build, test screen, portability checks, vdpm packages
docs/fonts.md     bitmap font format (SexyApp ImageFont) with evidence
docs/engine.md    what the C++ engine did: 800x600, main menu not in scripts, engine surface counts
docs/pam.md       .pam format and player, checkpoint by checkpoint
docs/pam_natives.md sexy.*PopAnim natives: script-called method, behaviour, evidence
docs/engine_api.md exe strings vs script calls: API names, Lua entry points, product/version
docs/mainmenu.md  main menu rebuild plan and its evidence
docs/gc.md        GC trigger policy and measurements
docs/fastpath.md  valid-word fast path: guards, equivalence test, measurements
docs/ticks.md     100 Hz updates over 60 Hz frames (whole 1/300 s units, frames snapped)
docs/vita_agent.md driving the Vita from the PC (vita-agent-use): setup, commands, the device loop
docs/widescreen.md the owner's chosen widescreen battle layout (mockup B10), parked
scripts/          run_vmtest.sh; vita_agent_test.sh + vita_agent/ (the device loop through vita-agent-use)
```
Commands: `make extract` (needs `input/main.pak`), `make` (build), `make test`, `make test-gc` (GC stress + sanitizers),
`make vita` (VPK, VitaSDK in `~/vitasdk`), `make vita-preview` (render the Vita test screen on PC).
`make game` (SDL2 window: the Vita app's loop with sound; data in build/pcdata), `make boot` (start-up log), `make menushot` (menu to PNGs),
`make fontsheet`, `make findpos` (positions in reference/native/menu.png).
Disassemble a script: `python3 tools/dis.py build/extracted/scripts/BattleEngine.luc` (`-f NAME` or `-f LINE` for one function).

## What the pak contains (5,157 files)
Extracted with `tools/unpak.py`. Paths use backslashes and mixed case (the game was written for Windows), so lookups must be
case-insensitive (the VM's loader does this on Linux; Vita FAT already is).
- **Images (~3,900):** mostly `name.jpg` (colour) plus `name_.gif` (alpha mask, the PopCap convention); also ~40 `.jp2` and ~40 `.png`.
- **Animations:** ~270 `.pam` (PopCap animation format). Reader not written yet.
- **Audio:** ~160 `.ogg`, a few `.wav`, one `.mo3` (tracker music; check what it is used for before deciding anything).
- **Data:** XML configs including `properties/resources.xml` (image/sound/font ids), bitmap font definitions, `.lore` text files,
  `data/compressed.txt` (the dictionary, CRLF lines, verified by hand: each line is an optional decimal prefix length plus a
  suffix; word = previous_word[:prefix] + suffix, and the prefix length carries over from the previous line when omitted.
  Example: `aah`, `3ed`, `ing`, `s`, `2l`, `3iis` decodes to aah, aahed, aahing, aahs, aal, aaliis).
- **Scripts:** 621 `.luc` files (compiled Lua). **The gameplay logic is here**: battle engine, board, creatures, dialogue.
  The C++ engine only provides drawing, sound, input and a few services.

### Pak format (tools/unpak.py extracts; src/res/pak.c reads in place)
Every byte is XORed with 0xF7. `u32 magic 0xBAC04AC0, u32 version 0`, then index entries `u8 flags (0x80 = end), u8 name_len,
name, u32 size, u64 filetime`, then the file bodies concatenated in index order.

## The Lua bytecode (full table in docs/opcodes.md)
LuaPlus-style **Lua 5.0** dialect. Summary:
- Header `1B 'Lua'` + `56 01 01 04 04 04 06 08 09 09 08` + 8-byte double test number.
- Function: source string, linedefined i32, lastlinedefined i32, nups/numparams/is_vararg/maxstack bytes, lineinfo, locvars,
  upvalue names, constants (tag 0 nil, 1 bool, 3 double, 4 int32, 5 string), child protos, code. Debug info is intact.
- Instruction word: OP bits 0-5, C 6-14, B 15-23, A 24-31; Bx = bits 6-23; sBx = Bx - 131071; operand value >= 250 means constant.
- Standard 5.0 ops, with numbering shifted by +2 from JMP onwards, plus PopCap extensions. The extensions only occur in
  functions where register 0 is `self` (class methods): 41 SETMEMBER, 42 GETMEMBER, 43 SELF_R0 (followed by 44 CALL_S / 45
  TAILCALL_S), 46 INTCAST; 37/38/40 are constant-operand forms of GETGLOBAL/SETTABLE, and 36 is GETTABLE with a constant key
  that also moves a staged first argument for static calls `T.f(x, ...)` (see docs/opcodes.md).
- Vararg functions get an `arg` table in the register after the fixed params, 0-based (`arg[0]`, `arg.n`).
- **Open question, TODO(verify):** op 43/44 on a name that is really a global (e.g. `setmetatable`). The VM looks it up on `self`,
  falls back to the global and drops the implicit self argument (marker `T_NOSELF`). Everything that has run so far is
  consistent with this, but method bodies are mostly unexercised.

## VM status (src/vm)
- **The dialect is 0-based** (constructors, `#t`, `t[#t] = v`, varargs `arg[0]`, `unpack`, `pairs` order, and PopCap's
  `string.sub(s, start0, length)` / `byte` / `find`). Evidence and every native's semantics: `docs/natives.md`. Keep it in
  mind for anything the engine hands to Lua.
- All 621 scripts load and all 621 main chunks run against stubbed engine objects (`tests/vmtest.c`).
  `tests/vmcall.c` calls real script functions with hand-derived expected results (69 checks); `make test` fails on any
  load/run error or failed check.
- Natives done: base subset incl. real `require`/`_LOADED`, `loadstring` (subset compiler, `lcompile.c`), `getclass`,
  `setprot` (no-op), `collectgarbage`, `debug.getinfo`; `string` (+ `find` with Lua 5.0 patterns, `tonum`, `addslashes`);
  `table` (+ `contains`, `rawcontains`, `removeidx`); `math`; `bit`; `io.open/close` and file `lines/read/write/close`.
- PopCap opcodes 36 (static call) and 41 (SETMEMBER) have non-obvious semantics; see `docs/opcodes.md`. Both are
  TODO(verify) against the engine, but the class/constructor paths in vmcall depend on them and pass.
- **Garbage collector:** stop-the-world mark & sweep (lvm.c, "garbage collector"). Collections run only at interpreter
  safepoints (NEWTABLE, CONCAT, CLOSURE, CALL, TFORLOOP) or via `collectgarbage()`/`vm_gc_collect`, never in the middle of a
  native. Rules for C code: anything referenced only from C must live in `L->registry`; values a native keeps across a
  call back into Lua must sit on the VM stack below `L->top` (see `t_sort`, `t_foreach`); writes above `L->top` need
  `touch()`. `make test-gc` reruns both suites with a collection at every safepoint under ASan/UBSan/LSan (passes, ~65 s).
  Trigger: growth based (pause 200 = heap may double, 1 MB floor, first at 4 MB); measurements in `docs/gc.md`.
  All 621 scripts loaded in one VM: 3.6 MB live heap (PC, 64-bit). One VM per process (collector state is global).
- All script-caused reads go through `vm_readfile` / `vm_read_hook` (lvm.h); hosts point the hook at `fs_read` so
  scripts load from main.pak. The VM itself stays free of src/res.
- **Table size hints (T3):** each NEWTABLE site remembers the hash size its tables grew to (max 64 slots) and presizes the next ones
  (lvm.c "table size hints"). pairs() order of string-keyed tables can differ from before (it already differs from the original game's).
- The loader needs a search path: scripts call `dofile("ClassLink.lua")` and `dofile("scripts/MiniGames/X.lua")`; the files are
  `.luc`. See `vm_searchpath` in lvm.c.

## What the C++ engine must provide (found by scanning the scripts)
- **Resource constants** `IMAGE_*`, `SOUND_*`, `FONT_*`, `MUSIC_*`... created as globals from `properties/resources.xml`.
- **Tables:** `profile` (Get, Set, KeyExists, Save, Delete), `sexy` (NextRand, PlaySample, GetFilesInDirectory, PrintWarning,
  GetPopAnimLabelFrame, DebugMsgBox, StrLess).
- **Object methods:** fonts (StringWidth, GetAscent, GetHeight), images (GetCelWidth, GetCelHeight, GetWidth), and the widget
  object behind `mCObj` (CreateLuaWidget, WrapWidget and friends; see `scripts/common/LuaWidget.luc` and `App.luc`).
- Globals the scripts read: `gApp`, `gCApp`, `gAppWidth`, `gAppHeight`, `gTileWidth`, ... (some are set by scripts, some by C++).
- **Native resolution is 800x600 (confirmed):** `common.lua` sets `gAppWidth = 800`, `gAppHeight = 600`; full-screen art is
  800x600 (docs/engine.md).
- **Full API list from the exe's strings, and the Lua functions the engine calls (boot: `main.LoadRequiredScripts`,
  `main.LoadInitialResources`; battle: `gBattleEngine:Draw...`): docs/engine_api.md.** Every name the scripts call on
  engine objects exists in the exe, except dead code (`CreateLuaLabelWidget`) and lowercase `profile.get/set/save`.
- **The main menu, title screen, options and loading screens are C++ in the exe**, not scripts (docs/engine.md). We
  rebuild them in C from their images; text and layout come from the exe strings and the owner's reference frames.

## Roadmap
1. ~~**VM completion:** the missing natives, then a simple mark-and-sweep GC, with regression tests in `tests/`.~~ Done
   (compiles with VitaSDK, warning-free; runs on PC only so far). Open: the TODO(verify) items in docs/natives.md and docs/opcodes.md.
2. **Resource layer** (in progress; PAM player step 1 done, docs/pam.md Checkpoint 4, PC only; see docs/resources.md). Done: `resources.xml` parser, JPG/PNG/GIF + mask to
   RGBA (test suite), `gfx_*` interface + SDL2 viewer (compiles; not yet run), JPEG 2000 via a PNG overlay
   (`make overlay`, needs `libopenjp2-tools`; pipeline tested with stand-in PNGs). Open: fonts, OGG audio. Keep all drawing behind `gfx_*` so PC (SDL2) and Vita backends can differ.
3. **SDL2 PC frontend:** window, input, game loop that calls into the Lua `GameApp`. Read `gAppWidth/gAppHeight`; the Vita
   screen is 960x544, so plan scaling. First visible goal: the main menu.
4. **One battle:** Lex against one early enemy via `BattleEngine` (letter board, word entry, dictionary check, damage, enemy
   animation via `.pam`, UI, sounds).
5. **Vita port:** (started: `make vita` builds a test VPK, see docs/vita.md; VitaSDK is in `~/vitasdk`) VPK packaging, data under `ux0:data/`. Rendering via vitaGL or
   SDL2-for-Vita (decide then; libshacccg is installed on the owner's Vita). Log to `ux0:data/<app>/log.txt` so the owner can
   send crashes back. Check memory early: texture budget and the GC.

## Working notes
- The dictionary check and many tuning values (gem bonuses, spawn chances, word-length bonuses) are in script constants and XML,
  not C++ - read them there.
- The scripts' error messages include the original source file and line (debug info is intact), which makes engine/stub
  mismatches easy to locate.
- Keep a short log of decisions and findings in `docs/` as you go (new formats, engine call semantics you verified).

## AUTONOMOUS RULES
- Work only from TASKS.md, in order. Commit after each finished task with tests passing.
- Never change the Vita's system config, plugins or ur0:tai. Only deploy the VPK and
  files under ux0:data/bookworm.
- Never edit input/, reference/, build/, or any .pak/.exe/.vpk/.dll file.
- If a task needs a reference clip, a config change or a decision, write NEEDS_HUMAN.md
  with what you need and stop.
- Label results "ran on the Vita (driven by the agent)" only when you actually ran them.
- Keep reports short.
