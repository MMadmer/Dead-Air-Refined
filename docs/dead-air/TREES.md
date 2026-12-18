# Level trees: grown trees (1.7.0)

The trees of the Zone are no longer the stock card models. Every placed tree of a kind the data knows stands where it
stood, its exact stock placement kept - the rotation, the uneven scale, the lean and the root -, but it is a whole tree
of a real ChEZ species grown offline (`meshes/da/trees/<model>.dtgr`): its trunk, limbs, branches and twigs as they
grew, carrying real leaves, needles, flowers, catkins, fruit and cones that follow the species' year day by day. The
species' model nearest the stock tree's height is scaled to it and its trunk bent onto the stock trunk's centre line,
so the lower trunk stands where the stock trunk stood; the tree collides by its own wood. Far out a tree is its own
billboard, its eight views drawn by the engine from the tree itself for the day (no billboard atlas ships). The
pipeline follows the production vegetation tools and the shipped open-world games: whole trees grown in a growth
modeller from photo-scanned bark and leaves (the SpeedTree and The Grove workflow), the light inside the crown baked per
element, foliage tiers by the size of the species' own leaf on the screen (leaf hulls, quads, the quads thinned to a
leaf floor, clusters, blobs, then the billboard), crossfaded by element hash, the wood cut on the CPU by the shaders'
own wire rules and the view's wood and near leaves each on the GPU by its own place, depth and distance (the
GPU-driven culling of the shipped engines), and a skeletal wind on the stock tree's own root oscillator, the same in
the view and in every shadow map. DirectX 11 (R4, FXC SM5), DirectX 12 (R5, DXC SM 6.x) and Vulkan (R6) run the same
code.

Data: `configs/dead_air_x64_trees.ltx` (written by `tools/trees/make_trees.py`, the generated tables in
`TREE_DATA.md`); the grown trees `meshes/da/trees/<model>.dtgr` (written by `tools/trees/grove/build_grown.py`, the
format in `tools/trees/FORMAT.md`); the leaf and bark layers in the shrubs' texture arrays (`tools/shrubs/textures`,
`tools/trees/textures`); the season day `D`: `SEASONS.md`. Sources: `src/Layers/xrRender/da_veg.{h,cpp}` and
`da_veg_internal.h` (the vegetation core both populations share: the frame's buffers, the latch, the culling grid, the
chunk emission, the bend pass, the draws of every pass), `da_trees.{h,cpp}` (the trees' population: the data, the
placements, the templates, the collision, the tiers, the billboards), `da_shrub_gen.{h,cpp}` (`read_grown`,
`fit_grown`, `generate_grown`: the generator, no engine types), `da_trees_bake.{h,cpp}` (the billboards' bake: the
trees' atlas and the stock path's `level_lods`); the same files under `src/Layers/Vulkan/Render` for R6. Shaders
`r3/da_shrub_*` (shared with the shrubs, the wide element layout by the instance's tree flag), `r3/da_tree_cut*` (the
view's GPU cut), `r3/da_shrub_wood_far.*` (the far wood), `r3/da_tree_bake*` (the bake), `r3/da_tree_bb_copy.*` (the
stock cells' copy where the bake cannot run), the stock `lod.vs` and `r3/da_tree_lod.ps` (`lod.ps` writing the foliage
material: the billboards). Hooks: the shrubs' (`r2_loader.cpp`, `r2_R_calculate.cpp`, `r2_R_render.cpp`,
`render_phase_sun.cpp`, `render_phase_sun_old.cpp`, `r2_R_lights.cpp`, `r3_R_rain.cpp`, `da_rt_scene.cpp`). Tools:
`tools/shrubs/preview/shrub_preview --grown` (the template of one grown tree in a species, written as OBJ),
`tools/trees/`.

## The vegetation core

The shrubs (`SHRUBS.md`) and the trees are two populations of one module. They share the frame's instance records (96
bytes: the 3x4 transform, the species row, the flags - dead, tree, the Red Forest's red needles -, the phenology offset,
a young tree's spring lead, the template's first axis, hemi and sun, the scale, the wind at the root now and a frame
back, then a tree's trunk push now and a frame back, its height and climbable top, the template's first aux slot and
its youth), the chunks (64 elements of one draw each), the bend records, one table of 128 species rows (the shrubs'
0..47, the trees' 48..127: 19 profile and 16 season rows each), one latch, one grid walk with the frustum and the
occlusion test, one chunk emission and the same draws in every pass. Each population has its own element, axis and
aux buffers and its own tier rules; the frame lays out every population's view chunks first, then each population's
shadow passes in one run, so the bend pass is one dispatch per run with that population's buffers. A tree's elements
take the wide layout (an axis index of 24 bits, the leaves' directions at twelve bits a coordinate); its chunks of
blobs are rigid (no bend record: the trunk's sway alone). The records are capped at 16384 a frame for both populations; a tree past its billboard distance
needs none.

## Which models are replaced

A stock tree is a multiple-use model under an `FLOD` node of a sector hierarchy, its parts `MT_TREE_ST`/`MT_TREE_PM`
visuals - the trunk (`flora\trunk_wave`), the crown cards (`flora\leaf_wave`). The core's census keys every such FLOD
once a level (the shrubs' content key, `SHRUBS.md`); the shrubs take theirs first (their size policy leaves the
oversize ones), the trees the rest that `[tree_kinds]` names `TREE` or `YOUNG`:

- **TREE**: a standing tree, alive, dead, broken, burnt or anomaly-sculpted. **YOUNG**: an oversize stock bush, grown
  as a young tree of its species. **STOCK** (logs, windfalls, stumps, debris) and any model the data does not name - a
  mod's tree - stay stock. Another compile of a known model is found by its signature in `[tree_families]`. A species
  without a grown model leaves its trees stock (the log's `trees left stock`).
- **The model**: the species' `models` (the `.dtgr` files of its section) nearest the kind's stock tree - its height
  (`h=`, by the logarithm of the ratio) and its crown's form: the share of its height the crown starts at (`cb=`,
  weighed 0.6) and its span over its height (`w=`, by the logarithm of the ratio, weighed 0.3); of models within 0.08
  of the nearest - two seeds of one size - the template's own pick by its kind and tilt bucket. The height is the stock
  model's, lowered where the template's tallest placement would stand over the species' tallest (each placement keeps
  its own scale), and the model is scaled to it within 0.6 .. 1.4 (`kFitScale`). Then `fit_grown` moves the trunk's slices across so it
  follows the stock trunk's centre line (`[tree_trunks]`: each kind's stock trunk as points and radii from the root
  up, read from the stock models; over the line's top a slice moves as that top does): a leaning, crooked or forked
  stock trunk is followed by the grown one. Every other axis moves whole with its leaves, by the shift where its limb
  leaves the trunk (inherited from its parent): moved slice by slice, a limb leaving the trunk low and climbing past a
  bend of the stock line was bent with it.
- **Placement**: the stock FLOD's first part's transform as it is, the element sizes scaled by the cube root of its
  determinant; a model under `min_scale` of its size stays stock.
- **Out of every pass at no cost per frame.** While the trees stand (`r__trees 1`) a replaced tree's FLOD leaves its
  parent hierarchy whole at level load: the views, the cascades, the lights, the rain map, the LOD billboards, the
  GPU-driven registry and the ray tracing scene never meet it. Its parts stay alive: they are the trees' wind roots
  (each tree sways on its stock root's oscillator, `FTreeVisual::wind_state`) and the ray tracing scene's stand-ins
  (`da_veg_replaced_visuals`; `da_veg_stand_in` tells a stand-in's population, species row, template and whether it
  stands dead). `r__trees 0` puts them back live (the registry and the ray tracing scene rebuilt, the temporal history
  reset).
- **The ray tracing stand-ins follow the season** (DirectX 12): a living tree's or bush's alpha-tested stand-in
  instance carries its species' row (`kInstSeason`, the row + 1 in its flags' bits 8..15) and the frame's view the
  vegetation tables' bindless slot, their layout and the snow (`da_veg_rt_tables`). The traced foliage keeps a share
  of its card's texels by a stable hash - the leaves on, not fallen, grown (`rt_veg_leaves`: bare in winter, thin as
  they unfold) - in the species' mean leaf colour now over the card's own mean (`rt_veg_colour`, kept in step with
  `shrub_leaf_colour_mean`), the snow on the tree's tops; a dead one's stand-in stays as it is, the conifers' needles
  all year. A stand-in's trunk occludes the ray traced ambient occlusion from outside only (its front faces,
  `rt_ao.hlsl`): the grown trunk follows the stock trunk's line and its rays would otherwise leave the stand-in through
  its back faces. DirectX 11 has no ray tracing scene and no change.
- **The collision is the grown tree's** (`Trees::collide`, once a level load through `CObjectSpace::Edit`). Every
  triangle of a tree material in the level's collision goes to the stock tree it belongs to - among the trees whose
  boxes hold it, the one on whose stock trunk line it lies, else the nearest -; a replaced tree's triangles leave, and
  its grown wood comes in as prisms along its hull: the trunk down to 3 cm thick and its 16 thickest limbs from 5 cm
  (`make_hull`: chains of rings a few radii apart), of the material and in the sector its stock trunk had. A stock tree
  that stood without collision takes one only for a trunk eight centimetres thick and more, so a sapling grove stays
  open. The climbable top and the trunk's radius (the push a walker gets) come from the hull. The stock models shown
  again (`r__trees 0`) keep the new collision. The AI graph and the cover points keep the stock tree: the grown trunk
  stands on the stock trunk's line.

## Species, communities, youth

