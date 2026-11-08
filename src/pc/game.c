/* game.c - the PC frontend: SDL2 window, the game booted, the main menu (docs/mainmenu.md step 4).
 *   build/game [DATA]               default input/main.pak (with build/overlay for the JPEG 2000 images)
 *   build/game --selftest [DATA]    no visible window needed: pushes scripted mouse/keyboard events through SDL,
 *                                   checks the menu's reaction and writes build/game_selftest.png
 * The window is 800x600 (the game's native size, docs/engine.md) and resizable; SDL letterboxes the 800x600 canvas
 * and reports mouse positions in game pixels.
 * Activating a button is logged. Nothing behind the menu exists yet (book map, dialogs, mini-games), so nothing is
 * faked: Quit and Esc close the window (the original asked first: MM_REALLY_QUIT_*, TODO), the rest only log.
 */
#include "engine.h"
#include "fs.h"
#include "gfx.h"
#include "mainmenu.h"
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#define W 800
#define H 600

static int g_quit;

static void activate(MainMenu *m, int b) {
    (void)m;
    if (b < 0) return;
    printf("clicked %s", mm_name(b));
    switch (b) {
    case MM_QUIT: printf(" -> closing (the original's \"really quit?\" dialog is not built yet)\n"); g_quit = 1; break;
    case MM_ADVENTURE: printf(" -> not built yet: the book map (gBookManager) comes next\n"); break;
    default: printf(" -> not built yet\n"); break;
    }
    fflush(stdout);
}

static int handle(MainMenu *m, const GfxEvent *ev) {
    switch (ev->type) {
    case GFX_EV_QUIT: g_quit = 1; return -1;
    case GFX_EV_MOUSE_MOVE: return mm_mouse_move(m, ev->x, ev->y);
    case GFX_EV_MOUSE_DOWN: return ev->button == 1 ? mm_mouse_down(m, ev->x, ev->y) : -1;
    case GFX_EV_MOUSE_UP: return ev->button == 1 ? mm_mouse_up(m, ev->x, ev->y) : -1;
    case GFX_EV_KEY:
        switch (ev->key) {
        case GFX_KEY_ESCAPE: g_quit = 1; return -1;
        case GFX_KEY_LEFT: return mm_key(m, MMK_LEFT);
        case GFX_KEY_RIGHT: return mm_key(m, MMK_RIGHT);
        case GFX_KEY_UP: return mm_key(m, MMK_UP);
        case GFX_KEY_DOWN: return mm_key(m, MMK_DOWN);
        case GFX_KEY_TAB: return mm_key(m, MMK_NEXT);
        case GFX_KEY_ENTER: case GFX_KEY_SPACE: return mm_key(m, MMK_ACTIVATE);
        default: return -1;
        }
    default: return -1;
    }
}

/* scripted input for --selftest: SDL events as a real window would deliver them */
static void push_mouse(int type, int x, int y) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    if (type == SDL_MOUSEMOTION) { e.type = type; e.motion.x = x; e.motion.y = y; }
    else { e.type = type; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED; }
    SDL_PushEvent(&e);
}
static void push_key(SDL_Keycode k) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = k; e.key.state = SDL_PRESSED;
    SDL_PushEvent(&e);
}
static int drain(MainMenu *m, int *activated) {
    GfxEvent ev; int n = 0;
    while (gfx_poll(&ev) != GFX_EV_NONE) { int b = handle(m, &ev); if (b >= 0) *activated = b; n++; }
    return n;
}
static int g_pass, g_fail;
static void check(int ok, const char *what) { if (ok) g_pass++; else { g_fail++; printf("FAIL selftest: %s\n", what); } }

