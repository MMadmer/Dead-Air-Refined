# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""A tree The Grove grew (export_grove.py's raw export) as a grown tree file, .dtgr version 2 (tools/trees/FORMAT.md,
"Grown tree file"; docs/dead-air/TREES.md, "Grown trees").

Every branch The Grove kept is an axis of the file as it grew - its nodes (simplified where they lie on a straight line
within a tenth of their radius) and its radii unchanged -, the trunk first, each branch after its parent and attached
where it leaves it. Dead branches thinner than --dead-r are left out. A branch that ends thick (a broken or shed limb's
stub, a cut top) is closed by a rounded end of bark. Each twig instance's wood is axes - every part of it, its forks
too, as centre lines (wood_lines) -: its stem on the living branch it grows from (the nearest point of the wood to the
stem's foot), its side shoots on the shoot they leave, each as thick as it is at its foot; its leaves are the file's
leaves, each on the shoot nearest its base and drawn to within LEAF_REACH of it (a twig whose stem alone was kept hung
a poplar's leaves a hand off any wood). Blender's axes (z up) become the engine's (y up).

A conifer's needles are gathered into tufts along their shoots (--tufts: the species' tuft length, m), the elements the
engine draws a conifer's needles as.

The leaves take the size and the proportions of the layers the engine draws them with (a twig's leaves are often
another species', or a whole compound leaf where the species' layers are its leaflets): --leaf-len scales every leaf
about its petiole so that their median length is that (m), --leaf-aspect makes each one that many times longer than
wide (a conifer's tuft keeps its area), and --leaf-scale grows them all by a factor beyond that (a crown The Grove grew
sparser than the photographs). --leaf-keep keeps that share of the leaves, alike along every twig (a crown denser than
the photographs: a twig whose small leaves are drawn as whole compound leaves). --leaves-per-m holds the leaves to
that many a metre of the tree's height: whole twigs go, the crown's inner ones first, and the leaves left grow (by
--leaf-grow-cap at most) to keep the crown's cover.

Usage: python -I grove_convert.py <raw.json> <out.dtgr> [--dead-r 0.006] [--tufts 0.1] [--leaf-len 0.08]
       [--leaf-aspect 2] [--leaf-scale 1] [--leaf-keep 1] [--leaves-per-m 0] [--leaf-grow-cap 1.6]
       [--stats <stats.json>]"""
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
# The thickest stem (m, a radius) a twig is given.
STEM_R = 0.006
# The wood's sample spacing (m) for finding a twig's branch.
SAMPLE = 0.02
# A twig's wood is sliced by the distance along its surface from its foot every SKEL_STEP (m); a side shoot shorter
# than SKEL_MIN (m) is left to the shoot it grows from.
SKEL_STEP, SKEL_MIN = 0.008, 0.03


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


def wood_lines(v, parts):
    """A twig's wood as centre lines: every part of it (a tube, or a stem that forks) sliced by the distance along its
    surface from its foot - the part nearest the twig's origin first, from its end there, each other part from its end
    nearest the lines made before it -, each slice's pieces a point of the line, the pieces joined slice to slice. From
    the foot each line follows its longest way on, and every other way is a line of its own from the point it leaves.
    Each line: points, radii and its parent line (-1 the twig's branch); a line's first point is where it leaves its
    parent."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components, dijkstra
    lines = []
    todo = [np.array(sorted({j for t in ts for j in t[0]})) for ts in parts]
    tris = list(parts)
    while todo:
        if lines:
            near = cKDTree(np.vstack([ln['p'] for ln in lines]))
            gap = [near.query(v[ids])[0] for ids in todo]
        else:
            gap = [np.linalg.norm(v[ids], axis=1) for ids in todo]
        k = int(np.argmin([g.min() for g in gap]))
        ids, ts, gk = todo.pop(k), tris.pop(k), gap.pop(k)
        loc = {j: i for i, j in enumerate(ids)}
        q = v[ids]
        e = np.array([(loc[t[0][x]], loc[t[0][(x + 1) % 3]]) for t in ts for x in range(3)])
        # (Each edge once: a matrix sums repeated entries, and an edge two triangles share came out twice as long.)
        eu = np.unique(np.sort(e, axis=1), axis=0)
        w = np.linalg.norm(q[eu[:, 0]] - q[eu[:, 1]], axis=1) + 1e-9
        ij = (np.concatenate([eu[:, 0], eu[:, 1]]), np.concatenate([eu[:, 1], eu[:, 0]]))
        g = coo_matrix((np.concatenate([w, w]), ij), shape=(len(q), len(q))).tocsr()
        # (The foot is the ring of the part's end, so its slices are rings round the tube, not bands across it.)
        roots = np.nonzero(gk <= gk.min() + 0.004)[0]
        dist = dijkstra(g, indices=roots, min_only=True)
        dist[~np.isfinite(dist)] = 0.0
        sl = np.floor(dist / SKEL_STEP).astype(int)
        same = sl[e[:, 0]] == sl[e[:, 1]]
        n_nodes, lab = connected_components(coo_matrix((np.ones(int(same.sum())), (e[same, 0], e[same, 1])),
                                                       shape=(len(q), len(q))), directed=False)
        cnt = np.bincount(lab, minlength=n_nodes).astype(float)
        cen = np.stack([np.bincount(lab, weights=q[:, x], minlength=n_nodes) for x in range(3)], 1) / cnt[:, None]
        rad = np.bincount(lab, weights=np.linalg.norm(q - cen[lab], axis=1), minlength=n_nodes) / cnt
        node_sl = np.zeros(n_nodes, int)
        node_sl[lab] = sl
        # (A piece's parent: of the pieces of earlier slices it shares an edge with, the latest - a coarse tube's edge
        # may span several slices -, and of those the one it shares the most edges with.)
        step = ~same
        a_, b_ = lab[e[step, 0]], lab[e[step, 1]]
        hi = np.where(node_sl[a_] > node_sl[b_], a_, b_)
        lo = np.where(node_sl[a_] > node_sl[b_], b_, a_)
        votes = {}
        for x, y in zip(hi.tolist(), lo.tolist()):
            votes[(x, y)] = votes.get((x, y), 0) + 1
        parent = np.full(n_nodes, -1)
        best = np.full(n_nodes, -1.0)
        for (x, y), c in votes.items():
            key = node_sl[y] * 1e6 + c
            if key > best[x]:
                best[x], parent[x] = key, y
        kids = [[] for _ in range(n_nodes)]
        for x in range(n_nodes):
            if parent[x] >= 0:
                kids[parent[x]].append(x)
        # (Each piece's longest way on, in slices.)
        depth = np.zeros(n_nodes)
        for x in sorted(range(n_nodes), key=lambda x: -node_sl[x]):
            if kids[x]:
                depth[x] = 1.0 + max(depth[c] for c in kids[x])
        node_line = {}
        stack = [(x, None) for x in range(n_nodes) if parent[x] < 0 and node_sl[x] == 0]
        stack.sort(key=lambda t: depth[t[0]])
        first = True
        while stack:
            x, frm = stack.pop()
            chain = [x]
            while kids[chain[-1]]:
                ks = sorted(kids[chain[-1]], key=lambda c: -depth[c])
                stack.extend((c, chain[-1]) for c in ks[1:])
                chain.append(ks[0])
            pts, rr = cen[chain], rad[chain]
            if frm is None:
                if not first:
                    continue
                first = False
                par = -1
                if lines:
                    # (A part apart from the lines made before it: from the nearest point of them.)
                    d, j = near.query(pts[0])
                    offs = np.cumsum([0] + [len(ln['p']) for ln in lines])
                    par = int(np.searchsorted(offs, j, side='right') - 1)
                    pts = np.vstack([near.data[j], pts])
                    rr = np.concatenate([[rr[0]], rr])
                elif len(pts) < 2:
                    # (A twig's first part within one slice - a stub of wood shorter than a step: from its foot to its
                    # farthest point, or the twig would have no line for its leaves.)
                    pts = np.vstack([pts, q[int(np.argmax(dist))]])
                    rr = np.concatenate([rr, rr])
            else:
                if frm not in node_line:
                    continue
                par = node_line[frm]
                pts = np.vstack([cen[frm], pts])
                rr = np.concatenate([[rr[0]], rr])
            if len(pts) < 2 or (lines and arclen(pts)[-1] < SKEL_MIN):
                continue
            for n in chain:
                node_line[n] = len(lines)
            lines.append(dict(p=pts, r=rr, parent=par))
    for ln in lines:
        # (A slice's radius is its piece's spread round its middle: the foot's for the line, tapering to seven
        # tenths.)
        s_ = arclen(ln['p'])
        r0 = float(np.median(ln['r'][1:4] if len(ln['r']) > 3 else ln['r']))
        ln['r'] = np.clip(r0 * (1.0 - 0.3 * s_ / max(s_[-1], 1e-6)), 0.0008, STEM_R)
        keep = rdp(ln["p"], ln["r"], 1.0, 0.004)
        ln['p'], ln['r'] = ln['p'][keep], ln['r'][keep]
    return lines


# The farthest (m) a leaf's base stands from its twig's wood: a stalk the wood lacks (a twig pack's petioles of their
# own, too thin to be wood) would leave the blade in the air.
LEAF_REACH = 0.012


def on_lines(lines, leaves):
    """Each leaf on the line nearest its base, its base drawn to within LEAF_REACH of it."""
    for f in leaves:
        d, i = min((project(ln['p'], f['p'])[1], i) for i, ln in enumerate(lines))
        f['line'] = i
        if d > LEAF_REACH:
            p = lines[i]['p']
            s = arclen(p)
            at = project(p, f['p'])[0]
            k = min(int(np.searchsorted(s, at, side='right')) - 1, len(p) - 2)
            q = p[k] + (p[k + 1] - p[k]) * ((at - s[k]) / max(s[k + 1] - s[k], 1e-9))
            f['p'] = q + (f['p'] - q) * (LEAF_REACH / d)
    return leaves


def twig_parts(mesh, tuft=0.0):
    """A twig mesh's wood as centre lines with radii (wood_lines: the first from the twig's origin) and its leaves
    (base, midrib, upper side, length, width, the line nearest the base; the base the end nearer the wood), in the twig's
    space. With tuft (m) its needles are gathered into tufts instead: a piece of that length of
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
    lines = wood_lines(v, wood)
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
        return dict(lines=lines, leaves=on_lines(lines, blades))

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
    return dict(lines=lines, leaves=on_lines(lines, tufts))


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
    ap.add_argument('--leaves-per-m', type=float, default=0.0)
    ap.add_argument('--leaf-grow-cap', type=float, default=1.6)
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
    # The leaf budget (--leaves-per-m of the tree's height): over it whole twigs go, the crown's inner ones first (by
    # their place in the ellipsoid of all the twigs, with a share of chance so that it does not thin to a shell), and
    # the leaves left grow by up to --leaf-grow-cap to cover what the twigs gone covered.
    insts = raw['instances']
    n_leaf = np.array([len(parts[i['o']]['leaves']) for i in insts], float) * o.leaf_keep
    ys = np.array([q[0][1] for q in points]) if points else np.zeros(1)
    budget = o.leaves_per_m * float(ys.max() - ys.min()) if o.leaves_per_m > 0.0 else math.inf
    keep_twig = np.ones(len(insts), bool)
    grow = 1.0
    if insts and n_leaf.sum() > budget:
        pos = to_engine(np.array([np.array(i['m'])[:3, 3] for i in insts]))
        c = pos.mean(0)
        ext = np.maximum(np.quantile(np.abs(pos - c), 0.95, axis=0), 1e-3)
        rng = np.random.default_rng(len(insts))
        score = np.linalg.norm((pos - c) / ext, axis=1) + 0.6 * rng.random(len(insts))
        order = np.argsort(-score)
        keep_twig[order[np.cumsum(n_leaf[order]) > budget]] = False
        grow = min(math.sqrt(n_leaf.sum() / max(n_leaf[keep_twig].sum(), 1.0)), o.leaf_grow_cap)
        o.leaf_scale *= grow
    for ii, inst in enumerate(insts):
        if not keep_twig[ii]:
            continue
        m = np.array(inst['m'])
        part = parts[inst['o']]
        lines = [to_engine(ln['p'] @ m[:3, :3].T + m[:3, 3]) for ln in part['lines']]
        d, k = tree.query(lines[0][0])
        host = owner[k]
        far += d > 0.05
        ids = []
        for li, (ln, pl) in enumerate(zip(part['lines'], lines)):
            rad = [float(x) for x in ln['r']]
            if ln['parent'] < 0:
                # (The twig's stem starts inside its branch: from the branch's centre line where it leaves it.)
                if d > 0.002:
                    pl = lines[li] = np.vstack([samp[k], pl])
                    rad = [rad[0]] + rad
                axes.append([index[host], min(level[host] + 1, 3), float(at[k]), len(points), len(pl), 0])
            else:
                par = ids[ln['parent']]
                axes.append([par, 3, project(lines[ln['parent']], pl[0])[0], len(points), len(pl), 0])
            ids.append(len(axes) - 1)
            points += [(pl[j], rad[j]) for j in range(len(pl))]
        for f in part['leaves']:
            p = to_engine(m[:3, :3] @ f['p'] + m[:3, 3])
            dr = unit(to_engine(m[:3, :3] @ f['dir']))
            up = unit(to_engine(m[:3, :3] @ f['up']))
            up = unit(up - dr * (up @ dr))
            # (cross(dir, side) is the blade's upper side, as the generator's leaves.)
            side = unit(np.cross(up, dr))
            leaves.append((p, dr, side, f['len'], f['wid'], ids[f['line']], project(lines[f['line']], p)[0]))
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
                 twigs_kept=int(keep_twig.sum()), leaf_grow=round(grow, 3),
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
