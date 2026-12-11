/* engine.c - see engine.h. Evidence for each native: docs/engine_api.md (names) and the call sites (tools/pseudo.py).
 * Every behaviour inferred from call sites is marked TODO(verify). */
#include "engine.h"
#include "fs.h"
#include "painter.h"
#include "resources.h"
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ log */
static void log_stdout(const char *line) { printf("%s\n", line); fflush(stdout); }
static EngLogFn g_log = log_stdout;
void eng_set_log(EngLogFn fn) { g_log = fn ? fn : log_stdout; }
void eng_log(const char *fmt, ...) {
    char buf[1200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_log(buf);
}

/* ------------------------------------------------------------------ state */
typedef struct {
    char key[128];          /* resource id or GetImage name */
    int res;                /* manifest index, -1 for runtime images */
    int state;              /* 0 not loaded, 1 loaded, -1 failed */
    Image img;              /* for runtime images: a view of cv */
    Canvas cv; int is_canvas; unsigned version;     /* version: bumped on every write to a created image (GPU painter cache key) */
    int cols, rows;
} EImg;
typedef struct { int res; int state; Font font; } EFont;

static VM *L;
static ResManifest g_man;
static EImg *g_img; static int g_nimg, g_capimg;
static EFont *g_font; static int g_nfont;
static int g_missing;
static unsigned long g_rand = 0x2545F491;       /* fixed for the tests; the Vita app seeds it from the clock (eng_seed_random) */
void eng_seed_random(unsigned long seed) { g_rand = seed ? seed : 0x2545F491; }

VM *eng_vm(void) { return L; }
int eng_missing_count(void) { return g_missing; }

static Table *reg(const char *name) {     /* a table kept in the registry (rooted for the GC) */
    Value v = table_gets(L->registry, name);
    if (v.t == T_TABLE) return v.v.h;
    Table *t = vm_newtable();
    table_sets(L, L->registry, name, vtab(t));
    return t;
}
static const char *str_arg(Value *a, int n, int i) { return i < n && a[i].t == T_STR ? a[i].v.s->s : NULL; }
static double num_arg(Value *a, int n, int i, double def) { return i < n && a[i].t == T_NUM ? a[i].v.n : def; }
/* the hidden fields (__img, __gfx, __font, __app, ...) interned once per VM: hidden_id runs for every native that takes self (T3) */
static struct { const char *lit; Str *s; } g_hid[16];
static int g_nhid;
static Table *g_hid_root;
static Str *hid_key(const char *field) {
    for (int i = 0; i < g_nhid; i++) if (g_hid[i].lit == field || strcmp(g_hid[i].lit, field) == 0) return g_hid[i].s;
    Str *k = vm_cstr(field);
    if (g_nhid < 16 && g_hid_root) { table_set(L, g_hid_root, vnum(g_nhid), vstr(k)); g_hid[g_nhid].lit = field; g_hid[g_nhid].s = k; g_nhid++; }   /* rooted */
    return k;
}
static int hidden_id(Value obj, const char *field) {
    if (obj.t != T_TABLE) return -1;
    Value v = table_get(obj.v.h, vstr(hid_key(field)));
    return v.t == T_NUM ? (int)v.v.n : -1;
}

/* ---- missing natives: logged once per Class:Name, return nil ---- */
static int missing_fn(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }
static void note_missing(const char *cls, const char *name, const char *kind) {
    char key[200];
    snprintf(key, sizeof key, "%s:%s", cls, name);
    Table *seen = reg("eng_missing");
    if (table_gets(seen, key).t != T_NIL) return;
    table_sets(L, seen, key, vbool(1));
    if (kind[0] == 'M') g_missing++;
    eng_log("%s native %s", kind, key);
}

/* A class = methods table + metatable whose __index finds the method or reports it missing.
 * The metatable stores its class name and methods under fixed keys. */
/* the metatable keys, interned once per VM (class_index runs for every method call on an engine object; table_gets interns its key each time) */
static Str *g_k_methods, *g_k_class, *g_k_stubs;
static void class_keys(void) { g_k_methods = vm_cstr("__methods"); g_k_class = vm_cstr("__class"); g_k_stubs = vm_cstr("__stubs"); }
static int class_index(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 2 || a[0].t != T_TABLE || !a[0].v.h->meta) return 0;
    Table *mt = a[0].v.h->meta;
    Value methods = table_get(mt, vstr(g_k_methods));
    if (methods.t == T_TABLE) {
        Value f = table_get(methods.v.h, a[1]);
        if (f.t != T_NIL) return vm_ret(L, f);
    }
    if (a[1].t == T_STR && a[1].v.s->s[0] != '_' && strncmp(a[1].v.s->s, "m", 1) != 0) {
        Value cls = table_get(mt, vstr(g_k_class));
        Value stubs = table_get(mt, vstr(g_k_stubs));
        int stub = stubs.t == T_TABLE && table_get(stubs.v.h, a[1]).t != T_NIL;
        note_missing(cls.t == T_STR ? cls.v.s->s : "?", a[1].v.s->s, stub ? "stub (silent)" : "MISSING");
        return vm_ret(L, vcf(missing_fn));
    }
    return 0;
}
typedef struct { const char *name; CFn fn; } Reg;
static Table *new_class(const char *name, const Reg *methods, const char *const *stubs) {
    Table *mt = reg(name);
    Table *m = vm_newtable();
    table_sets(L, mt, "__methods", vtab(m));
    table_sets(L, mt, "__class", vstr(vm_cstr(name)));
    /* T3: __index is the methods table itself (a method call is a plain table lookup, no C call); only a miss reaches class_index, through
     * the methods table's own metatable, which carries the same __methods/__class/__stubs keys for the report */
    table_sets(L, mt, "__index", vtab(m));
    Table *mm = vm_newtable();
    vm_setmeta(m, mm);
    table_sets(L, mm, "__methods", vtab(m));
    table_sets(L, mm, "__class", vstr(vm_cstr(name)));
    table_sets(L, mm, "__index", vcf(class_index));
    for (const Reg *r = methods; r && r->name; r++) table_sets(L, m, r->name, vcf(r->fn));
    if (stubs) {
        Table *s = vm_newtable();
        for (const char *const *p = stubs; *p; p++) table_sets(L, s, *p, vbool(1));
        table_sets(L, mt, "__stubs", vtab(s));
        table_sets(L, mm, "__stubs", vtab(s));
    }
    return mt;
}
static Value new_object(Table *mt, const char *field, int id) {
    Table *t = vm_newtable();
    vm_setmeta(t, mt);
    vm_set_userdata(t);                 /* C++ objects were userdata: common.DeepCopy must not copy them (T16: a copied effect's text image lost its methods) */
    table_sets(L, t, field, vnum(id));
    return vtab(t);
}

/* ------------------------------------------------------------------ images */
static int g_img_log_lazy;     /* set once the battle's preload is done */
static unsigned long g_load_n; static double g_load_ms;     /* image decodes and pam loads so far (eng_load_stats: the Vita's slow-frame lines) */
void eng_load_stats(unsigned long *n, double *ms) { if (n) *n = g_load_n; if (ms) *ms = g_load_ms; }
static int img_slot(const char *key, int res) {
    for (int i = 0; i < g_nimg; i++) if (strcmp(g_img[i].key, key) == 0) return i;
    if (g_nimg == g_capimg) {
        int nc = g_capimg ? g_capimg * 2 : 512;
        EImg *ni = (EImg *)realloc(g_img, sizeof *ni * (size_t)nc);
        if (!ni) return -1;
        g_img = ni; g_capimg = nc;
    }
    EImg *e = &g_img[g_nimg];
    memset(e, 0, sizeof *e);
    snprintf(e->key, sizeof e->key, "%s", key);
    e->res = res; e->cols = e->rows = 1;
    if (strncmp(key, "!__", 3) == 0) e->is_canvas = 1;   /* scratch image: empty until Create(w, h) */
    return g_nimg++;
}
/* load on first use. Manifest images use their path, rows/cols; GetImage paths are loaded as given. */
static EImg *img_get(int id) {
    if (id < 0 || id >= g_nimg) return NULL;
    EImg *e = &g_img[id];
    if (e->state == 0 && !e->is_canvas) {
        const char *path = e->res >= 0 ? g_man.res[e->res].path : e->key;
        char err[512];
        if (e->res >= 0) { e->cols = g_man.res[e->res].cols; e->rows = g_man.res[e->res].rows; }
        double t0 = vm_gc_clock ? vm_gc_clock() : 0;
        if (img_load(&e->img, path, err, sizeof err, NULL, 0) == 0) e->state = 1;
        else { e->state = -1; eng_log("image %s: %s", e->key, err); }
        double ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0.0;
        g_load_n++; g_load_ms += ms;
        if (g_img_log_lazy && e->state == 1)       /* after the battle's preload: a decode in the middle of play (a frame hitch; T3) */
            eng_log("image decoded during play: %s %dx%d in %.1f ms", e->key, e->img.w, e->img.h, ms);
    }
    return e;
}
static int img_w(EImg *e) { return e && e->state == 1 ? e->img.w : 0; }
static int img_h(EImg *e) { return e && e->state == 1 ? e->img.h : 0; }
static EImg *self_img(Value *a, int n) { return n > 0 ? img_get(hidden_id(a[0], "__img")) : NULL; }

static int i_GetWidth(VM *Lx, Value *a, int n) { (void)Lx; return vm_ret(L, vnum(img_w(self_img(a, n)))); }
static int i_GetHeight(VM *Lx, Value *a, int n) { (void)Lx; return vm_ret(L, vnum(img_h(self_img(a, n)))); }
static int i_GetCelWidth(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    return vm_ret(L, vnum(e && e->cols ? img_w(e) / e->cols : 0));
}
static int i_GetCelHeight(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    return vm_ret(L, vnum(e && e->rows ? img_h(e) / e->rows : 0));
}
/* GetCelRect(col [, row]) -> x, y, w, h of that cel (EffectBaseClass: Rect(img:GetCelRect(cel, 0))). Sexy's Image::GetCelRect(horz, vert), TODO(verify) the
 * one-argument form (taken as a cel number along the strip) */
static int i_GetCelRect(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    int cols = e && e->cols ? e->cols : 1, rows = e && e->rows ? e->rows : 1, cw = img_w(e) / cols, ch = img_h(e) / rows;
    int c = (int)num_arg(a, n, 1, 0), r = (int)num_arg(a, n, 2, 0);
    if (n < 3 && cols > 0) { r = c / cols; c = c % cols; }
    L->rbuf[0] = vnum(c * cw); L->rbuf[1] = vnum(r * ch); L->rbuf[2] = vnum(cw); L->rbuf[3] = vnum(ch);
    return 4;
}
static int i_GetNumCels(VM *Lx, Value *a, int n) { (void)Lx; EImg *e = self_img(a, n); return vm_ret(L, vnum(e ? e->cols * e->rows : 0)); }
static int i_GetNumCols(VM *Lx, Value *a, int n) { (void)Lx; EImg *e = self_img(a, n); return vm_ret(L, vnum(e ? e->cols : 0)); }
static int i_GetNumRows(VM *Lx, Value *a, int n) { (void)Lx; EImg *e = self_img(a, n); return vm_ret(L, vnum(e ? e->rows : 0)); }
/* Create(w, h) on a "!__" scratch image: a transparent canvas of that size */
static int i_Create(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    int w = (int)num_arg(a, n, 1, 0), h = (int)num_arg(a, n, 2, 0);
    if (!e || w <= 0 || h <= 0) return 0;
    if (e->is_canvas) canvas_free(&e->cv);
    else img_free(&e->img);
    if (canvas_init(&e->cv, w, h) != 0) { e->state = -1; return 0; }
    e->is_canvas = 1; e->state = 1;
    e->img.w = w; e->img.h = h; e->img.rgba = e->cv.px;
    /* T3: a created image records what is drawn into it (canvas.h, deferred) and is replayed through the GPU painter when drawn to the screen
     * (draw_img); its pixels are rasterized only when something reads them (canvas_materialize). The arena cache (BattleEngine's
     * !__ARENA_STATIC_BG_CACHED_IMAGE) cost ~100-450 ms per re-render in software on the Vita. */
    canvas_set_deferrable(&e->cv, 1);
    canvas_clear(&e->cv, (Rgba){0, 0, 0, 0});
    return 0;
}
static int i_Clear(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    if (e && e->is_canvas) canvas_clear(&e->cv, (Rgba){0, 0, 0, 0});
    return 0;
}
/* Palletize: SexyApp converts the image to 8-bit palette to save memory. A no-op for us. */
static int i_Palletize(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return vm_ret(L, vbool(1)); }
static Value new_graphics(int target);
static int i_GetGraphics(VM *Lx, Value *a, int n) {
    (void)Lx; int id = n > 0 ? hidden_id(a[0], "__img") : -1;
    EImg *e = img_get(id);
    if (!e || !e->is_canvas) { eng_log("GetGraphics on %s, which is not a created image", e ? e->key : "?"); return 0; }
    return vm_ret(L, new_graphics(id));
}

