/* pamtest_c.c - the C PAM player on a hand-built file (no owner files needed): parse, rejects, draw list maths, player stepping. */
#include "pam.h"
#include "canvas.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL pamtest_c: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned char B[512];
static size_t n;
static void u8(unsigned v) { B[n++] = (unsigned char)v; }
static void u16(unsigned v) { u8(v & 255); u8(v >> 8); }
static void str(const char *s) { u16((unsigned)strlen(s)); while (*s) u8((unsigned char)*s++); }
static int near_(float a, float b) { return fabsf(a - b) < 1e-3f; }

static void build(void) {
    n = 0;
    u16(0x1954); u16(0xBAF0); u16(1); u16(0);        /* magic, version 1 */
    u8(12); u16(0); u16(0); u16(400); u16(400);      /* fps 12, rect 20x20 px */
    u16(2);                                          /* parts: "a" (0,0,0) and "(add)B" rot 0 x 2px y 0 */
    str("a"); u16(0); u16(0); u16(0);
    str("(add)B"); u16(0); u16(40); u16(0);
    u16(1);                                          /* sprite 0: 2 frames */
    u16(2);
    u8(2 | 4); u8(1); u16(0); u8(1); u8(1); u16(0); u16(20); u16(0);      /* append id0 part 1; change id0 x = 1 px */
    u8(4); u8(1); u16(0); u16(40); u16(0);                                 /* change id0 x = 2 px */
    u16(3);                                          /* main: 3 frames */
    u8(2 | 4 | 8); u8(1); u16(0x8000); u8(0);                              /* append id0 sprite 0 */
    u8(1); u16(0x4000 | 0x2000); u16(1571); u16(200); u16(0); u8(128); u8(255); u8(255); u8(128); str("idle");
    u8(0x10);                                        /* stop */
    u8(1); u8(1); u16(0);                            /* remove id0 */
}

int main(void) {
    char err[100];
    Pam p;
    build();
    CHECK(pam_parse(&p, B, n, err, sizeof err) == 0, "parse: %s", err);
    CHECK(p.fps == 12 && p.w == 400 && p.nparts == 2 && p.nsprites == 1 && p.main.nframes == 3, "header/counts");
    CHECK(p.parts[1].additive && !p.parts[0].additive && strcmp(p.parts[1].key, "pam:b") == 0, "(add) flag and key: %s", p.parts[1].key);
    CHECK(pam_find_label(&p, "idle") == 0 && pam_find_label(&p, "nope") == -1 && pam_find_stop(&p, 0) == 1, "label/stop lookup");

    PamDraw dl[8];
    int dropped = 0;
    int k = pam_drawlist(&p, 0, dl, 8, &dropped);
    CHECK(k == 1 && dropped == 0 && dl[0].part == 1 && dl[0].additive, "frame 0: one additive item (%d)", k);
    /* object: rot pi/2 (1.571 rad) at (10,0); child at x 1 + part x 2 = 3 along the rotated x axis -> (10, 3) */
    CHECK(near_(dl[0].m[4], 10.0f) && near_(dl[0].m[5], 3.0f) && near_(dl[0].m[1], 1.0f) && near_(dl[0].m[0], 0.0f), "frame 0 matrix %.3f %.3f %.3f %.3f %.3f %.3f",
          dl[0].m[0], dl[0].m[1], dl[0].m[2], dl[0].m[3], dl[0].m[4], dl[0].m[5]);
    CHECK(dl[0].col[0] == 128 && dl[0].col[1] == 255 && dl[0].col[3] == 128, "colour %d %d %d %d", dl[0].col[0], dl[0].col[1], dl[0].col[2], dl[0].col[3]);
    k = pam_drawlist(&p, 1, dl, 8, NULL);
    CHECK(k == 1 && near_(dl[0].m[5], 4.0f), "frame 1: sprite frame 1 moves the child to 4 px (ty %.3f)", dl[0].m[5]);
    k = pam_drawlist(&p, 2, dl, 8, NULL);
    CHECK(k == 0, "frame 2: removed (%d)", k);
    k = pam_drawlist(&p, 99, dl, 8, NULL);
    CHECK(k == 0, "frame beyond the end clamps to the last frame");
    k = pam_drawlist(&p, 0, dl, 0, &dropped);
    CHECK(k == 0 && dropped == 1, "list full is counted: %d dropped", dropped);

    /* drawing needs images; give the parts 2x2 white opaque ones and draw through the canvas painter onto black */
    static unsigned char px[16];
    memset(px, 255, sizeof px);
    for (int i = 0; i < 2; i++) { p.parts[i].img.w = 2; p.parts[i].img.h = 2; p.parts[i].img.rgba = px; p.parts[i].loaded = 1; }
    Canvas c;
    canvas_init(&c, 20, 20);
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    int nonrigid = 0;
    CHECK(pam_draw(&p, 0, &cp.base, 0, 0, &nonrigid) == 1 && nonrigid == 0, "draw 1 item, rigid");
    /* 2x2 image rotated 90 deg clockwise about (10,3): covers x 8..10, y 3..5; additive */
    const unsigned char *q = c.px + (4 * 20 + 9) * 4;
    CHECK(q[0] == 64 && q[1] == 128 && q[2] == 128, "pixel (9,4) = %d %d %d (additive: red tinted to 128 then alpha 128 = 64, green/blue 128)", q[0], q[1], q[2]);
    CHECK(c.px[(4 * 20 + 15) * 4] == 0, "pixel (15,4) untouched");
    canvas_free(&c);
    for (int i = 0; i < 2; i++) p.parts[i].loaded = 0;      /* the pixels are static: do not free them */

    PamPlayer pl;
    pam_player_init(&pl, &p, 0, 2);
    pam_player_update(&pl, 0.1); CHECK(pl.frame == 1, "player step 1: %d", pl.frame);
    pam_player_update(&pl, 0.1); CHECK(pl.frame == 2, "player step 2: %d", pl.frame);
    pam_player_update(&pl, 0.1); CHECK(pl.frame == 0, "player wraps: %d", pl.frame);
    pam_player_update(&pl, 0.0); CHECK(pl.frame == 0, "dt 0 stays");
    pam_free(&p);

    /* rejects: exactly what tools/pam.py rejects */
    build();
    unsigned char save = B[0];
    B[0] ^= 1; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "bad magic accepted"); B[0] = save;
    B[4] = 2; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "version 2 accepted"); B[4] = 1;
    CHECK(pam_parse(&p, B, n - 1, err, sizeof err) != 0, "truncated file accepted");
    B[n++] = 0; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "trailing byte accepted"); n--;
    CHECK(pam_parse(&p, B, 10, err, sizeof err) != 0, "short file accepted");
    printf("pamtest_c: %s\n", fails ? "FAILED" : "all checks passed");
    return fails ? 1 : 0;
}
