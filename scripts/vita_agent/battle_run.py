#!/usr/bin/env python3
"""battle_run.py - play the first battle on the real Vita through vita-agent-use, from the PC (called by scripts/vita_agent_test.sh once the battle is up).

Each turn: read the current board from the game's log (`battle 3/4: the 4x4 board ...` at the start, `refilled: ...` after an attack), pick the word with the
highest value from the game's own dictionary (build/extracted/data/compressed.txt, decoded as CLAUDE.md describes), tap its tiles on the front panel, press
Square (Attack), and take screenshots while the attack plays. Stops after the enemy dies and the next stage is up (screenshots of the change), or after
--turns. --enemies N plays on through N stage changes (stage2_NN.jpg...), --short plays 3-letter words so the enemy attacks (enemy_T_NN.jpg).
Output in build/device/: attack_T_NN.jpg, stage_NN.jpg, battle_run.txt (what happened, from the log). Needs the game in the battle, a paired Vita.
"""
import json, math, os, re, subprocess, sys, time

VA = os.environ.get("VITA_AGENT", os.path.expanduser("~/vita-agent-use/vita-agent"))
OUT = "build/device"
LOG = OUT + "/log.txt"
TURNS = int(sys.argv[sys.argv.index("--turns") + 1]) if "--turns" in sys.argv else 4
CHAPTER = "--chapter" in sys.argv                                                              # T7/T10: all six enemies of chapter 1, the chapter's end (Cross on the treasure), the curtain, the map, Cross, chapter 2
ENEMIES = 6 if CHAPTER else int(sys.argv[sys.argv.index("--enemies") + 1]) if "--enemies" in sys.argv else 1   # keep playing until this many enemies died (T5: 2, Spearman then Warrior)
QUICK = "--quick" in sys.argv                                                                  # T15: before each word, debug mode + Circle: the enemy to a quarter heart (one word kills it)
START = sys.argv[sys.argv.index("--start") + 1] if "--start" in sys.argv else ""                 # T15: the run began at CHAPTER:ENEMY (vita_agent_test.sh uploaded the start file)
if CHAPTER and START:                                                                 # started at enemy E: the enemies left (chapters of 6; Book 1 ch. 10 has 6)
    _p = START.split(":"); _e = int(_p[2] if len(_p) >= 3 else _p[1])
    ENEMIES = max(1, 6 - (_e - 1))
MENU = "--menu" in sys.argv                                                               # T9: the battle menu: open, Circle, Quit -> are you sure -> YES, the main menu, Adventure again
MINIGAME = "--minigame" in sys.argv                                                       # T43: Letter Rip (vita_agent_test.sh --start 100:1): OK, the hints, a word, Submit, the end, the map
DEFEAT = "--defeat" in sys.argv                                                           # debug mode + Triangle: Lex at a quarter heart; the enemy's reply is a defeat and the chapter restarts
SHORT = "--short" in sys.argv or DEFEAT                                                                  # the best 3-letter word each turn, so the enemy lives and attacks (T4)
LETTER = {**{c: 1.0 for c in "AEIOUDGLNRST"}, **{c: 1.25 for c in "BCFHMP"}, **{c: 1.5 for c in "VWY"}, **{c: 1.75 for c in "JK"}, "X": 2.0, "Z": 2.0, "Q": 2.75}
report = []

def say(s):
    print(s); report.append(s)

def agent(*args, check=True):
    r = subprocess.run([VA, *args], capture_output=True, text=True, timeout=300)
    last = (r.stdout.strip().splitlines() or ["{}"])[-1]
    try: d = json.loads(last)
    except ValueError: d = {"status": "error", "raw": r.stdout + r.stderr}
    if check and d.get("status") not in ("ok", "accepted"): say("agent %s: %s" % (" ".join(args[:2]), last[:200]))
    return d

_dl_n = [0]
def log_text():
    """the game's log as it is now. Each download goes to a new local file: a --live download onto an existing file resumes from its local state, and after the
    game restarted (and truncated its log) the copy came back stale (2026-11-22: a run read an old board and tapped the menu)"""
    _dl_n[0] += 1
    tmp = "%s.dl%d.%d" % (LOG, os.getpid(), _dl_n[0])
    agent("fs", "download", "ux0:data/bookworm/log.txt", tmp, "--live", check=False)
    if os.path.exists(tmp):
        os.replace(tmp, LOG)
        return open(LOG, errors="replace").read()
    return open(LOG, errors="replace").read() if os.path.exists(LOG) else ""

