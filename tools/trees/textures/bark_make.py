# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The new trees' bark from photoscans (docs/dead-air/TREES_TEXTURES.md, "Bark"): a seamless, delit tile per bark
of bark_table.py.

    python tools/trees/textures/bark_make.py [--only a,b] [--no-ktx] [--inspect] [--collect]

Per texture, into WORK/textures/bark:
    master/<name>.png, _n.png, _rma.png (2048 px: the material set of docs/dead-air/TEXTURE_MAPS.md) and the same as
        KTX2 (tools/graphics/ktx2.py make)
    layer/<name>_d.png, _n.png (1024 px, the engine's bark layer as tools/shrubs/textures/README_bark.md says)
    layers.json (every layer: name, species, zone, metres, mean), measures.json (what the tiles measure),
    sources.json (every source used: url, licence, author)

The steps: the source's crop chosen (the window of the zone, the square of least large-scale blotching in it) and
scaled to the tile's physical size; the relief from the scan's normals (Poisson integration: millimetres) or, for a
plain photograph, from its luminance; the photograph's light taken out (the directional shading the normals explain,
the occlusion the relief explains, the gradients and blotches larger than a fifth of the tile); the tile made seamless
by minimum-error cuts through an overlap on both axes (the cut follows fissures and plate edges); the maps made from
the periodic tile (the relief integrated again, the ambient occlusion by horizons, roughness, the lichen mask); the
albedo graded toward the species' photographed bark.

Orientation: u round the stem to the right, v along it; row 0 of every picture is the lower end (the source's
picture is flipped), the normal's G along +v (down the picture), R along +u.
"""
import json
import math
import os
import subprocess
import sys
import time

import numpy as np
from PIL import Image
from scipy import fft as sfft
from scipy import ndimage

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bark_table as T  # noqa: E402

N = 2048
NL = 1024
OV = 256
WORK = T.WORK
KTX2 = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
                    'graphics', 'ktx2.py')
LUMA = np.array([0.2126, 0.7152, 0.0722], np.float32)


# ------------------------------------------------------------------------------------------------------------------
# Pictures
# ------------------------------------------------------------------------------------------------------------------

def to_lin(a):
    return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4).astype(np.float32)


def to_srgb(a):
    a = np.clip(a, 0.0, 1.0)
    return np.where(a <= 0.0031308, 12.92 * a, 1.055 * np.power(a, 1.0 / 2.4) - 0.055).astype(np.float32)


def read(path, mode='RGB'):
    return np.asarray(Image.open(path).convert(mode), np.float32) / 255.0


def save_png(a, path):
    a = np.clip(np.round(np.asarray(a, np.float64) * 255.0), 0, 255).astype(np.uint8)
    tmp = path + '.tmp.png'
    Image.fromarray(a).save(tmp, format='PNG')
    os.replace(tmp, path)


def save_json(obj, path):
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(obj, f, indent=1, ensure_ascii=False)
    os.replace(tmp, path)


def resize(a, size):
    """Lanczos resampling of every channel (float), size = (width, height)."""
    if a.ndim == 2:
        return np.asarray(Image.fromarray(a.astype(np.float32), 'F').resize(size, Image.LANCZOS), np.float32)
    return np.dstack([resize(a[..., c], size) for c in range(a.shape[2])])


def gauss(a, s, wrap=False):
    if s <= 0:
        return a
    if a.ndim == 3:
        return np.dstack([gauss(a[..., c], s, wrap) for c in range(a.shape[2])])
    if wrap:
        # A periodic Gaussian through the FFT (the tile wraps).
        h, w = a.shape
        fy = sfft.fftfreq(h)[:, None]
        fx = sfft.rfftfreq(w)[None, :]
        k = np.exp(-2.0 * (math.pi * s) ** 2 * (fx * fx + fy * fy))
        return sfft.irfft2(sfft.rfft2(a) * k, s=a.shape).astype(np.float32)
    if s > 12.0:
        # A wide blur on a reduced picture: a kernel of hundreds of taps over millions of pixels is minutes.
        f = int(s / 4.0)
        h, w = a.shape
        hh, ww = -(-h // f) * f, -(-w // f) * f
        p = np.pad(a, ((0, hh - h), (0, ww - w)), mode='reflect')
        small = p.reshape(hh // f, f, ww // f, f).mean(axis=(1, 3))
        small = ndimage.gaussian_filter(small, s / f, mode='reflect')
        big = ndimage.zoom(small, f, order=1, mode='nearest', grid_mode=True)
        return big[:h, :w].astype(np.float32)
    return ndimage.gaussian_filter(a, s, mode='reflect').astype(np.float32)


def luma(c):
    return np.maximum(c @ LUMA, 1e-5)


# ------------------------------------------------------------------------------------------------------------------
# Relief
# ------------------------------------------------------------------------------------------------------------------

def integrate_neumann(gx, gy):
    """Height whose gradient is closest to (gx, gy) per pixel (d/dcol, d/drow), Neumann borders (a DCT solver)."""
    h, w = gx.shape
    f = np.zeros_like(gx)
    f[:, 1:] += gx[:, 1:] - gx[:, :-1]
    f[:, 0] += gx[:, 0]
    f[1:, :] += gy[1:, :] - gy[:-1, :]
    f[0, :] += gy[0, :]
    F = sfft.dctn(f, type=2, norm='ortho')
    yy = np.cos(np.pi * np.arange(h) / h)[:, None]
    xx = np.cos(np.pi * np.arange(w) / w)[None, :]
    den = 2.0 * xx + 2.0 * yy - 4.0
    den[0, 0] = 1.0
    F = F / den
    F[0, 0] = 0.0
    return sfft.idctn(F, type=2, norm='ortho').astype(np.float32)


def integrate_periodic(gx, gy):
    """Height of a periodic gradient field (Frankot-Chellappa)."""
    h, w = gx.shape
    fy = sfft.fftfreq(h)[:, None]
    fx = sfft.fftfreq(w)[None, :]
    # Central differences' transfer functions keep the integration consistent with the maps' own gradients.
    dx = 1j * np.sin(2 * math.pi * fx)
    dy = 1j * np.sin(2 * math.pi * fy)
    den = np.abs(dx) ** 2 + np.abs(dy) ** 2
    den[0, 0] = 1.0
    Z = (np.conj(dx) * sfft.fft2(gx) + np.conj(dy) * sfft.fft2(gy)) / den
    Z[0, 0] = 0.0
    return np.real(sfft.ifft2(Z)).astype(np.float32)


def slopes(nrm):
    nz = np.clip(nrm[..., 2], 0.15, 1.0)
    return -nrm[..., 0] / nz, -nrm[..., 1] / nz


def central_slopes(h, mm_px):
    """The periodic relief's slopes (d/dcol, d/drow) by central differences, as integrate_periodic inverts them."""
    return (np.roll(h, -1, 1) - np.roll(h, 1, 1)) / (2.0 * mm_px), (np.roll(h, -1, 0) - np.roll(h, 1, 0)) / (2.0 * mm_px)


