# SPDX-License-Identifier: GPL-3.0-or-later
"""Builds what an arcade race needs to be seen (ADHArcade): the crates, the
items that come out of them, and their pictures for the corner of the screen,
out of nothing but numbers.

    python unreal/Scripts/build_items.py [folder]

The items are those of Jim Smith's Demolition Hill (game/scripts/arcade/arcade_models.gd,
github.com/benzmac16v/demolition-hill, GPL-3.0-or-later). Everything's in
metres round the origin, y up, about a metre across. The vertex colour is the
root of the colour; its alpha says what it's made of: 0 paint or rubber, 0.5
bare metal, 1 it glows.
"""
import os
import sys

import numpy as np
from PIL import Image

import fit_drivers as drivers
from grow_plants import limb, paint, sphere, unit

MATTE, METAL, GLOW = 0.0, 0.5, 1.0
STEEL, RUST, RED, BLACK = np.array([0.36, 0.37, 0.4]), np.array([0.16, 0.05, 0.02]), np.array([0.5, 0.012, 0.008]), np.array([0.008, 0.008, 0.009])
YELLOW, WHITE, BLUE, MUD = np.array([0.8, 0.36, 0.008]), np.array([0.8, 0.79, 0.76]), np.array([0.01, 0.06, 0.45]), np.array([0.05, 0.022, 0.01])
FIRE = np.array([1.0, 0.45, 0.06])
X, Y, Z = np.eye(3)


def about(axis, degrees):
    return drivers.about(np.asarray(axis, float), degrees)


def box(mesh, size, at, color, made=MATTE, turn=None, soft=0.012, slot="Item", uv=None):
    """With its edges rounded off."""
    half = np.asarray(size, float) * 0.5
    soft = min(soft, half.min() * 0.6)
    turn = np.eye(3) if turn is None else turn
    corners, normals, uvs = [], [], []
    for axis in range(3):
        a, b = (axis + 1) % 3, (axis + 2) % 3
        ticks = [np.array([-half[k], -half[k] + soft, half[k] - soft, half[k]]) for k in (a, b)]
        for side in (-1.0, 1.0):
            grid = np.zeros((4, 4, 3))
            grid[..., axis] = side * half[axis]
            grid[..., a], grid[..., b] = np.meshgrid(*ticks, indexing="ij")
            inner = np.clip(grid, -(half - soft), half - soft)
            n = unit(grid - inner)
            p = inner + n * soft
            quads = lambda v: np.concatenate([np.stack([v[:-1, :-1], v[1:, :-1], v[1:, 1:]], 2).reshape(-1, 3, v.shape[2]), np.stack([v[:-1, :-1], v[1:, 1:], v[:-1, 1:]], 2).reshape(-1, 3, v.shape[2])])
            flip = slice(None) if side > 0.0 else slice(None, None, -1)
            corners.append(quads(p)[:, flip])
            normals.append(quads(n)[:, flip])
            if uv is not None:
                # The grain runs along the longest edge.
                long = int(np.argmax(half))
                u = p[..., long] if axis != long else p[..., a]
                others = [k for k in range(3) if k not in (axis, long)]
                uvs.append(quads(np.stack([p[..., others[0]] + uv[0], u + uv[1]], 2))[:, flip])
    corners, normals = np.concatenate(corners) @ turn.T + np.asarray(at, float), np.concatenate(normals) @ turn.T
    if uv is None:
        paint(mesh, slot, corners, normals, color, made)
    else:
        full = np.concatenate([np.sqrt(np.clip(np.broadcast_to(color, corners.shape), 0.0, 1.0)), np.full(corners.shape[:2] + (1,), float(made))], 2)
        mesh.add(slot, corners, normals, np.concatenate(uvs) / 2.0, full)


def lathe(mesh, profile, at, axis, color, made=MATTE, sides=32, slot="Item"):
    """Turned: (radius, how far along the axis) from one end to the other. Edges are sharp."""
    axis = unit(np.asarray(axis, float))
    side = unit(np.cross(axis, X if abs(axis[0]) < 0.9 else Y))
    other = np.cross(axis, side)
    turn = np.linspace(0.0, 2.0 * np.pi, sides + 1)
    out = np.cos(turn)[:, None] * side + np.sin(turn)[:, None] * other
    around = np.stack([np.linspace(0.0, 1.0, sides + 1)] * 2, 1)
    total = sum(np.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(profile, profile[1:]))
    gone = 0.0
    for (r0, h0), (r1, h1) in zip(profile, profile[1:]):
        far = np.hypot(r1 - r0, h1 - h0)
        if far < 1e-9:
            continue
        n = unit(out * (h1 - h0) - axis * (r1 - r0))
        low, high = np.asarray(at) + out * r0 + axis * h0, np.asarray(at) + out * r1 + axis * h1
        tri = np.concatenate([np.stack([low[:-1], low[1:], high[1:]], 1), np.stack([low[:-1], high[1:], high[:-1]], 1)])
        nor = np.concatenate([np.stack([n[:-1], n[1:], n[1:]], 1), np.stack([n[:-1], n[1:], n[:-1]], 1)])
        a, b = around * [1.0, 0.0] + [0.0, gone / total], around * [1.0, 0.0] + [0.0, (gone + far) / total]
        uvs = np.concatenate([np.stack([a[:-1], a[1:], b[1:]], 1), np.stack([a[:-1], b[1:], b[:-1]], 1)])
        gone += far
        keep = np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1) > 1e-10
        full = np.concatenate([np.sqrt(np.broadcast_to(color, tri.shape)), np.full(tri.shape[:2] + (1,), float(made))], 2)
        mesh.add(slot, tri[keep], nor[keep], uvs[keep], full[keep])


