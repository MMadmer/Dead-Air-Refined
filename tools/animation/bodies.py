"""Pictures of real bodies without the game: the models of the game (OGF) in any pose, drawn by a small rasterizer.

    from bodies import Model, Picture
    man = Model("stalker.ogf")
    shot = Picture(640, 360, eye, look, fov=62)
    shot.draw(man.skin({bone: (R, P)}), man.triangles, (180, 170, 150))
    shot.image().save("man.png")

The spaces are those of the engine: x right, y up, z ahead, rows are vectors (world = local @ parent)."""
import math
import os
import struct
import sys

import numpy as np
from numba import njit

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ogf_bones import parse_bones, read_chunks  # noqa: E402

# The links of a vertex: the bytes before its place, what the weights take, the size of the whole.
LINKS = {1: (0, 0, 60), 2: (4, 1, 64), 3: (6, 2, 70), 4: (8, 3, 76)}
OLD_LINKS = {0x12071980: 1, 0x240E3300: 2}


def mesh_of(chunks):
    raw, faces = chunks[3], chunks[4]
    kind, count = struct.unpack_from("<II", raw, 0)
    links = OLD_LINKS.get(kind, kind)
    before, weights, size = LINKS[links]
    rows = np.frombuffer(raw, np.uint8, count * size, 8).reshape(count, size)
    place = np.frombuffer(rows[:, before:before + 24].tobytes(), "<f4").reshape(count, 6).astype(np.float64)
    bones, share = np.zeros((count, 4), np.int64), np.zeros((count, 4))
    if links == 1:
        bones[:, 0] = np.frombuffer(rows[:, 56:60].tobytes(), "<u4")
        share[:, 0] = 1
    else:
        bones[:, :links] = np.frombuffer(rows[:, :2 * links].tobytes(), "<u2").reshape(count, links)
        w = np.frombuffer(rows[:, before + 48:before + 48 + 4 * weights].tobytes(), "<f4").reshape(count, weights)
        # Of two links the weight is that of the second bone, of more those of the first ones.
        if links == 2:
            share[:, 0], share[:, 1] = 1 - w[:, 0], w[:, 0]
        else:
            share[:, :weights] = w
            share[:, weights] = 1 - w.sum(1)
    (number,) = struct.unpack_from("<I", faces, 0)
    index = np.frombuffer(faces, "<u2", number, 4).astype(np.int64)
    if 6 in chunks:  # a progressive mesh: its finest window
        offset, triangles = struct.unpack_from("<IH", chunks[6], 20)
        index = index[offset:offset + triangles * 3]
    return place[:, :3], place[:, 3:], bones, share, index.reshape(-1, 3)


class Model:
    def __init__(self, path):
        self.bones = parse_bones(path)
        self.names = [b["name"] for b in self.bones]
        self.bind = {}
        for b in self.bones:
            if b["parent"]:
                R, P = self.bind[b["parent"]]
                self.bind[b["name"]] = (b["bind_R"] @ R, b["bind_T"] @ R + P)
            else:
                self.bind[b["name"]] = (b["bind_R"], b["bind_T"])
        with open(path, "rb") as file:
            top = read_chunks(file.read())
        parts = [read_chunks(part) for part in read_chunks(top[9]).values()] if 9 in top else [top]
        places, normals, bones, share, faces, self.part = [], [], [], [], [], []
        base = 0
        for number, part in enumerate(parts):
            if 3 not in part or 4 not in part:
                continue
            P, N, b, w, f = mesh_of(part)
            places.append(P), normals.append(N), bones.append(b), share.append(w), faces.append(f + base)
            self.part += [number] * len(f)
            base += len(P)
        self.places, self.normals = np.concatenate(places), np.concatenate(normals)
        self.links, self.share = np.concatenate(bones), np.concatenate(share)
        self.triangles, self.part = np.concatenate(faces), np.array(self.part)
        a, b, c = (self.places[self.triangles[:, i]] for i in range(3))
        self.winding = np.sign((np.cross(b - a, c - a) * self.normals[self.triangles[:, 0]]).sum())

    def skin(self, world):
        """world: {bone: (R, P)}; a bone that is not there goes with the one it hangs on."""
        turn, move = np.zeros((len(self.bones), 3, 3)), np.zeros((len(self.bones), 3))
        whole = {}
        for i, b in enumerate(self.bones):
            name = b["name"]
            if name in world:
                whole[name] = world[name]
            elif b["parent"]:
                R, P = whole[b["parent"]]
                whole[name] = (b["bind_R"] @ R, b["bind_T"] @ R + P)
            else:
                whole[name] = self.bind[name]
            R, P = whole[name]
            R0, P0 = self.bind[name]
            turn[i] = R0.T @ R
            move[i] = P - P0 @ turn[i]
        return skinned(self.places, self.links, self.share, turn, move)


@njit(cache=True, fastmath=True)
def skinned(places, links, share, turn, move):
    out = np.zeros_like(places)
    for v in range(len(places)):
        for k in range(4):
            w = share[v, k]
            if w == 0:
                continue
            b = links[v, k]
            for a in range(3):
                out[v, a] += w * (places[v, 0] * turn[b, 0, a] + places[v, 1] * turn[b, 1, a] + places[v, 2] * turn[b, 2, a]
                                  + move[b, a])
    return out


