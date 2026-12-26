# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns a downloaded car model into one of the game's cars.

Sizes it to the wheels and collision boxes every car drives with, makes room
for our bigger tyres, cuts the panels that can come off out along their gaps,
and splits big triangles so that dents have something to bend. Writes the car
(unreal/Art/<Name>.glb), its textures (unreal/Art/zhabotinsky/, which all of
this author's cars share) and how its loose pieces hang (Core/src/car_pieces/<Name>.inc).

    python -I unreal/Scripts/fit_car.py Coupe path/to/doutrive_78_-_low_poly_model.glb

(Sedan: chapman_73, Wagon: fairheaven_sw_84, Hatch: tiara_gt_83_tuned, Van:
shvan_92_custom, Muscle: phoenix_455_71. Truck, which pulls the trailer and
never breaks: lightbody_90_md_pickup.)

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

# Which of our slots a material goes to, by a part of its name; the first counts.
SLOTS = [("odymat", "Paint"), ("UCB_BOTTOM_LT", "FrameLight"), ("UCB_BOTTOM_GT", "FrameDark"), ("Interior_Trim", "FrameDark"), ("UCB_BOTTOM", "Frame"),
         ("Interiors", "SeatsDark"), ("Lights_and_Glass", "LampsLit"), ("Tire", "Wheel"), ("Numberplates", "Plate"), ("Carbadges", "Badge")]
PICTURES = {"Frame": "frame", "FrameLight": "frame_light", "FrameDark": "frame_dark", "Seats": "seats", "SeatsDark": "seats_dark", "Wheel": "wheel", "LampsLit": "lights", "Plate": "plate", "Badge": "badge"}
# The rim of the steering wheel from the hips, as fit_drivers.py has it.
HANDS = {"at": np.array([0.0, 0.365, -0.375]), "normal": (0.0, 0.48, 0.877), "radius": 0.175}
LIGHTS = ["Steering", "Headlights", "Blinkers", "Brakelight", "Stoplight", "Reverse", "Numberplate"]

# Everything that is particular to a model, in its own coordinates. Meshes and
# materials are found by a part of their name.
#   axles          x of front and rear, and their height
#   widen          on top of what the wheelbase asks for
#   overhang       how nose and tail are drawn out (or in) to the collision box
#   arches         front and rear: radius, the one we need, and where the metal is left alone
#   door, bed      gaps in front of the doors and before the rear wings: x by height, from the bottom up
#   nose, tail     where the front wings end, and the rear ones
#   inner, wing_top  front and rear |z| the wings start at, and how high the rear ones go
#   other_gaps     more gaps, just to darken them
#   seat           x, z of the driver's hips; how big people are in there (hip_height: y)
#   slide          up and back, in the car's space: how far the driver's seat goes to meet their back
#   column         how long a steering column to add, where the wheel has come away from its own
#   pieces         meshes that can come off
#   lid_glass      windows that go with the TrunkPanel
#   carve, bits    parts of the frame, lamps and badges that go with a piece: the box their
#                  triangles, or all of a loose bit, lie in. WingF and WingR are for both sides
CARS = {
    "Sedan": {
        "style": 0,
        "axles": (1.7182, -1.4244, 0.3401), "widen": 1.04, "lift": 0.05, "overhang": (1.14, 0.78),
        "arches": ((0.40, 0.45, 0.72), (0.33, 0.44, 0.78)),
        "skin": ["73_Body_Chapman"], "bends": ["Interior", *LIGHTS], "stiff": ["Suspension"], "wheel": "WheelStock_FR",
        "door": [(0.350, 1.028), (0.470, 1.054), (0.498, 1.056), (0.650, 1.061), (0.761, 1.057), (0.870, 1.030), (0.980, 0.976)],
        "bed": [(0.350, -0.938), (0.457, -0.979), (0.479, -0.993), (0.614, -1.096), (0.646, -1.130), (0.667, -1.155), (0.738, -1.159), (0.862, -1.149), (0.983, -1.100), (1.001, -1.087)],
        "other_gaps": [[(0.350, -0.170), (0.523, -0.154), (0.637, -0.151), (0.751, -0.158), (0.868, -0.176), (0.985, -0.198)]],
        "nose": 2.45, "tail": -2.60, "inner": (0.83, 0.88), "wing_top": 0.95,
        "seat": (0.07, -0.399, 0.97), "hip_height": 0.43, "slide": (-0.05, 0.05),
        "pieces": {"FrontBumper": ["Bumper_Front", "Numberplate_Front"], "RearBumper": ["Bumper_Rear"], "HoodPanel": ["73_Hood"], "TrunkPanel": ["Trunk_Door"]},
        "bits": {
            "MirrorL": [((0.50, 0.88, -1.07), (0.66, 1.12, -0.90))],
            "Exhaust": [((-2.70, 0.20, 0.03), (1.60, 0.40, 0.50))],
            "WingF": [((1.06, 0.74, -1.0), (2.50, 0.78, -0.92))],
            "WingR": [((-2.62, 0.67, -1.0), (-1.16, 0.75, -0.90))],
        },
    },
    "Coupe": {
        "style": 1,
        "axles": (1.4015, -1.325, 0.2863), "widen": 1.042, "lift": 0.05, "overhang": (1.197, 1.10),
        "arches": ((0.40, 0.455, 0.70), (0.40, 0.455, 0.70)),
        "skin": ["Body_DOU"],
        "bends": ["Front_Plate", "Interior", "Steering", "Headlights", "Taillights", "Blinkers", "Brakelights", "Reverse"],
        "lenses": True,  # its headlights are nothing but their glass
        "stiff": ["Suspension", "Rollcage"], "wheel": "WheelStock_FR", "seats": "Seats",
        "door": [(0.279, 0.722), (0.345, 0.741), (0.511, 0.771), (0.578, 0.773), (0.649, 0.770), (0.704, 0.767), (0.802, 0.748), (0.816, 0.744), (0.849, 0.716)],
        "bed": [(0.298, -0.472), (0.365, -0.482), (0.460, -0.495), (0.531, -0.501), (0.590, -0.502), (0.668, -0.499), (0.724, -0.496), (0.821, -0.487), (0.870, -0.474)],
        "nose": 9.0, "tail": [(0.383, -2.039), (0.557, -2.036), (0.748, -2.034), (0.897, -2.032)],
        "inner": (0.645, 0.645), "wing_top": 0.851,
        "seat": (0.063, -0.345, 0.97), "hip_height": 0.421, "slide": (-0.02, -0.055),
        "cage": -0.02,  # clear of the roof
        "pieces": {
            "FrontBumper": ["BUMPER_FRONT"], "RearBumper": ["BUMPER_REAR"], "HoodPanel": ["Hood"],
            "TrunkPanel": ["DOOR_TRUNK", "Door_trunk_inner", "Numberplates"],
        },
        "bits": {
            "MirrorL": [((0.40, 0.81, -0.88), (0.55, 1.02, -0.72))],
            "Exhaust": [((-0.80, 0.17, -0.72), (1.11, 0.35, 0.13))],
            "WingF": [((0.99, 0.26, -0.86), (1.98, 0.70, -0.71)), ((0.79, 0.49, -0.83), (1.0, 0.56, -0.80))],
            "WingR": [((-2.0, 0.30, -0.86), (-0.95, 0.70, -0.72))],
        },
        # Its tailgate folds down and its exhaust drags; the rest as on every car (see hinges).
        "hang": {
            "TrunkPanel": (1, (-2.20, 0.500, 0.0), (-2.10, 0.898, 0.0), "x", 58, 12, 1.95, 0.0, False, False, -1),
            "Exhaust": (1, (1.08, 0.30, -0.05), (-0.70, 0.22, -0.55), "x", 48, 20, 1.00, 0.0, False, False, -1),
        },
    },
    "Wagon": {
        "style": 2, "middle": -24.0,
        "axles": (1.4179, -1.2337, 0.3180), "widen": 1.0, "lift": 0.05, "overhang": (0.93, 0.74),
        "arches": ((0.40, 0.455, 0.72), (0.35, 0.45, 0.76)),
        "skin": ["SW80_body"], "bends": ["Front_Plate0", "Front_Plate_Inner", "Interior", *LIGHTS], "stiff": ["Suspension"], "wheel": "WheelStock_FR",
        "frame": ["Bottom", "SW84_Trim", "Roofrack"],
        "door": [(0.241, 0.835), (0.271, 0.8375), (0.307, 0.840), (0.394, 0.8645), (0.486, 0.8765), (0.527, 0.880), (0.570, 0.8825), (0.601, 0.8815), (0.671, 0.8755), (0.760, 0.861), (0.817, 0.8415), (0.865, 0.807)],
        "bed": [(0.309, -0.785), (0.394, -0.8005), (0.482, -0.818), (0.525, -0.834), (0.570, -0.863), (0.652, -0.9695), (0.674, -0.986), (0.722, -1.007), (0.773, -1.024), (0.819, -1.027), (0.870, -1.017)],
        "other_gaps": [[(0.308, -0.2025), (0.395, -0.186), (0.486, -0.172), (0.525, -0.1645), (0.570, -0.160), (0.601, -0.161), (0.671, -0.1595), (0.760, -0.165), (0.817, -0.176), (0.867, -0.190)]],
        "nose": 9.0, "tail": -2.28, "inner": (0.735, 0.70), "wing_top": 0.87,
        "seat": (-0.03, -0.34, 0.97), "hip_height": 0.44, "slide": (-0.05, 0.05),
        "pieces": {"FrontBumper": ["Bumper_front", "Numberplate_Front"], "RearBumper": ["Bumper_Rear"], "HoodPanel": ["LT84_Hood"],
                   "TrunkPanel": ["Trunkdoor", "Trunk_door_inner", "trunk_door_Badges", "Numberplate_Rear"]},
        "lid_glass": "Glass_Rear",
        "carve": {"MirrorL": ((0.37, 0.86, -0.94), (0.70, 1.0, -0.79))},
        "bits": {
            "Exhaust": [((-2.40, 0.20, -0.45), (1.30, 0.41, -0.08))],
            "WingF": [((1.85, 0.47, -0.84), (2.01, 0.52, -0.80))],
        },
    },
    "Hatch": {
        "style": 3, "headlights": 0.3,  # their picture is bright already
        "axles": (1.2825, -1.1072, 0.3261), "widen": 1.03, "lift": 0.05, "overhang": (1.24, 0.92),
        "arches": ((0.40, 0.45, 0.72), (0.36, 0.44, 0.74)),
        "skin": ["83_Body_Tiara"], "bends": ["Interior", *LIGHTS], "stiff": ["Suspension"], "wheel": "WheelTuner_FR",
        "door": [(0.239, 0.7225), (0.250, 0.723), (0.297, 0.7345), (0.346, 0.743), (0.476, 0.756), (0.539, 0.758), (0.592, 0.760), (0.606, 0.761), (0.629, 0.760), (0.711, 0.7535), (0.765, 0.7465), (0.832, 0.7345)],
        "bed": [(0.250, -0.545), (0.296, -0.552), (0.346, -0.562), (0.476, -0.584), (0.540, -0.5875), (0.592, -0.591), (0.605, -0.5905), (0.628, -0.590), (0.713, -0.570), (0.764, -0.555), (0.816, -0.532)],
        "nose": 1.79, "tail": -1.87, "inner": (0.605, 0.60), "wing_top": 0.80,
        "seat": (0.0, -0.355, 0.97), "hip_height": 0.445, "slide": (0.02, -0.14), "column": 0.27,
        "pieces": {"FrontBumper": ["Bumper_Front", "Numberplate_Front"], "RearBumper": ["Bumper_rear"], "HoodPanel": ["83_Hood"], "TrunkPanel": ["Trunkdoor"]},
        "lid_glass": "Trunkdoor_Glass",
        "carve": {"MirrorL": ((0.40, 0.79, -0.88), (0.66, 0.97, -0.675))},
        "bits": {
            "Exhaust": [((-2.10, 0.14, -0.50), (1.33, 0.41, -0.05))],
            "WingF": [((0.75, 0.43, -0.77), (0.95, 0.51, -0.71))],
            "WingR": [((-0.79, 0.43, -0.77), (-0.58, 0.51, -0.72))],
        },
    },
    "Van": {
        "style": 4, "fineness": 0.12,  # it has twice the metal of the others
        "axles": (1.8040, -1.3312, 0.3500), "widen": 1.07, "lift": 0.05, "overhang": (1.9, 1.2),
        "arches": ((0.40, 0.445, 0.72), (0.38, 0.44, 0.74)),
        "skin": ["92_Body_Shvan", "Infvan"], "bends": ["Interior", *LIGHTS], "stiff": ["Suspension"], "wheel": "WheelCustom_FR",
        "door": [(0.440, 1.332), (0.556, 1.330), (0.570, 1.338), (0.631, 1.369), (0.698, 1.424), (0.731, 1.459), (0.773, 1.513), (0.808, 1.590), (0.826, 1.649), (0.832, 1.698), (0.834, 1.767), (0.989, 1.764), (1.251, 1.765)],
        "bed": [(0.300, -0.573), (1.830, -0.574)],
        "other_gaps": [[(0.300, 0.741), (1.400, 0.743), (1.850, 0.738)]],
        "nose": 2.28, "tail": -2.22, "inner": (0.785, 0.74), "wing_top": 1.30,
        "seat": (0.97, -0.408, 1.0), "hip_height": 0.85, "slide": (-0.06, 0.08),
        "pieces": {"FrontBumper": ["Bumper_front", "Bullbar", "Numberplate_front"], "RearBumper": ["Bumper_rear", "Numberplate_rear"], "HoodPanel": ["92_Hood"]},
        "bits": {
            "MirrorL": [((1.33, 1.18, -1.19), (1.47, 1.50, -0.88))],
            "Exhaust": [((-2.10, 0.30, -0.92), (-0.90, 0.47, -0.15))],
            "WingF": [((2.15, 0.90, -0.96), (2.28, 0.99, -0.90))],
            "WingR": [((-2.34, 0.56, -0.96), (-0.57, 0.65, -0.65)), ((-2.28, 0.89, -0.96), (-2.14, 0.98, -0.89))],
        },
    },
    "Muscle": {
        "style": 5,
        "axles": (1.4983, -1.2424, 0.3260), "widen": 0.93, "lift": 0.05, "overhang": (1.22, 0.80),
        "arches": ((0.42, 0.455, 0.72), (0.42, 0.455, 0.72)),
        "skin": ["445_Body_Phoenix"], "bends": ["Interior", *LIGHTS], "stiff": ["Suspension"], "wheel": "WheelStock_FR",
        "door": [(0.203, 0.581), (0.257, 0.5985), (0.300, 0.613), (0.343, 0.628), (0.443, 0.653), (0.529, 0.6635), (0.593, 0.6655), (0.606, 0.6645), (0.671, 0.6575), (0.711, 0.6485), (0.757, 0.622), (0.779, 0.609), (0.814, 0.584), (0.856, 0.5505), (0.887, 0.51), (0.897, 0.48)],
        "bed": [(0.267, -0.667), (0.337, -0.6815), (0.445, -0.7015), (0.533, -0.7195), (0.591, -0.732), (0.603, -0.7345), (0.734, -0.7525), (0.792, -0.7575), (0.834, -0.7565), (0.857, -0.7525), (0.915, -0.738), (0.928, -0.727), (0.936, -0.713)],
        "nose": [(0.432, 1.60), (0.437, 2.04), (0.456, 2.12), (0.469, 2.138), (0.492, 2.150)], "tail": -2.15, "inner": (0.795, 0.62), "wing_top": 0.88,
        "other_gaps": [[(0.469, 2.138), (0.492, 2.150), (0.773, 2.149)]],
        "chin": 0.505,  # no bumper up front: its nose below the grille does as one
        "seat": (-0.28, -0.37, 0.97), "hip_height": 0.39, "slide": (-0.02, -0.035),
        "pieces": {"FrontBumper": [], "RearBumper": ["Bumper_rear", "np_Numberplates"], "HoodPanel": ["445_Hood"], "TrunkPanel": ["Trunkdoor"]},
        "bits": {
            "FrontBumper": [((1.60, 0.10, -1.1), (2.50, 0.505, 1.1))],
            "MirrorL": [((0.22, 0.82, -1.05), (0.38, 1.04, -0.88))],
            "Exhaust": [((-2.55, 0.18, -0.55), (1.44, 0.42, -0.02))],
            "WingF": [((0.86, 0.34, -0.96), (1.0, 0.56, -0.84)), ((1.94, 0.50, -0.95), (2.11, 0.58, -0.90)), ((0.69, 0.50, -0.96), (0.88, 0.56, -0.90))],
            "WingR": [((-2.14, 0.49, -0.90), (-1.96, 0.58, -0.83))],
        },
    },
}

# In one piece: it never breaks.
CARS["Truck"] = {
    "axle": 1.75, "wheel_size": (0.38, 0.28, -0.37), "beacons": (0.62, 1.68, 0.36),
    "axles": (1.9284, -1.2330, 0.3848), "widen": 0.95, "lift": 0.01, "overhang": (1.4, 0.92),
    "arches": ((0.42, 0.435, 0.74), (0.42, 0.435, 0.74)),
    "skin": ["Body_UTL", "Hood_UTL", "Truckbed_UTL", "Bumper_Front_UTL"], "bends": ["Interior", *LIGHTS],
    "frame": ["_bottom", "Truckbed_Trim", "Bumper_front_inner", "Bumper_rear", "Bullbar"], "stiff": ["suspension"], "wheel": "WheelStock_FR",
    "seats": "Seats", "fineness": 0.14, "seat": (0.52, -0.38, 1.0), "hip_height": 0.81, "slide": (-0.07, 0.06),
    "pieces": {}, "bits": {},
}

CELL = 5000.0  # corners closer than 0.2 mm are one


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def flat_normals(points, triangles):
    normals = np.zeros_like(points)
    across = np.cross(points[triangles[:, 1]] - points[triangles[:, 0]], points[triangles[:, 2]] - points[triangles[:, 0]])
    for k in range(3):
        np.add.at(normals, triangles[:, k], across)
    return unit(normals)


class Model:
    """The meshes of a GLB with every node's transform applied."""

    KINDS = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}
    WIDTHS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}

    def __init__(self, path, middle=0.0, lenses=True):
        self.middle, self.lenses = middle, lenses
        self.data = open(path, "rb").read()
        length = struct.unpack_from("<I", self.data, 12)[0]
        self.json = json.loads(self.data[20:20 + length])
        self.start = 28 + length
        self.parts, self.windows = [], []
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
                if p.get("mode", 4) != 4:
                    continue  # lines
                at = p["attributes"]
                points = self.accessor(at["POSITION"]).astype(float) @ matrix[:3, :3].T + matrix[:3, 3]
                if "NORMAL" in at:
                    normals = unit(self.accessor(at["NORMAL"]).astype(float) @ np.linalg.inv(matrix[:3, :3]))
                else:
                    normals = flat_normals(points, self.accessor(p["indices"]).reshape(-1, 3).astype(int))
                uvs = self.accessor(at["TEXCOORD_0"]).astype(float) if "TEXCOORD_0" in at else np.zeros((len(points), 2))
                colors = np.ones((len(points), 4))
                if "COLOR_0" in at:
                    colors = self.accessor(at["COLOR_0"]).astype(float)
                    colors = colors / (1.0 if self.json["accessors"][at["COLOR_0"]]["componentType"] == 5126 else 255.0 if colors.max() < 256 else 65535.0)
                corners = np.hstack([points, normals, uvs, colors])
                corners[:, 2] -= self.middle
                material = self.json["materials"][p["material"]]["name"]
                part = (node["name"], material, corners[self.accessor(p["indices"]).reshape(-1, 3)])
                if "Transp" in material and "light" not in node["name"].lower().split("ucb_")[0]:
                    self.windows.append(part)
                elif "Transp" not in material or self.lenses:
                    self.parts.append(part)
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
        front, rear, self.height = car["axles"]
        self.scale = 2.0 * AXLE / (front - rear)
        self.middle = (front + rear) * 0.5

    def points(self, p, lift=True, arches=True):
        c = self.car
        out = np.stack([p[:, 2] * self.scale * c["widen"], (p[:, 1] - self.height) * self.scale + WHEEL_REST + (c["lift"] if lift else 0.0), (self.middle - p[:, 0]) * self.scale], axis=1)
        for side, more, (reach, wanted, end) in zip((-1.0, 1.0), c["overhang"], c["arches"]):
            past = np.maximum(out[:, 2] * side - AXLE - wanted, 0.0)
            out[:, 2] += side * past * (more - 1.0)
        if arches:
            for z, (reach, wanted, end) in zip((-AXLE, AXLE), c["arches"]):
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


