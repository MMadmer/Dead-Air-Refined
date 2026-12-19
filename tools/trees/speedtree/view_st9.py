"""Pictures of SpeedTree models for a comparison with photographs, drawn on the processor.

    python view_st9.py <models' folder> <textures' folder (preview_textures.py)> <out.jpg> <model> [<model> ...]
        [--bare] [--photos <photo pack's root>] [--height 900]

A row of the models from the side, each in its leaves and bare (`--bare`: bare alone), under a low sun with its shadow,
to one scale; a man of 1.8 m (a post of half a metre for a low bush) stands beside each. `--photos` puts the species' photographs (its pack.json) under them.
"""
import argparse
import json
import math
from pathlib import Path

import numba
import numpy as np
from PIL import Image, ImageDraw

import shrub_habits
import st9_mesh

SKY = np.array([0.74, 0.79, 0.84])


@numba.njit(cache=True, fastmath=True)
def raster(x, y, z, u, v, shade, tri, opacity, colour, picture, depth, lit, sx, sy, sz, sun_depth, sun_scale, only_depth):
    h, w = depth.shape
    th, tw = opacity.shape
    for t in range(tri.shape[0]):
        a, b, c = tri[t, 0], tri[t, 1], tri[t, 2]
        area = (x[b] - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (y[b] - y[a])
        if abs(area) < 1e-9:
            continue
        x0, x1 = max(int(min(x[a], x[b], x[c])), 0), min(int(max(x[a], x[b], x[c])) + 1, w - 1)
        y0, y1 = max(int(min(y[a], y[b], y[c])), 0), min(int(max(y[a], y[b], y[c])) + 1, h - 1)
        for py in range(y0, y1 + 1):
            for px in range(x0, x1 + 1):
                fx, fy = px + 0.5, py + 0.5
                wb = ((fx - x[a]) * (y[c] - y[a]) - (x[c] - x[a]) * (fy - y[a])) / area
                wc = ((x[b] - x[a]) * (fy - y[a]) - (fx - x[a]) * (y[b] - y[a])) / area
                wa = 1.0 - wb - wc
                if wa < 0 or wb < 0 or wc < 0:
                    continue
                d = wa * z[a] + wb * z[b] + wc * z[c]
                if d >= depth[py, px]:
                    continue
                tu = int((wa * u[a] + wb * u[b] + wc * u[c]) * tw) % tw
                tv = int((wa * v[a] + wb * v[b] + wc * v[c]) * th) % th
                if opacity[tv, tu] < 0.4:
                    continue
                depth[py, px] = d
                if only_depth:
                    continue
                qx, qy = wa * sx[a] + wb * sx[b] + wc * sx[c], wa * sy[a] + wb * sy[b] + wc * sy[c]
                qz = wa * sz[a] + wb * sz[b] + wc * sz[c]
                iy, ix = int(qy), int(qx)
                seen = 1.0
                if 0 <= iy < sun_depth.shape[0] and 0 <= ix < sun_depth.shape[1] and qz > sun_depth[iy, ix] + 0.12:
                    seen = 0.0
                light = lit[0] + lit[1] * seen * (wa * shade[a] + wb * shade[b] + wc * shade[c])
                for k in range(3):
                    picture[py, px, k] = colour[tv, tu, k] * light


def texture(path, opaque=False):
    if opaque:
        return np.asarray(Image.open(path).convert("L"), np.float32) / 255
    return (np.asarray(Image.open(path).convert("RGB"), np.float32) / 255) ** 2.2


def draw(model, species, textures, height_px, metres, bare=False, turn=0.6):
    """The model from the side at `metres` a picture's height."""
    m = st9_mesh.read(model)
    p = m["position"]
    size = height_px * 2
    scale = size / metres
    width = int(size * 0.92)
    c, s = math.cos(turn), math.sin(turn)
    px, pz = p[:, 0] * c + p[:, 2] * s, -p[:, 0] * s + p[:, 2] * c
    n = m["normal"]
    nx, nz = n[:, 0] * c + n[:, 2] * s, -n[:, 0] * s + n[:, 2] * c
    sun = np.array([0.55, 0.62, -0.56])
    sun /= np.linalg.norm(sun)
    shade = np.abs(nx * sun[0] + n[:, 1] * sun[1] + nz * sun[2]).astype("f4")
    x, y, z = (width / 2 + px * scale).astype("f4"), (size * 0.97 - p[:, 1] * scale).astype("f4"), pz.astype("f4")
    right = np.cross(sun, (0, 1.0, 0))
    right /= np.linalg.norm(right)
    up = np.cross(right, sun)
    q = np.stack((px, p[:, 1], pz), axis=1)
    sun_scale = size / 2 / metres
    sx, sy = ((q @ right) * sun_scale + size).astype("f4"), ((q @ up) * sun_scale + size).astype("f4")
    sz = (-(q @ sun)).astype("f4")
    sun_depth = np.full((size * 2, size * 2), 1e9, "f4")
    picture = np.broadcast_to(SKY ** 2.2, (size, width, 3)).astype("f4").copy()
    depth = np.full((size, width), 1e9, "f4")
    parts = [(m["wood"], np.ones((1, 1), "f4"), texture(textures / f"{species}_bark.png"), (0.42, 1.0))]
    parts[0] = (m["wood"], np.ones(parts[0][2].shape[:2], "f4"), parts[0][2], (0.42, 1.0))
    if not bare:
        parts.append((m["leaf"], texture(textures / f"{species}_leaf_opacity.png", True), texture(textures / f"{species}_leaf.png"), (0.5, 0.9)))
    u, v = m["uv"][:, 0].astype("f4"), m["uv"][:, 1].astype("f4")
    none = np.zeros((1, 1), "f4")
    for tri, opacity, colour, lit in parts:
        raster(sx, sy, sz, u, v, shade, tri.astype("i8"), opacity, colour, picture, sun_depth, lit, sx, sy, sz, none, 1.0, True)
    for tri, opacity, colour, lit in parts:
        raster(x, y, z, u, v, shade, tri.astype("i8"), opacity, colour, picture, depth, lit, sx, sy, sz, sun_depth, 1.0, False)
    low = metres < 1.95
    man, at = int((0.5 if low else 1.8) * scale), int(width * 0.02)
    ground = int(size * 0.97)
    picture[ground - man:ground, at:at + int((0.05 if low else 0.42) * scale)] = 0.02
    picture[ground:] = (0.12, 0.12, 0.08)
    image = Image.fromarray((np.clip(picture, 0, 1) ** (1 / 2.2) * 255).astype("uint8"))
    return image.resize((width // 2, size // 2), Image.LANCZOS)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("models", type=Path)
    parser.add_argument("textures", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("name", nargs="+")
    parser.add_argument("--bare", action="store_true")
    parser.add_argument("--photos", type=Path)
    parser.add_argument("--height", type=int, default=900)
    args = parser.parse_args()
    tiles = []
    for name in args.name:
        species = name.rsplit("_s", 1)[0]
        species = shrub_habits.SPECIES.get(species, {}).get("skin", species)
        m = st9_mesh.measure(args.models / f"{name}.st9")
        tall = max(m["height"] * 1.06, m["width"] * 1.4)
        for bare in ((True,) if args.bare else (False, True)):
            tile = draw(args.models / f"{name}.st9", species, args.textures, args.height, tall, bare)
            ImageDraw.Draw(tile).text((8, 8), f"{name} {m['height']:.1f} m", fill=(0, 0, 0))
            tiles.append(tile)
    rows = [tiles]
    if args.photos:
        for species in dict.fromkeys(name.rsplit("_s", 1)[0] for name in args.name):
            folder = args.photos / species
            row = []
            for picture in sorted(f for f in folder.rglob("*") if f.suffix.lower() in (".jpg", ".jpeg", ".png")):
                photo = Image.open(picture).convert("RGB")
                photo.thumbnail((10000, int(args.height * 0.6)))
                row.append(photo)
            rows.append(row)
    width = sum(t.width for t in tiles)
    lines = []
    for row in rows:
        line, x = [], 0
        for tile in row:
            if line and x + tile.width > width:
                lines.append(line)
                line, x = [], 0
                if len(lines) > 2:
                    break
            line.append((x, tile))
            x += tile.width
        if line:
            lines.append(line)
    sheet = Image.new("RGB", (width, sum(max(t.height for _, t in line) for line in lines)), (40, 40, 40))
    y = 0
    for line in lines:
        for x, tile in line:
            sheet.paste(tile, (x, y))
        y += max(t.height for _, t in line)
    sheet.save(args.out, quality=86)


if __name__ == "__main__":
    main()
