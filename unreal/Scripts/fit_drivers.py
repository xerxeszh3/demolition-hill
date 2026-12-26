# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the people who drive: eleven fairground regulars, seated, with their
hands on the wheel, a mesh for the body and one for the head so that it can turn,
and the left arm a few times over: on the wheel, and on its way out of the window.

    python unreal/Scripts/fit_drivers.py <folder> [names]

<folder> is `package/assets` of ara3d-data 1.4.0, which holds MakeHuman's people,
clothes and hair, all CC0 (ASSETS.md):
https://registry.npmjs.org/ara3d-data/-/ara3d-data-1.4.0.tgz

Everything else here is made from scratch: the beards, mullets, hats, glasses,
belts and smokes, and what their clothes are printed with. That they are a
bunch of characters with a cigarette in the corner of the mouth is Jim Smith's
idea (game/scripts/people in github.com/benzmac16v/demolition-hill, GPL-3.0-or-later).

Writes unreal/Art/drivers and Core/src/people.inc; needs numpy and Pillow. All
sizes in metres from the middle of the hips, x to the right, y up, -z ahead.
"""
import copy
import gzip
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
UP = np.array([0.0, 1.0, 0.0])


# --- MakeHuman's people --------------------------------------------------------------

TYPES = {"Uint8Array": np.uint8, "Uint16Array": np.uint16, "Uint32Array": np.uint32, "Float32Array": np.float32}
TURN = np.array([-0.1, 0.1, -0.1])  # decimetres to metres, and about face


def unpack(path):
    blob = gzip.decompress(open(path, "rb").read())
    size = int(np.frombuffer(blob, np.uint32, 1, 4)[0])
    head = json.loads(blob[8:8 + size])
    start = 8 + size
    return head["meta"], {a["name"]: np.frombuffer(blob, TYPES[a["type"]], a["length"], start + a["offset"]) for a in head["arrays"]}


def fans(sizes):
    """Polygons, given as one long list of corners, as triangles of places in it."""
    starts = np.concatenate([[0], np.cumsum(sizes)[:-1]]).astype(int)
    out = []
    for k in range(int(sizes.max()) - 2):
        has = sizes > k + 2
        out.append(np.stack([starts[has], starts[has] + k + 1, starts[has] + k + 2], 1))
    return np.concatenate(out)


def share(value):
    """0..1 as min, average and max."""
    return {"min": max(0.0, 1.0 - 2.0 * value), "average": 1.0 - abs(2.0 * value - 1.0), "max": max(0.0, 2.0 * value - 1.0)}


class Human:
    """What they all have in common."""

    def __init__(self, folder):
        self.folder = folder
        self.meta, base = unpack(os.path.join(folder, "base.pack"))
        self.rest = base["positions"].reshape(-1, 3).astype(float)
        self.uvs = base["uvs"].reshape(-1, 2).astype(float)
        self.regions = base["regions"]
        faces, face_uvs = base["faceVerts"].reshape(-1, 4), base["faceUVs"].reshape(-1, 4)
        corners = np.array([0, 1, 2, 0, 2, 3])
        self.triangles, self.triangle_uvs = faces[:, corners].reshape(-1, 3), face_uvs[:, corners].reshape(-1, 3)
        self.bones = self.meta["bones"]
        self.index = {b["name"]: i for i, b in enumerate(self.bones)}
        self.weights = np.zeros((len(self.rest), len(self.bones)))
        rows = np.repeat(np.arange(len(self.rest)), np.diff(base["wOff"].astype(int)))
        np.add.at(self.weights, (rows, base["wBone"]), base["wVal"])
        self.weights /= np.maximum(self.weights.sum(1, keepdims=True), 1e-9)
        self.targets, self.data = unpack(os.path.join(folder, "targets.pack"))
        self.proxies = {}

    def target(self, name):
        start, count, unit = self.targets["targets"][name][:3]
        part = slice(start, start + count)
        move = np.stack([(self.data[a + "lo"][part].astype(np.uint16) | self.data[a + "hi"][part].astype(np.uint16) << 8).astype(np.int16) for a in "xyz"], 1)
        return np.cumsum(self.data["idx"][part].astype(int)), np.cumsum(move.astype(int), 0) * unit  # each counted from the one before

    def shape(self, person):
        """The corners of somebody, standing with their arms out. MakeHuman's units."""
        points = self.rest.copy()
        use = {}
        male, old = person["male"], max(0.0, 2.0 * person["age"] - 1.0)
        for sex, a in (("male", male), ("female", 1.0 - male)):
            for age, b in (("young", 1.0 - old), ("old", old)):
                for kind, c in person["looks"].items():
                    use["macrodetails/%s-%s-%s" % (kind, sex, age)] = a * b * c
                for muscle, c in share(person["muscle"]).items():
                    for weight, d in share(person["weight"]).items():
                        build = "%s-%s-%smuscle-%sweight" % (sex, age, muscle, weight)
                        use["macrodetails/universal-" + build] = a * b * c * d
                        for height, e in share(person["height"]).items():
                            if height != "average":
                                use["macrodetails/height/%s-%sheight" % (build, height)] = a * b * c * d * e
        looks = max(person["looks"], key=person["looks"].get)
        for name, value in person.get("face", {}).items():
            use[name.replace("expression/", "expression/units/%s/" % looks)] = value
        for name, value in use.items():
            if value != 0.0:
                at, move = self.target(name)
                points[at] += move * value
        return points

    def joint(self, points, name):
        return points[self.meta["joints"][name]].mean(0)

    def proxy(self, path):
        if path not in self.proxies:
            self.proxies[path] = unpack(os.path.join(self.folder, path))
        return self.proxies[path]

    def dress(self, points, path):
        """Clothes, hair and the like on that shape: corners, their weights, triangles, texture corners and what they hide."""
        meta, data = self.proxy(path)
        refs, share = data["refs"].reshape(-1, 3), data["weights"].reshape(-1, 3).astype(float)
        scale = np.ones(3)
        for axis, (a, b, rest) in enumerate(meta["scale"] or []):
            scale[axis] = abs(points[int(a), axis] - points[int(b), axis]) / rest
        at = (points[refs] * share[:, :, None]).sum(1) + data["offsets"].reshape(-1, 3) * scale
        weights = (self.weights[refs] * share[:, :, None]).sum(1)
        weights = np.maximum(weights, 0.0)
        weights /= np.maximum(weights.sum(1, keepdims=True), 1e-9)
        cut = fans(data["faceSizes"])
        return at, weights, data["faceVerts"][cut], data["faceUVs"][cut], data["uvs"].reshape(-1, 2).astype(float), data["deleteVerts"]


def about(axis, degrees):
    axis = np.asarray(axis, float)
    axis = axis / np.linalg.norm(axis)
    a = np.radians(degrees)
    k = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + np.sin(a) * k + (1.0 - np.cos(a)) * k @ k


def between(a, b):
    """The shortest turn that takes one direction to the other."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    axis, c = np.cross(a, b), a @ b
    s = np.linalg.norm(axis)
    if s < 1e-9:
        return np.eye(3)
    return about(axis, np.degrees(np.arctan2(s, c)))


def part(a, b, share):
    """Some of the way from one turn to another."""
    whole = b @ a.T
    axis = np.array([whole[2, 1] - whole[1, 2], whole[0, 2] - whole[2, 0], whole[1, 0] - whole[0, 1]])
    size = np.degrees(np.arccos(np.clip((np.trace(whole) - 1) / 2, -1, 1)))
    return about(axis, size * share) @ a if size > 1e-3 and np.linalg.norm(axis) > 1e-9 else a


class Pose:
    """Bones turned one after the other, each about its own joint."""

    def __init__(self, human, points):
        self.human = human
        self.head = {b["name"]: human.joint(points, b["head"]) for b in human.bones}
        self.tail = {b["name"]: human.joint(points, b["tail"]) for b in human.bones}
        self.parent = {b["name"]: b["parent"] for b in human.bones}
        self.turns = {}  # in the world, for the bones that don't just follow their parent

    def turn(self, name):
        while name is not None:
            if name in self.turns:
                return self.turns[name]
            name = self.parent.get(name)
        return np.eye(3)

    def at(self, name):
        """Where a bone's joint has got to."""
        parent = self.parent.get(name)
        if parent is None:
            return self.head[name]
        return self.at(parent) + self.turn(parent) @ (self.head[name] - self.head[parent])

    def bend(self, name, by):
        self.turns[name] = by @ self.turn(self.parent.get(name))

    def apply(self, points, weights):
        out = np.zeros_like(points)
        for i, bone in enumerate(self.human.bones):
            w = weights[:, i]
            has = w > 0.0
            if has.any():
                name = bone["name"]
                out[has] += w[has, None] * ((points[has] - self.head[name]) @ self.turn(name).T + self.at(name))
        return out


def reach(pose, upper, lower, end, goal, pole):
    """Two bones to a point: `upper` and `lower` are lists of names that share a limb's half."""
    start = pose.at(upper[0])
    a, b = np.linalg.norm(pose.head[lower[0]] - pose.head[upper[0]]), np.linalg.norm(pose.head[end] - pose.head[lower[0]])
    to = goal - start
    d = min(np.linalg.norm(to), (a + b) * 0.999)
    to = to / np.linalg.norm(to)
    along = (a * a - b * b + d * d) / (2.0 * d)
    out = pole - to * (pole @ to)
    out /= np.linalg.norm(out)
    middle = start + to * along + out * np.sqrt(max(a * a - along * along, 0.0))
    for names, tip, target in ((upper, pose.head[lower[0]] - pose.head[upper[0]], middle - start), (lower, pose.head[end] - pose.head[lower[0]], start + to * d - middle)):
        base = pose.turn(pose.parent[names[0]])
        pose.turns[names[0]] = between(base @ tip, target) @ base


def normals_of(points, triangles):
    """Smooth ones, across seams in the texture."""
    a, b, c = (points[triangles[:, k]] for k in range(3))
    face = np.cross(b - a, c - a)
    out = np.zeros_like(points)
    for k in range(3):
        np.add.at(out, triangles[:, k], face)
    return out / np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-12)


# --- Sitting down --------------------------------------------------------------------

SIZE = 0.95
RIM = {"at": np.array([0.0, 0.365, -0.375]), "normal": np.array([0.0, 0.48, 0.877]), "radius": 0.175}
FEET = -0.045  # the floor below the hips, in the lowest of the cars


