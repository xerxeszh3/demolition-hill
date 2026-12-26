# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the people on the grandstand, and what they do there: a dozen, each one
mesh, one picture, and one table of how their limbs move in ten little clips.

    python unreal/Scripts/fit_fans.py <folder> [--look picture.png] [names]

<folder> is the same as for fit_drivers.py, whose people these are too. --look
draws what they do on a sheet instead of writing anything.

The graphics card moves them: every corner knows how much it belongs to each
limb (texture coordinates 1 to 4; whose left or right it is shows from the side
it's on, and what's left over belongs to the hips), and M_Fan in import_art.py
looks the limbs up in the table. All of it can be averaged, so that Unreal may
leave corners out for those further away.

Writes unreal/Art/fans; needs numpy and Pillow. Sizes in metres from the floor
below the middle of the hips, x to the right, y up, -z ahead.
"""
import json
import os
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import fit_drivers as drivers
from fit_drivers import AFRICAN, ASIAN, CLEAR, ROOT, SHADES, SILVER, TURN, UP, WHITE, Human, Mesh, Pose, Sheet, Skull, about, between, both, flat, normals_of

RIGHT = np.array([1.0, 0.0, 0.0])
AHEAD = np.array([0.0, 0.0, -1.0])

# --- Who's there -----------------------------------------------------------------------

DENIM, KHAKI = (0.10, 0.14, 0.22), (0.24, 0.19, 0.12)
# Tops are light: every copy gets a colour of its own on them. Who has long
# sleeves comes to the snow as well: 1, 4, 6, 8, 10 and 11 (DHFair.cpp).
CREAM, PALE = (0.72, 0.70, 0.66), (0.62, 0.62, 0.60)
CHECK = ((0.74, 0.70, 0.66), (0.10, 0.10, 0.10), (0.80, 0.76, 0.68))
CHECK2 = ((0.30, 0.29, 0.28), (0.66, 0.65, 0.62), (0.85, 0.83, 0.78))
FANS = {
    "Fan01": {"male": 1, "age": 0.62, "looks": WHITE, "muscle": 0.45, "weight": 0.72, "height": 0.55, "skin": "middleage_caucasian_male", "eyes": "blue", "brows": "eyebrow007",
              "hair": "short04", "color": (0.22, 0.13, 0.07), "beard": ("full", (0.20, 0.12, 0.06), 0), "ruddy": 0.7, "hat": ("cap", ((0.75, 0.73, 0.68), (0.06, 0.06, 0.07)), "patch1"),
              "outfit": "male_casualsuit03", "plaid": CHECK},
    "Fan02": {"male": 1, "age": 0.5, "looks": WHITE, "muscle": 0.55, "weight": 0.4, "height": 0.65, "skin": "young_caucasian_male", "eyes": "brown", "brows": "eyebrow006",
              "hair": "short02", "color": (0.10, 0.06, 0.04), "stubble": 0.4, "outfit": "male_casualsuit04", "shirt": CREAM, "print": ("DEMO", "HILL", (0.30, 0.03, 0.02))},
    "Fan03": {"male": 1, "age": 0.75, "looks": WHITE, "muscle": 0.45, "weight": 0.95, "height": 0.5, "skin": "middleage_caucasian_male", "eyes": "grey", "brows": "eyebrow012",
              "hair": "short02", "color": (0.36, 0.33, 0.30), "beard": ("full", (0.36, 0.33, 0.30), 0), "ruddy": 0.9, "hat": ("cap", ((0.05, 0.10, 0.05), (0.70, 0.68, 0.60)), "patch0"),
              "outfit": "male_worksuit01", "shirt": CREAM, "trousers": DENIM},
    "Fan04": {"male": 1, "age": 0.9, "looks": WHITE, "muscle": 0.4, "weight": 0.5, "height": 0.45, "skin": "old_caucasian_male", "eyes": "lightblue", "brows": "eyebrow012",
              "hair": "short02", "color": (0.68, 0.67, 0.65), "beard": ("moustache", (0.66, 0.65, 0.62), 0), "hat": ("cowboy", (0.42, 0.33, 0.22), (0.10, 0.06, 0.03)),
              "outfit": "male_casualsuit05", "vest": (0.16, 0.12, 0.08), "plaid": CHECK2},
    "Fan05": {"male": 0, "age": 0.5, "looks": WHITE, "muscle": 0.5, "weight": 0.45, "height": 0.5, "skin": "young_caucasian_female", "eyes": "green", "brows": "eyebrow001",
              "hair": "ponytail01", "color": (0.46, 0.29, 0.13), "lips": (0.5, 0.10, 0.10), "outfit": "female_casualsuit01", "shirt": CREAM, "print": ("MUD", "QUEEN", (0.05, 0.05, 0.06))},
    "Fan06": {"male": 0, "age": 0.6, "looks": WHITE, "muscle": 0.45, "weight": 0.6, "height": 0.5, "skin": "middleage_caucasian_female", "eyes": "brown", "brows": "eyebrow003",
              "hair": "long01", "color": (0.32, 0.09, 0.035), "lips": (0.5, 0.06, 0.08), "outfit": "male_casualsuit03", "plaid": CHECK2},
    "Fan07": {"male": 0, "age": 0.52, "looks": WHITE, "muscle": 0.5, "weight": 0.4, "height": 0.55, "skin": "young_caucasian_female", "tan": (0.88, 0.74, 0.62), "eyes": "blue", "brows": "eyebrow002",
              "hair": "bob02", "color": (0.80, 0.66, 0.40), "glasses": (SHADES, SILVER, 1.05), "outfit": "female_casualsuit02", "shirt": PALE, "print": ("WRECK", "IT", (0.45, 0.03, 0.05))},
    "Fan08": {"male": 0, "age": 0.82, "looks": WHITE, "muscle": 0.4, "weight": 0.75, "height": 0.42, "skin": "old_caucasian_female", "eyes": "bluegreen", "brows": "eyebrow002",
              "hair": "bob02", "color": (0.62, 0.60, 0.57), "glasses": (CLEAR, SILVER, 1.0), "hat": ("bandana", (0.9, 0.9, 0.9)), "outfit": "male_casualsuit05", "vest": (0.20, 0.08, 0.07), "plaid": CHECK},
    "Fan09": {"male": 1, "age": 0.55, "looks": AFRICAN, "muscle": 0.65, "weight": 0.5, "height": 0.6, "skin": "young_african_male", "eyes": "darkbrown", "brows": "eyebrow009",
              "hair": "culturalibre_hair_02", "color": (0.030, 0.022, 0.018), "beard": ("goatee", (0.025, 0.02, 0.018), 0), "outfit": "male_casualsuit04", "shirt": PALE, "print": ("HILL", "500", (0.03, 0.05, 0.14))},
    "Fan10": {"male": 0, "age": 0.52, "looks": AFRICAN, "muscle": 0.5, "weight": 0.55, "height": 0.5, "skin": "young_african_female", "eyes": "darkbrown", "brows": "eyebrow001",
              "hair": "afro01", "color": (0.035, 0.024, 0.018), "lips": (0.36, 0.05, 0.07), "outfit": "male_casualsuit03", "plaid": CHECK},
    "Fan11": {"male": 1, "age": 0.55, "looks": ASIAN, "muscle": 0.5, "weight": 0.45, "height": 0.48, "skin": "young_asian_male", "eyes": "darkbrown", "brows": "eyebrow006",
              "hair": "short03", "color": (0.028, 0.024, 0.024), "hat": ("cap", ((0.45, 0.05, 0.04), (0.45, 0.05, 0.04)), None), "outfit": "male_casualsuit05", "vest": (0.05, 0.07, 0.10), "plaid": CHECK2},
    "Fan12": {"male": 0, "age": 0.5, "looks": {"asian": 0.6, "caucasian": 0.4}, "muscle": 0.5, "weight": 0.4, "height": 0.45, "skin": "young_asian_female", "eyes": "darkbrown", "brows": "eyebrow001",
              "hair": "braid01", "color": (0.035, 0.025, 0.022), "lips": (0.45, 0.10, 0.09), "hat": ("cap", ((0.78, 0.75, 0.70), (0.10, 0.16, 0.32)), "patch3"), "outfit": "female_casualsuit01", "shirt": PALE, "print": ("CRASH", "FAN", (0.04, 0.10, 0.05))},
}

# --- What they do ----------------------------------------------------------------------

LIMBS = ["hips", "chest", "head"] + [limb + side for limb in ("upperarm", "forearm", "hand", "thigh", "shin", "foot") for side in ("R", "L")]
JOINTS = {"chest": "spine03", "head": "neck01", "upperarm": "upperarm01.", "forearm": "lowerarm01.", "hand": "wrist.", "thigh": "upperleg01.", "shin": "lowerleg01.", "foot": "foot."}
FRAMES = 64
SEAT = 0.445  # of the bench, above the floor (BuildGrandstand)
STAND = -0.33  # how far ahead of where they sit they stand
FEET = np.array([0.13, 0.0, -0.38])


class Rig:
    """One body's joints, and where they get to."""

    def __init__(self, pose):
        self.rest = {"hips": (pose.head["upperleg01.L"] + pose.head["upperleg01.R"]) * 0.5}
        self.hand = {}
        for limb in ("chest", "head"):
            self.rest[limb] = pose.head[JOINTS[limb]]
        for bone in "LR":
            side = "R" if pose.head["upperleg01." + bone][0] > 0 else "L"
            for limb in ("upperarm", "forearm", "hand", "thigh", "shin", "foot"):
                self.rest[limb + side] = pose.head[JOINTS[limb] + bone]
            # A hand: along it, towards the index finger, and where the palm faces.
            along = pose.head["finger3-1." + bone] - pose.head["wrist." + bone]
            along /= np.linalg.norm(along)
            index = pose.head["finger2-1." + bone] - pose.head["finger5-1." + bone]
            index -= along * (index @ along)
            index /= np.linalg.norm(index)
            palm = np.cross(along, index)
            palm *= np.sign(palm @ (pose.tail["finger3-3." + bone] - pose.head["finger3-1." + bone]))
            self.hand[side] = np.stack([along, np.cross(palm, along), palm], 1)

    def body(self, hips, lean, chest, head):
        """lean, chest and head: turns; each goes on from the one before, but the head looks where it's told."""
        self.turn, self.at = {"hips": lean, "chest": chest @ lean, "head": head}, {"hips": hips}
        self.at["chest"] = hips + lean @ (self.rest["chest"] - self.rest["hips"])
        self.at["head"] = self.at["chest"] + self.turn["chest"] @ (self.rest["head"] - self.rest["chest"])

    def two(self, start, base, upper, lower, end, goal, pole):
        a, b = np.linalg.norm(self.rest[lower] - self.rest[upper]), np.linalg.norm(self.rest[end] - self.rest[lower])
        to = goal - start
        d = np.clip(np.linalg.norm(to), abs(a - b) + 0.05, (a + b) * 0.995)
        to = to / np.linalg.norm(to)
        along = (a * a - b * b + d * d) / (2.0 * d)
        out = pole - to * (pole @ to)
        out /= np.linalg.norm(out)
        middle = start + to * along + out * np.sqrt(max(a * a - along * along, 0.0))
        self.at[upper], self.at[lower], self.at[end] = start, middle, start + to * d
        self.turn[upper] = between(base @ (self.rest[lower] - self.rest[upper]), middle - start) @ base
        up = self.turn[upper]
        self.turn[lower] = between(up @ (self.rest[end] - self.rest[lower]), self.at[end] - middle) @ up

    def leg(self, side, ankle, pitch=0.0):
        s = 1.0 if side == "R" else -1.0
        start = self.at["hips"] + self.turn["hips"] @ (self.rest["thigh" + side] - self.rest["hips"])
        self.two(start, np.eye(3), "thigh" + side, "shin" + side, "foot" + side, ankle, AHEAD + RIGHT * s * 0.25 + UP * 0.2)
        self.turn["foot" + side] = about(RIGHT, pitch)

    def shoulder(self, side):
        return self.at["chest"] + self.turn["chest"] @ (self.rest["upperarm" + side] - self.rest["chest"])

    def arm(self, side, wrist, pole, along=None, palm=None):
        """wrist, in the world; along and palm: where the hand points and faces, or it follows the forearm."""
        start = self.shoulder(side)
        # Whoever reaches up lifts the shoulder as well.
        start = start + UP * 0.05 * np.clip((wrist - start)[1] / 0.4, 0.0, 1.0)
        self.two(start, self.turn["chest"], "upperarm" + side, "forearm" + side, "hand" + side, wrist, pole)
        if along is None:
            self.turn["hand" + side] = self.turn["forearm" + side]
        else:
            along = along / np.linalg.norm(along)
            palm = palm - along * (palm @ along)
            palm /= np.linalg.norm(palm)
            self.turn["hand" + side] = np.stack([along, np.cross(palm, along), palm], 1) @ self.hand[side].T

    def standing(self):
        return self.rest["hips"][1]


