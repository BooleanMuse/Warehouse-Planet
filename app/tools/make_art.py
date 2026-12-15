#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""WAREHOUSE PLANET's built-in art: the four characters and the title (the artist's pixel art in Art Base/) and the
RAVE font, written as

  app/art/NAME.png        each character, 64 x 64, indexed: open it in Aseprite
  app/art/NAME.wsp        the same in WSP, the firmware's sprite format (below): what a computer sends over USB
  app/art/rave_font.png   the font's glyphs, a row of 6 x 8 cells
  app/gen/art_builtin.h   all of it as C arrays, compiled in as the defaults

WSP v1 (little-endian):
  0   "WSP1"
  4   u8 w, u8 h (<= 64 each, w even), u8 frames, u8 tags
  8   u16 palette[16]  RGB565; index 0 is transparent
  40  tags[tags]: char name[8] (NUL-padded), u8 from, u8 to, u8 ms_per_frame / 10, u8 flags (0)
  ..  frames[frames]: w * h / 2 bytes, 4 bits a pixel, the left pixel in the high nibble, rows top to bottom
The firmware looks a tag up by name: idle, blink, hit, scream, sleep (a missing one falls back to idle); palette
index 3 is the fill, its tone moved by the sound.

Run: python3 app/tools/make_art.py   (Pillow)
"""
import struct
from pathlib import Path
from PIL import Image, ImageDraw

APP = Path(__file__).resolve().parents[1]
ART = APP / "art"
GEN = APP / "gen"
S = 32

# ------------------------------------------------------------------------------------------- the characters ---
# WAREHOUSE PLANET's four, as the artist drew them in pixels (Art Base/WareHousePlanet_Char1-4.png): an outline and
# one fill, centred on 64 x 64, one frame. Palette: 0 clear, 1 the outline, 3 the fill (MAIN: the firmware shifts
# its tone with the track's sound; a custom WSP's index 3 does the same).
BASE = APP.parent / "Art Base"
CHARS = [("bass", 1), ("bimbam", 2), ("dilly", 3), ("djzaz", 4)]
S = 64
T, OL, MAIN = 0, 1, 3
TAGS = [("idle", 0, 0, 40)]


def rgb565(c):
    r, g, b = c[:3]
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def load_char(n):
    """the drawing: its pixels as palette indexes on 64 x 64, and its palette"""
    im = Image.open(BASE / f"WareHousePlanet_Char{n}.png").convert("RGBA")
    im = im.crop(im.getbbox())
    if im.width > S or im.height > S:
        raise SystemExit(f"Char{n} is {im.width} x {im.height}: at most {S} x {S}")
    pal = [(0, 0, 0)] * 16
    pal[OL] = (0, 0, 0)
    pal[2] = (255, 255, 255)
    fills = {}
    for c in im.getdata():
        if c[3] >= 128 and sum(c[:3]) > 60:
            fills[c[:3]] = fills.get(c[:3], 0) + 1
    extra = sorted(fills, key=fills.get, reverse=True)           # the commonest is the fill; any more go to 4..15
    idx = {}
    for k, c in enumerate(extra[:13]):
        slot = MAIN if k == 0 else 3 + k
        pal[slot] = c
        idx[c] = slot
    out = Image.new("P", (S, S), T)
    ox, oy = (S - im.width) // 2, (S - im.height) // 2
    for y in range(im.height):
        for x in range(im.width):
            c = im.getpixel((x, y))
            if c[3] < 128:
                continue
            out.putpixel((ox + x, oy + y), idx.get(c[:3], OL) if sum(c[:3]) > 60 else OL)
    return out, pal


def load_title(w=240):
    """the title (Art Base/WareHousePlanet_Title.png), cut to the screen's width: 4 bits a pixel, its own palette"""
    im = Image.open(BASE / "WareHousePlanet_Title.png").convert("RGBA")
    im = im.crop(im.getbbox())
    if im.width > w:
        x0 = (im.width - w) // 2
        im = im.crop((x0, 0, x0 + w, im.height))
    cols = [(0, 0, 0)]
    for c in im.getdata():
        if c[3] >= 128 and c[:3] not in cols and len(cols) < 16:
            cols.append(c[:3])
    px = []
    for c in im.getdata():
        px.append(0 if c[3] < 128 else cols.index(c[:3]) if c[:3] in cols else 1)
    if im.width & 1:
        raise SystemExit("the title's width must be even")
    data = bytes((px[i] << 4) | px[i + 1] for i in range(0, len(px), 2))
    return im.width, im.height, cols + [(0, 0, 0)] * (16 - len(cols)), data


