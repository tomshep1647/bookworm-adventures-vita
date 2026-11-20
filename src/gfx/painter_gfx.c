/* painter_gfx.c - the GPU painter (needs a gfx.h backend), see painter.h */
#include "painter.h"
#include <stdio.h>
#include <string.h>

/* ---- GPU painter ---- */
static void drop(GfxPainter *p, int i) {
    gfx_texture_destroy(p->e[i].tex);
    p->bytes -= p->e[i].bytes;
    p->e[i] = p->e[--p->n];
}
/* make room for `need` more bytes: evict least recently used textures that were not drawn this frame */
static void make_room(GfxPainter *p, unsigned long need) {
    while (p->budget && p->bytes + need > p->budget) {
        int best = -1;
        for (int i = 0; i < p->n; i++)
            if (p->e[i].last_used != p->frame && (best < 0 || p->e[i].last_used < p->e[best].last_used)) best = i;
        if (best < 0) { p->over_budget++; return; }       /* everything resident is in use this frame */
        drop(p, best);
        p->evictions++;
    }
}
static PgEntry *lookup(GfxPainter *p, const char *key, const Image *img) {
    for (int i = 0; i < p->n; i++)
        if (strcmp(p->e[i].key, key) == 0) { p->e[i].last_used = p->frame; p->hits++; return &p->e[i]; }
    if (!img || !img->rgba || p->n >= PG_MAX_TEX) return NULL;
    unsigned long bytes = (unsigned long)img->w * (unsigned long)img->h * 4;
    make_room(p, bytes);
    double t0 = p->clock ? p->clock() : 0;
    GfxTexture *t = gfx_texture_create(img->w, img->h, img->rgba);       /* the one upload */
    if (!t) return NULL;
    if (p->clock) p->upload_ms += (p->clock() - t0) * 1000.0;
    PgEntry *e = &p->e[p->n++];
    snprintf(e->key, sizeof e->key, "%s", key);
    snprintf(e->scene, sizeof e->scene, "%s", p->scene);
    e->tex = t; e->w = img->w; e->h = img->h; e->bytes = bytes; e->last_used = p->frame;
    p->bytes += bytes;
    if (p->bytes > p->peak) p->peak = p->bytes;
    p->uploads++;
    return e;
}
static void gp_blit(Painter *b, const char *key, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy, const Rgba *tint) {
    GfxPainter *p = (GfxPainter *)b;
    PgEntry *e = lookup(p, key, img);
    if (!e) return;
    GfxQuad q = {sx, sy, sw, sh, (float)dx, (float)dy, (float)sw, (float)sh, 0, 0, 0, 255, 255, 255, 255, GFX_BLEND_ALPHA, 0};
    if (tint) { q.r = tint->r; q.g = tint->g; q.b = tint->b; q.a = tint->a; }
    gfx_draw_quad(e->tex, &q);
}
static void gp_fill(Painter *b, int x, int y, int w, int h, Rgba c) { (void)b; gfx_fill_rect(x, y, w, h, c.r, c.g, c.b, c.a); }

static void gp_clip(Painter *b, int x, int y, int w, int h) { (void)b; gfx_set_clip(x, y, w, h); }
static void gp_quad(Painter *b, const char *key, const Image *img, const GfxQuad *q) { gfx_painter_quad((GfxPainter *)b, key, img, q); }

void gfx_painter_init(GfxPainter *p, double (*clock)(void)) {
    memset(p, 0, sizeof *p);
    p->base.blit = gp_blit; p->base.fill = gp_fill; p->base.draw_quad = gp_quad; p->base.clip = gp_clip; p->clock = clock;
}
void gfx_painter_free(GfxPainter *p) { while (p->n) drop(p, p->n - 1); }
void gfx_painter_scene(GfxPainter *p, const char *name, unsigned long budget) {
    for (int i = p->n - 1; i >= 0; i--) if (strcmp(p->e[i].scene, name) != 0) drop(p, i);
    snprintf(p->scene, sizeof p->scene, "%s", name);
    p->budget = budget;
}
void gfx_painter_frame(GfxPainter *p) { p->frame++; }
void gfx_painter_quad(GfxPainter *p, const char *key, const Image *img, const GfxQuad *q) {
    PgEntry *e = lookup(p, key, img);
    if (e) gfx_draw_quad(e->tex, q);
}
PgStats gfx_painter_stats(const GfxPainter *p) {
    PgStats s;
    memset(&s, 0, sizeof s);
    s.textures = (unsigned long)p->n; s.bytes = p->bytes; s.budget = p->budget; s.peak_bytes = p->peak;
    s.uploads = p->uploads; s.hits = p->hits; s.evictions = p->evictions; s.over_budget = p->over_budget; s.upload_ms = p->upload_ms;
    snprintf(s.scene, sizeof s.scene, "%s", p->scene);
    return s;
}
