/* image.c - see image.h. Decoding is done by stb_image (JPEG baseline/progressive, PNG, GIF first frame).
 * JPEG 2000 (.jp2, ~40 files in the pak, some of them masks) is not supported yet. */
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

/* Decode the first existing rel+ext. Returns 1 decoded, 0 no such file, -1 file found but not decodable. */
static int decode_probe(const char *rel, const char *const *exts, Image *out, char *found, int foundsz,
                        char *err, int errsz) {
    for (int i = 0; i < NEXT; i++) {
        char path[1100];
        snprintf(path, sizeof path, "%s%s", rel, exts[i]);
        size_t len = 0;
        unsigned char *buf = fs_read(path, &len);
        if (!buf) continue;
        snprintf(found, (size_t)foundsz, "%s", path);
        if (strcmp(exts[i], ".jp2") == 0) {
            free(buf);
            snprintf(err, (size_t)errsz, "%s: JPEG 2000 not supported yet", path);
            return -1;
        }
        int w, h, comp;
        unsigned char *px = stbi_load_from_memory(buf, (int)len, &w, &h, &comp, 4);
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
    if (warn && warnsz) warn[0] = 0;
    if (!fs_normpath(norm, sizeof norm, rel)) { snprintf(err, (size_t)errsz, "bad path %s", rel); return -1; }

    Image col = {0, 0, NULL}, mask = {0, 0, NULL};
    int rc = decode_probe(norm, COLOR_EXT, &col, found, sizeof found, err, errsz);
    if (rc < 0) return -1;

    char ms[1100], mp[1100];
    mask_names(norm, ms, mp, sizeof ms);
    merr[0] = 0;
    int mrc = decode_probe(ms, MASK_EXT, &mask, mfound, sizeof mfound, merr, sizeof merr);
    if (mrc == 0) mrc = decode_probe(mp, MASK_EXT, &mask, mfound, sizeof mfound, merr, sizeof merr);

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
    *img = col;
    return 0;
}

void img_free(Image *img) {
    if (img->rgba) stbi_image_free(img->rgba);
    img->rgba = NULL; img->w = img->h = 0;
}
