# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Tileable bark texture sets of the procedural shrubs (docs/dead-air/SHRUBS.md, tools/shrubs/make_shrubs.py).

One tile is 6 x 6 cm of bark: image x = u, round the stem; image y = v, along it (row 0 at the lower end). The
engine wraps a whole number of tiles round each stem (r3/da_shrub_wood_vs.h), so every feature keeps its real size.

  build/bark/<type>_d.png   RGB albedo (sRGB, measured bark levels), A cavity (1 open, ~0.3-0.5 in deep fissures)
  build/bark/<type>_n.png   RG tangent normal (0.5 + 0.5 n; x toward +u, y toward +v), B gloss, A lichen mask
  bark_manifest.json        the types in layer order and each species' layer (build_arrays.py, make_shrubs.py)
  build/bark_sheet.png      review: each type 2x2 flat (v up) and on lit stems near and at play distance
  build/bark_crops.png      review: full-resolution crops, lit flat, cavity / gloss / lichen

The relief is a height field in millimetres; the normals, the cavity and the lichen mask are derived from it. All
fields are periodic (FFT noise, Voronoi cells on a torus, stamps wrapped at the edges): the tiles join without seams.

usage: make_bark_textures.py [--only type,type] [--inspect DIR]
"""
import argparse
import json
import os
import time
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, 'build')
OUT = os.path.join(BUILD, 'bark')
MANIFEST = os.path.join(HERE, 'bark_manifest.json')

N = 512
METRES = 0.06
MM = N / (METRES * 1000.0)


_KY = (np.fft.fftfreq(N) * N)[:, None]
_KX = (np.fft.rfftfreq(N) * N)[None, :]
_YY, _XX = np.mgrid[0:N, 0:N].astype(np.float64)
PX, PY = _XX + 0.5, _YY + 0.5


# ======================================================================================================
# Periodic fields
# ======================================================================================================

def _gauss(sx, sy):
    return np.exp(-2.0 * np.pi ** 2 * ((sx * _KX / N) ** 2 + (sy * _KY / N) ** 2))


def blur(a, s, sy=None):
    """Gaussian blur on the torus; sigma in mm."""
    f = _gauss(s * MM, (s if sy is None else sy) * MM)
    if a.ndim == 3:
        return np.stack([np.fft.irfft2(np.fft.rfft2(a[..., c]) * f, s=(N, N)) for c in range(a.shape[2])], -1)
    return np.fft.irfft2(np.fft.rfft2(a) * f, s=(N, N))


def norm(a):
    a = a - a.mean()
    return a / (a.std() + 1e-12)


def nz(r, sx, sy=None):
    """Smooth periodic noise of unit deviation; sx, sy: the feature's sigma in mm across and along the stem."""
    return norm(blur(r.standard_normal((N, N)), sx, sy))


def fbm(r, sx, sy=None, octaves=4, gain=0.55):
    """Fractal periodic noise: octaves down from sigma (sx, sy) mm, each a gain weaker."""
    sy = sx if sy is None else sy
    F = np.fft.rfft2(r.standard_normal((N, N)))
    filt, a = 0.0, 1.0
    for i in range(octaves):
        g = _gauss(sx * MM / 2.0 ** i, sy * MM / 2.0 ** i)
        filt = filt + a * g / np.sqrt((g ** 2).sum())
        a *= gain
    return norm(np.fft.irfft2(F * filt, s=(N, N)))


def ss(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def lines(n, w):
    """Thin creases along the zero set of a field (w: their width in the field's deviations)."""
    return np.exp(-(n / w) ** 2)


def grad_mm(a):
    gx = (np.roll(a, -1, 1) - np.roll(a, 1, 1)) * (MM / 2.0)
    gy = (np.roll(a, -1, 0) - np.roll(a, 1, 0)) * (MM / 2.0)
    return gx, gy


def level_set(n, cover):
    """A field cut at the level leaving `cover` of the tile above it, as a signed distance in mm (+ above)."""
    thr = np.quantile(n, 1.0 - cover)
    gx, gy = grad_mm(n)
    return (n - thr) / (np.sqrt(gx * gx + gy * gy) + 1e-3)


def cells(r, nx, ny, aspect=1.0, warp=None, jitter=1.0, R=2):
    """Voronoi cells of a jittered nx x ny grid on the torus; distances with v shrunk by `aspect` (cells that long).

    e: the true distance to the cell's border (mm), id: the cell, lx/ly: the offset from the cell's seed (mm)."""
    cw, ch = N / nx, N / ny
    gx = (np.arange(nx)[None, :] + 0.5 + jitter * (r.random((ny, nx)) - 0.5)) * cw
    gy = (np.arange(ny)[:, None] + 0.5 + jitter * (r.random((ny, nx)) - 0.5)) * ch
    X, Y = (PX, PY) if warp is None else (PX + warp[0], PY + warp[1])
    ci = np.floor(X / cw).astype(np.int64)
    cj = np.floor(Y / ch).astype(np.int64)
    b1 = np.full((N, N), np.inf)
    b2 = np.full((N, N), np.inf)
    i1 = np.zeros((N, N), np.int64)
    p1x, p1y, p2x, p2y = (np.zeros((N, N)) for _ in range(4))
    for dj in range(-R, R + 1):
        nj = cj + dj
        wj = nj % ny
        for di in range(-R, R + 1):
            ni = ci + di
            wi = ni % nx
            qx = gx[wj, wi] + (ni - wi) * cw
            qy = gy[wj, wi] + (nj - wj) * ch
            d = (X - qx) ** 2 + ((Y - qy) / aspect) ** 2
            c1 = d < b1
            c2 = ~c1 & (d < b2)
            b2 = np.where(c1, b1, np.where(c2, d, b2))
            p2x = np.where(c1, p1x, np.where(c2, qx, p2x))
            p2y = np.where(c1, p1y, np.where(c2, qy, p2y))
            b1 = np.where(c1, d, b1)
            p1x = np.where(c1, qx, p1x)
            p1y = np.where(c1, qy, p1y)
            i1 = np.where(c1, wj * nx + wi, i1)
    # Distance to the bisector in the shrunk metric, then mapped back to true distance.
    ax, ay = p2x - p1x, (p2y - p1y) / aspect
    ln = np.sqrt(ax * ax + ay * ay) + 1e-9
    ux, uy = ax / ln, ay / ln
    es = -((X - 0.5 * (p1x + p2x)) * ux + ((Y - 0.5 * (p1y + p2y)) / aspect) * uy)
    sn = np.sqrt(ux * ux + (uy / aspect) ** 2)
    e = es / sn
    return dict(e=e / MM, id=i1, n=nx * ny, lx=(X - p1x) / MM, ly=(Y - p1y) / MM, f1=np.sqrt(b1) / MM, bn=ux / sn)


def cattr(r, W, lo=0.0, hi=1.0):
    """A random value per cell."""
    return (lo + (hi - lo) * r.random(W['n']))[W['id']]


def warp_xy(r, amp_mm, sx, sy=None, amp_y=None):
    return (amp_mm * MM * nz(r, sx, sy), (amp_mm if amp_y is None else amp_y) * MM * nz(r, sx, sy))


def points(r, n, dx, dy=None, tries=40, weight=None):
    """Up to n points on the torus no closer than an ellipse of radii dx, dy mm (dart throwing).

    weight: an optional (N, N) acceptance probability field."""
    dy = dx if dy is None else dy
    cand = r.random((n * tries, 2)) * N
    if weight is not None:
        keep = r.random(len(cand)) < weight[cand[:, 1].astype(int), cand[:, 0].astype(int)]
        cand = cand[keep]
    acc = np.zeros((n, 2))
    k = 0
    rx2, ry2 = (dx * MM) ** 2, (dy * MM) ** 2
    for c in cand:
        if k >= n:
            break
        if k:
            d = np.abs(acc[:k] - c)
            d = np.minimum(d, N - d)
            if np.any(d[:, 0] ** 2 / rx2 + d[:, 1] ** 2 / ry2 < 1.0):
                continue
        acc[k] = c
        k += 1
    return acc[:k]


def splat(pts, ext, fn, chans):
    """Stamps a sprite per point, wrapped round the tile.

    ext(i) -> half extents (mm); fn(lx, ly, idx, i) -> dict of arrays with 'cov'. chans: {name: 'max' | 'add' |
    'over'}; 'over' takes the sprite's value where its coverage beats the canvas'."""
    out = {k: np.zeros((N, N)) for k in chans}
    out['cov'] = np.zeros((N, N))
    for i, (x, y) in enumerate(pts):
        hx, hy = ext(i)
        xs = np.arange(int(np.floor(x - hx * MM)), int(np.ceil(x + hx * MM)) + 1)
        ys = np.arange(int(np.floor(y - hy * MM)), int(np.ceil(y + hy * MM)) + 1)
        idx = np.ix_(ys % N, xs % N)
        s = fn(((xs + 0.5 - x) / MM)[None, :], ((ys + 0.5 - y) / MM)[:, None], idx, i)
        cov = np.broadcast_to(s['cov'], (len(ys), len(xs)))
        win = cov > out['cov'][idx]
        for k, mode in chans.items():
            if k not in s:
                continue
            if mode == 'max':
                out[k][idx] = np.maximum(out[k][idx], s[k])
            elif mode == 'add':
                out[k][idx] = out[k][idx] + s[k]
            else:
                out[k][idx] = np.where(win, s[k], out[k][idx])
        out['cov'][idx] = np.maximum(out['cov'][idx], cov)
    return out


# ======================================================================================================
# Colour
# ======================================================================================================

def C(h):
    h = h.lstrip('#')
    c = np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)]) / 255.0
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def to_srgb(x):
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, 12.92 * x, 1.055 * np.power(x, 1.0 / 2.4) - 0.055)


