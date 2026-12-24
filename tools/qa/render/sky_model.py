#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The sky of the moment (docs/dead-air/WEATHER.md, "The sky"): its model of the air and what it makes of a painted sky.

Runs the passes of da_sky.cpp on the graphics card and wants of them that every sun's sky keeps one mean light and has the
colours of one, that the sun of a painted sky is found where it was painted and an even deck is left alone, that at the
height it was painted for a sky is itself, turned, and under a lower sun redder toward it, and that every mip is the mean of
the one before. The skies are painted here, over noise for clouds and in the eight bits a texture has: no game is needed;
exit code 1 when something is off.

    python tools\\qa\\render\\sky_model.py
"""
import math
import pathlib
import re
import sys

import numpy as np

from gpu_compute import Gpu

ROOT = pathlib.Path(__file__).resolve().parents[3]
AIR = ROOT / "packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_sky_air.h"
SUN_LIGHT = ROOT / "src/xrEngine/env/SunLight.cpp"

LOWEST = -0.4472136  # DA_SKY_MODEL_LOWEST
LIGHT = np.array((0.2126, 0.7152, 0.0722))
SIDE = 256
MIPS = 6


def layer(height):
    t = math.copysign(math.sqrt(abs(height) / 90), height)
    return (t - LOWEST) / (1 - LOWEST)


def directions(side):
    """Of the texels of a cube's faces, in the faces' order."""
    a = (np.arange(side) + 0.5) * 2 / side - 1
    x, y = np.meshgrid(a, a)
    one = np.ones_like(x)
    faces = [(one, -y, -x), (-one, -y, x), (x, one, y), (x, -one, -y), (x, -y, one), (-x, -y, -one)]
    d = np.stack([np.stack(f, -1) for f in faces])
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def shown(at):
    """The direction of the world the dome shows this place of a picture in (da_sky_dome, the other way)."""
    side = np.maximum(abs(at[..., 0]), abs(at[..., 2]))
    y = np.where(at[..., 1] >= side, at[..., 1], np.maximum(at[..., 1] + side, 0) / 2) / 2
    d = np.stack([at[..., 0], y, at[..., 2]], -1)
    return d / np.linalg.norm(d, axis=-1, keepdims=True)


def dome(d):
    """The place of a picture the dome shows in a direction of the world (da_sky_dome)."""
    side, high = np.maximum(abs(d[..., 0]), abs(d[..., 2])), 2 * d[..., 1]
    return np.stack([d[..., 0], np.where(high >= side, high, 2 * np.maximum(high, 0) - side), d[..., 2]], -1)


def texel(d):
    """Of a cube's texels, the one a direction falls on: face, row and column."""
    size = abs(d)
    axis = size.argmax(-1)
    most = size.max(-1)
    back = np.take_along_axis(d, axis[..., None], -1)[..., 0] < 0
    x, y, z = (d[..., i] / most for i in range(3))
    face = axis * 2 + back
    u = np.choose(face, (-z, z, x, x, x, -x))
    v = np.choose(face, (-y, -y, z, -z, -y, -y))
    return face, *(np.minimum(((c + 1) / 2 * SIDE).astype(int), SIDE - 1) for c in (v, u))


def side_of(degrees):
    return np.array((math.sin(math.radians(degrees)), math.cos(math.radians(degrees))))


