#!/usr/bin/env python3
"""exe_letterfreq.py EXE OUT - the board's base letter frequencies from the owner's exe (T34) into the overlay (git-ignored).

The exe is a PopCap CD-protect wrapper; the game image follows its PE sections uncompressed. Its data holds one table of 26 u32 per letter A..Z
in fixed point (value << 8), stored many times back to back. Found by shape, not by known values: a run of 26 positive multiples of 256, repeated
consecutively at least 4 times, whose largest entry is E. No disassembly: a data scan (the owner allowed reading the exe, NEEDS_HUMAN 11).
Writes OUT as 26 lines "LETTER WEIGHT" (weight = value >> 8). Nothing from the exe goes into git: OUT lives under build/overlay.
"""
import struct, sys


def find(d):
    n = 26 * 4
    for off in range(0, len(d) - n * 4, 4):
        t = d[off:off + n]
        if t != d[off + n:off + 2 * n] or t != d[off + 2 * n:off + 3 * n] or t != d[off + 3 * n:off + 4 * n]:
            continue
        v = struct.unpack('<26I', t)
        if min(v) == 0 or any(x & 0xFF for x in v) or max(v) >> 8 > 100000 or len(set(v)) < 10:
            continue
        if v[4] != max(v):     # E is the most common letter
            continue
        copies = 1
        while d[off + copies * n:off + (copies + 1) * n] == t:
            copies += 1
        return off, copies, [x >> 8 for x in v]
    return None


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    d = open(sys.argv[1], 'rb').read()
    r = find(d)
    if not r:
        sys.exit('exe_letterfreq: no letter table found in ' + sys.argv[1])
    off, copies, w = r
    with open(sys.argv[2], 'w') as f:
        for i, x in enumerate(w):
            f.write('%c %d\n' % (65 + i, x))
    print('exe_letterfreq: table at file offset 0x%x (%d copies), sum %d -> %s' % (off, copies, sum(w), sys.argv[2]))


if __name__ == '__main__':
    main()
