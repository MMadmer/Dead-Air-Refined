#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""What flies in the air that a local source of wind moves: the haze and the drops (shaders/r3/da_wind_air.h).

Runs the injection of the froxel volume (da_froxel_inject.cs) and the sheet of the rain (da_rain_sheet.cs) on the
graphics card, over still air and over air a source moves, and says what the pictures cannot be asked for: whether the
haze goes with the air at its speed and keeps its density, whether a drop past the source is left alone, how the ones in
it lean, and what both cost. No game is needed; exit code 1 when something is off.

    python tools\\qa\\render\\stirred_air.py
    python tools\\qa\\render\\stirred_air.py --out haze.png    # and the haze of a vortex, five moments of it from above
"""
import argparse
import sys

import numpy as np

from gpu_compute import Gpu
from wind_volume import AIR, PUSH, SHAPES, VORTEX, Pass, places, row

WALK = 2.5  # r4_rendertarget_phase_froxels.cpp kStirWalk


class Haze:
    """The injection for a camera at the middle that looks along z, or straight down."""

    GRID = (160, 96, 64)
    NEAR, FAR = 0.1, 200.0

    def __init__(self, gpu):
        w, h, d = self.GRID
        self.shader = gpu.shader("da_froxel_inject")
        self.volume = gpu.image((d, h, w, 2))
        clouds = gpu.image((8, 8, 4)).write(0)
        self.given = {"s_blue_noise": gpu.image((128, 128, 4)), "s_cloud_map": clouds, "s_froxel_hist": gpu.image((d, h, w, 2)),
                      "s_smap_array": gpu.image((3, 8, 8, 1), "f4", layers=True), "u_froxel": self.volume,
                      "smp_smap": gpu.sampler(wrap=False, less=True), "smp_rtlinear": gpu.sampler(wrap=False),
                      "smp_linear": gpu.sampler(), "smp_base": gpu.sampler(), "smp_nofilter": gpu.sampler(False, False)}

    def density(self, air, moves, time, height=0.0, down=False, drift=0.0):
        """The density over the medium's mean at every froxel, and the milliseconds."""
        w, h, d = self.GRID
        eye = (0, height, 0)
        # View to world, the rows as the shader's mul(m, v) takes them.
        turn = ((1, 0, 0, eye[0]), (0, 0, -1, eye[1]), (0, 1, 0, eye[2]), (0, 0, 0, 1)) if down else \
            ((1, 0, 0, eye[0]), (0, 1, 0, eye[1]), (0, 0, 1, eye[2]), (0, 0, 0, 1))
        ms = self.shader.run(((w + 7) // 8, (h + 7) // 8, d), {
            "da_froxel_grid": (w, h, d, 0), "da_froxel_range": (self.NEAR, self.FAR - self.NEAR, 1 / (self.FAR - self.NEAR), self.FAR),
            "da_froxel_ray": (1.0, h / w, 0, 0), "m_froxel_v2w": turn, "da_froxel_media": (1.0, 0.0, 0.6, 0.0),
            "da_froxel_wind": (drift, 0, drift, 1 / 14), "da_froxel_frame": (0.5, 0, 0, time / WALK % 1.0),
            "da_froxel_stir": (WALK, 1 / 3, 0, 0), "da_wind_air": (0, 0, 0, float(moves))}, {**self.given, "s_wind_air": air})
        return self.volume.read()[..., 0].astype(float), ms

    def points(self, height=0.0, down=False):
        w, h, d = self.GRID
        z = self.NEAR + (np.arange(d) + 0.5) ** 2 / d ** 2 * (self.FAR - self.NEAR)
        z, y, x = np.meshgrid(z, 1 - (np.arange(h) + 0.5) / h * 2, (np.arange(w) + 0.5) / w * 2 - 1, indexing="ij")
        x, y = x * z, y * h / w * z
        return np.stack((x, height - z, y) if down else (x, y + height, z), -1)


