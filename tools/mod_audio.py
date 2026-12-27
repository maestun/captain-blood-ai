"""Lossless WAV editing and preview renders for supplied Captain Blood audio."""
from __future__ import annotations

import hashlib
import json
import wave
from array import array
from pathlib import Path
import sys
from typing import MutableMapping

RATE = 48_000
VOICE_BYTES = 46_905
JAR_BYTES = 185_187
RAM_BASE = 0x1E080
TABLE_BYTES = 324
PHASE_PER_FRAME = 64
PHASE_PER_PERIOD = 5

# End-exclusive sample offsets relative to BLOOD_VX. Some clips intentionally overlap.
VOICE_CLIPS = (
    (0, 0), (0x99A4, 0xA6EF), (0, 0x0DA0), (0x0DA1, 0x17D9),
    (0x17DA, 0x2579), (0x257A, 0x31E8), (0x31E9, 0x4057),
    (0x4058, 0x49D1), (0x49D2, 0x58A0), (0x58A1, 0x66A1),
    (0x66A2, 0x7C1A), (0x7C1B, 0x91A3), (0x91A4, 0x99A9),
    (0xB0C8, 0xB739), (0xB0C9, 0xB3F1), (0xB424, 0xB6F9),
    (0xA6F2, 0xA999), (0xA99B, 0xB0C8),
)


def _require(files, name: str, size: int | None = None) -> bytes:
    try:
        data = bytes(files[name])
    except KeyError as exc:
        raise ValueError(f"Missing required file {name}") from exc
    if size is not None and len(data) != size:
        raise ValueError(f"{name} must be {size} bytes, got {len(data)}")
    return data


