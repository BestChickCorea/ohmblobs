#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The "Sketchbook" demo pack (themes/sketchbook/): a stand-in for hand-drawn art, made by this script in a rough
pencil style, to show the theme pipeline working (sprites replacing placeholders, fur tint, frames, pivots). Real art
replaces it file by file: draw on themes/_templates/, save into a pack folder.
    python3 tools/make_sketch_theme.py"""
import json
import math
import random
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parent.parent / "themes" / "sketchbook"
INK = (52, 44, 40, 255)
PAPER = (238, 228, 206, 255)
R = random.Random(7)


def wobble_line(d, pts, fill=INK, width=1, jit=0.8):
    """a pencil line: the path drawn twice, each a little off"""
    for _ in range(2):
        q = [(x + R.uniform(-jit, jit), y + R.uniform(-jit, jit)) for x, y in pts]
        d.line(q, fill=fill, width=width)


def blob(cx, cy, rx, ry, n=64, shag=0.0, seed=0):
    rr = random.Random(seed)
    pts = []
    for i in range(n + 1):
        a = 2 * math.pi * i / n
        k = 1 + (rr.uniform(-shag, shag) if i % 2 else 0)
        pts.append((cx + rx * k * math.cos(a), cy + ry * k * math.sin(a)))
    return pts


# the marker dots (tools/theme_pack.py MARKERS): drawn last, on top; the packer reads and paints them over
DOT = {"pivot": (255, 0, 255), "eyes": (0, 255, 255), "mouth": (0, 255, 0), "head": (255, 255, 0),
       "chin": (0, 0, 255), "hand": (255, 128, 0), "back": (128, 0, 255)}


def dots(d, ox, marks):
    for m, x, y in marks:
        d.rectangle([ox + x - 1, y - 1, ox + x + 1, y + 1], fill=DOT[m] + (255,))


def body_frames():
    """grey shaggy fur, no face: grey takes the pet's colour"""
    w, h, frames = 104, 104, 3
    im = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    for f in range(frames):
        d = ImageDraw.Draw(im)
        ox, br = f * w, 1.0 + 0.03 * math.sin(f * 2.1)
        cx, cy, rx, ry = ox + 52, 56 - 2 * f % 3, 44, 44 * br
        shape = blob(cx, cy, rx, ry, 72, 0.09, seed=3)
        d.polygon(shape, fill=(196, 196, 196, 255))
        for k in range(120):                                  # hatching: the fur's shade, darker to the right
            a = R.uniform(-1.2, 1.3)
            x = cx + R.uniform(-0.2, 1.0) * rx * math.cos(a)
            y = cy + ry * math.sin(a) * R.uniform(0.2, 1.0)
            g = 120 if x > cx + 8 else 160
            d.line([(x, y), (x + 2, y + 5)], fill=(g, g, g, 255))
        for k in range(14):                                   # tufts on top
            a = -math.pi / 2 + R.uniform(-0.9, 0.9)
            x, y = cx + rx * math.cos(a), cy + ry * math.sin(a)
            d.line([(x, y), (x + R.uniform(-4, 4), y - R.uniform(5, 10))], fill=(70, 70, 70, 255), width=2)
        wobble_line(d, shape, fill=(60, 60, 60, 255), width=2, jit=0.6)
        d.line([(ox + 30, 101), (ox + 74, 101)], fill=(90, 90, 90, 255), width=2)
        b = int(round(cy - 56))                               # the face rides the breathing
        dots(d, ox, [("pivot", 52, 101), ("eyes", 36, 16 + b), ("eyes", 68, 16 + b), ("mouth", 52, 46 + b),
                     ("head", 52, 8 + b), ("chin", 52, 60 + b), ("hand", 8, 64), ("back", 52, 50)])
    im.save(OUT / f"body@{frames}.png")


def lanky_body():
    """the second species' body, tall and thin: its own dots put its face (and any glasses) higher and narrower"""
    w, h, frames = 64, 128, 3
    im = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    for f in range(frames):
        d = ImageDraw.Draw(im)
        ox, sway = f * w, (f - 1) * 1.5
        cx, cy, rx, ry = ox + 32 + sway, 66 - f % 2, 22, 58
        shape = blob(cx, cy, rx, ry, 72, 0.07, seed=5)
        d.polygon(shape, fill=(196, 196, 196, 255))
        for k in range(90):
            y = R.uniform(cy - ry * 0.8, cy + ry * 0.9)
            x = cx + R.uniform(-0.1, 0.8) * rx
            d.line([(x, y), (x + 1, y + 5)], fill=(140, 140, 140, 255))
        wobble_line(d, shape, fill=(60, 60, 60, 255), width=2, jit=0.6)
        d.line([(ox + 18, 125), (ox + 46, 125)], fill=(90, 90, 90, 255), width=2)
        b, sx = -(f % 2), int(round(sway))
        dots(d, ox, [("pivot", 32, 125), ("eyes", 23 + sx, 22 + b), ("eyes", 41 + sx, 22 + b), ("mouth", 32 + sx, 46 + b),
                     ("head", 32 + sx, 12 + b), ("chin", 32 + sx, 58 + b), ("hand", 6, 76), ("back", 32, 62)])
    im.save(OUT / f"s1.body@{frames}.png")


