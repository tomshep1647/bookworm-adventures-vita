#!/usr/bin/env -S python3 -P
"""sweep.py [chapters] [enemies] [turns] [--book N]: start every chapter:enemy with build/battle --start C:E, play a few turns (autoword + Enter, kill the enemy on the
last turn) and report missing natives, script errors and stuck states per battle (T16). PC only; needs input/main.pak.
Run with python3 -P (tools/dis.py shadows the standard dis module). Example: python3 -P tools/sweep.py 1-10 1-7 2"""
import re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

BATTLE, DATA = "build/battle", "input/main.pak"

def rng(s):
    a, _, b = s.partition("-")
    return range(int(a), int(b or a) + 1)

BOOK = int(sys.argv[sys.argv.index("--book") + 1]) if "--book" in sys.argv else 1
if "--book" in sys.argv: i = sys.argv.index("--book"); del sys.argv[i:i + 2]
chapters = rng(sys.argv[1]) if len(sys.argv) > 1 else range(1, 11)
enemies = rng(sys.argv[2]) if len(sys.argv) > 2 else range(1, 8)
turns = int(sys.argv[3]) if len(sys.argv) > 3 else 2

def one(ce):
    c, e = ce
    turn = "autoword;wait 0.6;key enter;wait 9;key space;wait 0.5"   # Space (Cross) dismisses a stun screen; with no stun and no focus it selects nothing (the board cursor is off)
    script = "wait 2;eval return gBattleEngine.mEnemyPtr.mName;" + ";".join([turn] * turns) + ";eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);" + turn + ";wait 6"
    try:
        r = subprocess.run([BATTLE, "--board", "DESCRIPTIONAMLKU", "--secs", "6", "--script", script, "--png", "/dev/null", "--start", "%d:%d" % (c, e), "--book", str(BOOK), DATA],
                           capture_output=True, text=True, timeout=600)
        out = r.stdout + r.stderr
    except subprocess.TimeoutExpired:
        return c, e, "TIMEOUT", [], ""
    probs = []
    for l in out.splitlines():
        if re.search(r"MISSING|^FAIL|error|not loaded|attempt to", l) and "0 missing" not in l:
            l = re.sub(r"^\[[ 0-9.]+\] ", "", l)[:200]
            if l not in probs: probs.append(l)
    name = re.search(r"mEnemyPtr\.mName => (.*)", out)
    ok = "attack over" in out
    st = "ok" if ok and not probs else ("no attack" if not ok else "problems")
    if r.returncode not in (0, None) and st == "ok": st = "exit %d" % r.returncode
    return c, e, st, probs, name.group(1) if name else ""

# Book 1's enemies per chapter (the sweep 2026-11-22: the 7th start of a 6-enemy chapter has no enemy). Chapter 7 is one boss battle, the Hydra's 7 heads
# one after another (the owner): only head 1 can be started; hydra() plays through all heads in one run.
# Books 2 and 3: AddEnemy calls per chapter in Book2/Book3.lua (book 2's chapter 4 and book 3's chapter 10 are one fight each)
COUNTS = {1: {1: 6, 2: 6, 3: 7, 4: 7, 5: 7, 6: 6, 7: 1, 8: 6, 9: 7, 10: 6},
          2: {1: 6, 2: 6, 3: 5, 4: 1, 5: 5, 6: 5, 7: 5, 8: 5, 9: 5, 10: 5},
          3: {1: 5, 2: 5, 3: 5, 4: 5, 5: 5, 6: 5, 7: 4, 8: 5, 9: 5, 10: 1}}
COUNT = COUNTS[BOOK]

def hydra():
    kill = "eval gBattleEngine.mPlayerPtr:SetHealth(40, 40);eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);autoword;wait 0.6;key enter;wait 9;key space;wait 4;eval return gBattleEngine.mEnemyPtr.mName"
    script = "wait 2;eval return gBattleEngine.mEnemyPtr.mName;" + ";".join([kill] * 7) + ";wait 6"
    r = subprocess.run([BATTLE, "--board", "DESCRIPTIONAMLKU", "--secs", "6", "--script", script, "--png", "/dev/null", "--start", "7:1", DATA],
                       capture_output=True, text=True, timeout=900)
    out = r.stdout + r.stderr
    heads = []
    for n in re.findall(r"mEnemyPtr\.mName => (.*)", out):
        if n not in heads: heads.append(n)
    probs = [l for l in out.splitlines() if re.search(r"MISSING|^FAIL", l)]
    return heads, probs, out

with ThreadPoolExecutor(8) as ex:
    res = list(ex.map(one, [(c, e) for c in chapters for e in enemies if e <= COUNT.get(c, 7)]))
bad = 0
for c, e, st, probs, name in res:
    print("%d:%d %-10s %s" % (c, e, st, name))
    for p in probs[:6]: print("    " + p)
    if len(probs) > 6: print("    ... %d more" % (len(probs) - 6))
    bad += st != "ok"
if BOOK == 1 and 7 in chapters:
    heads, probs, out = hydra()
    ok = len(heads) >= 7 and not probs
    print("7:hydra %-7s %s" % ("ok" if ok else "problems", ", ".join(heads)))
    for p in probs[:6]: print("    " + p[:200])
    bad += not ok
print("sweep (book %d): %d battles, %d with problems" % (BOOK, len(res) + (BOOK == 1 and 7 in chapters), bad))
sys.exit(1 if bad else 0)