def dictionary():
    words, cur, prefix = [], "", 0
    for line in open("build/extracted/data/compressed.txt", "rb").read().decode("latin-1").splitlines():
        if not line: continue
        m = re.match(r"(\d*)(.*)", line)
        if m.group(1): prefix = int(m.group(1))
        cur = cur[:min(prefix, len(cur))] + m.group(2)
        words.append(cur.upper())
    return words

def best_word(board, words):
    """the most valuable word the 16 tiles can spell (any tiles, any order; the Qu tile spells QU). Returns (word, cells)."""
    tiles = list(board)
    best = None
    for w in words:
        if len(w) < 3 or len(w) > (3 if SHORT else 16): continue
        if "Q" in w.replace("QU", ""): continue          # the Q tile spells QU: QINDARKA would come out QUINDARKA (device run 2026-11-22)
        need = w.replace("QU", "Q")
        if len(need) < 3: continue                     # the game wants 3 tiles: QUA (Qu + A) leaves Attack grey (device run 2026-11-22)
        cells, used, ok = [], set(), True
        for ch in need:
            i = next((i for i, c in enumerate(tiles) if c == ch and i not in used), None)
            if i is None: ok = False; break
            used.add(i); cells.append(i)
        if not ok: continue
        val = sum(LETTER[c] for c in need)
        if best is None or val > best[0]: best = (val, w, cells)
    return best

def wide():
    """the Options "Widescreen" stretch in percent (0 = 4:3): the game logs 'display: widescreen (stretched) on/off' (src/vita/menuapp.c); the last such line in our log copy"""
    try:
        lines = [l for l in open(OUT + "/log.txt", errors="replace") if "display: widescreen" in l]
    except OSError:
        return False
    if not lines or "stretched) on" not in lines[-1]:
        return 0
    m = re.search(r"on (\d+)%", lines[-1])
    return int(m.group(1)) if m else 100      # builds before 2026-12-02 stretched over the whole screen

