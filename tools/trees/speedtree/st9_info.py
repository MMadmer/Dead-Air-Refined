"""What a SpeedTree model of the game holds and what the game draws of it, level by level (tools/trees/FORMAT.md).

    python -I st9_info.py <model.st9> [--cover <leaf layers' cover>]

The wood's levels are the file's. The foliage is the game's, thinned from the file's finest level the way the engine
thins it (da_trees.cpp leaf_levels, at the Extreme preset): the leaves in the order of their rank (a hash of the
anchor, the shaded ones first to go); while a leaf is LEAF_PX long on the render a tree wears every one of them, past
that the first of them stay, each grown about its middle, so that the cover of the crown stays. Per wood level, for
a tree standing where the level begins: the wood's and the foliage's triangles, the leaves drawn, their scale and
length (m). Then what an eye sees of the crown, from the side and from the ground 40 degrees under it: the share of
the crown's body the foliage hides and the share of it that is a hole (a place more than half open), then the
silhouette's share of its convex hull - how full the crown's shape is. The silhouette is the foliage's own outline
closed over gaps up to a metre wide; its body leaves out the outer 0.3 m, the fringe one leaf deep that a crown of
single leaves ends in.
"""
import math
import re
import struct
import sys
from pathlib import Path

import numpy as np

CONFIGS = Path(__file__).resolve().parents[3] / "packaging/dead-air-x64/compatibility/gamedata/configs"


def detail(key):
    """The last number of a key of [engine_trees_detail]: of a list by the presets, the Extreme one's."""
    section = (CONFIGS / "engine/trees.ltx").read_text("ascii").split("[engine_trees_detail]")[1].split("\n[")[0]
    return float(re.search(rf"^{key} *=([^;\n]*)", section, re.M)[1].split(",")[-1])


# The engine's thinning (configs/engine/trees.ltx; da_trees.cpp: kStLevels, kStZTop, kStThinEdge) and the cover of an
# oak's leaf layers, the default.
TOP_PX, STEP, LEVELS, Z_TOP = detail("finest_px"), detail("next_level"), 8, 2
LEAF_PX, LEAF_THIN, THIN_EDGE, TRI_PX = detail("leaf_px"), detail("leaf_grows"), 0.2, detail("triangle_px")
COVER = 0.41


def table(data, at):
    count = struct.unpack_from("<I", data, at)[0]
    return [at + offset for offset in struct.unpack_from(f"<{count}I", data, at + 4)]


def cover(a, b, c, look, opaque):
    """The leaves' cover of the crown seen along `look`: (the hidden share of the silhouette's body, its holes' share,
    the silhouette's share of its convex hull)."""
    look = np.asarray(look, "f8") / np.linalg.norm(look)
    right = np.cross(look, (0.0, 1.0, 0.0))
    right /= np.linalg.norm(right)
    up = np.cross(right, look)
    cell = 0.1
    corners = [np.stack((p @ right, p @ up), axis=1) for p in (a, b, c)]
    x0, y0 = np.min([p.min(axis=0) for p in corners], axis=0)
    w, h = (np.max([p.max(axis=0) for p in corners], axis=0) - (x0, y0)) // cell + 1
    depth = np.zeros((int(h), int(w)))
    seen = 0.5 * np.abs(np.cross(b - a, c - a) @ look)
    longest = np.max([np.linalg.norm(corners[i] - corners[j], axis=1) for i, j in ((0, 1), (1, 2), (2, 0))], axis=0)
    # (A triangle is spread over as many points as it has cells along its longest edge, squared.)
    steps = np.clip(np.ceil(longest / cell), 1, 48).astype(int)
    for n in np.unique(steps):
        pick = steps == n
        grid = (np.arange(n) + 0.5) / n
        u, v = np.meshgrid(grid, grid)
        fold = u + v > 1
        u, v = np.where(fold, 1 - u, u).ravel(), np.where(fold, 1 - v, v).ravel()
        pa, pb, pc = (p[pick] for p in corners)
        points = pa[:, None] + (pb - pa)[:, None] * u[None, :, None] + (pc - pa)[:, None] * v[None, :, None]
        cells = ((points - (x0, y0)) / cell).astype(int)
        np.add.at(depth, (cells[..., 1].ravel(), cells[..., 0].ravel()), np.repeat(seen[pick] * opaque / (n * n * cell * cell), n * n))
    hidden = 1 - np.exp(-depth)
    # The silhouette: the leaves' cells closed over gaps up to a metre wide (a wider one is the crown's own shape). Its
    # body is the silhouette without its outer 0.3 m: a crown of single leaves ends in a fringe one leaf deep.
    spread = np.lib.stride_tricks.sliding_window_view

    def shrink(mask, reach):
        return spread(np.pad(mask, reach), (2 * reach + 1, 2 * reach + 1)).all(axis=(2, 3))

    reach = int(0.5 / cell)
    grown = spread(np.pad(depth > 0, 2 * reach), (2 * reach + 1, 2 * reach + 1)).any(axis=(2, 3))
    outline = spread(grown, (2 * reach + 1, 2 * reach + 1)).all(axis=(2, 3))
    body = shrink(outline, int(0.3 / cell))
    rows, columns = np.nonzero(outline)
    return hidden[body].mean(), (hidden[body] < 0.5).mean(), outline.sum() / hull_area(columns, rows)


