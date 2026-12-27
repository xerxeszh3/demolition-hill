# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the paint jobs that come with the game: Core/src/paint_jobs.inc, in
the same recipes that mods use (unreal/MODDING.md).

    python paint_jobs.py ../Source/DemolitionHill/Core/src/paint_jobs.inc
"""
import json
import math
import random
import sys

CREAM, BLACK, RED, GOLD, BLUE = "#f1ece0", "#141414", "#b0211a", "#efb021", "#1d4490"


def part(what, on="sides", **more):
    return dict({"is": what, "on": on}, **more)


def box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


def number(on, at, height, color=CREAM, edge=BLACK):
    return part("number", on, at=at, height=height, color=color, edge=edge)


def tidy(points):
    return [[round(x, 3), round(y, 3)] for x, y in points]


def twin_stripes():
    return [part("shape", "top", points=box(0.07, 0, 0.33, 5.4), color=CREAM, mirror=True), part("shape", "top", points=box(0.38, 0, 0.42, 5.4), color=CREAM, mirror=True),
            part("shape", points=box(0.0, 0.55, 5.4, 0.62), color=CREAM), number("sides", [2.72, 0.88], 0.38), number("top", [0, 3.05], 0.62, BLACK, CREAM)]


def hot_rod():
    """Tongues of fire from the nose back, one colour inside the other."""
    def tongues(grow):
        points = [(0, 0.08 - grow * 0.03)]
        for tip, low, high in ((1.7, 0.10, 0.26), (3.0, 0.28, 0.44), (2.2, 0.46, 0.58), (3.6, 0.60, 0.72), (1.5, 0.74, 0.88)):
            middle, tip = (low + high) / 2, tip + grow
            points += [(tip * 0.45, low - grow * 0.06), (tip * 0.78, middle - 0.035), (tip, middle + 0.03), (tip * 0.72, middle + 0.045 + grow * 0.02), (tip * 0.36, high + grow * 0.06)]
        return tidy([(x, 0.4 + y * 0.85) for x, y in points + [(0, 0.95 + grow * 0.05)]])

    def lid(grow):
        side = [(1.05, 0), (0.95, 0.95 + grow), (0.72, 0.62), (0.52, 1.5 + grow), (0.34, 0.75), (0.13, 1.8 + grow), (0, 0.9)]
        return tidy(side + [(-x, y) for x, y in reversed(side[:-1])])
    out = []
    for grow, color in ((0.28, RED), (0.12, "#e2571c"), (0.0, GOLD)):
        out += [part("shape", points=tongues(grow), color=color), part("shape", "top", points=lid(grow), color=color)]
    return out


def big_number():
    out = []
    for on, at, radius in (("sides", [2.72, 0.83], 0.32), ("top", [0, 3.0], 0.6)):
        out += [part("disc", on, at=at, radius=radius, color=BLACK), part("disc", on, at=at, radius=radius - 0.03, color=CREAM), part("number", on, at=at, height=radius, color=BLACK)]
    return out


def cab():
    return [part("shape", points=box(0, 0.76, 5.4, 1.06), color=BLACK), part("checks", **{"from": [0, 0.79], "to": [5.4, 1.03], "step": 0.12}, color=GOLD),
            part("text", say="NO CHANGE GIVEN", at=[2.72, 0.65], height=0.12, color=BLACK, edge=GOLD, font="narrow"),
            part("shape", "top", points=box(-0.75, 2.85, 0.75, 3.35), color=GOLD), part("text", "top", say="TAXI", at=[0, 3.1], height=0.3, color=BLACK)]


def tiger():
    dice, out = random.Random(5), []
    x = 0.25
    while x < 5.2:
        lean, wide = dice.uniform(-0.12, 0.2), dice.uniform(0.07, 0.13)
        low, bend = dice.uniform(0.12, 0.4), dice.uniform(-0.12, 0.12)
        out.append(part("shape", points=tidy([(x, 1.75), (x + bend, (1.75 + low) / 2 + 0.1), (x + lean, low), (x + bend + wide, (1.75 + low) / 2), (x + wide * 1.5, 1.75)]), color=BLACK))
        x += dice.uniform(0.27, 0.42)
    y = 0.3
    while y < 5.2:
        reach, wide = dice.uniform(0.1, 0.35), dice.uniform(0.08, 0.14)
        out.append(part("shape", "top", points=tidy([(1.05, y), (0.65, y + 0.08), (reach, y + dice.uniform(-0.1, 0.16)), (0.65, y + 0.08 + wide), (1.05, y + wide * 1.5)]), color=BLACK, mirror=True))
        y += dice.uniform(0.3, 0.46)
    return out


def camouflage():
    dice, out = random.Random(11), [part("shape", points=box(0, -0.1, 5.4, 1.8), color="#5b5f3a"), part("shape", "top", points=box(-1.1, -0.1, 1.1, 5.5), color="#5b5f3a")]
    for color in ("#343a24", "#8a7a52", "#1f2118"):
        for on, wide, tall, count in (("sides", 5.4, 1.7, 13), ("top", 2.0, 5.4, 12)):
            for _ in range(count):
                x, y = dice.uniform(0, wide) - (1.0 if on == "top" else 0), dice.uniform(0, tall)
                long, high = dice.uniform(0.25, 0.55), dice.uniform(0.1, 0.2)
                if on == "top":
                    long, high = high * 1.5, long
                out.append(part("shape", on, points=tidy([(x + math.cos(i * math.pi / 5) * long * dice.uniform(0.6, 1.1), y + math.sin(i * math.pi / 5) * high * dice.uniform(0.6, 1.1)) for i in range(10)]), color=color))
    return out


def candy_cane():
    out = [part("shape", points=box(0, -0.1, 5.4, 1.8), color=CREAM), part("shape", "top", points=box(-1.1, -0.1, 1.1, 5.5), color=CREAM)]
    for i in range(-3, 10):
        x = i * 0.62
        out.append(part("shape", points=tidy([(x, -0.1), (x + 0.3, -0.1), (x + 1.5, 1.8), (x + 1.2, 1.8)]), color=RED))
        out.append(part("shape", "top", points=tidy([(-1.1, x), (-1.1, x + 0.3), (1.1, x + 1.4), (1.1, x + 1.1)]), color=RED))
    return out


def polka_dots():
    out = []
    for row in range(4):
        out += [part("disc", at=[round(0.3 + i * 0.5 + row % 2 * 0.25, 2), round(0.12 + row * 0.4, 2)], radius=0.11, color=CREAM) for i in range(10)]
    for row in range(10):
        out += [part("disc", "top", at=[round(-0.8 + i * 0.5 + row % 2 * 0.25, 2), round(0.35 + row * 0.52, 2)], radius=0.12, color=CREAM) for i in range(4 - row % 2)]
    return out


def hauling():
    return [part("shape", points=box(1.35, 0.5, 4.05, 1.14), color=CREAM), part("line", points=box(1.4, 0.54, 4.0, 1.10) + [[1.4, 0.54]], width=0.02, color=RED),
            part("text", say="HANK'S HAULING", at=[2.7, 0.94], height=0.17, color=RED), part("text", say="IF IT FITS, IT BREAKS", at=[2.7, 0.73], height=0.10, color=BLUE, font="narrow"),
            part("text", say="est. last Tuesday", at=[2.7, 0.61], height=0.065, color=BLACK, font="narrow"), number("sides", [4.72, 0.92], 0.26),
            part("text", "top", say="HANK'S", at=[0, 0.85], height=0.24, color=CREAM, edge=RED), number("top", [0, 3.05], 0.6)]


def sunset():
    out = []
    for i, color in enumerate(("#3b1d52", "#7a2560", "#c2384f", "#ea6a32", "#f6ad3c")):
        y = 0.98 - i * 0.17
        out.append(part("shape", points=[[0, y - 0.17], [2.2, y - 0.25], [5.4, y - 0.11], [5.4, y + 0.07], [2.2, y - 0.07], [0, y + 0.01]], color=color))
        out.append(part("shape", "top", points=box(-1.05, 0.2 + i * 0.28, 1.05, 0.49 + i * 0.28), color=color))
    return out + [part("disc", "top", at=[0, 3.05], radius=0.42, color="#f6ad3c"), part("number", "top", at=[0, 3.05], height=0.4, color="#3b1d52")]


JOBS = [
    ("twin-stripes", "Twin stripes", "Two up the middle. Everybody knows they add ten horsepower.", 60, twin_stripes),
    ("hot-rod", "Hot rod", "Fire where you'd want it, for once.", 120, hot_rod),
    ("big-number", "Big number", "So the ambulance knows whom to ask for.", 50, big_number),
    ("cab", "Cab", "The meter's still running. Nothing else is.", 75, cab),
    ("tiger", "Tiger", "Rust-proof, if you count the stripes.", 95, tiger),
    ("camouflage", "Camouflage", "If they can't see you they can't hit you. In theory.", 90, camouflage),
    ("candy-cane", "Candy cane", "For the snow, or any day you'd like to be aimed at.", 85, candy_cane),
    ("polka-dots", "Polka dots", "Easier to count what's left of the car.", 70, polka_dots),
    ("hanks-hauling", "Hank's Hauling", "He'd like it back when you're done.", 40, hauling),
    ("sunset", "Sunset", "The last thing it'll ride off into.", 80, sunset),
]


def main():
    with open(sys.argv[1], "w", newline="\n") as to:
        to.write("// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by unreal/Scripts/paint_jobs.py: {id, recipe}.\n")
        for key, name, about, price, make in JOBS:
            text = json.dumps({"name": name, "about": about, "price": price, "parts": make()}, separators=(",", ":"))
            assert ')"' not in text and len(text) < 32768
            # No compiler here takes more than 16 KB in one piece.
            pieces = [text[i:i + 8000] for i in range(0, len(text), 8000)]
            to.write('{"%s", %s},\n' % (key, "\n".join('R"(%s)"' % each for each in pieces)))


main()
