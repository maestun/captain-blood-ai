"""Focused tests for source WAV and title-sequence round trips."""
from __future__ import annotations

import json
from pathlib import Path
import tempfile
import wave

import mod_audio


DATA = Path(__file__).resolve().parents[1] / "data"
NAMES = ("BLOOD_VX", "ETHNICOL.JAR", "BLOOD_H")


def load_files():
    return {name: bytearray((DATA / name).read_bytes()) for name in NAMES}


def write_sample(path: Path, index: int, value: int) -> None:
    with wave.open(str(path), "rb") as source:
        raw = bytearray(source.readframes(source.getnframes()))
        params = source.getparams()
    raw[index] = value
    with wave.open(str(path), "wb") as output:
        output.setparams(params)
        output.writeframes(raw)


def main() -> None:
    originals = load_files()
    original_bytes = {name: bytes(data) for name, data in originals.items()}
    with tempfile.TemporaryDirectory(prefix="blood-audio-test-") as temp:
        root = Path(temp)
        mod_audio.export(originals, root)
        manifest = json.loads((root / "manifest.json").read_text())
        assert any(item["id"] == 17 for item in manifest["voice_clips"])
        mod_audio.rebuild(originals, root)
        assert {name: bytes(data) for name, data in originals.items()} == original_bytes

        files = load_files()
        mod_audio.export(files, root)
        voice_manifest = json.loads((root / "manifest.json").read_text())
        voice = next(v for v in voice_manifest["voice_clips"] if v["id"] == 1)
        write_sample(root / voice["wav"], 10, 0x7f)
        mod_audio.rebuild(files, root)
        assert files["BLOOD_VX"][voice["start"] + 10] == 0x7f
        assert files["ETHNICOL.JAR"] == original_bytes["ETHNICOL.JAR"]

        files = load_files()
        mod_audio.export(files, root)
        manifest = json.loads((root / "manifest.json").read_text())
        title = manifest["title_entries"][0]
        write_sample(root / title["wav"], 0, 0x7f)
        mod_audio.rebuild(files, root)
        assert files["ETHNICOL.JAR"][title["start"]] == 0x7f

        files = load_files()
        original_table = bytes(files["BLOOD_H"][-mod_audio.TABLE_BYTES:])
        mod_audio.export(files, root)
        sequence_path = root / "title_sequence.json"
        sequence = json.loads(sequence_path.read_text())
        sequence["parts"][0]["reverse"] = not sequence["parts"][0]["reverse"]
        sequence_path.write_text(json.dumps(sequence), encoding="utf-8")
        mod_audio.rebuild(files, root)
        assert bytes(files["BLOOD_H"][-mod_audio.TABLE_BYTES:]) != original_table
        assert files["BLOOD_H"][:-mod_audio.TABLE_BYTES] == original_bytes["BLOOD_H"][:-mod_audio.TABLE_BYTES]
    print("Audio exports round-trip byte-identically; sample and title edits repack.")


if __name__ == "__main__":
    main()
