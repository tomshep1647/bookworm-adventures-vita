# Bitmap fonts (src/res/font.c)

## Which fonts
`properties/resources.xml`, group `Init`, sets `<SetDefaults path="fonts" idprefix="FONT_"/>` and lists 10 fonts:

| id | descriptor | sheet image | ascent | height |
|---|---|---|---:|---:|
| FONT_SMALL | Humanst521BT10.txt | `_Humanst521BT10.png` (mask only) | 15 | 24 |
| FONT_MEDIUM | Humanst521BT11.txt | `_Humanst521BT11.png` | 14 | 18 |
| FONT_MEDIUM_BOLD | Humanst521BT11Bold.txt | `_Humanst521BT11Bold.png` | 16 | 22 |
| FONT_LARGE | Humanst521BT13Bold.txt | `_Humanst521BT13Bold.png` | 18 | 26 |
| FONT_LARGE_OUTLINE | CooperBlack15.txt | `CooperBlack15.gif` + `CooperBlack15_.gif` | 22 | 31 |
| FONT_HUGE | CooperBlack20.txt | `.gif` + `_.gif` | 30 | 41 |
| FONT_TILE | CooperBlack24.txt | `.gif` + `_.gif` | 36 | 50 |
| FONT_TILE_STATUS | GillSansMT14Bold.txt | `.jpg` + `_.jpg` (digits only) | 21 | 28 |
| FONT_LARGER | GillSansMT15Bold.txt | `.jpg` + `_.jpg` | 24 | 34 |
| FONT_BANTER | BlambotPro10.txt | `_BlambotPro10.png` | 18 | 26 |

`Humanst521BT10Italics.txt` is in the pak but not in the manifest. `make fontsheet` renders all of them to
`build/fontsheet.png`.

## Format: SexyAppFramework "ImageFont" descriptor
These are plain text files (Latin-1, CRLF and stray CR line endings). The command names are those of PopCap's
open-source SexyAppFramework `ImageFont`. This game uses this subset:

```
Define NAME VALUE;            VALUE: integer | 'c' | "ab" | ( VALUE, VALUE, ... )   (lists nest: rects, offsets)
CreateLayer               Main;
LayerSetImage             Main 'CooperBlack15';           sheet image, relative to the descriptor's folder
LayerSetAscent            Main 22;
LayerSetCharWidths        Main CharList WidthList;        advance per character
LayerSetCharWidths        Main (' ') (5);                 literal lists are allowed where a name is
LayerSetKerningPairs      Main KerningPairs KerningValues; "AV" -> -2
LayerSetImageMap          Main CharList RectList;         (x, y, w, h) in the sheet
LayerSetCharOffsets       Main CharList OffsetList;       (x, y) added to the draw position
LayerSetAscentPadding     Main 4;
LayerSetLineSpacingOffset Main 4;
LayerSetPointSize         Main 15;
SetDefaultPointSize       15;
```

- Every file has one layer, `Main`. The loader supports up to 4 layers and takes the largest metrics over them.
- **Backslash escapes:** in `BlambotPro10.txt`, `KerningPairs` contains `"\","` and `".\""`. Every other pair has
  exactly two characters, so `\` must take the next character literally. No CharList contains a backslash.
- **Characters are bytes.** CooperBlack15's CharList ends with `'¡'` (0xA1). An unmapped character has width 0 and
  draws nothing.
- Unknown commands, bad syntax, lists of different lengths and missing images are load errors (see
  `tests/fonttest.c`); all 10 manifest fonts load.

## Glyph sheets and colour
The sheets follow the normal image rule (docs/resources.md): colour image plus mask, alpha = the mask's blue channel.
- The Humanst and Blambot sheets exist only as `_Name.png`, a mask with no colour image.
  - Their RGB is the grey glyph coverage (0..253, R = G = B), so they load as white glyphs with anti-aliased alpha.
  - Their own PNG alpha channel is only 0/255 and is not used. Using it instead would give jagged edges.
- The Cooper and Gill sheets have a colour image: the glyph fill is light and the outline black.
- Text colour multiplies the sheet ("colorize"): tinted white glyphs give coloured text, and the outline fonts keep a
  black outline.
  - TODO(verify): this assumes the scripts' `g:SetColorizeImages(true)` + `SetColor` path is what tints text. The
    scripts call `SetColor` before `DrawString` 45 times.

## Metrics, from the files and the sheets
- **Baseline = top of the glyph rect + ascent.** Measured in `CooperBlack15_.gif` (mask > 32):
  - 'A' and 'x' ink ends at row 24 and 'g'/'y' at row 28, in 31-row rects.
  - The outline is 2 px, so the letter body ends at row 22, which is `LayerSetAscent 22`.
  - So a glyph is drawn at `(pen + offset.x, baseline - ascent + offset.y)`.
  - `tests/fonttest.c` checks this placement on the canvas.
- **Offsets shift the padded glyph image.** Ink starts 2 px into each rect, and the x offsets are -3/-4, so the image
  starts left of the pen and the outline overlaps the neighbouring letter, as outline fonts need.
- **Advance = width + kerning(prev, c).** "AV" in CooperBlack15 = 17 + 16 + (-2) = 31 px; "A V" = 17 + 5 + 16 = 38.
  Checked by hand against the file and in fonttest.
  - TODO(verify): kerning is looked up on the pair (previous, current), as in SexyApp's `CharWidthKern` from memory
    of the open-source code. Every pair's first character precedes the second in reading order, which is consistent.
- **GetAscent** = `LayerSetAscent`.
- **GetHeight** = the tallest glyph rect (all rects in a file have the same height: 31 for CooperBlack15).
  - TODO(verify): SexyApp takes the layer height from the image map, from memory. The only other candidate in the
    files would be the point size, which is clearly not a pixel height.
- **Line spacing** = height + `LayerSetLineSpacingOffset`.
  - TODO(verify): no script calls GetLineSpacing directly. It matters for `WriteWordWrapped` (77 calls).
- **Ascent padding** is kept for `WriteWordWrapped` and widget text centring; its use is unconfirmed, TODO(verify).
- **FONT_TILE's '&' glyph is the "Qu" tile letter.** The sheet shows "Qu" at the '&' slot. The font is only used by
  `Tile:SetLetter` (`FONT_TILE:StringWidth(c)`), and Q tiles show "Qu". TODO(verify) how the tile code maps Q to '&'.

## What the scripts call
On FONT_* objects: `StringWidth(s)` (26 sites), `GetAscent()` (21), `GetHeight()` (6). Nothing else.
`Tile:SetLetter` calls `FONT_TILE:GetAscent(c)` with an argument, which SexyApp ignores (no per-character ascent).
Text is drawn through the graphics object: `g:SetFont`, `g:DrawString`, `g:WriteWordWrapped`, and the app's
`gCApp:GetWordWrappedHeight`. Those come with the engine natives.
