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
print("pamtest: %d header(s) parsed, %d failed" % (n, fail))
sys.exit(1 if fail else 0)
