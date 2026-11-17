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
- **Buffered mode (menu loop and battle, since the f44779c log):** lines collect in a 32 KB buffer; every 5 s `log_tick` hands the buffer to a writer thread
  (`applog_writer`, priority below the main thread, woken by a semaphore) that does the same open/append/close and size check. The f44779c log showed timer
  flushes on the main thread growing from 7 to 19 ms with the file size (FAT append walks the cluster chain on every open); the frame now pays only for a
  memcpy. Error lines, scene changes and exit still wait until the write has landed. The file is not kept open: a crash must not leave a stale directory size.
  Flush reports end in "(background thread)". `tests/logtest.c` checks a 200 ms write costs the caller under 20 ms (PC; TSan-clean). Not run on the Vita yet.
- **Battle stat lines (menuapp.c):** the first frame, six 60-frame windows (the profile, gc and texture reports hang off them), then one window per 10 s for
  the whole battle (the f44779c build stopped after 24 windows, ~86 s into the log). While a valid word is on screen there is an extra `valid word ...` line per
  60 frames (and when the word changes or goes): update ms per frame and per update, and the particle/animation updates run in C vs Lua in those frames.
  The dictionary is decoded during the battle preload (`dictionary: ... in N ms`), not at the first 3-letter word (a 0.4 s freeze in the f44779c log).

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

## Texture memory (why cdram free goes from 114,688 KB to 0)
Source read: SDL2 branch, `src/render/vitagxm/SDL_render_vita_gxm_memory.c` and `..._tools.c` (fetched from libsdl-org/SDL; the
installed `libSDL2.a` has the same functions `gxm_init`, `create_gxm_texture`). Not run on the device yet.
- **Yes, SDL reserves a pool, and it is all of CDRAM.** On the first texture it calls `sceKernelGetFreeMemorySize`, rounds
  `size_cdram` to 256 KB and allocates one block `gpu_texture_pool` of that size (minus 256 KB if rounding went over), maps it
  into GXM and manages it with an mspace. That is the drop to 0. No hint or size setting exists (only `SDL_HINT_VITA_TOUCH_MOUSE_DEVICE`
  is Vita-specific); the pool size is fixed by whatever CDRAM is free then.
- **What is taken before the pool:** only the 3 display buffers (4 x 960 x 544 B, 256 KB aligned = 2 MB each, 6 MB; CDRAM). The ring buffers, depth/stencil,
  patcher and vertex pools are `USER_RW_UNCACHE` main memory, not CDRAM. So the pool is about 114,688 - 6,144 = **108,544 KB (106 MB)**, estimated.
  Our 800x600 canvas target (1.9 MB) is inside it.
- **When the pool is full** `create_gxm_texture` logs `CDRAM texture allocation failed` and takes a separate `USER_RW_UNCACHE` block
  per texture (counts against the app's main memory, not CDRAM); `SDL_CreateTexture` only fails if that fails too.
  Textures are 4 bytes/pixel (ABGR8888), width rounded up to 8.
- **Budget:** `TEX_BUDGET` (src/vita/menuapp.c) is now **64 MB** (was 24): about 60% of the estimated pool, leaving room
  for the canvas, label textures and mspace fragmentation. The menu needs ~9 MB. This number is derived from the source, not measured.
- **Why the log said 64 MB:** `TEX_BUDGET` was raised from 24 to 64 MB by us (commit "GPU drawing", from the source reading above); the log just
  prints that constant. It was never measured. It is a guess of 60% of an estimated 106 MB pool.
- **Probe (hold R at launch, `src/vita/texprobe.c`), rewritten:** pass 1 creates 4 MB textures (1024x1024 ABGR, up to 100) until `SDL_CreateTexture`
  fails, logging free memory every 8 textures, the texture where SDL logs the CDRAM fallback, and `PASS1 RESULT n x 4 MB = t MB created; p MB in SDL's CDRAM pool`.
  It frees them (logs the time), then pass 2 recreates the same count and logs per texture the creation time and the time of one 4 MB `SDL_UpdateTexture`
  (`pass 2 #k create .. us, upload .. us`), then `PASS2 RESULT` (avg/worst). Output: `ux0:data/bookworm/log.txt`; the app exits afterwards.
- **Battle budget rule (not yet measured on the device):** take the pool size p from `PASS1 RESULT`; budget = 60% of p (menu and battle scenes never coexist,
  the painter destroys the old scene's textures). Until the owner's log arrives the battle code must use the 64 MB figure only as a placeholder.
  If the fallback is what lets creation continue past the pool, count only p, since fallback textures use main memory shared with the Lua heap.
  Measured numbers: _pending the owner's log_.
