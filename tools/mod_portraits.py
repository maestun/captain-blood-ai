"""Export and repack the editable command VM in the supplied BLOOD_P file."""

from __future__ import annotations

import json
from pathlib import Path
import struct
from typing import Iterator

DIRECTORY = 136
ENTRY_SIZE = 8
ACTOR_BANKS = range(1, 17)
VM_DIR = "animations"
FORMAT = "captain-blood-animation-vm-v1"

MNEMONICS = (
    "idle_loop", "draw", "restore", "save", "flip", "random_draw",
    "sprite_list", "repeat", "nop", "speech_loop",
)
ARG_WORDS = (0, 1, 1, 4, 2, 2, 1, 3, 0, 0)
ENTRY_FIELDS = {"idle": 20, "frame": 24, "alternate": 28, "speech": 36}


class PortraitFormatError(ValueError):
    """BLOOD_P has invalid offsets or a command stream cannot be repacked."""


def _word(data: bytes | bytearray, offset: int) -> int:
    if offset < 0 or offset + 2 > len(data):
        raise PortraitFormatError(f"word outside BLOOD_P at 0x{offset:x}")
    return (data[offset] << 8) | data[offset + 1]


def _long(data: bytes | bytearray, offset: int) -> int:
    if offset < 0 or offset + 4 > len(data):
        raise PortraitFormatError(f"longword outside BLOOD_P at 0x{offset:x}")
    return struct.unpack_from(">I", data, offset)[0]


def _bank(data: bytes | bytearray, number: int) -> tuple[int, int, int]:
    if number not in ACTOR_BANKS:
        raise PortraitFormatError(f"actor bank must be 1..16, got {number}")
    entry = number * ENTRY_SIZE
    relative, size = _long(data, entry), _long(data, entry + 4)
    start = DIRECTORY + relative
    if relative > len(data) - DIRECTORY or size > len(data) - start:
        raise PortraitFormatError(f"bank {number} is outside BLOOD_P")
    if size < 48:
        raise PortraitFormatError(f"bank {number} is too short")
    image = _long(data, start + 32)
    if image > size - 16:
        raise PortraitFormatError(f"bank {number} image pointer is outside its bank")
    return start, size, start + 16 + image


def _program(data: bytes | bytearray, number: int) -> tuple[dict, list[dict]]:
    start, size, image_start = _bank(data, number)
    end = image_start - start
    # Header pointers are bank-relative to byte 16, just like Actor.pc.
    header_entries = {name: 16 + _long(data, start + field) for name, field in ENTRY_FIELDS.items()}
    pending = [pointer for pointer in header_entries.values() if pointer < end]
    seen: set[int] = set()
    instructions: dict[int, dict] = {}
    while pending:
        pc = pending.pop()
        while 16 <= pc < end and pc not in seen:
            seen.add(pc)
            word = _word(data, start + pc)
            op = word & 0x7FFF
            if op >= len(MNEMONICS):
                raise PortraitFormatError(f"bank {number} has command {op} at 0x{pc:x}")
            argc = ARG_WORDS[op]
            command_end = pc + 2 + argc * 2
            if command_end > end:
                raise PortraitFormatError(f"bank {number} command at 0x{pc:x} runs into image data")
            args = [_word(data, start + pc + 2 + 2 * i) for i in range(argc)]
            instructions[pc] = {
                "offset": pc,
                "mnemonic": MNEMONICS[op],
                "continue": bool(word & 0x8000),
                "args": args,
            }
            if op in (0, 9):
                target = header_entries["idle" if op == 0 else "speech"]
                pending.append(target)
                break
            elif op == 7:
                displacement = struct.unpack(">h", struct.pack(">H", args[0]))[0]
                # C has advanced past the opcode before computing addr=pc-6,
                # so its branch base is the first operand word.
                target = pc + 2 + displacement
                if target < 16 or target + 2 > end:
                    raise PortraitFormatError(f"bank {number} loop at 0x{pc:x} has invalid target")
                pending.append(target)
            pc = command_end
            # A clear high bit yields to the next animation tick. The VM
            # resumes at command_end, so the disassembler must keep walking.
    if not instructions:
        raise PortraitFormatError(f"bank {number} has no commands")
    return {
        "bank": number,
        "size": size,
        "image_offset": end,
        "entries": header_entries,
    }, [instructions[pc] for pc in sorted(instructions)]


def _sprite_descriptors(data: bytes | bytearray, number: int) -> Iterator[tuple[int, int, int]]:
    """Yield descriptor-relative data offset, row count and bank number."""
    start, size, image_start = _bank(data, number)
    image = image_start - start
    _, program = _program(data, number)
    found: set[tuple[int, int, int]] = set()

    def descriptor(address: int) -> None:
        if address < start + 48 or address + 8 > image_start:
            raise PortraitFormatError(f"bank {number} descriptor outside header at 0x{address:x}")
        offset = _word(data, address)
        rows = _word(data, address + 2) + 1
        if offset > size - image or rows > (size - image - offset) // 16:
            raise PortraitFormatError(f"bank {number} sprite descriptor at 0x{address:x} exceeds bank")
        found.add((image_start + offset, rows, number))

    for instruction in program:
        op = MNEMONICS.index(instruction["mnemonic"])
        args = instruction["args"]
        if op == 1:
            descriptor(start + 48 + args[0])
        elif op == 5:
            mask, base = args
            # Random offsets are bit masks. Visit each value the VM may select.
            value = mask
            while True:
                descriptor(start + 48 + base + value)
                if value == 0:
                    break
                value = (value - 1) & mask
        elif op == 6:
            list_at = start + 18 + args[0]
            while list_at + 2 <= start + size:
                ref = _word(data, list_at)
                if ref & 0x8000:
                    break
                descriptor(start + 48 + ref)
                list_at += 6
            else:
                raise PortraitFormatError(f"bank {number} sprite list has no terminator")
    yield from sorted(found)


