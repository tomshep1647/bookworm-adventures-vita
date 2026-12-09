#!/usr/bin/env python3
"""attack_test.py - M5/M6: spell a word on a fixed board, press Attack, and check the enemy's health drops by the damage the original rules give.

The game computes the damage itself (TileEngine:GetFullWordValue -> LexDefaultAttack -> DamageEffect -> CreatureBaseClass:DecHealth); this test computes the
expected value independently, from the owner's readme: letter values (adjusted length = sum, rounded half up as the scripts' math.round does), the damage
table by adjusted length, and gem bonuses (percent of the base damage, rounded up to a quarter heart as TileEngine:GetFullWordValue does). It also checks the
game's own gDamageByWordLength equals the readme's table, and (M6) that the used cells are refilled.
    tests/attack_test.py [build/battle] [DATA]      exit status = number of failures. PC only (headless build/battle); nothing here ran on the Vita.
"""
import math, os, re, subprocess, sys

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

def run(board, script, extra=()):
    r = subprocess.run([BATTLE, "--board", board, "--secs", "6", "--script", script, "--png", "/dev/null"] + list(extra) + [DATA], capture_output=True, text=True, timeout=300)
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

# 2c. (T1, the owner) the submitted word disappears when Attack is pressed: drawn before, not drawn from the next frame through Lex's attack and after it
cl, _ = clicks("DSBTUBRRAOJUUTIA", "BUD")
out = run("DSBTUBRRAOJUUTIA", "wait 0.3;" + cl + ";wait 1;frame;key enter;wait 0.02;frame;wait 0.5;frame;wait 6;frame")
fr = re.findall(r"^frame: word row tiles drawn (\d+)", out, re.M)
check(len(fr) == 4 and fr[0] == "3", "T1: before Attack the word row draws BUD's 3 tiles (%s)" % fr[:1])
check(len(fr) == 4 and fr[1:] == ["0", "0", "0"], "T1: from the frame after Attack (0.02 s, 0.5 s, after the attack) the word is not drawn (%s)" % fr[1:])
check(re.search(r"^attack over: BUD ", out, re.M) is not None, "T1: the attack still runs and ends with the word gone")

# 2d. (T2) pad focus on Scramble, Attack and Menu, grey buttons skipped (the owner's choice); X activates, Square stays a direct submit
def focus_run(word, keys):
    cl, _ = clicks("DSBTUBRRAOJUUTIA", word)
    return run("DSBTUBRRAOJUUTIA", "wait 0.3;" + cl + ";wait 0.5;" + ";".join(keys))
def foci(out): return re.findall(r"^focus: (\w+) cell (-?\d+)", out, re.M)
# an invalid word: Attack is grey and Scramble is grey in chapter 1, so Down from the bottom row goes to Menu; Left has nowhere to go; Up from Menu: bottom-right tile
out = focus_run("DSB", ["key down", "focus", "key down", "key down", "key down", "focus", "word", "key left", "focus", "key cross", "key circle", "key up", "focus"])
fo = foci(out)
check(fo == [("grid", "4"), ("menu", "12"), ("menu", "12"), ("grid", "15")],
      "T2: invalid word: grid -> Menu (Attack and Scramble grey, skipped) -> Left stays -> Up to the bottom-right tile: %s" % fo)
check(re.search(r"^word: tiles=3 text=DSB valid=0 attack_lit=0", out, re.M) is not None, "T2: DSB is not a word: Attack is grey")
check(re.search(r"^attack: ", out, re.M) is None and "battle menu: open (X on Menu)" in out, "T2: X on Menu opens the battle menu (T9; Circle closes it), nothing is submitted")
# a valid word: Down reaches the lit Attack; Left skips the grey Scramble; Right -> Menu, Left -> Attack; X submits and the focus returns to the grid (Attack went grey)
out = focus_run("BUD", ["key down"] * 5 + ["focus", "key left", "focus", "key right", "focus", "key left", "key cross", "wait 0.1", "focus", "wait 6"])
fo = foci(out)
check([f for f, _ in fo] == ["attack", "attack", "menu", "grid"], "T2: valid word: Attack, Left stays (Scramble grey), Right -> Menu, back, X, focus back on the grid: %s" % fo)
check(re.search(r"^attack over: BUD ", out, re.M) is not None, "T2: X on the lit Attack submits BUD and the attack runs")
# the word stops being valid with the focus on Attack (Circle removes the last tile): the focus returns to the grid
out = focus_run("BUD", ["key down"] * 5 + ["focus", "key circle", "wait 0.05", "focus", "word"])
fo = foci(out)
check([f for f, _ in fo] == ["attack", "grid"] and re.search(r"^word: tiles=2 text=BU valid=0", out, re.M) is not None, "T2: Attack turns grey under the focus: back to the grid: %s" % fo)
# Square submits directly with the focus anywhere (here on a tile)
out = focus_run("BUD", ["key down", "focus", "key square", "wait 6"])
check(re.search(r"^focus: grid", out, re.M) is not None and re.search(r"^attack over: BUD ", out, re.M) is not None, "T2: Square submits with the focus on the grid")

# 2e. (T4) the enemy's turn: BUD (0.5) leaves the 1-heart Spearman alive; it attacks back with its one attack, DamageEffect(0.25) (TrojanSpearman.lua),
#     Lex's hearts are shown (AllowHealthBar, set when the tutorial ends) and drop by a quarter heart; the player's turn returns
H = "eval return gBattleEngine.mPlayerPtr.mHealth"
cl, _ = clicks("DSBTUBRRAOJUUTIA", "BUD")
out = run("DSBTUBRRAOJUUTIA", "wait 0.3;" + cl + ";wait 0.5;" + H + ";eval return gBattleEngine.mPlayerPtr.mDisplayHealthBar;key enter;wait 8;" + H)
ev = re.findall(r"^eval: .* => (.*)$", out, re.M)
check(len(ev) == 3 and ev[0] == "3" and ev[1] == "true", "T4: Lex starts with 3 hearts and his health bar is displayed (%s)" % ev[:2])
check(len(ev) == 3 and ev[2] == "2.75", "T4: the Spearman's attack takes a quarter heart: Lex 3 -> %s" % (ev[2] if len(ev) > 2 else "?"))
st = re.findall(r"^battle state: (\w+ -> \w+)", out, re.M)
check(st == ["IDLE -> PRE_ATTACK", "PRE_ATTACK -> ATTACK", "ATTACK -> SWAP", "SWAP -> IDLE"] * 2, "T4: Lex's turn, then the enemy's (PRE_ATTACK, ATTACK, SWAP), then the player's turn returns (IDLE): %s" % st)
check(re.search(r"MISSING native", out) is None, "T4: no MISSING native reached in a full turn (attack and the enemy's reply)")

# 2f. (T4) Lex dies: at a quarter heart the Spearman's reply kills him: the death sequence (DYING), EndBattle's curtain closes and its callback runs
#     ReturnToChapterSelect (the map screen is not built: the battle stops behind the curtain, docs/battle_plan.md)
out = run("DSBTUBRRAOJUUTIA", "eval gBattleEngine.mPlayerPtr:SetHealth(0.25, 3);wait 0.3;" + cl + ";wait 0.5;key enter;wait 10;" + H)
check(re.search(r"^battle state: ATTACK -> DYING", out, re.M) is not None, "T4: Lex at 0.25 hit for 0.25: the battle goes to DYING")
check(re.search(r"^curtain: closing, then gBattleEngine:CurtainCallbackRTCS", out, re.M) is not None, "T4: EndBattle closes the curtain with CurtainCallbackRTCS")
check(re.search(r"^battle over: ReturnToChapterSelect\(Lex lost\)", out, re.M) is not None, "T4: the callback runs ReturnToChapterSelect for a loss and the battle stops")
check(re.search(r"MISSING native", out) is None, "T4: no MISSING native reached through Lex's death")