def horizon_ao(h, mm_px, radius_mm, dirs=12):
    """Ambient occlusion of a periodic height field (mm) by horizons: for each direction the steepest rise within the
    radius, the occluded share of the hemisphere sin(elevation); cosine-weighted mean over the directions."""
    occ = np.zeros_like(h)
    steps = []
    r = 1.0
    while r * mm_px <= radius_mm:
        steps.append(r)
        r = r * 1.45 + 0.5
    for k in range(dirs):
        a = 2.0 * math.pi * (k + 0.5) / dirs
        dx, dy = math.cos(a), math.sin(a)
        best = np.zeros_like(h)
        for s in steps:
            ox, oy = int(round(dx * s)), int(round(dy * s))
            if ox == 0 and oy == 0:
                continue
            dist = math.hypot(ox, oy) * mm_px
            best = np.maximum(best, (np.roll(h, (-oy, -ox), (0, 1)) - h) / dist)
        el = np.arctan(best)
        occ += np.sin(el) ** 2
    return (1.0 - occ / dirs).astype(np.float32)


# ------------------------------------------------------------------------------------------------------------------
# Seamless tile: minimum-error cuts through an overlap
# ------------------------------------------------------------------------------------------------------------------

def _dp_path(E, start=None, end_near=None):
    """Minimum-cost path through E (rows x cols) from the first row to the last, one column step a row at most."""
    rows, cols = E.shape
    big = 1e9
    cost = np.full(cols, big, np.float64)
    if start is None:
        cost[:] = E[0]
    else:
        cost[start] = E[0, start]
    back = np.zeros((rows, cols), np.int16)
    idx = np.arange(cols)
    for i in range(1, rows):
        left = np.concatenate([[big], cost[:-1]])
        right = np.concatenate([cost[1:], [big]])
        stack = np.stack([left, cost, right])
        j = np.argmin(stack, axis=0)
        cost = stack[j, idx] + E[i]
        back[i] = j - 1
    if end_near is None:
        p = int(np.argmin(cost))
    else:
        lo, hi = max(0, end_near - 1), min(cols, end_near + 2)
        p = lo + int(np.argmin(cost[lo:hi]))
    path = np.zeros(rows, np.int32)
    for i in range(rows - 1, -1, -1):
        path[i] = p
        p = p + back[i, p] if i > 0 else p
    return path