def swing(t, times, late=0.0):
    return np.sin(2 * np.pi * (t * times + late))


def turned(pitch=0.0, yaw=0.0, roll=0.0):
    """Degrees: leaning ahead, turning left, tipping left."""
    return about(UP, yaw) @ about(np.array([0.0, 0.0, 1.0]), roll) @ about(RIGHT, -pitch)


def sits(rig, t, lean=-4.0, chest=6.0, yaw=0.0, head=(0.0, 0.0), sway=0.0):
    rig.body(np.array([0.0, SEAT + 0.095, 0.0]), turned(lean, yaw * 0.3, sway), turned(chest + swing(t, 3) * 0.7, yaw * 0.7, sway), turned(head[0], head[1]))
    for side, s in (("R", 1.0), ("L", -1.0)):
        rig.leg(side, np.array([s * FEET[0], rig.rest["footR"][1], FEET[2]]))


def stands(rig, up=0.0, across=0.0, lean=2.0, chest=2.0, yaw=0.0, roll=0.0, head=(0.0, 0.0), off=0.0):
    """up: how far the hips are from where they'd be; off: how high the feet are."""
    rig.body(np.array([across, rig.standing() - 0.012 + up, STAND]), turned(lean, yaw * 0.3, roll * 0.4), turned(chest, yaw * 0.7, roll * 0.6), turned(head[0], head[1], roll * 0.3))
    for side, s in (("R", 1.0), ("L", -1.0)):
        rig.leg(side, np.array([s * FEET[0], rig.rest["footR"][1] + off, FEET[2] + 0.02]), -off * 260.0)