# 2f'. (the owner, 2026-11-25; replaces the restart of 2026-11-20) a defeat goes to the map: the curtain opens on the map with chapter 1 still the one to
#      pick, Cross = Continue warps Lex, the engine restarts on chapter 1 (the hall only with more than 3 treasures), stage 1, Lex at full hearts, and it plays
out = run("DSBTUBRRAOJUUTIA", "eval gBattleEngine.mPlayerPtr:SetHealth(0.25, 3);wait 0.3;" + cl + ";wait 0.5;key enter;wait 10;key cross;wait 10;"
          "eval return gBattleEngine.mStageNum;eval return gBattleEngine.mEnemyPtr.mName;" + H + ";autoword;wait 0.6;key enter;wait 10")
ev = re.findall(r"^eval: return .* => (.*)$", out, re.M)
check(re.search(r"^map: up \(gBookManager:ReturnToChapterSelect: 1 chapter\(s\) open\)", out, re.M) is not None, "defeat: the map comes up with chapter 1 open")
check(re.search(r"^map: DoCSToGameTransition: chapter 1, the curtain closes", out, re.M) is not None, "defeat: Continue on the map picks chapter 1 again")
check(ev[-3:] == ["1", "Trojan Spearman", "3"], "defeat: stage 1, the Spearman, Lex at 3 hearts: %s" % ev[-3:])
check(len(re.findall(r"^attack over: ", out, re.M)) == 2, "defeat: the chapter plays again (an attack after the map ends)")
check(re.search(r"MISSING native|^FAIL", out, re.M) is None, "defeat: no MISSING native or script error through the map")

# 2f''. (the owner's long play, 2026-11-26: a defeat by Cerberus stayed in DYING on the Vita) the death watchdog: a gate held shut (mShakeTimer huge) is
#      logged after 20 s in DYING and cleared after 25 s; the defeat then goes to the map as usual
out = run("DSBTUBRRAOJUUTIA", "eval gBattleEngine.mPlayerPtr:SetHealth(0.25, 3);wait 0.3;" + cl + ";wait 0.5;key enter;wait 3;eval gBattleEngine.mShakeTimer = 100000000;wait 40")
check(re.search(r"^death watchdog: 20 s in DYING: .*mShakeTimer 9", out, re.M) is not None, "death watchdog: the stuck gate is logged")
check(re.search(r"^death watchdog: 25 s in DYING: the gates cleared", out, re.M) is not None and
      re.search(r"^map: up \(gBookManager:ReturnToChapterSelect", out, re.M) is not None, "death watchdog: the gates cleared, the map comes up")

# 2h. extra effects (the owner, 2026-12-06; Options "Extra Effects", on by default): Lex losing 2 hearts at once shakes the view; under a heart does not
out = run("DSBTUBRRAOJUUTIA", "eval gBattleEngine.mPlayerPtr:SetHealth(10, 10);wait 0.1;eval gBattleEngine.mPlayerPtr:DecHealth(0.5);wait 0.1;"
          "eval gBattleEngine.mPlayerPtr:DecHealth(2);wait 0.1")
check(re.findall(r"^extra effects: a shake \(Lex lost ([\d.]+) heart", out, re.M) == ["2"], "extra effects: one shake, for the 2-heart hit only")

# 2i. T44, the Arena: a whole run (each boss at a quarter heart, STRANGER spelled: arenastep), the five-boss checkpoints (a click, the hall's Continue),
#      every boss up to Dracula, the win dialog, Continue -> the Game Over scoreboard -> the main menu
steps = ";".join(["arenastep;wait 4"] * 150)
out = subprocess.run([BATTLE, "--arena", "--secs", "6", "--script", "wait 8;" + steps + ";key cross;wait 4;key cross;wait 5", "--png", "/dev/null", DATA],
                     capture_output=True, text=True, timeout=600)
out = out.stdout + out.stderr
names = []
for m in re.findall(r"^arenastep: (.*?): ", out, re.M):
    if m not in names and m.endswith("(Boss)"): names.append(m)
check(len(names) >= 25 and names[-1] == "Dracula (Boss)", "arena: the bosses in order up to Dracula (%d: %s ... %s)" % (len(names), names[:1], names[-1:]))
check(len(re.findall(r"^arena: checkpoint over", out, re.M)) >= 5, "arena: every checkpoint goes back to the fight after the hall")
check(re.search(r"^arena: won \(DoArenaWinDialog, first time yes", out, re.M) is not None, "arena: the win dialog (first time)")
check(re.search(r"^arena scoreboard: open", out, re.M) is not None and re.search(r"^the Arena's scoreboard: quit to the main menu", out, re.M) is not None,
      "arena: Continue -> the scoreboard -> the main menu")
check(re.search(r"MISSING native|^FAIL", out, re.M) is None, "arena: no MISSING native or script error through the whole run")

# 2j. Clips and Giggles (the Arena's first win fills profile MediaPlayer: _DefaultMP): the StatsBook as the media player lists 4 films and 10 songs; on the pad
#     Up/Down only move, Cross plays (a film through the cutscene host, a song by its position), Circle leaves
outc = run("DSBTUBRRAOJUUTIA", "wait 1;eval _DefaultMP();clips;tomekey up;tomekey up;tomekey up;tomekey up;tomekey cross;tomekey down;tomekey down;tomekey down;"
           "tomekey down;tomekey down;tomekey cross;tomekey circle")
check(re.search(r"^clips and giggles: open \(14 lines", outc, re.M) is not None and "tome: layout data/layout_mp.xml" in outc, "clips: the media player opens with 14 lines (layout_mp.xml)")
check("clips and giggles: the film images/cutscenes/intro.swf" in outc and "cutscene: PlayCutScene(images/cutscenes/intro.swf" in outc, "clips: Cross on the first film hands it to the cutscene host")
check(re.findall(r"^clips and giggles: the song at position (\d+)", outc, re.M) == ["0"], "clips: moving does not play; Cross on a song plays it")
check("clips and giggles: closed" in outc and re.search(r"MISSING native|^FAIL", outc, re.M) is None, "clips: Circle closes it; no missing native or script error")

# 2g. (T5) Spearman then Warrior to the end, played naturally (the best 3-letter word each turn, no health set): after the Spearman's death the arena moves on
#     to the Warrior (stage 2), whose death brings stage 3. Found this way: Attack stayed grey for the whole second stage (Purify disables it after a win when
#     no valid word is left; the scripts never re-enable it in a battle: the C++ recomputed it with the word)
T = "autoword;wait 0.6;key enter;wait 12;eval return gBattleEngine.mStageNum;eval return gBattleEngine.mEnemyPtr.mName;eval return gBattleEngine.mPlayerPtr.mHealth"
out = run("DESCRIPTIONAMLKU", ";".join([T] * 9))
ev = re.findall(r"^eval: return gBattleEngine\.(\w+)(?:\.\w+)? => (.*)$", out, re.M)
turns = [ev[i:i + 3] for i in range(0, len(ev) - 2, 3)]
stages = [int(t[0][1]) for t in turns if t[0][1].isdigit()]
names = {int(t[0][1]): t[1][1] for t in turns if t[0][1].isdigit()}
check(stages[:1] == [1] and 2 in stages and 3 in stages and stages == sorted(stages), "T5: stages over 9 turns go 1 -> 2 -> 3 in order: %s" % stages)
check(names.get(1) == "Trojan Spearman" and names.get(2) == "Trojan Warrior", "T5: stage 1 is the Spearman, stage 2 the Warrior: %s" % names)
check(len(re.findall(r"^battle state: DYING -> RESTART_BATTLE", out, re.M)) == 2, "T5: two enemies died (the Spearman, then the Warrior)")
check(all(float(t[2][1]) > 0 for t in turns), "T5: Lex is alive through both fights")
check(len(re.findall(r"^attack over: ", out, re.M)) == 9 and re.search(r"MISSING native", out) is None, "T5: all 9 attacks ran and ended, no MISSING native reached")

