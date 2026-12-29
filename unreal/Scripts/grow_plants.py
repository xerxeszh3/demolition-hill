# SPDX-License-Identifier: GPL-3.0-or-later
"""Grows what stands in the landscapes (ADHLand): trees, bushes, cacti, corn
and boulders, out of nothing but numbers.

    python unreal/Scripts/grow_plants.py [--look picture.png] [folder]

Leaves and needles are triangles, not pictures with holes: that's what Nanite
draws best. Everything's in metres with its foot in the origin, y up. The
vertex colour is the root of the colour, which leaves the dark ones more steps;
its alpha is 1 where a copy may be tinted.
"""
import os
import sys

import numpy as np

import fit_drivers as drivers

UP = np.array([0.0, 1.0, 0.0])
BARK, GREY_BARK = np.array([0.085, 0.062, 0.045]), np.array([0.13, 0.115, 0.1])


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def paint(mesh, slot, triangles, normals, color, tint):
    """color: one, one for each triangle, or one for each corner."""
    color = np.asarray(color, float)
    if color.ndim == 2:
        color = color[:, None, :]
    full = np.concatenate([np.sqrt(np.clip(np.broadcast_to(color, triangles.shape), 0.0, 1.0)), np.full(triangles.shape[:2] + (1,), float(tint))], 2)
    mesh.add(slot, triangles, normals, np.zeros(triangles.shape[:2] + (2,)), full)


def limb(mesh, points, radii, color, sides=7, slot="Bark", tint=0.0, ribs=0):
    """A tube along the points."""
    points, radii = np.asarray(points, float), np.asarray(radii, float)
    way = unit(np.gradient(points, axis=0))
    side = unit(np.cross(way, np.where(np.abs(way @ UP)[:, None] > 0.95, [[1.0, 0.0, 0.0]], [UP])))
    # Without twisting from one to the next.
    for i in range(1, len(side)):
        side[i] = unit(side[i - 1] - way[i] * (side[i - 1] @ way[i]))
    other = np.cross(way, side)
    turn = np.linspace(0.0, 2.0 * np.pi, sides + 1)
    out = np.cos(turn)[None, :, None] * side[:, None] + np.sin(turn)[None, :, None] * other[:, None]
    ring = points[:, None] + out * radii[:, None, None]
    if ribs:
        around = np.cos(turn)[None, :, None] * other[:, None] - np.sin(turn)[None, :, None] * side[:, None]
        ring = points[:, None] + out * radii[:, None, None] * (0.9 + 0.1 * np.cos(ribs * turn))[None, :, None]
        out = unit(out + around * (0.9 * np.sin(ribs * turn))[None, :, None] - way[:, None] * np.gradient(radii, np.arange(len(radii)))[:, None, None] * 4.0)
    a, b, c, d = (ring[:-1, :-1], ring[:-1, 1:], ring[1:, :-1], ring[1:, 1:])
    na, nb, nc, nd = (out[:-1, :-1], out[:-1, 1:], out[1:, :-1], out[1:, 1:])
    triangles = np.concatenate([np.stack([a, c, b], 2).reshape(-1, 3, 3), np.stack([b, c, d], 2).reshape(-1, 3, 3)])
    normals = np.concatenate([np.stack([na, nc, nb], 2).reshape(-1, 3, 3), np.stack([nb, nc, nd], 2).reshape(-1, 3, 3)])
    paint(mesh, slot, triangles, normals, color, tint)


def blades(mesh, foot, way, across, length, width, normals, colors, fold=0.0, slot="Leaf", tint=1.0):
    """Pointed at both ends, widest at 40 % of the way, folded along the middle: two triangles each."""
    tip = foot + way * length[:, None]
    middle = foot + way * (length * 0.42)[:, None]
    lift = np.cross(way, across) * (width * fold)[:, None]
    left, right = middle - across * (width * 0.5)[:, None] + lift, middle + across * (width * 0.5)[:, None] + lift
    triangles = np.concatenate([np.stack([foot, left, tip], 1), np.stack([foot, tip, right], 1)])
    # Darker at the stalk.
    shade = np.stack([colors * 0.72, colors, colors * 1.06], 1), np.stack([colors * 0.72, colors * 1.06, colors], 1)
    full = np.concatenate(shade)
    n = np.repeat(np.concatenate([normals, normals])[:, None], 3, 1)
    paint(mesh, slot, triangles, n, full, tint)