def from_srgb(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def lum(c):
    return c[..., 0] * 0.2126 + c[..., 1] * 0.7152 + c[..., 2] * 0.0722


def mix(a, b, t):
    t = np.asarray(t, dtype=np.float64)
    if t.ndim == 2:
        t = t[..., None]
    return a * (1.0 - t) + b * t


def field(c1, c2, t):
    """A colour field between two colours."""
    return mix(np.broadcast_to(C(c1), (N, N, 3)), C(c2), t)


def vary(alb, amt, n):
    """Brightness variation (log-normal) by a unit noise."""
    return alb * np.exp(amt * n)[..., None]


def algae(r, alb, amount, where=1.0, col='#56643a', s=5.0):
    """Green algae (Desmococcus) tint in patches, humid Polesie."""
    a = amount * ss(0.0, 1.6, fbm(r, s, s * 1.4, 3)) * where
    g = C(col)
    tgt = g[None, None, :] * (lum(alb) / lum(g))[..., None] * 1.05
    return mix(alb, tgt, np.clip(a, 0, 1))


# ======================================================================================================
# Sprites
# ======================================================================================================

def lens_sprite(L, W, ang, J, RG, H, S, tone, taper=0.55, rough=0.25):
    """A lenticel: a lens L long (along its axis, transverse by default) and W wide, corky lips about a slit."""
    def fn(lx, ly, idx, i):
        c, s = np.cos(ang[i]), np.sin(ang[i])
        x, y = lx * c + ly * s, -lx * s + ly * c
        a, b = 0.5 * L[i], 0.5 * W[i]
        t = np.clip(1.0 - (x / a) ** 2, 0.0, 1.0)
        hw = b * t ** taper + 1e-4
        d = np.abs(y) / hw * (1.0 + 0.12 * J[idx])
        cov = ss(1.1, 0.8, d) * ss(0.0, 0.12, t)
        body = np.clip(1.0 - d * d, 0.0, 1.0) * np.sqrt(t)
        slit = np.exp(-(y / (0.25 * b + 0.03)) ** 2) * ss(0.15, 0.55, t) * cov
        hh = cov * H[i] * (body + rough * RG[idx]) - S[i] * slit
        halo = ss(2.4, 1.0, d) * ss(0.0, 0.1, t) * (1.0 - cov)
        return {'cov': cov, 'h': hh, 'slit': slit, 'tone': tone[i], 'halo': halo}
    return fn


def wart_sprite(A, B, H, J, RG, tone, crater=0.0, cleft=0.0):
    """A corky wart: a rough dome A x B (half axes, mm), optionally cratered or cleft along v."""
    def fn(lx, ly, idx, i):
        d = np.sqrt((lx / A[i]) ** 2 + (ly / B[i]) ** 2) * (1.0 + 0.1 * J[idx])
        cov = ss(1.08, 0.82, d)
        body = np.sqrt(np.clip(1.0 - d * d, 0.0, 1.0))
        hh = H[i] * body ** 0.7 * (1.0 + 0.25 * RG[idx])
        if crater:
            hh = hh - crater * H[i] * np.exp(-(d / 0.35) ** 2)
        cl = 0.0
        if cleft:
            cl = np.exp(-(lx / (0.16 * A[i] + 0.03)) ** 2) * ss(0.95, 0.4, np.abs(ly) / B[i]) * cov
            hh = hh - cleft * H[i] * cl
        return {'cov': cov, 'h': hh * cov, 'tone': tone[i], 'cleft': cl, 'top': body * cov}
    return fn


def prickle_sprite(A, B, H, off, gam, J):
    """A prickle: a cone on an elliptic base (A across, B along v, half axes mm) whose tip leans toward the stem's
    foot (-v) by `off` of the base; gam > 1 hollow flanks."""
    def fn(lx, ly, idx, i):
        a, b = A[i], B[i]
        ay = -off[i] * b
        qx, qy = lx, ly - ay
        qa = (qx / a) ** 2 + (qy / b) ** 2
        qb = 2.0 * (ay * qy / b ** 2)
        qc = (ay / b) ** 2 - 1.0
        t = (-qb + np.sqrt(np.maximum(qb * qb - 4.0 * qa * qc, 0.0))) / (2.0 * qa + 1e-12)
        rho = 1.0 / np.maximum(t, 1e-6)
        cov = ss(1.05, 0.88, rho)
        hh = H[i] * np.clip(1.0 - rho, 0.0, 1.0) ** gam[i]
        tip = ss(0.45, 0.85, 1.0 - rho) * cov
        return {'cov': cov, 'h': hh, 'tip': tip}
    return fn


def film(r, cover, sx, sy, jag=0.45):
    """A thin outer skin torn into patches elongated sx x sy (mm): coverage and signed distance to the torn edge."""
    n = norm(fbm(r, sx, sy, 3) + jag * fbm(r, sx * 0.22, sy * 0.3, 3))
    sd = level_set(n, cover)
    return ss(-0.05, 0.05, sd), sd


# ======================================================================================================
# Bark building blocks
# ======================================================================================================

def smooth_relief(r, macro=0.03, striae=0.005, wrinkles=0.004, s_w=0.09):
    """Smooth bark: a gentle swell, longitudinal stretch striae and fine transverse wrinkles."""
    h = macro * fbm(r, 5.0, 8.0, 3)
    h = h + striae * lines(nz(r, 0.12, 1.8), 0.45)
    h = h + wrinkles * lines(nz(r, 2.0, s_w), 0.35)
    return h


def bark_base(r, c1, c2, sx=2.5, sy=14.0, streak=0.06, grain=0.05):
    """A bark colour between two tones in long streaks along the stem, with streaky and fine grain."""
    alb = field(c1, c2, ss(-1.3, 1.3, fbm(r, sx, sy, 3)))
    alb = vary(alb, streak, fbm(r, 0.35, 4.0, 3))
    return vary(alb, grain, fbm(r, 0.12, 0.45, 2))


def zero_lines(r, sx, sy, octaves=2, gain=0.35, along=False):
    """The distance (mm) to the zero set of an anisotropic field: long lines along the stem that split and merge.

    The gradient is floored, so the near-flat crossings stay lines instead of swelling into blobs. along: also how
    nearly the line runs along the stem there (1) rather than across it (0)."""
    n = fbm(r, sx, sy, octaves, gain)
    gx, gy = grad_mm(n)
    g = np.sqrt(gx * gx + gy * gy)
    d = np.abs(n) / np.maximum(g, 0.5 * np.median(g))
    return (d, np.abs(gx) / (g + 1e-9)) if along else d


def fissure_net(r, sx, sy, width, depth, closing=0.4, rag=0.2, octaves=2):
    """Longitudinal fissures on the zero lines, opening and closing along their length.

    Returns the relief (0 on the ridges, -depth in an open fissure), t (0 in the fissure .. 1 off it), the distance and
    the openness."""
    d, al = zero_lines(r, sx, sy, octaves, along=True)
    d = d * (1.0 + rag * nz(r, 0.15, 0.5))
    # A closed contour's turn across the stem is no fissure: the loops break into separate tapering cracks.
    op = ss(-closing, 0.9, nz(r, sx * 1.5, sy * 0.9)) * ss(0.6, 0.95, blur(al, 0.15))
    w = width * (0.12 + 0.88 * op)
    t = np.clip(d / w, 0.0, 1.0)
    hh = -depth * (0.15 + 0.85 * op) * (1.0 - ss(0.0, 1.0, t))
    return hh, t, d, op


def cross_cracks(r, sx, sy, width, share):
    """Short transverse cracks: zero lines of a field long across the stem, kept on `share` of their length."""
    c = zero_lines(r, sx, sy, 1)
    m = ss(1.0 - 2.0 * share, 1.2 - 2.0 * share, nz(r, sx * 0.7, sy * 3.0) * 0.5 + 0.5)
    return np.exp(-(c / width) ** 2) * m


def periderm(r, scale=1.0, aspect=2.0):
    """Fine bark grain: tiny periderm scales (cells of 0.7 x 1.4 mm by default, each a little raised or sunk, hairline
    borders) and fibres, along the stem (aspect > 1) or round it (aspect < 1: the birch and cherry kin's transverse
    periderm). Returns a relief of unit amplitude and a brightness field of unit deviation."""
    nx = int(round(60.0 / (0.7 * scale)))
    ny = max(1, int(round(60.0 / (0.7 * scale * aspect))))
    W = cells(r, nx, ny, aspect=aspect, warp=warp_xy(r, 0.25 * scale, 0.4 * scale, 1.0 * scale), R=1)
    lv = cattr(r, W, -1.0, 1.0)
    edge = ss(0.0, 0.07 * scale, W['e'])
    fib = lines(nz(r, 0.1, 1.2 * scale) if aspect >= 1.0 else nz(r, 1.2 * scale, 0.1), 0.4)
    hh = 0.7 * lv * edge + 0.25 * (edge - 1.0) + 0.4 * fib
    return hh, norm(0.8 * lv + 0.5 * edge + 0.3 * fib)


def specks(r, alb, n, size, col, amt=0.8):
    """Sparse tiny dark dots (fungal fruit bodies, dirt) on old bark."""
    pts = points(r, n, size * 3.0, size * 3.0)
    k = len(pts)
    A = size * r.uniform(0.5, 1.2, k)
    S = splat(pts, lambda i: (A[i] * 1.5 + 0.05, A[i] * 1.5 + 0.05),
              wart_sprite(A, A * r.uniform(0.8, 1.4, k), np.full(k, 0.02), nz(r, 0.1), nz(r, 0.05), r.random(k)),
              {'tone': 'over'})
    return mix(alb, C(col), amt * S['cov'])


def lenticel_layer(r, n, sep, L_mean, L_sd, W_ratio, H, S, ang_sd=0.05, weight=None, Lmin=0.8, Lmax=6.0, Wmin=0.25,
                   Wmax=1.0, vertical=False, rough=0.25, pts=None, taper=0.55):
    if pts is None:
        pts = points(r, n, sep[0], sep[1], weight=weight)
    k = len(pts)
    Lr = np.clip(r.lognormal(np.log(L_mean), L_sd, k), Lmin, Lmax)
    Wr = np.clip(Lr * r.uniform(W_ratio[0], W_ratio[1], k), Wmin, Wmax)
    ang = r.normal(np.pi / 2 if vertical else 0.0, ang_sd, k)
    J, RG = nz(r, 0.16), nz(r, 0.07)
    Hs = H * r.uniform(0.6, 1.3, k)
    Ss = S * r.uniform(0.5, 1.4, k)
    ext = (lambda i: (1.3 * Wr[i] + 0.25, 0.6 * Lr[i] + 0.2)) if vertical else \
        (lambda i: (0.6 * Lr[i] + 0.2, 1.3 * Wr[i] + 0.25))
    return splat(pts, ext, lens_sprite(Lr, Wr, ang, J, RG, Hs, Ss, r.random(k), rough=rough, taper=taper),
                 {'h': 'add', 'slit': 'max', 'tone': 'over', 'halo': 'max'})


def paint_lenticels(alb, L, pale, pale2, slit, slit_amt=0.55, cover=0.92, halo=None, halo_amt=0.0):
    lc = mix(np.broadcast_to(C(pale), (N, N, 3)), C(pale2), L['tone'])
    if halo is not None:
        alb = mix(alb, C(halo), halo_amt * L['halo'])
    alb = mix(alb, lc, cover * L['cov'])
    return mix(alb, C(slit), slit_amt * L['slit'])


def peel(r, res, m, sd, lift_h, curl, rim_col, rim_amt=0.4, shade_amt=0.3, under=None, under_gloss=None):
    """A torn outer skin m over the bark beneath: its edge lifts and catches the light, the bark under it shaded."""
    lift = ss(0.0, 0.04, sd) * np.exp(-np.clip(sd, 0, None) / curl) * ss(-0.6, 1.0, nz(r, 2.0, 1.0))
    res['h'] = res['h'] + lift_h * lift
    shadow = np.exp(np.clip(sd, None, 0.0) / 0.14) * (1.0 - m)
    rim = np.exp(-np.abs(sd) / 0.05) * m
    res['alb'] = mix(res['alb'], C(rim_col), rim_amt * rim) * (1.0 - shade_amt * shadow)[..., None]
    res['ao_mul'] = res.get('ao_mul', 1.0) * (1.0 - 0.35 * shadow)
    return lift


def add_prickles(r, res, n, sep, A, B, H, off, base, tip, tip_mix, gloss_p, gam=(1.3, 1.8), base_mix=0.7):
    pts = points(r, n, sep[0], sep[1])
    k = len(pts)
    t = r.random(k)
    Aa = A[0] + (A[1] - A[0]) * t
    Bb = B[0] + (B[1] - B[0]) * np.clip(0.7 * t + 0.3 * r.random(k), 0.0, 1.0)
    Hh = r.uniform(H[0], H[1], k)
    P = splat(pts, lambda i: (Aa[i] * 1.15 + 0.1, Bb[i] * 1.15 + 0.1),
              prickle_sprite(Aa, Bb, Hh, r.uniform(off[0], off[1], k), r.uniform(gam[0], gam[1], k), nz(r, 0.15)),
              {'h': 'max', 'tip': 'max'})
    res['h'] = res['h'] + P['h']
    alb = mix(res['alb'], C(base), base_mix * P['cov'])
    res['alb'] = mix(alb, C(tip), tip_mix * P['tip'])
    res['gloss'] = res['gloss'] * (1.0 - P['cov']) + gloss_p * P['cov']
    res['fresh'] = np.maximum(res.get('fresh', 0.0), P['cov'])
    return P


def shreds(r, layers, sx, sy, cover, thick, cols, under_dark, fib_h=0.03, lift_p=0.4, jag=0.5):
    """Bark shredding in long fibrous strips: stacked layers of strands (level sets of fields very long along the
    stem, splitting, merging and tapering) over a fibrous under-bark, the outer layers weathered. Returns the relief,
    the albedo and the (soft) index of the top layer, 0 = the under-bark."""
    fibres = lines(nz(r, 0.09, 2.5), 0.4) + 0.6 * lines(nz(r, 0.16, 4.0), 0.4)
    h = 0.02 * fbm(r, 0.4, 3.0, 3)
    alb = vary(field(cols[0][0], cols[0][1], ss(-1, 1, fbm(r, 0.6, 8.0, 3))), 0.08, fbm(r, 0.12, 1.5, 3))
    top = np.zeros((N, N))
    shade = np.zeros((N, N))
    for k in range(1, layers + 1):
        n = norm(fbm(r, sx, sy, 3, 0.5) + jag * fbm(r, sx * 0.25, sy * 0.2, 2))
        sd = level_set(n, cover)
        cov = ss(-0.05, 0.05, sd)
        # The strand's edge lifts here and there, the layer under it lies in its shadow.
        lift = 0.18 * np.exp(-np.clip(sd, 0.0, None) / 0.12) * ss(1.0 - 2.0 * lift_p, 1.0, nz(r, 0.8, 4.0))
        hk = thick * k + lift - 0.06 * ss(0.15, 0.0, sd)
        shade = np.maximum(shade * (1.0 - cov), blur(cov, 0.2) * (1.0 - cov))
        h = mix(h[..., None], np.maximum(h, hk)[..., None], cov)[..., 0]
        c = vary(field(cols[k][0], cols[k][1], ss(-1, 1, fbm(r, 0.6, 8.0, 3))), 0.08, fbm(r, 0.12, 1.5, 3))
        alb = mix(alb, c, cov)
        top = top * (1.0 - cov) + k * cov
    h = h + fib_h * fibres + 0.03 * fbm(r, 4, 8, 3)
    alb = vary(alb, 0.07, fibres - 0.5)
    alb = mix(alb, C(under_dark), 0.55 * ss(0.0, 0.6, shade))
    return h, alb, top


# ======================================================================================================
# Bark types
# ======================================================================================================

def grain(r, res, h_amt, c_amt, scale=1.0, aspect=2.0):
    """Adds the fine periderm grain to a type's relief and colour."""
    mh, mc = periderm(r, scale, aspect)
    res['h'] = res['h'] + h_amt * mh
    res['alb'] = vary(res['alb'], c_amt, mc)
    return res


def t_hazel(r):
    """Corylus avellana: smooth glossy grey-brown bark with a faint coppery cast, silvery in streaks, fine transverse
    wrinkles; short transverse lenticels, pale with dark lips; the thin outer skin peels here and there in papery
    transverse strips."""
    h = smooth_relief(r, 0.03, 0.0015, 0.009, s_w=0.08)
    alb = bark_base(r, '#6a5c50', '#6e5c4e', sx=4.0, sy=5.0, streak=0.03)
    alb = mix(alb, C('#76695e'), 0.35 * ss(0.0, 1.5, fbm(r, 3.0, 2.5, 3)))
    alb = vary(alb, 0.05, lines(nz(r, 2.2, 0.1), 0.4) - 0.3)
    m, sd = film(r, 0.9, 6.0, 0.45, jag=0.55)
    under = vary(field('#6c5648', '#6e5646', 0.5), 0.04, fbm(r, 0.8, 0.2, 3))
    alb = mix(under, alb, m)
    res = dict(h=h + 0.012 * m, alb=alb, gloss=0.58 * m + 0.66 * (1.0 - m), susc=0.6, fresh=1.0 - m)
    peel(r, res, m, sd, 0.05, 0.25, '#8a8076', 0.3, 0.2)
    L = lenticel_layer(r, 150, (1.8, 1.2), 1.1, 0.4, (0.2, 0.32), 0.04, 0.03, Lmax=2.8, Lmin=0.5, Wmin=0.2,
                       Wmax=0.6)
    res['h'] = res['h'] + L['h']
    res['alb'] = paint_lenticels(res['alb'], L, '#a69684', '#8c7c6a', '#3a2e26', slit_amt=0.7, halo='#4a4038',
                                 halo_amt=0.3, cover=0.9)
    res['gloss'] = res['gloss'] - 0.35 * L['cov']
    grain(r, res, 0.006, 0.04, aspect=0.5)
    res['alb'] = algae(r, res['alb'], 0.1, where=m)
    return res


def t_alder_buckthorn(r):
    """Frangula alnus: dark purplish grey-brown smooth bark, densely set with small whitish transverse lenticels."""
    h = smooth_relief(r, 0.03, 0.005, 0.005)
    alb = bark_base(r, '#3e3634', '#4a3d38', sx=3.0, sy=5.0, streak=0.025)
    alb = mix(alb, C('#5c5652'), 0.3 * ss(0.2, 1.6, fbm(r, 2.0, 4.0, 3)))
    res = grain(r, dict(h=h, alb=alb), 0.005, 0.05, aspect=0.5)
    L = lenticel_layer(r, 420, (1.25, 0.7), 1.2, 0.5, (0.18, 0.4), 0.05, 0.04, Lmax=4.0, Lmin=0.4, Wmin=0.2,
                       Wmax=0.6)
    res['h'] = res['h'] + L['h']
    res['alb'] = paint_lenticels(algae(r, res['alb'], 0.15), L, '#aaa59a', '#8c857a', '#5e4c3e',
                                 slit_amt=0.6)
    res.update(gloss=0.55 + 0.05 * nz(r, 3.0) - 0.4 * L['cov'], susc=0.5)
    return res


def t_bird_cherry(r):
    """Padus avium (with amorpha, guelder rose, serviceberry): dark grey-brown smooth bark, faintly striped, many small
    pale transverse lenticels."""
    stripe = fbm(r, 0.45, 7.0, 3)
    h = smooth_relief(r, 0.03, 0.006, 0.006) + 0.008 * stripe
    alb = vary(bark_base(r, '#463f3b', '#52473f', sx=3.0, sy=6.0, streak=0.03), 0.03, stripe)
    alb = mix(alb, C('#66605a'), 0.28 * ss(0.2, 1.6, fbm(r, 1.2, 6.0, 3)))
    res = grain(r, dict(h=h, alb=algae(r, alb, 0.12)), 0.005, 0.05, aspect=0.6)
    L = lenticel_layer(r, 320, (1.4, 0.75), 1.3, 0.35, (0.22, 0.34), 0.05, 0.03, Lmax=2.8, Lmin=0.5, Wmin=0.22,
                       Wmax=0.6)
    res['h'] = res['h'] + L['h']
    res['alb'] = specks(r, paint_lenticels(res['alb'], L, '#9e917c', '#86796a', '#4e4036', slit_amt=0.5),
                        25, 0.15, '#1e1a18')
    res.update(gloss=0.62 + 0.05 * nz(r, 3.0) - 0.45 * L['cov'], susc=0.45)
    return res


def t_cherry(r):
    """Prunus cerasus: glossy dull purplish-brown bark ringed by transverse lenticel bands; the old outer skin peels in
    curling transverse strips."""
    h = smooth_relief(r, 0.035, 0.003, 0.009, s_w=0.08)
    alb = bark_base(r, '#544240', '#5c4442', sx=4.0, sy=10.0)
    alb = vary(alb, 0.07, lines(nz(r, 2.5, 0.12), 0.5) - 0.3)
    alb = mix(alb, C('#5e5450'), 0.3 * ss(0.3, 1.6, fbm(r, 4.0, 3.0, 3)))
    res = grain(r, dict(h=h, alb=alb), 0.004, 0.04, aspect=0.5)
    rows = 13
    ys = (np.arange(rows) + r.uniform(-0.3, 0.3, rows)) * N / rows
    pts = []
    for y0 in ys:
        x = r.uniform(0, N)
        end = x + N
        while x < end - 4.0 * MM:
            pts.append((x % N, (y0 + r.normal(0, 0.25) * MM) % N))
            x += r.uniform(5.0, 11.0) * MM
    L = lenticel_layer(r, 0, None, 4.0, 0.35, (0.1, 0.16), 0.06, 0.05, Lmin=1.8, Lmax=8.0, Wmin=0.35, Wmax=0.9,
                       ang_sd=0.03, pts=np.array(pts))
    res['h'] = res['h'] + L['h']
    alb = paint_lenticels(res['alb'], L, '#94806e', '#7e6a5c', '#3e2c28', slit_amt=0.6)
    m, sd = film(r, 0.14, 5.0, 0.6, jag=0.5)
    skin = vary(field('#625654', '#58504a', ss(-1, 1, fbm(r, 2, 4, 3))), 0.06, fbm(r, 0.6, 0.15, 3))
    res.update(h=res['h'] + 0.025 * m, alb=mix(alb, skin, m), gloss=0.75 * (1.0 - m) + 0.25 * m - 0.45 * L['cov'],
               susc=0.2)
    peel(r, res, m, sd, 0.14, 0.35, '#8a7e76', 0.35, 0.25)
    return res


def t_willow_grey(r):
    """Salix cinerea (with the osier and violet willow): grey bark with an olive cast, shallow longitudinal fissures
    on the older stems as soft grooves, fibrous between them."""
    hf, t, d, op = fissure_net(r, 0.6, 6.5, 0.55, 0.3, closing=0.2)
    h = hf + 0.012 * lines(nz(r, 0.12, 2.2), 0.4) + 0.008 * fbm(r, 0.4, 1.4, 3) + 0.03 * fbm(r, 5, 8, 3)
    cr = cross_cracks(r, 1.2, 0.25, 0.1, 0.3) * t
    h = h - 0.025 * cr
    alb = bark_base(r, '#67645c', '#5b5750', sx=2.0, sy=10.0)
    alb = mix(alb, C('#6a6652'), 0.35 * ss(-0.5, 1.5, fbm(r, 1.5, 8.0, 3)))
    groove = blur(1.0 - t, 0.12)
    alb = mix(alb, C('#4c453c'), 0.55 * groove * (0.4 + 0.6 * op))
    alb = mix(alb, C('#76726a'), 0.25 * ss(0.15, 0.0, groove) * ss(0.0, 0.5, blur(1.0 - t, 0.6)))
    res = grain(r, dict(h=h, alb=alb), 0.007, 0.05, scale=0.8, aspect=4.0)
    res['alb'] = algae(r, res['alb'], 0.3, where=0.4 + 0.6 * ss(0.0, 0.3, blur(1.0 - t, 0.5)))
    res['alb'] = specks(r, res['alb'], 40, 0.14, '#24201c')
    res.update(gloss=0.28 - 0.15 * (1.0 - t) + 0.04 * nz(r, 3.0), susc=0.75)
    return res


def diamond_sprite(A, B, J, RG, tone):
    def fn(lx, ly, idx, i):
        d = (np.abs(lx) / A[i] + np.abs(ly) / B[i]) * (1.0 + 0.06 * J[idx])
        cov = ss(1.1, 0.88, d)
        centre = ss(0.62, 0.25, d)
        rim = np.exp(-((d - 0.78) / 0.2) ** 2) * cov
        crack = np.exp(-(ly / (0.08 * B[i] + 0.03)) ** 2) * ss(0.7, 0.2, np.abs(lx) / A[i]) * cov
        hh = 0.07 * rim + cov * 0.05 * RG[idx] - 0.12 * centre - 0.12 * crack
        return {'cov': cov, 'h': hh, 'centre': np.maximum(centre, crack), 'rim': rim, 'tone': tone[i]}
    return fn


def t_willow_goat(r):
    """Salix caprea: smooth olive grey-green bark with dark diamond-shaped lenticels in transverse rows, a few shallow
    fissures setting in."""
    h = smooth_relief(r, 0.03, 0.006, 0.005)
    hf, t, d, op = fissure_net(r, 0.9, 7.0, 0.22, 0.06, closing=0.5)
    h = h + hf
    rows = 11
    ys = (np.arange(rows) + r.uniform(-0.35, 0.35, rows)) * N / rows
    pts = []
    for y0 in ys:
        x = r.uniform(0, N)
        end = x + N
        while x < end - 3.0 * MM:
            if r.random() < 0.75:
                pts.append((x % N, (y0 + r.normal(0, 0.4) * MM) % N))
            x += r.uniform(3.0, 8.0) * MM
    pts = np.array(pts)
    k = len(pts)
    A = np.clip(r.lognormal(np.log(1.1), 0.35, k), 0.5, 2.4)
    B = A * r.uniform(0.4, 0.65, k)
    D = splat(pts, lambda i: (A[i] * 1.2 + 0.2, B[i] * 1.2 + 0.2),
              diamond_sprite(A, B, nz(r, 0.12), nz(r, 0.07), r.random(k)),
              {'h': 'add', 'centre': 'max', 'rim': 'max', 'tone': 'over'})
    h = h + D['h']
    alb = bark_base(r, '#727060', '#6c6a58', sx=3.0, sy=12.0)
    alb = mix(alb, C('#76715c'), 0.3 * ss(-0.5, 1.5, fbm(r, 1.0, 8.0, 3)))
    alb = mix(alb, C('#58524a'), 0.5 * blur(1.0 - t, 0.12))
    res = grain(r, dict(h=h, alb=algae(r, alb, 0.12)), 0.006, 0.05)
    dc = mix(np.broadcast_to(C('#5e5444'), (N, N, 3)), C('#4e4438'), D['tone'])
    alb = mix(res['alb'], dc, 0.8 * D['cov'])
    alb = mix(alb, C('#2e2620'), 0.8 * D['centre'])
    res.update(alb=specks(r, alb, 30, 0.14, '#24201c'), gloss=0.35 - 0.2 * D['cov'] - 0.1 * (1.0 - t), susc=0.65)
    return res


def t_willow_smooth(r):
    """Salix aurita, rosmarinifolia, pentandra, triandra: smooth glossy olive- to red-brown bark, fine striae, a few
    lenticels; the thin outer layer flakes off in plates (almond willow)."""
    h = smooth_relief(r, 0.03, 0.009, 0.003) + 0.012 * fbm(r, 0.35, 5.0, 3)
    alb = bark_base(r, '#5c4e42', '#5e4a42', sx=2.0, sy=14.0, streak=0.08)
    alb = mix(alb, C('#5c5644'), 0.4 * ss(-0.5, 1.5, fbm(r, 0.8, 12.0, 3)))
    m, sd = film(r, 0.9, 1.2, 4.0, jag=0.6)
    under = vary(field('#746452', '#6e5e4c', 0.5), 0.05, fbm(r, 0.15, 1.5, 3))
    alb = mix(under, alb, m)
    L = lenticel_layer(r, 60, (3.0, 2.0), 1.0, 0.3, (0.3, 0.5), 0.04, 0.02, Lmax=2.0)
    h = h + 0.02 * m + L['h']
    alb = paint_lenticels(alb, L, '#8a7c66', '#7a6c58', '#4a3c30', slit_amt=0.4, cover=0.75)
    res = dict(h=h, alb=alb, gloss=0.5 * m + 0.4 * (1.0 - m) - 0.3 * L['cov'], susc=0.4, fresh=1.0 - m)
    peel(r, res, m, sd, 0.07, 0.25, '#867a6a', 0.3, 0.25)
    grain(r, res, 0.005, 0.05, aspect=3.0)
    res['alb'] = algae(r, res['alb'], 0.12)
    return res


def t_spindle(r):
    """Euonymus europaeus: olive-green to grey-brown bark with longitudinal corky lines, finely fissured when older."""
    h = smooth_relief(r, 0.03, 0.006, 0.003)
    hf, t, d, op = fissure_net(r, 0.5, 5.0, 0.3, 0.1, closing=0.0)
    L = lenticel_layer(r, 30, (3.8, 10.0), 13.0, 0.5, (0.04, 0.07), 0.07, 0.03, Lmin=5.0, Lmax=30.0, Wmin=0.4,
                       Wmax=1.1, vertical=True, ang_sd=0.03, rough=0.15, taper=0.5)
    cork_cracks = lines(nz(r, 0.5, 0.09), 0.3) * ss(-0.3, 0.8, nz(r, 0.3, 0.6)) * L['cov']
    h = h + hf + L['h'] - 0.07 * cork_cracks
    alb = bark_base(r, '#575c41', '#5e5d47', sx=2.0, sy=12.0)
    alb = mix(alb, C('#66625a'), 0.4 * ss(-0.2, 1.5, fbm(r, 1.5, 10.0, 3)))
    alb = mix(alb, C('#4a4836'), 0.4 * blur(1.0 - t, 0.12))
    res = grain(r, dict(h=h, alb=alb), 0.006, 0.05)
    lc = vary(mix(np.broadcast_to(C('#786a58'), (N, N, 3)), C('#665a4a'), L['tone']), 0.12, fbm(r, 0.12, 0.3, 2))
    alb = mix(res['alb'], lc, 0.85 * L['cov'])
    alb = mix(alb, C('#54483a'), 0.5 * cork_cracks)
    res.update(alb=algae(r, alb, 0.12), gloss=0.38 - 0.28 * L['cov'] - 0.08 * (1.0 - t), susc=0.3)
    return res


def t_warty_spindle(r):
    """Euonymus verrucosus: brown-green bark densely set with corky warts, buff on top and brown to blackish-brown."""
    h = smooth_relief(r, 0.03, 0.006, 0.003)
    alb = bark_base(r, '#5a604a', '#5e5c46', sx=2.0, sy=10.0)
    alb = mix(alb, C('#625a4c'), 0.3 * ss(0.0, 1.5, fbm(r, 1.2, 8.0, 3)))
    res = grain(r, dict(h=h, alb=alb), 0.005, 0.05)
    pts = points(r, 650, 1.3, 1.4)
    k = len(pts)
    A = np.clip(r.lognormal(np.log(0.42), 0.3, k), 0.2, 0.9)
    B = A * r.uniform(0.9, 1.4, k)
    Hh = 0.15 + 0.5 * A * r.uniform(0.6, 1.2, k)
    Wt = splat(pts, lambda i: (A[i] * 1.3 + 0.1, B[i] * 1.3 + 0.1),
               wart_sprite(A, B, Hh, nz(r, 0.1), nz(r, 0.05), r.random(k), crater=0.2),
               {'h': 'max', 'tone': 'over', 'top': 'max'})
    dark = mix(np.broadcast_to(C('#3e3228'), (N, N, 3)), C('#4e3e30'), Wt['tone'])
    light = mix(np.broadcast_to(C('#7a6a56'), (N, N, 3)), C('#94846a'), Wt['tone'])
    wc = vary(mix(dark, light, ss(0.2, 0.9, Wt['top']) * ss(0.25, 0.75, Wt['tone'])), 0.15, nz(r, 0.06))
    res.update(h=res['h'] + Wt['h'], alb=mix(res['alb'], wc, Wt['cov']), gloss=0.35 - 0.25 * Wt['cov'], susc=0.3)
    return res


def t_hawthorn(r):
    """Crataegus monogyna (with lilac and sea buckthorn): grey-brown bark broken into small oblong scales, bevelled and
    tilted, some lifting at the edge, the orange-brown under-bark showing between them and where scales fell."""
    W = cells(r, 20, 7, aspect=3.0, warp=(0.7 * MM * nz(r, 1.2, 5.0), 1.1 * MM * nz(r, 2.5, 2.5)))
    e = W['e'] + 0.14 * fbm(r, 0.2, 0.5, 3)
    shut = ss(-0.4, 0.6, fbm(r, 0.8, 2.0, 3))
    g = (0.05 + 0.3 * cattr(r, W)) * (0.2 + 0.8 * W['bn'] ** 2) * shut
    plate = ss(g, g + 0.25, e) * (1.0 - 0.6 * np.exp(-(e / 0.05) ** 2))
    gone = (cattr(r, W) < 0.14).astype(np.float64)
    present = plate * (1.0 - gone)
    tilt = cattr(r, W, -0.05, 0.05) * W['lx'] + cattr(r, W, -0.025, 0.025) * W['ly']
    curl = (cattr(r, W) < 0.35) * ss(1.0, 0.0, e - g)
    under_h = 0.02 * lines(nz(r, 0.1, 1.5), 0.4) + 0.015 * fbm(r, 0.3, 1.0, 3)
    top_h = 0.3 + cattr(r, W, 0.0, 0.12) + tilt + 0.08 * np.sqrt(np.clip((e - g) / 1.5, 0.0, 1.0)) + 0.12 * curl
    h = under_h + present * top_h + 0.03 * fbm(r, 4, 6, 3)
    hair = cross_cracks(r, 0.8, 0.25, 0.1, 0.25) * present
    h = h - 0.05 * hair
    tone = cattr(r, W)
    alb = vary(field('#625a52', '#6c625a', tone), 0.06, fbm(r, 0.25, 0.6, 3))
    alb = mix(alb, C('#7a746c'), 0.3 * ss(0.2, 1.5, fbm(r, 1.0, 2.0, 3)))
    under = vary(field('#7a6450', '#6e5646', ss(-1, 1, fbm(r, 1.0, 3.0, 3))), 0.07, fbm(r, 0.12, 0.8, 3))
    under = mix(under, C('#5a4a3e'), 0.35 * (1.0 - plate) * (1.0 - gone))
    alb = mix(under, alb, present)
    res = grain(r, dict(h=h, alb=alb), 0.012, 0.06, scale=0.9, aspect=1.8)
    res['ao_mul'] = 1.0 - 0.3 * ss(0.5, 0.0, e - g) * (1.0 - present) * (1.0 - gone)
    res.update(gloss=0.15 + 0.1 * gone * plate - 0.05 * (1.0 - plate), susc=0.75, fresh=1.0 - present)
    res['alb'] = algae(r, res['alb'], 0.22, where=present)
    res['alb'] = specks(r, res['alb'], 35, 0.15, '#201a16')
    return res


def t_shreddy(r):
    """Lonicera xylosteum, Philadelphus coronarius: grey-brown bark peeling in long fibrous strips off a brown
    under-bark."""
    cols = [('#5a483c', '#544238'), ('#62564a', '#5c5044'), ('#6a5e52', '#645a50'), ('#726a62', '#6a6058')]
    h, alb, top = shreds(r, 3, 1.0, 10.0, 0.55, 0.12, cols, '#2e241c')
    res = grain(r, dict(h=h, alb=alb), 0.004, 0.04, scale=0.8, aspect=4.0)
    res.update(alb=algae(r, res['alb'], 0.1, where=ss(1.5, 2.5, top)), gloss=0.2 - 0.06 * ss(0.0, 1.0, top), susc=0.55,
               fresh=1.0 - ss(1.5, 3.0, top))
    return res


def t_juniper(r):
    """Juniperus communis: reddish-brown bark shredding in long thin strips, weathered grey-brown on the outside."""
    cols = [('#5a3c30', '#56382c'), ('#664a3e', '#604438'), ('#6a564a', '#665044'), ('#706460', '#6a5e56')]
    h, alb, top = shreds(r, 3, 0.55, 14.0, 0.5, 0.1, cols, '#2a1a14', fib_h=0.04)
    res = grain(r, dict(h=h, alb=alb), 0.004, 0.04, scale=0.6, aspect=5.0)
    res.update(gloss=0.17 - 0.05 * ss(0.0, 1.0, top), susc=0.45, fresh=1.0 - ss(1.5, 3.0, top))
    return res


def t_currant(r, prickles=False):
    """Ribes nigrum: brown-grey bark whose thin outer skin peels in papery flakes off a reddish-brown under-bark."""
    h = smooth_relief(r, 0.03, 0.007, 0.003)
    m, sd = film(r, 0.78 if prickles else 0.72, 0.8 if prickles else 1.0, 3.0 if prickles else 4.0, jag=0.6)
    h = h + 0.025 * m + 0.01 * m * lines(nz(r, 0.12, 1.5), 0.4)
    under = vary(field('#5e4a42', '#644c40', ss(-1, 1, fbm(r, 2, 4, 3))), 0.06, fbm(r, 0.15, 1.2, 3))
    skin = bark_base(r, '#686054', '#5c5448', sx=1.5, sy=8.0) if prickles else \
        bark_base(r, '#5a4e46', '#52463e', sx=1.5, sy=8.0)
    res = dict(h=h, alb=mix(under, skin, m), gloss=0.28 * m + 0.35 * (1.0 - m), susc=0.3, fresh=1.0 - m)
    peel(r, res, m, sd, 0.1, 0.3, '#857a70', 0.35, 0.3)
    grain(r, res, 0.005, 0.05, scale=0.8, aspect=3.0)
    if prickles:
        add_prickles(r, res, n=9, sep=(9.0, 9.0), A=(0.3, 0.5), B=(0.6, 1.1), H=(0.7, 1.1), off=(0.1, 0.35),
                     base='#6a5c4a', tip='#a49274', tip_mix=0.8, gloss_p=0.45, gam=(2.0, 2.6))
        add_prickles(r, res, n=40, sep=(3.0, 3.0), A=(0.12, 0.2), B=(0.15, 0.25), H=(0.2, 0.35), off=(0.0, 0.1),
                     base='#6a5c4a', tip='#968666', tip_mix=0.6, gloss_p=0.3)
    return res


def t_gooseberry(r):
    """Ribes uva-crispa: grey-brown flaking bark with small pale prickles (the texture's only)."""
    return t_currant(r, prickles=True)


def t_rose(r):
    """Rosa canina, R. majalis: smooth green to reddish-brown canes, grey-brown where old, scattered dark-tipped
    prickles hooked toward the foot."""
    h = smooth_relief(r, 0.03, 0.008, 0.002)
    t = 0.35 + 0.3 * ss(-1.2, 1.2, fbm(r, 1.5, 15.0, 3))
    alb = mix(np.broadcast_to(C('#555a44'), (N, N, 3)), C('#604a40'), t)
    alb = vary(alb, 0.06, fbm(r, 0.3, 5.0, 3))
    old = ss(0.8, 2.0, fbm(r, 0.8, 12.0, 3))
    alb = mix(alb, C('#66605a'), 0.4 * old)
    res = grain(r, dict(h=h + 0.008 * old * fbm(r, 0.3, 0.5, 3), alb=alb), 0.004, 0.04, aspect=3.0)
    res.update(gloss=0.5 - 0.25 * old, susc=0.25)
    add_prickles(r, res, n=8, sep=(10.0, 11.0), A=(1.2, 2.0), B=(2.6, 4.0), H=(1.0, 1.5), off=(0.45, 0.7),
                 base='#5e5242', tip='#3a2a22', tip_mix=0.75, gloss_p=0.55, gam=(1.6, 2.2), base_mix=0.35)
    add_prickles(r, res, n=8, sep=(7.0, 7.0), A=(0.35, 0.55), B=(0.45, 0.75), H=(0.8, 1.3), off=(0.0, 0.15),
                 base='#624a3e', tip='#3a2a24', tip_mix=0.8, gloss_p=0.5)
    return res


def bloom_field(r, base, rub):
    """A waxy bloom: fine-grained and fairly even, thinner where rubbed in long streaks along the cane."""
    fine = 0.5 + 0.5 * ss(-1.5, 1.5, fbm(r, 0.12, 0.6, 2))
    rubbed = ss(0.3, 1.6, fbm(r, 0.5, 8.0, 3))
    return np.clip(base * fine * (1.0 - rub * rubbed), 0.0, 1.0)


def t_raspberry(r):
    """Rubus idaeus: light brown second-year canes under a thin grey bloom, the skin peeling a little; fine dark
    bristles and their scars."""
    h = smooth_relief(r, 0.03, 0.009, 0.002)
    alb = bark_base(r, '#6e5c4e', '#665446', sx=2.0, sy=14.0)
    bloom = bloom_field(r, 0.38, 0.7)
    alb = mix(alb, C('#8e8a88'), bloom)
    m, sd = film(r, 0.9, 1.0, 5.0, jag=0.5)
    alb = mix(vary(field('#76604e', '#705a4a', 0.5), 0.05, fbm(r, 0.15, 1.5, 3)), alb, m)
    res = dict(h=h + 0.015 * m, alb=alb, gloss=0.3 - 0.2 * bloom, susc=0.12, fresh=1.0 - m)
    peel(r, res, m, sd, 0.05, 0.25, '#9e948a', 0.35, 0.25)
    grain(r, res, 0.003, 0.03, aspect=3.0)
    add_prickles(r, res, n=150, sep=(2.6, 2.2), A=(0.13, 0.22), B=(0.16, 0.28), H=(0.3, 0.6), off=(0.1, 0.4),
                 base='#563e3a', tip='#3a262a', tip_mix=0.85, gloss_p=0.35)
    pts = points(r, 120, 2.0, 2.0)
    k = len(pts)
    S = splat(pts, lambda i: (0.3, 0.3), wart_sprite(np.full(k, 0.12), np.full(k, 0.15), np.full(k, 0.06), nz(r, 0.1),
                                                     nz(r, 0.06), r.random(k)), {'h': 'max'})
    res['h'] = res['h'] + S['h']
    res['alb'] = mix(res['alb'], C('#40302c'), 0.75 * S['cov'])
    return res


def t_dewberry(r):
    """Rubus caesius: green canes flushed purple under a glaucous blue-grey bloom, small hooked prickles."""
    h = smooth_relief(r, 0.03, 0.008, 0.002)
    alb = bark_base(r, '#4e5c48', '#53604c', sx=2.0, sy=12.0)
    alb = mix(alb, C('#5a4246'), 0.6 * ss(-0.3, 1.4, fbm(r, 6.0, 20.0, 2)))
    bloom = bloom_field(r, 0.45, 0.6)
    alb = mix(alb, C('#7e8a86'), bloom)
    res = grain(r, dict(h=h, alb=alb), 0.003, 0.03, aspect=3.0)
    res.update(gloss=0.3 - 0.22 * bloom, susc=0.05)
    add_prickles(r, res, n=36, sep=(4.5, 4.5), A=(0.25, 0.45), B=(0.4, 0.7), H=(0.5, 0.9), off=(0.4, 0.65),
                 base='#5a4044', tip='#4a2e34', tip_mix=0.8, gloss_p=0.45, gam=(1.4, 2.0))
    return res


def t_elder(r):
    """Sambucus nigra, S. racemosa: light grey-brown corky bark, deeply furrowed in an interlaced network; the corky
    ridges finely fissured and pitted, a few raised lenticels."""
    # The furrows: borders of a net of long cells pointed into lenses, the ridges interlacing; narrower where a
    # border runs across the stem, so the ridges merge at their tips.
    W = cells(r, 11, 4, aspect=4.0, warp=(0.9 * MM * nz(r, 1.5, 8.0), 1.0 * MM * nz(r, 3.0, 6.0)))
    d = W['e'] + 0.12 * fbm(r, 0.4, 1.0, 2)
    along = ss(0.2, 0.8, np.abs(W['bn']))
    w = (0.6 + 0.8 * ss(-1.0, 1.0, nz(r, 1.5, 6.0))) * (0.15 + 0.85 * along)
    t = np.clip(d / (w + 1e-3), 0.0, 1.0)
    furrow = (1.0 - ss(0.0, 1.0, t)) ** 0.8 * (0.25 + 0.75 * along)
    top = ss(0.0, 1.0, np.clip(d / (2.0 * w + 0.6), 0.0, 1.0)) ** 0.7
    h = -1.4 * furrow + 0.15 * top
    # The corky ridges: a fine fissure net, cork scales and pits.
    hf2, t2, d2, op2 = fissure_net(r, 0.45, 3.5, 0.22, 0.3, closing=0.1)
    ridge = ss(0.3, 0.8, t)
    h = h + hf2 * ridge
    cork = cells(r, 90, 55, aspect=1.4, warp=warp_xy(r, 0.3, 0.5, 1.0))
    ck = cattr(r, cork, -1.0, 1.0) * ss(0.0, 0.08, cork['e']) - 0.6 * np.exp(-(cork['e'] / 0.05) ** 2)
    pores = cells(r, 170, 130, R=1)
    h = h + (0.06 * ck + 0.05 * fbm(r, 0.25, 0.5, 3) + 0.03 * ss(0.0, 0.12, pores['e'])) * ss(0.1, 0.6, t)
    h = h + 0.015 * lines(nz(r, 0.12, 1.4), 0.4)
    alb = bark_base(r, '#6a6256', '#6e665a', sx=1.5, sy=6.0, streak=0.04, grain=0.08)
    alb = mix(alb, C('#78736c'), 0.35 * top * ss(0.0, 1.4, fbm(r, 1.0, 3.0, 3)))
    alb = mix(alb, C('#3c362f'), 0.75 * furrow ** 0.8)
    alb = mix(alb, C('#58504a'), 0.4 * blur(1.0 - t2, 0.1) * ridge)
    alb = vary(alb, 0.07, ck)
    res = grain(r, dict(h=h, alb=alb), 0.015, 0.05, scale=1.2, aspect=1.5)
    pts = points(r, 30, 5.0, 6.0, weight=ss(0.7, 1.0, top))
    k = len(pts)
    A = np.clip(r.lognormal(np.log(0.5), 0.3, k), 0.3, 1.0)
    B = A * r.uniform(1.1, 1.7, k)
    Wt = splat(pts, lambda i: (A[i] * 1.3 + 0.1, B[i] * 1.3 + 0.1),
               wart_sprite(A, B, 0.12 + 0.12 * A, nz(r, 0.12), nz(r, 0.06), r.random(k), cleft=0.4),
               {'h': 'max', 'tone': 'over', 'cleft': 'max'})
    res['h'] = res['h'] + Wt['h']
    alb = algae(r, res['alb'], 0.12, where=0.3 + 0.4 * ss(0.2, 0.6, t) * (1.0 - top))
    alb = paint_lenticels(alb, dict(tone=Wt['tone'], cov=Wt['cov'], slit=Wt['cleft'], halo=0.0 * Wt['cov']),
                          '#7e766a', '#746c60', '#4e443a', slit_amt=0.5, cover=0.7)
    res.update(alb=specks(r, alb, 40, 0.15, '#201a16'), gloss=0.1 + 0.03 * nz(r, 2.0), susc=0.85)
    return res


def t_broom(r):
    """Cytisus scoparius, Chamaecytisus ruthenicus: dull green ridged (angled) stems, brown-grey corky streaks where
    older."""
    # The engine wraps one tile round every stem up to 2 cm thick: the ribs per tile are the ribs round a branch
    # (ten round the older ones, a few millimetres apart on a branch of 1 cm).
    ribs = 10
    sp = 60.0 / ribs
    xw = PX / MM + r.uniform(0.0, sp) + 0.4 * nz(r, 1.5, 12.0)
    ph = (xw / sp) % 1.0
    dd = np.minimum(ph, 1.0 - ph) * sp
    amp = 0.75 + 0.25 * ss(-1, 1, nz(r, 1.0, 8.0))
    h = amp * (0.14 * np.exp(-(dd / 0.35) ** 2) - 0.14 * ss(0.2, 2.6, dd))
    h = h + 0.006 * lines(nz(r, 0.1, 1.8), 0.4) + 0.02 * fbm(r, 4, 9, 3)
    old = ss(0.7, 1.8, fbm(r, 1.2, 12.0, 3)) * ss(0.2, 0.8, dd / (0.5 * sp))
    h = h + 0.02 * fissure_net(r, 0.4, 4.0, 0.15, 1.0, closing=0.3)[0]
    h = h + 0.03 * old * fbm(r, 0.2, 0.6, 3)
    alb = bark_base(r, '#4a5640', '#4e5a40', sx=2.0, sy=14.0, streak=0.05)
    alb = mix(alb, C('#5a644a'), 0.45 * np.exp(-(dd / 0.35) ** 2))
    alb = mix(alb, C('#3c4634'), 0.4 * ss(0.8, 2.8, dd))
    alb = mix(alb, C('#727a64'), 0.2 * lines(nz(r, 0.5, 0.05), 0.2) * ss(0.6, 2.0, dd))
    alb = mix(alb, C('#605a4c'), 0.8 * old)
    res = grain(r, dict(h=h, alb=alb), 0.003, 0.03, scale=0.7, aspect=4.0)
    res.update(gloss=0.38 - 0.1 * ss(0.6, 2.6, dd) - 0.25 * old, susc=0.15)
    return res


TYPES = [
    ('hazel', ['cor_ave'], t_hazel),
    ('alder_buckthorn', ['fra_aln'], t_alder_buckthorn),
    ('bird_cherry', ['pad_avi', 'amo_fru', 'vib_opu', 'ame_spi'], t_bird_cherry),
    ('cherry', ['pru_cer'], t_cherry),
    ('willow_grey', ['sal_cin', 'sal_vim', 'sal_acu'], t_willow_grey),
    ('willow_goat', ['sal_cap'], t_willow_goat),
    ('willow_smooth', ['sal_aur', 'sal_ros', 'sal_pen', 'sal_tri'], t_willow_smooth),
    ('spindle', ['euo_eur'], t_spindle),
    ('warty_spindle', ['euo_ver'], t_warty_spindle),
    ('hawthorn', ['cra_mon', 'syr_vul', 'hip_rha'], t_hawthorn),
    ('shreddy', ['lon_xyl', 'phi_cor'], t_shreddy),
    ('currant', ['rib_nig'], t_currant),
    ('gooseberry', ['rib_uva'], t_gooseberry),
    ('rose', ['ros_can', 'ros_maj'], t_rose),
    ('raspberry', ['rub_ida'], t_raspberry),
    ('dewberry', ['rub_cae'], t_dewberry),
    ('elder', ['sam_nig', 'sam_rac'], t_elder),
    ('broom', ['cyt_sco', 'cha_rut'], t_broom),
    ('juniper', ['jun_com'], t_juniper),
]


# ======================================================================================================
# Maps
# ======================================================================================================

def cavity(h):
    """Cavity from the relief: how far the neighbourhood rises above a texel, at four scales."""
    occ = 0.0
    for rad, w in ((0.12, 0.25), (0.35, 0.6), (0.9, 0.6), (2.2, 0.4)):
        occ = occ + w * np.clip(blur(h, rad) - h, 0.0, None) / rad
    return 1.0 / (1.0 + occ)


def normals(h, pre=0.06):
    gx, gy = grad_mm(blur(h, pre))
    n = np.stack([-gx, -gy, np.ones_like(h)], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True)


def lichen(r, ao, nrm, gloss, susc, fresh):
    """Where crustose lichen settles: discrete patches of 1-5 cm over a share of the bark (a third of the
    susceptibility), 0 elsewhere; the patches seek the fissures' edges and flat old bark, shun the glossy, and never
    lie on fresh surfaces (peeled bark, prickles). The shader's own patches pick from these."""
    cav = 1.0 - ao
    edge = ss(0.0, 0.35, np.clip(3.0 * blur(cav, 0.8) - 2.0 * cav, 0.0, 1.0))
    flat = np.clip(nrm[..., 2], 0.0, 1.0) ** 6
    fr = np.zeros((N, N)) if fresh is None else np.clip(np.broadcast_to(fresh, (N, N)), 0.0, 1.0)
    n = norm(fbm(r, 5.0, 6.5, 2, 0.4) + 0.3 * fbm(r, 0.8, 1.0, 2))
    n = n + 0.5 * blur(edge, 1.0) + 0.3 * flat - 0.8 * np.clip(gloss, 0.0, 1.0) - 3.0 * blur(fr, 0.3)
    sd = level_set(n, 0.33 * susc)
    m = ss(0.0, 0.5, sd) * (0.7 + 0.3 * edge) * (1.0 - 0.4 * ss(0.4, 0.7, cav))
    return np.clip(m * (1.0 - fr), 0.0, 1.0)


def to8(a):
    return np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)


