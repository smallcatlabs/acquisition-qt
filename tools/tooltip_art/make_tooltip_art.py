# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow==12.2.0"]
# ///
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Tom Holz
"""Draws the images an item's tooltip is made of (#981).

    uv run tools/tooltip_art/make_tooltip_art.py [directory, by default assets]

They are Acquisition's own. The palette recalls Path of Exile's interface;
the ornaments are not copies of the game's. Everything is drawn SCALE times
too large and then reduced, which is what smooths the edges.
"""

import math
import random
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SCALE = 8
CLEAR = (0, 0, 0, 0)

# Of a frame: the plate's edge and middle, the border, and the ornament.
FRAMES = {
    "White": ("#1a1918", "#3b3937", "#85817d", "#cfcac4"),
    "Magic": ("#0f111e", "#23264a", "#50539a", "#9093e6"),
    "Rare": ("#1b1309", "#46331a", "#ab7822", "#f2c550"),
    "Unique": ("#150904", "#3b1a0d", "#9c3d16", "#e8743a"),
    "Gem": ("#091713", "#1a3c32", "#2f7d69", "#62d6b7"),
    "Currency": ("#1a150b", "#41361f", "#8c784a", "#d6c08a"),
}
# How large the ornament is, as a part of the header's height.
ORNAMENT = {"White": 0.42, "Magic": 0.56, "Rare": 0.44, "Unique": 0.56, "Gem": 0.6, "Currency": 0.46}
SEPARATORS = {name: colors[3] for name, colors in FRAMES.items()}


def canvas(width, height):
    image = Image.new("RGBA", (width * SCALE, height * SCALE), CLEAR)
    return image, ImageDraw.Draw(image)


