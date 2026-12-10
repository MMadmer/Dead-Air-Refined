# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Photographs of real bark from Wikimedia Commons for the new trees' bark (docs/dead-air/TREES_TEXTURES.md, "Bark").

    python -I tools/trees/textures/bark_commons.py list [species ...]
        Lists the files of each species' bark category ('<taxon> (bark)') with their size, licence and author into
        WORK/textures/bark/photos/<species>/listing.json, and a contact sheet of small thumbnails (sheet.jpg).
    python -I tools/trees/textures/bark_commons.py get <species> <index> [<index> ...] [--full]
        Downloads the chosen files of the listing (a 1280 px picture, or the original with --full) into a new empty
        folder WORK/textures/bark/photos/<species>/<index>/ and records them in the species' pack.json.

The API is asked slowly (a few seconds between requests, waiting out a 429) with a generic user agent.
"""
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bark_table as T  # noqa: E402

WORK = T.WORK
UA = {'User-Agent': 'TreeReference/1.0'}
TAXA = {
    'pin_syl': 'Pinus sylvestris', 'pic_abi': 'Picea abies', 'bet_pen': 'Betula pendula', 'bet_pub': 'Betula pubescens',
    'pop_tre': 'Populus tremula', 'que_rob': 'Quercus robur', 'car_bet': 'Carpinus betulus',
    'ace_pla': 'Acer platanoides', 'til_cor': 'Tilia cordata', 'fra_exc': 'Fraxinus excelsior',
    'ulm_lae': 'Ulmus laevis', 'ulm_min': 'Ulmus minor', 'sor_auc': 'Sorbus aucuparia', 'aln_glu': 'Alnus glutinosa',
    'sal_alb': 'Salix alba', 'sal_fra': 'Salix fragilis', 'pop_nig': 'Populus nigra', 'pop_alb': 'Populus alba',
    'pop_can': 'Populus × canadensis', 'rob_pse': 'Robinia pseudoacacia', 'ace_neg': 'Acer negundo',
    'ace_pse': 'Acer pseudoplatanus', 'aes_hip': 'Aesculus hippocastanum', 'que_rub': 'Quercus rubra',
    'fra_pen': 'Fraxinus pennsylvanica', 'mal_dom': 'Malus domestica', 'pyr_com': 'Pyrus communis',
    't_pru_cer': 'Prunus cerasus', 'pru_dom': 'Prunus domestica', 'jug_reg': 'Juglans regia',
}
# Categories other than '<taxon> (bark)' where that one is thin
EXTRA = {
    'sal_fra': ['Category:Salix × fragilis (bark)', 'Category:Salix euxina (bark)', 'search:Salix fragilis bark',
                'search:Salix fragilis Rinde'],
    'pop_can': ['Category:Populus × canadensis'],
    'ulm_min': ['Category:Ulmus minor - bark'],
    't_pru_cer': ['Category:Prunus cerasus - bark'],
    'jug_reg': ['Category:Juglans regia bark'],
    'ace_neg': ['Category:Acer negundo bark'],
    'rob_pse': ['Category:Robinia pseudoacacia bark'],
    'pyr_com': ['search:Pyrus communis bark', 'search:Pyrus communis Borke'],
    'pru_dom': ['search:Prunus domestica bark', 'search:prunera escorça', 'search:Prunus cerasifera Reilingen'],
}


def api(**p):
    p.update(format='json')
    u = 'https://commons.wikimedia.org/w/api.php?' + urllib.parse.urlencode(p)
    for k in range(8):
        try:
            d = json.load(urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=60))
            time.sleep(3.0)
            return d
        except urllib.error.HTTPError as e:
            if e.code != 429:
                raise
            time.sleep(20.0 * (k + 1))
    raise SystemExit('the Commons API keeps refusing (429)')


def fetch(u, path):
    for k in range(6):
        try:
            data = urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=120).read()
            tmp = path + '.part'
            with open(tmp, 'wb') as f:
                f.write(data)
            os.replace(tmp, path)
            time.sleep(1.0)
            return
        except urllib.error.HTTPError as e:
            if e.code != 429:
                raise
            time.sleep(10.0 * (k + 1))
    raise SystemExit('upload.wikimedia.org keeps refusing (429): ' + u)


def strip_html(s):
    out, tag = [], False
    for ch in s or '':
        if ch == '<':
            tag = True
        elif ch == '>':
            tag = False
        elif not tag:
            out.append(ch)
    return ''.join(out).strip()


def list_category(cat):
    files, cont = [], {}
    while True:
        # 'search:<words>' where a species has no bark category: the files whose text holds the words.
        gen = (dict(generator='search', gsrsearch=cat[7:], gsrnamespace=6, gsrlimit=50) if cat.startswith('search:')
               else dict(generator='categorymembers', gcmtitle=cat, gcmtype='file', gcmlimit=50))
        d = api(action='query', prop='imageinfo', iiprop='url|size|extmetadata|mime', iiurlwidth=1280, **gen,
                **cont)
        for p in (d.get('query') or {}).get('pages', {}).values():
            ii = (p.get('imageinfo') or [{}])[0]
            if ii.get('mime') not in ('image/jpeg', 'image/png'):
                continue
            em = ii.get('extmetadata') or {}
            files.append(dict(title=p['title'], url=ii.get('url'), thumb=ii.get('thumburl'), width=ii.get('width'),
                              height=ii.get('height'), page=ii.get('descriptionurl'),
                              licence=strip_html((em.get('LicenseShortName') or {}).get('value')),
                              author=strip_html((em.get('Artist') or {}).get('value'))[:120]))
        if 'continue' not in d:
            return files
        cont = {k: v for k, v in d['continue'].items()}


def thumb_url(f, w):
    """A standard-size thumbnail of a file (originals are throttled for scripts), or the original when it is no
    wider than the thumbnail would be."""
    u = f['url'].split('?', 1)[0]
    if '/wikipedia/commons/' not in u:
        return u
    # A file no wider than the step: the largest standard step under its width.
    if f['width'] <= w:
        w = max([v for v in (250, 330, 500, 960, 1280) if v < f['width']] or [f['width']])
    name = u.split('/wikipedia/commons/', 1)[1]
    return 'https://thumb.wikimedia.org/wikipedia/commons/thumb/%s/%dpx-%s' % (name, w, name.rsplit('/', 1)[1])


def sheet(files, folder, path):
    from PIL import Image, ImageDraw
    os.makedirs(folder, exist_ok=False)
    S, cols = 250, 10
    ims = []
    for i, f in enumerate(files):
        t = thumb_url(f, 250)
        p = os.path.join(folder, '%03d.jpg' % i)
        try:
            fetch(t, p)
            im = Image.open(p).convert('RGB')
            im.thumbnail((S, S))
        except (Exception, SystemExit):
            im = Image.new('RGB', (S, S), (90, 0, 0))
        ims.append(im)
    rows = (len(ims) + cols - 1) // cols
    out = Image.new('RGB', (cols * S, rows * (S + 14)), (25, 25, 25))
    d = ImageDraw.Draw(out)
    for i, im in enumerate(ims):
        x, y = (i % cols) * S, (i // cols) * (S + 14)
        out.paste(im, (x, y))
        f = files[i]
        d.text((x + 2, y + S), '%d %dx%d' % (i, f['width'], f['height']), fill=(255, 255, 255))
    out.save(path + '.tmp.jpg', quality=82)
    os.replace(path + '.tmp.jpg', path)


def cmd_list(species):
    for sp in species:
        folder = os.path.join(WORK, 'photos', sp)
        os.makedirs(folder, exist_ok=True)
        lp = os.path.join(folder, 'listing.json')
        if os.path.exists(lp):
            files = json.load(open(lp, encoding='utf-8'))
        else:
            files = []
            for cat in ['Category:%s (bark)' % TAXA[sp]] + EXTRA.get(sp, []):
                files += [f for f in list_category(cat) if f['title'] not in {g['title'] for g in files}]
            files = [f for f in files if min(f['width'] or 0, f['height'] or 0) >= 800]
            with open(lp + '.tmp', 'w', encoding='utf-8') as fh:
                json.dump(files, fh, indent=1, ensure_ascii=False)
            os.replace(lp + '.tmp', lp)
        sp_sheet = os.path.join(folder, 'sheet.jpg')
        if files and not os.path.exists(sp_sheet):
            n = 0
            while os.path.exists(os.path.join(folder, 'thumbs%d' % n)):
                n += 1
            sheet(files[:48], os.path.join(folder, 'thumbs%d' % n), sp_sheet)
        print(sp, len(files), flush=True)


def cmd_get(sp, idx, full):
    folder = os.path.join(WORK, 'photos', sp)
    files = json.load(open(os.path.join(folder, 'listing.json'), encoding='utf-8'))
    pp = os.path.join(folder, 'pack.json')
    pack = json.load(open(pp, encoding='utf-8')) if os.path.exists(pp) else []
    for i in idx:
        f = files[i]
        sub = os.path.join(folder, '%03d%s' % (i, 'f' if full else ''))
        rel = os.path.basename(sub) + '/'
        if any(r['file'].startswith(rel) for r in pack):
            continue
        os.makedirs(sub, exist_ok=True)
        ext = os.path.splitext(f['url'])[1].lower()
        name = 'photo' + ('.png' if ext == '.png' else '.jpg')
        # Originals are throttled for scripts; the standard 1920 px thumbnail is enough for a texture source.
        u = thumb_url(f, 1920 if full else 1280)
        if full and f['width'] <= 1920:
            u = thumb_url(f, 1280)
        fetch(u, os.path.join(sub, name))
        pack.append(dict(file=os.path.relpath(os.path.join(sub, name), folder).replace('\\', '/'), title=f['title'],
                         url=f['page'], licence=f['licence'], author=f['author'], width=f['width'],
                         height=f['height'], full=full))
        print(sp, i, f['title'].encode('ascii', 'replace').decode(), flush=True)
    with open(pp + '.tmp', 'w', encoding='utf-8') as fh:
        json.dump(pack, fh, indent=1, ensure_ascii=False)
    os.replace(pp + '.tmp', pp)


if __name__ == '__main__':
    a = sys.argv[1:]
    if a and a[0] == 'list':
        cmd_list(a[1:] or list(TAXA))
    elif len(a) >= 3 and a[0] == 'get':
        cmd_get(a[1], [int(x) for x in a[2:] if x != '--full'], '--full' in a)
    else:
        print(__doc__)