def build(name, fn):
    r = np.random.default_rng(zlib.crc32(name.encode('ascii')))
    res = fn(r)
    h = res['h']
    ao = cavity(h)
    if res.get('ao_mul') is not None:
        ao = ao * res['ao_mul']
    ao = np.clip(ao, 0.3, 1.0)
    nrm = normals(h)
    gloss = np.clip(np.broadcast_to(res['gloss'], (N, N)), 0.02, 0.95)
    lich = lichen(r, ao, nrm, gloss, res.get('susc', 0.3), res.get('fresh'))
    # Colour follows the relief: the tops weathered paler, the hollows darker (both scales).
    k = res.get('tint', 0.12)
    loc = h - blur(h, 0.8)
    fine = h - blur(h, 0.15)
    t = np.clip(0.7 * loc / (loc.std() + 1e-6) + 0.3 * fine / (fine.std() + 1e-6), -2.5, 2.5)
    # (A sub-texel prefilter: no stair-stepped edges.)
    alb = to_srgb(np.clip(blur(res['alb'] * np.exp(k * t)[..., None], 0.045), 0.0, 1.0))
    d = to8(np.dstack([alb, ao]))
    n = to8(np.dstack([0.5 + 0.5 * nrm[..., 0], 0.5 + 0.5 * nrm[..., 1], gloss, lich]))
    return d, n


