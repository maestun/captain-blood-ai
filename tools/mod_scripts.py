"""Editable BLOOD.DIK vocabulary and dialogue VM scripts.

Each bank is exported as JSON Lines: one compact, editable record per line.
The JSON schema deliberately keeps unknown payloads as hex so that unusual
records survive an export/rebuild cycle without interpretation.
"""

from __future__ import annotations

import json
from pathlib import Path
import re
import struct

FILE = "BLOOD.DIK"
VOCABULARIES = ((0x0000, "words_0"), (0x0790, "words_1"), (0x0F30, "words_2"))
DIRECTORY = 0x1830
ENTRY_SIZE = 32
AUX_BASE = 0x1A30
RECORD_BASE_ORIGINAL = 0x23B7
BANKS = 16
MAX_RECORDS = 4096
MAX_FILE_SIZE = 160 * 1024
FORMAT = "captain-blood-dialogue-vm-v1"
SCRIPT_DIR = "dialogue"
OPERAND_KINDS = {2, 4, 5, 6}


class ScriptFormatError(ValueError):
    """BLOOD.DIK is malformed or an editable script is invalid."""


def _u16(data: bytes | bytearray, offset: int) -> int:
    if offset < 0 or offset + 2 > len(data):
        raise ScriptFormatError(f"word outside BLOOD.DIK at 0x{offset:x}")
    return struct.unpack_from(">H", data, offset)[0]


def _u32(data: bytes | bytearray, offset: int) -> int:
    if offset < 0 or offset + 4 > len(data):
        raise ScriptFormatError(f"longword outside BLOOD.DIK at 0x{offset:x}")
    return struct.unpack_from(">I", data, offset)[0]


def _put16(data: bytearray, offset: int, value: int) -> None:
    if not 0 <= value <= 0xFFFF:
        raise ScriptFormatError(f"16-bit value out of range: {value}")
    struct.pack_into(">H", data, offset, value)


def _put32(data: bytearray, offset: int, value: int) -> None:
    if not 0 <= value <= 0xFFFFFFFF:
        raise ScriptFormatError(f"32-bit value out of range: {value}")
    struct.pack_into(">I", data, offset, value)


def _layout(data: bytearray) -> tuple[int, int]:
    if len(data) < AUX_BASE or len(data) > MAX_FILE_SIZE:
        raise ScriptFormatError(f"BLOOD.DIK size must be between 0x{AUX_BASE:x} and {MAX_FILE_SIZE}")
    aux_size, record_size = _u32(data, 0x0F24), _u32(data, 0x0F28)
    record_base = AUX_BASE + aux_size
    if aux_size > len(data) - AUX_BASE or record_size != len(data) - record_base:
        raise ScriptFormatError("BLOOD.DIK auxiliary and record sizes do not match the file")
    previous_record, previous_aux = 0, 0
    for bank in range(BANKS):
        at = DIRECTORY + ENTRY_SIZE * bank
        record_rel, aux_rel = _u32(data, at + 16), _u32(data, at + 20)
        record_span, aux_span = _u16(data, at + 24), _u16(data, at + 26)
        if record_rel != previous_record or aux_rel != previous_aux:
            raise ScriptFormatError(f"bank {bank} has noncontiguous directory offsets")
        if record_span < 1 or record_span > record_size - record_rel:
            raise ScriptFormatError(f"bank {bank} record span is outside stream")
        if aux_span > aux_size - aux_rel or aux_span % 3:
            raise ScriptFormatError(f"bank {bank} auxiliary span is invalid")
        previous_record += record_span
        previous_aux += aux_span
    if previous_record != record_size or previous_aux != aux_size:
        raise ScriptFormatError("directory spans do not cover the full streams")
    return aux_size, record_base


