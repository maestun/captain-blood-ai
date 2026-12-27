# Dialogue and vocabulary mod files

`mod_scripts.py` exports the three `BLOOD.DIK` word tables and all sixteen
encounter banks. It edits game data only; the engine still reads the rebuilt
`BLOOD.DIK` file at runtime. The Python API is:

```python
export(files, project_root)
rebuilt_files = rebuild(files, project_root)
```

`files` maps uppercase disk filenames to `bytearray` data. It must include
`BLOOD.DIK`. `export` creates or updates `words.json`, `scripts.json`, and one
JSON Lines file per bank under `dialogue/`. `rebuild` reads those files and
returns a copied file dictionary with the rebuilt `BLOOD.DIK`. Each nonblank
line in a bank JSONL file is one editable record, so records can be reordered,
added, or removed.

## Vocabulary

`words.json` has three tables, `words_0`, `words_1`, and `words_2`, each with
entries 0 through 120. An entry has a stable numeric `id`, editable `label`,
the original label padding, a `terminated` flag, and the original byte flags.
Labels are Latin-1 text and may use up to 14 bytes. Keep IDs in order; IDs are
the references used by the dialogue scripts. The first 120 entries correspond
to the icon vocabulary; entry 0 is retained for faithful round trips.

## Script records

Each JSONL object has `kind` and `mode` fields. The payload is represented by
one of these forms:

```json
{"kind":0,"mode":0,"tokens":[{"id":42,"flags":1},{"id":2,"args":[3,7],"flags":0}]}
{"kind":2,"mode":0,"operands":[12,-9]}
{"kind":5,"mode":128,"operands":[160,400]}
{"kind":0,"mode":69,"payload_hex":"40fffd58"}
```

Kinds 0 with mode 0 through 11 are decoded phrases. Each token has an ID from
1 through 120 and a three-bit `flags` value: bit 0 means required for keyword
matching, bit 1 hides it from the alien's visible reply, and bit 2 excludes it
as a candidate keyword. IDs 1, 2, and 3 consume two byte `args` each. Other
token IDs have no arguments. Token order is significant.

Kinds 2, 4, 5, and 6 use signed 16-bit `operands` when their payload length is
even. An empty operand list is valid for an empty effect/close record. Any
unsupported or odd-length payload uses `payload_hex`; this preserves unusual
records without guessing at their meaning. Payloads are limited to 31 bytes,
as in the game format. Record kinds and modes are byte-sized.

## Rebuild and relocation

Rebuild regenerates every bank's phrase-token flag planes and record stream.
It updates the auxiliary and record stream sizes, all sixteen directory
relative offsets and spans, and the final file length. Phrase edits can grow or
shrink records, and banks can grow or shrink; following banks are relocated
automatically. The fixed prefix and other files in `files` are retained.
`BLOOD.DIK` output is limited to 160 KiB and each bank's directory span to
65,535 bytes. Runtime builds must support the same expanded file limit to load
large mods.

`scripts.json` maps bank numbers to their display names and JSONL filenames.
The original raw bank name field is retained for exact unedited round trips.
Changing a bank name writes a NUL-padded Latin-1 name of at most 14 bytes.

## Verification

The standalone fixture test needs only Python and no private game files:

```sh
python3 tools/mod_scripts_test.py
```

It checks byte-identical export/rebuild and expands one phrase to verify
auxiliary plane resizing and bank relocation across all sixteen entries.