# 2h. (T7) chapter 1 end to end: Lex given 500 hearts, the best 3-letter word each turn: every enemy of the chapter in order, the boss (his intro waits for the
#     skipped pre-boss dialog's callback), the chapter's end (the new treasure; Enter = click anywhere), the curtain and ReturnToChapterSelect(won).
# 2i. (T10) then the map: BookManager:ReturnToChapterSelect opens chapter 2, the curtain opens on the map, Enter/Cross = Continue (the turns left over press
#     it), Lex warps, DoCSToGameTransition closes the curtain, the engine restarts with the profile carried over and chapter 2's first enemy appears.
T = "autoword;wait 0.6;key enter;wait 12;eval return gBattleEngine.mEnemyPtr.mName;eval gBattleEngine.mPlayerPtr:SetHealth(500, 500)"
PROF = "build/t8_profile.dat"
for f in (PROF, PROF + ".tmp"):
    if os.path.exists(f): os.remove(f)
out = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mPlayerPtr:SetHealth(500, 500);" + ";".join([T] * 30) +
          ";wait 2;key cross;wait 10;eval return gBattleEngine.mEnemyPtr.mName;eval return profile.Get('CompletedChapters')[1][0];eval profile.Set('T8Check', 42)",
          ["--profile", PROF])
ch1 = out.split("battle: chapter 2")[0]
names = []
for n in re.findall(r"^eval: return gBattleEngine\.mEnemyPtr\.mName => (.*)$", ch1, re.M):
    if not names or names[-1] != n: names.append(n)
check(names == ["Trojan Spearman", "Trojan Warrior", "War Hound", "Trojan Captain", "Alexander", "Polydamas (Boss)"], "T7: chapter 1's enemies in order: %s" % names)
check(re.search(r"^battle state: RESTART_BATTLE -> END_CHAPTER", out, re.M) is not None, "T7: the boss's death ends the chapter (END_CHAPTER)")
check(re.search(r"^battle over: ReturnToChapterSelect\(Lex won\)", out, re.M) is not None, "T7: a click on the chapter's end: the curtain closes and ReturnToChapterSelect(won) runs")
check(re.search(r"^map: up \(gBookManager:ReturnToChapterSelect: 1 chapter\(s\) open\)", out, re.M) is not None, "T10: the map comes up with one chapter open")
check(re.search(r"^map: DoCSToGameTransition: chapter 2, the curtain closes", out, re.M) is not None, "T10: Continue on the map warps Lex and chapter 2 is chosen")
check(re.search(r"^battle: chapter 2$", out, re.M) is not None, "T10: the engine restarts on chapter 2")
ch2 = out.split("battle: chapter 2")[-1] if "battle: chapter 2" in out else ""
m = re.findall(r"^eval: return gBattleEngine\.mEnemyPtr\.mName => (.*)$", ch2, re.M)
check(len(m) > 0 and m[-1] not in names and not m[-1].startswith("("), "T10: chapter 2's first enemy is on screen: %s" % (m[-1] if m else "none"))
check(re.search(r"^eval: return profile\.Get\('CompletedChapters'\)\[1\]\[0\] => 1$", out, re.M) is not None, "T10: the profile carried over: chapter 1 is in CompletedChapters")
check(re.search(r"MISSING native|^FAIL", out, re.M) is None, "T7/T10: no MISSING native and no script error through the chapter, the map and chapter 2's start")

# 2j. (T8) the profile file: written during the run above (after each enemy, at the map, at exit); a new start reads it: the XP is kept, chapter 1 is done,
#     so the battle starts on chapter 2 (the first open one), with full health and no battle in progress. A damaged file is ignored and kept as it is.
saves = re.findall(r"^profile: saved build/t8_profile\.dat \((\d+) bytes\)", out, re.M)
check(len(saves) >= 7 and os.path.exists(PROF) and not os.path.exists(PROF + ".tmp"), "T8: the profile was written after each enemy, at the map and at exit (%d writes), no .tmp left" % len(saves))
out2 = run("DESCRIPTIONAMLKU", "wait 1;eval return profile.Get('T8Check');eval return profile.Get('CompletedChapters')[1][0];eval return gBattleEngine.mEnemyPtr.mName", ["--profile", PROF])
check(re.search(r"^profile: loaded build/t8_profile\.dat", out2, re.M) is not None, "T8: a new start loads the saved profile")
check(re.search(r"^eval: return profile\.Get\('T8Check'\) => 42$", out2, re.M) is not None, "T8: a value set in the first run (written at exit) is read back")
check(re.search(r"^eval: return profile\.Get\('CompletedChapters'\)\[1\]\[0\] => 1$", out2, re.M) is not None, "T8: chapter 1 is still completed")
check(re.search(r"^battle: chapter 2$", out2, re.M) is not None, "T8: the battle starts on chapter 2, the first open chapter")
en2 = re.findall(r"^eval: return gBattleEngine\.mEnemyPtr\.mName => (.*)$", out2, re.M)
check(m and en2 and en2[0] == m[-1], "T8: no battle in progress is restored: chapter 2 starts at its first enemy (%s)" % (en2[0] if en2 else "none"))
check(re.search(r"MISSING native|^FAIL", out2, re.M) is None, "T8: no MISSING native and no script error on the start from a saved profile")
with open(PROF, "wb") as f: f.write(b"not a profile")
out3 = run("DESCRIPTIONAMLKU", "wait 0.5", ["--profile", PROF])
with open(PROF, "rb") as f: kept = f.read()
check("is not a profile we can read" in out3 and kept == b"not a profile" and re.search(r"^battle start: ok", out3, re.M) is not None,
      "T8: a damaged profile file is ignored (a new profile in memory) and not overwritten")

# 2k. (T15) the debug start: --start 1:6 opens chapter 1 at its sixth enemy, the boss, through the scripts' own resume (CurrentStage + InGame)
out15 = run("DESCRIPTIONAMLKU", "wait 6;eval return gBattleEngine.mEnemyPtr.mName;eval return gBattleEngine.mStageNum", ["--start", "1:6"])
check(re.search(r"^eval: return gBattleEngine\.mEnemyPtr\.mName => Polydamas \(Boss\)$", out15, re.M) is not None and
      re.search(r"^eval: return gBattleEngine\.mStageNum => 6$", out15, re.M) is not None and re.search(r"MISSING native|^FAIL", out15, re.M) is None,
      "T15: --start 1:6 starts at the boss (stage 6), no errors")

# 2l. (T12, T13) the boss's panel and his burn: the attacks' lore and the summary are drawn without overrunning their boxes; after his reply Lex carries a
#     status effect whose icon draws its turns left (DrawString with a number, GetColorizedAlpha), with no missing native
out13 = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mEnemyPtr:SetHealth(500, 500);autoword;wait 0.6;key enter;wait 9;eval return gBattleEngine.mPlayerPtr.mStatusEffects[0];wait 1", ["--start", "1:6"])
check(re.search(r"^eval: return gBattleEngine\.mPlayerPtr\.mStatusEffects\[0\] => table", out13, re.M) is not None, "T13: the boss's reply leaves a status effect on Lex")
check(re.search(r"MISSING native|^FAIL", out13, re.M) is None, "T13: the status icon with its turns left draws without a missing native or script error")
check("text overruns its box" not in out13 and "text overruns its box" not in out15, "T12: the boss's attack lore and summary fit their boxes")

# 2m. (T11) XP: chapter 1 gives none, as in the original (the XP bar is switched on by a dialog on the pan to chapter 2's fourth enemy, Book1:OnPanComplete,
#     enemy type 1); the skipped dialog fires its callbacks, so after it AllowXPBar is set and the next kill gives XP. (T12) the summary's height is the
#     wrapped text's full height (SexyApp's formula), not lines * spacing.
outxp = run("DESCRIPTIONAMLKU", "wait 3;eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 3);autoword;wait 0.6;key enter;wait 14;eval return profile.Get('AllowXPBar');"
            "eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 3);autoword;wait 0.6;key enter;wait 14;eval return gBattleEngine.mPlayerPtr.mXP", ["--start", "2:3"])