def scattered(rng, count):
    return unit(rng.normal(size=(count, 3)))


# --- Trees with leaves -------------------------------------------------------------

def broadleaf(seed, high, wide, lean, green, leaves, crown_from=0.24):
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    tips = []

    def grow(start, way, length, radius, level):
        steps = 5 if level < 2 else 4
        points = [start]
        heading = way
        for _ in range(steps):
            heading = unit(heading + rng.normal(size=3) * (0.10 + 0.07 * level) + UP * (0.02 if level == 0 else 0.10))
            points.append(points[-1] + heading * length / steps)
        points = np.array(points)
        radii = radius * np.linspace(1.0, 0.45 if level < 3 else 0.2, steps + 1)
        if level == 0:
            radii[0] *= 1.55  # where the roots begin
        limb(mesh, points, radii, GREY_BARK * rng.uniform(0.85, 1.1), sides=(10, 7, 5, 3)[level])
        if level == 3:
            tips.append(points)
            return
        if level == 2:
            tips.append(points[2:])
        count = (9, 5, 4)[level]
        around = rng.uniform(0.0, 2.0 * np.pi)
        lowest = crown_from if level == 0 else 0.3
        for k in range(count):
            at = lowest + (0.98 - lowest) * (k + rng.uniform(0.2, 0.8)) / count
            spot = np.array([np.interp(at * steps, np.arange(steps + 1), points[:, c]) for c in range(3)])
            trunk = unit(points[min(int(at * steps) + 1, steps)] - points[int(at * steps)])
            side = unit(np.cross(trunk, [0.3, 0.2, 0.9]))
            around += 2.4
            out = side * np.cos(around) + np.cross(trunk, side) * np.sin(around)
            spread = rng.uniform(0.75, 1.15) * (1.15 - 0.35 * at if level == 0 else 1.0)
            reach = length * rng.uniform(0.5, 0.68) * ((0.78 + 0.5 * at - 0.55 * at * at) * wide if level == 0 else 1.12 - 0.35 * at)
            grow(spot, unit(trunk * (1.0 - 0.45 * spread) + out * spread * 0.9), reach, radius * 0.45 * (1.1 - 0.4 * at), level + 1)
        if level < 2:
            grow(points[-1], heading, length * 0.42, radii[-1] * 0.8, level + 1)

    grow(np.zeros(3), unit(np.array([lean, 1.0, lean * 0.4])), high * 0.62, high * 0.021, 0)
    paths = np.concatenate([np.stack([p[:-1], p[1:]], 1) for p in tips])
    pick = rng.integers(0, len(paths), leaves)
    foot = paths[pick, 0] + (paths[pick, 1] - paths[pick, 0]) * rng.uniform(size=(leaves, 1)) + rng.normal(size=(leaves, 3)) * 0.16
    middle = np.array([0.0, foot[:, 1].mean() - 0.12 * high, 0.0])
    outward = unit(foot - middle)
    way = unit(scattered(rng, leaves) + outward * 0.7 - UP * 0.25)
    across = unit(np.cross(way, scattered(rng, leaves)))
    face = np.cross(way, across)
    face = np.where((face @ UP)[:, None] < 0.0, -face, face)
    # Lit like the round crown they make up, and only a bit each for itself.
    normals = unit(outward * 0.75 + face * 0.55 + UP * 0.15)
    size = rng.uniform(0.75, 1.25, leaves)
    # Deep inside it's dark.
    reach = np.linalg.norm((foot - middle) / [np.percentile(np.abs(foot[:, 0]), 97), high * 0.45, np.percentile(np.abs(foot[:, 2]), 97)], axis=1)
    deep = np.clip(0.42 + 0.62 * reach, 0.4, 1.05)
    color = np.array(green)[None] * (deep * rng.uniform(0.8, 1.2, leaves))[:, None] * (1.0 + rng.normal(size=(leaves, 1)) * np.array([[0.16, 0.03, 0.05]]))
    blades(mesh, foot, way, across, 0.23 * size, 0.15 * size, normals, np.clip(color, 0.004, 1.0), 0.18)
    return mesh


# --- Conifers ------------------------------------------------------------------------