/* ------------------------------------------------------------------ fonts */
static EFont *font_get(int id) {
    if (id < 0 || id >= g_nfont) return NULL;
    EFont *f = &g_font[id];
    if (f->state == 0) {
        double t0 = vm_gc_clock ? vm_gc_clock() : 0;
        if (font_load(&f->font, g_man.res[f->res].path) == 0) f->state = 1;
        else { f->state = -1; eng_log("font %s: %s", g_man.res[f->res].id, f->font.err); }
        double ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0.0;
        g_load_n++; g_load_ms += ms;
        if (g_img_log_lazy) eng_log("font loaded during play: %s in %.1f ms", g_man.res[f->res].id, ms);
    }
    return f->state == 1 ? f : NULL;
}
static EFont *self_font(Value *a, int n) { return n > 0 ? font_get(hidden_id(a[0], "__font")) : NULL; }
static int f_StringWidth(VM *Lx, Value *a, int n) {
    (void)Lx; EFont *f = self_font(a, n);
    const char *s = str_arg(a, n, 1);
    char buf[64];
    if (!s && n > 1 && a[1].t == T_NUM) s = vm_tostr(L, a[1], buf, sizeof buf);
    return vm_ret(L, vnum(f && s ? font_string_width(&f->font, s) : 0));
}
static int f_GetAscent(VM *Lx, Value *a, int n) { (void)Lx; EFont *f = self_font(a, n); return vm_ret(L, vnum(f ? font_ascent(&f->font) : 0)); }
static int f_GetHeight(VM *Lx, Value *a, int n) { (void)Lx; EFont *f = self_font(a, n); return vm_ret(L, vnum(f ? font_height(&f->font) : 0)); }
static int f_GetLineSpacing(VM *Lx, Value *a, int n) { (void)Lx; EFont *f = self_font(a, n); return vm_ret(L, vnum(f ? font_line_spacing(&f->font) : 0)); }
static int f_GetLineSpacingOffset(VM *Lx, Value *a, int n) {
    (void)Lx; EFont *f = self_font(a, n); return vm_ret(L, vnum(f ? f->font.line_spacing_offset : 0));
}

/* ------------------------------------------------------------------ graphics */
/* One graphics state per object; PushState/PopState keep a small stack. Target: a created image's canvas. */
typedef struct { Rgba color; int colorize, mode, font, tx, ty, clip, cx, cy, cw, ch; int scaled; double scx, scy, pvx, pvy; } GState;   /* scaled: SetScale(sx, sy, pivot x, pivot y) */
typedef struct { int target; GState st[16]; int depth; } EGfx;
static EGfx *g_gfx; static int g_ngfx;
static Painter *g_pt;                       /* the screen painter (eng_set_painter); Graphics with target -1 draw through it */
void eng_set_painter(Painter *p) { g_pt = p; }
static Value new_graphics(int target) {
    EGfx *ng = (EGfx *)realloc(g_gfx, sizeof *ng * (size_t)(g_ngfx + 1));
    if (!ng) return NILV;
    g_gfx = ng;
    EGfx *gx = &g_gfx[g_ngfx];
    memset(gx, 0, sizeof *gx);
    gx->target = target;
    gx->st[0].color = (Rgba){255, 255, 255, 255};
    gx->st[0].font = -1;
    return new_object(reg("Graphics"), "__gfx", g_ngfx++);
}
static EGfx *self_gfx(Value *a, int n) {
    int id = n > 0 ? hidden_id(a[0], "__gfx") : -1;
    return id >= 0 && id < g_ngfx ? &g_gfx[id] : NULL;
}
static int gx_screen(const EGfx *gx) { return gx->target < 0; }
static Canvas *gfx_canvas(EGfx *gx) {
    if (gx_screen(gx)) return NULL;
    EImg *e = img_get(gx->target);
    if (!e || !e->is_canvas) return NULL;
    e->version++;
    GState *s = &gx->st[gx->depth];
    if (s->clip) canvas_set_clip(&e->cv, s->cx + s->tx, s->cy + s->ty, s->cw, s->ch);
    else canvas_clear_clip(&e->cv);
    return &e->cv;
}
static unsigned char clamp255(double v) { return v <= 0 ? 0 : v >= 255 ? 255 : (unsigned char)v; }   /* pulses and fades can overshoot; a plain cast would wrap */
/* SetColor(r, g, b[, a]) or SetColor(Color) where Color is the table {r, g, b, a} from Common.lua: AnimationClass:Draw, DrawGlowOverlay and LevelupEffect pass the table
 * (every fading particle does: its alpha lives in mColor.a). Reading numbers only turned those into opaque black, which an additive draw shows as nothing. */
static int g_SetColor(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (!gx) return 0;
    GState *s = &gx->st[gx->depth];
    if (n > 1 && a[1].t == T_TABLE) {
        Table *c = a[1].v.h;
        Value r = table_gets(c, "r"), g = table_gets(c, "g"), b = table_gets(c, "b"), al = table_gets(c, "a");
        s->color.r = clamp255(r.t == T_NUM ? r.v.n : 0); s->color.g = clamp255(g.t == T_NUM ? g.v.n : 0);
        s->color.b = clamp255(b.t == T_NUM ? b.v.n : 0); s->color.a = clamp255(al.t == T_NUM ? al.v.n : 255);
        return 0;
    }
    s->color.r = clamp255(num_arg(a, n, 1, 0)); s->color.g = clamp255(num_arg(a, n, 2, 0));
    s->color.b = clamp255(num_arg(a, n, 3, 0)); s->color.a = clamp255(num_arg(a, n, 4, 255));
    return 0;
}
static int g_FillRect(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (gx && gx_screen(gx) && g_pt) {
        GState *s = &gx->st[gx->depth];
        g_pt->fill(g_pt, (int)num_arg(a, n, 1, 0) + s->tx, (int)num_arg(a, n, 2, 0) + s->ty, (int)num_arg(a, n, 3, 0), (int)num_arg(a, n, 4, 0), s->color);
        return 0;
    }
    Canvas *c = gx ? gfx_canvas(gx) : NULL;
    if (!c) return 0;
    GState *s = &gx->st[gx->depth];
    canvas_fill_rect(c, (int)num_arg(a, n, 1, 0) + s->tx, (int)num_arg(a, n, 2, 0) + s->ty, (int)num_arg(a, n, 3, 0),
                     (int)num_arg(a, n, 4, 0), s->color, s->mode);
    return 0;
}
/* PolyFillAA(points, n): Sexy's anti-aliased filled polygon in the current colour. The only callers are WordBubble:Draw (an enemy's speech bubble): the bubble's
 * 3-point tail toward the speaker's head (mPAMCoords.HEAD), first mTailShadowPoints in black (the same points 3 px lower) and then mTailPoints in white.
 * points: a 0-based list of Common.Point tables {mX, mY}. Ours: scanlines at pixel centres between the leftmost and rightmost edge crossing (right for convex
 * shapes, which a triangle is), the two end pixels of each row drawn with their partial coverage as alpha (horizontal anti-aliasing only). TODO(verify) against
 * the original's edges (a native screenshot of a speech bubble). */
static void gfx_fill(EGfx *gx, int x, int y, int w, int h, Rgba c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    GState *s = &gx->st[gx->depth];
    if (gx_screen(gx)) { if (g_pt) g_pt->fill(g_pt, x + s->tx, y + s->ty, w, h, c); return; }
    Canvas *cv = gfx_canvas(gx);
    if (cv) canvas_fill_rect(cv, x + s->tx, y + s->ty, w, h, c, s->mode);
}
static int g_PolyFillAA(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (!gx || n < 2 || a[1].t != T_TABLE) return 0;
    int np = (int)num_arg(a, n, 2, table_len(a[1].v.h));
    double px[16], py[16];
    if (np > 16) np = 16;
    int k = 0;
    for (int i = 0; i < np; i++) {
        Value p = table_get(a[1].v.h, vnum(i));
        if (p.t != T_TABLE) continue;
        Value x = table_gets(p.v.h, "mX"), y = table_gets(p.v.h, "mY");
        if (x.t != T_NUM || y.t != T_NUM) continue;
        px[k] = x.v.n; py[k] = y.v.n; k++;
    }
    if (k < 3) return 0;
    double y0 = py[0], y1 = py[0];
    for (int i = 1; i < k; i++) { if (py[i] < y0) y0 = py[i]; if (py[i] > y1) y1 = py[i]; }
    Rgba c = gx->st[gx->depth].color;
    for (int row = (int)floor(y0); row < (int)ceil(y1); row++) {
        double yc = row + 0.5, xl = 1e9, xr = -1e9;
        for (int i = 0; i < k; i++) {
            int j = (i + 1) % k;
            double ya = py[i], yb = py[j];
            if ((yc < ya && yc < yb) || (yc > ya && yc > yb) || ya == yb) continue;
            double x = px[i] + (yc - ya) * (px[j] - px[i]) / (yb - ya);
            if (x < xl) xl = x;
            if (x > xr) xr = x;
        }
        if (xr < xl) continue;
        int il = (int)floor(xl), ir = (int)floor(xr);
        if (il == ir) { Rgba e = c; e.a = (unsigned char)(c.a * (xr - xl) + 0.5); gfx_fill(gx, il, row, 1, 1, e); continue; }
        Rgba e = c;
        e.a = (unsigned char)(c.a * (il + 1 - xl) + 0.5); gfx_fill(gx, il, row, 1, 1, e);     /* left end: the covered part of the pixel */
        gfx_fill(gx, il + 1, row, ir - il - 1, 1, c);
        e.a = (unsigned char)(c.a * (xr - ir) + 0.5); gfx_fill(gx, ir, row, 1, 1, e);         /* right end */
    }
    return 0;
}
/* g:GetColorizedAlpha() -> the alpha images are drawn with: the colour's alpha while colorizing (EffectAnimDraw fades the turns-left number with its icon;
 * it calls this only when GetColorizeImages() is true). TODO(verify) the value when not colorizing (255 here). */
