# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the outlines of the letters that paint jobs are lettered with, as
numbers: Core/src/letters.inc. Fonts: Alfa Slab One and Barlow Condensed Bold
(SIL Open Font License 1.1), as in Jim Smith's game. Needs fonttools and brotli.

    npm pack @fontsource/alfa-slab-one @fontsource/barlow-condensed
    python letters.py letters.inc alfa-slab-one-latin-400-normal.woff2 barlow-condensed-latin-700-normal.woff2
"""
import sys

from fontTools.pens.recordingPen import DecomposingRecordingPen
from fontTools.ttLib import TTFont

STEPS = 5  # straight ones for each curve


def outline(font, letter):
    names, glyphs = font.getBestCmap(), font.getGlyphSet()
    glyph = glyphs[names[letter]]
    pen = DecomposingRecordingPen(glyphs)
    glyph.draw(pen)
    loops = []
    for what, points in pen.value:
        if what == "moveTo":
            loops.append([points[0]])
        elif what == "lineTo":
            loops[-1].append(points[0])
        elif what == "qCurveTo":
            controls, end = list(points[:-1]), points[-1]
            while controls:
                c = controls.pop(0)
                to = ((c[0] + controls[0][0]) / 2, (c[1] + controls[0][1]) / 2) if controls else end
                a = loops[-1][-1]
                for i in range(1, STEPS + 1):
                    t = i / STEPS
                    loops[-1].append(tuple((1 - t) ** 2 * a[k] + 2 * t * (1 - t) * c[k] + t * t * to[k] for k in (0, 1)))
        elif what == "curveTo":
            c, d, to = points
            a = loops[-1][-1]
            for i in range(1, STEPS + 1):
                t = i / STEPS
                loops[-1].append(tuple((1 - t) ** 3 * a[k] + 3 * t * (1 - t) ** 2 * c[k] + 3 * t * t * (1 - t) * d[k] + t ** 3 * to[k] for k in (0, 1)))
    return loops, glyph.width


def main():
    out = ["// SPDX-License-Identifier: OFL-1.1",
           "// Written by unreal/Scripts/letters.py from Alfa Slab One (Copyright 2016 The Alfa Slab One",
           "// Project Authors) and Barlow Condensed Bold (Copyright 2017 The Barlow Project Authors),",
           "// SIL Open Font License 1.1. For each font the printable ASCII letters from the space on: how wide",
           "// it is, how many loops, then each loop's number of corners and the corners. A capital is 1000 tall."]
    for path in sys.argv[2:]:
        font = TTFont(path)
        scale = 1000.0 / font["OS/2"].sCapHeight
        row = []
        for letter in range(32, 127):
            loops, width = outline(font, letter)
            row += [round(width * scale), len(loops)]
            for loop in loops:
                tidy = []
                for x, y in loop:
                    p = (round(x * scale), round(y * scale))
                    if not tidy or tidy[-1] != p:
                        tidy.append(p)
                if len(tidy) > 1 and tidy[0] == tidy[-1]:
                    tidy.pop()
                row.append(len(tidy))
                for p in tidy:
                    row += p
        out.append("{")
        for i in range(0, len(row), 24):
            out.append(",".join(map(str, row[i:i + 24])) + ",")
        out.append("},")
    with open(sys.argv[1], "w", newline="\n") as to:
        to.write("\n".join(out) + "\n")


main()
