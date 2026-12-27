#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
#
# A module that stands a field of dense rigid models on a level, for the measurement of what is drawn of them far away
# (docs/dead-air/CLUSTERS.md "Impostors"). Everything in it is made here; nothing of it belongs to the game.
#
#   python tools/qa/render/dense_scene.py <the rig's modules folder>/qa_dense --level l01_escape --at 10 30 -40
#
# --at is the middle of the field's near edge; the field runs along +z from it. A crate (a box with boards sunk into its
# faces) and a boulder (a ball with lumps) take turns, so that both kinds of an impostor are met.
import argparse
import math
import shutil
import struct
from pathlib import Path

import numpy as np

HEADER, TEXTURE, VERTICES, INDICES, CHILDREN, BONE_NAMES, IKDATA = 1, 2, 3, 4, 9, 13, 16
SKELETON_RIGID, SKELETON_PART = 10, 5
ONE_LINK = 0x12071980


def chunk(kind, data):
    return struct.pack("<II", kind, len(data)) + data


def text(value):
    return value.encode("cp1251") + b"\0"


def sheet(place, count):
    """A net of count x count squares: place(u, v) gives the points, whose front is where dP/dv x dP/du looks."""
    u, v = np.meshgrid(np.linspace(0, 1, count + 1), np.linspace(0, 1, count + 1))
    points = place(u, v)
    step = 1e-3
    du = place(u + step, v) - place(u - step, v)
    dv = place(u, v + step) - place(u, v - step)
    normal = np.cross(dv, du)
    at = np.arange((count + 1) ** 2).reshape(count + 1, count + 1)
    a, b, c, d = at[:-1, :-1], at[1:, :-1], at[1:, 1:], at[:-1, 1:]
    corners = np.stack([a, b, c, a, c, d], axis=-1).reshape(-1)
    unit = lambda x: x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1e-9)
    return [x.reshape(-1, x.shape[-1]) for x in (points, unit(normal), unit(du), unit(dv), np.stack([u, v], -1))], corners


def join(sheets):
    first, parts, corners = 0, [], []
    for arrays, own in sheets:
        parts.append(arrays)
        corners.append(own + first)
        first += len(arrays[0])
    return [np.concatenate(x) for x in zip(*parts)], np.concatenate(corners)


def crate(triangles):
    count = max(int(math.sqrt(triangles / 12)), 4)

    def face(axis, side):
        def place(u, v):
            x, y = u * 2 - 1, v * 2 - 1
            edge = np.maximum(abs(x), abs(y))
            board = np.where(edge < 0.8, 0.03 + 0.01 * np.cos(x * 5 * math.pi) ** 2, 0.0)
            out = [None] * 3
            out[axis] = side * (1 - board)
            out[(axis + 1) % 3], out[(axis + 2) % 3] = (y, x) if side > 0 else (x, y)
            return np.stack(out, axis=-1)
        return place

    return join([sheet(face(axis, side), count) for axis in range(3) for side in (1, -1)])


def boulder(triangles):
    def place(u, v):
        turn, height = u * 2 * math.pi, v * math.pi
        x, y, z = np.cos(turn) * np.sin(height), -np.cos(height), np.sin(turn) * np.sin(height)
        lumps = 0.86 + 0.08 * np.sin(5 * x + 3 * y) * np.cos(4 * z - y) + 0.03 * np.sin(17 * x) * np.sin(13 * y + 11 * z)
        return np.stack([x, y, z], axis=-1) * lumps[..., None]
    return join([sheet(place, max(int(math.sqrt(triangles / 2)), 8))])


def model(mesh, texture):
    (points, normal, tangent, binormal, uv), corners = mesh
    if len(points) > 65535:
        raise SystemExit(f"{len(points)} vertices, a mesh has 65535 at most: ask for fewer triangles")
    low, high = points.min(axis=0), points.max(axis=0)
    middle, half = (low + high) / 2, (high - low) / 2
    radius = float(np.linalg.norm(points - middle, axis=1).max())

    def header(kind):
        return chunk(HEADER, struct.pack("<BBH6f4f", 4, kind, 0, *low, *high, *middle, radius))

    vertices = np.zeros(len(points), dtype=[("frame", "<f4", 12), ("uv", "<f4", 2), ("bone", "<u4")])
    vertices["frame"] = np.concatenate([points, normal, tangent, binormal], axis=1)
    vertices["uv"] = uv
    part = (header(SKELETON_PART) + chunk(TEXTURE, text(texture) + text("models\\model")) +
            chunk(VERTICES, struct.pack("<II", ONE_LINK, len(points)) + vertices.tobytes()) +
            chunk(INDICES, struct.pack("<I", len(corners)) + corners.astype("<u2").tobytes()))

    box = struct.pack("<15f", 1, 0, 0, 0, 1, 0, 0, 0, 1, *middle, *half)
    shape = struct.pack("<HH", 1, 0) + box + struct.pack("<4f", *middle, radius) + struct.pack("<8f", *middle, 0, 1, 0, 1, 1)
    joint = struct.pack("<I", 0) + struct.pack("<4f", 0, 0, 1, 1) * 3 + struct.pack("<2fI3f", 1, 1, 0, 0, 0, 0)
    bone = (struct.pack("<I", 1) + text("default_object") + shape + joint + struct.pack("<6f", 0, 0, 0, 0, 0, 0) +
            struct.pack("<4f", 500, *middle))
    return (header(SKELETON_RIGID) + chunk(CHILDREN, chunk(0, part)) +
            chunk(BONE_NAMES, struct.pack("<I", 1) + text("root") + text("") + box) + chunk(IKDATA, bone))


