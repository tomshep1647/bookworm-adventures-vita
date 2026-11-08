/* font.c - see font.h and docs/fonts.md */
#include "font.h"
#include "fs.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- values of the descriptor language: integers, strings ('c' or "ab"), and lists of values ---- */
typedef struct Val { int type; long i; char *s; struct Val *items; int n; } Val;
enum { V_INT, V_STR, V_LIST, V_NAME };

typedef struct { char name[48]; Val v; } Def;
typedef struct {
    const char *p, *end;
    int line;
    Def defs[64]; int ndefs;
    char err[300];
} P;

static void val_free(Val *v) {
    if (v->type == V_LIST) { for (int i = 0; i < v->n; i++) val_free(&v->items[i]); free(v->items); }
    free(v->s);
    memset(v, 0, sizeof *v);
}

static void skip_ws(P *p) {
    for (;;) {
        while (p->p < p->end && isspace((unsigned char)*p->p)) { if (*p->p == '\n') p->line++; p->p++; }
        if (p->p + 1 < p->end && p->p[0] == '/' && p->p[1] == '/') {   /* not used by these files; harmless */
            while (p->p < p->end && *p->p != '\n') p->p++;
            continue;
        }
        return;
    }
}

static int fail(P *p, const char *msg) {
    if (!p->err[0]) snprintf(p->err, sizeof p->err, "line %d: %.250s", p->line, msg);
    return -1;
}

static int parse_val(P *p, Val *v) {
    memset(v, 0, sizeof *v);
    skip_ws(p);
    if (p->p >= p->end) return fail(p, "unexpected end of file");
    char c = *p->p;
    if (c == '(') {
        p->p++;
        v->type = V_LIST;
        int cap = 0;
        for (;;) {
            skip_ws(p);
            if (p->p < p->end && *p->p == ')') { p->p++; return 0; }
            if (v->n == cap) {
                cap = cap ? cap * 2 : 16;
                Val *ni = (Val *)realloc(v->items, sizeof *ni * (size_t)cap);
                if (!ni) { val_free(v); return fail(p, "out of memory"); }
                v->items = ni;
            }
            if (parse_val(p, &v->items[v->n]) != 0) { val_free(v); return -1; }   /* the failed item freed itself */
            v->n++;
            skip_ws(p);
            if (p->p < p->end && *p->p == ',') p->p++;
            else if (p->p < p->end && *p->p == ')') { p->p++; return 0; }
            else { val_free(v); return fail(p, "expected ',' or ')' in list"); }
        }
    }
    if (c == '\'' || c == '"') {
        /* a backslash takes the next character literally: BlambotPro10.txt's KerningPairs has "\"," (the pair '"' ','),
         * and every pair is exactly two characters */
        const char *s = ++p->p;
        size_t n = 0;
        while (p->p < p->end && *p->p != c) { if (*p->p == '\\' && p->p + 1 < p->end) p->p++; p->p++; n++; }
        if (p->p >= p->end) return fail(p, "unterminated string");
        v->type = V_STR;
        v->s = (char *)malloc(n + 1);
        if (!v->s) return fail(p, "out of memory");
        for (size_t k = 0; s < p->p; s++) { if (*s == '\\' && s + 1 < p->p) s++; v->s[k++] = *s; }
        v->s[n] = 0; v->n = (int)n;
        p->p++;
        return 0;
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        char *e;
        v->type = V_INT;
        v->i = strtol(p->p, &e, 10);
        if (e == p->p) return fail(p, "bad number");
        p->p = e;
        return 0;
    }
    if (isalpha((unsigned char)c) || c == '_') {
        const char *s = p->p;
        while (p->p < p->end && (isalnum((unsigned char)*p->p) || *p->p == '_')) p->p++;
        size_t n = (size_t)(p->p - s);
        v->type = V_NAME;
        v->s = (char *)malloc(n + 1);
        if (!v->s) return fail(p, "out of memory");
        memcpy(v->s, s, n); v->s[n] = 0;
        return 0;
    }
    return fail(p, "unexpected character");
}

