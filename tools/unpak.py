#!/usr/bin/env python3
"""Unpack a PopCap-framework .pak (as used by the PC game).

Usage: unpak.py <input.pak> [output_dir]

Format (all bytes XORed with 0xF7):
  u32 magic 0xBAC04AC0, u32 version (0)
  repeat: u8 flags (bit 0x80 = end of index), u8 name_len, name (backslash paths),
          u32 size, u64 filetime
  then the file bodies, concatenated in index order.
"""
import struct, sys, os, collections
if len(sys.argv) < 2:
    sys.exit(__doc__)
src = sys.argv[1]
out = sys.argv[2] if len(sys.argv) > 2 else 'extracted'
d = bytes(b ^ 0xF7 for b in open(src, 'rb').read())
magic, ver = struct.unpack('<II', d[:8])
if magic != 0xBAC04AC0:
    sys.exit('not a PopCap pak (magic %08x)' % magic)
p = 8; ents = []
while True:
    fl = d[p]; p += 1
    if fl & 0x80: break
    n = d[p]; p += 1
    name = d[p:p + n].decode('latin1'); p += n
    sz, = struct.unpack('<I', d[p:p + 4]); p += 4 + 8
    ents.append((name, sz))
off = p; ext = collections.Counter()
for name, sz in ents:
    path = os.path.join(out, name.replace('\\', '/'))
    os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
    open(path, 'wb').write(d[off:off + sz]); off += sz
    ext[os.path.splitext(name)[1].lower()] += 1
print('%d files extracted to %s (pak ends at %d of %d bytes)' % (len(ents), out, off, len(d)))
for e, c in ext.most_common(): print('  %-6s %d' % (e or '(none)', c))
