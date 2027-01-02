#!/usr/bin/env python3
# Writes the name of the app, Mira, as its logo has it, and draws its icons from the first letter. Nothing to install:
#   python3 apps/resources/icon.py
# rmw.ico and icon.png here, files.ico and icon.png of the file window, and the drawings the windows show (*.svg).
import math
import struct
import zlib
from pathlib import Path

HERE = Path(__file__).parent
REPO = HERE.parents[1]
SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 128, 256)
INK, PAPER = (10, 11, 18), (255, 255, 255)
LARGE, SMALL = (4, 4, 60, 60), (4, 4, 60, 60) # where the letter is in the icon of the app, in 64ths

# A marker with a flat tip, held at an angle: a stroke is what the tip covers from each point to the next. Each letter
# leans to the right when it is done. In hundredths of a letter's height, down.
TIP_WIDE, TIP_THICK, TIP_ANGLE, LEAN = 27, 5, math.radians(-38), math.tan(math.radians(14))
M = [[(-36, 28), (6, 8), (6, 106)], [(6, 8), (42, 68), (80, 6), (80, 98)]]
IRA = [[(80, 98), (96, 88)], [(121, 36), (121, 98), (137, 88)], [(112, 8), (132, -5)],  # the M runs into the i
       [(162, 13), (162, 106)], [(146, 16), (204, 5), (214, 26), (200, 47), (166, 56)], [(172, 56), (218, 112), (356, 92)],
       [(236, 90), (268, 2), (299, 80)], [(247, 62), (318, 50)]]


def hull(points):
    points = sorted(set(points))

    def half(them):
        out = []
        for x, y in them:
            while len(out) > 1 and ((out[-1][0] - out[-2][0]) * (y - out[-2][1]) <= (out[-1][1] - out[-2][1]) * (x - out[-2][0])):
                out.pop()
            out.append((x, y))
        return out[:-1]

    return half(points) + half(reversed(points))


def written(strokes):
    c, s = math.cos(TIP_ANGLE), math.sin(TIP_ANGLE)
    tip = [(x * c - y * s, x * s + y * c) for x in (-TIP_WIDE / 2, TIP_WIDE / 2) for y in (-TIP_THICK / 2, TIP_THICK / 2)]
    return [[(x - y * LEAN, y) for x, y in hull([(px + tx, py + ty) for px, py in ends for tx, ty in tip])]
            for stroke in strokes for ends in zip(stroke, stroke[1:])]


def placed(shapes, left, top, right, bottom):
    """As large as it goes in that box, in its middle."""
    xs, ys = [x for s in shapes for x, _ in s], [y for s in shapes for _, y in s]
    k = min((right - left) / (max(xs) - min(xs)), (bottom - top) / (max(ys) - min(ys)))
    dx, dy = (left + right) / 2 - k * (min(xs) + max(xs)) / 2, (top + bottom) / 2 - k * (min(ys) + max(ys)) / 2
    return [[(x * k + dx, y * k + dy) for x, y in s] for s in shapes]


def svg(shapes, width, height, color, margin=0.0):
    path = "".join("M" + "L".join(f"{x:.2f} {y:.2f}" for x, y in s) + "Z" for s in placed(shapes, margin, margin, width - margin, height - margin))
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">'
            f'<path fill="{color}" d="{path}"/></svg>\n')


