#!/bin/sh
# vita_livearea.sh EXE OVERLAY OUTDIR - the VPK's icon and LiveArea from the owner's own copy (T49; the owner, 2026-11-25: the app's name and icon reflect the
# game, and its art may go into the locally built VPK; never into git). Writes OUTDIR/icon0.png (128x128, the exe's own 256x256 Windows icon scaled),
# OUTDIR/livearea/contents/bg.png (840x500, the main menu's background) and startup.png (280x158, the game's logo over the background), all 8-bit palette
# PNGs as the Vita wants them, and copies our template.xml. Needs ffmpeg and python3.
set -e
EXE=$1; OVL=$2; OUT=$3
mkdir -p "$OUT/livearea/contents"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$EXE" "$T/icon.rgba" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
pe = struct.unpack('<I', d[0x3c:0x40])[0]; ns = struct.unpack('<H', d[pe+6:pe+8])[0]; oh = struct.unpack('<H', d[pe+20:pe+22])[0]
rsrc = None
for i in range(ns):
    o = pe + 24 + oh + 40 * i
    if d[o:o+8].rstrip(b'\0') == b'.rsrc': rsrc = struct.unpack('<II', d[o+12:o+16] + d[o+20:o+24])   # (rva, raw)
rva, raw = rsrc
def ents(o):
    n = sum(struct.unpack('<HH', d[o+12:o+16])); return [struct.unpack('<II', d[o+16+8*i:o+24+8*i]) for i in range(n)]
best = None
for t, o in ents(raw):
    if t != 3: continue                                      # RT_ICON
    for _, o2 in ents(raw + (o & 0x7fffffff)):
        for _, o3 in ents(raw + (o2 & 0x7fffffff)):
            drva, size = struct.unpack('<II', d[raw+o3:raw+o3+8]); b = d[drva-rva+raw:drva-rva+raw+size]
            if b[:4] != b'\x28\0\0\0': continue
            w, h2, _, bpp = struct.unpack('<iiHH', b[4:16])
            if bpp == 32 and (best is None or w > best[0]): best = (w, b)
w, b = best
px = b[40:40 + w * w * 4]; out = bytearray()
for y in range(w):
    r = px[(w - 1 - y) * w * 4:(w - y) * w * 4]
    for x in range(w): B, G, R, A = r[4*x:4*x+4]; out += bytes((R, G, B, A))
open(sys.argv[2], 'wb').write(out); print(w)
PY
S=$(python3 -c "import os;print(int((os.path.getsize('$T/icon.rgba')//4)**0.5))")
PAL='split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=sierra2_4a'
ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgba -s ${S}x${S} -i "$T/icon.rgba" -f lavfi -i color=black:s=128x128:d=0.04 \
    -filter_complex "[0]scale=128:128:flags=lanczos[i];[1][i]overlay=format=auto:shortest=1,$PAL" -frames:v 1 "$OUT/icon0.png"
# the background has the menu's "Welcome Back," bubble painted in: the logo goes over it
ffmpeg -loglevel error -y -i "$OVL/images/mainmenu/mainmenu_bg.png" -i "$OVL/images/mainmenu/mainmenu_title.png" -i "$OVL/images/mainmenu/mainmenu_title_.png" \
    -filter_complex "[0]scale=840:630:flags=lanczos,crop=840:500:0:130[bg];[2]format=gray[m];[1][m]alphamerge,scale=620:-1:flags=lanczos[l];[bg][l]overlay=(W-w)/2:0:format=auto,$PAL" \
    -frames:v 1 "$OUT/livearea/contents/bg.png"
ffmpeg -loglevel error -y -i "$OVL/images/mainmenu/mainmenu_bg.png" -i "$OVL/images/mainmenu/mainmenu_title.png" -i "$OVL/images/mainmenu/mainmenu_title_.png" \
    -filter_complex "[0]scale=280:210,crop=280:158:0:0[bg];[2]format=gray[m];[1][m]alphamerge,scale=264:-1:flags=lanczos[l];[bg][l]overlay=(W-w)/2:(H-h)/2:format=auto,$PAL" \
    -frames:v 1 "$OUT/livearea/contents/startup.png"
cp "$(dirname "$0")/../src/vita/livearea/template.xml" "$OUT/livearea/contents/template.xml"
echo "livearea: $OUT (icon from the exe's ${S}x${S} icon)"