# ======================================================================================================
# Output
# ======================================================================================================

def save_png(a, path):
    tmp = path + '.tmp'
    Image.fromarray(a).save(tmp, format='PNG')
    os.replace(tmp, path)


def save_text(path, text):
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\r\n') as f:
        f.write(text)
    os.replace(tmp, path)


def seam_rank(a):
    """The percentile of the step across the wrap among all the steps between neighbouring columns (x) and rows (y):
    a seamless tile puts it anywhere, a seam at the top."""
    a = a.astype(np.float64)
    cx = np.abs(np.roll(a, -1, axis=1) - a).mean(axis=tuple(i for i in range(a.ndim) if i != 1))
    cy = np.abs(np.roll(a, -1, axis=0) - a).mean(axis=tuple(i for i in range(a.ndim) if i != 0))
    return 100.0 * (cx < cx[-1]).mean(), 100.0 * (cy < cy[-1]).mean()


# ======================================================================================================
# Review renders (the engine's use: albedo x lerp(1, cavity, 0.35), ambient x lerp(1, cavity, 0.7))
# ======================================================================================================

SUN_DIR = np.array([-0.55, 0.62, 0.56])
SUN_DIR = SUN_DIR / np.linalg.norm(SUN_DIR)
SUN = np.array([1.0, 0.95, 0.88]) * 1.45
SKY = np.array([0.52, 0.60, 0.74]) * 0.42
GND = np.array([0.30, 0.27, 0.22]) * 0.2


