# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Review sheets of the trees' leaf layers against photo packs (docs/dead-air/TREES_TEXTURES.md).

Per tree species its leaf layers (lit as make_leaf_textures.py lights them, at their real proportions) beside
photos of its leaves (the barks are photographed tiles with their own review: tools/trees/textures/bark_review.py).

The packs are folders of photos (pack/NN.jpg, pack/index.json with each file's title and url, pack/exclude.json with
the files judged off-topic): Wikimedia Commons categories of each species' leaves, fetched by the review's own
script; they stay outside the repository (out/review_trees/sources.json lists them for the attribution).

usage: review_trees.py --photos <dir of packs> [--only name,name]
"""
import argparse
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
OUT = os.path.join(HERE, 'out', 'review_trees')


def pack_files(photos, pack):
    d = os.path.join(photos, pack)
    if not os.path.isdir(d):
        return []
    ex = set()
    if os.path.exists(os.path.join(d, 'exclude.json')):
        ex = set(json.load(open(os.path.join(d, 'exclude.json'), encoding='utf-8')))
    return [os.path.join(d, f) for f in sorted(os.listdir(d)) if f.endswith('.jpg') and f not in ex]


def thumbs(files, T, n):
    out = []
    for p in files[:n]:
        im = Image.open(p).convert('RGB')
        im.thumbnail((T, T))
        out.append(im)
    return out


# ======================================================================================================
# Scale measures: the ridges' or plates' spacing across the stem and the fissures' width, in millimetres, on the
# tiles and on the pack photos whose trunk is annotated (pack/measure.json), both at RES px/mm.
# ======================================================================================================

# The types' pack photos at scale: (pack, zone of the trunk in measure.json).
BARK_ZONES = {
    'pine_plates': [('pin_syl_bark', 'base')], 'spruce': [('pic_abi_bark', 'base')],
    'birch_base': [('bet_pen_bark', 'base')], 'birch_downy_base': [('bet_pub_bark', 'base')],
    'birch_white': [('bet_pen_bark', 'upper'), ('bet_pub_bark', 'upper')],
    'aspen_smooth': [('pop_tre_bark', 'upper')], 'aspen_base': [('pop_tre_bark', 'base'), ('pop_alb_bark', 'base')],
    'poplar_black': [('pop_nig_bark', 'base'), ('pop_can_bark', 'base')], 'oak': [('que_rob_bark', 'base')],
    'red_oak': [('que_rub_bark', 'base')], 'maple': [('ace_pla_bark', 'base')], 'sycamore': [('ace_pse_bark', 'base')],
    'box_elder': [('ace_neg_bark', 'base')], 'lime': [('til_cor_bark', 'base')],
    'ash': [('fra_exc_bark', 'base'), ('fra_pen_bark', 'base')], 'ash_young': [('fra_exc_bark', 'upper')],
    'alder': [('aln_glu_bark', 'base')], 'alder_young': [('aln_glu_bark', 'upper')],
    'willow_tree': [('sal_alb_bark', 'base'), ('sal_fra_bark', 'base')], 'robinia': [('rob_pse_bark', 'base')],
    'horse_chestnut': [('aes_hip_bark', 'base')], 'apple': [('mal_dom_bark', 'base')],
    'cherry_trunk': [('pru_cer_bark', 'base')], 'plum': [('pru_dom_bark', 'base')], 'walnut': [('jug_reg_bark', 'base')],
    'walnut_young': [('jug_reg_bark', 'upper')], 'deadwood_bark': [('dead_wood', 'bark')],
    'deadwood_bare': [('dead_wood', 'bare')], 'char': [('char', 'base')],
}
RES = 1.0
# (A photo under 0.6 px/mm blurs fissures of a few millimetres: not measured.)
MIN_PPM = 0.6


def leaf_sheets(photos, only):
    import make_leaf_textures as ML
    import tree_leaf_botany as TB
    man = json.load(open(os.path.join(HERE, 'leaf_manifest.json'), encoding='utf-8'))
    layers = man['layers']
    rows = []
    for sid in TB.ORDER:
        if only and sid not in only:
            continue
        src = TB.SHARED.get(sid, sid)
        e = man['species'].get(sid) or man['species'].get(src)
        if not e:
            continue
        idx = [i for i in (e['a'], e.get('b', -1), e.get('leaflet', -1), e.get('card', -1)) if i >= 0]
        idx = list(dict.fromkeys(idx))
        T = 300
        tiles = []
        for i in idx:
            l = layers[i]
            d = np.asarray(Image.open(os.path.join(HERE, 'build', 'leaf', l['name'] + '_d.png')))
            n = np.asarray(Image.open(os.path.join(HERE, 'build', 'leaf', l['name'] + '_n.png')))
            lit = Image.fromarray(ML.shade(d, n))
            L, W = l['box_mm']
            k = min(T / L, T / W)
            tiles.append(lit.resize((max(int(W * k), 1), max(int(L * k), 1)), Image.LANCZOS))
        pk = 'pin_syl_needles' if sid == 'pin_syl' else ('pic_abi_needles' if sid == 'pic_abi' else src + '_leaves')
        files = pack_files(photos, pk)
        tiles += thumbs(files, T, 7)
        Wd = sum(x.size[0] for x in tiles) + 6 * len(tiles)
        row = Image.new('RGB', (max(Wd, 1800), T + 24), (36, 36, 38))
        x = 0
        for im in tiles:
            row.paste(im, (x, 22))
            x += im.size[0] + 6
        names = ', '.join('%s %s %.0fx%.0f mm' % (layers[i]['name'], layers[i]['kind'], layers[i]['box_mm'][0],
                                                   layers[i]['box_mm'][1]) for i in idx)
        ImageDraw.Draw(row).text((4, 3), '%s (%s): %s   |   photos: %s (%d)' % (
            sid, (TB.TREES.get(src) or {}).get('latin', src), names, pk, len(files)), fill=(235, 235, 235))
        rows.append(row)
    write_rows(rows, 'leaves', 6)


def write_rows(rows, prefix, per):
    os.makedirs(OUT, exist_ok=True)
    for k in range(0, len(rows), per):
        ch = rows[k:k + per]
        W = max(r.size[0] for r in ch)
        img = Image.new('RGB', (W, sum(r.size[1] for r in ch)), (36, 36, 38))
        y = 0
        for r in ch:
            img.paste(r, (0, y))
            y += r.size[1]
        path = os.path.join(OUT, '%s_%02d.png' % (prefix, k // per + 1))
        img.save(path + '.tmp.png')
        os.replace(path + '.tmp.png', path)


def sources(photos):
    out = {}
    for p in sorted(os.listdir(photos)):
        idx = os.path.join(photos, p, 'index.json')
        if os.path.exists(idx):
            ex = set()
            if os.path.exists(os.path.join(photos, p, 'exclude.json')):
                ex = set(json.load(open(os.path.join(photos, p, 'exclude.json'), encoding='utf-8')))
            out[p] = [dict(file=e['file'], title=e['title'], url=e['url']) for e in
                      json.load(open(idx, encoding='utf-8')) if e['file'] not in ex]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--photos', required=True)
    ap.add_argument('--only', default='')
    args = ap.parse_args()
    only = [x for x in args.only.split(',') if x]
    os.makedirs(OUT, exist_ok=True)
    leaf_sheets(args.photos, only)
    with open(os.path.join(OUT, 'sources.json.tmp'), 'w', encoding='utf-8', newline='\r\n') as f:
        json.dump(sources(args.photos), f, indent=1, ensure_ascii=False)
    os.replace(os.path.join(OUT, 'sources.json.tmp'), os.path.join(OUT, 'sources.json'))


if __name__ == '__main__':
    main()
