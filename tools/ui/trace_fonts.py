# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Traces the bitmap fonts of the game into outlines the engine draws at any size.

    python tools/ui/trace_fonts.py <folder of ui_font_*.dds and .ini>

A face is traced from the largest atlas of its drawing. The shape of a letter is the one of the least outline whose
picture is the atlas' (a convex problem, solved on a grid several times finer), and its contour becomes lines and
quadratic curves. Two things are written:

  gamedata/fonts/<face>.ttf        the outlines: an em is a line of the atlas they come from
  gamedata/configs/dead_air_x64_fonts.ltx   which atlases a face stands for, how large and where its baseline lies
"""
import argparse
import math
import re
import struct
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numba
import numpy as np
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen
from PIL import Image
from scipy.optimize import least_squares, minimize

GAMEDATA = Path(__file__).resolve().parents[2] / "packaging/dead-air-x64/compatibility/gamedata"
UNITS = 2048
OUTLINE = 0.004  # what a unit of outline weighs against the picture

# face: how its atlases were drawn; the atlases it is traced from, the first one that has a character gives it; the
# atlases it stands for. The page of an atlas is in its name.
#   rows  - one line of samples through the middle of each row of pixels, filtered across: ClearType
#   boxes - the share of each pixel's area
LANGUAGES = ("", "_cent", "_west")
FACES = {
    "letterica": ("rows", ["ui_font_letter_25_1600"], ["ui_font_letter_16_1600", "ui_font_letter_18_1600"]),
    "letterica_bold": ("boxes", ["ui_font_letter_25_1024"], ["ui_font_letter_18_1024"]),
    "graffiti": ("rows", [f"ui_font_graff_50_1600{language}" for language in LANGUAGES],
        [f"ui_font_graff_{size}_1600{language}" for size in (19, 22, 32, 50) for language in LANGUAGES]),
    "console": ("boxes", ["ui_font_console_02"], ["ui_font_console_02"]),
    "arial": ("rows", ["ui_font_arial_21_1600", "ui_font_arial_21_1600_west", "ui_font_letter_18_1600_cent"],
        ["ui_font_arial_14_1600", "ui_font_hud_02"] + [f"ui_font_{name}{language}" for language in LANGUAGES[1:]
            for name in ("arial_14_1600", "letter_16_1600", "letter_18_1600", "letter_18_1024")]),
}
CONFIG_HEAD = """; Written by tools/ui/trace_fonts.py.
;
; The bitmap fonts whose letters the engine has as outlines (gamedata\\fonts\\<face>.ttf). A texel of an atlas is a pixel of a
; screen of 1080 lines; on any other the text is drawn from the outlines, as large as the screen asks.
;
; atlas = face, the size of its em and the line its letters stand on (pixels of the atlas), the checksum of its picture:
; an atlas whose picture a mod replaces is drawn as the mod made it.
;
; [any_letter] is the face with the most letters: a language that is in UTF-8 takes from it those another face lacks.
[any_letter]
face = arial

