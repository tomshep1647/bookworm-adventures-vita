/* viewer.c - see viewer.h */
#include "viewer.h"
#include "fs.h"
#include <stdio.h>
#include <string.h>

#define WHITE FB_RGB(255, 255, 255)
#define GREY FB_RGB(170, 170, 170)
#define RED FB_RGB(255, 90, 90)
#define YELLOW FB_RGB(255, 220, 90)
#define HEADER_H 112

static void load_current(Viewer *v) {
    img_free(&v->img);
    v->have_img = 0;
    v->img_msg[0] = 0;
    if (!v->have_manifest) return;
    char err[512], warn[512];
    int rc = img_load(&v->img, v->m.res[v->idx].path, err, sizeof err, warn, sizeof warn);
    v->info = *img_last_info();
    if (rc == 0) {
        v->have_img = 1;
        snprintf(v->img_msg, sizeof v->img_msg, "%s", warn);
    } else {
        snprintf(v->img_msg, sizeof v->img_msg, "%s", err);
    }
}

void viewer_init(Viewer *v, const char *root, const char *want) {
    memset(v, 0, sizeof *v);
    snprintf(v->root, sizeof v->root, "%s", root);
    char err[400];
    if (fs_mount(root, err, sizeof err) != 0) {
        snprintf(v->source, sizeof v->source, "pak error");
        snprintf(v->m.err, sizeof v->m.err, "%.250s", err);
        return;
    }
    if (fs_pak_path())
        snprintf(v->source, sizeof v->source, "pak %s (%d files, index %u KB)", fs_pak_path(), fs_pak_files(),
                 (unsigned)(fs_pak_index_bytes() / 1024));
    else
        snprintf(v->source, sizeof v->source, "loose files in %s (no main.pak)", fs_root());
    if (fs_overlay_path()) {
        size_t n = strlen(v->source);
        snprintf(v->source + n, sizeof v->source - n, " + overlay %d files", fs_overlay_files());
    }
    if (res_load(&v->m, "properties/resources.xml") != 0) return;   /* message stays in v->m.err */
    v->have_manifest = 1;
    v->idx = -1;
    const Resource *r = want ? res_find(&v->m, want) : NULL;
    if (r && r->type == RES_IMAGE) v->idx = (int)(r - v->m.res);
    else
        for (int i = 0; i < v->m.count; i++) if (v->m.res[i].type == RES_IMAGE) { v->idx = i; break; }
    if (v->idx < 0) { v->have_manifest = 0; snprintf(v->m.err, sizeof v->m.err, "no images in resources.xml"); return; }
    load_current(v);
}

void viewer_step(Viewer *v, int delta) {
    if (!v->have_manifest || delta == 0) return;
    int dir = delta > 0 ? 1 : -1, left = delta > 0 ? delta : -delta, idx = v->idx;
    while (left > 0) {
        idx = (idx + dir + v->m.count) % v->m.count;
        if (v->m.res[idx].type == RES_IMAGE) left--;
    }
    v->idx = idx;
    load_current(v);
}

void viewer_draw(const Viewer *v, Fb *fb, const char *title, const char *controls) {
    char buf[700];
    fb_fill(fb, 0, 0, fb->w, HEADER_H, FB_RGB(24, 28, 40));
    fb_text(fb, 8, 6, title, WHITE, 2);
    fb_text(fb, 8, 26, controls, GREY, 1);
    fb_text(fb, 8, 38, v->source, GREY, 1);
    int y = 50;
    if (!v->have_manifest) {
        snprintf(buf, sizeof buf, "data root %s: %s", v->root, v->m.err[0] ? v->m.err : "not loaded");
        fb_text(fb, 8, y, buf, RED, 1);
    } else {
        const Resource *r = &v->m.res[v->idx];
        int n = 0, pos = 0;
        for (int i = 0; i < v->m.count; i++) if (v->m.res[i].type == RES_IMAGE) { n++; if (i == v->idx) pos = n; }
        if (v->have_img)
            snprintf(buf, sizeof buf, "%d/%d  %s  %dx%d  cels %dx%d  %s  (read %.1f ms, decode %.1f ms%s)", pos, n, r->id,
                     v->img.w, v->img.h, r->cols, r->rows, r->path, v->info.read_ms, v->info.decode_ms,
                     strcmp(v->info.color_src, "overlay") && strcmp(v->info.mask_src, "overlay") ? "" : ", overlay");
        else
            snprintf(buf, sizeof buf, "%d/%d  %s  %s", pos, n, r->id, r->path);
        fb_text(fb, 8, y, buf, WHITE, 1);
        if (v->img_msg[0]) { y += 10; fb_text(fb, 8, y, v->img_msg, v->have_img ? YELLOW : RED, 1); }
    }
    y += 12;
    for (int i = 0; i < VIEWER_LINES && y < HEADER_H - 8; i++)
        if (v->line[i][0]) { fb_text(fb, 8, y, v->line[i], v->line_color[i] ? v->line_color[i] : GREY, 1); y += 10; }

    /* image area: checkerboard, image centred, shrunk to fit (never enlarged) */
    int ax = 0, ay = HEADER_H, aw = fb->w, ah = fb->h - HEADER_H;
    fb_checker(fb, ax, ay, aw, ah, 16, FB_RGB(0x66, 0x66, 0x66), FB_RGB(0x99, 0x99, 0x99));
    if (v->have_img) {
        int dw = v->img.w, dh = v->img.h;
        if (dw > aw) { dh = (int)((long)dh * aw / dw); dw = aw; }
        if (dh > ah) { dw = (int)((long)dw * ah / dh); dh = ah; }
        fb_blit(fb, v->img.rgba, v->img.w, v->img.h, ax + (aw - dw) / 2, ay + (ah - dh) / 2, dw, dh);
    }
}

void viewer_free(Viewer *v) {
    img_free(&v->img);
    if (v->have_manifest || v->m.res) res_free(&v->m);
    fs_shutdown();
}