check(re.search(r"^eval: return profile\.Get\('AllowXPBar'\) => true$", outxp, re.M) is not None, "T11: the pan to chapter 2's fourth enemy switches the XP bar on (its skipped dialog's callback)")
mx = re.search(r"^eval: return gBattleEngine\.mPlayerPtr\.mXP => ([0-9.]+)$", outxp, re.M)
check(mx is not None and float(mx.group(1)) > 0, "T11: the next kill gives Lex XP (%s)" % (mx.group(1) if mx else "none"))
check(re.search(r"MISSING native|^FAIL", outxp, re.M) is None and "text overruns its box" not in outxp, "T11: no missing native, script error or text overrun in chapter 2")
outh = run("DESCRIPTIONAMLKU", "wait 1;eval return gBattleEngine.mEnemyPtr.mLoreFacts.mHeight;eval return FONT_SMALL:GetLineSpacing()", ["--start", "1:6"])
hh = re.search(r"mLoreFacts\.mHeight => (\d+)", outh); ls = re.search(r"GetLineSpacing\(\) => (\d+)", outh)
check(hh and ls and int(hh.group(1)) % int(ls.group(1)) != 0 and int(hh.group(1)) > 6 * int(ls.group(1)), "T12: the summary box is sized by the text's full height (%s px), not lines x spacing" % (hh.group(1) if hh else "?"))

# 2n. (T17) a stun: chapter 3's first enemy stuns Lex. The stun screen stays until dismissed (the owner): nothing happens by itself; a click on it skips Lex's
#     turn and keeps the letters (Scramble, lit from chapter 4, is the other way out); after the enemy's turn Lex can attack again.
st = "eval gBattleEngine.mEnemyPtr:SetHealth(50, 50);autoword;wait 0.6;key enter;wait 9"
outst = run("DESCRIPTIONAMLKU", "wait 2;" + ";".join([st] * 3) + ";wait 10;eval return gBattleEngine.mPlayerPtr:CanAttack();board;click 375 380;wait 0.2;board;wait 9;eval return gBattleEngine.mPlayerPtr:CanAttack()", ["--start", "3:1"])
ca = re.findall(r"^eval: return gBattleEngine\.mPlayerPtr:CanAttack\(\) => (\w+)$", outst, re.M)
bd = re.findall(r"^board: ([A-Z.]{16})$", outst, re.M)
check(ca[:1] == ["false"] and len(re.findall(r"^stunned: the stun screen dismissed", outst, re.M)) == 1, "T17: the stun screen stays up by itself (Lex still cannot attack after 10 s; one dismissal, the click)")
check(re.search(r"^stunned: the stun screen dismissed \(a click on it\)", outst, re.M) is not None, "T17: a click on the stun screen skips Lex's turn")
check(re.search(r"^stunned: the stun screen is up", outst, re.M) is not None, "T17: the stun screen's coming up is logged once (the device loop waits for it)")
check(len(bd) >= 2 and bd[0] == bd[1], "T17: the letters stay (%s)" % bd[:2])
check(ca and ca[-1] == "true", "T17: after the skipped turn and the enemy's turn Lex can attack again")
check(re.search(r"MISSING native|^FAIL", outst, re.M) is None, "T17: no missing native or script error through the stun")
sm = "autoword;wait 0.6;key enter;wait 10"
outsm = run("DESCRIPTIONAMLKU", "wait 10;eval gBattleEngine.mEnemyPtr:SetHealth(50, 50);eval gBattleEngine.mPlayerPtr:SetHealth(20, 20);" + ";".join([sm] * 5), ["--start", "2:6"])
check(re.search(r"^board: GetRandomizedTiles: 16 tiles", outsm, re.M) is not None, "T18: Polyphemus's tile attack gets the board's tiles (GetRandomizedTiles)")
check(re.search(r"MISSING native|^FAIL", outsm, re.M) is None, "T18: no missing native or script error against Polyphemus")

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

# 2o. (T9) the battle menu: a click on Menu opens it and pauses the game; Return To Game (Cross on the pad's start item) and Circle close it; Options (T36) opens
#     the Options dialog over it (Up, Up, Cross on Show Letter Values: gTileEngine:SetShowTilePips(false)), Circle closes each;
#     Quit asks "are you sure?", NO goes back, YES closes the curtain and the host starts over (here: a fresh engine, as the next Adventure does).
outm = run("DESCRIPTIONAMLKU", "wait 2;click 650 582;eval return gBattleEngine.mState;wait 3;eval return gBattleEngine.mState;key cross;wait 0.2;"
           "click 650 582;key up;key up;key cross;key up;key up;key cross;eval return gTileEngine.mShowTilePips;key circle;key circle;"
           "click 650 582;key up;key cross;key cross;key circle;click 650 582;key up;key cross;key up;wait 0.2;key cross;wait 3;eval return gBattleEngine.mEnemyPtr.mName")
ml = re.findall(r"^battle menu: (.*)$", outm, re.M)
check(ml[:2] == ["open (a click on Menu); the game is paused", "closed, back to the game"], "T9: Menu opens the menu; Cross on Return To Game closes it (%s)" % ml[:2])
check(ml[2:4] == ["open (a click on Menu); the game is paused", "closed, back to the game"], "T9: Circle closes the menu after Options (%s)" % ml[2:4])
om = re.findall(r"^options: (.*)$", outm, re.M)
check(om[:3] == ["open (from the battle menu)", "letter values hidden", "closed (back to the battle menu)"] and "gTileEngine.mShowTilePips => false" in outm,
      "T36: Options from the battle menu; Show Letter Values off reaches gTileEngine (%s)" % om[:3])
check(ml[4:8] == ["open (a click on Menu); the game is paused", "Quit To Main Menu: are you sure?", "not quitting", "closed, back to the game"], "T9: Quit asks first; NO goes back to the menu (%s)" % ml[4:8])
check(any(l.startswith("quit to the main menu") for l in ml) and re.search(r"^quit: back to the main menu", outm, re.M) and re.search(r"mEnemyPtr\.mName => Trojan Spearman", outm), "T9: YES quits; a fresh engine starts the chapter")
check(re.search(r"MISSING native|^FAIL", outm, re.M) is None, "T9: no missing native or script error through the menu")

# 2o1. (T45) the Tome of Knowledge: the scripts' StatsBook in its bestiary mode fills the list (every creature, ???? until seen), the first row is the
#      Spearman with his page (DrawBestiary), the pad moves the selection, Circle closes it
outt = run("DSBTUBRRAOJUUTIA", "wait 1;tome;tomekey up;tomepng build/tome_test.png;tomekey down;tomekey circle")
mt = re.search(r"^tome: open \((\d+) lines, row (\d+) selected\)", outt, re.M)
check(mt is not None and int(mt.group(1)) > 100, "T45: the Tome opens with the bestiary's lines (%s)" % (mt.group(1) if mt else None))
check("tome: layout data/layout_bestiary.xml" in outt and "tome: closed" in outt and "tomekey: circle (open 0)" in outt, "T45: the bestiary layout; Circle closes it")
check(re.search(r"MISSING native|^FAIL", outt, re.M) is None and os.path.exists("build/tome_test.png"), "T45: no missing native or script error; a frame drawn")

# 2o3. (T42, the owner 2026-11-25: quitting mid-chapter resumes at the same enemy) the Spearman beaten, the Warrior up, Quit To Main Menu: the next Adventure
#      (a fresh engine) is on the Warrior, and so is a new start from the saved file; Lex keeps his health. A quit from the map does not resume (2o2).
PROF42 = "build/t42_profile.dat"
for f in (PROF42, PROF42 + ".tmp"):
    if os.path.exists(f): os.remove(f)
