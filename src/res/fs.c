/* fs.c - see fs.h */
#include "fs.h"
#include <ctype.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static char g_root[512] = ".";

/* Case-insensitive index: lowercase relative path -> path as stored on disk. Open addressing. */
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
        size_t ncap = g_cap ? g_cap * 2 : 8192; Entry *nt = (Entry *)calloc(ncap, sizeof *nt);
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
}
void fs_set_root(const char *root) {
    fs_shutdown();
    snprintf(g_root, sizeof g_root, "%s", root && *root ? root : ".");
    size_t n = strlen(g_root);
    while (n > 1 && g_root[n - 1] == '/') g_root[--n] = 0;
}
const char *fs_root(void) { return g_root; }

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

FILE *fs_open(const char *rel) {
    char norm[1024], full[1600];
    if (!fs_normpath(norm, sizeof norm, rel)) return NULL;
    snprintf(full, sizeof full, "%s/%s", g_root, norm);
    FILE *f = fopen(full, "rb");
    if (f) return f;
    const char *real = lookup_ci(norm);
    if (!real) return NULL;
    snprintf(full, sizeof full, "%s/%s", g_root, real);
    return fopen(full, "rb");
}
int fs_exists(const char *rel) {
    FILE *f = fs_open(rel);
    if (f) fclose(f);
    return f != NULL;
}
unsigned char *fs_read(const char *rel, size_t *len) {
    FILE *f = fs_open(rel);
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
