"""Run make route-test first. Replay the same route on a Pocketsoft STX."""
import os
from pathlib import Path
import re
import select
import subprocess

from hatari_reference import auto_disk, flight_packets, verify_landing

# Idle, toggle, alert, phrase gate and random portrait descriptor.
random_returns = (0x18e66, 0x1984a, 0x19864, 0x19b74, 0x16e5e)
root = Path(__file__).resolve().parents[1]
d = root / 'build/atari-route'
rom = os.environ.get('TOS_IMAGE', '/opt/homebrew/share/hatari/tos.img')
options = ['hatari', '--tos', rom, '--disk-a', 'auto.stx', '--protect-floppy', 'on',
           '--machine', 'st', '--memsize', '1', '--monitor', 'rgb', '--sound', 'off',
           '--fast-forward', 'on', '--confirm-quit', 'off', '--parse', 'boot.ini',
           '--cmd-fifo', 'events', '--run-vbls', '150000']


def cmd(s=''):
    """Piped Hatari omits its prompt. Use the CPU banner after a stop."""
    if s:
        p.stdin.write((s + '\n').encode())
    data = bytearray()
    while True:
        if not select.select([p.stdout], [], [], 45)[0]:
            raise TimeoutError(f'{s} stalled, see {d}/log')
        chunk = os.read(p.stdout.fileno(), 65536)
        if not chunk:
            raise RuntimeError(f'Hatari exited, see {d}/log')
        log.write(chunk)
        data.extend(chunk)
        if s in ('', 'c') and b'CPU=' not in data[-500:]:
            continue
        if not select.select([p.stdout], [], [], .012)[0]:
            return data.decode(errors='replace')


def stop(cond):
    cmd('b ' + cond + ' :once')
    return cmd('c')


def wait(n):
    stop(f'VBL = "VBL+{n}"')


def pc(addr):
    data = stop(f'pc = ${addr:x}')
    if f'cpu=${addr:x},' not in data.lower():
        raise RuntimeError(f'Missed breakpoint ${addr:x}, see {d}/log')
    return data


def mem(addr, size):
    raw = cmd(f'm b ${addr:x}-${addr+size:x}')
    rows = (row[10:58] for row in raw.splitlines() if re.match(r'^\w{8}:', row))
    result = bytes.fromhex(''.join(rows))
    if len(result) != size:
        raise ValueError(f'Incomplete debugger read at ${addr:x}')
    return result


def click(x, y, held=0, latch=2):
    # $1877a consumes the held button, press latch and bottom-origin pointer.
    cmd(f'w $1792c {held} {latch} {x>>8} {x&255} 0 {y}')


def boot():
    cmd()
    with (d/'events').open('w') as f:
        f.write('hatari-event keypress 57\n')
    stop('VBL = 6348')
    click(156, 100)
    pc(0x16f66)
    # Set only the EmuTOS hz_200 timebase at the first Random() call.
    # No writes to the RNG, generated sites, program counter or story.
    cmd('w $4ba 0 0 $53 $57')
    pc(0x1697c)
    assert '$7df9d0' in cmd('e d0').lower()
    stop('VBL = 9300')
    sites = mem(0x16b52, 256)
    assert sites == (root/'build/route-passenger.cpt').read_bytes()[0x1c0:0x2c0]
    print('All 64 generated sites match')


def fly(position):
    header, *moves = next(flights).splitlines()
    coordinate, ticks, *hashes = header.split()
    assert coordinate == position == mem(0x16b4a, 2).hex()
    changes = {t: (x, y) for t, x, y in (map(int, row.split()) for row in moves)}
    flight_packets(d, int(ticks), changes)
    click(188, 16)
    pc(0x1be6a)
    cmd('b pc = $1bfe8 :once')  # Fail immediately on probe loss.
    cmd('b pc = $1bf66 :trace :file step.ini')
    cmd('b pc = $1799c :once :trace :file input64.ini')
    trace = pc(0x1bf94)
    cmd('b all')
    cmd('savebin landed.bin $0 $100000')
    pc(0x1bf98)
    cmd('savebin sky.bin $78000 $7d00')
    try:
        verify_landing(d, position, int(ticks), tuple(int(h, 16) for h in hashes), trace)
    except RuntimeError as error:
        differences.append(f'{position} {error}')
        print(differences[-1])
    if position != '432d':
        # Observe the results before the interpreter masks or shifts D0.
        for addr in random_returns:
            cmd(f'b pc = ${addr:x} :trace :file rng{addr:x}.ini')
        pc(0x18e76)


def advance():
    click(156, 78)
    pc(0x18e76)


def replies():
    for _ in range(128):
        if mem(0x197de, 2)[0] != 1:
            return
        line = int.from_bytes(mem(0x197ca, 4), 'big') - 0x61400
        lines.append(line)
        print(f'Reply {line:04x} {mem(0x18fee, 8).hex()} {mem(0x62b30, 2).hex()}')
        if line in (0x2e97, 0x2e9d, 0x2ea3, 0x2ea9, 0x533c, 0x54e3):
            # Resolve coordinate operands against the live pair table.
            tokens = mem(0x19800, 4)
            assert tokens[0] == 3
            site = (tokens[1] or tokens[2]) - 1
            assert 0 <= site < 64
            clues.append(mem(0x16b52 + 4*site, 2).hex())
            print(f'Clue ${line:04x} gives {clues[-1]}')
        advance()
    raise RuntimeError('No end to replies')


