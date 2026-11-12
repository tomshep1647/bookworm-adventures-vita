#!/usr/bin/env python3
"""frames.py - read a screen recording of the original game with ffmpeg, without dumping all its frames. Stdlib + ffmpeg/ffprobe only (PC only).

Game coordinates are 800x600 everywhere. A recording of any size is mapped to them with --game-rect X,Y,W,H (the game area inside the video,
in video pixels; default the whole frame), then scaled to 800x600. Outputs go to build/frames/ (git-ignored); videos live under reference/.
Never commit video or frames.

  frame   VIDEO --at T [T..]                        PNG of single frames
  burst   VIDEO --at T --count N [--fps F]          short run of PNGs (max 240)
  stats   VIDEO --region x,y,w,h [--from --to --fps F]   per-frame mean R,G,B,luma of a region -> CSV; period and amplitude of the pulse
  segments VIDEO [--fps F --threshold D]            big frame differences = segment boundaries -> table + CSV
  tiles   SPEC.. [--row-box x,y,w,h]                tile boxes of the word row by matching the pak's tile art; SPEC = path[@T]=N (N = word length)
  compare REF[@T] OURS.png [--region ..]            difference score and image between a recording frame (or screenshot) and our PC render

Time arguments are seconds or [H:]MM:SS(.fff). Tables are printed short; every command says where its CSV / PNG went."""
import argparse, csv, glob, json, math, os, subprocess, sys

GW, GH = 800, 600
OUT = os.path.join('build', 'frames')
IMG_EXT = ('.png', '.jpg', '.jpeg', '.bmp', '.gif', '.webp')


def die(msg):
    sys.exit('frames.py: ' + msg)


def ffmpeg(args, capture=True):
    p = subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-y'] + args, capture_output=capture)
    if p.returncode != 0:
        die('ffmpeg failed: ' + (p.stderr.decode(errors='replace').strip()[-300:] if capture else ''))
    return p.stdout


def tsec(s):
    """'83.5' | '1:23.5' | '0:01:23.5' -> seconds"""
    if isinstance(s, (int, float)):
        return float(s)
    t = 0.0
    for part in str(s).split(':'):
        t = t * 60 + float(part)
    return t


def is_image(path):
    return path.lower().endswith(IMG_EXT)


def probe(path):
    p = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height,r_frame_rate,duration:format=duration',
                        '-of', 'json', path], capture_output=True, text=True)
    if p.returncode != 0:
        die('cannot read %s: %s' % (path, p.stderr.strip()[-200:]))
    j = json.loads(p.stdout)
    st = j['streams'][0]
    n, d = st['r_frame_rate'].split('/')
    fps = float(n) / float(d) if float(d) else 25.0
    dur = float(st.get('duration') or j['format'].get('duration') or 0)
    return {'w': int(st['width']), 'h': int(st['height']), 'fps': fps, 'dur': dur}


def parse_rect(s):
    if not s:
        return None
    v = [int(float(x)) for x in s.split(',')]
    if len(v) != 4:
        die('rect needs x,y,w,h: ' + s)
    return v


def game_vf(rect, region=None, extra=None):
    """filter chain: game area -> 800x600 -> optional region crop -> extra"""
    f = []
    if rect:
        f.append('crop=%d:%d:%d:%d' % (rect[2], rect[3], rect[0], rect[1]))
    f.append('scale=%d:%d:flags=bilinear' % (GW, GH))
    if region:
        f.append('crop=%d:%d:%d:%d' % (region[2], region[3], region[0], region[1]))
    if extra:
        f.append(extra)
    return ','.join(f)


def split_at(spec):
    """'path@12.5' -> (path, 12.5); a path without @ -> (path, None)"""
    if '@' in spec:
        p, t = spec.rsplit('@', 1)
        return p, tsec(t)
    return spec, None


def load_rgb(path, at=None, rect=None, region=None):
    """one frame (or image) as game-space RGB bytes; the size is region or 800x600"""
    pre = [] if (is_image(path) or at is None) else ['-ss', '%.3f' % at]
    w, h = (region[2], region[3]) if region else (GW, GH)
    raw = ffmpeg(pre + ['-i', path, '-vf', game_vf(rect, region), '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'])
    if len(raw) != w * h * 3:
        die('no frame at %s%s (got %d bytes, wanted %d)' % (path, '' if at is None else '@%.3f' % at, len(raw), w * h * 3))
    return raw


