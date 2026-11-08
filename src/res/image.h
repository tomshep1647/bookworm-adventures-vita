/* image.h - load a game image to 32-bit RGBA, PopCap style.
 *
 * Image paths have no extension. The colour image is name.{jpg,png,gif,jp2} and the optional alpha mask
 * is name_.{gif,png,jpg,jp2} or _name.* in the same directory (SexyAppFramework convention). The mask's
 * blue channel becomes the alpha of the colour image; a mask without a colour image gives a white image
 * with that alpha. See docs/resources.md.
 */
#ifndef IMAGE_H
#define IMAGE_H
#include <stddef.h>

typedef struct {
    int w, h;
    unsigned char *rgba;    /* w*h*4 bytes, R G B A, not premultiplied */
} Image;

/* Load the image at rel (relative to the fs root, no extension needed). Returns 0 on success; on failure
 * returns -1 and writes a message to err. warn (may be NULL) receives a non-fatal note, e.g. an ignored mask. */
int img_load(Image *img, const char *rel, char *err, int errsz, char *warn, int warnsz);
void img_free(Image *img);
/* decode a JPG/PNG/GIF held in memory (no mask handling). 0 or -1 with err. */
int img_decode_memory(Image *img, const unsigned char *buf, size_t len, char *err, int errsz);

/* Details of the last img_load call. Times need img_clock (a host clock in seconds; NULL = not measured).
 * read_ms: fetching the files (pak/overlay/loose, including probes for names that do not exist);
 * decode_ms: stb_image decoding plus applying the mask. */
typedef struct {
    double read_ms, decode_ms;
    char color[256], mask[256];          /* files used, "" if none */
    const char *color_src, *mask_src;    /* "overlay", "pak", "loose" or "" */
} ImgInfo;
extern double (*img_clock)(void);
const ImgInfo *img_last_info(void);

#endif