def line(gap):
    """x of a gap by height."""
    if isinstance(gap, float):
        return lambda y: np.full_like(y, gap)
    return lambda y: np.interp(y, *zip(*gap))


def cut_skin(car, skin):
    """The painted shell, with the wings taken out of it along the gaps."""
    if "door" not in car:
        return {"": skin}
    before = lambda name: (lambda p: p[:, 0] - line(car[name])(p[:, 1]))
    left = lambda t: t[:, :, 2].mean(1) < 0
    front, rest = clip(skin, before("door"))
    nose, front = clip(front, before("nose"))
    front, cowl = clip(front, lambda p: np.abs(p[:, 2]) - car["inner"][0])
    found = {"WingFL": front[left(front)], "WingFR": front[~left(front)]}
    if "chin" in car:
        nose, found["FrontBumper"] = clip(nose, lambda p: p[:, 1] - car["chin"])
    cabin, rear = clip(rest, before("bed"))
    side, tail = clip(rear, before("tail"))
    side, rail = clip(side, lambda p: car["wing_top"] - p[:, 1])
    side, inside = clip(side, lambda p: np.abs(p[:, 2]) - car["inner"][1])
    found["WingRL"], found["WingRR"] = side[left(side)], side[~left(side)]
    found[""] = np.concatenate([nose, cowl, cabin, tail, rail, inside])
    return found


