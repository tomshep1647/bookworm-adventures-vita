/* fs.c - see fs.h */
#include "fs.h"
#include "pak.h"
#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_root[512] = ".";
static Pak g_pak;
static int g_has_pak;
static char g_pak_path[600];

/* Case-insensitive index of a directory tree: lowercase relative path -> path as stored on disk.
 * Used for the loose data directory (built on first need) and the overlay (built at mount, it is small). */
typedef struct { char *lower, *real; } Entry;
typedef struct { char root[512]; Entry *tab; size_t cap, count; int built; } DirIdx;
static DirIdx g_loose, g_ovl;
static int g_has_ovl;
static const char *g_last_source = "";

static unsigned long hash_str(const char *s) {
    unsigned long h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}
static char *dupstr(const char *s) {
    size_t n = strlen(s) + 1; char *d = (char *)malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}
static void lower_copy(char *dst, const char *src) {
    for (; *src; src++) *dst++ = (char)tolower((unsigned char)*src);
    *dst = 0;
}
static void idx_free(DirIdx *x) {
    for (size_t i = 0; i < x->cap; i++) { free(x->tab[i].lower); free(x->tab[i].real); }
    free(x->tab); x->tab = NULL; x->cap = x->count = 0; x->built = 0;
}
static void idx_put(DirIdx *x, char *lower, char *real) {
    if ((x->count + 1) * 2 > x->cap) {
        size_t ncap = x->cap ? x->cap * 2 : 64; Entry *nt = (Entry *)calloc(ncap, sizeof *nt);
        if (!nt) { free(lower); free(real); return; }
        for (size_t i = 0; i < x->cap; i++) if (x->tab[i].lower) {
            size_t j = hash_str(x->tab[i].lower) & (ncap - 1);
            while (nt[j].lower) j = (j + 1) & (ncap - 1);
            nt[j] = x->tab[i];
        }
        free(x->tab); x->tab = nt; x->cap = ncap;
    }
    size_t j = hash_str(lower) & (x->cap - 1);
    while (x->tab[j].lower) {
        if (strcmp(x->tab[j].lower, lower) == 0) { free(lower); free(real); return; }  /* first one wins */
        j = (j + 1) & (x->cap - 1);
    }
    x->tab[j].lower = lower; x->tab[j].real = real; x->count++;
}
/* returns 0 if the directory itself could not be opened */
static int idx_walk(DirIdx *x, const char *rel) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s%s%s", x->root, *rel ? "/" : "", rel);
    DIR *d = opendir(dir); if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue;
        char sub[1100], full[1700]; struct stat st;
        if (snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", e->d_name) >= (int)sizeof sub) continue;
        snprintf(full, sizeof full, "%s/%s", x->root, sub);
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { idx_walk(x, sub); continue; }
        char *lo = (char *)malloc(strlen(sub) + 1), *re = dupstr(sub);
        if (!lo || !re) { free(lo); free(re); continue; }
        lower_copy(lo, sub); idx_put(x, lo, re);
    }
    closedir(d);
    return 1;
}
static const char *idx_lookup(DirIdx *x, const char *rel) {
    if (!x->built) { x->built = 1; idx_walk(x, ""); }
    if (!x->cap) return NULL;
    char lo[1100]; if (strlen(rel) >= sizeof lo) return NULL;
    lower_copy(lo, rel);
    for (size_t j = hash_str(lo) & (x->cap - 1); x->tab[j].lower; j = (j + 1) & (x->cap - 1))
        if (strcmp(x->tab[j].lower, lo) == 0) return x->tab[j].real;
    return NULL;
}

void fs_shutdown(void) {
    idx_free(&g_loose);
    idx_free(&g_ovl); g_has_ovl = 0;
    g_last_source = "";
    if (g_has_pak) pak_close(&g_pak);
    g_has_pak = 0; g_pak_path[0] = 0;
}

/* A path ending in ".pak" is a pak, anything else a directory. Probing with fopen rather than stat keeps this
 * working wherever stat on directories or device paths ("ux0:data/...") is unreliable. */