def _write_wav(path: Path, raw: bytes, width: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(width)
        wav.setframerate(RATE)
        wav.writeframes(raw)


def _write_render(path: Path, pcm: array) -> None:
    if pcm.itemsize != 2:
        raise RuntimeError("16-bit host sample type is unavailable")
    if sys.byteorder != "little":
        pcm.byteswap()
    _write_wav(path, pcm.tobytes(), 2)


def _level(raw: int) -> int:
    return ((raw & 252) // 2 - 63) * 300


def _render_parts(data: bytes, parts: list[tuple]) -> array:
    """Apply the existing native sample order, period stepping and smoothing."""
    out = array("h")
    phase = filtered = 0
    for part in parts:
        start, end, period, reverse = part[:4]
        silent = len(part) > 4 and part[4]
        step = period * PHASE_PER_PERIOD
        limit = (end - start) * step
        while phase < limit:
            pos = phase // step
            source = end - 1 - pos if reverse else start + pos
            level = 0 if silent else _level(data[source])
            delta = level - filtered
            filtered += delta // 4 if delta >= 0 else -((-delta) // 4)
            if level == 0 and -4 < filtered < 4:
                filtered = 0
            out.append(filtered)
            phase += PHASE_PER_FRAME
        phase -= limit
    return out


def _title_table(header: bytes) -> bytes:
    if len(header) < TABLE_BYTES:
        raise ValueError("BLOOD_H is too short to contain the title audio table")
    table = header[-TABLE_BYTES:]
    if int.from_bytes(table[8:12], "big") != RAM_BASE:
        raise ValueError("BLOOD_H title table uses an unexpected sample base")
    return table


def _parse_title(header: bytes, jar: bytes) -> tuple[list[dict], dict[int, tuple[int, int]]]:
    table = _title_table(header)
    entries: dict[int, tuple[int, int]] = {}
    parts = []
    period = 0
    for pos in range(80, len(table) - 1, 2):
        command = int.from_bytes(table[pos:pos + 2], "big")
        if command == 0:
            if not parts:
                raise ValueError("BLOOD_H title sequence is empty")
            return parts, entries
        if command < 0x8000:
            raise ValueError(f"Invalid title command at table byte {pos}")
        if command < 0xFF00:
            period = command & 255
            if period < 16:
                raise ValueError(f"Invalid title period at table byte {pos}")
            continue
        entry = 65536 - (command & ~1)
        if not period or entry % 8 or entry + 8 > len(table):
            raise ValueError(f"Invalid title sample reference at table byte {pos}")
        record = table[entry:entry + 8]
        start = int.from_bytes(record[:4], "big") - RAM_BASE
        end = int.from_bytes(record[4:], "big") - RAM_BASE
        if start < 0 or start >= end or end > len(jar):
            raise ValueError(f"Invalid title sample range at table byte {pos}")
        entries[entry] = (start, end)
        parts.append({"entry": entry, "period": period, "reverse": bool(command & 1)})
    raise ValueError("BLOOD_H title sequence has no terminator")


def _recipes() -> dict[str, list[tuple[int, int, bool]]]:
    # Sequences are the exact existing sample recipes in src/audio.c.
    r = {
        "map": [(4,110,False),(5,110,False),(11,110,False)],
        "scan": [(2,110,False),(3,110,False),(11,110,False)],
        "orbit": [(2,110,False),(1,110,False),(11,110,False)],
        "launch": [(7,110,False),(8,110,False),(11,110,False)],
        "revisit": [(2,110,False),(7,110,False),(11,110,False)],
        "transfer": [(9,110,False),(11,110,False)],
        "disintegrate": [(10,110,False),(11,110,False)],
        "destroy": [(6,110,False),(3,110,False),(11,110,False)],
        "contact": [(16,100,False),(None,100,False)],
        "hit": [(7,200,False),(5,33,False),(16,40,True),(5,53,True),
                (16,53,True),(16,40,True),(16,33,True),(5,50,True),
                (16,50,True),(1,40,True)],
        "approach": [],
        "jump": [(12,110,False),(1,110,False),(11,110,False)],
    }
    for i in range(10):
        period = 110 if i == 0 else 168 + 8 * i
        r["approach"] += [(14,period,False)] * 2
    for _ in range(7):
        r["approach"] += [(14,255,False),(13,255,False),(15,255,False)]
    for i in range(11):
        r["jump"] += [(14,255 if i == 0 else 256 - 8*i,False)] * 6
    r["jump"] += [(14,152,False)] * 4
    for _ in range(30):
        r["jump"] += [(13,152,False),(15,152,False),(14,152,False)]
    return r


def _sequence_wav(sequence: list[dict], ranges: dict[int, tuple[int, int]],
                  jar: bytes) -> array:
    parts = [(ranges[int(p["entry"])][0], ranges[int(p["entry"])][1],
              int(p["period"]), bool(p["reverse"])) for p in sequence]
    return _render_parts(jar, parts)


def export(files: MutableMapping[str, bytes | bytearray],
           root: Path) -> MutableMapping[str, bytes | bytearray]:
    """Export editable source WAVs and rendered sequences below root."""
    root = Path(root)
    voice = _require(files, "BLOOD_VX", VOICE_BYTES)
    jar = _require(files, "ETHNICOL.JAR", JAR_BYTES)
    header = _require(files, "BLOOD_H")
    root.mkdir(parents=True, exist_ok=True)

    voice_items = []
    for clip, (start, end) in enumerate(VOICE_CLIPS):
        if start == end:
            continue
        raw = voice[start:end]
        name = f"clip_{clip:02d}.wav"
        _write_wav(root / "samples" / "voice" / name, raw, 1)
        voice_items.append({"id":clip,"start":start,"end":end,
                            "wav":f"samples/voice/{name}",
                            "sha256":hashlib.sha256(raw).hexdigest()})

    # $192ec selects two windows per spoken symbol. These windows share
    # bytes with the effect clips, so merge edits before patching BLOOD_VX.
    fragments = []
    for index in range(32):
        start = index * 0x59d
        raw = voice[start:start+1024]
        name = f"samples/speech/fragment_{index:02}.wav"
        _write_wav(root / name, raw, 1)
        fragments.append({"id": index, "start": start, "end": start+1024,
                          "wav": name, "sha256": hashlib.sha256(raw).hexdigest()})

    sequence, title_ranges = _parse_title(header, jar)
    title_items = []
    for entry, (start, end) in sorted(title_ranges.items()):
        raw = jar[start:end]
        name = f"entry_{entry:03x}.wav"
        _write_wav(root / "samples" / "title" / name, raw, 1)
        title_items.append({"entry":entry,"start":start,"end":end,
                            "wav":f"samples/title/{name}",
                            "sha256":hashlib.sha256(raw).hexdigest()})
    (root / "title_sequence.json").write_text(
        json.dumps({"loop":True,"parts":sequence},indent=2)+"\n",encoding="utf-8")
    _write_render(root / "render" / "title.wav",
                  _sequence_wav(sequence,title_ranges,jar))
    for name, recipe in _recipes().items():
        parts = []
        for i, period, reverse in recipe:
            if i is None:
                # SoundContact appends 1001 source ticks of the engine's
                # explicit zero-level slot after clip 16.
                parts.append((0,1001,period,reverse,True))
            else:
                parts.append((*VOICE_CLIPS[i],period,reverse))
        _write_render(root / "render" / "effects" / f"{name}.wav",
                      _render_parts(voice,parts))

    manifest = {"format":"captain-blood-audio-mod","version":1,
                "voice_bytes":len(voice),"title_bytes":len(jar),
                "voice_clips":voice_items,"title_entries":title_items,
                "speech_fragments":fragments,
                "title_sequence":"title_sequence.json",
                "editable_wav":"mono 8-bit unsigned PCM at 48000 Hz; keep sample count",
                "rendered_wav":"mono signed 16-bit PCM at 48000 Hz"}
    (root / "manifest.json").write_text(json.dumps(manifest,indent=2)+"\n",
                                        encoding="utf-8")
    return files


def _read_edit(path: Path, expected: int) -> bytes:
    try:
        with wave.open(str(path),"rb") as wav:
            if (wav.getcomptype()!="NONE" or wav.getnchannels()!=1 or
                wav.getsampwidth()!=1 or wav.getframerate()!=RATE):
                raise ValueError(f"{path} must be mono 8-bit PCM at {RATE} Hz")
            raw=wav.readframes(wav.getnframes())
    except (OSError,wave.Error) as exc:
        raise ValueError(f"Cannot read editable WAV {path}") from exc
    if len(raw)!=expected:
        raise ValueError(f"{path} has {len(raw)} samples, expected {expected}")
    return raw


def _apply_ranges(source: bytes, items: list[dict], root: Path) -> tuple[bytearray, bool]:
    patched=bytearray(source)
    writes: dict[int,int]={}
    changed=False
    for item in items:
        try:
            start,end=int(item["start"]),int(item["end"])
            path=root/str(item["wav"])
            original=str(item["sha256"])
        except (KeyError,TypeError,ValueError) as exc:
            raise ValueError("Invalid sample entry in manifest") from exc
        if start<0 or start>=end or end>len(source):
            raise ValueError(f"Invalid source range for {path.name}")
        raw=_read_edit(path,end-start)
        if hashlib.sha256(raw).hexdigest()==original:
            continue
        changed=True
        for offset,value in enumerate(raw,start):
            if value == source[offset]:
                continue
            previous=writes.get(offset)
            if previous is not None and previous!=value:
                raise ValueError(f"Edited overlapping clips conflict at {offset:#x}")
            writes[offset]=value
            patched[offset]=value
    return patched,changed


def rebuild(files: MutableMapping[str, bytes | bytearray],
            root: Path) -> MutableMapping[str, bytes | bytearray]:
    """Patch edited WAVs into BLOOD_VX and ETHNICOL.JAR, and rewrite BLOOD_H."""
    root=Path(root)
    try:
        manifest=json.loads((root/"manifest.json").read_text(encoding="utf-8"))
    except (OSError,json.JSONDecodeError) as exc:
        raise ValueError(f"Cannot read audio manifest under {root}") from exc
    if manifest.get("format")!="captain-blood-audio-mod" or manifest.get("version")!=1:
        raise ValueError("Unsupported Captain Blood audio mod manifest")
    voice=_require(files,"BLOOD_VX",VOICE_BYTES)
    jar=_require(files,"ETHNICOL.JAR",JAR_BYTES)
    header=bytearray(_require(files,"BLOOD_H"))
    if manifest.get("voice_bytes")!=len(voice) or manifest.get("title_bytes")!=len(jar):
        raise ValueError("Audio source sizes differ from the exported project")

    windows = manifest["voice_clips"] + manifest.get("speech_fragments", [])
    new_voice, voice_changed = _apply_ranges(voice, windows, root)
    new_jar,title_samples_changed=_apply_ranges(jar,manifest.get("title_entries",[]),root)
    if voice_changed:
        files["BLOOD_VX"]=new_voice
    if title_samples_changed:
        files["ETHNICOL.JAR"]=new_jar

    table_start=len(header)-TABLE_BYTES
    table=bytearray(header[table_start:])
    try:
        seq_file=root/str(manifest["title_sequence"])
        sequence=json.loads(seq_file.read_text(encoding="utf-8"))
        parts=sequence["parts"]
    except (KeyError,OSError,json.JSONDecodeError,TypeError) as exc:
        raise ValueError("Cannot read title sequence JSON") from exc
    if not isinstance(parts, list) or not parts:
        raise ValueError("The title needs at least one sample")
    original, allowed = _parse_title(header, jar)
    if parts == original:
        return files
    commands=[]
    current_period=None
    for part in parts:
        try:
            entry=int(part["entry"])
            period=int(part["period"])
            reverse = part.get("reverse", False)
            if not isinstance(reverse, bool):
                raise ValueError("reverse must be a boolean")
        except (KeyError,TypeError,ValueError) as exc:
            raise ValueError("Invalid title sequence part") from exc
        if entry not in allowed or entry%8 or entry+8>TABLE_BYTES:
            raise ValueError(f"Unknown title table entry {entry:#x}")
        if period<16 or period>255:
            raise ValueError(f"Title period {period} is outside 16..255")
        # BLOOD_H changes the playback period only when necessary. Reuse that
        # command form so exporting and rebuilding an untouched project keeps
        # the supplied sequence table byte-for-byte identical.
        if period != current_period:
            commands.append(0x8000|period)
            current_period=period
        commands.append((0x10000-entry)|int(reverse))
    commands.append(0)
    if 80+2*len(commands)>TABLE_BYTES:
        raise ValueError("Edited title sequence does not fit the original table")
    table[80:]=bytes(TABLE_BYTES-80)
    for i,command in enumerate(commands):
        table[80+2*i:82+2*i]=command.to_bytes(2,"big")
    header[table_start:]=table
    files["BLOOD_H"]=header
    return files
