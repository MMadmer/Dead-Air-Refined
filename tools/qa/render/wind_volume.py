#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The volumes of the local wind, shape by shape, as the graphics card makes them (docs/dead-air/MODDING.md, "Wind").

Runs da_wind_local.cs over one source of every shape and compares each cell of the air (da_wind_air.h) with the shape
worked out here again; lets a blast run over the plants' springs at several frame rates; times the pass by the number of
sources. No game is needed.

    python tools\\qa\\render\\wind_volume.py                # the table; exit code 1 when a shape is off
    python tools\\qa\\render\\wind_volume.py --out sheet.png  # and a picture: a level cut and an upright one of every shape
"""
import argparse
import math
import sys

import numpy as np

from gpu_compute import Gpu

BLAST_SPEED, SPEED = 22.0, 6.0
BLAST, PUSH, PULL, VORTEX, DOWNWASH, JET = range(6)
NAMES = ("blast", "push", "pull", "vortex", "downwash", "jet")

# The volumes of da_wind_local.cs: a cell's sides, the texels.
CELL = np.array(((0.5, 2.0, 0.5), (2.0, 4.0, 2.0), (1.0, 2.0, 1.0)))
TEXELS = np.array(((128, 16, 128), (128, 16, 128), (128, 32, 128)))
AIR = 2
BRICK = np.array((8, 4, 8))
ROWS, SLOTS, ITEMS = 512, 4096, 32768
BRICKS_AT = ROWS * 48
ITEMS_AT = BRICKS_AT + SLOTS * 16


def row(shape, pos, reach, axis=(0, 1, 0), size=0.0, amplitude=1.0, start=0.0, end=0.0):
    axis = np.array(axis, float)
    return np.array((*pos, reach, *(axis / np.linalg.norm(axis)), size, amplitude, shape, start, end), np.float32)


def blast(pos, radius, age, step=1 / 60):
    """WindSources.cpp: the front's way, from two of its widths before the middle on, and its width."""
    before = BLAST_SPEED * (age - step) if age > 1.5 * step else -2.0
    return row(BLAST, pos, radius, size=1.0 + 1.5 * age, start=before, end=BLAST_SPEED * age)


SHAPES = {
    BLAST: blast((10, 1, 10), 12.0, 0.25),
    PUSH: row(PUSH, (10, 1, 10), 1.6 * 8, size=0.55 * 8),
    PULL: row(PULL, (10, 1, 10), 10.0),
    VORTEX: row(VORTEX, (10, 3, 10), 9.0, axis=(0.2, 1, 0), size=6.0),
    DOWNWASH: row(DOWNWASH, (10, 12, 10), 3 * 8.6, size=12.0, start=8.6, end=1.0),
    JET: row(JET, (4, 2, 10), 14.0, axis=(1, 0.1, 0.3), size=0.25),
}


def bound(s):
    """WindSourceRow::Bound."""
    return math.hypot(s[3], s[7]) if s[9] in (VORTEX, DOWNWASH) else s[3]