def in_gaps(car, triangles):
    """Which triangles are the walls of a gap between panels: no paint or light gets there."""
    p = triangles[:, :, :3]
    inside = np.zeros(len(triangles), bool)
    if "door" not in car:
        return inside
    for gap in [car["door"], car["bed"], *([] if isinstance(car["tail"], float) else [car["tail"]]), *car.get("other_gaps", [])]:
        inside |= ((np.abs(p[:, :, 0] - line(gap)(p[:, :, 1])) < 0.011) & (p[:, :, 1] > gap[0][0] - 0.04) & (p[:, :, 1] < gap[-1][0] + 0.02)).all(1)
    return inside & (np.abs(p[:, :, 2]).min(1) > 0.5)


def shared_out(car, triangles):
    """The parts of a mesh that go with a piece, and the rest."""
    boxes = []
    for piece, found in car["bits"].items():
        for low, high in found:
            if piece in ("WingF", "WingR"):
                boxes += [(piece + "L", low, high), (piece + "R", (low[0], low[1], -high[2]), (high[0], high[1], -low[2]))]
            else:
                boxes.append((piece, low, high))
    for piece, (low, high) in car.get("carve", {}).items():
        within = ((triangles[:, :, :3] >= low) & (triangles[:, :, :3] <= high)).all((1, 2))
        if within.any():
            yield piece, triangles[within]
        triangles = triangles[~within]
    whole = []
    for bit in loose_bits(triangles) if len(triangles) else []:
        low, high = bit[:, :, :3].min((0, 1)), bit[:, :, :3].max((0, 1))
        own = next((p for p, a, b in boxes if (low >= a).all() and (high <= b).all()), "")
        if own:
            yield own, bit
        else:
            whole.append(bit)
    if whole:
        yield "", np.concatenate(whole)


