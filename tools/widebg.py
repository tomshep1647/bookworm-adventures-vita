#!/usr/bin/env python3
"""widebg.py - widescreen scene previews for every arena scene (docs/widescreen.md); `make widebg`.
For book 1..3, chapter 1..10: the sky the book script's SetupStage picks for the chapter (read from the bytecode through tools/pseudo.py), its file from
properties/BookN.xml, and MG<b>-<c>.pam / FG<b>-<c>.pam at "stage1"; plus the Arena's stadium. build/widebg renders each into build/widebg_out/<scene>.png
(three bands: original 800, plain stretch, spread), then a contact sheet per method. Everything written is made from the game's art: build/ only."""
import os, re, subprocess, sys
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
EX = os.path.join(ROOT, 'build/extracted')
OUT = os.path.join(ROOT, 'build/widebg_out')

def image_paths(xml):
    """IMAGE_ id -> path without extension, following SetDefaults path/idprefix in file order"""
    m, path, prefix = {}, '', ''
    for line in open(xml, encoding='latin-1'):
        d = re.search(r'<SetDefaults\s+path="([^"]*)"\s+idprefix="([^"]*)"', line)
        if d: path, prefix = d.group(1).replace('\\\\', '/').replace('\\', '/'), d.group(2); continue
        i = re.search(r'<Image\s+id="([^"]+)"\s+path="([^"]+)"', line)
        if i: m[prefix + i.group(1)] = os.path.normpath(os.path.join(path, i.group(2))).replace('\\', '/')
    return m

def chapter_skies(book):
    """chapter -> IMAGE id, from SetupStage's if-chain (chap_num == N ... img = IMAGE_X)"""
    src = subprocess.run([sys.executable, os.path.join(ROOT, 'tools/pseudo.py'), os.path.join(EX, 'scripts/books/Book%d.luc' % book)],
                         capture_output=True, text=True).stdout
    body = src.split('function SetupStage', 1)[1].split('\n  end', 1)[0]
    out, chap = {}, None
    for line in body.splitlines():
        c = re.search(r'chap_num == (\d+)', line)
        if c: chap = int(c.group(1))
        i = re.search(r'img = (IMAGE_\w+)', line)
        if i and chap is not None: out[chap] = i.group(1)
    return out

def main():
    os.makedirs(OUT, exist_ok=True)
    tool = os.path.join(ROOT, 'build/widebg')
    extra = sys.argv[1:]                      # PROP_S [WIDE_PX]
    scenes = []
    for b in (1, 2, 3):
        ids = image_paths(os.path.join(EX, 'properties/Book%d.xml' % b))
        for c, img in sorted(chapter_skies(b).items()):
            scenes.append(('b%d_ch%02d' % (b, c), ids.get(img, '-'), 'MG%d-%d.pam' % (b, c), 'FG%d-%d.pam' % (b, c)))
    scenes.append(('arena', 'images/arenas/Arena/Sunny_sky', 'MG_Stadium.pam', 'FG_Stadium.pam'))
    for name, sky, mg, fg in scenes:
        r = subprocess.run([tool, EX, os.path.join(OUT, name + '.png'), sky, mg, fg, 'stage1'] + extra, capture_output=True, text=True)
        print('%-9s sky %-40s %s' % (name, sky, (r.stderr.strip().replace('\n', '; ') or 'ok')))
    # contact sheet of the plain stretch (the middle band, half size, two columns) through ffmpeg; the method chosen 2026-11-24 (docs/widescreen.md)
    tmp = os.path.join(OUT, 'sheet'); os.makedirs(tmp, exist_ok=True)
    for i, (name, *_ ) in enumerate(scenes):
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(OUT, name + '.png'), '-vf', 'crop=1059:285:0:289,scale=530:143',
                        os.path.join(tmp, '%02d.png' % i)], check=True)
    rows = (len(scenes) + 1) // 2
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', os.path.join(tmp, '%02d.png'), '-vf', 'tile=2x%d:padding=4:color=0x282828' % rows,
                    '-frames:v', '1', os.path.join(OUT, 'sheet_plain.png')], check=True)
    print('%d scenes -> %s (contact sheet: sheet_plain.png)' % (len(scenes), OUT))

if __name__ == '__main__':
    main()
