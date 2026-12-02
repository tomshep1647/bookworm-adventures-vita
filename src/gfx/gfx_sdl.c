/* gfx_sdl.c - SDL2 renderer backend for gfx.h (PC and PS Vita). See gfx.h for the frame model.
 *
 * The game draws into an RGBA render-target texture of the logical size (800x600). gfx_end_canvas draws that texture
 * onto the window/screen, letterboxed, with linear filtering (bilinear). If the renderer has no render targets the
 * backend draws straight to the screen through a viewport and scale instead (logged by gfx_describe).
 * Mouse and finger positions are mapped by us (gfx_util.h), not by SDL_RenderSetLogicalSize, so PC and Vita take the
 * same path; touch-to-mouse emulation in SDL is switched off and SDL_FINGER* events are used. */
#include "gfx.h"
#include "gfx_util.h"
#include <SDL.h>
#include <stdio.h>

struct GfxTexture { SDL_Texture *tex; int w, h; };

static SDL_Window *g_win;
static SDL_Renderer *g_ren;
static SDL_Texture *g_canvas;          /* render target, NULL = fallback (viewport + scale) */
static int g_lw, g_lh;
static int g_on_canvas;                /* 1 while draws go to the canvas */
static GfxuQueue g_q;
static GfxuTouch g_touch;
static GfxTouchInfo g_tinfo;
void gfx_touch_info(GfxTouchInfo *out) { *out = g_tinfo; out->down = g_touch.down; }
static char g_desc[300];

/* The SCREEN size. SDL_GetRendererOutputSize answers with the render target's size while one is set (our 800x600 canvas is the target during
 * a frame), which made every finger position come out scaled onto the canvas (Vita log, 75 of 75 touch lines). So look at the screen. */
static void out_size(int *w, int *h) {
    SDL_Texture *t = SDL_GetRenderTarget(g_ren);
    if (t) SDL_SetRenderTarget(g_ren, NULL);
    SDL_GetRendererOutputSize(g_ren, w, h);
    if (t) SDL_SetRenderTarget(g_ren, t);
}
static int g_stretch;                  /* gfx_set_stretch: the canvas fills the screen (no bars) */
static void letterbox(int *x, int *y, int *w, int *h) { int ow, oh; out_size(&ow, &oh); gfxu_fit(g_stretch, ow, oh, g_lw, g_lh, x, y, w, h); }
void gfx_set_stretch(int percent) { g_stretch = percent > 0 ? percent : 0; }
int gfx_stretched(void) { return g_stretch; }
static void begin_canvas(void) {
    if (g_canvas) SDL_RenderSetViewport(g_ren, NULL), SDL_SetRenderTarget(g_ren, g_canvas);
    else {
        int x, y, w, h; letterbox(&x, &y, &w, &h);
        SDL_Rect vp = {x, y, w, h};
        SDL_RenderSetViewport(g_ren, &vp);
        SDL_RenderSetScale(g_ren, (float)w / (float)g_lw, (float)h / (float)g_lh);
    }
    g_on_canvas = 1;
}

int gfx_init(const char *title, int lw, int lh, int ww, int wh) {
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");      /* we turn finger events into mouse events ourselves */
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return -1; }
    g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, SDL_WINDOW_RESIZABLE);
    if (!g_win) { fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError()); SDL_Quit(); return -1; }
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) { fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError()); SDL_DestroyWindow(g_win); SDL_Quit(); return -1; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");   /* applies to textures created from here on */
    SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
    g_lw = lw; g_lh = lh;
    SDL_RendererInfo ri; memset(&ri, 0, sizeof ri);
    SDL_GetRendererInfo(g_ren, &ri);
    if (ri.flags & SDL_RENDERER_TARGETTEXTURE)
        g_canvas = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, lw, lh);
    int ow, oh; out_size(&ow, &oh);
    int x, y, w, h; gfxu_letterbox(ow, oh, lw, lh, &x, &y, &w, &h);
    snprintf(g_desc, sizeof g_desc, "SDL %d.%d.%d renderer '%s'%s%s, screen %dx%d, canvas %dx%d -> %dx%d at x %d y %d, %s",
             SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_PATCHLEVEL, ri.name ? ri.name : "?",
             ri.flags & SDL_RENDERER_ACCELERATED ? ", accelerated" : ", software", ri.flags & SDL_RENDERER_PRESENTVSYNC ? ", vsync" : "",
             ow, oh, lw, lh, w, h, x, y, g_canvas ? "bilinear via render target" : "NO render targets: viewport + scale fallback");
    begin_canvas();
    return 0;
}
void gfx_shutdown(void) {
    if (g_canvas) SDL_DestroyTexture(g_canvas);
    if (g_ren) SDL_DestroyRenderer(g_ren);
    if (g_win) SDL_DestroyWindow(g_win);
    g_canvas = NULL; g_ren = NULL; g_win = NULL;
    SDL_Quit();
}
void gfx_set_title(const char *title) { if (g_win) SDL_SetWindowTitle(g_win, title); }
const char *gfx_describe(void) { return g_desc; }

