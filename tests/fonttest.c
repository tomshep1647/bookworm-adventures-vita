/* fonttest.c - bitmap font loader (src/res/font.c) and text drawing on the canvas.
 *   1. descriptor errors on small hand-written files in TMPDIR (syntax, unknown command, missing image)
 *   2. every <Font> in resources.xml loads; metrics and widths checked against values read by hand from the files
 *   3. drawing: glyph ink lands where the metrics say (baseline, pen advance)
 * usage: fonttest DATA_ROOT|PAK TMPDIR
 */
#include "canvas.h"
#include "font.h"
#include "fs.h"
#include "resources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_pass, g_fail;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void write_file(const char *path, const char *data) {
    FILE *f = fopen(path, "wb");
    if (f) { fputs(data, f); fclose(f); }
}

static void errors(const char *tmp) {
    char dir[600], path[700], err[300];
    snprintf(dir, sizeof dir, "%s/fontdata", tmp);
    mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/fonts", dir);
    mkdir(path, 0755);
    struct { const char *file, *text, *want; } cases[] = {
        {"syntax.txt", "Define CharList ( 'A', 'B' ;\r\n", "line 1: "},
        {"unknown.txt", "CreateLayer Main;\nLayerFrobnicate Main 3;\n", "line 2: expected LAYER LIST LIST"},
        {"nolayer.txt", "LayerSetAscent Main 3;\n", "unknown layer"},
        {"noimage.txt", "CreateLayer Main;\nLayerSetImage Main 'Missing';\n", "Missing: no image file found"},
        {"lengths.txt", "CreateLayer Main;\nLayerSetCharWidths Main ('A','B') (1);\n", "list lengths differ"},
        {"empty.txt", "SetDefaultPointSize 10;\n", "no layers"},
    };
    if (fs_mount(dir, err, sizeof err) != 0) { CHECK(0, "mount %s: %s", dir, err); return; }
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        snprintf(path, sizeof path, "%s/fonts/%s", dir, cases[i].file);
        write_file(path, cases[i].text);
        char rel[100]; snprintf(rel, sizeof rel, "fonts/%s", cases[i].file);
        Font f;
        int rc = font_load(&f, rel);
        CHECK(rc != 0 && strstr(f.err, cases[i].want), "%s: want '%s', got rc %d '%s'", cases[i].file, cases[i].want, rc, f.err);
        if (rc == 0) font_free(&f);
    }
    fs_shutdown();
}

/* ink bounding box (alpha > 64) of the canvas */
static void ink(const Canvas *c, int *x0, int *y0, int *x1, int *y1) {
    *x0 = *y0 = 1 << 30; *x1 = *y1 = -1;
    for (int y = 0; y < c->h; y++)
        for (int x = 0; x < c->w; x++)
            if (c->px[((size_t)y * c->w + x) * 4] > 64) {
                if (x < *x0) *x0 = x;
                if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y;
                if (y > *y1) *y1 = y;
            }
}
static void blit_white(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    Rgba white = {255, 255, 255, 255};
    canvas_blit((Canvas *)ctx, img, sx, sy, sw, sh, dx, dy, &white, CANVAS_NORMAL);
}

static void real_fonts(const char *data) {
    char err[400];
    if (fs_mount(data, err, sizeof err) != 0) { CHECK(0, "mount %s: %s", data, err); return; }
    ResManifest m;
    if (res_load(&m, "properties/resources.xml") != 0) { CHECK(0, "manifest: %s", m.err); return; }
    int n = 0;
    for (int i = 0; i < m.count; i++) {
        const Resource *r = &m.res[i];
        if (r->type != RES_FONT) continue;
        Font f;
        int rc = font_load(&f, r->path);
        CHECK(rc == 0, "%s (%s): %s", r->id, r->path, f.err);
        if (rc != 0) continue;
        n++;
        printf("font %-18s %-28s ascent %2d height %2d line spacing %3d padding %3d  'Hello World' %3d px\n", r->id, r->path,
               font_ascent(&f), font_height(&f), font_line_spacing(&f), font_ascent_padding(&f), font_string_width(&f, "Hello World"));
        CHECK(f.nlayers == 1 && f.layer[0].img.rgba, "%s: one layer with a sheet", r->id);
        font_free(&f);
    }
    CHECK(n == 10, "%d fonts in resources.xml loaded, expected 10", n);
    res_free(&m);

    /* values read by hand from fonts/CooperBlack15.txt (FONT_LARGE_OUTLINE) */
    Font f;
    if (font_load(&f, "FONTS\\cooperblack15.TXT") != 0) { CHECK(0, "%s", f.err); fs_shutdown(); return; }
    CHECK(font_ascent(&f) == 22 && font_height(&f) == 31 && font_line_spacing(&f) == 35 && font_ascent_padding(&f) == 4,
          "CooperBlack15 metrics %d %d %d %d", font_ascent(&f), font_height(&f), font_line_spacing(&f), font_ascent_padding(&f));
    /* A 17, V 16, kerning "AV" -2 (KerningPairs index 21), space 5 (LayerSetCharWidths Main (' ') (5)) */
    CHECK(font_string_width(&f, "A") == 17 && font_string_width(&f, "V") == 16, "A/V widths %d %d",
          font_string_width(&f, "A"), font_string_width(&f, "V"));
    CHECK(font_string_width(&f, "AV") == 31, "AV = 17 + 16 - 2, got %d", font_string_width(&f, "AV"));
    CHECK(font_string_width(&f, "A V") == 38, "A V = 17 + 5 + 16, got %d", font_string_width(&f, "A V"));
    CHECK(font_string_width(&f, "\x01") == 0 && font_string_width(&f, "") == 0, "unmapped char and empty string are 0 wide");
    CHECK(font_string_width(&f, "\xA1") == 6 + 0, "0xA1 (last CharList entry) width %d", font_string_width(&f, "\xA1"));

    /* draw "x" at pen 20, baseline 40. In the sheet x's ink (mask > 32) is rows 9..24 and cols 2..16 of its 20x31
     * rect, and its offset is (-3, 0), so it must land at rows 40-22+9 .. 40-22+24 and cols 20-3+2 .. about 20-3+16
     * (the right edge is anti-aliased, so it depends on the threshold) */
    Canvas c;
    canvas_init(&c, 100, 80);
    font_draw(&f, "x", 20, 40, blit_white, &c);
    int x0, y0, x1, y1;
    ink(&c, &x0, &y0, &x1, &y1);
    CHECK(y0 >= 26 && y0 <= 28 && y1 >= 40 && y1 <= 43, "x ink rows %d..%d around baseline 40", y0, y1);
    CHECK(x0 >= 18 && x0 <= 20 && x1 >= 30 && x1 <= 34, "x ink cols %d..%d", x0, x1);
    /* the pen advances by the string width: "xx" ink ends one advance (x width) further right */
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    font_draw(&f, "xx", 20, 40, blit_white, &c);
    int a0, b0, a1, b1;
    ink(&c, &a0, &b0, &a1, &b1);
    CHECK(a1 - x1 == font_string_width(&f, "x"), "second x is one advance (%d) right: %d", font_string_width(&f, "x"), a1 - x1);
    canvas_free(&c);
    font_free(&f);
    fs_shutdown();
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s DATA_ROOT|PAK TMPDIR\n", argv[0]); return 2; }
    mkdir(argv[2], 0755);
    errors(argv[2]);
    real_fonts(argv[1]);
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
