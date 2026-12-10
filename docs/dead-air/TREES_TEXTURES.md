# Tree textures (1.6.0)

The upgraded trees wear the procedural shrubs' texture sets: their leaf, needle and bark layers are appended to the
same arrays (`textures/da/shrub_leaf_d|n`, `shrub_bark_d|n`), drawn by the same generators from each species' botany
(`tools/shrubs/textures`, no photographs in the layers), so one binding serves both populations and the shrubs' layers
keep their indices (the trees' start after them). The colours come from the season tables as for the shrubs: a leaf
layer carries luminance, veins, light through, relief, gloss and the underside, a bark layer its albedo, cavity,
relief, gloss and where lichen may settle (the channels of `SHRUBS.md`, *Textures*).

Tools: `make_leaf_textures.py` (the trees' leaves after the shrubs', their sizes and sprays in `tree_leaf_botany.py`),
`make_bark_textures.py` (`TREE_TYPES` after `TYPES`), `build_arrays.py` (the arrays, the hulls, `texture_stats.json`
and `out/tree_layers.json`), `review_trees.py` (the review sheets against photo packs, `out/review_trees/`).

    python tools/shrubs/textures/make_bark_textures.py        all bark types (about 4 min; --only a,b for some)
    python tools/shrubs/textures/make_leaf_textures.py        all leaf layers (about 5 min; --fresh-trees while the
                                                              trees' boxes may still shrink)
    python tools/shrubs/textures/build_arrays.py              the arrays, hulls, stats, tree_layers.json (a layer's
                                                              BC7 slice is cached under its PNG's hash: only changed
                                                              layers are encoded; about 3 min from an empty cache)
    python tools/shrubs/textures/review_trees.py --photos <packs> [--research tree_colours.json]   the review sheets

## Leaves

Per broadleaf species an `a` and a `b` leaf (the second its own outline, veins and blemishes; the white poplar's `b`
its short-shoot leaf), a spray `card` (a stretch of shoot with its leaves by the species' phyllotaxis: two-ranked
elms, hornbeam and lime, opposite maples, spiral birches, poplars and oaks; for the far tiers and the shadows) and,
for a compound leaf, its `leaflet` (the clusters' cells). Drawn at the species' real sizes (`tree_leaf_botany.py`),
each from its morphology (`M_TREES`, `LOBES_TREES`, `COMPOUND_TREES`, `PALMATE` in the generator):

| species | leaf | layers |
| --- | --- | --- |
| silver birch | rhombic-deltoid, long-acuminate, doubly serrate, straight craspedodromous veins, long petiole | a, b, card |
| downy birch | ovate, rounded base, coarsely serrate, downy | a, b, card |
| aspen | nearly round, sinuate-crenate, a strong basal vein pair, long flat petiole | a, b, card |
| pedunculate oak | obovate, five pairs of rounded lobes, eared base, short petiole | a, b, card |
| red oak | four pairs of deep lobes with bristle-tipped teeth | a, b, card |
| hornbeam | ovate, doubly serrate, 10-14 parallel vein pairs, pleated between them | a, b, card |
| Norway maple | palmate, five lobes with long sharp teeth, rounded sinuses, long petiole | a, b, card |
| sycamore | five ovate lobes in narrow sinuses, coarsely crenate-serrate, paler beneath | a, b, card |
| small-leaved lime | heart-shaped, oblique, short-acuminate, finely serrate, glaucous beneath | a, b, card |
| European elm, field elm | oblique base, doubly serrate, 9-17 straight vein pairs | a, b, card |
| black alder | obovate with a notched apex, irregularly doubly serrate, glossy | a, b, card |
| white willow, crack willow | lanceolate; silky-silver beneath / glossy, coarsely glandular-serrate | a, b, card |
| black poplar, hybrid poplar | rhombic-deltoid / deltoid with a truncate base, crenate, flat petiole | a, b, card |
| white poplar | palmately three-to-five-lobed (b: the ovate short-shoot leaf), white-felted beneath | a, b, card |
| apple, pear, plum | ovate crenate-serrate downy / roundish glossy, long petiole / obovate rugose | a, b, card |
| ash, green ash | pinnate, 9-11 / 7-9 lanceolate serrate leaflets | a, b, leaflet, card |
| rowan | pinnate, 13-15 sharply serrate leaflets | a, b, leaflet, card |
| black locust | pinnate, 13-15 entire oval leaflets with a mucro | a, b, leaflet, card |
| box elder | 3-5 coarsely toothed leaflets, the laterals of b lobed | a, b, leaflet, card |
| walnut | pinnate, 7-9 entire elliptic leaflets, the terminal largest | a, b, leaflet, card |
| horse chestnut | palmate, 5-7 obovate leaflets fanning from the petiole (`PALMATE`) | a, b, leaflet, card |
| sour cherry (tree) | the shrub *Prunus cerasus*' own layers (one species, one leaf) | a, b, card (shared) |

The cards of the compound species carry whole compound leaves (pairs on ash, box elder and horse chestnut, alternate
on rowan, black locust and walnut), each turned out from the shoot, with the buds (black locust: its paired thorns).

## Needles

A conifer's needle tuft is a stretch of shoot in its needles drawn from a 3D model and projected as seen some
35-40 degrees off the shoot's side, the shoot's tip toward the viewer (the shrubs' juniper sprig extended): the near
tier crosses two such quads about the shoot (`drNeedle2`), the far tiers turn one to the eye, the clusters draw it as a
brush (`SHRUB_LEAF_NEEDLES`). Each needle is a curved, tapered stroke (`render_stroke`) with its section's normal, its
own self-shade (deeper in the brush and behind the shoot darker).

- **Scots pine** (`pin_syl`, an 11 cm tuft of 4-7 cm needles): pairs in grey-brown sheaths every 1.3-2 mm round the
  shoot by the golden angle, the young needles near the tip forward (24 degrees), the older ones spread (58), each
  gently bowed and twisted so its flat inner face with the white stomatal lines turns to the viewer along stretches
  of it; a: a young shoot's end with its resinous bud cluster, b: an older stretch, the needles spread wider and a few
  gone; card: a branch tip - the leader and the whorl of laterals at its foot over last year's stretch.
- **Norway spruce** (`pic_abi`, a 7 cm twig of 1.4-2.2 cm needles): single four-sided needles on pegs all round the
  orange-brown twig, densest and longest on top, a keel along each, faint stomatal lines on every face; a: needles all
  round, b: a shade shoot's needles parted to the sides; card: a flattened branchlet spray, alternate laterals in one
  plane (the comb's hanging curtains).

The tuft's square is fitted to the element as the juniper's (`leaf_fit` from the needle length and the tuft's stretch
of shoot, `out/tree_layers.json`). The bloom shaders draw catkins, cones and fruit procedurally: they need no texture.

## Bark

42 photographed barks (`tools/trees/textures`), one per species and zone: the old lower trunk (`base`), the young bark
of the upper trunk and the limbs (`upper`), the whole stem (`all`), and the dead and burnt trees' (`dead`, `burnt`).
Each is a seamless, delit tile of its own physical size, 11-60 cm a side (the tile's side over the shrubs' 6 cm is the
species' `bark_scale`, 1.8-10; the engine takes 0.25-12):

| texture | side (m) | zone | species | source |
| --- | --- | --- | --- | --- |
| pine_plates | 0.50 | base | Scots pine | ambientCG scan |
| pine_mirror | 0.12 | upper | Scots pine | Commons photograph |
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
source with its url, licence and author.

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
cherry `t_pru_cer`): `leaf_a`, `leaf_b`, `card`, `leaflet`, `needles` (-1 none), `bark`, `bark_upper` and their tiles'
scales (`bark_scale`, `bark_upper_scale`), `leaf_hull` (the near leaf's hull, as `leaf_hulls.json`), `leaf_fit`
(the leaf square's length and width over the element's, its start behind the element's base, the clusters' layer's
coverage) and `card_fit` exactly as `make_shrubs.py` writes them, the element sizes they were reckoned for (`element`,
`card_element`: the generator's element must have these sizes for the fits to hold), `leaf_kind`; and the trees'
layers' `leaf_cover` and `bark_mean` (the formats of `texture_stats.json`), `bark_types` (index, scale, wearers),
`leaf_layer_info` (index, kind, box, hull).

## Review against photo packs

The leaves: `review_trees.py` writes `out/review_trees/leaves_NN.png`, per species its layers lit as the engine
lights them at their real proportions beside photos of its leaves (needles: shoots). The packs - 16-24 photos per
species and kind from Wikimedia Commons categories (`Category:<taxon> (leaves)`, ...) - stay outside the repository;
`out/review_trees/sources.json` lists every photo's title and url (the sheets themselves are build products).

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
