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
- **After the list** (mmlex: offset 0x1f9) comes `1C 00 01 00 06 01 00 00 ...`: 0x1C = 28 as u16 is probably the count of the next
  section (sprites/animations), not yet parsed. Next checkpoint.