@njit(cache=True, fastmath=True)
def rasterize(points, faces, colours, light, focus, near, picture, depth):
    high, wide = depth.shape
    tri = np.zeros((4, 3))
    for f in range(len(faces)):
        a, b, c = points[faces[f, 0]], points[faces[f, 1]], points[faces[f, 2]]
        nx = (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1])
        ny = (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2])
        nz = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        size = math.sqrt(nx * nx + ny * ny + nz * nz)
        if size < 1e-12:
            continue
        lit = abs(nx * light[0] + ny * light[1] + nz * light[2]) / size
        shade = 0.28 + 0.72 * lit
        # What lies before the near plane is cut off.
        count = 0
        for i in range(3):
            p, q = points[faces[f, i]], points[faces[f, (i + 1) % 3]]
            if p[2] >= near:
                tri[count] = p
                count += 1
            if (p[2] >= near) != (q[2] >= near):
                s = (near - p[2]) / (q[2] - p[2])
                for k in range(3):
                    tri[count, k] = p[k] + (q[k] - p[k]) * s
                count += 1
        for last in range(2, count):
            x0, y0, z0 = wide / 2 + tri[0, 0] / tri[0, 2] * focus, high / 2 - tri[0, 1] / tri[0, 2] * focus, 1 / tri[0, 2]
            x1, y1, z1 = (wide / 2 + tri[last - 1, 0] / tri[last - 1, 2] * focus,
                          high / 2 - tri[last - 1, 1] / tri[last - 1, 2] * focus, 1 / tri[last - 1, 2])
            x2, y2, z2 = (wide / 2 + tri[last, 0] / tri[last, 2] * focus, high / 2 - tri[last, 1] / tri[last, 2] * focus,
                          1 / tri[last, 2])
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-9:
                continue
            left, right = max(int(min(x0, x1, x2)), 0), min(int(max(x0, x1, x2)) + 1, wide - 1)
            top, bottom = max(int(min(y0, y1, y2)), 0), min(int(max(y0, y1, y2)) + 1, high - 1)
            for y in range(top, bottom + 1):
                for x in range(left, right + 1):
                    px, py = x + 0.5, y + 0.5
                    w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) / area
                    w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) / area
                    w2 = 1 - w0 - w1
                    if w0 < 0 or w1 < 0 or w2 < 0:
                        continue
                    z = w0 * z0 + w1 * z1 + w2 * z2
                    if z > depth[y, x]:
                        depth[y, x] = z
                        for k in range(3):
                            picture[y, x, k] = min(colours[f, k] * shade, 255)


INSIDE = (255.0, 0.0, 0.0)


class Picture:
    def __init__(self, wide, high, eye, look, fov=62.0, ground=(74, 78, 74), sky=(150, 158, 166), scale=1):
        """`look` is the turn of the eye: rows right, up, ahead. `fov` is that of the height, degrees."""
        self.eye, self.look = np.asarray(eye, float), np.asarray(look, float)
        self.size, self.scale = (wide, high), scale
        wide, high = wide * scale, high * scale
        self.focus = high / 2 / math.tan(math.radians(fov) / 2)
        self.pixels, self.depth = np.zeros((high, wide, 3)), np.zeros((high, wide))
        ys, xs = np.mgrid[0:high, 0:wide]
        rays = np.stack([(xs + 0.5 - wide / 2) / self.focus, (high / 2 - ys - 0.5) / self.focus, np.ones_like(xs, float)], -1)
        rays = rays @ self.look
        falls = rays[..., 1] < -1e-4
        self.pixels[:] = sky
        way = np.where(falls, -self.eye[1] / np.where(falls, rays[..., 1], -1), 0)
        at = self.eye + rays * way[..., None]
        checks = (np.floor(at[..., 0] * 2) + np.floor(at[..., 2] * 2)) % 2
        self.pixels[falls] = (np.asarray(ground) * (0.9 + 0.2 * checks[..., None]))[falls]
        self.light = np.array([0.35, 0.75, -0.55]) / np.linalg.norm([0.35, 0.75, -0.55])

    def draw(self, places, triangles, colour, winding=0):
        """With `winding`, that of the mesh, what is seen from its inside is red: the game does not draw it, and there is a hole."""
        colours = np.broadcast_to(np.asarray(colour, float), (len(triangles), 3)).copy()
        if winding:
            a, b, c = (places[triangles[:, i]] for i in range(3))
            colours[(np.cross(b - a, c - a) * (self.eye - a)).sum(1) * winding < 0] = INSIDE
        rasterize((places - self.eye) @ self.look.T, triangles, colours, self.light, self.focus, 0.02, self.pixels, self.depth)

    def image(self):
        from PIL import Image

        shot = Image.fromarray(np.clip(self.pixels, 0, 255).astype(np.uint8))
        return shot if self.scale == 1 else shot.resize(self.size, Image.LANCZOS)


def looks(eye, at, up=(0.0, 1.0, 0.0)):
    """The turn of an eye that looks there."""
    k = np.asarray(at, float) - np.asarray(eye, float)
    k /= np.linalg.norm(k)
    i = np.cross(up, k)
    i /= np.linalg.norm(i)
    return np.stack([i, np.cross(k, i), k])