def decode(d, n):
    alb = from_srgb(d[..., :3] / 255.0)
    cav = d[..., 3] / 255.0
    nx, ny = n[..., 0] / 255.0 * 2.0 - 1.0, n[..., 1] / 255.0 * 2.0 - 1.0
    nzc = np.sqrt(np.clip(1.0 - nx * nx - ny * ny, 0.0, 1.0))
    return dict(alb=alb, cav=cav, nt=np.dstack([nx, ny, nzc]), gloss=n[..., 2] / 255.0, lich=n[..., 3] / 255.0)


def aces(x):
    return np.clip((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0)


def shade(alb, nw, gloss, cav, view=np.array([0.0, 0.0, 1.0]), expo=1.0):
    ndl = np.clip((nw * SUN_DIR).sum(-1), 0.0, None)
    up = nw[..., 1]
    amb = (SKY * (0.5 + 0.5 * up)[..., None] + GND * (0.5 - 0.5 * up)[..., None]) * (1.0 - 0.7 * (1.0 - cav))[..., None]
    c = alb * (1.0 - 0.35 * (1.0 - cav))[..., None]
    hv = SUN_DIR + view
    hv = hv / np.linalg.norm(hv)
    ndh = np.clip((nw * hv).sum(-1), 0.0, 1.0)
    ndv = np.clip((nw * view).sum(-1), 1e-3, 1.0)
    rough = np.clip(1.0 - gloss, 0.12, 1.0)
    a2 = rough ** 4
    D = a2 / (np.pi * (ndh * ndh * (a2 - 1.0) + 1.0) ** 2)
    k = (rough + 1.0) ** 2 / 8.0
    G = ndv / (ndv * (1.0 - k) + k) * ndl / (ndl * (1.0 - k) + k + 1e-6)
    F = 0.04 + 0.96 * (1.0 - float(np.dot(view, hv))) ** 5
    spec = (D * G * F / (4.0 * ndv * np.maximum(ndl, 1e-3) + 1e-4) * ndl)[..., None] * SUN
    out = c * (SUN * ndl[..., None] + amb) + spec
    return to8(to_srgb(aces(out * expo)))


def sample(a, U, V):
    """Bilinear sample with wrap; U, V in texels."""
    S = a.shape[0]
    x0, y0 = np.floor(U - 0.5), np.floor(V - 0.5)
    fx, fy = U - 0.5 - x0, V - 0.5 - y0
    x0, y0 = x0.astype(np.int64) % S, y0.astype(np.int64) % S
    x1, y1 = (x0 + 1) % S, (y0 + 1) % S
    if a.ndim == 3:
        fx, fy = fx[..., None], fy[..., None]
    return (a[y0, x0] * (1 - fx) + a[y0, x1] * fx) * (1 - fy) + (a[y1, x0] * (1 - fx) + a[y1, x1] * fx) * fy


def mip(a, lv):
    for _ in range(lv):
        a = 0.25 * (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2])
    return a


