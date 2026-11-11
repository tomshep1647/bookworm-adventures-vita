# Bookworm scripts: LuaPlus-style Lua 5.0 bytecode (working notes)

## Container
- Magic `1B 4C 75 61`, then 11 header bytes `56 01 01 04 04 04 06 08 09 09 08`, then an 8-byte double test number.
- Function: source (u32 len incl NUL + chars), linedefined (i32), lastlinedefined (i32), nups, numparams, is_vararg, maxstack (1 byte each),
  lineinfo (i32 count + i32s), locvars (count; name, startpc, endpc), upvalue names (count; strings),
  constants (count; tag byte: 0 nil, 1 bool, 3 double, 4 int32, 5 string), protos (count; recursive), code (count; u32s).
- Instruction word: bits 0-5 OP, 6-14 C, 15-23 B, 24-31 A. Bx = bits 6-23 (18 bits), sBx = Bx - 131071.
- RK operands: values >= 250 mean constant K[x-250].

## Opcodes
Confirmed (same meaning as Lua 5.0): 0 MOVE, 1 LOADK, 2 LOADBOOL, 3 LOADNIL, 4 GETUPVAL, 5 GETGLOBAL, 6 GETTABLE, 7 SETGLOBAL,
8 SETUPVAL, 9 SETTABLE, 10 NEWTABLE, 11 SELF, 12 ADD, 13 SUB, 14 MUL, 15 DIV.
Shifted by +2 vs stock: 22 JMP, 23 EQ, 24 LT, 25 LE, 26 TEST, 27 CALL, 28 TAILCALL, 29 RETURN, 30 FORLOOP, 31 TFORLOOP,
32 TFORPREP, 33 SETLIST, 34 SETLISTO, 35 CLOSE.
Arithmetic (confirmed from operand constants and surrounding code): 16 POW (never used), 17 MOD, 18 UNM, 19 NOT, 20 LEN (`#x`, used in `for i=1,#t`), 21 CONCAT.

LuaPlus/PopCap additions (found by context and data-flow checks):
- 36 GETTABLE_K / "static call": R[A] = R[B][K[C-250]], always emitted right before a CALL on R[A] and right after a MOVE that
  stages the call's first argument. If that MOVE targeted A+2 (3255 of 3341 sites, `T.f(x, ...)`), the compiler reserved
  A..A+1 as for SELF and op 36 also does R[A+1] = R[A+2]; if it targeted A+1 (the other 86, all `X.base.F(self, ...)`) the
  argument is already in place. No operand field distinguishes the two (B == A and C is a constant in every case), so the VM
  looks at the preceding instruction. Evidence: the callees use their first parameter as the instance (PAMAnimator.LoadPAMFile
  writes self.mFilename and reads self.mAnimId; PAMBasedEnemy.SetInitialIntroText appends to self.mIntroDialogs; ClassLink's
  `gLinkedDynCallTable.a(aClass, theCObj)` must pass aClass). Tested in tests/vmcall.c. TODO(verify) against the engine.
- 39 SETGLOBAL (second form), 40 SETTABLE with constant key
- 41 SETMEMBER: assignment to a bare name inside a method (only in functions whose R0 is `self`). It is NOT simply
  self[k] = v: LuaApp.Init does `self.mCObj = theCObj` with an explicit SETTABLE but `gApp = self; gCApp = theCObj` with
  SETMEMBER, and gApp/gCApp are read as globals everywhere. Of 537 names written by SETMEMBER, 527 (all `mXxx`) are fields
  created elsewhere with `t.k = v`, 10 are globals (gApp, gCApp, gBattleEngine, gBookManager, gArrowHints, CHEATED, ...).
  Rule used: a live value on self wins, then a live global, then the naming convention (m + uppercase = member). Neither
  "self has it" nor "global exists" alone works: 60 members are initialised to nil first, and gApp/gCApp are declared as nil
  globals. TODO(verify) against the engine.
- 42 GETMEMBER: R[A] = self[K[Bx]], also reads globals (class tables) through the same path
- 43 SELF_R0: R[A] = self[K[C-250]]; R[A+1] = self  (always followed by 44 or 45)
- 44 CALL_S: like CALL, with the implicit slot A+1 from 43
- 45 TAILCALL_S: tail-call form of 44 (`return self:Method(x)`)
- 46 INTCAST: R[A] = int(R[B])  (follows DIV/MUL)
- 48 CLOSURE (Bx = prototype index)
Also specialised forms of existing ops: 37 = SETGLOBAL for ALLCAPS names (`WORD_MASTER_TT = 0`; all 127 uses in the scripts follow a LOADK, and TooltipText's `*_TT` names are read as nil otherwise; it was mistaken for GETGLOBAL until the battle start-up needed those constants), 38 = SETTABLE with constant key AND constant value (`KEYCODE.X = 8`), 47 never used.
All opcodes that occur in the 621 scripts are now identified.

## Semantic differences from stock 5.0 in ordinary opcodes
- The dialect is **0-based**: SETLIST stores constructor items at keys 0..n-1, the vararg `arg` table holds arg[0..n-1] (plus
  arg.n), and LEN (`#t`) is the element count (a numeric `n` field wins, as for 5.0's getn). See docs/natives.md for evidence.
- TFORLOOP is the 5.0 form: C+1 loop variables at R[A+2]..; R[A+2] doubles as the control variable. (An earlier VM placed the
  results at A+3 and only shifted the first one, so `for k,v in t` saw v == k.)

## Open question
43/44 on names that are really globals (e.g. `setmetatable`): implemented as lookup on self, falling back to the global with the
implicit self slot dropped (a NOSELF marker). All 621 main chunks execute with this. More evidence since: `self:setmetatable(newinst, mt)`, `self:unpack(arg)` and
`self:collectgarbage()` inside class methods only make sense with this fallback.