def claps(rig, gap, high, out, tip=0.35):
    """Palms this far from each other, at that place before the chest."""
    turn = rig.turn["chest"]
    middle = rig.at["chest"] + turn @ np.array([0.0, high, -out])
    for side, s in (("R", 1.0), ("L", -1.0)):
        along = turn @ np.array([-s * 0.25 + s * gap * 1.5, 1.0, -tip])
        palm = turn @ np.array([-s, 0.0, 0.0])
        along = along / np.linalg.norm(along)
        hand = middle + turn @ (RIGHT * s * (0.022 + gap))
        rig.arm(side, hand - along * 0.10, turn @ np.array([s * 0.9, -1.0, 0.25]), along, palm)


def on_thigh(rig, side, share, across=0.0):
    s = 1.0 if side == "R" else -1.0
    hip, knee = rig.at["thigh" + side], rig.at["shin" + side]
    along = (knee - hip) / np.linalg.norm(knee - hip)
    rig.arm(side, hip + (knee - hip) * share + UP * 0.115 + RIGHT * s * across, np.array([s * 0.9, -0.3, 0.6]), along - RIGHT * s * 0.35 - UP * 0.12, -UP)


def watch(rig, t):
    sits(rig, t, head=(4.0 + 2.0 * swing(t, 2), 12.0 * swing(t, 1) + 5.0 * swing(t, 2, 0.3)), yaw=4.0 * swing(t, 1, -0.05))
    on_thigh(rig, "R", 0.50)
    on_thigh(rig, "L", 0.56)