static int ends_ci(const char *p, const char *suffix) {   /* suffix in lowercase */
    size_t n = strlen(p), k = strlen(suffix);
    if (n < k) return 0;
    for (size_t i = 0; i < k; i++) if (tolower((unsigned char)p[n - k + i]) != suffix[i]) return 0;
    return 1;
}

/* after g_root is final: the loose index works on it, and ROOT/overlay is used when present */
static void mount_done(void) {
    snprintf(g_loose.root, sizeof g_loose.root, "%s", g_root);
    char ov[600];
    snprintf(ov, sizeof ov, "%s/overlay", g_root);
    fs_set_overlay(ov);
}

int fs_mount(const char *path, char *err, int errsz) {
    fs_shutdown();
    if (err && errsz) err[0] = 0;
    if (!path || !*path) path = ".";
    char pak[600];
    if (strlen(path) + sizeof "/main.pak" > sizeof g_root) {
        if (err) snprintf(err, (size_t)errsz, "data path too long");
        return -1;
    }
    int have_pak = 1;
    if (!ends_ci(path, ".pak")) {
        snprintf(g_root, sizeof g_root, "%s", path);
        snprintf(pak, sizeof pak, "%s/main.pak", path);
        FILE *f = fopen(pak, "rb");
        if (f) fclose(f); else have_pak = 0;             /* loose files only */
    } else {
        memcpy(pak, path, strlen(path) + 1);            /* fits: checked above, pak is larger than g_root */
        const char *slash = strrchr(path, '/');
        if (slash) snprintf(g_root, sizeof g_root, "%.*s", (int)(slash - path), path);
        else snprintf(g_root, sizeof g_root, ".");
    }
    size_t n = strlen(g_root);
    while (n > 1 && g_root[n - 1] == '/') g_root[--n] = 0;
    if (!have_pak) { mount_done(); return 0; }
    char e[400];
    if (pak_open(&g_pak, pak, e, sizeof e) != 0) {
        if (err) snprintf(err, (size_t)errsz, "%s", e);
        return -1;
    }
    g_has_pak = 1;
    snprintf(g_pak_path, sizeof g_pak_path, "%s", pak);
    mount_done();
    return 0;
}

int fs_set_overlay(const char *dir) {
    idx_free(&g_ovl); g_has_ovl = 0;
    if (!dir || !*dir || strlen(dir) >= sizeof g_ovl.root) return 0;
    snprintf(g_ovl.root, sizeof g_ovl.root, "%s", dir);
    g_ovl.built = 1;
    if (!idx_walk(&g_ovl, "") || g_ovl.count == 0) { idx_free(&g_ovl); return 0; }
    g_has_ovl = 1;
    return (int)g_ovl.count;
}
const char *fs_overlay_path(void) { return g_has_ovl ? g_ovl.root : NULL; }
int fs_overlay_files(void) { return g_has_ovl ? (int)g_ovl.count : 0; }
const char *fs_last_source(void) { return g_last_source; }

const char *fs_root(void) { return g_root; }
const char *fs_pak_path(void) { return g_has_pak ? g_pak_path : NULL; }
int fs_pak_files(void) { return g_has_pak ? g_pak.count : 0; }
size_t fs_pak_index_bytes(void) { return g_has_pak ? g_pak.index_bytes : 0; }
const char *fs_pak_name(int i) { return (g_has_pak && i >= 0 && i < g_pak.count) ? g_pak.e[i].name : NULL; }

int fs_normpath(char *dst, size_t dsz, const char *src) {
    size_t n = 0;
    if (!dsz) return 0;
    dst[0] = 0;
    while (*src) {
        while (*src == '/' || *src == '\\') src++;
        const char *s = src;
        while (*src && *src != '/' && *src != '\\') src++;
        size_t cl = (size_t)(src - s);
        if (cl == 0 || (cl == 1 && s[0] == '.')) continue;
        if (cl == 2 && s[0] == '.' && s[1] == '.') {
            if (n == 0) return 0;                       /* would leave the root */
            while (n > 0 && dst[n - 1] != '/') n--;
            if (n > 0) n--;                             /* drop the separator too */
            dst[n] = 0; continue;
        }
        if (n + (n ? 1 : 0) + cl + 1 > dsz) return 0;
        if (n) dst[n++] = '/';
        memcpy(dst + n, s, cl); n += cl; dst[n] = 0;
    }
    return 1;
}

