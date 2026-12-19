"""A `.st9` model read for the tools (tools/trees/FORMAT.md): its finest level's triangles and a tree's measures."""
import struct

import numpy as np

from st9_info import cover


def table(data, at):
    count = struct.unpack_from("<I", data, at)[0]
    return [at + offset for offset in struct.unpack_from(f"<{count}I", data, at + 4)]


def read(path, number=0):
    """A level of the model in metres: `position`, `normal`, `uv`, `anchor` of its vertices, the triangles of its `wood` and
    of its `leaf`, and the file's number of `bones`."""
    data = path.read_bytes()
    if data[:16] != b"SpeedTree9______":
        raise SystemExit(f"{path.name} is not a SpeedTree 9 model.")
    root = table(data, 16)
    unit = struct.unpack_from("<f", data, table(data, root[3])[1])[0]
    two_sided = [bool(data[table(data, material)[1]]) for material in table(data, root[10])]
    vertices, indices, draws = table(data, table(data, root[5])[number])
    count = struct.unpack_from("<I", data, vertices)[0]
    v = np.frombuffer(data, "<f4", count * 36, vertices + 4).reshape(count, 36)
    index = np.frombuffer(data, "<u4", struct.unpack_from("<I", data, indices)[0], indices + 4)
    calls = np.frombuffer(data, "<u4", struct.unpack_from("<I", data, draws)[0] * 4, draws + 4).reshape(-1, 4)
    part = {side: [index[c[2]:c[2] + c[3]] for c in calls if two_sided[c[0]] == side] or [np.zeros(0, "<u4")] for side in (False, True)}
    return dict(position=(v[:, 0:3].astype("f8") + v[:, 3:6]) * unit, anchor=v[:, 0:3].astype("f8") * unit, normal=v[:, 9:12], uv=v[:, 18:20],
                wood=np.concatenate(part[False]).reshape(-1, 3), leaf=np.concatenate(part[True]).reshape(-1, 3),
                bones=struct.unpack_from("<I", data, root[20])[0])


def girth(m, heights):
    """The trunk's diameter (m) at each height over the ground: the cut of its skin there, followed up from the foot and told
    from the limbs' cuts by its own breadth lower down; the circle of the same area."""
    position, wood = m["position"], m["position"][m["wood"]]
    low, high = wood[:, :, 1].min(axis=1), wood[:, :, 1].max(axis=1)
    at, reach, out = np.zeros(2), 0.12 + 0.045 * position[:, 1].max(), []
    for y in heights:
        cut = wood[(low < y) & (high > y)]
        ends = []
        for a, b in ((0, 1), (1, 2), (2, 0)):
            p, q = cut[:, a], cut[:, b]
            over = (p[:, 1] - y) * (q[:, 1] - y) < 0
            p, q = p[over], q[over]
            ends.append((p + (q - p) * ((y - p[:, 1]) / (q[:, 1] - p[:, 1]))[:, None])[:, [0, 2]])
        ends = np.vstack(ends)
        ends = ends[np.hypot(*(ends - at).T) < reach]
        if len(ends) < 6:
            out.append(0.0)
            continue
        at = (ends.max(axis=0) + ends.min(axis=0)) / 2
        x, z = (ends - at).T
        # (Its outline by the angle, the farthest point of every fifteen degrees.)
        sector = ((np.arctan2(z, x) + np.pi) / (2 * np.pi) * 24).astype(int) % 24
        radius = np.zeros(24)
        np.maximum.at(radius, sector, np.hypot(x, z))
        size = float(np.sqrt((radius[radius > 0] ** 2).mean()))
        out.append(2 * size)
        reach = 0.6 * size + size
    return out


def notch(anchors, waist, tip, height, width):
    """How far the top of a bush's crown falls short of its outline (`shrub_habits.outline`) where it does most: the mean of
    the notches of its six side views, a share of the outline's height there."""
    flat = anchors[:, [0, 2]]
    middle = (np.percentile(flat, 1, axis=0) + np.percentile(flat, 99, axis=0)) / 2
    at = (np.arange(9) + 0.5) / 9 * 1.5 - 0.75
    ideal = height * (waist + (1 - waist) * (1 - np.abs(at) ** tip) ** (1 / tip))
    out = []
    for turn in np.arange(6) * np.pi / 6:
        x = (flat - middle) @ (np.cos(turn), np.sin(turn)) / (width / 2)
        tops = [np.percentile(anchors[near, 1], 99.5) if (near := np.abs(x - a) < 0.083).any() else 0.0 for a in at]
        out.append(np.clip(1 - np.array(tops) / ideal, 0, 1).max())
    return float(np.mean(out))


def measure(path, opaque=0.41, scale=1.0, outline=None):
    """A tree's measures: its height, its crown's width (the mean of two directions, its outermost hundredth left out) and the
    height it starts at (m), its wood's triangles, its leaves, the length of one and the share of its crown's body they hide
    from the side (`opaque`: a leaf layer's cover; `scale`: what a bush is enlarged by for it, whose cells are a tree's), its
    trunk's diameter at breast height and just under the crown (m), a bush's `notch` under its `outline`."""
    m = read(path)
    p = m["position"]
    used = np.unique(m["leaf"])
    crown = p[used]
    spans = [np.subtract(*np.percentile(crown[:, a], (99.2, 0.8))) for a in (0, 2)]
    anchors = np.unique(m["anchor"][used], axis=0)
    length = np.linalg.norm(p[used] - m["anchor"][used], axis=1)
    a, b, c = (p[m["leaf"][:, k]] * scale for k in range(3))
    hidden = np.mean([cover(a, b, c, look, opaque)[0] for look in ((0, 0, 1), (1, 0, 0))])
    foot = float(np.percentile(crown[:, 1], 0.6))
    trunk = girth(m, [0.3, 0.6, 0.9, 1.3] + list(np.arange(1.6, max(0.85 * foot, 1.7), 0.4)))
    return dict(breast=trunk[3], bole=trunk[-1], height=float(p[:, 1].max()), width=float(np.mean(spans)), foot=foot, wood=len(m["wood"]),
                leaves=len(anchors), leaf=float(np.percentile(length, 75)), bones=m["bones"], hidden=float(hidden),
                notch=notch(anchors, *outline) if outline else 0.0)
