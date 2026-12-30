# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The new trees' leaf and needle layers (docs: tools/shrubs/textures/README_leaf.md, the channels) and each
species' physically based master set (docs/dead-air/TEXTURE_MAPS.md).

    python -I leaf_layers.py <work dir> [--only pin_syl,que_rob] [--no-ktx] [--jobs N] [--force]
    python -I leaf_layers.py <work dir> --components <atlas.png> [--min 4000]

<work dir> is WORK/textures/leaf. The sources are leaf_species.py's; the species, their leaf kind and their real
sizes tools/shrubs/textures/tree_leaf_botany.py's. The species are made side by side, each in a process of its own
(--jobs: by the cores and the free memory), and a species is made again only when what it is made of changed - the
code that makes it (code_digest.py), its table, its colour, its source pictures - or a file of it is missing
(<work dir>/cache/<sid>.json; --force makes every species).

An element is one object of a source - a leaf, a leaflet, a needle or a pair of needles - turned along its midrib
and stretched over the square: the petiole's end at v 0.016, the tip at 0.984, the breadth over u 0.03..0.97 about
the blade's middle line. Its real size: the species' mean blade length (tree_leaf_botany.py)
times the element's size among the elements of its source, within the species' range.

The layers: a simple leaf is an element (<sid>_a, _b, ...); a compound leaf's leaflets are elements (<sid>_leaflet,
_leaflet_b, ...) and its whole leaves (<sid>_a, _b) are composed of them along the rachis, or fanned from the petiole's
tip for a palmate one (tree_leaf_botany.py's COMPOUND and PALMATE); a conifer's tufts (<sid>_a, _b) are its needles
composed round a stretch of shoot. A composition is made of the elements' maps (luminance, veins, transmission, coverage, relief, gloss, underside, colour), and its normals are made
from the composed relief.

Writes into <work dir>:
- layers/<name>_d.png, <name>_n.png (512 x 512, the engine's layer: README_leaf.md's channels);
- layers.json (per layer: species, kind, aspect, real length and width, box_mm, cover; per species its layers by
  kind) and sources.json (every source with its licence);
- pbr/<sid>/<sid>_leaf.png (base colour, A coverage), _leaf_n.png, _leaf_rma.png, _leaf_t.png: the species' layers
  in one atlas (1024 px cells; atlas.json), and the same as KTX2 (tools/graphics/ktx2.py);
- build/<name>_ref.png, _ref_under.png: the source's own upper side and underside over the element's square, and
  build/<sid>_under.png, the master set's base colour as the underside shows it (the review sheets').
"""
import argparse
import concurrent.futures
import hashlib
import json
import math
import os
import subprocess
import sys
import zlib

import numpy as np
from PIL import Image
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', 'shrubs', 'textures'))
import code_digest as CD  # noqa: E402
import leaf_species as LS  # noqa: E402

KTX2 = os.path.join(HERE, '..', '..', 'graphics', 'ktx2.py')
COLOURS = os.path.join(HERE, '..', 'data', 'tree_photo_colours.json')
SIZE = 512
S2 = SIZE * 2
V0, V1, U0, U1 = 0.016, 0.984, 0.03, 0.97
UNDER = 1.18
SLOPE = 0.13
FIELDS = ('lum', 'vein', 'trans', 'h', 'gloss', 'under')
Image.MAX_IMAGE_PIXELS = None


def luminance(rgb):
    return rgb[..., 0] * 0.2126 + rgb[..., 1] * 0.7152 + rgb[..., 2] * 0.0722


def srgb_to_lin(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def lin_to_srgb(c):
    c = np.clip(c, 0.0, 1.0)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def hexlin(h):
    h = h.lstrip('#')
    return srgb_to_lin(np.array([int(h[k:k + 2], 16) / 255.0 for k in (0, 2, 4)]))


def save_png(img, path, mode='RGBA'):
    tmp = path + '.tmp.png'
    Image.fromarray(img, mode).save(tmp, compress_level=1)
    os.replace(tmp, path)


def save_json(doc, path):
    with open(path + '.tmp', 'w', newline='\n', encoding='utf-8') as f:
        f.write(json.dumps(doc, indent=1, ensure_ascii=False) + '\n')
    os.replace(path + '.tmp', path)


def to8(x):
    return np.clip(np.round(x * 255.0), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------------------------------------------------
# Sources: a picture (RGBA, the object covered) with its underside and relief where it has them.

_cache = {}


def load(path, mode='RGBA'):
    key = (path, mode)
    if key not in _cache:
        _cache[key] = np.asarray(Image.open(path).convert(mode))
    return _cache[key]


def grove_source(src):
    """A Grove atlas: the upper side (RGBA), the underside, the relief and the labelled coverage."""
    d = os.path.join(LS.TWIGS, src['atlas'], 'textures')
    top = load(os.path.join(d, src['top']))
    bottom = load(os.path.join(d, src['bottom'])) if src.get('bottom') else None
    bump = None
    if src.get('bump'):
        bump = load(os.path.join(d, src['bump']))[..., 0]
        if bump.shape != top.shape[:2]:
            bump = np.asarray(Image.fromarray(bump).resize(top.shape[1::-1], Image.BILINEAR))
    key = ('lab', d, src['top'])
    if key not in _cache:
        _cache[key] = ndimage.label(top[..., 3] > 127)
    lab, _ = _cache[key]
    return top, bottom, bump, lab


def grove_up(src, work):
    """The tip's direction on the atlas (degrees clockwise from up the picture) from the twig's mesh: the cluster of
    leaves (build/clusters.json, leaf_twig_dump.py) that best overlaps the box, from its petiole's end to its tip."""
    key = ('clusters', work)
    if key not in _cache:
        p = os.path.join(work, 'build', 'clusters.json')
        _cache[key] = json.load(open(p)) if os.path.exists(p) else {}
    cl = _cache[key].get(src['blend'], [])
    H, W = load(os.path.join(LS.TWIGS, src['atlas'], 'textures', src['top'])).shape[:2]
    x0, y0, x1, y1 = src['box']
    best, ov = None, 0.0
    for c in cl:
        bx0, by0, bx1, by1 = c['box']
        o = max(0, min(x1, bx1) - max(x0, bx0)) * max(0, min(y1, by1) - max(y0, by0))
        o /= max((bx1 - bx0) * (by1 - by0), 1)
        if o > ov:
            best, ov = c, o
    if best is None or ov < 0.3:
        return 0.0, False
    dx = (best['tip'][0] - best['base'][0]) * W
    dy = -(best['tip'][1] - best['base'][1]) * H
    return math.degrees(math.atan2(dx, -dy)), True


SCAN_LIMIT = 3000  # px: a larger scan (or crop of one) is worked on at this size


def scan_geo(src, work):
    """Where a scan source's pixels come from: its crop's corner and the factor it is worked on at."""
    d = os.path.join(work, 'downloads', src['dir'])
    meta = json.load(open(os.path.join(d, 'source.json'), encoding='utf-8'))
    w, h = Image.open(os.path.join(d, meta['file'])).size
    x0, y0, x1, y1 = src.get('crop') or (0, 0, w, h)
    return x0, y0, min(1.0, SCAN_LIMIT / float(max(x1 - x0, y1 - y0)))


def local_src(src, geo):
    """The source's coordinates (whole-scan pixels) in the pixels it is worked on at; its pixel counts scaled."""
    ox, oy, f = geo
    out = dict(src)
    for k in ('box', 'clip'):
        if out.get(k):
            b = out[k]
            out[k] = [int((b[0] - ox) * f), int((b[1] - oy) * f), int((b[2] - ox) * f) + 1, int((b[3] - oy) * f) + 1]
    if out.get('wedge'):
        w = list(out['wedge'])
        w[0], w[1], w[4] = (w[0] - ox) * f, (w[1] - oy) * f, w[4] * f
        if len(w) > 5:
            w[5] *= f
        out['wedge'] = w
    for k in ('isolate', 'open'):
        if out.get(k):
            out[k] = max(int(round(out[k] * f)), 1)
    return out