def seat(car, fit):
    """Where the driver's hips are, and how big whoever sits there is drawn."""
    x, z, size = car["seat"]
    return fit.points(np.array([[x, car["hip_height"], z]]), arches=False)[0], size


def slid(car, fit, triangles, placed):
    """The driver's seat, and its headrest, moved to the driver's back: everything in one piece
    behind their hips' front and round their middle."""
    if "slide" not in car:
        return placed
    hip, _ = seat(car, fit)
    corners = np.unique(np.round(triangles[:, :, :3].reshape(-1, 3), 4), axis=0, return_inverse=True)[1].reshape(-1, 3)
    whole = np.arange(corners.max() + 1)
    while True:
        lower = whole.copy()
        np.minimum.at(lower, corners.reshape(-1), np.repeat(whole[corners].min(1), 3))
        lower = lower[lower]
        if (lower == whole).all():
            break
        whole = lower
    bit = whole[corners[:, 0]]
    for k in np.unique(bit):
        p = placed[bit == k][:, :, :3].reshape(-1, 3)
        low, high = p.min(0), p.max(0)
        if low[0] < hip[0] < high[0] and high[0] - low[0] < 0.65 and high[2] > hip[2] and low[2] < hip[2] + 0.75 and high[1] - low[1] > 0.02:
            placed[bit == k, :, :3] += (0.0, *car["slide"])
    return placed


