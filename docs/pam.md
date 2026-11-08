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
| 9 | i16 x4 | 0, 0, 4500, 6000 | x, y, w, h. Units unknown: TODO(verify). Not pixels (800x600 menu); 4500/6000 = 225x300 if /20 (twips) |
| 17 | u16 | 24 | part count |
| 19 | parts | | per part: u16 name length, name bytes, then 6 bytes |

- **Part names:** 24 for mmlex (`mmlex_basehead`, `_body`, `_blink2`, ... `_snowflake`), file order = part index (TODO(verify) that
  frames refer to this index). Three carry an `(add)` prefix (`mmlex_heart`, `_confetti`, `_heartstar`): the PopCap
  convention for additive blending, which the prefix says but is not proven here; strip it to get the file name.
- **Image files:** each part name (prefix stripped) matches a file in `images/pam/images/` (jpg + `_` mask gif, same convention as
  docs/resources.md): checked for all 24.
- **The 6 bytes after each name** are all zero in mmlex: meaning unknown (candidates: per-part size or cel counts); TODO(verify) against
  other .pam files, which may have non-zero values.
- **The 6 bytes after each name** are three i16 (x, y, rot) in the same shape as a change record (below). Zero for 4,537 of ~5,000
  parts, non-zero for 474 (e.g. `3SeaWitch` `3Seawitch_UprArm` = 1986, 498, 113; `3Seawitch_LwrArm` = 1081, 476, 0).
  **They are not a default transform that the image's wrapper sprite repeats**: in every file the one-frame wrapper sprite of a
  part has x=y=rot=0 (checked 5,018 wrappers; 474 non-zero parts all have a zero wrapper), so they are extra data. Likely the part's
  origin/anchor offset. TODO(verify) meaning and units; ordering x,y,rot is by analogy with change records, and the third value is
  usually 0, as rotation would be.

## Checkpoint 2: sprites, timelines, frames (verified: all 269 files parse to exactly the last byte, `tools/pam.py`, `tests/pamtest.py`)
No PopStudio checkout was available (`~/refs/PopStudio` absent); everything below is from the bytes. Layout after the part list:

    u16 sprite_count          (mmlex 28 at 0x1f9; 55 in 10Codex)
    sprite_count x timeline   (sprites)
    timeline                  (the main timeline; no count, runs to end of file)
    timeline = u16 frame_count, frames

No names, rates or work areas per sprite. Sprite index = position in the list; the main timeline is the animation itself and
holds the labels and commands (10Codex main: 261 frames, label `intro`).

**Frame:** `u8 flags`, then in this order, each present when its bit is set. Bits 0xC0 never occur (parser rejects them).
| bit | content |
|---|---|
| 0x01 remove | u8 n, n x u16 object id |
| 0x02 append | u8 n, n x (u16 `id` | 0x8000 if the resource is a sprite, u8 resource index) |
| 0x04 change | u8 n, n x (u16 `id` | flags, i16 x, i16 y, [i16 rot if 0x4000], [u8 r,g,b,a if 0x2000]) |
| 0x08 label | u16 length + string |
| 0x10 stop | no payload (seen 12 times: 6x flags 0x11, 5x 0x14, ...) |
| 0x20 commands | u8 n, n x (string, string) |

Evidence:
- The append record was found from mmlex: the 4 first sprites are 14-byte one-frame wrappers `01 00 | 06 | 01 00 00 i | 01 00 00 00 00 00 00`
  = append (id 0, image i) + change (id 0, x=y=0); sprite 4 appends `00 80 02` `01 80 03` = objects 0, 1 = sprites 2, 3.
  In sprite types the resource index is a sprite index (0x8000 set), otherwise an index into the part list. In all files only
  resource-flag values 0 and 0x8000 occur (additive is therefore only the `(add)` name prefix, not a flag here).
- Change object id = the id given in the append (main timeline of 10Codex: append ids 0,2,6,0x53,0x54, changes use the same ids), not the
  position. So the u16 in an append is an object id chosen by the file, the u8 is what it shows.
- Change flags seen: 0x2000 and 0x4000, alone or together (counts over all files: none 64,370; colour 67,795; rotation 432,782;
  both 44,384). Position always present. A colour alpha ramp 00,26,4d,74 (+0x27 per frame) in 10Codex proves RGBA order with alpha last;
  rotation in `mmlex` sprite 0x32 is a steady ramp (-57,-105,-146...), consistent with an angle. Units of x/y/rot unknown: TODO(verify)
  (header size 4500x6000 suggests twips /20 for x,y; rotation maybe /1000 rad).
- Command names seen (examples; data, not dumped): PLAYSOUND (72), causeDamage (466), causeFlinch (132), head, monsterwidth/-height (31),
  NOFLINCH, CUTSCENE, LEXHIDE. These are the hooks battle code reads (docs/engine_api.md / script side not yet matched).
- Open: semantics (z-order = ?, additive from name, whether the remove id is the same id space, sprite frame loop/stop behaviour),
  not just syntax. Syntax is verified by exact end-of-file on all 269 files, which is strong evidence for field sizes but not meaning.