def to_panel(gx, gy):
    """game (800x600) -> front panel units (x2 the 960x544 screen): letterboxed (725x544 at x 117) or stretched over the whole screen"""
    w = wide()
    cw = min(960, int(725 * (100 + w) / 100) // 2 * 2) if w else 725     # gfxu_fit: the letterboxed width N% wider, centred
    return round(((960 - cw) // 2 + gx * cw / 800) * 2), round(gy * 544 / 600 * 2)

def tap_cells(cells):
    """front-panel taps on the tiles' centres: game (gx, gy) -> panel units (to_panel)"""
    ev, t = [], 0
    for i in cells:
        gx, gy = 301 + (i % 4) * 50 + 25, 309 + (i // 4) * 50 + 25
        x, y = to_panel(gx, gy)
        ev.append({"at_us": t, "front": [{"id": 1, "x": x, "y": y, "force": 128}]})
        ev.append({"at_us": t + 120000, "front": []})
        t += 450000
    path = OUT + "/taps.json"
    json.dump({"events": ev, "duration_us": t + 200000}, open(path, "w"))
    return agent("input", "submit", path)

def press(button):
    path = OUT + "/press.json"
    json.dump({"events": [{"at_us": 0, "buttons": [button]}, {"at_us": 150000, "buttons": []}]}, open(path, "w"))
    return agent("input", "submit", path)

def captures(prefix, n, gap):
    got = []
    for k in range(n):
        f = "%s/%s_%02d.jpg" % (OUT, prefix, k + 1)
        if agent("screen", "capture", "--output", f, check=False).get("status") == "ok": got.append(f)
        time.sleep(gap)
    return got

def wait_for(pattern, after, timeout):
    """wait until a log line matching pattern appears after byte offset `after` (the log is written every 5 s)"""
    t0 = time.time()
    while time.time() - t0 < timeout:
        txt = log_text()
        m = re.search(pattern, txt[after:], re.M)
        if m: return m, txt
        time.sleep(2)
    return None, log_text()

def main():
    words = dictionary()
    txt = log_text()
    if MINIGAME and "--pad" in sys.argv: return minigame_pad_run(txt)
    if MINIGAME: return minigame_run(words, txt)
    m = list(re.finditer(r"the 4x4 board ([A-Z]{16})", txt))
    if not m: say("no board in the log: is the battle up?"); return 1
    board = m[-1].group(1)
    se = START.split(":"); se = se[1:3] if len(se) == 4 else se[-2:]       # CHAPTER:ENEMY, BOOK:CHAPTER:ENEMY or BOOK:CHAPTER:ENEMY:1
    if START and not re.search(r"debug start: .* says chapter %s, enemy %s" % tuple(se), txt):
        say("the game did not use the debug start %s (no 'debug start' line in the log): stopping" % START); return 1
    dead = 0
    prev_mark = 0
    if MENU: return menu_run(txt)
    if DEFEAT: return defeat(board, words, txt)
    for turn in range(1, TURNS + 1):
        clear_dialog()
        txt = clear_levelup(prev_mark)
        if dialog_open(txt): txt = clear_dialog()
        latest = re.findall(r"(?:the 4x4 board|refilled:|board now:) ([A-Z]{16})", txt)   # the board as it is now: an attack made while we waited (a stage change) refills it
        if latest and latest[-1] != board: say("turn %d: the board changed while waiting: %s -> %s" % (turn, board, latest[-1])); board = latest[-1]
        mark = len(txt)
        if QUICK:
            press("SELECT"); time.sleep(0.5); press("CIRCLE"); time.sleep(0.5); press("SELECT"); time.sleep(0.5)
        if re.search(r"stunned: the stun screen is up", txt[prev_mark:]):   # T17: the stun screen stays until dismissed; Cross skips Lex's turn
            say("turn %d: Lex is stunned; screenshot, then Cross" % turn)
            agent("screen", "capture", "--output", "%s/stun_%d.jpg" % (OUT, turn), check=False)
            press("CROSS")
            m, txt = wait_for(r"stunned: the stun screen dismissed.*$", prev_mark, 15)
            say("turn %d: %s" % (turn, m.group(0).split("] ", 1)[-1] if m else "no dismissal line within 15 s"))
            if not m: return 1
            t0 = time.time()
            while time.time() - t0 < 40 and len(re.findall(r"battle state: SWAP -> IDLE", txt[m.end() + prev_mark:])) < 1:
                time.sleep(2); txt = log_text()
            prev_mark = len(txt); time.sleep(3)
            latest = re.findall(r"(?:the 4x4 board|refilled:|board now:) ([A-Z]{16})", txt)
            if latest: board = latest[-1]
            continue
        prev_mark = mark
        ra = re.findall(r"riddle: the answer is now ([A-Z]+)", txt)          # T28: a riddle fight: only the answer does damage
        if ra and best_word(board, {ra[-1]}) is not None and not SHORT:
            b = best_word(board, {ra[-1]})
        else:
            b = best_word(board, words)
        if not b: say("turn %d: no word on %s" % (turn, board)); return 1
        val, word, cells = b
        say("turn %d: board %s -> %s (value %.2f) at cells %s" % (turn, board, word, val, cells))
        for attempt in range(4):
            tap_cells(cells)
            time.sleep(1.5)
            agent("screen", "capture", "--output", "%s/word_%d.jpg" % (OUT, turn), check=False)
            press("SQUARE")
            ms, txt = wait_for(r"^.*attack: \S+ \(\d+ tiles\) submitted.*$", mark, 9)
            if ms: break
            if not re.search(r"CanSelect said no", txt[mark:]): break      # not the "not Lex's turn yet" case: let the checks below report it
            say("turn %d: the board is not taking tiles yet (an intro still running): again in 5 s" % turn)
            time.sleep(5); mark = len(log_text())
        shots = captures("attack_%d" % turn, 8 if not SHORT else 20, 0.25)   # --short: long enough to cover the enemy's reply too (it starts ~3 s after Square)
        say("turn %d: %d attack screenshots (%s .. %s)" % (turn, len(shots), shots[0] if shots else "-", shots[-1] if shots else "-"))
        m, txt = wait_for(r"^.*attack over: .*$", mark, 40)
        if not m: say("turn %d: no 'attack over' line within 40 s" % turn); return 1
        say("turn %d: %s" % (turn, m.group(0).split("] ", 1)[-1][:220]))
        rb = re.findall(r"refilled: ([A-Z]{16})", txt[mark:])
        if not rb: say("turn %d: no refilled board in the log" % turn); return 1
        board = rb[-1]
        if re.search(r"battle state: ATTACK -> DYING", txt[mark:]):
            m_l, txt = wait_for(r"ReturnToChapterSelect\(Lex lost\)|RESTART_BATTLE -> (IDLE|END_CHAPTER)", mark, 20)
            if m_l and "Lex lost" in m_l.group(0):          # DYING is Lex's death too: the map comes up behind the curtain
                say("turn %d: Lex died (the map comes up)" % turn); return 1
            dead += 1
            say("turn %d: the enemy died (%d of %d); capturing the stage change" % (turn, dead, ENEMIES))
            shots = captures("stage%s" % ("" if dead == 1 else "%d" % dead), 16, 0.6)
            m2, txt = wait_for(r"battle state: RESTART_BATTLE -> (IDLE|END_CHAPTER)", mark, 40)
            say("stage change: %s; %d screenshots" % ("RESTART_BATTLE -> IDLE seen" if m2 else "no RESTART_BATTLE -> IDLE within 40 s", len(shots)))
            for l in re.findall(r"^.*(?:refilled|MISSING native|FAIL|slow battle frame).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
            if CHAPTER and not dead >= ENEMIES:              # Book 2/3 chapters have 5 enemies, Book 1's 6: the chapter's end decides, not the count
                time.sleep(4); txt = log_text()
                if re.search(r"battle state: [A-Z_]+ -> END_CHAPTER", txt[mark:]): say("chapter: its end came after %d enemies" % dead); dead = ENEMIES
            if dead >= ENEMIES:
                if not CHAPTER: return 0
                m3, txt = wait_for(r"battle state: [A-Z_]+ -> END_CHAPTER", mark, 40)
                say("chapter: %s" % ("END_CHAPTER reached" if m3 else "no END_CHAPTER within 40 s"))
                if not m3: return 1
                # the log arrives every 5 s and the game may be a step ahead of us: each step looks for its line anywhere after the chapter's end (mark),
                # and Cross is pressed only when the step has not happened yet (2026-11-22: the chapter's end was clicked through before our Cross,
                # which then landed on the map)
                time.sleep(4); captures("chapter_end", 3, 0.5)
                txt = log_text()
                if not re.search(r"battle over: ", txt[mark:]): press("CROSS")
                captures("chapter_curtain", 8, 0.3)
                m4, t0 = None, time.time()               # the chapter's end can run a cutscene with dialogs first (chapter 5: Hephaestus): read them
                while time.time() - t0 < 180 and not m4:
                    txt = log_text()
                    if dialog_open(txt[mark:]): txt = clear_dialog()
                    m4 = re.search(r"^.*battle over: .*$", txt[mark:], re.M)
                    if not m4: time.sleep(3)
                say("chapter: %s" % (m4.group(0).split("] ", 1)[-1] if m4 else "no 'battle over' line within 3 minutes"))
                if not m4: return 1
                # T10: the map comes up behind the curtain, Cross = Continue, Lex warps, the curtain closes and chapter 2 starts behind it
                m5, txt = wait_for(r"map: up .*", mark, 30)
                say("map: %s" % (m5.group(0).split("] ", 1)[-1] if m5 else "no 'map: up' line within 30 s"))
                if not m5: return 1
                time.sleep(3); captures("map", 3, 0.5)
                txt = log_text()
                # Cross until a battle starts: Continue on the map; after a book's last chapter first the book-complete scene (a click), then the next book's
                # map (T25). The map's Continue goes to the first open chapter (chapter 2 on a fresh profile, later when the saved profile has it done).
                m6, t0 = None, time.time()
                while time.time() - t0 < 120:
                    txt = log_text()
                    m6 = re.search(r"^.*(?:restart: the chapter restarted|battle: chapter \d+ restarted|chapter restarted in).*$", txt[mark:], re.M)
                    if m6: break
                    if re.search(r"hall: the hall of treasure", txt[mark:]) and not re.search(r"hall: Continue", txt[mark:]):   # T29: pick 3, Square
                        time.sleep(3); captures("hall", 1, 0.1)
                        for _ in range(3):
                            press("RIGHT"); time.sleep(0.6); press("CROSS"); time.sleep(0.8)
                        captures("hall_picked", 1, 0.1)
                        press("SQUARE"); time.sleep(5); continue
                    if re.search(r"book \d+ is complete", txt[mark:]) and not re.search(r"book \d+'s map", txt[mark:]):
                        time.sleep(3); captures("book_end", 2, 0.5)
                    # T47: a film (the next book's intro, Book 3's end): no Cross while it plays (Cross skips a scene); screenshots, then wait for its end
                    if len(re.findall(r"cutscene: playing ", txt[mark:])) > len(re.findall(r"cutscene: (?:over|stopped) after", txt[mark:])):
                        k = len(re.findall(r"cutscene: playing ", txt[mark:]))
                        say("film: " + re.findall(r"cutscene: playing (\S+)", txt[mark:])[-1])
                        captures("film%d" % k, 6, 4.0)
                        mf, txt = wait_for(r"cutscene: (?:over|stopped) after .*", mark, 120)
                        while mf and len(re.findall(r"cutscene: (?:over|stopped) after", txt[mark:])) < k:
                            time.sleep(3); txt = log_text(); mf = True
                        fl = re.findall(r"^.*cutscene: (?:over|stopped) after.*$", txt[mark:], re.M)
                        say("film: %s" % (fl[-1].split("] ", 1)[-1] if fl else "no end line within 2 minutes"))
                        time.sleep(3); continue
                    if re.search(r"credits: start", txt[mark:]):          # T36: the credits after Book 3 (Cross would skip them): watch to the end
                        say("credits: running; screenshots every 8 s")
                        t1 = time.time(); k = 0
                        while time.time() - t1 < 200 and not re.search(r"credits: the credits are over|credits: skipped", log_text()[mark:]):
                            k += 1; captures("credits_%02d" % k, 1, 0.1); time.sleep(8)
                        txt = log_text()
                        for l in re.findall(r"^.*credits: .*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
                        return 0 if re.search(r"credits: the credits are over", txt[mark:]) else 1
                    if re.search(r"cutscene: PlayCutScene|cutscene: the profile's", txt[mark:]) and not re.search(r"cutscene: (?:over|stopped) after|not played", txt[mark:]):
                        nf = len(re.findall(r"cutscene: PlayCutScene", txt[mark:]))   # asked for (the log lags 5 s, the film is likely on): screenshots, no Cross
                        if not globals().get("_film_shot_%d" % nf):
                            globals()["_film_shot_%d" % nf] = True; say("film: asked for; screenshots"); captures("film%d" % nf, 8, 3.0)
                        time.sleep(3); continue
                    if not re.search(r"DoCSToGameTransition|hall: the hall of treasure", txt[mark:]): press("CROSS")
                    time.sleep(5)
                for l in re.findall(r"^.*(?:book \d+ is complete|book \d+'s map|DoCSToGameTransition|hall: |cutscene: ).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
                captures("map_warp", 3, 0.4)
                m6, txt = wait_for(r"battle: chapter \d+$", mark, 60)
                say("next chapter: %s" % (m6.group(0).split("] ", 1)[-1] + " started" if m6 else "no 'battle: chapter N' line"))
                if m6: time.sleep(4); captures("chapter2", 3, 0.5)
                for l in re.findall(r"^.*(?:MISSING native|FAIL).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
                return 0 if m6 else 1
            if not m2: return 1
            time.sleep(3)
            continue
        shots = captures("enemy_%d" % turn, 8, 0.4)             # the enemy's turn (T4): its attack on Lex
        say("turn %d: %d enemy-turn screenshots" % (turn, len(shots)))
        t0 = time.time()                                          # the player's turn is back: the second SWAP -> IDLE after the submit (Lex's, then the enemy's)
        while time.time() - t0 < 40 and len(re.findall(r"battle state: SWAP -> IDLE", txt[mark:])) < 2:
            time.sleep(2); txt = log_text()
        for l in re.findall(r"^.*(?:battle over|curtain).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
        time.sleep(3)
    say("%d of %d enemies died in %d turns" % (dead, ENEMIES, TURNS))
    return 1

def dialog_open(txt):
    return len(re.findall(r"dialog: \d+ panel\(s\)", txt)) > len(re.findall(r"dialog: closed", txt))
def clear_dialog(after=0):
    """T26: a conversation panel waits for clicks: Cross until the log says it closed (screenshot of the first page)"""
    txt = log_text()
    if not dialog_open(txt): return txt
    m = list(re.finditer(r"dialog: \d+ panel\(s\), \d+ page\(s\).*$", txt, re.M))
    say("dialog: %s" % (m[-1].group(0)[:120] if m else "?"))
    time.sleep(1); agent("screen", "capture", "--output", "%s/dialog_%d.jpg" % (OUT, len(m)), check=False)
    for _ in range(30):
        press("CROSS"); time.sleep(1.2)
        txt = log_text()
        if not dialog_open(txt): say("dialog: read through"); time.sleep(1.5); return log_text()
    say("dialog: still open after 30 presses")
    return txt

def clear_levelup(after):
    """T22: a level-up screen waits for a click: Cross until the log says it is gone (it can only go once its trophy has shown, a few seconds)"""
    txt = log_text()
    ons = [m.end() for m in re.finditer(r"board: level-up mode on", txt[after:])]
    if not ons or re.search(r"board: level-up mode off", txt[after + ons[-1]:]): return txt
    say("level-up screen: screenshot, then Cross until it goes")
    time.sleep(4); agent("screen", "capture", "--output", "%s/levelup.jpg" % OUT, check=False)
    for _ in range(10):
        press("CROSS"); time.sleep(3)
        txt = log_text()
        if re.search(r"board: level-up mode off", txt[after + ons[-1]:]): say("level-up: dismissed"); time.sleep(2); return log_text()
    say("level-up: still up after 10 presses")
    return txt

def tap(gx, gy):
    """one front-panel tap at game coordinates (800x600)"""
    x, y = to_panel(gx, gy)
    path = OUT + "/tap.json"
    json.dump({"events": [{"at_us": 0, "front": [{"id": 1, "x": x, "y": y, "force": 128}]}, {"at_us": 120000, "front": []}], "duration_us": 320000}, open(path, "w"))
    return agent("input", "submit", path)

def menu_run(txt):
    """T9: tap Menu, screenshot; Circle closes it; tap Menu, Up (Quit), Cross, screenshot of 'are you sure?', Up (YES), Cross; the main menu comes back;
    Cross (Adventure) starts a fresh engine and the battle"""
    time.sleep(6); txt = clear_dialog()       # a chapter's intro dialog (chapter 2's tutorial) would take the taps (2026-11-25)
    mark = len(txt)
    def shot(name): agent("screen", "capture", "--output", "%s/%s.jpg" % (OUT, name), check=False)
    tap(650, 582); time.sleep(1); shot("menu_open")
    press("CIRCLE"); time.sleep(1)
    tap(650, 582); time.sleep(0.8); press("UP"); time.sleep(0.3); press("CROSS"); time.sleep(1); shot("menu_confirm")
    press("UP"); time.sleep(0.3); press("CROSS")
    m, txt = wait_for(r"battle: quit to the main menu.*$", mark, 30)
    say("menu: %s" % (m.group(0).split("] ", 1)[-1] if m else "no 'quit to the main menu' line within 30 s"))
    for l in re.findall(r"^.*battle menu: .*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
    if not m: return 1
    time.sleep(2.5); shot("menu_back_to_main")
    mark2 = len(txt)
    press("CROSS")
    m2, txt = wait_for(r"battle: start ok.*$|fresh engine FAILED.*$", mark2, 90)
    say("adventure again: %s" % (m2.group(0).split("] ", 1)[-1] if m2 else "no battle start within 90 s"))
    if m2: time.sleep(4); shot("menu_battle_again")
    r = re.search(r"profile: resuming chapter .*$|saved battle in progress is dropped.*$", txt[mark2:], re.M)     # T42: the next Adventure resumes mid-chapter
    say("resume: %s" % (r.group(0) if r else "no resume line (the quit was not mid-chapter, or it did not resume)"))
    for l in re.findall(r"^.*(?:MISSING native|FAIL).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
    return 0 if m2 and "start ok" in m2.group(0) else 1

def minigame_pad_run(txt):
    """the D-pad in a mini-game (vita_agent_test.sh --start [BOOK:]N00:1 --minigame --pad): buttons only. Cross on the welcome and the three hints, Right shows
    the cursor, Cross / Right / Cross / Right / Cross picks three letters, Circle takes one back, Triangle clears, Down to the buttons; the clock run out,
    Cross on the end scene, the map"""
    def shot(name): agent("screen", "capture", "--output", "%s/%s.jpg" % (OUT, name), check=False)
    def step(button, pat, name, timeout=9):
        mark = len(log_text()); press(button)
        m, _ = wait_for(pat, mark, timeout) if pat else (None, None)
        time.sleep(0.6); shot(name)
        say("pad: %s -> %s" % (button, m.group(0).split("] ", 1)[-1] if m else ("(no line expected)" if not pat else "NO LINE")))
        return m
    m, txt = wait_for(r"StartMiniGame\((\w+)\).*", 0, 60)
    if not m: say("pad: no StartMiniGame line"); return 1
    say("pad: " + m.group(0).split("] ", 1)[-1])
    time.sleep(4); shot("pad_welcome")
    step("CROSS", r"dialog: OK pressed", "pad_ok")
    for k in range(3): step("CROSS", r"arrow hint \d+ closed", "pad_hint_%d" % k)
    time.sleep(4)
    step("RIGHT", None, "pad_cursor")
    ok = bool(step("CROSS", r"mini-game: tile \d+ \(\w\) selected", "pad_pick_1"))
    step("RIGHT", None, "pad_right_1")
    ok = bool(step("CROSS", r"mini-game: tile \d+ \(\w\) selected", "pad_pick_2")) and ok
    step("RIGHT", None, "pad_right_2")
    ok = bool(step("CROSS", r"mini-game: tile \d+ \(\w\) selected", "pad_pick_3")) and ok
    ok = bool(step("CIRCLE", r"mini-game: Circle takes back.*", "pad_circle")) and ok
    ok = bool(step("TRIANGLE", r"mini-game: Triangle clears.*", "pad_triangle")) and ok
    step("DOWN", None, "pad_down")
    step("UP", None, "pad_up")
    say("pad: waiting for the clock (70 s)"); time.sleep(70); shot("pad_end")
    step("CROSS", r"mini-game: \w+ over, back to the map.*", "pad_map", 40)
    txt = log_text()
    for l in re.findall(r"^.*(?:MISSING native|FAIL).*$", txt, re.M): say("  log: " + l.split("] ", 1)[-1][:200]); ok = False
    return 0 if ok else 1

def minigame_run(words, txt):
    """T43: a mini-game on the Vita (vita_agent_test.sh --start [BOOK:]N00:1 --minigame): Cross on the welcome, taps on Lex for the tutorial's hints, a word the
    letters allow (Letter Rip: from the start word, each tile once; Word Master: a 5-letter word with the given first letter, then the secret; Link 'n Spell: from
    the grid), tapped in (a tap a hint took is repeated), Square = Submit; screenshots; the clock run out; the end scene; a tap; the map comes back"""
    from collections import Counter
    def shot(name): agent("screen", "capture", "--output", "%s/%s.jpg" % (OUT, name), check=False)
    m, txt = wait_for(r'StartMiniGame\((\w+)\): (\d+) x (\d+) tiles at ([\d.]+),([\d.]+) step ([\d.]+),([\d.]+) from "([A-Z]+)"', 0, 60)
    if not m: say("minigame: no StartMiniGame line"); return 1
    cls, cols, rows = m.group(1), int(m.group(2)), int(m.group(3))
    x0, y0, sx, sy, pool = float(m.group(4)), float(m.group(5)), float(m.group(6)), float(m.group(7)), m.group(8)
    mw = re.search(r"mini-game: the word is ([A-Z]+)", txt)
    secret = mw.group(1) if mw else ""
    say("minigame: %s, %d x %d tiles from %s%s" % (cls, cols, rows, pool, ", the word " + secret if secret else ""))
    def tile_xy(i): return x0 + (i % cols) * sx + 25, y0 + (i // cols) * sy + 25
    def tap_tile(i):                        # the device writes its log every 5 s: wait for the tap's line (or a hint's close) before the next tap
        for attempt in range(3):
            mark = len(log_text()); x, y = tile_xy(i); tap(x, y)
            m1, t2 = wait_for(r"mini-game: tile %d \(|arrow hint \d+ closed" % i, mark, 9)
            if m1 and m1.group(0).startswith("mini-game"): return True
            if not m1: return False
        return False
    time.sleep(4); shot("mg_welcome")
    press("CROSS"); time.sleep(1.5)
    for k in range(3):
        shot("mg_hint_%d" % k); tap(100, 250); time.sleep(1.2)
    time.sleep(4)                           # the countdown before play (tiles cannot be picked during it)
    if cls == "WordMaster":
        tries = [w for w in words if len(w) == 5 and w[0] == secret[:1] and w != secret][:1] + [secret]
        # the first letter is given, and a later row comes pre-filled with the letters an earlier guess got right in place (seen on the Vita: TABBY then
        # T _ B _ _): type only the other slots
        guesses, known = [], {0}
        for w in tries:
            guesses.append("".join(w[k] for k in range(5) if k not in known))
            known |= {k for k in range(5) if w[k] == secret[k]}
    else:
        have = Counter(pool.replace("Q", ""))
        cands = [w for w in words if 3 <= len(w) <= 7 and "Q" not in w and not (Counter(w) - have)]
        guesses = [max(cands, key=len) if cands else pool[:3]]
    ok = True
    for n, g in enumerate(guesses):
        say("minigame: spelling %s" % g)
        used = set()
        for ch in g:
            i = next(k for k in range(len(pool)) if pool[k] == ch and (k not in used or cls == "WordMaster"))
            used.add(i)
            if not tap_tile(i): say("minigame: tile %d (%s) not taken" % (i, ch))
        time.sleep(0.8); shot("mg_word_%d" % n)
        mark = len(log_text()); press("SQUARE")
        m2, txt = wait_for(r"mini-game: Submit.*", mark, 15)
        if not m2:                          # a hint may have taken Square's moment: tap it away and try again
            tap(100, 250); time.sleep(1.2); mark = len(log_text()); press("SQUARE"); m2, txt = wait_for(r"mini-game: Submit.*", mark, 15)
        say("minigame: %s" % ("submitted" if m2 else "no Submit line")); ok = ok and bool(m2)
        time.sleep(3); shot("mg_after_submit_%d" % n)
        tap(100, 250); time.sleep(1)
    wait = 100 if cls == "LinkNSpell" else 70 if cls == "LetterRip" else 12
    say("minigame: waiting for the end (%d s)" % wait); time.sleep(wait); shot("mg_end")
    txt = log_text()
    if not re.search(r"mini-game: \w+ over, back to the map", txt): tap(400, 300)     # a hint tap after a winning guess may already have ended it
    m3, txt = wait_for(r"mini-game: \w+ over, back to the map.*", 0, 40)
    say("minigame: %s" % (m3.group(0) if m3 else "no 'back to the map' line within 40 s"))
    time.sleep(4); shot("mg_map")
    for l in re.findall(r"^.*(?:MISSING native|FAIL|mini-game: ).*$", txt, re.M): say("  log: " + l.split("] ", 1)[-1][:200])
    return 0 if m3 and ok else 1

def defeat(board, words, txt):
    """--defeat: Select (debug mode), Triangle (Lex to a quarter heart), Select again; one short word so the enemy answers; repeated (up to 5 times: the
    owner's Lex has defensive treasures, one reply does not always kill him, 2026-11-25) until Lex dies; screenshots of the curtain and the map"""
    mark = len(txt)
    def shot(name): agent("screen", "capture", "--output", "%s/%s.jpg" % (OUT, name), check=False)
    for attempt in range(1, 6):
        m0 = len(txt)
        press("SELECT"); time.sleep(0.5); press("TRIANGLE"); time.sleep(0.5); press("SELECT"); time.sleep(0.5)
        m, txt = wait_for(r"debug: Lex set to a quarter heart.*", m0, 15)
        if not m: say("defeat: no 'Lex set to a quarter heart' line"); return 1
        val, word, cells = best_word(board, words)
        say("defeat %d: %s at cells %s" % (attempt, word, cells))
        tap_cells(cells); time.sleep(1.5); press("SQUARE")
        ma, txt = wait_for(r"attack over: .*", m0, 40)
        rb = re.findall(r"refilled: ([A-Z]{16})", txt[m0:])
        if rb: board = rb[-1]
        ml, txt = wait_for(r"ReturnToChapterSelect\(Lex lost\)", m0, 20)     # Lex's death runs to the curtain and ReturnToChapterSelect (an enemy's death just moves on)
        if ml: break
        say("defeat %d: Lex survived the reply" % attempt)
    else:
        say("defeat: Lex survived 5 replies"); return 1
    shots = captures("defeat", 6, 0.5)       # the curtain over the lost battle, then the map behind it
    m1, txt = wait_for(r"map: up .*", mark, 60)       # the owner (2026-11-25): a defeat goes to the map with the chapter still to pick
    say("defeat: %s" % (m1.group(0).split("] ", 1)[-1] if m1 else "no 'map: up' line within 60 s"))
    if not m1: return 1
    time.sleep(3); shot("defeat_map")
    txt = clear_dialog()                      # the first death: Cassandra's "Dying is only a minor setback..." over the map (the scripts', 2026-11-25)
    mark2 = len(txt)
    press("CROSS")                            # Continue: Lex warps, the curtain, the chapter again (the hall first with more than 3 treasures)
    m2, txt = wait_for(r"battle: chapter restarted.*", mark2, 90)
    say("defeat: %s; %d screenshots" % (m2.group(0).split("] ", 1)[-1] if m2 else "no 'chapter restarted' line within 90 s", len(shots)))
    for l in re.findall(r"^.*(?:battle over|map: |restart|MISSING native|FAIL).*$", txt[mark:], re.M): say("  log: " + l.split("] ", 1)[-1][:200])
    time.sleep(2)
    captures("after_restart", 3, 0.5)
    return 0 if m2 else 1

if __name__ == "__main__":
    rc = main()
    for l in re.findall(r"^.*(?:MISSING native|FAIL).*$", log_text(), re.M): say("log: " + l.split("] ", 1)[-1][:200])
    open(OUT + "/battle_run.txt", "w").write("\n".join(report) + "\n")
    sys.exit(rc)