/* a name refers to a Define; anything else is a literal */
static const Val *resolve(P *p, const Val *v) {
    if (v->type != V_NAME) return v;
    for (int i = 0; i < p->ndefs; i++) if (strcmp(p->defs[i].name, v->s) == 0) return &p->defs[i].v;
    return NULL;
}

static FontLayer *find_layer(Font *f, P *p, const Val *name) {
    if (!name || name->type != V_NAME) { fail(p, "expected a layer name"); return NULL; }
    for (int i = 0; i < f->nlayers; i++) if (strcmp(f->layer[i].name, name->s) == 0) return &f->layer[i];
    fail(p, "unknown layer");
    return NULL;
}

static int need_list(P *p, const Val *v, int n, const char *what) {
    if (!v || v->type != V_LIST) return fail(p, what);
    if (n >= 0 && v->n != n) return fail(p, "list lengths differ");
    return 0;
}
/* a char list holds one-character strings */
static int char_of(P *p, const Val *v, unsigned char *out) {
    if (v->type != V_STR || v->n != 1) return fail(p, "char list entries must be one character");
    *out = (unsigned char)v->s[0];
    return 0;
}

static int cmp_kern(const void *a, const void *b) {
    const FontKern *x = (const FontKern *)a, *y = (const FontKern *)b;
    return x->first != y->first ? x->first - y->first : x->second - y->second;
}

/* one command with its (already parsed) arguments */
static int command(Font *f, P *p, const char *cmd, Val *a, int na, const char *dir) {
    const Val *r[8] = {0};
    for (int i = 0; i < na && i < 8; i++) r[i] = resolve(p, &a[i]);
    if (strcmp(cmd, "CreateLayer") == 0) {
        if (na != 1 || a[0].type != V_NAME) return fail(p, "CreateLayer NAME");
        if (f->nlayers == FONT_MAX_LAYERS) return fail(p, "too many layers");
        FontLayer *L = &f->layer[f->nlayers++];
        snprintf(L->name, sizeof L->name, "%s", a[0].s);
        return 0;
    }
    if (strcmp(cmd, "SetDefaultPointSize") == 0) {
        if (na != 1 || !r[0] || r[0]->type != V_INT) return fail(p, "SetDefaultPointSize N");
        f->point_size = (int)r[0]->i;
        return 0;
    }
    if (na < 2) return fail(p, "missing arguments");
    FontLayer *L = find_layer(f, p, &a[0]);
    if (!L) return -1;
    if (strcmp(cmd, "LayerSetImage") == 0) {
        if (!r[1] || r[1]->type != V_STR) return fail(p, "LayerSetImage LAYER 'file'");
        char path[600], err[400];
        snprintf(path, sizeof path, "%s%s", dir, r[1]->s);
        img_free(&L->img);
        if (img_load(&L->img, path, err, sizeof err, NULL, 0) != 0) return fail(p, err);
        return 0;
    }
    int *intfield = strcmp(cmd, "LayerSetAscent") == 0 ? &L->ascent
                  : strcmp(cmd, "LayerSetAscentPadding") == 0 ? &L->ascent_padding
                  : strcmp(cmd, "LayerSetLineSpacingOffset") == 0 ? &L->line_spacing_offset
                  : strcmp(cmd, "LayerSetPointSize") == 0 ? &L->point_size : NULL;
    if (intfield) {
        if (!r[1] || r[1]->type != V_INT) return fail(p, "expected a number");
        *intfield = (int)r[1]->i;
        return 0;
    }
    if (na != 3) return fail(p, "expected LAYER LIST LIST");
    if (need_list(p, r[1], -1, "expected a list") || need_list(p, r[2], r[1]->n, "expected a list")) return -1;
    if (strcmp(cmd, "LayerSetKerningPairs") == 0) {
        FontKern *k = (FontKern *)realloc(L->kern, sizeof *k * (size_t)(L->nkern + r[1]->n));
        if (!k) return fail(p, "out of memory");
        L->kern = k;
        for (int i = 0; i < r[1]->n; i++) {
            const Val *pair = &r[1]->items[i], *val = &r[2]->items[i];
            if (pair->type != V_STR || pair->n != 2 || val->type != V_INT) return fail(p, "kerning pairs are \"ab\" + number");
            k[L->nkern].first = (unsigned char)pair->s[0];
            k[L->nkern].second = (unsigned char)pair->s[1];
            k[L->nkern].value = (signed char)val->i;
            L->nkern++;
        }
        qsort(L->kern, (size_t)L->nkern, sizeof *L->kern, cmp_kern);
        return 0;
    }
    for (int i = 0; i < r[1]->n; i++) {
        unsigned char ch;
        if (char_of(p, &r[1]->items[i], &ch)) return -1;
        FontGlyph *g = &L->g[ch];
        const Val *v = &r[2]->items[i];
        if (strcmp(cmd, "LayerSetCharWidths") == 0) {
            if (v->type != V_INT) return fail(p, "widths are numbers");
            g->width = (short)v->i;
        } else if (strcmp(cmd, "LayerSetImageMap") == 0) {
            if (v->type != V_LIST || v->n != 4) return fail(p, "rects are (x, y, w, h)");
            g->x = (short)v->items[0].i; g->y = (short)v->items[1].i;
            g->w = (short)v->items[2].i; g->h = (short)v->items[3].i;
            g->mapped = 1;
            if (g->h > L->height) L->height = g->h;     /* TODO(verify): height = tallest glyph rect, see docs/fonts.md */
        } else if (strcmp(cmd, "LayerSetCharOffsets") == 0) {
            if (v->type != V_LIST || v->n != 2) return fail(p, "offsets are (x, y)");
            g->ox = (short)v->items[0].i; g->oy = (short)v->items[1].i;
        } else {
            return fail(p, "unknown command");
        }
    }
    return 0;
}

