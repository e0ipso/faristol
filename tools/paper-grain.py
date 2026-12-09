#!/usr/bin/env python3
"""Writes the paper grain tile that the sidebar and the toolbar repeat.

Each pixel is a black or white fleck with an alpha from 0 to MAX_ALPHA out of 255, so the
tile lightens and darkens any background by the same small amount in light and dark themes.
The pixels do not depend on their neighbours, so the tile repeats without seams. A fixed seed
makes the output reproducible.

Usage: tools/paper-grain.py src/textures/paper-grain.png
"""

import random
import struct
import sys
import zlib

SIZE = 64
MAX_ALPHA = 6
SEED = 20261209


def chunk(kind: bytes, data: bytes) -> bytes:
    body = kind + data
    return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body))


def grain_rows(rng: random.Random) -> bytes:
    rows = bytearray()
    for _ in range(SIZE):
        rows.append(0)  # PNG filter type: none.
        for _ in range(SIZE):
            grey = 255 if rng.random() < 0.5 else 0
            rows += bytes((grey, rng.randint(0, MAX_ALPHA)))
    return bytes(rows)


def png(rows: bytes) -> bytes:
    # 8-bit greyscale with alpha (colour type 4).
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 4, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__.strip().splitlines()[-1], file=sys.stderr)
        return 2
    with open(sys.argv[1], "wb") as out:
        out.write(png(grain_rows(random.Random(SEED))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