def spruce(seed, high, wide, green, full=1.0):
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    trunk = np.array([[0.0, 0.0, 0.0], [0.03, 0.35 * high, 0.02], [-0.02, 0.7 * high, 0.03], [0.0, high, 0.0]])
    limb(mesh, trunk, np.array([1.35, 0.72, 0.36, 0.05]) * high * 0.0145, BARK, sides=8)
    twigs = {k: [] for k in ("foot", "way", "across", "length", "width", "normal", "color")}
    level, around = 0.075 * high, 0.0
    while level < high * 0.985:
        up = level / high
        reach = wide * (1.0 - up) ** 0.82 * (0.72 + 0.28 * min(up / 0.12, 1.0))
        for k in range(max(4, int(round((8.5 - 3.5 * up) * full)))):
            around += 2.39996
            length = max(reach * rng.uniform(0.72, 1.08), 0.16)
            out = np.array([np.cos(around), 0.0, np.sin(around)])
            pitch = np.radians(-22.0 + 62.0 * up ** 1.3 + rng.uniform(-7.0, 7.0))
            t = np.linspace(0.0, 1.0, 6)
            # Down with its own weight, and up again at the end.
            rise = t * length * np.sin(pitch) - 0.16 * length * np.sin(np.pi * t) * (1.0 - up)
            line = np.array([0.0, level + rng.uniform(-0.1, 0.1), 0.0]) + out * (t * length)[:, None] * np.cos(pitch) + UP * rise[:, None]
            limb(mesh, line, np.linspace(0.011 * length + 0.004, 0.003, 6), BARK * 0.8, sides=3)
            count = int(np.clip(length / 0.066, 6, 40) * full)
            s = np.linspace(0.1, 1.0, count) ** 0.85
            foot = np.stack([np.interp(s, t, line[:, c]) for c in range(3)], 1)
            ahead = unit(np.gradient(foot, axis=0) + 1e-9)
            beside = unit(np.cross(ahead, UP))
            for side in (-1.0, 1.0):
                size = (0.16 + 0.24 * np.sin(np.pi * np.clip(s * 0.86 + 0.1, 0.0, 1.0))) * min(length, 2.2) ** 0.45
                way = unit(beside * side + ahead * 0.75 - UP * rng.uniform(0.05, 0.55, (count, 1)) + rng.normal(size=(count, 3)) * 0.12)
                flat = unit(np.cross(way, np.cross(ahead, beside * side) * side + rng.normal(size=(count, 3)) * 0.25))
                normal = unit(out * 0.55 + UP * 0.75 + rng.normal(size=(count, 3)) * 0.2)
                inner = np.clip(0.38 + 0.75 * s, 0.0, 1.0)
                color = np.array(green)[None] * (inner * rng.uniform(0.78, 1.18, count))[:, None]
                for key, value in (("foot", foot), ("way", way), ("across", flat), ("length", size), ("width", size * 0.30 + 0.018), ("normal", normal), ("color", color)):
                    twigs[key].append(value)
        level += (0.12 + 0.30 * (1.0 - up)) * high / 13.0
    blades(mesh, *(np.concatenate(twigs[k]) for k in ("foot", "way", "across", "length", "width", "normal", "color")), 0.25)
    return mesh


# --- For a Steam Deck, further away -----------------------------------------------------

def far_spruce(seed, high, wide, green):
    """Six ragged skirts."""
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    limb(mesh, [[0.0, 0.0, 0.0], [0.0, high * 0.2, 0.0]], [0.02 * high, 0.015 * high], BARK, sides=4)
    for k in range(6):
        low, top = high * (0.07 + 0.145 * k), high * min(0.36 + 0.145 * k, 1.0)
        turn = np.linspace(0.0, 2.0 * np.pi, 15) + k
        out = np.stack([np.cos(turn), np.zeros(15), np.sin(turn)], 1)
        reach = wide * (1.0 - low / high) ** 0.85 * np.where(np.arange(15) % 2, 0.62, 1.0) * rng.uniform(0.9, 1.1, 15)
        reach[-1] = reach[0]
        rim = out * reach[:, None] + UP * (low + np.where(np.arange(15) % 2, 0.05, 0.0) * high)[:, None]
        triangles = np.stack([np.repeat((UP * top)[None], 14, 0), rim[1:], rim[:-1]], 1)
        n = unit(out + UP * 0.6)
        normals = np.stack([unit(n[1:] + n[:-1]), n[1:], n[:-1]], 1)
        color = np.stack([np.repeat([np.array(green) * 0.55], 14, 0), np.repeat([np.array(green)], 14, 0), np.repeat([np.array(green)], 14, 0)], 1)
        paint(mesh, "Leaf", triangles, normals, color, 1.0)
    return mesh


