#!/bin/sh
# Loads every compiled script and runs each main chunk against stub engine objects.
# Exit status is non-zero if any script fails to LOAD (a regression in the loader/format code).
set -e
cd "$(dirname "$0")/.."
[ -d build/extracted/scripts ] || { echo "Run 'make extract' first (needs input/main.pak)"; exit 2; }
( cd build/extracted && { echo scripts/common.luc; find scripts -name '*.luc' | sort | grep -v '^scripts/common.luc$'; } ) > build/filelist.txt
./build/vmtest build/extracted build/filelist.txt | tee build/vmtest.out
grep -q 'LOAD FAIL' build/vmtest.out && { echo "FAIL: some scripts did not load"; exit 1; }
echo "functional spot checks:"; ./build/vmcall build/extracted | head -20
