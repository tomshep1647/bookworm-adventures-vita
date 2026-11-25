#!/bin/sh
# cutscenes.sh INPUT_DIR OVERLAY - the game's Flash cutscenes (T47; the owner's copies in input/*.swf) as H.264 videos the Vita can decode in hardware:
# OVERLAY/images/cutscenes/NAME.mp4 (640x480, 30 fps: the Vita's player showed a 45 fps film at 30, half again too slow; frames are dropped to keep time, yuv420p, no sound: the films have none), NAME.labels (frame label -> second, for a tap to
# skip to the next scene) and NAME.swf (a copy: the scripts io.open() it before they play it). Rendered by our tools/swfrender (build/swfrender). Never in git.
set -e
IN=$1; OVL=$2; OUT="$OVL/images/cutscenes"; R=build/swfrender
mkdir -p "$OUT" build/cutscenes
for f in "$IN"/*.swf; do
    n=$(basename "$f" .swf)
    python3 -c "
import zlib, struct, sys
d = open(sys.argv[1], 'rb').read()
b = zlib.decompress(d[8:]) if d[:3] == b'CWS' else d[8:]
open(sys.argv[2], 'wb').write(b'FWS' + d[3:4] + struct.pack('<I', len(b) + 8) + b)" "$f" "build/cutscenes/$n.swf"
    fps=$($R "build/cutscenes/$n.swf" --info 2>&1 | sed -n 's/.* \([0-9.]*\) fps.*/\1/p' | head -1)
    $R "build/cutscenes/$n.swf" --info 2>&1 | sed -n 's/^  frame \([0-9]*\): \(.*\)$/\1 \2/p' | awk -v fps="$fps" '{ printf "%.3f %s\n", $1 / fps, $2 }' > "$OUT/$n.labels"
    $R "build/cutscenes/$n.swf" 2> "build/cutscenes/$n.log" | ffmpeg -loglevel error -y -f rawvideo -pix_fmt rgb24 -s 640x480 -r "$fps" -i - \
        -vf fps=30 -c:v libx264 -profile:v main -level 3.1 -pix_fmt yuv420p -preset slow -crf 20 -movflags +faststart "$OUT/$n.mp4"
    cp "$f" "$OUT/$n.swf"
    echo "cutscene $n: $(tail -1 build/cutscenes/$n.log | sed 's/swfrender: //'), $(du -k "$OUT/$n.mp4" | cut -f1) KB"
done
