# Portrait animation editing

`mod_portraits.py` exports the portrait command VM stored in `BLOOD_P`. It
does not export or rewrite sprite pixels; those remain the responsibility of
the graphics tools. `sprites(files)` reports the sprite payloads referenced by
the animation programs as `(bank, absolute_file_offset, row_count)` tuples.
Bank numbers are actor IDs plus one (1 through 16). Overlapping descriptor
regions are reported once; merely adjacent regions stay separate. Runtime
saved-screen patches are not part of `BLOOD_P` and are not listed.

## Python API

```python
from pathlib import Path
from mod_portraits import export, rebuild, sprites

files = {"BLOOD_P": bytearray(Path("data/BLOOD_P").read_bytes())}
areas = list(sprites(files))
export(files, Path("project"))
edited_files = rebuild(files, Path("project"))
```

`export` writes `project/animations/bank_01.json` through `bank_16.json`.
`rebuild` reads those files and returns copied game files with VM edits applied.
The caller can then pass that result to the normal game-data packer.

## JSON layout

Each bank file has a format tag, original file size, bank number, bank size,
image boundary, four entry pointers, and a sorted `commands` array. Command
offsets and entry pointers are byte offsets from the start of the bank. The
editable fields are `mnemonic`, `continue`, `args`, and the four entry pointers.
The command offset, command count, argument count, bank size, and image boundary
must stay fixed. Entry pointers may be moved to another exported command
boundary. This fixed layout keeps image data and descriptors at their original
addresses.

| Mnemonic | Arguments | Meaning |
| --- | ---: | --- |
| `idle_loop` | 0 | Jump to the idle entry |
| `draw` | 1 | Draw one descriptor |
| `restore` | 1 | Restore a saved screen patch |
| `save` | 4 | Save a screen rectangle under a key |
| `flip` | 2 | Toggle horizontal flips for sprite rows |
| `random_draw` | 2 | Draw a randomly selected descriptor |
| `sprite_list` | 1 | Draw the next placement in a terminated list |
| `repeat` | 3 | Run a signed relative loop with a counter |
| `nop` | 0 | Do nothing |
| `speech_loop` | 0 | Jump to the speech entry |

The high bit represented by `continue` marks a command to run as part of the
preceding command's same animation update. Entry points start directly even
when this bit is clear. `sprite_list` can resume at itself on later updates
until its list terminator is reached. The command operands are unsigned
big-endian words except the first `repeat` operand, which is a signed relative
displacement. Invalid edits raise `PortraitFormatError` rather than silently
changing the bank layout.