def write_png(path, rgb, w, h):
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    p = subprocess.run(['ffmpeg', '-v', 'error', '-nostdin', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % (w, h), '-i', '-', '-frames:v', '1', path],
                       input=rgb, capture_output=True)
    if p.returncode != 0:
        die('cannot write %s: %s' % (path, p.stderr.decode(errors='replace')[-200:]))


def stream(path, t0, t1, fps, vf, pix, w, h):
    """yield (t, frame bytes) at a constant rate fps from t0 to t1 (None = to the end)"""
    cmd = ['ffmpeg', '-v', 'error', '-nostdin', '-ss', '%.3f' % t0, '-i', path]
    if t1 is not None:
        cmd += ['-t', '%.3f' % (t1 - t0)]
    cmd += ['-vf', vf + (',' if vf else '') + 'fps=%g' % fps, '-f', 'rawvideo', '-pix_fmt', pix, '-']
    size = w * h * (3 if pix == 'rgb24' else 1)
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    i = 0
    while True:
        buf = p.stdout.read(size)
        if len(buf) < size:
            break
        yield t0 + i / fps, buf
        i += 1
    p.stdout.close()
    err = p.stderr.read().decode(errors='replace').strip()
    p.wait()
    if p.returncode != 0 and i == 0:
        die('ffmpeg failed: ' + err[-300:])


def stem(path):
    return os.path.splitext(os.path.basename(path))[0]


def table(rows, head):
    cols = list(zip(*([head] + rows)))
    wid = [max(len(str(c)) for c in col) for col in cols]
    for r in [head] + rows:
        print('  '.join(str(c).rjust(wid[i]) for i, c in enumerate(r)))


# ------------------------------------------------------------------ frame / burst
def cmd_frame(a):
    rect = parse_rect(a.game_rect)
    rows = []
    for t in a.at:
        t = tsec(t)
        out = os.path.join(a.out, '%s_t%09.3f.png' % (stem(a.video), t))
        os.makedirs(a.out, exist_ok=True)
        ffmpeg(['-ss', '%.3f' % t, '-i', a.video, '-frames:v', '1', '-vf', game_vf(rect, None) if (rect or a.game) else 'null', out])
        rows.append((('%.3f' % t), out))
    table(rows, ('t', 'png'))


def cmd_burst(a):
    if a.count > 240:
        die('a burst is at most 240 frames (use stats for long runs)')
    rect = parse_rect(a.game_rect)
    t = tsec(a.at)
    pre = os.path.join(a.out, '%s_burst_t%09.3f' % (stem(a.video), t))
    os.makedirs(a.out, exist_ok=True)
    fps = a.fps or probe(a.video)['fps']
    ffmpeg(['-ss', '%.3f' % t, '-i', a.video, '-vf', (game_vf(rect, None) if (rect or a.game) else 'null') + ',fps=%g' % fps, '-frames:v', str(a.count), pre + '_%03d.png'])
    n = len(glob.glob(pre + '_*.png'))
    table([(('%.3f' % t), '%g' % fps, n, pre + '_NNN.png')], ('t', 'fps', 'frames', 'files'))


