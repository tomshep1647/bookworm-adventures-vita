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

/* Differing regions outside Lex. Pixels with error > 36 (sum of 3 channels) differ; the differing pixels are grown by
 * 3 px and grouped (8-connected). The group holding the screen point (400,400) is Lex: its bounding box is excluded.
 * Writes build/mainmenu_diff_nolex.png (grey = match, red = differs, blue tint = excluded box, boxes outlined). */
#define DW 800
#define DH 600
static void diff_outside_lex(const Canvas *c, const Image *shot) {
    static unsigned char bad[DW * DH], grown[DW * DH];
    static int label[DW * DH], stack[DW * DH];
    for (int i = 0; i < DW * DH; i++) {
        const unsigned char *p = c->px + i * 4, *q = shot->rgba + i * 4;
        bad[i] = abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2]) > 36;
    }
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            if (!bad[y * DW + x]) continue;
            for (int dy = -3; dy <= 3; dy++)
                for (int dx = -3; dx <= 3; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && xx < DW && yy >= 0 && yy < DH) grown[yy * DW + xx] = 1;
                }
        }
    int n = 0;
    struct { int x0, y0, x1, y1; long px; } box[4096];
    for (int i = 0; i < DW * DH; i++) {
        if (!grown[i] || label[i]) continue;
        if (n >= 4096) break;
        n++;
        int sp = 0;
        stack[sp++] = i; label[i] = n;
        box[n - 1].x0 = DW; box[n - 1].y0 = DH; box[n - 1].x1 = box[n - 1].y1 = -1; box[n - 1].px = 0;
        while (sp) {
            int j = stack[--sp], x = j % DW, y = j / DW;
            if (bad[j]) {
                box[n - 1].px++;
                if (x < box[n - 1].x0) box[n - 1].x0 = x;
                if (x > box[n - 1].x1) box[n - 1].x1 = x;
                if (y < box[n - 1].y0) box[n - 1].y0 = y;
                if (y > box[n - 1].y1) box[n - 1].y1 = y;
            }
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy, k = yy * DW + xx;
                    if (xx < 0 || xx >= DW || yy < 0 || yy >= DH || !grown[k] || label[k]) continue;
                    label[k] = n; stack[sp++] = k;
                }
        }
    }
    int lex = label[400 * DW + 400] - 1;
    if (lex < 0) { printf("no differing group at (400,400): Lex not found\n"); return; }
    int lx0 = box[lex].x0, ly0 = box[lex].y0, lx1 = box[lex].x1, ly1 = box[lex].y1;
    long total = 0, badout = 0;
    for (int y = 0; y < DH; y++)
        for (int x = 0; x < DW; x++) {
            if (x >= lx0 && x <= lx1 && y >= ly0 && y <= ly1) continue;
            total++;
            badout += bad[y * DW + x];
        }
    printf("Lex group: bbox x %d..%d, y %d..%d (%d x %d), %ld differing px\n", lx0, lx1, ly0, ly1, lx1 - lx0 + 1,
           ly1 - ly0 + 1, box[lex].px);
    printf("outside Lex's box: %.2f%% of %ld pixels within 12 levels (%ld differ)\n", 100.0 * (total - badout) / total, total,
           badout);
    printf("other differing regions (>= 40 px, grown 3 px, bbox of the differing pixels only):\n");
    int shown = 0, small = 0;
    long smallpx = 0;
    for (int k = 0; k < n; k++) {
        if (k == lex) continue;
        int inside = box[k].x0 >= lx0 && box[k].x1 <= lx1 && box[k].y0 >= ly0 && box[k].y1 <= ly1;
        if (inside) continue;
        if (box[k].px < 40) { small++; smallpx += box[k].px; continue; }
        printf("  x %3d..%3d  y %3d..%3d  (%3d x %3d)  %5ld px\n", box[k].x0, box[k].x1, box[k].y0, box[k].y1,
               box[k].x1 - box[k].x0 + 1, box[k].y1 - box[k].y0 + 1, box[k].px);
        shown++;
    }
    printf("  %d regions listed; %d smaller ones (< 40 px each, %ld px total) not listed\n", shown, small, smallpx);
    Canvas d;
    canvas_init(&d, DW, DH);
    for (int i = 0; i < DW * DH; i++) {
        int x = i % DW, y = i / DW;
        const unsigned char *q = shot->rgba + i * 4;
        unsigned char g = (unsigned char)((q[0] + q[1] + q[2]) / 6), *o = d.px + i * 4;
        int ex = x >= lx0 && x <= lx1 && y >= ly0 && y <= ly1;
        if (ex) { o[0] = g / 2; o[1] = g / 2; o[2] = g + 80 > 255 ? 255 : g + 80; }
        else if (bad[i]) { o[0] = 255; o[1] = g / 2; o[2] = g / 2; }
        else o[0] = o[1] = o[2] = g;
        o[3] = 255;
    }
    for (int k = 0; k < n; k++) {
        if (k == lex || box[k].px < 40) continue;
        for (int x = box[k].x0 - 2; x <= box[k].x1 + 2; x++)
            for (int t = 0; t < 2; t++) {
                int y = t ? box[k].y1 + 2 : box[k].y0 - 2;
                if (x >= 0 && x < DW && y >= 0 && y < DH) { unsigned char *o = d.px + (y * DW + x) * 4; o[0] = 255; o[1] = 255; o[2] = 0; }
            }
        for (int y = box[k].y0 - 2; y <= box[k].y1 + 2; y++)
            for (int t = 0; t < 2; t++) {
                int x = t ? box[k].x1 + 2 : box[k].x0 - 2;
                if (x >= 0 && x < DW && y >= 0 && y < DH) { unsigned char *o = d.px + (y * DW + x) * 4; o[0] = 255; o[1] = 255; o[2] = 0; }
            }
    }
    canvas_write_png(&d, "build/mainmenu_diff_nolex.png");
    canvas_free(&d);
}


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
    mm_load_anim(&m);                  /* frame 0 of Lex's idle loop */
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
            diff_outside_lex(&c, &shot);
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
