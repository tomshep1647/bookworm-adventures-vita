/* findpos.c - find where main-menu images sit in a native 800x600 screenshot (docs/mainmenu.md step 2).
 *   build/findpos SCREENSHOT.png [DATA] [OUT.png] [IMAGE_ID ...]
 * For each image: composite it over IMAGE_MM_BG at every position (coarse pass on sampled opaque pixels, then a full
 * pass on the best candidates) and compare with the screenshot. Reports the best position, the mean error over the
 * image's visible pixels and the share of pixels within 12 levels (a native screenshot of the right spot gives a
 * high share; differences come from decoders and anything drawn on top). OUT.png = screenshot with the boxes.
 * Reads the owner's screenshot from reference/ (not in git); prints positions only.
 */
#include "canvas.h"
#include "font.h"
#include "fs.h"
#include "image.h"
#include "resources.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 800
#define H 600

typedef struct { int x, y; long score; } Cand;

static int load_id(const ResManifest *m, const char *idc, Image *img) {
    /* "ID@cel": one cel of a strip/grid image (row-major), for buttons */
    char id[128]; int cel = -1;
    snprintf(id, sizeof id, "%s", idc);
    char *at = strchr(id, '@');
    if (at) { cel = atoi(at + 1); *at = 0; }
    const Resource *r = res_find(m, id);
    char err[512];
    if (!r) { printf("%-24s not in resources.xml\n", id); return -1; }
    if (img_load(img, r->path, err, sizeof err, NULL, 0) != 0) { printf("%-24s %s\n", id, err); return -1; }
    if (cel >= 0) {
        int cols = r->cols ? r->cols : 1, rows = r->rows ? r->rows : 1, cw = img->w / cols, ch = img->h / rows;
        unsigned char *px = (unsigned char *)malloc((size_t)cw * (size_t)ch * 4);
        int cx = (cel % cols) * cw, cy = (cel / cols) * ch;
        for (int y = 0; y < ch; y++) memcpy(px + (size_t)y * cw * 4, img->rgba + ((size_t)(cy + y) * img->w + cx) * 4, (size_t)cw * 4);
        free(img->rgba); img->rgba = px; img->w = cw; img->h = ch;
    }
    return 0;
}

/* error of the composite (img over bg at x,y) against shot, over pixels with alpha > 0 */
static void full_error(const Image *img, const Image *bg, const Image *shot, int x, int y, double *mean, double *within) {
    long sum = 0, n = 0, ok = 0;
    for (int j = 0; j < img->h; j++) {
        int sy = y + j;
        if (sy < 0 || sy >= H) continue;
        for (int i = 0; i < img->w; i++) {
            int sx = x + i;
            if (sx < 0 || sx >= W) continue;
            const unsigned char *p = img->rgba + ((size_t)j * img->w + i) * 4;
            if (p[3] < 16) continue;
            const unsigned char *b = bg->rgba + ((size_t)sy * W + sx) * 4, *s = shot->rgba + ((size_t)sy * W + sx) * 4;
            int e = 0;
            for (int c = 0; c < 3; c++) {
                int comp = (p[c] * p[3] + b[c] * (255 - p[3]) + 127) / 255;
                int d = comp - s[c];
                e += d < 0 ? -d : d;
            }
            sum += e; n++;
            if (e <= 3 * 12) ok++;
        }
    }
    *mean = n ? (double)sum / n / 3.0 : 999;
    *within = n ? (double)ok / n : 0;
}

