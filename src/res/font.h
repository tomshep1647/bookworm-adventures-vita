/* font.h - PopCap/SexyApp bitmap fonts ("ImageFont" descriptors, the fonts folder's .txt files). Format and evidence: docs/fonts.md.
 *
 * A descriptor defines lists (Define NAME VALUE;) and fills one or more layers with commands (CreateLayer,
 * LayerSetImage, LayerSetCharWidths, LayerSetImageMap, ...). Each layer has a glyph sheet image (colour + mask, loaded
 * like any game image) and per character: a source rect in the sheet, a draw offset, an advance width and kerning.
 * Characters are single bytes (the files are Latin-1).
 * Measuring: string width = sum of advances + kerning (StringWidth), ascent (GetAscent), height (GetHeight).
 * Drawing: glyph top-left = (pen x + offset x, baseline y - ascent + offset y); the caller supplies the blit.
 */
#ifndef FONT_H
#define FONT_H
#include "image.h"

#define FONT_MAX_LAYERS 4

typedef struct { short x, y, w, h, ox, oy, width; unsigned char mapped; } FontGlyph;
typedef struct { unsigned char first, second; signed char value; } FontKern;
typedef struct {
    char name[32];
    Image img;
    FontGlyph g[256];
    FontKern *kern; int nkern;     /* sorted by (first, second) */
    int ascent, ascent_padding, line_spacing_offset, point_size, height;
} FontLayer;
typedef struct {
    FontLayer layer[FONT_MAX_LAYERS];
    int nlayers;
    int ascent, height, ascent_padding, line_spacing_offset, point_size;
    char path[256];
    char err[300];
} Font;

/* Load a descriptor (path relative to the data root, e.g. "fonts/CooperBlack15.txt"). Glyph sheets are loaded from
 * the descriptor's directory. Returns 0, or -1 with a message in f->err. */
int font_load(Font *f, const char *rel);
void font_free(Font *f);

int font_ascent(const Font *f);
int font_height(const Font *f);
int font_line_spacing(const Font *f);     /* height + line spacing offset */
int font_ascent_padding(const Font *f);
/* advance of c when it follows prev (0 = start of string), including the kerning of the pair */
int font_char_width_kern(const Font *f, unsigned char c, unsigned char prev);
int font_string_width(const Font *f, const char *s);
int font_string_width_n(const Font *f, const char *s, int n);

/* Draw s with its baseline at y. blit is called for every visible glyph: sheet image, source rect, top-left dest. */
typedef void (*FontBlit)(void *ctx, const Image *sheet, int sx, int sy, int sw, int sh, int dx, int dy);
void font_draw(const Font *f, const char *s, int x, int y, FontBlit blit, void *ctx);

#endif
