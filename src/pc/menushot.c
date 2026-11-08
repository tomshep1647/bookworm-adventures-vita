/* menushot.c - render the main menu to PNGs without a window (docs/mainmenu.md step 3).
 *   build/menushot [DATA] [NATIVE_SCREENSHOT]
 * Writes build/mainmenu.png (idle, fresh profile "Lex" as in the reference), build/mainmenu_hover_<button>.png, and,
 * if the native screenshot exists, build/mainmenu_diff.png (grey = matches within 12 levels, red = differs) with the
 * share of matching pixels. */
#include "engine.h"
#include "fs.h"
#include "mainmenu.h"
#include <stdio.h>
#include <stdlib.h>

static void quiet(const char *line) { (void)line; }

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : "input/main.pak";
    const char *native = argc > 2 ? argv[2] : "reference/native/menu.png";
    char err[400];
    eng_set_log(quiet);
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");          /* PC: JPEG 2000 conversions */
    int failed = eng_boot();
    eng_set_log(NULL);
    printf("boot: %d failed step(s)\n", failed);

    MainMenu m;
    mm_init(&m, "Lex");
    mm_read_profile(&m);
    Canvas c;
    canvas_init(&c, 800, 600);
    mm_draw(&m, &c);
    canvas_write_png(&c, "build/mainmenu.png");
    printf("wrote build/mainmenu.png (idle)\n");

    FILE *f = fopen(native, "rb");
    if (f) {
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        unsigned char *buf = (unsigned char *)malloc((size_t)n);
        Image shot;
        if (buf && fread(buf, 1, (size_t)n, f) == (size_t)n && img_decode_memory(&shot, buf, (size_t)n, err, sizeof err) == 0 &&
            shot.w == 800 && shot.h == 600) {
            Canvas d;
            canvas_init(&d, 800, 600);
            long ok = 0;
            for (int i = 0; i < 800 * 600; i++) {
                const unsigned char *p = c.px + i * 4, *q = shot.rgba + i * 4;
                int e = abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2]);
                unsigned char g = (unsigned char)((q[0] + q[1] + q[2]) / 6);
                unsigned char *o = d.px + i * 4;
                if (e <= 36) { ok++; o[0] = o[1] = o[2] = g; } else { o[0] = 255; o[1] = g / 2; o[2] = g / 2; }
                o[3] = 255;
            }
            canvas_write_png(&d, "build/mainmenu_diff.png");
            printf("native %s: %.1f%% of pixels within 12 levels (red in build/mainmenu_diff.png)\n", native, 100.0 * ok / (800 * 600));
            canvas_free(&d);
            img_free(&shot);
        }
        free(buf);
        fclose(f);
    }
    for (int b = 0; b < MM_COUNT; b++) {
        if (b == MM_CHANGE_USER) continue;
        m.hover = b;
        mm_draw(&m, &c);
        char path[200];
        snprintf(path, sizeof path, "build/mainmenu_hover_%s.png", mm_name(b));
        canvas_write_png(&c, path);
        printf("wrote %s%s\n", path, m.unlocked[b] ? "" : " (locked: no hover change)");
    }
    /* hit test sample: centre of each hover image */
    m.hover = -1;
    printf("hit test: (230,300) -> %s, (90,540) -> %s, (700,530) -> %s, (400,208) -> %s, (60,420) -> %s\n",
           mm_name(mm_hit(&m, 230, 300)), mm_name(mm_hit(&m, 90, 540)), mm_name(mm_hit(&m, 700, 530)),
           mm_name(mm_hit(&m, 400, 208)), mm_name(mm_hit(&m, 60, 420)));
    canvas_free(&c);
    eng_shutdown();
    return 0;
}
