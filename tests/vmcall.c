#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int stub_noop(VM *L, Value *a, int n) { (void)L; (void)a; (void)n; return 0; }
static Table *stubmeta;
static int stub_index(VM *L, Value *a, int n) { (void)n; Table *t = vm_newtable(); t->meta = stubmeta; if (a[0].t == T_TABLE) table_set(L, a[0].v.h, a[1], vtab(t)); return vm_ret(L, vtab(t)); }
static int stub_call(VM *L, Value *a, int n) { (void)a; (void)n; Table *t = vm_newtable(); t->meta = stubmeta; return vm_ret(L, vtab(t)); }
static void show(VM *L, Value v, int depth) {
    char b[64];
    if (v.t == T_TABLE && depth < 3) {
        Table *t = v.v.h; Value k = NILV, val; printf("{");
        int first = 1; while (table_next(t, k, &k, &val) > 0) { if (!first) printf(", "); first = 0; show(L, k, 9); printf("="); show(L, val, depth + 1); }
        printf("}");
    } else if (v.t == T_STR) printf("\"%s\"", v.v.s->s); else printf("%s", vm_tostr(L, v, b, sizeof b));
}
static Value getpath(VM *L, const char *path) {
    char buf[200]; strncpy(buf, path, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    Value cur = vtab(L->globals); char *tok = strtok(buf, ".");
    while (tok) { if (cur.t != T_TABLE) return NILV; cur = table_gets(cur.v.h, tok); tok = strtok(NULL, "."); }
    return cur;
}
static Value mk(VM *L, const char *spec);   /* tiny literal parser: number | "str" | {a,b,c} | {k=v} */
static Value mk(VM *L, const char *s) {
    while (*s == ' ') s++;
    if (*s == '"') { size_t n = strlen(s); return vstr(vm_str(s + 1, n - 2)); }
    if (*s == '{') {
        Table *t = vm_newtable(); char buf[512]; strncpy(buf, s + 1, sizeof buf - 1); buf[sizeof buf - 1] = 0;
        char *end = strrchr(buf, '}'); if (end) *end = 0; int idx = 1;
        char *save; for (char *tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            char *eq = strchr(tok, '=');
            if (eq) { *eq = 0; char *kk = tok; while (*kk == ' ') kk++; table_sets(L, t, kk, mk(L, eq + 1)); }
            else table_set(L, t, vnum(idx++), mk(L, tok));
        }
        return vtab(t);
    }
    if (!strcmp(s, "nil")) return NILV; if (!strcmp(s, "true")) return vbool(1); if (!strcmp(s, "false")) return vbool(0);
    return vnum(atof(s));
}
static void run(VM *L, const char *fn, const char **args, int n) {
    Value f = getpath(L, fn);
    printf("%s(", fn); for (int i = 0; i < n; i++) printf("%s%s", i ? ", " : "", args[i]); printf(") = ");
    if (f.t == T_NIL) { printf("<function not defined>\n"); return; }
    Value *base = L->stack + 1000; L->top = base; L->depth = 0;
    base[0] = f; for (int i = 0; i < n; i++) base[i + 1] = mk(L, args[i]); L->top = base + n + 1;
    int r = vm_pcall(L, base, n);
    if (r < 0) { printf("ERROR %s\n", L->errmsg); return; }
    if (r == 0) printf("(nothing)");
    for (int i = 0; i < r; i++) { if (i) printf(", "); show(L, base[i], 0); }
    printf("\n");
}
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: vmcall <extracted_root>\n"); return 2; }
    vm_script_root = argv[1];
    vm_searchpath[0] = ""; vm_searchpath[1] = "scripts/"; vm_searchpath[2] = "scripts/common/"; vm_searchpath[3] = NULL;
    VM *L = vm_new(); vm_openlibs(L);
    stubmeta = vm_newtable(); table_sets(L, stubmeta, "__index", vcf(stub_index)); table_sets(L, stubmeta, "__call", vcf(stub_call));
    Table *gm = vm_newtable(); table_sets(L, gm, "__index", vcf(stub_index)); L->globals->meta = gm;
    vm_register(L, "setprot", stub_noop); vm_register(L, "RegisterLinkedClass", stub_noop);
    const char *boot[] = {"scripts/common.luc"};
    char bootpath[1024]; snprintf(bootpath, sizeof bootpath, "%s/scripts/common.luc", argv[1]);
    Value *f = L->stack + 10; Proto *p; FILE *fp = fopen(bootpath, "rb"); (void)boot;
    if (!fp) { fprintf(stderr, "cannot open %s\n", bootpath); return 1; }
    fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET); uint8_t *buf = malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) return 1; fclose(fp);
    p = vm_load(L, buf, (size_t)sz); f->t = T_LFUNC; f->v.c = vm_closure(p); L->top = f + 1;
    if (vm_pcall(L, f, 0) < 0) { printf("boot failed: %s\n", L->errmsg); return 1; }
    printf("boot ok (common.luc + Common.luc executed)\n");
    { const char *a[] = {"180"}; run(L, "common.DegToRad", a, 1); }
    { const char *a[] = {"3.14159265358979"}; run(L, "common.RadToDeg", a, 1); }
    { const char *a[] = {"{a=1,b=2,c=3}"}; run(L, "common.TableSize", a, 1); }
    { const char *a[] = {"{10,20,30}", "20"}; run(L, "table.contains", a, 2); }
    { const char *a[] = {"{10,20,30}", "99"}; run(L, "table.contains", a, 2); }
    { const char *a[] = {"{10,20,30}", "2"}; run(L, "table.removeidx", a, 2); }
    { const char *a[] = {"{10,20,30}"}; run(L, "common.DeepCopy", a, 1); }
    { const char *a[] = {"3.14159", "2"}; run(L, "common.DecimalRound", a, 2); }
    { const char *a[] = {"3.14159", "2"}; run(L, "common.DecimalCeil", a, 2); }
    { const char *a[] = {"3.14159", "2"}; run(L, "common.DecimalFloor", a, 2); }
    { const char *a[] = {"\"abc\""}; run(L, "string.upper", a, 1); }
    { const char *a[] = {"\"a/b/c.lua\"", "\"/\""}; run(L, "common.findlast", a, 2); }
    { const char *a[] = {"{1,2,3}", "{4,5}"}; run(L, "common.AppendTable", a, 2); }
    printf("instructions executed: %llu\n", L->insn_count);
    return 0;
}
