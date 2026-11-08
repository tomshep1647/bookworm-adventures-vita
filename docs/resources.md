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

## Files on case-sensitive hosts
`fs_open` tries the path as given, then a case-insensitive index of the data root (built on the first miss). On
Vita/Windows the direct open succeeds.

## gfx interface
`src/gfx/gfx.h`: init with a logical size (letterboxed), RGBA textures, draw sub-rects, fill rects, poll events.
PC backend `gfx_sdl.c` (SDL2 renderer). `build/resview` (`make resview`) shows manifest images over a checkerboard.
Screen size 800x600 is a placeholder: `gAppWidth`/`gAppHeight` come from the C++ engine, real values TODO(verify).