T = "autoword;wait 0.6;key enter;wait 12;eval return gBattleEngine.mEnemyPtr.mName"
outr = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mPlayerPtr:SetHealth(2.5, 3);eval gBattleEngine.mEnemyPtr:SetHealth(0.25);" + T + ";" + T + ";eval return gBattleEngine.mStageNum;"
           "click 650 582;key up;key cross;key up;wait 0.2;key cross;wait 3;eval return gBattleEngine.mStageNum;eval return gBattleEngine.mEnemyPtr.mName;" + H,
           ["--profile", PROF42])
evr = re.findall(r"^eval: return (gBattleEngine\.\S+) => (.*)$", outr, re.M)
after = outr.split("quit: back to the main menu")[-1] if "quit: back to the main menu" in outr else ""
ea = re.findall(r"^eval: return gBattleEngine\.\S+ => (.*)$", after, re.M)
check(("gBattleEngine.mStageNum", "2") in evr, "T42: the Spearman beaten, stage 2 before the quit (%s)" % evr[:4])
check(re.search(r"^profile: resuming chapter 1 at enemy 2", after, re.M) is not None and ea[:2] == ["2", "Trojan Warrior"],
      "T42: after Quit To Main Menu the next Adventure resumes on the Warrior (%s)" % ea)
check(len(ea) == 3 and ea[2] != "3", "T42: Lex's health is kept, not refilled (%s)" % ea[2:])
outr2 = run("DESCRIPTIONAMLKU", "wait 1;eval return gBattleEngine.mStageNum;eval return gBattleEngine.mEnemyPtr.mName", ["--profile", PROF42])
check(re.search(r"mStageNum => 2$", outr2, re.M) is not None and "mName => Trojan Warrior" in outr2, "T42: a new start from the saved file is on the Warrior too")
outr3 = run("DESCRIPTIONAMLKU", "wait 1;eval profile.Set('CurrentChapter', 6)", ["--profile", PROF42])      # a stale save (found on the Vita: a debug run's chapter 6)
outr4 = run("DESCRIPTIONAMLKU", "wait 1;eval return gBattleEngine.mStageNum;eval return gBattleEngine.mEnemyPtr.mName", ["--profile", PROF42])
check("saved battle in progress is dropped" in outr4 and re.search(r"mStageNum => 1$", outr4, re.M) and "mName => Trojan Spearman" in outr4,
      "T42: a saved battle in a chapter that is not open is dropped: chapter 1 from its first enemy")
check(re.search(r"MISSING native|^FAIL", outr + outr2 + outr3 + outr4, re.M) is None, "T42: no missing native or script error through the resume")

# 2o2. (T40) the map: Triangle opens Options over it (T36), Circle closes that; Circle (the map's Back, the owner: to the main menu) quits to the main menu
outb = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);autoword;wait 0.6;key enter;wait 12;key cross;wait 6;key triangle;wait 0.2;key circle;wait 0.2;key circle;wait 3",
           ["--start", "1:6"])
check(re.search(r"^map: up ", outb, re.M) is not None and "options: open (from the map)" in outb and "options: closed (back to the map)" in outb,
      "T40: Options over the map (Triangle), Circle closes it")
check(re.search(r"^map: Back \(Circle\): quit to the main menu", outb, re.M) is not None and re.search(r"^quit: back to the main menu", outb, re.M) is not None,
      "T40: the map's Back goes to the main menu")

# 2p. (T22) a level-up: the scripts' LevelupEffect runs under the board's level-up mode (gBoard:DoLevelUp, then the engine calls UpdateLevelupOverlay and
#     DrawLevelupOverlay as the C++ did); Cross dismisses it once it can go; Lex's level rises and the next attack works.
lu = "wait 3;eval profile.Set(\"AllowXPBar\", true);eval gBattleEngine.mPlayerPtr:AddXP(24);eval return gBattleEngine.mPlayerPtr.mLevel;eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);autoword;wait 0.6;key enter;wait 10;key cross;wait 6;eval return gBattleEngine.mPlayerPtr.mLevel;autoword;wait 0.6;key enter;wait 8"
outl = run("DESCRIPTIONAMLKU", lu, ["--start", "6:1"])
lv = re.findall(r"mPlayerPtr\.mLevel => (\d+)", outl)
check("board: level-up mode on" in outl and "board: level-up mode off" in outl, "T22: the level-up comes on after the kill and Cross dismisses it")
check(len(lv) == 2 and int(lv[1]) == int(lv[0]) + 1, "T22: Lex's level rises by one (%s)" % lv)
check(len(re.findall(r"^attack over: ", outl, re.M)) == 2, "T22: the next attack after the level-up works")
check(re.search(r"MISSING native|^FAIL", outl, re.M) is None, "T22: no missing native or script error through the level-up")