typedef struct { int x, y, w, h; } Box;
static int overlaps(int x, int y, int w, int h, const Box *b, int nb) {
    for (int i = 0; i < nb; i++) {
        int ox = (x + w < b[i].x + b[i].w ? x + w : b[i].x + b[i].w) - (x > b[i].x ? x : b[i].x);
        int oy = (y + h < b[i].y + b[i].h ? y + h : b[i].y + b[i].h) - (y > b[i].y ? y : b[i].y);
        if (ox > w / 2 && oy > h / 2) return 1;
    }
    return 0;
}
/* best position; *runner = best share of matching pixels at a candidate more than 8 px away (ambiguity) */
static Box g_region = {-10000, -10000, 30000, 30000};   /* search window for the top-left corner */
static int find(const Image *img, const Image *bg, const Image *shot, const Box *prev, int nprev, int *bx, int *by,
                double *mean, double *within, double *runner) {
    /* sample up to 300 opaque pixels spread over the image */
    int sx[300], sy[300], ns = 0, total = 0;
    for (int j = 0; j < img->h; j++)
        for (int i = 0; i < img->w; i++) total += img->rgba[((size_t)j * img->w + i) * 4 + 3] >= 250;
    if (!total) return -1;
    int step = total / 300 + 1, k = 0;
    for (int j = 0; j < img->h && ns < 300; j++)
        for (int i = 0; i < img->w && ns < 300; i++)
            if (img->rgba[((size_t)j * img->w + i) * 4 + 3] >= 250 && k++ % step == 0) { sx[ns] = i; sy[ns] = j; ns++; }
    Cand best[8];
    for (int c = 0; c < 8; c++) best[c].score = -1;
    int y0 = -img->h / 2 > g_region.y ? -img->h / 2 : g_region.y, y1 = H - img->h / 2 < g_region.y + g_region.h ? H - img->h / 2 : g_region.y + g_region.h;
    int x0 = -img->w / 2 > g_region.x ? -img->w / 2 : g_region.x, x1 = W - img->w / 2 < g_region.x + g_region.w ? W - img->w / 2 : g_region.x + g_region.w;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            long sc = 0;
            long cut = best[7].score >= 0 ? best[7].score : -1;
            int used = 0;
            for (int s = 0; s < ns; s++) {
                int px = x + sx[s], py = y + sy[s];
                if (px < 0 || py < 0 || px >= W || py >= H) { sc += 3 * 128; continue; }
                const unsigned char *p = img->rgba + ((size_t)sy[s] * img->w + sx[s]) * 4;
                const unsigned char *q = shot->rgba + ((size_t)py * W + px) * 4;
                for (int c = 0; c < 3; c++) { int d = p[c] - q[c]; sc += d < 0 ? -d : d; }
                used++;
                if (cut >= 0 && sc > cut) break;
            }
            if (!used || (cut >= 0 && sc > cut)) continue;
            if (nprev && overlaps(x, y, img->w, img->h, prev, nprev)) continue;
            /* insert into the best 8 */
            int at = 7;
            while (at > 0 && (best[at - 1].score < 0 || sc < best[at - 1].score)) { best[at] = best[at - 1]; at--; }
            best[at].x = x; best[at].y = y; best[at].score = sc;
        }
    double bm = 999, bw = 0, cw[8] = {0};
    for (int c = 0; c < 8 && best[c].score >= 0; c++) {
        double m;
        full_error(img, bg, shot, best[c].x, best[c].y, &m, &cw[c]);
        if (m < bm) { bm = m; bw = cw[c]; *bx = best[c].x; *by = best[c].y; }
    }
    *runner = 0;
    for (int c = 0; c < 8 && best[c].score >= 0; c++) {
        int dx = best[c].x - *bx, dy = best[c].y - *by;
        if ((dx > 8 || dx < -8 || dy > 8 || dy < -8) && cw[c] > *runner) *runner = cw[c];
    }
    *mean = bm; *within = bw;
    return 0;
}