def wsp(frames, pal):
    out = bytearray(b"WSP1")
    out += bytes([S, S, len(frames), len(TAGS)])
    out += b"".join(struct.pack("<H", rgb565(c)) for c in pal)
    for name, a, b, ms10 in TAGS:
        out += name.encode().ljust(8, b"\0") + bytes([a, b, ms10, 0])
    for im in frames:
        px = list(im.getdata())
        for i in range(0, len(px), 2):
            out.append((px[i] & 15) << 4 | (px[i + 1] & 15))
    return bytes(out)


# ------------------------------------------------------------------------------------------------- the font ---
# RAVE: 5 x 7 capitals with cut corners and a kick at the foot; drawn slanted, outlined and shadowed by the firmware
GLYPHS = {
    "A": ["..##.", ".#..#", "#...#", "#####", "#...#", "#...#", "#..##"],
    "B": ["####.", "#...#", "#..#.", "####.", "#...#", "#...#", "####."],
    "C": [".####", "#....", "#....", "#....", "#....", "#....", ".####"],
    "D": ["###..", "#..#.", "#...#", "#...#", "#...#", "#..#.", "###.."],
    "E": [".####", "#....", "#....", "####.", "#....", "#....", ".####"],
    "F": [".####", "#....", "#....", "####.", "#....", "#....", "#...."],
    "G": [".####", "#....", "#....", "#.###", "#...#", "#...#", ".###."],
    "H": ["#...#", "#...#", "#...#", "#####", "#...#", "#...#", "#..##"],
    "I": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "#####"],
    "J": ["..###", "....#", "....#", "....#", "#...#", "#...#", ".###."],
    "K": ["#...#", "#..#.", "#.#..", "##...", "#.#..", "#..#.", "#...#"],
    "L": ["#....", "#....", "#....", "#....", "#....", "#....", "#####"],
    "M": ["#...#", "##.##", "#.#.#", "#.#.#", "#...#", "#...#", "#..##"],
    "N": ["#...#", "##..#", "#.#.#", "#.#.#", "#..##", "#...#", "#...#"],
    "O": [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "P": ["####.", "#...#", "#...#", "####.", "#....", "#....", "#...."],
    "Q": [".###.", "#...#", "#...#", "#...#", "#.#.#", "#..#.", ".##.#"],
    "R": ["####.", "#...#", "#...#", "####.", "#.#..", "#..#.", "#...#"],
    "S": [".####", "#....", "#....", ".###.", "....#", "....#", "####."],
    "T": ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..##."],
    "U": ["#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
    "V": ["#...#", "#...#", "#...#", "#...#", ".#.#.", ".#.#.", "..#.."],
    "W": ["#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#"],
    "X": ["#...#", ".#.#.", "..#..", "..#..", "..#..", ".#.#.", "#...#"],
    "Y": ["#...#", "#...#", ".#.#.", "..#..", "..#..", "..#..", ".##.."],
    "Z": ["#####", "...#.", "..#..", ".#...", "#....", "#....", "#####"],
    "0": [".###.", "#..##", "#.#.#", "#.#.#", "##..#", "#...#", ".###."],
    "1": ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
    "2": ["####.", "....#", "....#", ".###.", "#....", "#....", "#####"],
    "3": ["####.", "....#", "....#", ".###.", "....#", "....#", "####."],
    "4": ["#..#.", "#..#.", "#..#.", "#####", "...#.", "...#.", "...#."],
    "5": ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
    "6": [".###.", "#....", "#....", "####.", "#...#", "#...#", ".###."],
    "7": ["#####", "....#", "...#.", "..#..", "..#..", "..#..", "..#.."],
    "8": [".###.", "#...#", "#...#", ".###.", "#...#", "#...#", ".###."],
    "9": [".###.", "#...#", "#...#", ".####", "....#", "....#", ".###."],
    " ": [".....", ".....", ".....", ".....", ".....", ".....", "....."],
    "-": [".....", ".....", ".....", "####.", ".....", ".....", "....."],
    "+": [".....", "..#..", "..#..", "#####", "..#..", "..#..", "....."],
    ".": [".....", ".....", ".....", ".....", ".....", ".....", "..#.."],
    "!": ["..#..", "..#..", "..#..", "..#..", "..#..", ".....", "..#.."],
    "?": [".###.", "#...#", "....#", "..##.", "..#..", ".....", "..#.."],
    "&": [".##..", "#..#.", ".##..", ".#.#.", "#..##", "#..#.", ".##.#"],
    "%": ["##..#", "##.#.", "...#.", "..#..", ".#...", ".#.##", "#..##"],
    "/": ["....#", "...#.", "...#.", "..#..", ".#...", ".#...", "#...."],
    "'": ["..#..", "..#..", ".....", ".....", ".....", ".....", "....."],
}


def font_tables():
    rows = []
    for code in range(32, 96):           # ' ' .. '_': lower case is drawn as upper case
        g = GLYPHS.get(chr(code), GLYPHS["?"] if chr(code).isalpha() else None)
        if g is None:
            g = GLYPHS[" "]
        rows.append([sum(1 << (4 - i) for i, ch in enumerate(r) if ch == "#") for r in g])
    return rows


def font_png(path):
    keys = list(GLYPHS)
    im = Image.new("P", (6 * len(keys), 8), 0)
    im.putpalette([0, 0, 0, 255, 255, 255] + [0] * 762)
    for n, k in enumerate(keys):
        for y, r in enumerate(GLYPHS[k]):
            for x, ch in enumerate(r):
                if ch == "#":
                    im.putpixel((n * 6 + x, y), 1)
    im.save(path)


# ------------------------------------------------------------------------------------------------- write ---
def c_array(name, data):
    lines = [f"static const uint8_t {name}[{len(data)}] = {{"]
    for i in range(0, len(data), 24):
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in data[i:i + 24]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main():
    ART.mkdir(exist_ok=True)
    GEN.mkdir(exist_ok=True)
    out = ["/* SPDX-License-Identifier: MPL-2.0", " * Generated by app/tools/make_art.py: do not edit. */",
           "#pragma once", "#include <stdint.h>", ""]
    names = []
    for name, n in CHARS:
        face, pal = load_char(n)
        flat = [v for c in pal for v in c]
        face.putpalette(flat + [0] * (768 - len(flat)))
        face.save(ART / f"{name}.png", transparency=0)
        face.resize((S * 4, S * 4), Image.NEAREST).save(ART / f"{name}_x4.png", transparency=0)
        data = wsp([face], pal)
        (ART / f"{name}.wsp").write_bytes(data)
        out.append(c_array(f"WSP_{name.upper()}", data))
        names.append(f"WSP_{name.upper()}")
        print(f"{name}: {len(data)} B")
    out.append("static const uint8_t *const MASCOT_BUILTIN[4] = {" + ", ".join(names) + "};")
    out.append("static const char *const MASCOT_NAME[4] = {" + ", ".join(f'"{n.upper()}"' for n, _ in CHARS) + "};")
    tw, th, tpal, tdata = load_title()
    out.append(f"#define TITLE_W {tw}")
    out.append(f"#define TITLE_H {th}")
    out.append("static const uint16_t TITLE_PAL[16] = {" + ", ".join(f"0x{rgb565(c):04X}" for c in tpal) + "};")
    out.append(c_array("TITLE_PX", tdata))
    print(f"title: {tw} x {th}, {len(tdata)} B")
    out.append("")
    rows = font_tables()
    out.append("/* RAVE: 5 x 7, ASCII 32..95, a row a byte (bit 4 the left pixel) */")
    out.append("static const uint8_t RAVE_FONT[64][7] = {")
    for r in rows:
        out.append("    {" + ", ".join(f"0x{v:02X}" for v in r) + "},")
    out.append("};")
    (GEN / "art_builtin.h").write_text("\n".join(out) + "\n", newline="\n")
    font_png(ART / "rave_font.png")
    print("gen/art_builtin.h written")


if __name__ == "__main__":
    main()