def steering(car, fit, parts):
    """The wheel comes to the driver's hands (RIM in fit_drivers.py): how to get its corners there."""
    hip, size = seat(car, fit)
    points = np.concatenate([p[:, :, :3].reshape(-1, 3) for p in parts])
    middle = (points.max(0) + points.min(0)) / 2
    for _ in range(20):  # the rim is what lies furthest from the middle of it
        _, _, axes = np.linalg.svd(points - points.mean(0), full_matrices=False)
        out = np.hypot((points - middle) @ axes[0], (points - middle) @ axes[1])
        rim = points[out > np.percentile(out, 60)]
        middle = (rim.max(0) + rim.min(0)) / 2
    _, _, axes = np.linalg.svd(rim - rim.mean(0), full_matrices=False)
    facing = axes[2] * np.sign(axes[2][2])
    larger = HANDS["radius"] * size / np.median(np.linalg.norm(rim - middle, axis=1))
    a = math.atan2(HANDS["normal"][1], HANDS["normal"][2]) - math.atan2(facing[1], facing[2])
    turn = np.array([[1, 0, 0], [0, math.cos(a), math.sin(a)], [0, -math.sin(a), math.cos(a)]])
    print("seat: {{%.3f, %.3f, %.3f}, %.2f}, wheel %.2f times as large, turned by %.1f degrees" % (*hip, size, larger, math.degrees(a)))

    def there(placed):
        placed[:, :, :3] = (placed[:, :, :3] - middle) @ turn.T * larger + hip + HANDS["at"] * size
        placed[:, :, 3:6] = placed[:, :, 3:6] @ turn.T
        return placed
    return there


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


