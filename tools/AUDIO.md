# Captain Blood audio mod files

`mod_audio.py` exports the supplied Pocketsoft audio data as editable WAVs and
rebuilds the files from those WAVs and the title sequence JSON. It uses the
existing `BLOOD_VX`, `ETHNICOL.JAR`, and `BLOOD_H` bytes. It does not retrieve
audio from elsewhere or synthesize missing material.

## Project layout

The exporter writes these files under the output directory:

```text
manifest.json
title_sequence.json
samples/
  voice/clip_01.wav ...
  speech/fragment_00.wav ...
  title/entry_*.wav
render/
  title.wav
  effects/*.wav
```

`samples/voice` contains the non-empty sample regions identified by the
existing engine's clip table. The 32 files in
`samples/speech` are the 1,024-byte windows used to pronounce UPCOM symbols.
These regions overlap with the effect samples. Edits to different bytes merge.
Each animation bank's `voice_period` sets its speech rate. A larger period
lowers the pitch. The engine treats values below 32 as 50.
`samples/title` contains the unique sample ranges referenced by the supplied
title sequence. `title_sequence.json` is editable and lists the source table
entry, playback period, and direction of each existing title part. Its `loop`
field describes the engine behavior: the sequence repeats while the title
screen is active. `render/title.wav` renders one complete pass through that
sequence. The effect WAVs render the sample playback recipes already present
in the native engine, using the supplied voice samples.

Editable WAVs are mono, unsigned 8-bit PCM at 48 kHz. Keep each file's sample
count unchanged. The exported source data is preserved byte-for-byte when the
WAVs and sequence are untouched. Rendered previews are mono signed 16-bit PCM
at 48 kHz and are regenerated from the current title samples and sequence.

## Use through the project tool

The regular project workflow exports audio into the `audio/` subdirectory:

```sh
python3 tools/mod_project.py data project
python3 tools/rebuild.py project rebuilt-data
```

Edit `project/audio/samples/` or `project/audio/title_sequence.json` between
the two commands. The rebuild writes new game data into `rebuilt-data`; it
does not overwrite the supplied source files.

## Python API

The API accepts an in-memory mapping of uppercase original filenames to
`bytes` or `bytearray`. `root` is a `pathlib.Path` naming the mod project
directory. `export` creates or refreshes the editable project files;
`rebuild` applies those edits to the mapping in place and returns it.

```python
from pathlib import Path
import mod_audio

mod_audio.export(files, Path("project/audio"))
# Edit WAVs and title_sequence.json.
mod_audio.rebuild(files, Path("project/audio"))
```

Rebuild validates WAV format and length, title table references, and the
available title command table space. Conflicting edits to overlapping source
sample regions raise `ValueError` rather than silently choosing one version.
Keep the manifest with the editable files; it records original source ranges
and hashes used to identify changed samples.

## Verification

Run the focused round-trip and edit checks with:

```sh
PYTHONPATH=tools python3 tools/mod_audio_test.py
```

The test verifies byte-identical no-op export/rebuild, a voice sample edit, a
title sample edit, and a title sequence edit against the supplied data.
