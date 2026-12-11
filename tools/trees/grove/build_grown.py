# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The game's grown trees from the grown variants of every species (docs/dead-air/TREES.md "Grown trees").

Each recipe (tools/trees/grove/recipes/<species>.json) names its variants; export_grove.py has grown each into
<work>/grove/<species>/<variant>_raw.json. Every such variant is converted by grove_convert.py into the asset source's
grown tree file <assets>/meshes/da/trees/<variant>.dtgr (a variant whose file is newer than its raw export, the
converter, this script, the recipe and the leaf layers is kept as it is; a conifer's recipe names its needle tufts'
length, `tufts`, m), and listed in grown.json under "models": per species its variants with their height (m), leaves
and wood axes, which make_trees.py writes into the species' `models` key.

A broadleaf's leaves take the size and proportions of the photographed layers they are drawn with (the leaf work
folder's layers.json, tools/trees/textures/leaf_layers.py): its leaves, a compound species' leaflets - or its whole
leaves where the recipe says `"leaf_layers": "whole"` (a twig whose leaf is a whole compound leaf) -, their mean length
and length over width; `leaf_scale` (of the recipe or of a variant) grows them beyond that, and `leaf_keep` keeps that
share of them (a crown denser than the photographs). A variant's leaves are held to LEAVES_PER_M a metre of its height
(a recipe's `leaves_per_m`): the converter drops whole twigs, the crown's inner ones first, and grows the leaves left.
A conifer's tufts keep their area and take the proportions of its needle layers. tools/shrubs/textures/build_arrays.py
draws each layer at its own proportions inside that mean element, which covers less of it: the leaves grow by as much
(`grow`), so a species' leaf area is its layers'. grown.json's "leaves" says per species which layers its leaves are
and their size. A .dtgr file of that folder no recipe lists any more is removed.

Usage: python -I build_grown.py [--work DIR] [--assets DIR] [--only sp1,sp2] [--force] [--jobs N]"""
import argparse
import concurrent.futures
import json
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
CONTENT = os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
WORK = os.path.join(CONTENT, 'work', 'trees')
ASSETS = os.environ.get('DAR_ASSETS_GAMEDATA', os.path.join(CONTENT, 'source', 'gamedata'))
GROWN = os.path.join(HERE, 'grown.json')
# A grown tree's leaves (a conifer's tufts) a metre of its height at most (grove_convert.py --leaves-per-m): the
# frame's cost of the crowns; a recipe may set its own `leaves_per_m`.
LEAVES_PER_M = 3500.0
LEAF_LAYERS = os.path.join(WORK, 'textures', 'leaf', 'layers.json')


def leaf_target(recipe, photo):
    """The species' leaves: which of its photographed layers they are drawn with, their mean length (m; 0 for a
    conifer's tufts, which keep their area) and length over width, and how much they grow to keep the layers' area
    drawn at their own proportions in that element (build_arrays.py evened); None for a species without photographed
    layers or one that shares another's."""
    ly = photo['species'].get(recipe['species'], {}).get('layers', {})
    if not ly:
        return None
    if ly.get('needles'):
        kind = 'needles'
    else:
        kind = 'whole' if recipe.get('leaf_layers') == 'whole' else ('leaflet' if ly.get('leaflet') else 'leaf')
    run = set(ly['leaf'] if kind in ('whole', 'leaf') else ly[kind])
    sizes = [(l['length_cm'], l['width_cm']) for l in photo['layers'] if l['name'] in run]
    length = 0.0 if kind == 'needles' else round(sum(a for a, _ in sizes) / len(sizes) / 100.0, 4)
    aspect = sum(a / b for a, b in sizes) / len(sizes)
    share = sum(min(aspect * b / a, a / (aspect * b)) for a, b in sizes) / len(sizes)
    return dict(layers=kind, length=length, aspect=round(aspect, 3), grow=round(1.0 / math.sqrt(share), 4))


def convert(raw, out, stats, tufts, leaves, leaf_scale, leaf_keep, per_m):
    """Runs the converter on one variant; its stats (read back from the file it writes)."""
    grow = leaves['grow'] if leaves else 1.0
    cmd = [sys.executable, '-I', os.path.join(HERE, 'grove_convert.py'), raw, out, '--stats', stats,
           '--tufts', str(tufts), '--leaf-scale', str(round(leaf_scale * grow, 4)), '--leaf-keep', str(leaf_keep),
           '--leaves-per-m', str(per_m)]
    if leaves:
        cmd += ['--leaf-len', str(leaves['length']), '--leaf-aspect', str(leaves['aspect'])]
    run = subprocess.run(cmd, capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError('%s: %s' % (os.path.basename(raw), (run.stderr or run.stdout).strip()[-400:]))
    with open(stats) as f:
        return json.load(f)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--work', default=WORK)
    ap.add_argument('--assets', default=ASSETS)
    ap.add_argument('--only', default='')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) - 2))
    o = ap.parse_args()
    out_dir = os.path.join(o.assets, 'meshes', 'da', 'trees')
    os.makedirs(out_dir, exist_ok=True)
    only = {s for s in o.only.split(',') if s}
    with open(GROWN, encoding='utf-8') as f:
        grown = json.load(f)
    models = grown.get('models', {})

    converter = max(os.path.getmtime(os.path.join(HERE, 'grove_convert.py')), os.path.getmtime(LEAF_LAYERS),
                    os.path.getmtime(os.path.abspath(__file__)))
    with open(LEAF_LAYERS, encoding='utf-8') as f:
        photo = json.load(f)
    todo, listed, missing, leaves = [], set(), [], {}
    for name in sorted(os.listdir(os.path.join(HERE, 'recipes'))):
        if not name.endswith('.json'):
            continue
        with open(os.path.join(HERE, 'recipes', name), encoding='utf-8') as f:
            recipe = json.load(f)
        written = os.path.getmtime(os.path.join(HERE, 'recipes', name))
        sp = recipe['species']
        target = leaf_target(recipe, photo)
        if target:
            leaves[sp] = target
        for v in recipe.get('variants', []):
            listed.add(v['name'])
            raw = os.path.join(o.work, 'grove', sp, v['name'] + '_raw.json')
            if not os.path.isfile(raw):
                missing.append(v['name'])
                continue
            if only and sp not in only:
                continue
            out = os.path.join(out_dir, v['name'] + '.dtgr')
            stats = os.path.join(o.work, 'grove', sp, v['name'] + '_stats.json')
            fresh = (not o.force and os.path.isfile(out) and os.path.isfile(stats) and
                     os.path.getmtime(out) >= max(os.path.getmtime(raw), converter, written))
            todo.append((sp, v['name'], raw, out, stats, fresh, float(recipe.get('tufts', 0.0)), target,
                         float(v.get('leaf_scale', recipe.get('leaf_scale', 1.0))),
                         float(v.get('leaf_keep', recipe.get('leaf_keep', 1.0))),
                         float(recipe.get('leaves_per_m', LEAVES_PER_M))))

    found = {}
    with concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
        futures = {}
        for sp, name, raw, out, stats, fresh, tufts, target, leaf_scale, leaf_keep, per_m in todo:
            if fresh:
                with open(stats) as f:
                    found[(sp, name)] = json.load(f)
            else:
                futures[pool.submit(convert, raw, out, stats, tufts, target, leaf_scale, leaf_keep, per_m)] = (sp, name)
        failed = []
        for fut in concurrent.futures.as_completed(futures):
            try:
                found[futures[fut]] = fut.result()
            except RuntimeError as e:
                failed.append(str(e).splitlines()[-1] if str(e) else futures[fut][1])
                failed[-1] = '%s: %s' % (futures[fut][1], failed[-1])

    for sp in {sp for sp, _ in found}:
        models[sp] = []
    for (sp, name), st in sorted(found.items()):
        models[sp].append(dict(name=name, height=st['height'], leaves=st['leaves'], axes=st['wood_axes']))
    for sp in list(models):
        models[sp] = [m for m in models[sp] if m['name'] in listed]
        if not models[sp]:
            del models[sp]
    grown = dict(models=dict(sorted(models.items())), leaves=dict(sorted(leaves.items())))
    with open(GROWN, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(grown, f, indent=1)
        f.write('\n')

    removed = 0
    for name in os.listdir(out_dir):
        if name.endswith('.dtgr') and name[:-5] not in listed:
            os.remove(os.path.join(out_dir, name))
            removed += 1
    print('converted %d, kept %d, species %d, variants %d; not grown yet: %d%s; stale files removed: %d' % (
        sum(1 for t in todo if not t[5]), sum(1 for t in todo if t[5]), len(grown['models']),
        sum(len(v) for v in grown['models'].values()), len(missing),
        (' (%s)' % ', '.join(missing[:12]) + (' ...' if len(missing) > 12 else '')) if missing else '', removed))

    for line in failed:
        print('failed', line)
    if failed:
        sys.exit(1)


if __name__ == '__main__':
    main()
