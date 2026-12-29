# SPDX-License-Identifier: GPL-3.0-or-later
"""Paints the advertisements on the track's walls: Art/boards.jpg, two across and
four down. None of these firms exist. The letters are those of the paint jobs
(Core/src/letters.inc). Needs numpy and Pillow.

    python paint_boards.py
"""
import os
import re

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
WIDE, HIGH = 1024, 256
FINER = 2  # drawn larger first, for smooth edges
SLAB, PLAIN = 0, 1

CREAM, INK, RED, BLUE, GREEN, YELLOW = (226, 216, 192), (30, 29, 31), (150, 32, 26), (30, 62, 112), (32, 78, 50), (222, 168, 44)
# Behind, letters, the line under them, and what stands in both.
BOARDS = [
    (CREAM, RED, INK, "BODINE & SONS", "SCRAP METAL  -  WE PAY CASH"),
    (BLUE, CREAM, YELLOW, "HOLLER TIRE", "NEW  -  USED  -  ROUND"),
    (YELLOW, INK, RED, "BIG DOT'S DINER", "PIE ALL DAY  -  ROUTE 9"),
    (GREEN, CREAM, YELLOW, "PLUMLEY FEED", "SEED  -  FENCE  -  TWINE"),
    (RED, CREAM, CREAM, "KNUCKLE AUTO", "RADIATORS WHILE YOU WAIT"),
    (CREAM, BLUE, RED, "TWIN CREEK BANK", "HERE SINCE THE FLOOD"),
    (INK, YELLOW, CREAM, "GRUBER TOWING", "DAY AND NIGHT"),
    (CREAM, GREEN, INK, "OLD MILL LUMBER", "BOARDS  -  POSTS  -  NAILS"),
]


def letters():
    """For both fonts: each letter's width and loops of corners."""
    with open(os.path.join(HERE, "..", "Source", "DemolitionHill", "Core", "src", "letters.inc"), encoding="utf-8") as f:
        text = re.sub(r"//.*", "", f.read())
    numbers = [int(n) for n in re.findall(r"-?\d+", text)]
    fonts, at = [], 0
    for _ in range(2):
        font = []
        for _ in range(95):
            width, count = numbers[at:at + 2]
            at += 2
            loops = []
            for _ in range(count):
                corners = numbers[at]
                loops.append(np.array(numbers[at + 1:at + 1 + 2 * corners], float).reshape(-1, 2))
                at += 1 + 2 * corners
            font.append((width, loops))
        fonts.append(font)
    if at != len(numbers):
        raise SystemExit("letters.inc isn't laid out as expected")
    return fonts


def write(board, font, text, colour, middle, base, tall, most):
    """Centred, `tall` pixels high unless it would be wider than `most`."""
    glyphs = [font[ord(c) - 32] for c in text]
    width = sum(g[0] for g in glyphs)
    size = min(tall / 1000.0, most / width)
    x = middle - width * size / 2
    ink = np.zeros((board.height, board.width), bool)
    for wide, loops in glyphs:
        for loop in loops:
            one = Image.new("1", board.size)
            ImageDraw.Draw(one).polygon([(x + px * size, base - py * size) for px, py in loop], fill=1)
            ink ^= np.asarray(one)  # a hole is a loop within a loop
        x += wide * size
    board.paste(colour, mask=Image.fromarray(ink))


def main():
    fonts = letters()
    rng = np.random.default_rng(9)
    sheet = Image.new("RGB", (WIDE * 2, HIGH * 4))
    for i, (behind, front, trim, name, line) in enumerate(BOARDS):
        w, h = WIDE * FINER, HIGH * FINER
        board = Image.new("RGB", (w, h), behind)
        ImageDraw.Draw(board).rectangle([h * 0.045, h * 0.045, w - h * 0.045, h - h * 0.045], outline=trim, width=int(h * 0.022))
        write(board, fonts[SLAB], name, front, w / 2, h * 0.6, h * 0.42, w * 0.9)
        write(board, fonts[PLAIN], line, trim, w / 2, h * 0.86, h * 0.16, w * 0.86)
        picture = np.asarray(board.resize((WIDE, HIGH), Image.LANCZOS), float)
        # Years of sun, and a brush that didn't cover evenly.
        blotch = Image.fromarray(rng.integers(0, 255, (HIGH // 32, WIDE // 32), np.uint8)).resize((WIDE, HIGH), Image.BICUBIC).filter(ImageFilter.GaussianBlur(6))
        brush = np.repeat(rng.normal(size=(HIGH, 1)), WIDE, 1) * 1.6
        picture = picture * (0.9 + 0.12 * np.asarray(blotch, float)[..., None] / 255.0) + brush[..., None]
        sheet.paste(Image.fromarray(np.clip(picture, 0, 255).astype(np.uint8)), (i % 2 * WIDE, i // 2 * HIGH))
    sheet.save(os.path.join(HERE, "..", "Art", "boards.jpg"), quality=88)


if __name__ == "__main__":
    main()
