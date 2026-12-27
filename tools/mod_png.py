"""Small standard-library PNG codec for the game's indexed artwork."""

import struct
import zlib
from pathlib import Path

SIGNATURE = b'\x89PNG\r\n\x1a\n'


def chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data +
            struct.pack('>I', zlib.crc32(tag + data)))


def write(path: Path, width, height, palette, pixels):
    """Preserve duplicate palette entries, even for fully transparent pixels."""
    if len(pixels) != width * height or max(pixels) >= len(palette):
        raise ValueError(f'{path}: invalid image buffer')
    path.parent.mkdir(parents=True, exist_ok=True)
    header = struct.pack('>IIBBBBB', width, height, 8, 3, 0, 0, 0)
    colors = bytes(c for color in palette for c in color[:3])
    alpha = bytes(color[3] for color in palette)
    rows = b''.join(b'\0' + bytes(pixels[i:i+width])
                    for i in range(0, len(pixels), width))
    path.write_bytes(SIGNATURE + chunk(b'IHDR', header) + chunk(b'PLTE', colors) +
                     (chunk(b'tRNS', alpha) if min(alpha) < 255 else b'') +
                     chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def predictor(mode, a, b, c):
    if mode == 1:
        return a
    if mode == 2:
        return b
    if mode == 3:
        return (a + b) // 2
    if mode == 4:
        da, db, dc = abs(b-c), abs(a-c), abs(a+b-2*c)
        return a if da <= min(db, dc) else b if db <= dc else c
    raise ValueError('unknown PNG filter')


def read(path, width, height):
    """Return RGBA colors and pixel indices. Truecolor uses a generated table."""
    src = path.read_bytes()
    if not src.startswith(SIGNATURE):
        raise ValueError(f'{path}: invalid PNG signature')
    off = 8
    stream = bytearray()
    fields = {}
    while off < len(src):
        n = int.from_bytes(src[off:off+4], 'big')
        tag = src[off+4:off+8]
        body = src[off+8:off+8+n]
        off += n + 12
        if off > len(src) or zlib.crc32(tag + body) != int.from_bytes(src[off-4:off], 'big'):
            raise ValueError(f'{path}: damaged PNG chunk')
        if tag == b'IDAT':
            stream.extend(body)
        else:
            fields[tag] = body
        if tag == b'IEND':
            break
    if len(fields.get(b'IHDR', b'')) != 13 or b'IEND' not in fields:
        raise ValueError(f'{path}: incomplete PNG')
    w, h, depth, kind, compression, filtering, interlace = struct.unpack(
        '>IIBBBBB', fields[b'IHDR'])
    if (w, h) != (width, height):
        raise ValueError(f'{path}: expected {width} x {height}, got {w} x {h}')
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(kind)
    if (compression or filtering or interlace or not channels or
            depth not in ((1, 2, 4, 8) if kind in (0, 3) else (8,))):
        raise ValueError(f'{path}: save as non-interlaced, 8-bit RGB(A) or indexed PNG')
    stride = (w * channels * depth + 7) // 8
    size = h * (stride + 1)
    decoder = zlib.decompressobj()
    raw = decoder.decompress(stream, size + 1)
    if len(raw) != size or not decoder.eof:
        raise ValueError(f'{path}: incorrect PNG data length')
    alpha = fields.get(b'tRNS', b'')
    colors, indices, lookup = [], [], {}
    if kind == 3:
        table = fields.get(b'PLTE', b'')
        if not table or len(table) % 3 or len(table) > 768:
            raise ValueError(f'{path}: missing or malformed palette')
        colors = [(*table[i:i+3], alpha[i//3] if i//3 < len(alpha) else 255)
                  for i in range(0, len(table), 3)]
    prev = bytearray(stride)
    for start in range(0, size, stride + 1):
        row = bytearray(raw[start+1:start+1+stride])
        mode = raw[start]
        if mode:
            for i, v in enumerate(row):
                a = row[i-channels] if i >= channels else 0
                c = prev[i-channels] if i >= channels else 0
                row[i] = (v + predictor(mode, a, prev[i], c)) & 255
        prev = row
        if depth < 8:
            row = [(row[x*depth//8] >> (8-depth-x*depth%8)) & ((1<<depth)-1)
                   for x in range(w)]
        if kind == 3:
            indices.extend(row)
            continue
        for i in range(0, len(row), channels):
            v = row[i:i+channels]
            if kind in (0, 4):
                rgb = (v[0]*255//((1<<depth)-1),) * 3
            else:
                rgb = tuple(v[:3])
            opacity = v[-1] if kind in (4, 6) else 255
            if alpha and kind in (0, 2) and alpha == bytes(c for x in v for c in (0, x)):
                opacity = 0
            color = (*rgb, opacity)
            if color not in lookup:
                lookup[color] = len(colors)
                colors.append(color)
            indices.append(lookup[color])
    if max(indices) >= len(colors):
        raise ValueError(f'{path}: invalid palette index')
    return colors, indices
