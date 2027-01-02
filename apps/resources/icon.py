#!/usr/bin/env python3
# Draws rmw.ico and icon.png, the mark of Mira: a head that is an M, with two eyes, one of them the star.
# (Mira is two stars: a white one, and a large orange one whose light comes and goes.) Nothing to install:
#   python3 apps/resources/icon.py
import math
import struct
import zlib
from pathlib import Path

HERE = Path(__file__).parent
SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
# In units of its width, 96: as ui/mascot.slint and rices/art/Pictures.cpp, taller, as an icon is square.
WIDE, TALL, DOME, FOOT, RIM = 96.0, 92.0, 27.0, 23.0, 1.8
EYE = (17.0, 41.0, 31.0)  # wide, tall, from the top
INK, EDGE, WHITE = (7, 8, 13), (60, 60, 70), (255, 255, 255)
STAR = ((0.0, (255, 199, 110)), (0.55, (255, 139, 77)), (1.0, (255, 92, 98)))


def box(x, y, left, top, right, bottom, r):
    """How far from a box with round corners; inside, negative."""
    dx = abs(x - (left + right) / 2) - (right - left) / 2 + r
    dy = abs(y - (top + bottom) / 2) - (bottom - top) / 2 + r
    return math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) - r


def melt(a, b, soft):
    """The nearer of the two, and round where they meet."""
    h = max(soft - abs(a - b), 0) / soft
    return min(a, b) - h * h * soft / 4


def head(x, y):
    domes = melt(math.hypot(x - DOME, y - DOME), math.hypot(x - (WIDE - DOME), y - DOME), 9) - DOME
    return min(domes, box(x, y, 0, DOME, WIDE, TALL + 0.0, FOOT) if y > DOME + FOOT else box(x, y, 0, DOME - FOOT, WIDE, TALL, FOOT) if y > DOME else domes)


def star(part):
    for (a, one), (b, other) in zip(STAR, STAR[1:]):
        if part <= b:
            t = max(0.0, (part - a) / (b - a))
            return tuple(p + (q - p) * t for p, q in zip(one, other))
    return STAR[-1][1]


def draw(size):
    air = 0.0 if size < 32 else size * 0.035
    scale = (size - 2 * air) / WIDE
    top = (size - TALL * scale) / 2
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            x, y = (px + 0.5 - air) / scale, (py + 0.5 - top) / scale
            cover = lambda far: min(1.0, max(0.0, 0.5 - far * scale))
            away = head(x, y)
            alpha = cover(away)
            color = tuple(e + (i - e) * cover(away + RIM) for e, i in zip(EDGE, INK))
            wide, tall, at = EYE
            for middle, paint in ((DOME, WHITE), (WIDE - DOME, star((y - at) / tall))):
                much = cover(box(x, y, middle - wide / 2, at, middle + wide / 2, at + tall, wide / 2))
                color = tuple(c + (p - c) * much for c, p in zip(color, paint))
            row += bytes([*(round(c) for c in color), round(alpha * 255)] if alpha > 0 else [0, 0, 0, 0])
        rows.append(bytes(row))
    return png(size, rows)


def png(size, rows):
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def save(draw, folder, name):
    pictures = [draw(size) for size in SIZES]
    offset = 6 + 16 * len(SIZES)
    ico = struct.pack("<HHH", 0, 1, len(SIZES))
    for size, picture in zip(SIZES, pictures):
        ico += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(picture), offset)
        offset += len(picture)
    (folder / name).write_bytes(ico + b"".join(pictures))
    (folder / "icon.png").write_bytes(pictures[-1])


if __name__ == "__main__":
    save(draw, HERE, "rmw.ico")
