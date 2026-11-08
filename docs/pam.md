# PAM animations (.pam)

Reverse-engineering log, checkpoint by checkpoint. Evidence is the owner's pak only (no PopStudio clone was available,
no exe disassembly). `tools/pam.py` reads what is verified; `tests/pamtest.py` checks it (in `make test`, needs `build/extracted`).
All integers little-endian.

## Checkpoint 1: header and part list (verified on `images/pam/mmlex.pam`, header-only on all 269 files)
| offset | type | value in mmlex | meaning |
|---|---|---|---|
| 0 | u32 | 0xBAF01954 | magic (bytes `54 19 F0 BA`); same in all 269 `images/pam/*.pam` |
| 4 | u32 | 1 | version; 1 in all 269 files |
| 8 | u8 | 12 | frame rate (fps). TODO(verify): value only, plausible; frames not read yet |
| 9 | i16 x4 | 0, 0, 4500, 6000 | x, y, w, h. /20 = pixels: 225x300 px. **Verified** by drawing mmlex at 1:1 against the native screen (Checkpoint 3 below); the x,y origin is 0,0 in every file checked there (mmlex) |
| 17 | u16 | 24 | part count |
| 19 | parts | | per part: u16 name length, name bytes, then 6 bytes |

- **Part names:** 24 for mmlex (`mmlex_basehead`, `_body`, `_blink2`, ... `_snowflake`), file order = part index (TODO(verify) that
  frames refer to this index). Three carry an `(add)` prefix (`mmlex_heart`, `_confetti`, `_heartstar`): the PopCap
  convention for additive blending, which the prefix says but is not proven here; strip it to get the file name.
- **Image files:** each part name (prefix stripped) matches a file in `images/pam/images/` (jpg + `_` mask gif, same convention as
  docs/resources.md): checked for all 24.
