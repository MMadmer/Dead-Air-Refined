# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The game's grown trees from the grown variants of every species (docs/dead-air/TREES.md "Grown trees").

Each recipe (tools/trees/grove/recipes/<species>.json) names its variants; grow.py has grown each into
<work>/grove/<species>/<variant>_raw.json. Every such variant is converted by the converter (convert/, built into
build/trees/grove_convert.exe unless the one there was built from its sources: every variant at once on every core) into the asset source's
grown tree file <assets>/meshes/da/trees/<variant>.dtgr (a variant is kept as it is while its file was made by the same
conversion: its stamp, <work>/grove/<species>/<variant>_dtgr.stamp, of the converter's sources, the conversion's
settings and the raw export's own stamp - or its size and time where grow.py left none; a file without a stamp is
converted again; a conifer's recipe names
its needle tufts' length, `tufts`, m), and listed in grown.json under "models": per species its variants with their height (m), leaves
and wood axes, which make_trees.py writes into the species' `models` key.

A broadleaf's leaves take the size and proportions of the photographed layers they are drawn with (the leaf work
folder's layers.json, tools/trees/textures/leaf_layers.py): its leaves, a compound species' leaflets - or its whole
leaves where the recipe says `"leaf_layers": "whole"` (a twig whose leaf is a whole compound leaf) -, their mean length
and length over width; `leaf_scale` (of the recipe or of a variant) grows them beyond that, and `leaf_keep` keeps that
share of them (a crown denser than the photographs). A variant's leaves are held to LEAVES_PER_M a metre of its height
(a recipe's `leaves_per_m`): the converter drops whole twigs, the crown's inner ones first, and grows the leaves left.
A recipe's `roots` (`flare`, `count`, `reach`) gives its trees their root flare and surface roots (the converter).
A conifer's tufts keep their area and take the proportions of its needle layers. tools/shrubs/textures/build_arrays.py
draws each layer at its own proportions inside that mean element, which covers less of it: the leaves grow by as much
(`grow`), so a species' leaf area is its layers'. grown.json's "leaves" says per species which layers its leaves are
and their size. That foliage is drawn as the species' branch card (the trees' layers, tools/shrubs/textures/out/
tree_layers.json: its element and the leaf area one carries), its wood held to the game's budget (the converter).
A .dtgr file of that folder no recipe lists any more is removed.

Usage: python -I build_grown.py [--work DIR] [--assets DIR] [--only sp1,sp2] [--force] [--jobs N]
(--jobs: the conversions at once, every core by default; building the converter needs Go.)"""
import argparse
import glob
import hashlib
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
# A grown tree's leaves (a conifer's tufts) a metre of its height at most (the converter's leaves_per_m): the
# frame's cost of the crowns; a recipe may set its own `leaves_per_m`.
LEAVES_PER_M = 3500.0
LEAF_LAYERS = os.path.join(WORK, 'textures', 'leaf', 'layers.json')
TREE_LAYERS = os.path.normpath(os.path.join(HERE, '..', '..', 'shrubs', 'textures', 'out', 'tree_layers.json'))
CONVERTER_SRC = os.path.join(HERE, 'convert')
CONVERTER = os.path.join(REPO, 'build', 'trees', 'grove_convert.exe')


def converter():
    """The SHA-256 of the converter's sources; its program is built again unless the one there was built from them
    (grove_convert.exe.source)."""
    sources = sorted(glob.glob(os.path.join(CONVERTER_SRC, '*.go'))) + [os.path.join(CONVERTER_SRC, 'go.mod')]
    h = hashlib.sha256()
    for f in sources:
        h.update(os.path.basename(f).encode('utf-8') + b'\0')
        with open(f, 'rb') as src:
            h.update(src.read() + b'\0')
    conv = h.hexdigest()
    made = CONVERTER + '.source'
    if not os.path.isfile(CONVERTER) or read_stamp(made) != conv:
        if os.path.isfile(made):
            os.remove(made)
        run = subprocess.run(['go', 'build', '-trimpath', '-o', CONVERTER, '.'], cwd=CONVERTER_SRC, capture_output=True,
                             text=True)
        if run.returncode:
            raise SystemExit('the converter does not build:\n' + (run.stderr or run.stdout).strip()[-1500:])
        write_stamp(made, conv)
    return conv


def read_stamp(path):
    try:
        with open(path, encoding='ascii') as f:
            return f.read().strip()
    except OSError:
        return None


def write_stamp(path, stamp):
    with open(path, 'w', encoding='ascii', newline='\n') as f:
        f.write(stamp + '\n')


def conversion_stamp(conv, job, raw):
    """What a conversion is made of: the converter, its settings and the raw export (grow.py's stamp of it, else its
    size and time)."""
    grown = read_stamp(raw[:-len('.json')] + '.stamp')
    if grown is None:
        st = os.stat(raw)
        grown = '%d:%d' % (st.st_size, st.st_mtime_ns)
    return hashlib.sha256('\0'.join((conv, json.dumps(job, sort_keys=True), grown)).encode('utf-8')).hexdigest()


def card_of(layers, sp):
    """The species' branch card: its element's length and width (m) and the leaf area one carries (its coverage of
    its square, m2); None without one."""
    e = next((layers[k] for k in (sp, sp[2:] if sp.startswith('t_') else None, 't_' + sp) if k in layers), None)
    if not e or e.get('card', -1) < 0 or not e.get('card_element') or e.get('card_cover', 0.0) <= 0.0:
        return None
    ce, fit = e['card_element'], e['card_fit']
    return ce['length'], ce['width'], e['card_cover'] * ce['length'] * fit[0] * ce['width'] * fit[1]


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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--work', default=WORK)
    ap.add_argument('--assets', default=ASSETS)
    ap.add_argument('--only', default='')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 1)
    o = ap.parse_args()
    out_dir = os.path.join(o.assets, 'meshes', 'da', 'trees')
    os.makedirs(out_dir, exist_ok=True)
    only = {s for s in o.only.split(',') if s}
    with open(GROWN, encoding='utf-8') as f:
        grown = json.load(f)
    models = grown.get('models', {})

    conv = converter()
    with open(TREE_LAYERS, encoding='utf-8') as f:
        cards = json.load(f)['species']
    with open(LEAF_LAYERS, encoding='utf-8') as f:
        photo = json.load(f)
    todo, listed, missing, leaves, missing_card = [], set(), [], {}, []
    for name in sorted(os.listdir(os.path.join(HERE, 'recipes'))):
        if not name.endswith('.json'):
            continue
        with open(os.path.join(HERE, 'recipes', name), encoding='utf-8') as f:
            recipe = json.load(f)
        sp = recipe['species']
        target = leaf_target(recipe, photo)
        if target:
            leaves[sp] = target
        card = card_of(cards, sp)
        if not card and (not only or sp in only):
            missing_card.append(sp)
        for v in recipe.get('variants', []):
            listed.add(v['name'])
            if not card:
                continue
            raw = os.path.join(o.work, 'grove', sp, v['name'] + '_raw.json')
            if not os.path.isfile(raw):
                missing.append(v['name'])
                continue
            if only and sp not in only:
                continue
            out = os.path.join(out_dir, v['name'] + '.dtgr')
            stats = os.path.join(o.work, 'grove', sp, v['name'] + '_stats.json')
            grow = target['grow'] if target else 1.0
            roots = dict(recipe.get('roots', {}))
            job = dict(raw=raw, out=out, stats=stats, card_len=card[0], card_wid=card[1],
                       card_area=round(card[2], 6), tufts=float(recipe.get('tufts', 0.0)),
                       leaf_scale=round(float(v.get('leaf_scale', recipe.get('leaf_scale', 1.0))) * grow, 4),
                       leaf_keep=float(v.get('leaf_keep', recipe.get('leaf_keep', 1.0))),
                       leaves_per_m=float(recipe.get('leaves_per_m', LEAVES_PER_M)),
                       dbh_ratio=float(recipe.get('dbh_ratio', 0.0)))
            for key, arg, kind in (('flare', 'root_flare', float), ('count', 'roots', int),
                                   ('reach', 'root_reach', float)):
                if key in roots:
                    job[arg] = kind(roots[key])
            if target:
                job['leaf_len'], job['leaf_aspect'] = target['length'], target['aspect']
            stamp_path = os.path.join(o.work, 'grove', sp, v['name'] + '_dtgr.stamp')
            stamp = conversion_stamp(conv, job, raw)
            fresh = (not o.force and os.path.isfile(out) and os.path.isfile(stats) and
                     read_stamp(stamp_path) == stamp)
            todo.append((sp, v['name'], stats, fresh, job, stamp_path, stamp))

    found, jobs, failed = {}, {}, []
    for sp, name, stats, fresh, job, stamp_path, stamp in todo:
        if fresh:
            with open(stats) as f:
                found[(sp, name)] = json.load(f)
            continue
        jobs[os.path.normcase(os.path.abspath(job['raw']))] = ((sp, name), job, stamp_path, stamp)
    if jobs:
        listing = os.path.join(o.work, 'grove', 'convert_jobs.json')
        with open(listing, 'w', encoding='utf-8') as f:
            json.dump([job for _, job, _, _ in jobs.values()], f)
        try:
            run = subprocess.run([CONVERTER, '-jobs', listing, '-threads', str(o.jobs)], capture_output=True, text=True)
        finally:
            os.remove(listing)
        if run.returncode not in (0, 1):
            raise SystemExit('the converter failed: ' + (run.stderr or run.stdout).strip()[-1500:])
        for line in run.stdout.splitlines():
            r = json.loads(line)
            key, job, stamp_path, stamp = jobs[os.path.normcase(os.path.abspath(r['raw']))]
            if r.get('error'):
                failed.append('%s: %s' % (key[1], r['error']))
            else:
                with open(job['stats']) as f:
                    found[key] = json.load(f)
                write_stamp(stamp_path, stamp)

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
        sum(1 for t in todo if not t[3]), sum(1 for t in todo if t[3]), len(grown['models']),
        sum(len(v) for v in grown['models'].values()), len(missing),
        (' (%s)' % ', '.join(missing[:12]) + (' ...' if len(missing) > 12 else '')) if missing else '', removed))

    for line in failed:
        print('failed', line)
    for sp in missing_card:
        print('failed %s: no branch card in %s' % (sp, TREE_LAYERS))
    if failed or missing_card:
        sys.exit(1)


if __name__ == '__main__':
    main()
