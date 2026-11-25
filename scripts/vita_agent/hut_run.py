#!/usr/bin/env python3
"""T43: the hut on the Vita (vita_agent_test.sh --hut, a fresh profile): Select (debug mode), Square (UnlockedMiniGames set, the hut opens), Select (debug off),
screenshot; a tap on Letter Rip: a fresh engine runs it in unlocked mode; Circle on "helpful tooltips?"; a word; the clock runs out; a tap; the hut again."""
import re, sys, time
sys.argv = [sys.argv[0]] + ["--minigame"] + sys.argv[1:]
import battle_run as br

def main():
    def shot(name): br.agent("screen", "capture", "--output", "%s/%s.jpg" % (br.OUT, name), check=False)
    mark = len(br.log_text())
    # T46: the Hall of Fame from the menu's podium: a tap, the three pages (R), Circle back
    br.tap(676, 430)
    m, txt = br.wait_for(r"hof: open \(the Adventure page\).*", mark, 20)
    br.say("hof: %s" % (m.group(0).split("] ", 1)[-1] if m else "no 'hof: open' line"))
    time.sleep(1.5); shot("hof_adventure")
    for page in ("Arena", "Mini-Games"):          # R turns the page; Right too (the pad's focus starts on the tabs)
        mark2 = len(br.log_text()); br.press("R")
        m2, _ = br.wait_for(r"hof: the %s page" % page, mark2, 8)
        if not m2:
            br.say("hof: R did not turn the page: Right"); br.press("RIGHT"); m2, _ = br.wait_for(r"hof: the %s page" % page, mark2, 8)
        br.say("hof: %s" % ("the %s page" % page if m2 else "NO page turn"))
        time.sleep(1); shot("hof_" + page.lower().replace("-", ""))
    br.press("CIRCLE"); time.sleep(1.5)
    mark = len(br.log_text())
    br.press("SELECT"); time.sleep(0.6); br.press("SQUARE"); time.sleep(0.6); br.press("SELECT")
    m, txt = br.wait_for(r"debug: mini-games unlocked.*", mark, 20)
    br.say("hut: %s" % (m.group(0).split("] ", 1)[-1] if m else "no 'mini-games unlocked' line"))
    if not m: return 1
    time.sleep(2); shot("hut")
    mark = len(txt); br.tap(390, 355)
    m, txt = br.wait_for(r"battle: start (ok|FAILED).*", mark, 90)
    br.say("hut: Letter Rip: %s" % (m.group(0) if m else "no battle start line"))
    if not m or "FAILED" in m.group(0): return 1
    time.sleep(5); shot("hut_game_question"); br.press("CIRCLE"); time.sleep(5)
    mw = re.search(r'StartMiniGame\(LetterRip\): (\d+) x 1 tiles at ([\d.]+),([\d.]+) step [\d.]+,[\d.]+ from "([A-Z]+)"', br.log_text()[mark:])
    if mw:
        from collections import Counter
        n, x0, y0, word = int(mw.group(1)), float(mw.group(2)), float(mw.group(3)), mw.group(4)
        words = br.dictionary(); have = Counter(word)
        cands = [w for w in words if 3 <= len(w) < len(word) and not (Counter(w) - have)]
        pick = max(cands, key=len) if cands else word[:3]; used = set()
        br.say("hut: spelling %s from %s" % (pick, word))
        for ch in pick:
            i = next(k for k in range(n) if word[k] == ch and k not in used); used.add(i)
            br.tap(x0 + 25 + 50 * i, y0 + 25); time.sleep(1.0)
        br.press("SQUARE"); time.sleep(3); shot("hut_game_mid")
    br.say("hut: waiting for the clock (65 s)"); time.sleep(65); shot("hut_game_end")
    mark = len(br.log_text()); br.tap(400, 300)
    m, txt = br.wait_for(r"hof: after \w+: .*", mark, 60)
    br.say("hut: after the game: %s" % (m.group(0).split("] ", 1)[-1] if m else "no 'hof: after' line"))
    time.sleep(4); shot("hof_after_game")
    for l in re.findall(r"^.*(?:MISSING native|FAIL|hut: |hof: |mini-game: (?:Unlocked|DoHigh)).*$", txt, re.M): br.say("  log: " + l.split("] ", 1)[-1][:200])
    return 0 if m else 1

if __name__ == "__main__":
    rc = main()
    open(br.OUT + "/battle_run.txt", "w").write("\n".join(br.report) + "\n")
    sys.exit(rc)