class Sky:
    def __init__(self):
        self.gpu = gpu = Gpu()
        linear = gpu.sampler(wrap=False)
        multiple, light = gpu.image((32, 32, 4)), gpu.image((48, 32, 32, 4))
        self.model, self.fit = gpu.image((48, 32, 32, 4)), gpu.image((1, 2, 4), "f4")
        self.ms = gpu.shader("da_sky_multiple").run((4, 4, 1), {}, {"u_sky_multiple": multiple})
        self.ms += gpu.shader("da_sky_model").run((8, 8, 12), {}, {"s_sky_multiple": multiple, "smp_rtlinear": linear, "u_sky_light": light})
        self.ms += gpu.shader("da_sky_shares").run((1, 1, 48), {}, {"s_sky_light": light, "u_sky_model": self.model})
        self.table = self.model.read()[..., :3].astype(float)
        self.passes = gpu.shader("da_sky_fit"), gpu.shader("da_sky_now")
        self.cube = [gpu.image((6, SIDE >> k, SIDE >> k, 4), layers=True) for k in range(MIPS)]
        self.given = {"s_sky_model": self.model, "smp_rtlinear": linear}

    def look(self, d, side, height):
        """The model's light, as da_sky_model_at reads it."""
        flat = np.maximum(np.hypot(d[..., 0], d[..., 2]), 1e-4)
        turn = np.clip((d[..., 0] * side[0] + d[..., 2] * side[1]) / flat, -1, 1)
        at = [np.full(turn.shape, layer(height) * 47), np.sqrt(np.clip(d[..., 1], 0, 1)) * 31, np.sqrt(0.5 - 0.5 * turn) * 31]
        low = [np.minimum(a.astype(int), n - 2) for a, n in zip(at, (48, 32, 32))]
        part = [(a - i)[..., None] for a, i in zip(at, low)]
        out = 0
        for corner in np.ndindex(2, 2, 2):
            share = 1
            for c, p in zip(corner, part):
                share = share * (p if c else 1 - p)
            out = out + share * self.table[tuple(i + c for i, c in zip(low, corner))]
        return out

    def paint(self, side, height, contrast, clouds, seed):
        """A cube of a sky: the model of this contrast behind a noise, a texel of eight bits."""
        noise = np.random.default_rng(seed).normal(size=(6, 16, 16))
        noise = np.kron(noise, np.ones((1, SIDE // 16, SIDE // 16)))[..., None]
        sky = 0.45 * self.look(shown(directions(SIDE)), side, height) ** contrast * np.exp(clouds * noise)
        picture = np.ones((6, SIDE, SIDE, 4), "f2")
        picture[..., :3] = np.round(np.clip(sky, 0, 1) * 255) / 255
        return self.gpu.image(picture.shape, cube=True).write(picture), picture[..., :3].astype(float)

    def run(self, picture, painted, now, side):
        """What the picture says of its sun, and the cube of the moment."""
        fit, compose = self.passes
        drawn = {"da_sky_drawn": (layer(painted), layer(painted), 1, 0)}
        pictures = {"s_sky0": picture, "s_sky1": picture, **self.given}
        fitted = fit.run((2, 1, 1), drawn, {**pictures, "u_sky_fit": self.fit})
        made = compose.run((SIDE // 32, SIDE // 32, 6), {**drawn, "da_sky_sun": (*side, layer(now), 0.5), "da_sky_cube": (SIDE, 1, 0, 0)},
                           {**pictures, "s_sky_fit": self.fit, **{f"u_sky{k}": mip for k, mip in enumerate(self.cube)}})
        return self.fit.read()[0, 0].astype(float), [mip.read()[..., :3].astype(float) for mip in self.cube], (fitted, made)


def zenith_depth():
    """The air's optical depth from the ground up, by the shaders' numbers."""
    text = AIR.read_text(encoding="utf-8")

    def of(name):
        value = re.search(rf"{name} = (?:float3\(([^)]*)\)|([\d.]+)f)", text)
        return np.array([float(v.strip(" f")) for v in (value[1] or value[2]).split(",")])
    return (of("DA_AIR_MOLECULES") * of("DA_AIR_MOLECULES_HEIGHT") + of("DA_AIR_HAZE") * of("DA_AIR_HAZE_HEIGHT") +
            of("DA_AIR_OZONE") * of("DA_AIR_OZONE_REACH"))


def main():
    failed = 0

    def want(what, holds, said):
        nonlocal failed
        failed += not holds
        print(f"{'ok  ' if holds else 'FAIL'} {what}: {said}")

    sky = Sky()
    print(f"the table: {sky.ms:.2f} ms, once")

    y = (np.arange(256) + 0.5) / 256
    turn = np.arange(64) / 64 * 2 * np.pi
    yy, tt = np.meshgrid(y, turn, indexing="ij")
    half = np.stack([np.sqrt(1 - yy * yy) * np.sin(tt), yy, np.sqrt(1 - yy * yy) * np.cos(tt)], -1)
    north = np.array((0.0, 1.0))
    means = [float((sky.look(half, north, h) @ LIGHT).mean()) for h in (-15, -6, 0, 3, 10, 30, 60, 85)]
    want("one mean light for every sun", max(abs(m - 1) for m in means) < 0.05, " ".join(f"{m:.3f}" for m in means))

    def ratio(height, up, turned):
        up, turned = math.radians(up), math.radians(turned)
        c = sky.look(np.array([[math.cos(up) * math.sin(turned), math.sin(up), math.cos(up) * math.cos(turned)]]), north, height)[0]
        return c[2] / c[0]
    want("blue overhead by day", ratio(45, 80, 180) > 1.6, f"blue to red {ratio(45, 80, 180):.2f}")
    want("red about a sun that sets", ratio(1, 2, 0) < 0.5 * ratio(1, 70, 180), f"{ratio(1, 2, 0):.2f} there, {ratio(1, 70, 180):.2f} overhead")

    written = re.search(r"constexpr Fvector3 depth\{([^}]*)\}", SUN_LIGHT.read_text(encoding="utf-8"))[1]
    written = np.array([float(v.strip(" f")) for v in written.split(",")])
    want("the sun's light goes through the same air", np.allclose(written, zenith_depth(), atol=6e-4), f"{written} of {zenith_depth().round(4)}")

    d = directions(SIDE)
    for degrees, height, contrast in ((20, 5, 0.25), (135, 20, 0.15), (255, 48, 0.2), (310, -4, 0.2)):
        picture, painted = sky.paint(side_of(degrees), height, contrast, 0.04, degrees)
        fit, cube, ms = sky.run(picture, height, height, side_of(degrees + 90))
        found = math.degrees(math.atan2(fit[0], fit[1])) % 360
        off = abs((found - degrees + 180) % 360 - 180)
        want(f"a sun painted at {degrees} degrees, {height} high", fit[3] == 1 and off < 6 and abs(fit[2] - contrast) < 0.06,
             f"found at {found:.0f}, contrast {fit[2]:.2f} of {contrast}, {ms[0]:.3f} + {ms[1]:.3f} ms")
        up = d[..., 1] > 0.02
        x, y, z = (d[up][:, i] for i in range(3))
        off = abs(cube[0][up] - painted[texel(dome(np.stack([-z, y, x], -1)))])
        want("  at that height it is itself, a quarter round", np.median(off) < 0.004, f"off by {np.median(off):.4f}")
        want("  a mip is the mean of the one before", max(
            abs(a.reshape(6, b.shape[1], 2, b.shape[2], 2, 3).mean((2, 4)) - b).max() for a, b in zip(cube, cube[1:])) < 0.002, "all six")

    picture, _ = sky.paint(side_of(200), 48, 0.2, 0.04, 1)
    noon = sky.run(picture, 48, 48, side_of(0))[1][0]
    winter = sky.run(picture, 48, 8, side_of(0))[1][0]
    low = (d[..., 1] > 0.02) & (d[..., 1] < 0.2) & (d[..., 2] > 0.9)
    before, after = (c[low][:, 2].mean() / c[low][:, 0].mean() for c in (noon, winter))
    want("under a lower sun it is redder about it", after < 0.95 * before, f"blue to red {before:.2f} to {after:.2f}")

    deck, _ = sky.paint(side_of(90), 48, 0.0, 0.15, 3)
    fit = sky.run(deck, 48, 8, side_of(0))[0]
    want("an even deck says nothing of a sun", fit[3] == 0, f"{fit.round(2)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