static unsigned char *read_whole(const char *full, size_t *len) {
    FILE *f = fopen(full, "rb");
    if (!f) return NULL;
    unsigned char *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long sz = ftell(f);
        if (sz >= 0 && fseek(f, 0, SEEK_SET) == 0 && (buf = (unsigned char *)malloc((size_t)sz + 1)) != NULL) {
            if (fread(buf, 1, (size_t)sz, f) == (size_t)sz) { buf[sz] = 0; if (len) *len = (size_t)sz; }
            else { free(buf); buf = NULL; }
        }
    }
    fclose(f);
    return buf;
}

/* overlay: the exact name, or for "x.jp2" the converted "x.png". Fills full (path on disk); 0 if not there */
static int find_overlay(const char *norm, char *full, size_t fsz) {
    if (!g_has_ovl) return 0;
    const char *real = idx_lookup(&g_ovl, norm);
    if (!real) {
        size_t n = strlen(norm);
        char png[1024];
        if (!ends_ci(norm, ".jp2") || n >= sizeof png) return 0;
        memcpy(png, norm, n - 4); memcpy(png + n - 4, ".png", 5);
        real = idx_lookup(&g_ovl, png);
        if (!real) return 0;
    }
    snprintf(full, fsz, "%s/%s", g_ovl.root, real);
    return 1;
}

/* loose file: direct path (case-insensitive filesystems, no pak), else through the index. Fills full. */
static int find_loose(const char *norm, char *full, size_t fsz) {
    if (!g_has_pak) {
        snprintf(full, fsz, "%s/%s", g_root, norm);
        FILE *f = fopen(full, "rb");
        if (f) { fclose(f); return 1; }
    }
    const char *real = idx_lookup(&g_loose, norm);
    if (!real) return 0;
    snprintf(full, fsz, "%s/%s", g_root, real);
    return 1;
}

/* order: overlay, pak, loose files */
static void (*g_fs_lock)(void), (*g_fs_unlock)(void);   /* T35: the audio prefetch thread reads too; main.pak is one FILE* (seek + read) */
void fs_set_lock(void (*lock)(void), void (*unlock)(void)) { g_fs_lock = lock; g_fs_unlock = unlock; }
static unsigned char *fs_read_unlocked(const char *rel, size_t *len);
unsigned char *fs_read(const char *rel, size_t *len) {
    if (g_fs_lock) g_fs_lock();
    unsigned char *b = fs_read_unlocked(rel, len);
    if (g_fs_unlock) g_fs_unlock();
    return b;
}
static unsigned char *fs_read_unlocked(const char *rel, size_t *len) {
    char norm[1024], full[1700];
    if (!fs_normpath(norm, sizeof norm, rel) || !norm[0]) return NULL;
    if (find_overlay(norm, full, sizeof full)) {
        unsigned char *b = read_whole(full, len);
        if (b) { g_last_source = "overlay"; return b; }
    }
    if (g_has_pak) {
        int i = pak_find(&g_pak, norm);
        if (i >= 0) { g_last_source = "pak"; return pak_read(&g_pak, i, len); }
    }
    if (!find_loose(norm, full, sizeof full)) return NULL;
    unsigned char *b = read_whole(full, len);
    if (b) g_last_source = "loose";
    return b;
}

int fs_exists(const char *rel) {
    char norm[1024], full[1700];
    if (!fs_normpath(norm, sizeof norm, rel) || !norm[0]) return 0;
    if (find_overlay(norm, full, sizeof full)) return 1;
    if (g_has_pak && pak_find(&g_pak, norm) >= 0) return 1;
    return find_loose(norm, full, sizeof full);
}
