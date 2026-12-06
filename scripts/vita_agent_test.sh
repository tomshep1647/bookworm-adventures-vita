#!/bin/sh
# vita_agent_test.sh - build, install and start the game on the real Vita through vita-agent-use (~/vita-agent-use), enter the battle,
# then collect a screenshot and the log. Needs a paired Vita (see docs/vita_agent.md) and VITA_AGENT_CONFIG_DIR set.
# First run passed on the owner's Vita on 2026-11-19 (build 41442db). Results go to build/device/ (git-ignored). Leaves `serve` running.
set -e
cd "$(dirname "$0")/.."
VA=${VITA_AGENT:-$HOME/vita-agent-use/vita-agent}
# the client's config: $VITA_AGENT_CONFIG_DIR, or else the one directory under ~/vita-agent-use/agent/ that holds a config.json (bootstrap lets you name it;
# the owner's is agent/vita-agent-us/). Do not rename that directory: the pairing files store absolute paths into it.
if [ -z "$VITA_AGENT_CONFIG_DIR" ] && [ ! -f "$(dirname "$VA")/agent/vita-agent-use/config.json" ]; then
    found=$(ls -d "$(dirname "$VA")"/agent/*/ 2>/dev/null | while read -r d; do [ -f "$d/config.json" ] && echo "${d%/}"; done)
    [ "$(printf '%s\n' "$found" | grep -c .)" = 1 ] || { echo "no vita-agent config (or several): run bootstrap or set VITA_AGENT_CONFIG_DIR"; exit 2; }
    export VITA_AGENT_CONFIG_DIR="$found"; echo "vita-agent config: $found"
fi
OUT=build/device; mkdir -p "$OUT"; rm -f "$OUT"/attack_*.jpg "$OUT"/stage_*.jpg "$OUT"/word_*.jpg
make vita
# runs need the persistent server (crash dumps, log watches and runs live there); it prints already_running if one is up
"$VA" serve > "$OUT/serve.log" 2>&1 &
sleep 3
# T15: --start CHAPTER:ENEMY (e.g. 1:6 = chapter 1's boss): a debug start file the game reads before its battle; deleted once the battle is up
START=""; GEM=""; HEARTS=""; prev=""; for a in "$@"; do [ "$prev" = "--start" ] && START="$a"; [ "$prev" = "--gem" ] && GEM="$a"; [ "$prev" = "--hearts" ] && HEARTS="$a"; prev="$a"; done   # T51: --gem NAME: every tile that gem
# T43: --minigame and --fresh-profile start from a new profile (the owner: the Vita's save is disposable, 2026-11-25); a mini-game's saved progress (used tiles,
# the clock, hints seen) would otherwise carry into the next run. The game is closed first so it cannot write the old profile back.
case " $* " in *" --minigame "*|*" --fresh-profile "*|*" --hut "*)
    "$VA" app close BKWM00001 > /dev/null 2>&1 || true; sleep 2
    "$VA" fs trash ux0:data/bookworm/profile.dat --yes > /dev/null 2>&1 && echo "profile: a fresh one (the old went to the trash)" || true;;
esac
# a debug start rewrites the profile (it reopens its chapter: CompletedChapters loses that chapter and every later one; 2026-12-06 it cost the owner's
# Book 1 chapters 5-10). Unless the run starts from a fresh profile, the owner's profile is saved first and put back when the script ends.
case " $* " in *" --fresh-profile "*|*" --minigame "*|*" --hut "*) ;; *)
    if [ -n "$START" ]; then
        "$VA" app close BKWM00001 > /dev/null 2>&1 || true; sleep 2
        rm -f "$OUT/profile_before_start.dat"
        if "$VA" fs download ux0:data/bookworm/profile.dat "$OUT/profile_before_start.dat" > /dev/null 2>&1 && [ -s "$OUT/profile_before_start.dat" ]; then
            cp "$OUT/profile_before_start.dat" "$OUT/profile_before_start_$(date +%Y%m%d_%H%M%S).dat"
            restore_profile() {
                "$VA" app close BKWM00001 > /dev/null 2>&1 || true; sleep 2
                "$VA" fs upload "$OUT/profile_before_start.dat" ux0:data/bookworm/profile.dat --overwrite --yes --transfer-state "$OUT/profile_restore_$$_$(date +%s%N).json" > /dev/null 2>&1 \
                    && echo "profile: the owner's profile put back (it was saved before the debug start)" || echo "profile: PUT BACK FAILED: copy $OUT/profile_before_start.dat by hand"
            }
            trap restore_profile EXIT
            echo "profile: saved before the debug start ($OUT/profile_before_start.dat)"
        else echo "profile: could not save it before the debug start: stopping (no --start on an unsaved profile)"; exit 1; fi
    fi;;
esac
if [ -n "$START" ]; then
    # a unique second line: vita-agent treats an upload with the same bytes as an earlier finished transfer as done ("recover", nothing written), and every
    # run deletes the file at the end, so a repeated --start silently did nothing (2026-11-22). The game reads only "C:E" from the first line.
    printf '%s\n# %s\n' "$START" "$(date +%s.%N)" > "$OUT/debug_start.txt"
    [ -n "$GEM" ] && echo "gem=$GEM" >> "$OUT/debug_start.txt"
    [ -n "$HEARTS" ] && echo "hearts=$HEARTS" >> "$OUT/debug_start.txt"   # Lex at N hearts (a late chapter on a level-1 Lex)
    # its own transfer state per attempt: an upload cut off (the PC shut down, 2026-11-23) left the default state file "unfinished", and every later
    # upload of this path was refused ("Transfer state does not match this source")
    ok=""   # retried: right after `serve` starts, the first upload can fail (2026-11-22: a --start 6:1 run silently played chapter 3)
    for t in 1 2 3 4; do
        if "$VA" fs upload "$OUT/debug_start.txt" ux0:data/bookworm/debug_start.txt --overwrite --yes --transfer-state "$OUT/debug_upload_$$_$t.json" > "$OUT/debug_upload.txt" 2>&1; then ok=1; break; fi
        sleep 3
    done
    [ -n "$ok" ] || { echo "debug start: upload FAILED (see $OUT/debug_upload.txt)"; exit 1; }
    echo "debug start: $START uploaded"
fi
# the game's log, always into a new local file first (a --live download onto an existing file resumes stale data after the game restarted: 2026-11-22)
getlog() { t="$OUT/log.txt.dl$$.$(date +%s%N)"; "$VA" fs download ux0:data/bookworm/log.txt "$t" --live > /dev/null 2>&1 && mv -f "$t" "$OUT/log.txt"; rm -f "$t"; }
rm -f "$OUT/log.txt"
# 0. close the game if a previous run left it running: installing over a running app fails (native_result 0x80010013, 2026-11-22)
"$VA" app close BKWM00001 > /dev/null 2>&1 || true
# 1. install the VPK, launch it and wait until the menu loop is up (the run leaves the app running)
"$VA" run start scripts/vita_agent/run_boot.json --yes > "$OUT/run_start.json"
phase() { "$VA" run status > "$OUT/run_status.json"; python3 -c "import json,sys; d=json.load(open(sys.argv[1])); r=d.get('result', d); print((r or {}).get('phase', 'none'))" "$OUT/run_status.json"; }
while :; do p=$(phase); case "$p" in completed|failed|cancelled|connection_lost|none) break;; esac; sleep 2; done
[ "$p" = completed ] || { echo "run ended '$p': $OUT/run_status.json"; exit 1; }
"$VA" screen capture --output "$OUT/menu.jpg" > /dev/null 2>&1 || echo "screenshot failed (menu.jpg): the run goes on"
# T43: --hut: the mini-games menu instead of a battle (scripts/vita_agent/hut_run.py), then stop
case " $* " in *" --hut "*)
    PYTHONPATH=scripts/vita_agent python3 scripts/vita_agent/hut_run.py || echo "hut run did not finish: see $OUT/battle_run.txt"
    cat "$OUT/battle_run.txt"; getlog; exit 0;;
esac
# 2. Cross on the menu's default focus (Adventure) starts the first battle; wait for it (the battle logs 'battle 4/4: ready')
# the main menu is touch only (the owner, 2026-11-25): a tap on the Adventure building (game 220,290 -> the Vita's 1920x1088 touch panel)
tapjson="$OUT/tap_adventure.json"
getlog   # Options "Widescreen": taps follow the canvas (battle_run.to_panel reads the log's 'display: widescreen' line)
python3 -c "import json,sys; sys.path.insert(0,'scripts/vita_agent'); import battle_run as br; x,y=br.to_panel(220,290); json.dump({'events':[{'at_us':0,'front':[{'id':1,'x':x,'y':y,'force':128}]},{'at_us':120000,'front':[]}],'duration_us':300000},open(sys.argv[1],'w'))" "$tapjson"
"$VA" input submit "$tapjson" > /dev/null
sleep 6; getlog
grep -q "activated adventure" "$OUT/log.txt" || { echo "menu: tap again (no 'activated adventure' yet)"; "$VA" input submit "$tapjson" > /dev/null; }
for i in 1 2 3 4 5 6; do "$VA" screen capture --output "$OUT/curtain_0$i.jpg" > /dev/null 2>&1 || true; sleep 0.3; done   # the curtain closing over the menu, then the loading screen
for i in $(seq 1 60); do
    getlog
    grep -q "battle 4/4: ready" "$OUT/log.txt" && break; sleep 2
done
grep -q "battle 4/4: ready" "$OUT/log.txt" || { echo "the battle did not start within 2 minutes (see $OUT/log.txt, $OUT/curtain_*.jpg)"; [ -n "$START" ] && "$VA" fs trash ux0:data/bookworm/debug_start.txt --yes > /dev/null; exit 1; }
[ -n "$START" ] && "$VA" fs trash ux0:data/bookworm/debug_start.txt --yes > /dev/null && echo "debug start: file deleted"
sleep 15                                                    # 10 s of battle stats, one timer flush (5 s)
"$VA" screen capture --output "$OUT/battle.jpg" > /dev/null 2>&1 || echo "screenshot failed (battle.jpg): the run goes on"
getlog
# 3. play: spell the best word on the board, attack, screenshots of the attack; until the enemy dies, then screenshots of the stage change
python3 scripts/vita_agent/battle_run.py "$@" || echo "battle run did not finish: see $OUT/battle_run.txt"
echo "device run: $OUT/menu.jpg, $OUT/battle.jpg, $OUT/attack_*.jpg, $OUT/stage_*.jpg, $OUT/battle_run.txt, $OUT/log.txt"
grep -E "MISSING native|FAIL|battle ticks:" "$OUT/log.txt" | tail -5