def send(tokens):
    slots = (root/'data/IKON.DTA').read_bytes()[:120]
    for i, token in enumerate(tokens):
        slot = slots.index(token)
        # Drag the slider, release over the first column and press.
        x = 77 + 3*(slot//2)
        y = 36 if slot%2 else 56
        pc(0x18e76)
        click(x, 5, 2)
        wait(15)
        click(52, y, 0, 0)
        wait(10)
        pc(0x18e76)
        click(52, y)
        wait(30)
        assert mem(0x18fde + i, 1)[0] == slot + 2
    pc(0x18e76)
    advance()
    replies()


def navigate(pos):
    click(126, 16)
    wait(200)
    y, x = bytes.fromhex(pos)
    # $1a03a drags the nearer bar. Keep the pointer far from the
    # other bar and approach the target in bounded horizontal steps.
    for _ in range(10):
        row, col = mem(0x1ac2c, 2)
        if (row, col) == (y, x):
            break
        if col != x:
            mx = col + max(-45, min(45, x - col))
            my = 125 if row < 64 else 2
        else:
            mx = (x + 110) % 256
            my = y
        click(mx + 30, my + 54, 2)
        wait(30)
        click(156, 36, 0, 0)
        wait(15)
    assert mem(0x1ac2c, 2).hex() == pos
    click(156, 36)
    wait(4000)
    assert mem(0x16b4a, 2).hex() == pos


def checkpoint(leg, phase):
    label = f'{leg}-{phase}'
    native = (root/f'build/route-{label}.cpt').read_bytes()
    assert len(native) == 4096
    # Read each block from the running game. Save files are comparison
    # data for Python only and never enter the emulator.
    for addr, offset, size in [(0x62b30, 0x1c, 256), (0x16b4a, 0x1b8, 264),
                               (0x16ab8, 0x126, 2)]:
        actual = mem(addr, size)
        expected = native[offset:offset+size]
        for i, (a, b) in enumerate(zip(actual, expected)):
            if a == b:
                continue
            # Random panel indicators, driven by idle and search timing.
            mask = {0x62b30: 128, 0x62b31: 2}.get(addr+i, 0)
            if (a ^ b) & ~mask:
                differences.append(f'{label} ${addr+i:x} ST {a:02x} native {b:02x}')
            else:
                print(f'{label} indicator ${addr+i:x} ST {a:02x} native {b:02x}')
    atari_clock = int.from_bytes(mem(0x16ab6, 2), 'big')
    native_clock = int.from_bytes(native[0x124:0x126], 'big')
    print(label, mem(0x16b4a, 8).hex(), f'clock ST {atari_clock:04} native {native_clock:04}')


def replay():
    boot()
    fly('1e65')
    replies()
    send([77, 50, 73])
    send([88])
    assert len(clues) == 4 and 0x2d76 in lines
    cmd('b all')
    click(280, 38)
    wait(500)
    for i in range(6):
        position = clues[i]
        navigate(position)
        fly(position)
        replies()
        for _ in range(8):
            if mem(0x62b30, 1)[0] & 64:
                break
            send([57])
        assert mem(0x62b30, 1)[0] & 64
        cmd('b all')
        checkpoint(i, 'consent')
        click(12, 36)
        wait(800)
        checkpoint(i, 'board')
        if i < 5:
            click(60, 66)
            wait(800)
            checkpoint(i, 'burn')
    assert 0x442f in lines and mem(0x62c2e, 2) == b'\xff\xff'
    assert mem(0x17e02, 2).hex() == '021c'
    cmd('screenshot rescue.png')
    cmd('savebin rescue.ram $0 $100000')
    print('Rescued Torka')
    navigate('432d')
    fly('432d')
    wait(500)
    assert mem(0x16b4c, 2).hex() == 'ffff'
    cmd('screenshot empty.png')
    if differences:
        raise RuntimeError('\n'.join(differences))
    print('Post-rescue empty landing passed')


def run_session(callback, workdir):
    global p, log, d
    d = workdir
    if not __debug__:
        raise SystemExit('Run without -O to enable replay checks')
    d.mkdir(exist_ok=True, parents=True)
    auto_disk(root, d)
    for addr in random_returns:
        (d/f'rng{addr:x}.ini').write_text('e d0\ne VBL\n')
    (d/'boot.ini').write_text('b VBL = 3110 :once\n')
    (d/'step.ini').write_text('m b $1c2b0-$1c2df\n')
    (d/'events').unlink(missing_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy')
    with (d/'log').open('wb', buffering=0) as log:
        p = subprocess.Popen(options, cwd=d, env=env, stdin=subprocess.PIPE,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
        try:
            callback()
        finally:
            p.kill()
            p.wait()


if __name__ == '__main__':
    flights = iter((root/'tools/route_inputs.txt').read_text().split('0 0 0\n'))
    lines, clues, differences = [], [], []
    run_session(replay, d)