static int g_GetColorizedAlpha(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    GState *s = gx ? &gx->st[gx->depth] : NULL;
    return vm_ret(L, vnum(s && s->colorize ? s->color.a : 255));
}
static int g_SetColorizeImages(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (gx) gx->st[gx->depth].colorize = n > 1 && a[1].t == T_BOOL ? a[1].v.b : 0;
    return 0;
}
static int g_GetColorizeImages(VM *Lx, Value *a, int n) { (void)Lx; EGfx *gx = self_gfx(a, n); return vm_ret(L, vbool(gx && gx->st[gx->depth].colorize)); }
static int g_SetDrawMode(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (gx) gx->st[gx->depth].mode = (int)num_arg(a, n, 1, 0) ? CANVAS_ADDITIVE : CANVAS_NORMAL;   /* TODO(verify) 1 = additive */
    return 0;
}
static int g_PushState(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (gx && gx->depth < 15) { gx->st[gx->depth + 1] = gx->st[gx->depth]; gx->depth++; }
    return 0;
}
static int g_PopState(VM *Lx, Value *a, int n) { (void)Lx; EGfx *gx = self_gfx(a, n); if (gx && gx->depth > 0) gx->depth--; return 0; }
static int g_Translate(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (gx) { gx->st[gx->depth].tx += (int)num_arg(a, n, 1, 0); gx->st[gx->depth].ty += (int)num_arg(a, n, 2, 0); }
    return 0;
}
static int g_SetClipRect(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    if (!gx) return 0;
    GState *s = &gx->st[gx->depth];
    s->clip = 1; s->cx = (int)num_arg(a, n, 1, 0); s->cy = (int)num_arg(a, n, 2, 0);
    s->cw = (int)num_arg(a, n, 3, 0); s->ch = (int)num_arg(a, n, 4, 0);
    return 0;
}
static int g_ClearClipRect(VM *Lx, Value *a, int n) { (void)Lx; EGfx *gx = self_gfx(a, n); if (gx) gx->st[gx->depth].clip = 0; return 0; }
static int g_SetFont(VM *Lx, Value *a, int n) { (void)Lx; EGfx *gx = self_gfx(a, n); if (gx) gx->st[gx->depth].font = n > 1 ? hidden_id(a[1], "__font") : -1; return 0; }
int eng_materialize_trace;     /* log every created image that stops recording (the PC driver's --mat-trace) */
static void mat_hook(const Canvas *c) {
    if (!eng_materialize_trace) return;
    for (int i = 0; i < g_nimg; i++) if (&g_img[i].cv == c) { eng_log("materialize: %s (%dx%d, %d ops)", g_img[i].key, c->w, c->h, c->nops); return; }
}
double eng_materialize_log_ms = 2;     /* created-image materializations slower than this are logged (T3) */
static void draw_img(EGfx *gx, EImg *e, int sx, int sy, int sw, int sh, int dx, int dy) {
    if (gx_screen(gx)) {
        if (!g_pt || !e || e->state != 1) return;
        GState *s = &gx->st[gx->depth];
        if (e->is_canvas && e->cv.deferred) {   /* a created image drawn plainly: replay its recorded draws (no upload); anything else needs its pixels */
            int plain = s->mode != CANVAS_ADDITIVE && !s->scaled && (!s->colorize || (s->color.r == 255 && s->color.g == 255 && s->color.b == 255 && s->color.a == 255));
            if (plain && canvas_replay(&e->cv, g_pt, sx, sy, sw, sh, dx + s->tx, dy + s->ty)) return;
            canvas_materialize(&e->cv);
        }
        char ckey[160];
        const char *key = e->key;
        if (e->is_canvas) { snprintf(ckey, sizeof ckey, "%s#%u", e->key, e->version); key = ckey; }   /* a created image changes: its version is part of the cache key */
        if (s->mode == CANVAS_ADDITIVE || s->scaled) {
            double ssx = s->scaled ? s->scx : 1, ssy = s->scaled ? s->scy : 1;
            float ox = (float)(dx + s->tx), oy = (float)(dy + s->ty);
            if (s->scaled) { ox = (float)(s->pvx + s->tx + (ox - s->tx - s->pvx) * ssx); oy = (float)(s->pvy + s->ty + (oy - s->ty - s->pvy) * ssy); }   /* about the pivot, which is in the caller's coordinates */
            GfxQuad q = {sx, sy, sw, sh, ox, oy, (float)(sw * ssx), (float)(sh * ssy), 0, 0, 0,
                         s->colorize ? s->color.r : 255, s->colorize ? s->color.g : 255, s->colorize ? s->color.b : 255, s->colorize ? s->color.a : 255,
                         s->mode == CANVAS_ADDITIVE ? GFX_BLEND_ADD : GFX_BLEND_ALPHA, 0};
            g_pt->draw_quad(g_pt, key, &e->img, &q);
        } else g_pt->blit(g_pt, key, &e->img, sx, sy, sw, sh, dx + s->tx, dy + s->ty, s->colorize ? &s->color : NULL);
        return;
    }
    Canvas *c = gfx_canvas(gx);
    if (!c || !e || e->state != 1) return;
    GState *s = &gx->st[gx->depth];
    if (e->is_canvas && e->cv.deferred && !s->clip && s->mode != CANVAS_ADDITIVE &&
        (!s->colorize || (s->color.r == 255 && s->color.g == 255 && s->color.b == 255 && s->color.a == 255))) {
        /* T3: a recording created image drawn plainly into another one: its recorded draws are replayed into the target (recorded there too when it is
         * recording) instead of rasterizing both. On the Vita, WordScroll's 800x50 word strip drawn into the scroll this way took 7.7 ms of the stage
         * change's update. Same result as the screen replay (exact unscaled and unrotated; tests/canvastest.c). Only without a clip on the target: the
         * replay sets its own clips. */
        CanvasPainter cp; canvas_painter_init(&cp, c);
        if (canvas_replay(&e->cv, &cp.base, sx, sy, sw, sh, dx + s->tx, dy + s->ty)) return;
    }
    if (e->is_canvas || (s->mode != CANVAS_NORMAL && c->deferred)) {   /* a created image as the source: its pixels now, and the target draws at once (the source may change) */
        double t0 = vm_gc_clock ? vm_gc_clock() : 0;
        int sd = e->is_canvas && e->cv.deferred, td = c->deferred;
        if (e->is_canvas) canvas_materialize(&e->cv);
        canvas_materialize(c);
        double ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0;
        if (ms > eng_materialize_log_ms) eng_log("materialize: %.2f ms drawing %s (%dx%d%s) into %s (%dx%d%s), mode %d", ms, e->key, e->img.w, e->img.h, sd ? ", deferred" : "",
                                                gx->target >= 0 && gx->target < g_nimg ? g_img[gx->target].key : "?", c->w, c->h, td ? ", deferred" : "", (int)s->mode);
    }
    double tb = vm_gc_clock ? vm_gc_clock() : 0;
    canvas_blit(c, &e->img, sx, sy, sw, sh, dx + s->tx, dy + s->ty, s->colorize ? &s->color : NULL, s->mode);
    double msb = vm_gc_clock ? (vm_gc_clock() - tb) * 1000 : 0;
    if (msb > eng_materialize_log_ms) eng_log("canvas draw: %.2f ms drawing %s %dx%d into %s (%dx%d, %s), mode %d", msb, e->key, sw, sh,
                                             gx->target >= 0 && gx->target < g_nimg ? g_img[gx->target].key : "?", c->w, c->h, c->deferred ? "recorded" : "rasterized", (int)s->mode);
}
/* the source part sx,sy,sw,sh drawn into dx,dy,dw,dh (stretched when the sizes differ) */
static void draw_img_scaled(EGfx *gx, EImg *e, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    if (dw == sw && dh == sh) { draw_img(gx, e, sx, sy, sw, sh, dx, dy); return; }
    GState *s = &gx->st[gx->depth];
    if (gx_screen(gx)) {
        if (!g_pt || !e || e->state != 1) return;
        if (e->is_canvas) canvas_materialize(&e->cv);        /* stretched: drawn from its pixels */
        char ckey[160];
        const char *key = e->key;
        if (e->is_canvas) { snprintf(ckey, sizeof ckey, "%s#%u", e->key, e->version); key = ckey; }
        GfxQuad q = {sx, sy, sw, sh, (float)(dx + s->tx), (float)(dy + s->ty), (float)dw, (float)dh, 0, 0, 0,
                     s->colorize ? s->color.r : 255, s->colorize ? s->color.g : 255, s->colorize ? s->color.b : 255, s->colorize ? s->color.a : 255,
                     s->mode == CANVAS_ADDITIVE ? GFX_BLEND_ADD : GFX_BLEND_ALPHA, 0};
        g_pt->draw_quad(g_pt, key, &e->img, &q);
        return;
    }
    Canvas *c = gfx_canvas(gx);
    if (!c || !e || e->state != 1) return;
    if (e->is_canvas && e->cv.deferred && !s->clip && s->mode != CANVAS_ADDITIVE &&
        (!s->colorize || (s->color.r == 255 && s->color.g == 255 && s->color.b == 255 && s->color.a == 255))) {
        /* T3: a recording created image drawn stretched into another one: its ops are replayed through the scale (WordScroll's 800x50 word strip into the
         * scroll: 7.7 ms of the stage change's update on the Vita when both were rasterized) */
        CanvasPainter cp; canvas_painter_init(&cp, c);
        if (canvas_replay_scaled(&e->cv, &cp.base, sx, sy, sw, sh, dx + s->tx, dy + s->ty, dw, dh)) return;
    }
    if (e->is_canvas) { canvas_materialize(&e->cv); canvas_materialize(c); }
    canvas_blit_scaled(c, &e->img, sx, sy, sw, sh, dx + s->tx, dy + s->ty, dw, dh, s->colorize ? &s->color : NULL, s->mode);
}
/* a Rect from common/Common.lua: a table {mX, mY, mWidth, mHeight} */
static int rect_of(Value v, int *x, int *y, int *w, int *h) {
    if (v.t != T_TABLE) return 0;
    Value vx = table_gets(v.v.h, "mX"), vy = table_gets(v.v.h, "mY"), vw = table_gets(v.v.h, "mWidth"), vh = table_gets(v.v.h, "mHeight");
    if (vx.t != T_NUM || vy.t != T_NUM || vw.t != T_NUM || vh.t != T_NUM) return 0;
    *x = (int)vx.v.n; *y = (int)vy.v.n; *w = (int)vw.v.n; *h = (int)vh.v.n;
    return 1;
}
/* DrawImage(img, x, y) | (img, x, y, srcRect) | (img, destRect, srcRect): the Rects are Lua tables (Rect() in Common.lua), as the call sites show
 * (HealthBar draws its cached heart row with two of them, the progress bar and the timer fill draw part of an image with one). */
static int g_DrawImage_(VM *Lx, Value *a, int n);
static int g_DrawImage(VM *Lx, Value *a, int n) {     /* timed: a slow one is logged with its image and target (T3) */
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    int r = g_DrawImage_(Lx, a, n);
    double ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0;
    if (ms > eng_materialize_log_ms) {
        EGfx *gx = self_gfx(a, n); EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
        GState *st = gx ? &gx->st[gx->depth] : NULL;
        eng_log("DrawImage: %.2f ms: %s (%dx%d%s%s) into %s, %d args, clip %d mode %d colorize %d", ms, e ? e->key : "?", e ? e->img.w : 0, e ? e->img.h : 0, e && e->is_canvas ? ", created image" : "",
                e && e->is_canvas ? (e->cv.deferred ? " recording" : " rasterized") : "",
                !gx ? "?" : gx_screen(gx) ? "the screen" : gx->target >= 0 && gx->target < g_nimg ? g_img[gx->target].key : "?", n, st ? st->clip : -1, st ? (int)st->mode : -1, st ? st->colorize : -1);
    }
    return r;
}
static int g_DrawImage_(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!gx || !e || e->state != 1) return 0;
    int dx, dy, dw, dh, sx, sy, sw, sh;
    if (n > 3 && rect_of(a[2], &dx, &dy, &dw, &dh) && rect_of(a[3], &sx, &sy, &sw, &sh)) {
        if (sx < 0) sx = 0;
        if (sy < 0) sy = 0;
        if (sx + sw > img_w(e)) sw = img_w(e) - sx;
        if (sy + sh > img_h(e)) sh = img_h(e) - sy;
        if (sw > 0 && sh > 0) draw_img_scaled(gx, e, sx, sy, sw, sh, dx, dy, dw, dh);
        return 0;
    }
    dx = (int)num_arg(a, n, 2, 0); dy = (int)num_arg(a, n, 3, 0);
    if (n > 4 && rect_of(a[4], &sx, &sy, &sw, &sh)) {
        if (sx < 0) sx = 0;
        if (sy < 0) sy = 0;
        if (sx + sw > img_w(e)) sw = img_w(e) - sx;
        if (sy + sh > img_h(e)) sh = img_h(e) - sy;
        if (sw > 0 && sh > 0) draw_img(gx, e, sx, sy, sw, sh, dx, dy);
        return 0;
    }
    draw_img(gx, e, 0, 0, img_w(e), img_h(e), dx, dy);
    return 0;
}
/* one image part as a quad (rotated or mirrored), into the screen or a created image */
static void draw_img_quad(EGfx *gx, EImg *e, GfxQuad *q) {
    GState *s = &gx->st[gx->depth];
    q->dx += (float)s->tx; q->dy += (float)s->ty;
    q->r = s->colorize ? s->color.r : 255; q->g = s->colorize ? s->color.g : 255; q->b = s->colorize ? s->color.b : 255; q->a = s->colorize ? s->color.a : 255;
    q->blend = s->mode == CANVAS_ADDITIVE ? GFX_BLEND_ADD : GFX_BLEND_ALPHA;
    if (e->is_canvas) canvas_materialize(&e->cv);
    if (gx_screen(gx)) {
        if (!g_pt) return;
        char ckey[160]; const char *key = e->key;
        if (e->is_canvas) { snprintf(ckey, sizeof ckey, "%s#%u", e->key, e->version); key = ckey; }
        g_pt->draw_quad(g_pt, key, &e->img, q);
        return;
    }
    Canvas *c = gfx_canvas(gx);
    if (!c) return;
    canvas_materialize(c);
    canvas_blit_quad(c, &e->img, q);
}
/* DrawImageRotated(img, x, y, angle [, hasCenter, cx, cy [, cel]]) and DrawImageRotatedF (the same with float positions). Call sites: Book:Draw (the map's
 * chapter highlight: img, x, y, angle, true), AnimationClass:Draw (img, x, y, angle, true, rx, ry, cel), MiniGame (..., cx, cy, 0). The centre is relative to
 * the image's top-left; without one (or nil) it is the image's (cel's) middle. Radians, counter-clockwise on screen: the boss intro (BattleEngine) puts its
 * title images on a ring at (cos a, sin a) * 175 and turns each by -a - pi/2, which is 0 at the ring's top (upright) and -pi/2 on the right, where the
 * text's top must point outward, i.e. turned clockwise: so a negative angle turns clockwise (T14, the owner saw the side titles flipped when it was the
 * other way). TODO(verify) that the last argument is a cel. */
