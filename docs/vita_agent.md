# Driving the Vita from the PC: vita-agent-use

[vita-agent-use](https://github.com/shoui520/vita-agent-use) (GPL-3.0, one maintainer, no releases, first commits October 2026) lets the PC install our VPK, launch it,
press buttons, take screenshots, download `ux0:data/bookworm/log.txt` while the game runs, and catch crash dumps. It is **not part of this repo**: it lives in
`~/vita-agent-use` (clone of commit ae140b9) and is built there. Nothing from it is committed here.

**Status (2026-11-19): installed on the owner's Vita (3.65) and paired.** Checked from the PC: system snapshot, app list, launching BKWM00001, live log download,
screenshots. **pngshot conflicts with it:** with `ur0:tai/pngshot.suprx` loaded every capture failed at the JPEG encode step; with that line commented out captures work.
`scripts/vita_agent_test.sh` ran end to end on 2026-11-19 (build 41442db): built, installed, launched, entered the battle, two screenshots and the log in
`build/device/`.

## What was done on the PC
- Cloned to `~/vita-agent-use`; Mbed TLS 3.6.7 source in `~/vita-agent-use-deps/`.
- VitaSDK packages added with vdpm: `libk`, `taihen`, `zlib` (the plugins link them; our game does not).
- Built `~/vita-agent-use/build-vita/`: `vita_agent_kernel.skprx` (25 KB), `vita_agent_loader.suprx` (9 KB), `vita_agent_shell.suprx` (313 KB).
  One local fix, visible as `git diff` in that clone: `src/local_elf_pad.c` (4 KB of read-only padding in the Shell runtime). With our VitaSDK 2026.08 the runtime's code ended
  0x6f8 bytes before its data segment and `vita-elf-create` needs 0xd7c bytes there ("segment 1 overlaps"); the padding moves the data segment to the next 64 KB boundary.
- PC client: `~/vita-agent-use/vita-agent` (Python 3.14; `cryptography` 46.0.5 was already installed). `vita-agent --help` runs.

## Before installing: three checks (you, on the Vita)
1. **Firmware must be 3.65** (Settings > System > System Information). The Shell runtime is linked against 3.65-only system functions. On another firmware do not install it.
2. **Which `config.txt` is active.** taiHEN reads `ux0:tai/config.txt` if it exists, else `ur0:tai/config.txt`. With an SD2Vita, `ux0` is the SD card. The two lines go into the active one.
3. **Remove Vitacompanion** if it is installed (it blocks setup). BGFTP, catlog, kvdb, psp2shell and vdbtcp are not recommended alongside. NoSleep and NoLockScreen are recommended.

## Install (you, on the Vita)
1. Back up `ur0:tai/` and `ux0:tai/` (if present) to the PC with VitaShell's FTP (Select in VitaShell, port 1337).
2. Copy the three files from `~/vita-agent-use/build-vita/` to `ur0:tai/` (the loader always loads the runtime from `ur0:tai/vita_agent_shell.suprx`).
3. Add to the **active** config.txt, keeping everything else:
   ```
   *KERNEL
   ur0:tai/vita_agent_kernel.skprx

   *main
   ur0:tai/vita_agent_loader.suprx
   ```
   (Append the path under the existing `*KERNEL` and `*main` headers if they are there already; do not create a second header.)
4. Reboot. The loader waits 2 s after the Shell starts, then loads the runtime, and writes `ur0:data/vita-agent-use/loader.log`. If the runtime fails to load, the Shell still boots.
5. **If the Vita does not boot normally:** hold **L** while it starts (taiHEN then loads no plugins), restore the backed-up config.txt with VitaShell, reboot.
6. Note the Vita's IP (Settings > Network > Wi-Fi Settings, or VitaShell's FTP screen).

**Uninstall** (not documented upstream): remove the two lines, delete the three files from `ur0:tai/`, reboot. `ur0:data/vita-agent-use/` holds the pairing and audit log; delete it
only to forget the PC. Uploads leave staged copies in `ux0:data/vita-agent-use/transactions/` that only you can delete (VitaShell or FTP).

