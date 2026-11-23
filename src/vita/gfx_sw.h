/* gfx_sw.h - software backend for gfx.h (portable C99; the Vita app and a PC test use the same code).
 *
 * gfx_draw / gfx_fill_rect take game pixels (the logical size given to gfx_init, 800x600) and the backend scales them
 * into the output buffer, letterboxed and centred: on the 960x544 Vita screen the 800x600 canvas becomes 725x544 at
 * x 117..841 (scale 544/600 = 0.9067, nearest neighbour), with black bars left and right.
 *
 * Input comes from the platform code through the gfxsw_* functions and leaves through gfx_poll:
 *   touch: panel coordinates -> screen pixels -> game pixels (gfxsw_to_game). Finger down = MOUSE_MOVE + MOUSE_DOWN,
 *   moving = MOUSE_MOVE, lifting = MOUSE_UP at the last position, then a MOUSE_MOVE to (-1,-1) so nothing stays hovered.
 *   A touch in a black bar is sent as (-1,-1) (it hits nothing). Nothing is clamped.
 */
#ifndef GFX_SW_H
#define GFX_SW_H
#include <stdint.h>

/* Output buffer, pixels 0xAABBGGRR (bytes R,G,B,A), pitch in pixels. Call before gfx_init. */
void gfxsw_set_output(uint32_t *px, int w, int h, int pitch);
/* called by gfx_present with the finished frame (on the Vita: copy to the framebuffer and wait for vblank) */
void gfxsw_set_present(void (*present)(void *user, const uint32_t *px), void *user);
/* the touch panel's coordinate range (Vita front panel: 0..1919 x 0..1087, from sceTouchGetPanelInfo) */
void gfxsw_set_touch_range(int minx, int miny, int maxx, int maxy);

/* where the logical canvas lies in the output after gfx_init */
void gfxsw_canvas_rect(int *x, int *y, int *w, int *h);
/* screen pixel -> game pixel; returns 0 and (-1,-1) when the point is outside the canvas */
int gfxsw_to_game(int sx, int sy, int *gx, int *gy);

void gfxsw_touch(int down, int panel_x, int panel_y);   /* down: finger on the panel now; one call per frame */
void gfxsw_text(const char *utf8);                      /* T38: typed text (while gfx_text_input is on) */
void gfxsw_key(int gfx_key);                            /* a GFX_KEY_* press */
void gfxsw_quit(void);                                  /* GFX_EV_QUIT */

#endif
