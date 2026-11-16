#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef VMTEST_LOG
/* Vita build: report lines go to the app log (one open/append/close per line), not to stdout */
#include "applog.h"
#define printf log_printf
static double now_s(void) { return log_now(); }
#else
#include <time.h>
static double now_s(void) { return (double)clock() / CLOCKS_PER_SEC; }   /* CPU time, PC only */
#endif
/* --- stubs standing in for the C++ engine --- */
static Table *stubmeta;
static Value newstub(VM *L) { Table *t = vm_newtable(); vm_setmeta(t, stubmeta); (void)L; return vtab(t); }
static int stub_index(VM *L, Value *a, int n) {
    (void)n; Value s = newstub(L);
    if (a[0].t == T_TABLE) table_set(L, a[0].v.h, a[1], s);
    return vm_ret(L, s);
}
static int stub_call(VM *L, Value *a, int n) { (void)a; (void)n; return vm_ret(L, newstub(L)); }
static int stub_noop(VM *L, Value *a, int n) { (void)L; (void)a; (void)n; return 0; }
/* scripts are read through the VM's own reader (vm_readfile), so a host read hook (the pak) applies here too */
static int rd(const char *rel, uint8_t **buf, size_t *len) { *buf = vm_readfile(rel, len); return *buf != NULL; }

#ifdef VMTEST_PAK
/* Built with src/res: argv[1] may be a pak or a directory holding main.pak (fs_mount), and a file list of "-"
 * means "every scripts/...luc file in the pak, scripts/common.luc first, the rest in strcmp order" - the same list
 * scripts/run_vmtest.sh writes with LC_ALL=C sort. Used by the Vita build and by make test when a pak exists. */
