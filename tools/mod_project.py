"""Common project layout and validated output for the Pocketsoft data tools."""

import hashlib
import json
from pathlib import Path
import tempfile

import mod_audio
import mod_graphics
import mod_portraits
import mod_text

SIZES = {
    'ARCHE': 32000, 'BLOOD.DIK': 21765, 'BLOOD_H': 32894,
    'BLOOD_I': 64064, 'BLOOD_K': 20514, 'BLOOD_M': 6434,
    'BLOOD_P': 49610, 'BLOOD_VX': 46905, 'ETHNICOL.JAR': 185187,
    'IKON.DTA': 5528,
}
MODULES = (mod_graphics, mod_portraits, mod_text, mod_audio)


def load(directory):
    files = {name: bytearray((directory / name).read_bytes()) for name in SIZES}
    check_sizes(files)
    return files


def check_sizes(files):
    for name, size in SIZES.items():
        if name == 'BLOOD.DIK' and 0x1a30 <= len(files[name]) <= 160 * 1024:
            continue
        if len(files[name]) != size:
            raise ValueError(f'{name}: expected {size} bytes, found {len(files[name])}')


def hashes(files):
    return {name: hashlib.sha256(data).hexdigest() for name, data in files.items()}


def save(files, directory):
    check_sizes(files)
    directory.mkdir(exist_ok=True)
    for name in SIZES:
        (directory / name).write_bytes(files[name])


def extract(source, root):
    files = load(source)
    save(files, root / 'original')
    manifest = {'format': 1, 'sha256': hashes(files)}
    (root / 'project.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf8')
    for module in MODULES:
        module.export(files, root / "audio" if module is mod_audio else root)


def rebuild(source, root):
    files = load(source / 'original')
    manifest = json.loads((source / 'project.json').read_text(encoding='utf8'))
    if manifest.get('format') != 1 or manifest.get('sha256') != hashes(files):
        raise ValueError('project version mismatch or original data changed')
    for module in MODULES:
        result = module.rebuild(files, source / "audio" if module is mod_audio else source)
        if result is not None:
            files.update(result)
    save(files, root)
    changed = [name for name, digest in hashes(files).items()
               if digest != manifest['sha256'][name]]
    print('Modified files:', ', '.join(changed) or 'none (byte-identical)')


def run(action, default_source, default_target, description):
    import argparse
    import struct
    import wave
    import zlib
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument('source', nargs='?', default=Path(default_source), type=Path,
                        help=f'input directory (default {default_source})')
    parser.add_argument('destination', nargs='?', default=Path(default_target), type=Path,
                        help=f'new or empty directory (default {default_target})')
    args = parser.parse_args()
    dst = args.destination.absolute()
    try:
        if dst.is_symlink() or (dst.exists() and (not dst.is_dir() or any(dst.iterdir()))):
            raise ValueError(f'{dst} must be a new or empty directory')
        dst.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=dst.parent, prefix='.blood-') as tmp:
            output = Path(tmp) / 'output'
            output.mkdir()
            action(args.source, output)
            if dst.exists():
                dst.rmdir()
            output.rename(dst)
        print(f'Created {dst}')
    except (OSError, ValueError, KeyError, IndexError, EOFError, struct.error,
            RuntimeError, wave.Error, zlib.error) as error:
        parser.error(str(error))
