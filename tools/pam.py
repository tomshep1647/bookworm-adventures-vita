#!/usr/bin/env python3
"""pam.py - PopCap PAM animation reader (header, part list, sprites, main timeline). Fields and evidence: docs/pam.md.
Usage: pam.py FILE.pam   (prints a summary)"""
import struct, sys

MAGIC = 0xBAF01954

def parse_header(d):
    """-> dict(version, fps, x, y, w, h, parts=[(name, extra6)], end) ; raises ValueError"""
    if len(d) < 19: raise ValueError("too short")
    magic, version, fps, x, y, w, h, count = struct.unpack_from('<IIBhhhhH', d, 0)
    if magic != MAGIC: raise ValueError("bad magic %08x" % magic)
    if version != 1: raise ValueError("unknown version %d" % version)
    o = 19
    parts = []
    for _ in range(count):
        n, = struct.unpack_from('<H', d, o); o += 2
        name = d[o:o + n].decode('latin-1'); o += n
        parts.append((name, d[o:o + 6])); o += 6   # raw 6 bytes; image_transform() decodes them
    if o > len(d): raise ValueError("part list runs past the end")
    return dict(version=version, fps=fps, x=x, y=y, w=w, h=h, parts=parts, end=o)

def image_transform(extra6):
    """the 6 bytes after a part name (version 1): (rot radians, x px, y px) = i16/1000, i16/20, i16/20 (PopStudio ImageInfo)"""
    r, x, y = struct.unpack('<hhh', extra6)
    return r / 1000.0, x / 20.0, y / 20.0

def _str(d, o):
    n, = struct.unpack_from('<H', d, o)
    return d[o + 2:o + 2 + n].decode('latin-1'), o + 2 + n

def _count(d, o):
    n = d[o]; o += 1
    if n == 255: n, = struct.unpack_from('<H', d, o); o += 2
    return n, o

def _timeline(d, o):
    """one timeline: u16 frame count, frames -> (frames, offset). Units: see docs/pam.md. Frame = dict with keys remove, append, change,
    label, stop, commands (absent when the flag is not set)."""
    nf, = struct.unpack_from('<H', d, o); o += 2
    frames = []
    for _ in range(nf):
        fl = d[o]; o += 1
        if fl & 0xC0: raise ValueError("unknown frame flags %02x at %d" % (fl, o - 1))
        f = dict(flags=fl)
        if fl & 1:                       # remove: u8 n, n x u16 object id
            n, o = _count(d, o); f['remove'] = []
            for _ in range(n):
                v, = struct.unpack_from('<H', d, o); o += 2
                if v >= 2047: v, = struct.unpack_from('<i', d, o); o += 4
                f['remove'].append(v)
        if fl & 2:                       # append: u8 n, n x (u16 id|0x8000 sprite, u8 resource index)
            n, o = _count(d, o); f['append'] = []
            for _ in range(n):
                v, = struct.unpack_from('<H', d, o); o += 2
                i = v & 2047
                if i == 2047: i, = struct.unpack_from('<i', d, o); o += 4
                a = dict(id=i, sprite=bool(v & 0x8000), additive=bool(v & 0x4000), res=d[o]); o += 1
                if v & 0x2000: a['preload'], = struct.unpack_from('<h', d, o); o += 2
                if v & 0x1000: a['name'], o = _str(d, o)
                if v & 0x0800: a['timescale'] = struct.unpack_from('<i', d, o)[0] / 65536.0; o += 4
                f['append'].append(a)
        if fl & 4:                       # change: u8 n, n x (u16 id|flags, i16 x, i16 y, [i16 rot], [u8 r,g,b,a])
            n, o = _count(d, o); f['change'] = []
            for _ in range(n):
                v, = struct.unpack_from('<H', d, o); o += 2
                i = v & 1023
                if i == 1023: i, = struct.unpack_from('<i', d, o); o += 4
                if v & 0x1800 or v & 0x8000 or v & 0x0400: raise ValueError("move flags %04x not seen in the files" % v)  # matrix/long/srcrect/anim
                c = dict(id=i)
                if v & 0x4000: c['rot'] = struct.unpack_from('<h', d, o)[0] / 1000.0; o += 2   # radians
                c['x'], c['y'] = [t / 20.0 for t in struct.unpack_from('<hh', d, o)]; o += 4    # pixels
                if v & 0x2000: c['color'] = tuple(d[o:o + 4]); o += 4                           # r,g,b,a
                f['change'].append(c)
        if fl & 8: f['label'], o = _str(d, o)
        if fl & 0x10: f['stop'] = True   # no payload
        if fl & 0x20:                    # commands: u8 n, n x (string, string)
            n = d[o]; o += 1; f['commands'] = []   # fscommand(name, parameter)
            for _ in range(n):
                a, o = _str(d, o); b, o = _str(d, o); f['commands'].append((a, b))
        frames.append(f)
    return frames, o

def parse(d):
    """-> header dict plus sprites=[frames...] and main=frames; raises ValueError unless it consumes the file exactly"""
    h = parse_header(d); o = h['end']
    ns, = struct.unpack_from('<H', d, o); o += 2
    h['sprites'] = []
    for _ in range(ns):
        fr, o = _timeline(d, o); h['sprites'].append(fr)
    h['main'], o = _timeline(d, o)
    if o != len(d): raise ValueError("%d leftover byte(s)" % (len(d) - o))
    return h

if __name__ == '__main__':
    h = parse(open(sys.argv[1], 'rb').read())
    print({k: v for k, v in h.items() if k not in ('parts', 'sprites', 'main')},
          len(h['parts']), "parts,", len(h['sprites']), "sprites, main", len(h['main']), "frames")
