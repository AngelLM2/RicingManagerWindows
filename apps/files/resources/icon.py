# Draws files.ico and icon.png: a folder with the eyes of the app's mark (the same drawing as ui/mark.svg).
#   python3 icon.py        (needs Pillow)
from pathlib import Path

from PIL import Image, ImageDraw

HERE = Path(__file__).parent
SIDE = 1024
K = SIDE / 64


def box(*values):
    return [v * K for v in values]


image = Image.new("RGBA", (SIDE, SIDE))
draw = ImageDraw.Draw(image)
draw.rounded_rectangle(box(7, 10, 31, 40), 7 * K, fill="#6d5bd6")
draw.rounded_rectangle(box(7, 16, 57, 40), 7 * K, fill="#6d5bd6")
front = Image.new("RGBA", (SIDE, SIDE))
for y in range(SIDE):
    part = max(0.0, min(1.0, (y / K - 22) / 34))
    line = tuple(round(a * (1 - part) + b * part) for a, b in zip((172, 160, 255), (136, 120, 246)))
    ImageDraw.Draw(front).line((0, y, SIDE, y), fill=line + (255,))
mask = Image.new("L", (SIDE, SIDE))
ImageDraw.Draw(mask).rounded_rectangle(box(5, 22, 59, 56), 9 * K, fill=255)
image.paste(front, (0, 0), mask)
for x in (25, 39):
    draw.ellipse(box(x - 4, 32, x + 4, 45), fill="white")

image.resize((256, 256), Image.LANCZOS).save(HERE / "icon.png", optimize=True)
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
pictures = [image.resize((s, s), Image.LANCZOS) for s in sizes]
pictures[-1].save(HERE / "files.ico", sizes=[(s, s) for s in sizes], append_images=pictures[:-1])