def hinges(car, fit, pieces):
    """How each loose piece hangs: zone, hinge, free end, axis, lets go at, falls
    off at, furthest (rad), air, lid, tears, end. From where the piece is."""
    found = {}
    for name, zone in (("FrontBumper", 0), ("RearBumper", 1), ("HoodPanel", 0), ("TrunkPanel", 1), ("WingFL", 6), ("WingFR", 7), ("WingRL", 8), ("WingRR", 9), ("MirrorL", 2), ("Exhaust", 1)):
        if name not in pieces:
            continue
        p = np.concatenate([np.concatenate(s) for s in pieces[name].values()])[:, :, :3].reshape(-1, 3)
        low, high = p.min(0), p.max(0)
        height = lambda z: p[np.abs(p[:, 2] - z) < 0.1, 1].mean()
        if name in car.get("hang", {}):
            zone, hinge, end, *how = car["hang"][name]
            hinge, end = fit.spot(hinge), fit.spot(end)
        elif "Bumper" in name:
            side, y, z = high[0] * 0.92, (low[1] + high[1]) * 0.5, (low[2] + high[2]) * 0.5
            hinge, end, how = (side, y, z), (-side, y, z), ("z", 50, 12, 1.00, 0.0, False, False, -1)
        elif name == "HoodPanel":
            hinge, end, how = (0, height(high[2]), high[2]), (0, height(low[2]), low[2]), ("x", 60, 16, 1.45, 1.0, True, False, -1)
        elif name == "TrunkPanel":
            hinge, end, how = (0, height(low[2]), low[2]), (0, height(high[2]), high[2]), ("x", 55, 6, 1.30, 0.15, True, False, -1)
        elif "Wing" in name:
            side = high[0] - 0.03 if name[-1] == "R" else low[0] + 0.03
            near, far = (high[2], low[2]) if name[4] == "F" else (low[2], high[2])
            hinge, end, how = (side, 0, near), (side, 0, far), ("y", -1, 80, 0.10, 0.0, False, True, 0 if name[4] == "F" else 1)
        elif name == "MirrorL":
            z = (low[2] + high[2]) * 0.5
            hinge, end, how = (high[0], low[1], z), (low[0], (low[1] + high[1]) * 0.5, z), ("z", 70, 35, 1.75, 0.0, False, False, -1)
        else:
            x = (low[0] + high[0]) * 0.5
            hinge, end, how = (x, high[1], low[2]), (x, low[1], high[2]), ("x", 48, 20, 1.00, 0.0, False, False, -1)
        found[name] = (zone, np.array(hinge, float), np.array(end, float), *how)
    return found


