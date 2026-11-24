#!/bin/sh
# tome_check.sh - T45: the Tome of Knowledge on the real Vita through vita-agent-use. Installs and launches the build (as menu_check.sh), taps the tome
# on the main menu, screenshots, the pad (Down Down: the list; Right: a page on), screenshots, Circle (back to the menu), screenshot.
# The menu opens the tome only when the profile has UnlockedBestiary. Results in build/device/tome_*.jpg and build/device/log.txt.
set -e
cd "$(dirname "$0")/../.."
VA=${VITA_AGENT:-$HOME/vita-agent-use/vita-agent}
if [ -z "$VITA_AGENT_CONFIG_DIR" ]; then
    VITA_AGENT_CONFIG_DIR=$(for d in "$(dirname "$VA")"/agent/*/; do [ -f "$d/config.json" ] && echo "${d%/}"; done | head -1); export VITA_AGENT_CONFIG_DIR
fi
OUT=build/device; mkdir -p "$OUT"; rm -f "$OUT"/tome_*.jpg
make vita
"$VA" serve > "$OUT/serve.log" 2>&1 &
sleep 3
getlog() { t="$OUT/log.txt.dl$$.$(date +%s%N)"; "$VA" fs download ux0:data/bookworm/log.txt "$t" --live > /dev/null 2>&1 && mv -f "$t" "$OUT/log.txt"; rm -f "$t"; }
"$VA" app close BKWM00001 > /dev/null 2>&1 || true
"$VA" run start scripts/vita_agent/run_boot.json --yes > "$OUT/run_start.json" || { cat "$OUT/run_start.json"; exit 1; }
phase() { "$VA" run status > "$OUT/run_status.json"; python3 -c "import json,sys; d=json.load(open(sys.argv[1])); r=d.get('result', d); print((r or {}).get('phase', 'none'))" "$OUT/run_status.json"; }
while :; do p=$(phase); case "$p" in completed|failed|cancelled|connection_lost|none) break;; esac; sleep 2; done
[ "$p" = completed ] || { echo "run ended '$p': $OUT/run_status.json"; exit 1; }
sleep 2
tap() { "$VA" touch swipe --panel front --from "$1" "$2" --to "$1" "$2" --duration-ms 120 --width 960 --height 544 > /dev/null; }
key() { printf '{"events":[{"at_us":0,"buttons":["%s"]},{"at_us":120000,"buttons":[]}]}\n' "$1" > "$OUT/key.json"; "$VA" input submit "$OUT/key.json" > /dev/null; sleep 0.4; }
"$VA" screen capture --output "$OUT/tome_1_main.jpg" > /dev/null
# the tome: game (400,500) -> screen 117 + 400 * 0.9067, 500 * 0.9067
tap 480 453; sleep 3
"$VA" screen capture --output "$OUT/tome_2_open.jpg" > /dev/null
key DOWN; key DOWN; sleep 1
"$VA" screen capture --output "$OUT/tome_3_down2.jpg" > /dev/null
key RIGHT; sleep 1
"$VA" screen capture --output "$OUT/tome_4_page.jpg" > /dev/null
key CIRCLE; sleep 1.5
"$VA" screen capture --output "$OUT/tome_5_closed.jpg" > /dev/null
sleep 2; getlog
grep -E "activated|tome|FAIL|missing" "$OUT/log.txt" | tail -16
echo "tome check: $OUT/tome_1_main.jpg .. tome_5_closed.jpg, $OUT/log.txt"
