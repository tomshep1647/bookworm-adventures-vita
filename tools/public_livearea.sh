#!/bin/sh
# public_livearea.sh OUTDIR - the public VPK's icon and LiveArea: our own art (letter tiles in DejaVu Serif Bold on a plain background), nothing from
# the game. Writes OUTDIR/icon0.png (128x128), bg.png (840x500) and startup.png (280x158) as 8-bit palette PNGs, as the Vita wants them. Needs ffmpeg
# with drawtext and the DejaVu fonts. The output is committed (src/vita/livearea/); rerun only to change the look.
set -e
OUT=$1; mkdir -p "$OUT"
F=/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf
PAL='split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=none'
# tile X Y SIZE LETTER: a cream tile with a dark edge and a shadow, the letter centred
tile() { s=$3; echo "drawbox=x=$(($1+s/16)):y=$(($2+s/16)):w=$s:h=$s:color=0x1a2a1a@0.55:t=fill,drawbox=x=$1:y=$2:w=$s:h=$s:color=0x5a3a1c:t=fill,drawbox=x=$(($1+s/20+1)):y=$(($2+s/20+1)):w=$((s-2*(s/20+1))):h=$((s-2*(s/20+1))):color=0xf3dfae:t=fill,drawtext=fontfile=$F:text=$4:fontsize=$((s*7/10)):fontcolor=0x3b2410:x=$1+($s-tw)/2:y=$2+($s-th)/2"; }
row() {  # row WORD X Y SIZE GAP
    w=$1; x=$2; f=""; i=0
    while [ $i -lt ${#w} ]; do c=$(printf %s "$w" | cut -c$((i+1))); f="$f${f:+,}$(tile $x $3 $4 $c)"; x=$((x+$4+$5)); i=$((i+1)); done; echo "$f"; }
BG=0x2f6b4f
ffmpeg -loglevel error -y -f lavfi -i "color=c=$BG:s=128x128:d=0.04" -vf "drawbox=x=0:y=0:w=128:h=128:color=0x245540:t=6,$(tile 14 10 64 B),$(tile 50 50 64 A),$PAL" -frames:v 1 "$OUT/icon0.png"
ffmpeg -loglevel error -y -f lavfi -i "color=c=$BG:s=840x500:d=0.04" -vf "$(row BOOKWORM 64 120 84 7),$(row ADVENTURES 59 250 66 9),drawtext=fontfile=$F:text='Fan port for PS Vita':fontsize=30:fontcolor=0xf3dfae:x=(w-tw)/2:y=390,$PAL" -frames:v 1 "$OUT/bg.png"
ffmpeg -loglevel error -y -f lavfi -i "color=c=$BG:s=280x158:d=0.04" -vf "$(row PLAY 34 33 48 8),drawtext=fontfile=$F:text='Bookworm Adventures':fontsize=17:fontcolor=0xf3dfae:x=(w-tw)/2:y=108,$PAL" -frames:v 1 "$OUT/startup.png"
echo "public livearea: $OUT"
