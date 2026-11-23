/* vmcall.c - regression tests that call real game script functions (and VM natives) and check results.
 * Expected values were worked out by hand from the bytecode (tools/dis.py) and Lua 5.0 semantics.
 * Exit status is the number of failed checks (0 = all passed). */
#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- stubs standing in for the C++ engine: any unknown global/field is a callable stub table --- */
static Table *stubmeta;
static Value newstub(void) { Table *t = vm_newtable(); vm_setmeta(t, stubmeta); return vtab(t); }
static int stub_index(VM *L, Value *a, int n) {
    (void)n; Value s = newstub();
    if (a[0].t == T_TABLE) table_set(L, a[0].v.h, a[1], s);
    return vm_ret(L, s);
}
static int stub_call(VM *L, Value *a, int n) { (void)a; (void)n; return vm_ret(L, newstub()); }
static int stub_noop(VM *L, Value *a, int n) { (void)L; (void)a; (void)n; return 0; }
/* method used by the loadstring test: returns (self == the receiver table, first argument) */
static Table *gobj;
static int obj_get(VM *L, Value *a, int n) {
    L->rbuf[0] = vbool(n > 0 && a[0].t == T_TABLE && a[0].v.h == gobj); L->rbuf[1] = n > 1 ? a[1] : NILV; return 2;
}

/* --- deterministic rendering: array part first, then other keys sorted by their rendering --- */
typedef struct { char *b; size_t n, cap; } Buf;
static void put(Buf *o, const char *s) {
    size_t l = strlen(s);
    if (o->n + l + 1 > o->cap) { o->cap = (o->n + l + 1) * 2; o->b = realloc(o->b, o->cap); }
    memcpy(o->b + o->n, s, l + 1); o->n += l;
}
static void render(VM *L, Buf *o, Value v, int depth);
static int cmpstr(const void *x, const void *y) { return strcmp(*(char *const *)x, *(char *const *)y); }
static void render(VM *L, Buf *o, Value v, int depth) {
    char nb[64];
    if (v.t == T_STR) { put(o, "\""); for (const char *c = v.v.s->s; *c; c++) { char e[8]; if (*c == '\n') put(o, "\\n"); else if (*c == '\r') put(o, "\\r"); else if (*c == '\t') put(o, "\\t"); else { e[0] = *c; e[1] = 0; put(o, e); } } put(o, "\""); return; }
    if (v.t == T_LFUNC) { put(o, "function"); return; }
    if (v.t == T_CFUNC) { put(o, "builtin"); return; }
    if (v.t != T_TABLE) { put(o, vm_tostr(L, v, nb, sizeof nb)); return; }
    if (depth > 2) { put(o, "{...}"); return; }
    Table *t = v.v.h; int len = 0;                 /* 0-based dialect: the array part starts at 0 */
    while (table_get(t, vnum(len)).t != T_NIL) len++;
    put(o, "{");
    for (int i = 0; i < len; i++) { if (i) put(o, ","); render(L, o, table_get(t, vnum(i)), depth + 1); }
    char *items[512]; int ni = 0; Value k = NILV, val;
    while (table_next(t, k, &k, &val) > 0 && ni < 512) {
        if (k.t == T_NUM && k.v.n >= 0 && k.v.n < len && k.v.n == (int)k.v.n) continue;
        Buf e = {0}; if (k.t == T_STR) put(&e, k.v.s->s); else { put(&e, "["); render(L, &e, k, 9); put(&e, "]"); }
        put(&e, "="); render(L, &e, val, depth + 1); items[ni++] = e.b;
    }
    qsort(items, (size_t)ni, sizeof *items, cmpstr);
    for (int i = 0; i < ni; i++) { if (len || i) put(o, ","); put(o, items[i]); free(items[i]); }
    put(o, "}");
}
static Value getpath(VM *L, const char *path) {
    char buf[200]; snprintf(buf, sizeof buf, "%s", path);
    Value cur = vtab(L->globals);
    for (char *tok = strtok(buf, "."); tok; tok = strtok(NULL, ".")) {
        if (cur.t != T_TABLE) return NILV;
        cur = table_gets(cur.v.h, tok);
    }
    return cur;
}
/* tiny literal parser for arguments: number | "str" | nil | true | false | {a,b,k=v} (one level, 0-based) */
static Value mk(VM *L, const char *s) {
    while (*s == ' ') s++;
    if (*s == '"') { size_t n = strlen(s); return vstr(vm_str(s + 1, n - 2)); }
    if (*s == '{') {
        Table *t = vm_newtable(); char buf[512]; snprintf(buf, sizeof buf, "%s", s + 1);
        char *end = strrchr(buf, '}'); if (end) *end = 0; int idx = 0; char *save;
        for (char *tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
            char *eq = strchr(tok, '=');
            if (eq) { *eq = 0; char *kk = tok; while (*kk == ' ') kk++; table_sets(L, t, kk, mk(L, eq + 1)); }
            else table_set(L, t, vnum(idx++), mk(L, tok));
        }
        return vtab(t);
    }
    if (!strcmp(s, "nil")) return NILV;
    if (!strcmp(s, "true")) return vbool(1);
    if (!strcmp(s, "false")) return vbool(0);
    return vnum(atof(s));
}

