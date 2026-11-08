#!/bin/bash
# 1. vmtest: loads every compiled script and runs each main chunk against stub engine objects.
# 2. vmcall: regression checks that call real script functions and VM natives with known results.
# Exit status is non-zero if any script fails to load or run, or any regression check fails.
set -e
cd "$(dirname "$0")/.."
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
echo "log checks:"
LOGTMP=build/logtest.tmp; rm -rf "$LOGTMP"
${LOGTEST:-./build/logtest} "$LOGTMP" > build/logtest.out || { grep -E '^FAIL' build/logtest.out; tail -1 build/logtest.out; exit 1; }
tail -1 build/logtest.out
if [ -f input/main.pak ]; then
    # same suites again, reading everything from the pak: results must match the loose-file runs
    echo "resource checks from main.pak:"
    ${RESTEST:-./build/restest} input/main.pak > build/restest-pak.out || { grep -E '^FAIL' build/restest-pak.out | head; exit 1; }
    if ! diff <(grep -vE '^data:' build/restest.out) <(grep -vE '^data:' build/restest-pak.out) > /dev/null; then
        echo "FAIL: restest results differ between loose files and main.pak"; diff build/restest.out build/restest-pak.out | head; exit 1
    fi
    grep -E '^[0-9]+ passed' build/restest-pak.out
    echo "script VM check from main.pak (file list from the pak index):"
    ${VMTESTPAK:-./build/vmtest-pak} input/main.pak - > build/vmtest-pak.out || { tail -5 build/vmtest-pak.out; exit 1; }
    if ! diff <(grep -vE '^data:' build/vmtest.out) <(grep -vE '^data:' build/vmtest-pak.out) > /dev/null; then
        echo "FAIL: vmtest results differ between loose files and main.pak"; diff build/vmtest.out build/vmtest-pak.out | head; exit 1
    fi
    grep -E '^files=' build/vmtest-pak.out
fi
