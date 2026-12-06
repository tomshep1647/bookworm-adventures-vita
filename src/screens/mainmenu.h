/* mainmenu.h - the main menu, rebuilt in C (the original was C++ in the exe; docs/mainmenu.md).
 * Draws on a canvas from the positions measured in the owner's native screenshot. Portable C99.
 *
 * Known from the screenshot (idle, fresh profile): background (bubble and "Welcome Back," are painted in), logo,
 * locked tome, padlocks on the tent, colosseum and tome, the profile name and "(Click here to change users)".
 * Estimated (TODO(verify) with hover screenshots): the hover images' positions; hit areas = their alpha.
 * Lex idles (mmlex.pam, src/anim). Not drawn yet: the tooltip scroll and captions shown on hover, the film reel.
 */
#ifndef MAINMENU_H
#define MAINMENU_H
#include "canvas.h"
#include "painter.h"
#include "pam.h"

enum { MM_ADVENTURE, MM_MINIGAMES, MM_ARENA, MM_HALLOFFAME, MM_OPTIONS, MM_QUIT, MM_TOME, MM_CHANGE_USER, MM_CLIPS, MM_COUNT };   /* MM_CLIPS: the film reel (Clips and Giggles) */

typedef struct {
    char name[64];              /* profile name shown in the bubble */
    int unlocked[MM_COUNT];     /* 0 = padlock, not clickable (Adventure, Hall of fame, Options, Quit start unlocked) */
    int hover;                  /* MM_* under the mouse, -1 none */
    int focus;                  /* keyboard selection, -1 none */
    int pressed;                /* button under a held mouse button, -1 none */
    int voiced;                 /* T30: the item whose name was last spoken (-1 none): a new highlight speaks once */
    Pam *lex_pam;               /* images/pam/mmlex.pam, NULL until mm_load_anim succeeds */
    PamAnim *lex;               /* the idle loop: plays `idle`, restarts it on STOPPED */
} MainMenu;

void mm_init(MainMenu *m, const char *profile_name);
/* read the unlock flags from the profile (keys named in the exe: UnlockedMiniGames, UnlockedArena, UnlockedBestiary) */
void mm_read_profile(MainMenu *m);
/* Lex: load images/pam/mmlex.pam (needs fs mounted) and play `idle`; STOPPED restarts it, as the scripts' PAMAnimator.PAMListener does for every
 * creature. Returns 0, or -1 and the menu simply has no Lex. The hover reactions (labels welcome, adventure, ...) are not wired yet. */
int mm_load_anim(MainMenu *m);
void mm_update(MainMenu *m, double dt_seconds);     /* advance the animation */
void mm_free(MainMenu *m);
#define MM_LEX_X 290        /* animation origin on the 800x600 screen: a fit to the native screenshot (docs/pam.md Checkpoint 3), TODO(verify) */
#define MM_LEX_Y 269
void mm_paint(const MainMenu *m, Painter *p);    /* the menu through any painter (software or GPU) */
void mm_draw(const MainMenu *m, Canvas *c);      /* = mm_paint with the software canvas painter */
/* the button at (x, y) in 800x600 coordinates, -1 if none (locked buttons are not hit) */
int mm_hit(const MainMenu *m, int x, int y);
const char *mm_name(int button);

/* Hit areas. Mouse (PC): pixel-exact, the hover image's alpha (mm_hit). Touch (Vita): a fingertip is ~10 mm, so each unlocked item's
 * tight bounding box (alpha >= 128 of its hover image; the link's text box) counts as hit within MM_TOUCH_PAD game pixels of it, and when nothing is hit
 * the nearest item within MM_TOUCH_SNAP is taken. */
#define MM_TOUCH_PAD 12
#define MM_TOUCH_SNAP 40
/* the item's tight box (x, y, w, h in game pixels); 0 if it has none (image missing) */
int mm_item_rect(int item, int *x, int *y, int *w, int *h);
/* the item a touch at (x, y) selects, -1 if none; nearest and dist (pointers, may be NULL) = the nearest unlocked item and the distance in game
 * pixels from the point to its box (0 inside it), reported even when it is too far. Locked items are never selected. */
int mm_touch_target(const MainMenu *m, int x, int y, int *nearest, int *dist);
/* touch events: finger down/move set hover to the target (x == GFX_TOUCH_NONE: finger gone), lifting on the same item activates it */
int mm_touch_move(MainMenu *m, int x, int y);
int mm_touch_down(MainMenu *m, int x, int y);
int mm_touch_up(MainMenu *m, int x, int y);
/* spatial D-pad navigation: from item `from` (-1 = none yet), direction MMK_LEFT/RIGHT/UP/DOWN -> the next unlocked item, never -1 while
 * any item is unlocked. mm_nav_pick is the pure core (centres cx/cy, ok[] = selectable) for tests. */
int mm_nav(const MainMenu *m, int from, int dir);
int mm_nav_pick(const int *cx, const int *cy, const int *ok, int n, int from, int dir);
/* the item the D-pad starts on: Adventure, else the first unlocked */
int mm_default_focus(const MainMenu *m);
/* debug overlay (touch debug mode): every unlocked item's tight box (green) and touch area (yellow), the focus box (white), and a crosshair at
 * (tx, ty) when have is non-zero */
void mm_debug_paint(const MainMenu *m, Painter *p, int have, int tx, int ty);

/* Input. Each returns the button activated by this event, or -1.
 * Mouse: activation on release over the button that was pressed (TODO(verify): SexyApp buttons fire on release).
 * Keys (our addition for the Vita pad; the PC original was driven by the mouse, TODO(verify) whether it had keys):
 * Left/Right/Up/Down move the selection spatially (mm_nav: the nearest unlocked item in that direction, perpendicular offset weighted),
 * Tab steps in screen order, Enter activates it. */
enum { MMK_LEFT, MMK_RIGHT, MMK_UP, MMK_DOWN, MMK_NEXT, MMK_ACTIVATE };
int mm_mouse_move(MainMenu *m, int x, int y);
int mm_mouse_down(MainMenu *m, int x, int y);
int mm_mouse_up(MainMenu *m, int x, int y);
int mm_key(MainMenu *m, int key);

#endif
