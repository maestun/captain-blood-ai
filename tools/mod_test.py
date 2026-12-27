#!/usr/bin/env python3
"""Exercise the actual mod commands on a private copy of the user's data."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

import mod_png
import mod_project

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / 'build' / 'blood'


def command(name, *args, fail=False):
    result = subprocess.run([sys.executable, ROOT / 'tools' / name, *args],
                            cwd=ROOT, capture_output=True, text=True)
    if bool(result.returncode) != fail:
        raise RuntimeError(result.stdout + result.stderr)
    return result.stdout + result.stderr


def paint(path, width, height, index, value):
    colors, indices = mod_png.read(path, width, height)
    old = indices[index]
    indices[index] = value if old != value else 0
    mod_png.write(path, width, height, colors, indices)


def edit_sample(path):
    with wave.open(str(path), 'rb') as wav:
        params = wav.getparams()
        frames = bytearray(wav.readframes(params.nframes))
    frames[len(frames)//2] ^= 128
    with wave.open(str(path), 'wb') as wav:
        wav.setparams(params)
        wav.writeframes(frames)


def test(work):
    project, clean, output = (work / s for s in ('project', 'clean', 'edited'))
    source = ROOT / 'data'
    original = mod_project.load(source)
    command('extract.py', source, project)
    command('rebuild.py', project, clean)
    assert mod_project.load(clean) == original
    print('All ten native files rebuilt byte for byte')
    assert 'empty directory' in command('extract.py', source, project, fail=True)
    assert 'empty directory' in command('rebuild.py', project, source, fail=True)

    paint(project / 'images/title_alien.png', 320, 200, 101, 5)
    paint(project / 'icons/slot_002.png', 16, 18, 19, 1)
    paint(project / 'sprites/tip_0.png', 32, 16, 32, 3)
    paint(project / 'images/rescue.png', 128, 88, 85, 7)
    pal = project / 'palettes/cockpit.txt'
    palette = pal.read_text().splitlines()
    palette[-1] = '701'
    pal.write_text('\n'.join(palette)+'\n')
    swatch = project / 'palettes/title_credits.png'
    colors, pixels = mod_png.read(swatch, 256, 16)
    colors[4] = (255, 0, 0, 255)
    mod_png.write(swatch, 256, 16, colors, pixels)

    words = project / 'words/en.txt'
    words.write_text(words.read_text().replace('001\tHOUR\n', '001\tTIME\n'))
    script = next((project / 'scripts').glob('bank_00*'))
    lines = script.read_text().splitlines()
    lines[1] += ' HELP'
    script.write_text('\n'.join(lines)+'\n')
    edit_sample(next((project / 'audio/samples/voice').glob('clip_02.wav')))
    edit_sample(project / 'audio/samples/speech/fragment_31.wav')
    edit_sample(next((project / 'audio/samples/title').glob('*.wav')))
    animation = project / 'animations/bank_01.json'
    program = json.loads(animation.read_text())
    draw = next(c for c in program['commands'] if c['mnemonic'] == 'draw')
    draw['continue'] = not draw['continue']
    animation.write_text(json.dumps(program))
    sequence = project / 'audio/title_sequence.json'
    seq = json.loads(sequence.read_text())
    seq['parts'][0]['reverse'] = not seq['parts'][0]['reverse']
    sequence.write_text(json.dumps(seq))

    command('rebuild.py', project, output)
    data = mod_project.load(output)
    assert {name for name in data if data[name] == original[name]} == {'ARCHE'}
    speech = 31 * 0x59d + 512
    assert data['BLOOD_VX'][speech] ^ original['BLOOD_VX'][speech] == 128
    assert data['BLOOD.DIK'][0xf41:0xf46] == b'TIME\0'
    assert len(data['BLOOD.DIK']) > len(original['BLOOD.DIK'])
    bank = 136 + int.from_bytes(data['BLOOD_P'][8:12], 'big')
    offset = bank + draw['offset']
    assert data['BLOOD_P'][offset] ^ original['BLOOD_P'][offset] == 128
    assert data['BLOOD_K'][32:34] == b'\x07\x01'
    assert data['BLOOD_I'][64040:64042] == b'\x07\x00'
    assert data['IKON.DTA'][202] ^ original['IKON.DTA'][202] == 16
    dump = subprocess.check_output([ENGINE, '--dump', output])
    assert len(dump.splitlines()) == 2167 and b'HELP' in dump.splitlines()[0]
    subprocess.run([ENGINE, '--smoke', output], cwd=work, check=True,
                   env=dict(os.environ, SDL_AUDIODRIVER='dummy', SDL_VIDEODRIVER='dummy'))
    print('Engine parsed resized dialogue and played the modded SDL smoke sequence')

    script.write_text('say 0x00 UNKNOWN_SYMBOL\n')
    bad = work / 'rejected'
    assert 'UNKNOWN_SYMBOL' in command('rebuild.py', project, bad, fail=True)
    assert not bad.exists() and mod_project.load(source) == original
    print('Bad scripts and occupied destinations rejected without overwriting data')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        test(Path(tmp))