def jazz_props():
    """the Jazz Cat's shades and beret: one drawing each, worn wherever a body's dots say"""
    im = Image.new("RGBA", (52, 16), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for x in (12, 39):
        d.ellipse([x - 10, 2, x + 10, 14], fill=(30, 26, 34, 255), outline=INK)
        d.line([(x - 5, 5), (x - 1, 4)], fill=(150, 150, 170, 255))
    d.line([(21, 7), (30, 7)], fill=INK, width=2)
    im.save(OUT / "p1.eyes.png")
    im = Image.new("RGBA", (48, 22), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([2, 6, 44, 21], fill=(150, 40, 50, 255))
    wobble_line(d, blob(23, 13, 21, 7, 40), fill=INK, width=1, jit=0.4)
    d.line([(23, 6), (24, 1)], fill=INK, width=2)
    im.save(OUT / "p1.head.png")


def eyes():
    for name, shut in (("eye", False), ("eye.shut", True)):
        im = Image.new("RGBA", (26, 26), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        d.ellipse([1, 1, 24, 24], fill=(250, 244, 226, 255), outline=INK, width=2)
        if shut:
            d.ellipse([1, 1, 24, 24], fill=(150, 120, 110, 255), outline=INK, width=2)
            wobble_line(d, [(4, 14), (13, 17), (22, 14)], width=2)
        im.save(OUT / f"{name}.png")
    im = Image.new("RGBA", (11, 11), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([0, 0, 10, 10], fill=(30, 22, 20, 255))
    d.ellipse([2, 2, 4, 4], fill=(255, 255, 255, 255))
    im.save(OUT / "pupil.png")


def mouth():
    frames, w, h = 4, 34, 44
    im = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox, oh = f * w, 6 + f * 12
        rw = 9 + f * 2
        d.ellipse([ox + 17 - rw, 1, ox + 17 + rw, 1 + oh], fill=(96, 24, 34, 255), outline=INK, width=2)
        if f >= 2:
            d.ellipse([ox + 17 - rw + 4, oh - 8, ox + 17 + rw - 4, oh - 1], fill=(226, 110, 120, 255))
    im.save(OUT / f"mouth@{frames}.png")


def egg():
    frames, w, h = 2, 80, 100
    im = Image.new("RGBA", (w * frames, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox, lean = f * w, (-3, 3)[f]
        shape = [(ox + 40 + lean * math.sin(t) + 32 * math.cos(t) * (1 + 0.14 * math.sin(t)),   # wider low down
                  54 + 44 * math.sin(t)) for t in [2 * math.pi * i / 72 for i in range(73)]]
        d.polygon(shape, fill=(232, 232, 232, 255))
        for k in range(9):                                    # speckles in grey: they take the species' colour
            x, y = ox + 24 + R.uniform(0, 32), R.uniform(30, 88)
            d.ellipse([x, y, x + 5, y + 4], fill=(150, 150, 150, 255))
        wobble_line(d, shape, width=2)
    im.save(OUT / f"egg@{frames}.png")


def wall():
    frames = 2
    im = Image.new("RGBA", (240 * frames, 160), PAPER)
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox = f * 240
        for i in range(0, 240, 16):                           # boards in pencil, on warm paper
            wobble_line(d, [(ox + i, 0), (ox + i + R.uniform(-1, 1), 160)], fill=(150, 112, 80, 255))
            if R.random() < 0.6:
                x, y = ox + i + 8, R.uniform(10, 150)
                d.ellipse([x - 2, y - 3, x + 2, y + 3], outline=(150, 112, 80, 255))
        d.rectangle([ox + 20, 36, ox + 92, 96], fill=(70, 80, 110, 255), outline=INK, width=2)
        for k in range(5):                                    # pines, and fog drifting (the frames)
            x = ox + 26 + k * 15
            d.polygon([(x, 92), (x + 7, 62 + k % 2 * 6), (x + 14, 92)], fill=(40, 60, 54, 255))
        fy = 84 - f * 3
        d.rectangle([ox + 20, fy, ox + 92, 96], fill=(170, 176, 186, 255))
        d.ellipse([ox + 72, 42, ox + 84, 54], fill=(240, 236, 214, 255))
        wobble_line(d, [(ox + 56, 36), (ox + 56, 96)], width=2)
        wobble_line(d, [(ox + 20, 66), (ox + 92, 66)], width=2)
        d.rectangle([ox + 168, 64, ox + 216, 160], outline=INK, width=2)
        d.ellipse([ox + 206, 110, ox + 210, 114], fill=INK)
        for k in range(12):                                   # the lamp, left
            d.line([(ox + 18 - k // 2, 128 + k), (ox + 30 + k // 2, 128 + k)], fill=(240, 180, 90, 255))
        d.line([(ox + 24, 140), (ox + 24, 154)], fill=INK, width=2)
        d.rectangle([ox + 16, 154, ox + 32, 159], fill=(110, 80, 60, 255))
    im.save(OUT / f"room0.wall@{frames}.png")
    im = Image.new("RGBA", (240, 80), (214, 190, 150, 255))
    d = ImageDraw.Draw(im)
    for y in range(0, 80, 10):
        wobble_line(d, [(0, y), (240, y + R.uniform(-1, 1))], fill=(150, 112, 80, 255))
    d.ellipse([46, 24, 194, 50], outline=(170, 70, 60, 255), width=3)
    d.ellipse([60, 28, 180, 46], outline=(190, 140, 90, 255), width=2)
    im.save(OUT / "room0.floor.png")


def gremlin():
    frames, s = 2, 28
    im = Image.new("RGBA", (s * frames, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox = f * s
        shape = blob(ox + 14, 15, 10, 9, 24, 0.35, seed=f + 5)
        d.polygon(shape, fill=(70, 70, 84, 255))
        wobble_line(d, shape, fill=(30, 30, 40, 255))
        for k in range(8):
            x, y = ox + R.uniform(2, 26), R.uniform(2, 26)
            d.point((x, y), fill=(200, 200, 220, 255))
        d.ellipse([ox + 9, 11, ox + 12, 14], fill=(200, 255, 120, 255))
        d.ellipse([ox + 16, 11, ox + 19, 14], fill=(200, 255, 120, 255))
    im.save(OUT / f"gremlin@{frames}.png")


def bulb():
    frames, s = 2, 26
    im = Image.new("RGBA", (s * frames, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox = f * s
        d.ellipse([ox + 6, 2, ox + 20, 16], fill=((255, 236, 120, 255), (255, 214, 80, 255))[f], outline=INK)
        d.rectangle([ox + 10, 16, ox + 16, 21], fill=(150, 150, 160, 255), outline=INK)
        for a in range(5):
            t = -math.pi / 2 + (a - 2) * 0.6
            d.line([(ox + 13 + 9 * math.cos(t), 9 + 9 * math.sin(t)), (ox + 13 + 12 * math.cos(t), 9 + 12 * math.sin(t))], fill=INK)
    im.save(OUT / f"ui.bulb@{frames}.png")


def mug():
    frames, s = 2, 28
    im = Image.new("RGBA", (s * frames, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    for f in range(frames):
        ox = f * s
        d.rectangle([ox + 4, 10, ox + 20, 27], fill=PAPER, outline=INK, width=2)
        d.arc([ox + 16, 13, ox + 26, 23], -90, 90, fill=INK, width=2)
        for k in range(2):
            x = ox + 9 + k * 6
            wobble_line(d, [(x, 8), (x + (2, -2)[(f + k) % 2], 4), (x, 0)], fill=(150, 150, 160, 255))
    im.save(OUT / f"diner.mug@{frames}.png")


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for f in OUT.glob("*.png"):
        f.unlink()
    body_frames()
    lanky_body()
    jazz_props()
    eyes()
    mouth()
    egg()
    wall()
    gremlin()
    bulb()
    mug()
    (OUT / "theme.json").write_text(json.dumps({
        "name": "Sketchbook",
        "order": 1,
        "about": "A stand-in for hand-drawn art (tools/make_sketch_theme.py): it shows the pipeline. Replace any file with a drawing of the same name."},
        indent=2) + "\n")
    print(f"sketchbook: {len(list(OUT.glob('*.png')))} sprites in {OUT}")


if __name__ == "__main__":
    main()