#include "fs.h"
static unsigned char *pak_hook(const char *rel, size_t *len) { return fs_read(rel, len); }
static int cmpstr(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
static int ends_luc(const char *s) {
    size_t n = strlen(s);
    return n > 4 && s[n - 4] == '.' && (s[n - 3] | 32) == 'l' && (s[n - 2] | 32) == 'u' && (s[n - 1] | 32) == 'c';
}
/* malloc'd array of names (pointing into the pak index), count in *n */
static const char **pak_script_list(int *n) {
    int cnt = fs_pak_files(), k = 0; const char **v = malloc(sizeof *v * (size_t)(cnt + 1));
    if (!v) return NULL;
    for (int i = 0; i < cnt; i++) {
        const char *nm = fs_pak_name(i);
        if (strncmp(nm, "scripts/", 8) == 0 && ends_luc(nm) && strcmp(nm, "scripts/common.luc") != 0) v[k++] = nm;
    }
    qsort(v, (size_t)k, sizeof *v, cmpstr);
    if (fs_exists("scripts/common.luc")) { memmove(v + 1, v, sizeof *v * (size_t)k); v[0] = "scripts/common.luc"; k++; }
    *n = k; return v;
}
#endif
typedef struct { char msg[200]; int n; } Err;

/* GC under steady garbage, like a running game: the game's own DupTable copies a 2000-entry table `rounds` times
 * and every copy is dropped at once, on top of the live heap of all loaded scripts. */
static int churn_test(VM *L, int rounds) {   /* returns the number of failed calls */
    Value dup = table_gets(L->globals, "DupTable");
    if (dup.t != T_LFUNC) { printf("gc churn: DupTable not loaded\n"); return 1; }
    Table *big = vm_newtable();
    table_sets(L, L->registry, "churn_src", vtab(big));          /* held from C: rooted */
    for (int i = 0; i < 2000; i++) { char k[32]; snprintf(k, sizeof k, "key%d", i); table_set(L, big, vnum(i), vstr(vm_cstr(k))); }
    VMGCStats g0 = vm_gc_stats();
    double t0 = now_s();
    int errors = 0;
    for (int i = 0; i < rounds; i++) {
        Value *base = L->stack + 1; L->depth = 0;
        base[0] = dup; base[1] = vtab(big); L->top = base + 2;
        if (vm_pcall(L, base, 1) < 0 && errors++ == 0) printf("gc churn: DupTable error: %s\n", L->errmsg);
    }
    double t = now_s() - t0;
    VMGCStats g1 = vm_gc_stats();
    unsigned long n = g1.automatic - g0.automatic;
    printf("gc churn: %d copies, %lu automatic collections, %.1f ms collecting (longest %.1f ms, mean %.2f ms) of %.1f ms, "
           "peak %lu KB\n", rounds, n, (g1.seconds - g0.seconds) * 1e3, g1.longest * 1e3,
           n ? (g1.seconds - g0.seconds) * 1e3 / (double)n : 0.0, t * 1e3, (unsigned long)(g1.peak / 1024));
    table_sets(L, L->registry, "churn_src", NILV);
    L->top = L->stack + 1;
    return errors;
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: vmtest <extracted_root|pak> <filelist|-> [churn_rounds [gc_pause]]\n"); return 2; }
    int churn = argc > 3 ? atoi(argv[3]) : 0;
    if (argc > 4) vm_gc_setparam(0, atoi(argv[4]));
    vm_script_root = argv[1];
    vm_gc_clock = now_s;
    double t_start = now_s();
    const char **plist = NULL; int pn = 0, pi = 0;
#ifdef VMTEST_PAK
    { char err[400]; if (fs_mount(argv[1], err, sizeof err) != 0) { printf("mount failed: %s\n", err); return 2; } }
    printf("data: %s\n", fs_pak_path() ? fs_pak_path() : fs_root());
    vm_read_hook = pak_hook; vm_script_root = fs_root();
    if (strcmp(argv[2], "-") == 0) {
        if (!fs_pak_path()) { printf("file list '-' needs a pak\n"); return 2; }
        plist = pak_script_list(&pn);
    }
#endif
    /* script directories, so getclass() can load a base class that sorts after its subclass */
    static const char *sp[] = {"", "scripts/", "scripts/common/", "scripts/effects/", "scripts/treasures/",
        "scripts/creatures/", "scripts/MiniGames/", "scripts/attacks/", "scripts/defenses/", "scripts/items/",
        "scripts/tiles/", "scripts/arenas/", "scripts/books/", "scripts/packs/", NULL};
    for (int i = 0; sp[i] || (vm_searchpath[i] = NULL, 0); i++) vm_searchpath[i] = sp[i];
    VM *L = vm_new(); vm_openlibs(L);
    stubmeta = vm_newtable();
    table_sets(L, stubmeta, "__index", vcf(stub_index)); table_sets(L, stubmeta, "__call", vcf(stub_call));
    table_sets(L, L->registry, "stubmeta", vtab(stubmeta));   /* held from C: must be rooted for the GC */
    Table *gm = vm_newtable(); table_sets(L, gm, "__index", vcf(stub_index)); vm_setmeta(L->globals, gm);
    vm_register(L, "RegisterLinkedClass", stub_noop);   /* real one comes from ClassLink.lua once loaded */
    FILE *lf = plist ? NULL : fopen(argv[2], "r"); char line[1024];
    if (!lf && !plist) { printf("cannot open %s\n", argv[2]); vm_free(L); return 2; }
    int total = 0, loaded = 0, ran = 0, failed = 0;
    Err errs[200]; int nerr = 0;
    while (plist ? (pi < pn && snprintf(line, sizeof line, "%s", plist[pi++]) >= 0) : fgets(line, sizeof line, lf) != NULL) {
        line[strcspn(line, "\r\n")] = 0; if (!*line) continue; total++;
        uint8_t *buf; size_t len; if (!rd(line, &buf, &len)) { printf("cannot read %s\n", line); continue; }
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
    double t_run = now_s() - t_start;
    VMGCStats gs = vm_gc_stats(); size_t before = vm_gc_bytes();
    if (churn > 0) {      /* the churn runs on frozen code: protos and their strings are skipped by marking and sweeping, and must survive every collection after */
        L->top = L->stack + 1; L->depth = 0;
        size_t fz = vm_gc_freeze(L);
        printf("gc freeze: %lu KB of code frozen, heap %lu KB\n", (unsigned long)(fz / 1024), (unsigned long)(vm_gc_bytes() / 1024));
        if (fz == 0) { printf("FAIL gc freeze: nothing frozen\n"); return 1; }
    }
    int churn_errors = churn > 0 ? churn_test(L, churn) : 0;
    L->top = L->stack + 1; L->depth = 0;
    double t0 = now_s(); vm_gc_collect(L); double t_final = now_s() - t0;
    printf("heap: %lu KB before final collect, %lu KB live after (all scripts' globals kept), peak %lu KB\n",
           (unsigned long)(before / 1024), (unsigned long)(vm_gc_bytes() / 1024), (unsigned long)(gs.peak / 1024));
    printf("gc: %lu automatic + %lu explicit collections, %.1f ms collecting (longest %.1f ms) of %.1f ms; "
           "final full collect %.1f ms; next automatic at %lu KB\n",
           gs.automatic, gs.collections - gs.automatic, gs.seconds * 1e3, gs.longest * 1e3, t_run * 1e3, t_final * 1e3,
           (unsigned long)(vm_gc_stats().threshold / 1024));
    if (lf) fclose(lf);
    free(plist); vm_free(L);
    return (total > 0 && loaded == total && failed == 0 && churn_errors == 0) ? 0 : 1;
}