[font_faces]
"""
# The letters of this atlas are capitals throughout.
CAPITALS = {"ui_font_arial_14_1600": "arial_capitals"}


def page_of(name):
    return "cp1250" if name.endswith("_cent") else "cp1252" if name.endswith("_west") else "cp1251"


class Atlas:
    def __init__(self, folder: Path, name: str):
        self.name, self.page = name, page_of(name)
        ini, dds = (folder / f"{name}.ini").read_bytes(), (folder / f"{name}.dds").read_bytes()
        self.crc = zlib.crc32(dds)
        text = ini.decode("latin1")
        self.height = int(re.search(r"height\s*=\s*(\d+)", text)[1])
        self.cells = {int(code): tuple(map(int, rest.replace(" ", "").split(",")[:3]))
            for code, rest in re.findall(r"^(\d{3})\s*=\s*([\d, ]+)", text, re.M)}
        if "char widths" in text.lower():  # sixteen square cells in a row
            self.cells = {int(code): (int(code) % 16 * self.height, int(code) // 16 * self.height,
                    int(code) % 16 * self.height + int(width))
                for code, width in re.findall(r"^(\d+)\s*=\s*(\d+)", text, re.M)}
        height, width = struct.unpack_from("<II", dds, 12)
        if struct.unpack_from("<I", dds, 80)[0] == 2:  # alpha alone
            alpha = np.frombuffer(dds, np.uint8, width * height, 128).reshape(height, width)
        else:
            alpha = np.asarray(Image.open(folder / f"{name}.dds").convert("RGBA").getchannel("A"))
        self.alpha = alpha.astype(float) / 255

    def characters(self):
        """The cells that hold something of their own, by character."""
        blank = self.cells.get(127)
        for code in range(32, 256):
            cell = self.cells.get(code)
            if cell and cell[2] > cell[0] and not (cell == blank and code > 126):
                try:
                    yield bytes([code]).decode(self.page), code
                except UnicodeDecodeError:
                    pass

    def picture(self, code):
        x1, y1, x2 = self.cells[code]
        return self.alpha[y1:y1 + self.height, x1:x2]


# --- the shape behind a picture -------------------------------------------------------------------------------------

@numba.njit(cache=True, fastmath=True)
def solve(picture, across, fine, middle, box, outline, rounds):
    height, width = picture.shape
    rows, columns = height * fine, across.shape[1]
    shape = np.empty((rows, columns), np.float32)
    for y in range(rows):
        for x in range(columns):
            shape[y, x] = picture[y // fine, min(x // fine, width - 1)]
    ahead = shape.copy()
    dual_x, dual_y = np.zeros_like(shape), np.zeros_like(shape)
    of_middle, of_box = np.zeros_like(picture), np.zeros_like(picture)
    line_middle, line_box = np.empty(columns, np.float32), np.empty(columns, np.float32)
    low, high = fine // 2 - 1, fine // 2 + 1
    step, dual_step = np.float32(1.9), np.float32(0.055)
    first, last = np.zeros(width, np.int64), np.zeros(width, np.int64)
    for i in range(width):
        used = np.nonzero(across[i])[0]
        first[i], last[i] = used[0], used[-1] + 1
    for _ in range(rounds):
        for y in range(rows):
            for x in range(columns):
                a = dual_x[y, x] + dual_step * (ahead[y, x + 1] - ahead[y, x]) if x + 1 < columns else np.float32(0)
                b = dual_y[y, x] + dual_step * (ahead[y + 1, x] - ahead[y, x]) if y + 1 < rows else np.float32(0)
                over = math.sqrt(a * a + b * b) / outline
                if over > 1:
                    a, b = a / over, b / over
                dual_x[y, x], dual_y[y, x] = a, b
        for r in range(height):
            line_middle[:] = 0
            line_box[:] = 0
            for y in range(fine):
                inner = low <= y < high
                for x in range(columns):
                    value = ahead[r * fine + y, x]
                    line_box[x] += value
                    if inner:
                        line_middle[x] += value
            for i in range(width):
                m, b = np.float32(0), np.float32(0)
                for x in range(first[i], last[i]):
                    m += line_middle[x] * across[i, x]
                    b += line_box[x] * across[i, x]
                of_middle[r, i] = (of_middle[r, i] + dual_step * middle * (m / 2 - picture[r, i])) / (1 + dual_step)
                of_box[r, i] = (of_box[r, i] + dual_step * box * (b / fine - picture[r, i])) / (1 + dual_step)
            line_middle[:] = 0
            line_box[:] = 0
            for i in range(width):
                for x in range(first[i], last[i]):
                    line_middle[x] += of_middle[r, i] * across[i, x] * middle / 2
                    line_box[x] += of_box[r, i] * across[i, x] * box / fine
            for y in range(fine):
                at = r * fine + y
                inner = low <= y < high
                for x in range(columns):
                    pull = line_box[x] + (line_middle[x] if inner else np.float32(0))
                    pull -= dual_x[at, x] - (dual_x[at, x - 1] if x else np.float32(0))
                    pull -= dual_y[at, x] - (dual_y[at - 1, x] if at else np.float32(0))
                    moved = min(max(shape[at, x] - step * pull, np.float32(0)), np.float32(1))
                    ahead[at, x] = 2 * moved - shape[at, x]
                    shape[at, x] = moved
    return shape


def reconstruct(picture, kind, fine):
    """The share of the shape in every cell of a grid `fine` times finer: total variation against the atlas' own way
    of drawing, by the primal-dual method."""
    width = picture.shape[1]
    blur = 0.8 if kind == "rows" else 0.0
    at = (np.arange(width * fine) + 0.5) / fine
    far, near = (1 + blur) / 2, abs(1 - blur) / 2
    across = np.stack([np.clip((far - abs(at - i - 0.5)) / (far - near if blur else 1e-6), 0, 1) for i in range(width)])
    middle, box = (0.92, 0.39) if kind == "rows" else (0.0, 1.0)
    return solve(picture.astype(np.float32), (across / fine).astype(np.float32), fine, np.float32(middle),
        np.float32(box), np.float32(OUTLINE), 3000).astype(float)


def contours(shape, fine):
    """The closed lines of the half, in pixels of the atlas; the shape lies on their right."""
    grid = np.pad(shape, 1) - 0.5
    grid[grid == 0] = 1e-9
    following, rows, columns = {}, *grid.shape
    inside = grid > 0
    mixed = (inside[:-1, :-1].astype(int) + inside[1:, :-1] + inside[:-1, 1:] + inside[1:, 1:]) % 4
    for y, x in zip(*np.nonzero(mixed)):
        corners = [(y, x), (y, x + 1), (y + 1, x + 1), (y + 1, x)]
        cut = []
        for i in range(4):
            a, b = corners[i], corners[(i + 1) % 4]
            if inside[a] != inside[b]:
                cut.append((bool(inside[a]), (min(a, b), max(a, b))))
        ends = [edge for leaves, edge in cut if leaves]
        starts = [edge for leaves, edge in cut if not leaves]
        if len(cut) == 4 and (grid[corners[0]] + grid[corners[1]] + grid[corners[2]] + grid[corners[3]] > 0) == inside[corners[0]]:
            starts.reverse()
        for a, b in zip(ends, starts):
            following[a] = b

    def point(edge):
        (y0, x0), (y1, x1) = edge
        t = grid[y0, x0] / (grid[y0, x0] - grid[y1, x1])
        return ((x0 + t * (x1 - x0) - 0.5) / fine, (y0 + t * (y1 - y0) - 0.5) / fine)

    lines = []
    while following:
        first, at = next(iter(following.items()))
        line = [point(first)]
        del following[first]
        while at != first:
            line.append(point(at))
            at = following.pop(at)
        lines.append(np.array(line))
    return lines


# --- a contour as lines and curves ----------------------------------------------------------------------------------

def area(points):
    x, y = points[:, 0], points[:, 1]
    return 0.5 * float(np.dot(x, np.roll(y, -1)) - np.dot(np.roll(x, -1), y))


def resample(line, step):
    closed = np.vstack([line, line[:1]])
    along = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(closed, axis=0).T))])
    count = max(12, int(round(along[-1] / step)))
    at = np.arange(count) * along[-1] / count
    return np.stack([np.interp(at, along, closed[:, 0]), np.interp(at, along, closed[:, 1])], 1), along[-1] / count


def crossing(a, da, b, db):
    det = da[0] * db[1] - da[1] * db[0]
    if abs(det) < 1e-6:
        return None
    t = ((b[0] - a[0]) * db[1] - (b[1] - a[1]) * db[0]) / det
    return a + t * da


def direction(points):
    middle = points.mean(0)
    _, _, axes = np.linalg.svd(points - middle)
    axis = axes[0]
    return middle, axis if np.dot(axis, points[-1] - points[0]) >= 0 else -axis


def find_corners(points, step, arm, sharp):
    count = len(points)
    reach = max(2, int(round(arm / step)))
    if count < 4 * reach:
        reach = max(1, count // 8)
    before, after = points - np.roll(points, reach, 0), np.roll(points, -reach, 0) - points
    turn = np.degrees(np.arctan2(before[:, 0] * after[:, 1] - before[:, 1] * after[:, 0], (before * after).sum(1)))
    found, taken = [], np.zeros(count, bool)
    skip = max(1, int(round(0.3 * reach)))
    for i in np.argsort(-abs(turn)):
        if abs(turn[i]) < sharp:
            break
        if taken[i]:
            continue
        pa, da = direction(points[np.arange(i - skip - reach, i - skip + 1) % count])
        pb, db = direction(points[np.arange(i + skip, i + skip + reach + 1) % count])
        met = crossing(pa, da, pb, db)
        if met is None or np.hypot(*(met - points[i])) > 0.8 * arm:
            met = points[i]
        found.append((int(i), met))
        taken[np.arange(i - reach, i + reach + 1) % count] = True
    return sorted(found, key=lambda item: item[0])


def smooth(points, reach, closed):
    """The steps the rows of pixels leave on a slanted line are evened out; the ends stay."""
    size = int(3 * reach) + 1
    weights = np.exp(-0.5 * (np.arange(-size, size + 1) / reach) ** 2)
    weights /= weights.sum()
    if closed:
        around = points[np.arange(-size, len(points) + size) % len(points)]
    else:
        around = np.vstack([2 * points[0] - points[np.minimum(np.arange(size, 0, -1), len(points) - 1)], points,
            2 * points[-1] - points[np.maximum(len(points) - 1 - np.arange(1, size + 1), 0)]])
    return np.stack([np.convolve(around[:, axis], weights, "valid") for axis in (0, 1)], 1)


def simplify(points, tolerance):
    keep = {0, len(points) - 1}
    stack = [(0, len(points) - 1)]
    while stack:
        a, b = stack.pop()
        if b - a < 2:
            continue
        chord = points[b] - points[a]
        length = np.hypot(*chord)
        rest = points[a + 1:b] - points[a]
        off = abs(rest[:, 0] * chord[1] - rest[:, 1] * chord[0]) / length if length > 1e-9 else np.hypot(*rest.T)
        far = int(off.argmax())
        if off[far] > tolerance:
            keep.add(a + 1 + far)
            stack += [(a, a + 1 + far), (a + 1 + far, b)]
    return sorted(keep)


@numba.njit(cache=True)
def handles(vertices, corner):
    """Where the curve that rounds each smooth corner of a polygon begins and ends."""
    count = len(vertices)
    out = np.empty((count, 2, 2))
    for i in range(count):
        j, k = (i - 1) % count, (i + 1) % count
        back, ahead = vertices[j] - vertices[i], vertices[k] - vertices[i]
        one, two = max(math.hypot(back[0], back[1]), 1e-9), max(math.hypot(ahead[0], ahead[1]), 1e-9)
        room_one, room_two = one * (1.0 if corner[j] else 0.5), two * (1.0 if corner[k] else 0.5)
        out[i, 0] = vertices[i] + back * (min(room_one, 2 * room_two) / one)
        out[i, 1] = vertices[i] + ahead * (min(room_two, 2 * room_one) / two)
    return out


def curves(vertices, corner):
    """What TrueType draws of the polygon: (point, on the curve)."""
    ends = handles(vertices, np.asarray(corner))
    out = []
    for i in range(len(vertices)):
        out += [(vertices[i], True)] if corner[i] else [(ends[i, 0], True), (vertices[i], False), (ends[i, 1], True)]
    clean = []
    for item in out:
        if not (clean and item[1] and clean[-1][1] and np.hypot(*(item[0] - clean[-1][0])) < 1e-6):
            clean.append(item)
    if len(clean) > 1 and clean[0][1] and clean[-1][1] and np.hypot(*(clean[0][0] - clean[-1][0])) < 1e-6:
        clean.pop()
    return clean


def flatten(outline, parts=6):
    points, count = [], len(outline)
    for i, (at, on) in enumerate(outline):
        if on:
            points.append(at)
            continue
        a, b = outline[i - 1][0], outline[(i + 1) % count][0]
        for t in np.arange(1, parts) / parts:
            points.append((1 - t) ** 2 * a + 2 * t * (1 - t) * at + t * t * b)
    return np.array(points)


@numba.njit(cache=True)
def distances(points, vertices, corner):
    """From the points to the rounded polygon."""
    ends = handles(vertices, corner)
    parts = 5
    line = np.empty((len(vertices) * (parts + 1), 2))
    count = 0
    for i in range(len(vertices)):
        if corner[i]:
            line[count] = vertices[i]
            count += 1
            continue
        for p in range(parts + 1):
            t = p / parts
            line[count] = (1 - t) ** 2 * ends[i, 0] + 2 * t * (1 - t) * vertices[i] + t * t * ends[i, 1]
            count += 1
    out = np.empty(len(points))
    for n in range(len(points)):
        best, side = 1e30, 0.0
        for i in range(count):
            a, b = line[i], line[(i + 1) % count]
            dx, dy = b[0] - a[0], b[1] - a[1]
            rx, ry = points[n, 0] - a[0], points[n, 1] - a[1]
            t = min(max((rx * dx + ry * dy) / max(dx * dx + dy * dy, 1e-12), 0.0), 1.0)
            off = (rx - t * dx) ** 2 + (ry - t * dy) ** 2
            if off < best:
                best, side = off, dx * ry - dy * rx
        out[n] = math.sqrt(best) if side >= 0 else -math.sqrt(best)
    return out


def fit(line, scale):
    """A polygon whose corners are sharp or rounded, within a fraction of a pixel of the contour. `scale`: pixels of
    the atlas in a line of 38, for which the lengths below are."""
    points, step = resample(line, 0.12 * scale)
    corners = find_corners(points, step, 0.9 * scale, 42)
    count = len(points)
    reach = 0.7 * scale / step
    if not corners:
        points = smooth(points, reach, True)
    source = points
    best = None
    for tolerance in (0.30, 0.18, 0.11, 0.07):
        vertices, sharp = [], []
        if corners:
            points = source.copy()
            for (i, at), (j, _) in zip(corners, corners[1:] + [(corners[0][0] + count, None)]):
                span = source[np.arange(i, j + 1) % count].copy()
                span[0], span[-1] = at, next(c[1] for c in corners if c[0] == j % count)
                span = smooth(span, reach, False)
                points[np.arange(i, j) % count] = span[:-1]
                vertices.append(at)
                sharp.append(True)
                for k in simplify(span, tolerance * scale)[1:-1]:
                    vertices.append(span[k])
                    sharp.append(False)
        else:
            half = int(np.hypot(*(points - points[0]).T).argmax())
            for part in (points[:half + 1], np.vstack([points[half:], points[:1]])):
                for k in simplify(part, tolerance * scale)[:-1]:
                    vertices.append(part[k])
                    sharp.append(False)
        if len(vertices) < 3:
            continue
        start, sharp = np.array(vertices).ravel(), np.array(sharp)

        def error(moved, start=start, sharp=sharp):
            return np.concatenate([distances(points, moved.reshape(-1, 2), sharp), 0.1 * (moved - start)])

        moved = least_squares(error, start, method="trf", max_nfev=10, diff_step=1e-5).x.reshape(-1, 2)
        best = moved, sharp
        if np.quantile(abs(distances(points, moved, sharp)), 0.97) < 0.12 * scale:
            break
    return straighten(square_ends(best, scale), scale) if best else None


def square_ends(polygon, scale):
    """The least outline rounds the end of a stroke: an arc between two corners that lie as near as a stroke is wide
    is a straight end through its top."""
    vertices, sharp = [v for v in polygon[0]], list(polygon[1])
    at = 0
    while at < len(vertices) and len(vertices) > 4:
        count = len(vertices)
        ahead = 1
        while ahead < count and not sharp[(at + ahead) % count]:
            ahead += 1
        inner = [(at + i) % count for i in range(1, ahead)]
        a, b = vertices[at], vertices[(at + ahead) % count]
        chord = b - a
        length = np.hypot(*chord)
        if sharp[at] and 1 <= len(inner) <= 3 and ahead < count - 1 and 0.8 * scale < length < 4.5 * scale:
            normal = np.array([chord[1], -chord[0]]) / length
            offs = [float(np.dot(vertices[i] - a, normal)) for i in inner]
            top = max(offs) * (0.5 if len(inner) == 1 else 0.8)
            before, after = vertices[at - 1], vertices[(at + ahead + 1) % count]
            one, two = crossing(a + normal * top, chord, a, a - before), crossing(a + normal * top, chord, b, b - after)
            if (min(offs) > -0.05 * scale and top < 0.6 * scale and one is not None and two is not None and
                    max(np.hypot(*(one - a)), np.hypot(*(two - b))) < 0.8 * scale):
                vertices[at], vertices[(at + ahead) % count] = one, two
                for i in sorted(inner, reverse=True):
                    del vertices[i], sharp[i]
                    at -= i < at
        at += 1
    return np.array(vertices), sharp


def straighten(polygon, scale):
    """Edges that are nearly upright or level are so."""
    vertices, sharp = polygon[0].copy(), polygon[1]
    for i in range(len(vertices)):
        j = (i + 1) % len(vertices)
        d = abs(vertices[j] - vertices[i])
        for axis in (0, 1):
            if d[1 - axis] > 1.8 * scale and d[axis] < 0.045 * d[1 - axis] + 0.05 * scale:
                vertices[i, axis] = vertices[j, axis] = (vertices[i, axis] + vertices[j, axis]) / 2
    return vertices, sharp


def trace(job):
    picture, kind, height = job
    fine = 8 if height < 50 else 4
    scale = height / 38
    pad = 2
    shape = reconstruct(np.pad(picture, pad), kind, fine)
    glyph = []
    for line in contours(shape, fine):
        if abs(area(line)) < 0.4 * scale * scale:
            continue
        polygon = fit(line - pad, scale)
        if polygon:
            glyph.append(curves(*polygon))
    return glyph


# --- the files ------------------------------------------------------------------------------------------------------

def render(outlines, size, baseline, width, height, source_height, source_baseline, shift):
    """The share of every pixel's area the outlines cover, drawn `size` pixels a line."""
    fine = 8
    canvas = Image.new("L", (width * fine, height * fine))
    from PIL import ImageChops, ImageDraw
    total = np.zeros((height * fine, width * fine), int)
    k = size / source_height
    for outline in outlines:
        points = flatten(outline) * k
        points[:, 0] += shift
        points[:, 1] += baseline - source_baseline * k
        layer = canvas.copy()
        ImageDraw.Draw(layer).polygon([tuple(p * fine - 0.5) for p in points], fill=1)
        total += np.asarray(layer, int) * (1 if area(points) > 0 else -1)
    return (total != 0).reshape(height, fine, width, fine).mean((1, 3))


