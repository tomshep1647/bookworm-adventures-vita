"""Disassembler for the game's PopCap/LuaPlus Lua 5.0 bytecode.

Usage: python3 tools/dis.py FILE.luc [-f NAME_OR_LINE]   (-f: only functions defined at that line, or
       whose source line range / closure name matches NAME)
Opcode numbering follows src/vm/lvm.c and docs/opcodes.md.
"""
import sys
import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from luac50 import load

N = {0: 'MOVE', 1: 'LOADK', 2: 'LOADBOOL', 3: 'LOADNIL', 4: 'GETUPVAL', 5: 'GETGLOBAL', 6: 'GETTABLE', 7: 'SETGLOBAL',
     8: 'SETUPVAL', 9: 'SETTABLE', 10: 'NEWTABLE', 11: 'SELF', 12: 'ADD', 13: 'SUB', 14: 'MUL', 15: 'DIV', 16: 'POW',
     17: 'MOD', 18: 'UNM', 19: 'NOT', 20: 'LEN', 21: 'CONCAT', 22: 'JMP', 23: 'EQ', 24: 'LT', 25: 'LE', 26: 'TEST',
     27: 'CALL', 28: 'TAILCALL', 29: 'RETURN', 30: 'FORLOOP', 31: 'TFORLOOP', 32: 'TFORPREP', 33: 'SETLIST',
     34: 'SETLISTO', 35: 'CLOSE', 36: 'GETTABLE_K', 37: 'GETGLOBAL', 38: 'SETTABLE_KK', 39: 'SETGLOBAL',
     40: 'SETTABLE_K', 41: 'SETMEMBER', 42: 'GETMEMBER', 43: 'SELF_R0', 44: 'CALL_S', 45: 'TAILCALL_S',
     46: 'INTCAST', 47: 'op47', 48: 'CLOSURE'}
KBX = (1, 5, 7, 37, 39, 41, 42)          # ops whose Bx is a constant index
RKBC = (9, 12, 13, 14, 15, 16, 17, 23, 24, 25, 38, 40)   # ops whose B and C are RK
RKC = (6, 11, 36, 43)                     # ops whose C is RK


def D(ins):
    return ins & 63, (ins >> 24) & 0xff, (ins >> 15) & 0x1ff, (ins >> 6) & 0x1ff, (ins >> 6) & 0x3ffff


def rk(f, x):
    if x >= 250:
        i = x - 250
        return 'K%d=%r' % (i, f['k'][i]) if i < len(f['k']) else 'K%d?' % i
    return 'R%d' % x


def dump(f, ind=0, only=None, name='main'):
    p = ' ' * ind
    show = only is None or only == str(f['line']) or only == name
    if show:
        print(p + '-- function %s:%d-%d (%s) params=%d vararg=%d ups=%d stack=%d' % (
            f['src'] or '', f['line'], f['last'], name, f['np'], f['va'], f['nups'], f['ms']))
        if f['locs']:
            print(p + '-- locals: ' + ', '.join('%s[%d-%d]' % l for l in f['locs']))
        if f['upn']:
            print(p + '-- upvalues: ' + ', '.join(f['upn']))
        code = f['code']
        for pc, ins in enumerate(code):
            op, a, b, c, bx = D(ins)
            nm = N.get(op, 'OP%d' % op)
            line = f['lines'][pc] if pc < len(f['lines']) else 0
            x = ''
            if op in KBX and bx < len(f['k']):
                x = 'K[%d]=%r' % (bx, f['k'][bx])
            elif op in RKBC:
                x = '%s %s' % (rk(f, b), rk(f, c))
            elif op in RKC:
                x = 'R%d %s' % (b, rk(f, c))
            elif op in (22, 30, 32):
                x = '-> %d' % (pc + 1 + bx - 131071)
            elif op == 48:
                x = 'proto %d (line %d)' % (bx, f['protos'][bx]['line'])
            print(p + '%4d [%4d] %-11s A=%-3d B=%-3d C=%-3d Bx=%-6d %s' % (pc, line, nm, a, b, c, bx, x))
    # child names: the constant set by the SETGLOBAL/SETTABLE following its CLOSURE, if any
    names = {}
    code = f['code']
    for pc, ins in enumerate(code):
        op, a, b, c, bx = D(ins)
        if op == 48:
            j = pc + 1 + f['protos'][bx]['nups']
            if j < len(code):
                op2, a2, b2, c2, bx2 = D(code[j])
                if op2 in (7, 39) and a2 == a and bx2 < len(f['k']):
                    names[bx] = str(f['k'][bx2])
                elif op2 in (9, 40) and c2 == a and b2 >= 250:
                    names[bx] = str(f['k'][b2 - 250])
                elif op2 == 41 and a2 == a and bx2 < len(f['k']):
                    names[bx] = str(f['k'][bx2])
    for i, q in enumerate(f['protos']):
        dump(q, ind + 4 if show else ind, only, names.get(i, '?'))


if __name__ == '__main__':
    only = None
    if '-f' in sys.argv:
        only = sys.argv[sys.argv.index('-f') + 1]
    dump(load(sys.argv[1])[0], 0, only)
