# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The grown trees from their recipes to the game's data in one run (docs/dead-air/TREES.md), every stage doing only
what changed:

1. grove/grow.py - the variants grown (a raw export grown from the same input by the same grower is kept: its stamp);
2. textures/leaf_layers.py - the species' leaf layers, branch cards and master sets (a species whose code, table,
   colour and sources are unchanged is kept);
3. shrubs/textures/build_arrays.py - the texture arrays (a slice already encoded is kept) and tree_layers.json;
4. grove/build_grown.py - the grown tree files (a file made by the same conversion of the same raw export is kept: its
   stamp) and grown.json;
5. make_trees.py - the species' config and TREE_DATA.md.

When step 4 changes which layers a species' leaves are (grown.json's "leaves", which step 3 reads), steps 3 and 4 run
once more. Each stage's time is printed.

Usage: python -I tools/trees/build_trees.py [--only sp1,sp2] [--force]
(--only: the species grown, made and converted; --force: everything made again.)"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
CONTENT = os.path.normpath(os.path.join(REPO, '..', '..', 'Dead-Air-Refined_Assets'))
LEAF_WORK = os.path.join(CONTENT, 'work', 'trees', 'textures', 'leaf')
GROWN = os.path.join(HERE, 'grove', 'grown.json')


def stage(name, script, *args):
    t = time.time()
    r = subprocess.run([sys.executable, '-I', os.path.join(HERE, script)] + list(args), cwd=os.path.dirname(
        os.path.join(HERE, script)), capture_output=True, text=True)
    lines = (r.stdout + r.stderr).strip().splitlines()
    print('%-8s %6.1f s  %s' % (name, time.time() - t, lines[-1][:150] if lines else ''), flush=True)
    if r.returncode:
        sys.stderr.write('\n'.join(lines[-30:]) + '\n')
        raise SystemExit('%s failed (%d)' % (name, r.returncode))


def leaves():
    with open(GROWN, encoding='utf-8') as f:
        return json.load(f).get('leaves')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', default='')
    ap.add_argument('--force', action='store_true')
    o = ap.parse_args()
    only = ['--only', o.only] if o.only else []
    force = ['--force'] if o.force else []
    t0 = time.time()
    stage('grow', os.path.join('grove', 'grow.py'), *only, *force)
    stage('leaves', os.path.join('textures', 'leaf_layers.py'), LEAF_WORK, *only, *force)
    stage('arrays', os.path.join('..', 'shrubs', 'textures', 'build_arrays.py'))
    before = leaves()
    stage('convert', os.path.join('grove', 'build_grown.py'), *only, *force)
    if leaves() != before:
        stage('arrays', os.path.join('..', 'shrubs', 'textures', 'build_arrays.py'))
        stage('convert', os.path.join('grove', 'build_grown.py'), *only)
    stage('configs', 'make_trees.py')
    print('done in %.1f s' % (time.time() - t0))


if __name__ == '__main__':
    main()