def write_table(path, car, fit, pieces):
    lines = ["// SPDX-License-Identifier: GPL-3.0-or-later", "// Written by unreal/Scripts/fit_car.py: how the loose pieces hang (dh::port::PieceSpec)."]
    three = lambda v: "{%s}" % ", ".join("%.4f" % (x + 0.0) for x in v)
    for name, (zone, at, to, axis, dangle, drop, most, air, lid, tears, end_zone) in hinges(car, fit, pieces).items():
        lines.append('{%d, "%s", %d, %s, %s, %s, %.1f, %.1f, %.2f, %.2f, %s, %s, %d},' % (
            car["style"], name, zone, three(at), three(to - at), three([float(axis == a) for a in "xyz"]), dangle, drop, most, air,
            str(lid).lower(), str(tears).lower(), end_zone))
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def write_textures(folder, model, slot_of, used):
    """The pictures this car needs that no other one has brought yet."""
    pbr = "pbrMetallicRoughness"
    for material in [m["name"] for m in model.json["materials"]]:
        slot = slot_of(material)
        if slot not in used or slot not in PICTURES or "Interior_Trim" in material:
            continue
        name = os.path.join(folder, PICTURES[slot])
        if slot in ("Plate", "Badge"):
            picture = model.picture(material, pbr, "baseColorTexture").convert("RGBA")
            picture.thumbnail((1024, 1024), Image.LANCZOS)
            files = {name + "_color.png": picture}
        else:
            files = {name + "_color.jpg": model.picture(material, pbr, "baseColorTexture").convert("RGB")}
            rough = model.picture(material, pbr, "metallicRoughnessTexture")
            if rough is not None:  # occlusion, roughness, metal
                files[name + "_orm.jpg"] = rough.convert("RGB")
        for path, picture in files.items():
            if not os.path.exists(path):
                picture.save(path, **({"optimize": True} if path.endswith("png") else {"quality": 92}))
                print("new:", os.path.basename(path), picture.size)


def box(low, high, color=(1.0, 1.0, 1.0, 1.0), tile=1.0):
    """A plain one, with a picture `tile` metres across on each side."""
    low, high = np.array(low, float), np.array(high, float)
    out = []
    for axis in range(3):
        u, v = (axis + 1) % 3, (axis + 2) % 3
        for side in (0, 1):
            corners = np.zeros((4, 12))
            for k, (a, b) in enumerate(((0, 0), (1, 0), (1, 1), (0, 1)) if side else ((0, 0), (0, 1), (1, 1), (1, 0))):
                corners[k, axis] = (low, high)[side][axis]
                corners[k, u], corners[k, v] = (low, high)[a][u], (low, high)[b][v]
                corners[k, 6:8] = corners[k, [2 if axis != 2 else 0, 1 if axis != 1 else 0]] / tile
            corners[:, 3 + axis] = 2 * side - 1
            corners[:, 8:12] = color
            out += [corners[[0, 1, 2]], corners[[0, 2, 3]]]
    return np.array(out)


def rod(start, end, radius, sides=12):
    """A round one, black, without ends."""
    along = (end - start) / np.linalg.norm(end - start)
    across = np.cross(along, (1.0, 0.0, 0.0))
    across /= np.linalg.norm(across)
    around = [math.cos(a) * across + math.sin(a) * np.cross(along, across) for a in np.linspace(0.0, 2.0 * math.pi, sides + 1)]
    out = []
    for a, b in zip(around, around[1:]):
        corner = lambda at, n: np.concatenate([at + n * radius, n, [0.0, 0.0], (0.03, 0.03, 0.03, 1.0)])
        out += [[corner(start, a), corner(start, b), corner(end, b)], [corner(start, a), corner(end, b), corner(end, a)]]
    return np.array(out)


