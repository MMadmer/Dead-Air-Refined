# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A tree The Grove grew (export_grove.py's raw export) as a grown tree file, .dtgr (tools/trees/FORMAT.md, "Grown tree
file"; docs/dead-air/TREES.md, "Grown trees").

The trunk and the limbs from --skeleton-r on (their base radius, metres) go into the file's skeleton as ring axes (the
engine draws them as the stock wood is drawn); the thinner branches, the twigs' stems and every leaf follow as the file's
own axes and leaves. Dead branches thinner than --dead-r are left out. The radii of the thick wood are eased toward
--butt-r at the trunk's base (The Grove's pipe model grows a trunk twice as thick as the stock trees the kind replaces);
wood under 5 cm keeps its radius. Blender's axes (z up) become the engine's (y up).

Usage: python -I grove_convert.py <raw.json> <out.dtgr> [--butt-r 0.85] [--skeleton-r 0.04] [--dead-r 0.01]
                                  [--stats <stats.json>]"""
import argparse
import hashlib
import json
import math
import os
import struct
import sys

import numpy as np
from scipy.spatial import cKDTree

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'skeleton'))
import dtsk  # noqa: E402

# The generator's blade fill (da_shrub_gen.cpp kBladeFill): a leaf's area from its element's length and width.
BLADE_FILL = 0.67
EASE_FROM = 0.05
CELL = 0.5


def to_engine(p):
    p = np.asarray(p, float)
    return p[..., [0, 2, 1]]


def unit(v, fallback=(0.0, 1.0, 0.0)):
    n = np.linalg.norm(v)
    return v / n if n > 1e-12 else np.array(fallback, float)


def rdp(p, r, tol_k, tol_min):
    """The points a polyline keeps (indices): Ramer-Douglas-Peucker, the tolerance a share of the local radius."""
    keep = np.zeros(len(p), bool)
    keep[0] = keep[-1] = True
    stack = [(0, len(p) - 1)]
    while stack:
        a, b = stack.pop()
        if b <= a + 1:
            continue
        ab = p[b] - p[a]
        L2 = max(float(ab @ ab), 1e-12)
        q = p[a + 1:b]
        t = np.clip((q - p[a]) @ ab / L2, 0.0, 1.0)
        d = np.linalg.norm(q - (p[a] + t[:, None] * ab), axis=1)
        # (The radius off its straight line counts as a bend: a swelling kept where the wood swells.)
        dr = np.abs(r[a + 1:b] - (r[a] + t * (r[b] - r[a])))
        tol = np.maximum(tol_k * r[a + 1:b], tol_min)
        err = np.maximum(d, dr) - tol
        k = int(np.argmax(err))
        if err[k] > 0.0:
            m = a + 1 + k
            keep[m] = True
            stack += [(a, m), (m, b)]
    return np.nonzero(keep)[0]


def arclen(p):
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])


def project(p, q):
    """The arclength along polyline p of the point nearest q, and the distance."""
    a, b = p[:-1], p[1:]
    ab = b - a
    t = np.clip(np.einsum('ij,ij->i', q - a, ab) / np.maximum(np.einsum('ij,ij->i', ab, ab), 1e-12), 0.0, 1.0)
    c = a + t[:, None] * ab
    d = np.linalg.norm(c - q, axis=1)
    k = int(np.argmin(d))
    s = arclen(p)
    return float(s[k] + t[k] * np.linalg.norm(ab[k])), float(d[k])


def twig_parts(mesh):
    """A twig mesh's stem (the largest wood part: a centre line by slices along the twig's x, with radii) and its leaves
    (base, midrib, upper side, length, width; the base the end nearer the stem), in the twig's space."""
    v = np.array(mesh['v'], float)
    tris = mesh['tris']
    parent = list(range(len(v)))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    for t in tris:
        a, b, c = (find(x) for x in t[0])
        parent[b] = a
        parent[find(c)] = a
    comps = {}
    for t in tris:
        comps.setdefault(find(t[0][0]), []).append(t)
    mats = mesh['mats']
    wood = [ts for ts in comps.values() if mats[ts[0][2]] == 'Twig']
    stem_tris = max(wood, key=len)
    sv = v[sorted({i for t in stem_tris for i in t[0]})]
    x0, x1 = sv[:, 0].min(), sv[:, 0].max()
    # (Three slices: a twig's stem is short and nearly straight, and every segment is a tube drawn.)
    edges = np.linspace(x0, x1, 4)
    pts, rad = [], []
    for k in range(3):
        m = (sv[:, 0] >= edges[k]) & (sv[:, 0] <= edges[k + 1])
        if m.sum() < 3:
            continue
        c = sv[m].mean(0)
        pts.append(c)
        rad.append(float(np.mean(np.linalg.norm(sv[m][:, 1:] - c[1:], axis=1))))
    pts = np.array(pts)
    # (The ends: the stem's first and last slices pushed to its ends along their own line.)
    pts[0] = pts[0] + unit(pts[0] - pts[1]) * abs(pts[0][0] - x0)
    pts[-1] = pts[-1] + unit(pts[-1] - pts[-2]) * abs(x1 - pts[-1][0])
    leaves = []
    for ts in comps.values():
        if mats[ts[0][2]] != 'Leaves':
            continue
        p = v[sorted({i for t in ts for i in t[0]})]
        c = p.mean(0)
        _, sv_, vt = np.linalg.svd(p - c, full_matrices=False)
        # (The acorns and their cups are round, their stalks two faces: a leaf is long.)
        if sv_[0] / math.sqrt(len(p)) < 0.015 or len(ts) < 20:
            continue
        ax, across = vt[0], vt[1]
        n = np.zeros(3)
        for t in ts:
            a, b, cc = v[t[0]]
            n += np.cross(b - a, cc - a)
        up = vt[2] if vt[2] @ n >= 0.0 else -vt[2]
        u = (p - c) @ ax
        w = (p - c) @ across
        ends = [c + ax * u.min(), c + ax * u.max()]
        dist = [project(pts, e)[1] for e in ends]
        if dist[1] < dist[0]:
            ax, u = -ax, -u
        mid = c + across * (0.5 * (w.min() + w.max()))
        base = mid + ax * u.min()
        leaves.append(dict(p=base, dir=ax, up=up, len=float(u.max() - u.min()), wid=float(w.max() - w.min())))
    return dict(stem=pts, r=np.maximum(np.array(rad), 0.0008), leaves=leaves)


