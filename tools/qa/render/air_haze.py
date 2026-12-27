#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The haze of the frame (docs/dead-air/WEATHER.md, "The haze"): what the volume of da_haze.cs holds, and what a pixel reads.

Runs the pass on the graphics card under a painted sky and wants of it that the haze hides at any pixel and distance what
the weather's fog, the layer over the ground and the rain hide there, that without a sun to go by its light is the colour of
the sky behind it, and that with one only the thin haze leaves that colour, toward the sun and away from it, by little near
the eye and not at all where the haze is full. Exit code 1 when something is off.

    python tools\\qa\\render\\air_haze.py
"""
import re
import sys

import numpy as np

from gpu_compute import Gpu, linkage

HEADER = (linkage.DEFAULT_LOOSE / "da_fog_common.h").read_text(encoding="utf-8")
SIZE = np.array([float(n) for n in re.search(r"DA_HAZE_SIZE\s+float3\((.*?)\)", HEADER)[1].replace("f", "").split(",")])
SCREEN = np.array((1920.0, 1080.0))
RAY = np.array((1.2, 1.2 * 1080 / 1920))  # tangents of half the view
EYE = np.array((10.0, 2.0, -30.0))
EXPOSURE = 1.5
SHARE, FLATTEN = 0.8, 0.8
TINT, FOG = np.array((0.6, 0.65, 0.7)), np.array((0.35, 0.36, 0.4))
SUN = np.array((0.9, 0.6, 0.35))

# near, far, the layer's density and falloff, the ceiling, the rain's extinction a kilometre
WEATHERS = {"clear": (340, 990, 0.5, 0.02, 0.95, 0), "fog": (10, 150, 0.5, 0.02, 0.95, 0), "storm": (100, 600, 0.5, 0.02, 0.95, 2.7),
            "bare": (50, 400, 0, 0.02, 1, 0)}


def sky(d):
    """A sky without edges: brighter and redder ahead."""
    ahead = d[..., 2:3] * 0.5 + 0.5
    return np.array((0.35, 0.4, 0.5)) + ahead * np.array((0.45, 0.2, 0.05))


def unit(v):
    return v / np.linalg.norm(v, axis=-1, keepdims=True)


def looks(uv):
    """The camera stands along the axes of the world."""
    return unit(np.concatenate([(uv * 2 - 1) * RAY * (1, -1), np.ones(uv.shape[:-1] + (1,))], -1))


def hidden(d, dist, weather):
    """da_fog_ceiling(da_fog_height(...)) of the linear fog."""
    near, far, density, falloff, ceiling, rain = weather
    clear = 1 - np.clip((dist - near) / (far - near), 0, 1)
    clear = clear * np.exp(-rain * 0.001 * dist)
    rise = np.where(abs(d[..., 1]) > 1e-4, d[..., 1], 1e-4) * falloff
    clear = clear * np.exp(-density * 0.001 * np.exp(-(EYE[1] + 15) * falloff) * (1 - np.exp(-dist * rise)) / rise)
    return np.minimum(1 - clear, ceiling)


def full(d):
    """The colour of the haze where it is full: da_fog_mix_sky."""
    return FOG * (1 - SHARE) + SHARE * 0.66 * TINT * sky(unit(d * (1, 1 - FLATTEN, 1)))


class Haze:
    def __init__(self):
        self.gpu = gpu = Gpu()
        a = (np.arange(64) + 0.5) / 32 - 1
        x, y = np.meshgrid(a, a)
        one = np.ones_like(x)
        faces = np.stack([np.stack(f, -1) for f in
            ((one, -y, -x), (-one, -y, x), (x, one, y), (x, -one, -y), (x, -y, one), (-x, -y, -one))])
        cube = gpu.image((6, 64, 64, 4), cube=True).write(np.concatenate([sky(unit(faces)), np.ones((6, 64, 64, 1))], -1))
        exposure = gpu.image((1, 1, 1), "f4").write(EXPOSURE)
        self.volume = gpu.image(tuple(int(n) for n in SIZE[::-1]) + (4,))
        self.curtain = gpu.image((int(SIZE[1]), int(SIZE[0]), 4))
        self.given = {"s_sky0": cube, "s_tonemap": exposure, "smp_rtlinear": gpu.sampler(wrap=False), "u_haze": self.volume,
            "s_da_rain_map": gpu.image((4, 4, 1), "f4").write(np.full((4, 4, 1), 0.5)), "u_curtain": self.curtain}
        self.shader = gpu.shader("da_haze")
        self.ms = 0

    def run(self, weather, model, ahead=1, gathered=False):
        """`model` of the thin haze goes by a low sun, ahead of the eye or, with -1, behind it. `gathered`: the rain is summed
        along the way as where it falls in showers, here the same everywhere."""
        near, far, density, falloff, ceiling, rain = weather
        sun = unit(np.array((0.0, 0.1, ahead)))
        r = 1 / (far - near)
        self.far = far
        self.ms = self.shader.run((int(SIZE[0]) // 8, int(SIZE[1]) // 8, 1), {
            "fog_params": (-near * r, near, far, r), "fog_color": (*FOG, 0), "eye_position": EYE,
            "da_fog": (SHARE, 0, density, falloff), "da_fog2": (ceiling, -15, FLATTEN, 0), "da_rain2": (0, rain, 0, 0),
            "da_rain_gaps": (float(gathered), 0, 0, 0), "da_rain_map_at": (0, 0, 0.001, rain * 0.001), "da_rain_law": (0.2, 0.8, 0, 1),
            "da_rain_eye": (1, 0, 1, 0), "da_rain_storm": np.zeros((5, 4)), "da_cloud_params": (0, 900, 0, 0),
            "da_sky_tint": (*TINT, 0), "da_sun_dir": (*-sun, 0), "da_flash_dir": np.zeros(4),
            "pos_decompression_params": (*(RAY * (1, -1)), *(RAY * (2, -2) / SCREEN)),
            "pos_decompression_params2": (*SCREEN, *(1 / SCREEN)),
            "m_haze_v2w": np.eye(4), "da_haze_sun": (*SUN, model)}, self.given)
        self.cells = self.volume.read().astype(float)

    def at(self, uv, dist):
        """da_haze_at."""
        place = np.concatenate([uv, np.sqrt(np.clip(dist / self.far, 0, 1))[..., None]], -1) * (SIZE - 1)
        low = np.minimum(place.astype(int), SIZE.astype(int) - 2)
        part = place - low
        out = 0
        for corner in np.ndindex(2, 2, 2):
            share = np.prod(np.where(corner, part, 1 - part), -1)[..., None]
            x, y, z = np.moveaxis(low + corner, -1, 0)
            out = out + share * self.cells[z, y, x]
        return out


def main():
    failed = 0

    def want(what, good, seen):
        nonlocal failed
        failed += not good
        print(f"{'ok ' if good else 'BAD'} {what}: {seen}")

    haze = Haze()
    random = np.random.default_rng(1)
    uv = random.random((20000, 2))
    d = looks(uv)
    for name, weather in WEATHERS.items():
        dist = random.random(len(uv)) ** 2 * weather[1] * 1.2
        # What stands under the ground is seen by nobody.
        dist = np.where(d[:, 1] < 0, np.minimum(dist, 12 / np.maximum(-d[:, 1], 1e-3)), dist)
        hides = hidden(d, dist, weather)
        behind = full(d) * EXPOSURE

        haze.run(weather, 0)
        seen = haze.at(uv, dist)
        off = abs(seen[:, 3] - hides)
        want(f"{name}: it hides as much as the fog", off.max() < 0.025 and off.mean() < 0.002, f"off by {off.mean():.4f}, at most {off.max():.4f}")
        off = abs(seen[:, :3] - behind * hides[:, None])
        want(f"{name}: without a sun it has the colour of the sky behind it", off.max() < 0.025, f"off by at most {off.max():.4f}")
        want(f"{name}: none before the eye", abs(haze.cells[0]).max() == 0, f"{abs(haze.cells[0]).max():.4f}")

        haze.run(weather, 0, gathered=True)
        off = abs(haze.at(uv, dist) - seen)
        want(f"{name}: rain summed along the way hides as much", off.max() < 0.02, f"off by at most {off.max():.4f}")
        want(f"{name}: even rain hangs no curtain", abs(haze.curtain.read()).max() < 0.02, f"{abs(haze.curtain.read()).max():.4f}")

        haze.run(weather, 1)
        lit = haze.at(uv, dist)
        want(f"{name}: the sun hides nothing", abs(lit[:, 3] - seen[:, 3]).max() < 1e-3, "the same")
        off = abs(lit[:, :3] - seen[:, :3])
        most = (hides * (1 - hides))[:, None] * 0.5 * EXPOSURE + 0.03
        want(f"{name}: only the thin haze goes by the sun", (off < most).all(), f"moved by {off.mean():.4f}, at most {off.max():.4f}")
        close = dist < 20
        want(f"{name}: near haze stays what it was", off[close].max() < 0.03, f"moved by at most {off[close].max():.4f}")
    print(f"    {haze.ms:.3f} ms")

    # Of a thin haze, by the place of the sun: ahead, and behind the eye.
    middle = np.array([[0.5, 0.45]])
    seen = []
    for ahead in (1, -1):
        haze.run(WEATHERS["clear"], 1, ahead)
        light = haze.at(middle, np.array([200.0]))[0]
        seen.append(light[:3] / light[3])
    toward, away = seen
    want("toward the sun it is brighter", (toward > 1.15 * away).all(), f"{toward.round(3)} and {away.round(3)}")
    want("and redder", toward[2] / toward[0] < away[2] / away[0], f"blue to red {toward[2] / toward[0]:.2f} and {away[2] / away[0]:.2f}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
