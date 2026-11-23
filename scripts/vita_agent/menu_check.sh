#!/bin/sh
# menu_check.sh - the main menu's screens on the real Vita through vita-agent-use: install and launch the build (as vita_agent_test.sh), then
# T36: tap the Options toolbox (then T37 below), screenshot, the pad (Up Up Cross: Show Letter Values off; Up Up Right: music up), screenshot, Circle (close, saved).
# Results in build/device/menu_*.jpg and build/device/log.txt. Needs `serve` (vita_agent_test.sh starts it) and a paired Vita (docs/vita_agent.md).
set -e
cd "$(dirname "$0")/../.."
VA=${VITA_AGENT:-$HOME/vita-agent-use/vita-agent}
if [ -z "$VITA_AGENT_CONFIG_DIR" ]; then    # the one directory under agent/ that holds a config.json (agent/tools/ holds no config)
    VITA_AGENT_CONFIG_DIR=$(for d in "$(dirname "$VA")"/agent/*/; do [ -f "$d/config.json" ] && echo "${d%/}"; done | head -1); export VITA_AGENT_CONFIG_DIR
fi
OUT=build/device; mkdir -p "$OUT"; rm -f "$OUT"/menu_*.jpg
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
"$VA" screen capture --output "$OUT/menu_1_main.jpg" > /dev/null
# the Options toolbox: game (90,525) -> screen 117 + 90 * 0.9067, 525 * 0.9067
tap() { "$VA" touch swipe --panel front --from "$1" "$2" --to "$1" "$2" --duration-ms 120 --width 960 --height 544 > /dev/null; }
key() { printf '{"events":[{"at_us":0,"buttons":["%s"]},{"at_us":120000,"buttons":[]}]}\n' "$1" > "$OUT/key.json"; "$VA" input submit "$OUT/key.json" > /dev/null; sleep 0.4; }
tap 199 476; sleep 1.5
"$VA" screen capture --output "$OUT/menu_2_options.jpg" > /dev/null
key UP; key UP; key CROSS; key UP; key UP; key RIGHT; sleep 0.5
"$VA" screen capture --output "$OUT/menu_3_changed.jpg" > /dev/null
key CIRCLE; sleep 1
"$VA" screen capture --output "$OUT/menu_4_closed.jpg" > /dev/null
# T37: the boot (game 700,530 -> screen 752,480): Really Quit?, screenshot; Circle (Play!); the boot again, Left, Cross: Quit ("Don't leave me!", the app ends)
tap 752 480; sleep 1.5
"$VA" screen capture --output "$OUT/menu_5_reallyquit.jpg" > /dev/null
key CIRCLE; sleep 1
tap 752 480; sleep 1.5; key LEFT; key CROSS; sleep 1
"$VA" screen capture --output "$OUT/menu_6_quitting.jpg" > /dev/null || true
sleep 4
sleep 5; getlog
grep -E "activated|options:|really quit|quit:|exit" "$OUT/log.txt" | tail -16
echo "menu check: $OUT/menu_1_main.jpg .. menu_4_closed.jpg, $OUT/log.txt"