def air(s, p):
    """Metres a second that the source moves the air by at the points p: da_wind_source.h once more."""
    sat = lambda x: np.clip(x, 0.0, 1.0)
    d, axis = p - s[:3], s[4:7]
    reach, size, strength, shape, start, end = s[3], s[7], s[8], s[9], s[10], s[11]
    dist = np.linalg.norm(d, axis=-1)
    away = d / np.maximum(dist, 1e-3)[..., None]
    if shape in (BLAST, PUSH, PULL):
        if shape == BLAST:
            k = np.minimum(1.1, 0.25 * reach / np.maximum(dist, 0.5)) * sat((reach - dist) / (0.3 * reach))
            tau = (end - dist) / BLAST_SPEED
            k = k * np.where(dist < end, np.exp(-3.5 * tau) * np.cos(9 * tau), np.exp(-((dist - end) / size) ** 2))
        elif shape == PUSH:
            k = np.exp(-((dist / size) ** 2))
        else:
            u = dist / reach
            k = -np.minimum(1.0, 1.44 * sat(6 * u) * (1 - u) ** 2)
        return away * (k * strength * (dist < reach) * (dist >= 1e-3))[..., None] * SPEED
    if shape == DOWNWASH:
        r = np.hypot(d[..., 0], d[..., 2])
        over, u = np.maximum(size + d[..., 1], 0.0), r / start
        wave = 1 + 0.35 * np.sin(1.9 * r - end)
        out = sat((reach - r) / (0.35 * reach)) * np.minimum(u, 1 / np.maximum(u, 1e-6)) * \
            np.exp(-((over / (0.35 * start)) ** 2)) * wave
        down = -sat((1.15 - u) * 4) * sat(over / (0.5 * start))
        k = out / np.maximum(r, 1e-3)
        inside = (r < reach) & (d[..., 1] <= 0)
        return np.stack((d[..., 0] * k, down, d[..., 2] * k), -1) * (inside * strength * SPEED)[..., None]
    along = d @ axis
    aside = d - axis * along[..., None]
    r = np.linalg.norm(aside, axis=-1)
    if shape == VORTEX:
        u = r / (0.3 * reach)
        fade = sat((reach - r) / (0.4 * reach)) * sat((size - np.abs(along)) / (0.3 * size))
        turn = fade * 2 * u / (1 + u * u) / np.maximum(r, 1e-3)
        flow = np.cross(axis, aside) * turn[..., None] - aside * (0.25 * turn)[..., None] + \
            axis * (0.35 * fade / (1 + u * u))[..., None]
        return flow * ((r < reach) & (r >= 1e-3) & (np.abs(along) < size))[..., None] * strength * SPEED
    width = 0.15 + size * along
    k = np.exp(-((r / width) ** 2)) * (1 - along / reach) * ((along > 0) & (along < reach))
    return axis * (k * strength * SPEED)[..., None]


class Pass:
    """da_wind_local.cs with its volumes round the middle (0, 0, 0)."""

    def __init__(self, gpu):
        self.gpu, self.shader = gpu, gpu.shader("da_wind_local")
        self.data = gpu.buffer(np.zeros(ITEMS_AT + ITEMS * 4, np.uint8))
        self.springs = [[gpu.image((128, 16, 128, 4)) for _ in range(2)] for _ in range(2)]
        self.air = gpu.image((128, 32, 128, 4))
        self.turn = 0

    def run(self, rows, volumes=(0, 1, AIR), step=1 / 60, fresh=False):
        """One frame of the sources; the milliseconds of the pass and its number of bricks."""
        rows = np.asarray(rows, np.float32).reshape(-1, 12)
        reach = np.array([bound(s) for s in rows])
        bricks, items = np.zeros((0, 4), np.int64), np.zeros(0, np.int64)
        for volume in volumes:
            side = CELL[volume] * BRICK
            half = TEXELS[volume] // BRICK // 2
            place = np.stack(np.meshgrid(*(np.arange(-h, h) for h in half), indexing="ij"), -1).reshape(-1, 1, 3)
            gap = np.maximum(np.maximum(place * side - rows[:, :3], rows[:, :3] - (place + 1) * side), 0.0)
            near = (gap * gap).sum(-1) < reach * reach
            count = near.sum(1)
            word = place[:, 0] & 0xFFFF
            made = np.stack((word[:, 0] | word[:, 2] << 16, word[:, 1] | volume << 16 | fresh << 18,
                             len(items) + np.cumsum(count) - count, count), -1)
            bricks = np.concatenate((bricks, made[count > 0]))
            items = np.concatenate((items, np.nonzero(near)[1]))
        assert len(items) <= ITEMS and len(rows) <= ROWS
        raw = self.data.array
        raw[:rows.nbytes] = np.frombuffer(rows.tobytes(), np.uint8)
        for at, values in ((BRICKS_AT, bricks), (ITEMS_AT, items)):
            values = np.array(values, np.uint32)
            raw[at:at + values.nbytes] = np.frombuffer(values.tobytes(), np.uint8)
        # The step of the springs (da_wind_local.cpp), exact for a push held over it.
        w, decay = 9.0, 3.5
        e, c, s = math.exp(-decay * step), math.cos(w * step), math.sin(w * step)
        spring = (e * (c + decay / w * s), e * s / w, -e * s * (w * w + decay * decay) / w, e * (c - decay / w * s))
        self.turn ^= 1
        was = [pair[self.turn ^ 1] for pair in self.springs]
        now = [pair[self.turn] for pair in self.springs]
        ms = self.shader.run((len(bricks), 1, 1), {"da_wl_spring": spring, "da_wl_layout": (BRICKS_AT, ITEMS_AT, 1 / step, 0)},
                             {"da_wl_data": self.data, "da_wl_was0": was[0], "da_wl_was1": was[1],
                              "u_wind0": now[0], "u_wind1": now[1], "u_wind_air": self.air})
        return ms, len(bricks)


