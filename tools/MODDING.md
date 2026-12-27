# Making Captain Blood mods

Use Python 3.9 or newer. The tools use the standard library and read the ten
native game files from the Pocketsoft release. The disk image, loader and
desktop settings are unnecessary. Run these commands from the repository root.

```sh
python3 tools/extract.py data mods/my-project
# Edit the project, then build it into a new directory.
python3 tools/rebuild.py mods/my-project build/my-version
./build/blood --run build/my-version
```

With no arguments the tools use `data`, `mods/assets` and `build/modded`.
Each destination must be new or empty. For the next iteration use another
output name. Keep the editable project outside `build` so it survives
`make clean`. The output is a standalone native data directory. Keep your
own copy of the game's assets private.

The extractor copies the ten inputs into `original/` and records hashes in
`project.json`. Leave these alone. They supply padding, unused bits and
other bytes that have no editable representation. The rebuild checks them,
applies the edits and publishes the directory only after successful conversion.
Re-extract a rebuilt directory to refresh transcripts and rendered previews.

## What to edit

| Path | Contents |
|---|---|
| `images/*.png` | Both title pages, bridge, map, sliding panel backing and rescue picture |
| `sprites/*.png` | Hand tips and wrist, cursor, disabled button, transmitter, sliding panel and mask |
| `sprites/portrait_NN/*.png` | Original masked parts shared by portrait poses. Filenames give hexadecimal offsets in each bank. |
| `icons/slot_NNN.png` | 150 monochrome 16 × 18 masks including unused slots |
| `icons/order.txt` | Slot to token mapping. Preserve slash and digit slots 111–121. |
| `palettes/*.txt` or `*.png` | 20 palettes. Each 16 × 16 swatch corresponds to one text line after the header. |
| `animations/*.json` | [Portrait instructions](PORTRAITS.md) with editable named operations, arguments and entry points |
| `audio/samples/`, `audio/title_sequence.json` | [Editable audio](AUDIO.md) including the title samples and sequence |
| `audio/render/` | Listening copies of the title loop and effects, ignored on input |
| `words/de.txt`, `fr.txt`, `en.txt` | Localized captions, one three-digit ID, a tab and up to 14 Latin-1 bytes per label. Use UTF-8 text files. The engine's bitmap font has limited glyph coverage. |
| `scripts/bank_*.txt` | Editable encounters in execution order. Dialogue bank 00 uses portrait bank 01. |
| `scripts/story.txt` | Initial 256-byte flag table for new games. Bit zero is the low bit of each byte. |
| `dialogue/*.txt` | Full transcripts in three languages. Numbers refer to exported script lines. Edit the corresponding script to change what an alien says. |
| `words/symbols.txt` | Reference list of the stable names accepted by scripts, independent of caption edits |

### Artwork

Keep PNG dimensions and use indexed color for exact control. The importer
also accepts non-interlaced RGB, RGBA and grayscale images. It maps new
colors to the nearest available palette entry and uses alpha below 128 for
transparent pixels in masked sprites. Keep backgrounds opaque. Each masked
part has eight colors plus transparency. The original bitmap and hidden
plane bits survive a no-op rebuild.

For example, to change a title color, replace one RGB triplet in
`palettes/title_credits.txt` with `707` or paint the corresponding **whole**
swatch magenta. Each digit ranges from 0 to 7. A conflicting change to the
same slot in both formats is rejected. Ink 1 on the credits is hidden during
play to suppress the original prompt. Some cockpit colors are overridden
during play. Changing a sprite's PNG palette alone can remap pixels. To
change the shared palette use the palette files.

### Dialogue language

Each statement starts with an operation and a mode byte. Lines starting
with `#` and trailing comments are ignored. The following example matches a
required CODE icon, hides that icon from the response, displays a home
coordinate and sets bit 20.

```text
say 0x00 *~CODE COORDINATE[5,0]
effect 0x00 20
```

- `say` takes up to eight symbols. Use the names in `words/symbols.txt` or
  decimal IDs such as `@77`. Prefix with `*` for required, `~` for hidden
  and `!` to exclude a token from keyword matching. Combine these as needed.
  The mode bits are 1 for repeat, 2 for unconditional, 4 for exact input
  and 8 for random selection. The original engine decodes phrase modes 0–11.
- HOUR, FREQUENCY and COORDINATE always take two decimal bytes in brackets.
  `HOUR[0,0]` expands to the current minute. `COORDINATE[5,0]` uses the
  home of the fifth resident and `COORDINATE[0,5]` uses its current position.
- `if 0x00 20 -21` requires bit 20 set and bit 21 clear.
  `at 0x00 160 400` additionally requires minute 160 or later and bit 400.
  `before` reverses the time test. Guard modes 0x20, 0x40 and 0x80 control
  how far to skip on failure. Preserve surrounding groups while experimenting.
- `effect 0x00 20 -21` sets bit 20 and clears bit 21. An effect without
  operands closes the conversation. `raw` preserves undecoded payloads
  including the malformed TROMPS line.
- Insert or delete statements freely within the 16 banks. The packer rebuilds
  flag planes, offsets and lengths. Keep each bank nonempty, each record
  within 31 payload bytes and the dictionary within 4,096 records and 160 KiB.
  The [engine guide](../ENGINE.md#upcom-and-the-dialogue-interpreter)
  explains execution. [SCRIPTS.md](SCRIPTS.md) covers the lower-level
  Python JSONL API used internally during assembly.

### Checking a build

```sh
./build/blood --dump build/my-version
python3 tools/mod_test.py
```

The test uses temporary directories and the original `data` folder. It
compares every rebuilt byte, changes graphics, palettes, animation, samples,
sequence, captions and dialogue length, then loads the result in the engine.
The game's `--test` mode compares against original artwork and script
offsets, so changed data can legitimately fail those reference tests.
