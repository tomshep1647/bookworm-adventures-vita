/* gfx.h - the drawing/input interface the game code uses. Backends: gfx_sdl.c (PC, SDL2); Vita later.
 * Kept deliberately small; it grows as the engine bindings need more. Coordinates are in game pixels
 * (gfx_init's logical size); the backend scales to the window/screen with letterboxing. */
#ifndef GFX_H
#define GFX_H

typedef struct GfxTexture GfxTexture;

int gfx_init(const char *title, int logical_w, int logical_h, int window_w, int window_h);
void gfx_shutdown(void);
void gfx_set_title(const char *title);

/* rgba: w*h*4 bytes, R G B A, not premultiplied. The data is copied. */
GfxTexture *gfx_texture_create(int w, int h, const unsigned char *rgba);
/* replace the whole texture's pixels (same size as created), e.g. a canvas every frame */
void gfx_texture_update(GfxTexture *t, const unsigned char *rgba);
void gfx_texture_destroy(GfxTexture *t);

void gfx_clear(unsigned char r, unsigned char g, unsigned char b);
void gfx_fill_rect(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b, unsigned char a);
/* draw src rect of t to dst rect, alpha blended */
void gfx_draw(GfxTexture *t, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh);
void gfx_present(void);

/* input: returns the next pending event, GFX_EV_NONE when the queue is empty. Mouse positions are in game pixels
 * (gfx_init's logical size), already corrected for window scaling and letterboxing. */
enum { GFX_EV_NONE, GFX_EV_QUIT, GFX_EV_KEY, GFX_EV_MOUSE_MOVE, GFX_EV_MOUSE_DOWN, GFX_EV_MOUSE_UP };
enum { GFX_KEY_OTHER, GFX_KEY_LEFT, GFX_KEY_RIGHT, GFX_KEY_UP, GFX_KEY_DOWN, GFX_KEY_ESCAPE, GFX_KEY_SPACE,
       GFX_KEY_ENTER, GFX_KEY_TAB };
typedef struct { int type, key, x, y, button; } GfxEvent;   /* button: 1 left, 2 middle, 3 right */
int gfx_poll(GfxEvent *ev);

#endif