def frames(c):
    """Unit tangents and normals carried along a polyline (parallel transport)."""
    t = np.zeros_like(c)
    t[1:-1] = c[2:] - c[:-2]
    t[0] = c[1] - c[0]
    t[-1] = c[-1] - c[-2]
    t = np.array([unit(x) for x in t])
    n = np.zeros_like(c)
    a = np.array([1.0, 0.0, 0.0]) if abs(t[0][1]) < 0.9 else np.array([0.0, 0.0, 1.0])
    n[0] = unit(np.cross(t[0], np.cross(a, t[0])))
    for i in range(1, len(c)):
        m = n[i - 1] - t[i] * (n[i - 1] @ t[i])
        n[i] = unit(m, np.cross(t[i], [0.0, 1.0, 0.0]))
    return t, n


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('raw')
    ap.add_argument('out')
    ap.add_argument('--butt-r', type=float, default=0.85)
    ap.add_argument('--skeleton-r', type=float, default=0.04)
    ap.add_argument('--dead-r', type=float, default=0.01)
    ap.add_argument('--stats')
    o = ap.parse_args()
    raw = json.load(open(o.raw))
    br = raw['branches']

    # The branches kept: the living, the dead from --dead-r on, each under a kept parent.
    kept = [False] * len(br)
    for i, b in enumerate(br):
        kept[i] = (not b['dead'] or b['r'][0] >= o.dead_r) and (b['parent'] < 0 or kept[b['parent']])
    trunk = [i for i, b in enumerate(br) if b['parent'] < 0]
    r_butt = br[trunk[0]]['r'][0]
    ease = math.log(o.butt_r / EASE_FROM) / math.log(max(r_butt, EASE_FROM * 1.01) / EASE_FROM) if r_butt > o.butt_r else 1.0

    def eased(r):
        r = np.asarray(r, float)
        return np.where(r > EASE_FROM, EASE_FROM * (np.maximum(r, EASE_FROM) / EASE_FROM) ** ease, r)

    # Each kept branch simplified (engine space).
    poly = {}
    for i, b in enumerate(br):
        if not kept[i] or len(b['p']) < 2:
            kept[i] = False
            continue
        p = to_engine(b['p'])
        r = eased(b['r'])
        keep = rdp(p, r, 0.2, 0.006)
        poly[i] = (p[keep], r[keep])
    for i, b in enumerate(br):
        if kept[i] and b['parent'] >= 0 and not kept[b['parent']]:
            kept[i] = False
    # (A skeleton limb hangs from the skeleton: a thick branch under a thin one is grown wood with it.)
    is_skel = {}
    for i, b in enumerate(br):
        if not kept[i]:
            continue
        is_skel[i] = b['parent'] < 0 or (poly[i][1][0] >= o.skeleton_r and is_skel.get(b['parent'], False))
    skel = [i for i in range(len(br)) if is_skel.get(i)]
    grown = [i for i in range(len(br)) if kept[i] and not is_skel[i]]
    index = {}
    for k, i in enumerate(skel):
        index[i] = k
    for k, i in enumerate(grown):
        index[i] = len(skel) + k

    # The skeleton.
    sk = dtsk.Skeleton()
    sk.trunk_key = int.from_bytes(hashlib.sha256(os.path.basename(o.out).encode()).digest()[:8], 'little')
    rings, axes = [], []
    for i in skel:
        c, r = poly[i]
        t, n = frames(c)
        s = arclen(c)
        b = br[i]
        parent = index[b['parent']] if b['parent'] >= 0 else -1
        attach = project(poly[b['parent']][0], c[0])[0] if b['parent'] >= 0 else 0.0
        axes.append(dict(parent=parent, level=0 if parent < 0 else 1, attach=attach, first_ring=len(rings),
                         n_rings=len(c), climbable=0.0, flags=0, reserved=dtsk.NO_AXIS))
        for k in range(len(c)):
            rings.append((c[k], t[k], n[k], s[k], r[k], np.zeros(6), 0, 0.0))
    sk.axes = axes
    sk.rings = np.array(rings, dtsk.RING)

    # The grown axes: the thin branches, then the twigs' stems (each on the kept branch nearest its base).
    g_axes, g_pts = [], []
    level = {i: (0 if br[i]['parent'] < 0 else 1) for i in skel}
    for i in grown:
        c, r = poly[i]
        b = br[i]
        lv = min(level[b['parent']] + 1, 3)
        level[i] = lv
        g_axes.append([index[b['parent']], lv, project(poly[b['parent']][0], c[0])[0], len(g_pts), len(c), 1 if b['dead'] else 0])
        g_pts += [(c[k], max(float(r[k]), 0.0008)) for k in range(len(c))]
    owner, pts = [], []
    for i in skel + grown:
        if br[i]['dead']:
            continue
        for q in to_engine(br[i]['p']):
            owner.append(i)
            pts.append(q)
    tree = cKDTree(np.array(pts))
    parts = {name: twig_parts(m) for name, m in raw['meshes'].items()}
    leaves = []
    far = 0
    for inst in raw['instances']:
        m = np.array(inst['m'])
        part = parts[inst['o']]
        stem = to_engine(part['stem'] @ m[:3, :3].T + m[:3, 3])
        d, k = tree.query(stem[0])
        host = owner[k]
        far += d > 0.05
        twig = len(skel) + len(g_axes)
        g_axes.append([index[host], min(level[host] + 1, 3), project(poly[host][0], stem[0])[0], len(g_pts), len(stem), 0])
        g_pts += [(stem[j], float(part['r'][j])) for j in range(len(stem))]
        for f in part['leaves']:
            p = to_engine(m[:3, :3] @ f['p'] + m[:3, 3])
            dr = unit(to_engine(m[:3, :3] @ f['dir']))
            up = unit(to_engine(m[:3, :3] @ f['up']))
            up = unit(up - dr * (up @ dr))
            # (cross(dir, side) is the blade's upper side, as the generator's leaves.)
            side = unit(np.cross(up, dr))
            leaves.append((p, dr, side, f['len'], f['wid'], twig, project(stem, p)[0]))

    # The box and the crown grid: the leaf area per cell of half a metre.
    allp = np.concatenate([sk.rings['c'], np.array([q for q, _ in g_pts]), np.array([l[0] for l in leaves])])
    bmin, bmax = allp.min(0) - 0.05, allp.max(0) + 0.05
    sk.bmin, sk.bmax = bmin, bmax
    nxyz = np.maximum(np.ceil((bmax - bmin) / CELL).astype(int), 1)
    area = np.zeros((nxyz[1], nxyz[2], nxyz[0]))
    for l in leaves:
        q = l[0] + l[1] * (0.5 * l[3])
        x, y, z = np.clip(((q - bmin) / CELL).astype(int), 0, nxyz - 1)
        area[y, z, x] += l[3] * l[4] * BLADE_FILL
    occ = 1.0 - np.exp(-area / (CELL * CELL))
    sk.crown = {'n': tuple(int(x) for x in nxyz), 'origin': bmin, 'cell': CELL, 'reserved': 0}
    sk.grid = np.round(occ * 255.0).astype(np.uint8).tobytes()
    bad = dtsk.validate(sk)
    if bad:
        raise SystemExit('skeleton: ' + '; '.join(bad[:6]))
    blob = dtsk.pack(sk)

    head = struct.pack('<4s7I', b'DTGR', 1, len(blob), len(g_axes), len(g_pts), len(leaves), 0, 0)
    ax = b''.join(struct.pack('<iIfIII', *a) for a in g_axes)
    pt = np.array([(*q, r) for q, r in g_pts], '<f4').tobytes()
    lf = b''.join(struct.pack('<3f3f3fffIf', *l[0], *l[1], *l[2], l[3], l[4], l[5], l[6]) for l in leaves)
    data = head + blob + ax + pt + lf
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(o.out + '.tmp', o.out)
    la = np.array([[l[3], l[4]] for l in leaves])
    stats = dict(bytes=len(data), skeleton_axes=len(skel), rings=len(sk.rings), grown_axes=len(g_axes), points=len(g_pts),
                 twigs=len(raw['instances']), twigs_far_from_wood=int(far), leaves=len(leaves),
                 leaf_len=[round(float(x), 4) for x in np.quantile(la[:, 0], [0.05, 0.5, 0.95])],
                 leaf_wid=[round(float(x), 4) for x in np.quantile(la[:, 1], [0.05, 0.5, 0.95])],
                 leaf_area=round(float((la[:, 0] * la[:, 1]).sum() * BLADE_FILL), 1),
                 butt_r=[round(r_butt, 3), round(float(sk.rings['r0'][0]), 3)], ease=round(ease, 3),
                 box=[[round(float(x), 2) for x in bmin], [round(float(x), 2) for x in bmax]], crown=list(sk.crown['n']))
    print(json.dumps(stats))
    if o.stats:
        with open(o.stats, 'w') as f:
            json.dump(stats, f, indent=1)


if __name__ == '__main__':
    main()