def scan_source(src, work):
    """A scan or photograph on a plain ground: the ground is the frame's median colour; the object is what differs
    from it (by colour, saturation or darkness); its coverage is antialiased over the last few pixels. The source's
    coordinates are the scan's (local_src)."""
    d = os.path.join(work, 'downloads', src['dir'])
    meta = json.load(open(os.path.join(d, 'source.json'), encoding='utf-8'))
    geo = scan_geo(src, work)
    src = local_src(src, geo)
    key = ('scan', d, json.dumps({k: v for k, v in src.items() if k not in (
        'box', 'up', 'rel', 'note', 'key', 'spec', 'petiole', 'refine', 'axis', 'dark_veins', 'clip')}, sort_keys=True))
    if key not in _cache:
        arr = np.asarray(Image.open(os.path.join(d, meta['file'])).convert('RGB'))
        # (The ground is the whole picture's frame: a crop's own edges may be all object.)
        fr = max(int(min(arr.shape[:2]) * 0.03), 4)
        frame = np.concatenate([arr[:fr].reshape(-1, 3), arr[-fr:].reshape(-1, 3), arr[:, :fr].reshape(-1, 3),
                                arr[:, -fr:].reshape(-1, 3)]).astype(np.float32) / 255.0
        bg = np.median(frame, 0)
        if src.get('crop'):
            x0, y0, x1, y1 = src['crop']
            arr = arr[y0:y1, x0:x1]
        if geo[2] < 1.0:
            arr = np.asarray(Image.fromarray(arr).resize((max(int(arr.shape[1] * geo[2]), 1),
                                                          max(int(arr.shape[0] * geo[2]), 1)), Image.LANCZOS))
        rgb = arr.astype(np.float32) / 255.0
        if src.get('rot'):
            rgb = np.ascontiguousarray(np.rot90(rgb, src['rot'] // 90))
        dist = np.linalg.norm(rgb - bg, axis=-1)
        mx, mn = rgb.max(-1), rgb.min(-1)
        sat = (mx - mn) / np.maximum(mx, 1e-3)
        lum = luminance(rgb)
        bl = float(luminance(bg[None])[0])
        # (A shadow on the ground is grey and only a little darker: an object is coloured, or much darker.)
        t = src.get('thr', 0.16)
        # (A yellowed herbarium sheet is itself saturated: the object is what is more saturated than the sheet.)
        sat_bg = float((bg.max() - bg.min()) / max(bg.max(), 1e-3))
        # (Paper as grey as the frame and not much darker is ground, however far its colour is from the frame's:
        # a scanner lights its glass unevenly, and a blade lifts the cover and shades the paper beside it.)
        paper = (sat < sat_bg + 0.1) & (lum > bl * 0.7) & (bl > 0.5) & src.get('paper', True)
        score = np.maximum(np.maximum(np.where(paper, 0.0, dist / t),
                                      (sat - max(src.get('sat', 0.2), sat_bg + 0.15)) / 0.12 + 1.0),
                           (bl * src.get('dark', 0.55) - lum) / 0.05 + 1.0)
        if src.get('streaks'):
            # (A file whose ground was patched with smeared rows: where the picture changes only from row to row,
            # it is the smear, not the leaf.)
            l0 = luminance(rgb)
            gx, gy = ndimage.sobel(l0, 1), ndimage.sobel(l0, 0)
            ex, ey = ndimage.uniform_filter(gx * gx, 9), ndimage.uniform_filter(gy * gy, 9)
            streak = ndimage.binary_opening((ex < src['streaks'] * ey) & (ey > 1e-4), iterations=2)
            score = np.where(ndimage.binary_dilation(streak, iterations=2), 0.0, score)
        if 'gb' in src:
            # (A ground with a blue cast and grey shadows on it: the object is what is greener than it is blue.)
            gb, gb0 = rgb[..., 1] - rgb[..., 2], float(bg[1] - bg[2])
            score = np.maximum(score, (gb - gb0 - src['gb']) / 0.03 + 1.0)
        hard = ndimage.binary_opening(score > 1.0, iterations=src.get('open', 2))
        hard = ndimage.binary_fill_holes(hard) if src.get('fill') else hard
        if src.get('wedge'):
            # (One leaflet of a palmate leaf: the sector between two angles (clockwise from up) about the point the
            # leaflets meet, outside a small disc there.)
            cx, cy, a0, a1, r0 = src['wedge'][:5]
            yy, xx = np.mgrid[0:hard.shape[0], 0:hard.shape[1]]
            ang = np.degrees(np.arctan2(xx - cx, -(yy - cy))) % 360.0
            rr = np.hypot(xx - cx, yy - cy)
            inw = ((ang - a0) % 360.0 <= (a1 - a0) % 360.0) & (rr > r0)
            if len(src['wedge']) > 5:
                # (Near the point the leaflets' bases crowd together: there only a narrow cone about the leaflet's
                # middle angle is its own.)
                r1, half = src['wedge'][5:7]
                mid = (a0 + 0.5 * ((a1 - a0) % 360.0)) % 360.0
                off = np.abs((ang - mid + 180.0) % 360.0 - 180.0)
                inw &= (rr > r1) | (off < half)
            hard = hard & inw
            score = np.where(inw, score, 0.0)
        if src.get('tape'):
            # (A herbarium sheet's tape across a blade: grey where the blade is coloured, the veins still showing
            # through. Its colour is matched to the blade's around it, channel by channel, so the veins stay.)
            obj = ndimage.binary_fill_holes(hard)
            tape = obj & (sat < src['tape'] * float(np.median(sat[obj])))
            tape = ndimage.binary_opening(tape, iterations=3)
            ring = ndimage.binary_dilation(tape, iterations=30) & obj & ~ndimage.binary_dilation(tape, iterations=4)
            if tape.sum() > 100 and ring.sum() > 100:
                w = np.clip(ndimage.gaussian_filter(tape.astype(np.float32), 2.0) * 1.6, 0.0, 1.0)[..., None]
                fixed = rgb.copy()
                for c in range(3):
                    mt, st = rgb[..., c][tape].mean(), rgb[..., c][tape].std() + 1e-4
                    ml, sl = rgb[..., c][ring].mean(), rgb[..., c][ring].std()
                    fixed[..., c] = (rgb[..., c] - mt) * (sl / st) + ml
                rgb = np.clip(rgb * (1.0 - w) + fixed * w, 0.0, 1.0) * obj[..., None] + rgb * ~obj[..., None]
                hard = hard | tape
                score = np.where(tape, 2.0, score)
        # (One leaflet of a compound leaf: the rachis and the stalks opened away, so the leaflet stands alone.)
        if src.get('isolate'):
            hard = ndimage.binary_opening(hard, structure=np.ones((3, 3)), iterations=src['isolate'])
        lab, n = ndimage.label(hard)
        cov = np.clip((score - 0.7) / 0.6, 0.0, 1.0)
        _cache[key] = (rgb, lab, cov, meta)
    rgb, lab, cov, meta = _cache[key]
    top = np.concatenate([rgb, cov[..., None]], -1)
    return to8(top), lab, meta, src


def pick_component(lab, box):
    """The labelled part with the most pixels inside the box (x0, y0, x1, y1)."""
    x0, y0, x1, y1 = [int(v) for v in box]
    x0, y0 = max(x0, 0), max(y0, 0)
    sub = lab[y0:y1, x0:x1]
    ids, counts = np.unique(sub[sub > 0], return_counts=True)
    if not len(ids):
        raise SystemExit('nothing covered in %s' % (box,))
    return int(ids[np.argmax(counts)])


def scan_components(work, d, minimum, preview, opts):
    """A scan's objects as scan_source finds them: each one's box and area, and a preview with their numbers."""
    from PIL import ImageDraw
    src = dict(type='scan', dir=d, **opts)
    top, lab, meta, _ = scan_source(src, work)
    objs = ndimage.find_objects(lab)
    sizes = np.bincount(lab.ravel())
    im = Image.fromarray(top[..., :3])
    f = 900.0 / max(im.size)
    im = im.resize((int(im.width * f), int(im.height * f)))
    dr = ImageDraw.Draw(im)
    print('%s: %d x %d %s' % (d, top.shape[1], top.shape[0], meta.get('licence')))
    for k, sl in enumerate(objs):
        if sl is None or sizes[k + 1] < minimum:
            continue
        box = [sl[1].start, sl[0].start, sl[1].stop, sl[0].stop]
        print('  %3d box %s area %d' % (k + 1, box, sizes[k + 1]))
        dr.rectangle([v * f for v in box], outline=(255, 0, 0))
        dr.text((box[0] * f + 2, box[1] * f + 2), str(k + 1), fill=(255, 0, 0))
    if preview:
        im.save(preview)


def components(path, minimum):
    a = load(path)[..., 3] > 127
    lab, n = ndimage.label(a)
    objs = ndimage.find_objects(lab)
    sizes = ndimage.sum(a, lab, range(1, n + 1))
    for k, sl in enumerate(objs):
        if sizes[k] >= minimum:
            print('%4d  box %5d %5d %5d %5d  area %8d' % (k + 1, sl[1].start, sl[0].start, sl[1].stop, sl[0].stop,
                                                          sizes[k]))


# ---------------------------------------------------------------------------------------------------------------------
# The cut: one object of a source over the square, at 2x the layer's size.

def frame_of(mask, up_deg, axis_mode, opening=True, trusted=False, lum=None):
    """The object's frame in the source's pixels: the midrib's direction e1 (toward the tip), e2 across it, the
    blade's middle line and the extents. The blade is the object with its petiole and stalks opened away. A long
    blade's midrib is its long axis; a round blade's runs from where the petiole meets it through the blade's middle.
    Which end is the base: the source's 'up' (degrees clockwise from up the picture) where it is trusted (a twig's
    mesh, or said by hand), else the petiole's end, else 'up' all the same."""
    ys, xs = np.nonzero(mask)
    p = np.stack([xs + 0.5, ys + 0.5], 1)
    up = np.array([math.sin(math.radians(up_deg)), -math.cos(math.radians(up_deg))])
    r = max(int(math.sqrt(len(p)) * 0.035), 1)
    blade = ndimage.binary_opening(mask, structure=np.ones((3, 3)), iterations=r) if opening else mask
    if blade.sum() < 0.3 * mask.sum():
        blade = mask
    by, bx = np.nonzero(blade)
    q = np.stack([bx + 0.5, by + 0.5], 1)
    c = q.mean(0)
    _, sv, vt = np.linalg.svd(q - c, full_matrices=False)
    aspect = sv[0] / max(sv[1], 1e-6)
    # The petiole: the largest part the opening took away; where it meets the blade.
    junction = None
    stalk = mask & ~blade
    if stalk.any():
        sl, n = ndimage.label(stalk)
        sizes = ndimage.sum(stalk, sl, range(1, n + 1))
        k = int(np.argmax(sizes))
        if sizes[k] > max(30.0, 0.004 * mask.sum()):
            near = (sl == k + 1) & ndimage.binary_dilation(blade, iterations=3)
            if near.any():
                jy, jx = np.nonzero(near)
                junction = np.array([jx.mean() + 0.5, jy.mean() + 0.5])
    ref = (c - junction) if (junction is not None and not trusted) else up
    ref = ref / max(np.linalg.norm(ref), 1e-6)
    long_axis = axis_mode == 'pca' or (axis_mode == 'auto' and aspect > 1.3)
    # (A blade wider than long, a maple's, has its long axis across the midrib: the base-to-tip direction decides.)
    if axis_mode == 'auto' and long_axis and abs(vt[0] @ ref) < 0.7:
        long_axis = False
    if axis_mode == 'up':
        e1 = up
    elif long_axis:
        e1 = vt[0] if vt[0] @ ref >= 0 else -vt[0]
    elif junction is not None and np.linalg.norm(c - junction) > 2.0 and (
            not trusted or (c - junction) @ up > 0.3 * np.linalg.norm(c - junction)):
        e1 = (c - junction) / np.linalg.norm(c - junction)
    else:
        e1 = up
    if lum is not None and axis_mode != 'up':
        e1 = midrib(lum, blade, c, e1, 8.0 if long_axis else 20.0)
    e2 = np.array([-e1[1], e1[0]])
    a1 = (p - c) @ e1
    a2 = (p - c) @ e2
    b2 = (q - c) @ e2
    mid2 = 0.5 * (b2.min() + b2.max())
    half = max(abs(a2.max() - mid2), abs(a2.min() - mid2))
    b1 = (q - c) @ e1
    return dict(c=c, e1=e1, e2=e2, m1=float(a1.min()), M1=float(a1.max()), mid2=float(mid2), half=float(half),
                blade_len=float(b1.max() - b1.min()), blade_wid=float(b2.max() - b2.min()), blade=blade)


def midrib(lum, blade, c, e1, reach):
    """The midrib's direction near e1: of the straight lines within `reach` degrees of it (a long blade's axis is
    near its midrib already, a round blade's less so) and near the blade's middle, the
    one along which the blade is palest over its surroundings (the midrib is the blade's widest vein)."""
    n = blade.sum()
    s = max(2.0, math.sqrt(n) * 0.012)
    bf = blade.astype(np.float32)
    # (The surround is the blade's own: a blur that took in the background would make every margin a vein.)
    near = ndimage.gaussian_filter(lum * bf, s * 3.0) / np.maximum(ndimage.gaussian_filter(bf, s * 3.0), 1e-3)
    hp = np.maximum(lum - near, 0.0)
    hp = ndimage.gaussian_filter(hp, s * 0.5) * ndimage.binary_erosion(blade, iterations=max(2, int(s * 3)))
    by, bx = np.nonzero(blade)
    q = np.stack([bx + 0.5, by + 0.5], 1) - c
    a0 = math.atan2(e1[1], e1[0])
    span = float(np.abs(q @ e1).max())
    wid = float(np.abs(q @ np.array([-e1[1], e1[0]])).max())
    ts = np.linspace(-span, span, 160)
    best, best_e = -1.0, e1
    for da in np.radians(np.arange(-reach, reach + 0.5, 1.0)):
        d = np.array([math.cos(a0 + da), math.sin(a0 + da)])
        nrm = np.array([-d[1], d[0]])
        for off in np.linspace(-0.2 * wid, 0.2 * wid, 21):
            X = c[0] + nrm[0] * off + d[0] * ts - 0.5
            Y = c[1] + nrm[1] * off + d[1] * ts - 0.5
            v = ndimage.map_coordinates(hp, [Y, X], order=1, mode='constant')
            inside = ndimage.map_coordinates(blade.astype(np.float32), [Y, X], order=0, mode='constant') > 0.5
            if inside.sum() < 40:
                continue
            sc = float(v[inside].mean()) * min(1.0, inside.sum() / 120.0)
            if sc > best:
                best, best_e = sc, d
    best_e = best_e if best_e @ e1 > 0 else -best_e
    if os.environ.get('LEAF_DEBUG'):
        print('    midrib %+.1f deg' % math.degrees(math.atan2(best_e[1], best_e[0]) - a0))
    return best_e


def cut(top, bottom, bump, lab, comp, src, up, opening=True, trusted=False):
    """The object over the square at S2 x S2: the upper side's colour and its own coverage, the underside, the relief
    (None where the source has none), the blade's mask and the frame."""
    if comp is None:
        own_full = top[..., 3]
        mask = own_full > 127
        lbl, n = ndimage.label(mask)
        if n > 1:
            sizes = ndimage.sum(mask, lbl, range(1, n + 1))
            mask = lbl == 1 + int(np.argmax(sizes))
            own_full = np.where(ndimage.binary_dilation(mask, iterations=3), own_full, 0).astype(np.uint8)
    else:
        mask = lab == comp
        if src.get('clip'):
            # (A leaf the atlas lets touch another: only what lies inside the clip box is the leaf's.)
            x0, y0, x1, y1 = src['clip']
            inbox = np.zeros_like(mask)
            inbox[y0:y1, x0:x1] = True
            mask = mask & inbox
        grow = 2 + int(src.get('isolate', 0)) // 2
        own_full = np.where(ndimage.binary_dilation(mask, iterations=grow), top[..., 3], 0).astype(np.uint8)
        if src.get('clip'):
            own_full = np.where(inbox, own_full, 0).astype(np.uint8)
    sl = ndimage.find_objects(mask.astype(np.int32))[0]
    pad = int(max(sl[0].stop - sl[0].start, sl[1].stop - sl[1].start) * 0.25) + 8
    ys0, ys1 = max(sl[0].start - pad, 0), min(sl[0].stop + pad, top.shape[0])
    xs0, xs1 = max(sl[1].start - pad, 0), min(sl[1].stop + pad, top.shape[1])
    sub = lambda img: img[ys0:ys1, xs0:xs1]  # noqa: E731
    lum = None
    if opening and src.get('refine', True):
        lum = luminance(sub(top)[..., :3].astype(np.float32) / 255.0)
        if src.get('dark_veins'):
            lum = 1.0 - lum
    f = frame_of(sub(mask), up, src.get('axis', 'auto'), opening, trusted, lum)
    c, e1, e2 = f['c'], f['e1'], f['e2']
    g = (np.arange(S2) + 0.5) / S2
    u, v = np.meshgrid(g, g)
    l1 = f['m1'] + (v - V0) / (V1 - V0) * (f['M1'] - f['m1'])
    l2 = f['mid2'] + (u - 0.5) / (0.5 * (U1 - U0)) * f['half']
    X = c[0] + e1[0] * l1 + e2[0] * l2
    Y = c[1] + e1[1] * l1 + e2[1] * l2
    sigma = max((f['M1'] - f['m1']) / S2 * 0.6, 0.0)

    def sample(img):
        img = sub(img).astype(np.float32) / 255.0
        if sigma > 0.3:
            img = ndimage.gaussian_filter(img, (sigma, sigma, 0) if img.ndim == 3 else sigma)
        if img.ndim == 2:
            return ndimage.map_coordinates(img, [Y - 0.5, X - 0.5], order=1, mode='constant')
        return np.stack([ndimage.map_coordinates(img[..., k], [Y - 0.5, X - 0.5], order=1, mode='constant')
                         for k in range(img.shape[2])], -1)

    t = sample(top)
    t[..., 3] = sample(own_full)
    b = sample(bottom)[..., :3] if bottom is not None else None
    h = sample(bump) if bump is not None else None
    bl = np.zeros(top.shape[:2], np.uint8)
    bl[ys0:ys1, xs0:xs1] = f['blade'] * 255
    blade = sample(bl) > 0.5
    f['px_len'] = f['M1'] - f['m1']
    f['px_wid'] = 2.0 * f['half']
    f['box'] = [int(sl[1].start), int(sl[0].start), int(sl[1].stop), int(sl[0].stop)]
    del f['blade']
    return t, b, h, blade, f


# ---------------------------------------------------------------------------------------------------------------------
# The maps of one element.

def smooth_inside(x, inside, sigma):
    """A Gaussian blur over the inside alone (normalised convolution)."""
    w = ndimage.gaussian_filter(inside.astype(np.float32), sigma)
    return ndimage.gaussian_filter(np.where(inside, x, 0.0), sigma) / np.maximum(w, 1e-4)


def channels(t, b, h, blade, spec, kind):
    """Every map of one object at S2: luminance factor, vein mask, transmission, coverage, relief (0..1), gloss, the
    underside's factor and the delit base colour (linear)."""
    cov = t[..., 3]
    inside = cov > 0.5
    rgb = srgb_to_lin(t[..., :3])
    lt = luminance(rgb)
    mean = float(lt[inside].mean())
    leafy = kind in ('leaf', 'leaflet')
    if leafy and blade.any():
        # (A blade's margin is lighter than its inside in every source: a scanner's light spills into it, and an
        # atlas's cut-out keeps a little of the ground there. The mean luminance by distance from the margin,
        # wherever it is above the blade's inner part, is divided out of the blade's colour; it would be a halo
        # down the mips.)
        # (The blade with its outermost texels, without the petiole.)
        reg = inside & ndimage.binary_dilation(blade, iterations=6)
        d = ndimage.distance_transform_edt(inside)
        dmax = float(d[reg].max())
        # (A scan's glow reaches far into the blade and is levelled to its middle; an atlas keeps the shading of its
        # blade's middle, and its margin, the outer 48 texels (what the mips down to 1/16 average into the edge), is
        # levelled to what lies just inside it.)
        reach = 0.5 * dmax if spec.get('flatten') else min(48.0, 0.3 * dmax)
        bins = np.minimum(np.ceil(d - 0.5).astype(np.int32), 511)
        cnt = np.bincount(bins[reg], minlength=512)
        prof = np.bincount(bins[reg], weights=lt[reg], minlength=512) / np.maximum(cnt, 1)
        ring = reg & (d >= reach) & (d < (dmax if spec.get('flatten') else reach + 6.0))
        core = float(lt[ring].mean()) if ring.any() else float(lt[reg].mean())
        prof = np.where((cnt > 30) & (np.arange(512) < reach), prof, core)
        corr = np.where(reg, np.clip(prof / max(core, 1e-4), 1.0, None)[bins], 1.0)
        rgb = rgb / corr[..., None]
        lt = lt / corr
        mean = float(lt[inside].mean())
    # (A scan's light is not quite even: its broad shading divided out; a Grove atlas is kept as the reference does.)
    if spec.get('flatten'):
        broad = smooth_inside(lt, inside, S2 * 0.08)
        lt = lt / np.maximum(broad, 1e-4) * mean
    # The veins: the luminance over the blade's within a few texels (a scan's veins are pale on the upper side).
    vsign = -1.0 if spec.get('dark_veins') else 1.0
    hp = (lt - smooth_inside(lt, inside, 6.0)) * vsign
    if spec.get('dark_veins'):
        # (An autumn leaf's veins are redder and darker than its blade: made pale, as a summer leaf's are.)
        lt = lt + 2.0 * np.maximum(hp, 0.0)
    if spec.get('even'):
        # (An autumn leaf's blotches: the broad variation compressed, the fine detail kept.)
        local = smooth_inside(lt, inside, 12.0)
        lt = lt / np.maximum(local, 1e-4) * mean * (np.maximum(local, 1e-4) / mean) ** (1.0 - spec['even'])
    k = np.quantile(np.maximum(hp[inside], 0.0), 0.97) + 1e-6
    vein = np.clip(hp / k * 0.47, 0.0, 1.0) * inside
    # The petiole (or a leaflet's stalk): what the opening took away from the object at its base (a long thin tip
    # or a tooth is no stalk).
    stalk = inside & ~blade
    if stalk.any():
        sl, n = ndimage.label(stalk)
        objs = ndimage.find_objects(sl)
        keep = [k + 1 for k, o in enumerate(objs) if o is not None and o[0].start < (V0 + 0.04) * S2]
        stalk = np.isin(sl, keep)
    stalk = ndimage.binary_dilation(stalk, iterations=2) & inside
    vein = np.maximum(vein, stalk * 1.0) if leafy else vein * 0.4
    lum = np.clip(lt / mean, 0.55, 1.45)
    if b is not None:
        lb = luminance(srgb_to_lin(b))
        under = np.clip(lb / max(float(lb[inside].mean()), 1e-4) * spec.get('under', UNDER), 0.6, 1.9)
    else:
        # (No underside: the upper side's detail, softened, paler by the species' factor, its veins raised paler.)
        under = np.clip((lum ** 0.5) * spec.get('under', UNDER) * (1.0 + 0.12 * vein), 0.6, 1.9)
    # The relief: the source's own, else made from the picture: a low dome over the blade, the veins impressed (or
    # raised), a little of the fine detail.
    if h is None:
        dist = ndimage.distance_transform_edt(inside)
        dome = np.sqrt(np.clip(dist / max(np.quantile(dist[inside], 0.98), 1.0), 0.0, 1.0))
        fine = lt - smooth_inside(lt, inside, 2.0)
        fine = fine / (np.quantile(np.abs(fine[inside]), 0.95) + 1e-6)
        sign = {'impressed': -1.0, 'raised': 1.0, 'flat': 0.0}[spec.get('veins', 'impressed')]
        if leafy:
            h = 0.6 * dome + sign * 0.5 * ndimage.gaussian_filter(vein, 1.0) + 0.12 * fine
        else:
            h = 1.0 * dome + 0.25 * fine
    else:
        h = h.astype(np.float32)
    lo, hi = np.quantile(h[inside], 0.01), np.quantile(h[inside], 0.99)
    h = np.clip((h - lo) / max(hi - lo, 1e-6), 0.0, 1.0)
    gloss = np.clip(spec.get('gloss', 0.48) - 0.25 * vein, 0.05, 1.0)
    tr0 = spec.get('trans', 250.0 / 255.0)
    if leafy:
        trans = np.clip(tr0 - 0.55 * vein, 0.0, 1.0)
        trans = np.where(stalk, 0.15, trans)
    else:
        trans = np.where(stalk, 0.1, tr0) * np.ones_like(lum)
    # The base colour, delit: the broad shading divided out of the source's colour.
    broad = smooth_inside(luminance(rgb), inside, S2 * 0.06)
    base = rgb / np.maximum(broad, 1e-4)[..., None] * float(luminance(rgb)[inside].mean())
    return dict(lum=lum, vein=vein, trans=trans, cov=cov, h=h, gloss=gloss, under=under, base=base)


def element(src, spec, kind, work):
    """One object of a source: its maps, its frame (pixels) and its source's record."""
    spec = dict(spec)
    if spec.get('dark_veins'):
        src = dict(src, dark_veins=True)
    if src['type'] == 'grove':
        top, bottom, bump, lab = grove_source(src)
        comp = pick_component(lab, src['box'])
        up, trusted = (src['up'], True) if 'up' in src else grove_up(src, work)
        t, b, h, blade, f = cut(top, bottom, bump, lab, comp, src, up, kind != 'needles', trusted)
        rec = dict(type='grove', atlas=src['atlas'], top=src['top'], bottom=src.get('bottom'), box=f['box'],
                   licence=LS.LICENCE_GROVE)
    else:
        spec.setdefault('flatten', True)
        top, lab, meta, src = scan_source(src, work)
        if src.get('box'):
            comp = pick_component(lab, src['box'])
        else:
            sizes = np.bincount(lab.ravel())
            sizes[0] = 0
            comp = int(np.argmax(sizes))
        t, b, h, blade, f = cut(top, None, None, lab, comp, src, src.get('up', 0.0), kind != 'needles',
                                'up' in src)
        # (A scan's margin mixes the leaf with the ground, and a scanner's light spills a few pixels into it: the
        # last texels take the colour of the blade inside.)
        rim = max(3, int(round(src.get('rim', 8) * (V1 - V0) * S2 / max(f['M1'] - f['m1'], 1.0))))
        core = ndimage.binary_erosion(t[..., 3] > 0.5, iterations=rim)
        if core.any():
            idx = ndimage.distance_transform_edt(~core, return_distances=False, return_indices=True)
            t = t.copy()
            t[..., :3] = np.where(core[..., None], t[..., :3], t[idx[0], idx[1], :3])
        rec = dict(type='scan', dir=src['dir'], file=meta['file'], title=meta.get('title'), url=meta.get('url'),
                   licence=meta.get('licence'), author=meta.get('author'), box=f['box'])
    m = channels(t, b, h, blade, spec, kind)
    # (Outside the object every map takes the nearest covered texel's value: a composition's edges stay clean.)
    bleed([m[k] for k in FIELDS] + [m['base']], m['cov'])
    # Where the petiole's end lies across the square (the point a composition hangs the element by).
    rows = max(int((V0 + 0.03) * S2), 2)
    w = m['cov'][:rows]
    g = (np.arange(S2) + 0.5) / S2
    m['u_base'] = float((w * g[None, :]).sum() / w.sum()) if w.sum() > 1e-3 else 0.5
    return dict(m=m, f=f, ref=(t, b), src=rec, kind=kind, key=src['key'], note=src.get('note'), rel=src.get('rel'),
                add_petiole=src.get('petiole') == 'add')


def size_elements(els, lo, hi):
    """Each element's real size (cm): the species' mean blade length times the element's blade among its source's
    (or its own 'rel'), within the species' range [lo, hi]."""
    mean = 0.5 * (lo + hi)
    groups = {}
    for e in els:
        groups.setdefault(e['key'], []).append(e['f']['blade_len'])
    for e in els:
        bl = e['f']['blade_len']
        rel = e['rel'] if e['rel'] is not None else bl / float(np.mean(groups[e['key']]))
        e['blade_cm'] = float(np.clip(mean * rel, lo, hi))
        e['L'] = e['blade_cm'] * e['f']['px_len'] / max(bl, 1e-6)
        e['W'] = e['L'] * e['f']['px_wid'] / e['f']['px_len']


# ---------------------------------------------------------------------------------------------------------------------
# Compositions: elements and stalks placed in centimetres (x across, y from the base to the tip), drawn over the
# square the way an element is.

def tube_part(pts, r, z, props):
    return dict(tube=np.asarray(pts, np.float64), r=np.asarray(r, np.float64), z=z, props=props)


def el_part(e, x, y, th, z, scale, along=1.0, flip=False):
    """An element hung by its petiole's end at (x, y), its midrib th radians clockwise from +y, scaled (along: the
    foreshortening of its length)."""
    return dict(el=e, x=x, y=y, th=th, z=z, s=scale, along=along, flip=flip)


def local_points(e):
    """An element's covered points (every eighth row and column of its square) along and across it, in centimetres
    at its own size."""
    if '_pts' not in e:
        res = e['m']['cov'].shape[0]
        step = max(res // 128, 1)
        vv, uu = np.nonzero(e['m']['cov'][::step, ::step] > 0.5)
        g = (np.arange(res)[::step] + 0.5) / res
        e['_pts'] = ((g[vv] - V0) / (V1 - V0) * e['L'], (g[uu] - e['m']['u_base']) / (U1 - U0) * e['W'])
    return e['_pts']


def rim_points(e):
    """An element's covered points that are the first or the last of their row: a straight measure's extremes over
    all its points lie among them, so the extents of a composition are the same with them alone."""
    if '_rim' not in e:
        la, lc = local_points(e)
        rows = np.flatnonzero(np.r_[True, la[1:] != la[:-1]])
        keep = np.unique(np.r_[rows, np.r_[rows[1:], len(la)] - 1]) if len(la) else rows
        e['_rim'] = (la[keep], lc[keep])
    return e['_rim']


def part_bounds(parts):
    """Every part's covered box in centimetres (x0, x1, y0, y1): a tube's points, an element's outline (rim_points),
    the parts of one element all at once."""
    out = np.empty((len(parts), 4))
    groups = {}
    for i, p in enumerate(parts):
        if 'tube' in p:
            q = p['tube']
            out[i] = q[:, 0].min(), q[:, 0].max(), q[:, 1].min(), q[:, 1].max()
        else:
            groups.setdefault(id(p['el']), []).append(i)
    for idx in groups.values():
        la0, lc0 = rim_points(parts[idx[0]]['el'])
        sc, along, flip, sn, cs, px, py = np.array(
            [(p['s'], p['along'], p['flip'], math.sin(p['th']), math.cos(p['th']), p['x'], p['y'])
             for p in (parts[i] for i in idx)], np.float64).T[:, :, None]
        la = la0[None, :] * sc * along
        lc = lc0[None, :] * sc
        lc = np.where(flip > 0.5, -lc, lc)
        x = px + la * sn + lc * cs
        y = py + la * cs - lc * sn
        out[idx] = np.stack([x.min(1), x.max(1), y.min(1), y.max(1)], 1)
    return out


def extents(bounds):
    """The composition's square in centimetres (bounds: the parts' part_bounds): its lowest row, its middle across, its
    length and breadth."""
    xmin, xmax = float(bounds[:, 0].min()), float(bounds[:, 1].max())
    ymin, ymax = float(bounds[:, 2].min()), float(bounds[:, 3].max())
    xc, half = 0.5 * (xmin + xmax), 0.5 * (xmax - xmin) * 1.01
    return ymin, xc, ymax - ymin, 2.0 * half


def compose(parts):
    """The parts over the square: every map composed in their order (z), the relief stepped a little per part."""
    n = S2
    bounds = part_bounds(parts)
    ymin, xc, Lc, Wc = extents(bounds)
    g = (np.arange(n) + 0.5) / n
    out = {k: np.zeros((n, n), np.float32) for k in FIELDS}
    out['base'] = np.zeros((n, n, 3), np.float32)
    cov = np.zeros((n, n), np.float32)
    px_v, px_u = Lc / ((V1 - V0) * n), Wc / ((U1 - U0) * n)
    order = sorted(range(len(parts)), key=lambda i: parts[i]['z'])
    for rank, i in enumerate(order):
        p = parts[i]
        bx0, bx1, by0, by1 = bounds[i]
        # The part's rows and columns on the square (with a margin), the only ones drawn.
        r0 = int(max((V0 + (by0 - ymin) / Lc * (V1 - V0)) * n - 8, 0))
        r1 = int(min((V0 + (by1 - ymin) / Lc * (V1 - V0)) * n + 9, n))
        c0 = int(max((0.5 + (bx0 - xc) / Wc * (U1 - U0)) * n - 8, 0))
        c1 = int(min((0.5 + (bx1 - xc) / Wc * (U1 - U0)) * n + 9, n))
        if 'tube' in p:
            mg = int(p['r'].max() / min(px_u, px_v)) + 4
            r0, r1, c0, c1 = max(r0 - mg, 0), min(r1 + mg, n), max(c0 - mg, 0), min(c1 + mg, n)
        if r1 <= r0 or c1 <= c0:
            continue
        uu, vv = np.meshgrid(g[c0:c1], g[r0:r1])
        X = xc + (uu - 0.5) / (U1 - U0) * Wc
        Y = ymin + (vv - V0) / (V1 - V0) * Lc
        win = (slice(r0, r1), slice(c0, c1))
        if 'tube' in p:
            a, f = draw_tube(p, X, Y, min(px_u, px_v))
        else:
            a, f = sample_element(p, X, Y, px_u, px_v)
        lift = 0.04 * rank / max(len(parts), 1)
        f['h'] = f['h'] + lift if 'tube' in p else f['h'] * 0.85 + lift
        for k in FIELDS:
            out[k][win] = f[k] * a + out[k][win] * (1.0 - a)
        out['base'][win] = f['base'] * a[..., None] + out['base'][win] * (1.0 - a[..., None])
        cov[win] = a + cov[win] * (1.0 - a)
    out['cov'] = cov
    return out, Lc, Wc


def element_map(e, key, sig):
    """An element's map blurred by sig of its texels (a Gaussian's width; 0: as it is), as float32, kept with the
    element. A wide blur is mostly an average over f x f texels (f a power of two up to sig, a box of variance
    (f^2 - 1) / 12) and the rest a Gaussian over that f times smaller picture. Returns the map and f."""
    memo = e.setdefault('_maps', {})
    res = e['m']['cov'].shape[0]
    f = 1
    while 2 * f <= sig and res % (2 * f) == 0 and res // (2 * f) >= 16:
        f *= 2
    if (key, sig) not in memo:
        x = np.asarray(e['m'][key], np.float32)
        if f > 1:
            n = res // f
            x = x.reshape((n, f, n, f) + x.shape[2:]).mean((1, 3), dtype=np.float32)
        rest = math.sqrt(max(sig * sig - (f * f - 1) / 12.0, 0.0)) / f if sig > 0 else 0.0
        if rest > 0:
            x = ndimage.gaussian_filter(x, (rest, rest) + (0,) * (x.ndim - 2))
        memo[(key, sig)] = x
    return memo[(key, sig)], f


def sample_element(p, X, Y, px_u, px_v):
    e = p['el']
    m = e['m']
    res = m['cov'].shape[0]
    s, c = math.sin(p['th']), math.cos(p['th'])
    dx, dy = X - p['x'], Y - p['y']
    la = (dx * s + dy * c) / (p['s'] * p['along'])
    lc = (dx * c - dy * s) / p['s']
    if p['flip']:
        lc = -lc
    v = V0 + la / e['L'] * (V1 - V0)
    u = m['u_base'] + lc / e['W'] * (U1 - U0)
    # (Drawn smaller than its own texels: its maps blurred first, or the composition aliases.)
    own_v = e['L'] * p['s'] * p['along'] / ((V1 - V0) * res)
    own_u = e['W'] * p['s'] / ((U1 - U0) * res)
    ratio = max(px_v / max(own_v, 1e-9), px_u / max(own_u, 1e-9))
    sig = round(0.9 * ratio) / 2.0 if ratio > 1.3 else 0.0
    cov, k = element_map(e, 'cov', sig)
    rk = res // k
    co = np.stack([v * rk - 0.5, u * rk - 0.5])
    a = np.clip(ndimage.map_coordinates(cov, co, order=1, mode='constant'), 0.0, 1.0)
    f = {key: ndimage.map_coordinates(element_map(e, key, sig)[0], co, order=1, mode='constant') for key in FIELDS}
    base = element_map(e, 'base', sig)[0]
    f['base'] = np.stack([ndimage.map_coordinates(base[..., c], co, order=1, mode='nearest') for c in range(3)], -1)
    return a, f


def draw_tube(p, X, Y, px):
    """A stalk (a petiole, a rachis, a shoot) along its polyline, its radius along it: covered within the radius
    (antialiased over a texel), rounded in relief."""
    P, R = p['tube'], p['r']
    best = np.full(X.shape, 1e9)
    rad = np.zeros(X.shape)
    for k in range(len(P) - 1):
        ax, ay = P[k]
        bx, by = P[k + 1]
        vx, vy = bx - ax, by - ay
        ll = vx * vx + vy * vy + 1e-12
        t = np.clip(((X - ax) * vx + (Y - ay) * vy) / ll, 0.0, 1.0)
        d = np.hypot(X - ax - t * vx, Y - ay - t * vy)
        rr = R[k] + (R[k + 1] - R[k]) * t
        closer = d - rr < best - rad
        best = np.where(closer, d, best)
        rad = np.where(closer, rr, rad)
    a = np.clip((rad - best) / px + 0.5, 0.0, 1.0)
    pr = p['props']
    hh = np.sqrt(np.clip(1.0 - (best / np.maximum(rad, 1e-6)) ** 2, 0.0, 1.0))
    f = dict(lum=np.full(X.shape, pr['lum']), vein=np.full(X.shape, pr.get('vein', 1.0)),
             trans=np.full(X.shape, pr['trans']), h=0.6 + 0.4 * hh, gloss=np.full(X.shape, pr['gloss']),
             under=np.full(X.shape, pr['under']))
    f['base'] = np.broadcast_to(pr['base'], X.shape + (3,)) * (0.75 + 0.25 * hh)[..., None]
    return a, f


def mean_base(els):
    return np.mean([np.asarray(e['m']['base'])[e['m']['cov'] > 0.5].mean(0) for e in els], 0)


def with_petiole(e, a, spec):
    """A blade whose petiole the source lost (a herbarium sheet's tape, a pale stalk on pale paper) with the
    species' petiole drawn to it."""
    pet = a['petiole'] * 100.0
    r = 0.03 + 0.005 * e['blade_cm']
    props = dict(lum=0.92, trans=0.15, gloss=spec.get('gloss', 0.48) * 0.8, under=spec.get('under', UNDER),
                 base=mean_base([e]) * np.array([1.08, 1.0, 0.75]))
    ys = np.linspace(0.0, pet + 0.15, 8)
    parts = [tube_part(np.stack([np.zeros_like(ys), ys], 1), np.interp(ys, [0.0, pet], [r * 1.25, r]), 0.5, props),
             el_part(e, 0.0, pet, 0.0, 1.0, 1.0)]
    return compose(parts)


def compose_compound(sid, els, a, var, spec):
    """A pinnately compound leaf (make_leaf_textures.py scene_compound): the petiole, the rachis, the leaflet pairs
    from the base up and the terminal leaflet, of the species' leaflets in turn."""
    cp = a['compound']
    n = cp['n'][0 if var == 'a' else 1]
    rng = np.random.default_rng(zlib.crc32(('compound %s %s' % (sid, var)).encode()))
    ll = 50.0 * (a['leaf_len'][0] + a['leaf_len'][1])
    pet, rach = a['petiole'] * 100.0, a['rachis'] * 100.0
    ang = a['leaflet_angle']
    npairs = (n - 1) // 2
    top = pet + rach
    rr = 0.06 + 0.012 * ll
    base = mean_base(els) * np.array([1.08, 1.0, 0.75])
    props = dict(lum=0.92, trans=0.15, gloss=spec.get('gloss', 0.48) * 0.8, under=spec.get('under', UNDER),
                 base=base)
    bow = rng.uniform(-0.03, 0.03) * top
    ys = np.linspace(0.0, top + 0.3, 16)
    xs = bow * np.sin(np.pi * ys / ys[-1])
    parts = [tube_part(np.stack([xs, ys], 1), np.interp(ys, [0, pet, top], [rr * 1.25, rr, rr * 0.6]), 10.0, props)]
    k = int(rng.integers(len(els)))
    for j in range(npairs):
        t = j / max(npairs - 1, 1) if npairs > 1 else 0.0
        g_last = 0.45 * rach / max(npairs, 1)
        y = pet + ((rach - g_last) * j / (npairs - 1) if npairs > 1 else 0.0) + rng.uniform(-0.02, 0.02) * rach
        sz = cp['sizes_b'] if (var == 'b' and cp.get('sizes_b')) else cp['sizes']
        size = sz[0] + (sz[1] - sz[0]) * t
        for sg in (1.0, -1.0):
            yy = y + sg * rng.uniform(0.0, 0.03) * rach
            e = els[k % len(els)]
            k += 1
            L = ll * size * rng.uniform(0.94, 1.06)
            th = sg * math.radians(ang + 8.0 * (0.5 - t) + rng.uniform(-6.0, 6.0))
            x0 = float(np.interp(yy, ys, xs))
            st = cp.get('stalk', 0.0) * L
            parts.append(el_part(e, x0 + math.sin(th) * st, yy + math.cos(th) * st, th, 1.0 + 0.01 * j,
                                 L / e['blade_cm'], flip=(sg < 0)))
    e = els[k % len(els)]
    L = ll * cp['term'] * rng.uniform(0.97, 1.03)
    th = math.radians(rng.uniform(-3.0, 3.0))
    st = cp.get('tstalk', 0.0) * L
    x0 = float(np.interp(top, ys, xs))
    parts.append(el_part(e, x0 + math.sin(th) * st, top + math.cos(th) * st, th, 2.0, L / e['blade_cm']))
    return compose(parts)


def compose_palmate(sid, els, a, var, spec):
    """A palmately compound leaf (tree_leaf_botany.py PALMATE): the petiole and its leaflets fanning from its tip, the
    middle one the largest."""
    pm = a['palmate']
    n = pm['n'][0 if var == 'a' else 1]
    rng = np.random.default_rng(zlib.crc32(('palmate %s %s' % (sid, var)).encode()))
    ll = 50.0 * (a['leaf_len'][0] + a['leaf_len'][1])
    pet = a['petiole'] * 100.0
    rr = 0.1 + 0.012 * ll
    base = mean_base(els) * np.array([1.08, 1.0, 0.75])
    props = dict(lum=0.92, trans=0.15, gloss=spec.get('gloss', 0.48) * 0.8, under=spec.get('under', UNDER),
                 base=base)
    bend = rng.uniform(-0.03, 0.03) * pet
    ys = np.linspace(0.0, pet + 0.3, 12)
    xs = bend * np.sin(np.pi * ys / ys[-1])
    parts = [tube_part(np.stack([xs, ys], 1), np.linspace(rr * 1.3, rr, len(ys)), 10.0, props)]
    half = n // 2
    for j in range(n):
        kk = j - half
        rank = min(abs(kk), len(pm['sizes']) - 1)
        L = ll * pm['sizes'][rank] * rng.uniform(0.95, 1.05)
        th = math.radians((kk / max(half, 1)) * pm['spread'] * rng.uniform(0.92, 1.05))
        e = els[(j + (0 if var == 'a' else 1)) % len(els)]
        parts.append(el_part(e, xs[-1] + math.sin(th) * 0.3, pet + math.cos(th) * 0.3, th,
                             1.0 + 0.01 * (half - abs(kk)), L / e['blade_cm'], flip=(kk < 0)))
    return compose(parts)


def compose_tuft(els, a, tuft, shoot, spec):
    """A conifer's needle tuft: a stretch of shoot with its needles (or needle pairs) all round it, each at its angle
    from the shoot and foreshortened by where round the shoot it stands; the ones behind the shoot under it."""
    rng = np.random.default_rng(tuft['seed'])
    lo, hi = a['leaf_len'][0] * 100.0, a['leaf_len'][1] * 100.0
    S = tuft['shoot']
    n = int(round(S * tuft['per_cm']))
    rr = shoot['r_mm'] / 10.0
    props = dict(lum=0.85, trans=0.08, gloss=0.3, under=1.0, base=hexlin(shoot['colour']))
    bow = rng.uniform(-0.04, 0.04) * S
    ys = np.linspace(-0.2, S, 16)
    xs = bow * np.sin(np.pi * (ys - ys[0]) / (ys[-1] - ys[0]))
    parts = [tube_part(np.stack([xs, ys], 1), np.linspace(rr * 1.1, rr * 0.8, len(ys)), 0.0, props)]
    for i in range(n):
        y = (i + rng.uniform(0.0, 1.0)) / n * S
        phi = rng.uniform(0.0, 2.0 * math.pi)
        e0, e1 = tuft['elev']
        # (Toward the shoot's tip the needles lie closer along it.)
        el = math.radians(rng.uniform(e0, e1) * (1.0 - 0.3 * (y / S) ** 2))
        dx, dy = math.sin(el) * math.cos(phi), math.cos(el)
        proj = math.hypot(dx, dy)
        e = els[int(rng.integers(len(els)))]
        L = rng.uniform(lo, hi)
        th = math.atan2(dx, dy)
        x0 = float(np.interp(y, ys, xs))
        z = math.sin(phi)
        parts.append(el_part(e, x0 + math.sin(th) * rr * 0.6, y + math.cos(th) * rr * 0.6, th, z,
                             L / e['blade_cm'], along=proj, flip=bool(rng.random() < 0.5)))
    return compose(parts)


# ---------------------------------------------------------------------------------------------------------------------
# The outputs.

def normal_of(h, inside):
    """The tangent normal of the relief at the leaf arrays' spread, x toward +u (the columns), y toward +v (the rows,
    from the petiole to the tip): README_leaf.md's and TEXTURE_MAPS.md's one convention."""
    gy, gx = np.gradient(ndimage.gaussian_filter(h, 1.0))
    s = SLOPE / (np.quantile(np.abs(np.concatenate([gx[inside], gy[inside]])), 0.95) + 1e-6)
    nx, ny = -gx * s, -gy * s
    mag = np.sqrt(nx * nx + ny * ny)
    k = np.minimum(1.0, 0.6 / np.maximum(mag, 1e-6))
    nx, ny = nx * k, ny * k
    nz = np.sqrt(np.maximum(1.0 - nx * nx - ny * ny, 0.05))
    nl = np.sqrt(nx * nx + ny * ny + nz * nz)
    return nx / nl, ny / nl, nz / nl


def down(x, f=2):
    n = x.shape[0] // f
    return x.reshape(n, f, n, f, *x.shape[2:]).mean((1, 3))


def bleed(imgs, cov):
    """Outside the object each channel takes the nearest covered texel's value: the mips' averages stay the
    object's."""
    idx = ndimage.distance_transform_edt(cov <= 0.5, return_distances=False, return_indices=True)
    for img in imgs:
        if img.ndim == 2:
            img[...] = img[idx[0], idx[1]]
        else:
            for ch in range(img.shape[2]):
                img[..., ch] = img[..., ch][idx[0], idx[1]]


def engine_layer(m):
    """The two PNGs of the engine's layer (uint8 RGBA, 512 x 512)."""
    nx, ny, _ = normal_of(down(m['h']), down(m['cov']) > 0.5)
    d = np.stack([m['lum'] * 0.5, m['vein'], m['trans'], m['cov']], -1)
    n = np.stack([np.zeros_like(m['lum']), np.zeros_like(m['lum']), m['gloss'], m['under'] * 0.5], -1)
    d, n = down(d), down(n)
    n[..., 0] = nx * 0.5 + 0.5
    n[..., 1] = ny * 0.5 + 0.5
    a = d[..., 3].copy()
    bleed([d[..., :3], n], a)
    d[..., 3] = a
    return to8(d), to8(n)


def master_cell(m, recolour):
    """The physically based maps of one layer at 1024 px: base colour + coverage, normal, roughness / metal / AO /
    height, transmission (uint8), and the base colour as the underside shows it (the review's)."""
    inside = m['cov'] > 0.5
    base = np.asarray(m['base'], np.float64).copy()
    if recolour is not None:
        # (A source in autumn colours: the species' July colour over the layer's own luminance factor.)
        lum = m['lum']
        lm = float(lum[inside].mean())
        july = recolour[None, None, :] * (lum / max(lm, 1e-4))[..., None]
        base = july
    nx, ny, nz = normal_of(m['h'], inside)
    hn = np.clip(m['h'], 0.0, 1.0)
    ao = np.clip(1.0 - 0.35 * np.clip(smooth_inside(hn, inside, 4.0) - hn, 0.0, 1.0) * 4.0, 0.5, 1.0)
    rough = np.clip(1.0 - m['gloss'] * 0.6, 0.25, 1.0)
    col = np.concatenate([lin_to_srgb(base), m['cov'][..., None]], -1)
    nrm = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, nz * 0.5 + 0.5], -1)
    rma = np.stack([rough, np.zeros_like(rough), ao, hn], -1)
    # (The share of light a leaf passes: some 35% through a thin green lamina, less through the veins.)
    tr = (m['trans'] * 0.35)[..., None]
    # (The underside: paler by its factor and a little greyer.)
    ub = base * np.asarray(m['under'])[..., None]
    ub = 0.85 * ub + 0.15 * luminance(ub)[..., None]
    und = np.concatenate([lin_to_srgb(ub), m['cov'][..., None]], -1)
    bleed([col[..., :3], nrm, rma, tr, und[..., :3]], m['cov'])
    return to8(col), to8(nrm), to8(rma), to8(tr), to8(und)


def record(name, sid, kind, L, W, blade_cm, d, sources, note=None, composed=None):
    cover = round(float(d[..., 3].mean()) / 255.0, 4)
    rec = dict(name=name, species=sid, kind=kind, aspect=round(L / W, 3), length_cm=round(L, 2),
               width_cm=round(W, 2), box_mm=[round(L * 10.0 / (V1 - V0), 1), round(W * 10.0 / (U1 - U0), 1)],
               cover=cover, sources=sources)
    if blade_cm is not None:
        rec['blade_cm'] = round(blade_cm, 2)
    if composed:
        rec['composed'] = composed
    if note:
        rec['note'] = note
    return rec


def each(fn, items):
    """fn over the items on threads (numpy, scipy and PIL let go of the interpreter while they work), the results in
    their order."""
    items = list(items)
    if len(items) < 2:
        return [fn(x) for x in items]
    with concurrent.futures.ThreadPoolExecutor(min(len(items), os.cpu_count() or 1)) as pool:
        return list(pool.map(fn, items))


def build_species(sid, sp, work, colours, ktx):
    a = LS.botany(sid)
    spec = dict(sp.get('spec', {}))
    lo, hi = a['leaf_len'][0] * 100.0, a['leaf_len'][1] * 100.0
    layers = []  # (name, kind, maps, L, W, blade, sources, note, composed)
    refs = []  # every element's source cut (build/<name>_ref.png) with its real size, for the review

    def els_of(lst, kind):
        out = each(lambda s: element(s, dict(spec, **s.get('spec', {})), kind, work), lst)
        size_elements(out, lo, hi)
        return out

    def save_ref(name, e):
        t, b = e['ref']
        save_png(to8(t), os.path.join(work, 'build', name + '_ref.png'))
        if b is not None:
            save_png(to8(np.concatenate([b, t[..., 3:]], -1)), os.path.join(work, 'build', name + '_ref_under.png'))

    if sp.get('leaves'):
        els = els_of(sp['leaves'], 'leaf')
        for i, e in enumerate(els):
            name = '%s_%s' % (sid, 'abcdefgh'[i])
            if e['add_petiole']:
                m, L, W = with_petiole(e, a, spec)
                layers.append((name, 'leaf', m, L, W, e['blade_cm'], [e['src']], e['note'],
                               dict(petiole_cm=round(a['petiole'] * 100.0, 2), petiole='drawn')))
            else:
                layers.append((name, 'leaf', e['m'], e['L'], e['W'], e['blade_cm'], [e['src']], e['note'], None))
            save_ref(name, e)
            refs.append(dict(name=name, length_cm=round(e['L'], 2), width_cm=round(e['W'], 2)))
    if sp.get('leaflets'):
        els = els_of(sp['leaflets'], 'leaflet')
        whole = each(lambda var: (compose_palmate if 'palmate' in a else compose_compound)(sid, els, a, var, spec),
                     ('a', 'b'))
        for var, (m, L, W) in zip(('a', 'b'), whole):
            n = (a['palmate'] if 'palmate' in a else a['compound'])['n'][0 if var == 'a' else 1]
            layers.append(('%s_%s' % (sid, var), 'leaf', m, L, W, None, [e['src'] for e in els], None,
                           dict(leaflets=n, of=['%s_leaflet%s' % (sid, '' if i == 0 else '_' + 'abcdefgh'[i])
                                                for i in range(len(els))])))
        for i, e in enumerate(els):
            name = '%s_leaflet%s' % (sid, '' if i == 0 else '_' + 'abcdefgh'[i])
            layers.append((name, 'leaflet', e['m'], e['L'], e['W'], e['blade_cm'], [e['src']], e['note'], None))
            save_ref(name, e)
            refs.append(dict(name=name, length_cm=round(e['L'], 2), width_cm=round(e['W'], 2)))
    if sp.get('needles'):
        els = els_of(sp['needles'], 'needles')
        for i, e in enumerate(els):
            save_ref('%s_needle_%d' % (sid, i), e)
            refs.append(dict(name='%s_needle_%d' % (sid, i), length_cm=round(e['L'], 2), width_cm=round(e['W'], 2)))
        tufts = each(lambda tuft: compose_tuft(els, a, tuft, sp['shoot'], spec), sp['tufts'][:2])
        for var, tuft, (m, L, W) in zip('ab', sp['tufts'], tufts):
            layers.append(('%s_%s' % (sid, var), 'needles', m, L, W, None, [e['src'] for e in els], None,
                           dict(needle_groups=int(round(tuft['shoot'] * tuft['per_cm'])), shoot_cm=tuft['shoot'])))
    recolour = None
    if sp.get('recolour') == 'jul':
        recolour = hexlin(colours[sid])
    def out(ly):
        name, kind, m, L, W, blade, srcs, note, composed = ly
        d, n = engine_layer(m)
        save_png(d, os.path.join(work, 'layers', name + '_d.png'))
        save_png(n, os.path.join(work, 'layers', name + '_n.png'))
        rec = record(name, sid, kind, L, W, blade, d, srcs, note, composed)
        mm = d[..., 3] > 127
        line = '  %-18s %-7s %5.1f x %5.1f cm  cover %.3f  R p5/50/95 %s  G p95 %3d  nA %3d' % (
            name, kind, L, W, rec['cover'], np.quantile(d[..., 0][mm], [0.05, 0.5, 0.95]).astype(int).tolist(),
            int(np.quantile(d[..., 1][mm], 0.95)), int(np.median(n[..., 3][mm])))
        return rec, (name, master_cell(m, recolour)), line

    records, cells = [], []
    for rec, cell, line in each(out, layers):
        records.append(rec)
        cells.append(cell)
        print(line, flush=True)
    write_master(sid, cells, work, ktx, hexlin(colours[sid]) if sid in colours else None)
    by_kind = {}
    for r in records:
        by_kind.setdefault(r['kind'], []).append(r['name'])
    entry = dict(latin=LS.LATIN[sid], leaf_kind=a['leaf_kind'], layers=by_kind,
                 master='pbr/%s/%s_leaf' % (sid, sid), refs=refs)
    for k in ('proxy', 'note'):
        if sp.get(k):
            entry[k] = sp[k]
    if recolour is not None:
        entry['recolour'] = colours[sid]
    if sid in colours:
        entry['base_colour'] = colours[sid]
    return records, entry


def write_master(sid, cells, work, ktx, target=None):
    """The species' master set: its layers' cells in one atlas (its base colour brought to the species' July colour),
    and the same as KTX2."""
    k = len(cells)
    cols = 1 if k == 1 else 2 if k <= 4 else 3
    rows = (k + cols - 1) // cols
    pdir = os.path.join(work, 'pbr', sid)
    os.makedirs(pdir, exist_ok=True)
    atlas, imgs = {}, []
    for mi, (suffix, ch, fill) in enumerate((('', 4, (0, 0, 0, 0)), ('_n', 3, (128, 128, 255)),
                                             ('_rma', 4, (255, 0, 255, 255)), ('_t', 1, (0,)),
                                             ('under', 4, (0, 0, 0, 0)))):
        img = np.zeros((rows * S2, cols * S2, ch), np.uint8)
        img[...] = fill
        for ci, (name, cell) in enumerate(cells):
            r, c = divmod(ci, cols)
            img[r * S2:(r + 1) * S2, c * S2:(c + 1) * S2] = cell[mi]
            atlas[name] = [c / cols, r / rows, (c + 1) / cols, (r + 1) / rows]
        imgs.append(img)
    if target is not None:
        imgs[0], imgs[4], _ = tint(imgs[0], imgs[4], atlas, target)
    jobs = [(imgs[4], os.path.join(work, 'build', '%s_under.png' % sid), 'RGBA')]
    for img, suffix, ch in zip(imgs, ('', '_n', '_rma', '_t'), (4, 3, 4, 1)):
        jobs.append((img[..., 0] if ch == 1 else img, os.path.join(pdir, '%s_leaf%s.png' % (sid, suffix)),
                     'L' if ch == 1 else 'RGBA' if ch == 4 else 'RGB'))
    with concurrent.futures.ThreadPoolExecutor(len(jobs)) as pool:
        list(pool.map(lambda j: save_png(*j), jobs))
    save_json(dict(species=sid, cells=atlas, note='uv rects (u0, v0, u1, v1), v down the picture; in each cell the '
                   'petiole at the top row, the midrib down the middle'), os.path.join(pdir, 'atlas.json'))
    if ktx:
        make_ktx(sid, work)


def tint(img8, under8, cells, target):
    """A master set's base colour (and its underside's) brought to the species' July colour (tree_photo_colours.json),
    the colour the game gives the layers: the covered texels' mean in linear light is scaled to it channel by channel,
    so a scan keeps its own variation. Applied to a set as it stands, it gives the same result when run again."""
    img = np.asarray(img8, np.float64) / 255.0
    lin = srgb_to_lin(img[..., :3])
    cov = img[..., 3] > 0.5
    gain = np.asarray(target, np.float64) / np.maximum(lin[cov].mean(0), 1e-4)
    img[..., :3] = lin_to_srgb(np.clip(lin * gain, 0.0, 1.0))
    if under8 is not None:
        u = np.asarray(under8, np.float64) / 255.0
        u[..., :3] = lin_to_srgb(np.clip(srgb_to_lin(u[..., :3]) * gain, 0.0, 1.0))
        under8 = to8(u)
    return to8(img), under8, gain


def tint_master(sid, work, target):
    """A master set on the disk tinted (tint), its files rewritten."""
    path = os.path.join(work, 'pbr', sid, '%s_leaf.png' % sid)
    under = os.path.join(work, 'build', '%s_under.png' % sid)
    cells = json.load(open(os.path.join(work, 'pbr', sid, 'atlas.json'), encoding='utf-8'))['cells']
    u8 = np.asarray(Image.open(under).convert('RGBA')) if os.path.exists(under) else None
    img, u8, gain = tint(np.asarray(Image.open(path).convert('RGBA')), u8, cells, target)
    save_png(img, path)
    if u8 is not None:
        save_png(u8, under)
    return gain


KTX_MAPS = (('', 'color', ['--cutout']), ('_n', 'normal', []), ('_rma', 'rma', []), ('_t', 'mask', []))


def make_ktx(sid, work):
    """The species' master set as KTX2 (tools/graphics/ktx2.py make), each beside its PNG."""
    def one(m):
        suffix, mp, extra = m
        path = os.path.join(work, 'pbr', sid, '%s_leaf%s.png' % (sid, suffix))
        dst = path[:-4] + '.ktx2'
        r = subprocess.run([sys.executable, '-I', KTX2, 'make', path, dst, '--map', mp] + extra,
                           capture_output=True, text=True)
        return 'ktx2 %s: %s' % (dst, (r.stdout + r.stderr)[-400:]) if r.returncode else None

    # (The four maps at once.)
    with concurrent.futures.ThreadPoolExecutor(len(KTX_MAPS)) as pool:
        for err in pool.map(one, KTX_MAPS):
            if err:
                raise SystemExit(err)


def july_colours():
    d = json.load(open(COLOURS, encoding='utf-8'))['species']
    out = {}
    for sid in LS.ORDER:
        jul = d.get(LS.SHARED.get(sid, sid), {}).get('months', {}).get('jul', {})
        c = jul.get('needle') or jul.get('leaf')
        out[sid] = c.get('hex') if isinstance(c, dict) else c
    return out


def species_inputs(sid, sp, work, colours, ktx):
    """Everything a species' layers are made of: the code that makes them, the species' table, its July colour, its
    source pictures and the twigs' clusters, and whether the KTX2 is made."""
    files = [os.path.join(work, 'build', 'clusters.json'), os.path.abspath(KTX2)]

    def walk(x):
        if isinstance(x, dict):
            if x.get('atlas'):
                d = os.path.join(LS.TWIGS, x['atlas'], 'textures')
                files.extend(os.path.join(d, x[k]) for k in ('top', 'bottom', 'bump') if x.get(k))
            if x.get('dir'):
                d = os.path.join(work, 'downloads', x['dir'])
                files.extend(os.path.join(d, n) for n in (os.listdir(d) if os.path.isdir(d) else []))
            for v in x.values():
                walk(v)
        elif isinstance(x, (list, tuple)):
            for v in x:
                walk(v)
    walk(sp)
    import scipy
    import PIL
    code = CD.digest(sys.modules[__name__], 'build_species', extra=(np.__version__, scipy.__version__, PIL.__version__))
    return hashlib.sha256(json.dumps([code, sp, colours.get(sid), CD.files(files), bool(ktx)], sort_keys=True,
                                     default=repr).encode('utf-8')).hexdigest()


def build_one(sid, sp, work, colours, ktx, force=False):
    """One species' layers (a worker process's job): made again only when what they are made of changed and their
    files are all there (work/cache/<species>.json keeps the inputs' digest and the records)."""
    key = species_inputs(sid, sp, work, colours, ktx)
    memo = os.path.join(work, 'cache', sid + '.json')
    if not force and os.path.exists(memo):
        with open(memo, encoding='utf-8') as f:
            got = json.load(f)
        outs = [os.path.join(work, 'pbr', sid, 'atlas.json'), os.path.join(work, 'build', '%s_under.png' % sid)] + [
            os.path.join(work, 'layers', r['name'] + sfx) for r in got['records'] for sfx in ('_d.png', '_n.png')] + [
            os.path.join(work, 'pbr', sid, '%s_leaf%s.png' % (sid, m[0])) for m in KTX_MAPS] + [
            os.path.join(work, 'pbr', sid, '%s_leaf%s.ktx2' % (sid, m[0])) for m in KTX_MAPS if ktx]
        if got.get('key') == key and all(os.path.exists(f) for f in outs):
            print('%s (%s): unchanged' % (sid, LS.LATIN[sid]), flush=True)
            return got['records'], got['entry']
    print('%s (%s)' % (sid, LS.LATIN[sid]), flush=True)
    recs, entry = build_species(sid, sp, work, colours, ktx)
    os.makedirs(os.path.dirname(memo), exist_ok=True)
    save_json(dict(key=key, records=recs, entry=entry), memo)
    return recs, entry


def default_jobs():
    """The species built at once: a core each, and about 4 GB of free memory each (a species builds its parts on
    threads)."""
    try:
        import ctypes

        class Status(ctypes.Structure):
            _fields_ = [('length', ctypes.c_ulong), ('load', ctypes.c_ulong), ('total', ctypes.c_ulonglong),
                        ('avail', ctypes.c_ulonglong), ('page_total', ctypes.c_ulonglong),
                        ('page_avail', ctypes.c_ulonglong), ('virtual_total', ctypes.c_ulonglong),
                        ('virtual_avail', ctypes.c_ulonglong), ('extended', ctypes.c_ulonglong)]
        st = Status(length=ctypes.sizeof(Status))
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(st))
        by_memory = int(st.avail / 4e9)
    except (AttributeError, OSError):
        by_memory = 4
    return max(1, min(os.cpu_count() or 1, by_memory))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('work')
    ap.add_argument('--jobs', type=int, default=0, help='species built at once (by the cores and the free memory)')
    ap.add_argument('--force', action='store_true', help='make every species again, changed or not')
    ap.add_argument('--only')
    ap.add_argument('--no-ktx', action='store_true')
    ap.add_argument('--components')
    ap.add_argument('--min', type=int, default=4000)
    ap.add_argument('--ktx-only', action='store_true',
                    help='only the master sets there are: their base colour brought to July, and their KTX2')
    ap.add_argument('--scan')
    ap.add_argument('--preview')
    ap.add_argument('--opts', default='{}')
    o = ap.parse_args()
    o.jobs = o.jobs or default_jobs()
    if o.ktx_only:
        colours = july_colours()
        sids = [sid for sid in sorted(os.listdir(os.path.join(o.work, 'pbr')))
                if not o.only or sid in o.only.split(',')]

        def one(sid):
            g = tint_master(sid, o.work, hexlin(colours[sid])) if sid in colours else None
            make_ktx(sid, o.work)
            return g

        with concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
            for sid, g in zip(sids, pool.map(one, sids)):
                print('ktx2 %s%s' % (sid, '' if g is None else ' (base colour gain %s)' % np.round(g, 3).tolist()),
                      flush=True)
        return
    if o.scan:
        scan_components(o.work, o.scan, o.min, o.preview, json.loads(o.opts))
        return
    if o.components:
        components(o.components, o.min)
        return
    for sub in ('layers', 'build', 'pbr'):
        os.makedirs(os.path.join(o.work, sub), exist_ok=True)
    path = os.path.join(o.work, 'layers.json')
    old = json.load(open(path, encoding='utf-8')) if os.path.exists(path) else dict(layers=[], species={})
    only = set(o.only.split(',')) if o.only else None
    keep = lambda sid: only is not None and sid not in only  # noqa: E731
    records = [r for r in old['layers'] if keep(r['species'])]
    species = {k: v for k, v in old['species'].items() if keep(k)}
    colours = july_colours()
    table = LS.species()
    todo = [sid for sid in LS.ORDER if sid not in LS.SHARED and sid in table and not (only and sid not in only)]
    # Every species in a process of its own (each writes only its own files), the largest at once that memory allows;
    # the results taken in the species' order.
    with concurrent.futures.ProcessPoolExecutor(max(1, min(o.jobs, len(todo)))) as pool:
        runs = {sid: pool.submit(build_one, sid, table[sid], o.work, colours, not o.no_ktx, o.force) for sid in todo}
        for sid in todo:
            recs, entry = runs[sid].result()
            records += recs
            species[sid] = entry
    for sid, alias in LS.SHARED.items():
        species[sid] = dict(latin=LS.LATIN.get(sid, sid), shares=alias, note='wears the shrub species %s\'s leaf layers '
                            '(tree_leaf_botany.SHARED)' % alias)
    missing = [s for s in LS.ORDER if s not in species]
    if missing:
        print('without layers: %s' % ', '.join(missing))
    records.sort(key=lambda r: r['name'])
    doc = dict(convention='tools/shrubs/textures/README_leaf.md (layers 512 x 512: layers/<name>_d.png, _n.png)',
               square='the element (length_cm x width_cm) spans v 0.016..0.984 and u 0.03..0.97; box_mm is the whole '
                      'square',
               layers=records, species={s: species[s] for s in LS.ORDER if s in species})
    save_json(doc, path)
    # Every source, with its licence.
    srcs = {}
    for r in records:
        for s in r['sources']:
            k = s.get('dir') or '%s/%s' % (s['atlas'], s['top'])
            e = srcs.setdefault(k, dict((kk, vv) for kk, vv in s.items() if kk != 'box'))
            e.setdefault('species', [])
            if r['species'] not in e['species']:
                e['species'].append(r['species'])
    save_json(dict(sources=srcs), os.path.join(o.work, 'sources.json'))


if __name__ == '__main__':
    main()