def lean(rig, t):
    """Elbows on the knees."""
    sits(rig, t, lean=14.0, chest=22.0 + 2.0 * swing(t, 1), head=(2.0 + 3.0 * swing(t, 2, 0.2), 9.0 * swing(t, 1, 0.4)))
    knees = (rig.at["shinR"] + rig.at["shinL"]) * 0.5
    for side, s in (("R", 1.0), ("L", -1.0)):
        rig.arm(side, knees + np.array([s * 0.055, 0.10 + 0.008 * swing(t, 4, 0.1 * s), -0.02]), np.array([s * 1.0, -0.9, 0.1]), np.array([-s * 0.5, -0.1, -1.0]), np.array([-s, -0.4, 0.0]))


def chats(rig, t):
    """With whoever's to the left, one hand talking too."""
    much = 0.5 - 0.5 * np.cos(2 * np.pi * t)
    sits(rig, t, yaw=16.0 * much, head=(3.0 * swing(t, 5) * much, 48.0 * much), sway=2.0 * much)
    on_thigh(rig, "L", 0.45)
    s, rest = 1.0, rig.at["thighR"] * 0.5 + rig.at["shinR"] * 0.5 + UP * 0.115
    talk = rig.at["chest"] + np.array([0.16 + 0.05 * swing(t, 5), 0.06 + 0.05 * swing(t, 4, 0.2), -0.34])
    along = np.array([-0.35, -0.12, -1.0]) * (1 - much) + np.array([-0.5, 0.5, -0.8]) * much
    rig.arm("R", rest * (1 - much) + talk * much, np.array([s * 0.9, -0.8, 0.4]), along, -UP * (1 - much) + np.array([-0.8, 0.6, 0.0]) * much)


def clap_sitting(rig, t):
    sits(rig, t, lean=2.0, chest=6.0, head=(0.0, 6.0 * swing(t, 1)), sway=1.5 * swing(t, 2))
    claps(rig, 0.10 * abs(np.sin(np.pi * 8 * t)), 0.17, 0.31)


def clap_standing(rig, t):
    beat = abs(np.sin(np.pi * 8 * t))
    stands(rig, up=-0.02 * beat, across=0.02 * swing(t, 2), chest=0.0, roll=2.0 * swing(t, 2), head=(-3.0, 8.0 * swing(t, 1)))
    claps(rig, 0.13 * beat, 0.36, 0.33, 0.2)


def jumps(rig, t):
    u = (t * 4) % 1.0
    flight = np.clip((u - 0.32) / 0.5, 0.0, 1.0)
    high = 0.17 * 4.0 * flight * (1.0 - flight)
    crouch = 0.10 * (np.sin(np.pi * u / 0.32) ** 2 if u < 0.32 else np.sin(np.pi * (u - 0.82) / 0.18) ** 2 * 0.6 if u > 0.82 else 0.0)
    stands(rig, up=high - crouch, off=high * 0.8, lean=2.0 + crouch * 90, chest=-4.0 + crouch * 60, head=(-10.0, 8.0 * swing(t, 1)))
    for side, s in (("R", 1.0), ("L", -1.0)):
        at = rig.shoulder(side) + np.array([s * (0.20 + 0.04 * swing(t, 2, 0.1 * s)), 0.46 - crouch * 1.3, -0.12])
        rig.arm(side, at, np.array([s * 1.0, -0.1, -0.3]), np.array([s * 0.15, 1.0, -0.1]), np.array([-s * 0.5, 0.0, -1.0]))


def pumps(rig, t):
    """One fist in the air."""
    beat = 0.5 - 0.5 * np.cos(2 * np.pi * 4 * t)
    stands(rig, up=-0.03 * (1 - beat), lean=4.0, chest=2.0 + 5.0 * (1 - beat), yaw=10.0, roll=-2.0, head=(-6.0, 4.0 * swing(t, 1)))
    low, top = np.array([0.10, 0.10, -0.30]), np.array([0.08, 0.50, -0.16])
    rig.arm("R", rig.shoulder("R") + low * (1 - beat) + top * beat, np.array([1.0, -0.5, 0.1]), np.array([0.0, 1.0, -0.15]), np.array([-1.0, 0.0, -0.2]))
    rig.arm("L", rig.at["chest"] + np.array([-0.24, -0.06 + 0.05 * beat, -0.26]), np.array([-0.8, -0.8, 0.6]), np.array([0.3, 0.7, -0.7]), np.array([1.0, 0.0, 0.0]))


def waves(rig, t):
    """Both arms over the head, from side to side."""
    side_to = swing(t, 2)
    stands(rig, across=0.03 * side_to, chest=-3.0, roll=-7.0 * side_to, head=(-6.0, 5.0 * swing(t, 1)))
    for side, s in (("R", 1.0), ("L", -1.0)):
        rig.arm(side, rig.shoulder(side) + np.array([s * 0.04 + 0.22 * side_to, 0.47, -0.12]), np.array([s * 1.0, 0.1, -0.2]), np.array([0.35 * side_to, 1.0, -0.1]), np.array([-s * 0.4, 0.0, -1.0]))


