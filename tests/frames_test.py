#!/usr/bin/env python3
"""tests for tools/frames.py with synthetic clips (made here with ffmpeg, no game data, nothing is kept outside build/frames_test/).
 usage: tests/frames_test.py   (needs ffmpeg + ffprobe; make test runs it)"""
import csv, math, os, random, subprocess, sys, tempfile
import importlib.util
# by path, not sys.path: tools/dis.py would shadow the standard library's dis module
_spec = importlib.util.spec_from_file_location('frames', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tools', 'frames.py'))
frames = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(frames)

T = os.path.join('build', 'frames_test')
os.makedirs(T, exist_ok=True)
frames.OUT = T
passed = failed = 0


def check(ok, what):
    global passed, failed
    if ok:
        passed += 1
    else:
        failed += 1
        print('FAIL frames: ' + what)


def encode(path, nframes, fps, w, h, maker):
    """maker(i) -> rgb bytes of w*h*3; lossless ffv1 in mkv"""
    p = subprocess.Popen(['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (w, h), '-r', str(fps), '-i', '-',
                          '-c:v', 'ffv1', path], stdin=subprocess.PIPE)
    for i in range(nframes):
        p.stdin.write(maker(i))
    p.stdin.close()
    p.wait()
    assert p.returncode == 0


def solid(w, h, c):
    return bytes(c) * (w * h)


def run(argv, capture=True):
    """call frames.main and capture what it printed"""
    import io, contextlib
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        frames.main(argv)
    return buf.getvalue()


VW, VH, FPS = 400, 300, 25          # the clips are half size: tests the mapping to 800x600 game coordinates too

# ---------------------------------------------------------------- 1. pulse: a triangle wave of period 1.2 s, +-30 levels, in a box at game (200,100) 160x80
period, amp = 1.2, 30.0
def tri(t):
    ph = (t / period) % 1.0
    return 4 * abs(ph - 0.5) - 1          # -1..1
def pulse_frame(i):
    t = i / FPS
    v = int(round(128 + amp * tri(t)))
    f = bytearray(solid(VW, VH, (20, 20, 20)))
    for y in range(50, 90):               # box in video pixels = game (100..180 x 100..180)/... : x 100..180 y 50..90 -> game x 200..360 y 100..180
        row = y * VW * 3
        for x in range(100, 180):
            f[row + x * 3: row + x * 3 + 3] = bytes((v, v, v // 2))
    return bytes(f)
clip = os.path.join(T, 'pulse.mkv')
encode(clip, int(7 * FPS), FPS, VW, VH, pulse_frame)
out = run(['stats', clip, '--region', '210,110,140,60', '--csv', os.path.join(T, 'pulse.csv')])
rows = list(csv.DictReader(open(os.path.join(T, 'pulse.csv'))))
check(len(rows) >= 170 and abs(float(rows[0]['r']) - 128 - amp) < 4, 'stats: one row per frame (%d), first frame is the peak' % len(rows))
check(abs(float(rows[0]['b']) - float(rows[0]['r']) / 2) < 3, 'stats: per-channel means (blue is half of red)')
cols = ['frame', 't', 'r', 'g', 'b', 'luma']
check(list(rows[0].keys()) == cols, 'stats: csv columns')
ts = [float(r['t']) for r in rows]
lum = [float(r['luma']) for r in rows]
res = frames.pulse(ts, lum)
check(res['period_acf'] and abs(res['period_acf'] - period) < 0.04, 'pulse period by autocorrelation %s (want %.2f)' % (res['period_acf'], period))
check(res['period_peaks'] and abs(res['period_peaks'] - period) < 0.09, 'pulse period by peak spacing %s' % res['period_peaks'])
check(60 * 0.299 * 0.9 < res['amp'] < 60 * 1.0, 'pulse amplitude %.1f levels of luma' % res['amp'])
check('period (acf)' in out and 'pulse.csv' in out, 'stats prints a table with the csv path')
# a flat region has no pulse
out2 = run(['stats', clip, '--region', '0,0,60,60', '--csv', os.path.join(T, 'flat.csv')])
check('no pulse found' in out2, 'a static region reports no pulse')

# ---------------------------------------------------------------- 2. segments: three scenes with cuts at 2.0 s and 4.52 s
cuts = (2.0, 4.52)
cols3 = [(200, 30, 30), (30, 200, 30), (30, 30, 200)]
def scene_frame(i):
    t = i / FPS
    k = 0 if t < cuts[0] else 1 if t < cuts[1] else 2
    f = bytearray(solid(VW, VH, cols3[k]))
    for y in range(0, VH, 20):            # a little structure and slow motion inside a scene
        off = (i % 7) * 2
        f[(y * VW + off) * 3:(y * VW + off) * 3 + 60] = bytes((255, 255, 255)) * 20
    return bytes(f)
clip2 = os.path.join(T, 'scenes.mkv')
encode(clip2, int(7 * FPS), FPS, VW, VH, scene_frame)
out = run(['segments', clip2, '--fps', '25', '--csv', os.path.join(T, 'seg.csv')])
segs = list(csv.DictReader(open(os.path.join(T, 'seg.csv'))))
check(len(segs) == 3, 'segments: 3 scenes found (%d)' % len(segs))
if len(segs) == 3:
    check(abs(float(segs[1]['start_s']) - cuts[0]) < 0.06 and abs(float(segs[2]['start_s']) - cuts[1]) < 0.06, 'segments: boundaries at %s, %s s (got %s, %s)' % (cuts[0], cuts[1], segs[1]['start_s'], segs[2]['start_s']))
check('seg.csv' in out, 'segments prints the csv path')
# no cuts in the pulse clip
out = run(['segments', clip, '--fps', '10', '--csv', os.path.join(T, 'seg2.csv')])
check(len(list(csv.DictReader(open(os.path.join(T, 'seg2.csv'))))) == 1, 'segments: a smooth pulse is one segment')

# ---------------------------------------------------------------- 3. frame and burst by time
out = run(['frame', clip2, '--at', '3.0', '5.5', '--out', T, '--game'])
f1 = os.path.join(T, 'scenes_t00003.000.png')
check(os.path.exists(f1), 'frame: png written %s' % f1)
rgb = frames.load_rgb(f1)
check(len(rgb) == 800 * 600 * 3 and abs(rgb[(300 * 800 + 400) * 3 + 1] - 200) <= 4, 'frame at 3.0 s is the green scene, at game size')
rgb = frames.load_rgb(os.path.join(T, 'scenes_t00005.500.png'))
check(abs(rgb[(300 * 800 + 400) * 3 + 2] - 200) <= 4, 'frame at 5.5 s is the blue scene')
out = run(['burst', clip2, '--at', '1.9', '--count', '8', '--out', T])
import glob
bf = sorted(glob.glob(os.path.join(T, 'scenes_burst_t00001.900_*.png')))
check(len(bf) == 8, 'burst: 8 frames (%d)' % len(bf))
first = frames.load_rgb(bf[0]); last = frames.load_rgb(bf[-1])
check(first[(150 * 800 + 400) * 3] > 150 and last[(150 * 800 + 400) * 3 + 1] > 150, 'burst: spans the cut at 2.0 s (red -> green)')
try:
    run(['burst', clip2, '--at', '0', '--count', '500', '--out', T]); check(False, 'burst > 240 refused')
except SystemExit:
    check(True, 'burst > 240 refused')
# game-rect: the game area is a 200x150 window inside the 400x300 video
def rect_frame(i):
    f = bytearray(solid(VW, VH, (0, 0, 0)))
    for y in range(75, 225):
        for x in range(100, 300):
            f[(y * VW + x) * 3:(y * VW + x) * 3 + 3] = bytes((10, 220, 10))
    return bytes(f)
clip3 = os.path.join(T, 'rect.mkv')
encode(clip3, 10, FPS, VW, VH, rect_frame)
run(['frame', clip3, '--at', '0.1', '--game-rect', '100,75,200,150', '--out', T])
rgb = frames.load_rgb(clip3, 0.1, [100, 75, 200, 150])
check(rgb[1] > 200 and rgb[(599 * 800 + 799) * 3 + 1] > 200, 'game-rect: the crop fills the 800x600 game frame')

# ---------------------------------------------------------------- 4. tiles: a synthetic tile art, a row of N tiles with a letter blob in the middle
rnd = random.Random(7)
TW = 48
def art_px(x, y):
    """the made-up tile: dark rim, light bevel on the top-left, an asymmetric notch pattern near the corners"""
    u, v = x / (TW - 1), y / (TW - 1)
    r = min(u, 1 - u, v, 1 - v)
    val = 40 if r < 0.06 else 200 - int(100 * r) if r < 0.2 else 150
    if u < 0.5 and v < 0.5 and r < 0.2:
        val += 40
    if u > 0.7 and v > 0.7 and r < 0.2:
        val -= 50
    if abs(u - 0.5) < 0.08 and v < 0.2:
        val -= 60
    if abs(v - 0.5) < 0.08 and u > 0.8:
        val += 50
    return max(0, min(255, val))
art = bytearray()
for y in range(TW):
    for x in range(TW):
        art.append(art_px(x, y))
tplp = os.path.join(T, 'tile_art.png')
frames.write_png(tplp, bytes(b for v in art for b in (v, v, v)), TW, TW)
def row_image(n, w, gap, x_centre=400, y=140, seed=1):
    r = random.Random(seed)
    img = bytearray(800 * 600 * 3)
    for i in range(0, len(img), 3):
        v = 70 + r.randrange(30)
        img[i] = v; img[i + 1] = v - 10; img[i + 2] = v + 20
    total = n * w + (n - 1) * gap
    x0 = int(round(x_centre - total / 2.0))
    for k in range(n):
        for yy in range(w):
            for xx in range(w):
                v = art_px(int(xx * TW / w), int(yy * TW / w))
                u2, v2 = xx / w, yy / w
                if 0.3 < u2 < 0.7 and 0.3 < v2 < 0.7 and ((int(u2 * 20) + int(v2 * 20) + k) % 3):    # the letter: differs per tile
                    v = 250 if (k % 2) else 20
                i = ((y + yy) * 800 + x0 + k * (w + gap) + xx) * 3
                img[i:i + 3] = bytes((v, v, v))
    return bytes(img), x0
tiles_csv = os.path.join(T, 'tiles.csv')
if os.path.exists(tiles_csv):
    os.remove(tiles_csv)
for n, w, gap in ((3, 44, 4), (6, 36, 2), (9, 28, 1)):
    img, x0 = row_image(n, w, gap, seed=n)
    ip = os.path.join(T, 'row%d.png' % n)
    frames.write_png(ip, img, 800, 600)
    out = run(['tiles', '%s=%d' % (ip, n), '--template', tplp, '--cels', '1', '--row-box', '150,100,500,110', '--csv', tiles_csv, '--min-width', '20', '--max-width', '56'])
    last = list(csv.DictReader(open(tiles_csv)))[-1]
    gw, gp, gx = int(last['tile_w']), int(last['pitch']), int(last['first_x'])
    check(abs(gw - w) <= 1 and abs(gp - (w + gap)) <= 1 and abs(gx - x0) <= 2 and abs(int(last['y']) - 140) <= 2,
          'tiles: %d tiles of %d px, gap %d at x %d -> found w %d pitch %d x %d y %s score %s' % (n, w, gap, x0, gw, gp, gx, last['y'], last['score']))
check(len(list(csv.DictReader(open(tiles_csv)))) == 3 and 'tile w' in out, 'tiles: one csv row per screenshot, table printed')
# a recording: the same row as a video frame at 1.0 s
img, x0 = row_image(5, 40, 3, seed=11)
def row_clip_frame(i):
    return subprocess.run(['ffmpeg', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '800x600', '-i', '-', '-vf', 'scale=%d:%d' % (VW, VH), '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'],
                          input=img, capture_output=True).stdout
clip4 = os.path.join(T, 'row.mkv')
encode(clip4, 30, FPS, VW, VH, row_clip_frame)
run(['tiles', clip4 + '@1.0=5', '--template', tplp, '--cels', '1', '--row-box', '150,100,500,110', '--csv', tiles_csv, '--min-width', '20', '--max-width', '56'])
last = list(csv.DictReader(open(tiles_csv)))[-1]
check(abs(int(last['tile_w']) - 40) <= 2 and abs(int(last['pitch']) - 43) <= 2, 'tiles: from a half-size video frame mapped to game coordinates (w %s pitch %s)' % (last['tile_w'], last['pitch']))

# ---------------------------------------------------------------- 5. compare
a_img = solid(800, 600, (90, 120, 150))
b = bytearray(a_img)
for y in range(100, 200):
    for x in range(300, 400):
        b[(y * 800 + x) * 3:(y * 800 + x) * 3 + 3] = bytes((190, 120, 150))
pa, pb = os.path.join(T, 'cmp_a.png'), os.path.join(T, 'cmp_b.png')
frames.write_png(pa, a_img, 800, 600); frames.write_png(pb, bytes(b), 800, 600)
out = run(['compare', pa, pb, '--out-png', os.path.join(T, 'cmp_diff.png'), '--sbs'])
check(os.path.exists(os.path.join(T, 'cmp_diff.png')) and os.path.exists(os.path.join(T, 'cmp_diff_sbs.png')), 'compare: diff image and side-by-side written')
line = [l for l in out.splitlines() if '%' in l and 'cmp_diff' in l][0]
check('2.08%' in line, 'compare: 10,000 of 480,000 pixels differ = 2.08%% (%s)' % line.strip())
check('0.69' in line or '0.70' in line, 'compare: mean abs diff 100*10000/(3*480000) = 0.69')
out = run(['compare', pa, pa, '--out-png', os.path.join(T, 'cmp_zero.png')])
check('0.00%' in out, 'compare: identical images score 0')
out = run(['compare', pa, pb, '--region', '300,100,100,100', '--out-png', os.path.join(T, 'cmp_r.png')])
check('100.00%' in out, 'compare: region restricted to the changed block: 100%')
d = frames.load_rgb(os.path.join(T, 'cmp_diff.png'))
check(d[(150 * 800 + 350) * 3] == 255 and d[(150 * 800 + 100) * 3] == 0, 'compare: the diff image lights up the changed block only')

print('frames: %d passed, %d failed' % (passed, failed))
sys.exit(1 if failed else 0)
