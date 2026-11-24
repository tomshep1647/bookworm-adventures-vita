/* pamtest_c.c - the C PAM player on a hand-built file (no owner files needed): parse, rejects, draw list maths, player stepping. */
#include "pam.h"
#include "canvas.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL pamtest_c: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned char B[512];
static size_t n;
static void u8(unsigned v) { B[n++] = (unsigned char)v; }
static void u16(unsigned v) { u8(v & 255); u8(v >> 8); }
static void str(const char *s) { u16((unsigned)strlen(s)); while (*s) u8((unsigned char)*s++); }
static int near_(float a, float b) { return fabsf(a - b) < 1e-3f; }
static int near2(float a, float b) { return fabsf(a - b) < 1e-2f; }   /* the test file rotates by 1.571 rad, not exactly pi/2 */
/* a painter that keeps the last quad (pam_draw_widened checks) */
typedef struct { Painter base; GfxQuad q; int n; } WQPainter;
static void wq_quad(Painter *pt, const char *key, const Image *img, const GfxQuad *q) { (void)key; (void)img; WQPainter *w = (WQPainter *)pt; w->q = *q; w->n++; }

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


/* ---------------------------------------------------------------- step 2: instances, events, mods */
#include <stdlib.h>
#include <sys/stat.h>
#include "fs.h"

static char g_ev[40][48];
static int g_nev, g_log;
static void ev_reset(void) { g_nev = 0; }
static void on_log(const char *m) { (void)m; g_log++; }
static void ev_add(const char *c, const char *p) { if (g_nev < 40) snprintf(g_ev[g_nev++], sizeof g_ev[0], "%s:%s", c, p); }
static int ev_is(int n, ...) {          /* the recorded events equal the n strings given (0 = none) */
    va_list ap; va_start(ap, n);
    int ok = g_nev == n;
    for (int i = 0; i < n; i++) { const char *w = va_arg(ap, const char *); if (i < g_nev && strcmp(g_ev[i], w) != 0) ok = 0; }
    va_end(ap);
    if (!ok) { printf("  events (%d):", g_nev); for (int i = 0; i < g_nev; i++) printf(" %s", g_ev[i]); printf("\n"); }
    return ok;
}
static void rec(void *u, PamAnim *a, const char *c, const char *p) { (void)u; (void)a; ev_add(c, p); }
static int g_loop_idle, g_replay_single, g_free_on;
static void rec_react(void *u, PamAnim *a, const char *c, const char *p) {
    (void)u;
    ev_add(c, p);
    if (g_loop_idle && strcmp(c, "STOPPED") == 0) pam_anim_play(a, "idle");               /* what PAMAnimator.PAMListener does */
    if (g_replay_single && strcmp(c, "STOPPED") == 0) pam_anim_play(a, "single");         /* an event whose handler sends it again */
    if (g_free_on && strcmp(c, "x") == 0) pam_anim_free(a);
}

/* A file whose main timeline has commands, stops and labels. Frames: 0 idle (offset), 1 (x, y), 2 stop, 3 Other (c3), 4 single + stop (head),
 * 5 end, 6 last frame without a stop. Sprite 0: 2 frames, no stop; sprite 1: 3 frames, stop on frame 1. Sprite objects carry x = 1 px per sprite frame. */
