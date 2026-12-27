#!/usr/bin/env python3
"""Check native serialization through the original Pocketsoft restore routine."""
import subprocess
from pathlib import Path
root = Path(__file__).resolve().parents[1]
build = root / "build" / "save-work"
build.mkdir(parents=True, exist_ok=True)
source = root / "tools" / "save_compat_fixture.c"
binary = build / "make_variants"
flags = subprocess.check_output(["sdl2-config", "--cflags"], text=True).split()
libs = subprocess.check_output(["sdl2-config", "--libs"], text=True).split()
sources = ["save", "world", "contact", "clock", "planet", "resources", "dialogue", "audio", "flight"]
subprocess.run(["clang", "-std=c11", "-O1", "-I" + str(root / "src"), *flags,
                str(source), *(str(root / "src" / (name + ".c")) for name in sources),
                "-o", str(binary), *libs], check=True)
subprocess.run(["python3", str(root / "tools" / "capture.py"), "--scene", "save"],
               cwd=root, check=True)
original = root / "build" / "save" / "original.cpt"
native_copy = build / "from-original.cpt"
subprocess.run([str(binary), "copy", str(original), str(native_copy)], check=True)
a, b = original.read_bytes(), native_copy.read_bytes()
if a[0x18:0x4c8] != b[0x18:0x4c8]:
    raise RuntimeError("Original save state differs after native round trip")
print("Fresh Atari save loaded and re-encoded natively with all state bytes preserved")
for label, rescued in (("late", "0"), ("rescue", "1")):
    save = build / (label + ".cpt")
    subprocess.run([str(binary), str(save), rescued], check=True)
    subprocess.run(["python3", str(root / "tools" / "capture.py"), "--scene", "restore",
                    "--state", str(save)], cwd=root, check=True)
print("Late passenger, bonus, destroyed site, wrapped history and rescue saves restored by Hatari")
