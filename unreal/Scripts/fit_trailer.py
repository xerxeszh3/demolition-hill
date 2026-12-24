# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns a downloaded flatbed trailer into the one the game is about.

The game's is 12 m by 3 m, three times as long as any you'd see: so its deck is
laid from three lengths of the model's planks, side by side at their own size,
its frame stretched in the middle only, and its tongue scaled to the hitch.
The ramp, on its hinge, is made of the same planks. Writes unreal/Art/Trailer.glb
and its textures (unreal/Art/trailer/).

    python -I unreal/Scripts/fit_trailer.py path/to/trailer.glb

Needs numpy and Pillow. Where the model comes from: ASSETS.md.

The model's space: inches, x ahead, y up. The trailer's: metres, x right, y up,
-z ahead, from the middle of its deck; the ramp's: from its hinge, z down the
slope. Sizes as in Core/dh/port/rig.hpp.
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fit_car  # noqa: E402
from fit_car import box  # noqa: E402

INCH = 0.0254
LENGTH, WIDTH, TOP = 12.0, 3.0, 0.125
RAMP, RAMP_WIDTH = math.hypot(3.4, 0.75), 2.8
HITCH = (-0.25, -8.0)  # y, z
AXLES, AXLE_HEIGHT = (0.8, 2.0), -0.47
PLANK = 1.5 * INCH  # thick
YELLOW = (0.85, 0.5, 0.02, 1.0)
PICTURES = {"TrailerWood": "Wood", "TrailerFrame": "Frame", "TrailerHitch": "Hitch", "TrailerTread": "DiamondPlate", "TrailerLamp": "reflector"}


def moved(triangles, to, turn=False):
    """to: from x, y, z of the model to ours. turn: which way the faces look has to be worked out again."""
    out = triangles.copy()
    p = triangles[:, :, :3].reshape(-1, 3)
    out[:, :, :3] = np.stack(to(p[:, 0], p[:, 1], p[:, 2]), axis=1).reshape(-1, 3, 3)
    n = triangles[:, :, 3:6]
    out[:, :, 3:6] = np.stack([n[:, :, 2], n[:, :, 1], -n[:, :, 0]], axis=2)
    if turn:
        flat = fit_car.unit(np.cross(out[:, 1, :3] - out[:, 0, :3], out[:, 2, :3] - out[:, 0, :3]))
        same = np.sign(np.einsum("ij,ij->i", flat, out[:, 0, 3:6]))[:, None]
        out[:, :, 3:6] = (flat * np.where(same == 0, 1, same))[:, None, :]
    out[:, :, 8:12] = 1.0
    return out


def tiled(triangles, size):
    """A picture `size` metres across, laid on from whichever side faces it."""
    out = triangles.copy()
    n = np.abs(triangles[:, :, 3:6].mean(1))
    p = triangles[:, :, :3] / size
    for axis, (u, v) in enumerate(((2, 1), (2, 0), (0, 1))):
        mine = n.argmax(1) == axis
        out[mine, :, 6], out[mine, :, 7] = p[mine][:, :, u], p[mine][:, :, v]
    return out


def ends_kept(at, low, high, to_low, to_high, scale, keep):
    """Stretches from low..high to to_low..to_high, but not what's within `keep` of the ends."""
    return np.interp(at, [low, low + keep, high - keep, high], [to_low, to_low + keep * scale, to_high - keep * scale, to_high])


def planks(model, length, width, start, count, dice):
    """Planks side by side, cut to `length`; their joints staggered."""
    bits = fit_car.loose_bits(model.find_material("Wood"))
    pitch = width / count
    for i in range(count):
        middle = (i + 0.5) * pitch - width * 0.5
        joints = [start, start + length]
        if length > 5.0:
            first = (3.0, 4.0, 5.0, 4.0)[i % 4]
            joints[1:1] = [start + first, start + first + 4.0]
        for a, b in zip(joints, joints[1:]):
            bit = bits[dice.integers(len(bits))]
            low, high = bit[:, :, :3].min((0, 1)), bit[:, :, :3].max((0, 1))
            warp = dice.uniform(-0.002, 0.002)
            laid = moved(bit, lambda x, y, z: (middle + (z - (low[2] + high[2]) * 0.5) * (pitch - 0.009) / (high[2] - low[2]),
                                               TOP + warp - (high[1] - y) * INCH,
                                               b - 0.003 - (x - low[0]) * (b - a - 0.006) / (high[0] - low[0])))
            # One picture is 47 in of a plank.
            laid[:, :, 6] = laid[:, :, 6] * (b - a) / ((high[0] - low[0]) * INCH) + dice.uniform()
            laid[:, :, 7] += dice.uniform()
            yield laid