def flat_lit(m, flipv=True):
    """The tile lit flat (v up when flipv), at full resolution."""
    nt = m['nt'][::-1] if flipv else m['nt']
    nw = np.dstack([nt[..., 0], nt[..., 1] if flipv else -nt[..., 1], nt[..., 2]])
    f = (lambda a: a[::-1]) if flipv else (lambda a: a)
    return shade(f(m['alb']), nw, f(m['gloss']), f(m['cav']))


def cylinder(m, diam, length, ppm, ssf=3, theta0=0.3, v0=0.0, tile_mm=60.0):
    """A stem diam mm thick, length mm of it, seen side on at ppm pixels per mm (supersampled ssf)."""
    W, H = int(round(diam * ppm)), int(round(length * ppm))
    Ws, Hs = W * ssf, H * ssf
    ntile = max(1, int(round(np.pi * diam / tile_mm)))
    lv = max(0, int(round(np.log2(max(MM / (ppm * ssf), 1.0)))))
    S = N >> lv
    mm = {k: mip(m[k], lv) for k in ('alb', 'cav', 'nt', 'gloss')}
    xs = (np.arange(Ws) + 0.5) / Ws * 2.0 - 1.0
    ys = (np.arange(Hs) + 0.5) / Hs
    th = np.arcsin(np.clip(xs, -0.9999, 0.9999))
    U = (th + theta0) / (2.0 * np.pi) * ntile * S
    V = (length * (1.0 - ys) + v0) * MM / 2 ** lv
    U2, V2 = np.meshgrid(U, V)
    alb = sample(mm['alb'], U2, V2)
    cav = sample(mm['cav'], U2, V2)
    gl = sample(mm['gloss'], U2, V2)
    nt = sample(mm['nt'], U2, V2)
    nt = nt / np.linalg.norm(nt, axis=-1, keepdims=True)
    T = np.stack([np.cos(th), np.zeros_like(th), -np.sin(th)], -1)[None]
    Ng = np.stack([np.sin(th), np.zeros_like(th), np.cos(th)], -1)[None]
    B = np.array([0.0, 1.0, 0.0])
    nw = nt[..., 0:1] * T + nt[..., 1:2] * B + nt[..., 2:3] * Ng
    nw = nw / np.linalg.norm(nw, axis=-1, keepdims=True)
    img = shade(alb, nw, gl, cav).astype(np.float64)
    img = img.reshape(H, ssf, W, ssf, 3).mean(axis=(1, 3))
    return np.clip(np.round(img), 0, 255).astype(np.uint8)


