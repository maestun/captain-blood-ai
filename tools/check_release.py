#!/usr/bin/env python3
"""Check a packaged build without accessing or copying the game data."""

from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path


def fail(message: str) -> None:
    raise SystemExit(message)


def resolve_executable(path: str) -> Path:
    executable = Path(path).resolve()
    if executable.is_file():
        return executable

    if executable.suffix == "":
        windows_executable = executable.with_suffix(".exe")
        if windows_executable.is_file():
            return windows_executable

    return executable


def main() -> None:
    if len(sys.argv) != 2:
        fail("usage: check_release.py PATH_TO_BLOOD")

    executable = resolve_executable(sys.argv[1])
    if not executable.is_file():
        fail(f"executable not found: {executable}")

    root = Path(__file__).resolve().parents[1]
    tracked = subprocess.run(
        ["git", "-C", str(root), "ls-files", "--", "data", "ref"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    if tracked.strip():
        fail("private game data or reference captures are tracked")

    help_result = subprocess.run(
        [str(executable), "--help"], capture_output=True, text=True
    )
    if help_result.returncode != 0 or "--skip-flight" not in help_result.stdout:
        fail("the executable help check failed")

    with tempfile.TemporaryDirectory(prefix="captain-blood-empty-") as temp:
        empty_result = subprocess.run(
            [str(executable), "--test", temp], capture_output=True, text=True
        )
        if empty_result.returncode == 0 or "Missing or wrong size" not in empty_result.stderr:
            fail("the executable did not reject an empty data directory clearly")

        fixture = Path(temp) / "BLOOD_VX"
        fixture.write_bytes(b"synthetic truncated data")
        partial_result = subprocess.run(
            [str(executable), "--test", temp], capture_output=True, text=True
        )
        if partial_result.returncode == 0 or "BLOOD_VX" not in partial_result.stderr:
            fail("the executable did not reject a truncated synthetic asset")

    print(f"Release checks passed for {executable.name}")


if __name__ == "__main__":
    main()
