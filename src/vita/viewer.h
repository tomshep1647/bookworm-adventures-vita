/* viewer.h - the test screen shown by the Vita build (portable; the PC preview renders the same thing).
 * Shows status text and one image from resources.xml over a checkerboard. */
#ifndef VIEWER_H
#define VIEWER_H
#include "image.h"
#include "resources.h"
#include "swfb.h"

#define VIEWER_LINES 4

typedef struct {
    char root[256];
    char source[200];               /* where files come from: pak or loose directory */
    ResManifest m;
    int have_manifest;
    int idx;                        /* index into m.res, always an image */
    Image img;
    int have_img;
    char img_msg[600];              /* error or warning for the current image */
    ImgInfo info;                   /* files used and read/decode times of the current image (img_clock set by the host) */
    char line[VIEWER_LINES][200];   /* status lines set by the platform code (VM check, memory, ...) */
    uint32_t line_color[VIEWER_LINES];
} Viewer;

/* root: a directory holding main.pak or the extracted files, or a .pak (see fs_mount). want: image id to start
 * with, NULL for the first image. */
void viewer_init(Viewer *v, const char *root, const char *want);
void viewer_step(Viewer *v, int delta);    /* move by delta images (wraps) */
void viewer_draw(const Viewer *v, Fb *fb, const char *title, const char *controls);
void viewer_free(Viewer *v);

#endif
