/* gfx.h - the drawing/input interface the game code uses. Backends:
 *   src/gfx/gfx_sdl.c  SDL2 renderer (GPU): PC and Vita (GXM);
 *   src/vita/gfx_sw.c  pure software, no dependencies: the PC test suite (tests/vitamenu.c).
 * Coordinates are in game pixels (gfx_init's logical size, 800x600). The backend draws the game into a logical-size
 * canvas and, when the frame ends, scales that to the screen with bilinear filtering and black letterbox bars.
 *
 * Frame: gfx_clear / gfx_draw / gfx_draw_quad / gfx_fill_rect (canvas), then optionally gfx_draw_screen (screen
 * pixels, e.g. in the bars; this ends the canvas first), then gfx_present. A frame that only calls gfx_present or only
 * canvas draws works too: the canvas is composed on demand. */
#ifndef GFX_H
#define GFX_H

typedef struct GfxTexture GfxTexture;

int gfx_init(const char *title, int logical_w, int logical_h, int window_w, int window_h);
void gfx_shutdown(void);
void gfx_set_title(const char *title);
/* one line for the log: backend, renderer, screen size, how the canvas is scaled */
const char *gfx_describe(void);

/* rgba: w*h*4 bytes, R G B A, not premultiplied (the image loader has already folded the mask into alpha).
 * The data is copied (uploaded once). */
GfxTexture *gfx_texture_create(int w, int h, const unsigned char *rgba);
/* replace the whole texture's pixels (same size as created), e.g. a canvas every frame */
void gfx_texture_update(GfxTexture *t, const unsigned char *rgba);
void gfx_texture_destroy(GfxTexture *t);
/* T47: a video frame texture (NV12: the Y plane, then interleaved U V at half size); drawn with gfx_draw like any texture. NULL where unsupported (software). */
GfxTexture *gfx_video_texture(int w, int h);
void gfx_video_update(GfxTexture *t, const unsigned char *y, int ypitch, const unsigned char *uv, int uvpitch);

void gfx_clear(unsigned char r, unsigned char g, unsigned char b);
void gfx_fill_rect(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b, unsigned char a);
/* draw src rect of t to dst rect, alpha blended */
void gfx_draw(GfxTexture *t, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh);

/* General quad (what the .pam animations need): scaled, rotated, colour- and alpha-modulated, alpha or additive.
 * The src rect is drawn into the dst rect (dx,dy = top-left before rotation, dw/dh may differ from sw/sh = scale),
 * then rotated by angle (radians, clockwise on screen) around (cx,cy), given in game pixels relative to the dst
 * top-left. r,g,b multiply the texel, a multiplies its alpha (255 = unchanged).
 * GFX_BLEND_ALPHA: dst = src*a + dst*(1-a). GFX_BLEND_ADD: dst = dst + src*a (SDL's ADD mode; the software backend
 * does the same). TODO(verify) against SexyApp's additive mode when the animations are drawn. */
enum { GFX_BLEND_ALPHA, GFX_BLEND_ADD };
typedef struct {
    int sx, sy, sw, sh;
    float dx, dy, dw, dh;
    float angle, cx, cy;
    unsigned char r, g, b, a;
    int blend;
    int flip;          /* GFX_FLIP_H | GFX_FLIP_V: the source mirrored (the curtain's quarters); 0 for everything else. Flipped quads are drawn unrotated. */
} GfxQuad;
enum { GFX_FLIP_H = 1, GFX_FLIP_V = 2 };
void gfx_draw_quad(GfxTexture *t, const GfxQuad *q);

/* clip canvas drawing (fill, draw, quad) to x,y,w,h in game pixels; w <= 0 turns it off. Ends with the canvas (gfx_end_canvas clears it). */
void gfx_set_clip(int x, int y, int w, int h);
/* compose the canvas onto the screen (bilinear, letterboxed) if that has not happened this frame */
void gfx_end_canvas(void);
/* the Options "Widescreen" switch: percent > 0 draws the 800x600 canvas that much wider than letterboxed (centred, at most the whole screen); 0 is
 * plain 4:3 with bars. Touch and mouse positions follow. Takes effect at the next frame. gfx_stretched returns the percent. */
void gfx_set_stretch(int percent);
int gfx_stretched(void);
#define GFX_WIDESCREEN_PCT 15      /* the owner, 2026-12-02 (mockups of 10/20/30%) */
/* draw a texture 1:1 at screen pixel x,y, after the canvas (ends it first); alpha blended */
void gfx_draw_screen(GfxTexture *t, int x, int y);
void gfx_present(void);

/* input: returns the next pending event, GFX_EV_NONE when the queue is empty. Mouse positions are in game pixels,
 * already corrected for window scaling and letterboxing; a position outside the canvas is (-1,-1) and hits nothing.
 * Touch (the Vita's front panel, SDL finger events) is translated to mouse events with touch = 1 (see GfxEvent): finger down = move + down,
 * moving = move, lifting = up at the last position and then a move to (-1,-1). Only the first finger counts. */
enum { GFX_EV_NONE, GFX_EV_QUIT, GFX_EV_KEY, GFX_EV_MOUSE_MOVE, GFX_EV_MOUSE_DOWN, GFX_EV_MOUSE_UP };
enum { GFX_KEY_OTHER, GFX_KEY_LEFT, GFX_KEY_RIGHT, GFX_KEY_UP, GFX_KEY_DOWN, GFX_KEY_ESCAPE, GFX_KEY_SPACE,
       GFX_KEY_ENTER, GFX_KEY_TAB,
       GFX_KEY_BACKSPACE, GFX_KEY_4, GFX_KEY_CROSS, GFX_KEY_CIRCLE, GFX_KEY_TRIANGLE, GFX_KEY_SQUARE, GFX_KEY_L, GFX_KEY_R };   /* the last seven: battle input (PC: Backspace, 4; Vita pad buttons) */
typedef struct { int type, key, x, y, button, touch; } GfxEvent;   /* button: 1 left, 2 middle, 3 right.
 * touch = 1 for events made from a finger: x,y are game pixels NOT clamped to the canvas (a finger in a letterbox bar maps to
 * x < 0 or x >= 800, so the menu can snap to an item next to the bar); the move after a lift has x = y = GFX_TOUCH_NONE. */
#define GFX_TOUCH_NONE (-32768)
/* the last finger event, for the touch debug mode: raw SDL value (0..1 over the panel's active area), the screen pixel we
 * derived from it, the game pixel, and how many SDL mouse events arrived while a finger was down (should be 0: a second
 * mapping would show up here) */
typedef struct { float nx, ny; int sx, sy, gx, gy; unsigned long mouse_while_down; int down; } GfxTouchInfo;
void gfx_touch_info(GfxTouchInfo *out);
/* T38: text entry. gfx_text_input(1) clears what was typed and starts taking text (SDL: SDL_StartTextInput, which on the Vita opens the system
 * keyboard (sceImeDialog) and hands back the whole entry at once); gfx_text_input(0) stops. gfx_text_take moves the UTF-8 typed since the last call
 * into out (NUL-terminated) and returns its length. Keys (Enter, Backspace) still come as GFX_EV_KEY. */
void gfx_text_input(int on);
int gfx_text_take(char *out, int outsz);
int gfx_poll(GfxEvent *ev);
/* events from outside the backend (the Vita pad is read with sceCtrl by the app) */
void gfx_post_key(int gfx_key);
void gfx_post_quit(void);

#endif
