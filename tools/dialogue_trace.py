"""Reduce Hatari's live encounter log to native dialogue regression inputs."""
from pathlib import Path
import re
import sys


def schedule(path):
    # The route's world generator consumes 78 calls before BUGGOL.
    state = 0x53575357
    for _ in range(78):
        state = (state * 0xbb40e62d + 1) & 0xffffffff
    log = iter(path.read_text(errors='replace').splitlines())
    keys = []
    idle = before = calls = visits = replies = 0
    for row in log:
        if row.startswith('00016B4A:'):
            position = row[10:15].replace(' ', '')
        elif row.startswith("-> Execute debugger commands from 'rng16e5e.ini'"):
            yield f'visit {position}'
            visits += 1
        elif row.startswith("Reading debugger commands from 'rng"):
            address = row.split('rng')[1].split('.')[0]
            assert next(log) == '> e d0'
            value = int(re.search(r'#(\d+)', next(log))[1])
            state = (state * 0xbb40e62d + 1) & 0xffffffff
            calls += 1
            if value != state >> 8:
                raise ValueError(f'Random call {calls} at ${address} differs')
            if address == '18e66':
                idle += 1
            if address == '1984a':
                # Expiries before a new search occurred while composing.
                before, idle = idle, 0
        elif re.match(r'^00018F(?:D[E-F]|E[0-5]):', row):
            keys.append(row[10:12])
        elif row.startswith('000197DE:'):
            offset, slots, flags = 0, '00'*8, '0000'
            if row[10:12] == '01':
                pointer, icons, bits = next(log), next(log), next(log)
                assert pointer.startswith('000197CA:') and icons.startswith('00018FEE:')
                assert bits.startswith('00062B30:')
                offset = int(pointer[10:21].replace(' ', ''), 16) - 0x61400
                slots = icons[10:33].replace(' ', '')
                flags = bits[10:15].replace(' ', '')
                replies += 1
            inputs = ''.join(keys).ljust(16, '0')
            yield f'line {before} {inputs} {offset:04x} {slots} {flags} {idle} {state:08x}'
            before = idle = 0
            keys.clear()
    if visits != 7 or not replies or idle or keys:
        raise ValueError('Incomplete contact trace')
    print(f'{visits} visits, {replies} replies, {calls} verified XBIOS draws', file=sys.stderr)


if __name__ == '__main__':
    print(*schedule(Path(sys.argv[1])), sep='\n')
