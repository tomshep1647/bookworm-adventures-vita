"""Rough pseudo-Lua view of the game's bytecode, for reading call sites (not a real decompiler).

Usage: python3 tools/pseudo.py FILE.luc [-f NAME_OR_LINE]

Register values are substituted into expressions until a jump target (where they are reset to Rn), so straight-line
code reads like source. Conditions are printed as `if COND goto PC` with `::PC::` labels. Local names come from the
debug info. PopCap opcodes (docs/opcodes.md): 41 SETMEMBER prints as `self.k = v` (it may be a global, see there),
42 GETMEMBER as `self.k`, 43/44 as `self:k(...)`, 36 as `T.k` (static call).
"""
import sys
import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from luac50 import load


def D(ins):
    return ins & 63, (ins >> 24) & 0xff, (ins >> 15) & 0x1ff, (ins >> 6) & 0x1ff, (ins >> 6) & 0x3ffff


ARITH = {12: '+', 13: '-', 14: '*', 15: '/', 16: '^', 17: '%'}
CMP = {23: '==', 24: '<', 25: '<='}


def lit(v):
    if isinstance(v, str):
        return '"%s"' % v.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n')
    if isinstance(v, float) and v == int(v):
        return str(int(v))
    if v is None:
        return 'nil'
    if isinstance(v, bool):
        return 'true' if v else 'false'
    return str(v)


def ident(s):
    return isinstance(s, str) and s and (s[0].isalpha() or s[0] == '_') and all(ch.isalnum() or ch == '_' for ch in s)


def index(obj, key):
    if key.startswith('"') and ident(key[1:-1]):
        return '%s.%s' % (obj, key[1:-1])
    return '%s[%s]' % (obj, key)


def local_names(f, pc):
    """register -> local name active at pc (locals are allocated in order of their start)"""
    act = [l for l in f['locs'] if l[1] <= pc < l[2]]
    return {i: l[0] for i, l in enumerate(act)}