static int npass, nfail;
static void check(const char *what, const char *got, const char *want) {
    if (!strcmp(got, want)) { npass++; printf("ok   %s\n", what); }
    else { nfail++; printf("FAIL %s\n     got:  %s\n     want: %s\n", what, got, want); }
}
/* call f with the given Values; render all results comma-separated (or "ERROR <msg>") */
static void callv(VM *L, Value f, Value *args, int n, Buf *o) {
    Value *base = L->stack + 1000; L->top = base; L->depth = 0;
    base[0] = f; for (int i = 0; i < n; i++) base[i + 1] = args[i];
    L->top = base + n + 1;
    int r = vm_pcall(L, base, n);
    if (r < 0) { put(o, "ERROR "); put(o, L->errmsg); return; }
    for (int i = 0; i < r; i++) { if (i) put(o, ","); render(L, o, base[i], 0); }
}
/* check fn(args...) where fn is a dotted global path and args are literals */
static void expect(VM *L, const char *fn, const char *argspec, const char *want) {
    Value args[8]; int n = 0; char buf[400], what[500];
    snprintf(buf, sizeof buf, "%s", argspec);
    /* split on top-level ';' so literals may contain commas */
    for (char *p = buf, *q; *p && n < 8; p = q) {
        q = strchr(p, ';'); if (q) *q++ = 0; else q = p + strlen(p);
        args[n++] = mk(L, p);
    }
    snprintf(what, sizeof what, "%s(%s)", fn, argspec);
    Value f = getpath(L, fn); Buf o = {0}; put(&o, "");
    if (f.t == T_NIL) put(&o, "<not defined>"); else callv(L, f, args, n, &o);
    check(what, o.b, want); free(o.b);
}
/* check the result of running a source string through loadstring() and calling it */
static void expect_src(VM *L, const char *src, const char *want) {
    Value a = vstr(vm_cstr(src)); Buf o = {0}; put(&o, ""); char what[300];
    callv(L, getpath(L, "loadstring"), &a, 1, &o);
    Value *res = L->stack + 1000;
    if (res[0].t == T_LFUNC) { free(o.b); o = (Buf){0}; put(&o, ""); callv(L, res[0], NULL, 0, &o); }
    else if (res[0].t == T_NIL && res[1].t == T_STR) { free(o.b); o = (Buf){0}; put(&o, "ERROR "); put(&o, res[1].v.s->s); }
    snprintf(what, sizeof what, "loadstring(\"%s\")()", src);
    check(what, o.b, want); free(o.b);
}
static void expect_val(VM *L, const char *what, Value v, const char *want) {
    Buf o = {0}; put(&o, ""); render(L, &o, v, 0); check(what, o.b, want); free(o.b);
}
static int run_script(VM *L, const char *rel) {
    Value a = vstr(vm_cstr(rel)); Buf o = {0}; put(&o, "");
    callv(L, getpath(L, "dofile"), &a, 1, &o);
    int ok = strncmp(o.b, "ERROR", 5) != 0;
    if (!ok) printf("     (loading %s: %s)\n", rel, o.b);
    free(o.b); return ok;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: vmcall <extracted_root>\n"); return 2; }
    vm_script_root = argv[1];
    static const char *sp[] = {"", "scripts/", "scripts/common/", "scripts/effects/", "scripts/treasures/",
        "scripts/creatures/", "scripts/MiniGames/", NULL};
    for (int i = 0; sp[i] || (vm_searchpath[i] = NULL, 0); i++) vm_searchpath[i] = sp[i];
    VM *L = vm_new(); vm_openlibs(L);
    stubmeta = vm_newtable(); table_sets(L, stubmeta, "__index", vcf(stub_index)); table_sets(L, stubmeta, "__call", vcf(stub_call));
    table_sets(L, L->registry, "stubmeta", vtab(stubmeta));
    Table *gm = vm_newtable(); table_sets(L, gm, "__index", vcf(stub_index)); vm_setmeta(L->globals, gm);
    vm_register(L, "RegisterLinkedClass", stub_noop);
    if (!run_script(L, "scripts/common.luc")) return 1;
    printf("boot ok (common.luc + Common.luc executed)\n");

    puts("-- common.lua helpers (argument meanings read from the bytecode)");
    expect(L, "common.DegToRad", "180", "3.141529");                 /* the game's own pi constant */
    expect(L, "common.TableSize", "{a=1,b=2,c=3}", "3");
    expect(L, "common.DecimalRound", "3.14159;0.01", "3.14");        /* 2nd arg is a step, not digits */
    expect(L, "common.DecimalFloor", "3.14159;0.01", "3.14");
    expect(L, "common.DecimalCeil", "3.14159;0.01", "3.15");
    expect(L, "common.findlast", "\"/\";\"a/b/c.lua\"", "3");         /* findlast(char, str), 0-based */
    expect(L, "common.Trim", "\"  hi  \"", "\"hi\"");

    puts("-- generic for with two variables (TFORLOOP)");
    {   Value dst = mk(L, "{1,2,3}"), src = mk(L, "{4,5}"), args[2] = {dst, src}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "common.AppendTable"), args, 2, &o); free(o.b);
        expect_val(L, "common.AppendTable({1,2,3}, {4,5}) leaves dst", dst, "{1,2,3,4,5}"); }
    expect(L, "DupTable", "{10,20,x=7}", "{10,20,x=7}");
    {   Value dst = vtab(vm_newtable()), args[2] = {mk(L, "{5,6,k=9}"), dst}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "common.DeepCopy"), args, 2, &o); free(o.b);
        expect_val(L, "common.DeepCopy({5,6,k=9}, dst) fills dst", dst, "{5,6,k=9}"); }

    puts("-- table natives");
    expect(L, "table.contains", "{a=1};\"a\"", "true");
    expect(L, "table.contains", "{a=1};\"b\"", "false");
    expect(L, "table.contains", "{a=false};\"a\"", "true");
    {   Table *base = vm_newtable(); table_sets(L, base, "inherited", vnum(1));
        Table *mt = vm_newtable(); table_sets(L, mt, "__index", vtab(base));
        Table *obj = vm_newtable(); vm_setmeta(obj, mt);
        Value a[2] = {vtab(obj), vstr(vm_cstr("inherited"))}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.contains"), a, 2, &o); check("table.contains follows __index", o.b, "true"); free(o.b);
        a[0] = vtab(obj); a[1] = vstr(vm_cstr("inherited")); o = (Buf){0}; put(&o, "");
        callv(L, getpath(L, "table.rawcontains"), a, 2, &o); check("table.rawcontains ignores __index", o.b, "false"); free(o.b); }
    {   Value t = mk(L, "{10,20,30,40}"), a[2] = {t, vnum(2)}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.removeidx"), a, 2, &o); check("table.removeidx({10,20,30,40}, 2) returns (0-based)", o.b, "30"); free(o.b);
        expect_val(L, "table.removeidx shifts down", t, "{10,20,40}"); }
    {   Value t = mk(L, "{10,20,30}"), a[1] = {t}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.getn"), a, 1, &o); check("table.getn({10,20,30})", o.b, "3"); free(o.b);
        o = (Buf){0}; put(&o, ""); callv(L, getpath(L, "unpack"), a, 1, &o); check("unpack({10,20,30}) is 0-based", o.b, "10,20,30"); free(o.b); }
    {   Value t = mk(L, "{3,1,2}"), a[1] = {t}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.sort"), a, 1, &o); free(o.b); expect_val(L, "table.sort({3,1,2})", t, "{1,2,3}"); }
    {   Value t = mk(L, "{1,2,n=2}"), a[2] = {t, vnum(9)}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.insert"), a, 2, &o); free(o.b); expect_val(L, "table.insert updates n", t, "{1,2,9,n=3}"); }

    puts("-- string natives: PopCap 0-based sub/byte/find, Lua 5.0 patterns");
    expect(L, "string.sub", "\"hello\";1;3", "\"ell\"");               /* (start0, length) */
    expect(L, "string.sub", "\"hello\";2", "\"llo\"");
    expect(L, "string.sub", "\"hello\";0;99", "\"hello\"");
    expect(L, "string.sub", "\"hello\";9;1", "\"\"");
    expect(L, "string.byte", "\"AB\"", "65");
    expect(L, "string.byte", "\"AB\";1", "66");
    expect(L, "string.byte", "\"AB\";2", "");
    expect(L, "string.find", "\"Cerberus (Boss)\";\"(Boss)\"", "10,13,\"Boss\"");   /* StatsBook: sub(name,0,p-2) */
    expect(L, "string.find", "\"BOOK1.luc\";\".luc\"", "5,8");           /* main.lua: sub(name,4,p-4) */
    expect(L, "string.find", "\"a.b\";\".\"", "0,0");                    /* '.' is any char */
    expect(L, "string.find", "\"a.b\";\".\";0;true", "1,1");             /* plain, 0-based init */
    expect(L, "string.find", "\"Lex_INIT\";\"_INIT\"", "3,7");
    expect(L, "string.find", "\"?&%+\";\"%&\"", "1,1");                 /* URLEncode-style use */
    expect(L, "string.find", "\"--x\";\"[%w]\"", "2,2");
    expect(L, "string.find", "\"Main Head\";\" \"", "4,4");
    expect(L, "string.find", "\"abc\";\"^b\"", "nil");
    expect(L, "string.find", "\"abc\";\"b\";2", "nil");
    expect(L, "string.find", "\"key = value\";\"(%w+) = (%w+)\"", "0,10,\"key\",\"value\"");
    expect(L, "string.find", "\"aaa\";\"a-$\"", "0,2");
    expect(L, "string.find", "\"f(a(b)c)\";\"%b()\"", "1,7");
    expect(L, "string.find", "\"x\";\"%\"", "ERROR malformed pattern (ends with `%')");
    expect(L, "string.tonum", "\"12\"", "12");
    expect(L, "string.tonum", "\" 0x10 \"", "16");
    expect(L, "string.tonum", "\"12abc\"", "nil");
    expect(L, "string.addslashes", "\"it's\"", "\"it\\'s\"");
    expect(L, "string.addslashes", "\"a\\b\"", "\"a\\\\b\"");
    expect(L, "URLEncode", "\"a b&c\"", "\"a+b%26c\"");

    puts("-- loadstring subset (the shapes the scripts build)");
    expect_src(L, "return 1, 'two', nil, true", "1,\"two\",nil,true");
    expect_src(L, "return string.upper('abc')", "\"ABC\"");
    expect_src(L, "return string.upper", "builtin");
    expect_src(L, "return (1)", "ERROR [string]:1: unexpected symbol");
    /* T45: StatsBook:MakeTempEnemy's "X.mPAM = 1" and "X.mResources = {mPAMFiles = {}}" */
    expect_src(L, "gLsT = gObj gLsT.mPAM = 1 return gObj.mPAM", "1");
    expect_src(L, "gObj.mResources = {mPAMFiles = {}, n = 2; s = 'x'} return gObj.mResources.n, gObj.mResources.s, gObj.mResources.mPAMFiles == nil", "ERROR [string]:1: `<eof>' expected");
    expect_src(L, "gObj.mResources = {mPAMFiles = {}, n = 2; s = 'x',} return gObj.mResources.n, gObj.mResources.s", "2,\"x\"");
    expect_src(L, "gObj['k'] = true; return gObj.k", "true");
    gobj = vm_newtable(); table_sets(L, gobj, "Get", vcf(obj_get)); table_sets(L, L->globals, "gObj", vtab(gobj));
    expect_src(L, "return gObj:Get(5)", "true,5");
    expect_src(L, "return gObj.Get(gObj, 'x')", "true,\"x\"");
    expect_src(L, "gObj:Get(1)", "");
    expect_src(L, "if x then end", "ERROR [string]:1: unsupported construct for this loadstring subset");
    expect_src(L, "gLsTmp = 5 return gLsTmp", "5");                 /* Book:EndChapter: "NAME = nil" */
    expect_src(L, "gLsTmp = nil return rawget(_G, 'gLsTmp')", "nil");     /* rawget: vmcall's stub globals answer a missing name */
    expect_src(L, "return gLsTmp == nil", "ERROR [string]:1: `<eof>' expected");

    puts("-- require / getclass / debug.getinfo / io");
    {   Value a = vstr(vm_cstr("QRand.lua")); Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "require"), &a, 1, &o); callv(L, getpath(L, "require"), &a, 1, &o); free(o.b);
        expect_val(L, "require caches in _LOADED", table_gets(table_gets(L->globals, "_LOADED").v.h, "QRand.lua"), "true"); }
    expect_src(L, "return getclass('LuaApp').classname", "\"LuaApp\"");
    expect_src(L, "return debug.getinfo(1)", "{currentline=1,linedefined=0,nups=0,short_src=\"[string \"return debug.getinfo(1)\"]\",source=\"return debug.getinfo(1)\",what=\"main\"}");
    expect(L, "io.open", "\"no/such/file.txt\"", "nil,\"no/such/file.txt\"");
    {   Value args[2] = {vstr(vm_cstr("scripts\\creatures\\Book1\\lore\\Alexander.lore")), vstr(vm_cstr("rt"))};
        Buf o = {0}; put(&o, ""); callv(L, getpath(L, "io.open"), args, 2, &o); free(o.b);
        Value f = L->stack[1000];
        if (f.t == T_TABLE) {
            Value m = table_get(f.v.h->meta ? table_gets(f.v.h->meta, "__index").v.h : f.v.h, vstr(vm_cstr("lines")));
            o = (Buf){0}; put(&o, ""); callv(L, m, &f, 1, &o); free(o.b);
            Value iter = L->stack[1000], st = L->stack[1001];
            Value ia[2] = {st, NILV}; o = (Buf){0}; put(&o, ""); callv(L, iter, ia, 2, &o);
            check("io.open(lore, \"rt\"):lines() first line, CRLF read as LF", o.b, "\"Son of Philip II of Macedon, Alexander extended his father's\"");
            free(o.b);
            Value cm = table_get(table_gets(f.v.h->meta, "__index").v.h, vstr(vm_cstr("close")));
            o = (Buf){0}; put(&o, ""); callv(L, cm, &f, 1, &o); check("file:close()", o.b, "true"); free(o.b);
        } else check("io.open(lore) returns a file", "nil", "file");
    }

    /* io round trip: write a file, read it back with *n, *l, *a (reads are served from memory, see io_open) */
    {   const char *old_w = vm_write_root; vm_write_root = vm_script_root;
        Buf o; Value args[3], f;
#define FMETH(name, nargs, ...) do { Value m_ = table_get(table_gets(f.v.h->meta, "__index").v.h, vstr(vm_cstr(name))); \
        Value a_[4] = {f, __VA_ARGS__}; o = (Buf){0}; put(&o, ""); callv(L, m_, a_, 1 + (nargs), &o); } while (0)
        args[0] = vstr(vm_cstr("vmcall-io.tmp")); args[1] = vstr(vm_cstr("w"));
        o = (Buf){0}; put(&o, ""); callv(L, getpath(L, "io.open"), args, 2, &o); free(o.b);
        f = L->stack[1000];
        if (f.t == T_TABLE) {
            FMETH("write", 2, vstr(vm_cstr("12.5 rest\r\nabc")), vnum(7)); check("file:write(s, 7)", o.b, "true"); free(o.b);
            FMETH("close", 0, NILV); free(o.b);
            args[1] = vstr(vm_cstr("r"));
            o = (Buf){0}; put(&o, ""); callv(L, getpath(L, "io.open"), args, 2, &o); free(o.b);
            f = L->stack[1000];
            FMETH("read", 1, vstr(vm_cstr("*n"))); check("read(\"*n\")", o.b, "12.5"); free(o.b);
            FMETH("read", 0, NILV); check("read() line, CR dropped in text mode", o.b, "\" rest\""); free(o.b);
            FMETH("read", 1, vstr(vm_cstr("*a"))); check("read(\"*a\") rest of file", o.b, "\"abc7\""); free(o.b);
            FMETH("read", 1, vstr(vm_cstr("*a"))); check("read(\"*a\") at EOF", o.b, "\"\""); free(o.b);
            FMETH("read", 0, NILV); check("read() at EOF", o.b, "nil"); free(o.b);
            FMETH("write", 1, vstr(vm_cstr("x"))); check("write on a read-only file", o.b, "nil,\"file not open for writing\""); free(o.b);
            FMETH("close", 0, NILV); check("close read file", o.b, "true"); free(o.b);
        } else check("io.open(tmp, \"w\") returns a file", "nil", "file");