static int g_DrawImageRotated(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!gx || !e || e->state != 1) return 0;
    int cols = e->cols ? e->cols : 1, rows = e->rows ? e->rows : 1, cw = img_w(e) / cols, ch = img_h(e) / rows;
    int cel = n > 8 && a[8].t == T_NUM ? (int)a[8].v.n : 0;
    GfxQuad q; memset(&q, 0, sizeof q);
    q.sx = (cel % cols) * cw; q.sy = (cel / cols % rows) * ch; q.sw = cw; q.sh = ch;
    q.dx = (float)num_arg(a, n, 2, 0); q.dy = (float)num_arg(a, n, 3, 0); q.dw = (float)cw; q.dh = (float)ch;
    q.angle = -(float)num_arg(a, n, 4, 0);      /* SexyApp turns positive angles counter-clockwise on screen, our quads clockwise (T14) */
    int has_c = n > 7 && a[5].t == T_BOOL && a[5].v.b && a[6].t == T_NUM && a[7].t == T_NUM;
    q.cx = has_c ? (float)a[6].v.n : cw / 2.0f; q.cy = has_c ? (float)a[7].v.n : ch / 2.0f;
    draw_img_quad(gx, e, &q);
    return 0;
}
/* DrawImageMirror(img, x, y [, srcRect]): the image (or the part) flipped left to right. Call site: AnimationClass:DrawMirrored (one cel as a Rect). */
static int g_DrawImageMirror(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!gx || !e || e->state != 1) return 0;
    int sx = 0, sy = 0, sw = img_w(e), sh = img_h(e);
    if (n > 4) rect_of(a[4], &sx, &sy, &sw, &sh);
    GfxQuad q; memset(&q, 0, sizeof q);
    q.sx = sx; q.sy = sy; q.sw = sw; q.sh = sh;
    q.dx = (float)num_arg(a, n, 2, 0); q.dy = (float)num_arg(a, n, 3, 0); q.dw = (float)sw; q.dh = (float)sh;
    q.flip = GFX_FLIP_H;
    draw_img_quad(gx, e, &q);
    return 0;
}
/* DrawImageCel(img, x, y, cel) - TODO(verify): cel numbering row-major over cols x rows (SexyApp) */
static int g_DrawImageCel(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!gx || !e || e->state != 1) return 0;
    int cel = (int)num_arg(a, n, 4, 0), cw = img_w(e) / (e->cols ? e->cols : 1), ch = img_h(e) / (e->rows ? e->rows : 1);
    int cx = e->cols ? cel % e->cols : 0, cy = e->cols ? cel / e->cols : 0;
    draw_img(gx, e, cx * cw, cy * ch, cw, ch, (int)num_arg(a, n, 2, 0), (int)num_arg(a, n, 3, 0));
    return 0;
}
typedef struct { Canvas *c; const Rgba *tint; int mode; } TextCtx;
static void text_blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    TextCtx *t = (TextCtx *)ctx;
    canvas_blit(t->c, img, sx, sy, sw, sh, dx, dy, t->tint, t->mode);
}
typedef struct { Painter *p; Rgba col; const char *font; const Font *f; } PTextCtx;
static void ptext_blit(void *ctx, const Image *img, int sx, int sy, int sw, int sh, int dx, int dy) {
    PTextCtx *t = (PTextCtx *)ctx;
    char key[64] = "font";
    for (int i = 0; i < t->f->nlayers; i++)
        if (&t->f->layer[i].img == img) { snprintf(key, sizeof key, "font:%s:%d", t->font, i); break; }
    t->p->blit(t->p, key, img, sx, sy, sw, sh, dx, dy, &t->col);
}
/* DrawString(s, x, y): y is the baseline (SexyApp) */
static int g_DrawString(VM *Lx, Value *a, int n) {
    (void)Lx; EGfx *gx = self_gfx(a, n);
    const char *s = str_arg(a, n, 1);
    char nb[40];
    if (!s && n > 1 && a[1].t == T_NUM) s = vm_tostr(L, a[1], nb, sizeof nb);   /* a number (T13: EffectAnimDraw writes int(turns_left), the turns left on a status icon) */
    char tb[64];
    if (s && num_arg(a, n, 2, 0) == 378 && num_arg(a, n, 3, 0) == 42 && strchr(s, ':')) {
        /* T44, ours: the Arena's clock. BattleEngine:Draw builds "h:mm:ss" from mTimedModeCounter (1/100 s) with plain divisions, which in this dialect
         * give fractions (10 / 100 is a 10% chance in MagicPen; common.lua's own time formatter wraps each division in int()), so it read
         * "0.0039750:0.2385:14.31". Drawn here as the script meant it, h:mm:ss. TODO(verify) against the original's Arena. */
        Value tm = table_gets(L->globals, "gTimedMode"), be = table_gets(L->globals, "gBattleEngine");
        Value c = be.t == T_TABLE ? table_gets(be.v.h, "mTimedModeCounter") : (Value){0};
        if (tm.t == T_BOOL && tm.v.b && c.t == T_NUM) {
            long secs = (long)(c.v.n / 100), h = secs / 3600, m = (secs / 60) % 60, sc = secs % 60;
            if (h > 9) { h = 9; m = 59; sc = 59; }
            snprintf(tb, sizeof tb, "%ld:%02ld:%02ld", h, m, sc); s = tb;
        }
    }
    if (gx && gx_screen(gx) && s && g_pt) {
        GState *st = &gx->st[gx->depth];
        EFont *f = font_get(st->font);
        if (!f) return 0;
        PTextCtx t = {g_pt, st->color, g_man.res[f->res].id, &f->font};
        font_draw(&f->font, s, (int)num_arg(a, n, 2, 0) + st->tx, (int)num_arg(a, n, 3, 0) + st->ty, ptext_blit, &t);
        return 0;
    }
    Canvas *c = gx ? gfx_canvas(gx) : NULL;
    if (!c || !s) return 0;
    GState *st = &gx->st[gx->depth];
    EFont *f = font_get(st->font);
    if (!f) return 0;
    TextCtx t = {c, &st->color, st->mode};
    font_draw(&f->font, s, (int)num_arg(a, n, 2, 0) + st->tx, (int)num_arg(a, n, 3, 0) + st->ty, text_blit, &t);
    return 0;
}

/* ------------------------------------------------------------------ app object (the C++ app behind gCApp) */
/* GetImage(name [, "sepia"|"grayscale"]): "!__NAME" is a named scratch image (Create/GetGraphics); anything else is
 * an image path. Returns the image object. TODO(verify): a second result exists at one call site (R10, R11 =);
 * the sepia/grayscale variants are not applied yet (logged). */
/* gCApp:MakeGrayscale(img): the image's pixels to gray in place (luma 0.299/0.587/0.114, alpha kept). TODO(verify) the original's weights. */
static int a_MakeGrayscale(VM *Lx, Value *a, int n) {
    (void)Lx;
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!e || e->state != 1 || e->is_canvas) return 0;
    unsigned char *p = e->img.rgba;
    for (long i = 0, np = (long)e->img.w * e->img.h; i < np; i++, p += 4) {
        unsigned y = (299u * p[0] + 587u * p[1] + 114u * p[2] + 500u) / 1000u;
        p[0] = p[1] = p[2] = (unsigned char)y;
    }
    e->version++;
    return 0;
}
/* gCApp:MakeSepia(img): the image's pixels to sepia in place (Book:LoadChapterSelScreenResources, the chapters' mini-maps on the map screen). The common
 * sepia matrix (0.393 0.769 0.189 / 0.349 0.686 0.168 / 0.272 0.534 0.131), alpha kept. TODO(verify) the original's tone. */
static int a_MakeSepia(VM *Lx, Value *a, int n) {
    (void)Lx;
    EImg *e = n > 1 ? img_get(hidden_id(a[1], "__img")) : NULL;
    if (!e || e->state != 1 || e->is_canvas) return 0;
    unsigned char *p = e->img.rgba;
    for (long i = 0, np = (long)e->img.w * e->img.h; i < np; i++, p += 4) {
        unsigned r = p[0], g = p[1], b = p[2];
        unsigned nr = (393u * r + 769u * g + 189u * b) / 1000u, ng = (349u * r + 686u * g + 168u * b) / 1000u, nb = (272u * r + 534u * g + 131u * b) / 1000u;
        p[0] = (unsigned char)(nr > 255 ? 255 : nr); p[1] = (unsigned char)(ng > 255 ? 255 : ng); p[2] = (unsigned char)(nb > 255 ? 255 : nb);
    }
    e->version++;
    return 0;
}
/* img:SetNumCols(n): the image's cel grid (GetCelWidth = width / n) */
static int i_SetNumCols(VM *Lx, Value *a, int n) {
    (void)Lx; EImg *e = self_img(a, n);
    int c = (int)num_arg(a, n, 1, 1);
    if (e && c > 0) e->cols = c;
    return 0;
}
static int a_GetImage(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *name = str_arg(a, n, 1);
    if (!name) return 0;
    const char *tag = str_arg(a, n, 2);
    if (tag) {   /* GetImage(path, tag) -> img, is_new: a separate copy of the image kept under that tag. BattleEngine (its only caller, tag "grayscale") calls
                  * gCApp:MakeGrayscale(img) and img:SetNumCols(21) when is_new, so the tag names the copy and the script converts it itself (BattleEngine.lua, the status icons) */
        char key[128]; snprintf(key, sizeof key, "%s#%s", name, tag);
        Table *cache = reg("eng_getimage");
        Value v = table_gets(cache, key);
        if (v.t == T_TABLE) { L->rbuf[0] = v; L->rbuf[1] = vbool(0); return 2; }
        int bid = img_slot(name, -1);
        EImg *b = bid >= 0 ? img_get(bid) : NULL;
        if (!b || b->state != 1) return 0;
        int id = img_slot(key, -1);
        if (id < 0) return 0;
        b = &g_img[bid];                           /* img_slot may have moved the array */
        EImg *e = &g_img[id];
        size_t sz = (size_t)b->img.w * (size_t)b->img.h * 4;
        e->img.w = b->img.w; e->img.h = b->img.h; e->img.rgba = (unsigned char *)malloc(sz);
        if (!e->img.rgba) return 0;
        memcpy(e->img.rgba, b->img.rgba, sz);
        e->state = 1; e->cols = b->cols; e->rows = b->rows;
        v = new_object(reg("Image"), "__img", id);
        table_sets(L, cache, key, v);
        L->rbuf[0] = v; L->rbuf[1] = vbool(1);
        return 2;
    }
    Table *cache = reg("eng_getimage");
    Value v = table_gets(cache, name);
    if (v.t == T_TABLE) return vm_ret(L, v);
    int id = img_slot(name, -1);
    if (id < 0) return 0;
    if (strncmp(name, "!__", 3) != 0 && img_get(id)->state != 1) return 0;   /* missing file: nil (logged) */
    v = new_object(reg("Image"), "__img", id);
    table_sets(L, cache, name, v);
    return vm_ret(L, v);
}

/* ------------------------------------------------------------------ profile */
/* Values live in a Lua table (profile_store). Saving to disk comes later (users/data/<name>.dat in the original).
 * Get(key [, flag [, copy]]): arg 2 is NOT a default (a missing key reads as nil: see p_Get; 90 sites pass false, 3 pass true), TODO(verify) its meaning; arg 3 = true
 * only for table values ("Treasures"), read as "return a copy". */
static Table *store(void) { return reg("profile_store"); }
#define PROF_MAGIC "BWVITA-PROFILE 1\n"         /* the profile file's header line (eng_profile_write; the Hall of Fame reads the other users' files) */
static int pv_undump(const char **pp, const char *end, Value *out, int depth);
static int g_prof_ok;          /* T8: the profile file was read, or there was none (see eng_profile_read) */
static Value copy_table(Value v) {
    if (v.t != T_TABLE) return v;
    Table *t = vm_newtable();
    Value k = NILV, ok, ov;
    while (table_next(v.v.h, k, &ok, &ov)) { table_set(L, t, ok, copy_table(ov)); k = ok; }
    return vtab(t);
}
static int p_Get(VM *Lx, Value *a, int n) {
    (void)Lx;
    if (n < 1) return 0;
    Value v = table_get(store(), a[0]);
    if (v.t == T_NIL) {
        if (a[0].t == T_STR) {                    /* visibility: which keys the scripts read that no one has set (a new profile's defaults came from the C++) */
            Table *seen = reg("eng_profile_miss");
            if (table_get(seen, a[0]).t == T_NIL) { table_set(L, seen, a[0], vbool(1)); eng_log("profile: key %s is not set (read as nil)", a[0].v.s->s); }
        }
        return vm_ret(L, NILV);   /* a missing key is nil whatever arg 2 says: Book:LoadChapterSelScreenResources does `t = Get("EnabledMiniGames", false); if t ~= nil then #t` */
    }
    return vm_ret(L, n > 2 && a[2].t == T_BOOL && a[2].v.b ? copy_table(v) : v);
}
static int p_Set(VM *Lx, Value *a, int n) { (void)Lx; if (n >= 2) table_set(L, store(), a[0], a[1]); return 0; }
static int p_KeyExists(VM *Lx, Value *a, int n) { (void)Lx; return vm_ret(L, vbool(n >= 1 && table_get(store(), a[0]).t != T_NIL)); }
static int p_Delete(VM *Lx, Value *a, int n) { (void)Lx; if (n >= 1) table_set(L, store(), a[0], NILV); return 0; }
/* ------------------------------------------------------------------ PopAnim natives (docs/pam_natives.md has the evidence for each)
 * One NAnim per script id. The script gives a callback as a dotted-name STRING ("Arena.PAMListener"); events (commands, STOPPED) call it as
 * fn(id, command, parameter), synchronously inside whichever native caused them (UpdatePopAnim, PlayPopAnim). */
