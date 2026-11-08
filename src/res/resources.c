/* resources.c - see resources.h. A small XML tokenizer (elements, attributes, comments, <?...?>); enough
 * for the manifest, not a general XML parser (no DTDs, CDATA or namespaces). */
#include "resources.h"
#include "fs.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static char *dupn(const char *s, size_t n) {
    char *d = (char *)malloc(n + 1);
    if (d) { memcpy(d, s, n); d[n] = 0; }
    return d;
}
static char *dupstr(const char *s) { return dupn(s, strlen(s)); }

/* decode the five predefined entities and numeric character references (ASCII only) in place */
static void unescape(char *s) {
    char *w = s;
    for (char *r = s; *r;) {
        if (*r == '&') {
            static const struct { const char *e; char c; } ents[] = {
                {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
            int done = 0;
            for (size_t i = 0; i < sizeof ents / sizeof ents[0]; i++) {
                size_t n = strlen(ents[i].e);
                if (strncmp(r, ents[i].e, n) == 0) { *w++ = ents[i].c; r += n; done = 1; break; }
            }
            if (!done && r[1] == '#') {
                char *end; long v = (r[2] == 'x') ? strtol(r + 3, &end, 16) : strtol(r + 2, &end, 10);
                if (*end == ';' && v > 0 && v < 128) { *w++ = (char)v; r = end + 1; done = 1; }
            }
            if (done) continue;
        }
        *w++ = *r++;
    }
    *w = 0;
}

typedef struct {
    const char *p, *end;
    int line;
    ResManifest *m;
} Parser;

static int fail(Parser *ps, const char *fmt, ...) {
    if (!ps->m->err[0]) {
        int n = snprintf(ps->m->err, sizeof ps->m->err, "resources.xml:%d: ", ps->line);
        va_list ap; va_start(ap, fmt);
        if (n > 0 && (size_t)n < sizeof ps->m->err) vsnprintf(ps->m->err + n, sizeof ps->m->err - (size_t)n, fmt, ap);
        va_end(ap);
    }
    return -1;
}
static void adv(Parser *ps, size_t n) {
    for (size_t i = 0; i < n && ps->p < ps->end; i++, ps->p++) if (*ps->p == '\n') ps->line++;
}
static void skip_ws(Parser *ps) { while (ps->p < ps->end && isspace((unsigned char)*ps->p)) adv(ps, 1); }
static int starts(Parser *ps, const char *s) {
    size_t n = strlen(s);
    return (size_t)(ps->end - ps->p) >= n && memcmp(ps->p, s, n) == 0;
}
static int skip_past(Parser *ps, const char *s) {
    size_t n = strlen(s);
    while (ps->p < ps->end) { if (starts(ps, s)) { adv(ps, n); return 0; } adv(ps, 1); }
    return -1;
}
static int is_name(int c) { return isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.'; }

typedef struct { char *name; int nattr; char *k[16], *v[16]; int self_closing, closing; } Tag;

static void tag_free(Tag *t) {
    free(t->name);
    for (int i = 0; i < t->nattr; i++) { free(t->k[i]); free(t->v[i]); }
}
static const char *tag_get(const Tag *t, const char *key) {
    for (int i = 0; i < t->nattr; i++) if (strcmp(t->k[i], key) == 0) return t->v[i];
    return NULL;
}
/* at '<' of an element or end tag */
static int read_tag(Parser *ps, Tag *t) {
    memset(t, 0, sizeof *t);
    adv(ps, 1);
    if (ps->p < ps->end && *ps->p == '/') { t->closing = 1; adv(ps, 1); }
    const char *s = ps->p;
    while (ps->p < ps->end && is_name((unsigned char)*ps->p)) adv(ps, 1);
    if (ps->p == s) return fail(ps, "expected element name");
    t->name = dupn(s, (size_t)(ps->p - s));
    for (;;) {
        skip_ws(ps);
        if (ps->p >= ps->end) return fail(ps, "unterminated tag <%s", t->name);
        if (*ps->p == '>') { adv(ps, 1); return 0; }
        if (starts(ps, "/>")) { adv(ps, 2); t->self_closing = 1; return 0; }
        s = ps->p;
        while (ps->p < ps->end && is_name((unsigned char)*ps->p)) adv(ps, 1);
        if (ps->p == s) return fail(ps, "bad character '%c' in <%s>", *ps->p, t->name);
        size_t kl = (size_t)(ps->p - s); const char *ks = s;
        skip_ws(ps);
        if (ps->p >= ps->end || *ps->p != '=') return fail(ps, "attribute without value in <%s>", t->name);
        adv(ps, 1); skip_ws(ps);
        if (ps->p >= ps->end || (*ps->p != '"' && *ps->p != '\'')) return fail(ps, "unquoted attribute in <%s>", t->name);
        char q = *ps->p; adv(ps, 1); s = ps->p;
        while (ps->p < ps->end && *ps->p != q) adv(ps, 1);
        if (ps->p >= ps->end) return fail(ps, "unterminated attribute value in <%s>", t->name);
        if (t->nattr == 16) return fail(ps, "too many attributes in <%s>", t->name);
        t->k[t->nattr] = dupn(ks, kl);
        t->v[t->nattr] = dupn(s, (size_t)(ps->p - s));
        unescape(t->v[t->nattr]);
        t->nattr++;
        adv(ps, 1);
    }
}

static ResType type_of(const char *tag) {
    if (strcmp(tag, "Image") == 0) return RES_IMAGE;
    if (strcmp(tag, "Sound") == 0) return RES_SOUND;
    if (strcmp(tag, "Font") == 0) return RES_FONT;
    if (strcmp(tag, "Music") == 0) return RES_MUSIC;
    return RES_OTHER;
}

static int add_resource(Parser *ps, const Tag *t, const char *group, const char *defpath, const char *prefix) {
    const char *id = tag_get(t, "id"), *path = tag_get(t, "path");
    if (!id || !path) return fail(ps, "<%s> needs id and path", t->name);
    ResManifest *m = ps->m;
    if (m->count == m->cap) {
        int nc = m->cap ? m->cap * 2 : 256;
        Resource *nr = (Resource *)realloc(m->res, (size_t)nc * sizeof *nr);
        if (!nr) return fail(ps, "out of memory");
        m->res = nr; m->cap = nc;
    }
    Resource *r = &m->res[m->count++];   /* counted now so res_free releases it even on error */
    memset(r, 0, sizeof *r);
    r->type = type_of(t->name);
    r->tag = dupstr(t->name);
    r->group = dupstr(group);
    r->line = ps->line;
    size_t il = strlen(prefix) + strlen(id);
    r->id = (char *)malloc(il + 1);
    if (r->id) snprintf(r->id, il + 1, "%s%s", prefix, id);
    if (path[0] == '!') r->path = dupstr(path);
    else {
        char joined[1024], norm[1024];
        snprintf(joined, sizeof joined, "%s%s%s", defpath, *defpath ? "/" : "", path);
        if (!fs_normpath(norm, sizeof norm, joined)) return fail(ps, "bad path '%s' for %s", joined, id);
        r->path = dupstr(norm);
    }
    r->cols = r->rows = 1;
    for (int i = 0; i < t->nattr; i++) {
        const char *k = t->k[i], *v = t->v[i];
        if (strcmp(k, "id") == 0 || strcmp(k, "path") == 0) continue;
        if (strcmp(k, "cols") == 0) r->cols = atoi(v);
        else if (strcmp(k, "rows") == 0) r->rows = atoi(v);
        if (r->nattr < RES_MAXATTR) { r->akey[r->nattr] = dupstr(k); r->aval[r->nattr] = dupstr(v); r->nattr++; }
    }
    if (r->cols < 1 || r->rows < 1) return fail(ps, "bad cols/rows for %s", r->id);
    return 0;
}

int res_parse(ResManifest *m, const char *xml, size_t len) {
    memset(m, 0, sizeof *m);
    Parser ps = {xml, xml + len, 1, m};
    char group[128] = "", defpath[512] = "", prefix[128] = "";
    int depth = 0, in_group = 0;
    while (ps.p < ps.end) {
        if (*ps.p != '<') { adv(&ps, 1); continue; }        /* text content is ignored */
        if (starts(&ps, "<!--")) { if (skip_past(&ps, "-->")) return fail(&ps, "unterminated comment"); continue; }
        if (starts(&ps, "<?") || starts(&ps, "<!")) { if (skip_past(&ps, ">")) return fail(&ps, "unterminated <?/<!"); continue; }
        Tag t;
        int line = ps.line;
        if (read_tag(&ps, &t)) { tag_free(&t); return -1; }
        int rc = 0;
        if (t.closing) {
            depth--;
            if (strcmp(t.name, "Resources") == 0) in_group = 0;
        } else {
            if (!t.self_closing) depth++;
            if (strcmp(t.name, "ResourceManifest") == 0) {
            } else if (strcmp(t.name, "Resources") == 0) {
                const char *id = tag_get(&t, "id");
                snprintf(group, sizeof group, "%s", id ? id : "");
                in_group = 1;
            } else if (strcmp(t.name, "SetDefaults") == 0) {
                const char *p = tag_get(&t, "path"), *x = tag_get(&t, "idprefix");
                if (p) { char n[512]; if (!fs_normpath(n, sizeof n, p)) rc = fail(&ps, "bad SetDefaults path"); else snprintf(defpath, sizeof defpath, "%s", n); }
                if (x) snprintf(prefix, sizeof prefix, "%s", x);
            } else if (in_group) {
                int save = ps.line; ps.line = line;
                rc = add_resource(&ps, &t, group, defpath, prefix);
                ps.line = save;
            } else {
                rc = fail(&ps, "unexpected <%s> outside <Resources>", t.name);
            }
        }
        tag_free(&t);
        if (rc) return -1;
    }
    if (depth != 0) return fail(&ps, "unbalanced elements (depth %d at end)", depth);
    return 0;
}

int res_load(ResManifest *m, const char *rel) {
    size_t len = 0;
    char *xml = (char *)fs_read(rel, &len);
    if (!xml) { memset(m, 0, sizeof *m); snprintf(m->err, sizeof m->err, "cannot read %s", rel); return -1; }
    int rc = res_parse(m, xml, len);
    free(xml);
    return rc;
}

void res_free(ResManifest *m) {
    for (int i = 0; i < m->count; i++) {
        Resource *r = &m->res[i];
        free(r->tag); free(r->group); free(r->id); free(r->path);
        for (int j = 0; j < r->nattr; j++) { free(r->akey[j]); free(r->aval[j]); }
    }
    free(m->res);
    m->res = NULL; m->count = m->cap = 0;
}

const Resource *res_find(const ResManifest *m, const char *id) {
    for (int i = 0; i < m->count; i++) if (m->res[i].id && strcmp(m->res[i].id, id) == 0) return &m->res[i];
    return NULL;
}
const char *res_attr(const Resource *r, const char *key) {
    for (int i = 0; i < r->nattr; i++) if (strcmp(r->akey[i], key) == 0) return r->aval[i];
    return NULL;
}
