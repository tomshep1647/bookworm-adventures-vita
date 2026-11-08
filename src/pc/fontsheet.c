/* fontsheet.c - render every font of resources.xml into one PNG (no window needed): name, metrics and a sample in
 * the game's 800x600 frame, with the baseline (red) and ascent line (blue) drawn under each sample.
 *   build/fontsheet [DATA] [OUT.png]      defaults: input/main.pak (else build/extracted), build/fontsheet.png
 */
#include "canvas.h"
#include "font.h"
#include "fs.h"
#include "resources.h"
#include <stdio.h>
#include <string.h>

typedef struct { Canvas *c; Rgba col; } Ctx;
static void blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    Ctx *x = (Ctx *)ctx;
    canvas_blit(x->c, img, sx, sy, sw, sh, dx, dy, &x->col, CANVAS_NORMAL);
}

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : NULL;
    if (!data) { FILE *f = fopen("input/main.pak", "rb"); data = f ? "input/main.pak" : "build/extracted"; if (f) fclose(f); }
    const char *out = argc > 2 ? argv[2] : "build/fontsheet.png";
    char err[400];
    if (fs_mount(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    ResManifest m;
    if (res_load(&m, "properties/resources.xml") != 0) { fprintf(stderr, "%s\n", m.err); return 1; }
    Font label;
    if (font_load(&label, "fonts/Humanst521BT10.txt") != 0) { fprintf(stderr, "%s\n", label.err); return 1; }
    Canvas c;
    canvas_init(&c, 800, 600);
    canvas_clear(&c, (Rgba){40, 34, 52, 255});
    int y = 8;
    for (int i = 0; i < m.count; i++) {
        const Resource *r = &m.res[i];
        if (r->type != RES_FONT) continue;
        Font f;
        if (font_load(&f, r->path) != 0) { fprintf(stderr, "%s\n", f.err); continue; }
        char info[200];
        snprintf(info, sizeof info, "%s  %s  ascent %d  height %d", r->id, r->path, font_ascent(&f), font_height(&f));
        Ctx lc = {&c, {200, 200, 200, 255}};
        font_draw(&label, info, 10, y + font_ascent(&label), blit, &lc);
        y += font_line_spacing(&label) + 4;
        const char *sample = strstr(r->path, "GillSansMT14") ? "0123456789" : "Bookworm Adventures: Lex & AV/Ty 0123";
        int base = y + font_ascent(&f);
        int w = font_string_width(&f, sample);
        canvas_fill_rect(&c, 10, base, w, 1, (Rgba){255, 60, 60, 255}, CANVAS_NORMAL);                     /* baseline */
        canvas_fill_rect(&c, 10, base - font_ascent(&f), w, 1, (Rgba){80, 120, 255, 255}, CANVAS_NORMAL);  /* ascent */
        Ctx sc = {&c, {255, 230, 140, 255}};
        font_draw(&f, sample, 10, base, blit, &sc);
        y += font_height(&f) + 6;
        font_free(&f);
    }
    font_free(&label);
    res_free(&m);
    int rc = canvas_write_png(&c, out);
    printf("%s %s\n", rc == 0 ? "wrote" : "cannot write", out);
    canvas_free(&c);
    fs_shutdown();
    return rc ? 1 : 0;
}
