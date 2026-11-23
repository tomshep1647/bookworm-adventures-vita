# Sound and music (T30)

## What the exe did
- Effects: SexyApp's sound manager. The scripts call `gCApp:PlaySample(SOUND_X)` and friends (13 methods, plus `sexy.PlaySample`). `SOUND_*` are
  resources (resources.xml and the book XMLs, `<Sound id path>`), files `sounds/*.ogg` (156) and a few `.wav`.
- Music: FMOD's FMUSIC (exe strings `FMUSIC_LoadSong`, `FMUSIC_SetOrder`, ...) playing one tracker module, `sounds/music.mo3` (MO3 = compressed
  tracker module). A song is an **order position** in it. The book scripts set the `MUSIC_*` globals to those positions themselves (Book1: battle 0,
  map 27, boss 32; Book: win level 39, win boss 40, death 158, `MUSIC_FADE_SPEED` 0.005; Book2: 42/67/72; Book3: 102/128/133; TimedMode: 0/27/32).
  Note: tools/dis.py labels the store as GETGLOBAL after a LOADK (the pseudo-code hides it): look at the bytecode.

## Ours
- `tools/music_render.sh` (in `make overlay`): ffmpeg with libopenmpt renders each of the module's 16 subsongs to `music/subsong_NN.ogg` in the overlay
  (owner data, never committed; on the Vita in `ux0:data/bookworm/overlay/music/`).
- `src/audio/audio.c`: a portable mixer. Effects are decoded on first use with stb_vorbis (third_party/stb, v1.25, public domain) and kept; voices with
  linear resampling, pan, volume, pitch in semitones, loop, fade; delayed and chained sounds (`audio_tick`). Music streams from memory in two slots
  (crossfade); `audio_music_queue` starts a song when the current non-looping one ends (`PlaySongWhenDone`).
- `src/audio/audio_sdl.c`: an SDL2 device, 44.1 kHz stereo, 1024-frame buffer (PC and Vita).
- engine.c "sound": the natives and the position -> subsong table. The subsongs follow the module order and the positions map in order; lengths agree.
  Subsongs 8 and 12-14 have no script position: the main menu's song (played by the C++) is guessed as 8.
- Units, all TODO(verify): fade speeds per 1/100 s update; `PlayDelayedSample` / `PlayChainedSample` delays in 1/100 s; pitch in semitones;
  `PlayCachedSample` (the low-health beep) loops until `ReleaseCachedSample`.
- Tests: tests/audiotest.c (decode, pitch, loop, fade, delay, stream, crossfade, queue) in `make test`. The headless driver logs `music:` lines.

## T35: effects decoded ahead of use (2026-11-23)
A low-priority thread (audio_sdl_prefetch) decodes every effect from start-up, one copy per file (the ~500 SOUND_ ids share ~160 files), buffers trimmed:
11.7 MB, done ~11 s after launch on the Vita. fs_read is locked while it runs (fs_set_lock). Decoding per id filled the Vita's 128 MB newlib heap and crashed
(a failed malloc in dict_load, then in table_set). The log prints decoded/sync/deferred counts with each memory line.
