/* lcompile.c - compiler for the small Lua subset the game passes to loadstring().
 *
 * The scripts only build source strings out of global/class names (23 call sites, all checked with
 * tools/dis.py; the names come from script names and class names in data):
 *     "return NAME"   "return NAME:new()"   "NAME:LoadResources()"   "return __Book1GetFullEnemyList()"   "NAME = nil" (Book:EndChapter
 *     unloads the chapter's classes and their _mt tables this way)
 * Supported grammar (anything else is reported as a syntax error, like loadstring does):
 *     chunk    := { stat [';'] }
 *     stat     := 'return' [explist] | callexp | Name '=' exp | prefixexp ('.' Name | '[' exp ']') '=' exp
 *     explist  := exp { ',' exp }
 *     exp      := nil | true | false | Number | String | '-' Number | prefixexp | '{' [Name '=' exp {(',' | ';') Name '=' exp} [',' | ';']] '}'
 * T45: the field assignment and the record constructor are for StatsBook:MakeTempEnemy ("X.mPAM = 1", "X.mResources = {mPAMFiles = {}}").
 *     prefixexp:= Name { '.' Name | '[' exp ']' | ':' Name args | args }
 *     args     := '(' [explist] ')' | String
 * The output is ordinary bytecode in the game's dialect, so the result is a normal Lua function. */
#include "lvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

enum { OP_LOADK = 1, OP_LOADBOOL = 2, OP_LOADNIL = 3, OP_GETGLOBAL = 5, OP_GETTABLE = 6, OP_SETGLOBAL = 7, OP_SETTABLE = 9, OP_NEWTABLE = 10, OP_SELF = 11,
       OP_UNM = 18, OP_CALL = 27, OP_RETURN = 29 };
#define MAXK 4096
#define MAXCODE 4096
#define RKMAX 250   /* operand values >= 250 are constants */

typedef enum { TK_EOF, TK_NAME, TK_NUM, TK_STR, TK_SYM, TK_RETURN, TK_NIL, TK_TRUE, TK_FALSE } TokT;
typedef struct {
    const char *p, *end; TokT t; char sym;
    char buf[512]; size_t blen; double num;
    Value k[MAXK]; int nk;
    uint32_t code[MAXCODE]; int ncode;
    int freereg, maxreg;
    char *err; size_t errsz; jmp_buf jb;
} C;

