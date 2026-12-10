# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A grown tree's leaf layers from a scanned leaf atlas (The Grove's twig textures: the upper side, the underside and
the upper side's relief, one layout), in the leaf arrays' convention (tools/shrubs/textures/README_leaf.md):

- <name>_d.png: R the upper side's luminance over the blade's mean, x0.5 (128 = x1); G the vein mask (the veins'
  brightness over the blade round them); B the transmission (less on the veins); A the coverage;
- <name>_n.png: RG the tangent normal from the relief; B the gloss; A the underside's luminance over the upper side's
  mean, x0.5.

Each leaf is cut from the atlas (--leaf x0,y0,x1,y1 in the atlas's pixels, y down; the petiole at the bottom), turned
along its midrib and stretched over the square: the petiole's end at v 0.016, the tip at 0.984 (the first rows are the
base), the blade's breadth over u 0.03..0.97 about the middle of its width. So every layer's square is its element:
leaf_fit = 1/0.968, 1/0.94, 0.016/0.968 and the cover (grove_convert.py's leaves are measured the same way).

Writes the PNGs into <build dir>, the layers' names, hull and fit into <grown.json> under --species, and with --arrays
puts the layers into the leaf arrays (shrub_leaf_d.dds, shrub_leaf_n.dds) right after the manifest's layers: the grown
layers' slices replaced, the rest of each array as it is (tools/shrubs/textures/build_arrays.py appends the same layers
when it builds the arrays whole).

Usage: python -I grove_layers.py <atlas dir> <build dir> <grown.json> --species <id> --leaf x0,y0,x1,y1 [--leaf ...]
       [--prefix grove_oak] [--arrays <textures/da>]"""
import argparse
import json
import os
import struct
import subprocess
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
TEX = os.path.join(HERE, '..', '..', 'shrubs', 'textures')
sys.path.insert(0, TEX)
import build_arrays as BA  # noqa: E402

SIZE = 512
V0, V1, U0, U1 = 0.016, 0.984, 0.03, 0.97
FIT = [round(1.0 / (V1 - V0), 4), round(1.0 / (U1 - U0), 4), round(V0 / (V1 - V0), 4)]
GLOSS = 123
UNDER = 1.18


def luminance(rgb):
    return rgb[..., 0] * 0.2126 + rgb[..., 1] * 0.7152 + rgb[..., 2] * 0.0722


def cut(top, bottom, bump, box):
    """One leaf of the atlas over the square: the upper side's colour and coverage, the underside's colour and the
    relief, each 2x the square's size (averaged down after)."""
    x0, y0, x1, y1 = box
    a = top[y0:y1, x0:x1, 3] > 127
    lab, n = ndimage.label(a)
    if n == 0:
        raise SystemExit('no leaf in %s' % (box,))
    big = 1 + int(np.argmax(ndimage.sum(a, lab, range(1, n + 1))))
    ys, xs = np.nonzero(lab == big)
    p = np.stack([xs + x0 + 0.5, ys + y0 + 0.5], 1)
    c = p.mean(0)
    e1 = np.linalg.svd(p - c, full_matrices=False)[2][0]
    # (The tip up the atlas: the midrib from the petiole at the bottom.)
    if e1[1] > 0:
        e1 = -e1
    e2 = np.array([-e1[1], e1[0]])
    a1, a2 = (p - c) @ e1, (p - c) @ e2
    m1, M1 = a1.min(), a1.max()
    mid2, half = 0.5 * (a2.min() + a2.max()), 0.5 * (a2.max() - a2.min())
    S = SIZE * 2
    g = (np.arange(S) + 0.5) / S
    u, v = np.meshgrid(g, g)
    l1 = m1 + (v - V0) / (V1 - V0) * (M1 - m1)
    l2 = mid2 + (u - 0.5) / (0.5 * (U1 - U0)) * half
    X = c[0] + e1[0] * l1 + e2[0] * l2
    Y = c[1] + e1[1] * l1 + e2[1] * l2
    # (A light blur first: the atlas leaf is some three times the square's size.)
    sigma = max((M1 - m1) / S * 0.6, 0.0)

    def sample(img):
        img = img.astype(np.float32) / 255.0
        if sigma > 0.3:
            img = ndimage.gaussian_filter(img, (sigma, sigma, 0) if img.ndim == 3 else sigma)
        if img.ndim == 2:
            return ndimage.map_coordinates(img, [Y - 0.5, X - 0.5], order=1, mode='constant')
        return np.stack([ndimage.map_coordinates(img[..., k], [Y - 0.5, X - 0.5], order=1, mode='constant')
                         for k in range(img.shape[2])], -1)

    pad = int(max(M1 - m1, 2 * half) * 0.1) + 8
    ys0, ys1 = max(int(min(Y.min(), y0)) - pad, 0), min(int(max(Y.max(), y1)) + pad, top.shape[0])
    xs0, xs1 = max(int(min(X.min(), x0)) - pad, 0), min(int(max(X.max(), x1)) + pad, top.shape[1])
    X, Y = X - xs0, Y - ys0
    sub = lambda img: img[ys0:ys1, xs0:xs1]
    # (The coverage is the leaf's own: a neighbour's lobe inside the box is no part of it.)
    own = np.zeros(top.shape[:2], np.uint8)
    own[y0:y1, x0:x1] = np.where(lab == big, top[y0:y1, x0:x1, 3], 0)
    t = sample(sub(top))
    t[..., 3] = sample(sub(own))
    b = sample(sub(bottom))
    h = sample(sub(bump[..., 0]))
    return t, b, h, (M1 - m1) / (S * 0.968)


