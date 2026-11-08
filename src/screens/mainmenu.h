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

enum { MM_ADVENTURE, MM_MINIGAMES, MM_ARENA, MM_HALLOFFAME, MM_OPTIONS, MM_QUIT, MM_TOME, MM_CHANGE_USER, MM_COUNT };

typedef struct {
    char name[64];              /* profile name shown in the bubble */
    int unlocked[MM_COUNT];     /* 0 = padlock, not clickable (Adventure, Hall of fame, Options, Quit start unlocked) */
    int hover;                  /* MM_* under the mouse, -1 none */
    int focus;                  /* keyboard selection, -1 none */
} MainMenu;

void mm_init(MainMenu *m, const char *profile_name);
/* read the unlock flags from the profile (keys named in the exe: UnlockedMiniGames, UnlockedArena, UnlockedBestiary) */
void mm_read_profile(MainMenu *m);
void mm_draw(const MainMenu *m, Canvas *c);
/* the button at (x, y) in 800x600 coordinates, -1 if none (locked buttons are not hit) */
int mm_hit(const MainMenu *m, int x, int y);
const char *mm_name(int button);

#endif