def rounded(radius, length, soft):
    """The profile of a rod with its rims taken off."""
    turn = np.linspace(0.0, np.pi / 2.0, 4)
    foot = [(radius - soft + soft * np.sin(t), soft - soft * np.cos(t)) for t in turn]
    return [(0.0, 0.0)] + foot + [(r, length - h) for r, h in foot[::-1]] + [(0.0, length)]


def rod(mesh, start, end, radius, color, made=MATTE, soft=0.008, sides=24):
    start, end = np.asarray(start, float), np.asarray(end, float)
    length = np.linalg.norm(end - start)
    lathe(mesh, rounded(radius, length, min(soft, radius * 0.5, length * 0.3)), start, end - start, color, made, sides)


def ball(mesh, radius, at, color, made=MATTE, level=3, lumps=0.0, slot="Item"):
    points, faces = sphere(level)
    spread = 1.0 + lumps * (np.sin(points @ [5.0, 3.0, 4.0]) + np.sin(points @ [-4.0, 7.0, 2.0] + 1.0)) * 0.5
    normals = points
    mesh_points = points * radius * spread[:, None] + np.asarray(at, float)
    full = np.concatenate([np.sqrt(np.broadcast_to(color, (len(faces), 3, 3))), np.full((len(faces), 3, 1), float(made))], 2)
    uvs = np.stack([np.arctan2(points[:, 2], points[:, 0]) / (2.0 * np.pi) + 0.5, points[:, 1] * 0.5 + 0.5], 1)
    mesh.add(slot, mesh_points[faces], normals[faces], uvs[faces], full)


def sector(mesh, inner, outer, first, last, thick, at, turn, color, made=METAL, steps=22):
    """Part of a flat ring, round z."""
    a = np.radians(np.linspace(first, last, steps + 1))
    way = np.stack([np.cos(a), np.sin(a), np.zeros(steps + 1)], 1)
    up = Z * thick * 0.5
    rims = {"in": way * inner, "out": way * outer}

    def strip(p, q, n0, n1=None):
        n1 = n0 if n1 is None else n1
        tri = np.concatenate([np.stack([p[:-1], q[:-1], q[1:]], 1), np.stack([p[:-1], q[1:], p[1:]], 1)])
        nor = np.concatenate([np.stack([n0[:-1], n1[:-1], n1[1:]], 1), np.stack([n0[:-1], n1[1:], n0[1:]], 1)])
        paint(mesh, "Item", tri @ turn.T + at, nor @ turn.T, color, made)

    flat = np.broadcast_to(Z, way.shape)
    strip(rims["in"] + up, rims["out"] + up, flat)
    strip(rims["out"] - up, rims["in"] - up, -flat)
    strip(rims["out"] + up, rims["out"] - up, way)
    strip(rims["in"] - up, rims["in"] + up, -way)
    for k, sign in ((0, -1.0), (-1, 1.0)):
        n = np.array([-way[k][1], way[k][0], 0.0]) * sign
        quad = np.stack([rims["in"][k] + up, rims["in"][k] - up, rims["out"][k] - up, rims["out"][k] + up])
        quad = quad if sign > 0.0 else quad[::-1]
        paint(mesh, "Item", np.stack([quad[[0, 1, 2]], quad[[0, 2, 3]]]) @ turn.T + at, np.broadcast_to(n, (2, 3, 3)) @ turn.T, color, made)


# --- The items -------------------------------------------------------------------

def nitro(mesh):
    dome = [(0.2 * np.cos(t), 0.6 + 0.2 * np.sin(t)) for t in np.linspace(0.0, 1.25, 7)]
    lathe(mesh, [(0.0, 0.0), (0.17, 0.0), (0.2, 0.03), (0.2, 0.24)], -Y * 0.45, Y, BLUE, MATTE)
    lathe(mesh, [(0.201, 0.24), (0.201, 0.42)], -Y * 0.45, Y, WHITE, MATTE)
    lathe(mesh, [(0.2, 0.42), (0.2, 0.6)] + dome, -Y * 0.45, Y, BLUE, MATTE)
    for y in (-0.23, -0.02):
        lathe(mesh, [(0.2, 0.0), (0.206, 0.004), (0.206, 0.02), (0.2, 0.024)], Y * y, Y, RED, MATTE)
    rod(mesh, [0, 0.32, 0], [0, 0.42, 0], 0.075, STEEL, METAL)
    rod(mesh, [0, 0.42, 0], [0, 0.5, 0], 0.045, STEEL * 1.2, METAL)
    rod(mesh, [0, 0.44, 0], [0.16, 0.44, 0], 0.03, STEEL, METAL)
    for k in range(6):
        a = k * np.pi / 3.0
        rod(mesh, [0, 0.525, 0], [np.cos(a) * 0.1, 0.525, np.sin(a) * 0.1], 0.014, RED, MATTE)
    turn = np.linspace(0.0, 2.0 * np.pi, 25)
    limb(mesh, np.stack([np.cos(turn) * 0.1, np.full(25, 0.525), np.sin(turn) * 0.1], 1), np.full(25, 0.017), RED, 8, "Item", MATTE)