def measure(glyphs, height, baseline, atlas, capitals=False):
    """The size and the baseline that make the outlines' picture the atlas' own, and how far it stays from it: the
    root of the mean square over the letters' pixels."""
    codes = dict(atlas.characters())
    letters = []
    for letter in "HEOnesapd24ПИжа":
        character = letter.upper() if capitals else letter
        if letter in codes and character in glyphs:
            letters.append((glyphs[character], atlas.picture(codes[letter])))

    def error(value):
        size, base = value
        total = 0.0
        for (outlines, width), picture in letters:
            shift = (picture.shape[1] - width * size / height) / 2
            total += float(((render(outlines, size, base, picture.shape[1], atlas.height, height, baseline, shift) -
                picture) ** 2).sum())
        return math.sqrt(total / sum(picture.size for _, picture in letters))

    k = atlas.height / height
    best = min((error((atlas.height * s, baseline * k + b)), s, b) for s in np.linspace(0.85, 1.15, 13)
        for b in np.linspace(-1.5, 1.5, 13))
    start = (atlas.height * best[1], baseline * k + best[2])
    found = minimize(error, start, method="Nelder-Mead", options={"initial_simplex": [start, (start[0] * 1.01, start[1]),
        (start[0], start[1] + 0.2)], "xatol": 0.01, "fatol": 1e-5, "maxiter": 60})
    return found.x[0], found.x[1], found.fun