def hull_area(x, y):
    """The area of the convex hull of the cells (x, y), in cells."""
    points = sorted(set(zip(x.tolist(), y.tolist())))
    def chain(points):
        out = []
        for p in points:
            while len(out) > 1 and (out[-1][0] - out[-2][0]) * (p[1] - out[-2][1]) <= (out[-1][1] - out[-2][1]) * (p[0] - out[-2][0]):
                out.pop()
            out.append(p)
        return out
    hull = chain(points)[:-1] + chain(points[::-1])[:-1]
    return 0.5 * abs(sum(a[0] * b[1] - a[1] * b[0] for a, b in zip(hull, hull[1:] + hull[:1])))


def thinning(level, leaf_length, height):
    """A tree where its wood level begins: (its leaves' scale, the share of its leaves it wears, a leaf's length on
    the render in px)."""
    z_range = -math.log(STEP) * (LEVELS + Z_TOP)
    z = (level - 1 + Z_TOP) / (LEVELS + Z_TOP) if level else 0.0
    px0 = leaf_length / max(height, 0.1) * TOP_PX * STEP ** -Z_TOP
    u = (px0 / LEAF_PX) ** -LEAF_THIN * math.exp(LEAF_THIN * z_range * z)
    return max(1.0, u), min(1.0, (1 + THIN_EDGE) / (u * u * (1 + THIN_EDGE / 3))), px0 * math.exp(-z_range * z)