def sprites(files: dict[str, bytearray]) -> Iterator[tuple[int, int, int]]:
    """Yield (bank 1..16, absolute BLOOD_P offset, row count) for each area.

    Descriptor aliases and overlapping sprite ranges are merged per bank.
    The VM's saved-rectangle scratch patches are not bank data and are skipped.
    """
    if "BLOOD_P" not in files:
        raise PortraitFormatError("files must contain uppercase BLOOD_P")
    data = files["BLOOD_P"]
    by_bank: dict[int, list[tuple[int, int]]] = {bank: [] for bank in ACTOR_BANKS}
    for bank in ACTOR_BANKS:
        for offset, rows, _ in _sprite_descriptors(data, bank):
            by_bank[bank].append((offset, rows))
    for bank in ACTOR_BANKS:
        merged: list[tuple[int, int]] = []
        for offset, rows in sorted(by_bank[bank]):
            end = offset + rows * 16
            if merged and offset < merged[-1][0] + merged[-1][1] * 16:
                base, old_rows = merged[-1]
                end = max(end, base + old_rows * 16)
                merged[-1] = base, (end - base) // 16
            else:
                merged.append((offset, rows))
        yield from ((bank, offset, rows) for offset, rows in merged)


def export(files: dict[str, bytearray], root: Path) -> dict:
    """Write human-readable editable VM files. Sprite pixels are handled separately."""
    data = files.get("BLOOD_P")
    if data is None:
        raise PortraitFormatError("files must contain uppercase BLOOD_P")
    root = Path(root)
    folder = root / VM_DIR
    folder.mkdir(parents=True, exist_ok=True)
    banks = []
    for number in ACTOR_BANKS:
        header, instructions = _program(data, number)
        record = {
            "format": FORMAT,
            "source_size": len(data),
            **header,
            "voice_period": data[_bank(data, number)[0]+46],
            "commands": instructions,
        }
        name = f"bank_{number:02d}.json"
        (folder / name).write_text(json.dumps(record, indent=2) + "\n")
        banks.append(name)
    return {"format": FORMAT, "source_size": len(data), "banks": banks}


def rebuild(files: dict[str, bytearray], root: Path) -> dict[str, bytearray]:
    """Patch edited command VM files back into copied original data files.

    Instruction offsets and argument counts must stay fixed so image pointers,
    sprite descriptors, speech periods and the remaining animation streams keep
    their original locations. Entry pointers may select another existing command.
    """
    root = Path(root)
    source = files.get("BLOOD_P")
    if source is None:
        raise PortraitFormatError("files must contain uppercase BLOOD_P")
    result = {name: bytearray(value) for name, value in files.items()}
    data = result["BLOOD_P"]
    for number in ACTOR_BANKS:
        path = root / VM_DIR / f"bank_{number:02d}.json"
        try:
            record = json.loads(path.read_text())
        except (OSError, json.JSONDecodeError) as exc:
            raise PortraitFormatError(f"cannot read {path}: {exc}") from exc
        if record.get("format") != FORMAT or record.get("bank") != number:
            raise PortraitFormatError(f"invalid VM file {path}")
        if record.get("source_size") != len(data):
            raise PortraitFormatError(f"source size changed in {path}")
        start, size, image_start = _bank(data, number)
        image_end = image_start - start
        if record.get("size") != size or record.get("image_offset") != image_end:
            raise PortraitFormatError(f"bank layout changed in {path}")
        entry_values = record.get("entries")
        if not isinstance(entry_values, dict) or set(entry_values) != set(ENTRY_FIELDS):
            raise PortraitFormatError(f"invalid entry points in {path}")
        original = _program(data, number)[1]
        command_offsets = {entry["offset"] for entry in original}
        for name, field in ENTRY_FIELDS.items():
            value = entry_values[name]
            if not isinstance(value, int) or value not in command_offsets or value < 16:
                raise PortraitFormatError(f"{name} entry in {path} is not a command boundary")
            struct.pack_into(">I", data, start + field, value - 16)

        period = record.get("voice_period", data[start+46])
        if not isinstance(period, int) or not 0 <= period <= 255:
            raise PortraitFormatError(f"voice_period must be a byte in {path}")
        data[start+46] = period
        edited = record.get("commands")
        if not isinstance(edited, list) or [item.get("offset") for item in edited] != [item["offset"] for item in original]:
            raise PortraitFormatError(f"command offsets or count changed in {path}")
        for item, old in zip(edited, original):
            try:
                mnemonic = item["mnemonic"]
                op = MNEMONICS.index(mnemonic)
                args = item["args"]
                chained = item["continue"]
                offset = item["offset"]
            except (KeyError, TypeError, ValueError) as exc:
                raise PortraitFormatError(f"invalid command in {path}: {item!r}") from exc
            if (offset != old["offset"] or not isinstance(args, list) or
                    len(args) != ARG_WORDS[op] or len(args) != len(old["args"])):
                raise PortraitFormatError(f"command layout changed at 0x{offset:x} in {path}")
            if not isinstance(chained, bool) or any(not isinstance(value, int) or not 0 <= value <= 0xFFFF for value in args):
                raise PortraitFormatError(f"invalid command value at 0x{offset:x} in {path}")
            command_word = op | (0x8000 if chained else 0)
            absolute = start + offset
            struct.pack_into(">H", data, absolute, command_word)
            for index, value in enumerate(args):
                struct.pack_into(">H", data, absolute + 2 + 2 * index, value)
        # Validate all reachable sprite references again after edits.
        list(_sprite_descriptors(data, number))
    return result
