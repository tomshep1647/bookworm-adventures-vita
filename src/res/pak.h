/* pak.h - read files straight out of the game's main.pak (PopCap pak, see tools/unpak.py).
 *
 * Format (every byte XORed with 0xF7):
 *   u32 magic 0xBAC04AC0, u32 version 0
 *   index: repeat { u8 flags (0x80 = end of index, nothing else follows), u8 name_len, name (backslash path),
 *                   u32 size, u64 filetime }
 *   file bodies concatenated in index order.
 *
 * Only the index is kept in memory (about 0.3 MB for the 5,157 entries of this game's pak); each read seeks into
 * the open pak file and un-XORs that one file. Lookups are case-insensitive and accept '/' or '\'.
 * A Pak is self-contained; fs.c owns the one the game uses.
 */
#ifndef PAK_H
#define PAK_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    char *name;         /* as stored in the pak but with '/' separators, e.g. "images/board/hearts.jpg" */
    uint32_t size;
    uint64_t offset;    /* of the body, from the start of the pak file */
} PakEntry;

typedef struct {
    FILE *fp;
    PakEntry *e;
    int count;
    int *hash;          /* open addressing, -1 = empty; key = lowercase name */
    int hcap;
    char *names;        /* all names, NUL-separated (one allocation) */
    uint64_t file_size;
    size_t index_bytes; /* heap used by the index, for diagnostics */
} Pak;

/* Open a pak and read its index. Returns 0, or -1 with a message in err. */
int pak_open(Pak *p, const char *path, char *err, int errsz);
void pak_close(Pak *p);

/* Index of the entry for a game path ("Images\\Board/Hearts.JPG" works), or -1. The path is normalised
 * (fs_normpath rules). */
int pak_find(const Pak *p, const char *rel);
/* Read entry i, un-XORed, into a malloc'd buffer with a NUL after the data. NULL on I/O error. */
unsigned char *pak_read(Pak *p, int i, size_t *len);

#endif