static Value lookup(const char *path);
#include "pam.h"
typedef struct { int id; PamAnim *a; char file[200], cb[100]; int cb_warned; } NAnim;
static NAnim **g_pa; static int g_npa;
static unsigned long g_pam_made, g_pam_dropped;     /* leak report: instances created (load, clone) and removed (delete, replaced id) */
static void pa_log(const char *m) { eng_log("pam: %s", m); }
static NAnim *pa_find(int id) {
    for (int i = 0; i < g_npa; i++) if (g_pa[i]->id == id) return g_pa[i];
    return NULL;
}
static void pa_drop(NAnim *na) {       /* remove from the table and free the wrapper; the PamAnim goes now or when its running operation returns */
    for (int i = 0; i < g_npa; i++) if (g_pa[i] == na) { g_pa[i] = g_pa[--g_npa]; break; }
    pam_anim_free(na->a);
    free(na);
    g_pam_dropped++;
}
/* call a Lua function by dotted name with (id, [command, parameter]); safe to call from inside a native */
static void pa_call(const char *path, int id, const char *cmd, const char *param, int *warned) {
    Value fn = lookup(path);
    if (fn.t != T_LFUNC && fn.t != T_CFUNC) {
        if (!warned || !*warned) { eng_log("pam: callback %s is not a function (%s), events for it are dropped", path, vm_typename(fn.t)); if (warned) *warned = 1; }
        return;
    }
    Value *f = L->top;
    if (f + 8 > L->hw) L->hw = f + 8;
    int nargs = 1;
    f[0] = fn; f[1] = vnum(id);
    if (cmd) { f[2] = vstr(vm_cstr(cmd)); f[3] = vstr(vm_cstr(param ? param : "")); nargs = 3; }
    L->top = f + 1 + nargs;
    if (vm_pcall(L, f, nargs) < 0) eng_log("pam: callback %s(%d%s%s) failed: %s", path, id, cmd ? ", " : "", cmd ? cmd : "", L->errmsg);
    L->top = f;
}
static void pa_event(void *user, PamAnim *a, const char *cmd, const char *param) {
    (void)a;
    NAnim *na = (NAnim *)user;
    if (na->cb[0]) pa_call(na->cb, na->id, cmd, param, &na->cb_warned);
}
static const char *pa_cb_arg(VM *Lx, Value *a, int n, int i) {
    if (i >= n || a[i].t == T_NIL) return "";
    if (a[i].t != T_STR) vm_error(Lx, "PAM file callback must be a string, not a function pointer");
    return a[i].v.s->s;
}
static NAnim *pa_new(VM *Lx, int id, const char *cb) {
    if (pa_find(id)) { eng_log("WARNING: PAM Id already in use, intended? (id %d: the old animation is replaced)", id); pa_drop(pa_find(id)); }
    NAnim **ng = (NAnim **)realloc(g_pa, sizeof *ng * (size_t)(g_npa + 1));
    NAnim *na = (NAnim *)calloc(1, sizeof *na);
    if (!ng || !na) { free(na); vm_error(Lx, "out of memory (PAM)"); }
    g_pa = ng;
    na->id = id;
    snprintf(na->cb, sizeof na->cb, "%s", cb);
    g_pa[g_npa++] = na;
    g_pam_made++;
    return na;
}
/* sexy.LoadPAMFile(file, callback string, id): .pam, or a .txt mod file (SetPamFile + Remap). Errors are Lua errors with the exe's wording. */
static int s_LoadPAMFile(VM *Lx, Value *a, int n) {
    const char *file = str_arg(a, n, 0);
    if (!file || !file[0]) vm_error(Lx, "No Pam file specified");
    const char *cb = pa_cb_arg(Lx, a, n, 1);
    if (n < 3 || a[2].t != T_NUM) vm_error(Lx, "LoadPAMFile: the PAM id must be a number");
    int id = (int)a[2].v.n;
    char err[200];
    double t0 = vm_gc_clock ? vm_gc_clock() : 0;
    PamAnim *an = pam_anim_load(file, pa_event, NULL, err, sizeof err);
    {   /* Book 3's enemies name their files without the extension ("images/pam/1MaliciousMagistrate"; the files are .pam): the exe's loader must have added
         * it. Tried after the name as given: .pam, then .txt (the mod files). TODO(verify) the exe's order. */
        const char *base = strrchr(file, '/'), *b2 = strrchr(file, '\\');
        if (b2 > base) base = b2;
        if (!an && !strchr(base ? base : file, '.')) {
            static const char *const ext[] = {".pam", ".txt"};
            for (int i = 0; i < 2 && !an; i++) {
                char alt[300]; snprintf(alt, sizeof alt, "%s%s", file, ext[i]);
                char e2[200];
                an = pam_anim_load(alt, pa_event, NULL, e2, sizeof e2);
            }
        }
    }
    double ms = vm_gc_clock ? (vm_gc_clock() - t0) * 1000 : 0.0;
    g_load_n++; g_load_ms += ms;
    if (g_img_log_lazy) eng_log("pam loaded during play: %s in %.1f ms", file, ms);
    if (!an) vm_error(Lx, "Error loading PAM file: \"%s\". Reason given: %s", file, err);
    NAnim *na = pa_new(Lx, id, cb);
    na->a = an; an->user = na; an->id = id;
    snprintf(na->file, sizeof na->file, "%s", file);
    if (an->pam->missing_images) eng_log("pam: %s: %d part image(s) missing", file, an->pam->missing_images);
    return 0;
}
/* ClonePAM(sourceId, newId, callback string): the same file as another anim, fresh state */
static int s_ClonePAM(VM *Lx, Value *a, int n) {
    NAnim *src = pa_find((int)num_arg(a, n, 0, -1));
    if (!src) { eng_log("pam: ClonePAM of unknown id %d", (int)num_arg(a, n, 0, -1)); return 0; }
    const char *cb = pa_cb_arg(Lx, a, n, 2);
    char file[200]; snprintf(file, sizeof file, "%s", src->file);
    NAnim *na = pa_new(Lx, (int)num_arg(a, n, 1, -1), cb);
    na->a = pam_anim_clone(src->a, pa_event, na);
    na->a->id = na->id;
    snprintf(na->file, sizeof na->file, "%s", file);
    return 0;
}
static NAnim *pa_arg(Value *a, int n, int i, const char *what) {
    NAnim *na = pa_find((int)num_arg(a, n, i, -1));
    if (!na) eng_log("pam: %s on unknown id %d", what, (int)num_arg(a, n, i, -1));
    return na;
}
static int s_PlayPopAnim(VM *Lx, Value *a, int n) {       /* (label, id) -> true if the label exists and was entered */
    (void)Lx;
    NAnim *na = pa_arg(a, n, 1, "PlayPopAnim");
    const char *label = str_arg(a, n, 0);
    return vm_ret(L, vbool(na && label && pam_anim_play(na->a, label)));
}
static int s_UpdatePopAnim(VM *Lx, Value *a, int n) { (void)Lx; NAnim *na = pa_arg(a, n, 0, "UpdatePopAnim"); if (na) pam_anim_tick(na->a); return 0; }
static int s_ResetPopAnim(VM *Lx, Value *a, int n) { (void)Lx; NAnim *na = pa_arg(a, n, 0, "ResetPopAnim"); if (na) pam_anim_reset(na->a); return 0; }
static int s_GetPopAnimLabelFrame(VM *Lx, Value *a, int n) {   /* (label, id) -> frame number or -1 */
    (void)Lx;
    NAnim *na = pa_arg(a, n, 1, "GetPopAnimLabelFrame");
    const char *label = str_arg(a, n, 0);
    return vm_ret(L, vnum(na && label ? pam_find_label(na->a->pam, label) : -1));
}
static int s_GetPopAnimFile(VM *Lx, Value *a, int n) {
    (void)Lx;
    NAnim *na = pa_arg(a, n, 0, "GetPopAnimFile");
    return na ? vm_ret(L, vstr(vm_cstr(na->file))) : 0;
}
static int s_ChangePopAnimCallback(VM *Lx, Value *a, int n) {
    NAnim *na = pa_arg(a, n, 0, "ChangePopAnimCallback");
    const char *cb = pa_cb_arg(Lx, a, n, 1);
    if (na) { snprintf(na->cb, sizeof na->cb, "%s", cb); na->cb_warned = 0; }
    return 0;
}
static int s_SetPopAnimColor(VM *Lx, Value *a, int n) {   /* (id, {r,g,b,a}) */
    (void)Lx;
    NAnim *na = pa_arg(a, n, 0, "SetPopAnimColor");
    if (!na || n < 2 || a[1].t != T_TABLE) return 0;
    Table *t = a[1].v.h;
    Value r = table_gets(t, "r"), g = table_gets(t, "g"), b = table_gets(t, "b"), al = table_gets(t, "a");
    pam_anim_set_color(na->a, r.t == T_NUM ? (int)r.v.n : 255, g.t == T_NUM ? (int)g.v.n : 255, b.t == T_NUM ? (int)b.v.n : 255, al.t == T_NUM ? (int)al.v.n : 255);
    return 0;
}
/* DeletePopAnim(id): frees it, then the engine tells the scripts through PAMAnimator.AnimDeleted(id) (a name in the exe; it clears mAnimMap[id]) */
static int s_DeletePopAnim(VM *Lx, Value *a, int n) {
    (void)Lx;
    NAnim *na = pa_find((int)num_arg(a, n, 0, -1));
    if (!na) return 0;
    int id = na->id;
    pa_drop(na);
    pa_call("PAMAnimator.AnimDeleted", id, NULL, NULL, NULL);
    return 0;
}
/* DrawPopAnim(g, id, x, y): into the Graphics object's canvas (a created image). Drawing to the screen comes with the battle draw loop. */
static int s_DrawPopAnim(VM *Lx, Value *a, int n) {
    (void)Lx;
    NAnim *na = pa_arg(a, n, 1, "DrawPopAnim");
    EGfx *gx = self_gfx(a, n);
    if (!na || !gx) return 0;
    if (gx_screen(gx) && g_pt) {
        GState *st = &gx->st[gx->depth];
        pam_anim_draw(na->a, g_pt, (float)(num_arg(a, n, 2, 0) + st->tx), (float)(num_arg(a, n, 3, 0) + st->ty), NULL);
        return 0;
    }
    Canvas *c = gfx_canvas(gx);
    if (!c) { eng_log("pam: DrawPopAnim: no painter set and the Graphics object is not a created image's canvas"); return 0; }
    GState *st = &gx->st[gx->depth];
    CanvasPainter cp;
    canvas_painter_init(&cp, c);
    pam_anim_draw(na->a, &cp.base, (float)(num_arg(a, n, 2, 0) + st->tx), (float)(num_arg(a, n, 3, 0) + st->ty), NULL);
    return 0;
}
static void pa_free_all(void) { while (g_npa) { NAnim *na = g_pa[g_npa - 1]; g_npa--; pam_anim_free(na->a); free(na); } free(g_pa); g_pa = NULL; }
int eng_profile_write(void);
static int p_Save(VM *Lx, Value *a, int n) {    /* T8: written to eng_profile_file (the host's choice; none: memory only) */
    (void)Lx; (void)a; (void)n;
    if (!eng_profile_file) { note_missing("profile", "Save (kept in memory only)", "stub (silent)"); return 0; }
    eng_profile_write();
    return 0;
}
/* profile.GetTableSize(key, ...) -> size, ok. Two results: BookManager:SetupChapter (the only caller) tests the second and compares 3 < the first
 * (bytecode: CALL with 2 results, TEST R3, LT 3 R2) to send the map to the hall of treasure. ok = the key holds a table. TODO(verify) ok's exact meaning. */
static int p_GetTableSize(VM *Lx, Value *a, int n) {
    (void)Lx;
    Value v = n >= 1 ? table_get(store(), a[0]) : NILV;
    L->rbuf[0] = vnum(v.t == T_TABLE ? table_len(v.v.h) : 0); L->rbuf[1] = vbool(v.t == T_TABLE);
    return 2;
}
static int p_GetName(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    Value v = table_gets(L->registry, "profile_name");
    return v.t == T_STR ? vm_ret(L, v) : 0;
}

/* ------------------------------------------------------------------ sexy */
/* NextRand(): an integer the scripts reduce with %. TODO(verify): SexyApp uses a Mersenne twister (MTRand); any
 * uniform 31-bit generator gives the same distribution. Deterministic seed for reproducible tests. */
static int s_NextRand(VM *Lx, Value *a, int n) {
    (void)Lx; (void)a; (void)n;
    g_rand = g_rand * 1103515245u + 12345u;
    unsigned long r = (g_rand >> 1) & 0x7FFFFFFFUL;
    return vm_ret(L, vnum((double)r));
}
/* glob with '*' and '?', case-insensitive */
static int glob_ci(const char *p, const char *s) {
    for (; *p; p++, s++) {
        if (*p == '*') { for (const char *q = s;; q++) { if (glob_ci(p + 1, q)) return 1; if (!*q) return 0; } }
        if (!*s || (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s))) return 0;
    }
    return !*s;
}
/* GetFilesInDirectory("scripts/packs/" "*.luc"): bare file names (main.lua upper-cases and compares them with
 * "DEFAULT.LUC"), as multiple results (spread into a table constructor). Lists the pak; TODO(verify) the original's
 * order (main.lua sorts the list itself). */
static int s_GetFilesInDirectory(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *pat = str_arg(a, n, 0);
    if (!pat) return 0;
    char norm[512];
    if (!fs_normpath(norm, sizeof norm, pat)) return 0;
    const char *slash = strrchr(norm, '/');
    size_t dl = slash ? (size_t)(slash - norm) : 0;
    const char *fpat = slash ? slash + 1 : norm;
    int cnt = 0;
    for (int i = 0; i < fs_pak_files() && cnt < RBUF; i++) {
        const char *name = fs_pak_name(i);
        const char *ns = strrchr(name, '/');
        size_t nl = ns ? (size_t)(ns - name) : 0;
        if (nl != dl || (dl && strncasecmp(name, norm, dl) != 0)) continue;
        if (glob_ci(fpat, ns ? ns + 1 : name)) L->rbuf[cnt++] = vstr(vm_cstr(ns ? ns + 1 : name));
    }
    return cnt;
}
static int s_PrintWarning(VM *Lx, Value *a, int n) { (void)Lx; char b[512]; eng_log("script warning: %s", n ? vm_tostr(L, a[0], b, sizeof b) : ""); return 0; }
static int s_DebugMsgBox(VM *Lx, Value *a, int n) { (void)Lx; char b[512]; eng_log("script DebugMsgBox: %s", n ? vm_tostr(L, a[0], b, sizeof b) : ""); return 0; }
static int s_noop(VM *Lx, Value *a, int n) { (void)Lx; (void)a; (void)n; return 0; }
/* NumToCommaStr(1234567) -> "1,234,567" */
static int s_NumToCommaStr(VM *Lx, Value *a, int n) {
    (void)Lx;
    char d[64], out[96];
    long v = (long)num_arg(a, n, 0, 0);
    snprintf(d, sizeof d, "%ld", v < 0 ? -v : v);
    size_t len = strlen(d), o = 0;
    if (v < 0) out[o++] = '-';
    for (size_t i = 0; i < len; i++) { if (i && (len - i) % 3 == 0) out[o++] = ','; out[o++] = d[i]; }
    out[o] = 0;
    return vm_ret(L, vstr(vm_cstr(out)));
}
/* StrLess(a, b): TODO(verify) case-insensitive a < b (used as a sort comparator) */
static int s_StrLess(VM *Lx, Value *a, int n) {
    (void)Lx;
    const char *x = str_arg(a, n, 0), *y = str_arg(a, n, 1);
    return vm_ret(L, vbool(x && y && strcasecmp(x, y) < 0));
}