int font_load(Font *f, const char *rel) {
    memset(f, 0, sizeof *f);
    snprintf(f->path, sizeof f->path, "%s", rel);
    size_t len = 0;
    unsigned char *buf = fs_read(rel, &len);
    if (!buf) { snprintf(f->err, sizeof f->err, "%s: not found", rel); return -1; }
    char dir[256];
    char norm[256];
    if (!fs_normpath(norm, sizeof norm, rel)) norm[0] = 0;
    const char *slash = strrchr(norm, '/');
    snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - norm + 1) : 0, norm);

    P *p = (P *)calloc(1, sizeof *p);
    if (!p) { free(buf); snprintf(f->err, sizeof f->err, "out of memory"); return -1; }
    p->p = (const char *)buf; p->end = (const char *)buf + len; p->line = 1;
    int rc = 0;
    for (;;) {
        skip_ws(p);
        if (p->p >= p->end) break;
        Val cmd;
        if (parse_val(p, &cmd) != 0) { rc = -1; break; }
        if (cmd.type != V_NAME) { val_free(&cmd); rc = fail(p, "expected a command"); break; }
        Val args[8]; int na = 0;
        for (;;) {
            skip_ws(p);
            if (p->p < p->end && *p->p == ';') { p->p++; break; }
            if (na == 8) { rc = fail(p, "too many arguments"); break; }
            if (parse_val(p, &args[na]) != 0) { rc = -1; break; }
            na++;
        }
        if (rc == 0) {
            if (strcmp(cmd.s, "Define") == 0) {
                if (na != 2 || args[0].type != V_NAME || p->ndefs == 64) rc = fail(p, "Define NAME VALUE");
                else {
                    Def *d = &p->defs[p->ndefs++];
                    snprintf(d->name, sizeof d->name, "%s", args[0].s);
                    d->v = args[1];
                    memset(&args[1], 0, sizeof args[1]);   /* moved */
                }
            } else {
                rc = command(f, p, cmd.s, args, na, dir);
            }
        }
        for (int i = 0; i < na; i++) val_free(&args[i]);
        val_free(&cmd);
        if (rc) break;
    }
    if (rc == 0 && f->nlayers == 0) rc = fail(p, "no layers");
    for (int i = 0; rc == 0 && i < f->nlayers; i++)
        if (!f->layer[i].img.rgba) rc = fail(p, "layer without an image");
    if (rc != 0) snprintf(f->err, sizeof f->err, "%.100s: %.190s", rel, p->err);
    for (int i = 0; i < p->ndefs; i++) val_free(&p->defs[i].v);
    free(p);
    free(buf);
    if (rc != 0) { char e[sizeof f->err]; memcpy(e, f->err, sizeof e); font_free(f); memcpy(f->err, e, sizeof e); return -1; }
    /* font metrics = the largest over the layers (all fonts in this game have one layer) */
    for (int i = 0; i < f->nlayers; i++) {
        FontLayer *L = &f->layer[i];
        if (L->ascent > f->ascent) f->ascent = L->ascent;
        if (L->height > f->height) f->height = L->height;
        if (i == 0 || L->ascent_padding > f->ascent_padding) f->ascent_padding = L->ascent_padding;
        if (i == 0 || L->line_spacing_offset > f->line_spacing_offset) f->line_spacing_offset = L->line_spacing_offset;
    }
    return 0;
}