def places(volume):
    """Where the cells of a volume round (0, 0, 0) are, in the order of its texels."""
    n = TEXELS[volume]
    axes = [((np.arange(k) + k // 2) % k - k // 2 + 0.5) * c for k, c in zip(n, CELL[volume])]
    z, y, x = np.meshgrid(axes[2], axes[1], axes[0], indexing="ij")
    return np.stack((x, y, z), -1)


def sheet(volumes, path):
    """A column a shape: the cut level with its middle, and the upright one along x; the hue is where to, the light how fast."""
    from PIL import Image as Picture
    import colorsys
    columns = []
    for shape, volume in volumes.items():
        whole = np.roll(volume, (64, 16, 64), (0, 1, 2))  # from the corner of the volume on
        level = int(SHAPES[shape][1] // 2) + 16 if shape != DOWNWASH else 16
        cuts = whole[54:94, level, 54:94][..., (0, 2)], whole[74, 6:26, 54:94][::-1].repeat(2, 0)[..., (0, 1)]
        made = []
        for cut in cuts:
            fast = np.linalg.norm(cut, axis=-1) / SPEED
            hue = np.arctan2(cut[..., 1], cut[..., 0]) / (2 * np.pi) % 1.0
            rgb = np.array([[colorsys.hsv_to_rgb(h, 0.75, min(v, 1.0)) for h, v in zip(*pair)] for pair in zip(hue, fast)])
            made.append(np.pad(rgb, ((1, 1), (1, 1), (0, 0)), constant_values=0.35))
        columns.append(np.concatenate(made))
    picture = (np.concatenate(columns, 1) * 255).astype(np.uint8).repeat(6, 0).repeat(6, 1)
    Picture.fromarray(picture).save(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", help="write the picture here")
    args = ap.parse_args()
    gpu = Gpu()
    print(gpu.name)
    wind, at, bad, seen = Pass(gpu), places(AIR), 0, {}

    print("\nshape      cells moved  fastest m/s  worst difference m/s")
    for shape, source in SHAPES.items():
        wind.air.write(0)
        wind.run([source], (AIR,))
        made, wanted = wind.air.read()[..., :3].astype(float), air(source.astype(float), at)
        # (The pass works the bricks the source's sphere reaches; under the ground a downwash goes on past them.)
        off = np.abs(made - wanted)[np.linalg.norm(at - source[:3], axis=-1) < bound(source)].max()
        speed = np.linalg.norm(made, axis=-1)
        seen[shape] = made
        wrong = off > 0.02 or speed.max() < 1.0
        bad += wrong
        print(f"{NAMES[shape]:10} {(speed > 0.05).sum():11} {speed.max():12.2f} {off:21.4f}{'  OFF' if wrong else ''}")

    print("\na blast over the springs, 5 m from it\nframes/s   the most a plant leans   left after 2 s")
    leans = []
    for rate in (30, 60, 144):
        for pair in wind.springs:
            for volume in pair:
                volume.write(0)
        most, spot = 0.0, (0, 0, int(15 // 0.5))
        for frame in range(1, 2 * rate + 1):
            age = frame / rate
            source = blast((10, 1, 0), 12.0, age, 1 / rate)
            if source[10] > 14.0:
                source[8] = 0.0
            wind.run([source], (0,), 1 / rate)
            lean = np.linalg.norm(wind.springs[0][wind.turn].read()[spot][:2])
            most = max(most, lean)
        leans.append(most)
        print(f"{rate:8} {most:24.3f} {lean:16.4f}")
    if max(leans) > 1.15 * min(leans) or min(leans) < 0.2 or lean > 0.02:
        bad += 1
        print("the springs do not answer alike")

    print("\nsources   bricks   the pass, ms")
    random = np.random.default_rng(7)
    for count in (1, 8, 32, 128):
        rows = []
        for i in range(count):
            rows.append(SHAPES[i % 6].copy())
            rows[-1][[0, 2]] = random.uniform(-55, 55, 2) if count > 1 else 0.0
        times = [wind.run(rows)[0] for _ in range(9)]
        print(f"{count:7} {wind.run(rows)[1]:8} {np.median(times):14.4f}")

    if args.out:
        sheet(seen, args.out)
        print(f"\n{args.out}: " + ", ".join(NAMES[s] for s in seen))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
