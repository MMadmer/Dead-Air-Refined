"""The textures a species' tree is shown with in the SpeedTree Modeler, made from the game's own layers.

    python -I preview_textures.py <the content repository's work/trees/textures> <out dir>

The game draws a SpeedTree model in the species' layers with its seasons; these pictures only show the tree to whoever
models it: the oak's four leaf layers in a rust autumn colour with their cut-outs, and the bark masters.
"""
import sys
from PIL import Image
import numpy as np
src, out = sys.argv[1], sys.argv[2]
for n in 'abcd':
    a = np.asarray(Image.open(f'{src}/leaf/layers/que_rob_{n}_d.png').convert('RGBA')).astype(np.float32) / 255
    lum = np.clip(a[..., 0] * 2, 0, 1.4)[..., None]
    rust = np.array([0.62, 0.36, 0.14], np.float32)
    rgb = np.clip(lum * rust * 1.15, 0, 1) ** (1 / 2.2)
    Image.fromarray((rgb * 255).astype('uint8')).save(f'{out}/que_rob_leaf_{n}.png')
    Image.fromarray((a[..., 3] * 255).astype('uint8')).save(f'{out}/que_rob_leaf_{n}_opacity.png')
for b in ('oak', 'ash_young'):
    im = Image.open(f'{src}/bark/master/{b}.png').convert('RGB'); im.thumbnail((1024, 4096)); im.save(f'{out}/{b}_bark.png'); print(b, im.size)
    im = Image.open(f'{src}/bark/master/{b}_n.png').convert('RGB'); im.thumbnail((1024, 4096)); im.save(f'{out}/{b}_bark_normal.png')
