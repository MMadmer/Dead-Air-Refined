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


def measure(path, opaque=0.41):
    """A tree's measures: its height, its crown's width (the mean of two directions, its outermost hundredth left out) and the
    height it starts at (m), its wood's triangles, its leaves, the length of one and the share of its crown's body they hide
    from the side (`opaque`: a leaf layer's cover)."""
    m = read(path)
    p = m["position"]
    used = np.unique(m["leaf"])
    crown = p[used]
    spans = [np.subtract(*np.percentile(crown[:, a], (99.2, 0.8))) for a in (0, 2)]
    anchors = np.unique(m["anchor"][used], axis=0)
    length = np.linalg.norm(p[used] - m["anchor"][used], axis=1)
    a, b, c = (p[m["leaf"][:, k]] for k in range(3))
    hidden = np.mean([cover(a, b, c, look, opaque)[0] for look in ((0, 0, 1), (1, 0, 0))])
    return dict(height=float(p[:, 1].max()), width=float(np.mean(spans)), foot=float(np.percentile(crown[:, 1], 0.6)), wood=len(m["wood"]),
                leaves=len(anchors), leaf=float(np.percentile(length, 75)), bones=m["bones"], hidden=float(hidden))
