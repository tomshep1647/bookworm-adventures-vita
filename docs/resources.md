# Resource layer (src/res, src/gfx)

## properties/resources.xml
SexyAppFramework `ResourceManifest`: `<Resources id=GROUP>` groups holding `<SetDefaults path= idprefix=>`, then
`<Image>`, `<Sound>`, `<Font>` with `id` and `path` (and `cols`, `rows`, `volume`). Full id = idprefix + id, path =
default path + path. Verified in this pak (tests/restest.c):
- 9 groups, 370 images, 105 sounds, 10 fonts, no other resource types; ids unique.
- Paths use `/`, `\` and even `\\` (`images\\mainmenu`), and `..` (`images/hof` + `../button_mainmenu`). `fs_normpath`
  handles all of these.
- Every group has its own SetDefaults before its first resource (checked once with awk), so carry-over vs reset
  between groups does not matter here.
- Only `cols`, `rows`, `volume` occur as extra attributes.
- Only 370 of ~3,900 images are in the manifest; the rest are presumably loaded by path from scripts (not checked yet).

## Images
Image paths have no extension. Colour: `name.{jpg,png,gif,jp2}`; alpha mask: `name_.{gif,png,jpg,jp2}` or `_name.*`.
**Masks are not always GIF**: e.g. `images/dialogbox_.jpg`. Alpha = the mask's blue channel (SexyApp `ImageLib`,
from memory, TODO(verify)); a mask without a colour image gives white + alpha.
- Decoder: vendored `third_party/stb/stb_image.h` v2.30 (public domain/MIT, from github.com/nothings/stb at commit
  f58f558). Chosen over libjpeg/libpng/giflib: no system packages, and it builds unchanged with VitaSDK.
- Result on PC: 351 of the 370 manifest images decode; 0 failures. 268 of them end up with non-opaque alpha.
- **JPEG 2000: converted offline to a PNG overlay.** The pak has 42 `.jp2` files (21 images + their masks, 579 KB).
  19 manifest images use them: main menu buttons, title, mini-game screens, `grid_lowhealth`. stb_image cannot decode
  them, so `make overlay` (`tools/jp2overlay.sh`, needs `opj_decompress` from `libopenjp2-tools`) writes
  `build/overlay/<same path>.png`. fs serves the overlay before the pak (see Data access).
  - `image.c` recognises JPEG 2000 by its signature (`jP` box or `FF4F FF51` codestream), not by extension.
  - Without an overlay these images fail with "JPEG 2000 not supported (run make overlay)".
  - Verified on PC with stand-in PNGs: restest decodes 370/370 manifest images with 0 skipped, 19 of them from the
    overlay. A real conversion has not run yet: opj_decompress is not installed here.
- One name exists with two colour files: `images/xpbar_effect_white.{jpg,gif}` (+ `_.jpg` mask). We take the `.jpg`;
  which one SexyApp picks is TODO(verify).
- Cel strips: every decoded image divides evenly by its `cols` x `rows`.

## Data access (src/res/fs.c, pak.c)
`fs_mount(path)`: a `.pak` file, or a directory (its `main.pak` is mounted if present). `fs_read` looks in the
overlay first, then the pak, then loose files (directory of the pak / the mounted directory). Names are normalised
('\\' -> '/', `..`) and compared case-insensitively.
- **Overlay:**
  - `ROOT/overlay/` is mounted automatically if it exists; `fs_set_overlay(dir)` picks another folder or none.
  - It holds our own conversions; the pak itself is never changed.
  - A read of `x.jp2` is answered by overlay `x.png` when present. Extension-less image names find the PNG through
    the normal `.png` probe.
  - `fs_last_source()` says whether a file came from the overlay, the pak or loose files; the Vita log shows it per
    image.
- **Pak: index in memory, bodies read on demand.** One open FILE, `fseek` + `fread` + un-XOR per file. The index for
  this pak is 371 KB on PC (64-bit; about 330 KB on the Vita): 5,157 entries, names, hash table. Keeping the whole
  27 MB pak resident would buy nothing: each file is read once and then lives as a decoded image/sound/script.
- Loose files: with a pak mounted, or when a direct open fails on a case-sensitive host, lookups use a
  case-insensitive index of the loose directory built once, so misses cost no filesystem calls.
- The VM reads through the same layer via `vm_read_hook` (scripts, `io.open` reads).
- Verified by `make test` (with `input/main.pak`): every one of the 5,157 pak files equals the extracted copy, and
  restest and vmtest give identical results from the pak and from loose files. Corrupt paks (bad magic, truncated
  index, sizes past the end) are rejected with a message; a broken `main.pak` is an error, not a silent fallback.

## gfx interface
`src/gfx/gfx.h`: init with a logical size (letterboxed), RGBA textures, draw sub-rects, fill rects, poll events.
PC backend `gfx_sdl.c` (SDL2 renderer). `build/resview` (`make resview`) shows manifest images over a checkerboard.
Screen size 800x600 is a placeholder: `gAppWidth`/`gAppHeight` come from the C++ engine, real values TODO(verify).

## The dictionary (`data/compressed.txt`)
CRLF lines, each an optional decimal prefix length plus a suffix: word = previous word's first *prefix* letters + suffix. When a line
has no number, the previous line's prefix length carries over. Example lines `aah`, `3ed`, `ing`, `s`, `2l`, `3iis` decode to
aah, aahed, aahing, aahs, aal, aaliis. Decoder: `src/engine/battle.inc` (the dictionary section).
