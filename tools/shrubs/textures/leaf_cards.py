# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The cards the leaves are drawn on: of each leaf layer the smallest four-sided figure, and for a far leaf the smallest
triangle, that hold the leaf (docs/dead-air/TREES.md, "The card of a leaf").

build_arrays.py measures each layer (`reach`, kept in texture_stats.json as `leaf_reach`): how far the leaf goes in each of
DIRECTIONS directions of its texture's square. `write` makes configs/engine/leaf_cards.ltx of it.

usage: leaf_cards.py"""
import itertools
import json
import os

import numpy as np

DIRECTIONS = 48
# What is of the leaf: its coverage at half the texture's size.
COVERED = 0.35
# The share of the square that a coarse mip's outline takes past the leaf's own, on a near leaf and on a far one.
MARGIN_NEAR, MARGIN_FAR = 0.02, 0.06

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', '..', 'packaging', 'dead-air-x64', 'compatibility', 'gamedata', 'configs', 'engine',
                   'leaf_cards.ltx')
HEAD = '''; The cards the leaves of the trees and the bushes are drawn on (docs/dead-air/TREES.md, "The card of a leaf").
; Written by tools/shrubs/textures/leaf_cards.py from the leaves' textures; edit the script, not this file.

; A leaf texture's name = its layer among the leaves' textures; what a near leaf's card and a far one's shrink by to be as
; large as the leaf itself; the four corners of a near leaf's card and the three of a far one's. Across the leaf and along it,
; from its base to its tip: 0 to 1 is the texture's square. A layer without a line is drawn on its whole square.
[engine_leaf_cards]
'''


def directions():
    turn = np.arange(DIRECTIONS) * 2.0 * np.pi / DIRECTIONS
    return np.stack([np.cos(turn), np.sin(turn)], 1)


def reach(coverage):
    """coverage: the alpha of a layer, 0 .. 1. Ten-thousandths of the square."""
    size = coverage.shape[0] // 2 * 2
    half = coverage[:size, :size].reshape(size // 2, 2, size // 2, 2).mean((1, 3)) >= COVERED
    y, x = np.nonzero(half)
    corners = np.concatenate([np.stack([x + dx, y + dy], 1) for dx in (0, 1) for dy in (0, 1)]) / (size // 2)
    return [int(v) for v in np.ceil((corners @ directions().T).max(0) * 10000.0)]


def sides(count):
    """Every choice of `count` directions whose lines close a figure."""
    rows = np.array(list(itertools.combinations(range(DIRECTIONS), count)))
    gaps = np.diff(np.concatenate([rows, rows[:, :1] + DIRECTIONS], 1), axis=1)
    return rows[gaps.max(1) < DIRECTIONS // 2]


def smallest(reach_of, rows, margin):
    far, way = np.array(reach_of, 'f8') / 10000.0 + margin, directions()
    a, sa = way[rows], far[rows]
    b, sb = np.roll(a, -1, 1), np.roll(sa, -1, 1)
    det = a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]
    x = (sa * b[..., 1] - sb * a[..., 1]) / det
    y = (a[..., 0] * sb - b[..., 0] * sa) / det
    area = 0.5 * (x * np.roll(y, -1, 1) - np.roll(x, -1, 1) * y).sum(1)
    # (A line that touches the figure outside of its neighbours' corner turns two of its sides round.)
    along = (np.roll(x, 1, 1) - x) * a[..., 1] - (np.roll(y, 1, 1) - y) * a[..., 0]
    best = np.where((along >= -1e-9).all(1), area, np.inf).argmin()
    return np.stack([x[best], y[best]], 1), float(area[best])


def write(stats, names):
    """names: the layers in the order of the arrays."""
    four, three = sides(4), sides(3)
    lines = []
    for layer, name in enumerate(names):
        reach_of, cover = stats['leaf_reach'][name], stats['leaf_cover'][name]
        near, near_area = smallest(reach_of, four, MARGIN_NEAR)
        far, far_area = smallest(reach_of, three, MARGIN_FAR)
        row = [layer, (cover / near_area) ** 0.5, (cover / far_area) ** 0.5, *near.reshape(-1), *far.reshape(-1)]
        lines.append('%s = %s\n' % (name, ', '.join('%g' % round(float(v), 3) for v in row)))
    with open(OUT, 'w', encoding='ascii', newline='\r\n') as f:
        f.write(HEAD + ''.join(lines))
    print('leaf_cards: %d layers' % len(lines))


if __name__ == '__main__':
    with open(os.path.join(HERE, 'texture_stats.json'), encoding='utf-8') as of_stats, \
            open(os.path.join(HERE, 'out', 'leaf_layers.json'), encoding='utf-8') as of_layers:
        write(json.load(of_stats), [row['name'] for row in json.load(of_layers)['layers']])
