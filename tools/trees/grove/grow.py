# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Grows the recipes' variants in The Grove 11 on every core (docs/dead-air/TREES.md, "Grown trees and the generator").

Each variant is one headless Blender running export_grove.py; the variants grow side by side, `--jobs` at a time (half
the cores by default), and the cores are shared out among their shade threads (grove_accel.py). A variant whose raw
export is newer than its recipe, export_grove.py and grove_accel.py is kept unless --force. Writes
<work>/grove/<species>/<variant>_raw.json, <variant>.blend and <variant>.log; with --previews also the views
render_views.py draws, in its prev folder.

Usage: python -I grow.py [--only sp1,sp2] [--variants v1,v2] [--jobs N] [--force] [--previews] [--blender EXE]
       [--work DIR]
"""
import argparse
import concurrent.futures
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
CONTENT = os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
WORK = os.path.join(CONTENT, 'work', 'trees')
BLENDER = os.environ.get('BLENDER_PATH', r'C:\Program Files (x86)\Steam\steamapps\common\Blender\blender.exe')
TWIGS = r'D:\Programs\The Grove - Twigs'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', default='')
    ap.add_argument('--variants', default='')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--blender', default=BLENDER)
    ap.add_argument('--work', default=WORK)
    ap.add_argument('--twigs', default=TWIGS)
    ap.add_argument('--previews', action='store_true')
    o = ap.parse_args()
    only = {s for s in o.only.split(',') if s}
    picked = {v for v in o.variants.split(',') if v}
    addon = os.path.join(o.work, 'addon')
    tools = max(os.path.getmtime(os.path.join(HERE, n)) for n in ('export_grove.py', 'grove_accel.py'))

    todo = []
    for name in sorted(os.listdir(os.path.join(HERE, 'recipes'))):
        if not name.endswith('.json'):
            continue
        path = os.path.join(HERE, 'recipes', name)
        with open(path, encoding='utf-8') as f:
            recipe = json.load(f)
        sp = recipe['species']
        if only and sp not in only:
            continue
        newer = max(os.path.getmtime(path), tools)
        for v in recipe.get('variants', []):
            if picked and v['name'] not in picked:
                continue
            out = os.path.join(o.work, 'grove', sp)
            raw = os.path.join(out, v['name'] + '_raw.json')
            if not o.force and os.path.isfile(raw) and os.path.getmtime(raw) >= newer:
                continue
            todo.append((sp, v['name'], path, out, float(v['height'])))
    # The tallest first: they take the longest, and the short ones fill the cores at the end.
    todo.sort(key=lambda t: -t[4])
    jobs = max(1, min(o.jobs, len(todo)))
    threads = max(1, (os.cpu_count() or 2) // jobs)
    print(f'[grow] {len(todo)} variants, {jobs} at a time, {threads} shade threads each', flush=True)

    def grow(item):
        sp, name, recipe, out, _ = item
        os.makedirs(out, exist_ok=True)
        t0 = time.time()
        with open(os.path.join(out, name + '.log'), 'w', encoding='utf-8') as log:
            r = subprocess.run([o.blender, '--background', '--factory-startup', '--python',
                                os.path.join(HERE, 'export_grove.py'), '--', addon, recipe, name, out,
                                '--twigs', o.twigs, '--threads', str(threads)],
                               stdout=log, stderr=subprocess.STDOUT)
        raw = os.path.join(out, name + '_raw.json')
        if r.returncode or not os.path.isfile(raw) or os.path.getmtime(raw) < t0:
            raise RuntimeError(f'{name}: Blender ended with {r.returncode} (see {name}.log)')
        if o.previews:
            prev = os.path.join(out, 'prev')
            os.makedirs(prev, exist_ok=True)
            with open(os.path.join(prev, name + '.render.log'), 'w', encoding='utf-8') as log:
                subprocess.run([o.blender, '--background', os.path.join(out, name + '.blend'), '--python',
                                os.path.join(HERE, 'render_views.py'), '--', os.path.join(prev, name)],
                               stdout=log, stderr=subprocess.STDOUT)
        return name, time.time() - t0

    failed = []
    t0 = time.time()
    if todo:
        # The shade library built once, before the processes that load it start.
        subprocess.run([sys.executable, '-I', os.path.join(HERE, 'grove_accel.py')], check=True)
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        for fut in concurrent.futures.as_completed([pool.submit(grow, t) for t in todo]):
            try:
                name, s = fut.result()
                print(f'[grow] {name}: {s:.0f} s', flush=True)
            except RuntimeError as e:
                failed.append(str(e))
    print(f'[grow] done in {time.time() - t0:.0f} s, {len(failed)} failed', flush=True)
    for f in failed:
        print('[grow] ' + f)
    raise SystemExit(1 if failed else 0)


if __name__ == '__main__':
    main()