def far_broadleaf(seed, high, wide, green):
    """A few lumps on a trunk."""
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    limb(mesh, [[0.0, 0.0, 0.0], [0.0, high * 0.45, 0.0]], [0.028 * high, 0.015 * high], GREY_BARK, sides=5)
    points, faces = sphere(1)
    for k in range(7):
        turn, up = k * 2.4, 0.42 + 0.42 * k / 6.0
        at = np.array([np.cos(turn), 0.0, np.sin(turn)]) * wide * (0.62 - 0.45 * abs(up - 0.6) / 0.25 * 0.6) + UP * up * high
        lump = points * wide * rng.uniform(0.48, 0.62) * rng.uniform(0.82, 1.12, (len(points), 1)) * [1.0, 0.85, 1.0] + at
        normals = unit(points + unit(at - UP * 0.5 * high) * 0.7)
        color = np.array(green)[None] * (0.6 + 0.35 * (points[:, 1:2] + 1.0) * 0.6)
        paint(mesh, "Leaf", lump[faces], normals[faces], color[faces], 1.0)
    return mesh


# --- Low ones ------------------------------------------------------------------------

def bush(seed, high, wide, green, leaves, size, thin=1.0, stems=16, dry=0.0):
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    foot = []
    for _ in range(stems):
        way = unit(np.array([rng.normal() * 0.8, 1.0, rng.normal() * 0.8]))
        length = rng.uniform(0.6, 1.0)
        t = np.linspace(0.0, 1.0, 5)[:, None]
        line = way * t * length * [wide, high, wide] + rng.normal(size=(5, 3)) * 0.03 * t
        limb(mesh, line, np.linspace(0.014, 0.004, 5) * high, GREY_BARK * (1.0 + dry), sides=3)
        foot.append(line)
    paths = np.concatenate([np.stack([p[1:-1], p[2:]], 1) for p in foot])
    pick = rng.integers(0, len(paths), leaves)
    at = paths[pick, 0] + (paths[pick, 1] - paths[pick, 0]) * rng.uniform(size=(leaves, 1)) + rng.normal(size=(leaves, 3)) * 0.13 * [wide, high, wide]
    at[:, 1] = np.abs(at[:, 1]) + 0.02
    outward = unit(at / [wide, high, wide] - [0.0, 0.3, 0.0])
    way = unit(scattered(rng, leaves) * 0.8 + outward * 0.8 + UP * 0.3)
    across = unit(np.cross(way, scattered(rng, leaves)))
    normals = unit(outward + UP * 0.5 + scattered(rng, leaves) * 0.35)
    deep = np.clip(0.45 + 0.65 * np.linalg.norm(at / [wide, high, wide], axis=1), 0.4, 1.05)
    own = rng.uniform(0.75, 1.25, leaves)
    blades(mesh, at, way, across, size * own, size * 0.55 * own * thin, normals, np.array(green)[None] * (deep * rng.uniform(0.8, 1.2, leaves))[:, None], 0.15)
    return mesh