def oil(mesh):
    lathe(mesh, [(0.0, 0.03), (0.27, 0.03), (0.27, 0.0), (0.29, 0.0), (0.29, 0.03), (0.28, 0.05), (0.28, 0.27), (0.3, 0.285), (0.28, 0.3)], -Y * 0.43, Y, BLACK * 3.0, METAL)
    lathe(mesh, [(0.281, 0.3), (0.281, 0.56)], -Y * 0.43, Y, YELLOW, MATTE)
    lathe(mesh, [(0.28, 0.56), (0.3, 0.575), (0.28, 0.59), (0.28, 0.81), (0.29, 0.83), (0.29, 0.86), (0.27, 0.86), (0.27, 0.83), (0.0, 0.83)], -Y * 0.43, Y, BLACK * 3.0, METAL)
    rod(mesh, [0.14, 0.395, 0.05], [0.14, 0.435, 0.05], 0.045, RUST, METAL)
    # What it's about: a black drop on the band.
    turn = np.linspace(0.0, 2.0 * np.pi, 29)[:-1]
    drop = np.stack([0.085 * np.sin(turn) * np.where(np.cos(turn) > 0, (1 - np.cos(turn)) ** 0.8, 1.0), 0.085 * np.cos(turn) * np.where(np.cos(turn) > 0, 1.5, 1.0) - 0.02], 1)
    for front in (0.0, np.pi):
        a = drop[:, 0] / 0.284 + front
        rim = np.stack([np.sin(a) * 0.284, drop[:, 1], np.cos(a) * 0.284], 1)
        middle = np.array([np.sin(front) * 0.286, 0.0, np.cos(front) * 0.286])
        tri = np.stack([np.repeat(middle[None], 28, 0), np.roll(rim, -1, 0), rim], 1)
        paint(mesh, "Item", tri, unit(tri * [1.0, 0.0, 1.0]), BLACK, MATTE)
    limb(mesh, [[0.27, 0.4, 0.09], [0.3, 0.37, 0.1], [0.297, 0.2, 0.1], [0.3, 0.05, 0.1]], [0.03, 0.026, 0.018, 0.022], BLACK, 10, "Item", METAL)


def wrench(mesh, at=(0.0, 0.0, 0.0), turn=None):
    turn = np.eye(3) if turn is None else turn
    at = np.asarray(at, float)
    put = lambda p: np.asarray(p, float) @ turn.T + at
    box(mesh, [0.1, 0.62, 0.05], put([0, 0, 0]), STEEL, METAL, turn, 0.02)
    box(mesh, [0.045, 0.44, 0.054], put([0, 0, 0]), STEEL * 0.45, METAL, turn, 0.01)
    # Open at the top, a ring at the bottom.
    sector(mesh, 0.085, 0.17, 125.0, 415.0, 0.065, put([0.0, 0.42, 0.0]), turn, STEEL * 1.15)
    sector(mesh, 0.075, 0.145, 0.0, 360.0, 0.065, put([0.0, -0.4, 0.0]), turn, STEEL * 1.15, steps=36)


def toolbox(mesh):
    box(mesh, [0.86, 0.34, 0.4], [0, -0.13, 0], RED, MATTE, soft=0.025)
    box(mesh, [0.84, 0.11, 0.38], [0, 0.1, 0], RED * 0.75, MATTE, soft=0.03)
    box(mesh, [0.875, 0.02, 0.415], [0, 0.043, 0], BLACK, MATTE, soft=0.006)
    limb(mesh, [[-0.23, 0.14, 0], [-0.23, 0.24, 0], [-0.19, 0.28, 0], [0.19, 0.28, 0], [0.23, 0.24, 0], [0.23, 0.14, 0]], [0.022] * 6, STEEL, 12, "Item", METAL)
    rod(mesh, [-0.15, 0.28, 0], [0.15, 0.28, 0], 0.038, BLACK * 1.5, MATTE, 0.012)
    for side in (-1.0, 1.0):
        for x in (-0.27, 0.27):
            box(mesh, [0.09, 0.13, 0.025], [x, 0.03, 0.2 * side], STEEL * 1.2, METAL)
            box(mesh, [0.06, 0.03, 0.03], [x, 0.07, 0.212 * side], STEEL * 0.6, METAL)
        for y in (-0.27, 0.0):
            for x in (-0.405, 0.405):
                box(mesh, [0.07, 0.07, 0.03], [x, y, 0.19 * side], STEEL * 0.7, METAL)


