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
- 36 GETTABLE with constant key (R[A] = R[B][K[C-250]])
- 39 SETGLOBAL (second form), 40 SETTABLE with constant key
- 41 SETMEMBER: self[K[Bx]] = R[A]            (only in functions whose R0 is `self`)
- 42 GETMEMBER: R[A] = self[K[Bx]], also reads globals (class tables) through the same path
- 43 SELF_R0: R[A] = self[K[C-250]]; R[A+1] = self  (always followed by 44 or 45)
- 44 CALL_S: like CALL, with the implicit slot A+1 from 43
- 45 TAILCALL_S: tail-call form of 44 (`return self:Method(x)`)
- 46 INTCAST: R[A] = int(R[B])  (follows DIV/MUL)
- 48 CLOSURE (Bx = prototype index)
Also specialised forms of existing ops: 37 = GETGLOBAL (ALLCAPS constants), 38 = SETTABLE with constant key AND constant value (`KEYCODE.X = 8`), 47 never used.
All opcodes that occur in the 621 scripts are now identified.

## Open question
43/44 on names that are really globals (e.g. `setmetatable`): implemented as lookup on self, falling back to the global with the
implicit self slot dropped (a NOSELF marker). All 617 runnable main chunks execute with this, but method bodies are mostly unexercised.