def cactus(seed, high, arms):
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    green = np.array([0.075, 0.115, 0.048])

    def column(points, radius):
        points = np.array(points)
        t = 1.0 - np.linspace(1.0, 0.0, 26) ** 1.7
        along = np.linspace(0.0, 1.0, len(points))
        line = np.stack([np.interp(t, along, points[:, c]) for c in range(3)], 1)
        # Round at the top.
        tall = np.linalg.norm(np.diff(points, axis=0), axis=1).sum()
        end = 1.0 - 1.25 * radius / tall
        radii = radius * np.sqrt(np.clip(1.0 - np.clip((t - end) / (1.0 - end), 0.0, 1.0) ** 2, 0.0004, 1.0)) * (0.86 + 0.14 * np.sin(np.pi * np.clip(t * 1.2, 0.0, 1.0)))
        limb(mesh, line, radii, green, sides=56, slot="Leaf", tint=1.0, ribs=14)

    column([[0.0, -0.1, 0.0], [0.02, high * 0.5, 0.0], [0.0, high, 0.03]], 0.23)
    for k in range(arms):
        turn = k * 2.3 + rng.uniform(-0.4, 0.4)
        out = np.array([np.cos(turn), 0.0, np.sin(turn)])
        low, reach, rise = high * rng.uniform(0.36, 0.56), rng.uniform(0.55, 0.75), high * rng.uniform(0.22, 0.4)
        curve = [UP * low + out * 0.1] + [UP * (low + 0.36 * (1.0 - np.cos(a))) + out * (0.1 + reach * np.sin(a)) for a in np.linspace(0.3, np.pi / 2.0, 5)]
        column(curve + [curve[-1] + UP * rise * s for s in (0.33, 0.66, 1.0)], 0.15)
    return mesh