def covered(shapes, size, lines=8):
    """How much of each pixel the convex `shapes` cover, together."""
    out = [[0.0] * size for _ in range(size)]
    for line in range(size * lines):
        y = (line + 0.5) / lines
        spans = []
        for s in shapes:
            at = [x0 + (y - y0) * (x1 - x0) / (y1 - y0) for (x0, y0), (x1, y1) in zip(s, s[1:] + s[:1]) if (y0 <= y) != (y1 <= y)]
            if len(at) >= 2:
                spans.append((max(0.0, min(at)), min(float(size), max(at))))
        end = 0.0
        for left, right in sorted(spans):
            left = max(left, end)
            for px in range(int(left), min(size, math.ceil(right))) if right > left else ():
                out[line // lines][px] += max(0.0, min(right, px + 1) - max(left, px)) / lines
            end = max(end, right)
    return out


def box(x, y, left, top, right, bottom, r):
    """How far from a box with round corners; inside, negative."""
    dx = abs(x - (left + right) / 2) - (right - left) / 2 + r
    dy = abs(y - (top + bottom) / 2) - (bottom - top) / 2 + r
    return math.hypot(max(dx, 0), max(dy, 0)) + min(max(dx, dy), 0) - r


def blend(under, over, much):
    return tuple(u + (o - u) * much for u, o in zip(under, over))


def away(shapes, x, y):
    """How far from the convex `shapes`, together; 0 inside."""
    least = math.inf
    for s in shapes:
        inside, sign = True, 0
        for (x0, y0), (x1, y1) in zip(s, s[1:] + s[:1]):
            dx, dy = x1 - x0, y1 - y0
            side = dx * (y - y0) - dy * (x - x0)
            inside = inside and side * sign >= 0
            sign = sign or side
            at = min(1, max(0, ((x - x0) * dx + (y - y0) * dy) / (dx * dx + dy * dy)))
            least = min(least, math.hypot(x - x0 - at * dx, y - y0 - at * dy))
        if inside:
            return 0.0
    return least


def rim(size, x, y):
    """Nothing but a thin dark line around the letter: it is read on a light taskbar and on a dark one."""
    k = size / 64
    shapes = placed(written(M), *(LARGE if size >= 32 else SMALL))
    return INK, min(1.0, max(0.0, 0.5 + max(2.2 * k, 0.9) - away(shapes, x, y) * k))


def folder(size, x, y):
    k = size / 64
    some = lambda far: min(1.0, max(0.0, 0.5 - far * k))
    behind = some(min(box(x, y, 7, 10, 31, 40, 7), box(x, y, 7, 16, 57, 40, 7)))
    before = some(box(x, y, 5, 22, 59, 56, 9))
    alpha = before + behind * (1 - before)
    front = blend((172, 160, 255), (136, 120, 246), max(0.0, min(1.0, (y - 22) / 34)))
    return tuple((f * before + b * behind * (1 - before)) / alpha if alpha else 0 for f, b in zip(front, (109, 91, 214))), alpha


def draw(size, ground, room):
    k = size / 64
    letter = covered(placed(written(M), *(side * k for side in room)), size)
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            color, alpha = ground(size, (px + 0.5) / k, (py + 0.5) / k)
            row += bytes([*(round(c) for c in blend(color, PAPER, letter[py][px])), round(alpha * 255)] if alpha > 0 else [0, 0, 0, 0])
        rows.append(bytes(row))
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def save(where, name, ground, room, small):
    pictures = [draw(size, ground, small if size < 32 else room) for size in SIZES]
    offset = 6 + 16 * len(SIZES)
    ico = struct.pack("<HHH", 0, 1, len(SIZES))
    for size, picture in zip(SIZES, pictures):
        ico += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(picture), offset)
        offset += len(picture)
    (where / name).write_bytes(ico + b"".join(pictures))
    (where / "icon.png").write_bytes(pictures[-1])


save(HERE, "rmw.ico", rim, LARGE, SMALL)
save(REPO / "apps/files/resources", "files.ico", folder, (17, 26, 47, 52), (14, 24, 50, 54))
for ui in ("apps/bar/ui/icons", "apps/settings/ui/icons"):
    (REPO / ui / "mira.svg").write_text(svg(written(M), 24, 24, "#fff", 1))
(REPO / "apps/settings/ui/icons/wordmark.svg").write_text(svg(written(M + IRA), 400, 136, "#fff"))
(REPO / "docs/images/mira.svg").write_text(svg(written(M + IRA), 400, 136, "#0A0B12"))
(REPO / "docs/images/mira-dark.svg").write_text(svg(written(M + IRA), 400, 136, "#fff"))