def _read_words(data: bytearray) -> dict:
    result = {"format": FORMAT, "languages": []}
    for offset, name in VOCABULARIES:
        items = []
        for token_id in range(121):
            start = offset + 16 * token_id
            if start + 16 > len(data):
                raise ScriptFormatError(f"vocabulary {name} extends outside BLOOD.DIK")
            entry = bytes(data[start:start + 16])
            field = entry[1:]
            end = field.find(b"\0")
            label_bytes = field if end < 0 else field[:end]
            if any(value > 0x7F for value in label_bytes):
                label = label_bytes.decode("latin-1")
            else:
                label = label_bytes.decode("ascii")
            padding = b"" if end < 0 else field[end + 1:]
            items.append({
                "id": token_id,
                "label": label,
                "padding_hex": padding.hex(),
                "terminated": end >= 0,
                "flags": entry[0],
            })
        result["languages"].append({"name": name, "words": items})
    return result


def _token_flags(flags: bytearray, index: int, value: int) -> None:
    if not 0 <= value <= 7:
        raise ScriptFormatError(f"token flags must be 0..7, got {value}")
    group, bit = divmod(index, 8)
    mask = 0x80 >> bit
    for plane in range(3):
        if value & (1 << plane):
            flags[group * 3 + plane] |= mask


def _script_name(data: bytearray, bank: int) -> str:
    at = DIRECTORY + ENTRY_SIZE * bank
    raw = bytes(data[at:at + 14]).split(b"\0", 1)[0].strip()
    name = raw.decode("latin-1") or f"bank_{bank:02d}"
    safe = re.sub(r"[^A-Za-z0-9_-]+", "_", name).strip("_")
    return f"bank_{bank:02d}_{safe or 'unnamed'}.jsonl"


