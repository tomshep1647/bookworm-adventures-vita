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

/* Case-insensitive index of the loose directory: lowercase relative path -> path as stored on disk. */
typedef struct { char *lower, *real; } Entry;
static Entry *g_tab;
static size_t g_cap, g_count;
static int g_built;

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
static void tab_put(char *lower, char *real) {
    if ((g_count + 1) * 2 > g_cap) {
        size_t ncap = g_cap ? g_cap * 2 : 1024; Entry *nt = (Entry *)calloc(ncap, sizeof *nt);
        if (!nt) { free(lower); free(real); return; }
        for (size_t i = 0; i < g_cap; i++) if (g_tab[i].lower) {
            size_t j = hash_str(g_tab[i].lower) & (ncap - 1);
            while (nt[j].lower) j = (j + 1) & (ncap - 1);
            nt[j] = g_tab[i];
        }
        free(g_tab); g_tab = nt; g_cap = ncap;
    }
    size_t j = hash_str(lower) & (g_cap - 1);
    while (g_tab[j].lower) {
        if (strcmp(g_tab[j].lower, lower) == 0) { free(lower); free(real); return; }  /* first one wins */
        j = (j + 1) & (g_cap - 1);
    }
    g_tab[j].lower = lower; g_tab[j].real = real; g_count++;
}
static void walk(const char *rel) {
    char dir[1100];
    snprintf(dir, sizeof dir, "%s%s%s", g_root, *rel ? "/" : "", rel);
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue;
        char sub[1100], full[1700]; struct stat st;
        if (snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", e->d_name) >= (int)sizeof sub) continue;
        snprintf(full, sizeof full, "%s/%s", g_root, sub);
        if (stat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { walk(sub); continue; }
        char *lo = (char *)malloc(strlen(sub) + 1), *re = dupstr(sub);
        if (!lo || !re) { free(lo); free(re); continue; }
        lower_copy(lo, sub); tab_put(lo, re);
    }
    closedir(d);
}
static const char *lookup_ci(const char *rel) {
    if (!g_built) { g_built = 1; walk(""); }
    if (!g_cap) return NULL;
    char lo[1100]; if (strlen(rel) >= sizeof lo) return NULL;
    lower_copy(lo, rel);
    for (size_t j = hash_str(lo) & (g_cap - 1); g_tab[j].lower; j = (j + 1) & (g_cap - 1))
        if (strcmp(g_tab[j].lower, lo) == 0) return g_tab[j].real;
    return NULL;
}

void fs_shutdown(void) {
    for (size_t i = 0; i < g_cap; i++) { free(g_tab[i].lower); free(g_tab[i].real); }
    free(g_tab); g_tab = NULL; g_cap = g_count = 0; g_built = 0;
    if (g_has_pak) pak_close(&g_pak);
    g_has_pak = 0; g_pak_path[0] = 0;
}

/* A path ending in ".pak" is a pak, anything else a directory. Probing with fopen rather than stat keeps this
 * working wherever stat on directories or device paths ("ux0:data/...") is unreliable. */
static int ends_with_pak(const char *p) {
    size_t n = strlen(p);
    return n >= 4 && p[n - 4] == '.' && tolower((unsigned char)p[n - 3]) == 'p' &&
           tolower((unsigned char)p[n - 2]) == 'a' && tolower((unsigned char)p[n - 1]) == 'k';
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
    if (!ends_with_pak(path)) {
        snprintf(g_root, sizeof g_root, "%s", path);
        snprintf(pak, sizeof pak, "%s/main.pak", path);
        FILE *f = fopen(pak, "rb");
        if (!f) return 0;                                /* loose files only */
        fclose(f);
    } else {
        memcpy(pak, path, strlen(path) + 1);            /* fits: checked above, pak is larger than g_root */
        const char *slash = strrchr(path, '/');
        if (slash) snprintf(g_root, sizeof g_root, "%.*s", (int)(slash - path), path);
        else snprintf(g_root, sizeof g_root, ".");
    }
    size_t n = strlen(g_root);
    while (n > 1 && g_root[n - 1] == '/') g_root[--n] = 0;
    char e[400];
    if (pak_open(&g_pak, pak, e, sizeof e) != 0) {
        if (err) snprintf(err, (size_t)errsz, "%s", e);
        return -1;
    }
    g_has_pak = 1;
    snprintf(g_pak_path, sizeof g_pak_path, "%s", pak);
    return 0;
}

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

/* loose file: direct open (case-insensitive filesystems, no pak), else through the index */
static FILE *open_loose(const char *norm) {
    char full[1600];
    if (!g_has_pak) {
        snprintf(full, sizeof full, "%s/%s", g_root, norm);
        FILE *f = fopen(full, "rb");
        if (f) return f;
    }
    const char *real = lookup_ci(norm);
    if (!real) return NULL;
    snprintf(full, sizeof full, "%s/%s", g_root, real);
    return fopen(full, "rb");
}

unsigned char *fs_read(const char *rel, size_t *len) {
    char norm[1024];
    if (!fs_normpath(norm, sizeof norm, rel) || !norm[0]) return NULL;
    if (g_has_pak) {
        int i = pak_find(&g_pak, norm);
        if (i >= 0) return pak_read(&g_pak, i, len);
    }
    FILE *f = open_loose(norm);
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

int fs_exists(const char *rel) {
    char norm[1024];
    if (!fs_normpath(norm, sizeof norm, rel) || !norm[0]) return 0;
    if (g_has_pak && pak_find(&g_pak, norm) >= 0) return 1;
    FILE *f = open_loose(norm);
    if (f) fclose(f);
    return f != NULL;
}