def bomb(mesh):
    ball(mesh, 0.35, [0, -0.08, 0], RED * 0.9, MATTE, 4)
    lathe(mesh, [(0.12, 0.0), (0.12, 0.09), (0.1, 0.11), (0.0, 0.11)], Y * 0.22, Y, STEEL * 0.8, METAL)
    fuse = np.array([[0, 0.3, 0], [0.01, 0.38, 0], [0.05, 0.45, 0.01], [0.12, 0.48, 0.01], [0.17, 0.46, 0.0]])
    limb(mesh, fuse, np.full(5, 0.022), np.array([0.45, 0.33, 0.16]), 10, "Item", MATTE)
    ball(mesh, 0.05, fuse[-1] + [0.02, 0, 0], FIRE, GLOW, 2)
    for k in range(7):
        way = unit(np.array([0.8, np.sin(k * 2.4), np.cos(k * 2.4)]))
        rod(mesh, fuse[-1] + way * 0.05, fuse[-1] + way * (0.12 + 0.03 * (k % 3)), 0.008, FIRE, GLOW, sides=6)


def tire(mesh):
    turn = np.linspace(np.radians(-140.0), np.radians(140.0), 19)
    tyre = [(0.31 + 0.11 * np.cos(t) - 0.02 * np.cos(t) ** 8, 0.115 * np.sign(np.sin(t)) * abs(np.sin(t)) ** 0.7) for t in turn]
    lathe(mesh, tyre, [0, 0, 0], X, BLACK * 1.4, MATTE, 48)
    for k in range(30):
        spin = about(X, k * 12.0)
        for side in (-1.0, 1.0):
            box(mesh, [0.075, 0.03, 0.05], spin @ [side * 0.052, 0.395 if k % 2 else 0.399, 0.02 * side], BLACK * 1.8, MATTE, spin @ about(Y, side * 18.0), 0.006)
    for side in (-1.0, 1.0):
        lathe(mesh, [(0.235, 0.105), (0.245, 0.09), (0.225, 0.075), (0.21, 0.03), (0.13, 0.045), (0.1, 0.075), (0.045, 0.075), (0.045, 0.04), (0.0, 0.04)], [0, 0, 0], X * side, np.array([0.5, 0.48, 0.44]), METAL)
        for k in range(5):
            a = k * 2.0 * np.pi / 5.0
            spot = np.array([0.055 * side, np.cos(a) * 0.075, np.sin(a) * 0.075])
            rod(mesh, spot, spot + X * side * 0.035, 0.014, STEEL * 0.5, METAL, sides=6)


def hook(mesh):
    a = np.linspace(0.0, np.pi * 1.42, 25)
    curve = np.stack([np.sin(a) * 0.22, -0.16 + np.cos(a) * 0.22, np.zeros(25)], 1)
    thick = np.interp(np.linspace(0, 1, 25), [0.0, 0.45, 0.9, 1.0], [0.055, 0.075, 0.04, 0.012])
    limb(mesh, np.concatenate([[[0, 0.14, 0], [0, 0.1, 0]], curve]), np.concatenate([[0.055, 0.055], thick]), STEEL * 0.9, 16, "Item", METAL)
    limb(mesh, [[0.03, 0.07, 0], [-0.1, -0.02, 0.0], [-0.17, -0.14, 0.0]], [0.018, 0.02, 0.016], STEEL * 1.3, 8, "Item", METAL)
    turn = np.linspace(0.0, 2.0 * np.pi, 25)
    limb(mesh, np.stack([np.cos(turn) * 0.085, 0.215 + np.sin(turn) * 0.085, np.zeros(25)], 1), np.full(25, 0.03), STEEL, 12, "Item", METAL)
    s = np.linspace(0.0, 1.0, 13)
    for strand in range(3):
        twist = s * 14.0 + strand * 2.1
        limb(mesh, np.stack([np.cos(twist) * 0.016, 0.27 + s * 0.28, np.sin(twist) * 0.016], 1), np.full(13, 0.017), YELLOW, 7, "Item", MATTE)


def mud(mesh):
    lathe(mesh, [(0.0, 0.0), (0.22, 0.0), (0.225, 0.02), (0.31, 0.56), (0.33, 0.565), (0.33, 0.59), (0.305, 0.59), (0.3, 0.52), (0.0, 0.5)], -Y * 0.36, Y, STEEL * 0.9, METAL)
    for h in (0.14, 0.4):
        r = 0.225 + 0.085 * h / 0.54
        lathe(mesh, [(r, h), (r + 0.012, h + 0.012), (r + 0.004, h + 0.026)], -Y * 0.36, Y, STEEL * 0.8, METAL)
    ball(mesh, 0.29, [0, 0.13, 0], MUD, METAL * 0.0, 4, 0.12)
    ball(mesh, 0.13, [0.14, 0.32, 0.08], MUD * 1.3, MATTE, 3, 0.2)
    ball(mesh, 0.09, [-0.12, 0.33, 0.1], MUD * 0.8, MATTE, 3, 0.2)
    for a, low in ((0.4, 0.05), (1.3, -0.1), (2.7, 0.0), (4.4, -0.06)):
        out = np.array([np.cos(a), 0.0, np.sin(a)])
        limb(mesh, [out * 0.24 + Y * 0.24, out * 0.345 + Y * 0.235, out * 0.335 + Y * 0.12, out * 0.315 + Y * low], [0.05, 0.05, 0.035, 0.03], MUD, 10, "Item", MATTE)
    t = np.linspace(0.0, np.pi, 17)
    limb(mesh, np.stack([np.cos(t) * 0.34, 0.2 + np.sin(t) * 0.33, np.full(17, 0.0)], 1), np.full(17, 0.012), STEEL * 0.6, 8, "Item", METAL)
    rod(mesh, [-0.09, 0.53, 0], [0.09, 0.53, 0], 0.028, np.array([0.2, 0.1, 0.04]), MATTE, 0.008)


