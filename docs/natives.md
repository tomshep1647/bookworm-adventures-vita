# Natives and dialect semantics (working notes)

How each library function behaves, and the evidence for it. "Verified" here means *derived from the call sites in the
scripts and checked by a regression test* (`tests/vmcall.c`). Nothing in this file has run on the Vita yet, and none of
it has been checked against the original engine (we don't have it). Items marked TODO(verify) are inferences the scripts
can't fully pin down.

Tools used: `tools/dis.py FILE.luc [-f NAME_OR_LINE]` (now shows source lines, locals and RK operands).

## The dialect is 0-based

PopCap's Lua counts from 0. This is the most important finding so far: stock 1-based behaviour silently breaks most
game logic.

| Area | Behaviour | Evidence |
|---|---|---|
| Table constructors | `{a, b, c}` stores keys 0, 1, 2 | `common.PORTRAIT_PICS` has the placeholder `'nil'` at position 6 and `CPANEL_TREASURE = 6` is the one panel with no portrait; `GetPanelCrap` asserts the entry for `CPANEL_LEX = 0` exists |
| `#t`, `table.getn` | element count (a numeric `n` field wins, as for 5.0's getn) | `t[#t] = v` appears 88 times (append), `#t - 1` 47 times, `#t + 1` 4 times |
| Loops | `for i = 0, #t - 1` | 60+ sites; `table.removeidx(t, i); i = i - 1` inside them |
| `pairs`/`next` order | integer keys 0, 1, 2, ... first, in order | `common.FirstAvailableIndex` walks `pairs(t)` expecting keys 0, 1, 2, ... and returns the first gap; `common.Append` relies on it |
| Varargs | `arg[0]` is the first extra argument, `arg.n` the count | `arg[0]` read 23 times, `arg.n` 16 times |
| `unpack`, `table.insert/remove/sort/foreachi`, `ipairs` | operate on indices 0..n-1 | `obj:Init(unpack(arg))` in every class constructor (67 uses of unpack) |
| `string.sub(s, start0 [, length])` | C++ `substr`: 0-based start, **length** (not end index) | `common.Trim` ends with `sub(str, first, last - first + 1)`; URLEncode uses `sub(s, i, 1)` per character; `sub(s, 0, n)` prefixes |
| `string.byte(s [, i0])` | 0-based, default 0 | Trim/URLEncode/WordMaster use `byte(s, 0)`, `byte(s, len - 1)` for the last character |
| `string.find(s, pat [, init0 [, plain]])` | Lua 5.0 patterns, 0-based init and result | `"Cerberus (Boss)"` is shortened with `sub(name, 0, find(name, "(Boss)") - 2)`: only Lua-pattern matching **and** a 0-based result give `"Cerberus"`. `main.lua` builds `"return __Book" .. sub(name, 4, find(name, ".luc") - 4) .. "GetFullEnemyList()"`, which gives `"1"` for `BOOK1.luc` only under 0-based find + substr-style sub |

Edges not visible in the scripts: TODO(verify) `find`'s second result (end position; implemented as 0-based last
character, but no script reads it), and out-of-range `sub` arguments (negative start is treated as 0; a missing or
negative length means "to the end").

The C++ engine side must follow the same convention when it hands tables to Lua (e.g. `sexy.GetFilesInDirectory`).

## Table functions (PopCap additions)

- `table.contains(t, key)`: true if `t[key] ~= nil`, following `__index`. Despite the name it tests a **key**: all 98 call
  sites pass a field name (`"mOwningClass"`, `"CObjDeleted"`, `"__index"`) or `_G` plus a global name (`"gBoard"`,
  `"SOUND_POISON"`). TODO(verify) the `__index` part: it is inferred from `rawcontains` existing separately.
- `table.rawcontains(t, key)`: same without metatables. Only use: `main.lua` checks `_G` for script classes.
- `table.removeidx(t, i)`: removes element i and shifts the rest down (0-based `table.remove(t, i)`). Every call site is in
  an index loop followed by `i = i - 1`; the result is never used.

## String functions (PopCap additions)

- `string.tonum(s)`: number or nil (call sites test against nil). Same conversion as `tonumber` for strings. TODO(verify)
- `string.addslashes(s)`: only in the debug property editor (writing values back as Lua source). Implemented as PHP's
  addslashes (backslash before `' " \` and NUL).

## Base functions

- `require(name)`: Lua 5.0 behaviour: cached in `_LOADED[name]`; the file is found through the global `LUA_PATH`
  (`main.lua` sets `"scripts/?;?;../LuaApp/scripts/?"`), then through `vm_searchpath`. It must not be an alias of dofile:
  modules would be re-run and lose their state. `main.lua` also iterates `_LOADED` itself.
- `loadstring(s)`: the game only generates names and calls, e.g. `"return NAME"`, `"return NAME:new()"`,
  `"NAME:LoadResources()"`, `"return __Book1GetFullEnemyList()"` (23 call sites; NAME comes from script/class names in
  data). `src/vm/lcompile.c` compiles that subset (names, fields, `[k]`, method/plain calls, literal arguments, return lists)
  to real bytecode. Anything else returns `nil, message` like a syntax error would.
- `getclass(name)`: returns the class table the script stored as global `name` (each class file does
  `X.base = getclass("Base"); setmetatable(X, X.base.mt)`; all 11 requested bases are script globals). If it is missing,
  `name.lua` is loaded through the search path first, because main.lua loads scripts in directory order and a subclass can
  sort before its base. TODO(verify) whether the engine loads on demand or relies on order.
- `setprot(t [, flags])`: flags seen `"li"` (_G, main.lua), `"lid"`, `"lidw"`, `"l"`, `""`, none.
  - **'i' = case-insensitive reads.** The shipped scripts read globals under a spelling that is never written:
    - `gTileOverlayPAMS` (written `gTileOverlayPAMs`) in the `LoadResources` of DestroyedTile, LockTile, PoisonTile
      and VowelToConsonant effects. `main.LoadInitialResources` runs these at every start, so the original must have
      resolved them;
    - `gEffectPAMS` (BattleEngine, FreezeEffect, HopeOfQua), `gTIleWidth` (WordMaster), `gUpdatecnt`
      (DamageMultiplierEffect).
  - Implemented: a read that misses the exact key falls back to a case-insensitive match on tables flagged with 'i'.
    The exact key wins. No global is written under two spellings, so writes are unchanged.
    `setprot(_G, "")` + `setprot(_G)` in LoadInitialResources reads as unprotect/restore, so 'i' stays on.
    Tests: tests/vmcall.c. TODO(verify) the exact original rule.
  - 'l', 'd', 'w': no effect here. `main.lua` creates globals after `"li"`, and `setprot(DRAWMODE)` is followed by
    `DRAWMODE.NORMAL = 0`, so they cannot forbid inserts. Nothing depends on an error from them. TODO(verify)
- `collectgarbage([opt [, n]])`: `collectgarbage()` (full collection, used between screens) and
  `collectgarbage("setstepmul", 50)` (a 5.1-style option, from main.lua) are used. Also supports `"count"` (KB) and
  `"setpause"` (an automatic collection starts when the heap reaches pause% of what survived the last one; default 200).
  The collector is not incremental, so stepmul is stored and returned but has no effect.
- `debug.getinfo(level | f)`: returns source, short_src, what, linedefined, currentline, nups. The base-class constructors
  (Creature/Effect/Treasure) use `debug.getinfo(2).short_src` to find the subclass's source file, which becomes `mScript`
  and `mClassName`. Level 1 = the Lua function calling getinfo; C functions have no level in this VM.

## io

Used to test whether a file exists (open + close), to read `.lore` text with `for line in f:lines()`, and (debug editor
only) to write files. Reads are relative to `vm_script_root` with case-insensitive lookup; writes go to `vm_write_root`.
`"\r\n"` is read as `"\n"` unless the mode contains `b`, like the Windows original in text mode (the data files are CRLF).
That only matters cosmetically: the lore reader runs `common.Trim(line, true)`, which strips `\r` too.

## bit

`bit.band/bor/bxor/bnot/lshift/rshift` on 32-bit integers. Only `common.URLEncode` uses it (`bit.band(byte / 16, 15)`).

## Globals read but never defined by scripts or natives

`Math` (7 refs), `Rand` (1), `dprint` (2), `gTIleWidth` (a typo, 1). Not investigated yet. They may be dead code, or
engine-provided.