def _band_mask(path, o, feather):
    """1 left of the cut (the far side's continuation), 0 right of it, feathered across."""
    cols = np.arange(o)[None, :]
    m = (cols < path[:, None]).astype(np.float32)
    if feather > 0:
        m = ndimage.gaussian_filter1d(m, feather, axis=1, mode='nearest')
    return m


def seam_cost(A, wts):
    return lambda P, Q: (((P - Q) ** 2) * wts).sum(-1)


def wrap_cols(A, S, o, cost, periodic_rows=False):
    """A (rows, S + o, C) -> (rows, S, C), seamless across the column wrap."""
    L = A[:, :o]
    R = A[:, S:S + o]
    E = cost(L, R).astype(np.float64)
    # The cut keeps clear of the band's edges: the tile's first column must be the far side's, its o-th its own.
    edge = np.ones(o)
    edge[:6] = edge[-6:] = 50.0
    E = E * edge[None, :] + 1e-6
    if periodic_rows:
        rows = E.shape[0]
        twice = np.concatenate([E, E], 0)
        p2 = _dp_path(twice)
        start = int(p2[rows])
        path = _dp_path(E, start=start, end_near=start)
    else:
        path = _dp_path(E)
    m = _band_mask(path, o, 2.5)[..., None]
    out = A[:, :S].copy()
    out[:, :o] = R * m + L * (1.0 - m)
    return out


def make_seamless(A, S, o, wts):
    cost = seam_cost(A, wts)
    B = wrap_cols(A, S, o, cost)                       # (S + o, S, C)
    Bt = np.transpose(B, (1, 0, 2))                    # (S, S + o, C): columns are rows now
    Ct = wrap_cols(Bt, S, o, cost, periodic_rows=True)
    return np.transpose(Ct, (1, 0, 2))


def seam_rank(a):
    """The percentile of the step across the wrap among all the neighbouring columns' (x) and rows' (y) steps."""
    a = np.asarray(a, np.float64)
    if a.ndim == 2:
        a = a[..., None]
    cx = np.abs(np.roll(a, -1, axis=1) - a).mean(axis=(0, 2))
    cy = np.abs(np.roll(a, -1, axis=0) - a).mean(axis=(1, 2))
    return 100.0 * (cx < cx[-1]).mean(), 100.0 * (cy < cy[-1]).mean()


# ------------------------------------------------------------------------------------------------------------------
# Periodic noise (the lichen's patches)
# ------------------------------------------------------------------------------------------------------------------

def band_noise(rng, n, lo_px, hi_px):
    w = rng.standard_normal((n, n)).astype(np.float32)
    fy = sfft.fftfreq(n)[:, None]
    fx = sfft.rfftfreq(n)[None, :]
    f = np.sqrt(fx * fx + fy * fy)
    k = np.exp(-2.0 * (math.pi * lo_px) ** 2 * f * f) - np.exp(-2.0 * (math.pi * hi_px) ** 2 * f * f)
    a = sfft.irfft2(sfft.rfft2(w) * k, s=(n, n)).astype(np.float32)
    return (a - a.mean()) / (a.std() + 1e-9)


def level(a, share):
    """The threshold above which `share` of a lies."""
    if share <= 0:
        return np.inf
    return float(np.quantile(a, 1.0 - min(share, 1.0)))