def build(path: Path, name, glyphs, height, baseline):
    k = UNITS / height
    order, cmap, tables, metrics = [".notdef"], {}, {}, {}
    pen = TTGlyphPen(None)
    tables[".notdef"], metrics[".notdef"] = pen.glyph(), (UNITS // 2, 0)
    for character, (outlines, width) in sorted(glyphs.items()):
        glyph = f"uni{ord(character):04X}"
        order.append(glyph)
        cmap[ord(character)] = glyph
        pen = TTGlyphPen(None)
        for outline in outlines:
            points = [((round(x * k), round((baseline - y) * k)), on) for (x, y), on in outline]
            while not points[0][1]:
                points = points[1:] + points[:1]
            pen.moveTo(points[0][0])
            count = len(points)
            i = 1
            while i <= count:
                at, on = points[i % count]
                if on:
                    if i < count:
                        pen.lineTo(at)
                    i += 1
                else:
                    pen.qCurveTo(at, points[(i + 1) % count][0])
                    i += 2
            pen.closePath()
        tables[glyph] = pen.glyph()
        metrics[glyph] = (round(width * k), 0)
    font = FontBuilder(UNITS, isTTF=True)
    font.setupGlyphOrder(order)
    font.setupCharacterMap(cmap)
    font.setupGlyf(tables)
    for glyph, table in tables.items():
        metrics[glyph] = (metrics[glyph][0], getattr(table, "xMin", 0) or 0)
    font.setupHorizontalMetrics(metrics)
    font.setupHorizontalHeader(ascent=round(baseline * k), descent=round((baseline - height) * k))
    font.setupNameTable({"familyName": f"Grizzly {name}", "styleName": "Regular"})
    font.setupOS2(sTypoAscender=round(baseline * k), sTypoDescender=round((baseline - height) * k))
    font.setupPost(keepGlyphNames=False)
    font.font["head"].created = font.font["head"].modified = 0  # the same input, the same bytes
    font.font.recalcTimestamp = False
    path.parent.mkdir(parents=True, exist_ok=True)
    font.save(path)


def measured(job):
    name, atlas, glyphs, height, baseline, capitals = job
    return name, atlas, measure(glyphs, height, baseline, atlas, capitals)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("atlases", type=Path)
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--only", nargs="+", choices=FACES, default=list(FACES), help="these faces; the others stay as they are")
    args = parser.parse_args()

    jobs = []
    with ProcessPoolExecutor(args.jobs) as pool:
        for name in args.only:
            kind, sources, stands_for = FACES[name]
            glyphs, height, baseline = {}, 0, 0
            for source in (Atlas(args.atlases, source) for source in sources):
                wanted = {character: source.picture(code) for character, code in source.characters()
                    if character not in glyphs}
                size, base = source.height, 0
                if glyphs:
                    size, base, _ = measure(glyphs, height, baseline, source)
                traced = pool.map(trace, [(picture, kind, source.height) for picture in wanted.values()], chunksize=4)
                k = height / size if glyphs else 1
                for (character, picture), outlines in zip(wanted.items(), traced):
                    moved = [[(at * k + (0, baseline - base * k if height else 0), on) for at, on in outline]
                        for outline in outlines]
                    glyphs[character] = moved, picture.shape[1] * k
                if not height:
                    height = source.height
                    baseline = float(np.median([max(at[1] for at, _ in glyphs[c][0][0]) for c in "HEFILT"]))
            faces = {name: glyphs}
            for atlas in stands_for:
                if atlas in CAPITALS:
                    faces[CAPITALS[atlas]] = {character: glyphs.get(character.upper(), glyph)
                        if len(character.upper()) == 1 else glyph for character, glyph in glyphs.items()}
                jobs.append((CAPITALS.get(atlas, name), Atlas(args.atlases, atlas), glyphs, height, baseline,
                    atlas in CAPITALS))
            for face, its in faces.items():
                build(GAMEDATA / "fonts" / f"{face}.ttf", face, its, height, baseline)
                print(f"{face}: {len(its)} glyphs, baseline {baseline:.2f} of {height}", flush=True)
        found = sorted(pool.map(measured, jobs), key=lambda item: item[1].name)

    config = GAMEDATA / "configs/dead_air_x64_fonts.ltx"
    lines = {}
    if set(args.only) != set(FACES):
        lines = {line.split()[0]: line + "\n" for line in config.read_text("ascii").splitlines() if " = " in line and line[0] != ";"}
    for face, atlas, (size, base, off) in found:
        print(f"  {atlas.name} ({atlas.height}): {face}, size {size:.2f}, baseline {base:.2f}, off {off:.3f}")
        lines[atlas.name] = f"{atlas.name:<31} = {face}, {size:.2f}, {base:.2f}, {atlas.crc:08x}\n"
    config.write_text(CONFIG_HEAD + "".join(line for _, line in sorted(lines.items())), "ascii", newline="\r\n")


if __name__ == "__main__":
    main()
