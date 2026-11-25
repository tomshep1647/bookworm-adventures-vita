/* swfrender.c - renders an uncompressed SWF (Flash 7, as the game's cutscenes are) to raw RGB24 frames on stdout, for ffmpeg. PC tool, our own code (T47).
 * usage: swfrender FILE.swf [--size WxH] [--from N] [--frames N] [--info]
 * What the cutscenes use (tags counted over the four files): DefineShape 1/2/3, DefineMorphShape, DefineSprite, PlaceObject2, RemoveObject2, DefineFont2,
 * DefineText, DoAction (Play, Stop, GetURL "FSCommand:ready/done" only), FrameLabel, SetBackgroundColor. No bitmaps, buttons, sound or edit text.
 * Drawing: every fill style of a shape is one path of directed edges (fill1 as drawn, fill0 reversed) rasterized with exact area coverage (the accumulation
 * method of font-rs) and non-zero winding by clamping |coverage| to 1; outlines are quads plus round joins; gradients linear/radial (pad); clip layers
 * (PlaceObject2 ClipDepth) as coverage masks. Timelines: the main one plays from frame 0; sprites loop unless a Stop action stops them; a placed sprite shows
 * its first frame at once and advances from the next tick (parents before children). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
static void die(const char *m) { fprintf(stderr, "swfrender: %s\n", m); exit(1); }
static void *xcalloc(size_t n, size_t s) { void *p = calloc(n ? n : 1, s ? s : 1); if (!p) die("out of memory"); return p; }
static void *xrealloc(void *p, size_t s) { p = realloc(p, s ? s : 1); if (!p) die("out of memory"); return p; }

/* ---- bits ---- */
typedef struct { const u8 *d; size_t n, pos; int bit; } Bits;
static void balign(Bits *b) { if (b->bit) { b->bit = 0; b->pos++; } }
static u32 ub(Bits *b, int n) { u32 v = 0; while (n-- > 0) { if (b->pos >= b->n) die("read past end"); v = (v << 1) | ((b->d[b->pos] >> (7 - b->bit)) & 1); if (++b->bit == 8) { b->bit = 0; b->pos++; } } return v; }
static int32_t sb(Bits *b, int n) { if (!n) return 0; u32 v = ub(b, n); if (v & (1u << (n - 1))) v |= ~0u << n; return (int32_t)v; }
static double fb(Bits *b, int n) { return sb(b, n) / 65536.0; }
static u8 r8(Bits *b) { balign(b); if (b->pos >= b->n) die("read past end"); return b->d[b->pos++]; }
static u16 r16(Bits *b) { u16 a = r8(b); return (u16)(a | (r8(b) << 8)); }
static u32 r32(Bits *b) { u32 a = r16(b); return a | ((u32)r16(b) << 16); }

typedef struct { double a, b, c, d, tx, ty; } Mat;      /* x' = a x + c y + tx, y' = b x + d y + ty */
static const Mat IDM = {1, 0, 0, 1, 0, 0};
static Mat mmul(Mat p, Mat q) {   /* p after q */
    Mat r = {p.a * q.a + p.c * q.b, p.b * q.a + p.d * q.b, p.a * q.c + p.c * q.d, p.b * q.c + p.d * q.d, p.a * q.tx + p.c * q.ty + p.tx, p.b * q.tx + p.d * q.ty + p.ty};
    return r;
}
static Mat rmatrix(Bits *b) {
    balign(b); Mat m = IDM; int n;
    if (ub(b, 1)) { n = (int)ub(b, 5); m.a = fb(b, n); m.d = fb(b, n); }
    if (ub(b, 1)) { n = (int)ub(b, 5); m.b = fb(b, n); m.c = fb(b, n); }
    n = (int)ub(b, 5); m.tx = sb(b, n); m.ty = sb(b, n);
    balign(b); return m;
}
typedef struct { double m[4], a[4]; } Cx;                 /* r g b a: c * m + a (a in 0..255) */
static const Cx IDC = {{1, 1, 1, 1}, {0, 0, 0, 0}};
static Cx cmul(Cx p, Cx q) { Cx r; for (int i = 0; i < 4; i++) { r.m[i] = p.m[i] * q.m[i]; r.a[i] = p.m[i] * q.a[i] + p.a[i]; } return r; }   /* p after q */
static Cx rcx(Bits *b, int alpha) {
    balign(b); Cx c = IDC; int ha = (int)ub(b, 1), hm = (int)ub(b, 1), n = (int)ub(b, 4), k = alpha ? 4 : 3;
    if (hm) for (int i = 0; i < k; i++) c.m[i] = sb(b, n) / 256.0;
    if (ha) for (int i = 0; i < k; i++) c.a[i] = sb(b, n);
    balign(b); return c;
}
typedef struct { double r, g, b, a; } Col;                 /* 0..255 */
static Col rcol(Bits *b, int alpha) { Col c; c.r = r8(b); c.g = r8(b); c.b = r8(b); c.a = alpha ? r8(b) : 255; return c; }
static Col capply(Cx x, Col c) {
    double v[4] = {c.r, c.g, c.b, c.a};
    for (int i = 0; i < 4; i++) { v[i] = v[i] * x.m[i] + x.a[i]; if (v[i] < 0) v[i] = 0; if (v[i] > 255) v[i] = 255; }
    Col r = {v[0], v[1], v[2], v[3]}; return r;
}
static Col clerp(Col p, Col q, double t) { Col r = {p.r + (q.r - p.r) * t, p.g + (q.g - p.g) * t, p.b + (q.b - p.b) * t, p.a + (q.a - p.a) * t}; return r; }