def picture(side=256):
    """Tiles of eight colours with a dark seam: a card that is turned, mirrored or shifted shows at once."""
    y, x = np.mgrid[0:side, 0:side]
    tile = (x // 64 + y // 64 * 3) % 8
    colours = np.array([[60, 80, 150], [70, 130, 80], [150, 90, 60], [140, 140, 140], [50, 110, 160], [120, 70, 110],
                        [90, 90, 60], [60, 60, 60]], dtype=np.float32)
    image = colours[tile] * np.where((x % 64 < 4) | (y % 64 < 4), 0.35, 1.0)[..., None]
    levels = []
    while True:
        levels.append(np.concatenate([image, np.full(image.shape[:2] + (1,), 255.0)], axis=2).round().astype(np.uint8))
        if len(image) == 1:
            break
        image = (image[::2, ::2] + image[1::2, ::2] + image[::2, 1::2] + image[1::2, 1::2]) / 4
    head = struct.pack("<7I44x", 124, 0x2100F, side, side, side * 4, 0, len(levels))
    head += struct.pack("<8I", 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000) + struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    return b"DDS " + head + b"".join(level.tobytes() for level in levels)


def main():
    ask = argparse.ArgumentParser(description="A module with a field of dense rigid models.")
    ask.add_argument("folder", type=Path, help="the module's own folder; one this program made is made anew")
    ask.add_argument("--level", required=True)
    ask.add_argument("--at", type=float, nargs=3, required=True, metavar=("X", "Y", "Z"))
    ask.add_argument("--triangles", type=int, default=40000, help="of a model")
    ask.add_argument("--columns", type=int, default=40)
    ask.add_argument("--rows", type=int, default=50, help="columns x rows is 4096 at most")
    ask.add_argument("--apart", type=float, default=4.0, help="metres between two; a model is two metres wide")
    ask.add_argument("--opt-out", action="store_true", help="the user data of the models refuse the impostor")
    told = ask.parse_args()
    if told.columns * told.rows > 4096:
        ask.error("a level takes 4096 things of a module")

    mark = told.folder / "made_by_dense_scene"
    if told.folder.exists():
        if not mark.exists():
            ask.error(f"{told.folder} is not a folder of this program")
        shutil.rmtree(told.folder)
    meshes, textures = told.folder / "gamedata/meshes/qa_dense", told.folder / "gamedata/textures/qa_dense"
    things = told.folder / "levels" / told.level
    for folder in (meshes, textures, things):
        folder.mkdir(parents=True)
    mark.touch()
    (told.folder / "mod.ltx").write_text("[module]\nid      = qa_dense\nname    = Dense models (QA)\nversion = 1.0.0\n"
                                         "api     = 1\nmode    = *\ntarget  = any\n", encoding="cp1251")
    (textures / "tiles.dds").write_bytes(picture())
    for name, make in (("crate", crate), ("boulder", boulder)):
        mesh = make(told.triangles)
        data = model(mesh, "qa_dense\\tiles")
        if told.opt_out:
            data += chunk(17, b"[lod]\r\nimpostor = off\r\n")
        (meshes / f"{name}.ogf").write_bytes(data)
        print(f"{name}: {len(mesh[1]) // 3} triangles, {len(mesh[0][0])} vertices")

    x0, y0, z0 = told.at
    blocks = ["[things]\nversion = 1\n"]
    for row in range(told.rows):
        for column in range(told.columns):
            kind = ("crate", "boulder")[(row + column) % 2]
            place = (x0 + (column - (told.columns - 1) / 2) * told.apart, y0, z0 + row * told.apart)
            turn = (row * 7 + column * 13) % 16 * math.pi / 8
            blocks.append(f"[model:{kind}_{row}_{column}]\nvisual = qa_dense\\{kind}\n"
                          f"position = {place[0]:.3f}, {place[1]:.3f}, {place[2]:.3f}\nrotation = {turn:.4f}, 0, 0\n")
    (things / "overlay.things").write_text("\n".join(blocks), encoding="cp1251")
    print(f"{told.columns * told.rows} models on {told.level}")


if __name__ == "__main__":
    main()