A placement's species is its kind's own (`species=`), else one of its community's by share - the kind's
`community=`, the Red Forest's (`red_community`, default `red_forest`) for a red kind, the grass community under the
root (`[tree_grass_community]`), the class's (`[tree_class_community]`) -, a `conifer` kind among the community's
conifers and any other among its broadleaves, of those first whose grown trees reach the kind's height within
`kFitScale` (a tenth either way allowed: an eighteen-metre stock tree of an orchard's community is never a cherry of
thirteen), by the root's hash. At most `kinds_per_level_species` species of one
kind stand on a level (the rest take the kind's most frequent of the same look). A share `dead` of each species
stands dead. A living generic broadleaf kind whose stock trunk is thick for its height (0.6 m and more at breast
height in the game and over 0.045 of its height: the stock giants stand 1.2-3.3 m thick, a birch's trunk rarely
passes a fortieth of its height) takes its community's thick-trunked species instead - the oaks, the poplars, the
willows, the alder: the one of them alone where it holds four fifths of them, else `<community>_thick`
(`tools/trees/make_trees.py thick_pick`).

- **Dead** (`dead`): bare, the twigs grey and weathered, no leaves, flowers or fruit. **The Red Forest**
  (`dead, red`): the pines killed in 1986 keep their dead needles all year in the species' `c_dead` (rust-red), no
  flush, no fall, the snow on them in winter.
- **Youth** `y` (0 a grown tree .. 1 a sapling): 1 for a `YOUNG` kind or a `sapling` kind, else
  `saturate((young_h1 - H) / (young_h1 - young_h0))` of the tree's height H above its root (`[tree_policy]`
  `young_h0 = 4`, `young_h1 = 10` m). It does three things:
  - **Phenological escape**: a young tree's buds break and its leaves grow ahead of the old trees' - up to
    `young_lead` days (`[tree_policy]`, 8), each tree its own 0.6 .. 1 of `young_lead * y` by its hash (no stand
    steps at once). The season table carries the leaf out and the leaf growth `young_lead` days on (season rows 3 w
    and 4 w); a tree's lead blends them in for its spring only - its autumn keeps the old trees' dates.
  - **Marcescence** (`marcescent`, the species' share: a young oak 0.6, red oak 0.5, hornbeam 0.4): a tree keeps
    `marcescent * lerp(0.08, 1, y)` of its leaves withered through the winter - its last to fall by its autumn order
    (on an old tree the inner, lower crown, where that order leaves them) -, from their fall to its next bud break,
    in the dead colour; the far tiers keep the same share.
  - **The juvenile phase**: a tree bears `1 - y` of its flowers, fruit and cones (a sapling none).

## Grown trees and the generator

A grown tree is a file (`tools/trees/FORMAT.md`, version 3): every piece of its wood as a polyline with radii - the
trunk, the limbs, the branches, the twigs and the current shoots, levels 0 to 3 -, every leaf as it grew, dead wood
flagged. `read_grown` checks it (a size its counts do not give, a part out of range: the model is left out with a
log line and its species' trees stand stock), `fit_grown` fits it to the stock tree (above), and `generate_grown`
makes the template; it grows no wood of its own:

- **The crown field from the leaves**: the leaf area per cell of half a metre (256 cells a side at most) as a cover,
  `1 - exp(-area / cell^2)`; the crown is its cells from 0.12 up, their chamfer depth from the nearest empty cell, the
  projections from above and the side. Its islands go (the 6-connected parts under 2 % of the crown's cells, or under
  15 % and more than 1.5 m from the rest). Apical dominance (`apex_cone`, `apex_leader`): the field's top share
  narrowed to a cone from the apex - its radius linear from the crown's own where the cone starts to the leader's at
  the top - and its top metres to the leader's short whorls, for the seasonal order and the light below.
- **The wood**: every axis of the file in order, each following its parent; dead wood (flag 1) grey and weathered,
  no leaves or shoots on it.
- **The leaves** as they grew, each its seasonal order from its place in the crown: the autumn's order by the height
  (the top first) and the shade (`autumn_order`'s two weights; `autumn_inside` 1 the inner leaves first, 0 the outer);
  the leaf-out and the fall orders are then each leaf's quantile by leaf area, so `leaf_out` and `fallen` are the
  shares of the leaves the crown shows out and down. Over the template's leaf cap (below) they go alike from every part of the crown.
- **The flowers, catkins, fruit and cones** on the leafy shoots by the species' bloom keys (`bloom_place`,
  `bloom_share`, `bloom_size`, `fruit_size`, `catkin_*`); a conifer whose keys give no flowers bears cones at its shoot
  tips (`cone_share`, `cone_len` or `cone_size`, `cone_droop`).
- Then the light inside the crown on a grid of about half a metre (64 cells a side at most), the sky each element
  sees past the leaves (`sky_visibility`), the mechanics (each axis's bend and natural frequency under the reference
  wind), the clusters (a metre at most) and the blobs (64 to 512 by the leaf area).
- **Limits**: 2^24 axes and aux slots a template, a bend chain of seven axes, 80 tree species, arclengths in f32,
  16384 records a frame for both populations.

**The pipeline** (`tools/trees/grove`): a recipe per species (`recipes/<species>.json`: its variants - saplings of
3.5 m where the levels hold young trees that small, young, middle and old trees, two seeds of a size -, The Grove's
growth settings and the twigs it wears) grown by The Grove's simulation as raw JSON (its wood and its twig instances
with the twig meshes). The crown base is the recipe's (`crown_base`, a share of the tree's height, reached as the tree
passes 8 m): every year of growth the tree sheds the branches under it as a tree in a stand does (The Grove's low
pruning: a leader of half the trunk's radius and more, or one whose tip stands over its parent's, stays; a branch that
bends down under the line is cut back), so no limb of a grown tree hangs over the ground. `grow.py` grows the variants
on every core, the tallest first, a variant whose raw export was grown from the same input by the same grower left as
it is (its stamp, `<variant>_raw.stamp`: the input, the twig's data, the grower's sources and compiler flags; a raw
export without one is grown again; `--force`, `--only`, `--variants`), in `grove_grow.exe` (`accel/grove_grow.cpp`,
built into `build\trees` by `accel/build_accel.ps1` unless the one there was built from those sources and flags,
`grove_grow.exe.source`): The Grove 11's simulation ported to C++ - every pass of
a year, the planting, the low pruning, the final bend and the twig placement of its geometry nodes, with Python's random
generator drawn in the add-on's order, so a variant grows the same tree every time and the add-on's own tree branch for
branch until the precision of Blender's single-precision vectors parts them (a dozen years in, the same in its
statistics after that) - and the shade of every branch tip, `shade_samples` rays a tip against the twigs' leaf areas,
cast on every core, the rays of 64 tips down the tree together (`accel/grove_shade.h`). Every pass of a year runs on
every core but the tips' turns, which draw from one random sequence in order, and the tree lives in an arena that is
compacted as it grows; the largest grown tree, an alder of 24 m with 221 000 branches, grows in 14 s on 16 threads, a
sycamore of 29 m in 8 s. The twigs stand at rest: the add-on's export carried a frame of its breeze, the game's wind moves them. The
grower reads the add-on as `grove_data.py` dumps it once in headless Blender (`<work>/grove/data`: every property with
its type, those the add operator plants a tree with, the variants' properties as the add-on resolves them, and each
twig's meshes with the objects of its four roles); `grow.py` resolves a variant's properties as the add-on does (the
planting properties, the recipe's preset as the add-on reads a `.seed`, the recipe's and the variant's properties, a
float in single precision) into `<variant>.in`, and `--check-props` holds that resolution to the add-on's for every
variant. `--addon` grows in Blender with the add-on itself (`export_grove.py`, its light pass replaced by
`grove_accel.py`'s calls into the same shade code), the reference, and with `--previews` the views of
`render_views.py`. The converter (`tools/trees/grove/convert`, Go: every variant at once on every core, about a second a tree) writes the `.dtgr` of each as a game-ready model
(`tools/trees/FORMAT.md`, "The converter"): its wood at most 25000 triangles as the engine draws it for a viewer at the
trunk - the trunk first thinned where at breast height it is thicker than the species' diameter for that height (the
recipe's `dbh_ratio`: The Grove's trunk is as thick as its tips make it, and a tree grown alone carries far more than
one in a stand) and the limbs brought to the base diameter laser scans of real trees give them against the trunk (the
recipe's `limb_ratio`: The Grove's limbs come out up to three times too thin), every radius between by its place on a
logarithmic scale, the tips as grown -, then the trunk and its roots, then
the branches by what each shows for its triangles (the foliage it carries, its silhouette), each on a kept one, the
polylines simplified within their radius and a fiftieth of their length, the levels by the base radius, the dead wood
kept from 6 mm -, and its leaves one by one where The Grove grew them: each twig's leaves the size and proportions of
the photographed layers they are drawn with (the species' leaves, a compound species' leaflets, or its whole leaves
where the twig carries whole leaves, `"leaf_layers": "whole"`), grown further by `leaf_scale` where the crown came out
sparser than the photographs, `leaves_per_m` of them a metre of the tree's height (3500, a recipe's own over it), their
area kept by up to 1.6 squared. The twigs that grow on the kept wood give their leaves first, so that a leaf sits
where its twig meets the wood the engine draws (the stats' `leaf_gap`: a few centimetres); the engine draws each leaf
as the species' leaf at every tier (`da_trees.cpp` `leaf_draws`), and its flowers, fruit and catkins come at the
leaves' axils and the shoots' tips at the species' rates (`da_shrub_gen.cpp` `grown_blooms`).
`build_grown.py` converts every species' variants into the asset source's
`gamedata/meshes/da/trees` (a variant whose conversion - the converter, its settings, the raw export's stamp - is the
one its file was made by left as it is, `<variant>_dtgr.stamp`; a file without one is converted again) and lists them in `grown.json` (with each species' leaf layers and size), which
`make_trees.py` writes into each species' `models`. The leaf, needle and bark layers are made from photo scans by
`tools/trees/textures` (`TREES_TEXTURES.md`). Every variant's Blender scene, grown with its bark and leaves, stays in
the asset source (`work/trees/grove/<species>/<variant>.blend`). `python -I tools/trees/build_trees.py [--only a,b]
[--force]` runs the whole way - grow, the leaf layers, the arrays, the conversion, the configs -, every stage on every
core and doing only what changed: the largest variant grows in about 14 s and converts in about one, so a tree whose
species' textures are made is ready in about 15 s at most.

The game's own tree is a Blender scene as well: `tools/trees/grove/dtgr_blend.py` (run inside Blender, headless) reads a
`.dtgr` and writes `<variant>_game.blend` beside the variant's own scene - the `wood` (a tube per axis, the bark tiled in
metres, the lower bark blended into the upper one over the species' bark zone) and the `leaves` (a quad per leaf, laid
so that the layer's photographed blade lands on the element), in materials made of the project's master texture sets
(`work/trees/textures`), linked by path. `--all [<out dir>]` writes every variant of `grown.json`.

## Templates and the disk cache

A template is a kind and a species: every placement of them draws it on its own transform. The level's templates are
made on the task pool, their leaf elements capped by the level's budget (9 million elements shared out on Extreme,
0.85 / 0.7 / 0.5 / 0.35 of it on High / Default / Low / Minimum from the next level load: the templates that ask little
take what they ask - a grown tree its file's leaves and a tenth more -, the large ones share the rest alike, each cap
from 4000 to 640000 in quarter steps of its power of two, a dead species' 16000), packed into the trees' element, axis
and aux buffers and kept on disk. A crown's far parts - its clusters, and from them its blobs and billboards - stand at
the leaf area of the leaves the template holds, so the budget thins a crown alike at every distance; the level's log
says how many templates the budget holds under their leaf area and the least share one keeps (`[trees] the leaf budget
holds ...`). A template's aux, in 32-byte slots from its first: a header (the junction table's slot and length, the
junction records' slot and count), the axes' junction table (a u16 an axis: its record + 1, 0 none) and the junction
records - where a branch of 8 mm and more leaves its parent, the parent's frame at the attach (its axis's point and
tangent, the child's way out across it, the parent's radius, its arclength there, the way out's turn in the parent's
bark, its sky and level byte) and the parent's segment there (its rings' radii and arclengths), two slots a record. A
segment of an axis with a junction flags it in its axis word's top byte (the table names it). On disk:
`$app_data_root$\cache\trees\<kind>_<species>_<hash>_<genver>.bin`, the hash over the species section's text, the
model file, the kind, the variant, the scale, the stock trunk line, the cap, the generator's version (`kGenVer` in
`da_trees.cpp`: raise it when the generator or the layout changes) and the header's size. A torn or stale file is made
again; the files of other versions are removed at the first level load.

