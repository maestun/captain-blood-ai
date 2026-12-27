"""Controlled Pocketsoft conversations. Run make route-test first."""
import re
import atari_route as st

out = st.root/'build/atari-banks'
icons = (st.root/'data/IKON.DTA').read_bytes()[:120]
initial = (st.root/'data/BLOOD.DIK').read_bytes()[0x1730:0x1830]


def write(addr, data):
    # Hatari counts the command and address towards its 64 argument limit.
    for i in range(0, len(data), 48):
        part = data[i:i+48]
        payload = ' '.join(map(str, part))
        result = st.cmd(f'w ${addr+i:x} {payload}')
        if f'Wrote {len(part)} ' not in result:
            raise RuntimeError(result)


def cases():
    # Visit one resident per bank, then send a lone zero as an unlikely query.
    for site in range(0, 64, 4):
        yield site, 151, (), [(111,)]
    for minute, site, bits, questions in [
        (125, 44, (), [(13, 97)]),
        (160, 0, (400,), [(47, 88)]),
        (200, 20, (), [(47, 100)]),
        (320, 62, (410,), []),
        (350, 36, (600, 602, 603, -282), []),
    ]:
        for clock in (minute*100 - 41, minute*100):
            yield site, clock, bits, questions
    # Vary the panel indicators without writing them. The 125-minute
    # guards at $4ca4 and $4cb2 also depend on bits 9 and 7 respectively.
    for _ in range(12):
        yield 44, 12459, (), [(13, 97)]
    # Required words in reverse order, a missing keyword and a pickup.
    yield 8, 151, (), [(112, 86), (112, 86, 77), (77, 19), (13,)]
    yield 4, 151, (), [(73, 50, 77), (77, 50, 73), (88,)]
    yield 36, 151, (), [(70, 89), (70, 17, 89)]


def checksum(data):
    h = 0
    for b in data:
        h = (h*31+b) & 0xffffffff
    return h


def branch_events(trace, clock, seen):
    # Disjoint ranges for failed mode bytes, script offsets and code PCs.
    for block in trace.split("Reading debugger commands from '")[1:]:
        kind = block.split(".ini'", 1)[0]
        if kind == 'search':
            yield 0x1984a
        elif kind == 'gate':
            yield 0x19b74
        elif kind == 'failed':
            yield int(re.search(r'^000197D6: (..) 80', block, re.M)[1], 16)
        elif kind == 'time':
            offset = int(re.search(r'#(\d+) \(dec\)', block)[1]) - 0x61400
            raw = re.search(r'^00016AB6: (.. ..)', block, re.M)[1]
            assert int(raw.replace(' ', ''), 16) == clock
            seen.add((offset, clock))
            yield offset