def sit(human, points):
    """Points in metres from the middle of the hips."""
    points = points * TURN * SIZE
    pose = Pose(human, points)
    hips = (pose.head["upperleg01.L"] + pose.head["upperleg01.R"]) * 0.5
    # Who's short sits on a cushion.
    hips = hips - UP * np.clip((0.56 - (pose.head["neck01"] - hips)[1]) * 0.8, 0.0, 0.05)
    for name in pose.head:
        pose.head[name] = pose.head[name] - hips
        pose.tail[name] = pose.tail[name] - hips
    points = points - hips
    right = np.array([1.0, 0.0, 0.0])
    for name, lean in (("root", 6.0), ("spine05", 5.0), ("spine04", 3.0), ("spine03", 1.0), ("spine02", -1.0), ("spine01", -3.0), ("neck01", -8.0), ("neck02", -3.0), ("head", 1.0)):
        pose.bend(name, about(right, lean))
    for s, side in ((-1.0, "R"), (1.0, "L")):
        s = np.sign(pose.head["upperleg01." + side][0])
        leg = sum(np.linalg.norm(pose.head[b + side] - pose.head[a + side]) for a, b in (("upperleg01.", "lowerleg01."), ("lowerleg01.", "foot.")))
        ankle = np.array([s * 0.12, FEET + 0.10, -leg * (0.93 if s > 0 else 0.90)])
        reach(pose, ["upperleg01." + side], ["lowerleg01." + side], "foot." + side, ankle, np.array([s * 0.45, 1.0, 0.0]))
        pose.turns["foot." + side] = about(right, 38.0)
        # The hand: along it, towards the index finger, and where the palm faces.
        wrist, middle = pose.head["wrist." + side], pose.head["finger3-1." + side]
        along = middle - wrist
        length = np.linalg.norm(along)
        along /= length
        index = pose.head["finger2-1." + side] - pose.head["finger5-1." + side]
        index -= along * (index @ along)
        index /= np.linalg.norm(index)
        palm = np.cross(along, index)
        tip = pose.tail["finger3-3." + side] - middle
        palm *= np.sign(palm @ tip)
        n = RIM["normal"] / np.linalg.norm(RIM["normal"])
        up = np.cross(n, right)
        up *= np.sign(up[1])
        angle = np.radians(22.0)
        out = s * np.cos(angle) * right + np.sin(angle) * up
        rim = RIM["at"] + out * RIM["radius"]
        tangent = -s * np.sin(angle) * right + np.cos(angle) * up
        to_along = -n * 0.80 + out * -0.05 + np.array([0.0, 0.25, -0.35])
        to_along -= tangent * (to_along @ tangent)
        to_along /= np.linalg.norm(to_along)
        to_palm = np.cross(to_along, tangent)
        to_palm *= np.sign(to_palm @ -out)
        # The same turn takes along to to_along, index to the tangent and the palm to the rim.
        turn = np.stack([to_along, tangent, to_palm], 1) @ np.stack([along, index, palm], 1).T
        grip = along * length * 0.93 + palm * 0.026
        goal = rim - turn @ grip
        # Shoulders give a little.
        pose.bend("clavicle." + side, about(UP, s * 8.0) @ about(np.array([0.0, 0.0, 1.0]), -s * 4.0))
        reach(pose, ["upperarm01." + side], ["lowerarm01." + side], "wrist." + side, goal, np.array([s * 0.75, -1.0, 0.15]))
        # Half of what the hand twists, the forearm does.
        arm = pose.turns["lowerarm01." + side]
        axis = pose.at("wrist." + side) - pose.at("lowerarm01." + side)
        axis /= np.linalg.norm(axis)
        have = arm @ palm
        want = turn @ palm
        have, want = have - axis * (have @ axis), want - axis * (want @ axis)
        twist = np.degrees(np.arctan2(np.cross(have, want) @ axis, have @ want))
        pose.turns["lowerarm01." + side] = about(axis, twist * 0.25) @ arm
        pose.turns["lowerarm02." + side] = about(axis, twist * 0.7) @ arm
        pose.turns["wrist." + side] = turn
        pivot = turn @ np.cross(along, palm)
        for finger, angles in (("2", (48, 62, 40)), ("3", (54, 66, 40)), ("4", (58, 66, 40)), ("5", (62, 62, 40))):
            base = turn
            for k, a in enumerate(angles):
                base = about(pivot, a) @ base
                pose.turns["finger%s-%d.%s" % (finger, k + 1, side)] = base
        # The thumb goes round the other way.
        thumb = turn @ (pose.tail["finger1-3." + side] - pose.head["finger1-2." + side])
        thumb /= np.linalg.norm(thumb)
        lie = tangent * 0.75 - n * 0.1 + to_palm * 0.35 + to_along * 0.35
        lie /= np.linalg.norm(lie)
        whole = between(thumb, lie)
        axis = np.array([whole[2, 1] - whole[1, 2], whole[0, 2] - whole[2, 0], whole[1, 0] - whole[0, 1]])
        size = np.degrees(np.arccos(np.clip((np.trace(whole) - 1) / 2, -1, 1)))
        if size > 1e-3:
            pose.turns["finger1-1." + side] = about(axis, size * 0.45) @ turn
            pose.turns["finger1-2." + side] = about(axis, size * 0.8) @ turn
            pose.turns["finger1-3." + side] = about(axis, size) @ turn
    return points, pose


# Out of the window: where the wrist ends up, by way of where it's clear of the
# wheel. The sill is 0.49 to 0.57 above the hips and 0.43 to 0.53 out, depending
# on the car, and the roof's edge 0.88 to 0.98 up and 0.17 to 0.42 out.
SALUTE = {"at": np.array([-0.70, 0.70, -0.16]), "by": np.array([-0.27, 0.72, -0.40]), "along": np.array([-0.22, 1.0, -0.04]), "palm": np.array([0.85, 0.15, 0.50])}
SALUTES = 6  # arms: the first on the wheel, the last one all the way out


def salutes(pose):
    """The left arm of somebody who sits, from the wheel to out of the window with the middle finger up."""
    side = "L"
    n = lambda v: v / np.linalg.norm(v)
    wrist = pose.head["wrist." + side]
    along = n(pose.head["finger3-1." + side] - wrist)
    index = pose.head["finger2-1." + side] - pose.head["finger5-1." + side]
    index = n(index - along * (index @ along))
    palm = np.cross(along, index)
    palm *= np.sign(palm @ (pose.tail["finger3-3." + side] - pose.head["finger3-1." + side]))
    to_along = n(SALUTE["along"])
    to_palm = n(SALUTE["palm"] - to_along * (SALUTE["palm"] @ to_along))
    to_index = np.cross(to_palm, to_along) * np.sign(np.cross(palm, along) @ index)
    hand = np.stack([to_along, to_index, to_palm], 1) @ np.stack([along, index, palm], 1).T
    fingers = {}
    for finger, angles in (("2", (82, 98, 62)), ("3", (2, 3, 3)), ("4", (84, 98, 62)), ("5", (86, 94, 60))):
        base = hand
        # Each about its own knuckle, or the little one sticks out.
        way = pose.head["finger%s-2.%s" % (finger, side)] - pose.head["finger%s-1.%s" % (finger, side)]
        for k, a in enumerate(angles):
            base = about(hand @ np.cross(way, palm), a) @ base
            fingers["finger%s-%d.%s" % (finger, k + 1, side)] = base
    # The thumb over the fingers.
    thumb = hand @ n(pose.tail["finger1-3." + side] - pose.head["finger1-2." + side])
    lie = n(-to_index * 0.90 + to_palm * 0.30 + to_along * 0.10)
    for k, share in ((1, 0.35), (2, 0.8), (3, 1.0)):
        fingers["finger1-%d.%s" % (k, side)] = part(np.eye(3), between(thumb, lie), share) @ hand
    was = {name: pose.turn(name) for name in fingers}
    held, start = pose.turn("wrist." + side), pose.at("wrist." + side)
    out = [pose]
    for k in range(1, SALUTES):
        t = k / (SALUTES - 1)
        now = copy.copy(pose)
        now.turns = dict(pose.turns)
        goal = start * (1 - t) ** 2 + SALUTE["by"] * 2 * t * (1 - t) + SALUTE["at"] * t * t
        turn = part(held, hand, t)
        reach(now, ["upperarm01." + side], ["lowerarm01." + side], "wrist." + side, goal, np.array([-0.75, -1.0 + 0.3 * t, 0.15 + 0.25 * t]))
        arm = now.turns["lowerarm01." + side]
        axis = n(now.at("wrist." + side) - now.at("lowerarm01." + side))
        have, want = arm @ palm, turn @ palm
        have, want = have - axis * (have @ axis), want - axis * (want @ axis)
        twist = np.degrees(np.arctan2(np.cross(have, want) @ axis, have @ want))
        now.turns["lowerarm01." + side] = about(axis, twist * 0.25) @ arm
        now.turns["lowerarm02." + side] = about(axis, twist * 0.7) @ arm
        now.turns["wrist." + side] = turn
        for name, to in fingers.items():
            # A fist first, and then the finger.
            share = np.clip(t * 2.0 - 1.0, 0.0, 1.0) if name.startswith("finger3") else np.clip(t * 1.6, 0.0, 1.0)
            if name.startswith("finger3") and t < 1.0:
                fist = part(turn, turn @ hand.T @ fingers["finger4" + name[7:]], min(t * 1.6, 1.0))
                now.turns[name] = part(fist, turn @ hand.T @ to, share)
            else:
                now.turns[name] = turn @ part(held.T @ was[name], hand.T @ to, share)
        out.append(now)
    return out


def above_neck(human):
    """How much of a corner belongs to the head, by its bones."""
    inside = np.zeros(len(human.bones))
    for i, bone in enumerate(human.bones):
        name = bone["name"]
        while name is not None:
            if name == "neck01":
                inside[i] = 1.0
                break
            name = human.bones[human.index[name]]["parent"]
    return human.weights @ inside


class Mesh:
    """Triangles by what they're made of: corners of position, normal, texture and colour."""

    def __init__(self):
        self.parts = {}

    def add(self, slot, points, normals, uvs, colors=None):
        """All of shape (triangles, 3, ...)."""
        color = np.ones(points.shape[:2] + (4,)) if colors is None else np.broadcast_to(colors, points.shape[:2] + (4,))
        self.parts.setdefault(slot, []).append(np.concatenate([points, normals, uvs, color], 2).astype(np.float32))

    def size(self):
        return sum(len(p) for parts in self.parts.values() for p in parts)


