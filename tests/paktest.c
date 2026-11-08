/* paktest.c - pak reader and fs layer checks.
 *   1. synthetic paks written to TMPDIR: lookup (case, '\' and '/'), contents, empty file, duplicate names,
 *      corrupt paks (bad magic, truncated index, sizes beyond the end), fs_mount of a dir / a pak / pak + loose
 *   2. if a real pak and its extracted copy are given: every pak entry equals the loose file byte for byte
 * usage: paktest TMPDIR [PAK EXTRACTED_DIR]
 */
#include "fs.h"
#include "pak.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int g_pass, g_fail;
#define CHECK(cond, ...) do { if (cond) g_pass++; else { g_fail++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { const char *name, *data; size_t len; } F;

/* write a pak; corrupt: 0 none, 1 bad magic, 2 cut inside the index, 3 last file cut short */
static void write_pak(const char *path, const F *f, int n, int corrupt) {
    unsigned char buf[4096]; size_t o = 0;
    unsigned magic = corrupt == 1 ? 0x12345678u : 0xBAC04AC0u;
    for (int i = 0; i < 4; i++) buf[o++] = (unsigned char)(magic >> (8 * i));
    for (int i = 0; i < 4; i++) buf[o++] = 0;
    for (int i = 0; i < n; i++) {
        size_t nl = strlen(f[i].name);
        buf[o++] = 0; buf[o++] = (unsigned char)nl;
        memcpy(buf + o, f[i].name, nl); o += nl;
        for (int k = 0; k < 4; k++) buf[o++] = (unsigned char)(f[i].len >> (8 * k));
        for (int k = 0; k < 8; k++) buf[o++] = (unsigned char)(0x11 * k);   /* filetime, ignored */
    }
    buf[o++] = 0x80;
    for (int i = 0; i < n; i++) { memcpy(buf + o, f[i].data, f[i].len); o += f[i].len; }
    if (corrupt == 2) o = 8 + 5;
    if (corrupt == 3) o -= 2;
    for (size_t i = 0; i < o; i++) buf[i] ^= 0xF7;
    FILE *fp = fopen(path, "wb");
    if (!fp) { printf("FAIL cannot write %s\n", path); g_fail++; return; }
    fwrite(buf, 1, o, fp); fclose(fp);
}

static void write_file(const char *path, const char *data) {
    FILE *fp = fopen(path, "wb");
    if (fp) { fputs(data, fp); fclose(fp); }
}

static int read_is(const char *rel, const char *want, size_t wlen) {
    size_t len = 999; unsigned char *b = fs_read(rel, &len);
    int ok = b && len == wlen && memcmp(b, want, wlen) == 0 && b[len] == 0;
    free(b);
    return ok;
}

