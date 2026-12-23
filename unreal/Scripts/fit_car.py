# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns a downloaded car model into one of the game's cars.

Sizes it to the wheels and collision boxes every car drives with, makes room
for our bigger tyres, cuts the panels that can come off out along their gaps,
and splits big triangles so that dents have something to bend. Writes the car
(unreal/Art/<Name>.glb), its textures (unreal/Art/<folder>/) and how its loose
pieces hang (Core/src/car_pieces/<Name>.inc).

    python -I unreal/Scripts/fit_car.py Coupe path/to/doutrive_78_-_low_poly_model.glb

Needs numpy and Pillow. Where the models come from: ASSETS.md.

The model's space is glTF's: here x ahead, y up, z right, metres. The car's:
x right, y up, -z ahead, from the middle of the lower collision box.
"""
import io
import json
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
AXLE = 1.5  # m ahead of and behind the middle, as in vehicle_sim.hpp
WHEEL_RADIUS, WHEEL_WIDTH, WHEEL_REST = 0.36, 0.265, -0.36

# Everything that is particular to a model, in its own coordinates. Meshes and
# materials are found by a part of their name.
CARS = {
    "Coupe": {
        "style": 1,
        "folder": "doutrive",
        "front_axle": 1.4015, "rear_axle": -1.325, "axle_height": 0.2863,
        "widen": 1.042,  # on top of what the wheelbase asks for
        "lift": 0.05,
        "overhang": (1.197, 1.10),  # nose and tail are drawn out to the collision box
        "arch": (0.40, 0.455, 0.70),  # radius, the one we need, and where the metal is left alone
        "frame": "Bottom", "skin": "Body_DOU",
        "bends": ["Front_Plate", "Interior", "Steering", "Headlights", "Taillights", "Blinkers", "Brakelights", "Reverse"],
        "stiff": ["Suspension", "Rollcage"],
        "wheel": "WheelStock_FR",
        "slots": {"bodymat": "Paint", "UCB_BOTTOM": "Frame", "Interiors": "Seats", "Lights_and_Glass": "LampsLit", "Tire": "Wheel", "Numberplates": "Plate", "Carbadges": "Badge"},
        # Gaps between panels: x by height, from the bottom up.
        "door": [(0.279, 0.722), (0.345, 0.741), (0.511, 0.771), (0.578, 0.773), (0.649, 0.770), (0.704, 0.767), (0.802, 0.748), (0.816, 0.744), (0.849, 0.716)],
        "bed": [(0.298, -0.472), (0.365, -0.482), (0.460, -0.495), (0.531, -0.501), (0.590, -0.502), (0.668, -0.499), (0.724, -0.496), (0.821, -0.487), (0.870, -0.474)],
        "tail": [(0.383, -2.039), (0.557, -2.036), (0.748, -2.034), (0.897, -2.032)],
        "wing_inner": 0.645, "wing_top": 0.851,
        "seat": (0.063, -0.345, 0.94),  # x, z of the driver's hips; size against our driver
        "hip_height": 0.421, "floor": 0.30,
        "cage": -0.02,  # clear of the roof
        "steering": (-0.02, -0.085),  # the wheel comes to the driver's hands: x, y
        "pieces": {
            "FrontBumper": ["BUMPER_FRONT"], "RearBumper": ["BUMPER_REAR"], "HoodPanel": ["Hood"],
            "TrunkPanel": ["DOOR_TRUNK", "Door_trunk_inner", "Numberplates"],
        },
        # Loose bits of the frame that go with a piece: boxes they lie in.
        "bits": {
            "MirrorL": [((0.40, 0.81, -0.88), (0.55, 1.02, -0.72))],
            "Exhaust": [((-0.80, 0.17, -0.72), (1.11, 0.35, 0.13))],
            "WingFL": [((0.99, 0.26, -0.86), (1.98, 0.70, -0.71)), ((0.79, 0.49, -0.83), (1.0, 0.56, -0.80))],
            "WingFR": [((0.99, 0.26, 0.71), (1.98, 0.70, 0.86)), ((0.79, 0.49, 0.80), (1.0, 0.56, 0.83))],
            "WingRL": [((-2.0, 0.30, -0.86), (-0.95, 0.70, -0.72))],
            "WingRR": [((-2.0, 0.30, 0.72), (-0.95, 0.70, 0.86))],
        },
        # name: zone, hinge, free end, axis, lets go at, falls off at, furthest (rad), air, lid, tears, end
        "hang": [
            ("FrontBumper", 0, (2.20, 0.505, 0.74), (2.20, 0.505, -0.74), "z", 50, 12, 1.00, 0.0, False, False, -1),
            ("RearBumper", 1, (-2.20, 0.405, 0.74), (-2.20, 0.405, -0.74), "z", 50, 12, 1.00, 0.0, False, False, -1),
            ("HoodPanel", 0, (0.83, 0.865, 0.0), (2.02, 0.765, 0.0), "x", 60, 16, 1.45, 1.0, True, False, -1),
            ("TrunkPanel", 1, (-2.20, 0.500, 0.0), (-2.10, 0.898, 0.0), "x", 58, 12, 1.95, 0.0, False, False, -1),
            ("WingFL", 6, (0.76, None, -0.82), (2.00, None, -0.82), "y", -1, 80, 0.10, 0.0, False, True, 0),
            ("WingFR", 7, (0.76, None, 0.82), (2.00, None, 0.82), "y", -1, 80, 0.10, 0.0, False, True, 0),
            ("WingRL", 8, (-0.50, None, -0.82), (-2.03, None, -0.82), "y", -1, 80, 0.10, 0.0, False, True, 1),
            ("WingRR", 9, (-0.50, None, 0.82), (-2.03, None, 0.82), "y", -1, 80, 0.10, 0.0, False, True, 1),
            ("MirrorL", 2, (0.48, 0.84, -0.75), (0.48, 0.95, -0.85), "z", 70, 35, 1.75, 0.0, False, False, -1),
            ("Exhaust", 1, (1.08, 0.30, -0.05), (-0.70, 0.22, -0.55), "x", 48, 20, 1.00, 0.0, False, False, -1),
        ],
    },
}

CELL = 5000.0  # corners closer than 0.2 mm are one


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


class Model:
    """The meshes of a GLB with every node's transform applied."""

    KINDS = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}
    WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}

    def __init__(self, path):
        self.data = open(path, "rb").read()
        length = struct.unpack_from("<I", self.data, 12)[0]
        self.json = json.loads(self.data[20:20 + length])
        self.start = 28 + length
        self.parts = []
        for root in self.json["scenes"][self.json.get("scene", 0)]["nodes"]:
            self.walk(root, np.eye(4))

    def accessor(self, index):
        a = self.json["accessors"][index]
        view = self.json["bufferViews"][a["bufferView"]]
        kind, width = np.dtype(self.KINDS[a["componentType"]]), self.WIDTHS[a["type"]]
        row = kind.itemsize * width
        step = view.get("byteStride", row)
        at = self.start + view.get("byteOffset", 0) + a.get("byteOffset", 0)
        raw = np.frombuffer(self.data, np.uint8, step * (a["count"] - 1) + row, at)
        rows = np.lib.stride_tricks.as_strided(raw, (a["count"], row), (step, 1))
        return np.ascontiguousarray(rows).view(kind).reshape(a["count"], width)

    def walk(self, index, matrix):
        node = self.json["nodes"][index]
        if "matrix" in node:
            matrix = matrix @ np.array(node["matrix"], float).reshape(4, 4).T
        elif "rotation" in node or "scale" in node or "translation" in node:
            x, y, z, w = node.get("rotation", (0, 0, 0, 1))
            own = np.eye(4)
            own[:3, :3] = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                                    [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                                    [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]) * np.array(node.get("scale", (1, 1, 1)))
            own[:3, 3] = node.get("translation", (0, 0, 0))
            matrix = matrix @ own
        if "mesh" in node:
            for p in self.json["meshes"][node["mesh"]]["primitives"]:
                at = p["attributes"]
                points = self.accessor(at["POSITION"]).astype(float) @ matrix[:3, :3].T + matrix[:3, 3]
                normals = unit(self.accessor(at["NORMAL"]).astype(float) @ np.linalg.inv(matrix[:3, :3]))
                uvs = self.accessor(at["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in at else np.zeros((len(points), 2))
                colors = np.ones((len(points), 4))
                if "COLOR_0" in at:
                    colors = self.accessor(at["COLOR_0"]).astype(float)
                    colors = colors / (1.0 if self.json["accessors"][at["COLOR_0"]]["componentType"] == 5126 else 255.0 if colors.max() < 256 else 65535.0)
                corners = np.hstack([points, normals, uvs, colors])
                self.parts.append((node["name"], self.json["materials"][p["material"]]["name"], corners[self.accessor(p["indices"]).reshape(-1, 3)]))
        for child in node.get("children", []):
            self.walk(child, matrix)

    def find(self, *names):
        return [p for p in self.parts if any(n in p[0] for n in names)]

    def picture(self, material, *keys):
        m = next(m for m in self.json["materials"] if material in m["name"])
        for key in keys:
            m = m.get(key, {})
        if "index" not in m:
            return None
        view = self.json["bufferViews"][self.json["images"][self.json["textures"][m["index"]]["source"]]["bufferView"]]
        at = self.start + view.get("byteOffset", 0)
        return Image.open(io.BytesIO(self.data[at:at + view["byteLength"]]))


# Triangles are arrays of n x 3 corners x 12: point, normal, uv, colour.

def spots(triangles):
    """A number for each corner, the same wherever corners touch."""
    keys = np.round(triangles[:, :, :3] * CELL).astype(np.int64).reshape(-1, 3)
    return np.unique(keys, axis=0, return_inverse=True)[1].reshape(-1, 3)


def loose_bits(triangles):
    """Splits a mesh into the parts that touch."""
    at = spots(triangles)
    parent = list(range(at.max() + 1))

    def top(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b, c in at:
        parent[top(b)] = top(a)
        parent[top(c)] = top(a)
    own = np.array([top(a) for a in at[:, 0]])
    return [triangles[own == k] for k in dict.fromkeys(own)]


def halfway_round(a, b):
    """The point between two of a wheel's: along the circle, not across it."""
    ra, rb = np.hypot(a[1], a[2]), np.hypot(b[1], b[2])
    middle = (a + b) * 0.5
    if min(ra, rb) > 0.02:
        across = math.hypot(middle[1], middle[2])
        if across > 0.75 * min(ra, rb):
            middle[1:3] *= (ra + rb) * 0.5 / across
    middle[3:6] = unit(middle[3:6])
    return middle


def split(triangles, longest, halfway=None):
    """Halves edges until none is longer. Neighbours always agree on an edge,
    so no cracks open. A curved surface stays curved (as PN triangles do):
    at its corners an edge leaves at right angles to the normals there."""
    for _ in range(8):
        at = spots(triangles)
        facing = {}
        for k in range(3):
            for t in range(len(triangles)):
                i, j = at[t, k], at[t, (k + 1) % 3]
                ends = facing.setdefault((min(i, j), max(i, j)), ([], []))
                ends[0 if i < j else 1].append(triangles[t, k, 3:6])
                ends[1 if i < j else 0].append(triangles[t, (k + 1) % 3, 3:6])
        done, more = [], False
        for t, corners in enumerate(triangles):
            middle = [None, None, None]
            for k in range(3):
                a, b = corners[k], corners[(k + 1) % 3]
                along = b[:3] - a[:3]
                if along @ along <= longest * longest:
                    continue
                more = True
                if halfway:
                    middle[k] = halfway(a, b)
                    continue
                m = (a + b) * 0.5
                i, j = at[t, k], at[t, (k + 1) % 3]
                ends = facing[(min(i, j), max(i, j))]
                # Only where both sides agree which way the surface faces.
                if all(np.ptp(np.array(e), axis=0).max() < 0.02 for e in ends) and a[3:6] @ b[3:6] > 0.5:
                    m[:3] -= ((along @ a[3:6]) * a[3:6] - (along @ b[3:6]) * b[3:6]) / 8.0
                m[3:6] = unit(m[3:6])
                middle[k] = m
            cut = [k for k in range(3) if middle[k] is not None]
            if not cut:
                done.append(corners)
            elif len(cut) == 3:
                x, y, z = middle
                done += [np.array(c) for c in ((corners[0], x, z), (x, corners[1], y), (z, y, corners[2]), (x, y, z))]
            elif len(cut) == 1:
                k = cut[0]
                a, b, c = corners[k], corners[(k + 1) % 3], corners[(k + 2) % 3]
                done += [np.array((a, middle[k], c)), np.array((middle[k], b, c))]
            else:
                k = next(k for k in range(3) if middle[k] is None)
                a, b, c = corners[k], corners[(k + 1) % 3], corners[(k + 2) % 3]
                p, q = middle[(k + 1) % 3], middle[(k + 2) % 3]  # on bc and ca
                done += [np.array((a, b, p)), np.array((a, p, q)), np.array((q, p, c))]
        triangles = np.array(done)
        if not more:
            break
    return triangles


def clip(triangles, distance):
    """What lies where distance(points) > 0, and the rest."""
    sides = ([], [])
    far = distance(triangles[:, :, :3].reshape(-1, 3)).reshape(-1, 3)
    for corners, d in zip(triangles, far):
        if d.min() >= 0.0 or d.max() <= 0.0:
            sides[0 if d.max() > 0.0 else 1].append(corners)
            continue
        polygons = ([], [])
        for k in range(3):
            a, b, da, db = corners[k], corners[(k + 1) % 3], d[k], d[(k + 1) % 3]
            for side, s in ((0, da), (1, -da)):
                if s >= 0.0:
                    polygons[side].append(a)
            if da * db < 0.0:
                # The same way round for both triangles on this edge.
                first, last, df, dl = (a, b, da, db) if tuple(a[:3]) < tuple(b[:3]) else (b, a, db, da)
                m = first + (last - first) * (df / (df - dl))
                m[3:6] = unit(m[3:6])
                polygons[0].append(m)
                polygons[1].append(m)
        for side in (0, 1):
            for k in range(2, len(polygons[side])):
                sides[side].append(np.array((polygons[side][0], polygons[side][k - 1], polygons[side][k])))
    return [np.array(s).reshape(-1, 3, 12) for s in sides]


class Fit:
    """From the model's space to the car's."""

    def __init__(self, car):
        self.car = car
        self.scale = 2.0 * AXLE / (car["front_axle"] - car["rear_axle"])
        self.middle = (car["front_axle"] + car["rear_axle"]) * 0.5

    def points(self, p, lift=True, arches=True):
        c = self.car
        out = np.stack([p[:, 2] * self.scale * c["widen"], (p[:, 1] - c["axle_height"]) * self.scale + WHEEL_REST + (c["lift"] if lift else 0.0), (self.middle - p[:, 0]) * self.scale], axis=1)
        reach, wanted, end = c["arch"]
        for side, more in ((-1.0, c["overhang"][0]), (1.0, c["overhang"][1])):
            past = np.maximum(out[:, 2] * side - AXLE - wanted, 0.0)
            out[:, 2] += side * past * (more - 1.0)
        if arches:
            for z in (-AXLE, AXLE):
                y = WHEEL_REST + 0.02
                dy, dz = out[:, 1] - y, out[:, 2] - z
                r = np.maximum(np.hypot(dy, dz), 1e-6)
                to = np.where(r < reach, r + wanted - reach, wanted + (r - reach) * (end - wanted) / (end - reach))
                part = np.where(r < end, 1.0, 0.0) * smooth(0.5, 0.62, np.abs(out[:, 0])) * smooth(-0.55, -0.35, out[:, 1]) * smooth(0.15, 0.3, r)
                push = 1.0 + (to / r - 1.0) * part
                out[:, 1], out[:, 2] = y + dy * push, z + dz * push
        return out

    def place(self, triangles, **how):
        p = triangles[:, :, :3].reshape(-1, 3)
        n = triangles[:, :, 3:6].reshape(-1, 3)
        out = triangles.copy()
        # Two directions in the surface, carried along, give its new normal.
        a = unit(np.cross(n, np.where(np.abs(n[:, :1]) > 0.7, [[0.0, 1.0, 0.0]], [[1.0, 0.0, 0.0]])))
        b = np.cross(n, a)
        e = 1e-4
        to = lambda q: self.points(q, **how)
        turned = unit(np.cross(to(p + a * e) - to(p - a * e), to(p + b * e) - to(p - b * e)))
        out[:, :, :3] = to(p).reshape(-1, 3, 3)
        out[:, :, 3:6] = turned.reshape(-1, 3, 3)
        return out

    def spot(self, at):
        return self.points(np.array([[at[0], 0.0 if at[1] is None else at[1], at[2]]]), arches=False)[0] * (1.0, 0.0 if at[1] is None else 1.0, 1.0)


class Pieces(dict):
    def add(self, piece, slot, triangles):
        if len(triangles):
            self.setdefault(piece, {}).setdefault(slot, []).append(triangles)


def cut_skin(car, skin):
    """The painted shell, with the wings taken out of it along the gaps."""
    gap = lambda name: (lambda p: p[:, 0] - np.interp(p[:, 1], *zip(*car[name])))
    front, rest = clip(skin, gap("door"))
    front, cowl = clip(front, lambda p: np.abs(p[:, 2]) - car["wing_inner"])
    found = {"WingFL": front[front[:, :, 2].mean(1) < 0], "WingFR": front[front[:, :, 2].mean(1) > 0]}
    cabin, rear = clip(rest, gap("bed"))
    side, tail = clip(rear, gap("tail"))
    side, rail = clip(side, lambda p: car["wing_top"] - p[:, 1])
    outer = np.abs(side[:, :, 2]).mean(1) > car["wing_inner"]
    found["WingRL"] = side[outer & (side[:, :, 2].mean(1) < 0)]
    found["WingRR"] = side[outer & (side[:, :, 2].mean(1) > 0)]
    found[""] = np.concatenate([cowl, cabin, tail, rail, side[~outer]])
    return found


def in_gaps(car, triangles):
    """Which triangles are the walls of a gap between panels: no paint or light gets there."""
    p = triangles[:, :, :3]
    inside = np.zeros(len(triangles), bool)
    for name in ("door", "bed", "tail"):
        inside |= (np.abs(p[:, :, 0] - np.interp(p[:, :, 1], *zip(*car[name]))) < 0.011).all(1)
    return inside & (np.abs(p[:, :, 2]).min(1) > 0.5)


def driver(car, fit):
    """Our own driver, out of a car that export_cars.gd wrote, in this one's seat."""
    cab = next(t for name, material, t in Model(os.path.join(ROOT, "Art", "Sedan.glb")).parts if name == "Sedan_Inside" and material.startswith("Cab"))
    hip = np.array([-0.396, -0.063, 0.05])
    kept = []
    for bit in loose_bits(cab):
        low, high = bit[:, :, :3].min((0, 1)), bit[:, :, :3].max((0, 1))
        seat = len(bit) in (16, 56, 84, 104, 140, 336)
        hub = len(bit) == 120 and low[2] < -0.44 and high[2] < -0.39 and low[0] > -0.45 and high[0] < -0.35
        if low[0] > -0.70 and high[0] < -0.09 and low[1] > -0.385 and high[2] < 0.27 and not seat and not hub and not (high[2] < -0.5 and low[1] > 0.3):
            kept.append(bit)
    body = np.concatenate(kept)
    x, z, size = car["seat"]
    to = fit.points(np.array([[x, car["hip_height"], z]]), arches=False)[0]
    body[:, :, :3] = (body[:, :, :3] - hip) * size + to
    # Boots on the floor, not through it.
    floor, shin = fit.points(np.array([[x, car["floor"], z]]), arches=False)[0][1], to[1] - 0.05
    y = body[:, :, 1]
    body[:, :, 1] = np.where(y < shin, shin + (y - shin) * min(1.0, (shin - floor) / (shin - y.min())), y)
    print("driver: %d parts, hips at %s, top %.2f" % (len(kept), to.round(2), body[:, :, 1].max()))
    return body


def write(path, name, pieces):
    out = {"asset": {"version": "2.0", "generator": "fit_car.py"}, "scene": 0, "scenes": [{"nodes": [0]}],
           "nodes": [{"name": name + "Car", "children": []}], "meshes": [], "materials": [], "accessors": [], "bufferViews": []}
    blob = bytearray()

    def store(array, width, target, limits=False):
        out["bufferViews"].append({"buffer": 0, "byteOffset": len(blob), "byteLength": array.nbytes, "target": target})
        blob.extend(array.tobytes())
        blob.extend(b"\0" * (-len(blob) % 4))
        a = {"bufferView": len(out["bufferViews"]) - 1, "componentType": 5125 if array.dtype == np.uint32 else 5126, "count": len(array), "type": width}
        if limits:
            a["min"], a["max"] = array.min(0).tolist(), array.max(0).tolist()
        out["accessors"].append(a)
        return len(out["accessors"]) - 1

    slots = []
    for piece, surfaces in pieces.items():
        primitives, count = [], 0
        for slot, parts in surfaces.items():
            corners = np.concatenate(parts).reshape(-1, 12)
            same, index = np.unique(np.round(corners, 6), axis=0, return_inverse=True)
            index = index.reshape(-1, 3)
            index = index[(index[:, 0] != index[:, 1]) & (index[:, 1] != index[:, 2]) & (index[:, 2] != index[:, 0])]
            if slot not in slots:
                slots.append(slot)
                out["materials"].append({"name": slot, "doubleSided": True})
            same = same.astype(np.float32)
            primitives.append({"attributes": {"POSITION": store(same[:, :3], "VEC3", 34962, True), "NORMAL": store(unit(same[:, 3:6]).astype(np.float32), "VEC3", 34962),
                                              "TEXCOORD_0": store(same[:, 6:8], "VEC2", 34962), "COLOR_0": store(same[:, 8:12], "VEC4", 34962)},
                               "indices": store(index.reshape(-1).astype(np.uint32), "SCALAR", 34963), "material": slots.index(slot)})
            count += len(index)
        label = name + ("_" + piece if piece else "")
        out["meshes"].append({"name": label, "primitives": primitives})
        out["nodes"].append({"name": label, "mesh": len(out["meshes"]) - 1})
        out["nodes"][0]["children"].append(len(out["nodes"]) - 1)
        points = np.concatenate([np.concatenate(p) for p in surfaces.values()])[:, :, :3]
        print("%-18s %6d triangles  %s .. %s  %s" % (label, count, points.min((0, 1)).round(2), points.max((0, 1)).round(2), "/".join(surfaces)))
    out["buffers"] = [{"byteLength": len(blob)}]
    text = json.dumps(out, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(blob)))
        f.write(struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(blob), 0x004E4942) + blob)


def write_table(path, car, fit):
    lines = ["// SPDX-License-Identifier: GPL-3.0-or-later", "// Written by unreal/Scripts/fit_car.py: how the loose pieces hang (dh::port::PieceSpec)."]
    three = lambda v: "{%s}" % ", ".join("%.4f" % (x + 0.0) for x in v)
    for name, zone, hinge, end, axis, dangle, drop, most, air, lid, tears, end_zone in car["hang"]:
        at, to = fit.spot(hinge), fit.spot(end)
        lines.append('{%d, "%s", %d, %s, %s, %s, %.1f, %.1f, %.2f, %.2f, %s, %s, %d},' % (
            car["style"], name, zone, three(at), three(to - at), three([float(axis == a) for a in "xyz"]), dangle, drop, most, air,
            str(lid).lower(), str(tears).lower(), end_zone))
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def write_textures(folder, model):
    os.makedirs(folder, exist_ok=True)
    pbr = "pbrMetallicRoughness"
    for name, material in (("frame", "UCB_BOTTOM"), ("seats", "Interiors"), ("wheel", "Tire"), ("lights", "Lights_and_Glass")):
        model.picture(material, pbr, "baseColorTexture").convert("RGB").save(os.path.join(folder, name + "_color.jpg"), quality=92)
        rough = model.picture(material, pbr, "metallicRoughnessTexture")
        if rough is not None:  # occlusion, roughness, metal
            rough.convert("RGB").save(os.path.join(folder, name + "_orm.jpg"), quality=92)
    for name, material in (("plate", "Numberplates"), ("badge", "Carbadges")):
        picture = model.picture(material, pbr, "baseColorTexture").convert("RGBA")
        picture.thumbnail((1024, 1024), Image.LANCZOS)
        picture.save(os.path.join(folder, name + "_color.png"), optimize=True)


def main():
    name, path = sys.argv[1], sys.argv[2]
    car = CARS[name]
    model, fit, pieces = Model(path), Fit(car), Pieces()
    slot_of = lambda material: next(slot for key, slot in car["slots"].items() if key in material)

    bodies = model.find(car["skin"])
    for piece, triangles in cut_skin(car, split(bodies[0][2], 0.085)).items():
        gaps, placed = in_gaps(car, triangles), fit.place(triangles)
        placed[gaps, :, 8:11] = 0.01
        pieces.add(piece, slot_of(bodies[0][1]), placed[~gaps])
        pieces.add(piece, "Trim", placed[gaps])
    for label, material, triangles in model.find(car["frame"]):
        whole = []
        for bit in loose_bits(triangles):
            low, high = bit[:, :, :3].min((0, 1)), bit[:, :, :3].max((0, 1))
            own = next((p for p, boxes in car["bits"].items() for a, b in boxes if (low >= a).all() and (high <= b).all()), "")
            pieces.add(own, slot_of(material), fit.place(split(bit, 0.12))) if own else whole.append(bit)
        pieces.add("", slot_of(material), fit.place(split(np.concatenate(whole), 0.16)))
    for piece, names in car["pieces"].items():
        for label, material, triangles in model.find(*names):
            pieces.add(piece, slot_of(material), fit.place(split(triangles, 0.09)))
    for label, material, triangles in model.find("Badges"):
        if "DOOR_TRUNK" in label:
            continue  # with the tailgate already
        for bit in loose_bits(triangles):
            at = bit[:, :, :3].mean((0, 1))
            own = "" if "Front_Plate" in label else ("WingFL" if at[2] < 0 else "WingFR")
            pieces.add(own, slot_of(material), fit.place(bit))
    for label, material, triangles in model.find(*car["bends"]):
        if "Badges" in label:
            continue
        slot = slot_of(material)
        if slot == "LampsLit":
            triangles = triangles.copy()
            triangles[:, :, 11] = 1.0 if "Headlights" in label else 0.7 if "Brakelights" in label or "Taillights" in label else 0.0
        placed = fit.place(split(triangles, 0.09 if slot == "Paint" else 0.16))
        if "Steering" in label:
            placed[:, :, :3] += (0.0, car["steering"][1], -car["steering"][0])
        pieces.add("", slot, placed)
    for label, material, triangles in model.find(*car["stiff"]):
        placed = fit.place(triangles, lift="Suspension" not in label, arches=False)
        if "Rollcage" in label:
            placed[:, :, 1] += car["cage"]
        pieces.add("Inside", slot_of(material), placed)
    pieces.add("Inside", "Cab", driver(car, fit))

    # One wheel, facing right; the car turns it round for its left side.
    label, material, wheel = model.find(car["wheel"])[0]
    middle = (wheel[:, :, :3].max((0, 1)) + wheel[:, :, :3].min((0, 1))) * 0.5
    size = wheel[:, :, :3].max((0, 1)) - wheel[:, :, :3].min((0, 1))
    turned = wheel.copy()
    for k, factor in ((0, 1.0), (3, 0.0)):
        v = wheel[:, :, k:k + 3] - middle * factor
        turned[:, :, k:k + 3] = np.stack([v[:, :, 2], v[:, :, 1], -v[:, :, 0]], axis=2)
    turned[:, :, :3] *= (WHEEL_WIDTH / size[2], 2.0 * WHEEL_RADIUS / size[1], 2.0 * WHEEL_RADIUS / size[0])
    pieces.add("Wheel", slot_of(material), split(turned, 0.05, halfway_round))

    write(os.path.join(ROOT, "Art", name + ".glb"), name, pieces)
    write_table(os.path.join(ROOT, "Source", "DemolitionHill", "Core", "src", "car_pieces", name + ".inc"), car, fit)
    write_textures(os.path.join(ROOT, "Art", car["folder"]), model)


main()