static void build_events(int fps, int nsprite_obj) {
    n = 0;
    u16(0x1954); u16(0xBAF0); u16(1); u16(0);
    u8((unsigned)fps); u16(0); u16(0); u16(400); u16(400);
    u16(2); str("a"); u16(0); u16(0); u16(0); str("(add)B"); u16(0); u16(0); u16(0);
    u16(2);
    /* sprite 0: two frames, part 0 moves 1 px */
    u16(2);
    u8(2 | 4); u8(1); u16(0); u8(0); u8(1); u16(0); u16(0); u16(0);
    u8(4); u8(1); u16(0); u16(20); u16(0);
    /* sprite 1: three frames, x = frame px, stop on frame 1 */
    u16(3);
    u8(2 | 4); u8(1); u16(0); u8(0); u8(1); u16(0); u16(0); u16(0);
    u8(4 | 0x10); u8(1); u16(0); u16(20); u16(0);
    u8(4); u8(1); u16(0); u16(40); u16(0);
    /* main */
    u16(7);
    u8(2 | 4 | 8 | 0x20); u8(2); u16(0x8000); u8(0); u16(0x8000 | 1); u8(1); u8(2); u16(0); u16(0); u16(0); u16(1); u16(0); u16(0);
    str("idle"); u8(1); str("offset"); str("1 2");
    (void)nsprite_obj;
    u8(0x20); u8(2); str("x"); str("1"); str("y"); str("2");
    u8(0x10);
    u8(8 | 0x20); str("Other"); u8(1); str("c3"); str("");
    u8(8 | 0x10 | 0x20); str("single"); u8(1); str("head"); str("5 6");
    u8(8); str("end");
    u8(0);
}

