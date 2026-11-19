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

def clicks(board, word):
    used, out = set(), []
    for ch in word.replace("QU", "Q"):
        i = next(i for i, c in enumerate(board) if c == ch and i not in used)
        used.add(i)
        out.append("click %d %d;wait 0.3" % (325 + (i % 4) * 50, 330 + (i // 4) * 50))
    return ";".join(out), used

def run(board, script):
    r = subprocess.run([BATTLE, "--board", board, "--secs", "6", "--script", script, "--png", "/dev/null", DATA], capture_output=True, text=True, timeout=300)
    return r.stdout + r.stderr

def attack_case(board, word, gem_cells=()):
    cl, used = clicks(board, word)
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

# 3. (M6) the used cells are refilled: the board line printed after the attack has 16 letters and no gap
m = re.search(r"^board: ([A-Z.]{16})$", out11, re.M)
if "--no-refill" not in sys.argv:
    check(m is not None and "." not in m.group(1), "after the 11-letter attack all 16 cells hold a tile again: %s" % (m.group(1) if m else "no board line"))
    if m:
        kept = [c for i, c in enumerate("DESCRIPTIONAMLKU") if i not in used11]
        check(all(c in m.group(1) for c in kept), "the 5 unused tiles are still on the board (fallen, not replaced)")

print("attack_test: %d failed" % fails)
sys.exit(fails)
