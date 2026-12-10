# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Free scans and photographs of leaves and fruits from Wikimedia Commons, for the tree leaf layers.

    python -I leaf_fetch.py search <out.json> <query> [<query> ...] [--max 12]
        The files a full-text search of the File namespace finds: title, size, licence, author, a thumbnail URL.
    python -I leaf_fetch.py sheet <candidates.json> <out.jpg>
        The candidates' thumbnails on one numbered sheet (each in a new empty folder under the sheet's).
    python -I leaf_fetch.py get <candidates.json> <index> <out dir> [--width 2400]
        One candidate at the given width into <out dir> (a new, empty folder), with its source.json.

Only urllib; a generic User-Agent; nothing of the user's goes out.
"""
import argparse
import html
import io
import json
import os
import re
import sys
import time
import urllib.parse
import urllib.request

API = 'https://commons.wikimedia.org/w/api.php'
UA = {'User-Agent': 'TreeReference/1.0 (texture research)'}


def fetch(url, timeout=120):
    # (Commons answers 429 to a client that asks too fast: each retry waits longer, as its Retry-After says.)
    for attempt in range(6):
        try:
            time.sleep(1.0)
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=timeout) as r:
                return r.read()
        except Exception as e:
            if attempt == 5:
                raise
            wait = 10 * 2 ** attempt
            ra = getattr(e, 'headers', None) and e.headers.get('Retry-After')
            if ra and ra.isdigit():
                wait = max(wait, int(ra))
            time.sleep(min(wait, 180))


def call(params):
    params = dict(params, format='json')
    return json.loads(fetch(API + '?' + urllib.parse.urlencode(params), 60))


def strip(s):
    return html.unescape(re.sub(r'<[^>]+>', '', s or '')).strip()


def info(titles, width):
    out = []
    for k in range(0, len(titles), 10):
        r = call(dict(action='query', titles='|'.join(titles[k:k + 10]), prop='imageinfo',
                      iiprop='url|size|extmetadata|mime', iiurlwidth=width))
        for p in r.get('query', {}).get('pages', {}).values():
            ii = (p.get('imageinfo') or [None])[0]
            if not ii or not ii.get('mime', '').startswith('image/'):
                continue
            m = ii.get('extmetadata', {})
            out.append(dict(title=p['title'], w=ii['width'], h=ii['height'], url=ii['url'],
                            thumb=ii.get('thumburl', ii['url']), page=ii.get('descriptionurl', ''),
                            licence=strip(m.get('LicenseShortName', {}).get('value')),
                            licence_url=strip(m.get('LicenseUrl', {}).get('value')),
                            author=strip(m.get('Artist', {}).get('value'))[:120],
                            desc=strip(m.get('ImageDescription', {}).get('value'))[:160]))
    return out


def search(o):
    titles = []
    for q in o.query:
        if q.startswith('Category:'):
            # (A category's files, the newest first.)
            r = call(dict(action='query', list='categorymembers', cmtitle=q, cmtype='file', cmlimit=o.max,
                          cmsort='timestamp', cmdir='desc'))
            hits = r.get('query', {}).get('categorymembers', [])
        else:
            r = call(dict(action='query', list='search', srsearch=q, srnamespace=6, srlimit=o.max))
            hits = r.get('query', {}).get('search', [])
        for s in hits:
            if s['title'] not in titles and re.search(r'\.(jpe?g|png|tiff?)$', s['title'], re.I):
                titles.append(s['title'])
    found = info(titles, 300)
    tmp = o.out + '.tmp'
    with open(tmp, 'w', encoding='utf-8') as f:
        json.dump(found, f, indent=1, ensure_ascii=False)
    os.replace(tmp, o.out)
    for k, c in enumerate(found):
        print('%2d %5dx%-5d %-14s %s' % (k, c['w'], c['h'], c['licence'][:14], c['title'][5:80].encode('ascii', 'replace').decode()))


def cats(o):
    for q in o.query:
        r = call(dict(action='query', list='search', srsearch=q, srnamespace=14, srlimit=o.max))
        for s in r.get('query', {}).get('search', []):
            print(s['title'].encode('ascii', 'replace').decode())


def sheet(o):
    from PIL import Image, ImageDraw
    found = json.load(open(o.candidates, encoding='utf-8'))
    S = 260
    cols = 6
    rows = (len(found) + cols - 1) // cols
    sh = Image.new('RGB', (cols * S, rows * S), (40, 40, 40))
    for k, c in enumerate(found):
        try:
            im = Image.open(io.BytesIO(fetch(c['thumb'], 60))).convert('RGB')
        except Exception:
            continue
        im.thumbnail((S - 6, S - 20))
        x, y = (k % cols) * S, (k // cols) * S
        sh.paste(im, (x + 3, y + 16))
        ImageDraw.Draw(sh).text((x + 3, y + 2), '%d %s' % (k, c['licence'][:12]), fill=(255, 255, 0))
    sh.save(o.out + '.tmp.jpg', quality=85)
    os.replace(o.out + '.tmp.jpg', o.out)


def get(o):
    found = json.load(open(o.candidates, encoding='utf-8'))
    c = found[o.index]
    if os.path.exists(o.dir) and os.listdir(o.dir):
        raise SystemExit('%s is not empty' % o.dir)
    os.makedirs(o.dir, exist_ok=True)
    c = info([c['title']], o.width)[0]
    url = c['thumb'] if c['w'] > o.width else c['url']
    ext = os.path.splitext(urllib.parse.urlparse(url).path)[1].lower() or '.jpg'
    data = fetch(url)
    name = 'source' + ext
    with open(os.path.join(o.dir, name + '.part'), 'wb') as f:
        f.write(data)
    os.replace(os.path.join(o.dir, name + '.part'), os.path.join(o.dir, name))
    c['file'] = name
    c['fetched'] = url
    with open(os.path.join(o.dir, 'source.json'), 'w', encoding='utf-8') as f:
        json.dump(c, f, indent=1, ensure_ascii=False)
    print(('%s: %s (%s, %s)' % (o.dir, c['title'], c['licence'], c['author'][:40])).encode('ascii', 'replace').decode())


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd', required=True)
    a = sp.add_parser('search')
    a.add_argument('out')
    a.add_argument('query', nargs='+')
    a.add_argument('--max', type=int, default=12)
    e = sp.add_parser('cats')
    e.add_argument('query', nargs='+')
    e.add_argument('--max', type=int, default=10)
    b = sp.add_parser('sheet')
    b.add_argument('candidates')
    b.add_argument('out')
    c = sp.add_parser('get')
    c.add_argument('candidates')
    c.add_argument('index', type=int)
    c.add_argument('dir')
    c.add_argument('--width', type=int, default=2400)
    o = ap.parse_args()
    dict(search=search, cats=cats, sheet=sheet, get=get)[o.cmd](o)


if __name__ == '__main__':
    sys.exit(main())
