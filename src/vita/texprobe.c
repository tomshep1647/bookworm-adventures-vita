/* texprobe.c - Vita only. Hold R at launch. Measures how much texture memory SDL2's GXM renderer really hands out.
 * SDL (src/render/vitagxm/SDL_render_vita_gxm_memory.c, SDL2 branch) takes ALL free CDRAM as one texture pool when the first
 * texture is created, and falls back to separate main-memory blocks (logging "CDRAM texture allocation failed") when the pool is
 * full. This creates 1 MB textures (512x512 ABGR, so the size is exact) until SDL reports that fallback, then 16 more, and logs.
 * docs/vita.md has the analysis; the numbers come from the owner's log. */
#include <SDL.h>
#include <psp2/kernel/sysmem.h>
#include <string.h>
#include "applog.h"
#include "texprobe.h"

static int g_fallback_warnings;

static void log_hook(void *ud, int category, SDL_LogPriority pr, const char *msg) {
    (void)ud; (void)category; (void)pr;
    if (strstr(msg, "CDRAM texture allocation failed")) g_fallback_warnings++;
    log_line("SDL: %.150s", msg);
}

static int free_kb(int cdram) {
    SceKernelFreeMemorySizeInfo fm;
    memset(&fm, 0, sizeof fm);
    fm.size = sizeof fm;
    if (sceKernelGetFreeMemorySize(&fm) < 0) return -1;
    return (cdram ? fm.size_cdram : fm.size_user) / 1024;
}

int texprobe_run(void) {
    enum { MAX_TEX = 400, EXTRA = 16 };
    static SDL_Texture *tex[MAX_TEX + 1];
    int n = 0, first_fallback = -1;
    SDL_LogSetOutputFunction(log_hook, NULL);
    log_line("texprobe: free before SDL: cdram %d KB, user %d KB", free_kb(1), free_kb(0));
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { log_line("texprobe: SDL_Init: %s", SDL_GetError()); return -1; }
    SDL_Window *win = SDL_CreateWindow("probe", 0, 0, 960, 544, SDL_WINDOW_SHOWN);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!ren) { log_line("texprobe: renderer: %s", SDL_GetError()); return -1; }
    log_line("texprobe: renderer up: free cdram %d KB, user %d KB (the display buffers are already taken)", free_kb(1), free_kb(0));
    while (n < MAX_TEX) {
        tex[n] = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 512, 512);
        if (!tex[n]) { log_line("texprobe: SDL_CreateTexture #%d failed: %s", n + 1, SDL_GetError()); break; }
        n++;
        if (n == 1) log_line("texprobe: first texture made: free cdram %d KB (SDL's pool now holds all of it)", free_kb(1));
        if (g_fallback_warnings && first_fallback < 0) { first_fallback = n; log_line("texprobe: texture #%d fell back to main memory; free user %d KB", n, free_kb(0)); }
        if (first_fallback >= 0 && n >= first_fallback + EXTRA) break;
        if (n % 16 == 0) log_line("texprobe: %d textures (%d MB), free user %d KB", n, n, free_kb(0));
    }
    int in_pool = first_fallback >= 0 ? first_fallback - 1 : n;
    log_line("texprobe: RESULT %d x 1 MB textures created in total; %d MB fit in SDL's CDRAM pool (%s); free user %d KB",
             n, in_pool, first_fallback >= 0 ? "pool full, SDL fell back" : "pool never filled before the cap or a failure", free_kb(0));
    for (int i = 0; i < n; i++) SDL_DestroyTexture(tex[i]);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
