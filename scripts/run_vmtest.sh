#!/bin/bash
# 1. vmtest: loads every compiled script and runs each main chunk against stub engine objects.
# 2. vmcall: regression checks that call real script functions and VM natives with known results.
# Exit status is non-zero if any script fails to load or run, or any regression check fails.
set -e
cd "$(dirname "$0")/.."
# Vita newlib's printf has no %z (it prints "zu" and shifts every later argument): use %lu with a cast
if grep -rnE '%[-+ #0-9.*]*z[diouxX]' src tests --include='*.c' --include='*.h'; then echo "FAIL: %z format above"; exit 1; fi
[ -d build/extracted/scripts ] || { echo "Run 'make extract' first (needs input/main.pak)"; exit 2; }
( cd build/extracted && { echo scripts/common.luc; find scripts -name '*.luc' | LC_ALL=C sort | grep -v '^scripts/common.luc$'; } ) > build/filelist.txt
${VMTEST:-./build/vmtest} build/extracted build/filelist.txt | tee build/vmtest.out
if grep -q 'LOAD FAIL' build/vmtest.out; then echo "FAIL: some scripts did not load"; exit 1; fi
if ! grep -q ' failed=0 ' build/vmtest.out; then echo "FAIL: some main chunks raised errors"; exit 1; fi
echo "regression checks:"
if ${VMCALL:-./build/vmcall} build/extracted > build/vmcall.out; then
    grep -E '^[0-9]+ passed' build/vmcall.out
else
    grep -A2 '^FAIL' build/vmcall.out; tail -1 build/vmcall.out; exit 1
fi
echo "resource checks:"
if ${RESTEST:-./build/restest} build/extracted > build/restest.out; then
    grep -E '^(images:|[0-9]+ passed)' build/restest.out
else
    grep -E '^FAIL' build/restest.out | head -20; tail -1 build/restest.out; exit 1
fi
echo "pak checks:"
PAKTMP=build/paktest.tmp; rm -rf "$PAKTMP"
if [ -f input/main.pak ]; then set -- input/main.pak build/extracted; else set --; echo "  (no input/main.pak: synthetic paks only)"; fi
if ${PAKTEST:-./build/paktest} "$PAKTMP" "$@" > build/paktest.out; then
    grep -E '^(real pak:|[0-9]+ passed)' build/paktest.out
else
    grep -E '^FAIL' build/paktest.out | head -20; tail -1 build/paktest.out; exit 1
fi
echo "font checks:"
FONTDATA=build/extracted; [ -f input/main.pak ] && FONTDATA=input/main.pak
${FONTTEST:-./build/fonttest} "$FONTDATA" build/fonttest.tmp > build/fonttest.out || { grep -E '^FAIL' build/fonttest.out; tail -1 build/fonttest.out; exit 1; }
tail -1 build/fonttest.out
echo "boot (main.lua, LoadRequiredScripts, GameApp, LoadInitialResources):"
BOOTDATA=build/extracted; [ -f input/main.pak ] && BOOTDATA=input/main.pak
if ! ${BOOT:-./build/boot} "$BOOTDATA" > build/boot.out 2>&1; then grep -E "FAIL|MISSING" build/boot.out; tail -1 build/boot.out; exit 1; fi
grep -E "^(MISSING|boot done)" build/boot.out
if [ -f reference/native/menu.png ] && [ -f input/main.pak ]; then
    echo "main menu against the native screenshot (reference/native/menu.png):"
    ./build/menushot input/main.pak reference/native/menu.png > build/menushot.out || { cat build/menushot.out; exit 1; }
    grep "within 12" build/menushot.out
    pct=$(sed -n 's/.*: \([0-9.]*\)% of pixels.*/\1/p' build/menushot.out)
    # 89.9% with Lex missing (PAM reader) and JPEG 2000 edge differences; a layout regression drops it well below
    if [ "$(echo "$pct < 94" | bc)" = 1 ]; then echo "FAIL: main menu matches only $pct% of the native screenshot"; exit 1; fi
fi
if [ -x build/game ] && [ -f input/main.pak ]; then
    echo "game window self-test (SDL dummy driver, scripted mouse and keys):"
    ./build/game --selftest input/main.pak > build/game_selftest.out 2>&1 || { grep -E "FAIL" build/game_selftest.out; tail -2 build/game_selftest.out; exit 1; }
    grep -E "^(frame|selftest):" build/game_selftest.out