class Rain:
    """The sheet with one class of what falls, straight down, round an eye at (0, 2, 0) over open ground at 0."""

    COUNT = 32768

    def __init__(self, gpu):
        self.gpu, self.shader = gpu, gpu.shader("da_rain_sheet")
        self.args = gpu.buffer(np.zeros(15, np.uint32))
        self.rows = gpu.buffer(np.zeros((2, self.COUNT, 8), np.float32))
        flat = gpu.image((8, 8, 4))
        self.given = {name: flat for name, (_, kind) in self.shader.resources.items() if kind == 2}  # sampled pictures
        self.given |= {name: gpu.sampler() for name, (_, kind) in self.shader.resources.items() if kind == 0}
        cover = gpu.image((256, 256, 1), "f4").write(1.0)  # nothing over the ground, as deep as the map goes
        self.given |= {"s_rain_cover": cover, "u_rain_args": self.args, "u_rain_rows": self.rows}

    def fall(self, air, moves, flakes=False, time=0.0):
        """Place and alpha, then a streak's way and length or a flake's half width, of all that is drawn; the milliseconds."""
        speed = np.linspace(0.6, 1.5, 32) if flakes else np.linspace(40, 80, 32)
        buckets = np.zeros((4, 32, 8), np.float32)
        buckets[..., 5] = -speed
        buckets[..., 2] = np.linspace(0, 1, 32, endpoint=False)
        self.args.array[:] = 0
        self.rows.array[:] = 0
        ends = (0, self.COUNT) if flakes else (self.COUNT, self.COUNT)
        ms = self.shader.run((self.COUNT // 64, 1, 1), {
            "da_rs_eye": (0, 2, 0, 25), "da_rs_first": (*ends, self.COUNT, self.COUNT),
            "da_rs_class": ((-20, 50, 50, 30), (-10, 24, 30, 14), (-1.2, 5, 50, 3), (0, 1, 50, 1)),
            "da_rs_look": (0.012, 0.9, 0.9, 0.9), "da_rs_room": (self.COUNT, 0, time, 1 / 8),
            "da_rs_planes": ((0, 0, 0, -1),) * 6, "da_rs_map": (0, 0, 0.5 / 64, 60), "da_rs_map2": (256, 60, 0.5, 0),
            "da_wind_air": (0, 0, 0, float(moves))},
            {**self.given, "da_rs_buckets": self.gpu.buffer(buckets), "s_wind_air": air})
        drawn = int(self.args.array[5 if flakes else 0]) // 6
        return self.rows.array[int(flakes), :drawn].copy(), ms


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", help="write the picture here")
    args = ap.parse_args()
    gpu = Gpu()
    print(gpu.name)
    wind, haze = Pass(gpu), Haze(gpu)
    bad = []

    def check(right, text):
        print(("   ok  " if right else "  OFF  ") + text)
        if not right:
            bad.append(text)

    print("\nthe haze")
    still, _ = haze.density(wind.air, False, 0.0)
    unmoved, _ = haze.density(wind.air, True, 0.7)
    check(np.array_equal(still, unmoved), "where no air moves the picture is the same to the bit")
    at = haze.points()
    near = (np.abs(at) < (40, 20, 40)).all(-1)

    # Air that moves alike everywhere: the haze must go with it. How far it went between two moments is where the two
    # pictures of a level row lie over each other best.
    x = at[14:24, 40:56, :, 0].reshape(-1, at.shape[2])[::5]
    for speed in (3.0, 6.0):
        wind.air.write(np.array((speed, 0, 0, 0), np.float16))
        step, gone = 0.1, []
        for time in np.arange(0.05, WALK, WALK / 16):
            a, b = (haze.density(wind.air, True, t)[0][14:24, 40:56].reshape(-1, x.shape[1])[::5] for t in (time, time + step))
            shifts = np.linspace(-0.6, 1.2, 91)
            error = [np.mean([(np.interp(u[8:-8] - s, u, p) - q[8:-8]).std() for u, p, q in zip(x, a, b)]) for s in shifts]
            gone.append(shifts[int(np.argmin(error))] / step)
        print(f"       air of {speed} m/s carries it at {np.median(gone):.2f} m/s, {min(gone):.2f} to {max(gone):.2f} within a walk")
        check(0.6 * speed < np.median(gone) < 1.2 * speed, "it goes with the air")
    # (Over many places of the medium: the camera sees few wisps at a time.)
    rest, whole = (np.stack([haze.density(wind.air, moves, t * WALK / 8, drift=97.0 * t)[0][near]
                   for t in range(64)]) for moves in (False, True))
    print(f"       density {rest.mean():.3f} still, {whole.mean():.3f} moved; spread {rest.std():.3f} still, {whole.std():.3f} moved")
    check(abs(whole.mean() / rest.mean() - 1) < 0.05 and abs(whole.std() / rest.std() - 1) < 0.2, "its density and its spread stay")
    whole = [haze.density(wind.air, True, t)[0][near] for t in np.arange(0, WALK, WALK / 16)]
    jump = [np.abs(b - a).mean() for a, b in zip(whole, whole[1:] + whole[:1])]
    check(max(jump) < 2.0 * np.median(jump), "no walk is seen to start over")

    still_ms = np.median([haze.density(wind.air, False, 0)[1] for _ in range(15)])
    moved_ms = np.median([haze.density(wind.air, True, 0)[1] for _ in range(15)])
    print(f"       {haze.GRID[0]} x {haze.GRID[1]} x {haze.GRID[2]}: {still_ms:.3f} ms still, {moved_ms:.3f} ms with all the air in reach moved")

    print("\nthe drops")
    rain = Rain(gpu)
    source = row(PUSH, (6, 2, 0), 1.6 * 6, size=0.55 * 6)
    order = lambda rows: rows[np.lexsort(rows.T)]
    for flakes in (False, True):
        what = "flakes" if flakes else "streaks"
        wind.air.write(0)
        calm, calm_ms = rain.fall(wind.air, True, flakes)
        idle, idle_ms = rain.fall(wind.air, False, flakes)
        check(len(calm) > 500 and np.array_equal(order(calm), order(idle)), f"{len(calm)} {what}: still air leaves them alone")
        wind.run([source], (AIR,))
        blown, blown_ms = rain.fall(wind.air, True, flakes)
        # (Past the source's reach and the way of one walk nothing may change.)
        past = lambda rows: order(rows[np.linalg.norm(rows[:, :3] - source[:3], axis=1) > source[3] + 9.0])
        check(np.array_equal(past(calm), past(blown)), f"{len(past(calm))} of them past the source's reach fall as they did")
        away = blown[:, :3] - source[:3]
        far = np.linalg.norm(away, axis=1)
        core = far < 4.0
        if flakes:
            before = np.linalg.norm(calm[:, :3] - source[:3], axis=1)
            print(f"       within 3 m of the source {np.sum(before < 3.0)} flakes were, {np.sum((far < 3.0) & (blown[:, 3] > 0.05))} are")
            check(np.sum(far < 3.0) < 0.7 * np.sum(before < 3.0), "it clears them away")
        else:
            lean = (blown[core, 4:7] * away[core] / far[core, None])[:, (0, 2)].sum(1)
            slant = np.degrees(np.arccos(np.clip(-blown[core, 5], -1, 1)))
            print(f"       {core.sum()} near it lean by {np.median(slant):.0f} degrees, the most {slant.max():.0f}")
            check((lean > 0).mean() > 0.95 and slant.max() < 50.0, "they lean away from it, none to the level")
        print(f"       {idle_ms:.3f} ms without a source, {blown_ms:.3f} ms with one")

    if args.out:
        from PIL import Image as Picture
        wind.run([row(VORTEX, (0, 2, 0), 14.0, size=8.0)], (AIR,))
        # A slice that lies 2 m over the ground, seen from 40 m up.
        slice_of = int(np.argmin(np.abs(haze.points(40, True)[:, 0, 0, 1] - 2)))
        frames = [haze.density(wind.air, True, t, 40, True)[0][slice_of] for t in np.arange(5) * 0.25]
        picture = np.clip(np.concatenate(frames, 1) / 2, 0, 1)
        Picture.fromarray((picture * 255).astype(np.uint8).repeat(4, 0).repeat(4, 1)).save(args.out)
        print(f"\n{args.out}: the haze round a vortex, a quarter of a second between the pictures")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
