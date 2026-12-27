"""Lossless planar, masked and monochrome graphics conversion for Pocketsoft."""

import struct
from typing import NamedTuple

import mod_png
import mod_portraits

CLEAR = (0, 0, 0, 0)
TILE = 16


def rgba(word):
    return tuple(((word >> shift) & 7) * 255 // 7 for shift in (8, 4, 0)) + (255,)


def st(color):
    r, g, b, a = color
    if a != 255:
        raise ValueError('palette swatches must be opaque')
    return sum(((c * 7 + 127) // 255) << shift for c, shift in zip((r, g, b), (8, 4, 0)))


def bank_start(data, bank):
    return 136 + struct.unpack_from('>I', data, bank*8)[0]


def tables(files):
    yield 'title_alien', 'BLOOD_I', 64000, 16
    yield 'title_credits', 'BLOOD_I', 64032, 16
    yield 'cockpit', 'BLOOD_K', 2, 16
    for i in range(17):
        yield f'portrait_{i:02}', 'BLOOD_P', bank_start(files['BLOOD_P'], i), 8


def palette_files(root, name, words, writing):
    text = root / 'palettes' / (name + '.txt')
    png = text.with_suffix('.png')
    n = len(words)
    if writing:
        mod_png.write(png, n*TILE, TILE, list(map(rgba, words)),
                      [i for i in range(n) for _ in range(TILE)] * TILE)
        text.write_text('# Atari ST RGB, one 000..777 RGB triplet per slot\n' +
                        ''.join(f'{w:03X}\n' for w in words), encoding='utf8')
        return words
    lines = [line.partition('#')[0].strip() for line in text.read_text(encoding='utf8').splitlines()]
    values = [s for s in lines if s]
    if len(values) != n or any(len(s) != 3 or set(s) - set('01234567') for s in values):
        raise ValueError(f'{text}: expected {n} three-digit colors, channels 0 through 7')
    palette, pixels = mod_png.read(png, n*TILE, TILE)
    result = []
    for i, original in enumerate(words):
        tile = {st(palette[pixels[(y*n+i)*TILE+x]]) for y in range(TILE) for x in range(TILE)}
        if len(tile) != 1:
            raise ValueError(f'{png}: fill all of swatch {i} with a single color')
        changed = (tile | {int(values[i], 16)}) - {original}
        if len(changed) > 1:
            raise ValueError(f'{text}: PNG and text disagree at slot {i}')
        result.append(next(iter(changed), original))
    return result


class Image(NamedTuple):
    name: str
    file: str
    start: int
    width: int
    height: int
    palette: str
    kind: str = 'planar'


def images(files):
    yield Image('images/title_alien', 'BLOOD_I', 0, 320, 200, 'title_alien')
    yield Image('images/title_credits', 'BLOOD_I', 32000, 320, 200, 'title_credits')
    yield Image('images/bridge', 'ARCHE', 0, 320, 200, 'cockpit')
    yield Image('images/map', 'BLOOD_K', 34, 320, 128, 'cockpit')
    yield Image('images/panel', 'BLOOD_M', 0x1582, 32, 58, 'cockpit')
    yield Image('sprites/panel_mask', 'BLOOD_M', 0x1490, 32, 58, 'mono', 'mono')
    parts = [(f'tip_{i}', 16*i, 16) for i in range(5)]
    parts.extend([('wrist', 80, 101), ('cursor', 181, 7), ('button', 188, 20),
                  ('globe', 208, 29), ('globe_active', 237, 26), ('panel', 266, 63)])
    for name, row, height in parts:
        yield Image('sprites/' + name, 'BLOOD_M', row*16, 32, height, 'arm', 'masked')
    data = files['BLOOD_P']
    base = bank_start(data, 0)
    cmd, _, image = struct.unpack_from('>III', data, base+24)
    saved = struct.unpack_from('>H', data, base+18+cmd)[0]
    patch = base + 16 + image + saved
    rows, groups = struct.unpack_from('>HH', data, patch+4)
    yield Image('images/rescue', 'BLOOD_P', patch+10, (groups+1)*16, rows+1, 'rescue')
    for bank, offset, rows in mod_portraits.sprites(files):
        rel = offset - bank_start(data, bank)
        yield Image(f'sprites/portrait_{bank:02}/part_{rel:04x}', 'BLOOD_P', offset,
                    32, rows, f'portrait_{bank:02}', 'masked')
    for i in range((len(files['IKON.DTA'])-128)//36):
        yield Image(f'icons/slot_{i:03}', 'IKON.DTA', 128+i*36, 16, 18, 'mono', 'mono')


def layout(image):
    # ST words are interleaved by 16-pixel group. Masked shapes instead
    # start each row with a coverage longword followed by three color longs.
    if image.kind == 'masked':
        return 32, 4
    return 16, 1 if image.kind == 'mono' else 4


def unpack(data, image):
    width, count = layout(image)
    size = width//8
    pos = image.start
    pixels = []
    for _ in range(image.width * image.height // width):
        planes = [int.from_bytes(data[p:p+size], 'big')
                  for p in range(pos, pos+count*size, size)]
        pos += count*size
        for bit in range(width-1, -1, -1):
            value = sum(((word >> bit) & 1) << i for i, word in enumerate(planes))
            if image.kind == 'masked':
                value = value >> 1 if value & 1 else 8
            pixels.append(value)
    if pos > len(data):
        raise ValueError(f'{image.name}: invalid source rectangle')
    return pixels


def pack(data, image, old, new):
    # Only update changed pixels. Color bits beneath a cleared mask survive.
    width, count = layout(image)
    for i, (before, after) in enumerate(zip(old, new)):
        if before == after:
            continue
        group, x = divmod(i, width)
        pos = image.start + group*count*(width//8) + x//8
        mask = 128 >> (x % 8)
        planes = count
        if image.kind == 'masked':
            if after == 8:
                after, planes = 0, 1
            else:
                after = 1 | (after << 1)
        for k in range(planes):
            if after & (1 << k):
                data[pos] |= mask
            else:
                data[pos] &= ~mask
            pos += width//8


def remap(path, image, old, palette, current):
    colors, indices = mod_png.read(path, image.width, image.height)
    masked = image.kind == 'masked'
    # Prefer the source index for an unmodified indexed PNG. For converted
    # RGB artwork prefer the old pixel on ties, preserving cycling colors.
    if colors[:len(palette)] == palette and max(indices) < len(palette):
        return indices
    result, cache = [], {}
    for previous, index in zip(old, indices):
        key = previous, index
        if key not in cache:
            color = colors[index]
            if color[3] < 128:
                if not masked:
                    raise ValueError(f'{path}: opaque pixels required')
                value = 8
            elif color == palette[previous]:
                value = previous
            elif index < len(current) and color == current[index]:
                value = index
            else:
                def distance(i):
                    return sum((a-b)**2 for a, b in zip(color[:3], current[i][:3]))
                value = min(range(8 if masked else len(current)), key=distance)
            cache[key] = value
        result.append(cache[key])
    return result


def convert(files, root, writing):
    original, edited = {}, {}
    for name, file, start, n in tables(files):
        fmt = f'>{n}H'
        raw = struct.unpack_from(fmt, files[file], start)
        words = [w & 0x777 for w in raw]
        new = palette_files(root, name, words, writing)
        original[name] = list(map(rgba, words))
        edited[name] = list(map(rgba, new))
        if new != words:
            struct.pack_into(fmt, files[file], start,
                             *((w & ~0x777) | v for w, v in zip(raw, new)))
    for palettes in (original, edited):
        palettes['mono'] = [rgba(0), rgba(0x777)]
        palettes['arm'] = [rgba(0x730)] + palettes['cockpit'][9:]
        palettes['rescue'] = palettes['portrait_00'] + palettes['arm']
    for image in images(files):
        path = root / (image.name + '.png')
        pixels = unpack(files[image.file], image)
        alpha = [CLEAR] if image.kind == 'masked' else []
        palette = original[image.palette] + alpha
        if writing:
            mod_png.write(path, image.width, image.height, palette, pixels)
        else:
            new = remap(path, image, pixels, palette, edited[image.palette] + alpha)
            pack(files[image.file], image, pixels, new)


def export(files, root):
    convert(files, root, True)
    icon_order(files, root, True)


def rebuild(files, root):
    convert(files, root, False)
    icon_order(files, root, False)


def icon_order(files, root, writing):
    path = root / 'icons/order.txt'
    data = files['IKON.DTA']
    if writing:
        path.write_text('# PNG slot   token ID (decimal)\n' +
                        ''.join(f'{i+2:03}  {v:3}\n' for i, v in enumerate(data[:120])),
                        encoding='utf8')
        return
    rows = [line.partition('#')[0].split() for line in path.read_text(encoding='utf8').splitlines()]
    pairs = [tuple(map(int, row)) for row in rows if row]
    if (len(pairs) != 120 or any(len(row) != 2 for row in pairs) or
            sorted(row[0] for row in pairs) != list(range(2, 122))):
        raise ValueError(f'{path}: expected one entry per slot from 002 through 121')
    values = [token for slot, token in sorted(pairs)]
    if sorted(values) != sorted(data[:120]) or values[109:] != list(data[109:120]):
        raise ValueError(f'{path}: permute tokens only within slots 002 through 110')
    data[:120] = bytes(values)