static void rect(Canvas *c, int x, int y, int w, int h, Rgba col) {
    canvas_fill_rect(c, x, y, w, 2, col, 0); canvas_fill_rect(c, x, y + h - 2, w, 2, col, 0);
    canvas_fill_rect(c, x, y, 2, h, col, 0); canvas_fill_rect(c, x + w - 2, y, 2, h, col, 0);
}
typedef struct { Canvas *c; } Ctx;
static void blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    Rgba y = {255, 255, 0, 255};
    canvas_blit(((Ctx *)ctx)->c, img, sx, sy, sw, sh, dx, dy, &y, 0);
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s SCREENSHOT.png [DATA] [OUT.png] [IMAGE_ID ...]\n", argv[0]); return 2; }
    const char *data = argc > 2 ? argv[2] : "input/main.pak";
    const char *out = argc > 3 ? argv[3] : "build/findpos.png";
    static const char *defaults[] = {"IMAGE_MM_LOGO", "IMAGE_MM_TOME", "IMAGE_MM_LOCKED_LEFT", "IMAGE_MM_LOCKED_RIGHT",
        "IMAGE_MM_CLICKHERE", "IMAGE_MM_SCROLL", "IMAGE_MM_SCROLLBACK", "IMAGE_MM_TOME_TEXT", "IMAGE_MM_ADVENTURE",
        "IMAGE_FILM_REEL", "IMAGE_MM_ADV_COMPLETE", "IMAGE_MM_EXP_PACK_AVAILABLE", "IMAGE_TS_DELUXE", NULL};
    /* "ID*N" searches up to N non-overlapping copies */
    char err[400];
    if (fs_mount(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");   /* PC: make overlay writes the JPEG 2000 PNGs there */
    ResManifest m;
    if (res_load(&m, "properties/resources.xml") != 0) { fprintf(stderr, "%s\n", m.err); return 1; }
    /* the screenshot is the owner's file outside the data: read it directly */
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    fclose(f);
    Image shot, bg;
    if (img_decode_memory(&shot, buf, (size_t)len, err, sizeof err) != 0 || shot.w != W || shot.h != H) {
        fprintf(stderr, "%s: %s (need 800x600)\n", argv[1], err); return 1;
    }
    free(buf);
    if (load_id(&m, "IMAGE_MM_BG", &bg) != 0) return 1;
    double bm, bw;
    full_error(&bg, &bg, &shot, 0, 0, &bm, &bw);
    printf("%-26s at (%4d,%4d) %3dx%-3d  mean error %5.1f  within 12: %5.1f%%   (background vs screenshot)\n",
           "IMAGE_MM_BG", 0, 0, bg.w, bg.h, bm, bw * 100);

    /* comparison picture: background plus every image placed so far (layer order = argument order) */
    Canvas comp;
    canvas_init(&comp, W, H);
    canvas_blit(&comp, getenv("FINDPOS_SHOT") ? &shot : &bg, 0, 0, W, H, 0, 0, NULL, 0);   /* FINDPOS_SHOT=1: compare against the screenshot itself (battle screens) */
    Image compimg = {W, H, comp.px};
    Canvas c;
    canvas_init(&c, W, H);
    canvas_blit(&c, &shot, 0, 0, W, H, 0, 0, NULL, 0);
    Font label;
    int have_label = font_load(&label, "fonts/Humanst521BT10.txt") == 0;
    /* --all: composite over the background; --all-shot: over the screenshot itself, so only the image's own
     * (mostly opaque) pixels count - for things drawn on top of something that is not in the background */
    if (argc > 8 && (strcmp(argv[4], "--all") == 0 || strcmp(argv[4], "--all-shot") == 0)) {
        const Image *under = strcmp(argv[4], "--all-shot") == 0 ? &shot : &bg;
        g_region = (Box){atoi(argv[5]), atoi(argv[6]), atoi(argv[7]), atoi(argv[8])};
        printf("every pak image whose top-left lies in (%d,%d)+%dx%d:\n", g_region.x, g_region.y, g_region.w, g_region.h);
        for (int i = 0; i < fs_pak_files(); i++) {
            const char *nm = fs_pak_name(i);
            size_t k = strlen(nm);
            const char *base = strrchr(nm, '/');
            base = base ? base + 1 : nm;
            if (k < 5 || strncmp(nm, "images/", 7) != 0 || base[0] == '_' || (k > 5 && nm[k - 5] == '_')) continue;
            if (strcmp(nm + k - 4, ".jpg") && strcmp(nm + k - 4, ".png") && strcmp(nm + k - 4, ".gif")) continue;
            char path[600]; snprintf(path, sizeof path, "%.*s", (int)(k - 4), nm);
            Image img;
            if (img_load(&img, path, err, sizeof err, NULL, 0) != 0) continue;
            if (img.w > 400 || img.h > 300 || img.w * img.h < 60) { img_free(&img); continue; }
            int x, y; double mean, within, runner;
            if (find(&img, under, &shot, NULL, 0, &x, &y, &mean, &within, &runner) == 0 && within >= 0.6 && runner < within - 0.10)
                printf("  %-50s at (%4d,%4d) %3dx%-3d within 12: %5.1f%%\n", path, x, y, img.w, img.h, within * 100);
            img_free(&img);
        }
        return 0;
    }
    const char **ids = argc > 4 ? (const char **)(argv + 4) : defaults;
    int nids = argc > 4 ? argc - 4 : (int)(sizeof defaults / sizeof defaults[0]) - 1;
    for (int i = 0; i < nids; i++) {
        char id[128]; int copies = 1;
        snprintf(id, sizeof id, "%s", ids[i]);
        char *star = strchr(id, '*');
        if (star) { copies = atoi(star + 1); *star = 0; if (copies < 1) copies = 1; }
        Image img;
        if (load_id(&m, id, &img) != 0) continue;
        Box found[8]; int nf = 0;
        for (int k = 0; k < copies && k < 8; k++) {
            int x = 0, y = 0;
            double mean, within, runner;
            if (find(&img, &compimg, &shot, found, nf, &x, &y, &mean, &within, &runner) != 0) { printf("%-26s no opaque pixels\n", id); break; }
            if (k > 0 && within < 0.4) break;      /* no further copy */
            /* another spot matching nearly as well means the image is too plain to place - unless several copies were
             * asked for, where the other spot is simply the next copy */
            int ambiguous = copies == 1 && runner > within - 0.10;
            int good = within >= 0.80 && !ambiguous;
            printf("%-26s at (%4d,%4d) %3dx%-3d  mean error %5.1f  within 12: %5.1f%% (next best elsewhere %5.1f%%)  %s\n",
                   id, x, y, img.w, img.h, mean, within * 100, runner * 100,
                   ambiguous ? "AMBIGUOUS (too plain to place)" : good ? "FOUND" : within >= 0.4 ? "partly (covered or different state)" : "not visible");
            found[nf++] = (Box){x, y, img.w, img.h};
            if (within >= 0.4 && !ambiguous) {
                canvas_blit(&comp, &img, 0, 0, img.w, img.h, x, y, NULL, 0);
                rect(&c, x, y, img.w, img.h, good ? (Rgba){0, 255, 0, 255} : (Rgba){255, 160, 0, 255});
                if (have_label) { Ctx t = {&c}; font_draw(&label, id + 6, x + 4, y + 14, blit, &t); }
            }
        }
        img_free(&img);
    }
    canvas_write_png(&c, out);
    printf("wrote %s\n", out);
    return 0;
}
