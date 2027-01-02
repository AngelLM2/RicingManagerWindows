#!/usr/bin/env python3
# Draws files.ico and icon.png: a folder with the eyes of the app's mark (the same drawing as ui/mark.svg).
#   python3 apps/files/resources/icon.py        (nothing to install)
import sys
from pathlib import Path

HERE = Path(__file__).parent
sys.path.insert(0, str(HERE.parents[1] / "resources"))
import icon as mark  # noqa: E402  (apps/resources/icon.py)

BACK, FRONT = (109, 91, 214), ((172, 160, 255), (136, 120, 246))
EYES = ((25, (255, 255, 255)), (39, (255, 178, 92)))  # of 64; the second is the star


def draw(size):
    scale = size / 64
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            x, y = (px + 0.5) / scale, (py + 0.5) / scale
            cover = lambda far: min(1.0, max(0.0, 0.5 - far * scale))
            behind = cover(min(mark.box(x, y, 7, 10, 31, 40, 7), mark.box(x, y, 7, 16, 57, 40, 7)))
            before = cover(mark.box(x, y, 5, 22, 59, 56, 9))
            part = max(0.0, min(1.0, (y - 22) / 34))
            front = tuple(a + (b - a) * part for a, b in zip(*FRONT))
            alpha = before + behind * (1 - before)
            color = tuple((f * before + b * behind * (1 - before)) / alpha if alpha else 0 for f, b in zip(front, BACK))
            for middle, paint in EYES:
                much = cover(mark.box(x, y, middle - 4, 32, middle + 4, 45, 4))
                color = tuple(c + (p - c) * much for c, p in zip(color, paint))
            row += bytes([*(round(c) for c in color), round(alpha * 255)] if alpha > 0 else [0, 0, 0, 0])
        rows.append(bytes(row))
    return mark.png(size, rows)


if __name__ == "__main__":
    mark.save(draw, HERE, "files.ico")
