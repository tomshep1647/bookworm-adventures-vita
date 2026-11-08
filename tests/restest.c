/* restest.c - resource layer checks.
 *   1. unit checks: fs_normpath, the manifest parser on a small hand-written document
 *   2. properties/resources.xml from the extracted pak: counts, ids, paths
 *   3. every <Image> in the manifest decodes (JPEG 2000 files are reported as skipped unless an overlay has them)
 * usage: restest DATA_ROOT|PAK [OVERLAY_DIR]   exit status non-zero on any failed check (same results for both)
 * With OVERLAY_DIR (make overlay -> build/overlay) every manifest image must decode, none skipped.
 */
#include "fs.h"
#include "image.h"
#include "resources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static double now_s(void) { return (double)clock() / CLOCKS_PER_SEC; }

static int g_pass, g_fail;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static void check_norm(const char *in, const char *want) {
    char out[256];
    int ok = fs_normpath(out, sizeof out, in);
    if (!want) CHECK(!ok, "normpath(%s) should fail, got %s", in, out);
    else CHECK(ok && strcmp(out, want) == 0, "normpath(%s) = %s, want %s", in, ok ? out : "(fail)", want);
}

static void unit_checks(void) {
    check_norm("images\\\\mainmenu/x", "images/mainmenu/x");
    check_norm("images/hof/../button_mainmenu", "images/button_mainmenu");
    check_norm("./a//b/./c/", "a/b/c");
    check_norm("../x", NULL);
    check_norm("a/../../x", NULL);

    const char *doc =
        "<?xml version=\"1.0\"?>\r\n<!-- <Image id=\"NO\" path=\"no\"/> -->\r\n"
        "<ResourceManifest>\r\n  <Resources id=\"G1\">\r\n"
        "    <SetDefaults path=\"images\\\\sub\" idprefix=\"IMAGE_\" />\r\n"
        "    <Image id=\"A\" path=\"../a\" cols=\"4\"/>\r\n"
        "    <Image id='B' path=\"b&amp;c\" rows=\"3\" extra=\"x\"/>\r\n"
        "  </Resources>\r\n  <Resources id=\"G2\">\r\n"
        "    <SetDefaults path=\"sounds\" idprefix=\"SOUND_\"/>\r\n"
        "    <Sound id=\"S\" path=\"s\" volume=\"10\"></Sound>\r\n"
        "  </Resources>\r\n</ResourceManifest>\r\n";
    ResManifest m;
    int rc = res_parse(&m, doc, strlen(doc));
    CHECK(rc == 0, "parse small doc: %s", m.err);
    CHECK(m.count == 3, "small doc count %d", m.count);
    if (rc == 0 && m.count == 3) {
        const Resource *a = res_find(&m, "IMAGE_A"), *b = res_find(&m, "IMAGE_B"), *s = res_find(&m, "SOUND_S");
        CHECK(a && strcmp(a->path, "images/a") == 0 && a->cols == 4 && a->rows == 1 && strcmp(a->group, "G1") == 0, "IMAGE_A");
        CHECK(b && strcmp(b->path, "images/sub/b&c") == 0 && b->rows == 3 && res_attr(b, "extra") && strcmp(res_attr(b, "extra"), "x") == 0, "IMAGE_B");
        CHECK(s && s->type == RES_SOUND && strcmp(s->group, "G2") == 0 && res_attr(s, "volume") && strcmp(res_attr(s, "volume"), "10") == 0, "SOUND_S");
        CHECK(a && a->line == 6, "IMAGE_A line %d", a ? a->line : -1);
    }
    res_free(&m);

    const char *bad = "<ResourceManifest><Resources id=\"G\"><Image id=\"A\"/></Resources></ResourceManifest>";
    CHECK(res_parse(&m, bad, strlen(bad)) != 0 && strstr(m.err, "needs id and path"), "missing path not reported: %s", m.err);
    res_free(&m);
}

