"""Compare the local Kroah All Scripts HTML with the native Pocketsoft dump."""
from collections import Counter, defaultdict
from html import unescape
from pathlib import Path
import re
import struct
import subprocess

root = Path(__file__).resolve().parents[1]
page, = (root / 'ref').glob('*All Scripts.html')
scripts = page.read_text(encoding='latin1').split('<div class="race">')[1:]
dump = subprocess.check_output([root / 'build' / 'blood', '--dump'], cwd=root).decode('latin1')
disk = (root / 'data/BLOOD.DIK').read_bytes()
issues = defaultdict(list)
counts = Counter()
variables = defaultdict(set)


def check(field, expected, actual):
    counts[field] += 1
    if expected != actual:
        issues[field].append(f'{offset:04x} {expected!r} vs {actual!r}')


def plain(markup):
    # Literal '< 125' and '<=4PlanetsDestroyed' occur in the saved markup.
    return ' '.join(unescape(re.sub(r'</?[a-zA-Z][^>]*>', '', markup)).split())


def sentence(cell, mode, body, native):
    flags = int('[oo]' in cell) + 8 * ('[%]' in cell)
    flags += 4 if '[E]' in cell else 0 if '[M]' in cell else 2
    check('line mode (low nibble)', flags, mode & 15)
    if mode > 11:
        check('raw invalid bytes', re.findall(r'!0x(..)!', cell),
              [f'{v:02X}' for v in body if v > 120])
        return
    words = []
    spans = re.findall(r'<span class="(\w+) (show|hide)">(.*?)</span>([^<]*)', cell)
    for role, visibility, word, suffix in spans:
        flags = int(role.startswith('mandatory')) + 2 * (visibility == 'hide')
        flags += 4 * (role == 'ignore')
        label = plain(word)
        if label == 'COORDINATE':
            site, which = re.search(r'#(\d+).*?\.(Wanted|Actual)Planet', suffix).groups()
            label += f'[{site},0]' if which == 'Wanted' else f'[0,{site}]'
            counts[which] += 1
        elif label == 'HOUR':
            value = plain(suffix)
            minute = 0 if value == 'minutes' else int(value)
            label += f'[{minute >> 8},{minute & 255}]'
        words.append(label + ('{%d}' % flags if flags else ''))
    check('labels, operands and token flags', ' '.join(words), native)


def statements(cell, kind, mode, body):
    text = plain(cell)
    operands = [x for x, in struct.iter_unpack('>h', body)]
    if kind == 2:
        check('return to ship', 'BACK TO SHIP' in text, not body)
        check('effect reuse', '[oo]' in text, not (mode & 1))
    else:
        bits = 128 * ('[S]' in text) + 64 * ('[>C]' in text) + 32 * ('[C]' in text)
        check('guard mode', bits, mode)
        time = re.search(r'minutesElapsed (>=|<) (\d+)', text)
        if time or kind in (5, 6):
            check('time test', time.groups() if time else None,
                  ('>=' if kind == 5 else '<', str(operands.pop(0))))
    tests = re.findall(r'([^ ]+) ==? ([01])', text)
    check('bit count', len(tests), len(operands))
    for (name, value), operand in zip(tests, operands):
        variables[name].add(abs(operand))
        check('bit polarity', int(value), int(operand >= 0))


if len(scripts) != 16:
    raise SystemExit('Expected 16 script tables')
lines = dump.splitlines()
index = 0
for bank, script in enumerate(scripts):
    start, = struct.unpack_from('>I', disk, 0x1830 + 32 * bank + 16)
    offset = 0x23b7 + start
    check('bank start', offset, int(lines[index][:4], 16))
    table = script.split('</table>', 1)[0]
    for cell in re.findall(r'<tr>\s*<td>(.*?)</td>', table, re.S):
        line = lines[index]
        index += 1
        offset = int(line[:4], 16)
        raw, _, native = line[20:].partition(' | ')
        kind_text, mode_text, *data = raw.split()
        kind, mode = int(kind_text), int(mode_text, 16)
        payload = bytes.fromhex(' '.join(data))
        ref_kind = 4 if 'codeIf' in cell else 2 if 'codeSet' in cell or 'codeExit' in cell else 0
        check('record class', ref_kind, min(kind, 4))
        if ref_kind != min(kind, 4):
            continue
        if kind:
            statements(cell, kind, mode, payload)
        else:
            sentence(cell, mode, payload, native)

check('total rows', index, len(lines))
for name, bits in variables.items():
    check('consistent variable mapping', 1, len(bits))
    # Compare named fields against the bit layout, independent of polarity.
    site = re.fullmatch(r'#(\d+)_.*\.(\w+)', name)
    if site:
        fields = ['IsAlive', 'IsNotDestructed', 'IsAtWantedPlanet', 'IsThere']
        bit = 100 + 5 * (int(site[1]) - 1) + fields.index(site[2])
    elif name.startswith('Bit'):
        bit = int(name[3:7])
    elif name.startswith('UpCom_Var'):
        bit = 10 + ord(name[-1]) - ord('A')
    elif name.startswith('UpCom_IsAlien#'):
        bit = int(name[-1])
    elif name.startswith('<='):
        bit = 40 + int(name[2])
    else:
        bit = {'IsSmallYokoMetAndPresented': 420, 'UpCom_DesintegrateGive1Hour': 5,
               'UpCom_Init0_unk8': 8, 'UpCom_IsOkForTeleport': 6,
               'UpCom_RandomUnk': 9, 'UpCom_RandomUnk_ButtonLeftHiddenBchg': 7,
               'UpCom_TeleportWillWinGame': 999}[name]
    check('named bit', (name, {bit}), (name, bits))
for field, total in counts.items():
    print(f'{field}: {total} ({len(issues[field])} differences)')
    for example in issues[field][:5]:
        print(' ', example)
if any(issues.values()):
    raise SystemExit(1)