def font(sz):
    for f in ('arial.ttf', 'DejaVuSans.ttf'):
        try:
            return ImageFont.truetype(f, sz)
        except OSError:
            pass
    return ImageFont.load_default()


BG = (54, 56, 60)


def sheet(maps, path):
    """Each type: 2x2 albedo (v up, 12 cm), a 28 mm stem lit near (4 px/mm) and at play distance (1.5 px/mm)."""
    cw, chh = 450, 290
    cols = 4
    rows = (len(maps) + cols - 1) // cols
    img = Image.new('RGB', (cols * cw + 10, rows * chh + 10), BG)
    dr = ImageDraw.Draw(img)
    f = font(13)
    for i, (name, sp, m, d) in enumerate(maps):
        x0, y0 = 10 + (i % cols) * cw, 10 + (i // cols) * chh
        dr.text((x0, y0), '%d %s: %s' % (i, name, ' '.join(sp)), fill=(230, 230, 230), font=f)
        tile = np.tile(d[::-1, :, :3], (2, 2, 1))
        t = Image.fromarray(tile).resize((240, 240), Image.LANCZOS)
        img.paste(t, (x0, y0 + 20))
        c1 = cylinder(m, 28.0, 60.0, 4.0)
        img.paste(Image.fromarray(c1), (x0 + 252, y0 + 20))
        c2 = cylinder(m, 28.0, 160.0, 1.5)
        img.paste(Image.fromarray(c2), (x0 + 252 + c1.shape[1] + 14, y0 + 20))
    save_png(np.asarray(img), path)


def crops(maps, path):
    """Full-resolution crops: albedo, lit flat, and the cavity / gloss / lichen channels at half size."""
    cw, chh = 790, 290
    cols = 2
    rows = (len(maps) + cols - 1) // cols
    img = Image.new('RGB', (cols * cw + 10, rows * chh + 10), BG)
    dr = ImageDraw.Draw(img)
    f = font(13)
    for i, (name, sp, m, d) in enumerate(maps):
        x0, y0 = 10 + (i % cols) * cw, 10 + (i // cols) * chh
        dr.text((x0, y0), '%d %s' % (i, name), fill=(230, 230, 230), font=f)
        a = d[::-1, :, :3][128:384, 128:384]
        img.paste(Image.fromarray(np.ascontiguousarray(a)), (x0, y0 + 20))
        lit = flat_lit(m)[128:384, 128:384]
        img.paste(Image.fromarray(np.ascontiguousarray(lit)), (x0 + 262, y0 + 20))
        for j, ch in enumerate(('cav', 'gloss', 'lich')):
            g = to8(m[ch][::-1])
            g = Image.fromarray(g).resize((128, 128), Image.LANCZOS)
            img.paste(g.convert('RGB'), (x0 + 524 + (j % 2) * 132, y0 + 20 + (j // 2) * 132))
    save_png(np.asarray(img), path)


def inspect(name, m, d, outdir):
    """A close look at one type: albedo, lit flat (both 1:1, v up) and a 25 mm stem at 1:1 texel density."""
    lit = flat_lit(m)
    alb = d[::-1, :, :3]
    cyl = cylinder(m, 25.0, 60.0, MM, ssf=2)
    W = 512 * 2 + cyl.shape[1] + 30
    img = Image.new('RGB', (W, 512), BG)
    img.paste(Image.fromarray(np.ascontiguousarray(alb)), (0, 0))
    img.paste(Image.fromarray(np.ascontiguousarray(lit)), (522, 0))
    img.paste(Image.fromarray(cyl), (1044, 0))
    save_png(np.asarray(img), os.path.join(outdir, 'insp_%s.png' % name))


def report(name, d, n, secs):
    sd, sn = seam_rank(d), seam_rank(n)
    a = d[..., :3].astype(np.float64)
    y = lum(from_srgb(a / 255.0))
    srgb_y = to_srgb(y) * 255.0
    sat = (a.max(-1) - a.min(-1)) / np.maximum(a.max(-1), 1.0)
    print('%-16s %5.1fs  albedo sRGB-Y p5 %3.0f median %3.0f p95 %3.0f  cavity min %.2f  gloss %.2f  lichen>0 %3.0f%%  '
          'S %.2f/%.2f  seam pct d %3.0f/%3.0f n %3.0f/%3.0f'
          % (name, secs, np.percentile(srgb_y, 5), np.median(srgb_y), np.percentile(srgb_y, 95),
             d[..., 3].min() / 255.0, n[..., 2].mean() / 255.0, 100.0 * (n[..., 3] > 12).mean(), np.median(sat),
             np.percentile(sat, 90), sd[0], sd[1], sn[0], sn[1]), flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', default='')
    ap.add_argument('--inspect', default='')
    args = ap.parse_args()
    only = [s for s in args.only.split(',') if s]
    os.makedirs(OUT, exist_ok=True)
    t0 = time.time()
    maps = []
    for name, sp, fn in TYPES:
        if only and name not in only:
            continue
        t1 = time.time()
        d, n = build(name, fn)
        save_png(d, os.path.join(OUT, name + '_d.png'))
        save_png(n, os.path.join(OUT, name + '_n.png'))
        report(name, d, n, time.time() - t1)
        maps.append((name, sp, decode(d, n), d))
        if args.inspect:
            os.makedirs(args.inspect, exist_ok=True)
            inspect(name, maps[-1][2], d, args.inspect)
    # (The manifest follows from the type lists alone: written on every run, a partial one too.)
    species = {}
    for i, (name, sp, fn) in enumerate(TYPES):
        for s in sp:
            species[s] = i
    types = [{'name': n_, 'species': sp} for n_, sp, _ in TYPES]
    man = {'size': N, 'metres': METRES, 'types': types, 'species': dict(sorted(species.items()))}
    save_text(MANIFEST, json.dumps(man, indent=1) + '\n')
    if maps:
        sheet(maps, os.path.join(BUILD, 'bark_sheet.png' if not only else 'bark_sheet_partial.png'))
        crops(maps, os.path.join(BUILD, 'bark_crops.png' if not only else 'bark_crops_partial.png'))
    print('%d types in %.1fs' % (len(maps), time.time() - t0))


if __name__ == '__main__':
    main()
