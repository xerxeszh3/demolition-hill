# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the accessories that come with the game: Core/src/gear.inc, in the
same recipes that mods use (unreal/MODDING.md).

    python gear.py ../Source/DemolitionHill/Core/src/gear.inc
"""
import json
import math
import sys

CREAM, BLACK, RED, GOLD, STEEL, WOOD, RUBBER = "#f1ece0", "#141414", "#b0211a", "#efb021", "#6d7073", "#8a6238", "#1b1b1b"


def part(what, look=None, **more):
    return dict({"is": what}, **({"look": look} if look else {}), **more)


def box(at, size, color, look=None, **more):
    return part("box", look, at=at, size=size, color=color, **more)


def spots(points):
    return [[round(v, 3) for v in p] for p in points]


def taxi_sign():
    out = [box([0, 0.03, 0], [0.9, 0.04, 0.24], BLACK), box([0, 0.17, 0], [0.82, 0.24, 0.16], "#f7d774", "lamp", glow=0.35)]
    for turn, z in ((0, 0.088), (180, -0.088)):
        out.append(part("text", say="TAXI", height=0.17, at=[0, 0.17, z], turn=[0, turn, 0], color=BLACK))
    return out + [part("cylinder", "chrome", radius=0.025, height=0.06, at=[0.36, 0.0, 0.06], mirror=True), part("cylinder", "chrome", radius=0.025, height=0.06, at=[0.36, 0.0, -0.06], mirror=True)]


def siren():
    out = [box([0, 0.05, 0], [1.2, 0.05, 0.3], BLACK), box([0.36, 0.13, 0], [0.44, 0.12, 0.24], "#1e4dff", "lamp", glow=0.25), box([-0.36, 0.13, 0], [0.44, 0.12, 0.24], "#ff2418", "lamp", glow=0.25)]
    out += [box([0, 0.13, 0], [0.24, 0.13, 0.26], STEEL, "chrome"), part("cylinder", "chrome", radius=0.05, top=0.11, height=0.16, at=[0, 0.14, -0.2], turn=[-90, 0, 0])]
    return out + [box([0.45, 0.012, 0], [0.05, 0.05, 0.34], STEEL, mirror=True)]


def number_board():
    lean = 14
    out = []
    for turn, z in ((0, 0.1), (180, -0.1)):
        way = 1 if turn == 0 else -1
        out.append(box([0, 0.36, z], [1.1, 0.62, 0.025], CREAM, turn=[-lean * way, 0, 0]))
        out.append(part("text", say="{number}", height=0.46, at=[0, 0.36, round(z + 0.018 * way, 3)], turn=[-lean, turn, 0], color=RED))
    out += [part("pipe", radius=0.016, points=spots([(0.48, 0, 0.3), (0.48, 0.65, 0.03)]), color=STEEL, mirror=True), part("pipe", radius=0.016, points=spots([(0.48, 0, -0.3), (0.48, 0.65, -0.03)]), color=STEEL, mirror=True)]
    return out


def shark_fin():
    out = [part("plate", "paint", points=spots([(0, -0.03, -0.5), (0, 0.22, -0.28), (0, 0.5, 0.06), (0, 0.62, 0.38), (0, 0.4, 0.33), (0, 0.2, 0.36), (0, -0.03, 0.5)]), thick=0.05)]
    return out + [box([0, 0.0, 0], [0.12, 0.03, 1.06], BLACK)]


def scoop():
    out = [box([0, 0.11, 0.1], [0.62, 0.2, 0.7], "#ffffff", "paint"), box([0, 0.12, -0.27], [0.56, 0.15, 0.06], BLACK)]
    out += [part("plate", "paint", points=spots([(-0.31, 0.21, 0.45), (0.31, 0.21, 0.45), (0.34, 0.0, 0.68), (-0.34, 0.0, 0.68)]), thick=0.02)]
    for i in range(3):
        out.append(part("cylinder", "chrome", radius=0.045, height=0.035, at=[round(-0.18 + 0.18 * i, 2), 0.12, -0.305], turn=[90, 0, 0]))
    return out + [part("cylinder", "chrome", radius=0.012, height=0.02, at=[0.26, 0.215, round(-0.15 + 0.2 * i, 2)], mirror=True) for i in range(3)]


def zoomies():
    """Eight pipes out of the bonnet, each its own way."""
    out = [box([0.24, 0.02, 0.05], [0.09, 0.05, 0.86], BLACK, mirror=True)]
    for i in range(4):
        z = -0.28 + i * 0.2
        out.append(part("pipe", "chrome", radius=0.032, mirror=True, points=spots([(0.24, 0.0, z), (0.25, 0.13, z), (0.31, 0.22, z + 0.02), (0.42, 0.30, z + 0.06), (0.5, 0.42, z + 0.1)])))
    return out


def ironing_board():
    n, outline = 9, []
    for i in range(n):
        a = math.pi * i / (n - 1)
        outline.append((0.62 + 0.18 * math.sin(a), 0.4, -0.19 * math.cos(a)))
    outline += [(-0.55, 0.4, 0.19), (-0.72, 0.4, 0.11), (-0.8, 0.4, 0.0), (-0.72, 0.4, -0.11), (-0.55, 0.4, -0.19)]
    out = [part("plate", points=spots(outline), thick=0.035, color="#4f86a8")]
    out += [part("pipe", "chrome", radius=0.014, mirror=True, points=spots([(0.5, 0.0, 0.16), (0.1, 0.2, 0.0), (-0.45, 0.38, -0.12)]))]
    out += [box([0.45, 0.44, 0], [0.24, 0.03, 0.11], "#b9bcc0", "chrome"), box([0.44, 0.475, 0], [0.18, 0.05, 0.06], RED), part("pipe", radius=0.012, color=BLACK, points=spots([(0.37, 0.49, 0), (0.37, 0.545, 0), (0.51, 0.545, 0), (0.51, 0.49, 0)]))]
    return out


def windup_key():
    def ring(x):
        return spots([(x + 0.17 * math.cos(math.tau * i / 14), 0.62 + 0.17 * math.sin(math.tau * i / 14), 0) for i in range(15)])
    return [part("cylinder", "chrome", radius=0.09, height=0.05, at=[0, 0.02, 0], color=GOLD), part("cylinder", "chrome", radius=0.035, height=0.56, at=[0, 0.28, 0], color=GOLD),
            part("pipe", "chrome", radius=0.036, points=ring(0.2), color=GOLD, mirror=True), part("ball", "chrome", size=[0.12, 0.12, 0.09], at=[0, 0.6, 0], color=GOLD)]


def rocket():
    out = [part("cylinder", radius=0.15, height=0.95, at=[0, 0.28, 0], turn=[90, 0, 0], color=CREAM), part("cylinder", radius=0.15, top=0.0, height=0.34, at=[0, 0.28, -0.645], turn=[-90, 0, 0], color=RED),
           part("cylinder", radius=0.156, height=0.1, at=[0, 0.28, -0.3], turn=[90, 0, 0], color=RED), part("cylinder", "chrome", radius=0.15, top=0.09, height=0.14, at=[0, 0.28, 0.54], turn=[-90, 0, 0]),
           part("ball", "lamp", size=[0.17, 0.17, 0.06], at=[0, 0.28, 0.61], color="#ff7a1e", glow=0.8)]
    for x, y in ((0.0, 1.0), (0.87, -0.5), (-0.87, -0.5)):
        out.append(part("plate", points=spots([(x * 0.13, 0.28 + y * 0.13, 0.12), (x * 0.33, 0.28 + y * 0.33, 0.42), (x * 0.33, 0.28 + y * 0.33, 0.56), (x * 0.13, 0.28 + y * 0.13, 0.46)]), thick=0.02, color=RED))
    return out + [box([0, 0.06, z], [0.24, 0.16, 0.07], BLACK) for z in (-0.25, 0.28)]


def cow_catcher():
    out = [part("pipe", radius=0.035, color=STEEL, points=spots([(-0.86, -0.18, 0.0), (0, -0.18, -0.42), (0.86, -0.18, 0.0)])), part("pipe", radius=0.03, color=STEEL, points=spots([(-0.8, 0.2, 0.04), (0, 0.2, -0.04), (0.8, 0.2, 0.04)]))]
    for i in range(6):
        t = i / 5.5
        out.append(part("pipe", radius=0.018, color=STEEL, mirror=i > 0, points=spots([(0.86 * t, -0.18, -0.42 * (1 - t)), (0.8 * t, 0.2, -0.04 + 0.08 * t)])))
    return out


def moustache():
    top = [(0, 0.05), (0.12, 0.13), (0.3, 0.13), (0.5, 0.04), (0.66, 0.02), (0.8, 0.09), (0.86, 0.2), (0.93, 0.13), (0.92, -0.02), (0.78, -0.13), (0.55, -0.17), (0.3, -0.16), (0.1, -0.08), (0, -0.04)]
    return [part("plate", points=spots([(x, y, -0.07) for x, y in top]), thick=0.09, color="#3a2415", mirror=True), part("pipe", "chrome", radius=0.014, points=spots([(0.3, 0, 0.06), (0.3, 0, -0.04)]), mirror=True)]


def wide_load():
    out = [box([0, 0.08, 0.05], [1.62, 0.3, 0.02], "#f4c21a"), part("text", say="OVERSIZE EGO", height=0.14, at=[0, 0.08, 0.062], color=BLACK)]
    out += [box([0, y, 0.05], [1.66, 0.02, 0.03], BLACK) for y in (-0.075, 0.235)]
    return out + [part("ball", "lamp", size=[0.1, 0.1, 0.07], at=[0.76, 0.3, 0.05], glow=0.7, mirror=True), box([0.5, 0.08, 0.02], [0.04, 0.24, 0.05], STEEL, mirror=True)]


def oars():
    out = []
    for y, way in ((0.12, 1), (-0.02, -1)):
        out += [part("pipe", radius=0.022, color=WOOD, points=spots([(0.06, y, -0.85 * way), (0.06, y, 0.55 * way)])),
                part("plate", color=WOOD, thick=0.02, points=spots([(0.06, y + dy, z * way) for z, dy in ((0.5, -0.02), (0.62, -0.075), (0.95, -0.085), (1.02, -0.05), (1.02, 0.05), (0.95, 0.085), (0.62, 0.075), (0.5, 0.02))])),
                part("cylinder", radius=0.03, height=0.14, at=[0.06, y, round(-0.86 * way, 3)], turn=[90, 0, 0], color=RED)]
    return out + [box([0.035, 0.05, z], [0.03, 0.24, 0.05], BLACK) for z in (-0.45, 0.45)]


def barn_planks():
    out = []
    for i, (y, z, tone) in enumerate(((-0.12, 0.03, "#7b5a37"), (0.05, -0.05, "#8d6a44"), (0.22, 0.02, "#6f4f30"))):
        out.append(box([0.035, y, z], [0.04, 0.15, 1.92], tone, turn=[[0.8, -0.6, 0.4][i], 0, 0]))
        out += [part("ball", "chrome", size=[0.02, 0.03, 0.03], at=[0.058, y, zz], color="#8c8c8c") for zz in (-0.7, 0.7)]
    return out + [box([0.065, 0.05, z], [0.03, 0.5, 0.1], "#5c4128") for z in (-0.6, 0.6)]


GEAR = [
    ("taxi-sign", "Taxi sign", "roof", "For hire. Return trips not included.", 45, {}, {}, taxi_sign),
    ("siren", "Lights and siren", "roof", "Nobody pulls over, but it's worth a try.", 90, {"weight": 14}, {}, siren),
    ("number-board", "Number board", "roof", "So they can tell which wreck was yours.", 35, {"weight": 12, "drag": 0.15}, {}, number_board),
    ("shark-fin", "Shark fin", "roof", "They'll hear the music.", 60, {}, {}, shark_fin),
    ("scoop", "Hood scoop", "hood", "The hole behind it is real.", 160, {"weight": 9, "power": 1.03}, {}, scoop),
    ("zoomies", "Zoomies", "hood", "Eight pipes, no muffler, one unhappy neighbour.", 260, {"weight": 24, "power": 1.06}, {}, zoomies),
    ("ironing-board", "Ironing board", "trunk", "Presses the car into the road. And shirts.", 70, {"weight": 8, "grip": 1.02, "drag": 0.2}, {}, ironing_board),
    ("windup-key", "Wind-up key", "trunk", "Forty turns gets you round once.", 80, {"weight": 6}, {}, windup_key),
    ("rocket", "Rocket", "trunk", "Off a playground. It isn't lit. Probably.", 220, {"weight": 45, "power": 1.04}, {}, rocket),
    ("cow-catcher", "Cow catcher", "front", "Works on hatchbacks too.", 280, {"weight": 85, "body": 1.12}, {"stretch": True}, cow_catcher),
    ("moustache", "Moustache", "front", "Distinguished, right up to the first corner.", 30, {}, {}, moustache),
    ("wide-load", "Oversize ego", "rear", "The law says you have to put up a sign.", 40, {"weight": 6}, {"stretch": True}, wide_load),
    ("oars", "Oars", "sides", "For when the arena floods.", 55, {"weight": 10}, {"stretch": True, "loosens": 55}, oars),
    ("barn-planks", "Barn planks", "sides", "Somewhere there's a barn with a car-shaped hole.", 150, {"weight": 70, "body": 1.15}, {"stretch": True, "drops": 12}, barn_planks),
]


def main():
    with open(sys.argv[1], "w", newline="\n") as to:
        to.write("// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by unreal/Scripts/gear.py: {id, recipe}.\n")
        for key, name, mount, about, price, effect, more, make in GEAR:
            text = json.dumps(dict({"name": name, "mount": mount, "about": about, "price": price}, **({"effect": effect} if effect else {}), **more, parts=make()), separators=(",", ":"))
            assert ')"' not in text and len(text) < 32768
            # No compiler here takes more than 16 KB in one piece.
            pieces = [text[i:i + 8000] for i in range(0, len(text), 8000)]
            to.write('{"%s", %s},\n' % (key, "\n".join('R"(%s)"' % each for each in pieces)))


main()
