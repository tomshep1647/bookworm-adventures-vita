"""Compare the Lua API names in the executable's strings with what the scripts call.

Usage: python3 tools/exe_api.py [STRINGS.txt] [PSEUDO_DIR]
  STRINGS.txt  `strings` output of the exe (default build/exe_strings_ascii.txt; owner's data, never commit it)
  PSEUDO_DIR   tools/pseudo.py output of every script (default build/pseudo; made by `make pseudo`)

Only names are compared; no disassembly. The compiler keeps one copy of each string, so a name in the exe says the
engine registers or uses that name somewhere, not which class it belongs to.
"""
import os
import re
import sys

strings_path = sys.argv[1] if len(sys.argv) > 1 else 'build/exe_strings_ascii.txt'
pseudo_dir = sys.argv[2] if len(sys.argv) > 2 else 'build/pseudo'

lines = [l.rstrip('\n') for l in open(strings_path, encoding='latin1')]
ident = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*$')
exe_names = set(l for l in lines if ident.match(l))
# `strings -n N` drops anything shorter than N: names below that cannot be judged from the dump
min_len = min((len(l) for l in lines if l), default=1)
exe_dotted = set(l for l in lines if re.match(r'^(sexy|profile)\.[A-Za-z_]\w*$', l))
# Lua entry points the engine calls: "main.Foo", "gBattleEngine:Draw", "gMiniGame:Update", ...
exe_calls_lua = sorted(set(l for l in lines if re.match(r'^(main|g[A-Z]\w*|PAMAnimator|TimedMode|Book)[.:][A-Za-z_]\w*$', l)
                           or re.match(r'^g[A-Z]\w*\.\w+:\w+$', l)))

src = {}
for root, _, files in os.walk(pseudo_dir):
    for f in files:
        if f.endswith('.lua'):
            src[os.path.join(root, f)] = open(os.path.join(root, f), encoding='latin1').read()
text = '\n'.join(src.values())

# names the scripts define themselves (methods and functions)
defined = set(re.findall(r'\.(\w+) = function<', text)) | set(re.findall(r'^\s*function (\w+)\(', text, re.M)) \
    | set(re.findall(r'^\s*(\w+) = function<', text, re.M))

# calls on engine objects, by receiver kind
def receiver_kind(recv):
    if recv == 'g' or recv.endswith('Graphics()'):
        return 'graphics'
    if recv in ('gCApp', 'self.gCApp'):
        return 'app'
    if recv.endswith('mCObj'):
        return 'widget'
    if recv.startswith('FONT_'):
        return 'font'
    if recv.startswith('IMAGE_'):
        return 'image'
    return None

calls = {}
for m in re.finditer(r'([A-Za-z_][\w.]*(?:\(\))?):(\w+)\(', text):
    kind = receiver_kind(m.group(1))
    if kind:
        calls.setdefault(kind, {}).setdefault(m.group(2), 0)
        calls[kind][m.group(2)] += 1
dotted = {}
for m in re.finditer(r'\b(sexy|profile)\.(\w+)', text):
    k = '%s.%s' % (m.group(1), m.group(2))
    dotted[k] = dotted.get(k, 0) + 1


def show(title, names):
    names = sorted(names)
    print('%s (%d): %s' % (title, len(names), ', '.join(names) if names else '-'))


print('dump minimum string length: %d' % min_len)
print('exe: %d identifier strings, %d sexy./profile. names, %d Lua entry points called by the engine'
      % (len(exe_names), len(exe_dotted), len(exe_calls_lua)))
all_called = set()
for kind in ('app', 'widget', 'graphics', 'image', 'font'):
    c = calls.get(kind, {})
    all_called |= set(c)
    in_exe = [n for n in c if n in exe_names]
    short = [n for n in c if n not in exe_names and len(n) < min_len]
    missing = [n for n in c if n not in exe_names and n not in defined and len(n) >= min_len]
    lua_side = [n for n in c if n not in exe_names and n in defined and len(n) >= min_len]
    print('\n== %s methods called by scripts: %d names, %d call sites' % (kind, len(c), sum(c.values())))
    show('  in exe', in_exe)
    show('  NOT in exe, defined in scripts (Lua-side)', lua_side)
    show('  NOT in exe and not defined anywhere', missing)
    show('  shorter than the dump\'s minimum string length (%d): unknown' % min_len, short)
print('\n== sexy./profile. called by scripts: %d names' % len(dotted))
show('  in exe', [n for n in dotted if n in exe_dotted])
show('  NOT in exe', [n for n in dotted if n not in exe_dotted and n.lower() not in {x.lower() for x in exe_dotted}])
show('  only case differs from exe (Lua is case-sensitive: these would be nil)',
     [n for n in dotted if n not in exe_dotted and n.lower() in {x.lower() for x in exe_dotted}])
show('  in exe, never called by scripts', [n for n in exe_dotted if n not in dotted])
print()
show('Lua entry points the engine calls', exe_calls_lua)
missing_entry = []
for e in exe_calls_lua:
    name = re.split(r'[.:]', e)[-1]
    if name not in defined:
        missing_entry.append(e)
show('  ... of which no script defines the function', missing_entry)
