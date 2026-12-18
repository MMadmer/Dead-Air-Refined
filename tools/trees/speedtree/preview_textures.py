"""The textures a species' tree is shown with in the SpeedTree Modeler, made from the game's own layers.

    python -I preview_textures.py <the content repository's work/trees/textures> <out dir>

The game draws a SpeedTree model in the species' layers with its seasons; these pictures only show the tree to whoever
models it: the first leaf layer of every species in its summer colour with its cut-out, and its bark's master.
"""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

LAYERS = Path(__file__).resolve().parents[2] / "shrubs" / "textures" / "out" / "tree_layers.json"
# The sour cherry wears the shrubs' layers, which are not among the trees' pictures: the plum's leaf stands for it here.
LEAF_OF = {"t_pru_cer": "pru_dom"}


def main():
    source, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    data = json.loads(LAYERS.read_text(encoding="utf-8"))
    name_of = {v["index"]: k for k, v in data["leaf_layer_info"].items()}
    bark_of = {s: k for k, v in data["bark_types"].items() for s in v["species"]}
    for species in data["species"]:
        row = data["species"][LEAF_OF.get(species, species)]
        bark = bark_of.get(species)
        if bark:
            for end, to in (("", "_bark"), ("_n", "_bark_normal")):
                picture = Image.open(source / "bark" / "master" / f"{bark}{end}.png").convert("RGB")
                picture.thumbnail((1024, 4096))
                picture.save(out / f"{species}{to}.png")
        layer = source / "leaf" / "layers" / f"{name_of[row['leaf_a']]}_d.png"
        texel = np.asarray(Image.open(layer).convert("RGBA")).astype(np.float32) / 255
        light = np.clip(texel[..., 0] * 2, 0, 1.4)[..., None]
        green = np.clip(light * np.array([0.16, 0.27, 0.06], np.float32) * 1.15, 0, 1) ** (1 / 2.2)
        Image.fromarray((green * 255).astype("uint8")).save(out / f"{species}_leaf.png")
        Image.fromarray((texel[..., 3] * 255).astype("uint8")).save(out / f"{species}_leaf_opacity.png")


if __name__ == "__main__":
    main()