def capture(f):
    seen = set()
    st.boot()
    st.click(188, 16)
    st.pc(0x1bf6e)
    write(0x1c736, b'\xff\xff')
    st.pc(0x18c3e)
    assert st.mem(0x62b30, 256) == initial
    (out/'reply.ini').write_text('m b $197ca-$197ce\nm b $18fee-$18ff6\nm b $197de-$197e0\n')
    (out/'resume.ini').write_text('r pc=$195d4\n')
    st.cmd('b pc = $195ec :trace :file reply.ini')
    st.cmd('b pc = $195ec && ($197de).b = 1 :trace :file resume.ini')
    for name in ('gate', 'search', 'alert'):
        (out/f'{name}.ini').write_text('e d0\n')
    st.cmd('b pc = $1984a :trace :file search.ini')
    st.cmd('b pc = $19b74 :trace :file gate.ini')
    st.cmd('b pc = $19864 :trace :file alert.ini')
    (out/'time.ini').write_text('e a5\nm b $16ab6-$16ab8\n')
    (out/'failed.ini').write_text('m b $197d6-$197d8\n')
    st.cmd('b pc = $19984 :trace :file time.ini')
    st.cmd('b pc = $1990c :trace :file failed.ini')
    state = 0x53575357
    for visit, (site, clock, edits, questions) in enumerate(cases()):
        # Preload local variables M and N before re-entering the initializer.
        edits = (*edits, 22, 23)
        flags = int.from_bytes(initial, 'little') | (9 << (100+5*site))
        for bit in edits:
            flags = flags | (1 << bit) if bit > 0 else flags & ~(1 << -bit)
        write(0x62b30, flags.to_bytes(256, 'little'))
        write(0x16b4c, bytes([0, site*4]))
        assert st.mem(0x62b30, 256) == flags.to_bytes(256, 'little')
        (out/'search.ini').write_text(f'e d0\nw $16ab6 {clock>>8} {clock&255}\n')
        print('visit', site, clock, *edits, 0, file=f)
        for turn, tokens in enumerate([(), *questions]):
            if turn:
                slots = bytes(icons.index(t)+2 for t in tokens)
                write(0x18fde, slots.ljust(8, b'\0'))
                st.cmd('r pc=$18df8\ne pc')
            elif visit:
                st.cmd('r pc=$18c3e\ne pc')
            trace = st.pc(0x18dfc)
            calls = re.findall(r"Reading debugger commands from '(search|alert|gate).ini'.*?\n> e d0\n.*?#(\d+)", trace)
            # Locate the first search in the EmuTOS stream, skipping artwork.
            assert calls and calls[0][0] == 'search'
            for _ in range(65536):
                nxt = (state*0xbb40e62d+1) & 0xffffffff
                if nxt >> 8 == int(calls[0][1]):
                    break
                state = nxt
            else:
                raise RuntimeError('No matching EmuTOS draw')
            seed = state
            for kind, value in calls:
                state = (state*0xbb40e62d+1) & 0xffffffff
                assert state >> 8 == int(value), (kind, value)
            rows = re.findall(r'^000197CA: (.{11}).*?^00018FEE: (.{23}).*?^000197DE: (..)', trace, re.M | re.S)
            assert rows and rows[-1][2] in ('00', '80', '81')
            lines = []
            for ptr, slots, status in rows:
                if int(status, 16) & 1:
                    offset = int(ptr.replace(' ', ''), 16) - 0x61400
                    lines.append(f"{offset:04x}"+slots.replace(' ', ''))
            flags = st.mem(0x62b30, 256)
            searches = sum(k == 'search' for k, _ in calls)
            print(site, clock, tokens, searches, status, *(x[:4] for x in lines))
            events = list(branch_events(trace, clock, seen))
            print('ask', f'{seed:08x}', *tokens, 0, searches, len(events),
                  f'{checksum(events):08x}', f'{state:08x}',
                  status, f'{checksum(flags):08x}', len(lines), *lines, file=f, flush=True)
            if int(status, 16) & 128:
                break

    thresholds = {0x23cf: 160, 0x4154: 200, 0x4a5e: 350, 0x4c6a: 125,
                  0x4ca4: 125, 0x4cb2: 125, 0x4cc0: 125, 0x53c0: 320, 0x53fc: 320}
    for offset, minute in thresholds.items():
        for clock in (minute*100 - 41, minute*100):
            assert (offset, clock) in seen, (hex(offset), clock)

    # $18c54 clears session variables even when the resident subsequently
    # fails the contact check. A passenger or an empty site bypasses it.
    flags = bytearray(initial)
    flags[:4] = b'\xff'*4
    flags[124] |= 128
    flags[12] &= ~0x10  # Site zero is no longer alive.
    write(0x62b30, flags)
    write(0x16b4c, bytes(2))
    st.cmd('r pc=$18c3e\ne pc')
    st.pc(0x18e7c)
    flags[:4] = bytes.fromhex('000000c0')
    flags[124] &= 127
    assert st.mem(0x62b30, 256) == flags
    print('end', file=f)
    print('Inactive resident cleared the session flags')


def run():
    with (out/'banks.txt').open('w') as f:
        capture(f)


if __name__ == '__main__':
    st.run_session(run, out)
