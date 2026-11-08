#!/usr/bin/env python3
"""pam.py - PopCap PAM animation reader, checkpoint 1: header and part (image) list only.
Fields and evidence: docs/pam.md. Usage: pam.py FILE.pam"""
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
        parts.append((name, d[o:o + 6])); o += 6
    if o > len(d): raise ValueError("part list runs past the end")
    return dict(version=version, fps=fps, x=x, y=y, w=w, h=h, parts=parts, end=o)

if __name__ == '__main__':
    h = parse_header(open(sys.argv[1], 'rb').read())
    print({k: v for k, v in h.items() if k != 'parts'})
    for n, e in h['parts']: print(n, e.hex())