def striped(mesh, wide, high, thick, at, turn, stripes, slope=0.35):
    """A steel plate with a warning painted on, screwed on at its corners."""
    put = lambda p: np.asarray(p, float) @ turn.T + np.asarray(at, float)
    box(mesh, [wide, high, thick], at, STEEL * 0.55, METAL, turn, 0.01)
    # Slanted bands, cut off where the plate ends.
    step = wide / stripes
    for side in (-1.0, 1.0):
        z = side * (thick * 0.5 + 0.002)
        for k in range(-3, stripes + 3):
            if k % 2:
                continue
            band = [(k * step, 0.0), ((k + 1) * step, 0.0), ((k + 1) * step + slope * high, high), (k * step + slope * high, high)]
            for edge, keep in ((0.02, 1.0), (wide - 0.02, -1.0)):
                cut = []
                for p, q in zip(band, band[1:] + band[:1]):
                    a, b = (p[0] - edge) * keep, (q[0] - edge) * keep
                    if a >= 0.0:
                        cut.append(p)
                    if (a >= 0.0) != (b >= 0.0):
                        t = a / (a - b)
                        cut.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
                band = cut
                if not band:
                    break
            if len(band) < 3:
                continue
            flat = np.array([[x - wide * 0.5, (y - high * 0.5) * 0.94, z] for x, y in band])
            tri = np.stack([np.stack([flat[0], flat[i], flat[i + 1]][:: 1 if side > 0 else -1]) for i in range(1, len(flat) - 1)])
            paint(mesh, "Item", tri @ turn.T + np.asarray(at, float), np.broadcast_to(Z * side, tri.shape) @ turn.T, YELLOW, MATTE)
        for x in (-1.0, 1.0):
            for y in (-1.0, 1.0):
                spot = np.array([x * (wide * 0.5 - 0.055), y * (high * 0.5 - 0.055), side * thick * 0.5])
                rod(mesh, put(spot), put(spot + Z * side * 0.022), 0.028, STEEL * 1.3, METAL, sides=6)


def armor(mesh):
    turn = about(Y, 0.0) @ about(Z, 4.0)
    striped(mesh, 0.82, 0.74, 0.045, [0, 0, 0], turn, 7)


def tape(mesh):
    grey = np.array([0.3, 0.31, 0.33])
    lathe(mesh, [(0.21, 0.0), (0.36, 0.0), (0.37, 0.01), (0.37, 0.27), (0.36, 0.28), (0.21, 0.28)], [-0.14, 0, 0], X, grey, 0.35, 48)
    lathe(mesh, [(0.21, 0.285), (0.18, 0.285), (0.18, -0.005), (0.21, -0.005)], [-0.14, 0, 0], X, np.array([0.38, 0.21, 0.09]), MATTE, 48)
    for r in (0.25, 0.29, 0.33):
        for side in (-1.0, 1.0):
            lathe(mesh, [(r, 0.1402), (r + 0.006, 0.1402)], [0, 0, 0], X * side, grey * 0.4, MATTE, 48)
    s = np.linspace(0.0, 1.0, 9)
    line = np.stack([np.zeros(9), -0.37 - 0.04 * s ** 2, 0.38 * s], 1)
    for lift, side in ((0.003, 1.0), (-0.003, -1.0)):
        rim = [line + X * 0.135 + Y * lift, line - X * 0.135 + Y * lift]
        a, b = rim if side > 0 else rim[::-1]
        tri = np.concatenate([np.stack([a[:-1], b[1:], b[:-1]], 1), np.stack([a[:-1], a[1:], b[1:]], 1)])
        paint(mesh, "Item", tri, np.broadcast_to(Y * side, tri.shape), grey * (1.0 if side < 0 else 0.7), 0.35)


ITEMS = {"Nitro": nitro, "Oil": oil, "Wrench": wrench, "Toolbox": toolbox, "Bomb": bomb, "Tire": tire, "Hook": hook, "Mud": mud, "Armor": armor, "Tape": tape}


# --- Everything else that's there to be seen --------------------------------------------

