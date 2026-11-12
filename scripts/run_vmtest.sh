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
    ./build/battle --secs 3 --png build/battle.png \
        --eval "return gBattleEngine.mEnemyPtr.mName" --eval "return gBattleEngine.mPlayerPtr.mHealth" --eval "return gBattleEngine.mEnemyPtr.mHealth" \
        --eval "return table.getn(gTileTable)" --eval "return gTileTable[gBoard:GridGetTile(0, 0)].mLetter" > build/battle.out 2>&1 || { tail -8 build/battle.out; exit 1; }
    if grep -q '^FAIL' build/battle.out; then echo "FAIL: script errors during the battle"; grep '^FAIL' build/battle.out | head -5; exit 1; fi
    for want in "mName => Trojan Spearman" "mPlayerPtr.mHealth => 3" "mEnemyPtr.mHealth => 1" "table.getn(gTileTable) => 16" "mLetter => D"; do
        grep -q "$want" build/battle.out || { echo "FAIL: battle check: expected '$want'"; grep '^eval' build/battle.out; exit 1; }
    done
    grep -E '^(battle start|wrote)' build/battle.out
fi