def main():
    class Trailer(fit_car.Model):
        def find_material(self, name):
            return np.concatenate([p[2] for p in self.parts if p[1].startswith(name)])

    model, pieces, dice = Trailer(sys.argv[1]), fit_car.Pieces(), np.random.default_rng(5)
    bottom, under = -TOP, TOP - PLANK

    # The deck.
    for plank in planks(model, LENGTH, WIDTH - 0.16, -LENGTH * 0.5, 19, dice):
        pieces.add("", "TrailerWood", plank)
    frame = fit_car.loose_bits(model.find_material("Frame"))
    size = lambda b: b[:, :, :3].max((0, 1)) - b[:, :, :3].min((0, 1))
    rails = [b for b in frame if size(b)[0] > 150]
    for rail in rails:
        side = np.sign(rail[:, :, 2].mean())
        pieces.add("", "TrailerFrame", tiled(moved(rail, lambda x, y, z: (
            side * ends_kept(np.abs(z), 0.4, 39.3, 0.0, WIDTH * 0.5 - 0.02, INCH, 6.0),
            bottom + (y - 17.0) / 2.1 * (under - bottom),
            -ends_kept(x, -64.7, 100.1, -LENGTH * 0.5, LENGTH * 0.5, INCH, 10.0)), True), 1.0))
    for side in (-1, 1):
        # Steel edges, painted so that everybody sees where the deck ends.
        edge = sorted((side * (WIDTH * 0.5 - 0.08), side * WIDTH * 0.5))
        pieces.add("", "TrailerFrame", box((edge[0], under, -LENGTH * 0.5), (edge[1], TOP - 0.002, LENGTH * 0.5)))
        for k in range(12):
            pieces.add("", "Primer", box((edge[0] + 0.012, TOP - 0.004, -LENGTH * 0.5 + k + 0.03), (edge[1] - 0.012, TOP, -LENGTH * 0.5 + k + 0.72), YELLOW))
        for k in range(6):
            at = -LENGTH * 0.5 + 0.6 + k * 2.1
            out = sorted((side * (WIDTH * 0.5 - 0.02), side * (WIDTH * 0.5 + 0.012)))
            pieces.add("", "Lamps", box((out[0], -0.035, at), (out[1], 0.01, at + 0.12), (1.0, 0.42, 0.04, 0.8)))
    # What holds the planks up, on the way under it.
    bar = next(b for b in frame if 18 < size(b)[2] < 20 and size(b)[0] < 5)
    low, high = bar[:, :, :3].min((0, 1)), bar[:, :, :3].max((0, 1))
    for z in np.arange(-5.0, 5.5, 1.0):
        pieces.add("", "TrailerFrame", tiled(moved(bar, lambda x, y, _z: (
            (_z - (low[2] + high[2]) * 0.5) / (high[2] - low[2]) * (WIDTH - 0.1), bottom + 0.03 + (y - low[1]) / (high[1] - low[1]) * (under - bottom - 0.03),
            z - (x - low[0]) * INCH), True), 1.0))

    # Its tongue and coupling. Scaled from the front of the deck to the ball.
    tip = 159.06
    scale = (HITCH[1] + LENGTH * 0.5) / (100.1 - tip)
    ahead = lambda x: -LENGTH * 0.5 - (x - 100.1) * scale
    for bit in frame:
        if bit[:, :, 0].min() > 60.0 and size(bit)[0] < 150:
            deep = size(bit)[0] > 60.0
            pieces.add("", "TrailerFrame", tiled(moved(bit, lambda x, y, z: (z * scale, HITCH[0] - 0.06 + (y - 15.0) * (0.185 / 2.0 if deep else scale), ahead(x))), 1.0))
    pieces.add("", "TrailerHitch", moved(model.find_material("Hitch"), lambda x, y, z: (z * scale, HITCH[0] + (y - 15.6) * scale, ahead(x))))

    # Axles, and what they hang from.
    beam = [b for b in frame if size(b)[2] > 40 and size(b)[0] < 4][:1][0]
    low, high = beam[:, :, :3].min((0, 1)), beam[:, :, :3].max((0, 1))
    for z in AXLES:
        pieces.add("", "TrailerFrame", tiled(moved(beam, lambda x, y, _z: (
            ((_z - low[2]) / (high[2] - low[2]) - 0.5) * 1.84, AXLE_HEIGHT + (y - (low[1] + high[1]) * 0.5) * INCH, z + (x - (low[0] + high[0]) * 0.5) * INCH)), 1.0))
    for side in (-0.72, 0.72):
        pieces.add("", "TrailerFrame", box((side - 0.04, bottom - 0.12, AXLES[0] - 0.75), (side + 0.04, bottom, AXLES[1] + 0.75)))
        for z in (AXLES[0] - 0.7, sum(AXLES) * 0.5, AXLES[1] + 0.7):
            pieces.add("", "TrailerFrame", box((side - 0.025, AXLE_HEIGHT + 0.05, z - 0.06), (side + 0.025, bottom - 0.1, z + 0.06)))
        for z in AXLES:
            for leaf in range(3):
                reach = 0.56 - leaf * 0.15
                pieces.add("", "TrailerFrame", box((side - 0.03, AXLE_HEIGHT + 0.05 + leaf * 0.014, z - reach), (side + 0.03, AXLE_HEIGHT + 0.062 + leaf * 0.014, z + reach)))

    # Tail lamps, beside the ramp.
    for bit in fit_car.loose_bits(model.find_material("reflector")):
        side = np.sign(bit[:, :, 2].mean())
        low, high = bit[:, :, :3].min((0, 1)), bit[:, :, :3].max((0, 1))
        middle = side * (WIDTH * 0.5 + 0.09)
        lamp = moved(bit, lambda x, y, z: (middle + (z - (low[2] + high[2]) * 0.5) * 0.15 / (high[2] - low[2]), (y - (low[1] + high[1]) * 0.5) * 0.12 / (high[1] - low[1]) - 0.02, np.full_like(x, LENGTH * 0.5 - 0.04)))
        lamp[:, :, 3:6] = (0.0, 0.0, 1.0)
        pieces.add("", "TrailerLamp", lamp)
        pieces.add("", "TrailerFrame", box((middle - 0.09, -0.095, LENGTH * 0.5 - 0.2), (middle + 0.09, 0.055, LENGTH * 0.5 - 0.045)))

    # The ramp: hinge at the top of the deck's end.
    for plank in planks(model, RAMP - 0.24, RAMP_WIDTH - 0.12, 0.12, 18, dice):
        plank[:, :, 1] -= TOP
        pieces.add("Ramp", "TrailerWood", plank)
    tread = lambda low, high: box(low, high, tile=0.6)
    pieces.add("Ramp", "TrailerTread", tread((-RAMP_WIDTH * 0.5, -0.012, -0.06), (RAMP_WIDTH * 0.5, 0.004, 0.14)))
    pieces.add("Ramp", "TrailerTread", tread((-RAMP_WIDTH * 0.5, -0.03, RAMP - 0.14), (RAMP_WIDTH * 0.5, 0.0, RAMP)))
    for z in np.arange(0.6, RAMP - 0.3, 0.55):
        pieces.add("Ramp", "TrailerTread", tread((-RAMP_WIDTH * 0.5 + 0.08, -0.002, z), (RAMP_WIDTH * 0.5 - 0.08, 0.008, z + 0.05)))
        pieces.add("Ramp", "TrailerFrame", box((-RAMP_WIDTH * 0.5 + 0.03, -PLANK - 0.05, z), (RAMP_WIDTH * 0.5 - 0.03, -PLANK, z + 0.06)))
    for x in (-RAMP_WIDTH * 0.5 + 0.03, -0.45, 0.45, RAMP_WIDTH * 0.5 - 0.03):
        beam = box((x - 0.03, -0.14, 0.0), (x + 0.03, -PLANK if abs(x) < 1 else -0.003, RAMP - 0.02))
        # Thinner toward the toe.
        y = beam[:, :, 1]
        beam[:, :, 1] = np.where(y < -0.1, np.interp(beam[:, :, 2], (0.0, RAMP), (-0.14, -0.045)), y)
        pieces.add("Ramp", "TrailerFrame", beam)
    for side in (-1, 1):
        for k in range(5):
            edge = sorted((side * (RAMP_WIDTH * 0.5 - 0.055), side * (RAMP_WIDTH * 0.5 - 0.005)))
            pieces.add("Ramp", "Primer", box((edge[0], -0.004, 0.2 + k * 0.65), (edge[1], 0.0, 0.62 + k * 0.65), YELLOW))

    fit_car.write(os.path.join(fit_car.ROOT, "Art", "Trailer.glb"), "Trailer", pieces)
    folder = os.path.join(fit_car.ROOT, "Art", "trailer")
    os.makedirs(folder, exist_ok=True)
    pbr = "pbrMetallicRoughness"
    for slot, material in PICTURES.items():
        name = os.path.join(folder, slot[7:].lower())
        model.picture(material, pbr, "baseColorTexture").convert("RGB").save(name + "_color.jpg", quality=90)
        if slot != "TrailerLamp":
            model.picture(material, pbr, "metallicRoughnessTexture").convert("RGB").save(name + "_orm.jpg", quality=88)


if __name__ == "__main__":
    main()