def crate(mesh):
    rng = np.random.default_rng(3)
    half = 0.55
    for axis in range(3):
        turn = [about(Z, 90.0), np.eye(3), about(X, 90.0)][axis]
        for side in (-1.0, 1.0):
            for k in range(5):
                across = (k - 2) * 0.196
                shade = rng.uniform(0.75, 1.1)
                size = [0.188, 0.03, 1.0]
                spot = np.array([across, side * (half - 0.045) + rng.uniform(-0.004, 0.004), 0.0])
                box(mesh, size, turn @ spot, np.array([0.95, 0.72, 0.5]) * shade, 0.0, turn, 0.006, "Wood", (rng.uniform(0.0, 2.0), rng.uniform(0.0, 2.0)))
    # Painted steel along the edges, and screws.
    for a in (-1.0, 1.0):
        for b in (-1.0, 1.0):
            edge = (half - 0.035)
            box(mesh, [0.1, 2.0 * half, 0.1], [a * edge, 0.0, b * edge], YELLOW, MATTE, soft=0.018)
            box(mesh, [2.0 * half - 0.2, 0.1, 0.1], [0.0, a * edge, b * edge], YELLOW, MATTE, soft=0.018)
            box(mesh, [0.1, 0.1, 2.0 * half - 0.2], [a * edge, b * edge, 0.0], YELLOW, MATTE, soft=0.018)
    t = np.linspace(np.radians(200.0), np.radians(-50.0), 17)
    arc = np.stack([np.cos(t) * 0.15, 0.15 + np.sin(t) * 0.15], 1)
    mark = np.concatenate([arc, [[0.03, -0.03], [0.0, -0.09], [0.0, -0.15]]])
    for quarter in range(4):
        turn = about(Y, quarter * 90.0)
        line = np.concatenate([mark, np.full((len(mark), 1), half - 0.012)], 1) @ turn.T
        limb(mesh, line, np.full(len(line), 0.042), FIRE, 10, "Item", GLOW)
        for end in (line[0], line[-1]):
            ball(mesh, 0.042, end, FIRE, GLOW, 2)
        ball(mesh, 0.052, turn @ [0.0, -0.27, half - 0.012], FIRE, GLOW, 2)


PLATED = (2.0, 5.4)  # m, the car they're cut for; they stretch to fit others


def plates(mesh):
    wide, long = PLATED
    for side in (-1.0, 1.0):
        for k, z in enumerate((-1.62, 0.0, 1.62)):
            lean = about(Y, 90.0) @ about(Z, (1.5, -1.0, 0.8)[k] * side) @ about(X, 4.0 * side)
            striped(mesh, 1.5, 0.52, 0.035, [side * (wide * 0.5 + 0.06), -0.02, z], lean, 9)
        striped(mesh, 1.7, 0.42, 0.035, [0.0, 0.0, side * (long * 0.5 + 0.09)], about(Z, 1.2 * side), 9)


def cable(mesh):
    """A metre of it, straight up from the origin."""
    s = np.linspace(0.0, 1.0, 9)
    for strand in range(3):
        twist = s * 2.0 * np.pi + strand * 2.0 * np.pi / 3.0
        limb(mesh, np.stack([np.cos(twist) * 0.018, s, np.sin(twist) * 0.018], 1), np.full(9, 0.02), YELLOW, 6, "Item", MATTE)


def slick(mesh):
    """A puddle of oil, thickest in the middle."""
    count = 72
    turn = np.linspace(0.0, 2.0 * np.pi, count + 1)
    rim = 1.9 * (0.88 + 0.12 * np.sin(turn * 3.0) + 0.08 * np.sin(turn * 7.0 + 1.0) + 0.04 * np.sin(turn * 13.0 + 2.0))
    rings = [(0.0, 0.03), (0.5, 0.029), (0.8, 0.024), (0.93, 0.016), (1.0, 0.0)]
    way = np.stack([np.cos(turn), np.zeros(count + 1), np.sin(turn)], 1)
    for (s0, h0), (s1, h1) in zip(rings, rings[1:]):
        a, b = way * (rim * s0)[:, None] + Y * h0, way * (rim * s1)[:, None] + Y * h1
        na, nb = (np.broadcast_to(unit(Y + way * k), way.shape) for k in (0.0 if s0 == 0.0 else 0.03, 0.03 if s1 < 0.9 else 0.35))
        tri = np.concatenate([np.stack([a[:-1], b[1:], b[:-1]], 1), np.stack([a[:-1], a[1:], b[1:]], 1)])
        nor = np.concatenate([np.stack([na[:-1], nb[1:], nb[:-1]], 1), np.stack([na[:-1], na[1:], nb[1:]], 1)])
        keep = np.linalg.norm(np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]), axis=1) > 1e-10
        mesh.add("Slick", tri[keep], nor[keep], tri[keep][:, :, [0, 2]] / 4.0 + 0.5)


def flame(mesh):
    """Out of the back of a car: from the origin a metre and a half along z."""
    s = np.linspace(0.0, 1.0, 12)
    lathe(mesh, [(0.02 + 0.2 * np.sin(np.pi * v ** 0.6) ** 0.8 * (1.0 - 0.3 * v), 1.5 * v) for v in s], [0, 0, 0], Z, WHITE, 0.0, 24, "Flame")