# 2q. (T23) an overkill (chapter 6, gems on): the 11-letter word on a quarter-heart enemy zooms the view (gBoard:DoZoom), the scripts get ZoomInComplete and
#     ZoomEffectComplete, and the overkill gem goes onto a board tile.
cl11 = ";".join("click %d %d" % (301 + (i % 4) * 50 + 25, 309 + (i // 4) * 50 + 25) for i in range(11))
probe = ";".join(["wait 0.5;eval return gBoard:DoingZoomEffect();eval return gBattleEngine.mOverkillDY"] * 10)
outo = run("DESCRIPTIONAMLKU", "wait 3;eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);" + cl11 + ";wait 0.5;key enter;" + probe + ";wait 6;eval return gBoard:DoingZoomEffect()", ["--start", "6:1"])
zz = re.findall(r"DoingZoomEffect\(\) => (\w+)", outo)
check("board: zoom toward 800,0 (an overkill)" in outo and "board: zoom done" in outo and "true" in zz and zz[-1] == "false", "T23: the overkill zooms in and back (%s)" % zz)
check(re.search(r"mOverkillDY => 1", outo) is not None, "T23: ZoomInComplete starts the overkill banner's float (mOverkillDY = 1)")
check(re.search(r"MISSING native|^FAIL", outo, re.M) is None, "T23: no missing native or script error through the overkill")

# 2r. (T24) two-letter names the scripts spell two ways read case-insensitively on a miss: CreatureBaseClass copies a replaced status icon's row as `sa.my`
#     (written mY); without it the icon had no y and every draw failed (Book 3's first enemy on the Vita).
outy = run("DESCRIPTIONAMLKU", "wait 1;eval return gBattleEngine.mPlayerPtr.mY;eval return gBattleEngine.mPlayerPtr.my")
yy = re.findall(r"mPlayerPtr\.m[Yy] => (\S+)", outy)
check(len(yy) == 2 and yy[0] == yy[1] and yy[0] != "nil", "T24: `my` reads mY (%s)" % yy)

# 2s. (T25) Book 1's end: Medusa (10:6, chapters 1-9 done) dies, the Cassandra cutscene runs through (its listener is Book1.CutScenePAMListener, named
#     "CutscenePAMListener": callbacks resolve ignoring case; its dialogs call "gBookManager.mSelectedBook:Cue..."), the map comes up, the book is complete
#     (DoEndOfBookSequence: the stats scene), Cross continues to Book 2's map, Cross again starts Book 2's first fight.
cl11b = ";".join("click %d %d" % (301 + (i % 4) * 50 + 25, 309 + (i // 4) * 50 + 25) for i in range(11))
outb = run("DESCRIPTIONAMLKU", "wait 3;eval gBattleEngine.mPlayerPtr:SetHealth(40, 40);eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 0.25);" + cl11b + ";wait 0.5;key enter" + ";wait 5;key cross" * 9 + ";wait 12;eval return gBattleEngine.mEnemyPtr.mName", ["--start", "10:6", "--prior-done"])
for want, what in (("CueCassCutscenePart3", "the cutscene reaches its third part"), ("map: book 1 is complete (CurrentBook 2): gBookManager:DoEndOfBookSequence", "the book-complete scene"),
                   ("map: book 2's map", "Book 2's map after the scene"), ("mEnemyPtr.mName => Cutthroat", "Book 2's first enemy"),
                   ("cutscene: PlayCutScene(images/cutscenes/Book2Intro.swf, then gBookManager:NextBookCutsceneDone)", "T47: Book 2's intro film is asked for (make cutscenes)"),
                   ("cutscene: over, then gBookManager:NextBookCutsceneDone", "T47: after it the scripts go on to Book 2")):
    if want.startswith("cutscene:") and not os.path.exists("build/overlay/images/cutscenes/Book2Intro.swf"): continue   # T47: only after make cutscenes
    check(want in outb, "T25: %s (%s)" % (what, want))
check(re.search(r"MISSING native|^FAIL|not a function", outb, re.M) is None, "T25: no missing native, script error or unresolved callback through Book 1's end")

# 2t. (T26) the conversation panel (--dialogs): chapter 2's treasure tutorial opens a 3-page panel; it stays up (Active) and the board ignores clicks; three
#     Crosses read it through, it closes and its callback (Tutorial.Chap2IntroComplete) fires. The text types out (the owner, 2026-11-25): on a page still typing
#     the first Cross shows it all, the second goes on, so six Crosses.
P2 = "key cross;wait 0.3;key cross;wait 0.5"
outc = run("DESCRIPTIONAMLKU", "wait 4;eval return convpanel.Active();click 326 334;word;" + P2 + ";eval return convpanel.Active();" + P2 + ";" + P2 + ";wait 1;eval return convpanel.Active()", ["--start", "2:1", "--dialogs"])
act = re.findall(r"convpanel\.Active\(\) => (\w+)", outc)
check(re.search(r"^dialog: 1 panel\(s\), 3 page\(s\)", outc, re.M) is not None and act[:2] == ["true", "true"], "T26: the panel opens and stays up (%s)" % act)
check(re.search(r"^word: tiles=0 ", outc, re.M) is not None, "T26: a click on the board while the panel is up selects nothing")
check(act[-1:] == ["false"] and "dialog: callback Tutorial.Chap2IntroComplete" in outc, "T26: two Crosses a page (show all, then on) read it through; it closes and its callback fires")
check(re.search(r"MISSING native|^FAIL", outc, re.M) is None, "T26: no missing native or script error through the panel")

# 2u. (T28) the Sphinx (Book 2 ch. 4): the riddle's answer is always on the board (the C++ used gBattleEngine:GetCreaturePuzzleWord; the Sphinx's own placement
#     can lose a letter); spelling each answer in turn wins the fight.
rr = "spellanswer;wait 0.6;key enter;wait 10;key space;wait 2"
outs = run("DESCRIPTIONAMLKU", "wait 4;" + ";".join([rr] * 12) + ";wait 4", ["--start", "4:1", "--book", "2"])
sp = re.findall(r"^spell: ([A-Z]*) \((\d+) tiles\)", outs, re.M)
ans = [w for w, n in sp if w]
check(ans and all(int(n) > 0 for w, n in sp if w), "T28: every riddle answer could be spelled from the board (%s)" % sorted(set(ans)))
check("riddle: the answer is now SKY" in outs and len(set(ans)) >= 5, "T28: the answers follow the riddles (SKY first; %d different)" % len(set(ans)))
check(re.search(r"ReturnToChapterSelect\(Lex won\)", outs) is not None, "T28: answering the riddles wins the fight")
check(re.search(r"MISSING native|^FAIL", outs, re.M) is None, "T28: no missing native or script error through the riddles")

# 2v. (T43 step 1) mini-games from the map: chapter 3's end enables Letter Rip (Book 1's mini-game 1, numbered 100); on the map the pad's Right selects it
#     (Book:ClickedChapter, as a click), Cross warps Lex, DoCSToGameTransition keeps the mini-game flag, the engine restarts on it. Then gCApp:StartMiniGame
#     (step 2, not built yet). Also gCApp:DoYesNoDialog: Continue on chapter 4 while the mini-game waits asks "skip Moxie's mini-game?".
PROF43 = "build/t43_profile.dat"
for f in (PROF43, PROF43 + ".tmp"):
    if os.path.exists(f): os.remove(f)
w43 = "eval gBattleEngine.mEnemyPtr:SetHealth(0.25, 1);autoword;wait 0.6;key enter;wait 12"
out43 = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mPlayerPtr:SetHealth(500, 500);" + ";".join([w43] * 3) +
            ";wait 2;key enter;wait 6;key right;wait 3;eval return gBookManager:GetSelectedChapter().mMiniGameClass;key cross;wait 8",
            ["--start", "3:6", "--prior-done", "--profile", PROF43])
check(re.search(r"^eval: return gBookManager:GetSelectedChapter\(\)\.mMiniGameClass => LetterRip$", out43, re.M) is not None, "T43: Right on the map selects Letter Rip")
check(re.search(r"^map: DoCSToGameTransition: mini-game 100 \(LetterRip\)", out43, re.M) is not None and re.search(r"^battle: mini-game 100$", out43, re.M) is not None,
      "T43: Cross starts the mini-game behind the curtain (the restart keeps the flag)")
check(len(re.findall(r"MISSING native|^FAIL", out43.split("battle: mini-game 100")[0], re.M)) == 0, "T43: no missing native or script error up to the mini-game's start")
# 2v'. (T43 step 2) Letter Rip played through: StartMiniGame lays out the word's tiles, the welcome dialog (OK), the tutorial's three hints (a click closes each),
#      P A T clicked into the word row and submitted (1 word spelled), the 60 s run out, the end scene ("Well done"), a click: gMiniGame:Cleanup -> the map with
#      Moxie's line, Cross -> chapter 4's first enemy. The prize (health potions) reaches the profile's Items.
PROF43c = "build/t43c_profile.dat"
for f in (PROF43c, PROF43c + ".tmp"):
    if os.path.exists(f): os.remove(f)
out43c = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mPlayerPtr:SetHealth(500, 500);" + ";".join([w43] * 3) +
             ";wait 2;key enter;wait 6;key right;wait 3;key cross;wait 10;key cross;wait 1;click 400 250;wait 0.5;click 400 250;wait 0.5;click 400 250;wait 4;"
             "click 225 500;wait 0.5;click 275 500;wait 0.5;click 325 500;wait 1;eval return gMiniGame:GetWordFromTiles();click 390 575;wait 2;"
             "eval return gMiniGame.mNumWordsSpelled;wait 64;eval return gMiniGame.mEndGameState;click 400 300;wait 8;eval return table.getn(profile.Get('Items'));"
             "key cross;wait 10;eval return gBattleEngine.mEnemyPtr.mName",
             ["--start", "3:6", "--prior-done", "--profile", PROF43c])
check(re.search(r'^mini-game: StartMiniGame\(LetterRip\): \d+ x 1 tiles', out43c, re.M) is not None, "T43: StartMiniGame lays out Letter Rip's word")
check(len(re.findall(r"^arrow hint \d+ closed \(a click\), then gMiniGame:ArrowHintClosed", out43c, re.M)) == 3, "T43: the tutorial's three hints, each closed by a click")
check("GetWordFromTiles() => PAT" in out43c and "mNumWordsSpelled => 1" in out43c, "T43: P A T clicked into the word row and submitted: one word spelled")
check("mEndGameState => 2" in out43c, "T43: the time runs out: the end scene")
check(re.search(r"^mini-game: LetterRip over, back to the map", out43c, re.M) is not None and re.search(r"^map: the curtain's callback MiniGame.DoConvPanel", out43c, re.M) is not None,
      "T43: a click ends it: Cleanup, the map, Moxie's line")
m43 = re.search(r"getn\(profile\.Get\('Items'\)\) => (\d+)", out43c)
check(m43 is not None and int(m43.group(1)) > 0, "T43: the prize reached the profile's Items (%s)" % (m43.group(1) if m43 else "none"))
check(re.search(r"^map: DoCSToGameTransition: chapter 4", out43c, re.M) is not None and re.search(r"mEnemyPtr\.mName => \w", out43c.split("chapter 4")[-1]) is not None,
      "T43: Cross on the map: chapter 4 starts")
check(re.search(r"MISSING native|^FAIL", out43c, re.M) is None, "T43: no missing native or script error through Letter Rip")
# T46. The Hall of Fame: SECTION spelled and attacked (the scripts record it in TopWordsEverSpelled and WordLengthsEverSpelled), then the Hall of Fame: Lex's
#      word heads the Top 10 Words over the exe's defaults (ROBOTS 6 the longest); the power rating by the exe's formula (avg length * 100 + XPLevel
#      - 10 * TotalDeaths: 700 + 3 - 10 = 693, grade cel 10 = A++) heads the ratings over the top default's 600 and is written to HOFPower; the pages by the pad.
cl46, _ = clicks("DESCRIPTIONAMLKU", "SECTION")
out46 = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mEnemyPtr:SetHealth(40, 40);" + cl46 + ";key enter;wait 6;eval profile.Set('XPLevel', 3);eval profile.Set('TotalDeaths', 1);"
            "hof;hofkey right;hofkey r;eval return profile.Get('HOFPower');hofkey circle")
check(re.search(r"^hof: 10 top words \(first \w+ SECTION\), 10 power ratings \(first \w+ 693\), 3 mini-games", out46, re.M) is not None, "T46: Lex's SECTION heads the Top 10 Words, his 693 the power ratings")
check(re.search(r"^hof: \w+'s power rating 693 \(grade cel 10\)", out46, re.M) is not None and "Get('HOFPower') => 693" in out46, "T46: the power rating by the exe's formula (A++), written to HOFPower")
check(re.search(r"^hof: the Arena page", out46, re.M) is not None and re.search(r"^hof: the Mini-Games page", out46, re.M) is not None and re.search(r"^hof: Main Menu", out46, re.M) is not None,
      "T46: Right and R turn the pages, Circle is Main Menu")
check(re.search(r"MISSING native|^FAIL", out46, re.M) is None, "T46: no missing native or script error")
# T36. The credits (gCApp:DoEndGame after Book 3): 14 pages from data/credits.xml, the Credits Theme (position 78 = subsong 8), page 2 after the first
#      page's fight; Cross skips to the main menu.
out36 = run("DESCRIPTIONAMLKU", "eval gCApp:DoEndGame();wait 12;key cross;wait 2")
check("credits: 14 pages from data/credits.xml" in out36 and "credits: start (music music/subsong_08.ogg)" in out36, "T36: DoEndGame runs the credits: 14 pages, the Credits Theme")
check('credits: page 2 "PROGRAMMER/ROBOT"' in out36, "T36: the first page's names fade in, the creatures fight, page 2 follows")
check(re.search(r"^credits: skipped \(a click\); back to the main menu", out36, re.M) is not None and re.search(r"^the credits: quit to the main menu", out36, re.M) is not None, "T36: Cross skips to the main menu")
check(re.search(r"MISSING native|^FAIL|Unable to load", out36, re.M) is None, "T36: no missing native, script error or missing pam")
# Potions (the owner, 2026-11-26: "no potion functionality"): a click on a potion's pedestal drinks it (gBattleEngine:UseItem, as the C++ Board called it);
# the pad: Left from the grid's left column onto the potion, Cross drinks. Each heals Lex from 1 heart back to 3.
outpot = run("DESCRIPTIONAMLKU", "wait 3;eval gBattleEngine.mPlayerPtr:AddItem(HealthItem:new(), true);eval gBattleEngine.mPlayerPtr:SetHealth(1, 3);click 78 329;wait 2;"
             "eval return gBattleEngine.mPlayerPtr.mHealth;eval gBattleEngine.mPlayerPtr:AddItem(HealthItem:new(), true);eval gBattleEngine.mPlayerPtr:SetHealth(1, 3);"
             "key right;key left;key cross;wait 2;eval return gBattleEngine.mPlayerPtr.mHealth;eval return gBattleEngine.mPlayerPtr.mItemSlots[0].mNumActive",
             ["--start", "5:1", "--prior-done", "--cursor"])
hp = re.findall(r"mPlayerPtr\.mHealth => (\S+)", outpot)
check(re.search(r"^potion: slot 1 \(a click\)", outpot, re.M) is not None and hp[:1] == ["3"], "potions: a click on the health potion drinks it (1 -> %s hearts)" % (hp[:1] or "?"))
check(re.search(r"^potion: slot 1 \(Cross\)", outpot, re.M) is not None and hp[1:2] == ["3"] and "mNumActive => 0" in outpot, "potions: Left onto it, Cross drinks it (%s)" % hp)
check(re.search(r"MISSING native|^FAIL", outpot, re.M) is None, "potions: no missing native or script error")
# Smashed tiles (the owner, 2026-11-26: the countdown never went down, Scramble cleared it): gTileEngine:StartRound at each word (the exe's C++ did), so a
# DestroyedTile's 3 rounds go 3 -> 2 -> 1 -> gone; Scramble keeps the smashed tile and counts as a round.
T = "".join(";autoword;key enter;wait 9;eval return gTileTable[gBoard:GridGetTile(0, 3)].mAttributes[0].mExpiresIn" for _ in range(3))
outsm = run("DESCRIPTIONAMLKU", "wait 3;eval gBattleEngine.mEnemyPtr:SetHealth(400, 400);eval gBattleEngine.mPlayerPtr:SetHealth(400, 400);"
            "eval gTileTable[gBoard:GridGetTile(0, 3)]:AddAttribute(DestroyedTile, 3);eval return gTileTable[gBoard:GridGetTile(0, 3)].mAttributes[0].mExpiresIn" + T)
ex = re.findall(r"mExpiresIn => (\S+)", outsm)
check(ex[:3] == ["3", "2", "1"] and ex[3:] == ["(error:"], "smash: the countdown goes down each word and the smash goes at 0 (%s)" % ex)
outsc = run("DESCRIPTIONAMLKU", "wait 4;eval gBattleEngine.mEnemyPtr:SetHealth(400, 400);eval gBattleEngine.mPlayerPtr:SetHealth(400, 400);"
            "eval gTileTable[gBoard:GridGetTile(1, 3)]:AddAttribute(DestroyedTile, 3);key l;wait 10;eval return gTileTable[gBoard:GridGetTile(1, 3)].mAttributes[0].mExpiresIn",
            ["--start", "4:1", "--prior-done"])
check("scramble: 1 marked tile(s) kept" in outsc and "mExpiresIn => 2" in outsc, "smash: Scramble keeps the smashed tile and counts a round")
# 2v6. The pad in a mini-game (ours; the owner asked for the D-pad): Letter Rip on PATIENTS from a debug start. Cross takes the welcome and the three hints,
#      Right twice = the cursor on A, Cross picks A (the cursor moves off the greyed tile), Right + Cross = T, Cross = I: ATI; Circle takes back I; Triangle
#      (the original's right click) clears the word; Down from the pool reaches Menu (Submit is grey); Up comes back to a tile.
PROF43g = "build/t43g_profile.dat"
for f in (PROF43g, PROF43g + ".tmp"):
    if os.path.exists(f): os.remove(f)
out43g = run("DESCRIPTIONAMLKU", "wait 3;key cross;wait 1;key cross;wait 0.5;key cross;wait 0.5;key cross;wait 4;key right;key right;key cross;wait 0.5;key right;key cross;wait 0.5;"
             "key cross;wait 0.5;eval return gMiniGame:GetWordFromTiles();key circle;wait 0.5;eval return gMiniGame:GetWordFromTiles();key triangle;wait 0.5;"
             "eval return gMiniGame:GetWordFromTiles();key down;eval return 1;key up", ["--start", "100:1", "--book", "1", "--profile", PROF43g, "--cursor"])
check(len(re.findall(r"^arrow hint \d+ closed \(a click\)", out43g, re.M)) == 3 and "dialog: OK pressed" in out43g, "pad: Cross takes the welcome dialog and the three hints")
check("GetWordFromTiles() => ATI" in out43g, "pad: Right/Cross spell ATI on Letter Rip's pool")
check("GetWordFromTiles() => AT\n" in out43g, "pad: Circle takes back the last letter")
check(re.search(r"^mini-game: Triangle clears the word", out43g, re.M) is not None and "GetWordFromTiles() => \n" in out43g, "pad: Triangle clears the word")
check(re.search(r"MISSING native|^FAIL", out43g, re.M) is None, "pad: no missing native or script error")
# 2v''. (T43 step 4) Word Master (Book 2's mini-game, a debug start): the 26 letters in 13 x 2, the word's first letter given; the tutorial hints take a click
#       each (the clicks on 400,250); PLANT (P L gold), then PLUME (the fixed test seed's word): won, the end scene, a click, the map.
PROF43d = "build/t43d_profile.dat"
for f in (PROF43d, PROF43d + ".tmp"):
    if os.path.exists(f): os.remove(f)
out43d = run("DESCRIPTIONAMLKU", "eval return gMiniGame.mWord;" + 'wait 3;key cross;wait 1;click 400 250;wait 0.5;click 400 250;wait 0.5;wait 3;click 650 462;wait 0.6;click 100 462;wait 0.6;click 100 512;wait 0.6;click 400 512;wait 0.6;wait 1;click 400 250;wait 0.5;click 390 575;wait 4;click 400 250;wait 0.5;click 400 250;wait 0.5;click 450 512;wait 0.6;click 700 462;wait 0.6;click 300 462;wait 0.6;wait 1;click 400 250;wait 0.5;click 390 575;wait 8;eval return gMiniGame.mEndGameState;wait 6;click 400 300;wait 8', ["--start", "100:1", "--book", "2", "--profile", PROF43d])
check(re.search(r'^mini-game: StartMiniGame\(WordMaster\): 13 x 2 tiles', out43d, re.M) is not None and "mWord => PLUME" in out43d, "T43: Word Master's 26 letters; the word (fixed seed) is PLUME")
check(len(re.findall(r"^mini-game: Submit", out43d, re.M)) == 2 and "mEndGameState => 2" in out43d, "T43: two guesses (PLANT, PLUME): the end scene")
check(re.search(r"^mini-game: WordMaster over, back to the map", out43d, re.M) is not None, "T43: a click: back to Book 2's map")
check(re.search(r"MISSING native|^FAIL", out43d, re.M) is None, "T43: no missing native or script error through Word Master")
# 2v4. (T43 step 5) Link 'n Spell (Book 1's third mini-game, numbered 300; a debug start): 5 x 5 tiles; the hints (clicks on 400,520); B A D picked
#       anywhere on the grid (no adjacency) and submitted: one word, B turned silver (mLevel 1); the 90 s run out: the end scene; a click: the map.
PROF43e = "build/t43e_profile.dat"
for f in (PROF43e, PROF43e + ".tmp"):
    if os.path.exists(f): os.remove(f)
out43e = run("DESCRIPTIONAMLKU", 'wait 3;key cross;wait 1;click 400 520;wait 0.5;click 400 520;wait 0.5;click 400 520;wait 0.5;click 400 520;wait 4;click 453 178;wait 0.6;click 393 238;wait 0.6;click 333 238;wait 1;eval return gMiniGame:GetWordFromTiles();click 390 575;wait 2;click 400 520;wait 0.5;eval return gMiniGame.mNumWordsSpelled;eval return gMiniGame.mTiles[1][3].mLevel;wait 95;eval return gMiniGame.mEndGameState;wait 5;click 400 300;wait 8', ["--start", "300:1", "--book", "1", "--profile", PROF43e])
check(re.search(r"^mini-game: StartMiniGame\(LinkNSpell\): 5 x 5 tiles", out43e, re.M) is not None, "T43: Link 'n Spell's 5 x 5 grid")
check("GetWordFromTiles() => BAD" in out43e and "mNumWordsSpelled => 1" in out43e and "mTiles[1][3].mLevel => 1" in out43e, "T43: BAD submitted, its tiles turn silver")
check("mEndGameState => 2" in out43e and re.search(r"^mini-game: LinkNSpell over, back to the map", out43e, re.M) is not None, "T43: the time runs out, a click: the map")
check(re.search(r"MISSING native|^FAIL", out43e, re.M) is None, "T43: no missing native or script error through Link 'n Spell")
# 2v5. (T43 step 6) the hut (the main menu's mini-games): its three games from main.MINIGAME_REG_TABLE; Letter Rip picked: a fresh engine runs it in unlocked
#       mode (main.StartMinigameFromMainMenu: the "helpful tooltips?" question, Circle = NO, score and multipliers instead of prizes); the time runs out, a click:
#       UnlockedMiniGameComplete -> the curtain -> gMiniGame:Cleanup -> DoHighScoreScreenFromMG (not built) -> the hut again.
PROF43f = "build/t43f_profile.dat"
for f in (PROF43f, PROF43f + ".tmp"):
    if os.path.exists(f): os.remove(f)
out43f = run("DESCRIPTIONAMLKU", "hut;hutclick 390 355;wait 3;key circle;wait 66;eval return gMiniGame.mEndGameState;wait 6;click 400 300;wait 6;"
             "eval return table.getn(profile.Get('BestLetterRipScore'));hofkey cross;wait 3;eval return gMiniGame.mClassName", ["--profile", PROF43f])
check(re.search(r"^hut: open \(3 mini-games\)", out43f, re.M) is not None, "T43: the hut lists the three mini-games")
check(re.search(r"^battle: unlocked mini-game LetterRip", out43f, re.M) is not None and 'DoYesNoDialog "WELCOME!"' in out43f, "T43: Letter Rip from the hut runs in unlocked mode")
check("mEndGameState => 2" in out43f and re.search(r"^hof: back from the mini-game: open", out43f, re.M) is not None and
      re.search(r"^hof: after LetterRip: the Mini-Games page", out43f, re.M) is not None, "T46: its end shows the Hall of Fame's Mini-Games page")
check("getn(profile.Get('BestLetterRipScore')) => 1" in out43f, "T46: the game's score is in the profile (BestLetterRipScore)")
check(re.search(r"^hof: Play Again: the mini-game started", out43f, re.M) is not None and "mClassName => LetterRip" in out43f, "T46: Play Again (Cross) starts Letter Rip again")
check(re.search(r"MISSING native|^FAIL", out43f, re.M) is None, "T43: no missing native or script error through the hut and unlocked Letter Rip")
out43b = run("DESCRIPTIONAMLKU", "eval gBattleEngine.mPlayerPtr:SetHealth(500, 500);" + ";".join([w43] * 3) + ";wait 2;key enter;wait 6;key cross;wait 2;key circle;wait 6",
             ["--start", "3:6", "--prior-done", "--profile", PROF43 + "b"])
check(re.search(r'^dialog: DoYesNoDialog "Mini-game" \(callback gBookManager:MiniGamePromptCallback\)$', out43b, re.M) is not None and
      re.search(r"^dialog: NO pressed$", out43b, re.M) is not None, "T43: Continue past a waiting mini-game asks to skip it; Circle answers NO")
check(re.search(r"MISSING native|^FAIL", out43b.split("dialog: NO pressed")[0], re.M) is None, "T43: no missing native or script error up to the answer")

print("attack_test: %d failed" % fails)
sys.exit(fails)