def shouts(rig, t):
    """With both hands round the mouth."""
    push = np.clip(swing(t, 3), 0.0, 1.0) ** 0.7
    stands(rig, up=-0.01, lean=4.0 + 4.0 * push, chest=6.0 + 8.0 * push, head=(-4.0 - 4.0 * push, 10.0 * swing(t, 1)))
    turn = rig.turn["head"]
    mouth = rig.at["head"] + turn @ np.array([0.0, 0.09, -0.13])
    for side, s in (("R", 1.0), ("L", -1.0)):
        along = turn @ np.array([-s * 0.10, 0.85, -0.55])
        rig.arm(side, mouth + turn @ np.array([s * 0.075, -0.075, 0.0]), np.array([s * 1.0, -0.9, -0.2]), along, turn @ np.array([-s, 0.0, 0.25]))


def hangs_about(rig, t):
    """On their feet, from one leg to the other."""
    stands(rig, up=-0.008 * abs(swing(t, 1)), across=0.035 * swing(t, 1), roll=-1.5 * swing(t, 1), yaw=5.0 * swing(t, 1, 0.2), head=(3.0, 14.0 * swing(t, 1, 0.1) + 5.0 * swing(t, 3)))
    for side, s in (("R", 1.0), ("L", -1.0)):
        rig.arm(side, rig.shoulder(side) + np.array([s * 0.08, -0.50, -0.05 + 0.012 * swing(t, 2, 0.2 * s)]), np.array([s * 0.5, 0.0, 1.0]))


# In this order M_Fan knows them: three that sit, one that sits and claps, five on their feet, and one who's there all the time.
CLIPS = [watch, lean, chats, clap_sitting, clap_standing, jumps, pumps, waves, shouts, hangs_about]


def quaternion(m):
    """x, y, z, w."""
    k = np.array([[m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0], [m[0, 1] + m[1, 0], m[1, 1] - m[0, 0] - m[2, 2], 0, 0],
                  [m[0, 2] + m[2, 0], m[1, 2] + m[2, 1], m[2, 2] - m[0, 0] - m[1, 1], 0], [m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], np.trace(m)]]) / 3.0
    return np.linalg.eigh(k)[1][:, -1]


def table(rig):
    """The picture M_Fan looks limbs up in. Across: the clips, each with its first
    moment again at the end; down: for each limb its turn, then where its joint is,
    and below all those where the joints are at rest."""
    count = len(LIMBS)
    out = np.zeros((count * 3, len(CLIPS) * (FRAMES + 1), 4))
    for c, clip in enumerate(CLIPS):
        before = np.tile([0.0, 0.0, 0.0, 1.0], (count, 1))
        for k in range(FRAMES + 1):
            clip(rig, (k % FRAMES) / FRAMES)
            x = c * (FRAMES + 1) + k
            for i, limb in enumerate(LIMBS):
                q = quaternion(rig.turn[limb])
                q = q * (np.sign(q @ before[i]) or 1.0)
                before[i] = q
                out[i * 2, x] = q
                out[i * 2 + 1, x, :3] = rig.at[limb]
    for i, limb in enumerate(LIMBS):
        out[count * 2 + i, :, :3] = rig.rest[limb]
    return out


def write_exr(path, picture):
    """Uncompressed: Pillow can't."""
    rows, columns = picture.shape[:2]
    data = picture.astype("<f4")
    text = lambda s: s.encode() + b"\0"
    entry = lambda name, kind, blob: text(name) + text(kind) + np.uint32(len(blob)).tobytes() + blob
    channels = b"".join(text(c) + np.array([2, 0, 1, 1], "<u4").tobytes() for c in "ABGR") + b"\0"
    window = np.array([0, 0, columns - 1, rows - 1], "<i4").tobytes()
    head = np.array([20000630, 2], "<u4").tobytes() + entry("channels", "chlist", channels) + entry("compression", "compression", b"\0") + entry("dataWindow", "box2i", window)
    head += entry("displayWindow", "box2i", window) + entry("lineOrder", "lineOrder", b"\0") + entry("pixelAspectRatio", "float", np.float32(1).tobytes())
    head += entry("screenWindowCenter", "v2f", np.zeros(2, "<f4").tobytes()) + entry("screenWindowWidth", "float", np.float32(1).tobytes()) + b"\0"
    size = columns * 16
    with open(path, "wb") as f:
        f.write(head)
        f.write((len(head) + rows * 8 + np.arange(rows, dtype="<u8") * (size + 8)).tobytes())
        for y in range(rows):
            f.write(np.array([y, size], "<i4").tobytes() + b"".join(data[y, :, c].tobytes() for c in (3, 2, 1, 0)))


# --- What they look like ---------------------------------------------------------------

ATLAS = 2048
# On everybody's one picture: where, and how much of it.
PLACES = {"Skin": (0.0, 0.0, 0.5), "Clothes": (0.5, 0.0, 0.5), "Gear": (0.0, 0.5, 0.5), "Shoes": (0.5, 0.5, 0.25), "Eyes": (0.75, 0.5, 0.25)}
WEIGHTS = ["chest", "head", "upperarm", "forearm", "hand", "thigh", "shin", "foot"]