static const char *type_prefix(ResType t) {
    switch (t) {
    case RES_IMAGE: return "IMAGE_";
    case RES_SOUND: return "SOUND_";
    case RES_FONT: return "FONT_";
    default: return "";
    }
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s DATA_ROOT|PAK [OVERLAY_DIR]\n", argv[0]); return 2; }
    char merr[400];
    if (fs_mount(argv[1], merr, sizeof merr) != 0) { printf("FAIL mount: %s\n", merr); return 1; }
    printf("data: %s%s\n", fs_pak_path() ? "pak " : "loose files in ", fs_pak_path() ? fs_pak_path() : fs_root());
    const char *ovl = argc > 2 ? argv[2] : NULL;
    fs_set_overlay(NULL);              /* clash counts and the first checks see the original data only */
    img_clock = now_s;
    unit_checks();

    ResManifest m;
    if (res_load(&m, "properties/resources.xml") != 0) { printf("FAIL manifest: %s\n", m.err); return 1; }
    int n[5] = {0};
    for (int i = 0; i < m.count; i++) {
        const Resource *r = &m.res[i];
        n[r->type]++;
        /* every resource got the idprefix of a SetDefaults in its own group */
        CHECK(strncmp(r->id, type_prefix(r->type), strlen(type_prefix(r->type))) == 0, "line %d: %s has no %s prefix", r->line, r->id, type_prefix(r->type));
        CHECK(res_find(&m, r->id) == r, "line %d: duplicate id %s", r->line, r->id);
    }
    /* counted by grep in the extracted file: 370 <Image, 105 <Sound, 10 <Font */
    CHECK(n[RES_IMAGE] == 370 && n[RES_SOUND] == 105 && n[RES_FONT] == 10 && n[RES_MUSIC] == 0 && n[RES_OTHER] == 0,
          "counts image=%d sound=%d font=%d music=%d other=%d", n[RES_IMAGE], n[RES_SOUND], n[RES_FONT], n[RES_MUSIC], n[RES_OTHER]);
    const Resource *r = res_find(&m, "IMAGE_HOF_BTN_MAINMENU");   /* path="../button_mainmenu" under images/hof */
    CHECK(r && strcmp(r->path, "images/button_mainmenu") == 0 && r->cols == 4, "IMAGE_HOF_BTN_MAINMENU path %s", r ? r->path : "(missing)");
    r = res_find(&m, "SOUND_CROWD_CHEER");
    CHECK(r && res_attr(r, "volume") && strcmp(res_attr(r, "volume"), "10") == 0, "SOUND_CROWD_CHEER volume");

    /* name clashes in the original data (before any overlay) */
    int clash = 0;
    for (int i = 0; i < m.count; i++) {
        r = &m.res[i];
        if (r->type != RES_IMAGE) continue;
        static const char *const ext[] = {".jpg", ".png", ".gif", ".jp2"};
        int have = 0;
        for (int e = 0; e < 4; e++) { char p[1100]; snprintf(p, sizeof p, "%s%s", r->path, ext[e]); have += fs_exists(p); }
        if (have > 1) { clash++; printf("note: %s exists with %d extensions\n", r->path, have); }
    }
    if (ovl) {
        int n = fs_set_overlay(ovl);
        printf("overlay: %d files in %s\n", n, ovl);
        CHECK(n > 0, "overlay %s is empty or missing", ovl);
    }

    /* decode every image */
    int ok = 0, masked = 0, skipped = 0, bad = 0, from_ovl = 0;
    double read_ms = 0, dec_ms = 0, worst_ms = 0; const char *worst = "";
    for (int i = 0; i < m.count; i++) {
        r = &m.res[i];
        if (r->type != RES_IMAGE) continue;
        Image img; char err[512], warn[512];
        if (img_load(&img, r->path, err, sizeof err, warn, sizeof warn) != 0) {
            if (strstr(err, "JPEG 2000")) { skipped++; continue; }
            bad++; printf("FAIL %s (line %d): %s\n", r->id, r->line, err); continue;
        }
        if (warn[0]) printf("warn %s: %s\n", r->id, warn);
        ok++;
        const ImgInfo *in = img_last_info();
        if (!strcmp(in->color_src, "overlay") || !strcmp(in->mask_src, "overlay")) from_ovl++;
        read_ms += in->read_ms; dec_ms += in->decode_ms;
        if (in->decode_ms > worst_ms) { worst_ms = in->decode_ms; worst = r->id; }
        /* any pixel with alpha < 255 means a mask or GIF transparency was applied */
        size_t np = (size_t)img.w * (size_t)img.h;
        for (size_t k = 0; k < np; k++) if (img.rgba[k * 4 + 3] != 255) { masked++; break; }
        /* the cel grid must divide the image */
        CHECK(img.w % r->cols == 0 && img.h % r->rows == 0, "%s: %dx%d not divisible by %dx%d cels", r->id, img.w, img.h, r->cols, r->rows);
        img_free(&img);
    }
    printf("images: %d decoded (%d with alpha), %d JPEG 2000 skipped, %d failed, %d name clashes\n", ok, masked, skipped, bad, clash);
    if (ovl) {
        printf("overlay: %d images used overlay files\n", from_ovl);
        CHECK(skipped == 0, "%d JPEG 2000 images still skipped with the overlay", skipped);
    }
    printf("timing: read %.0f ms, decode %.0f ms for %d images (slowest decode %s %.1f ms; PC CPU time)\n",
           read_ms, dec_ms, ok, worst, worst_ms);
    CHECK(bad == 0, "%d images failed to decode", bad);
    CHECK(masked > 0, "no image got an alpha channel");

    /* one known image with a mask: dialogbox.jpg + dialogbox_.jpg (masks are not always GIF) */
    Image img; char err[512];
    if (img_load(&img, "IMAGES\\DialogBox", err, sizeof err, NULL, 0) == 0) {
        size_t np = (size_t)img.w * (size_t)img.h; int zero = 0, full = 0;
        for (size_t k = 0; k < np; k++) { zero += img.rgba[k * 4 + 3] == 0; full += img.rgba[k * 4 + 3] == 255; }
        CHECK(zero > 0 && full > 0, "dialogbox alpha: %d transparent, %d opaque pixels", zero, full);
        img_free(&img);
    } else CHECK(0, "case-insensitive load of IMAGES\\DialogBox: %s", err);

    res_free(&m);
    fs_shutdown();
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