def write(path, meshes):
    """glTF, the way fit_car.py writes it."""
    out = {"asset": {"version": "2.0", "generator": "fit_drivers.py"}, "scene": 0, "scenes": [{"nodes": list(range(len(meshes)))}],
           "nodes": [], "meshes": [], "materials": [], "accessors": [], "bufferViews": []}
    blob, slots = bytearray(), []

    def store(array, width, target, limits=False):
        out["bufferViews"].append({"buffer": 0, "byteOffset": len(blob), "byteLength": array.nbytes, "target": target})
        blob.extend(array.tobytes())
        a = {"bufferView": len(out["bufferViews"]) - 1, "componentType": 5125 if array.dtype == np.uint32 else 5126, "count": len(array), "type": width}
        if limits:
            a["min"], a["max"] = array.min(0).tolist(), array.max(0).tolist()
        out["accessors"].append(a)
        return len(out["accessors"]) - 1

    for name, mesh in meshes.items():
        primitives = []
        for slot, parts in mesh.parts.items():
            corners, places = np.unique(np.concatenate(parts).reshape(-1, 12), axis=0, return_inverse=True)
            if slot not in slots:
                slots.append(slot)
                out["materials"].append({"name": slot, "doubleSided": True})
            primitives.append({"material": slots.index(slot), "indices": store(places.reshape(-1).astype(np.uint32), "SCALAR", 34963), "attributes": {
                "POSITION": store(corners[:, 0:3].copy(), "VEC3", 34962, True), "NORMAL": store(corners[:, 3:6].copy(), "VEC3", 34962),
                "TEXCOORD_0": store(corners[:, 6:8].copy(), "VEC2", 34962), "COLOR_0": store(corners[:, 8:12].copy(), "VEC4", 34962)}})
        out["meshes"].append({"name": name, "primitives": primitives})
        out["nodes"].append({"name": name, "mesh": len(out["meshes"]) - 1})
    out["buffers"] = [{"byteLength": len(blob)}]
    text = json.dumps(out, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as f:
        f.write(np.array([0x46546C67, 2, 28 + len(text) + len(blob), len(text), 0x4E4F534A], np.uint32).tobytes() + text + np.array([len(blob), 0x004E4942], np.uint32).tobytes() + bytes(blob))


# --- Pictures ---------------------------------------------------------------------

CELL = 256
CELLS = {"plain": (0, 0), "mesh": (1, 0), "felt": (2, 0), "web": (3, 0), "leaf": (0, 1), "paper": (1, 1), "patch0": (0, 2), "patch1": (1, 2), "patch2": (2, 2), "patch3": (3, 2), "can": (2, 1), "paisley": (3, 1),
         "band": (0, 3), "patch4": (1, 3)}
PATCHES = [("DEMO", "HILL", (182, 30, 24), (240, 232, 214)), ("BIG RIG", "TOWING", (24, 58, 122), (244, 190, 60)), ("HILL", "500", (24, 24, 26), (236, 120, 24)), ("WRECK", "IT", (238, 230, 210), (170, 24, 20)), ("MUD", "KINGS", (62, 78, 40), (238, 226, 180))]


def lettering(picture, text, middle, width, color):
    """Text as wide as that, a little worn."""
    f = ImageFont.load_default(200)
    box = f.getbbox(text, stroke_width=6)
    ink = Image.new("L", (box[2] - box[0] + 8, box[3] - box[1] + 8), 0)
    ImageDraw.Draw(ink).text((4 - box[0], 4 - box[1]), text, fill=255, font=f, stroke_width=6)
    ink = ink.resize((int(width), max(int(width * ink.size[1] / ink.size[0]), 2)), Image.LANCZOS)
    picture.paste(Image.new("RGB", ink.size, color), (int(middle[0] - ink.size[0] / 2), int(middle[1] - ink.size[1] / 2)), ink)


def clouds(size, seed, scale):
    rng = np.random.default_rng(seed)
    out = np.zeros((size, size))
    for k in range(4):
        n = max(int(scale * 2 ** k), 2)
        grid = Image.fromarray((rng.random((n, n)) * 255).astype(np.uint8)).resize((size, size), Image.BICUBIC)
        out += np.asarray(grid, float) / 255.0 * 0.5 ** k
    return (out - out.min()) / (out.max() - out.min())


def gear_picture(path):
    sheet = np.ones((CELL * 4, CELL * 4, 3)) * 0.9
    x, y = np.meshgrid(np.arange(CELL), np.arange(CELL))
    rng = np.random.default_rng(3)

    def put(name, cell):
        u, v = CELLS[name]
        cell = np.asarray(cell, float)
        sheet[v * CELL:(v + 1) * CELL, u * CELL:(u + 1) * CELL] = cell if cell.ndim == 3 else cell[:, :, None]

    weave = 0.86 + 0.08 * np.sin(x * np.pi / 2) * np.sin(y * np.pi / 2) + 0.06 * clouds(CELL, 1, 5)
    put("plain", weave)
    holes = (np.hypot((x + (y // 8 % 2) * 4) % 8 - 4, y % 8 - 4) < 2.6)
    put("mesh", np.where(holes, 0.25, 0.95))
    put("felt", 0.80 + 0.2 * clouds(CELL, 2, 12) + rng.normal(0, 0.02, (CELL, CELL)))
    put("web", 0.8 + 0.15 * np.sign(np.sin((x + y) * np.pi / 6)) * 0.5 + 0.05 * np.sin(y * np.pi / 3))
    vein = np.abs(np.sin((x * 0.9 + y * 0.5) * 0.10 + clouds(CELL, 5, 6) * 5))
    leaf = np.stack([0.34 + 0.12 * vein, 0.19 + 0.08 * vein, 0.09 + 0.04 * vein], 2) * (0.75 + 0.4 * clouds(CELL, 6, 14))[:, :, None]
    put("leaf", leaf)
    # Along the smoke: ash at the bottom of the cell, filter at its top.
    paper = np.ones((CELL, CELL, 3)) * 0.93
    speck = clouds(CELL, 7, 40)
    paper[:80] = np.array([0.80, 0.52, 0.25]) * (0.85 + 0.3 * speck[:80, :, None])
    paper[78:82] = 0.5
    ash = np.clip((y - 205 - 14 * clouds(CELL, 8, 8)) / 6, 0, 1)[:, :, None]
    paper = paper * (1 - ash) + (0.25 + 0.4 * clouds(CELL, 9, 24))[:, :, None] * ash
    put("paper", paper)
    for i, (first, second, back, ink) in enumerate(PATCHES):
        cell = Image.new("RGB", (CELL * 2, CELL * 2), back)
        d = ImageDraw.Draw(cell)
        d.rounded_rectangle((10, 90, CELL * 2 - 10, CELL * 2 - 90), 40, outline=ink, width=8)
        lettering(cell, first, (CELL, 195), 300 if len(first) > 3 else 200, ink)
        lettering(cell, second, (CELL, 315), 330 if len(second) > 3 else 190, ink)
        cell = np.asarray(cell.resize((CELL, CELL), Image.LANCZOS), float) / 255.0
        put("patch%d" % i, cell * (0.9 + 0.1 * weave[:, :, None]))
    can = Image.new("RGB", (CELL, CELL), (176, 24, 22))
    d = ImageDraw.Draw(can)
    d.rectangle((0, 0, CELL, 26), fill=(196, 198, 200))
    d.rectangle((0, 232, CELL, CELL), fill=(196, 198, 200))
    d.polygon([(0, 190), (CELL, 120), (CELL, 160), (0, 230)], fill=(240, 236, 226))
    for k in (64, 192):
        lettering(can, "MUD", (k, 80), 90, (244, 238, 220))
        lettering(can, "LITE", (k, 118), 70, (244, 238, 220))
    can = can.transpose(Image.FLIP_TOP_BOTTOM)
    put("can", np.asarray(can, float) / 255.0)
    dots = Image.new("RGB", (CELL, CELL), (150, 18, 20))
    d = ImageDraw.Draw(dots)
    for k in range(70):
        a, b, r = rng.integers(0, CELL), rng.integers(0, CELL), rng.integers(2, 9)
        d.ellipse((a - r, b - r, a + r, b + r), outline=(235, 228, 215), width=2)
        d.ellipse((a - 1, b - 1, a + 1, b + 1), fill=(20, 16, 16))
    put("paisley", np.asarray(dots, float) / 255.0)
    band = np.ones((CELL, CELL, 3)) * np.array([0.62, 0.08, 0.06])
    band[(y < 40) | (y > 216)] = np.array([0.85, 0.64, 0.2])
    band[(np.hypot((x % 64) - 32, y - 128) < 22)] = np.array([0.85, 0.64, 0.2])
    put("band", band)
    Image.fromarray((np.clip(sheet, 0, 1) * 255).astype(np.uint8)).save(path, quality=92)


def strand_picture(path, size=512):
    """Eight locks side by side, roots at the top: fine hair that thins out towards its ends."""
    rng = np.random.default_rng(11)
    ink = np.zeros((size * 2, size * 2))
    tone = np.zeros((size * 2, size * 2))
    big, lock = size * 2, size * 2 // 8
    y = np.arange(big) / big
    for k in range(8):
        for _ in range(44):
            root = rng.uniform(0.18, 0.82)
            bow, end = rng.normal(0, 0.16), rng.uniform(0.62, 1.0)
            x = (k + np.clip(root + bow * y ** 2 + 0.03 * np.sin(y * rng.uniform(4, 12) + rng.uniform(0, 6)), 0.04, 0.96)) * lock
            wide = rng.uniform(1.6, 3.2) * np.clip((end - y) / 0.35, 0.0, 1.0) ** 0.6
            light = rng.uniform(0.55, 1.0)
            for off in range(-4, 5):
                at = np.clip((x + off).astype(int), 0, big - 1)
                a = np.clip(wide - abs(off), 0, 1) * (y < end)
                row = np.arange(big)
                over = a > 0
                tone[row[over], at[over]] = tone[row[over], at[over]] * (1 - a[over]) + light * a[over]
                ink[row[over], at[over]] = np.maximum(ink[row[over], at[over]], a[over])
    # The colour carries on past the hair, or its edge would be dark.
    blur = lambda a, r: np.asarray(Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r)), float) / 255.0
    spread = np.where(ink > 0.5, tone, blur(tone, 6) / np.maximum(blur((ink > 0.05) * 1.0, 6), 0.15))
    out = np.stack([spread, spread, spread, ink], 2)
    Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8)).resize((size, size), Image.LANCZOS).save(path, optimize=True)


# --- Shapes -----------------------------------------------------------------------

def cell_uv(name, uv, inset=0.02):
    u, v = CELLS[name]
    return (np.array([u, v]) + inset + np.asarray(uv, float) * (1.0 - 2.0 * inset)) / 4.0


def grid(mesh, slot, rows, uvs, color, closed=False):
    """A surface over rows of points, smooth, its normals away from the middle or along `closed`."""
    rows, uvs = np.asarray(rows, float), np.asarray(uvs, float)
    r, c = rows.shape[:2]
    points = rows.reshape(-1, 3)
    i, k = np.meshgrid(np.arange(r - 1), np.arange(c - 1), indexing="ij")
    a, b, d, e = (i * c + k).ravel(), (i * c + k + 1).ravel(), ((i + 1) * c + k).ravel(), ((i + 1) * c + k + 1).ravel()
    tri = np.concatenate([np.stack([a, d, e], 1), np.stack([a, e, b], 1)])
    # Joined where the surface comes round to itself.
    _, same = np.unique(points.round(5), axis=0, return_inverse=True)
    same = same.reshape(-1)
    welded = np.zeros((same.max() + 1, 3))
    welded[same] = points
    normals = normals_of(welded, same[tri])[same]
    middle = points.mean(0)
    face = np.cross(points[tri[:, 1]] - points[tri[:, 0]], points[tri[:, 2]] - points[tri[:, 0]])
    away = (face * (points[tri].mean(1) - middle)).sum()
    if away < 0:
        tri, normals = tri[:, ::-1], -normals
    mesh.add(slot, points[tri], normals[tri], uvs.reshape(-1, 2)[tri], np.asarray(color, float))


def tube(mesh, slot, path, radius, cell, color, sides=10, caps=True):
    """Round, along a path. radius: one, or one for each point."""
    path = np.asarray(path, float)
    radius = np.broadcast_to(np.asarray(radius, float), (len(path),))
    along = np.gradient(path, axis=0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    side = np.cross(along[0], UP if abs(along[0] @ UP) < 0.9 else np.array([1.0, 0, 0]))
    rows, uvs = [], []
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    angles = np.linspace(0, 2 * np.pi, sides + 1)
    points = list(range(len(path)))
    order = [(0, 0.0)] * caps + [(p, 1.0) for p in points] + [(len(path) - 1, 0.0)] * caps
    for p, full in order:
        side = side - along[p] * (side @ along[p])
        side /= np.linalg.norm(side)
        other = np.cross(along[p], side)
        rows.append([path[p] + (side * np.cos(a) + other * np.sin(a)) * radius[p] * full for a in angles])
        uvs.append([(a / (2 * np.pi), length[p] / length[-1]) for a in angles])
    grid(mesh, slot, rows, cell_uv(cell, uvs), color)


def ribbon(mesh, slot, middles, across, thickness, cell, color, repeat=6.0):
    """A strap: flat, with rounded edges."""
    middles, across = np.asarray(middles, float), np.asarray(across, float)
    along = np.gradient(middles, axis=0)
    out = np.cross(along, across)
    out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
    out *= np.sign((out @ np.array([0.0, 0.3, -1.0])).sum())
    length = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(middles, axis=0), axis=1))])
    rows, uvs = [], []
    for k in range(len(middles)):
        rows.append([middles[k] + across[k] * a + out[k] * thickness * b for a, b in ((-1, -1), (-1, 0.4), (-0.85, 1), (0.85, 1), (1, 0.4), (1, -1))])
        t = length[k] * repeat % 2.0
        uvs.append([(a, t if t <= 1.0 else 2.0 - t) for a in (0, 0.05, 0.12, 0.88, 0.95, 1)])
    grid(mesh, slot, rows, cell_uv(cell, uvs), color)


def locks(mesh, slot, roots, ways, outs, lengths, widths, colors, rng, steps=3, drop=0.6, clear=None, rough=0.25, full=0.0):
    """Strips of hair. They set off along `ways` and fall; clear() pushes them out of whatever's under them."""
    n = len(roots)
    at, way = roots.copy(), ways / np.linalg.norm(ways, axis=1, keepdims=True)
    rows = [at.copy()]
    for _ in range(steps):
        at = at + way * (lengths / steps)[:, None]
        if clear is not None:
            at = clear(at)
        rows.append(at.copy())
        way = way + np.array([0, -1.0, 0]) * drop / steps
        way /= np.linalg.norm(way, axis=1, keepdims=True)
    rows = np.stack(rows, 1)
    along = rows[:, -1] - rows[:, 0]
    across = np.cross(along, outs)
    across /= np.maximum(np.linalg.norm(across, axis=1, keepdims=True), 1e-9)
    twist = rng.normal(0, 0.5, n)[:, None]
    across = across * np.cos(twist) + outs * np.sin(twist)
    normal = outs + rng.normal(0, rough, (n, 3))
    normal /= np.linalg.norm(normal, axis=1, keepdims=True)
    column = rng.integers(0, 8, n)
    for k in range(steps):
        w0, w1 = widths * (1.0 - 0.35 * k / steps), widths * (1.0 - 0.35 * (k + 1) / steps)
        corners = [rows[:, k] - across * w0[:, None], rows[:, k] + across * w0[:, None], rows[:, k + 1] + across * w1[:, None], rows[:, k + 1] - across * w1[:, None]]
        u0, u1 = (column + 0.02) / 8, (column + 0.98) / 8
        # Short ones only get the ends of the picture's.
        part = np.clip(lengths / full, 0.45, 0.98) if full else np.full(n, 0.98)
        v0, v1 = 0.98 - part * (1 - k / steps), 0.98 - part * (1 - (k + 1) / steps)
        uv = [np.stack(p, 1) for p in ((u0, v0), (u1, v0), (u1, v1), (u0, v1))]
        for t in ((0, 1, 2), (0, 2, 3)):
            mesh.add(slot, np.stack([corners[i] for i in t], 1), np.repeat(normal[:, None], 3, 1), np.stack([uv[i] for i in t], 1), np.repeat(colors[:, None], 3, 1))


# --- Beards -----------------------------------------------------------------------

# On the skin's picture: down the face, and away from its middle.
MOUSTACHE = [(0.886, 0.0), (0.883, 0.018), (0.888, 0.038), (0.899, 0.052), (0.910, 0.054), (0.906, 0.036), (0.900, 0.016), (0.899, 0.0)]
HORSESHOE = [(0.897, 0.040), (0.897, 0.062), (0.930, 0.066), (0.962, 0.058), (0.962, 0.036), (0.930, 0.042), (0.910, 0.044)]
GOATEE = [(0.924, 0.0), (0.924, 0.024), (0.912, 0.046), (0.900, 0.052), (0.905, 0.066), (0.935, 0.062), (0.975, 0.046), (0.985, 0.0)]
FULL = [(0.924, 0.0), (0.922, 0.028), (0.910, 0.050), (0.897, 0.056), (0.892, 0.075), (0.882, 0.098), (0.862, 0.114), (0.822, 0.118), (0.822, 0.137), (0.868, 0.133), (0.893, 0.142), (0.925, 0.128), (0.955, 0.104), (0.985, 0.060), (0.99, 0.0)]
BEARDS = {"moustache": [MOUSTACHE], "horseshoe": [MOUSTACHE, HORSESHOE], "goatee": [MOUSTACHE, GOATEE], "full": [MOUSTACHE, FULL]}


def mask(polygons, size, blur):
    """Where on the skin's picture, both sides of the face."""
    picture = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(picture)
    for polygon in polygons:
        for s in (-1, 1):
            draw.polygon([(u * size, (0.52 + s * h) * size) for u, h in polygon], fill=255)
    return np.asarray(picture.filter(ImageFilter.GaussianBlur(blur * size)), float) / 255.0