GfxTexture *gfx_texture_create(int w, int h, const unsigned char *rgba) {
    GfxTexture *t = (GfxTexture *)SDL_calloc(1, sizeof *t);
    if (!t) return NULL;
    t->tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);  /* bytes R,G,B,A */
    if (!t->tex) { fprintf(stderr, "SDL_CreateTexture %dx%d: %s\n", w, h, SDL_GetError()); SDL_free(t); return NULL; }
    if (rgba) SDL_UpdateTexture(t->tex, NULL, rgba, w * 4);
    SDL_SetTextureBlendMode(t->tex, SDL_BLENDMODE_BLEND);
    t->w = w; t->h = h;
    return t;
}
void gfx_texture_update(GfxTexture *t, const unsigned char *rgba) { if (t) SDL_UpdateTexture(t->tex, NULL, rgba, t->w * 4); }
GfxTexture *gfx_video_texture(int w, int h) {
    GfxTexture *t = (GfxTexture *)SDL_calloc(1, sizeof *t);
    if (!t) return NULL;
    t->tex = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_NV12, SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!t->tex) { fprintf(stderr, "SDL_CreateTexture NV12 %dx%d: %s\n", w, h, SDL_GetError()); SDL_free(t); return NULL; }
    t->w = w; t->h = h;
    return t;
}
void gfx_video_update(GfxTexture *t, const unsigned char *y, int ypitch, const unsigned char *uv, int uvpitch) { if (t) SDL_UpdateNVTexture(t->tex, NULL, y, ypitch, uv, uvpitch); }
void gfx_texture_destroy(GfxTexture *t) { if (t) { SDL_DestroyTexture(t->tex); SDL_free(t); } }

