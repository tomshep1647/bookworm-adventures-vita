/* pam.c - see pam.h. Evidence for every field: docs/pam.md. */
#include "pam.h"
#include "fs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PAM_MAGIC 0xBAF01954u
#define MAX_LIVE 256
#define MAX_DEPTH 8

/* ---- reader ---- */
typedef struct { const unsigned char *d; size_t n, o; int bad; } Rd;
static unsigned rd8(Rd *r) { if (r->o + 1 > r->n) { r->bad = 1; return 0; } return r->d[r->o++]; }
static unsigned rd16(Rd *r) { unsigned a = rd8(r); return a | rd8(r) << 8; }
static int rd16s(Rd *r) { return (short)rd16(r); }
static long rd32s(Rd *r) { unsigned long a = rd16(r); a |= (unsigned long)rd16(r) << 16; return (long)(int)(unsigned)a; }
static char *rdstr(Rd *r) {
    unsigned n = rd16(r);
    if (r->bad || r->o + n > r->n) { r->bad = 1; return NULL; }
    char *s = (char *)malloc(n + 1);
    if (!s) { r->bad = 1; return NULL; }
    memcpy(s, r->d + r->o, n); s[n] = 0; r->o += n;
    return s;
}
static void skipstr(Rd *r) { free(rdstr(r)); }
static unsigned rdcount(Rd *r) { unsigned n = rd8(r); return n == 255 ? rd16(r) : n; }

static void fail(char *err, int errsz, const char *msg, unsigned long at) {
    if (err && errsz > 0) snprintf(err, (size_t)errsz, "%s at byte %lu", msg, at);
}

static void free_timeline(PamTimeline *t) {
    for (int i = 0; i < t->nframes; i++) { free(t->f[i].rem); free(t->f[i].app); free(t->f[i].chg); free(t->f[i].label); }
    free(t->f); t->f = NULL; t->nframes = 0;
}

static int parse_timeline(Rd *r, PamTimeline *t, const char **why) {
    t->nframes = (int)rd16(r);
    t->f = (PamFrame *)calloc((size_t)t->nframes + 1, sizeof(PamFrame));
    if (!t->f) { *why = "out of memory"; return -1; }
    for (int k = 0; k < t->nframes && !r->bad; k++) {
        PamFrame *f = &t->f[k];
        unsigned fl = rd8(r);
        if (fl & 0xC0) { *why = "unknown frame flags"; return -1; }
        if (fl & 1) {                                   /* remove: ids; 2047 = escape + i32 */
            f->nrem = (int)rdcount(r);
            f->rem = (int *)calloc((size_t)f->nrem + 1, sizeof(int));
            if (!f->rem) { *why = "out of memory"; return -1; }
            for (int i = 0; i < f->nrem && !r->bad; i++) { unsigned v = rd16(r); f->rem[i] = v >= 2047 ? (int)rd32s(r) : (int)v; }
        }
        if (fl & 2) {                                   /* append: u16 flags|id, u8 resource, optional extras */
            f->napp = (int)rdcount(r);
            f->app = (PamAppend *)calloc((size_t)f->napp + 1, sizeof(PamAppend));
            if (!f->app) { *why = "out of memory"; return -1; }
            for (int i = 0; i < f->napp && !r->bad; i++) {
                unsigned v = rd16(r);
                int id = (int)(v & 2047);
                if (id == 2047) id = (int)rd32s(r);
                f->app[i].id = id; f->app[i].sprite = (v & 0x8000) != 0; f->app[i].res = (int)rd8(r);
                if (v & 0x2000) (void)rd16(r);          /* preload frames */
                if (v & 0x1000) skipstr(r);             /* object name */
                if (v & 0x0800) (void)rd32s(r);         /* time scale */
            }
        }
        if (fl & 4) {                                   /* change: u16 flags|id, [i16 rot], i16 x, i16 y, [u8 r,g,b,a] */
            f->nchg = (int)rdcount(r);
            f->chg = (PamChange *)calloc((size_t)f->nchg + 1, sizeof(PamChange));
            if (!f->chg) { *why = "out of memory"; return -1; }
            for (int i = 0; i < f->nchg && !r->bad; i++) {
                unsigned v = rd16(r);
                int id = (int)(v & 1023);
                if (id == 1023) id = (int)rd32s(r);
                if (v & 0x9C00) { *why = "move flags not seen in the files"; return -1; }   /* 0x1800 matrix/long, 0x8000 srcrect, 0x0400 anim */
                PamChange *c = &f->chg[i];
                c->id = id;
                if (v & 0x4000) { c->has_rot = 1; c->rot = (float)rd16s(r) / 1000.0f; }
                c->x = (float)rd16s(r) / 20.0f; c->y = (float)rd16s(r) / 20.0f;
                if (v & 0x2000) { c->has_col = 1; for (int q = 0; q < 4; q++) c->col[q] = (unsigned char)rd8(r); }
            }
        }
        if (fl & 8) f->label = rdstr(r);
        if (fl & 0x10) f->stop = 1;
        if (fl & 0x20) { unsigned n = rd8(r); for (unsigned i = 0; i < n && !r->bad; i++) { skipstr(r); skipstr(r); } }   /* commands: not used in step 1 */
    }
    return 0;
}

