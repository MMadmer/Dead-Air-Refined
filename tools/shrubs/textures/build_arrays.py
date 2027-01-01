# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Builds the shrubs' and the trees' texture arrays from the generators' layers (docs/dead-air/SHRUBS.md,
docs/dead-air/TREES_TEXTURES.md).

make_leaf_textures.py and make_bark_textures.py write PNG layers and their manifests, the trees' barks are the
photographed tiles of tools/trees/textures/bark_make.py (its work folder's layers.json) and the trees' leaves and
needles the photographed layers of tools/trees/textures/leaf_layers.py (its work folder's layers.json, after the
shrubs'); this script
- compresses each layer to BC7 with a full mip chain (the leaves' coverage kept at the alpha test's 0.5 in every
  mip, the bark's mips filtered as the tile wraps) and assembles the layers in manifest order into texture arrays
  (a layer smaller than an array's largest is resampled to it first: the shrubs' bark tiles to the trees');
  a layer's compressed slice is cached under the hash of its PNG, the encoder's arguments and texconv.exe
  (build/arrays/cache), so only the changed layers are encoded again, and the shrubs' slices are checked against
  the ones pinned at the first build (build/arrays/shrub_slices.json: the shrub data references them),
- writes da/shrub_leaf_d, shrub_leaf_n, shrub_bark_d and shrub_bark_n.dds into the asset source (Dead-Air-Refined_Assets),
- writes out/leaf_layers.json (the leaf arrays' layers in their order, each species' layers: the shrubs' manifest
  with the trees' photographed layers after it) and out/tree_layers.json: each tree species' layers, its leaves'
  coverage and the element they are drawn at (the keys tools/trees/make_trees.py writes into its species, as
  make_shrubs.py does for the shrubs), the trees' layers' coverage and bark means,
- writes texture_stats.json and, by leaf_cards.py, the cards the leaves are drawn on (configs/engine/leaf_cards.ltx).

A species' leaves are its layers a..b (one by each leaf's hash, r3/da_shrub_common.h shrub_leaf_layer): a photographed
species' are its single leaves (a compound or palmate species' leaflets one by one, or its whole leaves where
tree_leaf_botany.py COMPOUND says so; a conifer's needle tufts), every one an element of the species' proportions
(its layers' mean length over width): a layer of other proportions is drawn into it at its own (build/arrays/even), a
narrower one centred across it, a broader one shortened toward its petiole.

usage: build_arrays.py [--tools <DirectXTex bin>] [--src <dir with the manifests and build/>] [--repin-shrubs] [--bark]
"""
import argparse
import concurrent.futures
import hashlib
import json
import math
import os
import re
import struct
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
sys.path.insert(0, os.path.join(REPO, 'tools'))
from places import find  # noqa: E402

# Textures are content: they go to the asset source (Dead-Air-Refined_Assets), not into the repository.
ASSETS = str(find('assets', 'source', 'gamedata'))
OUT = os.path.join(ASSETS, 'textures', 'da')
WORK = os.path.join(HERE, 'build', 'arrays')
CACHE = os.path.join(WORK, 'cache')
PINS = os.path.join(WORK, 'shrub_slices.json')
TOOLS = str(find('asset_tools', 'dxtex-build', 'bin'))
SRC = HERE
sys.path.insert(0, os.path.join(REPO, 'tools', 'trees', 'textures'))
import bark_table as BT  # noqa: E402
sys.path.insert(0, HERE)
import leaf_cards  # noqa: E402

# The trees' photographed leaf layers (tools/trees/textures/leaf_layers.py's work folder).
LEAF_WORK = os.path.normpath(os.environ.get('DAR_TREE_LEAF_WORK') or os.path.join(BT.WORK, '..', 'leaf'))
EVEN = os.path.join(WORK, 'even')
# A photographed layer's element in its square (tools/trees/textures/leaf_layers.py): v from the petiole's end, u.
V0, V1, U0, U1 = 0.016, 0.984, 0.03, 0.97


def load(name):
    return load_json(os.path.join(SRC, name))


def with_tree_barks(bark):
    """The bark manifest with the trees' photographed barks after the shrubs' types (layers.json of
    tools/trees/textures/bark_make.py): a texture of zone base or all is its species' lower bark, of zone upper or all
    their upper bark (a species without an upper one wears its lower one all the way up), dead and burnt ones belong to
    no species; a tile's scale is its side over the shrubs' tile. Returns the manifest and each type's layer files
    (without _d.png / _n.png)."""
    types = list(bark['types'])
    files = [os.path.join(SRC, 'build', 'bark', t['name']) for t in types]
    species, upper = dict(bark['species']), {}
    names = {t['name'] for t in types}
    for t in load_json(os.path.join(BT.WORK, 'layers.json')):
        if t['name'] in names:
            raise SystemExit('tree bark %s: a shrub bark has the name' % t['name'])
        i = len(types)
        lower = t['species'] if t['zone'] in ('base', 'all') else []
        up = t['species'] if t['zone'] == 'upper' else []
        types.append(dict(name=t['name'], species=lower, upper=up, scale=round(t['metres'] / bark['metres'], 4),
                          tree=True))
        files.append(os.path.join(BT.WORK, 'layer', t['name']))
        for s in lower:
            species[s] = i
        for s in up:
            upper[s] = i
    for t in types:
        for s in t.get('species', []) if t.get('tree') else []:
            upper.setdefault(s, species[s])
    for s in upper:
        if s not in species:
            raise SystemExit('tree bark: %s has an upper bark and no lower one' % s)
    return dict(bark, types=types, species=species, species_upper=upper), files


def each(fn, items):
    """fn over the items on every core, the results in their order."""
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        return list(pool.map(fn, items))


def evened(name, src, aspect, target):
    """A photographed layer (src: its files without _d.png / _n.png) in an element of the target's length over width,
    drawn at its own (aspect): a narrower one centred across the element, a broader one shortened toward its petiole's
    end, its relief steeper by as much as it is squeezed (build/arrays/even/<name>). Returns the files' stem: src itself
    where the proportions agree."""
    s = target / aspect
    if abs(s - 1.0) < 0.02:
        return src
    across = s < 1.0
    k = s if across else 1.0 / s
    out = []
    for suffix, empty in (('_d', (128, 0, 0, 0)), ('_n', (128, 128, 128, 128))):
        a = np.asarray(Image.open(src + suffix + '.png').convert('RGBA'))
        n = a.shape[0]
        w, h = (int(round(n * k)), n) if across else (n, int(round(n * k)))
        # (Each channel on its own: the alpha and the colour channels are data, as in sized.)
        ch = [np.asarray(Image.fromarray(np.ascontiguousarray(a[..., c])).resize((w, h), Image.LANCZOS), np.float64)
              for c in range(4)]
        if suffix == '_n':
            x, y = ch[0] / 127.5 - 1.0, ch[1] / 127.5 - 1.0
            z = np.sqrt(np.clip(1.0 - x * x - y * y, 0.0, 1.0))
            if across:
                x = x / k
            else:
                y = y / k
            m = np.sqrt(x * x + y * y + z * z) + 1e-9
            ch[0], ch[1] = (x / m + 1.0) * 127.5, (y / m + 1.0) * 127.5
        sq = np.empty((n, n, 4), np.uint8)
        sq[...] = empty
        x0 = (n - w) // 2 if across else 0
        y0 = 0 if across else int(round(V0 * (1.0 - k) * n))
        sq[y0:y0 + h, x0:x0 + w] = np.clip(np.round(np.dstack(ch)), 0, 255).astype(np.uint8)
        out.append(sq)
    os.makedirs(EVEN, exist_ok=True)
    dst = os.path.join(EVEN, name)
    for suffix, a in zip(('_d', '_n'), out):
        Image.fromarray(a, 'RGBA').save(dst + suffix + '.png', compress_level=1)
    return dst


def with_photo_leaves(leaf):
    """The shrubs' leaf manifest with each layer's files (`file`, without _d.png / _n.png) and the trees' photographed
    layers after the shrubs': per tree species (tree_leaf_botany.ORDER) its leaves a..b in a row - its single leaves (a
    compound species' leaflets) -, each evened to the species' element."""
    sys.path.insert(0, HERE)
    import tree_leaf_botany as TB
    out = [dict(l, file=os.path.join(SRC, 'build', 'leaf', l['name'])) for l in leaf['layers']]
    if any(l['species'] in TB.TREES for l in out):
        raise SystemExit('leaf manifest: tree layers among the shrubs\'')
    photo = load_json(os.path.join(LEAF_WORK, 'layers.json'))
    by_name = {l['name']: l for l in photo['layers']}
    species = {s: e for s, e in leaf['species'].items() if s not in TB.TREES}
    runs = {}
    for sid in TB.ORDER:
        if sid in TB.SHARED:
            continue
        p = photo['species'].get(sid, {}).get('layers')
        if not p:
            raise SystemExit('%s: no photographed leaf layers (%s)' % (sid, os.path.join(LEAF_WORK, 'layers.json')))
        if p.get('leaflet') and not TB.COMPOUND.get(sid, {}).get('whole'):
            run, kind = p['leaflet'], 'simple'
        elif p.get('needles'):
            run, kind = p['needles'], 'needles'
        else:
            run, kind = p['leaf'], 'simple'
        # (The element: the run's mean length over width.)
        target = sum(by_name[n]['length_cm'] / by_name[n]['width_cm'] for n in run) / len(run)
        runs[sid] = (kind, [(n, by_name[n]['length_cm'] / by_name[n]['width_cm'], target) for n in run])
    jobs = [j for r in runs.values() for j in r[1]]
    files = dict(zip([j[0] for j in jobs], each(
        lambda j: evened(j[0], os.path.join(LEAF_WORK, 'layers', j[0]), j[1], j[2]), jobs)))
    for sid, (kind, run) in runs.items():
        a = len(out)
        for name, aspect, target in run:
            r = by_name[name]
            ln, wd = (r['length_cm'], r['length_cm'] / target) if aspect >= target else (r['width_cm'] * target,
                                                                                        r['width_cm'])
            out.append(dict(name=name, species=sid, kind=kind,
                            box_mm=[round(ln * 10.0 / (V1 - V0), 1), round(wd * 10.0 / (U1 - U0), 1)],
                            length_cm=round(ln, 2), width_cm=round(wd, 2), photo=True, file=files[name]))
        species[sid] = dict(a=a, b=a + len(run) - 1, photo=True)
    for sid, src in TB.SHARED.items():
        if sid in leaf['species']:
            species[sid] = leaf['species'][sid]
    return dict(leaf, layers=out, species=species)


def sized(png, size, wrap):
    """The layer at the array's slice size: itself, or resampled (Lanczos, each channel on its own - the alpha is data;
    a wrapping tile resampled over its neighbours, so its edges still join) into build/arrays/sized."""
    im = Image.open(png)
    if im.size == (size, size):
        return png
    a = np.asarray(im.convert('RGBA'))
    h, w = a.shape[:2]
    big = np.tile(a, (3, 3, 1)) if wrap else a
    k = 3 if wrap else 1
    out = np.dstack([np.asarray(Image.fromarray(np.ascontiguousarray(big[..., c])).resize((k * size, k * size),
                     Image.LANCZOS)) for c in range(4)])
    if wrap:
        out = out[size:2 * size, size:2 * size]
    dst = os.path.join(WORK, 'sized', os.path.basename(png))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    Image.fromarray(np.ascontiguousarray(out), 'RGBA').save(dst + '.tmp', format='PNG')
    os.replace(dst + '.tmp', dst)
    return dst


def load_json(path):
    with open(path, encoding='utf-8') as f:
        return json.load(f)


def write_text(path, text):
    tmp = path + '.tmp'
    with open(tmp, 'w', encoding='utf-8', newline='\r\n') as f:
        f.write(text)
    os.replace(tmp, path)


def write_stats(stats):
    """texture_stats.json, a layer's reach on one line."""
    text = json.dumps(stats, indent=1, sort_keys=True)
    write_text(os.path.join(SRC, 'texture_stats.json'),
               re.sub(r'\[\s*([^\[\]{}]*?)\s*\]', lambda m: '[%s]' % ', '.join(re.split(r',\s*', m[1])), text))


def mean(v):
    return 0.5 * (v[0] + v[1])


def tree_layers(leaf, bark, cover, bark_mean):
    """The trees' texture binding for tools/trees/make_trees.py (texture_lines of make_shrubs.py for the trees): per
    species its leaf layers a..b, its bark and upper bark with their tiles' scales, its leaves' coverage of their
    squares and the element they are drawn at; the trees' layers' coverage and bark means."""
    sys.path.insert(0, HERE)
    import tree_leaf_botany as TB
    layers = leaf['layers']
    types = bark['types']
    out_sp = {}
    for sid in TB.ORDER:
        src = TB.SHARED.get(sid, sid)
        e = leaf['species'].get(sid) or leaf['species'].get(src)
        if not e:
            continue
        a_ = (TB.TREES.get(src) or {}).get('arch')
        if a_ is None:
            sys.path.insert(0, os.path.dirname(HERE))
            import make_shrubs as MS
            a_ = MS.SP[src]['arch']
        kind = a_.get('leaf_kind', 'simple')
        a, b = e['a'], e.get('b', e['a'])
        bi = bark['species'].get(sid, -1)
        bu = bark.get('species_upper', {}).get(sid, bi)
        row = dict(leaf_a=a, leaf_b=b, bark=bi, bark_upper=bu,
                   bark_scale=types[bi].get('scale', 1.0) if bi >= 0 else 1.0,
                   bark_upper_scale=types[bu].get('scale', 1.0) if bu >= 0 else 1.0, leaf_kind=kind,
                   # (The leaves' coverage of their squares: their layers' mean.)
                   leaf_cover=round(float(np.mean([cover.get(layers[i]['name'], 0.0) for i in range(a, b + 1)])), 4))
        if e.get('photo'):
            # (A photographed layer's square is its element: a tree's leaf is drawn at its own size.)
            out_sp[sid] = dict(row, shared_with=None, photo=True, element=dict(
                length=round(layers[a]['length_cm'] / 100.0, 4), width=round(layers[a]['width_cm'] / 100.0, 4)))
            continue
        ll = mean(a_['leaf_len']) if a_.get('leaf_len') else 0.05
        lw = mean(a_['leaf_wid']) if a_.get('leaf_wid') else 0.03
        if kind == 'compound':
            n = max(round(a_.get('leaflets', 1)), 1)
            le = a_.get('rachis', 0.05) + ll * (1.0 if n % 2 else 0.5)
            we = max(2.0 * ll * math.sin(math.radians(a_.get('leaflet_angle', 60))), lw)
        elif kind == 'palmate':
            # (The leaflets fan from the petiole's tip: the element is the middle leaflet's length and the fan's
            # breadth, about 1.15 of it for the horse chestnut's seven - tree_leaf_botany.py PALMATE.)
            le, we = ll, max(1.15 * ll, lw)
        elif kind == 'needles':
            le, we = a_.get('leaf_spacing', 0.05) * 1.1, 2.0 * a_.get('needle_len', 0.014)
        else:
            le, we = ll, lw
        out_sp[sid] = dict(row, shared_with=(src if src != sid else None),
                           element=dict(length=round(le, 4), width=round(we, 4)))
    tree_leaf = [l for l in layers if l['species'] in TB.TREES]
    tree_types = [t for t in types if t.get('tree')]
    first_leaf = layers.index(tree_leaf[0]) if tree_leaf else len(layers)
    first_bark = types.index(tree_types[0]) if tree_types else len(types)
    return dict(
        note='tools/shrubs/textures/build_arrays.py: the trees\' layers in textures/da/shrub_leaf_d|n and '
             'shrub_bark_d|n (appended after the shrubs\' layers); bark tiles are 6 cm x the type\'s scale (bark_scale)',
        leaf_layers=len(layers), bark_layers=len(types), tree_leaf_first=first_leaf, tree_bark_first=first_bark,
        species=out_sp,
        bark_types={t['name']: dict(index=types.index(t), scale=t.get('scale', 1.0), species=t.get('species', []),
                                    upper=t.get('upper', [])) for t in tree_types},
        # (The dead and burnt trees' barks belong to no species: the data's dead and burnt variants take them.)
        special_bark={t['name']: types.index(t) for t in tree_types if not t.get('species') and not t.get('upper')},
        leaf_layer_info={l['name']: dict(index=layers.index(l), kind=l['kind'], box_mm=l['box_mm'])
                         for l in tree_leaf},
        leaf_cover={l['name']: cover[l['name']] for l in tree_leaf if l['name'] in cover},
        bark_mean={t['name']: bark_mean[t['name']] for t in tree_types if t['name'] in bark_mean})


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit('failed: ' + ' '.join(cmd))


def tool_id(tools):
    """The encoder's identity in the slices' keys: texconv.exe's bytes (another build encodes everything anew)."""
    with open(os.path.join(tools, 'texconv.exe'), 'rb') as f:
        return hashlib.sha256(f.read()).hexdigest()


def slice_key(png, args, tid):
    h = hashlib.sha256()
    with open(png, 'rb') as f:
        h.update(f.read())
    h.update('\0'.join(args).encode('utf-8'))
    h.update(tid.encode('ascii'))
    return h.hexdigest()


def encode(tools, missing, args):
    """Compresses the layers missing from the cache (batches of files, a texconv call each, side by side): each one's
    single-image DDS goes into the cache under its key."""
    # (Batches of 16, as many at once as there are cores; each its own output folder.)
    def one(k):
        tmp = os.path.join(WORK, 'enc', str(k))
        os.makedirs(tmp, exist_ok=True)
        batch = missing[k:k + 16]
        run([os.path.join(tools, 'texconv.exe'), '-y'] + args + ['-o', tmp] + [p for p, _ in batch])
        for p, key in batch:
            os.replace(os.path.join(tmp, os.path.splitext(os.path.basename(p))[0] + '.dds'),
                       os.path.join(CACHE, key + '.dds'))

    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        list(pool.map(one, range(0, len(missing), 16)))


def array(tools, tid, files, out_name, pins, shrubs, coverage=False, wrap=False, repin=False):
    """The array of the layers' cached slices (BC7, full mips), the missing ones encoded first. A texconv output's
    DX10 header is the array's but for its size (and the slices the same: each layer is compressed on its own either
    way). The first `shrubs` slices must be the pinned ones. Returns the array's path and the number encoded."""
    # The alpha is data (coverage, cavity, the lichen mask, the underside's luminance), never a transparency: its mips
    # are filtered apart from the colour's (without -sepalpha texconv weighs the colour by the alpha, and every mip
    # past the first went black where the bark's lichen mask is zero and half dark under a leaf's underside term).
    args = ['-f', 'BC7_UNORM', '-m', '0', '--ignore-srgb', '-sepalpha']
    if coverage:
        args += ['--keep-coverage', '0.5']
    if wrap:
        args += ['-wrap']
    size = max(max(Image.open(f).size) for f in files)
    files = each(lambda f: sized(f, size, wrap), files)
    keys = each(lambda f: slice_key(f, args, tid), files)
    pinned = pins.get(out_name)
    if pinned is None or repin:
        pins[out_name] = keys[:shrubs]
    elif keys[:shrubs] != pinned:
        bad = [os.path.basename(files[i]) for i in range(shrubs) if i >= len(pinned) or keys[i] != pinned[i]]
        raise SystemExit('%s: shrub slices changed (%s); the shrub data references them (--repin-shrubs to accept)'
                         % (out_name, ', '.join(bad[:8])))
    os.makedirs(CACHE, exist_ok=True)
    missing = list({k: (f, k) for f, k in zip(files, keys) if not os.path.exists(os.path.join(CACHE, k + '.dds'))}
                   .values())
    if missing:
        encode(tools, missing, args)
    hdr, parts = None, []
    for f, k in zip(files, keys):
        with open(os.path.join(CACHE, k + '.dds'), 'rb') as fh:
            b = fh.read()
        if hdr is None:
            hdr = bytearray(b[:148])
        elif b[:140] != hdr[:140] or b[144:148] != hdr[144:148] or len(b) != len(parts[0]) + 148:
            raise SystemExit('%s: %s does not match the array\'s format' % (out_name, os.path.basename(f)))
        parts.append(b[148:])
    struct.pack_into('<I', hdr, 140, len(parts))
    os.makedirs(OUT, exist_ok=True)
    dst = os.path.join(OUT, out_name + '.dds')
    with open(dst + '.tmp', 'wb') as fh:
        fh.write(bytes(hdr))
        for p in parts:
            fh.write(p)
    os.replace(dst + '.tmp', dst)
    return dst, len(missing)


def bark_means(bark, bt):
    """Each bark type's mean colour (sRGB: the far tiers' and the bare cells' bark)."""
    return dict(zip([t['name'] for t in bark['types']], each(lambda f: '#%02X%02X%02X' % tuple(
        int(round(x)) for x in np.asarray(Image.open(f + '_d.png').convert('RGB'), dtype=np.float64).reshape(-1, 3)
        .mean(axis=0)), bt)))


def bark_only(args, bark, bt):
    """The bark arrays alone, their types the ones already bound: the leaf arrays and their layers stay as they are."""
    layers_path = os.path.join(SRC, 'out', 'tree_layers.json')
    stats, tl = load_json(os.path.join(SRC, 'texture_stats.json')), load_json(layers_path)
    names = [t['name'] for t in bark['types']]
    bound = {n: (t['index'], t['scale']) for n, t in tl['bark_types'].items()}
    if len(names) != tl['bark_layers'] or bound != {n: (names.index(n), bark['types'][names.index(n)].get('scale', 1.0))
                                                    for n in bound if n in names}:
        raise SystemExit('the bark types or their scales are not the bound ones: build every array')
    stats['bark_mean'] = bark_means(bark, bt)
    tl['bark_mean'] = {n: stats['bark_mean'][n] for n in tl['bark_mean']}
    tid, pins = tool_id(args.tools), load_json(PINS)
    for suffix, name in (('_d.png', 'shrub_bark_d'), ('_n.png', 'shrub_bark_n')):
        _, enc = array(args.tools, tid, [f + suffix for f in bt], name, pins, tl['tree_bark_first'], wrap=True)
        print('%s: %d slices, %d encoded' % (name, len(bt), enc))
    write_stats(stats)
    write_text(layers_path, json.dumps(tl, indent=1))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tools', default=TOOLS)
    ap.add_argument('--src', default=HERE)
    ap.add_argument('--repin-shrubs', action='store_true', help='accept changed shrub slices as the new pins')
    ap.add_argument('--bark', action='store_true', help='the bark arrays alone, over the types already bound')
    args = ap.parse_args()
    global SRC
    SRC = os.path.abspath(args.src)
    if args.bark:
        return bark_only(args, *with_tree_barks(load('bark_manifest.json')))
    leaf = with_photo_leaves(load('leaf_manifest.json'))
    bark, bt = with_tree_barks(load('bark_manifest.json'))
    # Each leaf layer's coverage of its square (the clusters' cells: a leaf's area in its box).
    alphas = each(lambda l: np.asarray(Image.open(l['file'] + '_d.png'))[..., 3] / 255.0, leaf['layers'])
    names = [l['name'] for l in leaf['layers']]
    cover = {n: round(float(a.mean()), 4) for n, a in zip(names, alphas)}
    bark_mean = bark_means(bark, bt)
    stats = {'leaf_cover': cover, 'leaf_reach': {n: leaf_cards.reach(a) for n, a in zip(names, alphas)}, 'bark_mean': bark_mean}
    write_stats(stats)
    leaf_cards.write(stats, names)
    os.makedirs(os.path.join(SRC, 'out'), exist_ok=True)
    write_text(os.path.join(SRC, 'out', 'leaf_layers.json'), json.dumps(dict(
        note='tools/shrubs/textures/build_arrays.py: the leaf arrays\' layers in their order (shrub_leaf_d|n)',
        layers=[{k: v for k, v in l.items() if k != 'file'} for l in leaf['layers']],
        species=leaf['species']), indent=1))
    tl = tree_layers(leaf, bark, cover, bark_mean)
    write_text(os.path.join(SRC, 'out', 'tree_layers.json'), json.dumps(tl, indent=1))
    print('tree_layers: %d species, leaf layers %d.., bark layers %d..' % (len(tl['species']), tl['tree_leaf_first'],
                                                                          tl['tree_bark_first']))
    lp = [l['file'] for l in leaf['layers']]
    for f in lp + bt:
        for suffix in ('_d.png', '_n.png'):
            if not os.path.exists(f + suffix):
                raise SystemExit('missing layer ' + f + suffix)
    tid = tool_id(args.tools)
    pins = load_json(PINS) if os.path.exists(PINS) else {}
    nl, nb = tl['tree_leaf_first'], tl['tree_bark_first']
    for files, name, shr, kw in (([f + '_d.png' for f in lp], 'shrub_leaf_d', nl, dict(coverage=True)),
                                 ([f + '_n.png' for f in lp], 'shrub_leaf_n', nl, {}),
                                 ([f + '_d.png' for f in bt], 'shrub_bark_d', nb, dict(wrap=True)),
                                 ([f + '_n.png' for f in bt], 'shrub_bark_n', nb, dict(wrap=True))):
        dst, enc = array(args.tools, tid, files, name, pins, shr, repin=args.repin_shrubs, **kw)
        print('%s %.1f MB: %d slices, %d encoded' % (os.path.relpath(dst, REPO), os.path.getsize(dst) / 1048576.0,
                                                    len(files), enc))
    os.makedirs(WORK, exist_ok=True)
    write_text(PINS, json.dumps(pins, indent=1))


if __name__ == '__main__':
    main()