static int c_SetState(VM *Lx, Value *a, int n);
static int c_GetState(VM *Lx, Value *a, int n);
static int c_GetWidget(VM *Lx, Value *a, int n);
static int c_noop(VM *Lx, Value *a, int n);
static void battle_register(void); static void minigame_register(void); static void hut_register(void); static void cutscene_register(void);
static int g_SetScale(VM *Lx, Value *a, int n);
static int g_DrawImageTiled(VM *Lx, Value *a, int n);
static int g_DrawImageBox(VM *Lx, Value *a, int n);
static int g_WriteWordWrapped(VM *Lx, Value *a, int n);
static int a_StartLoadChapterResources(VM *Lx, Value *a, int n);
/* ------------------------------------------------------------------ registration */
/* ------------------------------------------------------------------ sound (T30; the mixer: src/audio/audio.c, docs/audio.md)
 * The exe used SexyApp's sound manager for the effects and FMOD's FMUSIC for the music (one tracker module, sounds/music.mo3; FMUSIC_SetOrder plays a song
 * from an order position). The book scripts set the MUSIC_* globals to those order positions themselves (Book1: battle 0, map 27, boss 32; Book: win level
 * 39, win boss 40, death 158; Book2: 42/67/72; Book3: 102/128/133; TimedMode reuses 0/27/32; MUSIC_FADE_SPEED 0.005 per update). Our music is the module
 * rendered per subsong to OGG (tools/music_render.sh -> the overlay's music/subsong_NN.ogg). The 16 subsongs follow the module's order, so the positions map
 * in order (the lengths agree: battles 3-4 min, maps and bosses ~40-60 s, the jingles 2.5-12.5 s, death last). Subsongs 8 and 12-14 have no script position:
 * one is the main menu's song, which the C++ played; 8 is the guess. TODO(verify) by ear (an open question). */
#include "audio.h"
typedef struct { const char *what; double pos; int subsong; } MusicPos;
#define MENU_POS (-1)                                       /* ours: the main menu's song (no script position) */
static const MusicPos g_music[] = {
    {"Greek battle", 0, 0}, {"Greek map", 27, 1}, {"Greek boss", 32, 2}, {"win level", 39, 3}, {"win boss fight", 40, 4},
    {"Arabian battle", 42, 5}, {"Arabian map", 67, 6}, {"Arabian boss", 72, 7}, {"Credits Theme", 78, 8}, {"main menu (guess)", MENU_POS, 8},
    {"Monster battle", 102, 9}, {"Monster map", 128, 10}, {"Monster boss", 133, 11}, {"death", 158, 15}, {NULL, 0, 0}};
int eng_audio_on;                 /* the host opened a device and called audio_init */
static int snd_id(Value *a, int n, int k) { return n > k && a[k].t == T_TABLE ? hidden_id(a[k], "__snd") : -1; }
static int music_path(double value, char *out, size_t sz) {
    for (const MusicPos *m = g_music; m->what; m++) if (m->pos == value) { snprintf(out, sz, "music/subsong_%02d.ogg", m->subsong); return 1; }
    return 0;
}
static double fade_s(double per_update) { return per_update > 0 ? 1.0 / (per_update * 100.0) : 0; }   /* volume per 1/100 s update (MUSIC_FADE_SPEED 0.005: 2 s). TODO(verify) */
static int a_PlaySample(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_play(snd_id(a, n, 1), 1, 0, 0, 0); return 0; }
static int s_PlaySample(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_play(snd_id(a, n, 0), 1, 0, 0, 0); return 0; }
static int a_PlayPitchShifted(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_play(snd_id(a, n, 1), 1, 0, num_arg(a, n, 2, 0), 0); return 0; }   /* semitones (SexyApp AdjustPitch) */
/* (snd, delay, pitch): delay in 1/100 s updates, TODO(verify) (call sites: 50 and 150 before an enemy's engage sound) */
static int a_PlayDelayed(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_play_delayed(snd_id(a, n, 1), num_arg(a, n, 2, 0) / 100.0, num_arg(a, n, 3, 0)); return 0; }
/* (first, then, gap, pitch): `then` after `first` ends and the gap (1/100 s, TODO(verify)); the boss's engage sound, then "Lex boss battle" */
static int a_PlayChained(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_play_chained(snd_id(a, n, 1), snd_id(a, n, 2), num_arg(a, n, 3, 0) / 100.0, num_arg(a, n, 4, 0)); return 0; }
static int a_LoopSample(VM *Lx, Value *a, int n) { (void)Lx; int id = snd_id(a, n, 1); if (eng_audio_on && !audio_is_playing(id)) audio_play(id, 1, 0, 0, 1); return 0; }
static int a_StopSample(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_stop(snd_id(a, n, 1)); return 0; }
static int a_FadeOutSample(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_fade_out(snd_id(a, n, 1), num_arg(a, n, 2, 0.02) * 100.0); return 0; }
static int a_SetSampleVolume(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_set_sample_volume(snd_id(a, n, 1), num_arg(a, n, 2, 1)); return 0; }
/* PlayCachedSample(snd, 0, 0): the low-health beep, which SetSampleVolume then turns down: a loop. TODO(verify) */
static int a_PlayCached(VM *Lx, Value *a, int n) { (void)Lx; int id = snd_id(a, n, 1); if (eng_audio_on && !audio_is_playing(id)) audio_play(id, 1, 0, 0, 1); return 0; }
static int a_ReleaseCached(VM *Lx, Value *a, int n) { (void)Lx; if (eng_audio_on) audio_stop(snd_id(a, n, 1)); return 0; }
/* PlaySong(pos, fade speed, loop) */
static int a_PlaySong(VM *Lx, Value *a, int n) {
    (void)Lx; char p[64];
    if (n < 2 || a[1].t != T_NUM) return 0;
    if (!music_path(a[1].v.n, p, sizeof p)) { eng_log("music: no song for position %g", a[1].v.n); return 0; }
    int loop = !(n > 3 && a[3].t == T_BOOL && !a[3].v.b);
    if (eng_audio_on && strcmp(audio_music_current(), p) != 0) audio_music_play(p, fade_s(num_arg(a, n, 2, 0.01)), loop);
    eng_log("music: %g -> %s%s", a[1].v.n, p, loop ? " (loop)" : "");
    return 0;
}
/* PlaySongWhenDone(pos, fade speed, end order, -1): after the current song (a jingle) ends */
static int a_PlaySongWhenDone(VM *Lx, Value *a, int n) {
    (void)Lx; char p[64];
    if (n < 2 || a[1].t != T_NUM || !music_path(a[1].v.n, p, sizeof p)) return 0;
    if (eng_audio_on) audio_music_queue(p, fade_s(num_arg(a, n, 2, 0.1)), 1);
    eng_log("music: %g queued after the current song (%s)", a[1].v.n, p);
    return 0;
}
void eng_audio_tick(double dt) { if (eng_audio_on) audio_tick(dt); }
int eng_play_sound(const char *global) {         /* a SOUND_* resource by its global name (the C++ screens' sounds); 1 if it plays */
    Value v = table_gets(L->globals, global);
    int ok = eng_audio_on && v.t == T_TABLE && audio_play(hidden_id(v, "__snd"), 1, 0, 0, 0) >= 0;
    eng_log("sound: %s%s", global, ok ? "" : " (not played)");
    return ok;
}
int eng_sound_playing(const char *global) { Value v = table_gets(L->globals, global); return eng_audio_on && v.t == T_TABLE && audio_is_playing(hidden_id(v, "__snd")); }
void eng_music_menu(void) { char p[64]; if (eng_audio_on && music_path(MENU_POS, p, sizeof p)) audio_music_play(p, 1.0, 1); }

static void register_all(void) {
    pam_set_log(pa_log);
    static const Reg image_m[] = {
        {"GetWidth", i_GetWidth}, {"GetHeight", i_GetHeight}, {"GetCelWidth", i_GetCelWidth}, {"SetNumCols", i_SetNumCols},
        {"GetCelHeight", i_GetCelHeight}, {"GetNumCels", i_GetNumCels}, {"GetNumCols", i_GetNumCols},
        {"GetNumRows", i_GetNumRows}, {"Create", i_Create}, {"Clear", i_Clear}, {"Palletize", i_Palletize},
        {"GetGraphics", i_GetGraphics}, {"GetCelRect", i_GetCelRect}, {NULL, NULL}};
    static const Reg font_m[] = {
        {"StringWidth", f_StringWidth}, {"GetAscent", f_GetAscent}, {"GetHeight", f_GetHeight},
        {"GetLineSpacing", f_GetLineSpacing}, {"GetLineSpacingOffset", f_GetLineSpacingOffset}, {NULL, NULL}};
    static const Reg gfx_m[] = {
        {"SetColor", g_SetColor}, {"FillRect", g_FillRect}, {"PolyFillAA", g_PolyFillAA}, {"SetColorizeImages", g_SetColorizeImages}, {"GetColorizeImages", g_GetColorizeImages},
        {"SetDrawMode", g_SetDrawMode}, {"PushState", g_PushState}, {"PopState", g_PopState},
        {"Translate", g_Translate}, {"SetClipRect", g_SetClipRect}, {"ClearClipRect", g_ClearClipRect},
        {"SetFont", g_SetFont}, {"DrawImage", g_DrawImage}, {"DrawImageCel", g_DrawImageCel},
        {"DrawString", g_DrawString}, {"SetScale", g_SetScale}, {"DrawImageTiled", g_DrawImageTiled}, {"DrawImageBox", g_DrawImageBox},
        {"WriteWordWrapped", g_WriteWordWrapped}, {"DrawImageRotated", g_DrawImageRotated}, {"DrawImageRotatedF", g_DrawImageRotated},
        {"DrawImageMirror", g_DrawImageMirror}, {"GetColorizedAlpha", g_GetColorizedAlpha}, {NULL, NULL}};
    static const Reg cobj_m[] = {{"SetState", c_SetState}, {"GetState", c_GetState}, {"GetWidget", c_GetWidget}, {"RegisterObject", c_noop}, {NULL, NULL}};
    static const Reg app_m[] = {{"GetImage", a_GetImage}, {"MakeGrayscale", a_MakeGrayscale}, {"MakeSepia", a_MakeSepia}, {"StartLoadChapterResources", a_StartLoadChapterResources}, {NULL, NULL}};
    static const char *const app_stubs[] = {NULL};
    static const Reg app_snd[] = {{"PlaySample", a_PlaySample}, {"PlaySong", a_PlaySong}, {"PlayPitchShiftedSample", a_PlayPitchShifted},
        {"PlayDelayedSample", a_PlayDelayed}, {"PlaySampleMinTime", a_PlaySample}, {"StopSample", a_StopSample}, {"FadeOutSample", a_FadeOutSample},
        {"LoopSample", a_LoopSample}, {"SetSampleVolume", a_SetSampleVolume}, {"PlaySongWhenDone", a_PlaySongWhenDone}, {"PlayCachedSample", a_PlayCached},
        {"ReleaseCachedSample", a_ReleaseCached}, {"PlayChainedSample", a_PlayChained}, {NULL, NULL}};
    new_class("Image", image_m, NULL);
    new_class("Font", font_m, NULL);
    new_class("Graphics", gfx_m, NULL);
    new_class("Sound", NULL, NULL);
    new_class("App", app_m, app_stubs);
    { Value m = table_gets(reg("App"), "__methods"); for (const Reg *r = app_snd; r->name; r++) table_sets(L, m.v.h, r->name, vcf(r->fn)); }
    new_class("CObj", cobj_m, NULL);

    static const Reg profile_f[] = {
        {"Get", p_Get}, {"Set", p_Set}, {"KeyExists", p_KeyExists}, {"Delete", p_Delete}, {"Save", p_Save},
        {"GetTableSize", p_GetTableSize}, {"GetName", p_GetName},
        /* lowercase aliases: called by cheat.lua and BattleEngine:AddSpelledWord (Arena). TODO(verify) */
        {"get", p_Get}, {"set", p_Set}, {"save", p_Save}, {NULL, NULL}};
    static const Reg sexy_f[] = {
        {"NextRand", s_NextRand}, {"GetFilesInDirectory", s_GetFilesInDirectory}, {"PrintWarning", s_PrintWarning},
        {"PrintError", s_PrintWarning}, {"PrintConsole", s_PrintWarning}, {"DebugMsgBox", s_DebugMsgBox},
        {"NumToCommaStr", s_NumToCommaStr}, {"StrLess", s_StrLess},
        {"LoadPAMFile", s_LoadPAMFile}, {"ClonePAM", s_ClonePAM}, {"PlayPopAnim", s_PlayPopAnim}, {"UpdatePopAnim", s_UpdatePopAnim},
        {"ResetPopAnim", s_ResetPopAnim}, {"GetPopAnimLabelFrame", s_GetPopAnimLabelFrame}, {"GetPopAnimFile", s_GetPopAnimFile},
        {"ChangePopAnimCallback", s_ChangePopAnimCallback}, {"SetPopAnimColor", s_SetPopAnimColor}, {"DeletePopAnim", s_DeletePopAnim},
        {"DrawPopAnim", s_DrawPopAnim}, {"DoHandCursor", s_noop}, {"DoPointerCursor", s_noop}, {"PlaySample", s_PlaySample}, {NULL, NULL}};
    /* profile and sexy are plain tables with a class metatable, so unknown names are reported too */
    static const char *const sexy_stubs[] = {NULL};
    Table *pmt = new_class("profile", NULL, NULL), *smt = new_class("sexy", NULL, sexy_stubs);
    Table *pt = vm_newtable(), *st = vm_newtable();
    for (const Reg *r = profile_f; r->name; r++) table_sets(L, pt, r->name, vcf(r->fn));
    for (const Reg *r = sexy_f; r->name; r++) table_sets(L, st, r->name, vcf(r->fn));
    vm_setmeta(pt, pmt); vm_setmeta(st, smt);
    table_sets(L, L->globals, "profile", vtab(pt));
    table_sets(L, L->globals, "sexy", vtab(st));

    /* resource globals */
    Table *imt = reg("Image"), *fmt = reg("Font"), *smt2 = reg("Sound");
    g_font = (EFont *)calloc((size_t)(g_man.count + 1), sizeof *g_font);
    int ni = 0, nf = 0, ns = 0;
    for (int i = 0; i < g_man.count; i++) {
        const Resource *r = &g_man.res[i];
        Value v = NILV;
        if (r->type == RES_IMAGE) { int id = img_slot(r->id, i); if (id >= 0) { v = new_object(imt, "__img", id); ni++; } }
        else if (r->type == RES_FONT) { g_font[g_nfont].res = i; v = new_object(fmt, "__font", g_nfont++); nf++; }
        else if (r->type == RES_SOUND) { v = new_object(smt2, "__snd", i); ns++; audio_sample_path(i, r->path); }
        if (v.t != T_NIL) table_sets(L, L->globals, r->id, v);
    }

    battle_register();
    minigame_register();
    hut_register();
    cutscene_register();
    eng_log("resources: %d IMAGE_, %d FONT_, %d SOUND_ globals from resources.xml", ni, nf, ns);
}

