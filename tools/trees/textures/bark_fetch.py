# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""CC0 bark scans for the new trees' bark (docs/dead-air/TREES_TEXTURES.md, "Bark"): Poly Haven and ambientCG.

    python -I tools/trees/textures/bark_fetch.py ph:<asset> [acg:<asset> ...] [--res 2k|4k]
        Each scan into a new empty folder WORK/textures/bark/src/<ph|acg>_<asset>/: the colour, the OpenGL normal
        and, where the source has them, the displacement and the roughness, with source.json (url, licence, author,
        the physical size the source states).
"""
import io
import json
import os
import sys
import time
import urllib.request
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bark_table as T  # noqa: E402

WORK = T.WORK
UA = {'User-Agent': 'TreeReference/1.0'}


def get(u):
    for k in range(5):
        try:
            return urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=300).read()
        except Exception:
            if k == 4:
                raise
            time.sleep(10.0 * (k + 1))


def put(path, data):
    with open(path + '.part', 'wb') as f:
        f.write(data)
    os.replace(path + '.part', path)


def polyhaven(asset, res, folder):
    info = json.loads(get('https://api.polyhaven.com/info/' + asset))
    files = json.loads(get('https://api.polyhaven.com/files/' + asset))
    maps = {'color': ('Diffuse', 'jpg'), 'normal': ('nor_gl', 'jpg'), 'height': ('Displacement', 'png'),
            'rough': ('Rough', 'jpg')}
    got = {}
    for key, (m, ext) in maps.items():
        if m in files and res in files[m]:
            u = files[m][res][ext]['url']
            p = os.path.join(folder, '%s.%s' % (key, ext))
            put(p, get(u))
            got[key] = os.path.basename(p)
    return dict(kind='polyhaven', asset=asset, url='https://polyhaven.com/a/' + asset, licence='CC0',
                author=', '.join(info.get('authors', {}).keys()), name=info.get('name'),
                size_mm=info.get('dimensions'), files=got, res=res)


def ambientcg(asset, res, folder):
    q = 'https://ambientcg.com/api/v2/full_json?type=Material&id=%s&include=tagData,dimensionsData' % asset
    a = json.loads(get(q))['foundAssets'][0]
    z = zipfile.ZipFile(io.BytesIO(get('https://ambientcg.com/get?file=%s_%s-JPG.zip' % (asset, res.upper()))))
    want = {'color': '_Color.jpg', 'normal': '_NormalGL.jpg', 'height': '_Displacement.jpg',
            'rough': '_Roughness.jpg', 'ao': '_AmbientOcclusion.jpg', 'opacity': '_Opacity.jpg'}
    got = {}
    for key, suf in want.items():
        n = [x for x in z.namelist() if x.endswith(suf)]
        if n:
            p = os.path.join(folder, key + '.jpg')
            put(p, z.read(n[0]))
            got[key] = os.path.basename(p)
    dims = [a.get('dimensionX'), a.get('dimensionY')]
    return dict(kind='ambientcg', asset=asset, url='https://ambientcg.com/view?id=' + asset, licence='CC0',
                author='ambientCG (Lennart Demes)', name=a.get('displayName'), tags=a.get('tags'),
                size_cm=dims if any(dims) else None, files=got, res=res)


def main(argv):
    res = '4k'
    if '--res' in argv:
        res = argv[argv.index('--res') + 1]
        argv = [x for x in argv if x not in ('--res', res)]
    for s in argv:
        kind, asset = s.split(':', 1)
        folder = os.path.join(WORK, 'src', '%s_%s' % (kind, asset))
        if os.path.exists(os.path.join(folder, 'source.json')):
            print('have', s)
            continue
        os.makedirs(folder, exist_ok=False)
        meta = (polyhaven if kind == 'ph' else ambientcg)(asset, res, folder)
        with open(os.path.join(folder, 'source.json.tmp'), 'w', encoding='utf-8') as f:
            json.dump(meta, f, indent=1)
        os.replace(os.path.join(folder, 'source.json.tmp'), os.path.join(folder, 'source.json'))
        print('got', s, sorted(meta['files']), flush=True)


if __name__ == '__main__':
    main(sys.argv[1:]) if len(sys.argv) > 1 else print(__doc__)
