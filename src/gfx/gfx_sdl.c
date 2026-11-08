/* gfx_sdl.c - SDL2 backend for gfx.h (PC). */
#include "gfx.h"
#include <SDL.h>
#include <stdio.h>

struct GfxTexture { SDL_Texture *tex; int w, h; };

static SDL_Window *g_win;
static SDL_Renderer *g_ren;

int gfx_init(const char *title, int logical_w, int logical_h, int window_w, int window_h) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return -1; }
    g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, window_w, window_h, SDL_WINDOW_RESIZABLE);
    if (!g_win) { fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); SDL_Quit(); return -1; }
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) { fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError()); SDL_DestroyWindow(g_win); SDL_Quit(); return -1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    SDL_RenderSetLogicalSize(g_ren, logical_w, logical_h);   /* letterboxed scaling, like the Vita will need */
    SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
    return 0;
}
void gfx_shutdown(void) {
    if (g_ren) SDL_DestroyRenderer(g_ren);
    if (g_win) SDL_DestroyWindow(g_win);
    g_ren = NULL; g_win = NULL;
    SDL_Quit();
}
void gfx_set_title(const char *title) { if (g_win) SDL_SetWindowTitle(g_win, title); }

GfxTexture *gfx_texture_create(int w, int h, const unsigned char *rgba) {
    GfxTexture *t = (GfxTexture *)SDL_calloc(1, sizeof *t);
    if (!t) return NULL;
    t->tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);  /* bytes R,G,B,A */
    if (!t->tex) { fprintf(stderr, "SDL_CreateTexture %dx%d: %s\n", w, h, SDL_GetError()); SDL_free(t); return NULL; }
    SDL_UpdateTexture(t->tex, NULL, rgba, w * 4);
    SDL_SetTextureBlendMode(t->tex, SDL_BLENDMODE_BLEND);
    t->w = w; t->h = h;
    return t;
}
void gfx_texture_update(GfxTexture *t, const unsigned char *rgba) {
    if (t) SDL_UpdateTexture(t->tex, NULL, rgba, t->w * 4);
}
void gfx_texture_destroy(GfxTexture *t) {
    if (!t) return;
    SDL_DestroyTexture(t->tex);
    SDL_free(t);
}

void gfx_clear(unsigned char r, unsigned char g, unsigned char b) {
    SDL_SetRenderDrawColor(g_ren, r, g, b, 255);
    SDL_RenderClear(g_ren);
}
void gfx_fill_rect(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    SDL_Rect rc = {x, y, w, h};
    SDL_SetRenderDrawColor(g_ren, r, g, b, a);
    SDL_RenderFillRect(g_ren, &rc);
}
void gfx_draw(GfxTexture *t, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    SDL_Rect s = {sx, sy, sw, sh}, d = {dx, dy, dw, dh};
    SDL_RenderCopy(g_ren, t->tex, &s, &d);
}
void gfx_present(void) { SDL_RenderPresent(g_ren); }

int gfx_poll(GfxEvent *ev) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        ev->key = ev->x = ev->y = ev->button = 0;
        if (e.type == SDL_QUIT) { ev->type = GFX_EV_QUIT; return ev->type; }
        /* with SDL_RenderSetLogicalSize, SDL reports mouse positions in logical (game) pixels */
        if (e.type == SDL_MOUSEMOTION) { ev->type = GFX_EV_MOUSE_MOVE; ev->x = e.motion.x; ev->y = e.motion.y; return ev->type; }
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
            ev->type = e.type == SDL_MOUSEBUTTONDOWN ? GFX_EV_MOUSE_DOWN : GFX_EV_MOUSE_UP;
            ev->x = e.button.x; ev->y = e.button.y;
            ev->button = e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : 3;
            return ev->type;
        }
        if (e.type == SDL_KEYDOWN) {
            ev->type = GFX_EV_KEY;
            switch (e.key.keysym.sym) {
            case SDLK_LEFT: ev->key = GFX_KEY_LEFT; break;
            case SDLK_RIGHT: ev->key = GFX_KEY_RIGHT; break;
            case SDLK_UP: ev->key = GFX_KEY_UP; break;
            case SDLK_DOWN: ev->key = GFX_KEY_DOWN; break;
            case SDLK_ESCAPE: ev->key = GFX_KEY_ESCAPE; break;
            case SDLK_SPACE: ev->key = GFX_KEY_SPACE; break;
            case SDLK_RETURN: case SDLK_KP_ENTER: ev->key = GFX_KEY_ENTER; break;
            case SDLK_TAB: ev->key = GFX_KEY_TAB; break;
            default: ev->key = GFX_KEY_OTHER; break;
            }
            return ev->type;
        }
    }
    ev->type = GFX_EV_NONE; ev->key = 0;
    return GFX_EV_NONE;
}
