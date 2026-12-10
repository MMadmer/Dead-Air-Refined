# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A tree The Grove grew (export_grove.py's raw export) as a grown tree file, .dtgr version 2 (tools/trees/FORMAT.md,
"Grown tree file"; docs/dead-air/TREES.md, "Grown trees").

Every branch The Grove kept is an axis of the file as it grew - its nodes (simplified where they lie on a straight line
within a tenth of their radius) and its radii unchanged -, the trunk first, each branch after its parent and attached
where it leaves it. Dead branches thinner than --dead-r are left out. A branch that ends thick (a broken or shed limb's
stub, a cut top) is closed by a rounded end of bark. Each twig instance's stem is an axis on the living branch it grows
from (the nearest point of the wood to the stem's foot), as thick as the stem at its foot, its leaves the file's
leaves. Blender's axes (z up) become the
engine's (y up).

A conifer's needles are gathered into tufts along their shoots (--tufts: the species' tuft length, m), the elements the
engine draws a conifer's needles as.

The leaves take the size and the proportions of the layers the engine draws them with (a twig's leaves are often
another species', or a whole compound leaf where the species' layers are its leaflets): --leaf-len scales every leaf
about its petiole so that their median length is that (m), --leaf-aspect makes each one that many times longer than
wide (a conifer's tuft keeps its area), and --leaf-scale grows them all by a factor beyond that (a crown The Grove grew
sparser than the photographs). --leaf-keep keeps that share of the leaves, alike along every twig (a crown denser than
the photographs: a twig whose small leaves are drawn as whole compound leaves).

