/* image.c - see image.h. Decoding is done by stb_image (JPEG baseline/progressive, PNG, GIF first frame).
 * JPEG 2000 (42 .jp2 files in the pak, half of them masks) cannot be decoded here: `make overlay` converts them
 * to PNG and fs serves the PNG (see fs.h). A file is recognised as JPEG 2000 by its signature, not its name. */
#include "image.h"
#include "fs.h"
#include <stdlib.h>
#include <string.h>

#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STB_IMAGE_IMPLEMENTATION
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

/* Extension probe order. TODO(verify): SexyApp's ImageLib::GetImage tries its formats in a fixed order;
 * only matters if a name exists with two extensions. tests/restest.c reports any such clash. */
static const char *const COLOR_EXT[] = {".jpg", ".png", ".gif", ".jp2"};
static const char *const MASK_EXT[] = {".gif", ".png", ".jpg", ".jp2"};
#define NEXT 4

double (*img_clock)(void);
static ImgInfo g_info;
const ImgInfo *img_last_info(void) { return &g_info; }
static double clk(void) { return img_clock ? img_clock() : 0; }

/* JP2 file signature box, or a raw JPEG 2000 codestream (SOC + SIZ markers) */
static int is_jpeg2000(const unsigned char *b, size_t len) {
    static const unsigned char jp2[12] = {0, 0, 0, 0x0C, 'j', 'P', ' ', ' ', 0x0D, 0x0A, 0x87, 0x0A};
    return (len >= 12 && memcmp(b, jp2, 12) == 0) || (len >= 4 && b[0] == 0xFF && b[1] == 0x4F && b[2] == 0xFF && b[3] == 0x51);
}

/* Decode the first existing rel+ext. Returns 1 decoded, 0 no such file, -1 file found but not decodable. */
static int decode_probe(const char *rel, const char *const *exts, Image *out, char *found, int foundsz,
                        const char **src, char *err, int errsz) {
    for (int i = 0; i < NEXT; i++) {
        char path[1100];
        snprintf(path, sizeof path, "%s%s", rel, exts[i]);
        size_t len = 0;
        double t0 = clk();
        unsigned char *buf = fs_read(path, &len);
        g_info.read_ms += (clk() - t0) * 1e3;
        if (!buf) continue;
        snprintf(found, (size_t)foundsz, "%s", path);
        *src = fs_last_source();
        if (is_jpeg2000(buf, len)) {
            free(buf);
            snprintf(err, (size_t)errsz, "%s: JPEG 2000 not supported (run make overlay)", path);
            return -1;
        }
        int w, h, comp;
        t0 = clk();
        unsigned char *px = stbi_load_from_memory(buf, (int)len, &w, &h, &comp, 4);
        g_info.decode_ms += (clk() - t0) * 1e3;
        free(buf);
        if (!px) { snprintf(err, (size_t)errsz, "%s: decode failed (%s)", path, stbi_failure_reason()); return -1; }
        out->w = w; out->h = h; out->rgba = px;
        return 1;
    }
    return 0;
}

/* candidate mask names for rel = "dir/name": "dir/name_" then "dir/_name" */
static void mask_names(const char *rel, char *suffix, char *prefix, size_t sz) {
    snprintf(suffix, sz, "%s_", rel);
    const char *slash = strrchr(rel, '/');
    if (slash) snprintf(prefix, sz, "%.*s/_%s", (int)(slash - rel), rel, slash + 1);
    else snprintf(prefix, sz, "_%s", rel);
}

int img_load(Image *img, const char *rel, char *err, int errsz, char *warn, int warnsz) {
    char norm[1024], found[1100], mfound[1100], merr[300];
    memset(img, 0, sizeof *img);
    memset(&g_info, 0, sizeof g_info);
    g_info.color_src = g_info.mask_src = "";
    if (warn && warnsz) warn[0] = 0;
    if (!fs_normpath(norm, sizeof norm, rel)) { snprintf(err, (size_t)errsz, "bad path %s", rel); return -1; }

    Image col = {0, 0, NULL}, mask = {0, 0, NULL};
    found[0] = mfound[0] = 0;
    int rc = decode_probe(norm, COLOR_EXT, &col, found, sizeof found, &g_info.color_src, err, errsz);
    snprintf(g_info.color, sizeof g_info.color, "%.250s", found);
    if (rc < 0) return -1;

    char ms[1100], mp[1100];
    mask_names(norm, ms, mp, sizeof ms);
    merr[0] = 0;
    int mrc = decode_probe(ms, MASK_EXT, &mask, mfound, sizeof mfound, &g_info.mask_src, merr, sizeof merr);
    if (mrc == 0) mrc = decode_probe(mp, MASK_EXT, &mask, mfound, sizeof mfound, &g_info.mask_src, merr, sizeof merr);
    snprintf(g_info.mask, sizeof g_info.mask, "%.250s", mfound);
    double t_merge = clk();

    if (rc == 0 && mrc <= 0) {
        if (mrc < 0) snprintf(err, (size_t)errsz, "%s (mask only)", merr);
        else snprintf(err, (size_t)errsz, "%s: no image file found", norm);
        return -1;
    }
    if (mrc < 0) {
        /* colour image is fine but its mask cannot be decoded: keep the colour image opaque, say so */
        if (warn) snprintf(warn, (size_t)warnsz, "mask ignored: %s", merr);
    }
    if (rc == 1 && mrc == 1) {
        if (mask.w == col.w && mask.h == col.h) {
            /* SexyApp: aBits[i] = (aBits[i] & 0x00FFFFFF) | ((anAlphaBits[i] & 0xFF) << 24), i.e. the mask's
             * blue channel (its pixels are ARGB). The masks are greyscale, so any channel would do.
             * TODO(verify): from memory of the open-source SexyAppFramework ImageLib, not checked in this game. */
            size_t n = (size_t)col.w * (size_t)col.h;
            for (size_t i = 0; i < n; i++) col.rgba[i * 4 + 3] = mask.rgba[i * 4 + 2];
        } else if (warn) {
            snprintf(warn, (size_t)warnsz, "mask %s is %dx%d but %s is %dx%d; ignored", mfound, mask.w, mask.h,
                     found, col.w, col.h);
        }
        stbi_image_free(mask.rgba);
    } else if (rc == 0) {
        /* mask only: white image with the mask as alpha (SexyApp does the same) */
        col = mask;
        size_t n = (size_t)col.w * (size_t)col.h;
        for (size_t i = 0; i < n; i++) {
            unsigned char a = col.rgba[i * 4 + 2];
            col.rgba[i * 4] = col.rgba[i * 4 + 1] = col.rgba[i * 4 + 2] = 255;
            col.rgba[i * 4 + 3] = a;
        }
    }
    g_info.decode_ms += (clk() - t_merge) * 1e3;
    *img = col;
    return 0;
}

int img_decode_memory(Image *img, const unsigned char *buf, size_t len, char *err, int errsz) {
    int w, h, comp;
    memset(img, 0, sizeof *img);
    unsigned char *px = stbi_load_from_memory(buf, (int)len, &w, &h, &comp, 4);
    if (!px) { snprintf(err, (size_t)errsz, "decode failed (%s)", stbi_failure_reason()); return -1; }
    img->w = w; img->h = h; img->rgba = px;
    return 0;
}

void img_free(Image *img) {
    if (img->rgba) stbi_image_free(img->rgba);
    img->rgba = NULL; img->w = img->h = 0;
}
