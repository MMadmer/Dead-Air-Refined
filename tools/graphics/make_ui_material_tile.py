"""Builds the tile of wear the interface's materials take their grain from (xms_ui_materials.h).

    python tools/graphics/make_ui_material_tile.py [--preview out.png]

Writes textures/ui/ui_xms_material.dds under packaging/dead-air-x64/compatibility/gamedata: 512x512 A8R8G8B8 with its
mips, periodic in both directions. Its channels are four measurements, not a picture:
    R  what lies on glass: scratches in bunches, veins, dust                      0..0.5 as 0..1
    G  what dirties it: broad clouds of grime                                     0..0.5 as 0..1
    B  the streaks of rubbed metal, long along x                                  -3..3 deviations as 0..1
    A  pits and wear, the same in every direction                                 -3..3 deviations as 0..1
"""
import os
import struct
import sys
import zlib

import cv2
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "..", "packaging", "dead-air-x64", "compatibility", "gamedata",
                                    "textures", "ui", "ui_xms_material.dds"))
N = 512


def generator(name):
    return np.random.default_rng(zlib.crc32(name.encode()))


def noise(r, beta, low, high=1e9, along=1.0, across=1.0):
    """Periodic noise of the spectrum 1/f^beta between two frequencies of the tile: mean 0, deviation 1."""
    fy = np.fft.fftfreq(N)[:, None] * N * across
    fx = np.fft.rfftfreq(N)[None] * N * along
    f = np.sqrt(fx * fx + fy * fy)
    amplitude = np.where((f >= low) & (f <= high), 1 / np.maximum(f, 1e-3) ** beta, 0)
    n = np.fft.irfft2(amplitude * np.exp(2j * np.pi * r.random(amplitude.shape)), s=(N, N))
    return (n - n.mean()) / n.std()


def step(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def scratches(r, count, length, bend, bunches=None):
    """Thin lines on a torus, most of them leaning one way."""
    m = np.zeros((N, N), np.float32)
    for _ in range(count):
        start = r.random(2) * N if bunches is None else (bunches[r.integers(len(bunches))] + r.normal(0, N * .07, 2)) % N
        angle = r.normal(-.55, .5) if r.random() < .75 else r.random() * np.pi
        steps = max(4, int(r.gamma(2, length / 2) / 6))
        turns = angle + np.cumsum(r.normal(0, bend, steps))
        points = start + np.cumsum(np.c_[np.cos(turns), np.sin(turns)] * 6, 0)
        value = r.uniform(.25, 1)
        for ox in (-N, 0, N):
            for oy in (-N, 0, N):
                q = points + (ox, oy)
                if q.max(0).min() < 0 or q.min(0).max() > N:
                    continue
                t = np.zeros_like(m)
                cv2.polylines(t, [np.round(q * 16).astype(np.int32)], False, value, 1, cv2.LINE_AA, 4)
                m = np.maximum(m, t)
    return m


def channels():
    r = generator("glass")
    low, mid = noise(r, 1.6, 1, 9), noise(r, 1.3, 4, 60)
    bunches = r.random((5, 2)) * N
    lines = scratches(r, 22, 90, .16, bunches) * .15 + scratches(r, 18, 26, .3) * .12
    lines *= .35 + .65 * step(-1, 1, mid)
    veins = step(.90, 1.0, 1 - np.abs(noise(r, 1.7, 2, 70)) * .55) * step(.2, 1.4, noise(r, 1.7, 1, 6)) * .055
    dust = (r.random((N, N)) > .99994).astype(np.float32)
    dust = np.clip(cv2.GaussianBlur(dust, (0, 0), .8, borderType=cv2.BORDER_REPLICATE) * 5, 0, 1) * .3
    haze = .030 * step(-.4, 2.2, -low + .5 * mid)
    light = lines + veins + dust + haze + .010 * np.clip(noise(r, .4, 30), 0, 3)
    dark = .34 * step(-.3, 1.9, low) + .12 * step(.2, 2, mid) + .02 * np.clip(noise(r, .4, 30), 0, 3)

    r = generator("metal")
    streaks = noise(r, 1.0, 6, 200, .16, 1) + .5 * noise(r, .3, 30)
    streaks /= streaks.std()
    pits = noise(r, .9, 10, 150)
    return np.dstack([light * 2, dark * 2, streaks / 6 + .5, pits / 6 + .5])


def main():
    tile = np.clip(channels(), 0, 1)
    levels, mip = [], tile
    while True:
        rgba = np.clip(mip * 255 + .5, 0, 255).astype(np.uint8)
        levels.append(rgba[..., [2, 1, 0, 3]].tobytes())
        if mip.shape[0] == 1:
            break
        mip = (mip[::2, ::2] + mip[1::2, ::2] + mip[::2, 1::2] + mip[1::2, 1::2]) / 4
    header = struct.pack("<4s7I44x", b"DDS ", 124, 0x2100F, N, N, N * 4, 0, len(levels))
    header += struct.pack("<8I", 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    with open(OUT, "wb") as f:
        f.write(header + b"".join(levels))
    if "--preview" in sys.argv:
        picture = np.vstack([np.hstack([tile[..., 0], tile[..., 1]]), np.hstack([tile[..., 2], tile[..., 3]])])
        cv2.imwrite(sys.argv[sys.argv.index("--preview") + 1], (picture * 255).astype(np.uint8))


if __name__ == "__main__":
    main()
