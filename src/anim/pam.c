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
static int ieq(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        int x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}
static unsigned rdcount(Rd *r) { unsigned n = rd8(r); return n == 255 ? rd16(r) : n; }

static void fail(char *err, int errsz, const char *msg, unsigned long at) {
    if (err && errsz > 0) snprintf(err, (size_t)errsz, "%s at byte %lu", msg, at);
}

static void free_timeline(PamTimeline *t) {
    for (int i = 0; i < t->nframes; i++) {
        PamFrame *f = &t->f[i];
        free(f->rem); free(f->app); free(f->chg); free(f->label);
        for (int c = 0; c < f->ncmd; c++) { free(f->cmd[c]); free(f->par[c]); }
        free(f->cmd); free(f->par);
    }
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
        if (fl & 0x20) {                                /* commands: u8 n, n x (string command, string parameter) = fscommand(command, parameter) */
            unsigned n = rd8(r);
            f->cmd = (char **)calloc((size_t)n + 1, sizeof(char *));
            f->par = (char **)calloc((size_t)n + 1, sizeof(char *));
            if (!f->cmd || !f->par) { free(f->cmd); free(f->par); f->cmd = f->par = NULL; *why = "out of memory"; return -1; }
            for (unsigned i = 0; i < n && !r->bad; i++) { f->cmd[i] = rdstr(r); f->par[i] = rdstr(r); f->ncmd = (int)i + 1; }
        }
    }
    return 0;
}

