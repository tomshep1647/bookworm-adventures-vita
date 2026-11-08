/* pak.c - see pak.h */
#include "pak.h"
#include "fs.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define PAK_XOR 0xF7
#define PAK_MAGIC 0xBAC04AC0u

static unsigned long hash_lower(const char *s) {
    unsigned long h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)tolower((unsigned char)*s)) * 16777619u;
    return h;
}
static int eq_lower(const char *a, const char *b) {
    for (; *a && *b; a++, b++) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

/* buffered, un-XORed reader for the index */
typedef struct { FILE *fp; unsigned char buf[8192]; size_t n, pos; uint64_t off; } Rd;
static int rd_bytes(Rd *r, void *dst, size_t len) {
    unsigned char *d = (unsigned char *)dst;
    while (len) {
        if (r->pos == r->n) {
            r->n = fread(r->buf, 1, sizeof r->buf, r->fp); r->pos = 0;
            if (r->n == 0) return -1;
        }
        size_t k = r->n - r->pos; if (k > len) k = len;
        for (size_t i = 0; i < k; i++) d[i] = (unsigned char)(r->buf[r->pos + i] ^ PAK_XOR);
        r->pos += k; r->off += k; d += k; len -= k;
    }
    return 0;
}
static uint32_t le32(const unsigned char *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

static int fail(Pak *p, char *err, int errsz, const char *msg, const char *path) {
    snprintf(err, (size_t)errsz, "%s: %s", path, msg);
    pak_close(p);
    return -1;
}

int pak_open(Pak *p, const char *path, char *err, int errsz) {
    memset(p, 0, sizeof *p);
    p->fp = fopen(path, "rb");
    if (!p->fp) return fail(p, err, errsz, "cannot open", path);
    if (fseek(p->fp, 0, SEEK_END) != 0) return fail(p, err, errsz, "cannot seek", path);
    long fsz = ftell(p->fp);
    if (fsz < 0 || fseek(p->fp, 0, SEEK_SET) != 0) return fail(p, err, errsz, "cannot seek", path);
    p->file_size = (uint64_t)fsz;

    Rd r; r.fp = p->fp; r.n = r.pos = 0; r.off = 0;
    unsigned char hdr[8];
    if (rd_bytes(&r, hdr, 8)) return fail(p, err, errsz, "truncated header", path);
    if (le32(hdr) != PAK_MAGIC) return fail(p, err, errsz, "not a PopCap pak (bad magic)", path);
    if (le32(hdr + 4) != 0) return fail(p, err, errsz, "unsupported pak version", path);

    /* pass over the index: entries and names grow as we go */
    size_t ncap = 0, nlen = 0; int ecap = 0;
    for (;;) {
        unsigned char fl, nl, tail[12];
        char name[256];
        if (rd_bytes(&r, &fl, 1)) return fail(p, err, errsz, "truncated index", path);
        if (fl & 0x80) break;
        if (rd_bytes(&r, &nl, 1) || rd_bytes(&r, name, nl) || rd_bytes(&r, tail, 12))
            return fail(p, err, errsz, "truncated index", path);
        name[nl] = 0;
        char norm[300];
        if (nl == 0 || !fs_normpath(norm, sizeof norm, name) || !norm[0]) return fail(p, err, errsz, "bad file name in index", path);
        if (p->count == ecap) {
            ecap = ecap ? ecap * 2 : 1024;
            PakEntry *ne = (PakEntry *)realloc(p->e, (size_t)ecap * sizeof *ne);
            if (!ne) return fail(p, err, errsz, "out of memory", path);
            p->e = ne;
        }
        size_t l = strlen(norm) + 1;
        if (nlen + l > ncap) {
            ncap = ncap ? ncap * 2 : 65536;
            while (nlen + l > ncap) ncap *= 2;
            char *nn = (char *)realloc(p->names, ncap);
            if (!nn) return fail(p, err, errsz, "out of memory", path);
            p->names = nn;
        }
        memcpy(p->names + nlen, norm, l);
        p->e[p->count].name = (char *)(uintptr_t)nlen;   /* offset for now; names may still move */
        p->e[p->count].size = le32(tail);
        p->count++;
        nlen += l;
    }
    /* shrink to the exact size (the growth room is up to half the index) */
    if (p->count) {
        PakEntry *ne = (PakEntry *)realloc(p->e, (size_t)p->count * sizeof *ne);
        if (ne) { p->e = ne; ecap = p->count; }
        char *nn = (char *)realloc(p->names, nlen);
        if (nn) { p->names = nn; ncap = nlen; }
    }
    /* bodies start right after the end flag */
    uint64_t off = r.off;
    for (int i = 0; i < p->count; i++) {
        p->e[i].name = p->names + (size_t)(uintptr_t)p->e[i].name;
        p->e[i].offset = off;
        off += p->e[i].size;
    }
    if (off > p->file_size) return fail(p, err, errsz, "index describes more data than the file holds", path);
    if (off > (uint64_t)LONG_MAX) return fail(p, err, errsz, "pak too large for fseek", path);

    /* hash: power of two, at most half full */
    p->hcap = 1;
    while (p->hcap < p->count * 2 + 2) p->hcap <<= 1;
    p->hash = (int *)malloc((size_t)p->hcap * sizeof *p->hash);
    if (!p->hash) return fail(p, err, errsz, "out of memory", path);
    for (int i = 0; i < p->hcap; i++) p->hash[i] = -1;
    for (int i = 0; i < p->count; i++) {
        size_t j = hash_lower(p->e[i].name) & (size_t)(p->hcap - 1);
        int dup = 0;
        while (p->hash[j] >= 0) {
            if (eq_lower(p->e[p->hash[j]].name, p->e[i].name)) { dup = 1; break; }   /* first entry wins */
            j = (j + 1) & (size_t)(p->hcap - 1);
        }
        if (!dup) p->hash[j] = i;
    }
    p->index_bytes = (size_t)ecap * sizeof *p->e + ncap + (size_t)p->hcap * sizeof *p->hash;
    return 0;
}

void pak_close(Pak *p) {
    if (p->fp) fclose(p->fp);
    free(p->e); free(p->hash); free(p->names);
    memset(p, 0, sizeof *p);
}

int pak_find(const Pak *p, const char *rel) {
    char norm[1024];
    if (!p->hash || !fs_normpath(norm, sizeof norm, rel)) return -1;
    for (size_t j = hash_lower(norm) & (size_t)(p->hcap - 1); p->hash[j] >= 0; j = (j + 1) & (size_t)(p->hcap - 1))
        if (eq_lower(p->e[p->hash[j]].name, norm)) return p->hash[j];
    return -1;
}

unsigned char *pak_read(Pak *p, int i, size_t *len) {
    if (!p->fp || i < 0 || i >= p->count) return NULL;
    const PakEntry *e = &p->e[i];
    unsigned char *buf = (unsigned char *)malloc((size_t)e->size + 1);
    if (!buf) return NULL;
    /* offsets fit in long: the pak is ~27 MB and fseek is all newlib offers portably */
    if (fseek(p->fp, (long)e->offset, SEEK_SET) != 0 || fread(buf, 1, e->size, p->fp) != e->size) { free(buf); return NULL; }
    for (uint32_t k = 0; k < e->size; k++) buf[k] ^= PAK_XOR;
    buf[e->size] = 0;
    if (len) *len = e->size;
    return buf;
}
