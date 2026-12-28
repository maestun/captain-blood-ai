#!/usr/bin/env python3
"""Tests for release executable path resolution."""

from __future__ import annotations

from pathlib import Path
import tempfile

import check_release


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="captain-blood-release-test-") as temporary:
        root = Path(temporary)

        plain = root / "blood"
        plain.touch()
        assert check_release.resolve_executable(str(root / "blood")) == plain.resolve()

        windows_root = root / "windows"
        windows_root.mkdir()
        windows = windows_root / "blood.exe"
        windows.touch()
        assert check_release.resolve_executable(str(windows_root / "blood")) == windows.resolve()

        missing = root / "missing"
        assert check_release.resolve_executable(str(missing)) == missing.resolve()

    print("check_release: executable path resolution checks passed")


if __name__ == "__main__":
    main()