Usage: python -I grove_convert.py <raw.json> <out.dtgr> [--dead-r 0.006] [--tufts 0.1] [--leaf-len 0.08]
       [--leaf-aspect 2] [--leaf-scale 1] [--leaf-keep 1] [--stats <stats.json>]"""
import argparse
import json
import math
import os
import struct

import numpy as np
from scipy.spatial import cKDTree

# The generator's blade fill (da_shrub_gen.cpp kBladeFill): a leaf's area from its element's length and width.
BLADE_FILL = 0.67
# The base radii (m) from which a branch is the engine's level 1 (a limb) and level 2 (a branch); thinner ones are 3.
LEVEL_R = (0.04, 0.012)
# A branch whose last radius is this (m) or more ends in a rounded end, not an open tube.
NUB_R = 0.0035
# How far (m) from a twig's origin its stem is measured, and the thickest stem (m, a radius) a twig is given.
FOOT, STEM_R = 0.015, 0.006
# The wood's sample spacing (m) for finding a twig's branch.
SAMPLE = 0.02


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


def twig_parts(mesh, tuft=0.0):
    """A twig mesh's stem (the wood part at the twig's origin: a centre line by slices along the twig's x from the end
    at the origin, with radii) and its leaves (base, midrib, upper side, length, width; the base the end nearer the
    wood), in the twig's space. With tuft (m) its needles are gathered into tufts instead: a piece of that length of
    the shoot nearest their bases is one element."""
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
    # (A twig pack names its materials its own way: the wood's name says twig, bark, wood, stem or branch; the rest are
    # leaves or needles.)
    # A conifer pack may give its needles the wood's material: a needle is a part of a few faces, a shoot a tube of
    # hundreds.
    mats = [any(w in m.lower() for w in ('twig', 'bark', 'wood', 'stem', 'branch')) for m in mesh['mats']]

    def is_wood(ts):
        return mats[ts[0][2]] and (tuft <= 0.0 or len(ts) >= 24)

    wood = [ts for ts in comps.values() if is_wood(ts)]
    # (The stem is the wood part at the twig's origin, where the instance sits on its branch.)
    stem_tris = min(wood, key=lambda ts: np.linalg.norm(v[[i for t in ts for i in t[0]]], axis=1).min())
    sv = v[sorted({i for t in stem_tris for i in t[0]})]
    x0, x1 = sv[:, 0].min(), sv[:, 0].max()
    # (Three slices: a twig's stem is short and nearly straight, and every segment is a tube drawn.)
    edges = np.linspace(x0, x1, 4)
    pts = []
    for k in range(3):
        m = (sv[:, 0] >= edges[k]) & (sv[:, 0] <= edges[k + 1])
        if m.sum() >= 3:
            pts.append(sv[m].mean(0))
    pts = np.array(pts)
    # (The ends: the stem's first and last slices pushed to its ends along their own line; the foot is the end at the
    # twig's origin, where the instance sits on its branch.)
    pts[0] = pts[0] + unit(pts[0] - pts[1]) * abs(pts[0][0] - x0)
    pts[-1] = pts[-1] + unit(pts[-1] - pts[-2]) * abs(x1 - pts[-1][0])
    if np.linalg.norm(pts[-1]) < np.linalg.norm(pts[0]):
        pts = pts[::-1].copy()
    # The radius is the stem's at its foot, where it is a plain tube (further on a twig pack's stem may fork, bend or
    # carry its pods, buds and needles in one part): the median distance of the vertices there from the stem's line,
    # tapering to seven tenths at the tip.
    near = np.linalg.norm(sv, axis=1)
    foot = sv[near <= max(FOOT, np.sort(near)[min(23, len(near) - 1)])]
    d = unit(pts[1] - pts[0])
    rel = foot - foot.mean(0)
    r0 = float(np.median(np.linalg.norm(rel - np.outer(rel @ d, d), axis=1)))
    rad = list(min(max(r0, 0.0008), STEM_R) * (1.0 - 0.3 * np.arange(len(pts)) / max(len(pts) - 1, 1)))
    wood_v = cKDTree(v[sorted({i for ts in wood for t in ts for i in t[0]})])
    blades = []
    for ts in comps.values():
        if is_wood(ts):
            continue
        p = v[sorted({i for t in ts for i in t[0]})]
        c = p.mean(0)
        _, sv_, vt = np.linalg.svd(p - c, full_matrices=False)
        ax, across = vt[0], vt[1]
        u = (p - c) @ ax
        w = (p - c) @ across
        if tuft > 0.0:
            # (A needle, or a pair of them, is long and thin whatever its triangles.)
            if u.max() - u.min() < 2.0 * (w.max() - w.min()):
                continue
        # (Fruit and their cups are round, their stalks two faces: a leaf is long. The engine sets the species' own
        # fruit.)
        elif sv_[0] / math.sqrt(len(p)) < 0.015 or len(ts) < 20:
            continue
        n = np.zeros(3)
        for t in ts:
            a, b, cc = v[t[0]]
            n += np.cross(b - a, cc - a)
        up = vt[2] if len(vt) > 2 and vt[2] @ n >= 0.0 else (-vt[2] if len(vt) > 2 else unit(np.cross(ax, across)))
        ends = [c + ax * u.min(), c + ax * u.max()]
        if wood_v.query(ends[1])[0] < wood_v.query(ends[0])[0]:
            ax, u = -ax, -u
        mid = c + across * (0.5 * (w.min() + w.max()))
        base = mid + ax * u.min()
        blades.append(dict(p=base, dir=ax, up=up, len=float(u.max() - u.min()), wid=float(w.max() - w.min())))
    if tuft <= 0.0 or not blades:
        return dict(stem=pts, r=np.maximum(np.array(rad), 0.0008), leaves=blades)

    # The tufts: each needle on the shoot nearest its base, each shoot cut into pieces of the tuft's length along its
    # own line; a piece's needles are one element along the shoot from its first base, as long as its needles reach
    # along it and as wide as their tips reach round it.
    shoot_v = [v[sorted({i for t in ts for i in t[0]})] for ts in wood]
    label = np.concatenate([np.full(len(q), k) for k, q in enumerate(shoot_v)])
    near = cKDTree(np.vstack(shoot_v))
    by_shoot = {}
    for f in blades:
        by_shoot.setdefault(int(label[near.query(f['p'])[1]]), []).append(f)
    tufts = []
    for k, group in by_shoot.items():
        q = shoot_v[k]
        c = q.mean(0)
        line = np.linalg.svd(q - c, full_matrices=False)[2][0]
        # (Along the shoot away from the twig's origin.)
        if (q @ line).argmax() == np.linalg.norm(q, axis=1).argmin():
            line = -line
        b = np.array([f['p'] for f in group])
        tips = np.array([f['p'] + f['dir'] * f['len'] for f in group])
        tb = (b - c) @ line
        piece = np.floor((tb - tb.min()) / tuft).astype(int)
        for j in np.unique(piece):
            m = piece == j
            ends = np.vstack([b[m], tips[m]])
            t = (ends - c) @ line
            start = c + line * t.min()
            rel = tips[m] - start
            across = np.linalg.norm(rel - np.outer(rel @ line, line), axis=1)
            up = unit(np.mean([f['up'] for f, mm in zip(group, m) if mm], 0))
            up = unit(up - line * (up @ line), unit(np.cross(line, [0.0, 0.0, 1.0])))
            width = max(2.0 * float(np.quantile(across, 0.9)), 0.004)
            tufts.append(dict(p=start, dir=line, up=up, len=float(max(t.max() - t.min(), 0.01)), wid=min(width, 0.99)))
    return dict(stem=pts, r=np.maximum(np.array(rad), 0.0008), leaves=tufts)


def rounded_end(c, r):
    """A branch that ends thick closed by a rounded end of bark: a quarter circle of points past its last one."""
    if r[-1] < NUB_R or len(c) < 2:
        return c, r
    d = unit(c[-1] - c[-2])
    tail_p, tail_r = [], []
    for t in (0.5, 0.8, 0.95):
        tail_p.append(c[-1] + d * (r[-1] * t * 0.85))
        tail_r.append(max(r[-1] * math.sqrt(1.0 - t * t), 0.0008))
    return np.vstack([c, tail_p]), np.concatenate([r, tail_r])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('raw')
    ap.add_argument('out')
    ap.add_argument('--dead-r', type=float, default=0.006)
    ap.add_argument('--tufts', type=float, default=0.0)
    ap.add_argument('--leaf-len', type=float, default=0.0)
    ap.add_argument('--leaf-aspect', type=float, default=0.0)
    ap.add_argument('--leaf-scale', type=float, default=1.0)
    ap.add_argument('--leaf-keep', type=float, default=1.0)
    ap.add_argument('--stats')
    o = ap.parse_args()
    raw = json.load(open(o.raw))
    br = raw['branches']
    if not br or br[0]['parent'] >= 0:
        raise SystemExit('no trunk first')

    # The branches kept: the living, the dead from --dead-r on, each under a kept parent (a parent precedes its child).
    kept = [False] * len(br)
    for i, b in enumerate(br):
        kept[i] = (len(b['p']) >= 2 and (not b['dead'] or b['r'][0] >= o.dead_r) and
                   (b['parent'] < 0 or (b['parent'] < i and kept[b['parent']])))
    if not kept[0]:
        raise SystemExit('the trunk has no wood')

    # Each kept branch simplified (engine space), its level, its place on its parent.
    poly, level, index, axes, points = {}, {}, {}, [], []
    for i, b in enumerate(br):
        if not kept[i]:
            continue
        p = to_engine(b['p'])
        r = np.maximum(np.asarray(b['r'], float), 0.0008)
        keep = rdp(p, r, 0.1, 0.003)
        c, rr = p[keep], r[keep]
        if b['parent'] < 0:
            lv, parent, attach = 0, -1, 0.0
        else:
            pp = poly[b['parent']][0]
            cls = 1 if rr[0] >= LEVEL_R[0] else 2 if rr[0] >= LEVEL_R[1] else 3
            lv = max(cls, level[b['parent']], 1)
            parent, attach = index[b['parent']], project(pp, c[0])[0]
        poly[i] = (c, rr)
        level[i] = lv
        index[i] = len(axes)
        c, rr = rounded_end(c, rr)
        axes.append([parent, lv, attach, len(points), len(c), 1 if b['dead'] else 0])
        points += [(c[k], float(rr[k])) for k in range(len(c))]
    n_wood = len(axes)

    # The living wood sampled along its centre lines: a twig grows from the branch nearest its stem's foot.
    owner, at, samp = [], [], []
    for i, (c, rr) in poly.items():
        if br[i]['dead']:
            continue
        s = arclen(c)
        for k in range(len(c) - 1):
            n = max(int(math.ceil((s[k + 1] - s[k]) / SAMPLE)), 1)
            for j in range(n):
                t = j / n
                samp.append(c[k] + (c[k + 1] - c[k]) * t)
                owner.append(i)
                at.append(s[k] + (s[k + 1] - s[k]) * t)
        samp.append(c[-1])
        owner.append(i)
        at.append(s[-1])
    tree = cKDTree(np.array(samp))
    parts = {name: twig_parts(m, o.tufts) for name, m in raw['meshes'].items()}
    leaves = []
    far = 0
    for inst in raw['instances']:
        m = np.array(inst['m'])
        part = parts[inst['o']]
        stem = to_engine(part['stem'] @ m[:3, :3].T + m[:3, 3])
        rad = [float(x) for x in part['r']]
        d, k = tree.query(stem[0])
        host = owner[k]
        far += d > 0.05
        # (The stem starts inside its branch: from the branch's centre line where it leaves it.)
        if d > 0.002:
            stem = np.vstack([samp[k], stem])
            rad = [rad[0]] + rad
        twig = len(axes)
        axes.append([index[host], min(level[host] + 1, 3), float(at[k]), len(points), len(stem), 0])
        points += [(stem[j], rad[j]) for j in range(len(stem))]
        for f in part['leaves']:
            p = to_engine(m[:3, :3] @ f['p'] + m[:3, 3])
            dr = unit(to_engine(m[:3, :3] @ f['dir']))
            up = unit(to_engine(m[:3, :3] @ f['up']))
            up = unit(up - dr * (up @ dr))
            # (cross(dir, side) is the blade's upper side, as the generator's leaves.)
            side = unit(np.cross(up, dr))
            leaves.append((p, dr, side, f['len'], f['wid'], twig, project(stem, p)[0]))
    if leaves and o.tufts > 0.0 and o.leaf_aspect > 0.0:
        # (A tuft keeps its area and takes the proportions of the needle layers it is drawn with.)
        leaves = [(p, dr, side, math.sqrt(ln * wd * o.leaf_aspect) * o.leaf_scale,
                   math.sqrt(ln * wd / o.leaf_aspect) * o.leaf_scale, twig, at)
                  for p, dr, side, ln, wd, twig, at in leaves]
    elif leaves and (o.leaf_len > 0.0 or o.leaf_aspect > 0.0 or o.leaf_scale != 1.0):
        k = o.leaf_scale * (o.leaf_len / float(np.median([l[3] for l in leaves])) if o.leaf_len > 0.0 else 1.0)
        leaves = [(p, dr, side, ln * k, ln * k / o.leaf_aspect if o.leaf_aspect > 0.0 else wd * k, twig, at)
                  for p, dr, side, ln, wd, twig, at in leaves]
    if o.leaf_keep < 1.0:
        # (A golden-ratio sequence over the leaves in their twigs' order takes the same share of every twig.)
        leaves = [l for i, l in enumerate(leaves) if (i * 0.6180339887) % 1.0 < o.leaf_keep]
    bad = [l for l in leaves if not (0.0 < l[3] < 1.0 and 0.0 < l[4] < 1.0)]
    if bad:
        raise SystemExit(f'{len(bad)} leaves of a bad size')

    head = struct.pack('<4s7I', b'DTGR', 2, len(axes), len(points), len(leaves), 0, 0, 0)
    ax = b''.join(struct.pack('<iIfIII', *a) for a in axes)
    pt = np.array([(*q, r) for q, r in points], '<f4').tobytes()
    lf = b''.join(struct.pack('<3f3f3fffIf', *l[0], *l[1], *l[2], l[3], l[4], l[5], l[6]) for l in leaves)
    data = head + ax + pt + lf
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out + '.tmp', 'wb') as f:
        f.write(data)
    os.replace(o.out + '.tmp', o.out)
    allp = np.array([q for q, _ in points])
    la = np.array([[l[3], l[4]] for l in leaves]) if leaves else np.zeros((1, 2))
    levels = [sum(1 for a in axes[:n_wood] if a[1] == lv) for lv in range(4)]
    stats = dict(bytes=len(data), wood_axes=n_wood, levels=levels, twigs=len(raw['instances']),
                 twigs_far_from_wood=int(far),
                 points=len(points), leaves=len(leaves),
                 leaf_len=[round(float(x), 4) for x in np.quantile(la[:, 0], [0.05, 0.5, 0.95])],
                 leaf_wid=[round(float(x), 4) for x in np.quantile(la[:, 1], [0.05, 0.5, 0.95])],
                 leaf_area=round(float((la[:, 0] * la[:, 1]).sum() * BLADE_FILL), 1),
                 butt_r=round(float(points[0][1]), 3), height=round(float(allp[:, 1].max()), 2),
                 box=[[round(float(x), 2) for x in allp.min(0)], [round(float(x), 2) for x in allp.max(0)]])
    print(json.dumps(stats))
    if o.stats:
        with open(o.stats, 'w') as f:
            json.dump(stats, f, indent=1)


if __name__ == '__main__':
    main()