fi
echo "Vita menu mode on PC (touch mapping, scripted menu loop on the software gfx backend):"
./build/vitamenu $([ -f input/main.pak ] && echo input/main.pak || echo none) > build/vitamenu.out 2>&1 || { grep FAIL build/vitamenu.out; tail -2 build/vitamenu.out; exit 1; }
tail -1 build/vitamenu.out
if [ -f input/main.pak ]; then
    ./build/vitamenu input/main.pak --battle-debug > build/vitamenu-battle.out 2>&1 || { grep FAIL build/vitamenu-battle.out; tail -2 build/vitamenu-battle.out; exit 1; }
    tail -1 build/vitamenu-battle.out
fi
echo "menu input checks (mapping, touch snapping, D-pad navigation, key repeat):"
./build/menuinput $([ -f input/main.pak ] && echo input/main.pak || echo none) > build/menuinput.out 2>&1 || { grep FAIL build/menuinput.out; tail -2 build/menuinput.out; exit 1; }
tail -1 build/menuinput.out
echo "PAM header checks:"
python3 tests/pamtest.py | tail -1 || exit 1
./build/pamtest_c | tail -1 || exit 1
${PAMNATIVE:-./build/pamnative} $([ -f input/main.pak ] && echo input/main.pak || echo none) > build/pamnative.out 2>&1 || { grep FAIL build/pamnative.out | head; tail -3 build/pamnative.out; exit 1; }
tail -2 build/pamnative.out
${PAMSCRIPTS:-./build/pamscripts} $([ -f input/main.pak ] && echo input/main.pak || echo none) > build/pamscripts.out 2>&1 || { grep FAIL build/pamscripts.out | head; tail -3 build/pamscripts.out; exit 1; }
tail -1 build/pamscripts.out
python3 tests/pamplayer_test.py > build/pamplayer.out || { grep -E 'FAIL' build/pamplayer.out; exit 1; }
grep -E 'mmlex.pam +frame +(0|72):|all checks|skipped' build/pamplayer.out
python3 tests/pamrender_test.py > build/pamrender.out || { cat build/pamrender.out; exit 1; }
tail -2 build/pamrender.out
echo "log checks:"
if command -v ffmpeg >/dev/null; then       # tools/frames.py (reads recordings with ffmpeg): synthetic clips, no game data
    python3 tests/frames_test.py > build/frames_test.out 2>&1 || { grep -E '^FAIL|Error|frames.py' build/frames_test.out | head; exit 1; }
    tail -1 build/frames_test.out
else echo "frames.py tests skipped: no ffmpeg"; fi
LOGTMP=build/logtest.tmp; rm -rf "$LOGTMP"
${LOGTEST:-./build/logtest} "$LOGTMP" > build/logtest.out || { grep -E '^FAIL' build/logtest.out; tail -1 build/logtest.out; exit 1; }
tail -1 build/logtest.out
if [ -d build/overlay ]; then
    echo "resource checks with the JPEG 2000 overlay (build/overlay):"
    ${RESTEST:-./build/restest} build/extracted build/overlay > build/restest-ovl.out || { grep -E '^FAIL' build/restest-ovl.out | head; exit 1; }
    grep -E '^(overlay|images):|^[0-9]+ passed' build/restest-ovl.out
fi
if [ -f input/main.pak ]; then
    # same suites again, reading everything from the pak: results must match the loose-file runs
    echo "resource checks from main.pak:"
    ${RESTEST:-./build/restest} input/main.pak > build/restest-pak.out || { grep -E '^FAIL' build/restest-pak.out | head; exit 1; }
    if ! diff <(grep -vE '^(data:|gc|timing:)' build/restest.out) <(grep -vE '^(data:|gc|timing:)' build/restest-pak.out) > /dev/null; then
        echo "FAIL: restest results differ between loose files and main.pak"; diff build/restest.out build/restest-pak.out | head; exit 1
    fi
    grep -E '^[0-9]+ passed' build/restest-pak.out
    echo "script VM check from main.pak (file list from the pak index):"
    # plus the GC churn phase (DupTable copies on top of the full live heap); fewer rounds under GC stress
    ${VMTESTPAK:-./build/vmtest-pak} input/main.pak - ${CHURN:-500} > build/vmtest-pak.out || { tail -5 build/vmtest-pak.out; exit 1; }
    if ! grep -q '^gc churn: [0-9]* copies' build/vmtest-pak.out; then echo "FAIL: GC churn phase did not run"; grep '^gc' build/vmtest-pak.out; exit 1; fi
    grep -E '^gc churn' build/vmtest-pak.out
    if ! diff <(grep -vE '^(data:|gc|timing:)' build/vmtest.out) <(grep -vE '^(data:|gc|timing:)' build/vmtest-pak.out) > /dev/null; then
        echo "FAIL: vmtest results differ between loose files and main.pak"; diff build/vmtest.out build/vmtest-pak.out | head; exit 1
    fi
    grep -E '^files=' build/vmtest-pak.out