static void set_part_name(PamPart *pt, const char *nm) {
    snprintf(pt->name, sizeof pt->name, "%s", nm);
    const char *base = pt->name;
    pt->additive = 0;
    if (strncmp(base, "(add)", 5) == 0) { pt->additive = 1; base += 5; }
    snprintf(pt->key, sizeof pt->key, "pam:%.59s", base);       /* keys are cut at 59 chars: tests/pamplayer_test.py checks no two parts collide */
    for (char *c = pt->key; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
}

int pam_remap(Pam *p, const char *from, const char *to) {
    int n = 0;
    for (int i = 0; i < p->nparts; i++) {
        PamPart *pt = &p->parts[i];
        if (!ieq(pt->name + (pt->additive ? 5 : 0), from)) continue;
        char nm[96];
        snprintf(nm, sizeof nm, "%s%s", pt->additive ? "(add)" : "", to);
        if (pt->loaded) { img_free(&pt->img); pt->loaded = 0; }
        set_part_name(pt, nm);
        n++;
    }
    return n;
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
        set_part_name(pt, nm);
        free(nm);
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

static int has_suffix(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && ieq(s + a - b, suf);
}
static void errmsg(char *err, int errsz, const char *fmt, const char *a, const char *b) {
    if (err && errsz > 0) snprintf(err, (size_t)errsz, fmt, a, b);
}

/* the mod file: one directive per line, `Name "arg" "arg"`; CRLF or LF, the last line may have no newline */
static int load_mod(Pam *p, const char *rel, char *err, int errsz) {
    size_t n = 0;
    unsigned char *d = fs_read(rel, &n);
    memset(p, 0, sizeof *p);
    if (!d) { errmsg(err, errsz, "cannot read %s%s", rel, ""); return -1; }
    char pamrel[300] = "";
    enum { MAXMAP = 16 };
    char from[MAXMAP][64], to[MAXMAP][64];
    int nmap = 0, bad = 0;
    char line[300];
    size_t o = 0;
    while (o < n && !bad) {
        size_t k = 0;
        while (o < n && d[o] != '\n') { if (d[o] != '\r' && k < sizeof line - 1) line[k++] = (char)d[o]; o++; }
        o++;
        line[k] = 0;
        char *c = line;
        while (*c == ' ' || *c == '\t') c++;
        if (!*c) continue;
        char *w = c;
        while (*c && *c != ' ' && *c != '\t') c++;
        char word[32];
        size_t wl = (size_t)(c - w);
        if (wl >= sizeof word) { bad = 1; break; }
        memcpy(word, w, wl); word[wl] = 0;
        char arg[2][96];
        int na = 0;
        while (*c && na < 2) {
            while (*c == ' ' || *c == '\t') c++;
            if (*c != '"') break;
            char *q = strchr(c + 1, '"');
            if (!q || (size_t)(q - c - 1) >= sizeof arg[0]) { bad = 1; break; }
            memcpy(arg[na], c + 1, (size_t)(q - c - 1)); arg[na][q - c - 1] = 0; na++;
            c = q + 1;
        }
        if (bad) break;
        if (ieq(word, "SetPamFile") && na == 1) {
            const char *slash = strrchr(rel, '/');
            if (!slash) slash = strrchr(rel, '\\');
            size_t dl = slash ? (size_t)(slash - rel) + 1 : 0;
            if (dl + strlen(arg[0]) >= sizeof pamrel) { bad = 1; break; }
            memcpy(pamrel, rel, dl); strcpy(pamrel + dl, arg[0]);
        } else if (ieq(word, "Remap") && na == 2 && nmap < MAXMAP) {
            strcpy(from[nmap], arg[0]); strcpy(to[nmap], arg[1]); nmap++;
        } else bad = 1;
    }
    free(d);
    if (bad || !pamrel[0] || has_suffix(pamrel, ".txt")) { errmsg(err, errsz, "PopAnim Mod File Error in %s%s", rel, ""); return -1; }
    size_t pn = 0;
    unsigned char *pd = fs_read(pamrel, &pn);
    if (!pd) { errmsg(err, errsz, "cannot read %s (from %s)", pamrel, rel); return -1; }
    int rc = pam_parse(p, pd, pn, err, errsz);
    free(pd);
    if (rc != 0) return -1;
    for (int i = 0; i < nmap; i++)
        if (pam_remap(p, from[i], to[i]) == 0) {
            errmsg(err, errsz, "PopAnim Mod File Error in %s: Remap finds no part called %s", rel, from[i]);
            pam_free(p);
            return -1;
        }
    pam_load_images(p);
    return 0;
}

int pam_load(Pam *p, const char *rel, char *err, int errsz) {
    if (has_suffix(rel, ".txt")) return load_mod(p, rel, err, errsz);
    size_t n = 0;
    unsigned char *d = fs_read(rel, &n);
    if (!d) { errmsg(err, errsz, "cannot read %s%s", rel, ""); memset(p, 0, sizeof *p); return -1; }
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
    for (int i = 0; i < p->main.nframes; i++) if (p->main.f[i].label && ieq(p->main.f[i].label, name)) return i;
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

/* A sub-sprite loops, except that a stop flag in it holds the sprite on that frame once it is reached (docs/pam.md Checkpoint 5: all 13 sub-sprite stops
 * are on the sprite's last frame, i.e. "play once and hold"; the engine's own rule is not observable from the scripts, TODO(verify)). */
static int sprite_frame(const PamTimeline *sp, int age) {
    if (age < 0) age = 0;
    for (int i = 0; i < sp->nframes; i++)
        if (sp->f[i].stop) return age >= i ? i : age % sp->nframes;
    return age % sp->nframes;
}

static int top_age(const PamAnim *a, const Obj *o, int k) {   /* a top-level sprite's age in frames: its own clock with an instance, else from the frame */
    if (a) for (int i = 0; i < a->nborn; i++) if (a->bid[i] == o->id && a->bres[i] == o->res) return a->clock - a->born[i];
    return k - o->start;
}
/* T21: an object appended on the timeline's frame 0 and never removed is there for the whole loop: it keeps running across the loop (chapter 3's 40-frame
 * sail inside the 32- and 60-frame ship sprites jumped back to its start at every ship loop: "skips a frame towards the end"). TODO(verify) the engine's rule. */
static int persists(const PamTimeline *tl, int id, const PamTimeline *child) {
    for (int i = 0; i < child->nframes; i++) if (child->f[i].stop) return 0;   /* a play-once child (stop flag) restarts with its parent, as before */
    for (int i = 0; i < tl->nframes; i++)
        for (int j = 0; j < tl->f[i].nrem; j++) if (tl->f[i].rem[j] == id) return 0;
    return 1;
}
static void emit(const Pam *p, const PamTimeline *tl, int k, const float *M, const unsigned char *pc, int depth,
                 PamDraw *out, int *n, int max, int *dropped, const PamAnim *an, int kage, int running) {   /* running: a running instance (T21 rules), else one frame */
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
            /* the child's age unwrapped: from the instance's clock at the top, from the parent's unwrapped age for what spans the parent's loop */
            int age = depth == 0 ? top_age(an, o, k) : (running && o->start == 0 && persists(tl, o->id, sp) ? kage : k - o->start);
            emit(p, sp, sprite_frame(sp, age), MM, col, depth + 1, out, n, max, dropped, NULL, age, running);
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

static int drawlist_anim(const Pam *p, int frame, PamDraw *out, int max, int *dropped, const PamAnim *an);
int pam_drawlist(const Pam *p, int frame, PamDraw *out, int max, int *dropped) { return drawlist_anim(p, frame, out, max, dropped, NULL); }
static int drawlist_anim(const Pam *p, int frame, PamDraw *out, int max, int *dropped, const PamAnim *an) {
    int n = 0, dr = 0;
    static const float I[6] = {1, 0, 0, 1, 0, 0};
    static const unsigned char white[4] = {255, 255, 255, 255};
    if (p->main.nframes > 0) {
        if (frame < 0) frame = 0;
        if (frame >= p->main.nframes) frame = p->main.nframes - 1;
        emit(p, &p->main, frame, I, white, 0, out, &n, max, &dr, an, frame, an != NULL);
    }
    if (dropped) *dropped = dr;
    return n;
}

int pam_draw(const Pam *p, int frame, Painter *pt, float ox, float oy, int *nonrigid) {
    static const unsigned char white[4] = {255, 255, 255, 255};
    return pam_draw_tinted(p, frame, pt, ox, oy, white, nonrigid);
}
static int draw_anim(const Pam *p, int frame, Painter *pt, float ox, float oy, const unsigned char tint[4], int *nonrigid, const PamAnim *an, const PamWiden *wd);
int pam_draw_tinted(const Pam *p, int frame, Painter *pt, float ox, float oy, const unsigned char tint[4], int *nonrigid) {
    return draw_anim(p, frame, pt, ox, oy, tint, nonrigid, NULL, NULL);
}
int pam_draw_widened(const Pam *p, int frame, Painter *pt, float ox, float oy, const PamWiden *wd, int *nonrigid) {
    static const unsigned char white[4] = {255, 255, 255, 255};
    return draw_anim(p, frame, pt, ox, oy, white, nonrigid, NULL, wd);
}
/* the widening of one quad (see PamWiden in pam.h): its centre moves from c to origin + k * (c - origin); its width scales by k when it is at least
 * wide_px wide (sky, ground, sea: pieces that span the scene), else by prop_s. Rotated parts keep their angle; their width scales along the image's x. */
static void widen_quad(GfxQuad *q, const PamWiden *wd) {
    float cs = cosf(q->angle), sn = sinf(q->angle);
    float cx = q->dx + cs * q->dw / 2 - sn * q->dh / 2, cy = q->dy + sn * q->dw / 2 + cs * q->dh / 2;   /* the image centre on screen */
    float span = fabsf(cs) * q->dw + fabsf(sn) * q->dh;                                            /* its horizontal extent */
    float s = span >= wd->wide_px ? wd->k : wd->prop_s;
    float ncx = wd->origin + wd->k * (cx - wd->origin);
    q->dw *= s;
    q->dx = ncx - cs * q->dw / 2 + sn * q->dh / 2;
    q->dy = cy - sn * q->dw / 2 - cs * q->dh / 2;
}
static int draw_anim(const Pam *p, int frame, Painter *pt, float ox, float oy, const unsigned char tint[4], int *nonrigid, const PamAnim *an, const PamWiden *wd) {
    PamDraw dl[PAM_MAX_DRAW];
    int nr = 0, drawn = 0;
    int n = drawlist_anim(p, frame, dl, PAM_MAX_DRAW, NULL, an);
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
        q.r = (unsigned char)(d->col[0] * tint[0] / 255); q.g = (unsigned char)(d->col[1] * tint[1] / 255);
        q.b = (unsigned char)(d->col[2] * tint[2] / 255); q.a = (unsigned char)(d->col[3] * tint[3] / 255);
        q.blend = d->additive ? GFX_BLEND_ADD : GFX_BLEND_ALPHA;
        if (wd) widen_quad(&q, wd);
        pt->draw_quad(pt, part->key, &part->img, &q);
        drawn++;
    }
    if (nonrigid) *nonrigid += nr;
    return drawn;
}


/* ======================================================================== instances (step 2), see pam.h */
static void (*g_pam_log)(const char *msg);
void pam_set_log(void (*fn)(const char *msg)) { g_pam_log = fn; }
static void plog(const char *fmt, const char *a, int n) {
    char m[300];
    snprintf(m, sizeof m, fmt, a, n);
    if (g_pam_log) g_pam_log(m); else fprintf(stderr, "pam: %s\n", m);
}

static int g_cb_depth;      /* events being delivered right now, across all anims */

PamAnim *pam_anim_new(Pam *p, PamEventFn fn, void *user) {
    PamAnim *a = (PamAnim *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->pam = p; p->refs++;
    a->on_event = fn; a->user = user;
    memset(a->color, 255, 4);
    a->label = "";
    return a;
}
PamAnim *pam_anim_clone(const PamAnim *src, PamEventFn fn, void *user) { return pam_anim_new(src->pam, fn, user); }

PamAnim *pam_anim_load(const char *rel, PamEventFn fn, void *user, char *err, int errsz) {
    Pam *p = (Pam *)calloc(1, sizeof *p);
    if (!p) return NULL;
    if (pam_load(p, rel, err, errsz) != 0) { free(p); return NULL; }
    p->heap = 1;
    PamAnim *a = pam_anim_new(p, fn, user);
    if (!a) { pam_free(p); free(p); }
    return a;
}

static void destroy(PamAnim *a) {
    Pam *p = a->pam;
    if (--p->refs <= 0 && p->heap) { pam_free(p); free(p); }
    free(a);
}
void pam_anim_free(PamAnim *a) {
    if (!a) return;
    a->gen++; a->on_event = NULL;               /* no event after this, even if a callback is still on the stack */
    if (a->busy > 0) { a->dead = 1; return; }
    destroy(a);
}
static void leave(PamAnim *a) { if (--a->busy == 0 && a->dead) destroy(a); }

static void deliver(PamAnim *a, const char *cmd, const char *param) {
    if (!a->on_event || a->dead) return;
    if (g_cb_depth >= PAM_MAX_CB_DEPTH) {
        plog("event '%s' dropped: callback nesting deeper than %d", cmd, PAM_MAX_CB_DEPTH);
        return;
    }
    g_cb_depth++;
    a->on_event(a->user, a, cmd, param ? param : "");
    g_cb_depth--;
}

/* frame k has been entered: commands in order, then the stop. Stops as soon as a callback changed or freed the anim. */
static void note_appends(PamAnim *a, int k) {          /* frame k reached by running: what it appends starts its clock */
    const PamFrame *f = &a->pam->main.f[k];
    for (int j = 0; j < f->napp; j++) {
        int id = f->app[j].id, i = 0;
        while (i < a->nborn && a->bid[i] != id) i++;
        if (i == a->nborn) { if (a->nborn >= 64) continue; a->nborn++; }
        a->bid[i] = id; a->bres[i] = f->app[j].res; a->born[i] = a->clock;
    }
}
/* T21: a play() from frame `from` to `to`: what is on screen on both sides (same id and resource) keeps its clock, recorded now if it never was; the rest gets
 * the age its frame implies (0 for what `to` appends) */
static void note_jump(PamAnim *a, int from, int to) {
    static Obj before[MAX_LIVE], after[MAX_LIVE];
    int lost = 0;
    if (a->pam->main.nframes <= 0) return;
    int nb = replay(&a->pam->main, from, before, &lost), na = replay(&a->pam->main, to, after, &lost);
    for (int q = 0; q < na; q++) {
        const Obj *o = &after[q];
        int b = -1, i = 0;
        for (int r = 0; r < nb; r++) if (before[r].id == o->id && before[r].res == o->res && before[r].start <= from) b = r;
        if (o->start == to) b = -1;                        /* appended by the frame jumped to: a new instance (TODO(verify) vs keeping a live one) */
        while (i < a->nborn && a->bid[i] != o->id) i++;
        if (b >= 0 && i < a->nborn && a->bres[i] == o->res) continue;
        if (i == a->nborn) { if (a->nborn >= 64) continue; a->nborn++; }
        a->bid[i] = o->id; a->bres[i] = o->res;
        a->born[i] = b >= 0 ? a->clock - (from - before[b].start) : a->clock - (to - o->start);
    }
}
static void enter(PamAnim *a, int k) {
    const PamFrame *f = &a->pam->main.f[k];
    unsigned gen = a->gen;
    if (f->label) a->label = f->label;
    for (int i = 0; i < f->ncmd; i++) {
        deliver(a, f->cmd[i] ? f->cmd[i] : "", f->par[i]);
        if (a->gen != gen || a->dead) return;
    }
    if (f->stop) {
        a->stopped = 1; a->acc = 0;
        deliver(a, "STOPPED", a->label);
    }
}

int pam_anim_play(PamAnim *a, const char *label) {
    int f = pam_find_label(a->pam, label);
    if (f < 0 || a->dead) return 0;
    a->busy++;
    note_jump(a, a->frame, f);
    a->frame = f; a->stopped = 0; a->acc = 0; a->gen++;
    enter(a, f);
    leave(a);
    return 1;
}
void pam_anim_reset(PamAnim *a) {
    a->frame = 0; a->stopped = 0; a->acc = 0; a->tacc = 0; a->label = ""; a->gen++;
    a->clock = 0; a->hacc = 0; a->nborn = 0;
}

void pam_anim_tick(PamAnim *a) {
    if (!a->dead && a->stopped && a->pam->fps > 0) {    /* T21: the main timeline holds, its sub-sprites go on (PamAnim.clock) */
        a->hacc += (double)a->pam->fps / PAM_TICKS_PER_SECOND;
        while (a->hacc >= 1.0 - 1e-9) { a->hacc -= 1.0; if (a->clock < 1000000000) a->clock++; }
        return;
    }
    if (a->dead || a->stopped || a->pam->fps <= 0 || a->pam->main.nframes <= 0) return;
    a->busy++;
    unsigned gen = a->gen;
    a->acc += (double)a->pam->fps / PAM_TICKS_PER_SECOND;
    while (a->acc >= 1.0 - 1e-9 && !a->stopped && a->gen == gen && !a->dead) {
        a->acc -= 1.0;
        if (a->frame + 1 >= a->pam->main.nframes) {          /* off the end without a stop: hold the last frame */
            a->stopped = 1; a->acc = 0;
            deliver(a, "STOPPED", a->label);
            break;
        }
        a->frame++;
        if (a->clock < 1000000000) a->clock++;
        note_appends(a, a->frame);
        enter(a, a->frame);
    }
    leave(a);
}
void pam_anim_run(PamAnim *a, double seconds) {
    a->tacc += seconds * PAM_TICKS_PER_SECOND;
    int guard = 0;
    while (a->tacc >= 1.0 && guard++ < 1000 && !a->dead) { a->tacc -= 1.0; pam_anim_tick(a); }
    if (a->tacc > 1.0) a->tacc = 0;                          /* a stall longer than 10 s of ticks is dropped, not replayed */
}
void pam_anim_set_color(PamAnim *a, int r, int g, int b, int alpha) {
    int v[4] = {r, g, b, alpha};
    for (int i = 0; i < 4; i++) a->color[i] = (unsigned char)(v[i] < 0 ? 0 : v[i] > 255 ? 255 : v[i]);
}
int pam_anim_draw(const PamAnim *a, Painter *pt, float x, float y, int *nonrigid) {
    return draw_anim(a->pam, a->frame, pt, x, y, a->color, nonrigid, a, NULL);
}
int pam_anim_draw_widened(const PamAnim *a, Painter *pt, float x, float y, const PamWiden *wd, int *nonrigid) {
    return draw_anim(a->pam, a->frame, pt, x, y, a->color, nonrigid, a, wd);
}