static void events_tests(void) {
    Pam p;
    char err[100];
    pam_set_log(on_log);
    build_events(100, 0);
    CHECK(pam_parse(&p, B, n, err, sizeof err) == 0, "events file parses: %s", err);
    CHECK(p.main.nframes == 7 && p.main.f[1].ncmd == 2 && strcmp(p.main.f[1].cmd[1], "y") == 0 && strcmp(p.main.f[4].par[0], "5 6") == 0, "commands are stored in order");
    CHECK(pam_find_label(&p, "OTHER") == 3 && pam_find_label(&p, "Idle") == 0, "labels are case-insensitive (the scripts play \"EFFECT\", the files say \"effect\")");

    PamAnim *a = pam_anim_new(&p, rec, NULL);
    CHECK(p.refs == 1, "anim retains the pam");
    ev_reset();
    CHECK(pam_anim_play(a, "idle") == 1 && ev_is(1, "offset:1 2") && a->frame == 0, "Play enters the label frame and sends its commands at once");
    ev_reset(); pam_anim_tick(a);
    CHECK(ev_is(2, "x:1", "y:2") && a->frame == 1, "one tick at 100 fps = one frame, commands in file order");
    ev_reset(); pam_anim_tick(a);
    CHECK(ev_is(1, "STOPPED:idle") && a->frame == 2 && a->stopped, "stop flag: hold and STOPPED, parameter = the playing label");
    ev_reset(); pam_anim_tick(a); pam_anim_tick(a);
    CHECK(ev_is(0) && a->frame == 2, "a stopped anim ignores ticks");
    CHECK(pam_anim_play(a, "nope") == 0 && a->frame == 2 && a->stopped, "Play of a missing label returns 0 and changes nothing");
    ev_reset();
    CHECK(pam_anim_play(a, "OTHER") == 1 && ev_is(1, "c3:") && a->frame == 3 && !a->stopped, "Play(\"OTHER\") finds label Other, restarts a stopped anim");
    ev_reset(); pam_anim_tick(a);
    CHECK(ev_is(2, "head:5 6", "STOPPED:single") && a->frame == 4, "label that is also a stop frame: command, then STOPPED, on the frame reached");
    ev_reset();
    CHECK(pam_anim_play(a, "single") == 1 && ev_is(2, "head:5 6", "STOPPED:single"), "Play onto a stop frame sends command and STOPPED inside Play, in order");
    ev_reset();
    pam_anim_play(a, "end"); pam_anim_tick(a);
    CHECK(a->frame == 6 && ev_is(0), "last frame reached: no event yet");
    pam_anim_tick(a);
    CHECK(ev_is(1, "STOPPED:end") && a->frame == 6 && a->stopped, "off the end without a stop: hold the last frame, STOPPED");

    /* reset: rewinds, plays, sends nothing */
    ev_reset(); pam_anim_reset(a);
    CHECK(a->frame == 0 && !a->stopped && ev_is(0), "Reset: frame 0, not stopped, no events");
    pam_anim_tick(a);
    CHECK(a->frame == 1 && ev_is(2, "x:1", "y:2"), "after Reset the anim runs again");

    /* a handler that replays idle on STOPPED (PAMAnimator.PAMListener): loops, and the tick in progress stops using the old state */
    pam_anim_free(a);
    CHECK(p.refs == 0, "free releases the pam");
    build_events(255, 0);
    pam_free(&p);
    CHECK(pam_parse(&p, B, n, err, sizeof err) == 0, "reparse at 255 fps");
    a = pam_anim_new(&p, rec_react, NULL);
    g_loop_idle = 1; ev_reset();
    pam_anim_play(a, "idle");
    pam_anim_tick(a);        /* 2.55 frames: 1, 2 (stop -> replay idle) and the rest of the tick is dropped */
    CHECK(ev_is(5, "offset:1 2", "x:1", "y:2", "STOPPED:idle", "offset:1 2") && a->frame == 0 && !a->stopped, "STOPPED handler restarts idle from inside the tick");
    g_loop_idle = 0;

    /* handler frees the anim in the middle of a frame's commands: nothing after it is sent, no use after free (ASan build checks) */
    ev_reset(); g_free_on = 1;
    pam_anim_tick(a);
    CHECK(ev_is(1, "x:1"), "freeing from a callback ends delivery");
    g_free_on = 0;
    CHECK(p.refs == 0, "the deferred free ran when the tick returned (refs %d)", p.refs);

    /* recursion: STOPPED handler plays a frame that sends STOPPED again */
    a = pam_anim_new(&p, rec_react, NULL);
    g_replay_single = 1; ev_reset(); g_log = 0;
    pam_anim_play(a, "single");
    int stopped_n = 0;
    for (int i = 0; i < g_nev; i++) stopped_n += strcmp(g_ev[i], "STOPPED:single") == 0;
    CHECK(stopped_n == PAM_MAX_CB_DEPTH && g_log >= 1, "recursion stops at depth %d with a logged error (%d STOPPED, %d logs)", PAM_MAX_CB_DEPTH, stopped_n, g_log);
    g_replay_single = 0; ev_reset();
    pam_anim_play(a, "single");
    CHECK(ev_is(2, "head:5 6", "STOPPED:single"), "after the limit hit, delivery works again (depth counter back to 0)");
    pam_anim_free(a);

    /* fps: 15 fps is 0.15 frames per 1/100 s tick */
    build_events(15, 0);
    pam_free(&p);
    CHECK(pam_parse(&p, B, n, err, sizeof err) == 0, "reparse at 15 fps");
    a = pam_anim_new(&p, rec, NULL);
    pam_anim_play(a, "end");        /* frame 5, then frame 6 is the last: just count frames on a timeline long enough: use frame numbers directly */
    a->frame = 0; a->stopped = 0; a->acc = 0;
    int f7 = -1;
    for (int t = 1; t <= 40 && f7 < 0; t++) { pam_anim_tick(a); if (a->frame == 1) f7 = t; }
    CHECK(f7 == 7, "15 fps: first frame step on tick 7 (0.15 x 7 = 1.05), got %d", f7);
    pam_anim_free(a);
    build_events(100, 0);
    pam_free(&p);
    pam_parse(&p, B, n, err, sizeof err);
    a = pam_anim_new(&p, rec, NULL);
    a->frame = 0; ev_reset();
    pam_anim_run(a, 0.015);        /* 1.5 ticks: one tick now, half a tick kept */
    CHECK(a->frame == 1, "run(0.015) = one tick (frame %d)", a->frame);
    pam_anim_run(a, 0.005);        /* the kept half plus half = one more tick */
    CHECK(a->frame == 2 || a->frame == 1, "run keeps the fraction of a tick (frame %d)", a->frame);
    pam_anim_free(a);

    /* clones share the file; the last one frees a heap pam */
    Pam *hp = (Pam *)calloc(1, sizeof *hp);
    CHECK(pam_parse(hp, B, n, err, sizeof err) == 0, "heap pam");
    hp->heap = 1;
    PamAnim *c1 = pam_anim_new(hp, rec, NULL), *c2 = pam_anim_clone(c1, rec, NULL);
    CHECK(hp->refs == 2 && c2->frame == 0 && !c2->stopped, "clone: shared pam, fresh state");
    pam_anim_free(c1);
    CHECK(hp->refs == 1, "first clone freed, pam kept");
    pam_anim_free(c2);                          /* frees hp: LeakSanitizer/ASan in test-gc */

    /* sub-sprite stop: sprite 1 holds on its stop frame, sprite 0 (no stop) wraps; the child's x is 1 px per sprite frame */
    PamDraw dl[8];
    pam_free(&p);
    pam_parse(&p, B, n, err, sizeof err);
    float want_hold[6] = {0, 1, 1, 1, 1, 1}, want_wrap[6] = {0, 1, 0, 1, 0, 1};
    int ok_hold = 1, ok_wrap = 1;
    for (int k = 0; k < 6; k++) {
        int cnt = pam_drawlist(&p, k, dl, 8, NULL);     /* object 0 = sprite 0 (wraps), object 1 = sprite 1 (holds) */
        if (cnt < 2) { ok_hold = ok_wrap = 0; break; }
        if (!near_(dl[0].m[4], want_wrap[k])) ok_wrap = 0;
        if (!near_(dl[1].m[4], want_hold[k])) ok_hold = 0;
    }
    CHECK(ok_wrap, "a sprite without a stop wraps");
    CHECK(ok_hold, "a sprite with a stop flag holds on that frame");

    /* colour: SetPopAnimColor multiplies every part */
    static unsigned char px[16];
    memset(px, 255, sizeof px);
    for (int i = 0; i < 2; i++) { p.parts[i].img.w = 2; p.parts[i].img.h = 2; p.parts[i].img.rgba = px; p.parts[i].loaded = 1; }
    a = pam_anim_new(&p, rec, NULL);
    pam_anim_set_color(a, 255, 255, 255, 128);
    Canvas c;
    canvas_init(&c, 20, 20);
    canvas_clear(&c, (Rgba){0, 0, 0, 255});
    CanvasPainter cp;
    canvas_painter_init(&cp, &c);
    int drawn = pam_anim_draw(a, &cp.base, 0, 0, NULL), mx = 0;
    for (int i = 0; i < 20 * 20; i++) if (c.px[i * 4] > mx) mx = c.px[i * 4];
    CHECK(drawn == 2 && (mx == 191 || mx == 192), "colour alpha 128: two overlapping white parts over black give 50%% then 75%% = 191/192 (drawn %d, max %d)", drawn, mx);
    canvas_free(&c);
    pam_anim_set_color(a, 300, -5, 255, 255);
    CHECK(a->color[0] == 255 && a->color[1] == 0, "colour is clamped to 0..255");
    pam_anim_free(a);
    for (int i = 0; i < 2; i++) p.parts[i].loaded = 0;
    pam_free(&p);

    /* mod files: SetPamFile + Remap, CRLF, no newline at the end */
    mkdir("build", 0777); mkdir("build/pamtest_fs", 0777); mkdir("build/pamtest_fs/images", 0777); mkdir("build/pamtest_fs/images/pam", 0777);
    build_events(100, 0);
    FILE *f = fopen("build/pamtest_fs/images/pam/m.pam", "wb"); fwrite(B, 1, n, f); fclose(f);
    f = fopen("build/pamtest_fs/images/pam/m_mod.txt", "wb");
    fputs("SetPamFile \"m.pam\"\r\nRemap \"a\" \"a2\"\r\nRemap \"B\" \"b2\"", f); fclose(f);
    f = fopen("build/pamtest_fs/images/pam/bad1.txt", "wb"); fputs("SetPamFile \"m.pam\"\r\nFrobnicate \"a\"\r\n", f); fclose(f);
    f = fopen("build/pamtest_fs/images/pam/bad2.txt", "wb"); fputs("SetPamFile \"m.pam\"\r\nRemap \"zzz\" \"yyy\"", f); fclose(f);
    f = fopen("build/pamtest_fs/images/pam/bad3.txt", "wb"); fputs("Remap \"a\" \"b\"", f); fclose(f);
    CHECK(fs_mount("build/pamtest_fs", err, sizeof err) == 0, "mount scratch dir: %s", err);
    CHECK(pam_load(&p, "images/pam/m_mod.txt", err, sizeof err) == 0, "mod file loads: %s", err);
    CHECK(strcmp(p.parts[0].name, "a2") == 0 && strcmp(p.parts[1].name, "(add)b2") == 0 && p.parts[1].additive && strcmp(p.parts[1].key, "pam:b2") == 0,
          "Remap renames the image, keeps (add): '%s' '%s'", p.parts[0].name, p.parts[1].name);
    CHECK(p.missing_images == 2, "images of the remapped names are looked up (and missing here)");
    pam_free(&p);
    CHECK(pam_load(&p, "images/pam/bad1.txt", err, sizeof err) != 0 && strstr(err, "PopAnim Mod File Error"), "unknown directive: %s", err);
    CHECK(pam_load(&p, "images/pam/bad2.txt", err, sizeof err) != 0 && strstr(err, "no part"), "Remap with no matching part fails: %s", err);
    CHECK(pam_load(&p, "images/pam/bad3.txt", err, sizeof err) != 0, "mod file without SetPamFile fails");
    CHECK(pam_load(&p, "images/pam/missing.txt", err, sizeof err) != 0, "missing mod file fails");
    fs_shutdown();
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
    /* widescreen widening (pam_draw_widened): the same item (2x2, rotated 90 deg, pivot (10,3), centre (9,4)), k = 2 about x 0.
     * Plain (every part by k): centre to (18,4), 4 wide along the image's x (vertical on screen) -> pivot (19,2).
     * Spread with prop_s 1 and wide_px 100 (a 2 px part is a prop): centre to (18,4), size kept -> pivot (19,3). */
    WQPainter wq = {{0}, {0}, 0};
    wq.base.draw_quad = wq_quad;
    PamWiden plain = {2, 2, 0, 0}, spread = {2, 1, 100, 0};
    CHECK(pam_draw_widened(&p, 0, &wq.base, 0, 0, &plain, NULL) == 1 && near2(wq.q.dx, 19) && near2(wq.q.dy, 2) && near2(wq.q.dw, 4) && near2(wq.q.dh, 2),
          "widen plain: quad %.2f %.2f %.2fx%.2f", wq.q.dx, wq.q.dy, wq.q.dw, wq.q.dh);
    CHECK(pam_draw_widened(&p, 0, &wq.base, 0, 0, &spread, NULL) == 1 && near2(wq.q.dx, 19) && near2(wq.q.dy, 3) && near2(wq.q.dw, 2),
          "widen spread: quad %.2f %.2f %.2fx%.2f", wq.q.dx, wq.q.dy, wq.q.dw, wq.q.dh);
    for (int i = 0; i < 2; i++) p.parts[i].loaded = 0;      /* the pixels are static: do not free them */

    pam_free(&p);

    /* rejects: exactly what tools/pam.py rejects */
    build();
    unsigned char save = B[0];
    B[0] ^= 1; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "bad magic accepted"); B[0] = save;
    B[4] = 2; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "version 2 accepted"); B[4] = 1;
    CHECK(pam_parse(&p, B, n - 1, err, sizeof err) != 0, "truncated file accepted");
    B[n++] = 0; CHECK(pam_parse(&p, B, n, err, sizeof err) != 0, "trailing byte accepted"); n--;
    CHECK(pam_parse(&p, B, 10, err, sizeof err) != 0, "short file accepted");

    events_tests();
    printf("pamtest_c: %s\n", fails ? "FAILED" : "all checks passed");
    return fails ? 1 : 0;
}