def pseudo(f, ind, name, out):
    p = ' ' * ind
    k = f['k']
    code = f['code']
    params = [l[0] for l in f['locs'][:f['np']]]
    out.append('%sfunction %s(%s%s)    -- %s:%d-%d' % (p, name, ', '.join(params), ', ...' if f['va'] else '',
                                                    f['src'] or '', f['line'], f['last']))
    targets = set()
    for pc, ins in enumerate(code):
        op, a, b, c, bx = D(ins)
        if op in (22, 30, 32):
            targets.add(pc + 1 + bx - 131071)
        if op in (23, 24, 25, 26):
            targets.add(pc + 2)
    ex = {}
    multi = []   # register holding the last open (multi-result) call
    names = {}   # child closure names

    def R(r, pc):
        ln = local_names(f, pc)
        if r in ln:
            return ln[r]
        return ex.get(r, 'R%d' % r)

    def RK(x, pc):
        return lit(k[x - 250]) if x >= 250 else R(x, pc)

    def setr(r, val, pc):
        ln = local_names(f, pc + 1)
        if r in ln:
            out.append('%s    %s = %s' % (p, ln[r], val))
            ex.pop(r, None)
        else:
            ex[r] = val
    for pc, ins in enumerate(code):
        op, a, b, c, bx = D(ins)
        if pc in targets:
            out.append('%s  ::%d::' % (p, pc))
            ex.clear()
        line = ''
        if op == 0:
            setr(a, R(b, pc), pc)
        elif op == 1:
            setr(a, lit(k[bx]), pc)
        elif op == 2:
            setr(a, 'true' if b else 'false', pc)
            if c:
                line = 'skip next'
        elif op == 3:
            for r in range(a, b + 1):
                setr(r, 'nil', pc)
        elif op == 4:
            setr(a, f['upn'][b] if b < len(f['upn']) else 'up%d' % b, pc)
        elif op in (5, 37):
            setr(a, str(k[bx]), pc)
        elif op == 6:
            setr(a, index(R(b, pc), RK(c, pc)), pc)
        elif op == 36:
            v = index(R(b, pc), RK(c, pc))
            if (a + 2) in ex:
                ex[a + 1] = ex[a + 2]
            setr(a, v, pc)
        elif op == 42:
            setr(a, 'self.%s' % k[bx], pc)
        elif op in (7, 39):
            line = '%s = %s' % (k[bx], R(a, pc))
            if a not in local_names(f, pc):
                ex[a] = str(k[bx])
        elif op == 41:
            line = 'self.%s = %s' % (k[bx], R(a, pc))
        elif op == 8:
            line = '%s = %s' % (f['upn'][b] if b < len(f['upn']) else 'up%d' % b, R(a, pc))
        elif op in (9, 38, 40):
            line = '%s = %s' % (index(R(a, pc), RK(b, pc)), RK(c, pc))
        elif op == 10:
            setr(a, '{}', pc)
        elif op == 11:
            obj = R(b, pc)
            ex[a + 1] = obj
            setr(a, '%s:%s' % (obj, RK(c, pc).strip('"')), pc)
        elif op == 43:
            ex[a + 1] = 'self'
            setr(a, 'self:%s' % RK(c, pc).strip('"'), pc)
        elif op in ARITH:
            setr(a, '(%s %s %s)' % (RK(b, pc), ARITH[op], RK(c, pc)), pc)
        elif op == 18:
            setr(a, '-%s' % R(b, pc), pc)
        elif op == 19:
            setr(a, 'not %s' % R(b, pc), pc)
        elif op == 20:
            setr(a, '#%s' % R(b, pc), pc)
        elif op == 21:
            setr(a, ' .. '.join(R(r, pc) for r in range(b, c + 1)), pc)
        elif op == 46:
            setr(a, 'int(%s)' % R(b, pc), pc)
        elif op == 22:
            line = 'goto %d' % (pc + 1 + bx - 131071)
        elif op in CMP:
            cond = '%s %s %s' % (RK(b, pc), CMP[op], RK(c, pc))
            # the following JMP is taken when (cond) == A
            line = 'if %s%s then (next jump)' % ('' if a else 'not ', '(%s)' % cond)
        elif op == 26:
            line = 'if %s%s then (next jump)' % ('' if c else 'not ', R(b, pc))
            if a != b:
                line += '  [%s = %s when taken]' % ('R%d' % a, R(b, pc))
        elif op in (27, 44, 28, 45):
            fn = R(a, pc)
            method = op in (44, 45) or (':' in fn and not fn.startswith('"'))
            first = a + 2 if method else a + 1
            if b == 0:
                last = multi[0] if multi else first
                args = [R(r, pc) for r in range(first, last + 1)]
            else:
                args = [R(r, pc) for r in range(first, a + b)]
            call = '%s(%s)' % (fn, ', '.join(args))
            if op in (28, 45):
                line = 'return ' + call
            elif c == 1:
                line = call
            elif c == 2:
                setr(a, call, pc)
            else:
                if c == 0:          # all results, consumed by the next call/return/setlist with B=0
                    ex[a] = call + '...'
                    multi[:] = [a]
                else:
                    outs = ['R%d' % r for r in range(a, a + c - 1)]
                    line = '%s = %s' % (', '.join(outs), call)
                    for r in range(a, a + c - 1):
                        ex.pop(r, None)
        elif op == 29:
            if b == 1:
                line = 'return'
            elif b == 0:
                last = multi[0] if multi else a
                line = 'return ' + ', '.join(R(r, pc) for r in range(a, last + 1))
            else:
                line = 'return ' + ', '.join(R(r, pc) for r in range(a, a + b - 1))
        elif op == 30:
            line = 'forloop %s -> %d' % (R(a, pc), pc + 1 + bx - 131071)
        elif op == 32:
            line = 'forprep %s -> %d' % (R(a, pc), pc + 1 + bx - 131071)
        elif op == 31:
            line = 'tforloop %s (%d results)' % (R(a, pc), c)
        elif op == 33:          # SETLIST: R(A)[...] = R(A+1) .. R(A+n), n = Bx % 32 + 1 (Lua 5.0 FPF = 32)
            items = [R(r, pc) for r in range(a + 1, a + 2 + bx % 32)]
            setr(a, '{%s}' % ', '.join(items), pc)
        elif op == 34:          # SETLISTO: up to the last open call's results
            last = multi[0] if multi else a
            items = [R(r, pc) for r in range(a + 1, last + 1)]
            setr(a, '{%s}' % ', '.join(items), pc)
        elif op == 35:
            pass
        elif op == 48:
            q = f['protos'][bx]
            setr(a, 'function<%d>' % q['line'], pc)
            j = pc + 1 + q['nups']
            if j < len(code):
                op2, a2, b2, c2, bx2 = D(code[j])
                if op2 in (7, 39, 41) and a2 == a:
                    names[bx] = str(k[bx2])
                elif op2 in (9, 40) and c2 == a and b2 >= 250:
                    names[bx] = str(k[b2 - 250])
        else:
            line = 'OP%d A=%d B=%d C=%d' % (op, a, b, c)
        if line:
            out.append('%s    %s' % (p, line))
    out.append('%send' % p)
    for i, q in enumerate(f['protos']):
        pseudo(q, ind + 2, names.get(i, '?'), out)


def select(out_lines, only):
    if only is None:
        return out_lines
    res, keep, depth = [], False, None
    for ln in out_lines:
        s = ln.lstrip()
        d = len(ln) - len(s)
        if s.startswith('function '):
            head = s.split('(')[0][9:]
            rng = s.split('-- ')[-1]
            hit = head == only or (':' in rng and rng.split(':')[-1].split('-')[0] == only)
            if hit:
                keep, depth = True, d
            elif keep and d <= depth:
                keep = False
        elif keep and s == 'end' and d == depth:
            res.append(ln)
            keep = False
            continue
        if keep:
            res.append(ln)
    return res


if __name__ == '__main__':
    only = sys.argv[sys.argv.index('-f') + 1] if '-f' in sys.argv else None
    out = []
    pseudo(load(sys.argv[1])[0], 0, 'main', out)
    print('\n'.join(select(out, only)))
