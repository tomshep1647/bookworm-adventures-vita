#!/bin/bash
# make overlay: convert every JPEG 2000 file of the extracted pak to PNG, same relative path and case, into an
# overlay folder that fs.c reads before the pak (see src/res/fs.h). The pak is not touched. Our build output only:
# build/ is git-ignored, the PNGs are the owner's data and must never be committed.
#   tools/jp2overlay.sh [EXTRACTED_DIR [OUT_DIR]]     defaults: build/extracted build/overlay
# Needs opj_decompress (OpenJPEG's reference decoder): sudo apt install libopenjp2-tools
set -euo pipefail
SRC=${1:-build/extracted}
OUT=${2:-build/overlay}
command -v opj_decompress >/dev/null || { echo "opj_decompress not found: sudo apt install libopenjp2-tools"; exit 1; }
[ -d "$SRC" ] || { echo "$SRC not found: run make extract first"; exit 1; }
rm -rf "$OUT"
n=0
while IFS= read -r -d '' f; do
    rel=${f#"$SRC"/}
    out="$OUT/${rel%.*}.png"
    mkdir -p "$(dirname "$out")"
    if ! opj_decompress -i "$f" -o "$out" > "$OUT.log" 2>&1 || [ ! -s "$out" ]; then
        echo "FAIL converting $rel:"; cat "$OUT.log"; exit 1
    fi
    n=$((n + 1))
done < <(find "$SRC" -iname '*.jp2' -print0 | LC_ALL=C sort -z)
rm -f "$OUT.log"
echo "$n PNG files in $OUT ($(du -sk "$OUT" | cut -f1) KB)"
