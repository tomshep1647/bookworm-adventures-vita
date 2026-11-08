# Vita build

`make vita` -> `build/vita/bookworm-test.vpk` (title id BKWM00001, "Bookworm Vita Test"). Toolchain: VitaSDK 2026.08 in
`~/vitasdk` (override with `VITASDK=`). Uses only the SDK's own stubs (SceDisplay, SceCtrl, SceSysmem, SceLibKernel), so
no vdpm packages are needed yet. The VPK contains only `eboot.bin` and `sce_sys/param.sfo`: no game data.

## Test screen (src/vita)
- `main.c` (Vita only): two 960x544 CDRAM framebuffers (A8B8G8R8), a RAM frame that is copied in and flipped on vblank,
  digital pad input, 1 MiB main thread stack (`sceUserMainThreadStackSize`; the VM recurses in C).
- `swfb.c` / `viewer.c` (portable): software drawing, 8x8 PSPSDK debug font (included from the SDK samples at build
  time, `font8x8.c`), the image viewer. `make vita-preview` renders the same screen on PC to `build/vita-preview.ppm`.
- Data: `ux0:data/bookworm/main.pak` (the game's own pak, read in place, see docs/resources.md). Without a pak the
  extracted files in the same folder are used. Log: `ux0:data/bookworm/log.txt` (stdout+stderr).
- Triangle runs `tests/vmtest.c` on the device (compiled in as `vmtest_main`, with `-DVMTEST_PAK`). With a pak the
  script list comes from the pak index; with loose files it needs `ux0:data/bookworm/filelist.txt` (`build/filelist.txt`).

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
- `sdl2` (no dependencies): would let `src/gfx/gfx_sdl.c` run unchanged on the Vita (GXM renderer, no libshacccg).
- `libogg libvorbis` for OGG music/sounds, unless we use stb_vorbis (header-only).
- `vitaGL` (+ libmathneon, vitaShaRK, taihen, SceShaccCgExt; pulled automatically) or `sdl2_vitagl` only if we
  choose OpenGL rendering. No OpenJPEG package exists: JPEG 2000 needs offline conversion or vendoring.
