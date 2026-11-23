#!/usr/bin/env python3
"""exe_loadtips.py EXE OUT - the loading screen's tip lines from the owner's exe (T39) into the overlay (git-ignored).

The C++ loading dialog shows one line under "Loading..." ("Looking for Cassandra..." in the owner's frame reference/native/loadingscreen.png). The lines
are strings in the game image (behind the CD-protect wrapper), stored together: they are the run of strings that end in "..." right after the string
"StartFullyDisplayed" and before "GenericConvPanelUpdateCallback". No disassembly: a scan of the printable strings. Writes OUT, one line each.
Nothing from the exe goes into git: OUT lives under build/overlay.
"""
import re, sys


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    d = open(sys.argv[1], 'rb').read()
    strs = [m.group().decode('latin-1') for m in re.finditer(rb'[\x20-\x7e]{4,}', d)]
    try:
        a = strs.index('StartFullyDisplayed')
        b = strs.index('GenericConvPanelUpdateCallback', a)
    except ValueError:
        sys.exit('exe_loadtips: anchors not found in ' + sys.argv[1])
    tips = [s for s in strs[a + 1:b] if s.endswith('...')]
    other = [s for s in strs[a + 1:b] if not s.endswith('...')]
    if not 5 <= len(tips) <= 100 or any(len(s) > 7 for s in other):     # short strings between them are padding / data, not text
        sys.exit('exe_loadtips: unexpected run between the anchors (%d strings, %d tips)' % (b - a - 1, len(tips)))
    with open(sys.argv[2], 'w') as f:
        f.write('\n'.join(tips) + '\n')
    print('exe_loadtips: %d tip lines -> %s' % (len(tips), sys.argv[2]))


if __name__ == '__main__':
    main()
