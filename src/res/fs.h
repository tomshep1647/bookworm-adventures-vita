/* fs.h - file access for game data: main.pak first, loose files as fallback.
 *
 * fs_mount(path):
 *   - path is a .pak file: read files from it; loose fallback directory = the pak's directory.
 *   - path is a directory: loose files from it; if DIR/main.pak exists it is mounted too and searched first.
 * So the Vita needs only ux0:data/bookworm/main.pak, and PC can use input/main.pak or build/extracted.
 *
 * Paths are relative to the data root, accept '\' or '/', any case (the pak's names are Windows paths).
 * Loose files: when a pak is mounted, or the direct open fails on a case-sensitive host, lookups go through
 * a case-insensitive index of the loose directory (built once, on first need), so a pak miss costs no
 * extra filesystem calls for names that do not exist. Portable C99 plus POSIX opendir/readdir/stat.
 */
#ifndef FS_H
#define FS_H
#include <stddef.h>
#include <stdio.h>

/* Mount a data root (directory) or a pak. Returns 0, or -1 with a message in err (a directory with no
 * pak is not an error; a pak that fails to open is). Unmounts whatever was mounted before. */
int fs_mount(const char *path, char *err, int errsz);
void fs_shutdown(void);

const char *fs_root(void);          /* loose directory */
const char *fs_pak_path(void);      /* mounted pak, or NULL */
int fs_pak_files(void);             /* entries in the mounted pak, 0 if none */
size_t fs_pak_index_bytes(void);    /* heap held by the pak index */
/* name of pak entry i (0 <= i < fs_pak_files()), '/' separated, original case */
const char *fs_pak_name(int i);

/* Normalise a game path: '\' -> '/', drop "." and empty components, resolve "..". Returns 0 if the
 * result would leave the root or does not fit. */
int fs_normpath(char *dst, size_t dsz, const char *src);

/* Read a whole file: malloc'd, NUL-terminated, length in *len; NULL if missing or unreadable. */
unsigned char *fs_read(const char *rel, size_t *len);
int fs_exists(const char *rel);

#endif