def _parse_bank(data: bytearray, bank: int, record_base: int, aux_cursor: int) -> tuple[list[dict], int]:
    entry = DIRECTORY + ENTRY_SIZE * bank
    start = record_base + _u32(data, entry + 16)
    end = start + _u16(data, entry + 24)
    flags_start = AUX_BASE + _u32(data, entry + 20)
    flags_end = flags_start + _u16(data, entry + 26)
    flags = data[flags_start:flags_end]
    records: list[dict] = []
    token_index = 0
    cursor = start
    terminated = False
    while cursor < end:
        first = data[cursor]
        if first == 0xFF:
            if cursor != end - 1:
                raise ScriptFormatError(f"bank {bank}: end marker is not the final byte")
            cursor += 1
            terminated = True
            break
        if cursor + 2 > end:
            raise ScriptFormatError(f"bank {bank}: truncated record header")
        kind, size, mode = first >> 5, first & 31, data[cursor + 1]
        if cursor + 2 + size > end:
            raise ScriptFormatError(f"bank {bank}: record at 0x{cursor:x} overruns bank")
        payload = bytes(data[cursor + 2:cursor + 2 + size])
        item = {"kind": kind, "mode": mode}
        if kind == 0 and mode <= 11:
            tokens = []
            pos = 0
            while pos < len(payload):
                token_id = payload[pos]
                pos += 1
                if token_id < 1 or token_id > 120:
                    raise ScriptFormatError(f"bank {bank}: invalid token id {token_id}")
                token = {"id": token_id}
                if token_id <= 3:
                    if pos + 2 > len(payload):
                        raise ScriptFormatError(f"bank {bank}: token {token_id} is missing operands")
                    token["args"] = [payload[pos], payload[pos + 1]]
                    pos += 2
                group, bit = divmod(token_index, 8)
                if group >= len(flags) // 3:
                    raise ScriptFormatError(f"bank {bank}: auxiliary token flags are truncated")
                token["flags"] = sum(
                    (1 << plane) for plane in range(3)
                    if flags[group * 3 + plane] & (0x80 >> bit)
                )
                tokens.append(token)
                token_index += 1
            item["tokens"] = tokens
        elif kind in OPERAND_KINDS and len(payload) % 2 == 0:
            item["operands"] = list(struct.unpack(f">{len(payload) // 2}h", payload))
        else:
            item["payload_hex"] = payload.hex()
        records.append(item)
        if len(records) > MAX_RECORDS:
            raise ScriptFormatError(f"bank {bank}: record count exceeds {MAX_RECORDS}")
        cursor += 2 + size
    if cursor != end or not terminated:
        raise ScriptFormatError(f"bank {bank}: missing final 0xff marker")
    if len(flags) != 3 * ((token_index + 7) // 8):
        raise ScriptFormatError(f"bank {bank}: auxiliary span does not match phrase token count")
    return records, token_index


def export(files: dict[str, bytearray], root: Path) -> dict:
    """Export all 16 banks and all three vocabularies to an editable project."""
    data = files.get(FILE)
    if data is None:
        raise ScriptFormatError(f"files must contain uppercase {FILE}")
    _, record_base = _layout(data)
    root = Path(root)
    folder = root / SCRIPT_DIR
    folder.mkdir(parents=True, exist_ok=True)
    (root / "words.json").write_text(json.dumps(_read_words(data), ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    banks = []
    total_records = 0
    for number in range(BANKS):
        at = DIRECTORY + number * ENTRY_SIZE
        name = bytes(data[at:at + 14]).split(b"\0", 1)[0].decode("latin-1").strip()
        path_name = _script_name(data, number)
        records, count = _parse_bank(data, number, record_base, 0)
        total_records += len(records)
        if total_records > MAX_RECORDS:
            raise ScriptFormatError(f"dialogue has more than {MAX_RECORDS} records")
        (folder / path_name).write_text("".join(json.dumps(record, separators=(",", ":"), ensure_ascii=False) + "\n" for record in records), encoding="utf-8")
        banks.append({"bank": number, "name": name,
                      "name_field_hex": bytes(data[at:at + 14]).hex(),
                      "script": path_name, "records": len(records), "tokens": count})
    manifest = {"format": FORMAT, "source_size": len(data), "banks": banks}
    (root / "scripts.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return manifest


def _load_script(path: Path) -> list[dict]:
    records = []
    try:
        lines = path.read_text(encoding="utf-8").splitlines()
    except OSError as exc:
        raise ScriptFormatError(f"cannot read {path}: {exc}") from exc
    for number, line in enumerate(lines, 1):
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        try:
            record = json.loads(line)
        except json.JSONDecodeError as exc:
            raise ScriptFormatError(f"{path}:{number}: {exc}") from exc
        if not isinstance(record, dict):
            raise ScriptFormatError(f"{path}:{number}: each line must be a JSON object")
        records.append(record)
    return records


def _encode_record(record: dict, bank: int) -> tuple[bytes, list[int]]:
    kind, mode = record.get("kind"), record.get("mode")
    if not isinstance(kind, int) or not 0 <= kind <= 7 or not isinstance(mode, int) or not 0 <= mode <= 255:
        raise ScriptFormatError(f"bank {bank}: invalid kind/mode in {record!r}")
    token_flags: list[int] = []
    if kind == 0 and mode <= 11:
        tokens = record.get("tokens")
        if not isinstance(tokens, list) or len(tokens) > 8:
            raise ScriptFormatError(f"bank {bank}: phrase record requires a list of at most eight tokens")
        payload = bytearray()
        for token in tokens:
            if not isinstance(token, dict):
                raise ScriptFormatError(f"bank {bank}: token must be an object")
            token_id, value = token.get("id"), token.get("flags", 0)
            if not isinstance(token_id, int) or not 1 <= token_id <= 120:
                raise ScriptFormatError(f"bank {bank}: token id must be 1..120")
            if not isinstance(value, int) or not 0 <= value <= 7:
                raise ScriptFormatError(f"bank {bank}: token flags must be 0..7")
            payload.append(token_id)
            if token_id <= 3:
                args = token.get("args")
                if not isinstance(args, list) or len(args) != 2 or any(not isinstance(x, int) or not 0 <= x <= 255 for x in args):
                    raise ScriptFormatError(f"bank {bank}: token {token_id} requires two byte args")
                payload.extend(args)
            elif "args" in token:
                raise ScriptFormatError(f"bank {bank}: token {token_id} does not take args")
            token_flags.append(value)
    elif "operands" in record:
        if kind not in OPERAND_KINDS or not isinstance(record["operands"], list):
            raise ScriptFormatError(f"bank {bank}: operands are only valid for kinds 2, 4, 5 and 6")
        operands = record["operands"]
        if any(not isinstance(value, int) or not -32768 <= value <= 32767 for value in operands):
            raise ScriptFormatError(f"bank {bank}: operands must be signed 16-bit integers")
        payload = bytearray().join(struct.pack(">h", value) for value in operands)
    else:
        raw = record.get("payload_hex")
        if not isinstance(raw, str) or len(raw) % 2:
            raise ScriptFormatError(f"bank {bank}: raw record needs even-length payload_hex")
        try:
            payload = bytearray.fromhex(raw)
        except ValueError as exc:
            raise ScriptFormatError(f"bank {bank}: invalid payload_hex") from exc
    if kind == 7 and len(payload) == 31:
        raise ScriptFormatError(f"bank {bank}: header 0xff is the bank terminator")
    if len(payload) > 31:
        raise ScriptFormatError(f"bank {bank}: record payload is {len(payload)} bytes; maximum is 31")
    return bytes([(kind << 5) | len(payload), mode]) + payload, token_flags


def _rebuild_words(data: bytearray, root: Path) -> None:
    path = Path(root) / "words.json"
    try:
        project = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ScriptFormatError(f"cannot read {path}: {exc}") from exc
    if not isinstance(project, dict) or project.get("format") != FORMAT or not isinstance(project.get("languages"), list) or len(project["languages"]) != 3:
        raise ScriptFormatError(f"invalid vocabulary project {path}")
    by_name = {item.get("name"): item for item in project["languages"] if isinstance(item, dict)}
    for offset, name in VOCABULARIES:
        language = by_name.get(name)
        if not isinstance(language, dict) or not isinstance(language.get("words"), list) or len(language["words"]) != 121:
            raise ScriptFormatError(f"{path}: {name} must contain ids 0..120")
        for expected, item in enumerate(language["words"]):
            if not isinstance(item, dict) or item.get("id") != expected:
                raise ScriptFormatError(f"{path}: {name} word ids must be ordered 0..120")
            label = item.get("label")
            if not isinstance(label, str) or "\0" in label:
                raise ScriptFormatError(f"{path}: word {expected} label must be text without NUL")
            try:
                encoded = label.encode("latin-1")
            except UnicodeEncodeError as exc:
                raise ScriptFormatError(f"{path}: word {expected} must fit Atari Latin-1") from exc
            if len(encoded) > 14:
                raise ScriptFormatError(f"{path}: word {expected} exceeds 14 bytes")
            padding_hex = item.get("padding_hex", "")
            try:
                padding = bytes.fromhex(padding_hex)
            except (TypeError, ValueError) as exc:
                raise ScriptFormatError(f"{path}: invalid word padding") from exc
            terminated = item.get("terminated", True)
            if not isinstance(terminated, bool):
                raise ScriptFormatError(f"{path}: word terminated must be boolean")
            tail = encoded + (b"\0" if terminated else b"") + padding
            if len(tail) > 15:
                tail = encoded + (b"\0" if terminated else b"") + bytes(max(0, 15 - len(encoded) - int(terminated)))
            start = offset + expected * 16
            flags = item.get("flags")
            if not isinstance(flags, int) or not 0 <= flags <= 255:
                raise ScriptFormatError(f"{path}: word flags must be a byte")
            data[start] = flags
            data[start + 1:start + 16] = tail.ljust(15, b"\0")


def rebuild(files: dict[str, bytearray], root: Path) -> dict[str, bytearray]:
    """Rebuild all word tables, aux planes and bank streams in place-compatible files."""
    original = files.get(FILE)
    if original is None:
        raise ScriptFormatError(f"files must contain uppercase {FILE}")
    if len(original) < AUX_BASE:
        raise ScriptFormatError("BLOOD.DIK is shorter than its fixed prefix")
    root = Path(root)
    try:
        manifest = json.loads((root / "scripts.json").read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ScriptFormatError(f"cannot read scripts.json: {exc}") from exc
    if not isinstance(manifest, dict) or manifest.get("format") != FORMAT or manifest.get("source_size") != len(original):
        raise ScriptFormatError("script project format or source size mismatch")
    banks = manifest.get("banks")
    if not isinstance(banks, list) or len(banks) != BANKS:
        raise ScriptFormatError("script project must contain exactly 16 banks")
    result = {name: bytearray(data) for name, data in files.items()}
    data = result[FILE]
    _rebuild_words(data, root)
    aux_data = bytearray()
    records_data = bytearray()
    total_records = 0
    for bank, item in enumerate(banks):
        if not isinstance(item, dict) or item.get("bank") != bank:
            raise ScriptFormatError(f"invalid bank entry {bank} in scripts.json")
        name = item.get("name")
        if not isinstance(name, str):
            raise ScriptFormatError(f"bank {bank} has no name")
        try:
            name_bytes = name.encode("latin-1")
        except UnicodeEncodeError as exc:
            raise ScriptFormatError(f"bank {bank} name must be Latin-1") from exc
        if len(name_bytes) > 14:
            raise ScriptFormatError(f"bank {bank} name exceeds 14 bytes")
        script_name = item.get("script")
        if not isinstance(script_name, str) or Path(script_name).name != script_name:
            raise ScriptFormatError(f"invalid script filename for bank {bank}")
        encoded_records = bytearray()
        flags: list[int] = []
        bank_records = _load_script(root / SCRIPT_DIR / script_name)
        total_records += len(bank_records)
        if total_records > MAX_RECORDS:
            raise ScriptFormatError(f"dialogue has more than {MAX_RECORDS} records")
        for record in bank_records:
            encoded, token_flags = _encode_record(record, bank)
            encoded_records.extend(encoded)
            flags.extend(token_flags)
            if len(encoded_records) + 1 > 0xFFFF:
                raise ScriptFormatError(f"bank {bank} record span exceeds 65535 bytes")
        if not encoded_records:
            raise ScriptFormatError(f"bank {bank} must contain at least one record")
        encoded_records.append(0xFF)
        aux_bank = bytearray(3 * ((len(flags) + 7) // 8))
        for index, value in enumerate(flags):
            _token_flags(aux_bank, index, value)
        entry = DIRECTORY + bank * ENTRY_SIZE
        raw_name = item.get("name_field_hex")
        preserved_name = None
        if isinstance(raw_name, str):
            try:
                candidate = bytes.fromhex(raw_name)
            except ValueError as exc:
                raise ScriptFormatError(f"bank {bank} has invalid name_field_hex") from exc
            if len(candidate) != 14:
                raise ScriptFormatError(f"bank {bank} name_field_hex must be 14 bytes")
            if name == candidate.split(b"\0", 1)[0].decode("latin-1").strip():
                preserved_name = candidate
        if preserved_name is not None:
            data[entry:entry + 14] = preserved_name
        else:
            data[entry:entry + 14] = name_bytes.ljust(14, b"\0")
        _put32(data, entry + 16, len(records_data))
        _put32(data, entry + 20, len(aux_data))
        _put16(data, entry + 24, len(encoded_records))
        _put16(data, entry + 26, len(aux_bank))
        records_data.extend(encoded_records)
        aux_data.extend(aux_bank)
        if len(records_data) > 0xFFFFFFFF or len(aux_data) > 0xFFFFFFFF:
            raise ScriptFormatError("rebuilt stream exceeds 32-bit size")
    rebuilt = data[:AUX_BASE] + aux_data + records_data
    if len(rebuilt) > MAX_FILE_SIZE:
        raise ScriptFormatError(f"rebuilt BLOOD.DIK exceeds {MAX_FILE_SIZE} bytes")
    _put32(rebuilt, 0x0F24, len(aux_data))
    _put32(rebuilt, 0x0F28, len(records_data))
    result[FILE] = rebuilt
    return result