static void fail(C *c, const char *msg) {
    snprintf(c->err, c->errsz, "[string]:1: %s", msg);
    longjmp(c->jb, 1);
}
static void next(C *c) {
    while (c->p < c->end && isspace((unsigned char)*c->p)) c->p++;
    if (c->p >= c->end) { c->t = TK_EOF; return; }
    char ch = *c->p;
    if (isalpha((unsigned char)ch) || ch == '_') {
        c->blen = 0;
        while (c->p < c->end && (isalnum((unsigned char)*c->p) || *c->p == '_')) {
            if (c->blen >= sizeof c->buf - 1) fail(c, "name too long");
            c->buf[c->blen++] = *c->p++;
        }
        c->buf[c->blen] = 0;
        if (!strcmp(c->buf, "return")) c->t = TK_RETURN;
        else if (!strcmp(c->buf, "nil")) c->t = TK_NIL;
        else if (!strcmp(c->buf, "true")) c->t = TK_TRUE;
        else if (!strcmp(c->buf, "false")) c->t = TK_FALSE;
        else if (!strcmp(c->buf, "and") || !strcmp(c->buf, "or") || !strcmp(c->buf, "not") || !strcmp(c->buf, "function") ||
                 !strcmp(c->buf, "local") || !strcmp(c->buf, "if") || !strcmp(c->buf, "for") || !strcmp(c->buf, "while") ||
                 !strcmp(c->buf, "end") || !strcmp(c->buf, "do") || !strcmp(c->buf, "then") || !strcmp(c->buf, "else") ||
                 !strcmp(c->buf, "elseif") || !strcmp(c->buf, "repeat") || !strcmp(c->buf, "until") || !strcmp(c->buf, "in") ||
                 !strcmp(c->buf, "break"))
            fail(c, "unsupported construct for this loadstring subset");
        else c->t = TK_NAME;
        return;
    }
    if (isdigit((unsigned char)ch) || (ch == '.' && c->p + 1 < c->end && isdigit((unsigned char)c->p[1]))) {
        char tmp[64]; size_t n = 0;
        while (c->p < c->end && (isalnum((unsigned char)*c->p) || *c->p == '.' ||
               ((*c->p == '-' || *c->p == '+') && n && (tmp[n - 1] == 'e' || tmp[n - 1] == 'E')))) {
            if (n >= sizeof tmp - 1) fail(c, "malformed number");
            tmp[n++] = *c->p++;
        }
        tmp[n] = 0; char *e; c->num = strtod(tmp, &e);
        if (*e) fail(c, "malformed number");
        c->t = TK_NUM; return;
    }
    if (ch == '"' || ch == '\'') {
        char q = *c->p++; c->blen = 0;
        while (c->p < c->end && *c->p != q) {
            char x = *c->p++;
            if (x == '\n') fail(c, "unfinished string");
            if (x == '\\' && c->p < c->end) {
                x = *c->p++;
                switch (x) {
                case 'n': x = '\n'; break; case 't': x = '\t'; break; case 'r': x = '\r'; break;
                case 'a': x = '\a'; break; case 'b': x = '\b'; break; case 'f': x = '\f'; break; case 'v': x = '\v'; break;
                default:
                    if (isdigit((unsigned char)x)) {
                        int v = x - '0', i = 1;
                        while (i < 3 && c->p < c->end && isdigit((unsigned char)*c->p)) { v = v * 10 + (*c->p++ - '0'); i++; }
                        if (v > 255) fail(c, "escape sequence too large");
                        x = (char)v;
                    }
                }
            }
            if (c->blen >= sizeof c->buf - 1) fail(c, "string too long");
            c->buf[c->blen++] = x;
        }
        if (c->p >= c->end) fail(c, "unfinished string");
        c->p++; c->buf[c->blen] = 0; c->t = TK_STR; return;
    }
    if (strchr("().:[],;-={}", ch)) { c->t = TK_SYM; c->sym = ch; c->p++; return; }   /* { } : T45 constructors */
    fail(c, "unexpected symbol");
}
static int issym(C *c, char s) { return c->t == TK_SYM && c->sym == s; }
static void expect(C *c, char s) { if (!issym(c, s)) { char m[48]; snprintf(m, sizeof m, "`%c' expected", s); fail(c, m); } next(c); }

static int addk(C *c, Value v) {
    for (int i = 0; i < c->nk; i++)
        if (c->k[i].t == v.t && (v.t == T_NUM ? c->k[i].v.n == v.v.n : c->k[i].v.u == v.v.u)) return i;
    if (c->nk >= MAXK) fail(c, "too many constants");
    c->k[c->nk] = v; return c->nk++;
}
static int kstr(C *c) { return addk(c, vstr(vm_str(c->buf, c->blen))); }
static void emit(C *c, int op, int a, int b, int cc) {
    if (c->ncode >= MAXCODE) fail(c, "code too long");
    c->code[c->ncode++] = (uint32_t)op | ((uint32_t)cc << 6) | ((uint32_t)b << 15) | ((uint32_t)a << 24);
}
static void emitbx(C *c, int op, int a, int bx) {
    if (c->ncode >= MAXCODE) fail(c, "code too long");
    c->code[c->ncode++] = (uint32_t)op | ((uint32_t)bx << 6) | ((uint32_t)a << 24);
}
static int reserve(C *c) {
    int r = c->freereg++;
    if (c->freereg > 240) fail(c, "expression too complex");
    if (c->freereg > c->maxreg) c->maxreg = c->freereg;
    return r;
}
/* constant index as an RK operand, or loaded into register r */
static int rk(C *c, int ki, int r) { if (ki < RKMAX) return RKMAX + ki; emitbx(c, OP_LOADK, r, ki); return r; }

