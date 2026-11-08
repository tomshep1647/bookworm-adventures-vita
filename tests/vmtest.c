#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* --- stubs standing in for the C++ engine --- */
static Table *stubmeta;
static Value newstub(VM *L) { Table *t = vm_newtable(); t->meta = stubmeta; (void)L; return vtab(t); }
static int stub_index(VM *L, Value *a, int n) {
    (void)n; Value s = newstub(L);
    if (a[0].t == T_TABLE) table_set(L, a[0].v.h, a[1], s);
    return vm_ret(L, s);
}
static int stub_call(VM *L, Value *a, int n) { (void)a; (void)n; return vm_ret(L, newstub(L)); }
static int stub_noop(VM *L, Value *a, int n) { (void)L; (void)a; (void)n; return 0; }
static int rd(const char *path, uint8_t **buf, size_t *len) {
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); *len = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    *buf = malloc(*len); if (fread(*buf, 1, *len, f) != *len) { fclose(f); return 0; } fclose(f); return 1;
}
typedef struct { char msg[200]; int n; } Err;
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: vmtest <extracted_root> <filelist>\n"); return 2; }
    vm_script_root = argv[1];
    /* script directories, so getclass() can load a base class that sorts after its subclass */
    static const char *sp[] = {"", "scripts/", "scripts/common/", "scripts/effects/", "scripts/treasures/",
        "scripts/creatures/", "scripts/MiniGames/", "scripts/attacks/", "scripts/defenses/", "scripts/items/",
        "scripts/tiles/", "scripts/arenas/", "scripts/books/", "scripts/packs/", NULL};
    for (int i = 0; sp[i] || (vm_searchpath[i] = NULL, 0); i++) vm_searchpath[i] = sp[i];
    VM *L = vm_new(); vm_openlibs(L);
    stubmeta = vm_newtable();
    table_sets(L, stubmeta, "__index", vcf(stub_index)); table_sets(L, stubmeta, "__call", vcf(stub_call));
    table_sets(L, L->registry, "stubmeta", vtab(stubmeta));   /* held from C: must be rooted for the GC */
    Table *gm = vm_newtable(); table_sets(L, gm, "__index", vcf(stub_index)); L->globals->meta = gm;
    vm_register(L, "RegisterLinkedClass", stub_noop);   /* real one comes from ClassLink.lua once loaded */
    FILE *lf = fopen(argv[2], "r"); char line[1024];
    if (!lf) { printf("cannot open %s\n", argv[2]); vm_free(L); return 2; } int total = 0, loaded = 0, ran = 0, failed = 0;
    Err errs[200]; int nerr = 0;
    while (fgets(line, sizeof line, lf)) {
        line[strcspn(line, "\r\n")] = 0; if (!*line) continue; total++;
        char path[1200]; snprintf(path, sizeof path, "%s/%s", argv[1], line);
        uint8_t *buf; size_t len; if (!rd(path, &buf, &len)) { printf("cannot read %s\n", path); continue; }
        jmp_buf jb; L->errjmp = &jb; Proto *p = NULL;
        if (setjmp(jb) == 0) p = vm_load(L, buf, len); else { printf("LOAD FAIL %s: %s\n", line, L->errmsg); free(buf); continue; }
        L->errjmp = NULL; free(buf); loaded++;
        L->top = L->stack + 1; L->depth = 0;
        Value *f = L->top; f->t = T_LFUNC; f->v.c = vm_closure(p); L->top = f + 1;
        int r = vm_pcall(L, f, 0);
        if (r >= 0) ran++;
        else {
            failed++; int found = 0;
            char key[200]; const char *m = strchr(L->errmsg, ' '); snprintf(key, sizeof key, "%.190s", m ? m + 1 : L->errmsg);
            for (int i = 0; i < nerr; i++) if (!strcmp(errs[i].msg, key)) { errs[i].n++; found = 1; break; }
            if (!found && nerr < 200) { snprintf(errs[nerr].msg, sizeof errs[nerr].msg, "%s", key); errs[nerr].n = 1; nerr++; }
            if (failed <= 8) printf("RUN FAIL %s -> %s\n", line, L->errmsg);
        }
    }
    printf("files=%d loaded=%d main-chunk-ran-ok=%d failed=%d instructions=%llu\n", total, loaded, ran, failed, L->insn_count);
    for (int i = 0; i < nerr; i++) printf("  %3dx %s\n", errs[i].n, errs[i].msg);
    VMGCStats gs = vm_gc_stats(); size_t before = vm_gc_bytes();
    L->top = L->stack + 1; L->depth = 0; vm_gc_collect(L);
    printf("heap: %zu KB before final collect, %zu KB live after (all 621 scripts' globals kept); %lu automatic collections\n",
           before / 1024, vm_gc_bytes() / 1024, gs.collections);
    fclose(lf); vm_free(L);
    return (total > 0 && loaded == total && failed == 0) ? 0 : 1;
}