void gfx_clear(unsigned char r, unsigned char g, unsigned char b) {
    if (!g_on_canvas) begin_canvas();
    SDL_SetRenderDrawColor(g_ren, r, g, b, 255);
    SDL_RenderClear(g_ren);
}
void gfx_set_clip(int x, int y, int w, int h) {
    if (!g_on_canvas) begin_canvas();
    SDL_Rect rc = {x, y, w, h};
    SDL_RenderSetClipRect(g_ren, w > 0 && h > 0 ? &rc : NULL);     /* logical (canvas) coordinates, also in the viewport + scale fallback */
}
void gfx_fill_rect(int x, int y, int w, int h, unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    if (!g_on_canvas) begin_canvas();
    SDL_Rect rc = {x, y, w, h};
    SDL_SetRenderDrawColor(g_ren, r, g, b, a);
    SDL_SetRenderDrawBlendMode(g_ren, a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);   /* a translucent fill blends (the dialog's dimming, T26), as the canvas painter does */
    SDL_RenderFillRect(g_ren, &rc);
}
void gfx_draw(GfxTexture *t, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    if (!t) return;
    if (!g_on_canvas) begin_canvas();
    SDL_Rect s = {sx, sy, sw, sh}, d = {dx, dy, dw, dh};
    SDL_SetTextureColorMod(t->tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(t->tex, 255);
    SDL_SetTextureBlendMode(t->tex, SDL_BLENDMODE_BLEND);
    SDL_RenderCopy(g_ren, t->tex, &s, &d);
}
void gfx_draw_quad(GfxTexture *t, const GfxQuad *q) {
    if (!t) return;
    if (!g_on_canvas) begin_canvas();
    SDL_Rect s = {q->sx, q->sy, q->sw, q->sh};
    SDL_FRect d = {q->dx, q->dy, q->dw, q->dh};
    SDL_FPoint c = {q->cx, q->cy};
    SDL_SetTextureColorMod(t->tex, q->r, q->g, q->b);
    SDL_SetTextureAlphaMod(t->tex, q->a);
    SDL_SetTextureBlendMode(t->tex, q->blend == GFX_BLEND_ADD ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND);
    SDL_RenderCopyExF(g_ren, t->tex, &s, &d, (double)q->angle * 57.29577951308232, &c, (SDL_RendererFlip)((q->flip & GFX_FLIP_H ? SDL_FLIP_HORIZONTAL : 0) | (q->flip & GFX_FLIP_V ? SDL_FLIP_VERTICAL : 0)));
}

void gfx_end_canvas(void) {
    if (!g_on_canvas) return;
    g_on_canvas = 0;
    SDL_RenderSetClipRect(g_ren, NULL);
    if (g_canvas) {
        SDL_SetRenderTarget(g_ren, NULL);
        SDL_RenderSetViewport(g_ren, NULL);
        SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
        SDL_RenderClear(g_ren);                            /* the bars */
        int x, y, w, h; letterbox(&x, &y, &w, &h);
        SDL_Rect d = {x, y, w, h};
        SDL_SetTextureBlendMode(g_canvas, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(g_ren, g_canvas, NULL, &d);
    } else {
        SDL_RenderSetViewport(g_ren, NULL);
        SDL_RenderSetScale(g_ren, 1.0f, 1.0f);
    }
}
void gfx_draw_screen(GfxTexture *t, int x, int y) {
    if (!t) return;
    gfx_end_canvas();
    SDL_Rect d = {x, y, t->w, t->h};
    SDL_SetTextureColorMod(t->tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(t->tex, 255);
    SDL_SetTextureBlendMode(t->tex, SDL_BLENDMODE_BLEND);
    SDL_RenderCopy(g_ren, t->tex, NULL, &d);
}
void gfx_present(void) {
    gfx_end_canvas();
    SDL_RenderPresent(g_ren);
    begin_canvas();                    /* the next frame starts on the canvas */
}

/* ---- input ---- */
static void to_game(float wx, float wy, int *gx, int *gy) {
    int x, y, w, h; letterbox(&x, &y, &w, &h);
    gfxu_to_game((int)wx, (int)wy, x, y, w, h, g_lw, g_lh, gx, gy);
}
static char g_text[256]; static int g_text_len, g_text_on;
void gfx_text_input(int on) {
    g_text_len = 0; g_text[0] = 0; g_text_on = on;
    if (on) SDL_StartTextInput(); else SDL_StopTextInput();
}
int gfx_text_take(char *out, int outsz) {
    int n = g_text_len < outsz - 1 ? g_text_len : outsz - 1;
    if (n < 0) n = 0;
    memcpy(out, g_text, (size_t)n); out[n] = 0;
    g_text_len = 0; g_text[0] = 0;
    return n;
}
void gfx_post_key(int key) { gfxu_push(&g_q, GFX_EV_KEY, key, 0, 0, 0); }
void gfx_post_quit(void) { gfxu_push(&g_q, GFX_EV_QUIT, 0, 0, 0, 0); }

/* SDL's renderer watches input events and rewrites their positions (mouse and finger) into the render target's or viewport's coordinates while
 * a target/viewport/scale is set: with our 800x600 canvas as the target, a finger at raw y 0.5 arrived as 0.5515 (PC selftest). We map positions
 * ourselves from the real window, so events are pumped with the renderer in its neutral screen state and the frame state is put back after. */
int gfx_poll(GfxEvent *ev) {
    SDL_Event e;
    SDL_Texture *tgt = SDL_GetRenderTarget(g_ren);
    if (tgt) SDL_SetRenderTarget(g_ren, NULL);
    SDL_Rect vp; float scx, scy;
    SDL_RenderGetViewport(g_ren, &vp); SDL_RenderGetScale(g_ren, &scx, &scy);
    SDL_RenderSetViewport(g_ren, NULL); SDL_RenderSetScale(g_ren, 1.0f, 1.0f);
    while (SDL_PollEvent(&e)) {
        int gx, gy;
        switch (e.type) {
        case SDL_QUIT: gfx_post_quit(); break;
        case SDL_MOUSEMOTION: if (g_touch.down) g_tinfo.mouse_while_down++; to_game((float)e.motion.x, (float)e.motion.y, &gx, &gy); gfxu_push(&g_q, GFX_EV_MOUSE_MOVE, 0, gx, gy, 0); break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (g_touch.down) g_tinfo.mouse_while_down++;
            to_game((float)e.button.x, (float)e.button.y, &gx, &gy);
            gfxu_push(&g_q, e.type == SDL_MOUSEBUTTONDOWN ? GFX_EV_MOUSE_DOWN : GFX_EV_MOUSE_UP, 0, gx, gy,
                      e.button.button == SDL_BUTTON_LEFT ? 1 : e.button.button == SDL_BUTTON_MIDDLE ? 2 : 3);
            break;
        case SDL_FINGERDOWN: case SDL_FINGERMOTION: case SDL_FINGERUP: {
            /* tfinger.x/y are 0..1 over the whole screen; the Vita panel covers the screen exactly */
            static SDL_FingerID cur; static int have;
            if (e.type == SDL_FINGERDOWN && !have) { cur = e.tfinger.fingerId; have = 1; }
            if (!have || e.tfinger.fingerId != cur) break;
            int ow, oh; out_size(&ow, &oh);
            g_tinfo.nx = e.tfinger.x; g_tinfo.ny = e.tfinger.y;
            gfxu_finger_to_game_fit(g_stretch, e.tfinger.x, e.tfinger.y, ow, oh, g_lw, g_lh, &g_tinfo.sx, &g_tinfo.sy, &gx, &gy);
            g_tinfo.gx = gx; g_tinfo.gy = gy;
            gfxu_touch(&g_q, &g_touch, e.type != SDL_FINGERUP, gx, gy);
            if (e.type == SDL_FINGERUP) have = 0;
            break; }
        case SDL_TEXTINPUT:
            if (g_text_on) { size_t l = strlen(e.text.text); if (g_text_len + (int)l < (int)sizeof g_text) { memcpy(g_text + g_text_len, e.text.text, l); g_text_len += (int)l; g_text[g_text_len] = 0; } }
            break;
        case SDL_KEYDOWN: {
            int k;
            switch (e.key.keysym.sym) {
            case SDLK_LEFT: k = GFX_KEY_LEFT; break;
            case SDLK_RIGHT: k = GFX_KEY_RIGHT; break;
            case SDLK_UP: k = GFX_KEY_UP; break;
            case SDLK_DOWN: k = GFX_KEY_DOWN; break;
            case SDLK_ESCAPE: k = GFX_KEY_ESCAPE; break;
            case SDLK_SPACE: k = GFX_KEY_SPACE; break;
            case SDLK_RETURN: case SDLK_KP_ENTER: k = GFX_KEY_ENTER; break;
            case SDLK_TAB: k = GFX_KEY_TAB; break;
            case SDLK_BACKSPACE: k = GFX_KEY_BACKSPACE; break;
            case SDLK_4: case SDLK_KP_4: k = GFX_KEY_4; break;
            default: k = GFX_KEY_OTHER; break;
            }
            gfx_post_key(k);
            break; }
        default: break;
        }
        if (g_q.head != g_q.tail) break;
    }
    SDL_RenderSetViewport(g_ren, &vp); SDL_RenderSetScale(g_ren, scx, scy);
    if (tgt) SDL_SetRenderTarget(g_ren, tgt);
    return gfxu_pop(&g_q, ev);
}