/* ---- styles and shapes ---- */
typedef struct { int type; Col col, col2; Mat m, m2; int ng; u8 rat[16], rat2[16]; Col gc[16], gc2[16]; } Fill;   /* *2: a morph's end */
typedef struct { double w, w2; Col col, col2; } Line;
typedef struct { int curve; double x0, y0, cx, cy, x1, y1; double ex0, ey0, ecx, ecy, ex1, ey1; int f0, f1, ln; } Seg;   /* twips; e*: morph end */
typedef struct { Seg *s; int ns, cs; Fill *f; int nf, cf; Line *l; int nl, cl; int morph; } Shape;
static int rfills(Bits *b, Shape *sh, int ver, int morph) {
    int n = r8(b); if (n == 0xFF && (ver >= 2 || morph)) n = r16(b);
    int base = sh->nf;
    for (int i = 0; i < n; i++) {
        if (sh->nf == sh->cf) { sh->cf = sh->cf ? sh->cf * 2 : 8; sh->f = xrealloc(sh->f, sizeof(Fill) * (size_t)sh->cf); }
        Fill *f = &sh->f[sh->nf++]; memset(f, 0, sizeof *f); f->m = f->m2 = IDM;
        f->type = r8(b);
        if (f->type == 0x00) { f->col = rcol(b, ver >= 3 || morph); f->col2 = morph ? rcol(b, 1) : f->col; }
        else if (f->type == 0x10 || f->type == 0x12 || f->type == 0x13) {
            f->m = rmatrix(b); f->m2 = morph ? rmatrix(b) : f->m;
            if (morph) { f->ng = r8(b); for (int k = 0; k < f->ng && k < 16; k++) { f->rat[k] = r8(b); f->gc[k] = rcol(b, 1); f->rat2[k] = r8(b); f->gc2[k] = rcol(b, 1); } }
            else {
                u8 h = r8(b); f->ng = h & 15;
                for (int k = 0; k < f->ng; k++) { f->rat[k] = r8(b); f->gc[k] = rcol(b, ver >= 3); f->rat2[k] = f->rat[k]; f->gc2[k] = f->gc[k]; }
                if (f->type == 0x13) r16(b);
            }
        } else if (f->type >= 0x40 && f->type <= 0x43) { r16(b); f->m = rmatrix(b); f->m2 = morph ? rmatrix(b) : f->m; f->col = f->col2 = (Col){255, 0, 255, 255}; f->type = 0; }
        else die("unknown fill style");
    }
    return base;
}
static int rlines(Bits *b, Shape *sh, int ver, int morph) {
    int n = r8(b); if (n == 0xFF && (ver >= 2 || morph)) n = r16(b);
    int base = sh->nl;
    for (int i = 0; i < n; i++) {
        if (sh->nl == sh->cl) { sh->cl = sh->cl ? sh->cl * 2 : 8; sh->l = xrealloc(sh->l, sizeof(Line) * (size_t)sh->cl); }
        Line *l = &sh->l[sh->nl++];
        l->w = r16(b); l->w2 = morph ? r16(b) : l->w;
        l->col = rcol(b, ver >= 3 || morph); l->col2 = morph ? rcol(b, 1) : l->col;
    }
    return base;
}
static Seg *addseg(Shape *sh) { if (sh->ns == sh->cs) { sh->cs = sh->cs ? sh->cs * 2 : 32; sh->s = xrealloc(sh->s, sizeof(Seg) * (size_t)sh->cs); } Seg *s = &sh->s[sh->ns++]; memset(s, 0, sizeof *s); return s; }
/* the shape records. ver: 1..3 (4 never appears); with styles: new styles may follow. Glyphs: no style arrays (fill 1 = the text colour). */
typedef struct { int move; double x, y; int curve; double cx, cy, ax, ay; int sc, f0, f1, ln; } Rec;   /* sc: style change; f/ln -1 = unchanged */
static Rec *rrecs(Bits *b, Shape *sh, int ver, int morph, int with_styles, int *nrec) {
    int nfb = (int)ub(b, 4), nlb = (int)ub(b, 4), fbase = 0, lbase = 0, cap = 64, n = 0;
    Rec *r = xcalloc((size_t)cap, sizeof(Rec));
    for (;;) {
        if (n + 1 >= cap) { cap *= 2; r = xrealloc(r, sizeof(Rec) * (size_t)cap); }
        Rec *e = &r[n]; memset(e, 0, sizeof *e); e->f0 = e->f1 = e->ln = -1;
        if (ub(b, 1)) {                       /* an edge */
            if (ub(b, 1)) { int nb = (int)ub(b, 4) + 2; double dx = 0, dy = 0;
                if (ub(b, 1)) { dx = sb(b, nb); dy = sb(b, nb); } else if (ub(b, 1)) dy = sb(b, nb); else dx = sb(b, nb);
                e->ax = dx; e->ay = dy;
            } else { int nb = (int)ub(b, 4) + 2; e->curve = 1; e->cx = sb(b, nb); e->cy = sb(b, nb); e->ax = sb(b, nb); e->ay = sb(b, nb); }
            n++; continue;
        }
        int ns = (int)ub(b, 1), hl = (int)ub(b, 1), h1 = (int)ub(b, 1), h0 = (int)ub(b, 1), mv = (int)ub(b, 1);
        if (!ns && !hl && !h1 && !h0 && !mv) break;
        e->sc = 1;
        if (mv) { int nb = (int)ub(b, 5); e->move = 1; e->x = sb(b, nb); e->y = sb(b, nb); }
        if (h0) { int v = (int)ub(b, nfb); e->f0 = v ? fbase + v - 1 : -2; }
        if (h1) { int v = (int)ub(b, nfb); e->f1 = v ? fbase + v - 1 : -2; }
        if (hl) { int v = (int)ub(b, nlb); e->ln = v ? lbase + v - 1 : -2; }
        if (ns && with_styles && ver >= 2) { fbase = rfills(b, sh, ver, morph); lbase = rlines(b, sh, ver, morph); nfb = (int)ub(b, 4); nlb = (int)ub(b, 4); }
        n++;
    }
    balign(b);
    *nrec = n; return r;
}
/* records -> segments (with the morph's end records walked in step: same edges in the same order; a move in the start has its move in the end) */
static void build(Shape *sh, Rec *r, int n, Rec *e, int ne) {
    double x = 0, y = 0, ex = 0, ey = 0; int f0 = -2, f1 = -2, ln = -2, j = 0;
    for (int i = 0; i < n; i++) {
        Rec *a = &r[i];
        if (a->sc) {
            if (a->f0 != -1) f0 = a->f0;
            if (a->f1 != -1) f1 = a->f1;
            if (a->ln != -1) ln = a->ln;
            if (a->move) {
                x = a->x; y = a->y;
                if (e) { while (j < ne && !e[j].move) j++; if (j < ne) { ex = e[j].x; ey = e[j].y; j++; } }
                else { ex = x; ey = y; }
            }
            continue;
        }
        Rec *b = NULL;
        if (e) { while (j < ne && e[j].sc) { if (e[j].move) { ex = e[j].x; ey = e[j].y; } j++; } if (j < ne) b = &e[j++]; }
        Seg *s = addseg(sh);
        s->f0 = f0; s->f1 = f1; s->ln = ln;
        s->x0 = x; s->y0 = y;
        if (a->curve) { s->cx = x + a->cx; s->cy = y + a->cy; x = s->cx + a->ax; y = s->cy + a->ay; }
        else { s->cx = x + a->ax / 2; s->cy = y + a->ay / 2; x += a->ax; y += a->ay; }
        s->x1 = x; s->y1 = y; s->curve = a->curve;
        s->ex0 = ex; s->ey0 = ey;
        if (b) {
            if (b->curve) { s->ecx = ex + b->cx; s->ecy = ey + b->cy; ex = s->ecx + b->ax; ey = s->ecy + b->ay; s->curve = 1; }
            else { s->ecx = ex + b->ax / 2; s->ecy = ey + b->ay / 2; ex += b->ax; ey += b->ay; }
        } else { s->ecx = s->cx; s->ecy = s->cy; ex = x; ey = y; }
        s->ex1 = ex; s->ey1 = ey;
        if (b && b->curve && !a->curve) s->curve = 1;
    }
}

