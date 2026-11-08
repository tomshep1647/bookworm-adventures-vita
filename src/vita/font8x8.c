/* font8x8.c - the 8x8 debug font from the PSPSDK (BSD licence), as shipped in VitaSDK's samples
 * ($VITASDK/share/gcc-arm-vita-eabi/samples/common/debugScreenFont.c). Included from the SDK at build time
 * rather than copied; the Makefile adds that directory to the include path. */
typedef struct PsvDebugScreenFont {
    unsigned char *glyphs, width, height, first, last, size_w, size_h;
} PsvDebugScreenFont;

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include "debugScreenFont.c"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

const unsigned char *font8x8_glyphs(void) { return psvDebugScreenFont.glyphs; }
