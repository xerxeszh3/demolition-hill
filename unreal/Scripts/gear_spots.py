# SPDX-License-Identifier: GPL-3.0-or-later
"""Finds where accessories go on our cars: Core/src/gear_spots.inc
(dh::port::GearSpots).

    python gear_spots.py ../Art ../Source/DemolitionHill/Core/src/gear_spots.inc
"""
import json
import os
import struct
import sys

import numpy as np

CARS = ("Sedan", "Coupe", "Wagon", "Hatch", "Van", "Muscle")
KINDS = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}


def read(path):
    """The triangles of each part, in the car's space."""
    data = open(path, "rb").read()
    length = struct.unpack_from("<I", data, 12)[0]
    all_, start = json.loads(data[20:20 + length]), 20 + length + 8

    def values(index, width):
        a = all_["accessors"][index]
        view = all_["bufferViews"][a["bufferView"]]
        assert "byteStride" not in view
        at = start + view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return np.frombuffer(data, KINDS[a["componentType"]], a["count"] * width, at).reshape(-1, width)
    parts = {}
    for node in all_["nodes"]:
        if "mesh" in node:
            assert not {"matrix", "rotation", "scale"} & set(node)
            mesh = all_["meshes"][node["mesh"]]
            name = mesh.get("name", node["name"])
            for p in mesh["primitives"]:
                corners = values(p["attributes"]["POSITION"], 3).astype(float) + node.get("translation", [0, 0, 0])
                parts.setdefault(name, []).append(corners[values(p["indices"], 1).reshape(-1, 3).astype(int)])
    return {name: np.concatenate(some) for name, some in parts.items()}


def top(triangles, x, z):
    """How high it is there, or NaN."""
    a, b, c = triangles[:, 0], triangles[:, 1], triangles[:, 2]
    d = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
    with np.errstate(all="ignore"):
        u = ((b[:, 2] - c[:, 2]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (z - c[:, 2])) / d
        v = ((c[:, 2] - a[:, 2]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (z - c[:, 2])) / d
        inside = (u >= 0) & (v >= 0) & (u + v <= 1)
        y = u * a[:, 1] + v * b[:, 1] + (1 - u - v) * c[:, 1]
    return y[inside].max() if inside.any() else np.nan


def across(triangles, z, wide=0.45):
    with np.errstate(all="ignore"):
        some = [top(triangles, x, z) for x in np.linspace(-wide, wide, 7)]
    some = [y for y in some if not np.isnan(y)]
    return float(np.median(some)) if some else np.nan


def lid(triangles, start, end):
    """Its middle, how long and wide, and how much it rises per metre to the back."""
    z = (start + end) / 2
    reach = (end - start) * 0.3
    rise = (across(triangles, z + reach) - across(triangles, z - reach)) / (2 * reach)
    near = triangles[np.abs(triangles[:, :, 2] - z).min(axis=1) < 0.25]
    return [across(triangles, z), z, end - start, 2 * np.abs(near[:, :, 0]).max(), rise]


def spots(name, parts):
    def part(what):
        return next((t for n, t in parts.items() if n.lower().endswith(what.lower())), None)
    shell = parts[name]
    heights = [(z, across(shell, z, 0.35)) for z in np.arange(-1.6, 2.7, 0.05)]
    level = np.nanpercentile([y for _, y in heights if y > np.nanmax([h for _, h in heights]) - 0.25], 60)
    on = [z for z, y in heights if abs(y - level) < 0.07]
    middle = (min(on) + max(on)) / 2
    beside = [x for x in np.arange(0.2, 1.0, 0.02) if top(shell, x, middle) > level - 0.09]
    out = [level, min(on), max(on), 2 * max(beside)]
    hood = part("_HoodPanel")
    out += lid(hood, hood[:, :, 2].min() + 0.05, hood[:, :, 2].max() - 0.05)
    trunk = part("_TrunkPanel")
    deck = [] if trunk is None else [z for z in np.arange(trunk[:, :, 2].min(), trunk[:, :, 2].max(), 0.02) if across(trunk, z) < level - 0.3 and abs(across(trunk, z + 0.04) - across(trunk, z - 0.04)) < 0.045]
    out += lid(trunk, min(deck), max(deck)) if deck and max(deck) - min(deck) > 0.2 else [0.0] * 5
    for what, way in (("_FrontBumper", -1), ("_RearBumper", 1)):
        bumper = part(what)
        near = bumper[np.abs(bumper[:, :, 0]).min(axis=1) < 0.45].reshape(-1, 3)
        face = near[near[:, 2] * way > (near[:, 2] * way).max() - 0.05]
        out += [(face[:, 1].min() + face[:, 1].max()) / 2, way * (near[:, 2] * way).max()]
    door = shell[np.abs(shell[:, :, 2]).min(axis=1) < 0.7].reshape(-1, 3)
    outside = door[np.abs(door[:, 0]) > np.abs(door[:, 0]).max() - 0.14]
    low = outside[:, 1].min()
    out += [np.abs(outside[outside[:, 1] < low + 0.35][:, 0]).max(), low]
    return out


def main():
    with open(sys.argv[2], "w", newline="\n") as to:
        to.write("// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by unreal/Scripts/gear_spots.py: where accessories go (dh::port::GearSpots).\n")
        for name in CARS:
            it = [float(v) + 0.0 for v in spots(name, read(os.path.join(sys.argv[1], name + ".glb")))]
            assert not any(np.isnan(it)), name
            groups = (it[:4], it[4:9], it[9:14], it[14:16], it[16:18], it[18:20])
            to.write("{%s},  // %s\n" % (", ".join("{" + ", ".join("%.3f" % v for v in g) + "}" for g in groups), name))


main()
