#!/usr/bin/env python3
"""pamtest.py - checks tools/pam.py against images/pam/mmlex.pam and every other .pam header (needs build/extracted)."""
import glob, os, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools'))
import pam
root = sys.argv[1] if len(sys.argv) > 1 else 'build/extracted'
f = os.path.join(root, 'images/pam/mmlex.pam')
if not os.path.exists(f): print("pamtest: skipped (no %s)" % f); sys.exit(0)
fail = 0
def check(ok, what):
    global fail
    if not ok: fail += 1; print("FAIL pamtest:", what)
d = open(f, 'rb').read()
h = pam.parse_header(d)
check((h['version'], h['fps'], h['x'], h['y'], h['w'], h['h']) == (1, 12, 0, 0, 4500, 6000), "mmlex header fields")
names = [n for n, _ in h['parts']]
check(len(names) == 24 and names[0] == 'mmlex_basehead' and names[-1] == 'mmlex_snowflake', "mmlex has 24 parts")
check(all(e == bytes(6) for _, e in h['parts']), "the 6 bytes after each part name are all zero in mmlex")
check(h['end'] == 0x1f9 and d[h['end']] == 0x1c, "part list ends at 0x1f9, followed by 0x1c")
check([n for n in names if n.startswith('(')] == ['(add)mmlex_heart', '(add)mmlex_confetti', '(add)mmlex_heartstar'], "three (add) parts")
imgdir = os.path.join(root, 'images/pam/images')
miss = [n for n in names if not glob.glob(os.path.join(imgdir, n.replace('(add)', '').lower() + '.*'))]
check(not miss, "every part has a file in images/pam/images: missing %s" % miss)
n = 0
for p in glob.glob(os.path.join(root, 'images/pam/*.pam')):
    try: pam.parse_header(open(p, 'rb').read()); n += 1
    except Exception as e: check(False, "%s: %s" % (p, e))
# checkpoint 2: sections, frames, exact end of file
import struct
h = pam.parse(d)
check(len(h['sprites']) == 28 and len(h['main']) > 0, "mmlex: 28 sprites then a main timeline")
check(all(len(h['sprites'][i]) == 1 and h['sprites'][i][0]['append'][0]['res'] == i and not h['sprites'][i][0]['append'][0]['sprite'] for i in range(4)),
      "mmlex sprites 0-3 are one-frame wrappers of images 0-3")
check(h['sprites'][4][0]['append'] == [dict(id=0, sprite=True, additive=False, res=2), dict(id=1, sprite=True, additive=False, res=3)], "mmlex sprite 4 appends sprites 2, 3")
check(h['sprites'][-1] is not None, "last sprite present")
nz = np = ncmd = 0
for p in glob.glob(os.path.join(root, 'images/pam/*.pam')):
    try:
        q = pam.parse(open(p, 'rb').read())   # raises unless it ends exactly at EOF
        np += 1
    except Exception as e: check(False, "full parse %s: %s" % (p, e)); continue
    for k in range(len(q['sprites'])):
        s = q['sprites'][k]
        if len(s) == 1 and len(s[0].get('append', [])) == 1 and not s[0]['append'][0]['sprite'] and 'change' in s[0]:
            e = struct.unpack('<hhh', q['parts'][s[0]['append'][0]['res']][1]); c = s[0]['change'][0]
            check((c['x'], c['y'], c.get('rot', 0)) == (0, 0, 0), "%s: image wrapper sprite has a non-zero transform" % p)
            nz += e != (0, 0, 0)
check(np == 269, "all 269 files parse to the exact end (%d)" % np)
check(nz > 400, "part (rot,x,y) records are non-zero somewhere (%d parts)" % nz)
# PopStudio-corrected semantics, over every file: ids are layers (live ids only), v1 uses no matrix/long/srcrect flags
for p in glob.glob(os.path.join(root, 'images/pam/*.pam')):
    q = pam.parse(open(p, 'rb').read())
    for tl in q['sprites'] + [q['main']]:
        live = set()
        for fr in tl:
            for r_ in fr.get('remove', []): check(r_ in live, "%s: remove of an id that is not live" % p); live.discard(r_)
            ap = set()
            for a in fr.get('append', []): check(a['id'] not in live, "%s: append over a live id" % p); live.add(a['id']); ap.add(a['id'])
            ch = {c['id'] for c in fr.get('change', [])}
            check(ch <= live and ap <= ch, "%s: change of a dead id, or append without a change in its frame" % p)
r_, x_, y_ = pam.image_transform(pam.parse_header(d)['parts'][0][1]); check((r_, x_, y_) == (0, 0, 0), "mmlex part 0 transform")
check(h['main'][0]['change'][0] == dict(id=0, x=23.05, y=0.0) and h['main'][0].get('label') == 'idle', "mmlex main frame 0: label idle, Lex at x=23.05 px")
print("pamtest: %d header(s) parsed, %d full parse(s), %d failed" % (n, np, fail))
sys.exit(1 if fail else 0)