static int exp_(C *c, int multret);
/* arguments for a call on register f (callee in f, self possibly in f+1); returns the B operand */
static int args(C *c, int f, int nfixed) {
    int base = f + 1 + nfixed; c->freereg = base;
    if (c->t == TK_STR) { reserve(c); emitbx(c, OP_LOADK, base, kstr(c)); next(c); return nfixed + 2; }
    expect(c, '(');
    int n = 0, open = 0;
    if (!issym(c, ')')) {
        for (;;) {
            int r = reserve(c); (void)r;
            int last = 0;
            open = exp_(c, 1); n++;
            if (issym(c, ',')) { if (open) { /* not last: truncate to one value */
                    uint32_t *ins = &c->code[c->ncode - 1]; *ins = (*ins & ~(0x1ffu << 6)) | (2u << 6); open = 0; }
                next(c); continue; }
            (void)last; break;
        }
    }
    expect(c, ')');
    return open ? 0 : nfixed + n + 1;
}
/* compile a prefix expression into register r; returns 1 if it ends in a call left open (C=0). With *assigned (a statement), an accessor followed
 * by '=' compiles the assignment instead (*assigned = 1). */
static int prefixexp_a(C *c, int r, int multret, int *assigned);
static int prefixexp(C *c, int r, int multret) { return prefixexp_a(c, r, multret, NULL); }
static int prefixexp_a(C *c, int r, int multret, int *assigned) {
    if (c->t != TK_NAME) fail(c, "unexpected symbol");
    emitbx(c, OP_GETGLOBAL, r, kstr(c)); next(c);
    int open = 0;
    for (;;) {
        c->freereg = r + 1;
        if (issym(c, '.')) {
            next(c); if (c->t != TK_NAME) fail(c, "<name> expected");
            int key = rk(c, kstr(c), reserve(c)); next(c);
            if (assigned && issym(c, '=')) { next(c); int vr = reserve(c); exp_(c, 0); emit(c, OP_SETTABLE, r, key, vr); *assigned = 1; c->freereg = r + 1; return 0; }
            emit(c, OP_GETTABLE, r, r, key); open = 0;
        } else if (issym(c, '[')) {
            next(c); int kr = reserve(c);
            exp_(c, 0); expect(c, ']');
            if (assigned && issym(c, '=')) { next(c); int vr = reserve(c); exp_(c, 0); emit(c, OP_SETTABLE, r, kr, vr); *assigned = 1; c->freereg = r + 1; return 0; }
            emit(c, OP_GETTABLE, r, r, kr); open = 0;
        } else if (issym(c, ':')) {
            next(c); if (c->t != TK_NAME) fail(c, "<name> expected");
            int ki = kstr(c); next(c);
            reserve(c); reserve(c);
            emit(c, OP_SELF, r, r, rk(c, ki, r + 2));
            int b = args(c, r, 1);
            emit(c, OP_CALL, r, b, 2); open = 1;
        } else if (issym(c, '(') || c->t == TK_STR) {
            int b = args(c, r, 0);
            emit(c, OP_CALL, r, b, 2); open = 1;
        } else break;
    }
    c->freereg = r + 1;
    if (open && multret) { uint32_t *ins = &c->code[c->ncode - 1]; *ins &= ~(0x1ffu << 6); }   /* C=0: all results */
    return open && multret;
}
/* compile one expression into register freereg-1 (already reserved by the caller) */
static int exp_(C *c, int multret) {
    int r = c->freereg - 1;
    switch (c->t) {
    case TK_NIL: emit(c, OP_LOADNIL, r, r, 0); next(c); return 0;
    case TK_TRUE: emit(c, OP_LOADBOOL, r, 1, 0); next(c); return 0;
    case TK_FALSE: emit(c, OP_LOADBOOL, r, 0, 0); next(c); return 0;
    case TK_NUM: emitbx(c, OP_LOADK, r, addk(c, vnum(c->num))); next(c); return 0;
    case TK_STR: emitbx(c, OP_LOADK, r, kstr(c)); next(c); return 0;
    case TK_SYM:
        if (c->sym == '-') {
            next(c); if (c->t != TK_NUM) fail(c, "unsupported construct for this loadstring subset");
            emitbx(c, OP_LOADK, r, addk(c, vnum(-c->num))); next(c); return 0;
        }
        if (c->sym == '{') {                                   /* a record constructor (T45) */
            next(c);
            emit(c, OP_NEWTABLE, r, 0, 0);
            while (!issym(c, '}')) {
                if (c->t != TK_NAME) fail(c, "unsupported construct for this loadstring subset");
                c->freereg = r + 1;
                int key = rk(c, kstr(c), reserve(c)); next(c);
                expect(c, '=');
                int vr = reserve(c);
                exp_(c, 0);
                emit(c, OP_SETTABLE, r, key, vr);
                c->freereg = r + 1;
                if (issym(c, ',') || issym(c, ';')) next(c); else if (!issym(c, '}')) fail(c, "`}' expected");
            }
            next(c);
            return 0;
        }
        fail(c, "unexpected symbol"); return 0;
    case TK_NAME: return prefixexp(c, r, multret);
    default: fail(c, "unexpected symbol"); return 0;
    }
}

