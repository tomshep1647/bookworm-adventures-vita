#!/bin/bash
# make overlay (after jp2overlay.sh): render each subsong of the game's music module (sounds/music.mo3, MO3 = compressed tracker module, played by the exe
# through FMOD's FMUSIC_SetOrder) to an OGG file in the overlay: music/subsong_NN.ogg. The Vita and PC builds stream these (src/audio/); no tracker or MO3
# decoder on the device. Which MUSIC_* name is which subsong: data/music_map.txt (our own table). Our build output only: build/ is git-ignored, the rendered
# music is the owner's data and must never be committed.
#   tools/music_render.sh [EXTRACTED_DIR [OUT_DIR]]     defaults: build/extracted build/overlay
# Needs an ffmpeg built with libopenmpt (Ubuntu's is) and libvorbis.
set -euo pipefail
SRC=${1:-build/extracted}
OUT=${2:-build/overlay}
MO3="$SRC/sounds/music.mo3"
[ -f "$MO3" ] || { echo "$MO3 not found: run make extract first"; exit 1; }
fmts=$(ffmpeg -hide_banner -formats 2>/dev/null || true); grep -q libopenmpt <<< "$fmts" || { echo "ffmpeg has no libopenmpt: cannot read $MO3"; exit 1; }
mkdir -p "$OUT/music"
n=0
for i in $(seq 0 63); do
    ffmpeg -hide_banner -loglevel error -subsong "$i" -i "$MO3" -t 1 -f null - 2>/dev/null || break   # past the last subsong
    out=$(printf "%s/music/subsong_%02d.ogg" "$OUT" "$i")
    ffmpeg -hide_banner -loglevel error -y -subsong "$i" -i "$MO3" -ac 2 -ar 44100 -c:a libvorbis -q:a 4 "$out"
    n=$((n + 1))
done
echo "music: $n subsong(s) rendered to $OUT/music/subsong_NN.ogg ($(du -sh "$OUT/music" | cut -f1))"