static int selftest(MainMenu *m, Canvas *c, GfxTexture *screen) {
    int act = -1;
    push_mouse(SDL_MOUSEMOTION, 230, 300); drain(m, &act);
    check(m->hover == MM_ADVENTURE, "mouse over the library hovers Adventure");
    push_mouse(SDL_MOUSEBUTTONDOWN, 230, 300); push_mouse(SDL_MOUSEBUTTONUP, 230, 300); drain(m, &act);
    check(act == MM_ADVENTURE, "click on the library activates Adventure");
    act = -1;
    push_mouse(SDL_MOUSEBUTTONDOWN, 230, 300); push_mouse(SDL_MOUSEMOTION, 400, 400); push_mouse(SDL_MOUSEBUTTONUP, 400, 400); drain(m, &act);
    check(act == -1, "press on a button, release elsewhere: no activation");
    push_mouse(SDL_MOUSEMOTION, 110, 420); drain(m, &act);
    check(m->hover == -1, "the locked tent is not hovered");
    push_mouse(SDL_MOUSEMOTION, 400, 208); drain(m, &act);
    check(m->hover == MM_CHANGE_USER, "the link is hovered");
    push_key(SDLK_RIGHT); drain(m, &act);
    check(m->focus >= 0 && m->hover == -1, "a key moves the selection and clears the mouse hover");
    m->focus = -1;
    push_key(SDLK_RIGHT); push_key(SDLK_RIGHT); drain(m, &act);
    check(m->focus == MM_ADVENTURE, "Right, Right from nothing: Options then Adventure (locked tent skipped)");
    push_key(SDLK_RETURN); drain(m, &act);
    check(act == MM_ADVENTURE, "Enter activates the selection");
    push_mouse(SDL_MOUSEMOTION, 700, 530); drain(m, &act);
    check(m->hover == MM_QUIT, "mouse over the boot hovers Quit");
    mm_draw(m, c);
    canvas_write_png(c, "build/game_selftest.png");
    push_key(SDLK_ESCAPE); drain(m, &act);
    check(g_quit, "Esc closes");
    /* frame cost of the software path (draw + upload + present; the dummy driver does no real presenting) */
    Uint64 t0 = SDL_GetPerformanceCounter();
    for (int i = 0; i < 60; i++) { mm_draw(m, c); gfx_texture_update(screen, c->px); gfx_draw(screen, 0, 0, W, H, 0, 0, W, H); gfx_present(); }
    double ms = (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency() / 60.0;
    printf("frame: %.2f ms per frame for menu draw + texture upload (PC, dummy video driver)\n", ms);
    printf("selftest: %d passed, %d failed (build/game_selftest.png shows the Quit hover)\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

int main(int argc, char **argv) {
    int self = argc > 1 && strcmp(argv[1], "--selftest") == 0;
    const char *data = argc > 1 + self ? argv[1 + self] : "input/main.pak";
    char err[400];
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    int failed = eng_boot();
    printf("boot: %d failed step(s), %d missing native(s)\n", failed, eng_missing_count());

    MainMenu m;
    mm_init(&m, "Lex");                /* TODO: the real profile (users/NAME.dat) and its name */
    mm_read_profile(&m);
    Canvas c;
    canvas_init(&c, W, H);
    if (self) SDL_setenv("SDL_VIDEODRIVER", "dummy", 0);
    if (gfx_init("Bookworm Adventures (rebuild)", W, H, W, H) != 0) { eng_shutdown(); return 1; }
    GfxTexture *screen = gfx_texture_create(W, H, c.px);
    int rc = 0;
    if (self) rc = selftest(&m, &c, screen);
    else {
        printf("main menu: mouse hover/click, arrows/Tab + Enter, Esc quits\n");
        while (!g_quit) {
            GfxEvent ev;
            while (gfx_poll(&ev) != GFX_EV_NONE) activate(&m, handle(&m, &ev));
            mm_draw(&m, &c);
            gfx_texture_update(screen, c.px);
            gfx_clear(0, 0, 0);
            gfx_draw(screen, 0, 0, W, H, 0, 0, W, H);
            gfx_present();             /* vsync paces the loop */
        }
    }
    gfx_texture_destroy(screen);
    gfx_shutdown();
    canvas_free(&c);
    eng_shutdown();
    return rc;
}
