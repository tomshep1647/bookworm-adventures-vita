/* fs.h - file access for game data: overlay first, then main.pak, then loose files.
 *
 * fs_mount(path):
 *   - path is a .pak file: read files from it; loose fallback directory = the pak's directory.
 *   - path is a directory: loose files from it; if DIR/main.pak exists it is mounted too and searched first.
 * So the Vita needs only ux0:data/bookworm/main.pak, and PC can use input/main.pak or build/extracted.
 * Overlay: if ROOT/overlay/ exists (or fs_set_overlay names a directory), files there win over the pak. It holds
 * our own conversions of files the device cannot decode (make overlay: the pak's JPEG 2000 images as PNG). A read
 * of "x.jp2" is served by overlay "x.png" when present, so both "name" probes and explicit .jp2 names find it.
 * The pak itself is never modified.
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

/* Use dir as the overlay (replaces the current one; NULL disables). Returns the number of files in it. fs_mount
 * calls this with ROOT/overlay. */
int fs_set_overlay(const char *dir);
const char *fs_overlay_path(void);  /* NULL if no overlay */
int fs_overlay_files(void);
const char *fs_last_source(void);   /* "overlay", "pak" or "loose": where the last successful fs_read came from */

/* Read a whole file: malloc'd, NUL-terminated, length in *len; NULL if missing or unreadable. */
unsigned char *fs_read(const char *rel, size_t *len);
void fs_set_lock(void (*lock)(void), void (*unlock)(void));   /* T35: when a second thread calls fs_read (the audio prefetch); NULL = none */
int fs_exists(const char *rel);

#endif