def limb_of(human):
    """For every bone, which of WEIGHTS it belongs to; the hips' own have none."""
    starts = {"spine03": "chest", "neck01": "head", "upperarm01.": "upperarm", "lowerarm01.": "forearm", "wrist.": "hand", "upperleg01.": "thigh", "lowerleg01.": "shin", "foot.": "foot"}
    out = np.zeros((len(human.bones), len(WEIGHTS)))
    for i, bone in enumerate(human.bones):
        name = bone["name"]
        while name is not None:
            limb = starts.get(name) or starts.get(name[:-1])
            if limb:
                out[i, WEIGHTS.index(limb)] = 1.0
                break
            name = human.bones[human.index[name]]["parent"]
    return out


class Weighed(Mesh):
    """Every corner with what it belongs to."""

    def put(self, slot, mesh_slot, points, normals, uvs, weights, colors=None, tint=0.0):
        u, v, size = PLACES.get(mesh_slot, (0.0, 0.0, 1.0))
        color = np.ones(points.shape[:2] + (4,)) if colors is None else np.array(np.broadcast_to(colors, points.shape[:2] + (4,)))
        color[:, :, 3] = tint
        uv = np.array([u, v]) + np.clip(uvs, 0.002, 0.998) * size
        self.parts.setdefault(slot, []).append(np.concatenate([points, normals, uv, color, weights], 2).astype(np.float32))

    def wear(self, other):
        """What was made for a driver's head."""
        only = np.eye(len(WEIGHTS))[WEIGHTS.index("head")]
        for slot, parts in other.parts.items():
            p = np.concatenate(parts)
            self.put("Hair" if slot == "Hair" else "Fan", slot, p[:, :, :3], p[:, :, 3:6], p[:, :, 6:8], np.broadcast_to(only, p.shape[:2] + only.shape), p[:, :, 8:12])


