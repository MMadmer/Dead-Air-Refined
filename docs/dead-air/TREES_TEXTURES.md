# Tree textures (1.7.0)

The trees wear photographed leaves, needles and barks in the procedural shrubs' texture arrays: their layers follow
the shrubs' in `textures/da/shrub_leaf_d|n` and `shrub_bark_d|n` (the shrubs' keep their indices), in the shrubs'
channels (`SHRUBS.md`, *Textures*): a leaf layer carries luminance, veins, light through, relief, gloss and the
underside, a bark layer its albedo, cavity, relief, gloss and where lichen may settle. The colours of the leaves come
from the season tables as for the shrubs; the photographs give the shapes, the venation, the relief and the variation
of every leaf.

Tools (`tools/trees/textures`; the sources, layers, master sets and review sheets live in the asset source's work
folder, `work/trees/textures/leaf` and `.../bark`): `leaf_species.py` (where each species' leaves come from),
`leaf_fetch.py` (Wikimedia Commons scans), `leaf_twig_dump.py` (The Grove's twig leaves), `leaf_layers.py` (the
layers, the master sets, `layers.json`, `sources.json`), `leaf_review.py` (the review sheets); the barks' tools under
*Bark*; `tools/shrubs/textures/build_arrays.py` (the arrays, the hulls, `texture_stats.json`, `out/leaf_layers.json`
and `out/tree_layers.json`).

    python -I tools/trees/textures/leaf_layers.py <work>/textures/leaf [--only a,b] [--force]
                                                              the leaf layers and master sets (the species side by
                                                              side; one whose code, table, colour and sources are
                                                              unchanged is kept: <work>/textures/leaf/cache)
    python -I tools/trees/textures/leaf_review.py <work>/textures/leaf [--only a,b]   the review sheets (Blender)
    python tools/shrubs/textures/build_arrays.py              the arrays, hulls, stats, the bindings (a layer's BC7
                                                              slice is cached under its PNG's hash: only changed
                                                              layers are encoded, on every core)

## Leaves

Every element is one object of a photograph - a leaf, a leaflet, a needle or a needle pair - cut from its ground,
turned along its midrib and stretched over the square: the petiole's end at v 0.016, the tip at 0.984, the breadth
over u 0.03..0.97 (the tree converter measures a grown tree's leaves the same way, so every layer's square is the
leaf it is drawn on: `leaf_fit` 1/0.968, 1/0.94, 0.016/0.968 for every species). A species has two to four leaves of
its own, drawn one by each leaf's hash among its layers a..b (`shrub_leaf_layer`): the layers its grown trees' leaves
are - a compound or palmate species' leaflets one by one, or its whole leaves where the twig the modeller grew carries
whole compound leaves (`grown.json`'s `leaves`); a grown leaf takes their mean size and proportions. The far
crown's clumps draw the spray card: a simple-leaved species' leaves composed round its spray's stretch of shoot by the
phyllotaxis (`compose_spray`, the leaves' size and the spray's from `tree_leaf_botany.py`), a compound species' whole
leaf (its leaflets along the rachis, or fanned from the petiole), a species whose grown leaves are whole its first leaf.
`build_arrays.py` evens the layers to what draws them (`build/arrays/even`): a species' leaves to one element, their
mean length over width, and a card to the far clumps' box (0.76 by 0.72, `da_shrub_mass.h`), each at its own
proportions - a narrower one centred across the square, a broader one shortened toward the petiole, its relief steeper
by as much as it is squeezed; a leaf that is also the card gets a slice of its own (`<name>_box`). The card's own
coverage goes to the data as `card_cover` (the far mass's leaf area per clump). A leaf's colour is the species' July colour
(`tree_photo_colours.json`) under the season tables.

| species | source | leaves |
| --- | --- | --- |
| pedunculate oak, field elm (`ulm_min`), black alder, walnut, ash | The Grove's twig of the species | 4, 3, 4, 2 + 3 leaflets, 2 + 4 leaflets |
| sycamore, red oak | The Grove's autumn twig of the species, brought to July | 3, 3 |
| silver and downy birch | The Grove's paper birch | 3, 3 |
| aspen | The Grove's quaking aspen | 4 |
| Norway maple | The Grove's Cappadocian maple | 3 |
| small-leaved lime | The Grove's common lime | 3 |
| European elm | The Grove's field elm | 3 |
| white poplar | The Grove's grey poplar | 4 |
| green ash | The Grove's ash leaflets | 2 + 3 leaflets |
| plum | The Grove's bird cherry | 3 |
| hornbeam, black poplar, apple, pear | herbarium scans (Wikimedia Commons; dried: luminance and relief) | 4, 4, 4, 3 |
| white and crack willow, hybrid poplar | photographs and scans (Wikimedia Commons) | 3, 2, 2 |
| rowan, black locust, box elder, horse chestnut | scans (Wikimedia Commons) | 2 + 4, 2 + 3, 2 + 3, 2 + 2 leaflets |
| sour cherry (tree) | the shrub *Prunus cerasus*' own layers | a, b, card (shared) |

`sources.json` in the work folder names every source with its url, licence and author (`ASSET_CREDITS.md`);
`megascans_wanted.md` lists the scans that would replace the stopgaps (another species' twig, a dried leaf, one
photograph). Each species' master set (`pbr/<sid>/<sid>_leaf.png`, `_leaf_n`, `_leaf_rma`, `_leaf_t`: base colour
and coverage, normal, roughness / metal / AO / height, transmission; PNG and KTX2, `TEXTURE_MAPS.md`) is what the
Blender scenes of the grown variants wear.

## Needles

A conifer's needle tuft is a stretch of shoot in its photographed needles (or needle pairs), each at its angle from
the shoot and foreshortened by where round the shoot it stands, the ones behind the shoot under it (`compose_tuft`):
the near tier crosses two such quads about the shoot, the far tiers turn one to the eye, the clusters draw it as a
brush (`SHRUB_LEAF_NEEDLES`). Scots pine: two tufts of The Grove's own pine needles (pairs, 4-7 cm); Norway spruce:
two tufts of The Grove's Pacific silver fir needles on a spruce shoot. A grown conifer's file holds its tufts
(the tree converter's `-tufts`). The bloom shaders draw catkins, cones and fruit procedurally: they need no texture.

## Bark

42 photographed barks (`tools/trees/textures`), one per species and zone: the old lower trunk (`base`), the young bark
of the upper trunk and the limbs (`upper`), the whole stem (`all`), and the dead and burnt trees' (`dead`, `burnt`).
Each is a seamless, delit tile of its own physical size, 11-60 cm a side (the tile's side over the shrubs' 6 cm is the
species' `bark_scale`, 1.8-10; the engine takes 0.25-12):

| texture | side (m) | zone | species | source |
| --- | --- | --- | --- | --- |
| pine_plates | 0.50 | base | Scots pine | ambientCG scan |
| pine_mirror | 0.48 (photographed 0.12) | upper | Scots pine | Commons photograph |
| spruce | 0.25 | all | Norway spruce | Commons photograph |
| birch_white | 0.13 | upper | both birches | The Grove scan |
| birch_base | 0.35 | base | silver birch | The Grove scan |
| birch_downy_base | 0.45 | base | downy birch | The Grove scan |
| aspen_smooth / aspen_base | 0.13 / 0.34 | upper / base | aspen | The Grove scan / Commons photograph |
| poplar_white / poplar_white_base | 0.35 / 0.55 | upper / base | white poplar | The Grove scans |
| poplar_black | 0.55 | all | black poplar | The Grove scan |
| poplar_hybrid | 0.55 | all | hybrid poplar | The Grove scan |
| oak | 0.27 | base | pedunculate oak | Commons photograph |
| red_oak | 0.50 | all | red oak | The Grove scan |
| maple | 0.40 | all | Norway maple | The Grove scan |
| sycamore | 0.50 | all | sycamore | The Grove scan |
| box_elder | 0.25 | all | box elder | Commons photograph |
| lime | 0.50 | all | small-leaved lime | The Grove scan |
| ash_old / ash_green | 0.55 | base | ash / green ash | The Grove scans |
| ash_young | 0.22 | upper | both ashes, pedunculate oak | The Grove scan |
| hornbeam | 0.15 | all | hornbeam | Commons photograph |
| elm_white / elm_field | 0.38 / 0.30 | all | European white elm / field elm | Commons photographs |
| rowan_young / rowan | 0.11 / 0.35 | upper / base | rowan | Commons photograph / The Grove scan |
| alder_young / alder_old | 0.20 / 0.30 | upper / base | black alder | Commons photograph / The Grove scan |
| willow_white / willow_crack | 0.45 | all | white / crack willow | The Grove scan / Poly Haven scan |
| horse_chestnut_young / horse_chestnut | 0.13 / 0.45 | upper / base | horse chestnut | The Grove scans |
| robinia | 0.40 | all | black locust | Commons photograph |
| apple, pear, plum | 0.30, 0.27, 0.12 | all | apple, pear, plum | Commons photographs |
| cherry_tree | 0.40 | all | sour cherry (tree) | Poly Haven scan |
| walnut_young / walnut | 0.14 / 0.23 | upper / base | walnut | Commons photographs |
| deadwood_bark, deadwood_bare | 0.60 | dead | the dead variants (bark, bare upper trunk) | The Grove scans |
| char | 0.50 | burnt | the burnt variants | The Grove scan |

Sources (`bark_table.py`, each texture's crop, scale and grade with the reason it was chosen): The Grove 11's bark scans
(the user's licence; a strip covers a third of the scanned trunk's girth, its diameter in the file name), Poly Haven
and ambientCG scans (CC0, their stated sizes; `bark_fetch.py`) and, for the barks no scan has, Wikimedia Commons
photographs (`bark_commons.py`, each measured on its trunk's width); `sources.json` in the work folder lists every
source with its url, licence and author. A tile is laid at its photographed size but where the photographed stem's
bark is finer than the trunk's that wears it (`laid`): the pine's upper bark comes from a 20 cm upper stem whose
flakes, 1.8 cm, fell under a pixel a few metres off - the zone read as a painted pipe -, while a mature trunk's are 5
to 8 cm; it is laid at four times its size.

`bark_make.py` makes each tile: the crop with the least large-scale blotching in the zone's window, scaled to the
tile's millimetres; the relief from the scan's normals (Poisson integration) or, for a photograph, from its
luminance; the photograph's light taken out (the directional shading the normals explain, the occlusion the relief
explains, the gradients and blotches over a fifth of the tile); the tile made seamless by minimum-error cuts through an
overlap on both axes, which follow the fissures and plate edges; then the maps from the periodic tile (the relief
integrated again, the occlusion by horizons, the roughness, the lichen mask) and the albedo graded toward the
species' photographed bark (`tools/trees/data/tree_photo_colours.json`). Out of it, into the asset source's
`work/trees/textures/bark` (outside the repository):

- `master/<name>.png`, `_n.png`, `_rma.png` at 2048 px and the same as KTX2 (`tools/graphics/ktx2.py`: BC7 sRGB
  colour, BC5 normal, BC7 linear `_rma`) - the material set of `TEXTURE_MAPS.md`, what the tile is in any tool
  (Blender opens it as it is);
- `layer/<name>_d.png`, `_n.png` at 1024 px: the engine's bark layer (`tools/shrubs/textures/README_bark.md`: albedo
  and cavity; normal, gloss and lichen), which `build_arrays.py` appends to the shrubs' bark types;
- `layers.json` (name, species, zone, metres, mean colour) and `measures.json` (what each tile measures).

The bark arrays stay DDS (BC7, every mip): the Direct3D renderers read no KTX2, and the arrays are the same slices
for every renderer. A bark slice is 1024 px: a tree's trunk is seen at arm's length when a player takes cover behind
it; the shrubs' 512 px layers are resampled to it (Lanczos, wrapping).

## The binding (`out/tree_layers.json`)

Written by `build_arrays.py` for `tools/trees/make_trees.py`, per tree species (ids of `tree_colours.json`, the sour
cherry `t_pru_cer`): `leaf_a`, `leaf_b` (the species' leaves are the layers a..b), `card`, `leaflet`, `needles` (-1
none), `bark`, `bark_upper` and their tiles' scales (`bark_scale`, `bark_upper_scale`), `leaf_hull` (the near leaf's
hull over the layers a..b), `leaf_fit` (the leaf square's length and width over the element's, its start behind the
element's base, the layers' mean coverage) and `card_fit` exactly as `make_shrubs.py` writes them, `card_cover` (a
photographed species' card's coverage of its square), `photo` (a photographed species: its squares are its leaves,
whatever their size), the size of layer a and of the card
(`element`, `card_element`), `leaf_kind`; and the trees' layers' `leaf_cover` and `bark_mean` (the formats of
`texture_stats.json`), `bark_types` (index, scale, wearers), `leaf_layer_info` (index, kind, box, hull).
`out/leaf_layers.json` is the leaf arrays' layer list as built (each layer's name, species, kind, box), which
`make_trees.py` resolves the layers' names by.

## Review against photo packs

The leaves: `leaf_review.py` writes `review/<sid>.png` in the work folder: the species' master set on a twig
rendered in Blender (its upper side and its underside) beside the photographs its layers were cut from, at the same
scale (a 10 cm bar on every sheet).

The barks: `tools/trees/textures/bark_review.py render` puts the master set on cylinders of 30 cm (the base bark) and
4 cm (the upper bark) under a low sun and under an overcast sky (Cycles, `bark_review_blender.py`), and `sheets`
lays per species the tile 2 x 2 (its repetition), the same lit by its normal map in a grazing light (what the
engine's maps make of the relief), the two renders, two photographs of the species' trunk scaled to the cylinder's
millimetres and the upper bark's cylinder and tile; under them the tile's and the photographs' bark colour (the
masked trunk's median). The photographs are `bark_commons.py`'s packs, with each trunk's edges and diameter in the
review's table. The sheets go into the work folder's `review/`.

## Cost

The leaf arrays hold 188 layers at 512 px (62.7 MB each, BC7 with mips), the bark arrays 61 at 1024 px - the shrubs'
19 and the trees' 42 (81.3 MB each): 288 MB of video memory for the four.
