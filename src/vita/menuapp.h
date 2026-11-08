/* menuapp.h - the Vita app's main-menu mode (docs/mainmenu.md step 5): boot the engine, run the menu on the software
 * gfx backend (gfx_sw.c), log frame times / GC / memory. Portable: the platform supplies the hooks, so a PC test runs
 * the same loop (tests/vitamenu.c). */
#ifndef MENUAPP_H
#define MENUAPP_H
#include "swfb.h"
#include <stddef.h>

typedef struct {
    const char *data;                 /* data root or pak, passed to eng_init */
    const char *build;                /* build ID, shown on screen */
    Fb *fb;                           /* the output buffer given to gfxsw_set_output (for the on-screen text) */
    double (*now)(void);              /* seconds, monotonic */
    void (*memtext)(char *buf, size_t sz);   /* one line of memory figures */
    void (*poll)(void);               /* read pad + touch, push events through gfxsw_* */
    const char *overlay;              /* optional PNG overlay dir if the data root has none (PC); NULL on the Vita */
    int max_frames;                   /* 0 = run until quit; tests stop after this many frames */
} MenuAppCfg;

/* returns 0 after a normal exit (quit), -1 if start-up failed */
int menuapp_run(const MenuAppCfg *cfg);

#endif