fi

if [ -f input/main.pak ]; then
    echo "battle check (PC engine: Adventure click -> first battle, 3 s of game time, one frame):"
    ./build/battle --board DSBTUBRRAOJUUTIA --secs 3 --png build/battle.png \
        --eval "return gBattleEngine.mEnemyPtr.mName" --eval "return gBattleEngine.mPlayerPtr.mHealth" --eval "return gBattleEngine.mEnemyPtr.mHealth" \
        --eval "return table.getn(gTileTable)" --eval "return gTileTable[gBoard:GridGetTile(0, 0)].mLetter" > build/battle.out 2>&1 || { tail -8 build/battle.out; exit 1; }
    if grep -q '^FAIL' build/battle.out; then echo "FAIL: script errors during the battle"; grep '^FAIL' build/battle.out | head -5; exit 1; fi
    for want in "mName => Trojan Spearman" "mPlayerPtr.mHealth => 3" "mEnemyPtr.mHealth => 1" "table.getn(gTileTable) => 16" "mLetter => D"; do
        grep -q "$want" build/battle.out || { echo "FAIL: battle check: expected '$want'"; grep '^eval' build/battle.out; exit 1; }
    done
    grep -E '^(battle start|wrote)' build/battle.out
fi

if [ -f input/main.pak ]; then
    echo "word building checks (selection, removal, clear, dictionary, Attack button):"
    # tiles sit in 50 px cells from (301,309); the word row is centred on x 400 at y 128, 50 px per slot
    BOARD=DSBTUBRRAOJUUTIA
    run() { ./build/battle --board $BOARD --secs 6 --script "$1" > build/battle_input.out 2>&1 || { tail -5 build/battle_input.out; exit 1; }; grep -q '^FAIL' build/battle_input.out && { grep '^FAIL' build/battle_input.out | head -3; exit 1; }; true; }
    expect() { grep -q "$1" build/battle_input.out || { echo "FAIL: word check ($2): expected '$1'"; grep -E '^(word|dict|attack)' build/battle_input.out; exit 1; }; }
    run "click 425 330;wait 0.4;click 325 380;wait 0.4;click 325 330;wait 1.2;word"
    expect "tiles=3 text=BUD valid=1 attack_lit=1" "B, U, D: three tiles added, valid, Attack lit"
    run "click 425 330;wait 0.4;click 325 380;wait 0.4;click 325 330;wait 1.0;click 390 150;wait 0.5;word"
    expect "tiles=1 text=B valid=0 attack_lit=0" "click on the 2nd spelled letter removes it and the tiles after it, Attack dims"
    run "click 425 330;wait 0.4;click 325 380;wait 0.4;click 325 330;wait 1.0;click 340 150;wait 0.5;word"
    expect "tiles=0 text= valid=0 attack_lit=0" "click on the first spelled letter removes all"
    run "click 475 330;wait 0.3;click 425 330;wait 0.3;click 325 330;wait 0.8;word;click 700 200 3;wait 0.5;word"
    expect "tiles=3 text=TBD valid=0 attack_lit=0" "TBD is not in the dictionary: not valid, Attack dim"
    expect "tiles=0 text= valid=0 attack_lit=0" "right-click returns all tiles"
    run "click 325 330;wait 0.3;click 325 380;wait 0.3;click 325 330;wait 0.3;word"
    expect "tiles=2 text=DU valid=0" "a tile already in the word is not added twice (clicking its spelled place removes it instead; clicking the emptied cell does nothing)"
    for k in enter 4 square; do
        run "click 425 330;wait 0.4;click 325 380;wait 0.4;click 325 330;wait 1.0;key $k;key enter;key 4;key square;word"
        [ "$(grep -c '^attack: BUD (3 tiles) submitted' build/battle_input.out)" = 1 ] || { echo "FAIL: $k should submit a valid word once (the other keys during the attack do nothing)"; grep -i attack build/battle_input.out; exit 1; }
    done
    run "click 475 330;wait 0.4;click 425 330;wait 0.4;click 325 330;wait 1.0;key enter;word"
    ! grep -q '^attack:' build/battle_input.out || { echo "FAIL: Attack pressed on an invalid word"; exit 1; }
    BOARD=QAILRRRRRRRRRRRR
    run "click 325 330;wait 0.3;click 375 330;wait 0.3;click 425 330;wait 0.3;click 475 330;wait 1.0;word"
    expect "tiles=4 text=QUAIL valid=1 attack_lit=1" "the Qu tile counts as QU in the dictionary check"
    BOARD=DSBTUBRRAOJUUTIA
    run "dict bud;dict at;dict zzzq;dict QUAIL;dict ab"
    expect "dict: bud => 1" "dictionary: bud"
    expect "dict: at => 0" "dictionary: 2-letter words are not valid (3+ letters)"
    expect "dict: zzzq => 0" "dictionary: a non-word"
    expect "dict: QUAIL => 1" "dictionary: case-insensitive"
    run "key right;key right;key cross;wait 0.5;key down;key cross;wait 0.5;key circle;wait 0.4;word;key triangle;wait 0.4;word"
    expect "tiles=0 text= valid=0 attack_lit=0" "D-pad cursor: cross adds, circle removes the last, triangle clears all"
    run "key right;key cross;key cross;key left;key cross;wait 0.5;word;cursor"
    expect "tiles=3 text=DSB" "D-pad cursor: after each pick it jumps to the nearest tile; left from an emptied row goes to the nearest column's closest tile"
    expect "cursor: 4" "D-pad cursor: after moving left and picking, the tile to the left of the gap"
    run "key right;$(printf 'key cross;%.0s' $(seq 16))wait 0.5;cursor;key circle;cursor;key triangle;wait 0.5;cursor;key down;cursor"
    [ "$(grep '^cursor:' build/battle_input.out | tr '\n' ' ')" = "cursor: -1 cursor: 12 cursor: 12 cursor: 12 " ] || { echo "FAIL: D-pad cursor: hidden on an empty board, back on the returned tile, left alone when the rest return, stays at the bottom edge"; grep '^cursor' build/battle_input.out; exit 1; }
    echo "attack: the original Lua attack path, damage by the readme's tables for 3, 7 and 11 letters and a gem; refill and gravity; 8 turns in a row (tests/attack_test.py)"
    python3 tests/attack_test.py build/battle input/main.pak > build/attack_test.out 2>&1 || { grep -E '^FAIL' build/attack_test.out; tail -1 build/attack_test.out; exit 1; }
    tail -1 build/attack_test.out
    echo "grid cursor rules: gaps, empty rows, last tile, empty board (tests/gridcurtest.c)"
    ./build/gridcurtest > build/gridcurtest.out 2>&1 || { grep -E '^FAIL' build/gridcurtest.out; tail -1 build/gridcurtest.out; exit 1; }
    tail -1 build/gridcurtest.out
    echo "update schedule: 100 Hz over 60 Hz frames, jitter, 59.94 Hz, ms clocks, drops (tests/schedtest.c)"
    ./build/schedtest > build/schedtest.out 2>&1 || { grep -E '^FAIL' build/schedtest.out; tail -1 build/schedtest.out; exit 1; }
    grep -E '^schedtest' build/schedtest.out
    echo "canvas: deferred drawing (record, materialize, replay through a painter) against drawing at once (tests/canvastest.c)"
    ${CANVASTEST:-./build/canvastest} > build/canvastest.out 2>&1 || { grep -E '^FAIL' build/canvastest.out | head; tail -1 build/canvastest.out; exit 1; }
    tail -1 build/canvastest.out
    echo "fast path: C Particle/AnimationClass:Update against the original Lua on random object pairs, every field after every call (tests/fasttest.c)"
    ${FASTTEST:-./build/fasttest} build/extracted > build/fasttest.out 2>&1 || { grep -E '^FAIL' build/fasttest.out | head; tail -1 build/fasttest.out; exit 1; }
    grep -E '^fasttest' build/fasttest.out
    echo "sound: the mixer on the game's files: effects decode, pitch, loop, fade, delay; music streams, crossfades, queues (tests/audiotest.c)"
    ./build/audiotest input/main.pak > build/audiotest.out 2>&1 || { grep -E '^FAIL' build/audiotest.out; tail -1 build/audiotest.out; exit 1; }
    tail -1 build/audiotest.out
    echo "word effects: glow pulse, sparkle cels and fade, Attack glow loop (tests/fxtest.c)"
    ./build/fxtest > build/fxtest.out 2>&1 || { grep -E '^FAIL' build/fxtest.out; tail -1 build/fxtest.out; exit 1; }
    tail -1 build/fxtest.out
    echo "soak: 8000 frames (6 cycles): valid 3- and 11-tile words with glow and sparkles, 12/16-tile rows, every clear; live counts, per-class counts and cost per phase must not grow (tests/soak.c, docs/leaks.md)"
    ./build/soak --frames 8000 --soft --quiet > build/soak.out 2>&1 || { grep -E '^(FAIL|soak|gc)' build/soak.out | head; exit 1; }
    grep -E '^(gc|soak:)' build/soak.out
    echo "word building: selection, removal, clear, dictionary and the Attack button state pass"
fi
