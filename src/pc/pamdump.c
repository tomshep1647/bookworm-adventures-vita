/* pamdump.c - render one frame of a .pam through the C player and the canvas painter (PC tool, used by tests/pamplayer_test.py).
 * Usage: pamdump DATAROOT FILE.pam FRAME OUT.rgb   -> writes W*H*3 bytes (opaque black background) and prints "W H nitems dropped nonrigid missing"
 * Also: pamdump DATAROOT FILE.pam --summary        -> "parts sprites mainframes fps | draw items at frame 0 | at middle" */
#include "pam.h"
#include "canvas.h"
#include "fs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    char err[200];
    if (argc < 4) { fprintf(stderr, "usage: pamdump DATAROOT FILE.pam FRAME OUT.rgb | --summary\n"); return 2; }
    if (fs_mount(argv[1], err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    char rel[300];
    snprintf(rel, sizeof rel, "images/pam/%s", argv[2]);
    static Pam p;
    if (pam_load(&p, rel, err, sizeof err) != 0) { fprintf(stderr, "%s: %s\n", rel, err); return 1; }
    if (strcmp(argv[3], "--summary") == 0) {
        PamDraw dl[PAM_MAX_DRAW];
        int d0 = 0, dm = 0, dr = 0;
        d0 = pam_drawlist(&p, 0, dl, PAM_MAX_DRAW, &dr);
        int dr2 = 0;
        dm = pam_drawlist(&p, p.main.nframes / 2, dl, PAM_MAX_DRAW, &dr2);
        printf("%d %d %d %d | %d | %d | dropped %d missing %d\n", p.nparts, p.nsprites, p.main.nframes, p.fps, d0, dm, dr + dr2, p.missing_images);
        pam_free(&p);
        return 0;
    }
    int frame = atoi(argv[3]);
    int W = p.w / 20, H = p.h / 20;
    Canvas c;
    canvas_init(&c, W, H);
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    int nonrigid = 0;
    int n = pam_draw(&p, frame, &cp.base, 0, 0, &nonrigid);
    PamDraw dl[PAM_MAX_DRAW];
    int dropped = 0;
    pam_drawlist(&p, frame, dl, PAM_MAX_DRAW, &dropped);
    FILE *f = fopen(argv[4], "wb");
    if (!f) return 1;
    for (int i = 0; i < W * H; i++) fwrite(c.px + i * 4, 1, 3, f);
    fclose(f);
    printf("%d %d %d %d %d %d\n", W, H, n, dropped, nonrigid, p.missing_images);
    canvas_free(&c);
    pam_free(&p);
    return 0;
}