#undef FMETH
        char tmp[1200]; snprintf(tmp, sizeof tmp, "%s/vmcall-io.tmp", vm_script_root); remove(tmp);
        vm_write_root = old_w;
    }

    puts("-- classes: static calls (op 36), SETMEMBER, self-call fallbacks");
    if (run_script(L, "scripts/GameApp.luc")) {
        Value cobj = mk(L, "{tag=\"cobj\"}"), a[2] = {getpath(L, "GameApp"), cobj}; Buf o = {0}; put(&o, "");
        callv(L, table_gets(getpath(L, "GameApp").v.h, "new"), a, 2, &o); free(o.b);
        Value inst = L->stack[1000];
        expect_val(L, "GameApp:new(cobj) -> base Init stores self.mCObj", table_gets(inst.v.h, "mCObj"), "{tag=\"cobj\"}");
        expect_val(L, "LuaApp.Init: bare gCApp = theCObj sets the global", getpath(L, "gCApp"), "{tag=\"cobj\"}");
        check("LuaApp.Init: bare gApp = self sets the global", getpath(L, "gApp").v.h == inst.v.h ? "same" : "different", "same");
        check("...and not a field of self", table_get(inst.v.h, vstr(vm_cstr("gApp"))).t == T_NIL ? "absent" : "present", "absent");
    }
    if (run_script(L, "scripts/creatures/PAMBasedEnemy.luc") && run_script(L, "scripts/creatures/Book2/dialog/FireSpirit.luc")) {
        Value t = mk(L, "{}"); table_sets(L, t.v.h, "mIntroDialogs", vtab(vm_newtable()));
        Buf o = {0}; put(&o, ""); callv(L, getpath(L, "InitFireSpiritDialog"), &t, 1, &o);
        if (!strncmp(o.b, "ERROR", 5)) printf("     (InitFireSpiritDialog: %s)\n", o.b);
        free(o.b);
        Value d1 = table_get(table_gets(t.v.h, "mIntroDialogs").v.h, vnum(0));   /* 0-based: first dialog */
        expect_val(L, "PAMBasedEnemy.SetInitialIntroText(t, ...) got t as self", d1.t == T_TABLE ? table_gets(d1.v.h, "mText") : NILV,
                   "\"That last guy wasn't so\\nnice, but I'm sure you'll\\ngive me some wishes!\"");
    }
    if (run_script(L, "scripts/treasures/TreasureBaseClass.luc") && run_script(L, "scripts/treasures/AegisOfAthena.luc")) {
        table_sets(L, L->globals, "gCApp", newstub());     /* engine object; the GameApp test replaced it */
        Value cls = getpath(L, "AegisOfAthena"); Buf o = {0}; put(&o, "");
        callv(L, table_gets(cls.v.h, "new"), &cls, 1, &o);
        if (strncmp(o.b, "{", 1)) printf("     (AegisOfAthena:new returned: %.200s)\n", o.b);
        free(o.b);
        Value inst = L->stack[1000];
        expect_val(L, "AegisOfAthena:new().mName", inst.t == T_TABLE ? table_gets(inst.v.h, "mName") : NILV, "\"Aegis of Athena\"");
        expect_val(L, "debug.getinfo(2).short_src names the subclass file", inst.t == T_TABLE ? table_gets(inst.v.h, "mSourceFile") : NILV,
                   "\"scripts\\treasures\\AegisOfAthena.lua\"");
    }

    puts("-- setprot 'i': case-insensitive reads (the scripts read gTileOverlayPAMS for gTileOverlayPAMs)");
    {   Table *t = vm_newtable();
        table_sets(L, L->globals, "icaseT", vtab(t));
        table_sets(L, t, "gFooBar", vnum(42));
        table_sets(L, t, "gfoobar2", vnum(7));
        expect_src(L, "return icaseT.GFOOBAR", "nil");                 /* no flag: plain Lua */
        expect_src(L, "setprot(icaseT, \"lid\")", "");
        expect_src(L, "return icaseT.GFOOBAR, icaseT.gfoobar, icaseT.gFooBar", "42,42,42");
        expect_src(L, "return icaseT.gFOOBAR2, icaseT.nothere", "7,nil");
        table_sets(L, t, "gfoobar", vnum(1));                          /* the exact key wins over a case match */
        expect_src(L, "return icaseT.gfoobar, icaseT.gFooBar", "1,42");
        table_sets(L, t, "LateKey", vnum(5));                          /* added after the index was built */
        expect_src(L, "return icaseT.latekey", "5");
        expect_src(L, "setprot(icaseT, \"\")", "");                    /* "" does not switch it off (unprotect/restore) */
        expect_src(L, "return icaseT.LATEKEY", "5");
        table_sets(L, L->globals, "icaseT", NILV);
    }

    puts("-- garbage collector");
    {   Value big = vtab(vm_newtable());
        for (int i = 0; i < 2000; i++) { char k[32]; snprintf(k, sizeof k, "key%d", i); table_set(L, big.v.h, vnum(i), vstr(vm_cstr(k))); }
        table_sets(L, L->registry, "gc_keep", big);
        vm_gc_collect(L); size_t base = vm_gc_bytes();      /* live data incl. the rooted table */
        /* size of one copy made by a real script function, kept alive */
        Buf o = {0}; put(&o, ""); callv(L, getpath(L, "DupTable"), &big, 1, &o); free(o.b);
        table_sets(L, L->registry, "gc_copy", L->stack[1000]);
        vm_gc_collect(L); size_t one = vm_gc_bytes() - base;
        table_sets(L, L->registry, "gc_copy", NILV);
        unsigned long c0 = vm_gc_stats().automatic;
        for (int round = 0; round < 50; round++) { o = (Buf){0}; put(&o, ""); callv(L, getpath(L, "DupTable"), &big, 1, &o); free(o.b); }
        vm_gc_collect(L); size_t after = vm_gc_bytes();
        printf("     heap: live %lu KB, one copy %lu KB, after 50 discarded copies + collect %lu KB (%lu automatic collections)\n",
               (unsigned long)(base / 1024), (unsigned long)(one / 1024), (unsigned long)(after / 1024), vm_gc_stats().automatic - c0);
        check("a copy of the 2000-entry table is a real allocation", one > 1000 * sizeof(Value) ? "yes" : "no", "yes");
        check("collect frees discarded copies (at most one may still sit in a stack slot)", after <= base + one + one / 4 ? "yes" : "no", "yes");
        Value e = table_get(big.v.h, vnum(1999));
        check("reachable table survives with its strings", e.t == T_STR ? e.v.s->s : "(lost)", "key1999");
        table_sets(L, L->registry, "gc_keep", NILV);
        vm_gc_collect(L);
        check("unreferenced table is freed", vm_gc_bytes() < after ? "yes" : "no", "yes");
    }
    {   /* collect from inside a callback: the sort's working copy lives on the VM stack and must survive */
        Value t = vtab(vm_newtable());
        for (int i = 0; i < 40; i++) { char k[32]; snprintf(k, sizeof k, "s%02d", i); table_set(L, t.v.h, vnum(i), vstr(vm_cstr(k))); }
        Value a[2] = {t, getpath(L, "collectgarbage")}; Buf o = {0}; put(&o, "");
        callv(L, getpath(L, "table.sort"), a, 2, &o); free(o.b);
        int ok = 1, seen[40] = {0};
        for (int i = 0; i < 40; i++) { Value v = table_get(t.v.h, vnum(i)); int k;
            if (v.t != T_STR || sscanf(v.v.s->s, "s%d", &k) != 1 || k < 0 || k >= 40 || seen[k]++) ok = 0; }
        check("table.sort with collectgarbage as comparator keeps every element", ok ? "yes" : "no", "yes");
    }
    expect(L, "collectgarbage", "\"setpause\";150", "200");
    expect(L, "collectgarbage", "\"setpause\";200", "150");

    printf("%d passed, %d failed\n", npass, nfail);
    fflush(stdout); vm_free(L);
    return nfail;
}