def blast(mesh):
    ball(mesh, 1.0, [0, 0, 0], WHITE, 0.0, 4, 0.1, "Flame")


SHOW = {"Crate": crate, "Plates": plates, "Cable": cable, "Slick": slick, "Flame": flame, "Blast": blast}


# --- Pictures of them ---------------------------------------------------------------------

CELL, LOOKS, FINER = 160, 24, 3


def picture(mesh, turn, scale, middle):
    """One view, with soft edges on nothing."""
    size = CELL * FINER
    c = np.concatenate([np.concatenate(p) for p in mesh.parts.values()]).astype(float)
    points, normals, colors, made = c[:, :, 0:3] @ turn.T, c[:, :, 3:6] @ turn.T, c[:, :, 8:11] ** 2, c[:, :, 11]
    x, y, z = size * 0.5 + points[..., 0] * scale, size * 0.5 - (points[..., 1] - middle) * scale, points[..., 2]
    depth = np.full((size, size), -1e9)
    n_at, c_at, m_at = np.zeros((size, size, 3)), np.zeros((size, size, 3)), np.zeros((size, size))
    area = (x[:, 1] - x[:, 0]) * (y[:, 2] - y[:, 0]) - (x[:, 2] - x[:, 0]) * (y[:, 1] - y[:, 0])
    for t in np.nonzero(np.abs(area) > 1e-6)[0]:
        x0, x1 = max(int(x[t].min()), 0), min(int(x[t].max()) + 2, size)
        y0, y1 = max(int(y[t].min()), 0), min(int(y[t].max()) + 2, size)
        if x0 >= x1 or y0 >= y1:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
        u = ((gx - x[t, 0]) * (y[t, 2] - y[t, 0]) - (x[t, 2] - x[t, 0]) * (gy - y[t, 0])) / area[t]
        v = ((x[t, 1] - x[t, 0]) * (gy - y[t, 0]) - (gx - x[t, 0]) * (y[t, 1] - y[t, 0])) / area[t]
        w = 1.0 - u - v
        deep = w * z[t, 0] + u * z[t, 1] + v * z[t, 2]
        window = depth[y0:y1, x0:x1]
        here = (u >= -1e-6) & (v >= -1e-6) & (w >= -1e-6) & (deep > window)
        if not here.any():
            continue
        part = np.stack([w[here], u[here], v[here]], 1)
        window[here] = deep[here]
        n_at[y0:y1, x0:x1][here] = part @ normals[t]
        c_at[y0:y1, x0:x1][here] = part @ colors[t]
        m_at[y0:y1, x0:x1][here] = made[t, 0]
    solid = depth > -1e8
    n = unit(n_at)
    n = np.where(n[..., 2:] < 0.0, -n, n)
    eye = np.array([0.0, 0.0, 1.0])
    light = np.full((size, size, 3), 0.0)
    shine = np.full((size, size, 3), 0.0)
    for way, color, tight in (([-0.45, 0.75, 0.6], [2.6, 2.45, 2.2], 45.0), ([0.8, 0.1, 0.35], [0.5, 0.62, 0.9], 25.0), ([0.2, -0.7, 0.4], [0.28, 0.22, 0.18], 10.0)):
        way = unit(np.array(way))
        light += np.clip(n @ way, 0.0, 1.0)[..., None] * color
        shine += np.clip(n @ unit(way + eye), 0.0, 1.0)[..., None] ** tight * color
    # A room to be mirrored in: bright above, dark at the horizon.
    up = 2.0 * n[..., 2] * n[..., 1]
    room = 0.1 + 0.9 * np.clip(up * 1.6 - 0.1, 0.0, 1.0) + 0.25 * np.clip(-up - 0.35, 0.0, 1.0)
    metal = (np.abs(m_at - METAL) < 0.3)[..., None]
    glows = (m_at > 0.8)[..., None]
    rim = (1.0 - np.clip(n[..., 2:], 0.0, 1.0)) ** 3
    look = np.where(metal, c_at * (light * 0.35 + room[..., None] * 2.6) + shine * 0.7 * (0.3 + c_at), c_at * (light + 0.35) + shine * 0.16 + rim * 0.12)
    look = np.where(glows, c_at * 1.6 + 0.35, look)
    look = 1.0 - np.exp(-look * 1.25)
    # Averaged with what's nothing left out, so that no edge goes dark.
    fold = lambda a: a.reshape(CELL, FINER, CELL, FINER, -1).mean((1, 3))
    cover = fold(solid.astype(float))
    color = fold(look * solid[..., None]) / np.maximum(cover, 1e-6)
    return np.concatenate([np.clip(color, 0.0, 1.0) ** (1.0 / 2.2), cover], 2)