# ------------------------------------------------------------------ stats / pulse
def pulse(ts, vals, min_amp=2.0):
    """period and amplitude of a periodic brightness change. amplitude = 5th..95th percentile spread; period by autocorrelation and by peak spacing."""
    n = len(vals)
    res = {'n': n, 'mean': sum(vals) / n if n else 0, 'amp': 0.0, 'period_acf': None, 'period_peaks': None, 'peaks': 0, 'acf_peak': 0.0}
    if n < 8:
        return res
    sv = sorted(vals)
    res['amp'] = sv[int(0.95 * (n - 1))] - sv[int(0.05 * (n - 1))]
    dt = (ts[-1] - ts[0]) / (n - 1)
    # remove a linear trend, then the mean
    mx = (n - 1) / 2.0
    my = res['mean']
    num = sum((i - mx) * (v - my) for i, v in enumerate(vals))
    den = sum((i - mx) ** 2 for i in range(n))
    sl = num / den
    x = [v - my - sl * (i - mx) for i, v in enumerate(vals)]
    var = sum(v * v for v in x)
    if var < 1e-9 or res['amp'] < min_amp:
        return res
    maxlag = n // 2
    acf = [sum(x[i] * x[i + k] for i in range(n - k)) / var * n / (n - k) for k in range(maxlag + 1)]    # unbiased
    k = 1
    while k <= maxlag and acf[k] > 0:       # first dip below zero
        k += 1
    best, bk = 0.0, None
    for j in range(max(k, 2), maxlag):
        if acf[j] >= acf[j - 1] and acf[j] >= acf[j + 1] and acf[j] > best:
            best, bk = acf[j], j
    if bk is not None and best > 0.25:
        y0, y1, y2 = acf[bk - 1], acf[bk], acf[bk + 1]
        d = (y0 - 2 * y1 + y2)
        off = 0.5 * (y0 - y2) / d if d else 0.0
        res['period_acf'] = (bk + off) * dt
        res['acf_peak'] = best
    # peak spacing: local maxima above the (detrended) mean, at least a quarter of the acf period apart when known
    minsep = max(2, int(0.5 * res['period_acf'] / dt)) if res['period_acf'] else 3
    peaks = []
    for i in range(1, n - 1):
        if x[i] > 0 and x[i] >= x[i - 1] and x[i] > x[i + 1]:
            if peaks and i - peaks[-1] < minsep:
                if x[i] > x[peaks[-1]]:
                    peaks[-1] = i
            else:
                peaks.append(i)
    res['peaks'] = len(peaks)
    if len(peaks) >= 3:
        d = sorted((peaks[i + 1] - peaks[i]) * dt for i in range(len(peaks) - 1))
        res['period_peaks'] = d[len(d) // 2]
    return res


def cmd_stats(a):
    rect = parse_rect(a.game_rect)
    reg = parse_rect(a.region)
    if not reg:
        die('stats needs --region x,y,w,h')
    info = probe(a.video)
    fps = a.fps or info['fps']
    t0 = tsec(a.t_from) if a.t_from else 0.0
    t1 = tsec(a.t_to) if a.t_to else None
    npx = reg[2] * reg[3]
    rows, ts, lum = [], [], []
    for i, (t, buf) in enumerate(stream(a.video, t0, t1, fps, game_vf(rect, reg), 'rgb24', reg[2], reg[3])):
        r, g, b = sum(buf[0::3]) / npx, sum(buf[1::3]) / npx, sum(buf[2::3]) / npx
        y = 0.299 * r + 0.587 * g + 0.114 * b
        rows.append((i, '%.4f' % t, '%.3f' % r, '%.3f' % g, '%.3f' % b, '%.3f' % y))
        ts.append(t)
        lum.append(y)
    if not rows:
        die('no frames read')
    csvp = a.csv or os.path.join(OUT, '%s_stats_%d_%d_%d_%d.csv' % (stem(a.video), *reg))
    os.makedirs(os.path.dirname(csvp), exist_ok=True)
    with open(csvp, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['frame', 't', 'r', 'g', 'b', 'luma'])
        w.writerows(rows)
    p = pulse(ts, lum, a.min_amp)
    fmt = lambda v: '-' if v is None else '%.3f s' % v
    table([('%d,%d,%d,%d' % tuple(reg), p['n'], '%g' % fps, '%.1f' % p['mean'], '%.1f' % p['amp'], fmt(p['period_acf']), fmt(p['period_peaks']), p['peaks'], csvp)],
          ('region', 'frames', 'fps', 'mean luma', 'amp p5-p95', 'period (acf)', 'period (peaks)', 'peaks', 'csv'))
    if p['period_acf'] is None:
        print('no pulse found (amplitude %.1f, min %.1f, acf peak %.2f)' % (p['amp'], a.min_amp, p['acf_peak']))


# ------------------------------------------------------------------ segments
def cmd_segments(a):
    rect = parse_rect(a.game_rect)
    info = probe(a.video)
    fps = a.fps
    t0 = tsec(a.t_from) if a.t_from else 0.0
    t1 = tsec(a.t_to) if a.t_to else None
    W, H = 80, 60
    prev, ts, diffs, lum = None, [], [], []
    for t, buf in stream(a.video, t0, t1, fps, game_vf(rect, None, 'scale=%d:%d:flags=area' % (W, H)), 'gray', W, H):
        lum.append(sum(buf) / len(buf))
        d = 0.0
        if prev is not None:
            d = sum(abs(x - y) for x, y in zip(buf, prev)) / len(buf)
        prev = buf
        ts.append(t)
        diffs.append(d)
    if len(ts) < 2:
        die('too few frames')
    # candidates above the threshold, merged within min_gap (the strongest one stays)
    cand = []
    for i, d in enumerate(diffs):
        if d >= a.threshold:
            if cand and ts[i] - ts[cand[-1]] < a.min_gap:
                if d > diffs[cand[-1]]:
                    cand[-1] = i
            else:
                cand.append(i)
    bounds = [0] + cand + [len(ts)]
    rows, csvrows = [], []
    for k in range(len(bounds) - 1):
        s, e = bounds[k], bounds[k + 1]
        start = ts[s]
        end = (ts[e] if e < len(ts) else ts[-1] + 1.0 / fps)
        ml = sum(lum[s:e]) / (e - s)
        strength = diffs[s] if k > 0 else 0.0
        rows.append((k + 1, '%.2f' % start, '%.2f' % end, '%.2f' % (end - start), '%.1f' % ml, '-' if k == 0 else '%.1f' % strength))
        csvrows.append((k + 1, '%.3f' % start, '%.3f' % end, '%.1f' % ml, '%.2f' % strength))
    csvp = a.csv or os.path.join(OUT, '%s_segments.csv' % stem(a.video))
    os.makedirs(os.path.dirname(csvp), exist_ok=True)
    with open(csvp, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['segment', 'start_s', 'end_s', 'mean_luma', 'boundary_strength'])
        w.writerows(csvrows)
    if a.diff_csv:
        with open(a.diff_csv, 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['t', 'mean_abs_diff', 'luma'])
            w.writerows(('%.3f' % t, '%.3f' % d, '%.2f' % l) for t, d, l in zip(ts, diffs, lum))
    print('video %gx%g, %.1f s, analysed at %g fps, threshold %g, %d boundaries' % (info['w'], info['h'], info['dur'], fps, a.threshold, len(cand)))
    table(rows if len(rows) <= 40 else rows[:40], ('seg', 'start s', 'end s', 'dur s', 'mean luma', 'strength'))
    if len(rows) > 40:
        print('... %d more in %s' % (len(rows) - 40, csvp))
    print('csv:', csvp)


# ------------------------------------------------------------------ tiles
def find_pak_image(name):
    root = os.path.join('build', 'extracted', 'images')
    want = name.replace('\\', '/').lower()
    for f in glob.glob(os.path.join(root, '**', '*'), recursive=True):
        rel = os.path.relpath(f, root).replace('\\', '/').lower()
        if os.path.splitext(rel)[0] == want or rel == want:
            return f
    return None


def load_gray(path):
    p = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height', '-of', 'csv=p=0', path], capture_output=True, text=True)
    w, h = [int(v) for v in p.stdout.strip().split(',')[:2]]
    raw = ffmpeg(['-i', path, '-frames:v', '1', '-f', 'rawvideo', '-pix_fmt', 'gray', '-'])
    return w, h, raw


def tile_samples(template, mask, cels, nmax=72):
    """sample points (u, v, value) on the tile's border band, where the letter never is; values are the template's gray, zero-mean"""
    tw, th, tg = load_gray(template)
    mg = None
    if mask:
        mw, mh, mg = load_gray(mask)
        if (mw, mh) != (tw, th):
            die('template and mask differ in size')
    cw = tw // cels
    pts = []
    for y in range(th):
        for x in range(cw):
            u, v = (x + 0.5) / cw, (y + 0.5) / th
            ring = min(u, 1 - u, v, 1 - v)
            if ring > 0.24:
                continue
            if mg and mg[y * tw + x] < 200:
                continue
            pts.append((u, v, tg[y * tw + x]))
    if len(pts) < 16:
        die('the tile template has too few opaque border pixels')
    step = max(1, len(pts) // nmax)
    pts = pts[::step]
    m = sum(p[2] for p in pts) / len(pts)
    pts = [(u, v, val - m) for u, v, val in pts]
    norm = math.sqrt(sum(p[2] ** 2 for p in pts)) or 1.0
    return [(u, v, val / norm) for u, v, val in pts]


class GrayBox:
    def __init__(self, rgb, bx, by, bw, bh):
        self.x0, self.y0, self.w, self.h = bx, by, bw, bh
        self.g = bytearray(bw * bh)
        for y in range(bh):
            row = (by + y) * GW + bx
            for x in range(bw):
                i = (row + x) * 3
                self.g[y * bw + x] = (rgb[i] * 299 + rgb[i + 1] * 587 + rgb[i + 2] * 114) // 1000

    def ncc(self, pts, x, y, w):
        """normalised correlation of the tile border samples with a tile of width w whose top-left is at x, y (game coords)"""
        vals = []
        for u, v, _ in pts:
            px = int(x + u * w - self.x0)
            py = int(y + v * w - self.y0)
            if px < 0 or py < 0 or px >= self.w or py >= self.h:
                return -1.0
            vals.append(self.g[py * self.w + px])
        m = sum(vals) / len(vals)
        s = 0.0
        sq = 0.0
        for (u, v, t), val in zip(pts, vals):
            d = val - m
            s += t * d
            sq += d * d
        return s / math.sqrt(sq) if sq > 1e-9 else -1.0


def detect_tiles(box, pts, n, box_rect, wmin, wmax):
    """tile width w, pitch p and the first tile's x, y for a row of n tiles (n tiles, equally spaced, same size)"""
    bx, by, bw, bh = box_rect
    # stage 1: the best single tile anywhere in the box (coarse grid)
    best = (-2, 0, 0, 0)
    for w in range(wmin, wmax + 1, 2):
        for y in range(by, by + bh - w + 1, 3):
            for x in range(bx, bx + bw - w + 1, 3):
                s = box.ncc(pts, x, y, w)
                if s > best[0]:
                    best = (s, x, y, w)
    s1, x1, y1, w1 = best
    # refine that tile
    for w in range(max(wmin, w1 - 2), min(wmax, w1 + 2) + 1):
        for y in range(y1 - 2, y1 + 3):
            for x in range(x1 - 2, x1 + 3):
                s = box.ncc(pts, x, y, w)
                if s > best[0]:
                    best = (s, x, y, w)
    s1, x1, y1, w1 = best
    # stage 2: n equal tiles; the found one is tile k of the row; search pitch and size around it
    best2 = (-2, 0, 0, 0, 0)
    for k in range(n):
        for w in range(max(wmin, w1 - 2), min(wmax, w1 + 2) + 1):
            for p in range(max(wmin - 4, w - 6), w + 16):
                x0 = x1 - k * p
                for y in range(y1 - 1, y1 + 2):
                    tot = 0.0
                    for i in range(n):
                        sc = box.ncc(pts, x0 + i * p, y, w)
                        tot += sc
                        if tot + (n - 1 - i) < n * best2[0]:     # cannot catch up (scores <= 1)
                            break
                    else:
                        if tot / n > best2[0]:
                            best2 = (tot / n, x0, y, w, p)
    return best2


def cmd_tiles(a):
    rect = parse_rect(a.game_rect)
    row = parse_rect(a.row_box)
    tpl = a.template
    if not os.path.exists(tpl):
        f = find_pak_image(tpl)
        if not f:
            die('tile art %s not found (make extract?)' % tpl)
        tpl = f
    mask = a.template_mask
    if mask is None and not os.path.exists(a.template):
        base, _ = os.path.splitext(tpl)
        mask = next((m for m in glob.glob(base + '_.*')), None)
    pts = tile_samples(tpl, mask, a.cels)
    rows, out = [], []
    for spec in a.spec:
        if '=' not in spec:
            die('spec must be PATH[@T]=N: ' + spec)
        src, n = spec.rsplit('=', 1)
        n = int(n)
        path, at = split_at(src)
        rgb = load_rgb(path, at, rect)
        box = GrayBox(rgb, row[0], row[1], row[2], row[3])
        score, x0, y, w, p = detect_tiles(box, pts, n, row, a.min_width, a.max_width)
        gap = p - w
        total = n * w + (n - 1) * gap
        centre = x0 + total / 2.0
        rows.append((n, w, p, gap, x0, y, '%.1f' % centre, '%.2f' % score, os.path.basename(path) + ('' if at is None else '@%g' % at)))
        out.append((os.path.basename(path), '' if at is None else at, n, w, p, gap, x0, y, '%.1f' % centre, '%.3f' % score))
        if score < a.min_score:
            print('warning: %s: match score %.2f is low (< %.2f): check --row-box, --template, or that the row is fully visible' % (path, score, a.min_score))
        if a.mark:
            m = bytearray(rgb)
            for i in range(n):
                for yy in (y, y + w - 1):
                    for xx in range(x0 + i * p, x0 + i * p + w):
                        if 0 <= xx < GW and 0 <= yy < GH:
                            j = (yy * GW + xx) * 3
                            m[j:j + 3] = b'\xff\x00\xff'
                for xx in (x0 + i * p, x0 + i * p + w - 1):
                    for yy in range(y, y + w):
                        if 0 <= xx < GW and 0 <= yy < GH:
                            j = (yy * GW + xx) * 3
                            m[j:j + 3] = b'\xff\x00\xff'
            mp = os.path.join(a.out, 'tiles_%s_len%d.png' % (stem(path), n))
            write_png(mp, bytes(m), GW, GH)
            print('marked:', mp)
    csvp = a.csv or os.path.join(OUT, 'tiles_by_length.csv')
    os.makedirs(os.path.dirname(csvp), exist_ok=True)
    new = not os.path.exists(csvp)
    with open(csvp, 'a', newline='') as f:
        w = csv.writer(f)
        if new:
            w.writerow(['source', 't', 'length', 'tile_w', 'pitch', 'gap', 'first_x', 'y', 'row_centre_x', 'score'])
        w.writerows(out)
    rows.sort()
    table(rows, ('len', 'tile w', 'pitch', 'gap', 'first x', 'y', 'centre x', 'score', 'source'))
    print('csv:', csvp)


# ------------------------------------------------------------------ compare
def cmd_compare(a):
    rect = parse_rect(a.game_rect)
    reg = parse_rect(a.region)
    ref_path, at = split_at(a.ref)
    ref = load_rgb(ref_path, at, rect)
    ours = load_rgb(a.ours, None, None)
    x, y, w, h = reg if reg else (0, 0, GW, GH)
    d = bytearray(GW * GH * 3)
    sums = [0, 0, 0]
    over = 0
    sq = 0
    for yy in range(y, y + h):
        for xx in range(x, x + w):
            i = (yy * GW + xx) * 3
            dr, dg, db = abs(ref[i] - ours[i]), abs(ref[i + 1] - ours[i + 1]), abs(ref[i + 2] - ours[i + 2])
            sums[0] += dr; sums[1] += dg; sums[2] += db
            sq += dr * dr + dg * dg + db * db
            if max(dr, dg, db) > a.tol:
                over += 1
            d[i] = min(255, dr * 4); d[i + 1] = min(255, dg * 4); d[i + 2] = min(255, db * 4)
    n = w * h
    mad = sum(sums) / (3.0 * n)
    rmse = math.sqrt(sq / (3.0 * n))
    out = a.out_png or os.path.join(OUT, 'compare_%s%s.png' % (stem(ref_path), '' if at is None else '_t%.3f' % at))
    write_png(out, bytes(d), GW, GH)
    if a.sbs:
        sbs = bytearray()
        for yy in range(GH):
            sbs += ref[yy * GW * 3:(yy + 1) * GW * 3] + ours[yy * GW * 3:(yy + 1) * GW * 3] + bytes(d[yy * GW * 3:(yy + 1) * GW * 3])
        sp = out[:-4] + '_sbs.png'
        write_png(sp, bytes(sbs), GW * 3, GH)
        print('side by side (reference | ours | difference x4):', sp)
    table([('%d,%d,%d,%d' % (x, y, w, h), '%.2f' % mad, '%.1f/%.1f/%.1f' % tuple(s / n for s in sums), '%.2f' % rmse, '%.2f%%' % (100.0 * over / n), out)],
          ('region', 'mean abs diff', 'per channel R/G/B', 'rmse', 'pixels > %d' % a.tol, 'diff image'))


# ------------------------------------------------------------------ main
def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)

    def common(p, video=True):
        if video:
            p.add_argument('video')
        p.add_argument('--game-rect', help='X,Y,W,H of the game area inside the video (video pixels); default the whole frame')
        p.add_argument('--out', default=OUT, help='output folder (default build/frames)')

    p = sub.add_parser('frame', help=cmd_frame.__doc__); common(p)
    p.add_argument('--at', nargs='+', required=True)
    p.add_argument('--game', action='store_true', help='scale to 800x600 game coordinates (implied by --game-rect)')
    p.set_defaults(fn=cmd_frame)
    p = sub.add_parser('burst'); common(p)
    p.add_argument('--at', required=True); p.add_argument('--count', type=int, default=30); p.add_argument('--fps', type=float)
    p.add_argument('--game', action='store_true')
    p.set_defaults(fn=cmd_burst)
    p = sub.add_parser('stats'); common(p)
    p.add_argument('--region', required=True, help='x,y,w,h in 800x600 game coordinates')
    p.add_argument('--from', dest='t_from'); p.add_argument('--to', dest='t_to'); p.add_argument('--fps', type=float)
    p.add_argument('--csv'); p.add_argument('--min-amp', type=float, default=2.0, help='below this p5-p95 luma spread there is no pulse')
    p.set_defaults(fn=cmd_stats)
    p = sub.add_parser('segments'); common(p)
    p.add_argument('--fps', type=float, default=10.0); p.add_argument('--threshold', type=float, default=18.0, help='mean abs gray difference (0-255) between frames that counts as a cut')
    p.add_argument('--min-gap', type=float, default=0.5, help='seconds: cuts closer than this are one boundary'); p.add_argument('--from', dest='t_from'); p.add_argument('--to', dest='t_to')
    p.add_argument('--csv'); p.add_argument('--diff-csv', help='also write the per-frame differences')
    p.set_defaults(fn=cmd_segments)
    p = sub.add_parser('tiles'); common(p, video=False)
    p.add_argument('spec', nargs='+', help='PATH[@T]=N: a screenshot or a recording time, and the word length N')
    p.add_argument('--row-box', default='100,90,600,130', help='x,y,w,h in game coordinates: where to look for the word row')
    p.add_argument('--template', default='tiles/tile_basic', help='tile art: a pak image name under build/extracted/images (mask NAME_ found by itself) or a file')
    p.add_argument('--template-mask'); p.add_argument('--cels', type=int, default=2, help='cels in the template strip (tile_basic has 2; cel 0 is used)')
    p.add_argument('--min-width', type=int, default=14); p.add_argument('--max-width', type=int, default=60)
    p.add_argument('--min-score', type=float, default=0.5); p.add_argument('--csv'); p.add_argument('--mark', action='store_true', help='write PNGs with the boxes drawn in')
    p.set_defaults(fn=cmd_tiles)
    p = sub.add_parser('compare'); common(p, video=False)
    p.add_argument('ref', help='recording@T or a screenshot'); p.add_argument('ours', help='our PC render (e.g. build/battle.png)')
    p.add_argument('--region'); p.add_argument('--tol', type=int, default=24); p.add_argument('--out-png'); p.add_argument('--sbs', action='store_true')
    p.set_defaults(fn=cmd_compare)
    a = ap.parse_args(argv)
    a.fn(a)


if __name__ == '__main__':
    main()
