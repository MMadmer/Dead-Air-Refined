# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Review sheets of the new trees' bark (docs/dead-air/TREES_TEXTURES.md, "Bark").

    python tools/trees/textures/bark_review.py render [--only sp,sp] [--jobs 2]
        Cylinders of 30 cm (the base bark) and 4 cm (the upper bark) wearing the master set, under a low sun and
        under an overcast sky (Cycles, bark_review_blender.py), into WORK/textures/bark/review/render/.
    python tools/trees/textures/bark_review.py sheets [--only sp,sp]
        Per species review/<species>.jpg: the base tile 2 x 2 (repetition), the same lit by its normal map in a
        grazing light (what the engine's maps make of the relief), the 30 cm cylinder under the low sun and the
        overcast sky, two photographs of the species' trunk scaled to the cylinder's millimetres (the trunk's
        width in the photograph over its estimated diameter), the 4 cm cylinder and the upper tile 2 x 2; under them
        the tile's and the photographs' bark colour (the median of the masked trunk, linear, as sRGB).

Photographs: bark_commons.py's packs (Wikimedia Commons), listed in PHOTOS with the trunk's edges and diameter.
"""
import json
import math
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bark_table as T  # noqa: E402

WORK = T.WORK
BLENDER = r'C:/Program Files (x86)/Steam/steamapps/common/Blender/blender.exe'
HERE = os.path.dirname(os.path.abspath(__file__))
H = 420
ORDER = ['pin_syl', 'pic_abi', 'bet_pen', 'bet_pub', 'pop_tre', 'que_rob', 'car_bet', 'ace_pla', 'til_cor', 'fra_exc',
         'ulm_lae', 'ulm_min', 'sor_auc', 'aln_glu', 'sal_alb', 'sal_fra', 'pop_nig', 'pop_alb', 'pop_can', 'rob_pse',
         'ace_neg', 'ace_pse', 'aes_hip', 'que_rub', 'fra_pen', 'mal_dom', 'pyr_com', 't_pru_cer', 'pru_dom',
         'jug_reg', 'dead']

# species -> photographs: (pack folder, a span of the picture's width and a band of rows, fractions of the picture,
# the span's estimated width in cm: a whole trunk's diameter, or a close-up's width judged by its ridges or plates).
# The scales are estimates: the panels compare the bark's look and colour, not its millimetres.
PHOTOS = {
    'pin_syl': [('038', 0.0, 1.0, 0.1, 0.9, 40), ('086', 0.0, 1.0, 0.1, 0.9, 35)],
    'pic_abi': [('001f', 0.0, 1.0, 0.1, 0.9, 25), ('036', 0.0, 1.0, 0.1, 0.9, 30)],
    'que_rob': [('004f', 0.12, 0.82, 0.2, 0.8, 80), ('008f', 0.0, 1.0, 0.1, 0.9, 40)],
    'car_bet': [('030f', 0.3, 0.68, 0.2, 0.8, 25), ('041f', 0.08, 0.92, 0.1, 0.9, 30)],
    'ulm_lae': [('013f', 0.0, 1.0, 0.1, 0.9, 40), ('016f', 0.0, 1.0, 0.1, 0.9, 40)],
    'ulm_min': [('033f', 0.25, 0.75, 0.3, 0.8, 40), ('035f', 0.0, 1.0, 0.1, 0.9, 35)],
    'jug_reg': [('024', 0.36, 0.68, 0.35, 0.75, 60), ('033', 0.0, 1.0, 0.1, 0.9, 40)],
    'rob_pse': [('019', 0.0, 1.0, 0.1, 0.9, 50), ('001', 0.0, 1.0, 0.1, 0.9, 80)],
    'ace_neg': [('014', 0.0, 0.85, 0.1, 0.9, 40), ('002', 0.2, 0.75, 0.1, 0.9, 35)],
    'mal_dom': [('018', 0.0, 1.0, 0.1, 0.9, 35), ('011', 0.3, 0.75, 0.2, 0.8, 25)],
    'pyr_com': [('005', 0.26, 0.68, 0.45, 0.75, 50), ('013', 0.0, 1.0, 0.1, 0.9, 45)],
    'pru_dom': [('037', 0.1, 0.95, 0.1, 0.9, 25), ('035', 0.4, 0.95, 0.3, 0.7, 20)],
    'sor_auc': [('004', 0.15, 0.7, 0.2, 0.8, 20), ('009', 0.15, 0.85, 0.2, 0.8, 18)],
    'aln_glu': [('014', 0.0, 1.0, 0.1, 0.9, 40), ('032', 0.03, 0.85, 0.1, 0.9, 45)],
    'pop_tre': [('019', 0.17, 0.83, 0.1, 0.9, 30), ('028f', 0.0, 1.0, 0.1, 0.9, 35)],
    'pop_alb': [('004', 0.03, 0.97, 0.1, 0.9, 30), ('033', 0.0, 1.0, 0.1, 0.9, 40)],
    't_pru_cer': [('002', 0.0, 1.0, 0.1, 0.9, 20), ('012', 0.0, 1.0, 0.1, 0.9, 25)],
    'bet_pen': [('008', 0.0, 1.0, 0.1, 0.9, 30), ('030', 0.0, 1.0, 0.1, 0.9, 30)],
    'bet_pub': [('026', 0.0, 1.0, 0.1, 0.9, 35), ('023', 0.1, 0.9, 0.1, 0.9, 30)],
    'ace_pla': [('004', 0.0, 1.0, 0.1, 0.9, 35), ('032', 0.0, 1.0, 0.1, 0.9, 50)],
    'til_cor': [('007', 0.0, 1.0, 0.1, 0.9, 40), ('035', 0.0, 1.0, 0.1, 0.9, 35)],
    'fra_exc': [('017', 0.0, 1.0, 0.1, 0.9, 40), ('029', 0.0, 1.0, 0.1, 0.9, 35)],
    'sal_alb': [('006', 0.25, 0.75, 0.2, 0.8, 45), ('007', 0.1, 0.9, 0.2, 0.8, 50)],
    'pop_nig': [('007', 0.0, 1.0, 0.1, 0.9, 40), ('023', 0.0, 1.0, 0.1, 0.9, 45)],
    'pop_can': [('009', 0.0, 1.0, 0.1, 0.9, 50), ('010', 0.0, 1.0, 0.1, 0.9, 40)],
    'ace_pse': [('000', 0.0, 1.0, 0.1, 0.9, 30), ('019', 0.0, 1.0, 0.1, 0.9, 40)],
    'aes_hip': [('019', 0.0, 1.0, 0.1, 0.9, 45), ('037', 0.0, 1.0, 0.1, 0.9, 40)],
    'que_rub': [('002', 0.0, 1.0, 0.1, 0.9, 45), ('026', 0.0, 1.0, 0.1, 0.9, 50)],
    'fra_pen': [('000', 0.0, 1.0, 0.1, 0.9, 30), ('003', 0.0, 1.0, 0.1, 0.9, 35)],
    'sal_fra': [('017', 0.0, 1.0, 0.1, 0.9, 40), ('019', 0.0, 1.0, 0.1, 0.9, 40)],
}


def laid(t):
    """The tile's side (m) as the game lays it: its photographed size times its `laid` (bark_table.py)."""
    return t['metres'] * t.get('laid', 1.0)


def textures_of(sp):
    base = upper = None
    for t in T.TEXTURES:
        if sp == 'dead':
            if t['zone'] in ('dead', 'burnt'):
                base = base or t
                upper = t if t['zone'] == 'burnt' else upper
            continue
        if sp not in t['species']:
            continue
        if t['zone'] in ('base', 'all'):
            base = base or t
        if t['zone'] in ('upper', 'all') and (upper is None or upper['zone'] != 'upper'):
            upper = t if t['zone'] == 'upper' or upper is None else upper
    if base is None:
        base = upper
    if upper is None:
        upper = base
    return base, upper


def measures():
    p = os.path.join(WORK, 'measures.json')
    return json.load(open(p, encoding='utf-8')) if os.path.exists(p) else {}


def master(name, suf):
    """A map of the texture's material set (docs/dead-air/TEXTURE_MAPS.md): suf '' the base colour, '_n', '_rma'."""
    return os.path.join(WORK, 'master', name + suf + '.png').replace('\\', '/')


def render(only, jobs, diam=None):
    meas = measures()
    out = os.path.join(WORK, 'review', 'render')
    os.makedirs(out, exist_ok=True)
    renders = []
    for sp in ORDER:
        if only and sp not in only:
            continue
        base, upper = textures_of(sp)
        if base is None:
            continue
        for t, d, tag in ((base, 0.30, '30'), (upper, 0.04, '4')):
            if diam and tag != diam:
                continue
            m = meas.get(t['name'], {})
            for light in ('sun', 'overcast'):
                renders.append(dict(out=os.path.join(out, '%s_%s_%s.png' % (sp, tag, light)).replace('\\', '/'),
                                    basecolor=master(t['name'], ''), rma=master(t['name'], '_rma'),
                                    metres=laid(t), diameter=d, depth_mm=m.get('range_mm', 5.0) * t.get('laid', 1.0),
                                    light=light))
    procs = []
    for k in range(jobs):
        part = renders[k::jobs]
        if not part:
            continue
        jp = os.path.join(out, 'job_%d.json' % k)
        with open(jp + '.tmp', 'w', encoding='utf-8') as f:
            json.dump(dict(samples=24, size=H, threads=max(2, 12 // jobs), renders=part), f, indent=1)
        os.replace(jp + '.tmp', jp)
        log = open(os.path.join(out, 'job_%d.log' % k), 'w', encoding='utf-8')
        procs.append(subprocess.Popen([BLENDER, '--background', '--factory-startup', '--python',
                                       os.path.join(HERE, 'bark_review_blender.py'), '--', jp],
                                      stdout=log, stderr=subprocess.STDOUT))
    for p in procs:
        p.wait()
    print('rendered', len(renders), 'exit codes', [p.returncode for p in procs])


# ------------------------------------------------------------------------------------------------------------------

def lin(a):
    return np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)


def srgb(a):
    a = np.clip(a, 0, 1)
    return np.where(a <= 0.0031308, 12.92 * a, 1.055 * a ** (1 / 2.4) - 0.055)


def hexc(c):
    return '#%02x%02x%02x' % tuple(int(round(v * 255)) for v in srgb(np.asarray(c)))


def tile2x2(name, size):
    im = Image.open(master(name, '')).convert('RGB').resize((size // 2, size // 2), Image.LANCZOS)
    out = Image.new('RGB', (size, size))
    for i in range(2):
        for j in range(2):
            out.paste(im, (i * size // 2, j * size // 2))
    return out


def lit_flat(name, size):
    """The tile lit by its normal map in a grazing light from the left (14 degrees over the surface), the cavity
    darkening the ambient as the engine's shader does: the relief the engine's maps make."""
    n = size
    a = lin(np.asarray(Image.open(master(name, '')).convert('RGB').resize((n, n), Image.LANCZOS),
                       np.float32) / 255.0)
    q = np.asarray(Image.open(master(name, '_n')).convert('RGB').resize((n, n), Image.LANCZOS), np.float32)
    q = q / 127.5 - 1.0
    q = q / np.maximum(np.linalg.norm(q, axis=-1, keepdims=True), 1e-6)
    ao = np.asarray(Image.open(master(name, '_rma')).convert('RGBA').resize((n, n), Image.LANCZOS),
                    np.float32)[..., 2] / 255.0
    el = math.radians(14)
    L = np.array([-math.cos(el), 0.0, math.sin(el)])
    sun = np.clip(q @ L, 0.0, None) / math.sin(el) * 0.55
    amb = 0.35 * (1.0 - 0.7 * (1.0 - ao))
    img = a * (1.0 - 0.35 * (1.0 - ao))[..., None] * (sun + amb)[..., None]
    return Image.fromarray((srgb(img) * 255).astype(np.uint8))


def photo_panel(sp, entry, mm_px_render):
    folder, x0, x1, y0, y1, d_cm = entry
    p = [f for f in os.listdir(os.path.join(WORK, 'photos', sp, folder)) if f.startswith('photo')][0]
    im = Image.open(os.path.join(WORK, 'photos', sp, folder, p)).convert('RGB')
    W, Hh = im.size
    trunk_px = (x1 - x0) * W
    mm_px_photo = d_cm * 10.0 / trunk_px
    s = mm_px_photo / mm_px_render
    im2 = im.resize((max(1, round(W * s)), max(1, round(Hh * s))), Image.LANCZOS)
    cx = (x0 + x1) / 2 * im2.width
    cy = (y0 + y1) / 2 * im2.height
    box = (int(cx - H / 2), int(cy - H / 2), int(cx + H / 2), int(cy + H / 2))
    panel = Image.new('RGB', (H, H), (40, 40, 40))
    panel.paste(im2.crop(box), (0, 0))
    # The bark's colour: the middle half of the trunk's width over the band of rows.
    a = lin(np.asarray(im, np.float32) / 255.0)
    xa, xb = int((x0 + 0.25 * (x1 - x0)) * W), int((x1 - 0.25 * (x1 - x0)) * W)
    ya, yb = int(y0 * Hh), int(y1 * Hh)
    med = np.median(a[ya:yb, xa:xb].reshape(-1, 3), axis=0)
    return panel, med


def font(size):
    for f in ('C:/Windows/Fonts/segoeui.ttf', 'C:/Windows/Fonts/arial.ttf'):
        if os.path.exists(f):
            return ImageFont.truetype(f, size)
    return ImageFont.load_default()


def photos_json():
    """The review photographs' sources (review/photos.json), which bark_table.write_sources adds to sources.json."""
    out = []
    for sp, entries in PHOTOS.items():
        for e in entries:
            r = T.source_record('wm:%s/%s' % (sp, e[0]))
            r['review'] = sp
            out.append(r)
    p = os.path.join(WORK, 'review', 'photos.json')
    with open(p + '.tmp', 'w', encoding='utf-8', newline='\n') as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    os.replace(p + '.tmp', p)
    T.write_sources()


def sheets(only):
    photos_json()
    meas = measures()
    rd = os.path.join(WORK, 'review', 'render')
    F, Fs = font(18), font(14)
    for sp in ORDER:
        if only and sp not in only:
            continue
        base, upper = textures_of(sp)
        if base is None:
            continue
        panels, labels = [], []
        panels.append(tile2x2(base['name'], H))
        labels.append('%s 2x2 (%.2f m tiles)' % (base['name'], laid(base)))
        panels.append(lit_flat(base['name'], H))
        labels.append('normal map, grazing light')
        for light in ('sun', 'overcast'):
            p = os.path.join(rd, '%s_30_%s.png' % (sp, light))
            panels.append(Image.open(p).convert('RGB') if os.path.exists(p) else Image.new('RGB', (H, H)))
            labels.append('30 cm, %s' % ('low sun' if light == 'sun' else 'overcast'))
        mm_px = 1.4 * 300.0 / H
        meds = []
        for e in PHOTOS.get(sp, [])[:2]:
            pan, med = photo_panel(sp, e, mm_px)
            panels.append(pan)
            meds.append(hexc(med))
            labels.append('photo %s, span ~%d cm' % (e[0], e[5]))
        for light in ('sun', 'overcast'):
            p = os.path.join(rd, '%s_4_%s.png' % (sp, light))
            panels.append(Image.open(p).convert('RGB') if os.path.exists(p) else Image.new('RGB', (H, H)))
            labels.append('4 cm (%s), %s' % (upper['name'], 'low sun' if light == 'sun' else 'overcast'))
        if upper is not base:
            panels.append(tile2x2(upper['name'], H))
            labels.append('%s 2x2 (%.2f m tiles)' % (upper['name'], laid(upper)))
        W = len(panels) * (H + 6)
        sheet = Image.new('RGB', (W, H + 84), (24, 24, 24))
        dr = ImageDraw.Draw(sheet)
        for i, (pan, lab) in enumerate(zip(panels, labels)):
            sheet.paste(pan, (i * (H + 6), 30))
            dr.text((i * (H + 6) + 4, 6), lab, fill=(235, 235, 235), font=Fs)
        mb = meas.get(base['name'], {})
        mu = meas.get(upper['name'], {})
        line = ('%s   base %s: tile median %s (target %s), relief %.1f mm, contrast %.2f   |   '
                'upper %s: median %s   |   photos: %s' % (
                    sp, base['name'], mb.get('median_after', mb.get('median_before')), mb.get('target', '-'),
                    mb.get('range_mm', 0), mb.get('contrast', 0), upper['name'],
                    mu.get('median_after', mu.get('median_before')), ', '.join(meds) or '-'))
        dr.text((6, H + 40), line, fill=(235, 235, 235), font=F)
        out = os.path.join(WORK, 'review', '%s.jpg' % sp)
        sheet.save(out + '.tmp.jpg', quality=86)
        os.replace(out + '.tmp.jpg', out)
        print('sheet', out)


if __name__ == '__main__':
    a = sys.argv[1:]
    only = set(a[a.index('--only') + 1].split(',')) if '--only' in a else None
    jobs = int(a[a.index('--jobs') + 1]) if '--jobs' in a else 2
    if a and a[0] == 'render':
        render(only, jobs, a[a.index('--d') + 1] if '--d' in a else None)
    elif a and a[0] == 'sheets':
        sheets(only)
    else:
        print(__doc__)