def lichen_mask(rng, ao, nrm, rough, susc, mm_px, fresh=None):
    """Discrete patches of 1-5 cm over a third of the susceptibility, seeking the fissures' edges and flat old bark,
    shunning the glossy; 0 elsewhere (README_bark.md)."""
    n = ao.shape[0]
    cav = 1.0 - ao
    edge = np.clip(3.0 * gauss(cav, 8.0 / mm_px, True) - 2.0 * cav, 0.0, 1.0)
    edge = np.clip(edge / (np.quantile(edge, 0.98) + 1e-6), 0.0, 1.0)
    flat = np.clip(nrm[..., 2], 0.0, 1.0) ** 6
    noise = band_noise(rng, n, 4.0 / mm_px, 25.0 / mm_px) + 0.35 * band_noise(rng, n, 1.5 / mm_px, 4.0 / mm_px)
    s = noise + 0.6 * gauss(edge, 6.0 / mm_px, True) + 0.3 * flat + 1.2 * (rough - 0.8)
    if fresh is not None:
        s = s - 3.0 * fresh
    t = level(s, susc / 3.0)
    m = np.clip((s - t) / 0.5, 0.0, 1.0)
    m = np.where(m > 0, 0.7 + 0.3 * m, 0.0) * (1.0 - 0.4 * np.clip((cav - 0.4) / 0.3, 0.0, 1.0))
    return np.clip(m, 0.0, 1.0).astype(np.float32)


# ------------------------------------------------------------------------------------------------------------------
# One texture
# ------------------------------------------------------------------------------------------------------------------

