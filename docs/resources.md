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
- **JPEG 2000 not supported yet.** 19 manifest images are `.jp2` (main menu buttons, some masks). Needs a decoder
  (OpenJPEG, or convert offline to PNG at extract time - decide later; offline conversion keeps the Vita build simple).
- One name exists with two colour files: `images/xpbar_effect_white.{jpg,gif}` (+ `_.jpg` mask). We take the `.jpg`;
  which one SexyApp picks is TODO(verify).
- Cel strips: every decoded image divides evenly by its `cols` x `rows`.

## Data access (src/res/fs.c, pak.c)
`fs_mount(path)`: a `.pak` file, or a directory (its `main.pak` is mounted if present). `fs_read` looks in the pak
first, then in loose files (directory of the pak / the mounted directory). Names are normalised ('\\' -> '/', `..`)
and compared case-insensitively.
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