## Drawing

Per frame a tree in the view takes its tiers by the size of its species' leaf on the screen (render pixels at the
render height, the upscaler's input): the leaf hulls from `hull_px` up, the quads down to `quad_px`, then the quads
thinned to the leaf floor down to `leaf_px` (a crown's leaves stand at the share that keeps each survivor `leaf_kpx`
pixels, grown to hold the crown's cover: it keeps its leaves' look on to the clusters - the spray cards that stood
there read as fern fronds), the clusters to `clu_px` - and on to the billboard for a tree that has one: it is baked
from them (below) -, the blobs under it, then the billboard from `R` - where a 20 m tree stands `bb_px` render pixels
tall (the atlas's cells are 128 px; a blob tier on to 360 m drew a hundred trees'
trunks and blobs for a few pixels) -, each tier crossfading into the next over the last 15 % of its distance
by the elements' hashes; a bare tree keeps its finer tiers a third longer (its twigs). Under the pixel floor (`kpx`)
the hulls, the clusters and the blobs draw a prefix of their elements, the lit outer ones first, the survivors grown
to keep the area; the flowers and fruit at twice it (a cherry's fruit were tens of thousands of elements a tree).
Every such prefix - the view's and the shadows' - ends softly (`emit_thinned`, `SHRUBS.md`): its last 30 % shrinks
away by rank. With a hard end each leaf at the end of a thinned crown's prefix popped in and out, grown, as the
distance moved it - thousands a second as one walked toward a tree, its crown's inside blinking. **The prefix is
taken from the foliage on now** (`da_veg.cpp`, `Foliage`): the list runs by the light, and so do the season orders
(`autumn_order`: an old tree's lit leaves fall last, a maple's and an oak's first, a pine sheds its inner needles),
so through the leaf fall the first elements of the list were not the crown's mix - grown to stand for the whole
crown they kept it full from afar while it thinned at hand, or bared it early. Every template's leaves, clusters and
blobs have a table of their season orders in bins along the list (`build_on_tables`), an instance's state (its
species' season row with its spring lead, its own days early or late, its marcescent share) gives the count on in
each bin, and a thinned tier - the view's, the shadows', the lights', the billboards' clusters - draws the first of
those. With every leaf out and none down, and for an unthinned tier, the list is taken as it is. The leaves' floor
(`leaf_kpx`) holds the thinned tier's survivors to about 2.2 times their size at its end (at 5 px on Extreme a third
of an oak's leaves stood at 25 m grown to 5 px: big flat confetti floating round a bare crown, its twigs under a
pixel). The crowns' fine detail (`crown`): the leaves' floor past the quads and a leafy crown's wood floors (its
limbs, branches and twigs, cut at multiples of the pixel floor under its leaves) divided by it, never under the pixel
floor and the wire rule; from 2 a leafy crown keeps its twigs and shoots a tier longer, as a bare one does. Measured on
the QA rig at Extreme (Cordon's oak stand, 3 s windows interleaved): the crown detail 0.1-0.35 ms of the GPU and the
longer thinned leaves and clusters (`leaf_px`, `clu_px` halved on Extreme) 0.3-0.45 ms - the thinning had saved next
to nothing and drew a near crown's leaves big and few, its twigs gone, and a poplar's crown in clusters (a grainy dot
pattern) from 30 m on.

| preset | hull_px | quad_px | leaf_px | clu_px | bb_px | kpx | leaf_kpx | shadow_kpx | cascades | crown |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Minimum | 40 | 14 | 4 | 2 | 110 | 3 | 8 | 7 | 2 | 1 |
| Low | 32 | 11 | 3 | 1.5 | 100 | 2.5 | 6.6 | 8 | 3 | 1.5 |
| Default | 24 | 8 | 2 | 0.8 | 90 | 2 | 5.5 | 9 | 3 | 2 |
| High | 20 | 7 | 1.33 | 0.53 | 80 | 1.75 | 4.4 | 10.5 | 3 | 3 |
| Extreme | 16 | 6 | 0.75 | 0.3 | 72 | 1.5 | 3.4 | 12 | 3 | 4 |

The crowns' density from tier to tier (1.6.2, `tools/qa/water/tree_density.lua`: the camera still, `r__trees_lod_scale`
walking the tiers' distances, so each crown runs its tiers through at one size on the screen; the share of the sky a
box over the crown covers, by colour against the sky): the Cordon village's poplars and birches hold 0.79-0.84 from
the hulls to the blobs, within 0.03. Seen from 35 m up over the meadow, the groves at 150-300 m keep their cover into
their billboards within 0.02-0.05 at the switch's own size (a billboard drawn three or four times its 128-pixel cell -
`r__trees_lod_scale` 0.1-0.2 over a near crown - shows its cell's solid inside and reads a fifth denser: not a sight
of the game). The leaves of two or three render pixels were the mid distance's squares (a poplar's at 20-40 m: its
own leaves, over the floor, by the quads; an upscaler's input at DLSS Balanced makes them twice that on the screen,
its sharpening crisper): their cut-out is hashed now under a temporal resolve (SHRUBS.md, the near tier's leaves), the
same cover, soft. A lower leaf floor changed nothing there (they stand over it) for +0.2 ms.

- **The wood's cut** (`WoodCut`, `da_veg_internal.h`): the template's wood sets ordered by their radius falling, a
  table of their radii at every 32nd - the wood's three groups (levels 0-1, 2, 3 and on) axis by axis by an axis's
  thickest mean radius (the vertex shader shares a joint's ring with the next segment beside it). The shaders' wire
  rules by the radius alone
  (a tree's segment under a quarter of the pixel at its own depth, or of the texel, stands nowhere; over it it grows to
  half a pixel, its pixels kept at the ratio - by the hash the CPU could not split a crown's thin twigs off its thick
  ones), so a view or a cascade draws the prefix over its floor - a quarter of its pixel at the tree's nearest depth,
  or of its texel, over the tree's scale -: every element the shaders would stand and a few more, none they throw away
  (sub-pixel wood was most of the trees' cost: its vertices ran to be culled); and a split of the prefix by radius gives
  each part the sides its silhouette needs (by the table's shares of the whole set: read against the prefix's count
  the splits fell short). Where a leafy crown's groups are cut at multiples of the floor (under its leaves) the
  prefix ends softly (`wood_runs`, `da_veg_internal.h`): the axes whose key passes the cut by half again stand whole,
  the ones down to it shrink away by their key read off the table, in runs of their own - with a hard end whole
  limbs a pixel wide blinked in and out at it, a 32nd of the group at once (the table's step).
- **The GPU cut** (`r3/da_tree_cut.cs`, `da_tree_cut_args.cs`; `da_veg.cpp` `cut`): the view's wood and near leaves (a crown thinned alike for its hulls and its quads) go past the CPU's prefixes to the GPU
  as candidate chunks, each with its route - its class, the four draws it may take, its parameters. After the frame's
  bends one lane an element decides alone: out of the view by its own bent and swayed place and reach (a near crown
  above the screen ran the vertex shaders for nothing: the per-vertex test held the wind's reach of a shrub, 0.9 of the
  height); under the wire rule at its own depth; the wood's sides by its own radius on the screen at its own depth - the
  trunk and the limbs (levels 0-1, the cut's `ccTrunk`) 32 from 26 px, 16 from 6.6, 8 under it, the branches (level 2)
  eight at the most, the twigs and the shoots five -; the far wood under one and a half, or where the bark's tile is
  under four pixels); a
  leaf's tier by its own distance (the hulls', the quads' and the far quad's windows of the hashes by its own distance,
  the clusters' share the tree's); and joins its draw's list, a word an element (the chunk, its element, its crossfade's
  shrink) past the chunk records in the chunk buffer (a vertex shader has no resource slot to spare). A group counts its
  draws in shared memory, one atomic a draw a group; the lists' instances of 64 go to indirect draws (`da_tree_cut_args.cs`
  marks their tails). The tree's own choice drew a near crown's far side at its near side's detail: the two trees at
  the user's fork took 3 ms of the GPU's frame, 0.2 ms after. `r__trees_cut 0` (QA) draws the CPU's cut alone. The
  clusters and the blobs go through it too (`ccMass`: one draw, the thinned set's runs - `thinned_runs` - as candidates).
  Its room (`da_veg_internal.h`): 131072 candidate chunks and up to 2^24 element words a frame (on Vulkan the
  chunk buffer starts with 2^22 and grows to what a frame asked for and a quarter more, `cut_reserve`: the frame that
  outgrew it draws its excess as the CPU cut it, the next has the room), the view's three phases
  together (the near trees, the far trees, the shrubs; the cascades draw without the cut); what finds no room is drawn as the CPU cut it, every element of its chunk - the grown crowns overflowed a
  quarter of that room by 6.8 million elements a frame and took 9 ms of the GPU's frame more.
- **The shrubs' phase** (1.6.3): the cut's third phase is the shrubs' view (SHRUBS.md, "The GPU cut"), after both of
  the trees' phases, against the pyramid with every tree drawn in.
- **Occlusion** (1.6.2): the cut runs in the G-buffer stage (`da_veg_render_gbuffer`, not with the bends), in two
  phases. The trees nearer than `kCutNearPhase` (40 m) first, each element also against the depth pyramid of what is
  drawn so far (`da_hzb.cpp`, `r3/da_hzb.h`: the opaque world, the LODs and the first-person view - the test of the
  grass's generation, GRASS.md "Occlusion"), drawn with every chunk the CPU chose; then the pyramid again with them in it
  and the far trees against it: behind a wall, a hill or the first rows of a stand an element joins no list (its
  bounding sphere's nearest depth past the farthest one over its rectangle). The phases keep lists, counts and draw
  arguments of their own (`da_tree_cut1`: the phase's first count). The grass's own pyramid after them holds the trees
  and the shrubs too. `r__trees_occlusion 0` (QA) culls by the frustum and the wire rule alone. Measured at the eye in
  the Cordon village (`trees` save, four headings, Extreme, DX11 1080p; `tools/qa/water/tree_hiz.lua`): the cut's
  elements drawn 1465 k -> 1115 k, facing the houses 272 k -> 98 k and the trees' GPU 2.24 -> 1.61 ms; where the near
  trees fill the view and nothing stands before them, the same (the two pyramids and the second cut some 0.05-0.1 ms).

- **The wood**: tubes between the axes' points, their sides by the thickest segment's silhouette at the distance (half
  a pixel of error: `n = ceil(pi / acos(1 - 0.5 p / r))`), each joint's ring shared by the two segments beside it; a
  segment in view or culled, under the wire rule or not, as one (the wire rule by its radius: a limb thins from its tip,
  whole); the normals through the transform's cofactors (the stock scale is uneven). A limb or a branch near its parent
  wears the parent's bark toward the parent's surface - per pixel, from the child's place against the junction's frame
  (interpolated, the turn and the weight went wrong across the child's first segment, which crosses the parent's
  surface far along it): the turn round the parent from the child's way out, the parent's arclength and its segment's
  counts of tiles stepping along it as its tube's do, the weight 1 on the parent's surface to 0 a blend's length out
  (80 % of the child's radius, 1.2 .. 25 cm) and nothing past the junction's reach - and the parent's sky, level and
  zone (per vertex, over a wider blend), and only as far as the parent's mapping lies on the child as the child's own
  does (the singular values of the one's screen derivatives over the other's: past a stretch of 1.6 it fades out by
  2.5 - a co-dominant leader running off along its parent drew the parent's turn along it in streaks); the two barks
  met by their heights about the weight (one bark's ridges over the other's fissures, not cross-faded). A thin dead
  stub's bark at half its value, easing back by 4 cm across by its true radius - the same at every distance - (its
  tile shrunk to a thin twig's girth reads its mean, without its fissures' shade a pale dowel; a dead limb keeps its
  own). The bark: the
  species' layer without its tile's repeat (hex tiling: the plane of tiles cut into equilateral
  triangles a tile on a side, one side along the turn - a whole number of them round the stem -, each corner reading
  the tile at its own offset, half of them mirrored round the stem and each at its own scale (0.9 .. 1.1 each way) and
  turn (3.5 degrees at the most) about its corner, its relief's turn with it (mirrored only, a pine's plates and a black
  poplar's forks came back twice a metre, flipped; the grain's up and down kept), the three blended by their weights lifted a
  little by the bark's height), its upper
  layer (`bark_tex_upper`) over its zone (`bark_zone`: two shares of the tree's height above the ground at the trunk
  with `bark_zone_mode = share` - a young tree's rough foot as low as its height asks; two heights above it in metres
  with `height` - the ground the mean of the level's round the trunk, a tree on a slope or sunk into it by the level
  stands its root a metre and more under its foot -, or two radii with `age`) at its own tile size
  (`bark_scale_upper`), taking over in patches: the zone's
  height share shifted by the boundary's run (a noise of the rest position stretched along the stem, at the species'
  tile - an aspen's tongues a hand wide, a pine's a forearm: at one size for all a thin aspen's foot rose in a rounded
  sock -, three times as tall: at seven a pine's ran down its trunk as a ruler-straight stripe -: tongues of the lower
  bark up and of the upper down, most in the zone's middle, none at its ends), against
  each place's own level
  (the lower bark's height - its fissures fill first, its plates stand longest; its ridges first with
  `bark_zone_order = ridges`, the fissures left as dark lenses, a place's level then more by the lenses than by the
  height: by the height alike the last of a poplar's foot stood as thin ink-black lines in the white - and lenses of a
  few centimetres three times as tall: a
  birch's dark lenses left in the white, a pine's grey plates as islands in the orange), the threshold eased over what
  a pixel spans of it (the lower bark's relief over the tiles a pixel covers, the lenses over its metres: a hard edge
  sparkled and crawled in a spray of single pixels from a few metres off; far off the two barks blend by the zone's
  share); the slow swell of
  the bark's value and the lichen's blotches by noises of the rest position too (one over every seam); the wood under
  the species'
  `twig_r` in the young twig's skin (a birch's twigs dark under its white limbs); dead wood as its layers paint it
  (nothing bleaches it: a dead tree wears its own weathered layers, a living one's dead stretch its bark). The barks
  are photographed tiles graded to their species' photographs (`TREES_TEXTURES.md`): the trees set no tint or contrast
  of their own. The crown's tint (`shrub_crown_light`: its leaves' chroma in its shade)
  on a tree's old wood a third of the shrubs' (a big spruce's trunk inside its crown took its needles' green into its
  bark, an olive-brown felt; the light round a trunk is the stand's gaps' and the ground's as much as the crown's).
- **The far wood** (`r3/da_shrub_wood_far.ps`, `da_shrub_wood_far.vs`):
  the bark as its mean worked out per vertex - its tile's last mip in the species' tint, the cavity's, the lichen's and
  the algae's means, the snow, the crown's light - and a zoned tree's two barks both, their hem the pixel shader's: the
  zone's share at the vertex shifted by the near bark's own boundary run (`shrub_zone_run`, the same noises of the same
  rest position: the tongues where the near bark has them - by the vertex alone a white poplar's dark foot was a smooth
  gradient between two rings at 25 m); seven interpolants for the near wood's seventeen to twenty (a far tree's wood paid
  the near bark's attributes for a bark under a pixel). Where
  the bark's tile is under four pixels or the wood under one and a half across (the GPU cut's, per element; the CPU's cut
  a whole tree by its nearest depth); the near bark there blends its two barks by the same run, its lenses under a pixel.
- **The wood by group**: the trunk and the limbs at every distance to `R` (32, 16 or 8 sides), the branches (eight at
  the most) past one and a half cluster distances, a leafy crown's twigs and shoots (five) past the quads (a bare
  tree's a tier later); every group's prefix over the floor - a leafy crown's branches at twice it among its leaves and
  four times under its clusters (eased over their band: under the foliage only the thick ones show), its twigs at two
  and a half, its limbs at up to twice; a bare crown's at the wire rule's own.
- **The foliage**: the leaves' hulls, their quads (a lobed or compound leaf's cut quads, a spray's leaves, a needle
  sprig's crossed quads near), the quads thinned to the leaf floor (a spray's far quad its whole spray), the blooms,
  the clusters, the blobs; each tier dissolving into the next, the whole tree into its billboard over the last 15 %
  before `R`.
- **The billboards**: past `R` a tree is its stock FLOD's two facets nearest the view, blended as the stock billboards
  are (shifted half a radius toward the eye, the alpha by the band and the far plane's last 12 %), drawn with the stock
  `lod` shaders and states on the module's atlas pair (below), `lod.ps` writing the near tiers' foliage material
  (`da_tree_lod.ps`), near to far after the trees' G-buffer draws. A tree standing dead among its template's living
  trees takes its template's second cell set, baked in the dead look (with no room left for it in the atlas it keeps its
  blobs out to the far plane); a template whose every tree stands dead bakes the dead look into its own cells.
- **The order**: the trees, their billboards and the shrubs draw into the G-buffer before the grass, the trees before the
  shrubs (`r2_R_render.cpp`, `da_veg_render_gbuffer`): their trunks and crowns hide the grass and the bushes behind them
  from their pixel shaders, as the stock trees drawn with the level did (drawn after them, the trees cost the grass and
  the shrubs half a millisecond more).
- **Shadows**: every wood's prefix over the texel's floor. The near cascade: the trunk and the limbs by the sides
  their outline needs there, up to 16 (a five-sided caster's flats shadowed the view's rounded surface: a dark band down
  a trunk), the thinner wood five-sided, the branches (a leafy
  crown's at three times the floor: inside it the leaves' shadow covers the thin ones) - a bare crown's twigs and shoots
  too, its shadow's lace -, the leaves within 22 m (and the view's leaf tiers) thinned to
  `shadow_kpx` texels, the clusters past them, crossfading over the outer half of those 22 m (over the stock band's
  3 m a tree's shadow on the ground at one's feet turned from blots to leaves at once as one walked toward it); no
  caster switches by the camera's distance near the eye (the twigs at the hulls' end and the cards at the quads'
  stepped the shadows round the player as one walked). The seams between the cascades are bands, not lines
  (`MODDING.md`, `r__sun_cascade_blend`): each map holds its own casters. The middle one: the
  trunk and the thick limbs at eight sides, a bare crown's branches and the clusters, their leaves gathered into round clumps three texels across where a leaf is
  under three (`da_shrub_mass.h` `shrub_mass_dapple`: the near cascade's leaves cast a dapple, a solid blot stepped at
  the seam). A cluster's or a blob's quad whose leaf cells stand three texels and more casts round clumps (`shrub_mass_dapple`,
  a clump a cell, Beer-Lambert's cover of the part; `da_shrub_cluster_shadow.ps`, 1.6.3): a part casts from past the near
  leaves - a crown over 22 m away whose shadow falls into the near map, or into a farther map -, high over what it shades,
  where its sunflecks are the sun's pinhole images and its leaves' outlines lie inside a penumbra of some nine centimetres
  a ten metres of height. Their textured outlines, every cell turned its own way, and the twigs were most of the trees'
  shadow maps: seven million texels a frame in the near map (Cordon village, the white poplar's heading: the sun 5.63 ->
  4.68 ms; Ghost of Tsushima casts its far trees from cheap shadow proxies of their own, the `*_ll_shadow` alpha maps
  beside their imposters). The shader takes the part's constants from its vertex shader (the rim's phases as unit
  complex numbers, the clumps' chance, the needle bristles), drops a texel past the outline's widest reach before any
  work (a fifth of the quad), skips the outline inside its least, and takes the rim's waves as powers of the texel's
  direction and its ramps from the quad's derivatives - an arc tangent, three sines and two derivative pairs a texel
  were most of its cost: 0.2-0.3 ms less a heading. The far one: the trunk and the thick limbs at five sides and the
  blobs. The rain map: the crowns' blobs (a dead tree shelters little). The shadowed local lights within 40 m: the trunk
  and the limbs at eight sides (a leafy crown's thick ones alone), a bare crown's branches, a leafy crown's clusters.
  The clusters a shadow pass draws
  past the pixel floor are thinned - the middle cascade's to two fifths, the near one's (a far crown's past the leaves'
  22 m) and the lights' to two thirds, the far cascade's blobs to a half -, their cover made up (below): a crown's clusters stood ten deep along the sun,
  each of the middle map's texels shaded as often; the share of the leaves on is the vertex shader's there (the same
  over the quad, the shadow pixel shader ran it every texel).
- **The parts' thinning**: past the pixel floor a chunk keeps a prefix of its clusters or blobs - they go by importance,
  the outer, lit ones first - at the share its flags' low six bits carry (`thin_flags`, `1 - k/63`), and the vertex
  shader makes the survivors' cover up (`da_shrub_cluster_vs.h`: `1 - (1 - c)^(1 / share)`, Beer-Lambert over the
  stacked layers: the light through the crown keeps its share). The view's by their size on the screen (a cluster all
  from 12 px, three fifths at 4 px and under; a blob from 18 and 6 px: a far crown's parts stood three and four deep,
  every pixel shaded as often), the shadows' by the pass (above). The mass pixel shader leaves a pixel out of its part's
  ragged outline - the quad's corners, a fifth of it - before any leaf is worked out (`shrub_mass_at`); its cells' hash
  is an integer one (the sine hash took a quarter-rate sine a call).
- **Wind**: the trunk sways on its stock root's oscillator (the root's state, frequency factor, gust and deviation,
  the frame's wave and wind: `da_tree_bend_ex` on the CPU, the downwind push per metre of height now and a frame back
  in the record): `d = push h saturate(h / H)`, capped by a tanh at `da_trunk_bend_share` of the height (0.27 of it up
  to 6 m tall, 0.18 from 20 m: the top's asymptote about 16 and 10 degrees; at half the height every tree leaned 30 in a
  storm, 1.6.2), the length kept by the drop; the stock trees, their impostors and the rain map take the same; while
  the player may be in the tree (the camera within 4-8 m of the trunk and 2.2-3 m up over its root) the climbable wood
  (the collision hull's, up to its top) moves a few centimetres at most (3 cm times 1 + 4 wind^2) up to its top and the
  rest on from there - held always, a tree climbable most of its height stood still in a gale; the tree motors as the
  stock trees'; the limbs, branches and twigs bend on top through their chain - each by its soft limit of
  0.6 rad times the sine between it and the wind and never past the wind's heading, the chain's turns adding up to
  `SHRUB_CHAIN_TURN` (0.6 rad) at most (1.6.2: an axis turned its full 50 degrees whatever its heading, six levels of
  them on top of one another). The same in the view, every
  shadow map and the motion vectors - their wind a frame back only within 15 m of view depth (`SHRUB_MV_NEAR`: past it
  a leaf's or a twig's sway is under a tenth of a pixel a frame, and the second bend and flutter were a third of the
  vertex shaders' work), the camera's everywhere.
- **Seasons**: the species' rows of the shared tables (`SHRUBS.md`), the young trees' spring lead, marcescence, the
  juvenile phase, the Red Forest's needles, the dead trees, the snow on the wood and the leaves still on. The spring
  lead: the table carries the leaf out, the growth and the fallen share `young_lead` days on while that day has more
  leaves on than today (rows 3 w, 4 w, 5 w), and a young tree blends its whole season state toward them by its lead
  (`shrub_seas_lead`; the data keeps `leaf_out` at 1 through the winter, so the lead moves the state, not each
  leaf's rank). The ray tracing stand-ins (above) follow the same rows.

## SpeedTree models

A species names its SpeedTree models apart from its grown ones: `st_models = <name>.st9, ...` (`meshes\da\trees\
<name>.st9`, the format in `tools/trees/FORMAT.md`, read by `da_st9::read`) and `st_replaces = <grown model>, ...`, the
grown models they stand for, beside `models`, which names grown trees alone (a `.st9` name there is logged as an unknown
model and skipped). The Vulkan renderer resolves a species' models at their first use on a level: when every model of
`st_models` reads, the grown models of `st_replaces` are left out; when one is missing or refused, the species keeps
all its grown models beside the SpeedTree models that read, and the log says so once. The DirectX renderers read
`models` alone. A model is read at its first use: its height, the height its crown starts at and its crown's width are its measures
when a stock kind's tree picks among the species' models, as a grown tree's are. A file that cannot be read is
refused with its reason (`! [trees] st9 <name> refused: <reason>`) and its trees stay stock.

**A mesh tree.** A template that wears a SpeedTree model holds no elements: it is the model's box, height and crown at
its fit to the kind (the kind's height over the model's, within `kFitScale`) and its collision. Every template of
one model and species shares one mesh on the GPU, built on the task pool at the level's load (`TreePopulation::
build_meshes`): the vertices of every level, wood and foliage apart, in the model's metres - the fit goes into the
tree's record (its scale times the fit), never into the vertices. A vertex (36 bytes, `pack_vertex`): the position,
the wood's offset to its place at the next level (half floats), the occlusion, the flags (the file's binormal mirrored, the
bone's order off the trunk, its radius), the normal and the texture's side (octahedral), the texture's coordinates (the
wood's in the model's metres: the median scale of the finest level's triangles), and the wood's limb (weight, phase,
sway axis, length) or the leaf's record. The wood is the file's levels; the foliage is one run of the finest level's
leaves for every level, in the order of their rank (`tools/trees/FORMAT.md`), so a level's leaves are a prefix of its
indices. A leaf's record (32 bytes): its anchor, its limb, its orders in the year (when it comes out and when it falls,
from its height in the crown and its occlusion with the species' `autumn_order`, as `generate_grown` gives a grown leaf
its own, its own share from its identity), its light, its length - its farthest vertex from the anchor - and its width
over its length, its middle off its anchor, and its identity (a hash of its anchor apart from its rank: its season's
share, its layer, its mirror, its flutter and its fade are its own on every level and in every pass). The leaf's width
on the screen, which the leaf's pixel shader reads as a grown leaf's, follows from its length with its level's scale,
the fit and the growth. The indices are 32-bit, from a run's first vertex. The triangles are let go once on the GPU.
The log says per model `* [trees] st9 <name> (<species>): L levels (wood triangles / leaves drawn, their scale: a / k
xs, ...), N vertices, n leaves, n bones, n KB; read in r ms, its mesh built in b ms` (the card levels marked `cards`)
and the meshes' sum.

**Levels.** A tree's level is chosen on the CPU every frame by its height on the render (render pixels): the finest
from the preset's `kStPx` on (Minimum 950, Low 820, Default 700, High 600, Extreme 520, over `r__trees_lod_scale`),
each next from 0.45 of the one before, the last on to the trees' far distance. Over the last quarter of a level's
distances the level morphs into the next: the wood's vertices run to their next level's places (the Modeler's own
smooth change of detail), the foliage to the next level's leaves and scale. A model is made with up to five levels; the
last is thinned for the far cascade and the rain map. Every level is unmorphed in the shadows: sun cascade c takes
the view's level there plus 1 + c (at most the last), the farthest cascade the last; the shadowed lights one level
coarser than the view's; the rain map the last level's foliage. A tree goes into one list a frame per pass, mesh,
level, mirror, whether it stands bare and, in the view, whether it fades into its billboard; a list is one instanced
draw. No leaf budget, chunks or bends apply to a mesh tree.

**The foliage's ladder.** The foliage's levels are the engine's, the scheme open-world games use for trees: near, the
single leaves on their twigs; far, few large branch cards. Level `e` draws the first leaves by their rank, each grown
about its middle by `kStLeafScale` (1, 2.4, 4, 6.5, 10.5, then 1.6 times the one before) and the level keeping
`min(1, c / scale^2)` of them, so the foliage's area stays: `c` is 1 on a leaf level and, from level
`r__trees_st_card` (1) on, the species' leaf cover over its card's (`leaf_fit`'s fourth value over `card_cover`),
where a kept leaf is the species' branch card (the third layer of `leaf_tex`) on a quad of the card's proportions
(`card_fit`, its width over its length) and the leaf's area times the scale squared. Level 1's scale makes an oak's
card the size its picture was taken at - half a metre of a branch, its leaves life-sized -, so the crown's grain gets
finer where the single leaves end, never coarser. A card is lit as the crown (`da_shrub_leaf_ps.h`: the crown's
normal is 0.85 of its shading normal, a leaf's a third to a half): a spray of leaves turned every way has no facing
of its own, and cards lit by theirs read as a mosaic of flat squares. A species without a card keeps its leaves on
those levels and `c` 1. The preset's column `st_leaves` (Minimum 0.5, Low 0.6, Default 0.75, High 0.9, Extreme 1) is the share of a
level's leaves it draws, their scale divided by its square root; it is a count at the draw (`Mesh::leaf_levels`), and a
preset's change builds nothing again. Toward the next level a leaf the next level drops shrinks into its middle and a
kept one grows to the next scale (`s^2 = s1^2 - (s1^2 - s0^2) * (1 - m)^2`); toward the first card level each leaf
turns into its card when the morph passes its own hash. Every pass scales the leaves alike (the view, the far leaves,
the shadows, the rain map, the bake), so a tree's shadow is its foliage's shape. The statistics count the triangles a
level really draws.

**Billboard.** A mesh template takes its cell sets in the atlas as a grown one (its living look and its dead look), and
the bake draws them from its mesh: its billboard level - the coarsest that still has every limb, the last but one of
three levels and more, else the last - under the mesh's own vertex shaders and the bake's pixel shaders
(`da_tree_bake_wood.ps`, `da_tree_bake_leaf.ps`), unmorphed, without wind, at the set's look (youth, hemisphere light,
dead, red needles, season). The season's jump, the stale sets and the progressive bake treat them as a grown
template's. Past the billboard distance a mesh tree is its billboard and its mesh is not drawn; over the band the grown
trees dissolve in (`kBand`) its billboard's alpha rises while the mesh leaves: each leaf by its own hash against the
tree's fade, shrinking into its anchor (its motion vector exact), the wood under the far bark's dither. The fade
travels in the item's second word with the morph (16 bits each). A tree that is its billboard in the view keeps
casting from its last level inside the cascades' reach. A template the atlas had no room for (or a bake without its
shaders) keeps its last level out to the far distance.

**Far leaves.** From level `r__trees_st_far` on (default 2, 0..8) the foliage takes `da_tree_mesh_leaf_far.vs` (and
`da_tree_mesh_leaf_far_shadow.vs` in the shadows, so the shadow moves with the view): no flutter, the leaf moves with
its limb and the trunk alone, its motion vector by that sway. The leaf's look is kept whole: every output of it reaches
the pixel shader below 3 pixels too (the fold and the gloss by the leaf's width, the colour, the crown's normal, the
snow).

**The view's cut.** With `r__trees_cut` the view's runs go through `r3\da_tree_mesh_cut.cs` (`da_veg.cpp`
`mesh_cut`): a group a run, a lane a tree, out of the view by its model's bounding sphere (with a margin for the sway)
or behind the depth pyramid (`r__trees_occlusion`) it leaves the run; the survivors are packed and each run's two
draws (wood, foliage) are indirect with their counts. The cut is one dispatch over every run of the view against the
vegetation stage's depth pyramid (`da_hzb_build_stage`, built once a frame), and the G-buffer pass resumes once after it.

**Shading.** The vertex shaders `r3\da_tree_mesh_*.vs` (`da_tree_mesh_vs.h`) fill the grown trees' pixel shaders'
inputs. The wood (`da_tree_mesh_wood.vs` under `da_shrub_wood_solid.ps` at the finest level, `da_tree_mesh_wood_far.vs`
under `da_shrub_wood_far.ps` past it and over the billboard's band) wears the species' bark by the file's coordinates over the species' tile, its
upper bark by the height as a grown trunk's, its young twig's skin by its bone's radius, no junction; its front faces
are the outside (a mirrored placement turns the cull). The foliage (`da_tree_mesh_leaf.vs` under `da_shrub_leaf.ps`,
two-sided) is a grown leaf in all but its shape: its texture layer and mirror by its identity, read at `(u, 1 - v)`, its
season by its orders (`shrub_leaf_fate_of`, `shrub_leaf_grow` and `shrub_leaf_look`, shared with the grown leaves),
growing about its anchor, a leaf not out or fallen collapsed into it, a withered leaf's colour, a dead tree bare.

**Wind.** The game's wind, the grown trees' oscillators: the trunk's sway (`shrub_tree_sway`) and each limb's from the
bones - across its horizontal axis with the trunk's push and on its own phase, a smaller nod, by its weight and length.
A leaf moves with its anchor's limb and flutters about its anchor by the species' `flutter`, more toward its tip. The
same in every pass but the rain map; the previous frame's position for the motion vectors.

**Passes.** The G-buffer (`da_veg` gbuffer, `render_meshes` pass 0), the sun's cascades (`render_cascade`), the rain
map (`render_rain`) and the shadowed local lights (`lights_prepare`'s `light_begin` / `light_end` / `lights_upload`,
`render_light`'s `render_light_meshes`). The ray-traced stand-ins stay the stock models'. `r__gpu_log`'s `trees` holds
the mesh draws.

**Collision.** The file's collision objects when it has any (each a chain of two rings, the lowest first); else its
bones: the trunk's chain (the thickest child at every fork) and its thickest limbs by volume, held to the grown hull's
radii and count. The climbable top and the trunk's radius come from it as from a grown tree's hull.

## The billboards

No billboard atlas ships: the engine draws every far picture of the vegetation itself, for the season's day, and
`level_lods` wears no season look (`da_trees_bake.cpp`). Two atlases:

- **The trees' atlas pair**, made per level by the population: `$user$da_tree_bb` (albedo and alpha) and
  `$user$da_tree_bb_nm` (the normal in rgb, the hemisphere light in alpha: what the stock `lod.ps` reads from
  `level_lods` and `level_lods_nm`), A8R8G8B8, 4096 wide, a cell set's eight views in one row of 128-pixel cells, each
  facet's uv inset by a gutter of a sixteenth of the cell (8 pixels) that holds the tree beyond the facet's edges, a
  chain of levels down to a cell's texel (8). Each facet's uv is mapped from its own stock cell onto its set's. The cell
  sets: every template's own, then a second set in the dead look for each template some of whose trees stand dead
  among living ones (the Red Forest's red pines keep their needles: not dead); 64-pixel cells for every row when they do
  not fit 4096 lines; past the room a template keeps its blobs out to the far plane, and the dead looks are the first
  to go. Beside the pair the bake's foliage atlas `$user$da_tree_bb_mtl` (R8G8, half their size, its levels theirs from
  the second down): the share of a texel's covered samples that are leaves, and their translucency.
- **The stock path's `level_lods`**: a copy of the level's atlas whose vegetation cells are drawn again (below).

**A template's views.** Eight orthographic views, each along its facet's normal from the facet's near side, framing the
facet's quad in the template's model space (its corners on their texels by a least-squares affine map, the gutter round
them), the template drawn on itself as the G-buffer draws it at the switch distance `R`: its trunk and limbs on eight
sides (the prefix over the floor at `R`), the clusters the pixel floor keeps there (the preset's `kpx`), unthinned - the view's
clusters run on to `R` and dissolve into the billboard, so it shows what they show (baked from the blobs, a poplar's
billboard stood as rows of flat daubs with the sky between them) -, the wood's sizes on the screen and its wire rule a
runtime pixel's at `R`, the clusters' pixels sixteen times finer (`kBakeLeafZoom`: their leaves resolved into cells -
a part of a few pixels is its mean blot, a disc as wide as the root of its cover, and a thin crown's discs stood
apart as dots and dashes - and clipped against the dither, the bake's samples averaging both into the crown's true
cover); the day's species tables, the snow on the
branches, the Red Forest's needles and the dead look (bare: the twigs, the dead bark rule, the snow - every tree of
the template dead, or its second set), its trees' mean youth (the spring lead, marcescence), no wind. The far tiers'
own pixel shaders run whole (`da_tree_bake_mass.ps` and `da_tree_bake_wood.ps` include `da_shrub_cluster.ps` and
`da_shrub_wood.ps`); what they write goes to the bake's three targets instead of the G-buffer: the albedo, the normal in
the bake camera's view space (the G-buffer's own: the runtime camera faces the facet it draws), the hemisphere light,
and whether the sample is a leaf with its translucency (the material code taken before it is dithered, the camera
looking into the sun: the leaf's full value). One billboard stands for trees turned every way, so the
parts' darkening of their sunlit side (`SHRUB_SUNLIT`) is left out of the bake and taken by `da_tree_lod.ps` under the
frame's sun on the texel's share of leaves (a mean over the sun's headings left the billboards' lit side a fifth
lighter and warmer than the blobs' at a low sun). A batch takes a template's chunks whole or leaves it for the next batch. Four by
four samples a texel, resolved into a staging chain - the coverage the samples' share, the rest their mean over the
covered ones -, its empty texels filled from the levels above (the offline bake's push-pull fill: the filtering meets
the leaves' colours, not black). Each level's alpha is scaled so the billboards' alpha test at the preset's reference
(`r__aref_quality`) keeps the cell's coverage (Castano's coverage-preserving alpha, `da_tree_bake_cover.cs`: the share
of the level's texels that must pass is the cell's mean coverage). What `lod.vs` and `lod.ps` do to a texel is taken
back so the G-buffer gets what the blobs gave it: the albedo's saturation and brightness (`r__lod_sat`,
`r__lod_bright`), and the hemisphere light over the facets' vertex light (lod.vs: x 3.1, then `r__lod_hemi`) by the
template's mean of its trees' record light over their facets' vertex light. The trees' billboards draw with
`da_tree_lod.ps`, `lod.ps` with one change, the material: the near tiers' foliage codes (`da_pack_foliage_mtl`) on the
share of the pixels the foliage atlas gives (dithered a pixel at a time, turning with the frame when motion vectors are
on), their translucency turned by the frame's sun as the near tiers turn it - the least away from the sun, the leaves'
own looking into it (`shrub_translucency`) -, else `lod.ps`'s; the backlit glow of a forest goes on past `R`, bare and
dead trees have none. `lod.ps` itself and the stock path's billboards are untouched.

**When.** Every cell set at the level's first frame (the level log's `[trees] billboards baked` line, its CPU time),
after a device reset (the pair made again), and on `r__trees_bb_rebake`. A jump of the season past two days (a save of
another day, a time skip, `r__season`, the QA pins) takes every stale set within a fraction of a second, in the full
bake's batches at about 6 ms of the GPU a frame (`kJumpBudgetMs` over the measured cost of a view; the log's
`billboards baked (a jump of the season)` line says how many views and how many a frame), once the day stands: a
switch of `r__season` glides over a second or two, and the last bake is drawn meanwhile. Within the progressive budget
a January forest stood seconds in July's billboards; all at once, a jump stalled a frame for a tenth of a second, and
baked on the way of the glide, each bake's long frame moved the day far enough for the next - eight in a row. Then a
set at a time, a few views a frame within about 0.3 ms of the GPU (the cost of a view measured by `r__gpu_log`'s `trees_bake`), whenever its species' season rows changed and the season's day moved
two days since its bake, or the look of all of them moved: the snow (a tenth), the presets' alpha reference, the lod
tuning, the billboards' pixels a metre at `R` (the render height and the field of view setting: not a scope's, nor the
health's narrowing), the pixel floor - each a step once it moved three quarters of one past where it stands, so a value
at a step's edge does not bake back and forth. The sun is no part of the look: the billboard shader takes it. Camera cuts, the menu and the other temporal resets keep the bake.
While a cell set has no picture yet its trees keep their blobs.

**The stock path's `level_lods`.** The stock path still draws thousands of vegetation FLODs (reeds, sedge, duckweed, the
stock fallen trees and debris, a mod's vegetation: the census's candidates neither population took whose parts wear a
`trees\` texture; the shrubs' and the trees' own models too while their stock models stand - `r__shrubs 0`, `r__trees
0`, a population that failed to load). At the level's first frame the level's atlas is copied level for level into a
texture of the engine's (Dead Air's bake: the level's own file; no season look of `level_lods` ships), and each of those
models' eight cells (one set a model, its first placement standing for the rest, as the compiled atlas shares them) is
drawn again along its FLOD's own facets (the facets' quads and uv rects of OGF_LODDEF2): the stock parts with their own
geometry and transform, cut out at the alpha reference where their shader cuts (foliage, not a trunk), in the albedo of
their base texture - the latched season card -, unlit, four by four samples a texel. Calibrated to Dead Air's bake as
the offline bake was (`pipeline\seasons_lods.py`), once a level: the same cells drawn with the base cards against Dead
Air's own pixels give the alpha's quantile map from the coverage (101 points) and the colour's linear gains over the
texels both cover past 0.6 (each channel within 0.25 .. 2); every look is drawn through them, the cells' levels keeping
their coverage at the alpha reference. The copy is bound as the `level_lods` texture's surface
(`CTexture::surface_set`): `details\lod` and `render_lods` draw it unchanged, on DirectX 11 and 12; `level_lods_nm`
stays the base. Cars, ruins, rocks and every other cell keep Dead Air's pictures. It is drawn again whenever the texture
latch moves or the texture reloads (`SyncTextureSeason`), and when a population's stock models come back. The level's
first copy loads its cards at once; a copy made again on Vulkan asks the texture stream for them (`CTexture::Prepare`)
and waits for them, two seconds at most, the last copy drawn meanwhile, so a season's change loads no card on the main
thread.

**DirectX 12.** The atlases are bound through their textures' views at each draw (the trees' pair and foliage atlas by
their billboard element, the stock FLOD's `level_lods` by its `details\lod` element in `render_lods`; the GPU-driven
registry hands an FLOD's billboard to `render_lods` too, `gd_node_main`), and the layer copies a view's descriptor at
the draw: a picture baked again or a surface bound anew is what the next draw samples. The ray tracing scene never
reads them.

**Without the bake** (its shaders missing or failed): the pair has one level and a template's cells are a GPU copy of
its stock kind's cells from the level's own atlas (`da_tree_bb_copy`), the dead looks stay empty (those trees keep
their blobs), no foliage atlas (`da_tree_lod.ps` writes `lod.ps`'s material); `level_lods` is the file.

The bake's entry points in `da_trees.h`: `da_trees_bb_atlas` (the pair's names and the foliage atlas's, size, cell,
gutter, levels, the templates and the cell sets, this frame's `R` and pixel floor), `da_trees_bb_template` (a cell set:
its template, kind, species row, the placement it was taken from, its eight views - the facet's rect, its quad in the
template's model space in the stock vertex order, each corner's uv, its normal -, its dirty and filled flags, its look:
youth, dead, red, the hemisphere ratio) and `da_trees_bb_mark` (cleared: its cells hold its picture).

## Console

- `r__trees 0|1` (default 1): the upgraded trees or the stock trees, live.
- `r__trees_stats`: the preset's tiers, the trees, templates and memory, this frame's tiers, elements and chunks per
  draw and pass, the GPU cut's candidates and - read back, logged a frame or two later - the elements each of its draws
  took, the billboards drawn, the trees per species and kind, the dead, red, sapling and growing trees.
- `r__trees_species_pin <name|off>` (QA): every tree grows that species, from the next level load (a load of the level
  that is up keeps its trees: give it in `user.ltx`, read before the level, or load another level).
- `r__trees_kind_pin <kind key|off>` (QA): only that stock kind is upgraded, from the next level load.
- `r__trees_probe` (QA): the ten trees nearest the camera - kind, species, distance, position, height, youth,
  template (its bucket and leaves), tier, dead, red, and its trunk's wind (the stock root's oscillator, the wind's
  strength, the push per metre of height, how high its climbable wood goes); `r__trees_probe ray` the ten the view's
  ray passes through, nearest first, with their templates' clusters and blobs (their radii), leaf area, scale and
  tier distances; `r__trees_probe templates` every template's species, height, width, leaf area, parts and how many trees
  wear it (one's position).
- `r__trees_force_tier -1..5` (QA): every tree in one tier (0 hulls, 1 quads, 2 thinned quads, 3 clusters, 4 blobs, 5 the
  billboard), its pixel floor still its distance's; -1 as drawn.
- `r__trees_lod_scale <0.05..20>` (QA, default 1): scales the tiers' distances and `R`.
- `r__trees_st_lod -1..7` (QA): every SpeedTree model on one level (its last where it has fewer); -1 by its height on
  the render.
- `r__trees_st_far 0..8` (default 2): a SpeedTree model's leaves from this level on without their flutter
  (`da_tree_mesh_leaf_far.vs`; "SpeedTree models", "Far leaves").
- `r__trees_st_card 1..8` (default 1): a SpeedTree model's foliage from this level on is the species' branch cards
  ("The foliage's ladder"); a level's leaf count follows it at the next frame.
- `r__trees_detail <0.25..8>` (QA, default 1): multiplies the preset's crown detail (the leaves' floor and a leafy
  crown's wood floors divided by it); `r__trees_far_detail <0.25..4>` (QA, default 1): the thinned leaves' and the
  clusters' tiers end at their leaf pixels divided by it (0.5: the tiers before 1.6.0's fix round).
- `r__veg_soft <0..15>` (QA, default 15): the vegetation's soft switches, bits - 1 the thinned prefixes' soft ends, 2
  the crowns' wood prefixes', 8 the thinned prefixes taken from the foliage on now; off, the hard switch or the list's
  own first elements (an A/B).
- `r__dbg_trees <mask>` (QA): hides draws - 1 the wood of 16 and 32 sides, 4 the other wood, 8 the leaves, 32 the
  blooms, 64 the clusters, 128 the blobs, 256 the billboards, 512 every shadow map and the rain map; 1024, 2048, 4096,
  8192 the trees in the leaves', the thinned leaves', the clusters' or the blobs' tier (the view); 16384 the clusters and
  the blobs unthinned past the floor; 65536 the clusters', the blobs' and the leaves' pixels out at once (their pixels'
  cost: behind the near poplar on Cordon the trees' leaves are 1.08 ms, 0.82 of it their vertices and rasterizing).
- `r__trees_cut 0|1` (QA, default 1): 0 draws the view as the CPU cut it, without the GPU cut - an A/B.
- `r__veg_axis_bends 0|1` (QA, default 1): 0 bends every plant by its chunks' slots, none once an axis (SHRUBS.md, "Bends
  by axis"); `r__trees_stats` prints the frame's plants bent by their axes and their axis records.
- `r__dbg_wood 0..6` (QA): the wood's bark in false colour (`da_shrub_wood.ps`, its main's last block and
  `shrub_dbg_*`) - 1 the wood green, the second mapping's weight (a parent's bark near a junction) blue over it, 2 its
  counts of tiles round the stem (a colour each whole count), 3 the upper bark's zone
  (red its share there, green the upper bark's), 4 and 5 the first and the second mapping in a checker of half tiles
  (the turn's wrap red), 6 the snow line (red the snow, green the stem's top - the highest its normal points -, blue
  the shading normal's up; SHRUBS.md, phenology); 0 off.
- `r__trees_bb_dump` (QA): the next frame writes the trees' atlas pair, their foliage atlas and the level's
  `level_lods` copy, every level, to `$screenshots$` (`trees_bb_<level>`, `trees_bb_nm_<level>`, `trees_bb_mtl_<level>`
  - red the leaves' share, green their translucency -, `level_lods_<level>`: DDS, and level 0 as PNG).
- `r__trees_bb_rebake` (QA): every billboard drawn again next frame, the stock path's calibration too.

The generator's version is `kGenVer` (`da_trees.cpp`, now 40: the grown trees - the species' models fitted to the
stock trunk, the crown field from their leaves, the wood in three groups by level, the junctions' records, the
collision hull, the aux header of the junctions alone); raise it whenever the generator's or the pack's output
changes - the cache of its other versions is deleted at the level's load. The disk cache's key takes the header's size
too, and a cache whose ranges or measures do not hold is made again.

`read_grown` takes no file whose size its counts do not give, with no wood or more than a million axes or four
million points or leaves, whose numbers are not finite or lie 100 m or more off the root, whose axis comes before its
parent, has fewer than two points or a level out of 0..3, whose radius is not in (0, 2) m, or whose leaf is not a unit
midrib and side with a length and width in (0, 1) m on an axis of the file: the model is left out with its reason in
the log. The templates' check after the level's build (`[trees] check: J junction records, B bad; R templates
rejected, S trees left stock`) rejects a template with a bad reference: its trees stay stock.

The level log prints `* [trees] data: ...`, the census line, `* [trees] T templates (C from the disk cache), ...` and
`* [trees] N trees of M placements, T templates, E elements (K KB), billboard atlas WxH (P px cells), ms`;
`* [trees] billboards baked (reason): S cell sets (T templates, D in the dead look of their dead trees), V views in X ms
on the CPU, WxH atlas of P px cells, the foliage atlas half that, day D`,
`* [lods] level_lods: N stock-path vegetation placements of M models to draw again`, `* [lods] level_lods calibrated
against Dead Air's bake: gains r g b, ...` and `* [lods] level_lods composed: C vegetation cells ... ms`;
`r__trees_stats` ends with the bake's figures and, with SpeedTree models, their meshes, trees, this frame's view per
level (trees, triangles), how many stood as their billboards and how many in the band, the instances of each pass,
the triangles of each sun cascade and of the lights' lists, and the view's cut (its runs).
`r__gpu_log` adds `trees` (the G-buffer draws), `trees_bend` (their
bends and the GPU cut), `trees_bb` (the billboards), `trees_bake` (the bakes, both atlases) and `trees_cpu` (the frame's choice, chunk
builds and uploads).

## Cost

The QA rig at the player's settings (Extreme, DLSS Balanced to 2560x1440, the ray-traced sun and AO on DirectX 12, an
RTX 3070 Laptop GPU), July noon, a light wind: the user's own view on `qa_trees` (the white poplar's fork at arm's
length, a stand behind it) and the script camera on the same white poplar stand from 6, 20 and 45 m; 2 s windows of
`r__gpu_log`, the upgraded trees and the stock ones (`r__trees 0`) twice each, interleaved (the laptop's clocks drift by
a millisecond over a run), the GPU's milliseconds:

| view | DirectX 12: frame upgraded / stock | `trees` | DirectX 11: frame upgraded / stock | `trees` |
| --- | --- | --- | --- | --- |
| the fork (the user's view) | 18.9 / 15.4 (+3.5) | 2.6 | 18.1 / 15.8 (+2.2) | 2.5 |
| the stand from 6 m | 16.4 / 12.8 (+3.5) | 3.5 | 16.1 / 12.7 (+3.45) | 3.3 |
| the stand from 20 m | 20.2 / 16.5 (+3.7) | 2.8 | 19.4 / 16.1 (+3.3) | 2.7 |
| the stand from 45 m | 22.2 / 18.6 (+3.6) | 3.6 | 20.6 / 18.0 (+2.55) | 3.2 |

`trees_bend` (the bends and the GPU cut) 0.25-0.45 ms, `trees_cpu` 0.6-0.8 ms; the stock trees' own share of the frame
(their part of the `scene` pass and of the sun's) is about 2 ms, which the upgraded trees take over. Their shadow maps
are 0.3 ms over the stock trees' now, the local lights 0.25. Before this round the same views cost 10-12.6 ms over the
stock trees (the fork: `trees` 10.3 ms): the GPU cut (`trees` at the fork 6.2 -> 2.9 ms - the two near trees 3 ms ->
0.2), the trees drawn before the grass and the shrubs (0.6 ms of theirs), the lights' far casters (0.6 ms), the
shadows' thinned clusters (0.9 ms), the far wood's hem (the near patches of a zoned stand, 1.5 ms at 45 m), the
patches tessellated only at arm's length (1 ms a tree in the near tier), the mass pixel shader's four cells (a third of
the clusters' and the blobs' pixels: they were half the trees' pass). By the `r__dbg_trees` masks the rest at the fork:
the clusters' and the blobs' pixels about 1.1 ms (their geometry 0.1), the near trunk's patches 0.6, the thinned crowns'
wood 0.6, their leaves 0.2. The billboards' bake (`trees_bake`) runs only on a month's or a level's change.

The grown trees on Vulkan (the same rig and settings, the `trees` save's eye at two headings a quarter turn apart,
the grown trees and the stock ones twice each, interleaved): the frame 15.7 / 12.5 ms and 19.1 / 14.0 ms, `trees`
2.8 and 3.7 ms, `trees_bend` 0.9, `trees_cpu` 1.1-1.3, the sun's shadows 0.6 ms over the stock trees'. Their first
models cost 36.4 / 12.6 ms at the first heading (`trees` 14.7 ms): 9.2 million leaves over the 152 models (4.8 now), the GPU cut overflowing its
room, the crowns grown wider and lower than the photographs - the leaf budget, the cut's room and the self-pruning
(above) brought it down.

## The data file

`[tree_species_N]` (N up to 80): every key of a shrub species (`SHRUBS.md`) and the trees' own - `models` (the grown
models of the species, `.dtgr` names in `meshes\da\trees`), `autumn_order` (the height's and the shade's weights) or
`autumn_inside` (0/1), `cone_share`, `cone_len` (or `cone_size`), `cone_droop`, `bark_tex_upper`, `bark_zone`,
`bark_zone_mode` (`share`, `height` or `age`), `bark_zone_order` (`fissures` by default; `ridges`: the upper bark takes
the lower's ridges first, a poplar's smooth bark over its rough foot), `bark_scale_upper` (the upper layer's tile
scale, the lower's by default), `marcescent`, `twig_r` (the radius in
metres under which the wood wears the young twig's skin, default 0), `apex_cone` and `apex_leader` (the apical
dominance: the share of the crown's height under the apex shaped to a cone, the leader's top metres; 0 and 1.25 by
default); no `max_leaves` (a tree's leaves are its model's).
`[tree_community_N]` (`name`, `species = id:share, ...`), `[tree_grass_community]` (grass community = tree
community), `[tree_class_community]` (class = community), `[tree_levels]` (level = the community its habitat trees
take), `[tree_policy]` (`max_tilt_graft` - the tilt in degrees over which a template's limbs turn to its tilt bucket's
vertical -, `min_scale`, `kinds_per_level_species`, `young_lead`, `young_h0`, `young_h1`, `red_community`),
`[tree_kinds]` (`key = TREE|YOUNG|STOCK[, dead][, red][, conifer][, sapling][, habitat[, thick]][,
species=<id>|community=<name>][, h=<m>][, cb=<m>][, w=<m>]`: `habitat` a tree of its level's own community, `thick`
one of its thick-trunked trees; `h` the stock model's height, `cb` its crown's base and `w` its span, which pick its
grown model and scale it), `[tree_trunks]` (`key = x y z r, ...`: the stock
trunk's centre line and radius from the root up in model space, metres - the line `fit_grown` bends the grown trunk
onto and the collision's trunk line), `[tree_families]` (`signature = key:x0:y0:z0:x1:y1:z1:area, ...`, the box in
mm). Edit `tools/trees/make_trees.py`, not the ltx.

<!-- tree data: tools/trees/make_trees.py -->
## Data

`configs/dead_air_x64_trees.ltx` is written by `tools/trees/make_trees.py` (never edit the ltx) from the census `tools/trees/data/tree_kinds.json` (`tools/trees/census_trees.py`: the engine's keys on the raw levels, parity with every `[shrub_kinds]` key and `[shrub_families]` row) and the species research (`tools/trees/data/tree_photo_colours.json`), the leaf elements of the texture botany (`tools/shrubs/textures/tree_leaf_botany.py`) and the texture layers (`tools/shrubs/textures/out/tree_layers.json`). 52 species (`[tree_species_N]`: 30 of the research, 12 burnt variants `_brn`/`_char`, 10 dead variants `_dead`), 52 communities, kinds: STOCK 24 (515 placements), TREE 313 (19189 placements), YOUNG 48 (773 placements). Tables, rules and the keys beyond the shrubs': [TREE_DATA.md](TREE_DATA.md).
<!-- end of tree data -->