def sheet(path):
    """A row for each item, turning to and fro."""
    all_of = np.zeros((CELL * len(ITEMS), CELL * LOOKS, 4))
    for row, make in enumerate(ITEMS.values()):
        mesh = drivers.Mesh()
        make(mesh)
        first = {"Tire": 60.0, "Tape": 55.0}.get(list(ITEMS)[row], 15.0)
        turns = [about(X, 14.0) @ about(Y, first - 38.0 + 76.0 * k / (LOOKS - 1)) for k in range(LOOKS)]
        corners = np.concatenate([np.concatenate(p) for p in mesh.parts.values()])[:, :, 0:3].reshape(-1, 3)
        seen = np.concatenate([corners @ t.T for t in turns])
        low, high = seen[:, 1].min(), seen[:, 1].max()
        scale = CELL * FINER * 0.93 / max(high - low, 2.0 * np.abs(seen[:, 0]).max())
        for k, turn in enumerate(turns):
            all_of[row * CELL:(row + 1) * CELL, k * CELL:(k + 1) * CELL] = picture(mesh, turn, scale, (low + high) * 0.5)
    Image.fromarray((all_of * 255.0 + 0.5).astype(np.uint8), "RGBA").save(path)


def splatter(path, wide=1024, high=576):
    """Mud on the glass, thick enough to cast a light and a shadow side, with runs down from it and a hole to look through."""
    rng = np.random.default_rng(11)
    gx, gy = np.meshgrid(np.arange(wide) + 0.5, np.arange(high) + 0.5)
    thick = np.zeros((high, wide))

    def clouds(sizes):
        total = np.zeros((high, wide))
        for cells, amount in sizes:
            coarse = rng.uniform(size=(high // cells + 3, wide // cells + 3)).astype(np.float32)
            total += np.asarray(Image.fromarray(coarse).resize((coarse.shape[1] * cells, coarse.shape[0] * cells), Image.BICUBIC))[:high, :wide] * amount
        return total

    # Edges as ragged as mud's: everything's looked up a little beside where it is.
    ragged = ((70, 34.0), (28, 16.0), (11, 6.0))
    ax, ay = gx + clouds(ragged) - 28.0, gy + clouds(ragged) - 28.0

    def blob(x, y, r, stretch=1.0, amount=1.0):
        far = np.hypot(ax - x, (ay - y) / stretch) / r
        return np.clip(1.0 - far ** 3, 0.0, 1.0) * amount * min(r / 40.0, 1.0) ** 0.5

    for _ in range(46):
        x, y = rng.uniform(0.0, wide), rng.uniform(0.0, high)
        if np.hypot(x / wide - 0.5, (y / high - 0.6) * 0.9) < 0.2:
            continue
        r = rng.uniform(0.03, 0.125) * high
        thick = np.maximum(thick, blob(x, y, r, 1.0, rng.uniform(0.7, 1.0)))
        for _ in range(rng.integers(2, 5)):
            run_x, length = x + rng.uniform(-0.6, 0.6) * r, r * rng.uniform(0.9, 2.2)
            down = np.clip((gy - y) / length, 0.0, 1.0)
            width = r * (0.1 - 0.05 * down + 0.04 * np.exp(-((down - 1.0) / 0.12) ** 2))
            bend = run_x + 2.5 * np.sin(down * 5.0 + r)
            far = np.hypot(gx - bend, gy - (y + down * length)) / width
            thick = np.maximum(thick, np.clip(1.0 - far ** 2, 0.0, 1.0) * 0.55)
        for _ in range(rng.integers(5, 12)):
            a, out = rng.uniform(0.0, 6.28), rng.uniform(1.1, 2.4) * r
            thick = np.maximum(thick, blob(x + np.cos(a) * out, y + np.sin(a) * out, r * rng.uniform(0.04, 0.16)))
    grain = clouds(((90, 0.4), (40, 0.25), (12, 0.2), (5, 0.15)))
    bump = thick * (0.8 + 0.4 * grain)
    dy, dx = np.gradient(bump)
    lit = np.clip(0.62 - (dy * 5.0 + dx * 2.5), 0.12, 1.7)
    color = np.array([0.1, 0.055, 0.028]) * (0.6 + 0.8 * grain)[..., None] * lit[..., None]
    alpha = np.clip(thick * 7.0, 0.0, 1.0) * (0.86 + 0.14 * np.clip(thick * 1.6, 0.0, 1.0))
    full = np.concatenate([np.clip(color, 0.0, 1.0) ** (1.0 / 2.2), alpha[..., None]], 2)
    Image.fromarray((full * 255.0 + 0.5).astype(np.uint8), "RGBA").save(path)


def main():
    words = [w for w in sys.argv[1:] if w != "-onlypictures"]
    folder = words[0] if words else os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Art", "arcade")
    os.makedirs(folder, exist_ok=True)
    for name, make in ({} if "-onlypictures" in sys.argv else dict(ITEMS, **SHOW)).items():
        mesh = drivers.Mesh()
        make(mesh)
        path = os.path.join(folder, name + ".glb")
        drivers.write(path, {name: mesh})
        print("%-8s %6d triangles, %5.2f MB" % (name, mesh.size(), os.path.getsize(path) / 1e6))
    splatter(os.path.join(folder, "mud_splat.png"))
    sheet(os.path.join(folder, "items.png"))


if __name__ == "__main__":
    main()