/* the C++ app object passed to GameApp:new (theCObj); becomes gCApp */
static Value app_object(void) {
    Value v = table_gets(L->registry, "eng_app");
    if (v.t == T_TABLE) return v;
    v = new_object(reg("App"), "__app", 1);
    table_sets(L, L->registry, "eng_app", v);
    return v;
}

static unsigned char *read_hook(const char *rel, size_t *len) { return fs_read(rel, len); }
/* ---- the text the original's C++ side drew (menus, dialogs, Hall of Fame defaults). None of it is in this source: tools/exe_text.py finds each line
 * in the player's own exe (by hash) and writes properties/exetext.txt ("ID<TAB>text") into the overlay. Without that file the fallback is shown. ---- */
static char *g_xt_buf; static char *g_xt_id[128], *g_xt_tx[128]; static int g_xt_n, g_xt_loaded;
const char *eng_text(const char *id, const char *fallback) {
    if (!g_xt_loaded) {
        g_xt_loaded = 1;
        size_t n = 0; unsigned char *t = fs_read("properties/exetext.txt", &n);
        if (t && (g_xt_buf = (char *)malloc(n + 1)) != NULL) {
            memcpy(g_xt_buf, t, n); g_xt_buf[n] = 0;
            for (char *q = strtok(g_xt_buf, "\r\n"); q && g_xt_n < 128; q = strtok(NULL, "\r\n")) {
                char *tab = strchr(q, '\t');
                if (tab) { *tab = 0; g_xt_id[g_xt_n] = q; g_xt_tx[g_xt_n++] = tab + 1; }
            }
        }
        free(t);
    }
    for (int i = 0; i < g_xt_n; i++) if (!strcmp(g_xt_id[i], id)) return g_xt_tx[i];
    return fallback;
}


/* a global that is not there: resource constants (IMAGE_, SOUND_, FONT_, MUSIC_ ...) asked for in another case resolve to the manifest's uppercase
 * name (treasures/ArtemisBow.lua builds "IMAGE_TREASURE_" .. book .. "_" .. n .. "_sml"; resources.xml has TREASURE_1_1_SML with idprefix IMAGE_, and the
 * altar shows the bow in the original, so its engine resolved it). TODO(verify) whether the original was case-insensitive for every global. */
static Value global_miss(VM *Lx, Str *name) {
    static const char *const pre[] = {"IMAGE_", "SOUND_", "FONT_", "MUSIC_", NULL};
    int ok = 0;
    for (int i = 0; pre[i]; i++) if (strncmp(name->s, pre[i], strlen(pre[i])) == 0) ok = 1;
    if (!ok || name->len >= 128) return NILV;
    char up[128]; int changed = 0;
    for (int i = 0; i <= name->len; i++) { char c = name->s[i]; up[i] = (char)toupper((unsigned char)c); if (up[i] != c) changed = 1; }
    if (!changed) return NILV;
    return table_gets(Lx->globals, up);
}
int eng_init(const char *data, char *err, int errsz) {
    canvas_materialize_hook = mat_hook;
    vm_global_miss = global_miss;
    if (fs_mount(data, err, errsz) != 0) return -1;
    if (res_load(&g_man, "properties/resources.xml") != 0) { snprintf(err, (size_t)errsz, "%s", g_man.err); return -1; }
    {   /* the other manifests main.LoadRequiredScripts names (book maps, tiles, treasures, creatures' groups): same format, appended; images stay lazy */
        static const char *const more[] = {"DefaultTreasures", "tiles", "Book1", "InitialMiniGames", "Book2", "Book2Treasures", "Book3", "Book3Treasures", "TimedMode", NULL};
        for (int i = 0; more[i]; i++) {
            char path[96];
            snprintf(path, sizeof path, "properties/%s.xml", more[i]);
            ResManifest tmp;
            if (res_load(&tmp, path) != 0) { snprintf(err, (size_t)errsz, "%s: %s", path, tmp.err); return -1; }
            if (g_man.count + tmp.count > g_man.cap) {          /* res_parse starts a fresh manifest, so merge: the entries (and their strings) move over */
                int nc = g_man.count + tmp.count + 64;
                Resource *nr = (Resource *)realloc(g_man.res, sizeof *nr * (size_t)nc);
                if (!nr) { snprintf(err, (size_t)errsz, "out of memory"); return -1; }
                g_man.res = nr; g_man.cap = nc;
            }
            memcpy(g_man.res + g_man.count, tmp.res, sizeof *tmp.res * (size_t)tmp.count);
            g_man.count += tmp.count;
            free(tmp.res);
        }
    }
    static const char *sp[] = {"", "scripts/", "scripts/common/", "scripts/effects/", "scripts/treasures/",
        "scripts/creatures/", "scripts/MiniGames/", "scripts/attacks/", "scripts/defenses/", "scripts/items/",
        "scripts/tiles/", "scripts/arenas/", "scripts/books/", "scripts/packs/", NULL};
    for (int i = 0; sp[i] || (vm_searchpath[i] = NULL, 0); i++) vm_searchpath[i] = sp[i];
    vm_read_hook = read_hook;
    vm_script_root = fs_root();
    L = vm_new();
    class_keys();
    {   Table *kr = vm_newtable(); table_sets(L, L->registry, "eng_class_keys", vtab(kr));      /* rooted: the cached keys must not be collected */
        table_set(L, kr, vnum(0), vstr(g_k_methods)); table_set(L, kr, vnum(1), vstr(g_k_class)); table_set(L, kr, vnum(2), vstr(g_k_stubs));
        g_hid_root = vm_newtable(); table_sets(L, L->registry, "eng_hidden_keys", vtab(g_hid_root)); g_nhid = 0; }
    vm_openlibs(L);
    register_all();
    return 0;
}

/* run a compiled script file's main chunk */
static int run_file(const char *rel) {
    size_t len = 0;
    unsigned char *buf = vm_readfile(rel, &len);
    if (!buf) { eng_log("FAIL %s: not found", rel); return -1; }
    jmp_buf jb; L->errjmp = &jb;
    Proto *p = NULL;
    if (setjmp(jb) == 0) p = vm_load(L, buf, len);
    L->errjmp = NULL;
    free(buf);
    if (!p) { eng_log("FAIL loading %s: %s", rel, L->errmsg); return -1; }
    L->top = L->stack + 1; L->depth = 0;
    Value *f = L->top; f->t = T_LFUNC; f->v.c = vm_closure(p); L->top = f + 1;
    if (vm_pcall(L, f, 0) < 0) { eng_log("FAIL running %s: %s", rel, L->errmsg); return -1; }
    return 0;
}

static Value lookup(const char *path) {
    char buf[200]; snprintf(buf, sizeof buf, "%s", path);
    Value cur = vtab(L->globals);
    for (char *tok = strtok(buf, "."); tok; tok = strtok(NULL, ".")) {
        if (cur.t != T_TABLE) return NILV;
        Value v = table_gets(cur.v.h, tok);
        if (v.t == T_NIL) {      /* a miss ignores case: Book1 hands its cutscenes the callback "Book1.CutscenePAMListener" and defines CutScenePAMListener
                                  * (the chapter 4/5/10 cutscenes ran in the original, so its engine found it). TODO(verify) the exact rule. */
            Value k = NILV, ok, ov;
            while (table_next(cur.v.h, k, &ok, &ov)) { k = ok; if (ok.t == T_STR && strcasecmp(ok.v.s->s, tok) == 0) { v = ov; break; } }
        }
        cur = v;
    }
    return cur;
}

/* call with args; results at base[0..], count returned (-1 on error) */
static int call_with(const char *what, Value fn, const Value *args, int nargs, Value **res) {
    if (fn.t != T_LFUNC && fn.t != T_CFUNC) { eng_log("FAIL %s: not a function (%s)", what, vm_typename(fn.t)); return -1; }
    Value *base = L->stack + 1; L->depth = 0;
    base[0] = fn;
    for (int i = 0; i < nargs; i++) base[1 + i] = args[i];
    L->top = base + 1 + nargs;
    L->errtrace[0] = 0;
    int r = vm_pcall(L, base, nargs);
    if (r < 0) { eng_log("FAIL %s: %s%s%s%s", what, L->errmsg, L->errtrace[0] ? " (called from " : "", L->errtrace, L->errtrace[0] ? ")" : ""); return -1; }
    if (res) *res = base;
    return r;
}

int eng_call(const char *path, Value *out) {
    Value *res;
    int r = call_with(path, lookup(path), NULL, 0, &res);
    if (r < 0) return -1;
    if (out) *out = r > 0 ? res[0] : NILV;
    return 0;
}

#include "fastpath.h"
#include "curtain.h"
#include "ticksched.h"
#include "gridcur.h"
#include "battle.inc"
#include "options.inc"
#include "tooltip.inc"
#include "reallyquit.inc"
#include "users.inc"
#include "statsbook.inc"
#include "sdialog.inc"
#include "minigame.inc"
#include "hut.inc"
#include "cutscene.inc"
#include "hof.inc"
#include "credits.inc"

int eng_boot(void) {
    int failed = 0;
    char b[256];
    eng_log("boot 1/5: run scripts/main.lua");
    if (run_file("scripts/main.luc") != 0) return 5;

    eng_log("boot 2/5: main.LoadRequiredScripts()");
    Value *res;
    int r = call_with("main.LoadRequiredScripts", lookup("main.LoadRequiredScripts"), NULL, 0, &res);
    if (r < 0) failed++;
    else {
        eng_log("  returned %d values: script count %s, highest book %s", r, r > 0 ? vm_tostr(L, res[0], b, sizeof b) : "-",
                r > 1 ? vm_tostr(L, res[1], b + 128, 128) : "-");
        /* the rest are the resource groups to load (lazy for us: images load on first use) */
        char groups[600] = ""; size_t o = 0;
        for (int i = 2; i < r && o < sizeof groups - 64; i++) o += (size_t)snprintf(groups + o, sizeof groups - o, "%s%s", i > 2 ? ", " : "", vm_tostr(L, res[i], b, sizeof b));
        eng_log("  resource groups requested: %s", r > 2 ? groups : "(none)");
    }

    eng_log("boot 3/5: CreateLinkedObject(\"GameApp\", app)");
    Value args[2] = {vstr(vm_cstr("GameApp")), app_object()};
    if (call_with("CreateLinkedObject", lookup("CreateLinkedObject"), args, 2, NULL) < 0) failed++;
    Value gc = lookup("gCApp"), ga = lookup("gApp");
    eng_log("  gApp is %s, gCApp is %s", vm_typename(ga.t), gc.t == T_TABLE && hidden_id(gc, "__app") == 1 ? "the app object" : vm_typename(gc.t));
    if (gc.t != T_TABLE) failed++;

    eng_log("boot 4/5: main.LoadInitialResources()");
    if (eng_call("main.LoadInitialResources", NULL) != 0) failed++;

    eng_log("boot 5/5: main.NeedsIntroCutscene() (the main menu asks this)");
    Value v;
    if (eng_call("main.NeedsIntroCutscene", &v) != 0) failed++;
    else eng_log("  -> %s", vm_tostr(L, v, b, sizeof b));
    eng_log("boot done: %d failed step(s), %d missing native(s) reached", failed, g_missing);
    eng_profile_read();          /* T8: the saved profile over the boot's defaults */
    if (!g_opt_loaded) opt_load(); else opt_apply();   /* T36: the options (volumes now; the pips when TileEngine is made); read early for the Widescreen box, so apply the volumes again now the audio is up */
    return failed;
}