def reduced(image):
    return image.resize((image.width // SCALE, image.height // SCALE), Image.LANCZOS)


def rgb(color):
    return tuple(int(color[i : i + 2], 16) for i in (1, 3, 5))


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(rgb(a), rgb(b)))


def ring(draw, cx, cy, radius, width, fill):
    draw.ellipse([cx - radius, cy - radius, cx + radius, cy + radius], outline=fill, width=round(width))


def disc(draw, cx, cy, radius, fill):
    draw.ellipse([cx - radius, cy - radius, cx + radius, cy + radius], fill=fill)


def star(draw, cx, cy, points, outer, inner, fill, turn=0.0):
    corners = []
    for i in range(points * 2):
        radius = inner if i % 2 else outer
        angle = math.pi * i / points - math.pi / 2 + turn
        corners.append((cx + radius * math.cos(angle), cy + radius * math.sin(angle)))
    draw.polygon(corners, fill=fill)


# ---- Headers: a plate, and at its left end an ornament of the frame's own.


def ornament(draw, frame, x, cy, size, fill, dark):
    """Draws within `size` of (x, cy), which is the middle of the left border."""
    line = size * 0.09
    if frame == "White":  # nested chevrons
        for start, reach in ((0.05, 0.55), (0.40, 0.90)):
            draw.line(
                [(x + size * start, cy - size * 0.5), (x + size * reach, cy), (x + size * start, cy + size * 0.5)],
                fill=fill,
                width=round(line),
                joint="curve",
            )
    elif frame == "Magic":  # a crescent moon and a star
        disc(draw, x + size * 0.38, cy, size * 0.52, fill)
        disc(draw, x + size * 0.62, cy, size * 0.45, dark)
        star(draw, x + size * 0.72, cy, 4, size * 0.24, size * 0.07, fill)
    elif frame == "Rare":  # a rising sun
        for i in range(9):
            angle = math.pi * (i - 4) / 9
            draw.polygon(
                [
                    (x + size * r * math.cos(angle + s), cy + size * r * math.sin(angle + s))
                    for r, s in ((0.50, -0.12), (0.95, 0.0), (0.50, 0.12))
                ],
                fill=fill,
            )
        disc(draw, x, cy, size * 0.40, fill)
        disc(draw, x, cy, size * 0.24, dark)
    elif frame == "Unique":  # a chain of lozenges
        for at, radius in ((0.18, 0.20), (0.55, 0.36), (0.92, 0.16)):
            star(draw, x + size * at, cy, 2, size * radius * 1.35, size * radius * 0.62, fill)
        star(draw, x + size * 0.55, cy, 2, size * 0.24, size * 0.11, dark)
    elif frame == "Gem":  # a cut stone
        top, bottom = cy - size * 0.55, cy + size * 0.55
        left, middle, right = x + size * 0.10, x + size * 0.48, x + size * 0.86
        waist_top, waist_bottom = cy - size * 0.24, cy + size * 0.24
        outline = [(middle, top), (right, waist_top), (right, waist_bottom), (middle, bottom), (left, waist_bottom)]
        outline += [(left, waist_top), (middle, top)]
        draw.line(outline, fill=fill, width=round(line), joint="curve")
        draw.line([(left, waist_top), (middle, cy), (right, waist_top)], fill=fill, width=round(line * 0.7))
        draw.line([(middle, cy), (middle, bottom)], fill=fill, width=round(line * 0.7))
    elif frame == "Currency":  # half of a coin
        for radius in (0.82, 0.58):
            ring(draw, x, cy, size * radius, line, fill)
        disc(draw, x, cy, size * 0.30, fill)


def header(frame, width, height, end):
    edge, middle, border, bright = FRAMES[frame]
    image, draw = canvas(width, height)
    w, h = image.size
    for y in range(h):
        draw.line([(0, y), (w, y)], fill=mix(edge, middle, math.sin(math.pi * y / h) ** 1.5))
    if end:
        ornament(draw, frame, 4 * SCALE, h / 2, h * ORNAMENT[frame], rgb(bright), rgb(edge))
    # The border: a dark outline, the metal, and a thin light on it.
    for inset, thick, color in ((0, 1, (0, 0, 0)), (1, 2, rgb(border)), (1.5, 0.6, mix(border, bright, 0.7))):
        a, b = inset * SCALE, (inset + thick) * SCALE
        draw.rectangle([0, a, w, b], fill=color)
        draw.rectangle([0, h - b, w, h - a], fill=color)
        if end:
            draw.rectangle([a, a, b, h - a], fill=color)
    return reduced(image)


def headers():
    for frame in FRAMES:
        two_lines = frame in ("Rare", "Unique")
        for suffix, size in (("", (71, 88) if two_lines else (47, 55)), ("SingleLine", (47, 55))):
            if suffix and not two_lines:
                continue
            left = header(frame, *size, end=True)
            yield f"headers/{frame}{suffix}Left.png", left
            yield f"headers/{frame}{suffix}Middle.png", header(frame, *size, end=False)
            yield f"headers/{frame}{suffix}Right.png", left.transpose(Image.FLIP_LEFT_RIGHT)


def separators():
    for frame, color in SEPARATORS.items():
        image, draw = canvas(363, 13)
        w, h = image.size
        for x in range(w):
            fade = max(0.0, 1 - abs(2 * x / w - 1) * 1.15)
            draw.line([(x, h / 2 - SCALE / 2), (x, h / 2 + SCALE / 2)], fill=(*rgb(color), round(220 * fade)))
        star(draw, w / 2, h / 2, 2, 3.2 * SCALE, 3.2 * SCALE, rgb(color))
        yield f"separators/Separator{frame}.png", reduced(image)


# ---- Sockets


def socket(color, notches=0):
    image, draw = canvas(47, 47)
    c = image.width / 2
    disc(draw, c + SCALE, c + SCALE, 16.5 * SCALE, (0, 0, 0, 110))
    disc(draw, c, c, 16 * SCALE, mix(color, "#000000", 0.55))
    disc(draw, c, c, 15 * SCALE, rgb(color))
    draw.arc([c - 14 * SCALE, c - 14 * SCALE, c + 14 * SCALE, c + 14 * SCALE], 190, 300, mix(color, "#ffffff", 0.55), 2 * SCALE)
    for i in range(notches):
        angle = 2 * math.pi * i / notches
        disc(draw, c + 15 * SCALE * math.cos(angle), c + 15 * SCALE * math.sin(angle), 2.2 * SCALE, CLEAR)
    disc(draw, c, c, 9.5 * SCALE, mix(color, "#000000", 0.65))
    disc(draw, c, c, 8.5 * SCALE, (24, 19, 14, 255))
    return reduced(image)


def sockets():
    # Red, green, blue and white go by their attributes in the file names.
    for name, color in (("S", "#c43a34"), ("D", "#5fa52e"), ("I", "#4468d8"), ("G", "#d2cec6")):
        yield f"sockets/Socket_{name}.png", socket(color)
    yield "sockets/Socket_A.png", socket("#5c5c63", notches=10)
    image, draw = canvas(38, 16)
    w, h = image.size
    draw.rounded_rectangle([SCALE, h * 0.25, w - SCALE, h * 0.75], h * 0.25, fill=(58, 42, 20))
    draw.rounded_rectangle([2 * SCALE, h * 0.33, w - 2 * SCALE, h * 0.67], h * 0.17, fill=(196, 152, 82))
    draw.line([(5 * SCALE, h * 0.43), (w - 5 * SCALE, h * 0.43)], fill=(240, 208, 146), width=SCALE)
    link = reduced(image)
    yield "sockets/Socket_Link_Horizontal.png", link
    yield "sockets/Socket_Link_Vertical.png", link.transpose(Image.ROTATE_90)


# ---- Influence symbols: a glyph on a dark disc, in the influence's colour.


def glyph(draw, name, c, r, color):
    wide = round(r * 0.22)

    def at(x, y):
        return (c + r * x, c + r * y)

    if name == "Shaper":  # a guiding star
        star(draw, c, c, 4, r * 0.95, r * 0.2, color)
        star(draw, c, c, 4, r * 0.5, r * 0.2, color, turn=math.pi / 4)
    elif name == "Elder":  # an eye
        disc(draw, c, c, r * 0.74, color)
        draw.ellipse([*at(-0.2, -0.62), *at(0.2, 0.62)], fill=(12, 10, 18))
    elif name == "Crusader":  # a cross
        draw.line([at(0, -0.75), at(0, 0.75)], fill=color, width=wide)
        draw.line([at(-0.5, -0.2), at(0.5, -0.2)], fill=color, width=wide)
    elif name == "Redeemer":  # rising feathers
        for y in (-0.3, 0.1, 0.5):
            draw.line([at(-0.55, y + 0.2), at(0, y - 0.3), at(0.55, y + 0.2)], fill=color, width=wide, joint="curve")
    elif name == "Hunter":  # claw marks
        for x in (-0.42, 0.0, 0.42):
            draw.polygon([at(x + 0.24, -0.66), at(x + 0.08, 0.05), at(x - 0.26, 0.66), at(x - 0.12, -0.05)], fill=color)
    elif name == "Warlord":  # a crown
        crown = [(-0.62, 0.45), (-0.66, -0.38), (-0.3, 0.02), (0, -0.58), (0.3, 0.02), (0.66, -0.38), (0.62, 0.45)]
        draw.polygon([at(*p) for p in crown], fill=color)
    elif name == "Synthesised":  # two halves made one
        box = [*at(-0.66, -0.66), *at(0.66, 0.66)]
        draw.pieslice(box, 135, 315, fill=color)
        draw.pieslice(box, 315, 495, fill=(74, 142, 226))
    elif name == "Fractured":  # a cracked stone
        disc(draw, c, c, r * 0.68, color)
        crack = [at(0.12, -0.8), at(-0.16, -0.22), at(0.18, 0.12), at(-0.1, 0.8)]
        draw.line(crack, fill=(14, 16, 20), width=wide, joint="curve")
    elif name == "SearingExarch":  # a flame
        draw.polygon([at(0.08, -0.85), at(0.5, 0.2), at(-0.5, 0.2), at(-0.2, -0.25)], fill=color)
        disc(draw, *at(0, 0.24), r * 0.5, color)
        disc(draw, *at(0, 0.36), r * 0.22, (24, 8, 6))
    elif name == "EaterOfWorlds":  # a whirlpool
        for turn in (0, 120, 240):
            angle = math.radians(turn)
            x, y = 0.34 * math.cos(angle), 0.34 * math.sin(angle)
            draw.arc([*at(x - 0.42, y - 0.42), *at(x + 0.42, y + 0.42)], turn - 60, turn + 130, color, wide)


def symbols():
    colors = {
        "Shaper": (44, "#e8402e"),
        "Elder": (44, "#8571c4"),
        "Crusader": (27, "#e04a44"),
        "Redeemer": (27, "#d2d0e4"),
        "Hunter": (27, "#a9c437"),
        "Warlord": (27, "#e0a53c"),
        "Synthesised": (27, "#f0a040"),
        "Fractured": (27, "#a9c4d2"),
        "SearingExarch": (27, "#e2603c"),
        "EaterOfWorlds": (27, "#4cc4bc"),
    }
    for name, (size, color) in colors.items():
        image, draw = canvas(size, size)
        c = image.width / 2
        radius = c * 0.86
        disc(draw, c, c, radius, (12, 11, 13))
        ring(draw, c, c, radius, radius * 0.1, (134, 130, 128))
        glyph(draw, name, c, radius * 0.9, rgb(color))
        yield f"symbols/{name}Symbol.png", reduced(image)


# ---- Backgrounds, behind an item's picture: one drawing for every size.


def soft_edges(image, inset):
    mask = Image.new("L", image.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle([inset, inset, image.width - inset, image.height - inset], inset * 2, fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(inset * 0.6))
    image.putalpha(ImageChops.multiply(image.getchannel("A"), mask))
    return image


def night_sky(width, height, rng):
    clouds = Image.new("L", (width, height), 0)
    for cells, weight in ((2, 0.55), (4, 0.3), (9, 0.15)):
        across, down = cells * max(1, width // 47), cells * max(1, height // 47)
        noise = Image.new("L", (across + 1, down + 1))
        noise.putdata([rng.randrange(256) for _ in range((across + 1) * (down + 1))])
        layer = noise.resize((width, height), Image.BICUBIC).point(lambda v, k=weight: round(v * k))
        clouds = ImageChops.add(clouds, layer)
    dark, light = Image.new("RGB", (width, height), "#0f0d24"), Image.new("RGB", (width, height), "#5a68b4")
    image = Image.composite(light, dark, clouds.point(lambda v: max(0, min(255, (v - 70) * 2)))).convert("RGBA")
    for _ in range(width * height // 260):
        shade = rng.randrange(120, 256)
        image.putpixel((rng.randrange(width), rng.randrange(height)), (shade, shade, 255, 255))
    image.putalpha(215)
    return soft_edges(image, 4)


def tendrils(width, height, rng):
    image, draw = canvas(width, height)
    cx, cy = image.width / 2, image.height / 2
    count = 8
    for i in range(count):
        angle = 2 * math.pi * i / count + rng.uniform(-0.12, 0.12)
        bend = rng.uniform(0.9, 1.3)
        steps = 60
        for step in range(steps):
            t = step / steps
            a = angle + bend * t * t
            x, y = cx + math.cos(a) * cx * 0.92 * t, cy + math.sin(a) * cy * 0.92 * t
            disc(draw, x, y, (1 - t) ** 0.8 * 5.5 * SCALE + SCALE * 0.6, (*mix("#2a2350", "#7a62b8", t), 255))
    image = reduced(image.filter(ImageFilter.GaussianBlur(SCALE * 0.8)))
    image.putalpha(image.getchannel("A").point(lambda v: v * 170 // 255))
    return image


def backgrounds():
    for name, draw_background in (("Shaper", night_sky), ("Elder", tendrils)):
        for w in (1, 2):
            for h in (1, 2, 3, 4):
                if (w, h) == (1, 2):  # the tooltip draws none (influenceBackgroundFor)
                    continue
                rng = random.Random(f"{name}{w}{h}")
                yield f"backgrounds/{name}Background_{w}x{h}.png", draw_background(w * 47, h * 47 + (h > 2), rng)


def main():
    assets = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "assets"
    for part in (headers, separators, sockets, symbols, backgrounds):
        for name, image in part():
            path = assets / name
            path.parent.mkdir(parents=True, exist_ok=True)
            image.save(path, optimize=True)


if __name__ == "__main__":
    main()
