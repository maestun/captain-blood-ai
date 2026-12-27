"""Standalone round-trip and relocation checks for mod_scripts."""

from __future__ import annotations

import json
import sys
import tempfile
from pathlib import Path
import struct

import mod_scripts


def fixture() -> bytearray:
    data = bytearray(mod_scripts.AUX_BASE)
    # Keep the vocabulary tables valid and visibly nontrivial.
    for offset, _ in mod_scripts.VOCABULARIES:
        for token_id in range(121):
            at = offset + 16 * token_id
            data[at] = token_id & 0xFF
            label = f"WORD{token_id:03d}".encode("ascii")
            data[at + 1:at + 1 + len(label)] = label
            data[at + 1 + len(label)] = 0
    stream = bytearray()
    aux = bytearray()
    for bank in range(mod_scripts.BANKS):
        # A phrase containing a two-byte operand token and an ordinary token,
        # then an effect/guard whose payload can be edited as signed words.
        phrase = bytes((0x01, 0x00, 0x01, 0x06))
        phrase_record = bytes((len(phrase), 0)) + phrase
        guard = struct.pack(">BBh", 0xA2, bank & 0xFF, bank + 1)
        bank_records = phrase_record + guard + b"\xff"
        bank_flags = bytearray((0xC0, 0x00, 0x00))
        entry = mod_scripts.DIRECTORY + bank * mod_scripts.ENTRY_SIZE
        name = f"BANK{bank:02d}".encode("ascii")
        data[entry:entry + 14] = name.ljust(14, b" ")
        struct.pack_into(">IIHH", data, entry + 16,
                         len(stream), len(aux), len(bank_records), len(bank_flags))
        stream.extend(bank_records)
        aux.extend(bank_flags)
    data.extend(aux)
    data.extend(stream)
    struct.pack_into(">II", data, 0x0F24, len(aux), len(stream))
    return data


def round_trip(data: bytearray, root: Path) -> bytearray:
    files = {mod_scripts.FILE: data}
    mod_scripts.export(files, root)
    return mod_scripts.rebuild(files, root)[mod_scripts.FILE]


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="blood-scripts-test-") as temporary:
        root = Path(temporary)
        original = fixture()
        rebuilt = round_trip(original, root)
        assert rebuilt == original, "unmodified project must rebuild byte-for-byte"

        script = root / mod_scripts.SCRIPT_DIR / "bank_01_BANK01.jsonl"
        lines = script.read_text(encoding="utf-8").splitlines()
        phrase = json.loads(lines[0])
        phrase["tokens"].append({"id": 12, "flags": 3})
        lines[0] = json.dumps(phrase, separators=(",", ":"))
        script.write_text("\n".join(lines) + "\n", encoding="utf-8")
        edited = mod_scripts.rebuild({mod_scripts.FILE: original}, root)[mod_scripts.FILE]
        assert len(edited) > len(original), "phrase growth must relocate following banks"
        assert struct.unpack_from(">I", edited, 0x0F28)[0] > struct.unpack_from(">I", original, 0x0F28)[0]
        files = {mod_scripts.FILE: edited}
        check_root = root / "check"
        mod_scripts.export(files, check_root)
        phrase_after = json.loads(
            (check_root / mod_scripts.SCRIPT_DIR / "bank_01_BANK01.jsonl").read_text().splitlines()[0]
        )
        assert phrase_after["tokens"][-1] == {"id": 12, "flags": 3}
        assert len(json.loads((check_root / "scripts.json").read_text())["banks"]) == 16
    print("mod_scripts: round-trip and variable-size relocation checks passed")


if __name__ == "__main__":
    main()