/* ---- characters ---- */
enum { C_NONE, C_SHAPE, C_SPRITE, C_TEXT, C_FONT };
typedef struct { int nframes; size_t *fstart; size_t *fend; char **labels; } Tl;    /* the tag bytes of each frame (between ShowFrames) */
typedef struct { int font; Col col; double x, y, h; int ng; int *glyph; double *adv; } TRec;
typedef struct { int type; Shape sh; Tl tl; Mat tm; TRec *tr; int ntr; Shape *glyphs; int nglyph; } Char;
static Char *g_ch; static int g_nch;
static const u8 *g_swf; static size_t g_len;
static Char *chr(int id) { if (id >= g_nch) { int n = id + 64; g_ch = xrealloc(g_ch, sizeof(Char) * (size_t)n); memset(g_ch + g_nch, 0, sizeof(Char) * (size_t)(n - g_nch)); g_nch = n; } return &g_ch[id]; }

static void tl_scan(Tl *t, size_t p, size_t end) {
    int cap = 64; t->fstart = xcalloc((size_t)cap, sizeof(size_t)); t->fend = xcalloc((size_t)cap, sizeof(size_t)); t->labels = xcalloc((size_t)cap, sizeof(char *));
    size_t fs = p; t->nframes = 0;
    while (p + 2 <= end) {
        u16 h = (u16)(g_swf[p] | (g_swf[p + 1] << 8)); int ty = h >> 6; u32 l = h & 63; size_t q = p + 2;
        if (l == 63) { l = (u32)(g_swf[q] | (g_swf[q + 1] << 8) | (g_swf[q + 2] << 16) | ((u32)g_swf[q + 3] << 24)); q += 4; }
        if (ty == 0) break;
        if (ty == 1) {
            if (t->nframes + 2 >= cap) {
                int oc = cap; cap *= 2;
                t->fstart = xrealloc(t->fstart, sizeof(size_t) * (size_t)cap); t->fend = xrealloc(t->fend, sizeof(size_t) * (size_t)cap);
                t->labels = xrealloc(t->labels, sizeof(char *) * (size_t)cap); memset(t->labels + oc, 0, sizeof(char *) * (size_t)(cap - oc));
            }
            t->fstart[t->nframes] = fs; t->fend[t->nframes] = q + l; t->nframes++; fs = q + l;     /* the frame's label (tag 43, before its ShowFrame) stays */
        }
        if (ty == 43 && t->nframes + 1 < cap) t->labels[t->nframes] = (char *)(g_swf + q);
        p = q + l;
    }
}
static void define(int ty, Bits *b, size_t end) {
    if (ty == 2 || ty == 22 || ty == 32) {
        int ver = ty == 2 ? 1 : ty == 22 ? 2 : 3;
        Char *c = chr(r16(b)); c->type = C_SHAPE;
        b->bit = 0; { int nb = (int)ub(b, 5); ub(b, nb * 4); balign(b); }
        rfills(b, &c->sh, ver, 0); rlines(b, &c->sh, ver, 0);
        int n; Rec *r = rrecs(b, &c->sh, ver, 0, 1, &n); build(&c->sh, r, n, NULL, 0); free(r);
    } else if (ty == 46) {
        Char *c = chr(r16(b)); c->type = C_SHAPE; c->sh.morph = 1;
        for (int k = 0; k < 2; k++) { int nb = (int)ub(b, 5); ub(b, nb * 4); balign(b); }
        u32 off = r32(b); size_t endpos = b->pos + off;
        rfills(b, &c->sh, 3, 1); rlines(b, &c->sh, 3, 1);
        int n, ne; Rec *r = rrecs(b, &c->sh, 3, 1, 1, &n);
        Bits e = {b->d, end, endpos, 0};
        Rec *er = rrecs(&e, &c->sh, 3, 1, 0, &ne);
        build(&c->sh, r, n, er, ne); free(r); free(er);
    } else if (ty == 39) {
        Char *c = chr(r16(b)); c->type = C_SPRITE; r16(b);
        tl_scan(&c->tl, b->pos, end);
    } else if (ty == 48) {
        Char *c = chr(r16(b)); c->type = C_FONT;
        u8 fl = r8(b); r8(b); int nl = r8(b); b->pos += (size_t)nl;
        int ng = r16(b); size_t tab = b->pos; int wide = (fl & 8) != 0;
        c->nglyph = ng; c->glyphs = xcalloc((size_t)(ng ? ng : 1), sizeof(Shape));
        for (int i = 0; i < ng; i++) {
            size_t o = wide ? (size_t)(g_swf[tab + 4 * i] | (g_swf[tab + 4 * i + 1] << 8) | (g_swf[tab + 4 * i + 2] << 16) | ((u32)g_swf[tab + 4 * i + 3] << 24))
                            : (size_t)(g_swf[tab + 2 * i] | (g_swf[tab + 2 * i + 1] << 8));
            Bits g = {b->d, end, tab + o, 0};
            Shape *s = &c->glyphs[i];
            s->nf = 1; s->cf = 1; s->f = xcalloc(1, sizeof(Fill)); s->f[0].type = 0; s->f[0].col = s->f[0].col2 = (Col){255, 255, 255, 255}; s->f[0].m = s->f[0].m2 = IDM;
            int n; Rec *r = rrecs(&g, s, 1, 0, 0, &n);
            for (int k = 0; k < n; k++) { if (r[k].f0 == -1 && r[k].f1 == -1) continue; }
            build(s, r, n, NULL, 0); free(r);
        }
    } else if (ty == 11 || ty == 33) {
        Char *c = chr(r16(b)); c->type = C_TEXT;
        { int nb = (int)ub(b, 5); ub(b, nb * 4); balign(b); }
        c->tm = rmatrix(b);
        int gb = r8(b), ab = r8(b), font = 0; double h = 0, x = 0, y = 0; Col col = {0, 0, 0, 255};
        for (;;) {
            balign(b);
            u8 f = r8(b); if (f == 0) break;
            if (f & 8) font = r16(b);
            if (f & 4) col = rcol(b, ty == 33);
            if (f & 1) x = (int16_t)r16(b);
            if (f & 2) y = (int16_t)r16(b);
            if (f & 8) h = r16(b);
            int ng = r8(b);
            c->tr = xrealloc(c->tr, sizeof(TRec) * (size_t)(c->ntr + 1)); TRec *t = &c->tr[c->ntr++];
            t->font = font; t->col = col; t->x = x; t->y = y; t->h = h; t->ng = ng; t->glyph = xcalloc((size_t)(ng ? ng : 1), sizeof(int)); t->adv = xcalloc((size_t)(ng ? ng : 1), sizeof(double));
            for (int i = 0; i < ng; i++) { t->glyph[i] = (int)ub(b, gb); t->adv[i] = sb(b, ab); x += t->adv[i]; }
        }
    }
}

