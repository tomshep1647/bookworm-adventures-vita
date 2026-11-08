#!/bin/sh
# 1. vmtest: loads every compiled script and runs each main chunk against stub engine objects.
# 2. vmcall: regression checks that call real script functions and VM natives with known results.
# Exit status is non-zero if any script fails to load or run, or any regression check fails.
set -e
cd "$(dirname "$0")/.."
[ -d build/extracted/scripts ] || { echo "Run 'make extract' first (needs input/main.pak)"; exit 2; }
( cd build/extracted && { echo scripts/common.luc; find scripts -name '*.luc' | sort | grep -v '^scripts/common.luc$'; } ) > build/filelist.txt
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