int pam_parse(Pam *p, const unsigned char *d, size_t n, char *err, int errsz) {
    memset(p, 0, sizeof *p);
    Rd r = {d, n, 0, 0};
    const char *why = "truncated";
    if (n < 19) { fail(err, errsz, "too short", 0); return -1; }
    unsigned long magic = (unsigned long)rd16(&r); magic |= (unsigned long)rd16(&r) << 16;
    unsigned long version = (unsigned long)rd16(&r); version |= (unsigned long)rd16(&r) << 16;
    if (magic != PAM_MAGIC) { fail(err, errsz, "bad magic", 0); return -1; }
    if (version != 1) { fail(err, errsz, "unknown version", 4); return -1; }
    p->fps = (int)rd8(&r);
    p->x = rd16s(&r); p->y = rd16s(&r); p->w = rd16s(&r); p->h = rd16s(&r);
    p->nparts = (int)rd16(&r);
    p->parts = (PamPart *)calloc((size_t)p->nparts + 1, sizeof(PamPart));
    if (!p->parts) { fail(err, errsz, "out of memory", 0); return -1; }
    for (int i = 0; i < p->nparts && !r.bad; i++) {
        char *nm = rdstr(&r);
        if (!nm) break;
        PamPart *pt = &p->parts[i];
        snprintf(pt->name, sizeof pt->name, "%s", nm);
        free(nm);
        const char *base = pt->name;
        if (strncmp(base, "(add)", 5) == 0) { pt->additive = 1; base += 5; }
        snprintf(pt->key, sizeof pt->key, "pam:%.59s", base);       /* keys are cut at 59 chars: tests/pamplayer_test.py checks no two parts collide */
        for (char *c = pt->key; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
        pt->rot = (float)rd16s(&r) / 1000.0f; pt->x = (float)rd16s(&r) / 20.0f; pt->y = (float)rd16s(&r) / 20.0f;
    }
    if (!r.bad) {
        p->nsprites = (int)rd16(&r);
        p->spr = (PamTimeline *)calloc((size_t)p->nsprites + 1, sizeof(PamTimeline));
        if (!p->spr) { fail(err, errsz, "out of memory", r.o); pam_free(p); return -1; }
        for (int i = 0; i < p->nsprites && !r.bad; i++)
            if (parse_timeline(&r, &p->spr[i], &why) != 0) { fail(err, errsz, why, r.o); pam_free(p); return -1; }
    }
    if (!r.bad && parse_timeline(&r, &p->main, &why) != 0) { fail(err, errsz, why, r.o); pam_free(p); return -1; }
    if (r.bad) { fail(err, errsz, "truncated", r.o); pam_free(p); return -1; }
    if (r.o != n) { fail(err, errsz, "bytes left over", r.o); pam_free(p); return -1; }
    return 0;
}

int pam_load_images(Pam *p) {
    p->missing_images = 0;
    for (int i = 0; i < p->nparts; i++) {
        PamPart *pt = &p->parts[i];
        if (pt->loaded) continue;
        char rel[160], lower[96], e[128];
        const char *base = pt->name + (pt->additive ? 5 : 0);
        size_t k = 0;
        for (; base[k] && k < sizeof lower - 1; k++) lower[k] = (char)(base[k] >= 'A' && base[k] <= 'Z' ? base[k] - 'A' + 'a' : base[k]);
        lower[k] = 0;
        snprintf(rel, sizeof rel, "images/pam/images/%s", lower);
        if (img_load(&pt->img, rel, e, sizeof e, NULL, 0) == 0) pt->loaded = 1; else p->missing_images++;
    }
    return p->missing_images ? -1 : 0;
}

int pam_load(Pam *p, const char *rel, char *err, int errsz) {
    size_t n = 0;
    unsigned char *d = fs_read(rel, &n);
    if (!d) { if (err && errsz > 0) snprintf(err, (size_t)errsz, "cannot read %s", rel); memset(p, 0, sizeof *p); return -1; }
    int rc = pam_parse(p, d, n, err, errsz);
    free(d);
    if (rc != 0) return -1;
    pam_load_images(p);                 /* missing images are counted, not fatal */
    return 0;
}

void pam_free(Pam *p) {
    for (int i = 0; i < p->nparts; i++) if (p->parts[i].loaded) img_free(&p->parts[i].img);
    for (int i = 0; i < p->nsprites; i++) free_timeline(&p->spr[i]);
    free(p->parts); free(p->spr);
    free_timeline(&p->main);
    memset(p, 0, sizeof *p);
}

int pam_find_label(const Pam *p, const char *name) {
    for (int i = 0; i < p->main.nframes; i++) if (p->main.f[i].label && strcmp(p->main.f[i].label, name) == 0) return i;
    return -1;
}
int pam_find_stop(const Pam *p, int from) {
    for (int i = from < 0 ? 0 : from; i < p->main.nframes; i++) if (p->main.f[i].stop) return i;
    return -1;
}

/* ---- live objects ---- */
typedef struct { int id, sprite, res, start; float rot, x, y; unsigned char col[4]; } Obj;

/* replay frames 0..k of tl into live[] (sorted by id); returns the count, *lost += objects that did not fit */
static int replay(const PamTimeline *tl, int k, Obj *live, int *lost) {
    int n = 0;
    if (k >= tl->nframes) k = tl->nframes - 1;
    for (int i = 0; i <= k; i++) {
        const PamFrame *f = &tl->f[i];
        for (int j = 0; j < f->nrem; j++)
            for (int q = 0; q < n; q++)
                if (live[q].id == f->rem[j]) { memmove(&live[q], &live[q + 1], (size_t)(n - q - 1) * sizeof(Obj)); n--; break; }
        for (int j = 0; j < f->napp; j++) {
            const PamAppend *a = &f->app[j];
            int q = 0;
            while (q < n && live[q].id < a->id) q++;
            if (q < n && live[q].id == a->id) { /* re-append over a live id: replace */ }
            else {
                if (n >= MAX_LIVE) { (*lost)++; continue; }
                memmove(&live[q + 1], &live[q], (size_t)(n - q) * sizeof(Obj)); n++;
            }
            Obj *o = &live[q];
            memset(o, 0, sizeof *o);
            o->id = a->id; o->sprite = a->sprite; o->res = a->res; o->start = i;
            memset(o->col, 255, 4);
        }
        for (int j = 0; j < f->nchg; j++) {
            const PamChange *c = &f->chg[j];
            for (int q = 0; q < n; q++)
                if (live[q].id == c->id) {
                    live[q].rot = c->has_rot ? c->rot : 0; live[q].x = c->x; live[q].y = c->y;
                    if (c->has_col) memcpy(live[q].col, c->col, 4);
                    break;
                }
        }
    }
    return n;
}

/* A = M composed with B (B applied first), matrices a,b,c,d,tx,ty as in docs/pam.md */
static void mul(const float *A, const float *B, float *o) {
    o[0] = A[0] * B[0] + A[2] * B[1]; o[1] = A[1] * B[0] + A[3] * B[1];
    o[2] = A[0] * B[2] + A[2] * B[3]; o[3] = A[1] * B[2] + A[3] * B[3];
    o[4] = A[0] * B[4] + A[2] * B[5] + A[4]; o[5] = A[1] * B[4] + A[3] * B[5] + A[5];
}
static void rotm(float r, float x, float y, float *m) {
    float c = cosf(r), s = sinf(r);
    m[0] = c; m[1] = s; m[2] = -s; m[3] = c; m[4] = x; m[5] = y;
}

static void emit(const Pam *p, const PamTimeline *tl, int k, const float *M, const unsigned char *pc, int depth,
                 PamDraw *out, int *n, int max, int *dropped) {
    Obj live[MAX_LIVE];
    int lost = 0;
    int cnt = replay(tl, k, live, &lost);
    *dropped += lost;
    for (int q = 0; q < cnt; q++) {
        const Obj *o = &live[q];
        float om[6], MM[6];
        rotm(o->rot, o->x, o->y, om);
        mul(M, om, MM);
        unsigned char col[4];
        for (int c = 0; c < 4; c++) col[c] = (unsigned char)(pc[c] * o->col[c] / 255);
        if (o->sprite) {
            if (o->res >= p->nsprites || depth >= MAX_DEPTH) { (*dropped)++; continue; }
            const PamTimeline *sp = &p->spr[o->res];
            if (sp->nframes <= 0) continue;
            emit(p, sp, (k - o->start) % sp->nframes, MM, col, depth + 1, out, n, max, dropped);
        } else {
            if (o->res >= p->nparts) { (*dropped)++; continue; }
            if (*n >= max) { (*dropped)++; continue; }
            const PamPart *pt = &p->parts[o->res];
            float pm[6];
            rotm(pt->rot, pt->x, pt->y, pm);
            PamDraw *d = &out[*n];
            d->part = o->res; mul(MM, pm, d->m); memcpy(d->col, col, 4);
            d->additive = pt->additive; d->layer = *n;
            (*n)++;
        }
    }
}

int pam_drawlist(const Pam *p, int frame, PamDraw *out, int max, int *dropped) {
    int n = 0, dr = 0;
    static const float I[6] = {1, 0, 0, 1, 0, 0};
    static const unsigned char white[4] = {255, 255, 255, 255};
    if (p->main.nframes > 0) {
        if (frame < 0) frame = 0;
        if (frame >= p->main.nframes) frame = p->main.nframes - 1;
        emit(p, &p->main, frame, I, white, 0, out, &n, max, &dr);
    }
    if (dropped) *dropped = dr;
    return n;
}

int pam_draw(const Pam *p, int frame, Painter *pt, float ox, float oy, int *nonrigid) {
    PamDraw dl[PAM_MAX_DRAW];
    int nr = 0, drawn = 0;
    int n = pam_drawlist(p, frame, dl, PAM_MAX_DRAW, NULL);
    for (int i = 0; i < n; i++) {
        const PamDraw *d = &dl[i];
        const PamPart *part = &p->parts[d->part];
        if (!part->loaded || !pt->draw_quad) continue;
        float det = d->m[0] * d->m[3] - d->m[1] * d->m[2];
        if (fabsf(det - 1.0f) > 1e-3f) nr++;
        GfxQuad q;
        memset(&q, 0, sizeof q);
        q.sx = 0; q.sy = 0; q.sw = part->img.w; q.sh = part->img.h;
        q.dx = d->m[4] + ox; q.dy = d->m[5] + oy; q.dw = (float)part->img.w; q.dh = (float)part->img.h;
        q.angle = atan2f(d->m[1], d->m[0]); q.cx = 0; q.cy = 0;
        q.r = d->col[0]; q.g = d->col[1]; q.b = d->col[2]; q.a = d->col[3];
        q.blend = d->additive ? GFX_BLEND_ADD : GFX_BLEND_ALPHA;
        pt->draw_quad(pt, part->key, &part->img, &q);
        drawn++;
    }
    if (nonrigid) *nonrigid += nr;
    return drawn;
}

void pam_player_init(PamPlayer *pl, const Pam *p, int first, int last) {
    pl->pam = p; pl->first = first; pl->last = last < first ? first : last; pl->frame = first; pl->acc = 0;
}
void pam_player_update(PamPlayer *pl, double dt) {
    if (!pl->pam || pl->pam->fps <= 0 || dt < 0) return;
    int span = pl->last - pl->first + 1;
    pl->acc += dt * pl->pam->fps;
    int steps = (int)pl->acc;
    pl->acc -= steps;
    if (steps > 0) pl->frame = pl->first + ((pl->frame - pl->first + steps) % span);
}
