/* menuapp.h - the Vita app's main-menu mode (docs/mainmenu.md step 5): boot the engine, run the menu through the GPU painter
 * on whichever gfx backend is linked (SDL2 on the Vita, gfx_sw.c in the PC test), log frame times / GC / memory. Portable: the platform supplies the hooks, so a PC test runs
 * the same loop (tests/vitamenu.c). */
#ifndef MENUAPP_H
#define MENUAPP_H
#include <stddef.h>

typedef struct {
    const char *data;                 /* data root or pak, passed to eng_init */
    const char *build;                /* build ID, shown on screen */
    double (*now)(void);              /* seconds, monotonic */
    void (*memtext)(char *buf, size_t sz);   /* one line of memory figures */
    void (*poll)(void);               /* read pad + touch, push events through gfxsw_* */
    const char *overlay;              /* optional PNG overlay dir if the data root has none (PC); NULL on the Vita */
    int max_frames;                   /* 0 = run until quit; tests stop after this many frames */
    int (*audio_open)(char *info, int infosz);   /* T30: opens the sound device (the Vita: SDL audio); NULL = silent (the tests) */
} MenuAppCfg;

/* returns 0 after a normal exit (quit), -1 if start-up failed */
extern int menuapp_battle_enabled;   /* default 1: Adventure starts the first battle */
int menuapp_run(const MenuAppCfg *cfg);

/* touch debug mode (Select on the Vita): crosshair at the mapped finger, every item's hit boxes, and a log line per touch event with the raw finger
 * value, the screen pixel, the game pixel and the item hit or nearest. Safe to call before or during menuapp_run. */
void menuapp_toggle_debug(void);
int menuapp_debug_on(void);
void menuapp_debug_low_health(void);
void menuapp_debug_unlock_minigames(void);
void menuapp_debug_weak_enemy(void);     /* debug mode, Circle: the enemy to a quarter heart (T15: a quick kill) */     /* debug mode, Triangle: Lex to a quarter heart (testing a defeat) */

#endif
