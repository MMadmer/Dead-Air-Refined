# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""The new trees' barks (docs/dead-air/TREES_TEXTURES.md, "Bark"): every texture's source, zone, crop and physical
size, read by bark_make.py.

A texture: name; species (the tree species' ids it is for); zone (base: the old lower trunk, upper: the young
bark of the upper trunk and the limbs, all: the whole stem, dead / burnt: the dead and burnt trees' barks); src (a
source below); metres (the tile's side); region (the window of the source picture the
crop is taken from, fractions x0 y0 x1 y1, the source as stored - up the trunk is up the picture); at (a fixed crop
position in the region, fractions, else the most even square); mm_px (a measured scale where the source states none);
target (the species' photographed bark, sRGB hex, tools/trees/data/tree_photo_colours.json: the median of its bark
photographs (bark.all) for a trunk's lower or whole bark, the young bark's own colour kind for the upper zone; the
downy birch's foot keeps its dark kind, its photographs' median being mostly the white bark); grade_l / grade_c
(how far the luminance / the chroma follow it); rough (the bark's roughness); susc (the lichen's susceptibility);
occ (how much of the occlusion is taken out of the colour); flat / flat_chroma (how much of the large-scale shading /
colour blotching is taken out); nstr (the scan's normal strength); depth (the relief's depth
p2-p98 in mm where the scan's normals misstate it); relief_mm / invert (a plain photograph: the relief from its
luminance); laid (the tile laid on the stem at this many times its photographed size, where the photographed stem's
bark is finer than the trunk's that wears it); why (how the source was chosen and its scale measured).

Sources: grove:<file> (The Grove 11's bark scans, D:/Programs/The Grove 11/textures, the user's licence; the number in
the file name is the scanned trunk's diameter in cm and a strip covers a third of its girth: mm per pixel = pi * D / 3
over the width - checked on lenticels, branch scars and ridges), ph:<asset> (Poly Haven, CC0, its stated size),
acg:<asset> (ambientCG, CC0), wm:<species>/<folder> (a Wikimedia Commons photograph of bark_commons.py's packs).
"""
import glob
import json
import math
import os
import re

import numpy as np
from PIL import Image

# The work folder in the asset source (Dead-Air-Refined_Assets) beside the repository, as the texture arrays' builder
# finds it (tools/shrubs/textures/build_arrays.py).
WORK = os.path.normpath(os.environ.get('DAR_TREE_BARK_WORK') or os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..', '..', 'Dead-Air-Refined_Assets', 'work', 'trees',
    'textures', 'bark'))
GROVE = r'D:/Programs/The Grove 11/textures'
GROVE_URL = 'https://www.thegrove3d.com/'


def _lin(a):
    return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4).astype(np.float32)


def _rgb(path):
    return np.asarray(Image.open(path).convert('RGB'), np.float32) / 255.0


def _green_down(n, path):
    """Whether a normal map's G points down its picture (DirectX) rather than up it (OpenGL), told by the map itself:
    a relief's normals are free of curl under their own convention only (The Grove ships both)."""
    h, w = n.shape[0] // 4 * 4, n.shape[1] // 4 * 4
    m = n[:h, :w].reshape(h // 4, 4, w // 4, 4, 3).mean((1, 3))
    z = np.maximum(m[..., 2], 1e-2)
    gx = -m[..., 0] / z

    def curl(gy):
        c = (np.roll(gy, -1, 1) - np.roll(gy, 1, 1)) - (np.roll(gx, -1, 0) - np.roll(gx, 1, 0))
        return float(np.sqrt((c[2:-2, 2:-2] ** 2).mean()))
    # (The slope down the picture: +G / z under OpenGL, -G / z under DirectX.)
    r = curl(m[..., 1] / z) / max(curl(-m[..., 1] / z), 1e-9)
    if 0.9 <= r <= 1.0 / 0.9:
        raise ValueError('%s: its normals fit neither convention (curl ratio %.2f)' % (path, r))
    return r > 1.0


def _normal(path):
    """A normal map in the OpenGL convention (R right, G up the picture), whichever its file is in."""
    n = _rgb(path) * 2.0 - 1.0
    n = n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-6)
    if _green_down(n, path):
        n[..., 1] = -n[..., 1]
    return n


def load_source(key):
    """colour (linear RGB), normal (OpenGL: R right, G up the picture) or None, mm per pixel, and the record."""
    kind, ref = key.split(':', 1)
    if kind == 'grove':
        col = _lin(_rgb(os.path.join(GROVE, ref + '.jpg')))
        nf = [f for f in glob.glob(os.path.join(GROVE, ref + '*.jpg')) if 'ormal' in os.path.basename(f)]
        nrm = _normal(nf[0]) if nf else None
        d_cm = float(re.findall(r'(\d+)$', ref)[0]) if re.findall(r'(\d+)$', ref) else None
        mm = math.pi * d_cm * 10.0 / 3.0 / col.shape[1] if d_cm else None
        return dict(color=col, normal=nrm, mm_px=mm)
    if kind in ('ph', 'acg'):
        folder = os.path.join(WORK, 'src', '%s_%s' % (kind, ref))
        meta = json.load(open(os.path.join(folder, 'source.json'), encoding='utf-8'))
        col = _lin(_rgb(os.path.join(folder, meta['files']['color'])))
        nrm = _normal(os.path.join(folder, meta['files']['normal'])) if 'normal' in meta['files'] else None
        mm = None
        if meta.get('size_mm'):
            mm = float(meta['size_mm'][0]) / col.shape[1]
        elif meta.get('size_cm'):
            mm = float(meta['size_cm'][0]) * 10.0 / col.shape[1]
        return dict(color=col, normal=nrm, mm_px=mm)
    if kind == 'wm':
        sp, folder = ref.split('/', 1)
        p = glob.glob(os.path.join(WORK, 'photos', sp, folder, 'photo.*'))[0]
        return dict(color=_lin(_rgb(p)), normal=None, mm_px=None)
    raise ValueError(key)


def source_record(key):
    kind, ref = key.split(':', 1)
    if kind == 'grove':
        return dict(source=key, file=os.path.join(GROVE, ref + '.jpg').replace('\\', '/'), url=GROVE_URL,
                    licence="The Grove 11 bark textures: the user's licence of the add-on (not redistributable as "
                            "files; used to make the game's own textures)",
                    author='The Grove (Wybren van Keulen)')
    if kind in ('ph', 'acg'):
        meta = json.load(open(os.path.join(WORK, 'src', '%s_%s' % (kind, ref), 'source.json'), encoding='utf-8'))
        return dict(source=key, url=meta['url'], licence=meta['licence'], author=meta['author'], name=meta.get('name'))
    if kind == 'wm':
        sp, folder = ref.split('/', 1)
        pack = json.load(open(os.path.join(WORK, 'photos', sp, 'pack.json'), encoding='utf-8'))
        rec = [r for r in pack if r['file'].startswith(folder + '/')][0]
        return dict(source=key, url=rec['url'], licence=rec['licence'], author=rec['author'], title=rec['title'])
    raise ValueError(key)


def write_sources():
    used = {}
    for t in TEXTURES:
        used.setdefault(t['src'], []).append(t['name'])
    out = []
    for key, names in used.items():
        r = source_record(key)
        r['textures'] = names
        out.append(r)
    review = os.path.join(WORK, 'review', 'photos.json')
    if os.path.exists(review):
        out += json.load(open(review, encoding='utf-8'))
    p = os.path.join(WORK, 'sources.json')
    with open(p + '.tmp', 'w', encoding='utf-8', newline='\n') as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    os.replace(p + '.tmp', p)


# The scale of a source that states none, measured: the spacing of its ridges or plates across the stem (twice the
# first minimum of the rows' autocorrelation, px) set to the species' own (mm, the 1.6.0 photo packs' and the
# literature's): Bark004 142 px = 55 mm (old Scots pine plates 4-8 cm wide), Bark001 112 px = 38 mm (pedunculate oak:
# ridges 2-4 cm and furrows about 1 cm), The Grove's Willow 50 px = 40 mm (white willow's ridges 3-5 cm apart).
TEXTURES = [
    # Scots pine
    dict(name='pine_plates', species=['pin_syl'], zone='base', src='acg:Bark004', mm_px=0.387, metres=0.50,
         target='#6c6558', rough=0.9, susc=0.45, depth=16.0, nstr=0.7,
         why='near species: an unnamed conifer scan whose pinkish-grey plates between dark furrows are the old Scots '
             'pine\'s; no CC0 scan of Pinus sylvestris found'),
    dict(name='pine_mirror', species=['pin_syl'], zone='upper', src='wm:pin_syl/054f', mm_px=0.135, metres=0.12,
         region=(0.27, 0.02, 0.82, 0.98), target='#674532', rough=0.72, susc=0.15, relief_mm=2.6, clip_lo=1.8, laid=4.0,
         why='Commons photograph of a Scots pine\'s upper stem: thin orange flakes; mm per pixel from the stem\'s '
             'width (about 20 cm). A mature trunk\'s zone, two or three times as thick, wears flakes of 5 to 8 cm curled '
             'deeper (the photographs of the pack; laid at the photograph\'s size, 1.8 cm, the flakes fell under a pixel a '
             'few metres off and the zone read as a painted pipe): laid at four times the size, the relief at twice '
             'the depth'),
    # Norway spruce
    dict(name='spruce', species=['pic_abi'], zone='all', src='wm:pic_abi/002f', mm_px=0.17, metres=0.25,
         region=(0.04, 0.03, 0.96, 0.97), target='#6a645c', rough=0.88, susc=0.5, relief_mm=4.0,
         why='Commons photograph of a Norway spruce\'s trunk (Famartin, New Jersey): thin grey-brown scales; mm per '
             'pixel from the scales\' spacing set to 18 mm; no free scan of Picea abies found'),
    # Silver and downy birch
    dict(name='birch_white', species=['bet_pen', 'bet_pub'], zone='upper', src='grove:Birch15', metres=0.13,
         region=(0, 0.255, 1, 0.52), patches=[(0, 1300, 330, 1440, 0, -230), (320, 1590, 450, 1700, 0, -150)],
         target='#babcb7', rough=0.62, susc=0.3, occ=0.3,
         why='The Grove\'s birch, 15 cm: chalk-white bark, transverse lenticels; a scar and a knot covered'),
    dict(name='birch_base', species=['bet_pen'], zone='base', src='grove:Birch50', metres=0.35, region=(0, 0.62, 1, 1),
         target='#665a56', grade_l=0.7, rough=0.88, susc=0.5,
         why='The Grove\'s birch, 50 cm, its foot: black corky ridges round islands of white bark'),
    dict(name='birch_downy_base', species=['bet_pub'], zone='base', src='grove:Birch70', metres=0.45,
         target='#3f3a35', grade_l=0.5, rough=0.85, susc=0.45,
         why='near: The Grove\'s birch, 70 cm - greyer, less furrowed and papery, as the downy birch\'s foot'),
    # Aspen and poplars
    dict(name='aspen_smooth', species=['pop_tre'], zone='upper', src='grove:Poplar15', metres=0.13,
         target='#8a8b84', grade_c=1.0, sat=0.35, clip_hi=1.0, flat_mid=0.9, rough=0.65, susc=0.35, occ=0.3,
         why='The Grove\'s poplar, 15 cm: smooth green-grey with diamond lenticels'),
    dict(name='poplar_white', species=['pop_alb'], zone='upper', src='grove:GreyPoplar75', metres=0.35,
         region=(0, 0.62, 1, 1), target='#bcbaae', grade_l=0.8, rough=0.7, susc=0.35,
         why='The Grove\'s grey poplar (P. alba x tremula), 75 cm: whitish grey, rows of black diamond lenticels'),
    dict(name='poplar_black', species=['pop_nig'], zone='all', src='grove:BlackPoplar65', metres=0.55,
         region=(0, 0, 1, 0.5), target='#635a4c', rough=0.9, susc=0.55,
         why='The Grove\'s black poplar, 65 cm: deep furrows round thick grey ridges'),
    dict(name='poplar_hybrid', species=['pop_can'], zone='all', src='grove:BlackPoplar65', metres=0.55,
         region=(0, 0.5, 1, 1), target='#747060', rough=0.9, susc=0.5,
         why='near: the black poplar scan (a parent of P. x canadensis), another stretch of the trunk'),
    dict(name='aspen_base', species=['pop_tre'], zone='base', src='wm:pop_tre/034f', mm_px=0.23, metres=0.34,
         region=(0.06, 0.02, 0.96, 0.98), target='#787062', rough=0.9, susc=0.55, relief_mm=5.0,
         why='Commons photograph of an old aspen\'s foot in soft light: grey bark cracked into plates; mm per pixel '
             'from the plates\' width set to 30 mm'),
    dict(name='poplar_white_base', species=['pop_alb'], zone='base', src='grove:BlackPoplar65', metres=0.55,
         region=(0, 0.35, 1, 1), target='#6c6b69', rough=0.9, susc=0.55,
         why='near: The Grove\'s black poplar, 65 cm - the white poplar\'s foot is dark grey and deeply furrowed '
             'like it; the one Commons photograph of a P. alba foot close up (Swierklaniec) is in low sun, its '
             'furrows black with cast shadow'),
    dict(name='oak', species=['que_rob'], zone='base', src='wm:que_rob/020f', mm_px=0.21, metres=0.27,
         region=(0.04, 0.02, 0.8, 0.98), target='#756f64', rough=0.9, susc=0.55, relief_mm=9.0,
         why='Commons photograph of a pedunculate oak\'s trunk in soft light (Efremov Grove): long grey ridges '
             'between deep furrows; mm per pixel from the ridges\' spacing set to 4 cm; no free scan of Q. robur'),
    dict(name='red_oak', species=['que_rub'], zone='all', src='grove:NorthernRedOak60', metres=0.50,
         target='#77726a', rough=0.85, susc=0.45,
         why='The Grove\'s northern red oak, 60 cm: flat light grey ridges between shallow fissures; the photo '
             'packs\' colour of the species is overexposed (#a79877, #f2eacf): the target is the scan\'s own grey'),
    # Maples
    dict(name='maple', species=['ace_pla'], zone='all', src='grove:MapleA60', metres=0.40,
         target='#9b9286', grade_c=1.0, rough=0.86, susc=0.45,
         why='The Grove\'s maple A, 60 cm: the Norway maple\'s dense net of narrow ridges; the colour the mean of '
             'its two review photographs (the photo pack has no bark of it)'),
    dict(name='sycamore', species=['ace_pse'], zone='all', src='grove:MapleB60', metres=0.50,
         target='#60584b', rough=0.85, susc=0.4,
         why='The Grove\'s maple B, 60 cm: plates flaking off a buff under-bark, the sycamore\'s'),
    # Lime, ash
    dict(name='lime', species=['til_cor'], zone='all', src='grove:LargeLeavedLinden60', metres=0.50,
         target='#716465', rough=0.88, susc=0.5,
         why='near: The Grove\'s large-leaved lime (Tilia platyphyllos), 60 cm - the small-leaved lime\'s bark is '
             'alike: shallow fibrous ridges in a long net'),
    dict(name='ash_old', species=['fra_exc'], zone='base', src='grove:Ash70', metres=0.55, region=(0, 0, 1, 0.55),
         target='#837c6f', grade_c=1.0, sat=0.6, rough=0.88, susc=0.5,
         why='The Grove\'s ash, 70 cm: the old trunk\'s net of narrow ridges'),
    dict(name='ash_green', species=['fra_pen'], zone='base', src='grove:Ash70', metres=0.55, region=(0, 0.45, 1, 1),
         target='#7c736d', grade_c=1.0, sat=0.6, rough=0.88, susc=0.5,
         why='near: the European ash scan (the green ash\'s diamond net is alike), another stretch of the trunk'),
    dict(name='ash_young', species=['fra_exc', 'fra_pen', 'que_rob'], zone='upper', src='grove:Ash25', metres=0.22,
         target='#929087', grade_c=1.0, sat=0.6, rough=0.72, susc=0.4,
         why='The Grove\'s ash, 25 cm: smooth olive-grey young bark, first shallow cracks; the pedunculate oak\'s '
             'young bark is the same smooth grey (#908b84 in the photo pack) and wears it too'),
    # Hornbeam, elms
    dict(name='hornbeam', species=['car_bet'], zone='all', src='wm:car_bet/037f', mm_px=0.30, metres=0.15,
         region=(0.32, 0.06, 0.63, 0.97), target='#8f877c', rough=0.7, susc=0.35, relief_mm=0.8, occ=0.3,
         why='Commons photograph of a hornbeam\'s trunk (Line1): smooth grey bark with pale vertical stripes; mm per '
             'pixel from the trunk\'s width (about 35 cm); the colour between the photo pack\'s mossy (#81745c) and '
             'grey (#baaaa2) values (its two review photographs average #848484)'),
    dict(name='elm_white', species=['ulm_lae'], zone='all', src='wm:ulm_lae/021f', mm_px=0.25, metres=0.38,
         region=(0.03, 0.02, 0.97, 0.98), target='#685d56', rough=0.9, susc=0.5, relief_mm=6.5,
         why='Commons photograph of a European white elm\'s trunk in soft light: grey-brown flaking ridges; mm per '
             'pixel from the ridges\' spacing set to 25 mm'),
    dict(name='elm_field', species=['ulm_min'], zone='all', src='wm:ulm_min/030f', mm_px=0.19, metres=0.30,
         region=(0.03, 0.02, 0.97, 0.98), target='#524a3e', clip_hi=1.4, sat=0.6, rough=0.9, susc=0.6,
         relief_mm=6.0,
         why='Commons photograph of a field elm\'s old trunk: small grey-brown plates, lichen softened; mm per pixel '
             'from the plates\' spacing set to 22 mm'),
    # Rowan
    dict(name='rowan_young', species=['sor_auc'], zone='upper', src='wm:sor_auc/001f', mm_px=0.10, metres=0.11,
         region=(0.05, 0.02, 0.72, 0.98), target='#8c8b85', rough=0.7, susc=0.35, relief_mm=0.8, occ=0.3,
         why='Commons photograph of a rowan\'s smooth grey bark with its long horizontal lenticels (Chapeltoun); '
             'mm per pixel from the lenticels (1-2 cm); the colour the median of two Commons photographs of rowan '
             'stems in daylight'),
    dict(name='rowan', species=['sor_auc'], zone='base', src='grove:OakLeafMountainAsh40', metres=0.35,
         target='#686150', rough=0.8, susc=0.45,
         why='near: The Grove\'s oak-leaved mountain ash (Sorbus x thuringiaca, a rowan hybrid), 40 cm'),
    # Alder, willows
    dict(name='alder_young', species=['aln_glu'], zone='upper', src='wm:aln_glu/029f', mm_px=0.15, metres=0.20,
         region=(0.02, 0.02, 0.98, 0.98), target='#76685e', rough=0.7, susc=0.3, relief_mm=1.2, occ=0.3,
         why='Commons photograph of a black alder\'s young smooth grey bark with its first red-brown fissures '
             '(Ruhland); mm per pixel from the fissures\' spacing set to 12 mm'),
    dict(name='alder_old', species=['aln_glu'], zone='base', src='grove:BlackAlder35', metres=0.30,
         target='#6f675e', rough=0.88, susc=0.45,
         why='The Grove\'s black alder, 35 cm: dark fissured plates'),
    dict(name='willow_white', species=['sal_alb'], zone='all', src='grove:Willow', mm_px=0.8, metres=0.45,
         target='#6c6456', rough=0.9, susc=0.55,
         why='The Grove\'s willow: coarse corky ridges round deep furrows'),
    dict(name='willow_crack', species=['sal_fra'], zone='all', src='ph:bark_willow_02', metres=0.45,
         target='#5c585b', grade_l=0.5, rough=0.9, susc=0.55,
         why='Poly Haven\'s willow bark 02: deep vertical fissures round layered plates'),
    # Horse chestnut
    dict(name='horse_chestnut', species=['aes_hip'], zone='base', src='grove:HorseChestnut55', metres=0.45,
         target='#3b3023', grade_l=0.4, sat=0.5, rough=0.85, susc=0.5,
         why='The Grove\'s horse chestnut, 55 cm: thin plates lifting at an edge'),
    dict(name='horse_chestnut_young', species=['aes_hip'], zone='upper', src='grove:HorseChestnut15', metres=0.13,
         target='#3c3024', grade_l=0.3, rough=0.72, susc=0.35,
         why='The Grove\'s horse chestnut, 15 cm: smooth grey-brown young bark'),
    # Cherry
    dict(name='cherry_tree', species=['t_pru_cer'], zone='all', src='ph:sakura_bark', metres=0.40,
         target='#8d8680', rough=0.6, susc=0.25,
         why='near: Poly Haven\'s sakura (Prunus serrulata) bark - the sour cherry\'s glossy red-brown bark with '
             'bands of transverse lenticels; no CC0 scan of Prunus cerasus found; the colour the mean of its two '
             'review photographs (the photo pack has no bark of it)'),
    # Black locust, box elder, orchard trees, walnut: no free scan of the species; the nearest bark that was scanned
    dict(name='robinia', species=['rob_pse'], zone='all', src='wm:rob_pse/021f', mm_px=0.27, metres=0.40,
         region=(0.04, 0.03, 0.96, 0.97), target='#786e56', rough=0.9, susc=0.5, relief_mm=9.0,
         why='Commons photograph of a large black locust\'s bark in soft light: thick ridges interlacing round '
             'deep furrows; mm per pixel from the ridges\' spacing set to 35 mm'),
    dict(name='box_elder', species=['ace_neg'], zone='all', src='wm:ace_neg/000f', mm_px=0.167, metres=0.25,
         region=(0.04, 0.03, 0.96, 0.97), target='#615959', rough=0.86, susc=0.45, relief_mm=5.0,
         why='Commons photograph of a box elder\'s bark in soft light: narrow shallow interlacing ridges; mm per '
             'pixel from the ridges\' spacing set to 20 mm'),
    dict(name='apple', species=['mal_dom'], zone='all', src='wm:mal_dom/008f', mm_px=0.20, metres=0.30,
         region=(0.03, 0.03, 0.97, 0.97), target='#4b433c', rough=0.86, susc=0.5, relief_mm=3.5,
         why='Commons photograph of an old apple tree\'s bark: grey-brown scales flaking off over paler fresh bark; '
             'mm per pixel from the flakes (2-6 cm)'),
    dict(name='pear', species=['pyr_com'], zone='all', src='wm:pyr_com/018f', mm_px=0.17, metres=0.27,
         region=(0.02, 0.02, 0.98, 0.98), target='#807668', rough=0.88, susc=0.5, relief_mm=5.0,
         why='Commons photograph of an old pear\'s bark (Kalchbuehler) in soft light: small square plates; mm per '
             'pixel from the plates\' width set to 25 mm'),
    dict(name='plum', species=['pru_dom'], zone='all', src='wm:pru_dom/003f', mm_px=0.11, metres=0.12,
         region=(0.32, 0.5, 0.98, 0.98), target='#5d4631', rough=0.86, susc=0.4, relief_mm=2.0,
         why='Commons photograph of an old plum\'s bark (Gata, Valencia): grey fibrous strips shredding over '
             'red-brown inner bark; its lower right part, where the strips run straight past the old wound; mm per '
             'pixel from the strips (8-12 mm)'),
    dict(name='walnut', species=['jug_reg'], zone='base', src='wm:jug_reg/021f', mm_px=0.236, metres=0.23,
         region=(0.02, 0.02, 0.98, 0.46), target='#8c7d6e', sat=0.5, rough=0.9, susc=0.55, relief_mm=6.5,
         why='Commons photograph of an old walnut\'s trunk (Kleve-Warbeyen): grey bark split into a net of '
             'fissures (its upper half: the lower holds lichen discs); mm per pixel from the fissures\' spacing '
             'set to 25 mm'),
    dict(name='walnut_young', species=['jug_reg'], zone='upper', src='wm:jug_reg/017f', mm_px=0.12, metres=0.14,
         region=(0.1, 0.03, 0.8, 0.97), target='#a49890', rough=0.66, susc=0.3, relief_mm=1.0, occ=0.3,
         why='Commons photograph of a walnut\'s smooth silver-grey bark with its first shallow fissures; mm per '
             'pixel from the stem (about 25 cm)'),
    # Dead and burnt trees
    dict(name='deadwood_bark', species=[], zone='dead', src='grove:DeadTreeA105', metres=0.60,
         rough=0.88, susc=0.6,
         why='The Grove\'s dead tree A, 105 cm: weathered bark loosening off silver wood'),
    dict(name='deadwood_bare', species=[], zone='dead', src='grove:DeadTreeB105', metres=0.60,
         rough=0.82, susc=0.5, occ=0.4,
         why='The Grove\'s dead tree B, 105 cm: silver-grey weathered wood, checks along the grain'),
    dict(name='char', species=[], zone='burnt', src='grove:Burnt70', metres=0.50,
         rough=0.7, susc=0.02, occ=0.3,
         why='The Grove\'s burnt trunk, 70 cm: black alligator-checked char'),
]
