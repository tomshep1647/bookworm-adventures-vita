#!/usr/bin/env python3
"""attack_test.py - M5/M6: spell a word on a fixed board, press Attack, and check the enemy's health drops by the damage the original rules give.

The game computes the damage itself (TileEngine:GetFullWordValue -> LexDefaultAttack -> DamageEffect -> CreatureBaseClass:DecHealth); this test computes the
expected value independently, from the owner's readme: letter values (adjusted length = sum, rounded half up as the scripts' math.round does), the damage
table by adjusted length, and gem bonuses (percent of the base damage, rounded up to a quarter heart as TileEngine:GetFullWordValue does). It also checks the
game's own gDamageByWordLength equals the readme's table, and (M6) that the used cells are refilled.
    tests/attack_test.py [build/battle] [DATA]      exit status = number of failures. PC only (headless build/battle); nothing here ran on the Vita.
"""
import math, re, subprocess, sys

BATTLE = sys.argv[1] if len(sys.argv) > 1 else "build/battle"
DATA = sys.argv[2] if len(sys.argv) > 2 else "input/main.pak"

# the readme (docs/battle_plan.md section 7)
LETTER = {**{c: 1.0 for c in "AEIOUDGLNRST"}, **{c: 1.25 for c in "BCFHMP"}, **{c: 1.5 for c in "VWY"}, **{c: 1.75 for c in "JK"}, "X": 2.0, "Z": 2.0, "Q": 2.75}
DAMAGE = {L: d for L, d in zip(range(3, 17), [0.5, 0.75, 1, 1.5, 2, 2.75, 3.5, 4.5, 5.5, 6.75, 8, 9.5, 11, 13])}
GEM_PCT = {"AmethystTile": 15, "EmeraldTile": 20, "SapphireTile": 25, "GarnetTile": 30, "RubyTile": 35, "CrystalTile": 50, "DiamondTile": 100}

fails = 0
def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += 0 if ok else 1

def expected(word, gems=()):
    adj = sum(LETTER[c] for c in word.replace("QU", "Q"))
    length = min(16, int(math.floor(adj + 0.5)))
    base = DAMAGE[length]
    bonus = sum(base * GEM_PCT[g] / 100 for g in gems)
    if bonus > 0:
        bonus = math.ceil(bonus / 0.25 - 1e-9) * 0.25
    return base + bonus, adj, length