def main():
    global AXLE, WHEEL_RADIUS, WHEEL_WIDTH, WHEEL_REST
    name, path = sys.argv[1], sys.argv[2]
    car = CARS[name]
    AXLE = car.get("axle", AXLE)
    WHEEL_RADIUS, WHEEL_WIDTH, WHEEL_REST = car.get("wheel_size", (WHEEL_RADIUS, WHEEL_WIDTH, WHEEL_REST))
    model, fit, pieces = Model(path, car.get("middle", 0.0), car.get("lenses", False)), Fit(car), Pieces()

    def slot_of(material):
        slot = next(slot for key, slot in SLOTS if key in material)
        return car.get("seats", slot) if slot == "SeatsDark" else slot

    for label, material, triangles in model.find(*car["skin"]):
        if slot_of(material) != "Paint":
            continue
        for piece, part in cut_skin(car, split(triangles, car.get("fineness", 0.085))).items():
            gaps, placed = in_gaps(car, part), fit.place(part)
            placed[gaps, :, 8:11] = 0.01
            pieces.add(piece, "Paint", placed[~gaps])
            pieces.add(piece, "Trim", placed[gaps])
    for label, material, triangles in model.find(*car.get("frame", ["Bottom"])):
        for piece, part in shared_out(car, triangles):
            pieces.add(piece, slot_of(material), fit.place(split(part, 0.12 if piece else 0.25 if "axle" in car else 0.16)))
    taken = set()
    for piece, names in car["pieces"].items():
        for label, material, triangles in model.find(*names):
            taken.add(label)
            pieces.add(piece, slot_of(material), fit.place(split(triangles, 0.09)))
    to_hands = steering(car, fit, [fit.place(t) for _, _, t in model.find("Steering")])
    for label, material, triangles in model.find("Badges", *car["bends"]):
        if label in taken:
            continue
        slot = slot_of(material)
        if slot == "LampsLit":
            triangles = triangles.copy()
            triangles[:, :, 11] = car.get("headlights", 1.0) if "Headlight" in label else 0.7 if any(k in label for k in ("Brakelight", "Taillight", "Stoplight")) else 0.0
        for piece, part in shared_out(car, triangles) if slot in ("LampsLit", "Badge") else [("", triangles)]:
            bits = split(part, 0.09 if slot == "Paint" else 0.16)
            placed = fit.place(bits)
            if "Steering" in label:
                placed = to_hands(placed)
            elif "Interior" in label:
                placed = slid(car, fit, bits, placed)
            pieces.add(piece, slot, placed)
    if "column" in car:
        hip, size = seat(car, fit)
        hub = hip + HANDS["at"] * size
        pieces.add("", "Trim", rod(hub - np.array(HANDS["normal"]) * car["column"], hub - np.array(HANDS["normal"]) * 0.02, 0.032))
    for label, material, triangles in model.find(*car["stiff"]):
        placed = fit.place(triangles, lift="uspension" not in label, arches=False)
        if "Rollcage" in label:
            placed[:, :, 1] += car["cage"]
        pieces.add("Inside", slot_of(material), placed)
    for label, material, triangles in model.windows:
        # Meshes of their own: Nanite only draws what can't be seen through.
        placed = fit.place(split(triangles, 0.16))
        placed[:, :, 8:12] = (0.0, 0.0, 0.0, 1.0)  # not cracked yet
        pieces.add("TrunkPanel_Glass" if car.get("lid_glass", "-") in label else "Glass", "Glass", placed)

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

    if "beacons" in car:
        x, y, side = car["beacons"]
        at = fit.points(np.array([[x, y, 0.0]]), arches=False)[0]
        for s in (-1, 1):
            middle = at + (s * side, 0.0, 0.0)
            pieces.add("", "Trim", box(middle - (0.2, 0.05, 0.09), middle + (0.2, 0.0, 0.09), (0.02, 0.02, 0.02, 1.0)))
            pieces.add("", "Lamps", box(middle - (0.18, 0.0, 0.075), middle + (0.18, 0.1, 0.075), (1.0, 0.42, 0.04, 1.0)))
    if "axle" in car:
        # What the trailer hangs on (kTruckHitch in Core/dh/port/rig.hpp).
        pieces.add("", "Trim", box((-0.04, -0.33, 2.3), (0.04, -0.25, 3.2), (0.03, 0.03, 0.03, 1.0)))
        whole = Pieces()
        for piece, surfaces in pieces.items():
            for slot, parts in surfaces.items():
                for part in parts:
                    whole.add(piece if piece in ("Inside", "Wheel", "Glass") else "", slot, part)
        write(os.path.join(ROOT, "Art", name + ".glb"), name, whole)
        return
    write(os.path.join(ROOT, "Art", name + ".glb"), name, pieces)
    write_table(os.path.join(ROOT, "Source", "DemolitionHill", "Core", "src", "car_pieces", name + ".inc"), car, fit, pieces)
    write_textures(os.path.join(ROOT, "Art", "zhabotinsky"), model, slot_of, {slot for surfaces in pieces.values() for slot in surfaces})


if __name__ == "__main__":
    main()
