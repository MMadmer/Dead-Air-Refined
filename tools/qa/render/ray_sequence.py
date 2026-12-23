"""The sample points of the averaging passes (shaders/r3/da_sampling.h), measured on the processor.

    python tools\\qa\\render\\ray_sequence.py

Ports da_sample2 / da_sample1 with the constants the header has now and answers, for one and two rays a visit:
the star discrepancy of one pixel's points after 4, 8 and 12 visits, and the error of a cosine hemisphere's
visibility after 4, 8 and 16 visits - of a pixel by itself and after one and two a-trous passes over its neighbours.
White noise stands beside it. Exit code 1 when a pixel's points repeat, or are no better spread than white noise.
"""
import pathlib
import re
import sys

import numpy as np

HEADER = pathlib.Path(__file__).resolve().parents[3] / "packaging/dead-air-x64/compatibility/gamedata/shaders/r3/da_sampling.h"
SIZE = 64
SPAN = 2 ** 32


def constants():
    text = HEADER.read_text(encoding="utf-8")
    return [int(re.search(rf"#define\s+{name}\s+(\d+)u", text).group(1)) for name in ("DA_R2_X", "DA_R2_Y", "DA_GOLDEN")]


R2_X, R2_Y, GOLDEN = constants()
PY, PX = np.mgrid[0:SIZE, 0:SIZE]


def ign(x, y):
    return np.modf(52.9829189 * np.modf(x * 0.06711056 + y * 0.00583715)[0])[0]


def sample2(visit, ray, rays):
    index = visit * rays + ray
    return (ign(PX, PY) + (index * R2_X % SPAN) / SPAN) % 1.0, ((PX * R2_X + PY * R2_Y + index * R2_Y) % SPAN) / SPAN


def star_discrepancy(points):
    """The largest difference between the share of points in a box from the origin and the box's area."""
    xs, ys = np.append(points[:, 0], 1.0), np.append(points[:, 1], 1.0)
    worst = 0.0
    for x in xs:
        for y in ys:
            closed = np.mean((points[:, 0] <= x) & (points[:, 1] <= y))
            opened = np.mean((points[:, 0] < x) & (points[:, 1] < y))
            worst = max(worst, abs(closed - x * y), abs(opened - x * y))
    return worst


def cosine_dir(u, v):
    r, a = np.sqrt(u), 2.0 * np.pi * v
    return np.stack((r * np.cos(a), r * np.sin(a), np.sqrt(1.0 - u)))


def atrous(image, step):
    weight = np.array([1, 4, 6, 4, 1]) / 16.0
    for axis in (0, 1):
        image = sum(w * np.roll(image, (i - 2) * step, axis) for i, w in enumerate(weight))
    return image


def main():
    rng = np.random.default_rng(1)
    schemes = {"sequence": sample2, "white": lambda *_: (rng.random((SIZE, SIZE)), rng.random((SIZE, SIZE)))}
    walls = [(n / np.linalg.norm(n), d) for n, d in ((rng.normal(size=3), rng.uniform(-0.3, 0.6)) for _ in range(24))]
    dense = cosine_dir(*rng.random((2, 400000)))
    truth = [np.mean(n @ dense > d) for n, d in walls]
    failed = False
    for rays in (1, 2):
        spread, errors = {}, {}
        for name, scheme in schemes.items():
            series = np.array([scheme(v, r, rays) for v in range(16) for r in range(rays)])
            picks = [tuple(p) for p in rng.integers(0, SIZE, (12, 2))]
            spread[name] = [np.mean([star_discrepancy(series[:n * rays, :, y, x]) for y, x in picks]) for n in (4, 8, 12)]
            if name == "sequence":
                y, x = picks[0]
                failed |= len({(round(a, 6), round(b, 6)) for a, b in series[:, :, y, x]}) != len(series)
            seen = [np.tensordot(n, np.stack([cosine_dir(u, v) for u, v in series]), (0, 1)) > d for n, d in walls]
            errors[name] = []
            for visits in (4, 8, 16):
                means = [s[:visits * rays].mean(0) for s in seen]
                once = [atrous(m, 1) for m in means]
                for images in (means, once, [atrous(m, 2) for m in once]):
                    errors[name].append(np.sqrt(np.mean([np.mean((m - t) ** 2) for m, t in zip(images, truth)])))
            print(f"{rays} ray(s) {name:9s} discrepancy 4/8/12 visits " + " ".join(f"{s:.3f}" for s in spread[name]) +
                  " | error 4/8/16 visits, 0-2 filter passes " + " | ".join(
                      " ".join(f"{e:.4f}" for e in errors[name][i:i + 3]) for i in (0, 3, 6)))
        failed |= any(a >= b for a, b in zip(spread["sequence"] + errors["sequence"], spread["white"] + errors["white"]))
    print("FAILED: a pixel's points repeat or are spread no better than white noise" if failed else "ok")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
