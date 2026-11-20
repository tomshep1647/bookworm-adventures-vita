/* curtain.h - the theatre curtain between screens (the C++ App drew it; scripts reach it through gCApp:DoCurtainTransition).
 * From the owner (2026-11-20) and reference/23_loading_dividing_by_zero.png: the curtain closes over the main menu, stays closed with a loading bar
 * while the battle loads, then opens onto the fight. The art is CURTAIN_ANIM (images/cutscenes/curtain_anim): 11 cels of 402x302, the top-left
 * quarter of the screen from fully closed (cel 0, with the gold cord along its bottom edge) to almost open (cel 10); the four quarters are that cel
 * mirrored. The loading screen uses DIALOG_BANNER_LOADING and the WAIT_BAR stripe tile.
 * The curtain keeps its own copies of the images, so it can be drawn while the engine restarts behind it (a chapter restart after a defeat).
 * Portable C99; draws through a Painter. One curtain per process. */
#ifndef CURTAIN_H
#define CURTAIN_H
#include "painter.h"

typedef enum { CURTAIN_OPEN, CURTAIN_CLOSING, CURTAIN_CLOSED, CURTAIN_OPENING } CurtainState;
#define CURTAIN_MOVE_S 0.6     /* closing or opening, TODO(verify) against a clip of the original */

int curtain_load(void);        /* copies the images from the engine (eng_image); 0 = ok. Call after eng_init; again is a no-op */
void curtain_free(void);
void curtain_close(void);      /* starts closing (from wherever it is) */
void curtain_open(void);       /* starts opening */
void curtain_set_closed(void); /* closed at once (no animation) */
void curtain_tick(double dt);
CurtainState curtain_state(void);
void curtain_loading(int on, double progress);   /* the loading banner and bar over the closed curtain; progress 0..1 */
void curtain_draw(Painter *p); /* nothing when open */
#endif