/* ---- the canvas and the rasterizer ---- */
static int W, H; static double g_scale;               /* pixels per twip */
static float *g_rgb;                                  /* W*H*3, 0..1 */
static float *g_acc; static int g_x0, g_y0, g_x1, g_y1;   /* the accumulation buffer, (W+2) per row, and its dirty box */
static float *g_mask;                                 /* the current clip mask (NULL: none), W*H */
static void acc_reset_box(void) { g_x0 = W; g_y0 = H; g_x1 = -1; g_y1 = -1; }
static void acc_line_in(double x0, double y0, double x1, double y1);
static void acc_line(double x0, double y0, double x1, double y1) {   /* split where the line crosses the left or right side, then clamp: exact coverage */
    double xs[2] = {0, (double)W};
    for (int k = 0; k < 2; k++) {
        double e = xs[k];
        if ((x0 < e && x1 > e) || (x0 > e && x1 < e)) {
            double t = (e - x0) / (x1 - x0), ym = y0 + (y1 - y0) * t;
            acc_line(x0, y0, e, ym); acc_line(e, ym, x1, y1); return;
        }
    }
    acc_line_in(x0, y0, x1, y1);
}
static void acc_line_in(double x0, double y0, double x1, double y1) {
    if (fabs(y0 - y1) < 1e-9) return;
    double dir = 1;
    if (y0 > y1) { double t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
    if (y1 <= 0 || y0 >= H) return;
    if (x0 < 0) x0 = 0;
    if (x1 < 0) x1 = 0;
    if (x0 > W) x0 = W;
    if (x1 > W) x1 = W;     /* wholly outside after the split: clamped to the side (the area still counts from the row's start) */
    double dxdy = (x1 - x0) / (y1 - y0), x = x0;
    if (y0 < 0) { x -= y0 * dxdy; y0 = 0; }
    int ys = (int)y0, ye = (int)ceil(y1); if (ye > H) ye = H;
    if (ys < g_y0) g_y0 = ys; if (ye - 1 > g_y1) g_y1 = ye - 1;
    for (int yy = ys; yy < ye; yy++) {
        float *row = g_acc + (size_t)yy * (size_t)(W + 2);
        double dy = fmin(yy + 1.0, y1) - fmax((double)yy, y0), xn = x + dxdy * dy, d = dy * dir;
        double a = x < xn ? x : xn, bb = x < xn ? xn : x;
        double af = floor(a); int ai = (int)af; double bc = ceil(bb); int bi = (int)bc;
        if (ai < g_x0) g_x0 = ai; if (bi + 1 > g_x1) g_x1 = bi + 1;
        if (bi <= ai + 1) {
            double xm = 0.5 * (x + xn) - af;
            row[ai] += (float)(d - d * xm); row[ai + 1] += (float)(d * xm);
        } else {
            double s = 1.0 / (bb - a), a0f = a - af, a0 = 0.5 * s * (1 - a0f) * (1 - a0f), b1f = bb - bc + 1, am = 0.5 * s * b1f * b1f;
            row[ai] += (float)(d * a0);
            if (bi == ai + 2) row[ai + 1] += (float)(d * (1 - a0 - am));
            else {
                double a1 = s * (1.5 - a0f);
                row[ai + 1] += (float)(d * (a1 - a0));
                for (int xi = ai + 2; xi < bi - 1; xi++) row[xi] += (float)(d * s);
                double a2 = a1 + (bi - ai - 3) * s;
                row[bi - 1] += (float)(d * (1 - a2 - am));
            }
            row[bi] += (float)(d * am);
        }
        x = xn;
    }
}
/* a quadratic from twips through the matrix into pixels, flattened */
static void acc_quad(Mat m, double x0, double y0, double cx, double cy, double x1, double y1, int curve) {
    double px0 = (m.a * x0 + m.c * y0 + m.tx) * g_scale, py0 = (m.b * x0 + m.d * y0 + m.ty) * g_scale;
    double px1 = (m.a * x1 + m.c * y1 + m.tx) * g_scale, py1 = (m.b * x1 + m.d * y1 + m.ty) * g_scale;
    if (!curve) { acc_line(px0, py0, px1, py1); return; }
    double pcx = (m.a * cx + m.c * cy + m.tx) * g_scale, pcy = (m.b * cx + m.d * cy + m.ty) * g_scale;
    double dd = hypot(px0 - 2 * pcx + px1, py0 - 2 * pcy + py1);
    int n = (int)ceil(sqrt(dd / 0.3)); if (n < 1) n = 1; if (n > 64) n = 64;
    double lx = px0, ly = py0;
    for (int i = 1; i <= n; i++) {
        double t = (double)i / n, u = 1 - t, nx = u * u * px0 + 2 * u * t * pcx + t * t * px1, ny = u * u * py0 + 2 * u * t * pcy + t * t * py1;
        acc_line(lx, ly, nx, ny); lx = nx; ly = ny;
    }
}
/* the fill's paint: a solid colour or a gradient (pixel -> gradient space through the inverse of the gradient's matrix) */
typedef struct { int type; Col col; Col lut[256]; double ia, ib, ic, id, itx, ity; } Paint;
static void paint_init(Paint *p, const Fill *f, double r, Mat m, Cx cx) {
    p->type = f->type;
    if (f->type == 0) { p->col = capply(cx, clerp(f->col, f->col2, r)); return; }
    Mat gm = f->m; if (r > 0) { gm.a += (f->m2.a - f->m.a) * r; gm.b += (f->m2.b - f->m.b) * r; gm.c += (f->m2.c - f->m.c) * r; gm.d += (f->m2.d - f->m.d) * r; gm.tx += (f->m2.tx - f->m.tx) * r; gm.ty += (f->m2.ty - f->m.ty) * r; }
    Mat t = mmul(m, gm); t.a *= g_scale; t.b *= g_scale; t.c *= g_scale; t.d *= g_scale; t.tx *= g_scale; t.ty *= g_scale;
    double det = t.a * t.d - t.b * t.c; if (fabs(det) < 1e-12) det = 1e-12;
    p->ia = t.d / det; p->ib = -t.b / det; p->ic = -t.c / det; p->id = t.a / det;
    p->itx = -(p->ia * t.tx + p->ic * t.ty); p->ity = -(p->ib * t.tx + p->id * t.ty);
    int ng = f->ng < 1 ? 1 : f->ng;
    Col st[16]; double ra[16];
    for (int k = 0; k < ng; k++) { st[k] = capply(cx, clerp(f->gc[k], f->gc2[k], r)); ra[k] = f->rat[k] + (f->rat2[k] - f->rat[k]) * r; }
    for (int i = 0; i < 256; i++) {
        if (i <= ra[0]) p->lut[i] = st[0];
        else if (i >= ra[ng - 1]) p->lut[i] = st[ng - 1];
        else for (int k = 1; k < ng; k++) if (i <= ra[k]) { double w = ra[k] - ra[k - 1]; p->lut[i] = clerp(st[k - 1], st[k], w > 0 ? (i - ra[k - 1]) / w : 1); break; }
    }
}
static inline Col paint_at(const Paint *p, int x, int y) {
    if (p->type == 0) return p->col;
    double px = x + 0.5, py = y + 0.5, gx = p->ia * px + p->ic * py + p->itx, gy = p->ib * px + p->id * py + p->ity, t;
    if (p->type == 0x10) t = (gx + 16384) / 32768; else t = sqrt(gx * gx + gy * gy) / 16384;
    int i = (int)(t * 255 + 0.5); if (i < 0) i = 0; if (i > 255) i = 255;
    return p->lut[i];
}
/* resolve the accumulation buffer: paint (into the canvas, or into a mask buffer) and clear it */
static void acc_flush(const Paint *p, float *mask_out) {
    if (g_y1 < g_y0) return;
    int x0 = g_x0 < 0 ? 0 : g_x0, x1 = g_x1 > W + 1 ? W + 1 : g_x1;
    for (int y = g_y0; y <= g_y1; y++) {
        float *row = g_acc + (size_t)y * (size_t)(W + 2), s = 0;
        for (int x = 0; x < x0; x++) s += row[x];
        for (int x = x0; x <= x1 && x < W + 2; x++) {
            s += row[x]; row[x] = 0;
            if (x >= W) continue;
            float cov = fabsf(s); if (cov > 1) cov = 1;
            if (cov < 1e-4f) continue;
            if (mask_out) { float *mo = &mask_out[(size_t)y * W + x]; *mo = *mo + cov - *mo * cov; continue; }
            if (g_mask) cov *= g_mask[(size_t)y * W + x];
            Col c = paint_at(p, x, y);
            float a = cov * (float)(c.a / 255.0);
            if (a <= 0) continue;
            float *d = &g_rgb[((size_t)y * W + x) * 3];
            d[0] += ((float)(c.r / 255.0) - d[0]) * a; d[1] += ((float)(c.g / 255.0) - d[1]) * a; d[2] += ((float)(c.b / 255.0) - d[2]) * a;
        }
    }
    acc_reset_box();
}
/* an outline: per segment a quad and a disc at each end (round joins and caps), all wound the same way */
static void acc_disc(double cx, double cy, double r) {
    int n = (int)(r * 1.5) + 8; if (n > 48) n = 48;
    for (int i = 0; i < n; i++) {
        double a0 = 2 * M_PI * i / n, a1 = 2 * M_PI * (i + 1) / n;
        acc_line(cx + r * cos(a1), cy + r * sin(a1), cx + r * cos(a0), cy + r * sin(a0));   /* wound as acc_thick's quads (opposite windings cancelled: dotted outlines) */
    }
}
static void acc_thick(double x0, double y0, double x1, double y1, double hw) {
    double dx = x1 - x0, dy = y1 - y0, l = hypot(dx, dy);
    if (l < 1e-9) return;
    double nx = -dy / l * hw, ny = dx / l * hw;
    acc_line(x0 + nx, y0 + ny, x1 + nx, y1 + ny); acc_line(x1 + nx, y1 + ny, x1 - nx, y1 - ny);
    acc_line(x1 - nx, y1 - ny, x0 - nx, y0 - ny); acc_line(x0 - nx, y0 - ny, x0 + nx, y0 + ny);
}
static void stroke_seg(Mat m, const Seg *s, double r, double hw) {
    double x0 = s->x0 + (s->ex0 - s->x0) * r, y0 = s->y0 + (s->ey0 - s->y0) * r, cx = s->cx + (s->ecx - s->cx) * r, cy = s->cy + (s->ecy - s->cy) * r;
    double x1 = s->x1 + (s->ex1 - s->x1) * r, y1 = s->y1 + (s->ey1 - s->y1) * r;
    double px[65], py[65]; int n = 1;
    px[0] = (m.a * x0 + m.c * y0 + m.tx) * g_scale; py[0] = (m.b * x0 + m.d * y0 + m.ty) * g_scale;
    double pcx = (m.a * cx + m.c * cy + m.tx) * g_scale, pcy = (m.b * cx + m.d * cy + m.ty) * g_scale;
    double qx = (m.a * x1 + m.c * y1 + m.tx) * g_scale, qy = (m.b * x1 + m.d * y1 + m.ty) * g_scale;
    int k = 1;
    if (s->curve) { double dd = hypot(px[0] - 2 * pcx + qx, py[0] - 2 * pcy + qy); k = (int)ceil(sqrt(dd / 0.3)); if (k < 1) k = 1; if (k > 64) k = 64; }
    for (int i = 1; i <= k; i++) { double t = (double)i / k, u = 1 - t; px[n] = u * u * px[0] + 2 * u * t * pcx + t * t * qx; py[n] = u * u * py[0] + 2 * u * t * pcy + t * t * qy; n++; }
    for (int i = 0; i + 1 < n; i++) acc_thick(px[i], py[i], px[i + 1], py[i + 1], hw);
    for (int i = 0; i < n; i++) acc_disc(px[i], py[i], hw);
}
static void draw_shape(const Shape *sh, Mat m, Cx cx, double r, float *mask_out) {
    for (int f = 0; f < sh->nf; f++) {
        int any = 0;
        for (int i = 0; i < sh->ns; i++) {
            const Seg *s = &sh->s[i];
            if (s->f1 != f && s->f0 != f) continue;
            if (s->f1 == f && s->f0 == f) continue;          /* the same fill on both sides: no edge */
            double x0 = s->x0 + (s->ex0 - s->x0) * r, y0 = s->y0 + (s->ey0 - s->y0) * r, ccx = s->cx + (s->ecx - s->cx) * r, ccy = s->cy + (s->ecy - s->cy) * r;
            double x1 = s->x1 + (s->ex1 - s->x1) * r, y1 = s->y1 + (s->ey1 - s->y1) * r;
            if (s->f1 == f) acc_quad(m, x0, y0, ccx, ccy, x1, y1, s->curve); else acc_quad(m, x1, y1, ccx, ccy, x0, y0, s->curve);
            any = 1;
        }
        if (!any) continue;
        Paint p; paint_init(&p, &sh->f[f], r, m, cx);
        acc_flush(&p, mask_out);
    }
    if (mask_out) return;                                  /* a clip layer: its fills only */
    double sc = sqrt(fabs(m.a * m.d - m.b * m.c));
    for (int l = 0; l < sh->nl; l++) {
        int any = 0;
        double w = (sh->l[l].w + (sh->l[l].w2 - sh->l[l].w) * r) * sc * g_scale; if (w < 1) w = 1;
        for (int i = 0; i < sh->ns; i++) if (sh->s[i].ln == l) { stroke_seg(m, &sh->s[i], r, w / 2); any = 1; }
        if (!any) continue;
        Paint p; Fill tmp; memset(&tmp, 0, sizeof tmp); tmp.col = sh->l[l].col; tmp.col2 = sh->l[l].col2;
        paint_init(&p, &tmp, r, m, cx);
        acc_flush(&p, NULL);
    }
}
static void draw_text(const Char *c, Mat m, Cx cx, float *mask_out) {
    Mat tm = mmul(m, c->tm);
    for (int i = 0; i < c->ntr; i++) {
        const TRec *t = &c->tr[i];
        if (t->font >= g_nch || g_ch[t->font].type != C_FONT) continue;
        const Char *f = &g_ch[t->font]; double x = t->x;
        for (int k = 0; k < t->ng; k++) {
            int gi = t->glyph[k];
            if (gi >= 0 && gi < f->nglyph) {
                Mat gm = {t->h / 1024.0, 0, 0, t->h / 1024.0, x, t->y};
                Shape g = f->glyphs[gi]; Fill fl = g.f[0]; fl.col = fl.col2 = t->col; g.f = &fl;
                draw_shape(&g, mmul(tm, gm), cx, 0, mask_out);
            }
            x += t->adv[k];
        }
    }
}

/* ---- display lists and timelines ---- */
typedef struct Inst Inst;
typedef struct { int depth, id, clip; Mat m; Cx cx; double ratio; Inst *sprite; } Obj;
struct Inst { const Tl *tl; int frame, playing, born; Obj *o; int no, co; };
static int g_tick, g_done;
static Inst *inst_new(const Tl *tl) { Inst *s = xcalloc(1, sizeof(Inst)); s->tl = tl; s->frame = -1; s->playing = 1; s->born = g_tick; return s; }
static void inst_free(Inst *s);
static void obj_clear(Obj *o) { if (o->sprite) inst_free(o->sprite); o->sprite = NULL; }
static void inst_free(Inst *s) { for (int i = 0; i < s->no; i++) obj_clear(&s->o[i]); free(s->o); free(s); }
static Obj *obj_at(Inst *s, int depth, int make) {
    int i = 0; while (i < s->no && s->o[i].depth < depth) i++;
    if (i < s->no && s->o[i].depth == depth) return &s->o[i];
    if (!make) return NULL;
    if (s->no == s->co) { s->co = s->co ? s->co * 2 : 16; s->o = xrealloc(s->o, sizeof(Obj) * (size_t)s->co); }
    memmove(&s->o[i + 1], &s->o[i], sizeof(Obj) * (size_t)(s->no - i)); s->no++;
    memset(&s->o[i], 0, sizeof(Obj)); s->o[i].depth = depth; s->o[i].m = IDM; s->o[i].cx = IDC; s->o[i].id = -1;
    return &s->o[i];
}
static void obj_remove(Inst *s, int depth) {
    for (int i = 0; i < s->no; i++) if (s->o[i].depth == depth) { obj_clear(&s->o[i]); memmove(&s->o[i], &s->o[i + 1], sizeof(Obj) * (size_t)(s->no - i - 1)); s->no--; return; }
}
static void run_frame(Inst *s, int f);
static void place(Inst *s, Bits *b, int ty) {
    if (ty != 26) return;
    u8 fl = r8(b); int depth = r16(b);
    int has_char = fl & 2, move = fl & 1;
    Obj *o = obj_at(s, depth, 1);
    if (has_char) {
        int id = r16(b);
        if (!move || id != o->id) {
            obj_clear(o);
            if (!move) { o->m = IDM; o->cx = IDC; o->ratio = 0; o->clip = 0; }
            o->id = id;
            if (id < g_nch && g_ch[id].type == C_SPRITE) { o->sprite = inst_new(&g_ch[id].tl); run_frame(o->sprite, 0); }
        }
    }
    if (fl & 4) o->m = rmatrix(b);
    if (fl & 8) o->cx = rcx(b, 1);
    if (fl & 16) o->ratio = r16(b) / 65535.0;
    if (fl & 32) { while (r8(b)) {} }
    if (fl & 64) o->clip = r16(b);
}
static void actions(Inst *s, Bits *b, size_t end) {
    while (b->pos < end) {
        u8 a = r8(b); if (!a) break;
        u16 l = 0; if (a >= 0x80) l = r16(b);
        if (a == 0x06) s->playing = 1;
        else if (a == 0x07) s->playing = 0;
        else if (a == 0x83) { if (strstr((const char *)b->d + b->pos, "FSCommand:done")) g_done = 1; }
        else if (a != 0x00) fprintf(stderr, "swfrender: action 0x%02x not handled\n", a);
        b->pos += l;
    }
}
static void run_frame(Inst *s, int f) {       /* the frame's control tags: place, remove, actions */
    s->frame = f;
    if (f == 0) { while (s->no) obj_remove(s, s->o[0].depth); }
    size_t p = s->tl->fstart[f], end = s->tl->fend[f];
    while (p + 2 <= end) {
        u16 h = (u16)(g_swf[p] | (g_swf[p + 1] << 8)); int ty = h >> 6; u32 l = h & 63; size_t q = p + 2;
        if (l == 63) { l = (u32)(g_swf[q] | (g_swf[q + 1] << 8) | (g_swf[q + 2] << 16) | ((u32)g_swf[q + 3] << 24)); q += 4; }
        Bits b = {g_swf, q + l, q, 0};
        if (ty == 26) place(s, &b, ty);
        else if (ty == 28) obj_remove(s, r16(&b));
        else if (ty == 5) { r16(&b); obj_remove(s, r16(&b)); }
        else if (ty == 12) actions(s, &b, q + l);
        p = q + l;
    }
}
static void tick(Inst *s) {
    int born_now = s->born == g_tick;
    if (!born_now && s->playing && s->tl->nframes > 0) {
        int nf = s->frame + 1;
        if (nf >= s->tl->nframes) nf = 0;
        if (!(nf == 0 && s->tl->nframes == 1)) run_frame(s, nf);
    }
    for (int i = 0; i < s->no; i++) if (s->o[i].sprite && s->o[i].sprite->born != g_tick) tick(s->o[i].sprite);
}
static void render(Inst *s, Mat m, Cx cx, float *mask_out) {
    float *keep = g_mask; int clip_until = -1; float *own = NULL;
    for (int i = 0; i < s->no; i++) {
        Obj *o = &s->o[i];
        if (clip_until >= 0 && o->depth > clip_until) { g_mask = keep; clip_until = -1; }
        if (o->id < 0 || o->id >= g_nch) continue;
        Char *c = &g_ch[o->id];
        Mat om = mmul(m, o->m); Cx oc = cmul(cx, o->cx);
        if (o->clip && !mask_out) {             /* a clip layer: its coverage masks the layers up to its clip depth */
            if (!own) own = xcalloc((size_t)W * H, sizeof(float)); else memset(own, 0, sizeof(float) * (size_t)W * H);
            if (c->type == C_SHAPE) draw_shape(&c->sh, om, oc, o->ratio, own);
            else if (c->type == C_SPRITE && o->sprite) render(o->sprite, om, oc, own);
            else if (c->type == C_TEXT) draw_text(c, om, oc, own);
            if (keep) for (size_t k = 0; k < (size_t)W * H; k++) own[k] *= keep[k];
            g_mask = own; clip_until = o->clip;
            continue;
        }
        if (o->clip) continue;
        if (c->type == C_SHAPE) draw_shape(&c->sh, om, oc, o->ratio, mask_out);
        else if (c->type == C_SPRITE && o->sprite) render(o->sprite, om, oc, mask_out);
        else if (c->type == C_TEXT) draw_text(c, om, oc, mask_out);
    }
    g_mask = keep;
    free(own);
}

int main(int argc, char **argv) {
    const char *path = NULL; int from = 0, frames = -1, info = 0; W = 0; H = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &W, &H);
        else if (!strcmp(argv[i], "--from") && i + 1 < argc) from = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--info")) info = 1;
        else path = argv[i];
    }
    if (!path) die("usage: swfrender FILE.swf [--size WxH] [--from N] [--frames N] [--info]");
    FILE *f = fopen(path, "rb"); if (!f) die("cannot open the file");
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    u8 *d = xcalloc((size_t)n, 1); if (fread(d, 1, (size_t)n, f) != (size_t)n) die("read failed"); fclose(f);
    if (memcmp(d, "FWS", 3)) die("not an uncompressed SWF (decompress CWS first)");
    g_swf = d; g_len = (size_t)n;
    Bits b = {d, (size_t)n, 8, 0};
    int nb = (int)ub(&b, 5); int xmin = sb(&b, nb), xmax = sb(&b, nb), ymin = sb(&b, nb), ymax = sb(&b, nb); balign(&b);
    double rate = r16(&b) / 256.0; int count = r16(&b);
    double sw = (xmax - xmin) / 20.0, shh = (ymax - ymin) / 20.0;
    if (!W) { W = (int)sw; H = (int)shh; }
    g_scale = W / (sw * 20.0);
    Col bg = {255, 255, 255, 255};
    size_t p = b.pos;
    while (p + 2 <= (size_t)n) {                 /* the definitions (all up front in a SWF 7 file's tag order: a define precedes its first use) */
        u16 h = (u16)(d[p] | (d[p + 1] << 8)); int ty = h >> 6; u32 l = h & 63; size_t q = p + 2;
        if (l == 63) { l = (u32)(d[q] | (d[q + 1] << 8) | (d[q + 2] << 16) | ((u32)d[q + 3] << 24)); q += 4; }
        if (ty == 0) break;
        Bits t = {d, q + l, q, 0};
        if (ty == 9) bg = rcol(&t, 0);
        else define(ty, &t, q + l);
        p = q + l;
    }
    Tl main_tl; tl_scan(&main_tl, b.pos, (size_t)n);
    if (info) {
        fprintf(stderr, "%gx%g twips/20, %g fps, %d frames (header %d), %d character slots\n", sw, shh, rate, main_tl.nframes, count, g_nch);
        for (int i = 0; i < main_tl.nframes; i++) if (main_tl.labels[i]) fprintf(stderr, "  frame %d: %s\n", i, main_tl.labels[i]);
        return 0;
    }
    g_rgb = xcalloc((size_t)W * H * 3, sizeof(float));
    g_acc = xcalloc((size_t)(W + 2) * (H + 1), sizeof(float)); acc_reset_box();
    u8 *out = xcalloc((size_t)W * H * 3, 1);
    Inst *root = inst_new(&main_tl);
    g_tick = 0; run_frame(root, 0);
    int written = 0;
    for (int fr = 0; fr < main_tl.nframes; fr++) {
        if (fr > 0) { g_tick++; tick(root); }
        if (fr < from) continue;
        if (frames >= 0 && written >= frames) break;
        for (size_t k = 0; k < (size_t)W * H; k++) { g_rgb[3 * k] = (float)(bg.r / 255); g_rgb[3 * k + 1] = (float)(bg.g / 255); g_rgb[3 * k + 2] = (float)(bg.b / 255); }
        render(root, IDM, IDC, NULL);
        for (size_t k = 0; k < (size_t)W * H * 3; k++) { float v = g_rgb[k] * 255 + 0.5f; out[k] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
        if (fwrite(out, 1, (size_t)W * H * 3, stdout) != (size_t)W * H * 3) die("write failed");
        written++;
        if (g_done && root->frame == main_tl.nframes - 1) break;
    }
    fprintf(stderr, "swfrender: %d frames of %dx%d at %g fps%s\n", written, W, H, rate, g_done ? " (FSCommand:done)" : "");
    return 0;
}
