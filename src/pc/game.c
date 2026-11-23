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
#include "gfx_util.h"
#include "mainmenu.h"
#include "painter.h"
#include <SDL.h>
#include <sys/stat.h>
#include "menuapp.h"
#include "applog.h"
#include "audio_sdl.h"
#include "fs.h"
#include <stdio.h>
#include <string.h>

#define W 800
#define H 600

static int g_quit, g_want_battle;

static void activate(MainMenu *m, int b) {
    (void)m;
    if (b < 0) return;
    printf("clicked %s", mm_name(b));
    switch (b) {
    case MM_QUIT: printf(" -> closing (the original's \"really quit?\" dialog is not built yet)\n"); g_quit = 1; break;
    case MM_ADVENTURE: printf(" -> the first battle (map and loading screen skipped)\n"); g_want_battle = 1; break;
    default: printf(" -> not built yet\n"); break;
    }
    fflush(stdout);
}

static int handle(MainMenu *m, const GfxEvent *ev) {
    switch (ev->type) {
    case GFX_EV_QUIT: g_quit = 1; return -1;
    case GFX_EV_MOUSE_MOVE: return ev->touch ? mm_touch_move(m, ev->x, ev->y) : mm_mouse_move(m, ev->x, ev->y);   /* mouse: pixel-exact; finger: generous */
    case GFX_EV_MOUSE_DOWN: return ev->touch ? mm_touch_down(m, ev->x, ev->y) : ev->button == 1 ? mm_mouse_down(m, ev->x, ev->y) : -1;
    case GFX_EV_MOUSE_UP: return ev->touch ? mm_touch_up(m, ev->x, ev->y) : ev->button == 1 ? mm_mouse_up(m, ev->x, ev->y) : -1;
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
/* SDL_PeepEvents(ADDEVENT) queues an event exactly as given. SDL_PushEvent would run SDL's renderer watcher, which rewrites positions into the render
 * target's coordinates; a real device's events are pumped inside gfx_poll, where gfx_sdl.c puts the renderer in its neutral state first. */
static void post(SDL_Event *e) { SDL_PeepEvents(e, 1, SDL_ADDEVENT, 0, 0); }
/* the selftest window has the Vita's shape (960x544): the canvas is letterboxed, so positions are given in game pixels and converted */
static int win_x(int gx) { int cx, cy, cw, ch; gfxu_letterbox(960, 544, W, H, &cx, &cy, &cw, &ch); return cx + gx * cw / W; }
static int win_y(int gy) { int cx, cy, cw, ch; gfxu_letterbox(960, 544, W, H, &cx, &cy, &cw, &ch); return cy + gy * ch / H; }
static void push_mouse(int type, int x, int y) {
    SDL_Event e;
    x = win_x(x); y = win_y(y);
    memset(&e, 0, sizeof e);
    if (type == SDL_MOUSEMOTION) { e.type = type; e.motion.x = x; e.motion.y = y; }
    else { e.type = type; e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; e.button.state = type == SDL_MOUSEBUTTONDOWN ? SDL_PRESSED : SDL_RELEASED; }
    post(&e);
}
static void push_finger(int type, float x, float y) {   /* normalized 0..1 over the window, as SDL reports touch */
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = type; e.tfinger.fingerId = 1; e.tfinger.x = x; e.tfinger.y = y;
    post(&e);
}
static void push_key(SDL_Keycode k) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = SDL_KEYDOWN; e.key.keysym.sym = k; e.key.state = SDL_PRESSED;
    post(&e);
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
    check(m->focus == MM_CHANGE_USER, "Right, Right from nothing: the first selects Adventure, the second moves spatially to the link");
    push_key(SDLK_RETURN); drain(m, &act);
    check(act == MM_CHANGE_USER, "Enter activates the selection");
    /* touch: raw finger x,y are 0..1 over the 960x544 screen; the canvas sits at x 117..842. The render target (the canvas) is active here as in a
     * real frame, which is exactly when the Vita mapped fingers onto 800x600 instead of the screen. */
    act = -1;
    float lx = (float)win_x(230) / 960, ly = (float)win_y(300) / 544;
    push_finger(SDL_FINGERDOWN, lx, ly); drain(m, &act);
    check(m->hover == MM_ADVENTURE, "finger down on the library hovers Adventure");
    push_finger(SDL_FINGERUP, lx, ly); drain(m, &act);
    check(act == MM_ADVENTURE && m->hover == -1, "lifting the finger activates it and clears the hover");
    {
        GfxTouchInfo ti;
        int cx, cy, cw, ch; gfxu_letterbox(960, 544, W, H, &cx, &cy, &cw, &ch);
        struct { float nx, ny; int ex, ey, tol; const char *what; } t[] = {
            {0.5f, 0.5f, 400, 300, 2, "raw (0.5, 0.5) -> about (400, 300)"},
            {(float)cx / 960, 0.5f, 0, 300, 1, "raw x of 117/960 -> game x 0"},
            {(float)(cx + cw) / 960, 0.5f, 800, 300, 1, "raw x of (117+725)/960 -> game x 800"},
            {0.8390f, 0.9844f, (int)((0.8390 * 960 - cx) * 800.0 / cw), (int)(0.9844 * 544 * 600.0 / 544), 2, "raw (0.8390, 0.9844) -> sx = raw*960, gx = (sx-117)*800/725"},
        };
        for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
            push_finger(SDL_FINGERDOWN, t[i].nx, t[i].ny); drain(m, &act); gfx_touch_info(&ti);
            check(abs(ti.gx - t[i].ex) <= t[i].tol && abs(ti.gy - t[i].ey) <= t[i].tol && ti.sx == (int)(t[i].nx * 960) && ti.sy == (int)(t[i].ny * 544),
                  t[i].what);
            if (abs(ti.gx - t[i].ex) > t[i].tol) printf("  got game %d,%d screen %d,%d, want %d,%d\n", ti.gx, ti.gy, ti.sx, ti.sy, t[i].ex, t[i].ey);
            push_finger(SDL_FINGERUP, t[i].nx, t[i].ny); drain(m, &act);
        }
        /* a tap in a black bar hits nothing: no hover, no activation, game x outside 0..799 */
        float bars[2] = {0.05f, 0.97f};
        for (int i = 0; i < 2; i++) {
            act = -1;
            push_finger(SDL_FINGERDOWN, bars[i], 0.55f); drain(m, &act); gfx_touch_info(&ti);
            check(m->hover == -1 && (ti.gx < 0 || ti.gx >= 800), "a tap in a black bar hovers nothing");
            push_finger(SDL_FINGERUP, bars[i], 0.55f); drain(m, &act);
            check(act == -1, "a tap in a black bar activates nothing");
        }
    }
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
    /* the GPU path through SDL's renderer (software renderer under the dummy driver): painter, rotated additive quad, screen label */
    static GfxPainter gp;
    gfx_painter_init(&gp, NULL);
    gfx_painter_scene(&gp, "mainmenu", 24ul * 1024 * 1024);
    const Image *lg = eng_image("IMAGE_MM_LOGO", NULL, NULL);
    SDL_ClearError();   /* the accelerated renderer attempt in gfx_init leaves one under the dummy driver */
    Uint64 g0 = SDL_GetPerformanceCounter();
    for (int i = 0; i < 60; i++) {
        gfx_painter_frame(&gp);
        gfx_clear(0, 0, 0);
        mm_paint(m, &gp.base);
        GfxQuad q = {0, 0, lg->w, lg->h, 100, 250, lg->w / 2.0f, lg->h / 2.0f, (float)i * 0.1f, lg->w / 4.0f, lg->h / 4.0f, 255, 200, 200, 128, GFX_BLEND_ADD, 0};
        gfx_painter_quad(&gp, "IMAGE_MM_LOGO", lg, &q);
        gfx_draw_screen(screen, 0, 0);
        gfx_present();
    }
    double gms = (double)(SDL_GetPerformanceCounter() - g0) * 1000.0 / (double)SDL_GetPerformanceFrequency() / 60.0;
    PgStats gs = gfx_painter_stats(&gp);
    check(gs.uploads == gs.textures && gs.uploads >= 5, "GPU painter uploaded each image once (no re-uploads)");
    check(gs.hits > 60 * 5, "GPU painter drew from its cache after the first frame");
    if (SDL_GetError()[0]) printf("sdl error: %s\n", SDL_GetError());
    check(SDL_GetError()[0] == 0, "no SDL error during the GPU path");
    printf("gpu: %s\ngpu: %.2f ms per frame via the SDL renderer (%lu textures, %.2f MB, %lu uploads)\n", gfx_describe(), gms, gs.textures, (double)gs.bytes / 1048576.0, gs.uploads);
    gfx_painter_free(&gp);
    printf("selftest: %d passed, %d failed (build/game_selftest.png shows the Quit hover)\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

/* T48: the window runs the Vita app's own loop (menuapp: the main menu, its dialogs, the battle, the curtain) on the SDL backend, with sound; the user data
 * (users, profiles, options, log) in build/pcdata. --selftest keeps the old scripted check of the menu (make test). */
static double pc_now(void) { return SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }
static void pc_memtext(char *b, size_t n) { snprintf(b, n, "memory: (PC, not measured)"); }
static void pc_poll(void) {}
static int pc_audio(char *info, int infosz) {
    int r = audio_sdl_open(fs_read, info, infosz);
    if (r == 0) audio_sdl_prefetch(fs_set_lock);
    return r;
}
static int run_app(const char *data) {
    mkdir("build/pcdata", 0755);
    eng_users_dir = "build/pcdata"; eng_options_file = "build/pcdata/options.txt";
    log_start("build/pcdata/log.txt", "bookworm PC window (menuapp)");
    printf("the app's menu loop in a window (log: build/pcdata/log.txt); mouse, arrows, Enter = Cross, Esc = Circle; close the window to quit\n");
    MenuAppCfg cfg = {data, "pc", pc_now, pc_memtext, pc_poll, "build/overlay", 0, pc_audio};
    int rc = menuapp_run(&cfg);
    audio_sdl_close();
    return rc == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    int self = argc > 1 && strcmp(argv[1], "--selftest") == 0;
    const char *data = argc > 1 + self ? argv[1 + self] : "input/main.pak";
    if (!self) return run_app(data);
    char err[400];
    if (eng_init(data, err, sizeof err) != 0) { fprintf(stderr, "%s\n", err); return 1; }
    if (!fs_overlay_path()) fs_set_overlay("build/overlay");
    int failed = eng_boot();
    printf("boot: %d failed step(s), %d missing native(s)\n", failed, eng_missing_count());

    MainMenu m;
    mm_init(&m, "Lex");                /* TODO: the real profile (users/NAME.dat) and its name */
    mm_read_profile(&m);
    mm_load_anim(&m);                  /* Lex idling (src/anim); the menu works without him if the file is missing */
    Canvas c;
    canvas_init(&c, W, H);
    if (self) SDL_setenv("SDL_VIDEODRIVER", "dummy", 0);
    if (gfx_init("Bookworm Adventures (rebuild)", W, H, self ? 960 : W, self ? 544 : H) != 0) { eng_shutdown(); return 1; }
    GfxTexture *screen = gfx_texture_create(W, H, c.px);
    int rc = 0;
    if (self) rc = selftest(&m, &c, screen);
    else {
        printf("main menu (GPU painter, %s): mouse hover/click, arrows/Tab + Enter, Esc quits\n", gfx_describe());
        static GfxPainter gp;          /* the same path the Vita uses: textures uploaded once, drawn as quads */
        gfx_painter_init(&gp, NULL);
        gfx_painter_scene(&gp, "mainmenu", 24ul * 1024 * 1024);
        unsigned last_ms = SDL_GetTicks();
        int in_battle = 0;
        while (!g_quit) {
            unsigned now_ms = SDL_GetTicks();
            if (in_battle) {          /* M0-M2: the battle is only drawn; Esc quits */
                eng_battle_update((now_ms - last_ms) / 1000.0);
                last_ms = now_ms;
                GfxEvent bev;
                while (gfx_poll(&bev) != GFX_EV_NONE) {
                    if (bev.type == GFX_EV_QUIT || (bev.type == GFX_EV_KEY && bev.key == GFX_KEY_ESCAPE)) g_quit = 1;
                    else if (bev.type == GFX_EV_MOUSE_MOVE) eng_battle_mouse_move(bev.x, bev.y);
                    else if (bev.type == GFX_EV_MOUSE_DOWN) eng_battle_mouse(bev.x, bev.y, bev.touch ? 1 : bev.button, 1);
                    else if (bev.type == GFX_EV_MOUSE_UP) eng_battle_mouse(bev.x, bev.y, bev.touch ? 1 : bev.button, 0);
                    else if (bev.type == GFX_EV_KEY) eng_battle_key(bev.key);
                }
                gfx_painter_frame(&gp);
                gfx_clear(0, 0, 0);
                eng_battle_draw(&gp.base);
                gfx_present();
                continue;
            }
            mm_update(&m, (now_ms - last_ms) / 1000.0);
            last_ms = now_ms;
            GfxEvent ev;
            while (gfx_poll(&ev) != GFX_EV_NONE) activate(&m, handle(&m, &ev));
            if (g_want_battle) {
                g_want_battle = 0;
                gfx_painter_scene(&gp, "battle", 64ul * 1024 * 1024);
                eng_set_painter(&gp.base);
                if (eng_battle_start() != 0) { fprintf(stderr, "battle start failed\n"); g_quit = 1; continue; }
                eng_battle_preload(&gp.base);
                in_battle = 1; last_ms = SDL_GetTicks();
                continue;
            }
            gfx_painter_frame(&gp);
            gfx_clear(0, 0, 0);
            mm_paint(&m, &gp.base);
            gfx_present();             /* vsync paces the loop */
        }
        PgStats st = gfx_painter_stats(&gp);
        printf("textures: %lu resident, %.2f MB, %lu uploads, %lu draws from cache\n", st.textures, (double)st.bytes / 1048576.0, st.uploads, st.hits);
        gfx_painter_free(&gp);
    }
    gfx_texture_destroy(screen);
    gfx_shutdown();
    canvas_free(&c);
    mm_free(&m);
    eng_shutdown();
    return rc;
}