const Image *eng_image(const char *id, int *cols, int *rows) {
    for (int i = 0; i < g_nimg; i++)
        if (strcmp(g_img[i].key, id) == 0) {
            EImg *e = img_get(i);
            if (!e || e->state != 1) return NULL;
            if (e->is_canvas) canvas_materialize(&e->cv);        /* C callers read the pixels */
            if (cols) *cols = e->cols;
            if (rows) *rows = e->rows;
            return &e->img;
        }
    for (int r = 0; r < g_man.count; r++)       /* not referenced yet (the curtain's images): a slot from the manifest */
        if (g_man.res[r].type == RES_IMAGE && strcmp(g_man.res[r].id, id) == 0) {
            int i = img_slot(id, r);
            EImg *e = i >= 0 ? img_get(i) : NULL;
            if (!e || e->state != 1) return NULL;
            if (cols) *cols = e->cols;
            if (rows) *rows = e->rows;
            return &e->img;
        }
    eng_log("no image resource %s", id);
    return NULL;
}
const Font *eng_font(const char *id) {
    for (int i = 0; i < g_nfont; i++)
        if (strcmp(g_man.res[g_font[i].res].id, id) == 0) { EFont *f = font_get(i); return f ? &f->font : NULL; }
    eng_log("no font resource %s", id);
    return NULL;
}

void eng_shutdown(void) {
    if (L && eng_profile_file && g_prof_ok) eng_profile_write();    /* the last state (a restart reads its in-memory copy, not the file) */
    g_prof_ok = 0;
    battle_reset();
    pa_free_all();
    for (int i = 0; i < g_nimg; i++) { if (g_img[i].is_canvas) canvas_free(&g_img[i].cv); else img_free(&g_img[i].img); }
    free(g_img); g_img = NULL; g_nimg = g_capimg = 0;
    for (int i = 0; i < g_nfont; i++) if (g_font[i].state == 1) font_free(&g_font[i].font);
    free(g_font); g_font = NULL; g_nfont = 0;
    free(g_gfx); g_gfx = NULL; g_ngfx = 0;
    if (L) vm_free(L);
    L = NULL;
    res_free(&g_man);
    fs_shutdown();
    g_missing = 0;
}

/* a fresh engine for a chapter restart (a defeat; the owner, 2026-11-20): the profile's plain values (numbers, booleans, strings: XP, level, flags) are
 * kept, the chapter's progress is not (CurrentStage, InGame, GridState, PreHPHealth), and Lex starts with full hearts (Health = MaxHealth). Tables in the
 * profile are dropped (the battle's defaults recreate SeenStageDialog; Treasures and Items are empty in this build). TODO: the real profile file.
 * Then eng_init + eng_boot + eng_battle_start; the caller preloads (it owns the painter). progress(0..1) is called between the steps (the loading bar). */
/* ---- the profile as bytes (T10: carried across eng_restart; T8: the save file). Our own format, not the original's users/data files:
 *   value = 'n' | 'T' | 'F' | 'd' <%.17g> ';' | 's' <len> ':' <bytes> | 't' (value value)* 'e'      (a table: key/value pairs, then 'e')
 * Functions and other objects are skipped (the profile holds plain data; a table seen twice is written again, cycles stop at depth 32). */
typedef struct { char *b; size_t n, cap; int bad; } PBuf;
static void pb_put(PBuf *p, const void *d, size_t n) {
    if (p->bad) return;
    if (p->n + n > p->cap) {
        size_t c = p->cap ? p->cap * 2 : 4096; while (c < p->n + n) c *= 2;
        char *nb = (char *)realloc(p->b, c); if (!nb) { p->bad = 1; return; }
        p->b = nb; p->cap = c;
    }
    memcpy(p->b + p->n, d, n); p->n += n;
}
static int pv_plain(Value v) { return v.t == T_NIL || v.t == T_BOOL || v.t == T_NUM || v.t == T_STR || v.t == T_TABLE; }
static void pv_dump(PBuf *p, Value v, int depth) {
    char t[40];
    switch (v.t) {
    case T_BOOL: pb_put(p, v.v.b ? "T" : "F", 1); break;
    case T_NUM: { int k = snprintf(t, sizeof t, "d%.17g;", v.v.n); pb_put(p, t, (size_t)k); break; }
    case T_STR: { int k = snprintf(t, sizeof t, "s%lu:", (unsigned long)v.v.s->len); pb_put(p, t, (size_t)k); pb_put(p, v.v.s->s, (size_t)v.v.s->len); break; }
    case T_TABLE: {
        pb_put(p, "t", 1);
        if (depth < 32) {
            Value k = NILV, ok, ov;
            while (table_next(v.v.h, k, &ok, &ov)) {
                k = ok;
                if (ok.t == T_TABLE || !pv_plain(ok) || !pv_plain(ov)) continue;
                pv_dump(p, ok, depth + 1); pv_dump(p, ov, depth + 1);
            }
        }
        pb_put(p, "e", 1); break; }
    default: pb_put(p, "n", 1); break;
    }
}
static int pv_undump(const char **pp, const char *end, Value *out, int depth) {
    const char *p = *pp;
    if (p >= end || depth > 40) return -1;
    char c = *p++;
    if (c == 'n') *out = NILV;
    else if (c == 'T' || c == 'F') *out = vbool(c == 'T');
    else if (c == 'd') { char t[40]; size_t k = 0; while (p < end && *p != ';' && k < sizeof t - 1) t[k++] = *p++; t[k] = 0; if (p >= end) return -1; p++; *out = vnum(strtod(t, NULL)); }
    else if (c == 's') {
        unsigned long len = 0; while (p < end && *p >= '0' && *p <= '9') len = len * 10 + (unsigned long)(*p++ - '0');
        if (p >= end || *p != ':' || (unsigned long)(end - p - 1) < len) return -1;
        p++; *out = vstr(vm_str(p, (size_t)len)); p += len;
    } else if (c == 't') {
        Table *t = vm_newtable();
        Value tv = vtab(t);
        Table *keep = reg("eng_pv_keep"); int slot = table_len(keep);
        table_set(L, keep, vnum(slot), tv);               /* rooted while its keys and values are allocated */
        for (;;) {
            if (p >= end) return -1;
            if (*p == 'e') { p++; break; }
            Value k, v;
            if (pv_undump(&p, end, &k, depth + 1) < 0 || pv_undump(&p, end, &v, depth + 1) < 0) return -1;
            if (k.t != T_NIL) table_set(L, t, k, v);
        }
        *out = tv;
    } else return -1;
    *pp = p;
    return 0;
}
char *eng_profile_dump(size_t *len) {
    PBuf p = {0};
    pv_dump(&p, vtab(store()), 0);
    if (p.bad) { free(p.b); return NULL; }
    *len = p.n;
    return p.b;
}
int eng_profile_load(const char *data, size_t len) {
    const char *p = data, *end = data + len;
    Value v;
    table_sets(L, L->registry, "eng_pv_keep", vtab(vm_newtable()));
    int r = pv_undump(&p, end, &v, 0);
    if (r == 0 && v.t == T_TABLE) {
        Value k = NILV, ok, ov;
        while (table_next(v.v.h, k, &ok, &ov)) { k = ok; table_set(L, store(), ok, ov); }
    }
    table_sets(L, L->registry, "eng_pv_keep", NILV);
    return r == 0 && v.t == T_TABLE ? 0 : -1;
}
/* ---- the profile file (T8). The original kept a users folder (a .bwa list and a .dat per user); we keep one profile in our own format: a header line, then
 * eng_profile_dump's bytes. Written whole to NAME.tmp, then renamed over NAME (the old file stays whole until the rename). Read at the end of eng_boot;
 * the keys of a battle in progress are dropped (the battle restarts from the chapter's first enemy) and Lex starts with full health. ---- */
const char *eng_profile_file;
/* T42 (the owner, 2026-11-25: quitting mid-chapter resumes at the same enemy): a battle quit from the battle menu, or a saved profile whose InGame is true,
 * keeps the keys of the battle in progress once: the scripts' own saved game (BattleEngine sets CurrentChapter/CurrentStage/InGame at each enemy,
 * main.SaveUserData adds Lex's health and the enemy's; main.LoadLexData and Book:LoadChapterResources read them back, as the debug start does). The
 * chapter comes from CurrentChapter. Not for a mini-game (InMiniGame). The quit from the map, a defeat and the map's Continue start fresh. */
int eng_resume_pending;       /* set by the profile file's load and the battle menu's quit; cleared when a battle starts (eng_battle_start) */
static int profile_resume(void) {
    Value ig = table_gets(store(), "InGame"), ch = table_gets(store(), "CurrentChapter"), mg = table_gets(store(), "InMiniGame");
    if (!eng_resume_pending || !(ig.t == T_BOOL && ig.v.b) || ch.t != T_NUM || (mg.t == T_BOOL && mg.v.b)) return 0;
    Value st = table_gets(store(), "CurrentStage");
    eng_log("profile: resuming chapter %d at enemy %g (the saved game: InGame true)", (int)ch.v.n, st.t == T_NUM ? st.v.n : 1.0);
    g_chapter = (int)ch.v.n; g_minigame = 0;
    return 1;
}
static void profile_fresh_battle(void) {
    static const char *const drop[] = {"CurrentStage", "InGame", "GridState", "PreHPHealth", NULL};
    if (profile_resume()) return;          /* T42: the battle in progress stays, with Lex's saved health */
    for (int i = 0; drop[i]; i++) table_sets(L, store(), drop[i], NILV);
    Value mh = table_gets(store(), "MaxHealth");
    if (mh.t == T_NUM && mh.v.n > 0) table_sets(L, store(), "Health", mh);
}
int eng_profile_write(void) {
    if (!eng_profile_file) return 0;
    if (!g_prof_ok) { eng_log("profile: not written (the saved file could not be read; it is kept as it is)"); return -1; }
    size_t len = 0; char *d = eng_profile_dump(&len);
    if (!d) { eng_log("profile: not written (out of memory)"); return -1; }
    char tmp[600]; snprintf(tmp, sizeof tmp, "%s.tmp", eng_profile_file);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(PROF_MAGIC, 1, sizeof PROF_MAGIC - 1, f) == sizeof PROF_MAGIC - 1 && fwrite(d, 1, len, f) == len;
    if (f && fclose(f) != 0) ok = 0;
    free(d);
    if (!ok) { eng_log("profile: writing %s FAILED", tmp); remove(tmp); return -1; }
    remove(eng_profile_file);                          /* rename does not replace an existing file everywhere (the Vita's FAT) */
    if (rename(tmp, eng_profile_file) != 0) { eng_log("profile: renaming %s FAILED", tmp); return -1; }
    eng_log("profile: saved %s (%lu bytes)", eng_profile_file, (unsigned long)len);
    return 0;
}
int eng_profile_read(void) {
    g_prof_ok = 0;
    if (!eng_profile_file) return 0;
    FILE *f = fopen(eng_profile_file, "rb");
    if (!f) { g_prof_ok = 1; eng_log("profile: no %s yet (a new profile)", eng_profile_file); return 0; }
    size_t cap = 1 << 14, len = 0; char *d = (char *)malloc(cap);
    for (;;) {
        if (!d) break;
        if (len == cap) { char *nd = (char *)realloc(d, cap * 2); if (!nd) { free(d); d = NULL; break; } d = nd; cap *= 2; }
        size_t r = fread(d + len, 1, cap - len, f);
        if (r == 0) break;
        len += r;
    }
    fclose(f);
    size_t ml = sizeof PROF_MAGIC - 1;
    if (!d || len < ml || memcmp(d, PROF_MAGIC, ml) != 0 || eng_profile_load(d + ml, len - ml) != 0) {
        free(d);
        eng_log("profile: %s is not a profile we can read: ignored, and not overwritten", eng_profile_file);
        return -1;
    }
    free(d);
    eng_resume_pending = 1;          /* T42: a battle left in progress (InGame) resumes; otherwise the keys go */
    profile_fresh_battle();
    g_prof_ok = 1;
    eng_log("profile: loaded %s (%lu bytes)", eng_profile_file, (unsigned long)len);
    return 0;
}
/* A fresh engine behind the closed curtain: a chapter restart after a defeat, or the next chapter after the map (eng_battle_set_chapter). The whole
 * profile is carried over (eng_profile_dump) except the keys of a battle in progress; Lex starts with full health. */
int eng_restart(const char *data, void (*progress)(double), char *err, int errsz) {
    profile_fresh_battle();
    size_t plen = 0; char *prof = eng_profile_dump(&plen);
    if (!prof) { snprintf(err, (size_t)errsz, "profile dump failed"); return -1; }
    char ovl[512] = ""; if (fs_overlay_path()) snprintf(ovl, sizeof ovl, "%s", fs_overlay_path());
    eng_log("restart: profile kept (%lu bytes); engine shut down and started again", (unsigned long)plen);
    if (progress) progress(0.05);
    eng_shutdown();
    if (eng_init(data, err, errsz) != 0) { free(prof); return -1; }
    if (ovl[0]) fs_set_overlay(ovl);
    if (progress) progress(0.15);
    if (eng_boot() != 0) { free(prof); snprintf(err, (size_t)errsz, "boot failed"); return -1; }
    if (progress) progress(0.45);
    int lr = eng_profile_load(prof, plen);
    free(prof);
    if (lr != 0) { snprintf(err, (size_t)errsz, "profile load failed"); return -1; }
    profile_fresh_battle();
    if (eng_battle_start() != 0) { snprintf(err, (size_t)errsz, "battle start failed"); return -1; }
    if (progress) progress(0.75);
    return 0;
}
