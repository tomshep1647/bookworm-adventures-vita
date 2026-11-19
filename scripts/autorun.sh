#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
git status --porcelain --untracked-files=no | grep -q . && { echo "Tracked files have changes; commit or stash first."; exit 1; }
BR=${1:-auto/$(date +%m%d-%H%M)}
git switch -c "$BR"
rm -f NEEDS_HUMAN.md
PROMPT="Read CLAUDE.md and TASKS.md. Work through the tasks in order. After each task run make test, make test-gc and make vita, run it on the Vita with scripts/vita_agent_test.sh, then commit. If blocked, write NEEDS_HUMAN.md and stop."
LOG=build/autorun/$(date +%m%d-%H%M).log
claude -p "$PROMPT" --model sonnet --permission-mode acceptEdits \
  --allowedTools "Bash,Read,Write,Edit" --max-turns "${MAX_TURNS:-150}" 2>&1 | tee "$LOG"
echo "---- commits on $BR ----"; git log --oneline -15
[ -f NEEDS_HUMAN.md ] && { echo "---- NEEDS_HUMAN ----"; cat NEEDS_HUMAN.md; }