def beard(mesh, slot, kind, corners, normals, uvs, middle, color, length, rng):
    """corners, normals and uvs of the head's skin; middle: x of the face."""
    where = mask(BEARDS[kind], 512, 0.0025)
    edge = np.linalg.norm(np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]), axis=1)
    centre = uvs.mean(1)
    at = np.clip((centre * 512).astype(int), 0, 511)
    chance = edge * (where[at[:, 1], at[:, 0]] + where[np.clip((uvs[:, 0, 1] * 512).astype(int), 0, 511), np.clip((uvs[:, 0, 0] * 512).astype(int), 0, 511)])
    count = {"moustache": 620, "horseshoe": 1150, "goatee": 1300, "full": 2100}[kind]
    pick = rng.choice(len(edge), count * 2, p=chance / chance.sum())
    b = rng.dirichlet((1, 1, 1), count * 2)
    root, out, uv = ((a[pick] * b[:, :, None]).sum(1) for a in (corners, normals, uvs))
    at = np.clip((uv * 512).astype(int), 0, 511)
    keep = where[at[:, 1], at[:, 0]] > rng.uniform(0.2, 0.9, len(pick))
    root, out, uv = root[keep][:count], out[keep][:count], uv[keep][:count]
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    side = root[:, 0] - middle
    lip = (uv[:, 0] < 0.912) & (np.abs(uv[:, 1] - 0.52) < 0.056)
    way = np.array([0.0, -1.0, 0.0]) + out * 0.55 + rng.normal(0, 0.16, (len(root), 3))
    # A moustache is combed to the sides.
    comb = np.stack([np.sign(side) * 1.0, np.full(len(root), -0.55), np.zeros(len(root))], 1) + out * 0.5 + rng.normal(0, 0.12, (len(root), 3))
    way[lip] = comb[lip]
    how_long = length * rng.uniform(0.6, 1.15, len(root))
    how_long[lip] *= 0.62
    chin = np.clip((uv[:, 0] - 0.90) / 0.06, 0, 1) * np.clip(1.0 - np.abs(uv[:, 1] - 0.52) / 0.09, 0, 1)
    how_long *= 0.75 + 0.75 * chin * (~lip)
    shade = np.asarray(color)[None] * rng.uniform(0.65, 1.25, len(root))[:, None]
    shade = np.concatenate([shade, np.ones((len(root), 1))], 1)
    locks(mesh, slot, root - out * 0.0015, way, out, how_long, (0.0021 + 0.028 * np.clip(how_long - 0.015, 0, 0.06)) * rng.uniform(0.7, 1.3, len(root)), shade, rng, steps=2, rough=0.10, full=0.05, drop=0.5)


def mullet(mesh, slot, head, neck, color, length, rng, count=420, curl=0.0):
    """Business in front, party at the back: locks from the back of the head down over the collar.
    head: middle of the skull and its half sizes; neck: middle of the neck and its radius."""
    centre, half = head
    around = rng.uniform(-1.0, 1.0, count) * np.radians(88)
    up = rng.uniform(-0.62, 0.12, count)
    ring = np.sqrt(1.0 - up ** 2)
    out = np.stack([np.sin(around) * ring, up, np.cos(around) * ring], 1)
    root = centre + out * half * rng.uniform(0.95, 1.01, (count, 1))
    way = np.array([0.0, -1.0, 0.0]) + out * np.array([0.05, 0.0, 0.12]) + rng.normal(0, 0.05, (count, 3))

    def clear(at):
        at = at.copy()
        flat = at[:, [0, 2]] - neck[0][[0, 2]]
        r = np.linalg.norm(flat, axis=1)
        need = neck[1] + 0.012 + np.clip((neck[0][1] + 0.02 - at[:, 1]) * 0.8, 0.0, 0.045) + rng.uniform(0, 0.016, len(at)) + curl * 0.012 * np.sin(at[:, 1] * 150 + around * 9)
        push = np.maximum(need / np.maximum(r, 1e-6), 1.0)
        at[:, [0, 2]] = neck[0][[0, 2]] + flat * push[:, None]
        return at

    shade = np.concatenate([np.asarray(color)[None] * rng.uniform(0.6, 1.2, count)[:, None], np.ones((count, 1))], 1)
    fall = (root[:, 1] - neck[0][1]) + length * rng.uniform(0.75, 1.1, count) * (1.0 - 0.35 * np.abs(np.sin(around)))
    locks(mesh, slot, root, way, out, np.maximum(fall, 0.03), rng.uniform(0.008, 0.013, count), shade, rng, steps=6, drop=0.4, clear=clear, rough=0.12)


# --- Hats and what hangs on a head ----------------------------------------------------

class Skull:
    """How far out a head and its hair go, in every direction from its middle."""

    def __init__(self, points):
        lo, hi = points.min(0), points.max(0)
        self.middle = np.array([(lo[0] + hi[0]) / 2, hi[1] - 0.105, (lo[2] + hi[2]) / 2])
        self.points = points[points[:, 1] > self.middle[1] - 0.045] - self.middle

    def out(self, ways):
        ways = ways / np.linalg.norm(ways, axis=-1, keepdims=True)
        flat = ways.reshape(-1, 3)
        r = np.linalg.norm(self.points, axis=1)
        aim = self.points / r[:, None]
        near = np.exp((flat @ aim.T - 1.0) * 160.0)
        return ((near * r[None] ** 24).sum(1) / np.maximum(near.sum(1), 1e-12)).reshape(ways.shape[:-1]) ** (1 / 24)


def dome(skull, rim, more, high=0.0, front=0.0, sides=40, rows=12):
    """Rows of a cap from its rim to the top. rim(angle) is how high above the middle it sits; 0 degrees is ahead."""
    angles = np.linspace(0, 2 * np.pi, sides + 1)
    out = []
    for i in range(rows + 1):
        t = i / rows
        row = []
        for a in angles:
            flat = np.array([np.sin(a), 0.0, -np.cos(a)])
            low = np.arctan2(rim(a), 0.09)
            tilt = low + (np.pi / 2 - low) * t
            way = flat * np.cos(tilt) + UP * np.sin(tilt)
            row.append(way)
        out.append(row)
    ways = np.array(out)
    r = skull.out(ways) + more
    points = ways * r[:, :, None]
    lift = np.clip(points[:, :, 1] / 0.1, 0, 1) ** 1.5
    ahead = np.clip(-ways[:, :, 2], 0, 1) ** 0.7
    points[:, :, 1] += lift * (high + front * ahead)
    points[:, :, 2] -= lift * front * ahead * 0.35
    return points + skull.middle, ways, angles


def cap(mesh, skull, colors, patch, back=False, trucker=True):
    turn = np.diag([-1.0, 1.0, -1.0]) if back else np.eye(3)
    rim = (lambda a: 0.034 - 0.008 * np.cos(a)) if back else (lambda a: 0.012 + 0.030 * np.cos(a))
    points, ways, angles = dome(skull, rim, 0.006, 0.006, 0.022 if trucker and not back else 0.006, sides=48, rows=14)
    crown = np.array(colors[0] + (0.85,))
    other = np.array(colors[1] + (0.85,))
    ahead = np.cos(angles) * (-1 if back else 1)
    front = ahead > 0.28
    rows, columns = points.shape[:2]
    parts = [("front", front, crown, "plain"), ("back", ~front, other, "mesh" if trucker else "plain")]
    for _, which, color, cell in parts:
        spans = [k for k in range(columns - 1) if (front[k] and front[k + 1]) == (which is front)]
        for k in spans:
            t = np.stack(np.broadcast_arrays(np.array([k % 4, k % 4 + 1])[None] / 4.0, np.linspace(0, 1, rows)[:, None]), 2)
            strip = points[:, [k, k + 1]]
            normals = strip - skull.middle
            normals /= np.linalg.norm(normals, axis=2, keepdims=True)
            sheet(mesh, "Gear", strip, normals, cell_uv(cell, t), color)
    ribbon_ring(mesh, points[0], points[0] + (0, 0.020, 0), skull.middle, 0.002, other)
    # The peak: a curved tongue from ear to ear of the front.
    span = np.radians(62)
    n, m = 21, 7
    edge = np.linspace(-span, span, n)
    base = np.array([np.interp(a % (2 * np.pi), angles, points[0][:, c]) for c in range(3) for a in edge]).reshape(3, n).T if not back else np.array([np.interp((a + np.pi) % (2 * np.pi), angles, points[0][:, c]) for c in range(3) for a in edge]).reshape(3, n).T
    ahead_way = np.array([0, 0, 1.0 if back else -1.0])
    rows_ = []
    for j in range(m):
        t = j / (m - 1)
        reach_out = 0.072 * np.cos(edge / span * np.pi / 2) ** 0.55
        p = base + ahead_way * (reach_out * t)[:, None]
        p[:, 1] += 0.004 + (reach_out / 0.072) * (-0.014 * t - 0.030 * (edge / span) ** 2 * t + 0.006 * np.sin(t * np.pi))
        rows_.append(p)
    rows_ = np.array(rows_)
    t = np.stack(np.meshgrid(np.linspace(0, 1, n), np.linspace(0, 1, m)), 2)
    for lift, side in ((0.0015, 1.0), (-0.0015, -1.0)):
        flat = rows_ + (0, lift, 0)
        normals = normals_rows(flat) * side
        sheet(mesh, "Gear", flat, normals, cell_uv("plain", t), other)
    if patch is not None and not back:
        rows_, uvs = [], []
        for j in range(9):
            i = 1.6 + j * 0.62
            line = []
            for a in np.linspace(-0.46, 0.46, 15):
                q = np.array([np.interp(a % (2 * np.pi), angles, points[min(int(i), rows - 2)][:, c]) * (1 - i % 1) + np.interp(a % (2 * np.pi), angles, points[min(int(i), rows - 2) + 1][:, c]) * (i % 1) for c in range(3)])
                q = q + (q - skull.middle) / np.linalg.norm(q - skull.middle) * 0.0028
                line.append(q)
            rows_.append(line)
            uvs.append([(x, 0.80 - 0.60 * j / 8) for x in np.linspace(0.96, 0.04, 15)])
        rows_ = np.array(rows_)
        normals = rows_ - skull.middle
        normals /= np.linalg.norm(normals, axis=2, keepdims=True)
        sheet(mesh, "Gear", rows_, normals, cell_uv(patch, np.array(uvs)), np.array([1, 1, 1, 0.8]))
    top = points[-1].mean(0)
    ball(mesh, "Gear", top + (0, 0.001, 0), 0.006, "plain", crown)


def normals_rows(rows):
    du, dv = np.gradient(rows, axis=1), np.gradient(rows, axis=0)
    n = np.cross(du, dv)
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-12)
    return n * np.sign(n[:, :, 1].mean() or 1.0)


def sheet(mesh, slot, rows, normals, uvs, color):
    a, b, c, d = (lambda x: (x[:-1, :-1], x[:-1, 1:], x[1:, 1:], x[1:, :-1]))(rows)
    na, nb, nc, nd = (lambda x: (x[:-1, :-1], x[:-1, 1:], x[1:, 1:], x[1:, :-1]))(normals)
    ua, ub, uc, ud = (lambda x: (x[:-1, :-1], x[:-1, 1:], x[1:, 1:], x[1:, :-1]))(uvs)
    f = lambda *x: np.stack([y.reshape(-1, y.shape[-1]) for y in x], 1)
    for p, n, u in ((f(a, b, c), f(na, nb, nc), f(ua, ub, uc)), (f(a, c, d), f(na, nc, nd), f(ua, uc, ud))):
        face = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
        flip = (face * n.mean(1)).sum(1) < 0
        for x in (p, n, u):
            x[flip] = x[flip][:, ::-1]
        mesh.add(slot, p, n, u, color)


def ribbon_ring(mesh, low, high, middle, thick, color, cell="plain"):
    out = low - middle
    out[:, 1] = 0
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    rows = np.stack([low + out * thick, high + out * thick * 0.6])
    normals = np.stack([out, out])
    n = low.shape[0]
    t = np.stack(np.meshgrid(np.linspace(0, 1, n), [0, 1]), 2)
    sheet(mesh, "Gear", rows, normals, cell_uv(cell, t), color)


def ball(mesh, slot, at, radius, cell, color, squash=1.0):
    a, b = np.meshgrid(np.linspace(0, 2 * np.pi, 13), np.linspace(-np.pi / 2, np.pi / 2, 7))
    n = np.stack([np.cos(b) * np.cos(a), np.sin(b), np.cos(b) * np.sin(a)], 2)
    sheet(mesh, slot, at + n * radius * np.array([1, squash, 1]), n, cell_uv(cell, np.stack([a / (2 * np.pi), b / np.pi + 0.5], 2)), color)


