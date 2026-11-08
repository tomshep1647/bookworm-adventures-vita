/* resview.c - PC viewer for images listed in properties/resources.xml.
 *   build/resview [DATA] [IMAGE_ID]      DATA: a .pak or a directory (with main.pak or extracted files)
 *                                        default: input/main.pak, else build/extracted; IMAGE_DIALOG
 * Left/Right: previous/next image, Esc: quit. The image is drawn centred over a checkerboard so the alpha
 * mask is visible; the window title shows the id, size, cel grid and any load error.
 * The logical screen is 800x600 for now. TODO(verify): gAppWidth/gAppHeight are set by the C++ engine
 * (main.lua only reads them); find the real values before the game loop depends on them.
 */
#include "fs.h"
#include "gfx.h"
#include "image.h"
#include "resources.h"
#include <stdio.h>
#include <string.h>

#define SCREEN_W 800
#define SCREEN_H 600

static GfxTexture *g_tex;
static int g_w, g_h;

static void show(const ResManifest *m, int idx) {
    const Resource *r = &m->res[idx];
    char title[1400], err[512], warn[512];
    gfx_texture_destroy(g_tex); g_tex = NULL; g_w = g_h = 0;
    Image img;
    if (img_load(&img, r->path, err, sizeof err, warn, sizeof warn) == 0) {
        g_tex = gfx_texture_create(img.w, img.h, img.rgba);
        g_w = img.w; g_h = img.h;
        snprintf(title, sizeof title, "%s  %dx%d  cels %dx%d  [%s]%s%s", r->id, img.w, img.h, r->cols, r->rows,
                 r->path, warn[0] ? "  " : "", warn);
        img_free(&img);
    } else {
        snprintf(title, sizeof title, "%s  ERROR: %s", r->id, err);
    }
    printf("%s\n", title);
    gfx_set_title(title);
}

static int step(const ResManifest *m, int idx, int dir) {
    for (int i = 0; i < m->count; i++) {
        idx = (idx + dir + m->count) % m->count;
        if (m->res[idx].type == RES_IMAGE) return idx;
    }
    return idx;
}

int main(int argc, char **argv) {
    const char *root = argc > 1 ? argv[1] : NULL;
    if (!root) { FILE *f = fopen("input/main.pak", "rb"); root = f ? "input/main.pak" : "build/extracted"; if (f) fclose(f); }
    const char *want = argc > 2 ? argv[2] : "IMAGE_DIALOG";
    char err[400];
    if (fs_mount(root, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    printf("data: %s\n", fs_pak_path() ? fs_pak_path() : fs_root());
    ResManifest m;
    if (res_load(&m, "properties/resources.xml") != 0) { fprintf(stderr, "%s\n", m.err); return 1; }
    const Resource *r = res_find(&m, want);
    if (!r || r->type != RES_IMAGE) { fprintf(stderr, "no image resource %s\n", want); res_free(&m); return 1; }
    int idx = (int)(r - m.res);

    if (gfx_init("resview", SCREEN_W, SCREEN_H, SCREEN_W, SCREEN_H) != 0) { res_free(&m); return 1; }
    show(&m, idx);
    for (int running = 1; running;) {
        GfxEvent ev;
        while (gfx_poll(&ev) != GFX_EV_NONE) {
            if (ev.type == GFX_EV_QUIT || (ev.type == GFX_EV_KEY && ev.key == GFX_KEY_ESCAPE)) running = 0;
            else if (ev.type == GFX_EV_KEY && (ev.key == GFX_KEY_RIGHT || ev.key == GFX_KEY_LEFT)) {
                idx = step(&m, idx, ev.key == GFX_KEY_RIGHT ? 1 : -1);
                show(&m, idx);
            }
        }
        gfx_clear(0, 0, 0);
        for (int y = 0; y < SCREEN_H; y += 16)
            for (int x = 0; x < SCREEN_W; x += 16) {
                unsigned char c = ((x ^ y) & 16) ? 0x99 : 0x66;
                gfx_fill_rect(x, y, 16, 16, c, c, c, 255);
            }
        if (g_tex) {
            int dw = g_w, dh = g_h;   /* shrink to fit, never enlarge */
            if (dw > SCREEN_W) { dh = dh * SCREEN_W / dw; dw = SCREEN_W; }
            if (dh > SCREEN_H) { dw = dw * SCREEN_H / dh; dh = SCREEN_H; }
            gfx_draw(g_tex, 0, 0, g_w, g_h, (SCREEN_W - dw) / 2, (SCREEN_H - dh) / 2, dw, dh);
        }
        gfx_present();
    }
    gfx_texture_destroy(g_tex);
    gfx_shutdown();
    res_free(&m);
    fs_shutdown();
    return 0;
}
