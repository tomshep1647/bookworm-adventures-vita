/* fs.h - file access for game data, with the game's Windows path conventions.
 *
 * The pak's paths use backslashes and mixed case. fs_* functions take paths relative to the data root
 * (the extracted pak), accept '\' or '/', and on case-sensitive hosts fall back to a case-insensitive
 * index of the data root that is built on the first miss. On Vita (FAT) and Windows the direct open
 * already succeeds, so the index is never built there. Portable C99 plus POSIX opendir/readdir.
 */
#ifndef FS_H
#define FS_H
#include <stddef.h>
#include <stdio.h>

/* Set the data root (directory that holds images/, properties/, ...). Resets the index. */
void fs_set_root(const char *root);
const char *fs_root(void);

/* Normalise a game path: '\' -> '/', drop "." and empty components, resolve "..". Returns 0 if the
 * result would leave the root or does not fit. */
int fs_normpath(char *dst, size_t dsz, const char *src);

/* Open / test / read a file relative to the root. fs_read returns a malloc'd buffer (NUL-terminated,
 * length in *len) or NULL. */
FILE *fs_open(const char *rel);
int fs_exists(const char *rel);
unsigned char *fs_read(const char *rel, size_t *len);

/* Free the case-insensitive index (it is rebuilt on demand). */
void fs_shutdown(void);

#endif
