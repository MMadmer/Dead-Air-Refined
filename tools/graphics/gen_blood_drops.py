"""The sheet of pictures of flying blood, textures\\pfx\\pfx_blood_drops.dds: four by four.

    python tools/graphics/gen_blood_drops.py

The first two rows are drops and strands that fly upwards in the picture, the last two torn sheets of it. Each is a field of
round charges cut at one level, as the surface of a liquid is; what is thin lets the light through and is redder."""
import os
import sys
import tempfile

import numpy as np
from scipy.ndimage import gaussian_filter, zoom

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "asset_pipeline"))
from common import save_png, texconv  # noqa: E402

OUT = os.path.join(HERE, "..", "..", "packaging", "dead-air-x64", "compatibility", "gamedata", "textures", "pfx")
SIDE, FINE = 256, 2
DEEP, THIN, SHINE = np.array([0.075, 0.008, 0.010]), np.array([0.16, 0.012, 0.014]), np.array([0.40, 0.30, 0.28])


def charges(spots):
    y, x = np.mgrid[0:SIDE * FINE, 0:SIDE * FINE] / (SIDE * FINE) * 2 - 1
    field = np.zeros_like(x)
    for cx, cy, wide, high in spots:
        field += np.exp(-(((x - cx) / wide) ** 2 + ((y - cy) / high) ** 2))
    return field


def drop(rng):
    """A head and what it draws behind it, sometimes torn off."""
    lean = rng.uniform(-0.10, 0.10)
    head = rng.uniform(0.27, 0.37)
    spots = [(lean, -0.45, head, head * rng.uniform(1.0, 1.35))]
    for i in range(1, rng.integers(3, 7)):
        down = -0.45 + i * rng.uniform(0.17, 0.23)
        if down < 0.72:
            size = head * (0.85 - 0.11 * i)
            spots.append((lean * (1 - i / 4) + rng.normal(0, 0.03), down, size * 0.8, size * rng.uniform(0.9, 1.7)))
    return charges(spots), 0.42


def noise(rng, cells):
    return zoom(rng.normal(size=(cells + 3, cells + 3)), SIDE * FINE / cells, order=3)[:SIDE * FINE, :SIDE * FINE]


def sheet(rng):
    """Threads between holes, thinner outwards, and drops that have come off."""
    y, x = np.mgrid[0:SIDE * FINE, 0:SIDE * FINE] / (SIDE * FINE) * 2 - 1
    far = np.hypot(x * rng.uniform(0.9, 1.3), y * rng.uniform(0.9, 1.3)) + 0.10 * noise(rng, 4)
    threads = 1 - np.abs(noise(rng, 5) + 0.45 * noise(rng, 11)) * 1.5
    field = np.maximum(threads, 0) * np.clip(1.15 - 1.35 * far, 0, 1) + 0.9 * np.exp(-(far / 0.22) ** 2)
    spots = []
    for _ in range(16):
        angle, out, size = rng.uniform(0, 2 * np.pi), rng.uniform(0.35, 0.82), rng.uniform(0.018, 0.05)
        spots.append((np.cos(angle) * out, np.sin(angle) * out, size, size))
    return gaussian_filter(field, 2.0) + charges(spots), 0.45


def picture(field, level):
    edge = 0.10
    cover = np.clip((field - level + edge / 2) / edge, 0, 1)
    thick = np.clip((field - level) / 0.9, 0, 1)
    down, aside = np.gradient(gaussian_filter(np.sqrt(np.maximum(field - level, 0)), 2.5) * SIDE * FINE / 7)
    looks = 1 / np.sqrt(1 + aside ** 2 + down ** 2)
    lit = np.clip((-aside * 0.45 - down * -0.0 + -down * 0.55 + 0.75) * looks, 0, 1)
    colour = THIN + (DEEP - THIN) * thick[..., None] ** 0.6
    colour = colour * (0.55 + 0.75 * lit[..., None]) + SHINE * (lit[..., None] ** 24) * 0.55
    whole = np.dstack([np.clip(colour, 0, 1), cover])
    return whole.reshape(SIDE, FINE, SIDE, FINE, 4).mean((1, 3))


def main():
    rng = np.random.default_rng(7)
    cells = [picture(*(drop if i < 8 else sheet)(rng)) for i in range(16)]
    whole = np.vstack([np.hstack(cells[row * 4:row * 4 + 4]) for row in range(4)])
    os.makedirs(OUT, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        png = os.path.join(work, "pfx_blood_drops.png")
        save_png(png, (whole * 255 + 0.5).astype(np.uint8))
        print(texconv(png, OUT, "BC3_UNORM"))


if __name__ == "__main__":
    main()
