/* preview_pc.c - render the Vita test screen on PC into a PPM file, to check layout and drawing before
 * copying a build to the device. Same viewer/swfb code as the Vita build; only the display differs.
 *   build/vita-preview DATA_ROOT OUT.ppm [IMAGE_ID]      (log: OUT.ppm with .log.txt appended)
 */
#include "applog.h"
#include "swfb.h"
#include "viewer.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s DATA_ROOT OUT.ppm [IMAGE_ID]\n", argv[0]); return 2; }
    static uint32_t px[960 * 544];
    Fb fb = {px, 960, 544, 960};
    char logpath[512];
    snprintf(logpath, sizeof logpath, "%s.log.txt", argv[2]);
    log_start(logpath, "bookworm-vita preview");
    static Viewer v;
    img_clock = log_now;
    viewer_init(&v, argv[1], argc > 3 ? argv[3] : "IMAGE_DIALOG");
    snprintf(v.line[0], sizeof v.line[0], "Triangle: run the script VM check (takes a while; screen freezes until done)");
    snprintf(v.line[1], sizeof v.line[1], "memory: (shown on device)");
    log_line("data source: %s", v.source);
    snprintf(v.line[2], sizeof v.line[2], "%.190s", log_status());
    v.line_color[2] = log_ok() ? FB_RGB(120, 230, 120) : FB_RGB(255, 90, 90);
    viewer_draw(&v, &fb, "bookworm-vita test  preview", "Left/Right: image   L/R: +-10   Triangle: VM check   Start: quit");
    FILE *f = fopen(argv[2], "wb");
    if (!f) { perror(argv[2]); return 1; }
    fprintf(f, "P6\n960 544\n255\n");
    for (int i = 0; i < 960 * 544; i++) {
        unsigned char rgb[3] = {(unsigned char)(px[i] & 0xFF), (unsigned char)((px[i] >> 8) & 0xFF), (unsigned char)((px[i] >> 16) & 0xFF)};
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    viewer_free(&v);
    return 0;
}