- **The 6 bytes after each name** = the part's own transform: `i16 rot, i16 x, i16 y` in that order, rot/1000 radians, x and y /20 pixels.
  Source: PopStudio `ImageInfo` Read for version 1 (concept only: rotation as sin/cos, translation in twips). **Verified**:
  with it mmlex's parts assemble into Lex at 1:1 (Checkpoint 3). Zero for 4,537 of ~5,000 parts, non-zero for 474 (`3Seawitch_UprArm`:
  rot 1.986 rad, x 24.9, y 5.65). My first reading (x, y, rot) was wrong; the field order is rot, x, y. It is applied to the image
  first, then the sprite/object transform on top (the image wrappers' own change records are all 0,0,0, which is why it looked redundant).

## Checkpoint 2: sprites, timelines, frames (verified: all 269 files parse to exactly the last byte, `tools/pam.py`, `tests/pamtest.py`)
No PopStudio checkout was available (`~/refs/PopStudio` absent); everything below is from the bytes. Layout after the part list:

    u16 sprite_count          (mmlex 28 at 0x1f9; 55 in 10Codex)
    sprite_count x timeline   (sprites)
    timeline                  (the main timeline; no count, runs to end of file)
    timeline = u16 frame_count, frames

No names, rates or work areas per sprite. Sprite index = position in the list; the main timeline is the animation itself and
holds the labels and commands (10Codex main: 261 frames, label `intro`).

**Frame:** `u8 flags`, then in this order, each present when its bit is set. Flag names from PopStudio `FrameFlags`; byte layouts
confirmed by our files (all 269 end exactly at EOF, and every id is consistent, see below). Counts: `u8 n`, and 255 means a `u16`
count follows (PopStudio; no file here needs it).
| bit | content |
|---|---|
| 0x01 remove | n x object id: `u16`, 2047 = escape, then `i32` (PopStudio; not needed here) |
| 0x02 append | n x: `u16 v` (id = v & 2047, 2047 = escape + `i32`; 0x8000 resource is a sprite; 0x4000 additive; 0x2000 + `i16` preload frames; 0x1000 + string name; 0x0800 + `i32` timescale/65536), then `u8 resource` |
| 0x04 change | n x: `u16 v` (id = v & 1023, 1023 = escape + `i32`; 0x4000 `i16` rotation/1000 rad comes first; then always `i16 x, i16 y` /20 px; 0x2000 then `u8 r,g,b,a`). PopStudio also has 0x1000 matrix, 0x0800 long coords, 0x8000 src rect, 0x0400 anim frame; **none occur in any of the 269 files**, the parser rejects them |
| 0x08 label | u16 length + string |
| 0x10 stop | no payload |
| 0x20 commands | u8 n, n x (string command, string parameter): Flash `fscommand("cmd", "param")` (PopStudio's XFL import reads exactly that) |

Findings (V = verified here on the files or the render, S = from PopStudio only, TODO(verify) against the engine):
- **Units.** V: x, y, width, height of the header and every x/y in a change or part record are /20 = pixels (twips); header position
  (0,0) and size 225x300 px for mmlex. V: rotation is /1000 radians (a steady +0.128 rad/frame ramp in `mmlex` sprite 0x32; assembled Lex
  matches the screenshot). Matrix form (S, standard 2D, y down): a=cos, b=sin, c=-sin, d=cos; x' = a·x + c·y + tx, y' = b·x + d·y + ty.
- **Frame rate.** V value (12 in mmlex). Version 1 has one rate for the whole file (PopStudio: sprites copy the header rate when version < 4).
- **Ids are layers / z-order.** S: PopStudio's XFL writer makes one Flash layer per object id, sorted so that the higher id is on top. Draw
  objects in ascending id; V: the ids are consistent with that in all files: no append over a live id, no remove of a dead id, no change
  of a dead id. The resource `u8` in an append is the sprite index (0x8000) or part index. V: every append has a change record for the same id in the
  same frame (28,798 of 28,798), so an object is positioned the frame it appears. S: an object keeps its last transform and colour until
  changed; initial = identity, white.
- **Remove.** V (consistency) / S: removes the object id from the display list; the id can be appended again later (mmlex main reuses ids).
- **Sprites loop.** S: PopStudio draws a child sprite's frame as `(parent_frame - frame_when_appended) % child_frame_count`.
- **Stop.** S: only the main timeline's stop means "stop here" (PopStudio imports `stop();`); V: it occurs 1,804 times in main timelines
  (mmlex: after idle at 168, after each reaction) and 13 times in sub-sprites, whose meaning is unknown (TODO(verify)).
- **Labels and commands.** V: labels exist only in main timelines (2,301; mmlex: idle, welcome, adventure, arena, minigames, options, halloffame, ...,
  winter), commands only in main timelines (1,078; e.g. `PLAYSOUND SOUND_LEX_WARPOUT`, `causeDamage`). A label names where the engine jumps
  (`GetPopAnimLabelFrame` is in docs/engine_api.md); a command is passed to the host when the frame is reached. TODO(verify): whether the
  host reads them on every pass, and what the engine does with labels (jump then play to the next stop).
- **Additive.** V: the append additive flag (0x4000) is never set in any file, so additive blending comes from the `(add)` part-name prefix.
- **Not in version 1.** Image size, sprite names/rates/work areas, `main_sprite` flag exist only in versions 4+ (PopStudio). Our files are all version 1.

## Checkpoint 3: mmlex against the native screen (`tools/pamrender.py`, `tests/pamrender_test.py`; PC only, needs ffmpeg and the owner's reference screenshot, skipped without them; never built for the Vita)
Drew mmlex's main timeline (frames 0..160 of `idle`) with the rules above (parts via their JPG + `_` mask, ascending id, no scaling):
- The result is Lex, assembled correctly (head, glasses, bow tie, tail), upright, at **1:1 scale**.
- Fit against `reference/native/menu.png` on the opaque green-body pixels above the book (5,504 px): **mean |diff| 2.4 summed over R,G,B**
  at animation origin = screen **(290, 269)** (search window ±20 px, minimum interior). The measured Lex box 303..490 x 279..552 sits
  inside the 225x300 animation rectangle at 290..515 x 269..569 (box starts 13 px right, 10 px down). The idle frames compare identically (the head
  does not move in this region), so the frame is not pinned by this test. Not yet checked: eyes/blink frames, parts below the book (it covers them),
  colour tint and the additive parts. Lex's shadow edge and the book overlap were excluded.
- Placement TODO(verify): (290, 269) is a fit, not a rule from the files; the header position is 0,0. The menu code may centre or offset the
  animation (the original calls with some origin).

## Checkpoint 4: the C player, step 1 (`src/anim/pam.c`; PC tests pass, **not yet run on the Vita**)
Portable C99 port of `pam.py` + `pamrender.py`: parse (rejects what pam.py rejects), part images via `img_load` (`images/pam/images/<name>`, mask folded
into alpha), a draw list per main-timeline frame (`pam_drawlist`: image, 2x3 matrix including the part's own rot/x/y, RGBA, additive from the `(add)`
prefix, layer), and `pam_draw` through the painter's `draw_quad` (GPU: `gfx_draw_quad`; canvas: `canvas_blit_quad`). `PamPlayer` steps at the file's fps
through a frame range and wraps. A frame is replayed from frame 0 of its timeline each time (no cached state; the files are short).
- **Colour (new rule, TODO(verify) against the engine):** an object's `r,g,b,a` is inherited down the sprite chain (product /255); RGB multiplies the texel, A
  scales its alpha. 17,283 of 112,179 change records carry a non-white colour, so it matters. `pamrender.py` got the same rule (its screenshot fit is unchanged: 2.38 at 290,269).
- **Step 2 (below, and docs/pam_natives.md) did the rest:** commands/events, label jumps, sub-sprite stops, the `sexy.*PopAnim` natives. The `PamPlayer` of this step is gone; the menu uses `PamAnim`.
- **Checks** (`make test`): `tests/pamtest_c.c` (hand-built file: parse, rejects, matrix/colour maths, drawing, player wrap; no owner files needed);
  `tests/pamplayer_test.py`: all 269 files' part/sprite/frame/fps counts and draw-item counts at frame 0 and the middle frame equal the Python reference; pixels of
  mmlex (12 frames incl. the blinks at 70/72 and a reaction at 400) and of MG1-5 (1 part), FG2-8 (19), 4WereHawk (23), 3SeaWitch (non-zero part transforms), SupaMedusa (63 parts,
  136 sprites) against pamrender over black. **Tolerance: >= 99.5% of pixels within 8 levels and mean |diff| <= 1.0.** Measured: worst share 99.72% (SupaMedusa), worst mean 0.19 (FG2-8),
  mmlex 0.06-0.08; the rest is float rounding on rotated edges. This proves the C player equals the Python reference; the reference itself is only checked against the screenshot (Checkpoint 3).
- **Lex in the menu:** looped idle at (290, 269) above the buildings and below the tome. Whole-menu match against the native screenshot: 89.9% -> **94.6%** within 12 levels (test floor raised to 94).
  Idle animation is mostly still (blink swaps at frames 14/16, 69-75, 128/130). Menu textures: 13 resident, 3.19 MB.
- Gotcha: newlib on the Vita `#define`s `quad`, so the Painter member is `draw_quad`.

## Checkpoint 5: instances, events and the natives (step 2; PC tests pass, **not yet run on the Vita**)
Full table of script-called method, behaviour and evidence: **docs/pam_natives.md**. Summary:
- `PamAnim` (src/anim/pam.c) plays a shared `Pam` at 100 ticks per second (`fps/100` frames per tick). Entering a frame sends its commands in file order, then `STOPPED` if it has
  the stop flag (and holds). A `Play` sends the events of the frame it lands on. Labels are case-insensitive jump targets and never events. Callbacks may play/reset/free the anim;
  nesting beyond 8 is dropped with a logged error. Mod `.txt` files (`SetPamFile`, `Remap`) load through `pam_load`.
- **Idle looping is the script's:** `PAMAnimator.PAMListener` restarts `idle` on `STOPPED`. The menu's Lex does the same in `lex_event`. `tests/pamscripts.c` runs the real `PAMAnimator.luc`:
  mmlex loops through the listener, a mid-segment `causeDamage` is seen from Lua on exactly its tick, `OFFSET` is in `mXOff` right after `Play`, `DeletePopAnim` clears `mAnimMap`.
- **Exactness test:** `tests/pamnative.c` plays all 2301 labels of all 269 files through the natives and checks every event (command, parameter, STOPPED) against the parsed file
  and an independent tick calculation.
- **Sub-sprite stops:** all 13 are on the sprite's last frame; a sub-sprite holds there once reached (not observable from the scripts, TODO(verify)).
- Open: see "what stays open" in docs/pam_natives.md (end of timeline without a stop in 10 files, the STOPPED parameter, the Clone nil-id quirk, screen drawing in DrawPopAnim).