def down(x):
    return x.reshape(SIZE, 2, SIZE, 2, *x.shape[2:]).mean((1, 3))


def layer(t, b, h, px):
    """The two PNGs of one leaf (uint8 RGBA each)."""
    cov = t[..., 3]
    inside = cov > 0.5
    lt = luminance(t[..., :3])
    lb = luminance(b[..., :3])
    mean = float(lt[inside].mean())
    # The veins: the luminance over the blade's within a few texels (the scan's midrib and its main veins are pale).
    hp = lt - ndimage.gaussian_filter(lt, 6.0)
    k = np.quantile(np.maximum(hp[inside], 0.0), 0.97) + 1e-6
    vein = np.clip(hp / k * 0.47, 0.0, 1.0) * inside
    lum = np.clip(lt / mean, 0.55, 1.45)
    # (The underside as bright over the upper side as the procedural layers' oak, about 1.18: the scan's own is lit
    # apart; its detail kept.)
    under = np.clip(lb / max(float(lb[inside].mean()), 1e-4) * UNDER, 0.6, 1.6)
    # The relief's slope in texels of the square's grid; the normal at the leaf arrays' spread (about +-0.13).
    gy, gx = np.gradient(ndimage.gaussian_filter(h, 1.0))
    s = 0.13 / (np.quantile(np.abs(np.concatenate([gx[inside], gy[inside]])), 0.95) + 1e-6)
    nx, ny = -gx * s, gy * s
    nz = np.sqrt(np.maximum(1.0 - nx * nx - ny * ny, 0.05))
    nl = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny = nx / nl, ny / nl
    d = np.stack([lum * 0.5, vein, np.clip(250.0 / 255.0 - 0.55 * vein, 0.0, 1.0), cov], -1)
    n = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, np.full_like(nx, GLOSS / 255.0), under * 0.5], -1)
    d, n = down(d), down(n)
    a = d[..., 3]
    # (Outside the blade each channel takes the nearest covered texel's value: the mips' averages stay the blade's.)
    idx = ndimage.distance_transform_edt(a <= 0.5, return_distances=False, return_indices=True)
    for img in (d, n):
        for ch in range(4):
            if img is d and ch == 3:
                continue
            img[..., ch] = img[..., ch][idx[0], idx[1]]
    to8 = lambda x: np.clip(np.round(x * 255.0), 0, 255).astype(np.uint8)
    return to8(d), to8(n)


