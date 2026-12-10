# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The game's grown trees from the grown variants of every species (docs/dead-air/TREES.md "Grown trees").

Each recipe (tools/trees/grove/recipes/<species>.json) names its variants; export_grove.py has grown each into
<work>/grove/<species>/<variant>_raw.json. Every such variant is converted by grove_convert.py into the asset source's
grown tree file <assets>/meshes/da/trees/<variant>.dtgr (a variant whose file is newer than its raw export and the
converter is kept as it is; a conifer's recipe names its needle tufts' length, `tufts`, m), and listed in grown.json under "models": per species its variants with their height (m), leaves and wood axes,
which make_trees.py writes into the species' `models` key. A .dtgr file of that folder no recipe lists any more is
removed.

Usage: python -I build_grown.py [--work DIR] [--assets DIR] [--only sp1,sp2] [--force] [--jobs N]"""
import argparse
import concurrent.futures
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
CONTENT = os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
WORK = os.path.join(CONTENT, 'work', 'trees')
ASSETS = os.environ.get('DAR_ASSETS_GAMEDATA', os.path.join(CONTENT, 'source', 'gamedata'))
GROWN = os.path.join(HERE, 'grown.json')


def convert(raw, out, stats, tufts):
    """Runs the converter on one variant; its stats (read back from the file it writes)."""
    run = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'grove_convert.py'), raw, out, '--stats', stats,
                          '--tufts', str(tufts)], capture_output=True, text=True)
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

    converter = os.path.getmtime(os.path.join(HERE, 'grove_convert.py'))
    todo, listed, missing = [], set(), []
    for name in sorted(os.listdir(os.path.join(HERE, 'recipes'))):
        if not name.endswith('.json'):
            continue
        with open(os.path.join(HERE, 'recipes', name), encoding='utf-8') as f:
            recipe = json.load(f)
        sp = recipe['species']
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
                     os.path.getmtime(out) >= max(os.path.getmtime(raw), converter))
            todo.append((sp, v['name'], raw, out, stats, fresh, float(recipe.get('tufts', 0.0))))

    found = {}
    with concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
        futures = {}
        for sp, name, raw, out, stats, fresh, tufts in todo:
            if fresh:
                with open(stats) as f:
                    found[(sp, name)] = json.load(f)
            else:
                futures[pool.submit(convert, raw, out, stats, tufts)] = (sp, name)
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
    grown['models'] = dict(sorted(models.items()))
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