def write(path, name, mesh):
    """glTF, as in fit_drivers.py, with four more texture coordinates."""
    out = {"asset": {"version": "2.0", "generator": "fit_fans.py"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": name, "mesh": 0}], "meshes": [{"name": name, "primitives": []}], "materials": [], "accessors": [], "bufferViews": []}
    blob = bytearray()

    def store(array, width, target, limits=False):
        out["bufferViews"].append({"buffer": 0, "byteOffset": len(blob), "byteLength": array.nbytes, "target": target})
        blob.extend(array.tobytes())
        a = {"bufferView": len(out["bufferViews"]) - 1, "componentType": 5125 if array.dtype == np.uint32 else 5126, "count": len(array), "type": width}
        if limits:
            a["min"], a["max"] = array.min(0).tolist(), array.max(0).tolist()
        out["accessors"].append(a)
        return len(out["accessors"]) - 1

    for slot, parts in mesh.parts.items():
        corners, places = np.unique(np.concatenate(parts).reshape(-1, 20), axis=0, return_inverse=True)
        out["materials"].append({"name": slot, "doubleSided": slot == "Hair"})
        has = {"POSITION": store(corners[:, 0:3].copy(), "VEC3", 34962, True), "NORMAL": store(corners[:, 3:6].copy(), "VEC3", 34962), "TEXCOORD_0": store(corners[:, 6:8].copy(), "VEC2", 34962)}
        for k in range(4):
            has["TEXCOORD_%d" % (k + 1)] = store(corners[:, 12 + k * 2:14 + k * 2].copy(), "VEC2", 34962)
        has["COLOR_0"] = store(corners[:, 8:12].copy(), "VEC4", 34962)
        out["meshes"][0]["primitives"].append({"material": len(out["materials"]) - 1, "indices": store(places.reshape(-1).astype(np.uint32), "SCALAR", 34963), "attributes": has})
    out["buffers"] = [{"byteLength": len(blob)}]
    text = json.dumps(out, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    with open(path, "wb") as f:
        f.write(np.array([0x46546C67, 2, 28 + len(text) + len(blob), len(text), 0x4E4F534A], np.uint32).tobytes() + text + np.array([len(blob), 0x004E4942], np.uint32).tobytes() + bytes(blob))


def build(human, who, person):
    """Their mesh and joints, on their feet with the arms out, and what their picture needs."""
    shape = human.shape(person)
    groups = limb_of(human)
    points = shape * TURN
    pose = Pose(human, points)
    shoes = drivers.SHOES["male" if person["male"] else "female"]
    soles = human.dress(shape, "proxies/shoes_%s.pack" % shoes)[0] * TURN
    move = np.array([-(pose.head["upperleg01.L"] + pose.head["upperleg01.R"])[0] / 2, -soles[:, 1].min(), -(pose.head["upperleg01.L"] + pose.head["upperleg01.R"])[2] / 2 + STAND])
    points = points + move
    for name in pose.head:
        pose.head[name], pose.tail[name] = pose.head[name] + move, pose.tail[name] + move
    belongs = human.weights @ groups
    up = drivers.above_neck(human)
    real = (human.regions[human.triangles] != 255).all(1)
    smooth = normals_of(points, human.triangles[real])
    hidden = np.zeros(len(shape), bool)
    mesh, head = Weighed(), Mesh()

    def worn(path):
        at, weights, triangles, corners, uvs, covers = human.dress(shape, path)
        at = at * TURN + move
        return at, triangles, normals_of(at, triangles), flat(uvs[corners]), covers, weights @ groups

    skull_skin = Skull(points[(up > 0.9) & (human.regions != 255)])
    # --- Clothes: the tops can be of any colour.
    at, triangles, normals, uvs, covers, w = worn("proxies/outfit_%s.pack" % person["outfit"])
    hidden[covers] = True
    piece = drivers.pieces_of(triangles, len(at))
    low = np.zeros(len(triangles), bool)
    for p in np.unique(piece):
        these = piece == p
        low[these] = at[triangles[these]][:, :, 1].min() < pose.head["upperleg01.L"][1] - 0.22 and person["outfit"] != "male_worksuit01"
    tinted = 1.0 - low[:, None]
    if person["outfit"] == "male_worksuit01":  # the shirt is on the upper part of the picture
        tinted = (uvs[:, :, 1].mean(1, keepdims=True) < 0.36) * 1.0
    if person["outfit"] == "male_casualsuit05":
        tinted = tinted * 0.75
    mesh.put("Fan", "Clothes", at[triangles], normals[triangles], uvs, w[triangles], tint=tinted)
    at, triangles, normals, u, covers, w = worn("proxies/shoes_%s.pack" % shoes)
    hidden[covers] = True
    mesh.put("Fan", "Shoes", at[triangles], normals[triangles], u, w[triangles])
    # --- Skin.
    shown = real & ~hidden[human.triangles].all(1)
    top = up[human.triangles].mean(1) > 0.5
    uv = flat(human.uvs[human.triangle_uvs])
    inside = (uv[:, :, 0].max(1) < 0.16) & (uv[:, :, 1] > 0.34).all(1) & (uv[:, :, 1] < 0.46).all(1) & top
    inside |= (uv[:, :, 1].min(1) > 0.86) & top
    t = human.triangles[shown]
    mesh.put("Fan", "Skin", points[t], smooth[t], uv[shown], belongs[t], np.where(inside[shown, None, None], 0.35, 1.0) * np.ones(4))
    # --- Eyes, brows and hair.
    at, triangles, normals, u, _, _ = worn("proxies/eyes_low-poly.pack")
    head.add("Eyes", at[triangles], normals[triangles], u)
    at, triangles, normals, u, _, _ = worn("proxies/eyebrows_%s.pack" % person["brows"])
    Sheet(head, drivers.BROWS).add("Hair", at[triangles], normals[triangles], u)
    hat = person.get("hat")
    at, triangles, normals, u, _, _ = worn("proxies/hair_%s.pack" % person["hair"])
    at, triangles, u = drivers.tucked(skull_skin, at, triangles, u, hat)
    Sheet(head, drivers.HAIR).add("Hair", at[triangles], normals[triangles], u)
    # --- What's on the head.
    side = points[(up > 0.9) & (human.regions != 255)]
    skull = Skull(np.concatenate([side] + ([] if hat else [at[np.unique(triangles)]])))
    if hat:
        if hat[0] == "cap":
            drivers.cap(head, skull, hat[1], hat[2], back=hat[2] is None, trucker=hat[2] is not None)
        elif hat[0] == "cowboy":
            drivers.cowboy(head, skull, hat[1], hat[2])
        else:
            drivers.bandana(head, skull, hat[1])
    if person.get("glasses"):
        eyes = [pose.head["eye." + s] for s in "RL"]
        ears = [points[human.target("ears/%s-ear-scale-incr" % s)[0]].mean(0) for s in "rl"]
        ridge = side[(np.abs(side[:, 0] - skull_skin.middle[0]) < 0.006) & (np.abs(side[:, 1] - (eyes[0][1] + eyes[1][1]) / 2) < 0.010)]
        drivers.glasses(head, eyes, ears, ridge[np.argmin(ridge[:, 2])], *person["glasses"])
    mesh.wear(head)
    return mesh, Rig(pose), uvs, low, shoes


def paint(human, who, person, uvs, low, shoes, out):
    """Everything they wear and are on one picture, and their hair on another."""
    sheet = Image.new("RGB", (ATLAS, ATLAS))
    temporary = os.path.join(out, who + "_part")

    def place(name, picture):
        u, v, size = PLACES[name]
        sheet.paste(picture.convert("RGB").resize((int(size * ATLAS),) * 2, Image.LANCZOS), (int(u * ATLAS), int(v * ATLAS)))

    drivers.paint_skin(human, who, person, temporary + ".jpg")
    place("Skin", Image.open(temporary + ".jpg"))
    drivers.paint_clothes(human, who, person, uvs, low, temporary + ".jpg")
    clothes = np.asarray(Image.open(temporary + ".jpg"), float) / 255.0
    # What's beside the cloth is grey, and shows at the hems: more cloth instead.
    size = len(clothes)
    cloth = np.asarray(Image.fromarray((drivers.island(size, uvs) * 255).astype(np.uint8)).filter(ImageFilter.MinFilter(21)), float)[:, :, None] / 255.0
    near = np.stack([drivers.blurred(clothes[:, :, c] * cloth[:, :, 0], 14) for c in range(3)], 2) / np.maximum(drivers.blurred(cloth[:, :, 0], 14), 0.02)[:, :, None]
    clothes = np.where(cloth > 0.5, clothes, np.clip(near, 0.0, 1.0))
    place("Clothes", Image.fromarray((clothes * 255 + 0.5).astype(np.uint8)))
    os.remove(temporary + ".jpg")
    place("Gear", Image.open(os.path.join(ROOT, "Art", "drivers", "Gear.jpg")))
    pictures = os.path.join(human.folder, "textures")
    place("Shoes", Image.open(os.path.join(pictures, "outfit_%s.jpg" % shoes)))
    place("Eyes", Image.open(os.path.join(pictures, "eyes_%s.png" % person["eyes"])))
    sheet.save(os.path.join(out, who + ".jpg"), quality=84)
    drivers.HAIR_SIZE = 512
    drivers.paint_hair(human, person, os.path.join(out, who + "_Hair.png"))


def make(job):
    folder, who, out = job
    human = Human(folder)
    human.strands = os.path.join(out, "Strands.png")
    mesh, rig, uvs, low, shoes = build(human, who, FANS[who])
    write(os.path.join(out, who + ".glb"), who, mesh)
    write_exr(os.path.join(out, who + "_Moves.exr"), table(rig))
    paint(human, who, FANS[who], uvs, low, shoes, out)
    print("%s %6d triangles, hips %.2f m" % (who, mesh.size(), rig.standing()), flush=True)


# --- Looking at it without Unreal --------------------------------------------------------

def moved(corners, moves, x):
    """What M_Fan does, for corners of (n, 20) at a column of the table."""
    p, w = corners[:, :3].astype(float), corners[:, 12:20].astype(float)
    count, out, spin = len(LIMBS), np.zeros((len(p), 3)), lambda q, v: v + 2 * np.cross(q[:3], np.cross(q[:3], v) + q[3] * v)
    left = (p[:, 0] < 0).astype(int)
    for limb, share in [(0, 1.0 - w.sum(1)), (1, w[:, 0]), (2, w[:, 1])] + [(3 + 2 * k + s, w[:, 2 + k] * (left == s)) for k in range(6) for s in (0, 1)]:
        out += share[:, None] * (spin(moves[limb * 2, x], p - moves[count * 2 + limb, x, :3]) + moves[limb * 2 + 1, x, :3])
    return out


def draw(job):
    folder, who, clip, frame = job
    human = Human(folder)
    mesh, rig, *_ = build(human, who, FANS[who])
    moves = table(rig)
    colors = {"Skin": (205, 150, 120), "Clothes": (120, 130, 190), "Gear": (190, 60, 50), "Shoes": (70, 60, 50), "Eyes": (250, 250, 250)}
    c = np.concatenate(mesh.parts["Fan"])
    p = moved(c.reshape(-1, 20), moves, clip * (FRAMES + 1) + frame).reshape(-1, 3, 3)
    kind = np.array([colors[n] for n in PLACES])[[np.argmin([0 if (PLACES[n][0] <= u < PLACES[n][0] + PLACES[n][2] and PLACES[n][1] <= v < PLACES[n][1] + PLACES[n][2]) else 1 for n in PLACES]) for u, v in c[:, 0, 6:8]]]
    view = about(RIGHT, 12.0) @ about(UP, 150.0 if clip % 2 else 215.0)
    q = (p - [0, 0.95, -0.2]) @ view.T
    face = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
    face /= np.maximum(np.linalg.norm(face, axis=1, keepdims=True), 1e-12)
    light = 0.45 + 0.55 * np.abs(face @ np.array([0.4, 0.7, 0.6]))
    picture = Image.new("RGB", (240, 320), (228, 230, 232))
    pen = ImageDraw.Draw(picture)
    bench = np.array([[[-0.4, SEAT, 0.17], [0.4, SEAT, 0.17], [0.4, SEAT, -0.17], [-0.4, SEAT, -0.17]]]) - [0, 0.95, -0.2]
    pen.polygon([(120 + x * 145, 170 - y * 145) for x, y, _ in (bench[0] @ view.T)], fill=(170, 172, 175))
    for i in np.argsort(q[:, :, 2].mean(1)):
        pen.polygon([(120 + x * 145, 170 - y * 145) for x, y, _ in q[i]], fill=tuple(int(v) for v in kind[i] * light[i]))
    pen.text((4, 4), "%s %s %d" % (who, CLIPS[clip].__name__, frame), fill=(0, 0, 0))
    return picture


def main():
    folder, rest = sys.argv[1], sys.argv[2:]
    if rest and rest[0] == "--look":
        names = rest[2:] or list(FANS)
        jobs = [(folder, names[c % len(names)], c, f) for c in range(len(CLIPS)) for f in (0, 5, 12, 26)]
        sheet = Image.new("RGB", (240 * 8, 320 * 5))
        with ProcessPoolExecutor(10) as many:
            for k, picture in enumerate(many.map(draw, jobs)):
                sheet.paste(picture, (240 * (k % 8), 320 * (k // 8)))
        sheet.save(rest[1])
        return
    names = rest or list(FANS)
    out = os.path.join(ROOT, "Art", "fans")
    os.makedirs(out, exist_ok=True)
    drivers.strand_picture(os.path.join(out, "Strands.png"))
    with ProcessPoolExecutor(6) as many:
        list(many.map(make, [(folder, who, out) for who in names]))
    os.remove(os.path.join(out, "Strands.png"))


if __name__ == "__main__":
    main()