def put_arrays(arrays, names, build, manifest_layers):
    """The grown layers into the leaf arrays after the manifest's: encoded as build_arrays.py encodes them."""
    tools = BA.TOOLS
    for out_name, suffix, kw in (('shrub_leaf_d', '_d.png', ['--keep-coverage', '0.5']), ('shrub_leaf_n', '_n.png', [])):
        dst = os.path.join(arrays, out_name + '.dds')
        with open(dst, 'rb') as f:
            data = f.read()
        count = struct.unpack_from('<I', data, 140)[0]
        if count < manifest_layers:
            raise SystemExit('%s: %d slices, under the manifest\'s %d layers' % (out_name, count, manifest_layers))
        step = (len(data) - 148) // count
        tmp = os.path.join(build, 'enc')
        os.makedirs(tmp, exist_ok=True)
        args = ['-f', 'BC7_UNORM', '-m', '0', '--ignore-srgb', '-sepalpha'] + kw
        files = [os.path.join(build, n + suffix) for n in names]
        BA.run([os.path.join(tools, 'texconv.exe'), '-y'] + args + ['-o', tmp] + files)
        parts = []
        for f in files:
            with open(os.path.join(tmp, os.path.splitext(os.path.basename(f))[0] + '.dds'), 'rb') as fh:
                b = fh.read()
            if b[:140] != data[:140] or len(b) - 148 != step:
                raise SystemExit('%s: %s does not match the array\'s format' % (out_name, os.path.basename(f)))
            parts.append(b[148:])
        hdr = bytearray(data[:148])
        struct.pack_into('<I', hdr, 140, manifest_layers + len(parts))
        with open(dst + '.tmp', 'wb') as fh:
            fh.write(bytes(hdr))
            fh.write(data[148:148 + step * manifest_layers])
            for p in parts:
                fh.write(p)
        os.replace(dst + '.tmp', dst)
        print('%s: %d slices (%d grown)' % (out_name, manifest_layers + len(parts), len(parts)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('atlas')
    ap.add_argument('build')
    ap.add_argument('grown')
    ap.add_argument('--species', required=True)
    ap.add_argument('--leaf', action='append', required=True)
    ap.add_argument('--prefix', default='grove_oak')
    ap.add_argument('--arrays')
    o = ap.parse_args()
    files = sorted(os.listdir(o.atlas))
    pick = lambda key: Image.open(os.path.join(o.atlas, next(f for f in files if f.lower().endswith(key))))
    top = np.asarray(pick('top.png').convert('RGBA'))
    bottom = np.asarray(pick('bottom.png').convert('RGBA'))
    bump = np.asarray(pick('topbump.png').convert('RGBA'))
    os.makedirs(o.build, exist_ok=True)
    names, hw, cover = [], None, {}
    for k, box in enumerate(o.leaf):
        t, b, h, px = cut(top, bottom, bump, [int(x) for x in box.split(',')])
        d, n = layer(t, b, h, px)
        name = '%s_%s' % (o.prefix, 'abcdefgh'[k])
        Image.fromarray(d, 'RGBA').save(os.path.join(o.build, name + '_d.png'))
        Image.fromarray(n, 'RGBA').save(os.path.join(o.build, name + '_n.png'))
        names.append(name)
        w = BA.half_widths(d[..., 3])
        hw = w if hw is None else np.maximum(hw, w)
        cover[name] = round(float(d[..., 3].mean()) / 255.0, 4)
        m = d[..., 3] > 127
        print('%s: cover %.3f, R %s, G p95 %d, n A %d' % (name, cover[name], np.quantile(d[..., 0][m], [0.05, 0.5, 0.95]).astype(int).tolist(),
                                                     int(np.quantile(d[..., 1][m], 0.95)), int(np.median(n[..., 3][m]))))
    grown = {}
    if os.path.exists(o.grown):
        with open(o.grown) as f:
            grown = json.load(f)
    grown.setdefault('layers', {})
    for nm in names:
        grown['layers'][nm] = dict(cover=cover[nm])
    sp = grown.setdefault('species', {}).setdefault(o.species, {})
    sp['layers'] = names
    sp['leaf_hull'] = BA.fit_hull(hw)
    sp['leaf_fit'] = FIT + [round(float(np.mean([cover[x] for x in names])), 4)]
    with open(o.grown + '.tmp', 'w', newline='\n') as f:
        f.write(json.dumps(grown, indent=1, sort_keys=True) + '\n')
    os.replace(o.grown + '.tmp', o.grown)
    print('%s: hull %s, fit %s' % (o.species, sp['leaf_hull'], sp['leaf_fit']))
    if o.arrays:
        with open(os.path.join(TEX, 'leaf_manifest.json')) as f:
            nman = len(json.load(f)['layers'])
        order = [nm for nm in sorted(grown['layers'])]
        put_arrays(o.arrays, order, o.build, nman)


if __name__ == '__main__':
    main()