def clicks(board, word, cells=None):
    used, out = set(), []
    for k, ch in enumerate(word.replace("QU", "Q")):
        i = cells[k] if cells else next(i for i, c in enumerate(board) if c == ch and i not in used)
        assert board[i] == ch
        used.add(i)
        out.append("click %d %d;wait 0.3" % (325 + (i % 4) * 50, 330 + (i // 4) * 50))
    return ";".join(out), used

def run(board, script):
    r = subprocess.run([BATTLE, "--board", board, "--secs", "6", "--script", script, "--png", "/dev/null", DATA], capture_output=True, text=True, timeout=300)
    return r.stdout + r.stderr

def attack_case(board, word, gem_cells=(), cells=None):
    cl, used = clicks(board, word, cells)
    setup = "eval gBattleEngine.mEnemyPtr:SetHealth(40, 40)"           # the Spearman has 1 heart: give it room for an 11-letter word
    for cell, gem in gem_cells:
        setup += ";eval gTileTable[gBoard:GridGetTile(%d, %d)]:AddAttribute(%s)" % (cell % 4, cell // 4, gem)
    out = run(board, setup + ";wait 0.3;" + cl + ";wait 1;word;key enter;wait 6;board")
    want, adj, length = expected(word, [g for _, g in gem_cells])
    m = re.search(r"attack over: (\S+) did ([0-9.]+) damage \(enemy health ([0-9.]+) -> ([0-9.]+)\)", out)
    tag = "%s (%d letters, adjusted %.2f -> %d%s)" % (word, len(word), adj, length, ", gems " + ",".join(g for _, g in gem_cells) if gem_cells else "")
    check(m is not None and m.group(1) == word, tag + ": the attack ran and ended")
    if m:
        check(abs(float(m.group(2)) - want) < 1e-9, "%s: damage %s, expected %g" % (tag, m.group(2), want))
        check(abs(float(m.group(3)) - float(m.group(4)) - want) < 1e-9, tag + ": the enemy's health dropped by exactly that")
    return out, used

# 1. the game's damage table is the readme's
out = run("DSBTUBRRAOJUUTIA", ";".join("eval return gDamageByWordLength[%d]" % (L - 1) for L in range(3, 17)))
vals = [float(v) for v in re.findall(r"=> ([0-9.]+)", out)]
check(vals == [DAMAGE[L] for L in range(3, 17)], "gDamageByWordLength (TileEngine.luc) equals the readme's table for lengths 3..16")

# 2. words of 3, 7 and 11 letters, and a gem
attack_case("DSBTUBRRAOJUUTIA", "BUD")                                   # 3.25 -> 3: 0.5
attack_case("DESCRIPTIONAMLKU", "POINTED")                               # 7.25 -> 7: 2
out11, used11 = attack_case("DESCRIPTIONAMLKU", "DESCRIPTION")           # 11.5 -> 12 (rounded half up): 6.75
attack_case("DSBTUBRRAOJUUTIA", "BUD", [(0, "AmethystTile")])            # 0.5 + 15% rounded up to 0.25 = 0.75

# 2b. a 3-letter word from the lower rows, so the tiles above it must fall: J U T (3.75 -> 4: 0.75)
outj, _ = attack_case("DSBTUBRRAOJUUTIA", "JUT", cells=[10, 11, 13])

# 2c. (T1) the submitted word leaves the display on Attack: drawn in the row before, not drawn from the frame after Attack to the end of Lex's attack
cl, _ = clicks("DSBTUBRRAOJUUTIA", "BUD")
out = run("DSBTUBRRAOJUUTIA", "wait 0.3;" + cl + ";wait 1;frame;key enter;wait 0.02;frame;wait 0.5;frame;wait 2;frame;word;wait 6;board")
fr = [int(v) for v in re.findall(r"^frame: word row tiles drawn (\d+)", out, re.M)]
check(len(fr) == 4 and fr[0] == 3, "T1: before Attack the word row draws the 3 tiles of BUD (%s)" % fr)
check(len(fr) == 4 and fr[1:] == [0, 0, 0], "T1: from the frame after Attack the word row is empty (frames after 0.02, 0.5, 2.5 s: %s)" % fr[1:])
check(re.search(r"^attack over: BUD ", out, re.M) is not None, "T1: the attack still runs and ends with the word hidden")

# 2d. (T2) pad focus on Scramble, Attack and Menu; X activates, Square stays a direct submit
def focus_run(word, keys):
    cl, _ = clicks("DSBTUBRRAOJUUTIA", word)
    return run("DSBTUBRRAOJUUTIA", "wait 0.3;" + cl + ";wait 0.5;" + ";".join(keys))
# an invalid word: Attack is grey; Down x4 from the first cursor press reaches Attack, X does nothing; then the buttons left/right and Up back into the grid
out = focus_run("DSB", ["key down", "focus", "key down", "key down", "key down", "focus", "key down", "focus", "word", "key cross", "wait 0.5",
                        "key left", "focus", "key left", "focus", "key right", "key right", "focus", "key right", "focus", "key left", "key up", "focus", "frame"])
fo = re.findall(r"^focus: (\w+) cell (-?\d+)", out, re.M)
# (D, S, B are in the word row: the first press shows the cursor on cell 4, two more reach the bottom row, the third goes to Attack, a fourth stays there)
check(fo == [("grid", "4"), ("attack", "12"), ("attack", "12"), ("scramble", "12"), ("scramble", "12"), ("menu", "12"), ("menu", "12"), ("grid", "12")],
      "T2: focus path grid -> Attack (Down from the bottom row; Down again stays) -> Scramble (stays at the left end) -> Menu (stays at the right end) -> grid (Up): %s" % fo)
m = re.search(r"^word: tiles=3 text=DSB valid=0 attack_lit=0", out, re.M)
check(m is not None, "T2: DSB is not a word: Attack is grey with the focus on it")
check(re.search(r"^attack: ", out, re.M) is None and "X on Attack while it is grey" in out, "T2: X on the grey Attack does nothing (no submit)")
check(len(fo) == 8 and fo[1][1] == fo[-1][1] and int(fo[-1][1]) >= 12, "T2: Up from Attack returns to the bottom-row tile the focus left (%s -> %s)" % (fo[1][1] if fo else "-", fo[-1][1] if fo else "-"))
# a valid word: X on the focused Attack submits it
out = focus_run("BUD", ["key down", "key down", "key down", "key down", "key down", "focus", "key cross", "wait 6"])
check(re.search(r"^focus: attack", out, re.M) is not None and re.search(r"^attack over: BUD ", out, re.M) is not None, "T2: X on the lit Attack submits BUD and the attack runs")
# Square submits directly with the focus anywhere (here on a tile)
out = focus_run("BUD", ["key down", "focus", "key square", "wait 6"])
check(re.search(r"^focus: grid", out, re.M) is not None and re.search(r"^attack over: BUD ", out, re.M) is not None, "T2: Square submits with the focus on the grid")
# X on Menu and on the grey Scramble: logged, nothing else happens
out = focus_run("BUD", ["key down"] * 5 + ["key right", "key cross", "key left", "key left", "key cross", "word"])
check("menu (X): the battle menu is not built yet" in out and re.search(r"^scramble \(X\)", out, re.M) is not None and re.search(r"^word: tiles=3 text=BUD", out, re.M) is not None,
      "T2: X on Menu and Scramble is logged and leaves the word alone")

# 3. (M6) the used cells are refilled: the board line printed after the attack has 16 letters and no gap
m = re.search(r"^board: ([A-Z.]{16})$", out11, re.M)
if "--no-refill" not in sys.argv:
    check(m is not None and "." not in m.group(1), "after the 11-letter attack all 16 cells hold a tile again: %s" % (m.group(1) if m else "no board line"))
    if m:
        kept = [c for i, c in enumerate("DESCRIPTIONAMLKU") if i not in used11]
        check(all(c in m.group(1) for c in kept), "the 5 unused tiles are still on the board (fallen, not replaced)")
    mj = re.search(r"^board: ([A-Z.]{16})$", outj, re.M)
    # DSBT/UBRR/AOJU/UTIA minus J(10) U(11) T(13): column 0 stays; S B O, B R and T R fall one row; three new tiles at the top of columns 1-3
    check(mj is not None and re.fullmatch(r"D[A-Z]{3}USBTABRRUOIA", mj.group(1)) is not None,
          "JUT: the tiles above the gaps fell one row, new tiles fill the top: %s (want D???/USBT/ABRR/UOIA)" % (mj.group(1) if mj else "none"))
    # 4. eight turns in a row on refilled boards (any valid 3-letter word), enemy and Lex given 500 hearts: every attack ends, the board stays full, nothing piles up
    turns = ";".join("autoword;wait 0.6;key enter;wait 9;board;eval collectgarbage();live" for _ in range(8))
    outt = run("DSBTUBRRAOJUUTIA", "eval gBattleEngine.mEnemyPtr:SetHealth(500, 500);eval gBattleEngine.mPlayerPtr:SetHealth(500, 500);wait 0.3;" + turns)
    words = re.findall(r"^autoword: ([A-Z]+) \(3 tiles\)", outt, re.M)
    overs = re.findall(r"^attack over: ", outt, re.M)
    boards = re.findall(r"^board: (\S+)", outt, re.M)
    lives = [tuple(int(x) for x in m) for m in re.findall(r"^live: tables (\d+) closures (\d+) strings (\d+) pam (\d+) linked (\d+) registry (\d+)", outt, re.M)]
    check(len(words) == 8 and len(overs) == 8, "8 turns: a word found and an attack completed each turn (%d words: %s, %d attacks)" % (len(words), " ".join(words), len(overs)))
    check(len(boards) == 8 and all(len(b) == 16 and "." not in b and b.isupper() for b in boards), "8 turns: the board is full after every refill")
    if len(lives) == 8:
        grow = [lives[-1][i] - lives[1][i] for i in range(6)]
        check(grow[3] <= 0 and grow[4] <= 0 and grow[5] <= 0 and grow[0] < 200, "8 turns: after a full collection, pams, linked objects and registry entries do not pile up, tables grow < 200 (turn 2 -> 8: %s)" % grow)
    else:
        check(False, "8 turns: live counts printed (%d)" % len(lives))

print("attack_test: %d failed" % fails)
sys.exit(fails)
