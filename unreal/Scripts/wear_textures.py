# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes what the cars' materials wear with (unreal/Art/wear), from nothing but noise:

    python unreal/Scripts/wear_textures.py

wear.png: red, where paint goes first (as many pixels below any value as the value
says); green, scratches along the picture; blue, blotches of grime; alpha, how high
mud is, spread like the red. bumps.png: how the metal slopes, across and up, 0.5
being flat; red and green, panels that aren't quite straight any more, with a few
dings; blue and alpha, creased sheet metal. puff.png: smoke, 2 x 2 different lumps;
red, how thick it is, green, how much light gets to it from above.

All but the last tile. Needs numpy and Pillow.
"""
import os

import numpy as np
from PIL import Image

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Art", "wear")
SIZE = 1024
dice = np.random.default_rng(1973)


def noise(size, low, high, slope, shape=2):
    """Noise that tiles, of so many waves across, the finer the weaker."""
    axes = np.meshgrid(*[np.fft.fftfreq(size, 1.0 / size)] * shape, indexing="ij")
    waves = np.sqrt(sum(a * a for a in axes))
    keep = np.where((waves >= low) & (waves <= high), 1.0 / np.maximum(waves, 1.0) ** slope, 0.0)
    out = np.fft.ifftn(np.fft.fftn(dice.standard_normal((size,) * shape)) * keep).real
    return out / out.std()


def ranks(a):
    """Every value replaced by how many are below it, 0..1."""
    order = np.empty(a.size)
    order[np.argsort(a, axis=None)] = np.linspace(0.0, 1.0, a.size)
    return order.reshape(a.shape)


def smooth(low, high, x):
    t = np.clip((x - low) / (high - low), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def nearest(count, size=SIZE):
    """How far every pixel is from the nearest and second nearest of so many spots, and which that is. Tiles."""
    spots = dice.random((count, 2)) * size
    first, second, which = np.full((size, size), 1e9), np.full((size, size), 1e9), np.zeros((size, size), int)
    y, x = np.mgrid[0:size, 0:size]
    for k, (sx, sy) in enumerate(spots):
        d = np.hypot((x - sx + size / 2) % size - size / 2, (y - sy + size / 2) % size - size / 2)
        near = d < first
        second = np.where(near, first, np.minimum(second, d))
        which = np.where(near, k, which)
        first = np.where(near, d, first)
    return first, second, which


def chips():
    # Flakes with sharp outlines, in families, some of them tiny.
    coarse, _, _ = nearest(420)
    fine = noise(SIZE, 40, 300, 0.9)
    return ranks(coarse / 26.0 + 0.16 * fine + 0.8 * noise(SIZE, 2, 14, 1.0) + 0.5 * noise(SIZE, 14, 60, 0.8))


def scratches():
    out = np.zeros((SIZE, SIZE))
    for _ in range(900):
        length = int(SIZE * min(0.05 + dice.exponential(0.14), 0.7))
        lean = dice.normal(0.0, 0.035) if dice.random() < 0.85 else dice.normal(0.0, 0.5)
        along = np.arange(length)
        x = dice.random() * SIZE + along
        y = dice.random() * SIZE + along * lean + dice.normal(0, 3.0) * np.sin(along / length * 3.0)
        deep = dice.uniform(0.25, 1.0) * np.sin(np.linspace(0.05, np.pi - 0.05, length)) ** 0.5 * (0.7 + 0.3 * dice.random(length))
        wide = 0.5 if dice.random() < 0.8 else dice.uniform(1.0, 2.2)
        base = np.floor(y).astype(int)
        for off in range(-3, 4):
            much = deep * np.clip(wide + 0.5 - np.abs(base + off - y), 0.0, 1.0)
            np.maximum.at(out, ((base + off) % SIZE, x.astype(int) % SIZE), much)
    return out


def mud():
    # Lumps where it hit, on what had run together before.
    height = 0.9 * noise(SIZE, 3, 40, 1.3) + 0.3 * noise(SIZE, 40, 260, 1.0)
    y, x = np.mgrid[-40:41, -40:41]
    for _ in range(1500):
        r = min(2.0 + dice.pareto(1.8) * 2.4, 30.0)
        turn, long = dice.random() * np.pi, dice.uniform(1.0, 1.7)
        u, v = (x * np.cos(turn) + y * np.sin(turn)) / long, -x * np.sin(turn) + y * np.cos(turn)
        lump = np.clip(1.0 - (u * u + v * v) / (r * r), 0.0, 1.0) ** 0.5 * (0.7 + 0.05 * r)
        cy, cx = dice.integers(0, SIZE, 2)
        np.add.at(height, ((cy + y) % SIZE, (cx + x) % SIZE), lump * 1.2)
    return ranks(height)


def slopes(height, full):
    """Of a height, both ways, so that `full` times their usual size is all there is."""
    across = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5
    up = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * 0.5
    scale = full * np.sqrt((across ** 2 + up ** 2).mean())
    return [np.clip(a / scale * 0.5 + 0.5, 0.0, 1.0) for a in (across, up)]


def dings():
    height = noise(SIZE, 2, 9, 1.6) * 1.0
    y, x = np.mgrid[-70:71, -70:71]
    for _ in range(26):
        r = dice.uniform(14.0, 60.0)
        bowl = -np.exp(-(x * x + y * y) / (r * r) * 3.0) * r * 0.016
        cy, cx = dice.integers(0, SIZE, 2)
        np.add.at(height, ((cy + y) % SIZE, (cx + x) % SIZE), bowl)
    return height


def creases():
    # Flat facets that lean every way, with sharp edges between: a sheet crumpled and pulled straight again.
    height = np.zeros((SIZE, SIZE))
    for count, much in ((34, 1.0), (130, 0.42)):
        first, second, which = nearest(count)
        lean = dice.normal(0.0, 1.0, count)
        height += much * (np.minimum(second - first, 60.0) * np.where(lean > 0, 0.6, -0.6)[which] * np.abs(lean[which]) * 0.5 + first * 0.35)
    soft = np.fft.fftfreq(SIZE) ** 2
    height = np.fft.ifft2(np.fft.fft2(height) * np.exp(-(soft[:, None] + soft[None, :]) * 90.0)).real
    return height + 0.3 * noise(SIZE, 8, 60, 1.2)


def puffs():
    """Lumps of smoke in a box, seen from one side, and lit from the top through what's above."""
    half, sheets = 256, []
    z, y, x = np.meshgrid(*[np.linspace(-1.0, 1.0, half // 2)] * 3, indexing="ij")
    for _ in range(4):
        billows = noise(half // 2, 1, 40, 2.1, 3)
        round_ = np.sqrt((x * 1.05) ** 2 + (y * 1.05) ** 2 + z * z)
        dense = np.clip((0.62 - round_) * 2.6 + 0.62 * billows, 0.0, 1.0) * smooth(1.0, 0.72, round_)
        step = 2.0 / (half // 2)
        above = np.cumsum(dense, axis=1) * step
        light = np.exp(-above * 3.2)
        through = np.exp(-np.cumsum(dense, axis=0) * step * 5.0)
        front = through * dense * step * 5.0
        thick = 1.0 - through[-1]
        lit = (front * light).sum(0) / np.maximum(front.sum(0), 1e-4)
        lit = np.where(thick > 0.01, lit, 0.7)
        sheets.append(np.stack([thick, lit, np.zeros_like(thick)], 2))
    whole = np.vstack([np.hstack(sheets[:2]), np.hstack(sheets[2:])])
    return Image.fromarray((np.clip(whole, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).resize((2 * half, 2 * half), Image.BICUBIC)


def save(name, *channels):
    Image.fromarray((np.stack(channels, 2) * 255.0 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name), optimize=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    grime = np.clip(0.5 + 0.2 * noise(SIZE, 1, 200, 1.35), 0.0, 1.0)
    save("wear.png", chips(), scratches(), grime, mud())
    save("bumps.png", *slopes(dings(), 3.5), *slopes(creases(), 3.0))
    puffs().save(os.path.join(OUT, "puff.png"), optimize=True)


if __name__ == "__main__":
    main()