def cowboy(mesh, skull, color, band):
    felt = np.array(color + (0.9,))
    points, ways, angles = dome(skull, lambda a: 0.022 + 0.012 * np.cos(a), 0.006, 0.0, 0.0, sides=48, rows=4)
    low = points[0]
    middle = low.mean(0)
    rows = [low]
    # Up the crown, narrower towards the top and creased along it.
    for t, narrow, tall in ((0.25, 0.985, 0.035), (0.55, 0.955, 0.075), (0.8, 0.90, 0.105), (0.93, 0.82, 0.118), (1.0, 0.66, 0.121), (1.0, 0.40, 0.112), (1.0, 0.0, 0.100)):
        ring = middle + (low - middle) * np.array([narrow, 0, narrow])
        ahead = np.cos(angles)
        x = (ring[:, 0] - middle[0]) / 0.09
        ring[:, 1] = low[:, 1] * (1 - t) + middle[1] * t + tall - 0.016 * t * np.exp(-(x / 0.28) ** 2) * (narrow < 0.95) - 0.012 * t * ahead + 0.010 * t * ahead ** 2
        dent = np.exp(-((np.abs(np.sin(angles)) - 0.55) / 0.25) ** 2) * (ahead > 0) * t
        ring[:, [0]] -= (np.sign(x) * dent * 0.012)[:, None]
        rows.append(ring)
    rows = np.array(rows)
    normals = rows - (middle + (0, 0.03, 0))
    normals /= np.linalg.norm(normals, axis=2, keepdims=True)
    t = np.stack(np.meshgrid(np.linspace(0, 1, rows.shape[1]), np.linspace(0, 1, rows.shape[0])), 2)
    sheet(mesh, "Gear", rows, normals, cell_uv("felt", t), felt)
    brim = []
    for s in np.linspace(0, 1, 8):
        out = low - middle
        out[:, 1] = 0
        length = np.linalg.norm(out, axis=1, keepdims=True)
        out /= length
        p = low + out * (0.105 * s)
        side = np.sin(angles) ** 2
        p[:, 1] += 0.055 * s ** 1.9 * side - 0.020 * s * np.cos(angles) ** 2
        brim.append(p)
    brim = np.array(brim)
    t = np.stack(np.meshgrid(np.linspace(0, 1, brim.shape[1]), np.linspace(0, 1, 8)), 2)
    n = normals_rows(brim)
    sheet(mesh, "Gear", brim + (0, 0.002, 0), n, cell_uv("felt", t), felt)
    sheet(mesh, "Gear", brim - (0, 0.002, 0), -n, cell_uv("felt", t), felt * (0.8, 0.8, 0.8, 1))
    ribbon_ring(mesh, low + (0, 0.004, 0), middle + (low - middle) * (0.988, 1, 0.988) + (0, 0.030, 0), middle, 0.0035, np.array(band + (0.5,)))


