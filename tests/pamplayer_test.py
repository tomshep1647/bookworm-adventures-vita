#!/usr/bin/env python3
"""pamplayer_test.py - checks the C player (src/anim/pam.c, build/pamdump) against the Python reference (tools/pam.py + tools/pamrender.py).
 1. every .pam: part/sprite/frame/fps counts and the draw-item count at frame 0 and at the middle frame equal the reference's;
 2. pixels: selected frames of mmlex and of files with other part counts, C render vs pamrender over opaque black.
    Tolerance (stated): >= 99.5% of pixels within 8 levels per channel AND mean |diff| per channel <= 1.0. The differences that remain are
    float rounding on the edges of rotated parts and the rounding of the blend; the real numbers are printed.
Skipped (exit 0) without build/extracted or build/pamdump; the pixel part also needs ffmpeg/ffprobe (owner's files, never in git)."""
import glob, os, shutil, subprocess, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
os.chdir(root)
sys.path.insert(0, 'tools')
D = 'build/extracted'
if not os.path.isdir(D + '/images/pam') or not os.path.exists('build/pamdump'):
    print("pamplayer_test: skipped (needs build/extracted and build/pamdump)"); sys.exit(0)
import pam, pamrender
fail = 0
def check(ok, what):
    global fail
    if not ok: fail += 1; print("FAIL pamplayer_test:", what)

def leaves(h, tl, k):
    n = 0
    live = pamrender.state_at(tl, min(k, len(tl) - 1))
    for i in sorted(live):
        o = live[i]
        if o['a']['sprite']:
            sp = h['sprites'][o['a']['res']]
            n += leaves(h, sp, (k - o['start']) % len(sp))
        else: n += 1
    return n

files = sorted(glob.glob(D + '/images/pam/*.pam'))
for p in files:
    name = os.path.basename(p)
    h = pam.parse(open(p, 'rb').read())
    out = subprocess.run(['build/pamdump', D, name, '--summary'], capture_output=True, text=True)
    want = "%d %d %d %d | %d | %d | dropped 0" % (len(h['parts']), len(h['sprites']), len(h['main']), h['fps'], leaves(h, h['main'], 0), leaves(h, h['main'], len(h['main']) // 2))
    got = out.stdout.strip().rsplit(' missing', 1)[0]
    check(out.returncode == 0 and got == want, "%s: C '%s' vs reference '%s' %s" % (name, got, want, out.stderr.strip()))
    check(out.stdout.strip().endswith('missing 0'), "%s: part images missing" % name)
print("pamplayer_test: %d files: counts and draw-item numbers compared, %d failed" % (len(files), fail))

if not shutil.which('ffmpeg') or not shutil.which('ffprobe'):
    print("pamplayer_test: pixel comparison skipped (needs ffmpeg)"); sys.exit(1 if fail else 0)
CASES = [('mmlex.pam', [0, 15, 30, 60, 70, 72, 100, 129, 150, 168, 250, 400]), ('MG1-5.pam', [0, 16]), ('FG2-8.pam', [0, 30]), ('4WereHawk.pam', [0, 63]),
         ('3SeaWitch.pam', [0, 60]), ('SupaMedusa.pam', [0, 124])]
os.makedirs('build', exist_ok=True)
for name, frames in CASES:
    h = pam.parse(open(D + '/images/pam/' + name, 'rb').read())
    W, H = h['w'] // 20, h['h'] // 20
    for k in frames:
        if k >= len(h['main']): continue
        r = subprocess.run(['build/pamdump', D, name, str(k), 'build/pamdump.rgb'], capture_output=True, text=True)
        check(r.returncode == 0 and r.stdout.split()[:2] == [str(W), str(H)], "%s frame %d: pamdump failed %s" % (name, k, r.stderr))
        if r.returncode: continue
        info = r.stdout.split()
        check(info[3] == '0' and info[4] == '0' and info[5] == '0', "%s frame %d: dropped/nonrigid/missing = %s" % (name, k, info[3:]))
        c = open('build/pamdump.rgb', 'rb').read()
        cv = [(0, 0, 0, 255)] * (W * H)
        pamrender.draw(h, h['main'], k, (1, 0, 0, 1, 0, 0), cv, W, H)
        n = W * H * 3; within = 0; tot = 0
        for i in range(W * H):
            p = cv[i]; d = [abs(c[i * 3 + j] - p[j]) for j in range(3)]
            tot += sum(d); within += max(d) <= 8
        mean = tot / n; share = within / (W * H)
        ok = share >= 0.995 and mean <= 1.0
        print("pamplayer_test: %-15s frame %3d: %d draw items, %.3f%% within 8, mean |diff| %.3f %s" % (name, k, int(info[2]), 100 * share, mean, "ok" if ok else "FAIL"))
        check(ok, "%s frame %d pixel match" % (name, k))
print("pamplayer_test: %s" % ("FAILED" if fail else "all checks passed"))
sys.exit(1 if fail else 0)
