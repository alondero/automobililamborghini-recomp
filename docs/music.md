# Your own music

Status: **Implemented**. It does nothing until you add files.

## For players

1. Open the folder with your settings file, `graphics.json`. The [README](../README.md) says where it is.
2. Make a folder called `music` in it.
3. Copy your music there with these names:

| File | Plays |
|---|---|
| `menu` | in the menus and on the title screen |
| `results` | after a race |
| `circuit-1` to `circuit-6` | in a race on that circuit |

Each file is an OGG Vorbis, FLAC or WAV file, for example `circuit-1.ogg`. Where you have no
file, the game's own song plays. A damaged file does the same.

**Music volume** in F1 settings, **Enhancements**, **Sound**, works for both. So does the
game's own music volume. Turn **Your own music** off to hear the game's songs without
removing your files.

Races with three or four players have no music, as in the original game.

## Loops

A song starts again at its end. To loop a part of it, use one of these:

- The tags `LOOPSTART` with `LOOPEND` or `LOOPLENGTH` in an OGG or FLAC file, in samples.
- The loop of a WAV file's `smpl` chunk.
- A list, `music.json`, in the same folder:

```json
{
  "menu": "my-song.ogg",
  "circuit-1": { "file": "race/one.flac", "loop_start": 48000, "loop_end": 2400000, "volume": 0.8 }
}
```

The list goes before the names of the files, and its loop goes before the tags. A file must
be inside the `music` folder.

## How it works

| Part | Source |
|---|---|
| When a song starts, stops or fades | `guest/music_player.c`, `lambo_music()` |
| Choice of the file, and the volume of the game's own song | `src/lambo_sound_runtime.cpp` |
| Reading ahead, loops, fades and mixing | `src/lambo_music_stream.*` |
| WAV and FLAC, and OGG through stb_vorbis | `src/lambo_music_decoder.*`, `src/lambo_vorbis.c` |

While a file plays, the game's own song plays on at volume 0. The game waits for that song
when it stops the music, so it must exist.

A worker thread decodes ahead. The audio thread only copies: it takes no lock, asks for no
memory and opens no file. The file is mixed at the rate of the sound device, after the
game's sound has been converted from 22050 Hz.

## Checks

~~~text
ctest --test-dir build -R "lambo_music|lambo_sound_runtime"
python tools/run_game_scenario.py scenarios/custom-music.json
~~~

On Linux the same test also runs under ThreadSanitizer, which watches the two threads.

`tests/test_music_stream.cpp` checks loops to the exact sample, fades, volume, other sample
rates, damaged files and that mixing requests no memory. The FLAC reader gave the same
samples as ffmpeg for a 24-bit file of 20 seconds. `tests/test_sound_runtime.cpp` checks the
volume that the game's own song gets. `scenarios/custom-music.json` plays a
tone of 440 Hz in place of the song of circuit 1 and records the sound. In that recording the
tone kept its level for 40 seconds, and the game's own song was not heard under it.