void font_free(Font *f) {
    for (int i = 0; i < f->nlayers; i++) { img_free(&f->layer[i].img); free(f->layer[i].kern); }
    memset(f, 0, sizeof *f);
}

int font_ascent(const Font *f) { return f->ascent; }
int font_height(const Font *f) { return f->height; }
int font_line_spacing(const Font *f) { return f->height + f->line_spacing_offset; }
int font_ascent_padding(const Font *f) { return f->ascent_padding; }

static int kern(const FontLayer *L, unsigned char first, unsigned char second) {
    int lo = 0, hi = L->nkern - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        const FontKern *k = &L->kern[m];
        int c = k->first != first ? k->first - first : k->second - second;
        if (c == 0) return k->value;
        if (c < 0) lo = m + 1; else hi = m - 1;
    }
    return 0;
}

/* TODO(verify): SexyApp's ImageFont::CharWidthKern from memory of the open-source framework: per layer,
 * width(c) + (prev ? kerning(prev, c) : 0), the font's value being the largest over the layers. */
int font_char_width_kern(const Font *f, unsigned char c, unsigned char prev) {
    int best = 0;
    for (int i = 0; i < f->nlayers; i++) {
        const FontLayer *L = &f->layer[i];
        int w = L->g[c].width + (prev ? kern(L, prev, c) : 0);
        if (i == 0 || w > best) best = w;
    }
    return best;
}

int font_string_width_n(const Font *f, const char *s, int n) {
    int w = 0; unsigned char prev = 0;
    for (int i = 0; i < n && s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        w += font_char_width_kern(f, c, prev);
        prev = c;
    }
    return w;
}
int font_string_width(const Font *f, const char *s) { return font_string_width_n(f, s, (int)strlen(s)); }

void font_draw(const Font *f, const char *s, int x, int y, FontBlit blit, void *ctx) {
    for (int li = 0; li < f->nlayers; li++) {
        const FontLayer *L = &f->layer[li];
        int pen = x; unsigned char prev = 0;
        for (const unsigned char *q = (const unsigned char *)s; *q; q++) {
            if (prev) pen += kern(L, prev, *q);
            const FontGlyph *g = &L->g[*q];
            if (g->mapped && g->w > 0 && g->h > 0)
                blit(ctx, &L->img, g->x, g->y, g->w, g->h, pen + g->ox, y - L->ascent + g->oy);
            pen += g->width;
            prev = *q;
        }
    }
}
