#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""WAREHOUSE PLANET's site art, from the artist's files in Art Base/ (all rights reserved: LICENSING.md):

  app/site/img/title_ink.png   WareHousePlanet_Title_blank.png as black ink only (the paper shows through), with the
                               copier's dropouts: small holes where the toner did not take
  app/site/img/crew/NAME.png   the four characters' heads (Art Base/CharImg), 160 px, in colour
  app/site/img/crew/NAME_big.png  their full bodies (Art Base/BigChars) as black ink, 700 px tall
  app/site/img/ui/NAME.png     the UI icons (Art Base/UI), 160 px
  app/site/img/wear.png        the wear laid over the flyer: folds, edge grime, stains, scuffs (multiply)
  app/site/edge.css            the torn edge of the sheet (a clip-path), made once so it never changes

Run: python3 app/tools/make_site_art.py   (Pillow). Seeded: the same files every time."""
import os
import random
from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ART = os.path.join(ROOT, "Art Base")
OUT = os.path.join(ROOT, "app", "site", "img")
INK = (23, 17, 31)
rng = random.Random(1999)


def noise(w, h, scale, seed):
    """smooth value noise 0..255 (a small random image blown up)"""
    r = random.Random(seed)
    small = Image.new("L", (max(2, w // scale), max(2, h // scale)))
    small.putdata([r.randrange(256) for _ in range(small.width * small.height)])
    return small.resize((w, h), Image.BICUBIC)


def title_ink():
    im = Image.open(os.path.join(ART, "WareHousePlanet_Title_blank.png")).convert("L")
    im = im.resize((1600, round(im.height * 1600 / im.width)), Image.LANCZOS)
    alpha = ImageChops.invert(im)                               # the black lines, as coverage
    holes = noise(im.width, im.height, 6, 7).point(lambda v: 0 if v > 228 else 255)
    holes = holes.filter(ImageFilter.GaussianBlur(1.2)).point(lambda v: 255 if v > 128 else 60)
    alpha = ImageChops.multiply(alpha, holes)
    out = Image.new("RGBA", im.size, INK + (0,))
    out.putalpha(alpha)
    out.save(os.path.join(OUT, "title_ink.png"), optimize=True)


def big_ink(src, dst, h=700, seed=11):
    """a full-body character (Art Base/BigChars, line art on transparency) as black ink with the copier's dropouts"""
    im = Image.open(src).convert("RGBA")
    im = im.resize((round(im.width * h / im.height), h), Image.LANCZOS)
    dark = ImageChops.invert(im.convert("L"))
    alpha = ImageChops.multiply(im.getchannel("A"), dark.point(lambda v: min(255, v * 2)))
    holes = noise(im.width, im.height, 5, seed).point(lambda v: 0 if v > 228 else 255)
    holes = holes.filter(ImageFilter.GaussianBlur(1)).point(lambda v: 255 if v > 128 else 60)
    out = Image.new("RGBA", im.size, INK + (0,))
    out.putalpha(ImageChops.multiply(alpha, holes))
    out.save(dst, optimize=True)


def resized(src, dst, size):
    im = Image.open(src).convert("RGBA")
    im.thumbnail((size, size), Image.LANCZOS)
    im.save(dst, optimize=True)


def wear(w=1000, h=1500):
    """grime at the edges, two folds (a crease: a dark line beside a light one), coffee rings, scuffs"""
    im = Image.new("RGBA", (w, h), (255, 255, 255, 0))
    d = ImageDraw.Draw(im)
    edge = Image.new("L", (w, h), 0)
    ImageDraw.Draw(edge).rectangle((0, 0, w, h), outline=150, width=34)
    edge = ImageChops.multiply(edge.filter(ImageFilter.GaussianBlur(28)), noise(w, h, 40, 3).point(lambda v: 120 + v // 2))
    im.paste((60, 40, 30, 255), (0, 0), edge.point(lambda v: v * 0.55))
    for (x0, y0, x1, y1) in ((w * .5, 0, w * .52, h), (0, h * .34, w, h * .325), (0, h * .67, w, h * .675)):
        d.line((x0 - 2, y0, x1 - 2, y1), fill=(40, 25, 50, 70), width=3)
        d.line((x0 + 2, y0, x1 + 2, y1), fill=(255, 255, 255, 90), width=3)
    for _ in range(3):                                           # rings where a cup stood
        cx, cy, r = rng.uniform(.1, .9) * w, rng.uniform(.1, .9) * h, rng.uniform(40, 80)
        ring = Image.new("L", (w, h), 0)
        ImageDraw.Draw(ring).ellipse((cx - r, cy - r * .92, cx + r, cy + r * .92), outline=90, width=6)
        ring = ring.filter(ImageFilter.GaussianBlur(2))
        im.paste((120, 80, 30, 255), (0, 0), ring.point(lambda v: v * .5))
    for _ in range(40):                                          # scuffs
        x, y = rng.uniform(0, w), rng.uniform(0, h)
        a = rng.uniform(-.4, .4)
        L = rng.uniform(20, 120)
        d.line((x, y, x + L, y + L * a), fill=(255, 255, 255, rng.randrange(40, 110)), width=1)
    im.save(os.path.join(OUT, "wear.png"), optimize=True)


def edge_css():
    """a torn outline: small random bites along each side, as a CSS polygon in percent"""
    pts = []
    def side(n, f):
        for i in range(n):
            t = i / n
            pts.append(f(t, rng.uniform(0, .9) if rng.random() < .7 else rng.uniform(.9, 1.8)))
    side(40, lambda t, j: (t * 100, j * .6))                     # top
    side(60, lambda t, j: (100 - j, t * 100))                    # right
    side(40, lambda t, j: (100 - t * 100, 100 - j * .6))         # bottom
    side(60, lambda t, j: (j, 100 - t * 100))                    # left
    poly = ", ".join(f"{x:.2f}% {y:.2f}%" for x, y in pts)
    with open(os.path.join(ROOT, "app", "site", "edge.css"), "w", encoding="utf-8") as f:
        f.write("/* the sheet's torn edge (app/tools/make_site_art.py) */\n.sheet { clip-path: polygon(" + poly + "); }\n")


if __name__ == "__main__":
    for sub in ("crew", "ui"):
        os.makedirs(os.path.join(OUT, sub), exist_ok=True)
    title_ink()
    for i, name in enumerate(("bass", "bimbam", "dilly", "djzaz")):
        resized(os.path.join(ART, "CharImg", f"WareHousePlanet_Char{i + 1}.png"), os.path.join(OUT, "crew", name + ".png"), 160)
        big_ink(os.path.join(ART, "BigChars", f"Web_char{i + 1}.png"), os.path.join(OUT, "crew", name + "_big.png"), seed=11 + i)
    for name in ("Continue", "HandDrawn", "Music", "Return"):
        resized(os.path.join(ART, "UI", f"WareHousePlanet_{name}.png"), os.path.join(OUT, "ui", name.lower() + ".png"), 160)
    wear()
    print("site art: app/site/img (title_ink, crew/, ui/, wear), app/site/edge.css")
