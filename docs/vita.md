# Vita build

`make vita` -> `build/vita/bookworm-test.vpk` (title id BKWM00001, "Bookworm Vita Test"). Toolchain: VitaSDK 2026.08 in
`~/vitasdk` (override with `VITASDK=`). Uses only the SDK's own stubs (SceDisplay, SceCtrl, SceSysmem, SceLibKernel), so
no vdpm packages are needed yet. The VPK contains only `eboot.bin` and `sce_sys/param.sfo`: no game data.

## Menu mode (default) and test screen (src/vita)
The app starts in the main menu (docs/mainmenu.md, Step 5 and 6 results), drawn on the GPU through SDL2 (`vdpm install sdl2`); hold L at launch for the test screen below (software framebuffer, no SDL). The menu needs
`main.pak` and the `overlay/` folder in `ux0:data/bookworm/` (the JPEG 2000 menu images come from the overlay).

## Test screen (src/vita)
- `main.c` (Vita only): two 960x544 CDRAM framebuffers (A8B8G8R8), a RAM frame that is copied in and flipped on vblank,
  digital pad input, 1 MiB main thread stack (`sceUserMainThreadStackSize`; the VM recurses in C).
- `swfb.c` / `viewer.c` (portable): software drawing, 8x8 PSPSDK debug font (included from the SDK samples at build
  time, `font8x8.c`), the image viewer. `make vita-preview` renders the same screen on PC to `build/vita-preview.ppm`.
- Data: `ux0:data/bookworm/main.pak` (the game's own pak, read in place, see docs/resources.md). Without a pak the
  extracted files in the same folder are used. Optional `ux0:data/bookworm/overlay/`: the contents of
  `build/overlay/` from `make overlay` (42 PNGs converted from the pak's JPEG 2000 files), read before the pak.
  Log: `ux0:data/bookworm/log.txt` (see Log below).
- Triangle runs `tests/vmtest.c` on the device (compiled in as `vmtest_main`, with `-DVMTEST_PAK`), then a GC
  churn phase of 2000 `DupTable` copies (docs/gc.md); the log gets `gc:` and `gc churn:` lines with times.
- Every image shown is logged with read and decode time in ms and the files used (`overlay:`/`pak:` prefix). With a pak the
  script list comes from the pak index; with loose files it needs `ux0:data/bookworm/filelist.txt` (`build/filelist.txt`).

## Log (src/vita/applog.c)
Every line is its own `sceIoOpen(WRONLY|CREAT|APPEND)` / `sceIoWrite` / `sceIoClose`, timestamped in seconds since start.
The first line uses `TRUNC` instead of `APPEND`, so each launch starts a new log. Nothing goes through newlib stdio,
and only one handle is ever open. After every line, `sceIoGetstat` must report the number of bytes written so far.
The on-screen line shows "log <path> OK (n lines, n bytes)" in green, or "FAILED: <first error>" in red.
If writes fail and a later one succeeds, the log gets a note saying how many lines were lost.
The VM check's report (`vmtest_main`) goes through `log_printf` (`-DVMTEST_LOG`). Not captured: the VM's
`fprintf(stderr)` just before `abort()` on out-of-memory, and Lua `print`. Both go to newlib's stdout/stderr.
PC test: `tests/logtest.c` (same code, stdio backend).

**Why build 1d2d405 left a 0-byte log** (owner report: images shown, VM check OK, `log.txt` 0 bytes after a clean quit,
twice). Device behaviour is not confirmed; only the analysis is.
- The old code called `freopen(log, "w", stdout)` + `setvbuf(_IONBF)`, then `freopen(log, "a", stderr)`.
- Every report used `printf`. The path and folder were right, and the folder is writable: the file was created.
- Disassembly of VitaSDK's libc.a (`_fcntl2sony`, `_write_r`) shows the flag translation (w -> WRONLY|CREAT|TRUNC,
  a -> WRONLY|CREAT|APPEND) and the `sceIoWrite` path are correct.
- So the file was created and truncated, and then the writes were lost. That leaves the code's own risks:
  - two write handles on the same file at once;
  - the stdout handle was never closed (`sceKernelExitProcess` skips stdio cleanup);
  - `setvbuf` was unchecked, and buffered output would never be flushed.
- Which of these the Vita's FAT/exFAT driver actually trips on is TODO(verify), but the new logger has none of them.

## Portability checks done (PC, not device)
- VM + resource layer compile with arm-vita-eabi-gcc 15.2 `-Wall -Wextra`: no warnings.
- `char` is unsigned on ARM: the whole suite passes on PC built with `-funsigned-char`.
- Unaligned access: the bytecode loader reads ints/doubles with memcpy (ARM faults on unaligned VLDR).
- 32-bit: `long` GC accounting is fine below 2 GB; the pointer hash shifts by 4, slightly fewer distinct bits on
  32-bit (performance only).
- Case-insensitive paths: the VM's own fallback is off on Vita (`!__vita__`); ux0 is case-insensitive. fs.c's index
  only builds on a miss.
- Not verified on the device: anything. Run results come from the owner.

## vdpm packages for later steps (not installed, not needed for this VPK)
- `sdl2`: installed since step 6; `src/gfx/gfx_sdl.c` runs unchanged on PC and Vita (GXM renderer, no libshacccg).
- `libogg libvorbis` for OGG music/sounds, unless we use stb_vorbis (header-only).
- `vitaGL` (+ libmathneon, vitaShaRK, taihen, SceShaccCgExt; pulled automatically) or `sdl2_vitagl` only if we
  choose OpenGL rendering. No OpenJPEG package exists: JPEG 2000 needs offline conversion or vendoring.