def corn(seed, stalks=18, patch=2.6):
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    leaf = {k: [] for k in ("a", "n", "c")}
    for k in range(stalks):
        # In rows 0.85 m apart.
        x, z = (k % 3 - 1) * 0.86 + rng.normal() * 0.04, (k // 3 + rng.uniform(0.2, 0.8)) / (stalks / 3.0) * patch - patch * 0.5
        high = rng.uniform(1.85, 2.35)
        foot, top = np.array([x, -0.05, z]), np.array([x + rng.normal() * 0.09, high, z + rng.normal() * 0.09])
        limb(mesh, [foot, (foot + top) * 0.5, top], [0.016, 0.013, 0.006], [0.12, 0.17, 0.045], sides=3, slot="Leaf", tint=1.0)
        turn = rng.uniform(0.0, 3.0)
        for j in range(8):
            turn += np.pi + rng.normal() * 0.35
            at = foot + (top - foot) * (0.14 + 0.1 * j)
            out = np.array([np.cos(turn), 0.0, np.sin(turn)])
            length = rng.uniform(0.6, 0.85) * (1.0 - 0.05 * j)
            t = np.linspace(0.0, 1.0, 5)
            line = at + out * (t * length * 0.85)[:, None] + UP * (length * (0.75 * t - 1.05 * t ** 2.2))[:, None]
            width = 0.105 * np.array([0.6, 1.0, 0.95, 0.6, 0.02])
            side = np.cross(UP, out)
            left, right = line - side * width[:, None] * 0.5, line + side * width[:, None] * 0.5
            color = np.array([0.085, 0.155, 0.03]) * rng.uniform(0.8, 1.2) * (0.62 + 0.07 * j)
            for i in range(4):
                n = unit(np.cross(right[i] - left[i], line[i + 1] - line[i]))
                n = n if n @ UP > 0 else -n
                n = unit(n + out * 0.3)
                for triangle in ((left[i], left[i + 1], right[i]), (right[i], left[i + 1], right[i + 1])):
                    leaf["a"].append(triangle)
                    leaf["n"].append([n] * 3)
                    leaf["c"].append(color)
        tassel = unit(scattered(rng, 7) * 0.5 + UP)
        side = unit(np.cross(tassel, scattered(rng, 7)))
        blades(mesh, np.repeat(top[None], 7, 0), tassel, side, np.full(7, 0.27), np.full(7, 0.02), tassel, np.tile([[0.3, 0.22, 0.09]], (7, 1)), 0.0)
    paint(mesh, "Leaf", np.array(leaf["a"]), np.array(leaf["n"]), np.array(leaf["c"]), 1.0)
    return mesh


def turf(seed, count, high, wide, straw=0.12, stalks=0, flowers=0):
    """A patch of grass a good metre across: every blade a narrow one that bends over."""
    rng = np.random.default_rng(seed)
    mesh = drivers.Mesh()
    # In little clumps, thinner towards the edge, so that neighbours mix.
    clumps = rng.normal(size=(count // 9, 2)) * 0.33
    foot2 = clumps[rng.integers(0, len(clumps), count)] + rng.normal(size=(count, 2)) * 0.045
    foot = np.stack([foot2[:, 0], np.full(count, -0.03), foot2[:, 1]], 1)
    length = high * rng.uniform(0.45, 1.15, count) * (1.0 - 0.25 * np.clip(np.linalg.norm(foot2, axis=1) / 0.7, 0.0, 1.0)) + 0.03
    turn = rng.uniform(0.0, 2.0 * np.pi, count)
    lean = np.stack([np.cos(turn), np.zeros(count), np.sin(turn)], 1)
    side = np.stack([-lean[:, 2], np.zeros(count), lean[:, 0]], 1)
    bend = rng.uniform(0.1, 0.75, count)[:, None]
    middle = foot + (UP + lean * bend * 0.45) * (length * 0.55)[:, None]
    tip = foot + (UP * (1.0 - 0.3 * bend) + lean * bend) * length[:, None]
    half = (wide * rng.uniform(0.7, 1.2, count) * 0.5)[:, None] * side
    a, b, c, d = foot - half, foot + half, middle - half * 0.8, middle + half * 0.8
    triangles = np.concatenate([np.stack(t, 1) for t in ((a, b, c), (b, d, c), (c, d, tip))])
    # Lit as the lawn is, or it would glitter.
    n = unit(UP + lean * 0.35 + rng.normal(size=(count, 3)) * 0.12)
    normals = np.repeat(np.concatenate([n, n, n])[:, None], 3, 1)
    green = np.array([[0.085, 0.13, 0.03]]) * (1.0 + rng.normal(size=(count, 1)) * np.array([[0.2, 0.1, 0.1]])) * rng.uniform(0.75, 1.25, (count, 1))
    green = np.where(rng.uniform(size=(count, 1)) < straw, np.array([[0.27, 0.215, 0.09]]) * rng.uniform(0.7, 1.1, (count, 1)), green)
    # Little light gets down to the roots.
    low, half_up = green * 0.42, green * 0.92
    colors = np.concatenate([np.stack(t, 1) for t in ((low, low, half_up), (low, half_up, half_up), (half_up, half_up, green * 1.12))])
    paint(mesh, "Grass", triangles, normals, np.clip(colors, 0.004, 1.0), 1.0)
    for k in range(stalks + flowers):
        at = np.array([rng.normal() * 0.3, 0.0, rng.normal() * 0.3])
        up = unit(UP + scattered(rng, 1)[0] * 0.18)
        tall = high * (rng.uniform(1.25, 1.7) if k < stalks else rng.uniform(0.5, 0.8))
        limb(mesh, [at, at + up * tall], [0.0035, 0.0025], [0.2, 0.18, 0.07] if k < stalks else [0.1, 0.13, 0.05], sides=3, slot="Grass", tint=0.0)
        if k < stalks:
            ways = unit(up * 1.4 + scattered(rng, 7) * 0.5)
            blades(mesh, at + up * (tall * (0.78 + 0.03 * np.arange(7)))[:, None], ways, unit(np.cross(ways, scattered(rng, 7))), np.full(7, 0.06), np.full(7, 0.011), np.repeat(UP[None], 7, 0), np.tile([[0.3, 0.23, 0.1]], (7, 1)), slot="Grass", tint=0.0)
        else:
            petals = np.linspace(0.0, 2.0 * np.pi, 8)[:-1]
            ways = unit(np.stack([np.cos(petals), np.full(7, 0.25), np.sin(petals)], 1))
            blades(mesh, np.repeat((at + up * tall)[None], 7, 0), ways, unit(np.cross(UP, ways)), np.full(7, 0.022), np.full(7, 0.018), np.repeat(UP[None], 7, 0), np.tile([[0.72, 0.5, 0.02]], (7, 1)), slot="Grass", tint=0.0)
    return mesh


# --- Rocks and the shape of a roof ----------------------------------------------------------

def sphere(level):
    g = (1.0 + 5.0 ** 0.5) / 2.0
    points = unit(np.array([[-1, g, 0], [1, g, 0], [-1, -g, 0], [1, -g, 0], [0, -1, g], [0, 1, g], [0, -1, -g], [0, 1, -g], [g, 0, -1], [g, 0, 1], [-g, 0, -1], [-g, 0, 1]], float))
    faces = np.array([[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8],
                      [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]])
    for _ in range(level):
        t = points[faces]
        ab, bc, ca = unit(t[:, 0] + t[:, 1]), unit(t[:, 1] + t[:, 2]), unit(t[:, 2] + t[:, 0])
        t = np.concatenate([np.stack([t[:, 0], ab, ca], 1), np.stack([t[:, 1], bc, ab], 1), np.stack([t[:, 2], ca, bc], 1), np.stack([ab, bc, ca], 1)])
        points, places = np.unique(np.round(t.reshape(-1, 3), 9), axis=0, return_inverse=True)
        faces = places.reshape(-1, 3)
    return points, faces


def boulder(seed):
    rng = np.random.default_rng(seed)
    points, faces = sphere(5)
    out = np.ones(len(points))
    # Broken off along flat planes, then weathered.
    for way in scattered(rng, 15):
        cut = rng.uniform(0.62, 0.92)
        along = points @ way
        out = np.minimum(out, np.where(along > 1e-3, cut / np.maximum(along, 1e-3), 9.0))
    for size, share in ((2.2, 0.05), (5.0, 0.028), (11.0, 0.014), (23.0, 0.007)):
        for way in scattered(rng, 5):
            out += share * np.sin(points @ way * size + rng.uniform(0.0, 6.0) + 1.5 * np.sin(points @ unit(rng.normal(size=3)) * size * 0.7))
    shape = points * out[:, None] * [1.0, 0.82, 0.86]
    shape[:, 1] += 0.35
    normals = drivers.normals_of(shape, faces)
    pits = np.clip(0.85 + 0.5 * (out - out.mean()), 0.6, 1.1)
    color = np.array([0.24, 0.22, 0.2])[None] * pits[:, None]
    mesh = drivers.Mesh()
    paint(mesh, "Rock", shape[faces], normals[faces], color[faces], 1.0)
    return mesh


def gable():
    """A metre each way, its ridge along z: what goes under a roof."""
    a, b, c = np.array([-0.5, 0.0, 0.0]), np.array([0.5, 0.0, 0.0]), np.array([0.0, 1.0, 0.0])
    front, back = np.array([0.0, 0.0, 0.5]), np.array([0.0, 0.0, -0.5])
    faces = [(a + front, b + front, c + front), (b + back, a + back, c + back)]
    for low, high in ((a, c), (c, b), (b, a)):
        faces += [(low + back, low + front, high + front), (low + back, high + front, high + back)]
    triangles = np.array(faces)
    n = unit(np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0]))
    middle = np.array([0.0, 1.0 / 3.0, 0.0])
    wrong = ((triangles.mean(1) - middle) * n).sum(1) < 0.0
    triangles[wrong] = triangles[wrong][:, ::-1]
    n[wrong] *= -1.0
    mesh = drivers.Mesh()
    paint(mesh, "Wall", triangles, np.repeat(n[:, None], 3, 1), [1.0, 1.0, 1.0], 1.0)
    return mesh


PLANTS = {
    "Broadleaf0": lambda: broadleaf(3, 12.5, 1.0, 0.03, (0.066, 0.115, 0.022), 21000),
    "Broadleaf1": lambda: broadleaf(8, 10.5, 1.18, -0.05, (0.082, 0.122, 0.026), 20000, 0.2),
    "Broadleaf2": lambda: broadleaf(21, 14.0, 0.8, 0.02, (0.056, 0.10, 0.024), 21000, 0.28),
    "Spruce0": lambda: spruce(1, 14.0, 2.7, (0.03, 0.062, 0.028)),
    "Spruce1": lambda: spruce(2, 11.0, 2.4, (0.034, 0.068, 0.026)),
    "Spruce2": lambda: spruce(5, 17.0, 2.6, (0.028, 0.055, 0.027), 0.85),
    "Shrub0": lambda: bush(1, 1.5, 0.95, (0.06, 0.105, 0.024), 2600, 0.12),
    "Shrub1": lambda: bush(4, 1.1, 1.1, (0.078, 0.11, 0.03), 2400, 0.11),
    "Shrub2": lambda: bush(9, 1.0, 1.0, (0.155, 0.165, 0.105), 2600, 0.10, 0.45, 30, 0.5),
    "Shrub3": lambda: bush(12, 0.8, 1.15, (0.19, 0.165, 0.08), 2000, 0.13, 0.25, 34, 0.7),
    "Cactus0": lambda: cactus(2, 5.6, 3),
    "Cactus1": lambda: cactus(7, 4.2, 1),
    "Corn0": lambda: corn(1),
    "Corn1": lambda: corn(6),
    "Turf0": lambda: turf(3, 260, 0.13, 0.013),
    "Turf1": lambda: turf(7, 240, 0.15, 0.013, 0.18, 0, 3),
    "Turf2": lambda: turf(12, 230, 0.2, 0.012, 0.3, 9),
    "Boulder0": lambda: boulder(2),
    "Boulder1": lambda: boulder(5),
    "Boulder2": lambda: boulder(14),
    "Gable": gable,
    "SpruceFar": lambda: far_spruce(1, 14.0, 2.5, (0.026, 0.053, 0.025)),
    "BroadleafFar": lambda: far_broadleaf(3, 12.0, 4.6, (0.058, 0.10, 0.022)),
}


def look(meshes, path):
    """Each from the side, so that one needn't open Unreal to see it."""
    from PIL import Image
    size = 420
    sheet = Image.new("RGB", (size * 6, size * 4))
    light = unit(np.array([0.5, 0.75, 0.45]))
    for index, (name, mesh) in enumerate(meshes.items()):
        c = np.concatenate([np.concatenate(p) for p in mesh.parts.values()])
        points, normals, colors = c[:, :, 0:3], c[:, :, 3:6], c[:, :, 8:11] ** 2
        turn = drivers.about(np.array([1.0, 0.0, 0.0]), 8.0) @ drivers.about(UP, 35.0)
        q = points @ turn.T
        low, high = q.reshape(-1, 3).min(0), q.reshape(-1, 3).max(0)
        scale = size * 0.92 / max(high[0] - low[0], high[1] - low[1])
        x = (q[:, :, 0] - (low[0] + high[0]) * 0.5) * scale + size * 0.5
        y = size * 0.96 - (q[:, :, 1] - low[1]) * scale
        # A cloud of dots on every triangle is quick and close enough.
        rng = np.random.default_rng(0)
        area = np.abs((x[:, 1] - x[:, 0]) * (y[:, 2] - y[:, 0]) - (x[:, 2] - x[:, 0]) * (y[:, 1] - y[:, 0])) * 0.5
        many = np.minimum(np.ceil(area * 2.5).astype(int) + 1, 60000)
        which = np.repeat(np.arange(len(q)), many)
        u, v = rng.uniform(size=(2, len(which)))
        over = u + v > 1.0
        u, v = np.where(over, 1.0 - u, u), np.where(over, 1.0 - v, v)
        mix = np.stack([1.0 - u - v, u, v], 1)
        px, py, pz = ((mix * a[which]).sum(1) for a in (x, y, q[:, :, 2]))
        lit = 0.35 + 0.9 * np.clip(np.einsum("ij,j->i", unit((mix[:, :, None] * normals[which]).sum(1)), light), 0.0, 1.0)
        color = np.clip((mix[:, :, None] * colors[which]).sum(1) * lit[:, None] * 2.2, 0.0, 1.0) ** (1.0 / 2.2)
        ix, iy = px.astype(int), py.astype(int)
        ok = (ix >= 0) & (iy >= 0) & (ix < size) & (iy < size)
        order = np.argsort(pz[ok])
        picture = np.full((size, size, 3), [0.72, 0.8, 0.88])
        picture[iy[ok][order], ix[ok][order]] = color[ok][order]
        sheet.paste(Image.fromarray((picture * 255).astype(np.uint8)), (index % 6 * size, index // 6 * size))
    sheet.save(path)


def main():
    words = sys.argv[1:]
    picture = words.pop(words.index("--look") + 1) if "--look" in words else None
    words = [w for w in words if w != "--look"]
    folder = words[0] if words else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Art", "land")
    os.makedirs(folder, exist_ok=True)
    meshes = {name: make() for name, make in PLANTS.items()}
    for name, mesh in meshes.items():
        path = os.path.join(folder, name + ".glb")
        drivers.write(path, {name: mesh})
        c = np.concatenate([np.concatenate(p) for p in mesh.parts.values()])[:, :, 0:3].reshape(-1, 3)
        print("%-11s %6d triangles, %5.2f MB, %s .. %s" % (name, mesh.size(), os.path.getsize(path) / 1e6, c.min(0).round(2), c.max(0).round(2)))
    if picture:
        look(meshes, picture)


if __name__ == "__main__":
    main()
