# Valid-word fast path (src/engine/fastpath.c)

**Why:** with a valid 11-tile word up, the update cost 8.7x the idle board in VM instructions (docs/leaks.md, "Tick cost"). The profile of that phase
(`build/soak --soft --prof`) put 59% of the instructions in `Particle:Update` (Particle.lua:59, ~220 calls per frame) and 21% in `AnimationClass:Update`
(AnimationClass.lua:167, which every particle calls).

**What:** both functions as C natives, installed over `Particle.Update` and `AnimationClass.Update` at battle start (`fast_install`, log line `fast path: ...`).
- Translated line by line from the bytecode (`tools/dis.py ... -f 59` / `-f 167`); the source lines are in the comments.
- Installed only if both globals hold exactly that bytecode: first line, parameter count, instruction count and an FNV-1a hash of the code.
- Guards run before anything is written. Every field that is written or used in arithmetic must be a live field of the object's own table, and a number
  where arithmetic is done. Truth tests use the exact GETMEMBER lookup (`vm_getmember`). `math.abs`/`math.sqrt` must be the VM's own. `prevent_offscreen` and
  `mRandomize` (which call into the image and `sexy.NextRand`) are excluded. Any failed guard runs the original Lua function (kept in the registry).
- New VM API for this: `vm_gettable`, `vm_getmember`, `vm_setmember` (exact GETTABLE / op 42 / op 41 semantics) and `vm_rawslot`.
- `fast_enabled = 0` (soak: `--no-fast`) sends every call to the Lua original.

**Equivalence test (`tests/fasttest.c`, in `make test`; GC-stress builds in `make test-gc`):** loads the real Particle.luc and AnimationClass.luc. For each
of 4,000 random object pairs (states chosen to reach every branch, including exact 0/255 alpha, pulse limits, ping-pong ends and negative counters), it
calls the Lua original on one copy and the native on the other for 1-120 ticks. After every call it compares the results and every field, deep and bit for bit.
Errors must match too: nil fields, numeric strings, an own `math` table and `prevent_offscreen` hit the guards (~7% of Particle calls, ~29% of
AnimationClass calls in the test). Mutation check by hand: changing any comparison bound (`<=` to `<`), a velocity term or a ping-pong branch fails the test.

**Measured (PC):**
| | Lua | C fast path |
|---|---:|---:|
| soak, valid 11-tile word, VM instructions per frame | 23,534 | 4,580 |
| soak, idle board, instructions per frame | 2,682 | 2,654 |
| soak, valid 11-tile word, update ms per frame | 0.12 | 0.085 |
| one sparkle update (fasttest) | ~430 ns | ~130 ns |

- In the soak (real objects, 5,000 frames) no guard failed: 147,288 particle and 128,335 animation updates ran in C, 0 in Lua.
- The 11-tile word now costs 1.7x the idle board in instructions instead of 8.7x. The remaining PC time is mostly natives called from `Tile:Update`, these included.
- **Vita: not measured.** Expected: the 6-13 ms per tick projected in docs/leaks.md shrinks by roughly the instruction ratio. TODO(verify): the `battle ticks:` log line
  (cost per tick while a long valid word is up) now ends with `fast path: particles N C / M Lua, anims ...`; M should stay 0.

## T3 additions (2026-11-19)
- `Particle:Update(true)` (prevent_offscreen, lines 99-106) runs in C when `mAnim.mImage`'s GetCelWidth/GetCelHeight are the engine's natives
  (`fast_set_cel_natives`); everything those lines read is checked before any write. These were all 7640 Lua fallbacks after a kill (gravestone,
  altar and explosion particles). Fallback reasons are counted (`FastStats.part_why`, `build/battle` command `fast`).
- `common.FirstAvailableIndex` (common.lua:270) in C (`fast_install_fai`): the same walk with `table_next`, guarded by the global `next` being the VM's.
  tests/fasttest.c compares both on 3000 random tables plus a replaced `next` and a nil argument.
