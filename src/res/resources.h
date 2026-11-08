/* resources.h - properties/resources.xml (SexyAppFramework ResourceManager manifest).
 *
 * Format as found in the pak:
 *   <ResourceManifest>
 *     <Resources id="GROUP">
 *       <SetDefaults path="images" idprefix="IMAGE_"/>
 *       <Image id="HEARTS" path="board/hearts" cols="5"/>      -> IMAGE_HEARTS, images/board/hearts
 *       <Sound id="CROWD_CHEER" path="crowdcheer" volume="10"/>
 *       <Font id="SMALL" path="Humanst521BT10.txt"/>
 *     </Resources> ...
 * Full id = idprefix + id. Path = SetDefaults path + "/" + path, normalised ('\' -> '/', "..", "//"), with no
 * file extension for images and sounds (the loader probes). Paths starting with '!' are kept as given
 * (SexyApp convention for special resources; none occur in this pak). SetDefaults carries over between groups
 * (every group in this pak sets its own before its first resource; checked once with awk).
 * Attributes other than id/path are kept as key/value strings.
 */
#ifndef RESOURCES_H
#define RESOURCES_H
#include <stddef.h>

#define RES_MAXATTR 6

typedef enum { RES_IMAGE, RES_SOUND, RES_FONT, RES_MUSIC, RES_OTHER } ResType;

typedef struct {
    ResType type;
    char *tag;          /* element name as written ("Image", "Sound", ...) */
    char *group;        /* enclosing <Resources id=...> */
    char *id;           /* full id, e.g. "IMAGE_HEARTS" */
    char *path;         /* normalised path relative to the data root, e.g. "images/board/hearts" */
    int cols, rows;     /* image cel grid, default 1 */
    int nattr;
    char *akey[RES_MAXATTR], *aval[RES_MAXATTR];
    int line;           /* line in resources.xml, for messages */
} Resource;

typedef struct {
    Resource *res;
    int count, cap;
    char err[256];      /* first parse error, empty if none */
} ResManifest;

/* Parse an XML manifest held in memory. Returns 0 on success, -1 on error (message in m->err). */
int res_parse(ResManifest *m, const char *xml, size_t len);
/* Read and parse a manifest through fs_read (path relative to the data root). */
int res_load(ResManifest *m, const char *rel);
void res_free(ResManifest *m);

const Resource *res_find(const ResManifest *m, const char *id);
const char *res_attr(const Resource *r, const char *key);   /* NULL if absent */

#endif
