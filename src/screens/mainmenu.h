/* mainmenu.h - the main menu, rebuilt in C (the original was C++ in the exe; docs/mainmenu.md).
 * Draws on a canvas from the positions measured in the owner's native screenshot. Portable C99.
 *
 * Known from the screenshot (idle, fresh profile): background (bubble and "Welcome Back," are painted in), logo,
 * locked tome, padlocks on the tent, colosseum and tome, the profile name and "(Click here to change users)".
 * Estimated (TODO(verify) with hover screenshots): the hover images' positions; hit areas = their alpha.
 * Not drawn yet: Lex (mmlex.pam needs the PAM reader), the tooltip scroll and captions shown on hover, the film reel.
 */
#ifndef MAINMENU_H
#define MAINMENU_H
#include "canvas.h"
#include "painter.h"

enum { MM_ADVENTURE, MM_MINIGAMES, MM_ARENA, MM_HALLOFFAME, MM_OPTIONS, MM_QUIT, MM_TOME, MM_CHANGE_USER, MM_COUNT };

typedef struct {
    char name[64];              /* profile name shown in the bubble */
    int unlocked[MM_COUNT];     /* 0 = padlock, not clickable (Adventure, Hall of fame, Options, Quit start unlocked) */
    int hover;                  /* MM_* under the mouse, -1 none */
    int focus;                  /* keyboard selection, -1 none */
    int pressed;                /* button under a held mouse button, -1 none */
} MainMenu;

void mm_init(MainMenu *m, const char *profile_name);
/* read the unlock flags from the profile (keys named in the exe: UnlockedMiniGames, UnlockedArena, UnlockedBestiary) */
void mm_read_profile(MainMenu *m);
void mm_paint(const MainMenu *m, Painter *p);    /* the menu through any painter (software or GPU) */
void mm_draw(const MainMenu *m, Canvas *c);      /* = mm_paint with the software canvas painter */
/* the button at (x, y) in 800x600 coordinates, -1 if none (locked buttons are not hit) */
int mm_hit(const MainMenu *m, int x, int y);
const char *mm_name(int button);

/* Input. Each returns the button activated by this event, or -1.
 * Mouse: activation on release over the button that was pressed (TODO(verify): SexyApp buttons fire on release).
 * Keys (our addition for the Vita pad; the PC original was driven by the mouse, TODO(verify) whether it had keys):
 * Left/Right/Up/Down/Tab move the selection over the unlocked buttons in screen order, Enter activates it. */
enum { MMK_LEFT, MMK_RIGHT, MMK_UP, MMK_DOWN, MMK_NEXT, MMK_ACTIVATE };
int mm_mouse_move(MainMenu *m, int x, int y);
int mm_mouse_down(MainMenu *m, int x, int y);
int mm_mouse_up(MainMenu *m, int x, int y);
int mm_key(MainMenu *m, int key);

#endif