static void synthetic(const char *tmp) {
    static const char bin[] = {'\x00', '\xF7', '\xFF', 'x'};
    const F files[] = {
        {"properties\\resources.xml", "<ResourceManifest/>", 19},
        {"images\\Board\\Hearts.jpg", "JPEGDATA", 8},
        {"data\\empty.txt", "", 0},
        {"data\\bin.dat", bin, 4},
        {"DATA\\EMPTY.TXT", "dup", 3},          /* same name, other case: first entry wins */
    };
    char pak[600], err[400];
    snprintf(pak, sizeof pak, "%s/t1.pak", tmp);
    write_pak(pak, files, 5, 0);

    Pak p;
    CHECK(pak_open(&p, pak, err, sizeof err) == 0, "open synthetic pak: %s", err);
    CHECK(p.count == 5, "entry count %d", p.count);
    CHECK(p.count == 5 && strcmp(p.e[1].name, "images/Board/Hearts.jpg") == 0, "name normalised: %s", p.count ? p.e[1].name : "");
    CHECK(pak_find(&p, "IMAGES/board/hearts.JPG") == 1, "case-insensitive find");
    CHECK(pak_find(&p, "images\\board\\hearts.jpg") == 1, "backslash find");
    CHECK(pak_find(&p, "images/./board//x/../hearts.jpg") == 1, "normalised find");
    CHECK(pak_find(&p, "images/board/hearts") == -1, "no extension guessing");
    CHECK(pak_find(&p, "data/empty.txt") == 2, "duplicate: first wins");
    size_t len = 99; unsigned char *b = pak_read(&p, 3, &len);
    CHECK(b && len == 4 && memcmp(b, bin, 4) == 0, "binary contents (bytes that XOR to 0x00/0xFF)");
    free(b);
    b = pak_read(&p, 2, &len);
    CHECK(b && len == 0 && b[0] == 0, "empty file");
    free(b);
    CHECK(pak_read(&p, 5, &len) == NULL && pak_read(&p, -1, &len) == NULL, "out of range read");
    pak_close(&p);

    const char *what[] = {"", "bad magic", "truncated index", "more data than the file"};
    for (int c = 1; c <= 3; c++) {
        snprintf(pak, sizeof pak, "%s/bad%d.pak", tmp, c);
        write_pak(pak, files, 5, c);
        err[0] = 0;
        CHECK(pak_open(&p, pak, err, sizeof err) != 0 && strstr(err, what[c]), "corrupt pak %d rejected (%s): got '%s'", c, what[c], err);
    }
    snprintf(pak, sizeof pak, "%s/does-not-exist.pak", tmp);
    CHECK(pak_open(&p, pak, err, sizeof err) != 0, "missing pak rejected");

    /* fs_mount: directory with main.pak + a loose file only on disk */
    char dir[600], path[700];
    snprintf(dir, sizeof dir, "%s/root", tmp);
    mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/main.pak", dir);
    write_pak(path, files, 5, 0);
    snprintf(path, sizeof path, "%s/Loose.TXT", dir);
    write_file(path, "loose");
    CHECK(fs_mount(dir, err, sizeof err) == 0 && fs_pak_path() && fs_pak_files() == 5, "mount dir with main.pak: %s", err);
    CHECK(read_is("Images\\board\\HEARTS.jpg", "JPEGDATA", 8), "fs_read from pak");
    CHECK(read_is("loose.txt", "loose", 5), "fs_read falls back to loose file (case-insensitive)");
    CHECK(fs_exists("properties/resources.xml") && !fs_exists("nope.txt"), "fs_exists");
    CHECK(fs_read("../x", &len) == NULL, "path leaving the root is refused");

    /* fs_mount: the pak path itself */
    CHECK(fs_mount(path, err, sizeof err) == 0 && !fs_pak_path(), "a non-.pak file path is taken as a directory (loose only)");
    snprintf(path, sizeof path, "%s/main.pak", dir);
    CHECK(fs_mount(path, err, sizeof err) == 0 && fs_pak_path() && strcmp(fs_root(), dir) == 0, "mount pak file: root %s", fs_root());
    CHECK(read_is("data/bin.dat", bin, 4) && read_is("loose.txt", "loose", 5), "pak + loose next to it");

    /* fs_mount: directory without a pak */
    snprintf(dir, sizeof dir, "%s/loose", tmp);
    mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/A.txt", dir);
    write_file(path, "a");
    CHECK(fs_mount(dir, err, sizeof err) == 0 && !fs_pak_path() && read_is("a.TXT", "a", 1), "loose-only mount");

    /* broken main.pak is an error, not a silent fallback */
    snprintf(dir, sizeof dir, "%s/broken", tmp);
    mkdir(dir, 0755);
    snprintf(path, sizeof path, "%s/main.pak", dir);
    write_pak(path, files, 5, 1);
    CHECK(fs_mount(dir, err, sizeof err) != 0 && strstr(err, "bad magic"), "broken main.pak reported: %s", err);
    fs_shutdown();
}

static void real_pak(const char *pakpath, const char *extracted) {
    char err[400];
    if (fs_mount(pakpath, err, sizeof err) != 0) { CHECK(0, "mount %s: %s", pakpath, err); return; }
    int n = fs_pak_files(), same = 0;
    CHECK(n == 5157, "real pak has %d files, expected 5157", n);
    for (int i = 0; i < n; i++) {
        const char *name = fs_pak_name(i);
        size_t plen = 0, llen = 0;
        unsigned char *pb = fs_read(name, &plen);
        char lp[1200]; snprintf(lp, sizeof lp, "%s/%s", extracted, name);
        unsigned char *lb = NULL;
        FILE *f = fopen(lp, "rb");
        if (f) {
            fseek(f, 0, SEEK_END); llen = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
            lb = (unsigned char *)malloc(llen + 1);
            if (lb && fread(lb, 1, llen, f) != llen) { free(lb); lb = NULL; }
            fclose(f);
        }
        if (pb && lb && plen == llen && memcmp(pb, lb, plen) == 0) same++;
        else if (g_fail < 10) CHECK(0, "%s differs from %s (pak %zu bytes, loose %zu)", name, lp, plen, llen);
        free(pb); free(lb);
    }
    CHECK(same == n, "%d of %d pak files match the extracted copy", same, n);
    printf("real pak: %d files, index %zu KB in memory, %d identical to %s\n", n, fs_pak_index_bytes() / 1024, same, extracted);
    fs_shutdown();
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s TMPDIR [PAK EXTRACTED_DIR]\n", argv[0]); return 2; }
    mkdir(argv[1], 0755);
    synthetic(argv[1]);
    if (argc >= 4) real_pak(argv[2], argv[3]);
    printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