def main():
    arguments = sys.argv[1:]
    opaque = COVER
    if "--cover" in arguments:
        at = arguments.index("--cover")
        opaque = float(arguments[at + 1])
        del arguments[at:at + 2]
    data = open(arguments[0], "rb").read()
    root = table(data, 16)
    unit = struct.unpack_from("<f", data, table(data, root[3])[1])[0]
    two_sided = [bool(data[table(data, material)[1]]) for material in table(data, root[10])]
    print(f"unit {unit:.4f} m, bones {struct.unpack_from('<I', data, root[20])[0]}, collision objects {len(table(data, root[7]))}")
    levels = []
    for level in table(data, root[5]):
        vertices, indices, draws = table(data, level)
        count = struct.unpack_from("<I", data, vertices)[0]
        raw = np.frombuffer(data, "<u4", count * 36, vertices + 4).reshape(count, 36)
        index = np.frombuffer(data, "<u4", struct.unpack_from("<I", data, indices)[0], indices + 4)
        calls = np.frombuffer(data, "<u4", struct.unpack_from("<I", data, draws)[0] * 4, draws + 4).reshape(-1, 4)
        wood = sum(int(c[3]) // 3 for c in calls if not two_sided[c[0]])
        leaf = np.concatenate([index[c[2]:c[2] + c[3]] for c in calls if two_sided[c[0]]] or [np.zeros(0, "<u4")]).reshape(-1, 3)
        levels.append((raw, wood, leaf))
    raw, _, leaf = levels[0]
    v = raw.view("<f4")
    # A leaf: the foliage's vertices of one anchor. Its rank is the engine's (FORMAT.md).
    used = np.unique(leaf)
    anchors, of_vertex = np.unique(raw[used, 0:3], axis=0, return_inverse=True)
    of_vertex = of_vertex.ravel()
    count = len(anchors)
    h = np.full(count, 2166136261, np.uint32)
    for byte in np.ascontiguousarray(anchors).view(np.uint8).reshape(count, 12).T:
        h = (h ^ byte) * np.uint32(16777619)
    position = (v[used, 0:3].astype("f8") + v[used, 3:6]) * unit
    per_leaf = np.bincount(of_vertex, minlength=count)
    exposure = np.bincount(of_vertex, v[used, 25], count) / per_leaf
    middle = np.stack([np.bincount(of_vertex, position[:, k], count) for k in range(3)], axis=1) / per_leaf[:, None]
    rank = h / 2.0 ** 32 * (1.5 - exposure)
    place = np.empty(count, int)
    place[np.lexsort((h, rank))] = np.arange(count)
    leaf_of = np.zeros(len(v), int)
    leaf_of[used] = of_vertex
    corner = np.zeros((len(v), 3))
    corner[used] = position
    triangle_leaf = leaf_of[leaf[:, 0]]
    longest = np.zeros(count)
    np.maximum.at(longest, of_vertex, np.linalg.norm((v[used, 3:6] * unit).astype("f8"), axis=1))
    height = float((v[:, 1].astype("f8") + v[:, 4]).max() * unit)
    for number, (_, wood, own) in enumerate(levels):
        scale, keep, px = thinning(number, float(longest.mean()), height)
        drawn = max(1, math.ceil(keep * count))
        pick = place[triangle_leaf] < drawn
        a, b, c = (middle[triangle_leaf[pick]] + (corner[leaf[pick, k]] - middle[triangle_leaf[pick]]) * scale for k in range(3))
        crown = np.concatenate((a, b, c))
        views = [cover(a, b, c, look, opaque) for look in ((0, 0, 1), (1, 0, 0), (0.77, 0.64, 0), (0, 0.64, 0.77))]
        side, below = np.mean(views[:2], axis=0), np.mean(views[2:], axis=0)
        stray = f", the file's own foliage {len(own)} triangles" if number and len(own) else ""
        triangles = drawn if px < TRI_PX else int(pick.sum())
        print(f"level {number}: wood {wood}, foliage {triangles} triangles - {drawn} leaves of {px:.0f} px at {scale:.2f} "
              f"({np.median(longest) * scale:.2f} m){stray}; crown {crown[:, 0].max() - crown[:, 0].min():.1f} x "
              f"{crown[:, 2].max() - crown[:, 2].min():.1f} m from {crown[:, 1].min():.1f} m up")
        print(f"         from the side {side[0] * 100:.0f} % hidden, {side[1] * 100:.0f} % holes, {side[2] * 100:.0f} % of the hull; "
              f"from below {below[0] * 100:.0f} % hidden, {below[1] * 100:.0f} % holes, {below[2] * 100:.0f} % of the hull")
    # The nearest tree a view can hold must wear every leaf: past that the thinning has no nearer tree to ease on.
    if thinning(0, float(longest.mean()), height)[0] > 1.0:
        raise SystemExit(f"a leaf of {longest.mean():.2f} m on a tree of {height:.1f} m is under {LEAF_PX:.0f} px on the nearest "
                         f"tree, so the model would never wear every leaf: a leaf is 1/{TOP_PX * STEP ** -Z_TOP / LEAF_PX:.0f} of "
                         "the tree's height or longer")


if __name__ == "__main__":
    main()
