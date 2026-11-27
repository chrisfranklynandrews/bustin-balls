"""shots2png.py - turn tools/mesen/screenshots.lua output into PNGs.

Usage: python tools/mesen/shots2png.py shots.txt outdir [scale]
Each "shot NAME W H" line is followed by H lines of RRGGBB hex. Writes
outdir/NAME.png (and NAME@Nx.png, nearest-neighbour, if scale > 1).
Mesen's 240-line frame is cropped to the SMS's 192 lines.
Standard library only (zlib), so any Python 3 runs it.
"""
import os
import struct
import sys
import zlib


def png(path, w, h, rows):
    raw = b''.join(b'\x00' + r for r in rows)
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw, 9)))
        f.write(chunk(b'IEND', b''))


def main():
    src, out = sys.argv[1], sys.argv[2]
    scale = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    os.makedirs(out, exist_ok=True)
    lines = open(src, encoding='utf-8', errors='replace').read().splitlines()
    i = 0
    n = 0
    while i < len(lines):
        p = lines[i].split()
        if len(p) == 4 and p[0] == 'shot':
            name, w, h = p[1], int(p[2]), int(p[3])
            rows = [bytes.fromhex(lines[i + 1 + y].strip()) for y in range(h)]
            if h == 240:                    # Mesen's frame: 24 border lines above and below
                rows, h = rows[24:216], 192
            png(os.path.join(out, name + '.png'), w, h, rows)
            if scale > 1:
                big = []
                for r in rows:
                    px = [r[k:k + 3] for k in range(0, len(r), 3)]
                    br = b''.join(q * scale for q in px)
                    big.extend([br] * scale)
                png(os.path.join(out, '%s@%dx.png' % (name, scale)), w * scale, h * scale, big)
            n += 1
            i += 1 + h
        else:
            i += 1
    print('%d shots -> %s' % (n, out))


main()