/* is the current Name followed by '=' (not "==")? Looks ahead without consuming. */
static int assign_ahead(C *c) {
    const char *q = c->p;
    while (q < c->end && isspace((unsigned char)*q)) q++;
    return q < c->end && *q == '=' && !(q + 1 < c->end && q[1] == '=');
}
Proto *vm_compile(VM *L, const char *src, size_t len, const char *chunkname, char *err, size_t errsz) {
    (void)L;
    C *c = (C *)calloc(1, sizeof(C));
    if (!c) { snprintf(err, errsz, "not enough memory"); return NULL; }
    c->p = src; c->end = src + len; c->err = err; c->errsz = errsz;
    if (setjmp(c->jb)) { free(c); return NULL; }
    next(c);
    int returned = 0;
    while (c->t != TK_EOF && !returned) {
        c->freereg = 0;
        if (c->t == TK_RETURN) {
            next(c); returned = 1;
            if (c->t == TK_EOF || issym(c, ';')) { emit(c, OP_RETURN, 0, 1, 0); }
            else {
                int n = 0, open = 0;
                for (;;) {
                    reserve(c); open = exp_(c, 1); n++;
                    if (!issym(c, ',')) break;
                    if (open) { uint32_t *ins = &c->code[c->ncode - 1]; *ins = (*ins & ~(0x1ffu << 6)) | (2u << 6); open = 0; }
                    next(c);
                }
                emit(c, OP_RETURN, 0, open ? 0 : n + 1, 0);
            }
        } else if (c->t == TK_NAME && assign_ahead(c)) {     /* Name '=' exp */
            int ki = kstr(c); next(c); next(c);
            int r = reserve(c);
            exp_(c, 0);
            emitbx(c, OP_SETGLOBAL, r, ki);
        } else {
            int r = reserve(c);
            size_t before = (size_t)c->ncode;
            int assigned = 0;
            prefixexp_a(c, r, 0, &assigned);
            if (assigned) { if (issym(c, ';')) next(c); continue; }     /* a.b = exp */
            uint32_t last = c->code[c->ncode - 1];
            if ((size_t)c->ncode == before || (last & 63) != OP_CALL) fail(c, "syntax error (statement must be a call)");
            c->code[c->ncode - 1] = (last & ~(0x1ffu << 6)) | (1u << 6);    /* C=1: discard results */
        }
        if (issym(c, ';')) next(c);
    }
    if (c->t != TK_EOF) fail(c, "`<eof>' expected");
    emit(c, OP_RETURN, 0, 1, 0);

    Proto *p = vm_newproto();
    p->src = vm_cstr(chunkname ? chunkname : "=(loadstring)");
    p->maxstack = c->maxreg + 2;
    p->nk = c->nk; p->k = (Value *)calloc((size_t)c->nk + 1, sizeof(Value));
    memcpy(p->k, c->k, (size_t)c->nk * sizeof(Value));
    p->ncode = c->ncode; p->code = (uint32_t *)malloc((size_t)c->ncode * 4);
    memcpy(p->code, c->code, (size_t)c->ncode * 4);
    p->nline = c->ncode; p->line = (int *)malloc((size_t)c->ncode * sizeof(int));
    for (int i = 0; i < c->ncode; i++) p->line[i] = 1;
    p->p = (Proto **)calloc(1, sizeof(Proto *));
    vm_gc_track((long)((size_t)c->nk * sizeof(Value) + (size_t)c->ncode * (4 + sizeof(int))));
    free(c);
    return p;
}