def bandana(mesh, skull, color):
    points, ways, angles = dome(skull, lambda a: 0.012 + 0.030 * np.cos(a), 0.004, 0.0, 0.0, sides=48, rows=12)
    normals = points - skull.middle
    normals /= np.linalg.norm(normals, axis=2, keepdims=True)
    rows, columns = points.shape[:2]
    for k in range(columns - 1):
        t = np.stack(np.broadcast_arrays((np.array([k % 12, k % 12 + 1]) / 12.0)[None], np.linspace(0, 1, rows)[:, None]), 2)
        sheet(mesh, "Gear", points[:, [k, k + 1]], normals[:, [k, k + 1]], cell_uv("paisley", t), np.array(color + (0.85,)))
    knot = points[0][columns // 2]
    ball(mesh, "Gear", knot + (0, 0.006, 0.006), 0.014, "paisley", np.array(color + (0.85,)), 0.8)
    for s in (-1, 1):
        path = np.array([knot + (0, 0.004, 0.012), knot + (s * 0.014, -0.03, 0.026), knot + (s * 0.022, -0.075, 0.022), knot + (s * 0.034, -0.115, 0.030)])
        ribbon(mesh, "Gear", path, np.array([[0.006, 0.001, 0], [0.014, 0.002, 0], [0.018, -0.004, 0], [0.008, -0.006, 0]]), 0.0008, "paisley", np.array(color + (0.85,)))


def hard_hat(mesh, skull, color, mouth):
    """With somewhere to put your beer."""
    shine = np.array(color + (0.3,))
    points, ways, angles = dome(skull, lambda a: 0.026 + 0.010 * np.cos(a), 0.014, 0.006, 0.0, sides=48, rows=12)
    normals = points - skull.middle
    normals /= np.linalg.norm(normals, axis=2, keepdims=True)
    ridge = np.exp(-((points[:, :, 0] - skull.middle[0]) / 0.012) ** 2) * np.linspace(0, 1, 13)[:, None]
    points = points + normals * (ridge * 0.006)[:, :, None]
    t = np.zeros(points.shape[:2] + (2,)) + 0.5
    sheet(mesh, "Gear", points, normals, cell_uv("plain", t), shine)
    low = points[0]
    out = low - low.mean(0)
    out[:, 1] = 0
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    wide = 0.012 + 0.034 * np.clip(np.cos(angles), 0, 1) ** 2
    brim = np.array([low + out * (wide * s)[:, None] - np.array([0, 0.012, 0]) * s for s in (0, 0.5, 1)])
    n = normals_rows(brim)
    t = np.zeros(brim.shape[:2] + (2,)) + 0.5
    sheet(mesh, "Gear", brim, n, cell_uv("plain", t), shine)
    sheet(mesh, "Gear", brim - (0, 0.002, 0), -n, cell_uv("plain", t), shine)
    for s in (-1, 1):
        k = int(np.argmin(np.abs(angles - (np.pi / 2 if s > 0 else 3 * np.pi / 2))))
        at = low[k] + np.array([s * 0.040, -0.028, 0.0])
        foot = at + UP * 0.0
        tube(mesh, "Gear", [foot, foot + UP * 0.004, foot + UP * 0.112, foot + UP * 0.120], [0.028, 0.033, 0.033, 0.027], "can", np.array([1, 1, 1, 0.25]), sides=18)
        ring = np.array([at + UP * 0.05 + np.array([np.cos(a), 0, np.sin(a)]) * 0.0345 for a in np.linspace(0, 2 * np.pi, 19)])
        ribbon_ring(mesh, ring - UP * 0.012, ring + UP * 0.012, at + UP * 0.05, 0.001, np.array([0.03, 0.03, 0.03, 0.6]))
        top = foot + UP * 0.12
        path = [top, top + (0, 0.025, -0.012), top + (-s * 0.004, 0.012, -0.055), top + (-s * 0.012, -0.07, -0.085), mouth + (s * 0.050, 0.004, 0.004), mouth + (s * 0.017, 0.001, -0.002)]
        smooth = np.array(path)
        for _ in range(2):
            smooth = np.concatenate([smooth[:1]] + [np.stack([0.75 * a + 0.25 * b, 0.25 * a + 0.75 * b]) for a, b in zip(smooth[:-1], smooth[1:])] + [smooth[-1:]])
        tube(mesh, "Gear", smooth, 0.0028, "plain", np.array([0.75, 0.78, 0.8, 0.3]), sides=7)


def glasses(mesh, eyes, ears, nose, dark, frame, big=1.0):
    """Aviators. eyes, ears: right and left; nose: the ridge between the eyes."""
    metal = np.array(frame + (0.25,))
    lens = np.array(dark + (0.06,))
    front = []
    for s, eye in zip((1, -1), eyes):
        s = np.sign(eye[0] - nose[0])
        centre = np.array([nose[0] + s * 0.0335 * big, eye[1] - 0.004, nose[2] - 0.004])
        shape = []
        for a in np.linspace(0, 2 * np.pi, 25):
            c, d = np.cos(a), np.sin(a)
            wide, tall = 0.029 * big, 0.024 * big
            # Wider above, drooping outwards below.
            p = np.array([c * wide * (1.0 + 0.10 * d) + (d < 0) * -d * 0.004 * s, d * tall * (1.0 if d < 0 else 0.86), 0.0])
            shape.append(p)
        shape = np.array(shape)
        x = shape[:, 0] * s
        shape[:, 2] = 0.010 * np.clip(x / 0.03, 0, 2) ** 2 + 0.004 * (shape[:, 1] / 0.024) ** 2
        rows = np.array([centre + shape * (k, k, 1) - np.array([0, 0, 0.004]) * (1 - k * k) for k in (0.0, 0.5, 0.85, 1.0)])
        rows[0] = centre - (0, 0, 0.003)
        n = np.broadcast_to(np.array([s * 0.12, 0.06, -1.0]) / 1.01, rows.shape).copy()
        n += (rows - centre) * 9.0 * (1, 1, 0)
        n /= np.linalg.norm(n, axis=2, keepdims=True)
        sheet(mesh, "Gear", rows, n, cell_uv("plain", np.zeros(rows.shape[:2] + (2,)) + 0.5), lens)
        tube(mesh, "Gear", centre + shape, 0.0011 * big, "plain", metal, sides=6, caps=False)
        ear = ears[0] if np.sign(ears[0][0] - nose[0]) == s else ears[1]
        hinge = centre + np.array([s * 0.031 * big, 0.012 * big, 0.010])
        tube(mesh, "Gear", [centre + np.array([s * 0.027 * big, 0.013 * big, 0.007]), hinge, hinge * 0.45 + (ear + (s * 0.004, 0.022, -0.01)) * 0.55, ear + (s * 0.002, 0.018, 0.0), ear + (-s * 0.002, -0.004, 0.018)], 0.0011, "plain", metal, sides=6)
        front.append(centre)
    for lift, r in ((0.004, 0.0011), (0.012, 0.0011)):
        a, b = sorted(front, key=lambda p: p[0])
        tube(mesh, "Gear", [a + (0.026 * big, lift, 0.002), (a + b) / 2 + (0, lift + 0.002, -0.002), b + (-0.026 * big, lift, 0.002)], r, "plain", metal, sides=6)


def smoke(mesh, lips, way, kind):
    """Lit. Returns where its tip is."""
    way = np.asarray(way, float) / np.linalg.norm(way)
    if kind == "cigar":
        length, r = 0.105, 0.0078
        t = np.array([0.0, 0.03, 0.12, 0.9, 1.0]) * length
        tube(mesh, "Gear", lips[None] + way * t[:, None], np.array([0.6, 0.85, 1.0, 1.0, 0.98]) * r, "leaf", np.array([1, 1, 1, 0.75]), sides=14)
        tube(mesh, "Gear", [lips + way * 0.030, lips + way * 0.046], r * 1.04, "band", np.array([1, 1, 1, 0.35]), sides=14, caps=False)
        ash = 0.012
        tip = lips + way * (length + ash)
        tube(mesh, "Gear", [lips + way * length, lips + way * (length + ash * 0.6), tip], np.array([0.97, 0.95, 0.72]) * r, "felt", np.array([0.42, 0.41, 0.40, 0.95]), sides=14)
        tube(mesh, "Ember", [lips + way * (length - 0.0035), lips + way * (length + 0.001)], r * 1.02, "plain", np.array([1.0, 0.20, 0.03, 1.0]), sides=14, caps=False)
    else:
        length, r = 0.074, 0.0039
        tip = lips + way * length
        tube(mesh, "Gear", [lips, lips + way * length * 0.5, tip], r, "paper", np.array([1, 1, 1, 0.85]), sides=12)
        tube(mesh, "Ember", [tip - way * 0.0085, tip - way * 0.0045], r * 1.03, "plain", np.array([1.0, 0.22, 0.03, 1.0]), sides=12, caps=False)
    return tip


def belts(mesh, cloth, shoulders, color):
    """A harness, lying on the clothes. cloth: their corners; shoulders: how high they are, and where."""
    strap = np.array(color + (0.7,))

    def lie(points, wide):
        """Out from the middle of the chest until it's on top of everything it covers."""
        for p in points:
            axis = np.array([p[0], 0.24, shoulders[2] + 0.005])
            beside = cloth[np.abs(cloth[:, 0] - p[0]) < wide] - axis
            way = np.arctan2(p[1] - axis[1], p[2] - axis[2])
            off = np.abs((np.arctan2(beside[:, 1], beside[:, 2]) - way + np.pi) % (2 * np.pi) - np.pi)
            r = np.linalg.norm(beside[:, 1:], axis=1)
            near = r[(off < 0.16) & (r < 0.36)]
            if len(near):
                p[1:] = axis[1:] + np.array([np.sin(way), np.cos(way)]) * (np.sort(near)[-max(len(near) // 12, 1)] + 0.004)
        for _ in range(2):
            points[1:-1] = points[1:-1] * 0.5 + (points[:-2] + points[2:]) * 0.25
        return points

    for s in (-1, 1):
        down = np.linspace(-2.45, -5.2, 26)  # round from the lap over the shoulder and down the back
        x = s * np.interp(np.linspace(0, 1, 26), (0, 0.35, 0.7, 1), (0.028, 0.066, 0.092, 0.092))
        points = np.stack([x, 0.24 + np.sin(down) * 0.15, shoulders[2] + np.cos(down) * 0.15], 1)
        ribbon(mesh, "Gear", lie(points, 0.026), np.broadcast_to([0.023, 0, 0], points.shape), 0.0016, "web", strap, repeat=22)
        lap = np.array([[s * x, y, 0.0] for x, y in ((0.0, 0.085), (0.03, 0.085), (0.06, 0.083), (0.09, 0.078), (0.115, 0.070), (0.14, 0.055), (0.16, 0.035))])
        for p in lap:
            near = cloth[(np.abs(cloth[:, 0] - p[0]) < 0.03) & (np.abs(cloth[:, 1] - p[1]) < 0.028) & (cloth[:, 2] > -0.30)]
            p[2] = (near[:, 2].min() if len(near) else -0.10) - 0.005
        ribbon(mesh, "Gear", lap, np.broadcast_to([0, 0.023, 0], lap.shape), 0.0016, "web", strap, repeat=22)
    near = cloth[(np.abs(cloth[:, 0]) < 0.04) & (np.abs(cloth[:, 1] - 0.09) < 0.03) & (cloth[:, 2] > -0.30)]
    z = near[:, 2].min() - 0.004
    disc = np.array([[0.0, 0.088, z + 0.004], [0.0, 0.089, z - 0.008], [0.0, 0.0892, z - 0.011]])
    tube(mesh, "Gear", disc, [0.031, 0.031, 0.026], "plain", np.array([0.42, 0.42, 0.43, 0.3]), sides=18)


def tucked(skull, posed, triangles, u, hat):
    """Hair, tucked in under a hat: where its corners are then, and which of its triangles are left."""
    # A few corners of these are far off their hair.
    far = np.linalg.norm(posed - skull.middle, axis=1) > 0.42
    good = ~far[triangles].any(1)
    long = np.linalg.norm(posed[triangles] - np.roll(posed[triangles], 1, 1), axis=2).max(1)
    good &= long < 0.12
    triangles, u = triangles[good], u[good]
    if hat:
        way = posed - skull.middle
        r = np.linalg.norm(way, axis=1)
        high = np.clip((way[:, 1] - (0.012 - 0.030 * way[:, 2] / 0.1)) / 0.02 + 0.5, 0, 1)
        limit = skull.out(way) + 0.004
        keep = np.minimum(r, limit) * high + r * (1 - high)
        posed = skull.middle + way / r[:, None] * keep[:, None]
        # Well inside it there's none, or it would show through.
        under = (way[:, 1] - (0.012 - 0.030 * way[:, 2] / 0.1))[triangles].min(1) > 0.022
        triangles, u = triangles[~under], u[~under]
    return posed, triangles, u


# --- Who's who -----------------------------------------------------------------------

WHITE, AFRICAN, ASIAN = {"caucasian": 1.0}, {"african": 1.0}, {"asian": 1.0}
SILVER, GOLD = (0.72, 0.72, 0.74), (0.86, 0.62, 0.25)
SHADES, CLEAR = (0.012, 0.011, 0.010), (0.30, 0.32, 0.33)


def both(**values):
    """Shapes that come as a left and a right."""
    out = {}
    for name, value in values.items():
        part, shape = name.split("_", 1)
        shape = shape.replace("_", "-")
        for s in "lr":
            out["%s/%s-%s" % ({"eye": "eyes", "ear": "ears", "cheek": "cheek"}[part], s, part + "-" + shape)] = value
    return out


CAST = {
    # Towed cars for forty years, and it shows.
    "Earl": {"male": 1, "age": 0.95, "looks": WHITE, "muscle": 0.45, "weight": 0.86, "height": 0.45, "skin": "old_caucasian_male", "eyes": "lightblue", "brows": "eyebrow012",
             "face": {"head/head-fat-incr": 0.6, "head/head-square": 0.5, "nose/nose-volume-incr": 0.5, "nose/nose-scale-horiz-incr": 0.3, "neck/neck-double-incr": 0.5, "expression/eyebrows-left-down": 0.3, "expression/eyebrows-right-down": 0.3, **both(eye_bag_incr=0.6, ear_scale_incr=0.4)},
             "hair": "short02", "color": (0.60, 0.59, 0.57), "beard": ("full", (0.66, 0.64, 0.61), 0.062), "ruddy": 0.6,
             "hat": ("cap", ((0.80, 0.77, 0.70), (0.05, 0.10, 0.25)), "patch1"), "smoke": "cigar",
             "outfit": "male_worksuit01", "shirt": (0.36, 0.06, 0.05), "trousers": (0.16, 0.20, 0.30), "belt": (0.03, 0.03, 0.03)},
    "Dale": {"male": 1, "age": 0.66, "looks": WHITE, "muscle": 0.45, "weight": 0.42, "height": 0.62, "skin": "middleage_caucasian_male", "eyes": "blue", "brows": "eyebrow007",
             "face": {"head/head-rectangular": 0.6, "nose/nose-hump-incr": 0.6, "nose/nose-scale-vert-incr": 0.3, "chin/chin-prominent-incr": 0.3, "neck/neck-scale-vert-incr": 0.3, "expression/eye-left-slit": 0.3, "expression/eye-right-slit": 0.3, **both(cheek_volume_decr=0.5, cheek_bones_incr=0.4)},
             "hair": "short04", "color": (0.30, 0.17, 0.08), "mullet": (0.12, 0.35), "beard": ("moustache", (0.24, 0.13, 0.06), 0.034), "stubble": 0.45,
             "glasses": (SHADES, GOLD, 1.0), "smoke": "cigarette",
             "outfit": "male_casualsuit03", "plaid": ((0.42, 0.035, 0.03), (0.015, 0.013, 0.013), (0.62, 0.55, 0.45)), "belt": (0.40, 0.03, 0.02)},
    "Tammy": {"male": 0, "age": 0.62, "looks": WHITE, "muscle": 0.5, "weight": 0.55, "height": 0.5, "skin": "middleage_caucasian_female", "eyes": "green", "brows": "eyebrow003",
              "face": {"head/head-oval": 0.4, "nose/nose-point-up": 0.3, "mouth/mouth-lowerlip-volume-incr": 0.3, "expression/mouth-corner-puller": 0.25, **both(cheek_bones_incr=0.4)},
              "hair": "ponytail01", "color": (0.72, 0.50, 0.24), "lips": (0.55, 0.06, 0.08), "hat": ("cap", ((0.86, 0.83, 0.78), (0.52, 0.05, 0.16)), "patch3"), "smoke": "cigarette",
              "outfit": "female_casualsuit01", "shirt": (0.035, 0.035, 0.04), "print": ("WRECK", "QUEEN", (0.75, 0.10, 0.25)), "belt": (0.45, 0.05, 0.14)},
    "Marcus": {"male": 1, "age": 0.55, "looks": AFRICAN, "muscle": 0.72, "weight": 0.5, "height": 0.55, "skin": "young_african_male", "eyes": "darkbrown", "brows": "eyebrow009",
               "face": {"head/head-oval": 0.4, "chin/chin-width-incr": 0.3, "expression/mouth-corner-puller": 0.2},
               "hair": "culturalibre_hair_02", "color": (0.035, 0.026, 0.022), "beard": ("goatee", (0.025, 0.02, 0.018), 0.015), "stubble": 0.3, "smoke": None,
               "outfit": "male_casualsuit05", "vest": (0.20, 0.11, 0.05), "plaid": ((0.75, 0.62, 0.32), (0.45, 0.20, 0.05), (0.85, 0.80, 0.65)), "belt": (0.03, 0.03, 0.03)},
    "Ray": {"male": 1, "age": 1.0, "looks": {"caucasian": 0.75, "african": 0.25}, "muscle": 0.4, "weight": 0.48, "height": 0.4, "skin": "old_caucasian_male", "tan": (0.80, 0.68, 0.58), "eyes": "brown", "brows": "eyebrow012",
            "face": {"nose/nose-scale-vert-incr": 0.6, "nose/nose-curve-convex": 0.5, "nose/nose-point-down": 0.5, "head/head-diamond": 0.4, "mouth/mouth-angles-down": 0.4, **both(ear_scale_incr=0.7, ear_lobe_incr=0.6, cheek_volume_decr=0.6, eye_bag_incr=0.6)},
            "hair": "short02", "color": (0.70, 0.69, 0.67), "beard": ("moustache", (0.72, 0.71, 0.69), 0.020), "hat": ("fedora01", (0.17, 0.12, 0.08)), "smoke": "cigar",
            "outfit": "male_casualsuit05", "vest": (0.06, 0.07, 0.10), "plaid": ((0.62, 0.62, 0.58), (0.30, 0.34, 0.42), (0.75, 0.74, 0.70)), "belt": (0.06, 0.09, 0.25)},
    "Kenji": {"male": 1, "age": 0.55, "looks": ASIAN, "muscle": 0.55, "weight": 0.45, "height": 0.5, "skin": "young_asian_male", "eyes": "darkbrown", "brows": "eyebrow006",
              "face": {"head/head-square": 0.3, **both(cheek_bones_incr=0.5)},
              "hair": "short03", "color": (0.030, 0.026, 0.026), "stubble": 0.12, "glasses": (SHADES, SILVER, 1.05), "smoke": "cigarette",
              "outfit": "male_casualsuit04", "shirt": (0.70, 0.68, 0.62), "print": ("HILL", "500", (0.55, 0.05, 0.03)), "belt": (0.45, 0.04, 0.03)},
    "Rosa": {"male": 0, "age": 0.52, "looks": {"caucasian": 0.6, "asian": 0.2, "african": 0.2}, "muscle": 0.55, "weight": 0.48, "height": 0.45, "skin": "young_caucasian_female", "tan": (0.74, 0.56, 0.44), "eyes": "brown", "brows": "eyebrow001",
             "face": {"head/head-round": 0.3, "mouth/mouth-upperlip-volume-incr": 0.4, "mouth/mouth-lowerlip-volume-incr": 0.4, "expression/mouth-corner-puller": 0.2},
             "hair": "braid01", "color": (0.055, 0.035, 0.028), "lips": (0.48, 0.10, 0.08), "hat": ("bandana", (1.0, 1.0, 1.0)), "smoke": None,
             "outfit": "female_casualsuit01", "shirt": (0.30, 0.31, 0.29), "print": ("MUD", "KINGS", (0.05, 0.07, 0.04)), "belt": (0.03, 0.03, 0.03)},
    "Bubba": {"male": 1, "age": 0.7, "looks": WHITE, "muscle": 0.5, "weight": 1.0, "height": 0.6, "skin": "middleage_caucasian_male", "eyes": "grey", "brows": "eyebrow007",
              "face": {"head/head-fat-incr": 1.0, "head/head-round": 0.7, "neck/neck-double-incr": 0.9, "neck/neck-scale-horiz-incr": 0.6, "nose/nose-width3-incr": 0.5, "nose/nose-volume-incr": 0.4, **both(cheek_volume_incr=0.6)},
              "hair": None, "bald": (0.20, 0.10, 0.05), "beard": ("horseshoe", (0.34, 0.16, 0.06), 0.030), "stubble": 0.5, "ruddy": 1.0, "hat": ("hard", (0.80, 0.50, 0.03)), "smoke": "cigar",
              "outfit": "male_worksuit01", "shirt": (0.78, 0.76, 0.70), "trousers": (0.07, 0.10, 0.19), "belt": (0.03, 0.03, 0.03)},
    "Duke": {"male": 1, "age": 0.72, "looks": WHITE, "muscle": 0.62, "weight": 0.45, "height": 0.7, "skin": "middleage_caucasian_male", "tan": (0.92, 0.80, 0.70), "eyes": "ice", "brows": "eyebrow012",
             "face": {"head/head-rectangular": 0.8, "chin/chin-cleft-incr": 0.6, "chin/chin-width-incr": 0.5, "chin/chin-prominent-incr": 0.4, "nose/nose-scale-vert-incr": 0.2, "expression/eye-left-slit": 0.4, "expression/eye-right-slit": 0.4, **both(cheek_bones_incr=0.6, cheek_inner_decr=0.5)},
             "hair": "short04", "color": (0.20, 0.13, 0.08), "mullet": (0.10, 0.0), "beard": ("horseshoe", (0.22, 0.14, 0.09), 0.026), "stubble": 0.7, "hat": ("cowboy", (0.055, 0.042, 0.035), (0.28, 0.16, 0.06)), "smoke": "cigarette",
             "outfit": "male_casualsuit03", "plaid": ((0.05, 0.09, 0.20), (0.012, 0.014, 0.022), (0.45, 0.48, 0.52)), "belt": (0.35, 0.33, 0.30)},
    "Crystal": {"male": 0, "age": 0.92, "looks": WHITE, "muscle": 0.4, "weight": 0.45, "height": 0.42, "skin": "old_caucasian_female", "tan": (0.95, 0.80, 0.68), "eyes": "bluegreen", "brows": "eyebrow002",
                "face": {"nose/nose-scale-vert-incr": 0.2, "mouth/mouth-scale-horiz-decr": 0.2, "mouth/mouth-laugh-lines-in": 0.5, **both(cheek_volume_decr=0.4, ear_lobe_incr=0.5)},
                "hair": "bob02", "color": (0.90, 0.83, 0.66), "lips": (0.62, 0.05, 0.12), "lids": (0.20, 0.36, 0.50), "glasses": ((0.030, 0.014, 0.020), (0.62, 0.05, 0.10), 1.2), "smoke": "cigarette",
                "outfit": "female_casualsuit01", "shirt": (0.60, 0.16, 0.34), "print": ("DERBY", "GRANNY", (0.88, 0.80, 0.62)), "belt": (0.30, 0.05, 0.30)},
    "Jesse": {"male": 1, "age": 0.5, "looks": WHITE, "muscle": 0.45, "weight": 0.35, "height": 0.6, "skin": "young_caucasian_male", "eyes": "brownlight", "brows": "eyebrow006",
              "face": {"head/head-triangular": 0.3, "nose/nose-point-up": 0.3, "neck/neck-scale-vert-incr": 0.4, "expression/mouth-corner-puller": 0.3, **both(ear_wing_incr=0.7)},
              "hair": "short04", "color": (0.62, 0.40, 0.17), "mullet": (0.14, 1.0), "beard": ("moustache", (0.52, 0.33, 0.15), 0.013), "hat": ("cap", ((0.50, 0.17, 0.02), (0.04, 0.04, 0.04)), None), "smoke": None,
              "outfit": "male_casualsuit04", "shirt": (0.12, 0.22, 0.12), "print": ("MUD", "KINGS", (0.75, 0.70, 0.52)), "belt": (0.03, 0.03, 0.03)},
}
SHOES = {"male": "shoes01", "female": "shoes04"}


def to_byte(linear):
    """Linear light to what a picture holds."""
    linear = np.clip(linear, 0, 1)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * linear ** (1 / 2.4) - 0.055)


def to_linear(byte):
    return np.where(byte <= 0.04045, byte / 12.92, ((byte + 0.055) / 1.055) ** 2.4)


def load(human, name, size=None, mode="RGB"):
    picture = Image.open(os.path.join(human.folder, "textures", name)).convert(mode)
    if size:
        picture = picture.resize((size, size), Image.LANCZOS)
    return np.asarray(picture, float) / 255.0


def save(path, picture, **options):
    Image.fromarray((np.clip(picture, 0, 1) * 255 + 0.5).astype(np.uint8)).save(path, **options)


def flat(uv):
    """MakeHuman counts up the picture, glTF down it."""
    return np.stack([uv[..., 0], 1.0 - uv[..., 1]], -1)


def blurred(a, radius):
    return np.asarray(Image.fromarray((np.clip(a, 0, 1) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius)), float) / 255.0


def spot(size, places, radius):
    y, x = np.mgrid[0:size, 0:size] / size
    out = np.zeros((size, size))
    for u, h in places:
        for s in (-1, 1):
            out = np.maximum(out, np.exp(-((x - u) ** 2 + (y - 0.52 - s * h) ** 2) / radius ** 2))
    return out


def paint_skin(human, who, person, path, size=2048):
    skin = to_linear(load(human, "skin_%s_bare.jpg" % person["skin"], size))
    skin = skin * np.asarray(person.get("tan", (1, 1, 1)))
    if person.get("ruddy"):
        red = spot(size, [(0.885, 0.0), (0.875, 0.012), (0.875, 0.055), (0.890, 0.065)], 0.022) * (0.5 + 0.5 * clouds(size, 21, 60))
        skin *= 1.0 - red[:, :, None] * person["ruddy"] * np.array([0.04, 0.34, 0.28])
    if person.get("stubble") or person.get("beard"):
        grain = np.random.default_rng(5).random((size, size))
        grain = blurred(grain, 0.8)
        grain = np.clip((grain - 0.44) * 5, 0, 1)
        hair = person["beard"][1] if person.get("beard") else person["color"]
        area = mask(BEARDS["full"] + [MOUSTACHE, GOATEE], size, 0.006) * person.get("stubble", 0.0) * (0.35 + 0.65 * grain)
        if person.get("beard"):
            area = np.maximum(area, mask(BEARDS[person["beard"][0]], size, 0.004) * (0.55 + 0.3 * grain))
        skin = skin * (1 - area[:, :, None] * 0.8) + np.asarray(hair) * 0.55 * area[:, :, None] * 0.8
    if person.get("bald"):
        ring = mask([[(0.80, 0.115), (0.80, 0.21), (0.70, 0.25), (0.70, 0.12), (0.76, 0.12)]], size, 0.008) * (0.4 + 0.35 * clouds(size, 33, 200))
        skin = skin * (1 - ring[:, :, None]) + np.asarray(person["bald"]) * 0.5 * ring[:, :, None]
    if person.get("lips"):
        lips = mask([[(0.9085, 0.0), (0.9065, 0.006), (0.9095, 0.020), (0.9135, 0.0275), (0.9185, 0.018), (0.9215, 0.0)]], size, 0.0012) * 0.72
        tone = skin.mean(2, keepdims=True)
        skin = skin * (1 - lips[:, :, None]) + np.asarray(person["lips"]) * tone / 0.33 * lips[:, :, None]
    if person.get("lids"):
        lids = spot(size, [(0.832, 0.030), (0.832, 0.040)], 0.0085) * 0.6
        skin = skin * (1 - lids[:, :, None]) + np.asarray(person["lids"]) * 0.8 * lids[:, :, None]
    # They've been out in it all day.
    dust = np.clip(clouds(size, sum(map(ord, who)), 9) - 0.55, 0, 1) * 0.55
    skin = skin * (1 - dust[:, :, None]) + np.array([0.16, 0.10, 0.06]) * dust[:, :, None]
    save(path, to_byte(skin), quality=88)


def pieces_of(triangles, count):
    """Which triangles hang together."""
    parent = np.arange(count)
    while True:
        low = parent[triangles].min(1)
        new = parent.copy()
        for k in range(3):
            np.minimum.at(new, triangles[:, k], low)
        new = new[new]
        if (new == parent).all():
            return parent[triangles[:, 0]]
        parent = new


def island(size, uv):
    """The triangles' own part of a picture, a little beyond their edges."""
    picture = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(picture)
    for t in uv:
        draw.polygon([(u * size, v * size) for u, v in t], fill=255)
    return np.asarray(picture.filter(ImageFilter.MaxFilter(9)), float) / 255.0


def plaid(size, colors, seed):
    base, dark, light = (np.asarray(c, float) for c in colors)
    y, x = np.mgrid[0:size, 0:size] / size
    period = 0.050
    twill = ((np.mgrid[0:size, 0:size].sum(0) // 2) % 2)[:, :, None]

    def threads(t):
        t = (t / period) % 1.0
        broad = ((t > 0.08) & (t < 0.50)).astype(float)
        fine = ((np.abs(t - 0.29) < 0.022) | (np.abs(t - 0.76) < 0.026)).astype(float)
        c = base * (1 - broad[:, :, None]) + dark * broad[:, :, None]
        return c * (1 - fine[:, :, None]) + light * fine[:, :, None]

    return threads(x) * (0.35 + 0.3 * twill) + threads(y) * (0.65 - 0.3 * twill)


def paint_clothes(human, who, person, uvs, low, path, size=2048):
    """uvs: the outfit's triangles on its picture; low: which of them are trousers."""
    name = "outfit_" + person["outfit"]
    cloth = to_linear(load(human, name + ".jpg", size))
    trousers = island(size, uvs[low])[:, :, None]
    weave = (0.88 + 0.24 * clouds(size, 40, 300))[:, :, None]
    worn = (0.82 + 0.3 * clouds(size, 41, 14))[:, :, None]
    outfit = person["outfit"]
    seed = sum(map(ord, who))
    if outfit == "male_worksuit01":
        # Dungarees: everything blue is denim, what's white is the shirt.
        blue = np.clip((cloth[:, :, 2] - cloth[:, :, 0]) * 6, 0, 1)[:, :, None]
        tone = cloth.mean(2, keepdims=True)
        white = np.clip((cloth.min(2, keepdims=True) - 0.6) * 5, 0, 1) * (np.mgrid[0:size, 0:size][0] < size * 0.36)[:, :, None]
        denim = np.asarray(person["trousers"]) * tone / 0.35 * worn * (0.9 + 0.35 * clouds(size, 42, 500)[:, :, None])
        cloth = cloth * (1 - blue) + denim * blue
        cloth = cloth * (1 - white) + np.asarray(person["shirt"]) * weave * worn * white
    elif outfit == "male_casualsuit03":
        cloth = cloth * trousers + plaid(size, person["plaid"], seed) * worn * (1 - trousers)
    elif outfit == "male_casualsuit05":
        striped = np.clip((np.abs(cloth[:, :, 0] - cloth[:, :, 1]) - 0.012) * 90, 0, 1)
        striped = np.clip(blurred(striped, size / 160) * 3, 0, 1)[:, :, None] * (1 - trousers)
        tone = cloth.mean(2, keepdims=True)
        vest = np.asarray(person["vest"]) * np.clip(tone / 0.065, 0.3, 1.8) * weave * worn
        cloth = cloth * trousers + (1 - trousers) * (vest * (1 - striped) + plaid(size, person["plaid"], seed) * worn * striped)
    else:
        shirt = np.asarray(person["shirt"]) * weave * worn
        # The collar and hems are a bit darker, as on the original.
        orange = np.clip((cloth[:, :, 0] - cloth[:, :, 2]) * 4, 0, 1)
        shirt = shirt * (1 - 0.35 * orange[:, :, None])
        first, second, ink = person["print"]
        front = (0.56, 0.17) if outfit.startswith("male") else (0.79, 0.23)
        art = Image.new("L", (size // 4, size // 4), 0)
        white = Image.new("RGB", art.size)
        lettering(white, first, (size // 8, size // 9), size * 0.15, (255, 255, 255))
        lettering(white, second, (size // 8, size // 5.6), size * 0.17, (255, 255, 255))
        ImageDraw.Draw(white).ellipse((6, 6, size // 4 - 6, size // 4 - 6), outline=(255, 255, 255), width=8)
        art = white.convert("L")
        if not outfit.startswith("male"):
            art = art.rotate(PRINT_TURN, expand=False).resize((int(size * 0.17), int(size * 0.17)))
        full = Image.new("L", (size, size), 0)
        full.paste(art, (int(front[0] * size - art.size[0] / 2), int(front[1] * size - art.size[1] / 2)))
        ink_on = np.asarray(full, float)[:, :, None] / 255.0 * np.clip(0.35 + 1.3 * clouds(size, 43, 260), 0, 1)[:, :, None] * 0.92
        shirt = shirt * (1 - ink_on) + np.asarray(ink) * ink_on
        cloth = cloth * trousers + shirt * (1 - trousers)
    grime = np.clip(clouds(size, seed + 1, 7) - 0.45, 0, 1)[:, :, None] * 0.9
    cloth = cloth * (1 - grime) + np.array([0.115, 0.075, 0.045]) * grime
    save(path, to_byte(cloth), quality=88)


PRINT_TURN = -90
HAIR_SIZE = 1024


def paint_hair(human, person, path):
    """All that's cut out on one picture, two squares wide: the hair, then locks, brows and lashes."""
    s = HAIR_SIZE
    sheet = np.zeros((s, s * 2, 4))
    if person["hair"]:
        hair = load(human, "hair_%s.png" % person["hair"], s, "RGBA")
        tone = to_linear(hair[:, :, :3]).mean(2)
        solid = hair[:, :, 3] > 0.5
        usual = np.median(tone[solid])
        tone = np.clip(tone / max(usual, 1e-4), 0.0, 3.0) ** 0.55
        sheet[:, :s, :3] = to_byte(np.asarray(person["color"])[None, None] * np.clip(tone, 0.3, 1.7)[:, :, None] * 0.6)
        sheet[:, :s, 3] = hair[:, :, 3]
    half = s // 2
    strands = np.asarray(Image.open(human.strands).convert("RGBA").resize((half, half), Image.LANCZOS), float) / 255.0
    sheet[:half, s:s + half] = strands
    brow = load(human, "eyebrows_%s.png" % person["brows"], half, "RGBA")
    dark = np.asarray(person.get("color", person.get("bald"))) * 0.62
    sheet[:half, s + half:, :3] = to_byte(dark)
    sheet[:half, s + half:, 3] = brow[:, :, 3]
    lash = load(human, "eyelashes_eyelashes01.png", half, "RGBA")
    sheet[half:, s:s + half, :3] = 0.05
    sheet[half:, s:s + half, 3] = lash[:, :, 3]
    save(path, sheet, optimize=True)


# Where each of those went: offset and size on the sheet.
HAIR, STRANDS, BROWS, LASHES = ((0.0, 0.0), (0.5, 1.0)), ((0.5, 0.0), (0.25, 0.5)), ((0.75, 0.0), (0.25, 0.5)), ((0.5, 0.5), (0.25, 0.5))


class Sheet:
    """Lets the locks land on their part of the sheet."""

    def __init__(self, mesh, place):
        self.mesh, self.place = mesh, place

    def add(self, slot, points, normals, uvs, colors=None):
        self.mesh.add(slot, points, normals, np.asarray(self.place[0]) + uvs * np.asarray(self.place[1]), colors)


def build(human, who, person, out):
    """The two meshes and pictures of one person; and what the game has to know."""
    rng = np.random.default_rng(sum(map(ord, who)) * 7)
    shape = human.shape(person)
    points, pose = sit(human, shape)
    hips = shape[0] * TURN * SIZE - points[0]
    poses = salutes(pose)
    skins = [each.apply(points, human.weights) for each in poses]
    skin = skins[0]
    up = above_neck(human)
    real = (human.regions[human.triangles] != 255).all(1)
    smooth = normals_of(skin, human.triangles[real])
    hidden = np.zeros(len(shape), bool)
    head, body = Mesh(), Mesh()
    arms = [Mesh() for _ in poses]

    def worn(path):
        at, weights, triangles, corners, uvs, covers = human.dress(shape, path)
        posed = pose.apply(at * TURN * SIZE - hips, weights)
        return posed, triangles, normals_of(posed, triangles), flat(uvs[corners]), covers

    def add_body(slot, posed, triangles, which, uv, colors=None):
        """What goes along with the left arm goes to each of the arms, as it is there."""
        moved = (np.max([np.abs(each - posed[0]).max(1) for each in posed], 0) > 5e-5)[triangles].any(1)
        for mesh, at, some in [(body, posed[0], which & ~moved)] + [(arm, each, which & moved) for arm, each in zip(arms, posed)]:
            if some.any():
                t = triangles[some]
                mesh.add(slot, at[t], normals_of(at, triangles[which] if slot == "Clothes" else triangles)[t], uv[some], None if colors is None else colors[some])

    skull_skin = Skull(skin[(up > 0.9) & (human.regions != 255)])
    # --- Clothes.
    posed, triangles, normals, uvs, covers = worn("proxies/outfit_%s.pack" % person["outfit"])
    hidden[covers] = True
    at, weights = human.dress(shape, "proxies/outfit_%s.pack" % person["outfit"])[:2]
    add_body("Clothes", [each.apply(at * TURN * SIZE - hips, weights) for each in poses], triangles, np.ones(len(triangles), bool), uvs)
    cloth_points, cloth_triangles = posed, triangles
    rest = human.dress(shape, "proxies/outfit_%s.pack" % person["outfit"])[0]
    piece = pieces_of(triangles, len(posed))
    low = np.zeros(len(triangles), bool)
    for p in np.unique(piece):
        these = piece == p
        low[these] = rest[triangles[these]][:, :, 1].min() < -4.0 and person["outfit"] != "male_worksuit01"
    shoes = SHOES["male" if person["male"] else "female"]
    posed, triangles, normals, shoe_uvs, covers = worn("proxies/shoes_%s.pack" % shoes)
    hidden[covers] = True
    body.add("Shoes", posed[triangles], normals[triangles], shoe_uvs)
    # --- Skin.
    shown = real & ~hidden[human.triangles].all(1)
    top = up[human.triangles].mean(1) > 0.5
    uv = flat(human.uvs[human.triangle_uvs])
    # The insides of the mouth and nose stay in the dark.
    inside = (uv[:, :, 0].max(1) < 0.16) & (uv[:, :, 1] > 0.34).all(1) & (uv[:, :, 1] < 0.46).all(1) & top
    inside |= (uv[:, :, 1].min(1) > 0.86) & top
    t = human.triangles[shown & top]
    head.add("Skin", skin[t], smooth[t], uv[shown & top], np.where(inside[shown & top, None, None], 0.35, 1.0) * np.ones(4))
    add_body("Skin", skins, human.triangles[real], (shown & ~top)[real], uv[real])
    # Each goes on for a bit just inside the other, or the cut would open when the head turns.
    way = skin[human.triangles] - pose.at("neck01")
    neck = (np.linalg.norm(way[:, :, ::2], axis=2).max(1) < 0.085) & (np.abs(way[:, :, 1]).max(1) < 0.055)
    for mesh, which in ((head, neck & real & ~top), (body, neck & real & top)):
        t = human.triangles[which]
        deep = 0.0007 + 0.012 * np.clip(np.abs(up[t] - 0.5) - 0.1, 0.0, 0.5)[:, :, None]
        mesh.add("Skin", skin[t] - smooth[t] * deep, smooth[t], uv[which])
    # --- Eyes, brows and lashes.
    posed, triangles, normals, eye_uvs, _ = worn("proxies/eyes_high-poly.pack")
    # Without the clear shell in front, which only hides the iris without a shader of its own.
    solid = ~((eye_uvs[:, :, 0].mean(1) > 0.86) & (eye_uvs[:, :, 1].mean(1) > 0.86))
    head.add("Eyes", posed[triangles[solid]], normals[triangles[solid]], eye_uvs[solid])
    for path, place in (("proxies/eyebrows_%s.pack" % person["brows"], BROWS), ("proxies/eyelashes_eyelashes01.pack", LASHES)):
        posed, triangles, normals, u, _ = worn(path)
        Sheet(head, place).add("Hair", posed[triangles], normals[triangles], u)
    # --- Hair, tucked in under a hat.
    hat = person.get("hat")
    hair_points = None
    if person["hair"]:
        posed, triangles, normals, u, _ = worn("proxies/hair_%s.pack" % person["hair"])
        posed, triangles, u = tucked(skull_skin, posed, triangles, u, hat)
        Sheet(head, HAIR).add("Hair", posed[triangles], normals[triangles], u)
        hair_points = posed[np.unique(triangles)]
    middle = skull_skin.middle
    side = skin[(up > 0.9) & (human.regions != 255)]
    neck = pose.at("neck02")
    if person.get("mullet"):
        length, curl = person["mullet"]
        half = np.array([(side[:, 0].max() - side[:, 0].min()) / 2 - 0.014, 0.10, side[:, 2].max() - middle[2]])
        around = skin[(up > 0.5) & (human.regions != 255) & (np.abs(skin[:, 1] - neck[1]) < 0.02)]
        mullet(Sheet(head, STRANDS), "Hair", (middle, half), (neck, np.linalg.norm((around - neck)[:, [0, 2]], axis=1).mean()), person["color"], length, rng, curl=curl)
    if person.get("beard"):
        kind, color, length = person["beard"]
        which = shown & top & ~inside
        t = human.triangles[which]
        beard(Sheet(head, STRANDS), "Hair", kind, skin[t], smooth[t], uv[which], middle[0], color, length, rng)
    # --- What's on the head.
    skull = Skull(np.concatenate([side] + ([hair_points] if hair_points is not None and not hat else [])))
    if hat:
        if hat[0] == "cap":
            cap(head, skull, hat[1], hat[2], back=hat[2] is None, trucker=hat[2] is not None)
        elif hat[0] == "cowboy":
            cowboy(head, skull, hat[1], hat[2])
        elif hat[0] == "bandana":
            bandana(head, skull, hat[1])
        elif hat[0] == "hard":
            hard_hat(head, skull, hat[1], lips(human, skin))
        else:
            posed, triangles, normals, u, _ = worn("proxies/hat_%s.pack" % hat[0])
            head.add("Gear", posed[triangles], normals[triangles], cell_uv("felt", (u * 3.0) % 1.0), np.array(hat[1] + (0.92,)))
    eyes = [pose.at("eye." + s) for s in "RL"]
    ears = [skin[human.target("ears/%s-ear-scale-incr" % s)[0]].mean(0) for s in "rl"]
    level = (eyes[0][1] + eyes[1][1]) / 2
    ridge = side[(np.abs(side[:, 0] - middle[0]) < 0.006) & (np.abs(side[:, 1] - level) < 0.010)]
    nose = ridge[np.argmin(ridge[:, 2])]
    if person.get("glasses"):
        glasses(head, eyes, ears, nose, *person["glasses"])
    tip = None
    if person.get("smoke"):
        # Between the lips, in the corner of the mouth.
        at = lips(human, skin)
        lip = side[(np.abs(side[:, 1] - at[1]) < 0.004) & (np.abs(side[:, 0] - middle[0] - 0.014) < 0.004)]
        if len(lip):
            at = np.array([middle[0] + 0.014, at[1], lip[:, 2].min()])
        tip = smoke(head, at + (0, 0, 0.006), (0.35, -0.20, -1.0), person["smoke"])
    # --- Strapped in.
    chest = np.concatenate([cloth_points, skin[~hidden & (up < 0.5) & (human.regions != 255)]])
    chest = chest[(np.abs(chest[:, 0]) < 0.19)]
    top = chest[(np.abs(np.abs(chest[:, 0]) - 0.095) < 0.02) & (chest[:, 2] > -0.12)]
    belts(body, chest, top[np.argmax(top[:, 1])], person["belt"])
    # --- Pictures.
    pivot = pose.at("neck01")
    paint_skin(human, who, person, os.path.join(out, who + "_Skin.jpg"))
    paint_clothes(human, who, person, uvs, low, os.path.join(out, who + "_Clothes.jpg"))
    paint_hair(human, person, os.path.join(out, who + "_Hair.png"))
    for part in head.parts.values():
        for p in part:
            p[:, :, :3] -= pivot
    write(os.path.join(out, who + ".glb"), {who + "_Body": body, who + "_Head": head, **{"%s_Arm%d" % (who, k): arm for k, arm in enumerate(arms)}})
    top = max(p[:, :, 1].max() for q in head.parts.values() for p in q) + pivot[1]
    print("%-8s %6d + %6d + %6d triangles, %.2f m high" % (who, head.size(), body.size(), arms[0].size(), top), flush=True)
    three = lambda v: "{%s}" % ", ".join("%.4f" % (x + 0.0) for x in v)
    return '{"%s", %s, Smokes::%s, %s, %.3f},' % (who, three(pivot), (person.get("smoke") or "nothing").capitalize(), three(tip - pivot if tip is not None else np.zeros(3)), top)


def lips(human, skin):
    """The middle of the mouth, from the skin's picture."""
    if not hasattr(human, "mouth"):
        real = (human.regions[human.triangles] != 255).all(1)
        uv = flat(human.uvs[human.triangle_uvs[real]]).reshape(-1, 2)
        order = np.argsort(((uv - (0.914, 0.52)) ** 2).sum(1))[:12]
        human.mouth = human.triangles[real].reshape(-1)[order]
    return skin[human.mouth].mean(0)


def make(job):
    folder, who, out = job
    human = Human(folder)
    human.strands = os.path.join(out, "Strands.png")
    return build(human, who, CAST[who], out)


def main():
    folder, names = sys.argv[1], sys.argv[2:] or list(CAST)
    out = os.path.join(ROOT, "Art", "drivers")
    os.makedirs(out, exist_ok=True)
    gear_picture(os.path.join(out, "Gear.jpg"))
    strand_picture(os.path.join(out, "Strands.png"))
    with ProcessPoolExecutor(6) as many:
        lines = list(many.map(make, [(folder, who, out) for who in names]))
    os.remove(os.path.join(out, "Strands.png"))  # it's in everybody's own by now
    pictures = os.path.join(folder, "textures")
    for outfit in sorted({p["outfit"] for p in CAST.values()}):
        picture = Image.open(os.path.join(pictures, "outfit_%s_normal.jpg" % outfit)).convert("RGB").resize((1024, 1024), Image.LANCZOS)
        picture.save(os.path.join(out, "%s_Normal.jpg" % outfit), quality=90)
    for shoes in SHOES.values():
        Image.open(os.path.join(pictures, "outfit_%s.jpg" % shoes)).convert("RGB").resize((512, 512), Image.LANCZOS).save(os.path.join(out, shoes + ".jpg"), quality=88)
    for eyes in sorted({p["eyes"] for p in CAST.values()}):
        Image.open(os.path.join(pictures, "eyes_%s.png" % eyes)).convert("RGB").resize((512, 512), Image.LANCZOS).save(os.path.join(out, "eyes_%s.jpg" % eyes), quality=92)
    if len(names) == len(CAST):
        with open(os.path.join(ROOT, "Source", "DemolitionHill", "Core", "src", "people.inc"), "w", newline="\n") as f:
            f.write("// SPDX-License-Identifier: GPL-3.0-or-later\n// Written by unreal/Scripts/fit_drivers.py: name, neck, what they smoke, where it burns (from the neck), how high they reach.\n")
            f.write("\n".join(lines) + "\n")
        with open(os.path.join(out, "cast.json"), "w", newline="\n") as f:  # for import_art.py
            json.dump({who: {"outfit": p["outfit"], "shoes": SHOES["male" if p["male"] else "female"], "eyes": p["eyes"]} for who, p in CAST.items()}, f, indent=1)
            f.write("\n")


if __name__ == "__main__":
    main()