## Pair (you, on the PC, once)
```sh
cd ~/vita-agent-use
./vita-agent bootstrap                # a terminal UI: config directory, the Vita's IP, a name; reads config.txt over VitaShell FTP, writes nothing to the Vita
export VITA_AGENT_CONFIG_DIR=...      # the directory bootstrap chose; scripts/vita_agent_test.sh finds it by itself when it is the only one under agent/.
                                      # Never rename it after pairing: pc/pairing.json and pc/credentials.json hold absolute paths into it
./vita-agent session pair             # then press OK on the Vita
./vita-agent system snapshot          # check: firmware, free space, foreground app
```
WSL2 must reach the Vita on TCP 8847 and 8848 and UDP 8846 (outgoing from WSL is normally allowed).

## Using it for development
**The loop (`scripts/vita_agent_test.sh`, first run passed 2026-11-19):** `make vita` -> start `serve` -> `run start scripts/vita_agent/run_boot.json --yes` (installs
`build/vita/bookworm-test.vpk`, launches BKWM00001, waits for `menu loop: start` in our log, leaves the game running) -> screenshot of the menu -> Cross (Adventure is the
default focus) -> waits for `battle 4/4: ready` -> 15 s -> screenshot of the battle -> downloads the log with `--live`. Everything lands in `build/device/` (git-ignored).

**Single commands worth knowing:**
| task | command |
|---|---|
| screenshot (960x544 JPEG) | `./vita-agent screen capture --output shot.jpg` |
| our log while the game runs | `./vita-agent fs download ux0:data/bookworm/log.txt log.txt --live` |
| press buttons | `./vita-agent input submit seq.json` (`{"events":[{"at_us":0,"buttons":["CROSS"]},{"at_us":150000,"buttons":[]}]}`) |
| tap the screen | input JSON with touch contacts (formats.md); `touch swipe --panel front --from X Y --to X Y --duration-ms 200` for drags |
| install / launch / close | `app install ux0:path.vpk --yes`, `app launch BKWM00001`, `app close BKWM00001` |
| CPU, FPS, memory | `./vita-agent server performance-start --seconds 60` (pushed events, needs `serve`) |
| crashes | keep `serve` running: `coredump.saving/complete` events with the dump path; `docs/vita-coredump` in that repo parses them |

**How results are labelled here:** a result from this tool is "ran on the Vita (driven by the agent)". It does not replace your own checks of what the game looks and sounds like.

**Safety limits (from its documentation):** PS + SELECT stops the agent at once. Pairing, write access outside ordinary paths and any config.txt change need your OK on the Vita;
the agent cannot press it. System partitions and the core plugins (HENkaku, YAMT, storagemgr) cannot be changed through it.

**Not automated yet (ideas):** spelling a word needs the board's letters. Two options: read them from a screenshot, or (simpler) a debug key in our app that logs the board
(`eng_battle_board`) so a script can pick a word and send the D-pad presses, like `tests/attack_test.py` does on the PC.

## Shortcuts for device runs (T15)
The agent plays slowly and badly, and the turns themselves are known to work, so runs can skip ahead:
- `scripts/vita_agent_test.sh --start C:E ...` uploads `ux0:data/bookworm/debug_start.txt` ("C:E") before launching; the game reads it before its battle and
  starts chapter C at enemy E (the scripts' own resume: the profile's CurrentStage with InGame = true), then the script deletes the file. Each upload leaves a
  small staged copy in `ux0:data/vita-agent-use/transactions/` that only the owner can delete. PC: `build/battle --start C:E`.
- `--quick`: before each word, Select (debug mode), Circle (the enemy to a quarter heart), Select: every word kills.
- Example, the boss and the chapter's end, the map and chapter 2: `scripts/vita_agent_test.sh --chapter --start 1:6 --quick --turns 4`.
