#!/usr/bin/env python3
"""pamrender_test.py - regenerates the mmlex-vs-native-screen comparison (docs/pam.md, Checkpoint 3) and fails if the match drops.
Skipped (exit 0) without build/extracted, reference/native/menu.png or ffmpeg: those are the owner's files and never in git."""
import os, shutil, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
os.chdir(root)
need = ['build/extracted/images/pam/mmlex.pam', 'reference/native/menu.png']
if any(not os.path.exists(f) for f in need) or not shutil.which('ffmpeg') or not shutil.which('ffprobe'):
    print("pamrender_test: skipped (needs build/extracted, reference/native/menu.png, ffmpeg)"); sys.exit(0)
sys.path.insert(0, 'tools'); import pamrender
fail = 0
for frame in (0, 100):
    d, ox, oy, n = pamrender.fit_mmlex(frame)
    ok = d < 6.0 and (ox, oy) == (290, 269) and n > 1500      # measured: 2.4 at (290,269), 5504 px, every 3rd sampled
    print("pamrender_test: frame %d diff %.2f at (%d,%d), %d samples %s" % (frame, d, ox, oy, n, "ok" if ok else "FAIL"))
    fail += not ok
sys.exit(1 if fail else 0)