def choose_crop(Y, side, region, at=None):
    """The square (side px) inside the region whose large-scale luminance is the most even (no dominant blotch)."""
    H, W = Y.shape
    x0, y0, x1, y1 = [int(round(v)) for v in (region[0] * W, region[1] * H, region[2] * W, region[3] * H)]
    if x1 - x0 < side or y1 - y0 < side:
        raise ValueError('the region (%d x %d px) is smaller than the crop (%d px)' % (x1 - x0, y1 - y0, side))
    if at is not None:
        cx = x0 + int(round(at[0] * (x1 - x0 - side)))
        cy = y0 + int(round(at[1] * (y1 - y0 - side)))
        return cx, cy
    small = 4.0
    f = max(1, int(side / 160))
    Ys = Y[::f, ::f]
    L = np.log(Ys)
    low = gauss(L, side / f / 8.0)
    mid = gauss(L, side / f / 40.0)
    best, pos = None, (x0, y0)
    step = max(1, side // 10)
    for cy in range(y0, y1 - side + 1, step):
        for cx in range(x0, x1 - side + 1, step):
            sl = (slice(cy // f, (cy + side) // f), slice(cx // f, (cx + side) // f))
            blot = float(low[sl].std())
            # Outliers: features far off the crop's own spread at a scale of a few centimetres (knots, scars).
            dev = mid[sl] - low[sl]
            out = float((np.abs(dev) > small * dev.std()).mean()) * 20.0
            s = blot + out
            if best is None or s < best:
                best, pos = s, (cx, cy)
    return pos


# How a photographed relief's octaves grow with their width (1: every octave as steep as its contrast).
RELIEF_RISE = 0.9


def build(t, rng_seed=0, ktx=True, inspect=False):
    t0 = time.time()
    src = T.load_source(t['src'])
    col, nrm, mm_src = src['color'], src.get('normal'), t.get('mm_px') or src['mm_px']
    # A photograph's crushed shadows are pure black: no logarithm of them.
    col = np.maximum(col, 1e-3)
    if t.get('rot'):
        k = t['rot']
        col = np.rot90(col, k)
        if nrm is not None:
            nrm = np.rot90(nrm, k).copy()
            for _ in range(k % 4):
                # A quarter turn counter-clockwise: the old +x points up the picture, the old +y to the left.
                nrm = np.dstack([-nrm[..., 1], nrm[..., 0], nrm[..., 2]])
    for (x0, y0, x1, y1, dx, dy) in t.get('patches', []):
        # A scar or a knot no tile may repeat: covered by bark from beside it, feathered in.
        w = np.zeros((y1 - y0, x1 - x0), np.float32)
        f = max(4, min(x1 - x0, y1 - y0) // 6)
        w[f:-f, f:-f] = 1.0
        w = ndimage.gaussian_filter(w, f / 2.0)[..., None]
        col = col.copy()
        col[y0:y1, x0:x1] = col[y0 + dy:y1 + dy, x0 + dx:x1 + dx] * w + col[y0:y1, x0:x1] * (1.0 - w)
        if nrm is not None:
            nrm = nrm.copy()
            nrm[y0:y1, x0:x1] = nrm[y0 + dy:y1 + dy, x0 + dx:x1 + dx] * w + nrm[y0:y1, x0:x1] * (1.0 - w)
    metres = float(t['metres'])
    side_src = int(round(metres * 1000.0 * (N + OV) / N / mm_src))
    Y = luma(col)
    cx, cy = choose_crop(Y, side_src, t.get('region', (0, 0, 1, 1)), t.get('at'))
    n = N + OV
    sl = (slice(cy, cy + side_src), slice(cx, cx + side_src))
    # Lanczos rings below zero beside black furrows.
    c = np.maximum(resize(col[sl], (n, n)), 1e-3)
    mm = metres * 1000.0 / N
    # The lower end to row 0 (the source's top is up the trunk).
    c = c[::-1].copy()
    if nrm is not None:
        q = resize(nrm[sl], (n, n))[::-1].copy()
        q = q / np.maximum(np.linalg.norm(q, axis=-1, keepdims=True), 1e-6)
        if t.get('nstr', 1.0) != 1.0:
            q[..., :2] *= t['nstr']
            q = q / np.linalg.norm(q, axis=-1, keepdims=True)
        # The source's G pointed up its picture, up the trunk: +v, down the flipped picture - the rows' direction.
        gx, gy = slopes(q)
        h = integrate_neumann(gx * mm, gy * mm)
    else:
        # A photograph's relief from its luminance, octave by octave, each the taller the wider it is, as a scan's: the
        # ridges stand and their grain only roughens them (every octave at the photograph's own contrast, the grain's
        # slopes outdid the ridges' three times over and the bark lit up as sandpaper).
        s = 0.4
        L = gauss(np.log(luma(c)), max(1.0, s / mm))
        band = np.zeros_like(L)
        while s < 25.0:
            wide = gauss(np.log(luma(c)), max(1.0, 2.0 * s / mm))
            band += (L - wide) * (s / 12.8) ** RELIEF_RISE
            L, s = wide, 2.0 * s
        if t.get('invert'):
            band = -band
        h = band / (band.std() + 1e-6) * t.get('relief_mm', 3.0) / 2.5
        q = None
    # The photograph's light: shading the normals explain (a directional key light), the occlusion the relief
    # explains, gradients and blotches larger than a fifth of the tile.
    stats = {}
    hp = h - gauss(h, 40.0 / mm)
    ao0 = horizon_ao(hp, mm, t.get('ao_mm', 25.0))
    Lc = np.log(luma(c))
    if q is not None:
        r = Lc - gauss(Lc, 30.0 / mm)
        Xm = np.stack([q[..., 0].ravel(), q[..., 1].ravel(), np.ones(q[..., 0].size)], 1)[::7]
        coef, *_ = np.linalg.lstsq(Xm, r.ravel()[::7], rcond=None)
        shade = coef[0] * q[..., 0] + coef[1] * q[..., 1]
        Lc = Lc - t.get('unshade', 1.0) * (shade - shade.mean())
        stats['key_light'] = [round(float(coef[0]), 3), round(float(coef[1]), 3)]
    photo = t['src'].startswith('wm:')
    k_occ = t.get('occ', 0.5)
    Lc = Lc - k_occ * np.log(np.clip(ao0, 0.4, 1.0))
    lowL = gauss(Lc, n / 10.0)
    Lc = Lc - t.get('flat', 1.0) * (lowL - lowL.mean())
    # Memorable features (a white lichen fleck, a knot hole) repeat visibly: their excess over the bark's own spread
    # at a few centimetres is softened, the bright ones more than the dark (a fissure is the bark's own).
    band = Lc - gauss(Lc, 20.0 / mm)
    sd = 1.4826 * float(np.median(np.abs(band - np.median(band))))
    # A photograph's shadows and highlights are the light's more than the bark's: softened sooner.
    hi, lo = t.get('clip_hi', 1.6 if photo else 2.0) * sd, t.get('clip_lo', 1.6 if photo else 3.0) * sd
    soft = np.where(band > hi, hi + (band - hi) * 0.35, np.where(band < -lo, -lo + (band + lo) * 0.5, band))
    Lc = Lc + (soft - band)
    if photo:
        # A photograph's furrows are dark mostly from shade, which the occlusion map carries: its shadows lifted.
        md = float(np.median(Lc))
        d = Lc - md
        Lc = md + np.where(d < 0, d * t.get('shadow', 0.5), d * t.get('light', 0.85))
    # The contrast evened out over the tile at a hand's scale: a patch of busier or calmer bark is what the eye
    # finds again in the next tile.
    band = Lc - gauss(Lc, 40.0 / mm)
    en = np.sqrt(gauss(band * band, 80.0 / mm) + 1e-6)
    Lc = Lc - band + band * (float(en.mean()) / en) ** t.get('eq', 0.5)
    # Chroma: the photograph's colour noise (JPEG chroma, the upsampling) blurred, the blotches flattened, the
    # saturation of what is left compressed a little.
    ch = np.log(np.maximum(c, 1e-5)) - np.log(luma(c))[..., None]
    ch = gauss(ch, max(1.0, 0.8 * mm_src / mm))
    lowc = gauss(ch, n / 6.0)
    ch = ch - t.get('flat_chroma', 0.7) * (lowc - lowc.mean(axis=(0, 1)))
    midc = gauss(ch, 40.0 / mm)
    ch = ch - t.get('flat_mid', 0.4) * (midc - gauss(midc, n / 6.0))
    med = np.median(ch.reshape(-1, 3), axis=0)
    ch = med + t.get('sat', 0.8) * (ch - med)
    c = np.exp(ch + Lc[..., None]).astype(np.float32)
    # Seamless tile (colour, normals, relief).
    stack = [np.log(np.maximum(c, 1e-4)), h[..., None] / max(float(h.std()), 1e-3)]
    wts = [np.ones(3) * 1.0, np.ones(1) * 0.3]
    if q is not None:
        stack.append(q)
        wts.append(np.array([2.0, 2.0, 0.0]))
    A = np.concatenate(stack, -1).astype(np.float32)
    tile = make_seamless(A, N, OV, np.concatenate(wts).astype(np.float32))
    c = np.exp(tile[..., :3])
    if q is not None:
        q = tile[..., 4:7]
        q = q / np.maximum(np.linalg.norm(q, axis=-1, keepdims=True), 1e-6)
        gx, gy = slopes(q)
        h = integrate_periodic(gx * mm, gy * mm)
    else:
        h = tile[..., 3] * max(float(h.std()), 1e-3)
        gx, gy = central_slopes(h, mm)
    # Bark has no relief wider than its plates: what the integration leaves at larger scales is the normals' bias. It
    # leaves the relief and the normals alike, and so does the slopes' mean, a tilt no periodic relief has: the
    # tile's normals average to flat, and the normals and the relief stay one surface.
    low = gauss(h, t.get('h_hp_mm', 40.0) / mm, True)
    h = h - low
    lx, ly = central_slopes(low, mm)
    gx, gy = gx - float(gx.mean()) - lx, gy - float(gy.mean()) - ly
    q = np.dstack([-gx, -gy, np.ones_like(gx)])
    q = (q / np.linalg.norm(q, axis=-1, keepdims=True)).astype(np.float32)
    return finish(t, c, q, h, mm, mm_src, n, cx, cy, side_src, stats, t0, rng_seed, ktx, inspect)


def finish(t, c, q, h, mm, mm_src, n, cx, cy, side_src, stats, t0, rng_seed, ktx, inspect):
    if t.get('depth'):
        # The scan's normals understate or overstate the relief: scale it to the measured depth (p2-p98, mm).
        d = float(np.quantile(h, 0.98) - np.quantile(h, 0.02))
        h = h * (t['depth'] / max(d, 1e-3))
    # Residual blotches of the periodic tile.
    Lt = np.log(luma(c))
    lowt = gauss(Lt, N / 12.0, True)
    c = c * np.exp(-0.6 * (lowt - lowt.mean()))[..., None]
    hp = h - gauss(h, 60.0 / mm, True)
    ao = horizon_ao(hp, mm, t.get('ao_mm', 25.0))
    # A photograph's relief is guessed from its own shading, which its albedo keeps: its occlusion is weakened.
    photo = t['src'].startswith('wm:')
    ao = ao ** t.get('ao_pow', 0.6 if photo else 1.0)
    # Grade toward the species' photographed bark: the median of albedo x occlusion (as a photo sees it).
    c = grade(c, ao, t, stats)
    c = np.clip(c, 0.0, 1.0)
    # Surface maps.
    hn = (h - np.quantile(h, 0.005)) / max(float(np.quantile(h, 0.995) - np.quantile(h, 0.005)), 1e-6)
    hn = np.clip(hn, 0.0, 1.0)
    base_r = t.get('rough', 0.85)
    Ln = np.log(luma(c))
    rough = base_r + 0.12 * (1.0 - ao) - 0.05 * (hn - 0.5) - 0.04 * np.clip((Ln - Ln.mean()) / (Ln.std() + 1e-6), -2, 2)
    rough = np.clip(rough, 0.25, 1.0).astype(np.float32)
    gloss = 1.0 - rough
    rng = np.random.default_rng(rng_seed)
    lich = lichen_mask(rng, ao, q, rough, t.get('susc', 0.4), mm)
    # Outputs.
    name = t['name']
    md = os.path.join(WORK, 'master')
    ld = os.path.join(WORK, 'layer')
    os.makedirs(md, exist_ok=True)
    os.makedirs(ld, exist_ok=True)
    alb = to_srgb(c)
    save_png(np.dstack([alb, np.ones_like(ao)]), os.path.join(md, name + '.png'))
    save_png(0.5 + 0.5 * q, os.path.join(md, name + '_n.png'))
    save_png(np.dstack([rough, np.zeros_like(ao), ao, hn]), os.path.join(md, name + '_rma.png'))
    # The engine's layer at 1024: area-averaged colour, renormalised normals.
    cs = to_srgb(resize(c, (NL, NL)))
    aos = np.clip(resize(ao, (NL, NL)), 0.0, 1.0)
    cav = np.clip(aos, 0.3, 1.0)
    qs = resize(q, (NL, NL))
    qs = qs / np.maximum(np.linalg.norm(qs, axis=-1, keepdims=True), 1e-6)
    gs = np.clip(resize(gloss, (NL, NL)), 0.0, 1.0)
    ls = np.clip(resize(lich, (NL, NL)), 0.0, 1.0)
    save_png(np.dstack([cs, cav]), os.path.join(ld, name + '_d.png'))
    save_png(np.dstack([0.5 + 0.5 * qs[..., 0], 0.5 + 0.5 * qs[..., 1], gs, ls]), os.path.join(ld, name + '_n.png'))
    if ktx:
        make_ktx(name)
    # Measures.
    meas = measure(c, ao, h, q, mm)
    meas.update(stats)
    meas['seam_rank'] = [round(v, 1) for v in seam_rank(alb)]
    meas['crop_px'] = [int(cx), int(cy), int(side_src)]
    meas['src_mm_px'] = round(mm_src, 4)
    meas['upsample'] = round(mm_src / mm, 2)
    meas['seconds'] = round(time.time() - t0, 1)
    if inspect:
        save_png(np.tile(alb, (2, 2, 1))[::2, ::2], os.path.join(WORK, 'inspect', name + '_2x2.png'))
    lin_mean = c.reshape(-1, 3).mean(0)
    mean = [int(round(v * 255)) for v in to_srgb(lin_mean)]
    return meas, mean


def grade(c, ao, t, stats):
    tgt = t.get('target')
    m = np.median((c * ao[..., None]).reshape(-1, 3), axis=0)
    stats['median_before'] = '#%02x%02x%02x' % tuple(int(round(v * 255)) for v in to_srgb(m))
    if not tgt:
        return c
    tl = to_lin(np.array([int(tgt[i:i + 2], 16) / 255.0 for i in (1, 3, 5)], np.float32))
    ym, yt = float(m @ LUMA), float(tl @ LUMA)
    k_l = float(np.clip(yt / ym, 0.3, 3.0)) ** t.get('grade_l', 1.0)
    cm, ct = m / ym, tl / yt
    # The hue moves toward the target's by a white balance of the median; each texel keeps its own difference.
    k_c = (ct / cm) ** t.get('grade_c', 0.75)
    out = c * (k_l * k_c)
    m2 = np.median((np.clip(out, 0, 1) * ao[..., None]).reshape(-1, 3), axis=0)
    stats['median_after'] = '#%02x%02x%02x' % tuple(int(round(v * 255)) for v in to_srgb(m2))
    stats['target'] = tgt
    return out


def measure(c, ao, h, q, mm):
    """What the tile says of itself: the bark's median colour in the ambient light, the fissure contrast (linear
    luminance p20 / p80), the dark share (under half the median), the anisotropy (horizontal over vertical
    gradients), the spacing of ridges or plates across the stem (twice the first minimum of the rows'
    autocorrelation) and the relief's depth (p2-p98, mm)."""
    Y = luma(c) * ao
    med = float(np.median(Y))
    out = dict(contrast=round(float(np.quantile(Y, 0.2) / np.quantile(Y, 0.8)), 3),
               dark=round(float((Y < 0.5 * med).mean()), 3))
    gx = np.abs(np.roll(Y, -1, 1) - Y).mean()
    gy = np.abs(np.roll(Y, -1, 0) - Y).mean()
    out['anisotropy'] = round(float(gx / gy), 2)
    rows = Y - Y.mean(axis=1, keepdims=True)
    F = np.fft.rfft(rows, axis=1)
    ac = np.fft.irfft((F * np.conj(F)).mean(0)).real
    ac = ac / ac[0]
    i = 1
    while i < len(ac) // 2 and ac[i] < ac[i - 1]:
        i += 1
    out['spacing_mm'] = round(2.0 * (i - 1) * mm, 1)
    out['depth_mm'] = round(float(np.quantile(h, 0.98) - np.quantile(h, 0.02)), 1)
    out['range_mm'] = round(float(np.quantile(h, 0.995) - np.quantile(h, 0.005)), 2)
    out['ao_mean'] = round(float(ao.mean()), 3)
    return out


def collect():
    """layers.json and measures.json from every texture's own record (meta/<name>.json): several builds may run at
    once, each writes only its own record."""
    layers, measures = [], {}
    for t in T.TEXTURES:
        p = os.path.join(WORK, 'meta', t['name'] + '.json')
        if not os.path.exists(p):
            continue
        r = json.load(open(p, encoding='utf-8'))
        layers.append(dict(name=t['name'], species=t['species'], zone=t['zone'], metres=t['metres'] * t.get('laid', 1.0),
                           mean=r['mean']))
        measures[t['name']] = r['measures']
    save_json(layers, os.path.join(WORK, 'layers.json'))
    save_json(measures, os.path.join(WORK, 'measures.json'))
    T.write_sources()


def make_ktx(name):
    """The master set as KTX2 (BC7 sRGB colour, BC5 normal, BC7 linear rma), each written through a temp name."""
    md = os.path.join(WORK, 'master')
    for suf, m in (('', 'color'), ('_n', 'normal'), ('_rma', 'rma')):
        p = os.path.join(md, name + suf)
        subprocess.run([sys.executable, KTX2, 'make', p + '.png', p + '.tmp.ktx2', '--map', m], check=True,
                       stdout=subprocess.DEVNULL)
        os.replace(p + '.tmp.ktx2', p + '.ktx2')


def main(argv):
    only = None
    if '--only' in argv:
        only = set(argv[argv.index('--only') + 1].split(','))
    ktx = '--no-ktx' not in argv
    inspect = '--inspect' in argv
    if inspect:
        os.makedirs(os.path.join(WORK, 'inspect'), exist_ok=True)
    os.makedirs(os.path.join(WORK, 'meta'), exist_ok=True)
    if '--ktx-only' in argv:
        for t in T.TEXTURES:
            if not only or t['name'] in only:
                make_ktx(t['name'])
                print('ktx', t['name'], flush=True)
        return
    if '--collect' not in argv:
        for i, t in enumerate(T.TEXTURES):
            if only and t['name'] not in only:
                continue
            meas, mean = build(t, rng_seed=i + 1, ktx=ktx, inspect=inspect)
            save_json(dict(mean=mean, measures=meas), os.path.join(WORK, 'meta', t['name'] + '.json'))
            print('%-18s %s' % (t['name'], json.dumps(meas)), flush=True)
    collect()


if __name__ == '__main__':
    main(sys.argv[1:])
