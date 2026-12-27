# Shrubs: SpeedTree models (1.7.0)

Every placed stock bush of the four bush classes (single bushes, bush groups, thickets, conifer bushes) is drawn as a
SpeedTree model of a real ChEZ species: 33 shrubs of the zone and, where the stock has a conifer bush, the young pines
and spruces that seed themselves there. The bush is modelled in the SpeedTree Modeler - stems side by side on one root
crown, limbs, twigs, every leaf single on its twig -, its game export (`meshes/da/shrubs/<model>.st9`) read by the
engine as it is. Its bark, leaves, flowers, fruits and catkins are the species' and follow its year day by day; which
species stands where is the real place's of the level. A bush bends by its stems, limbs and twigs under the wind, the
bodies that walk through it, the shots and the blasts.

The bushes and the trees (`TREES.md`) are one population of the vegetation core: the same meshes, levels of detail,
thinning of the foliage, cut, shadows and billboards. This document holds what is the bushes' own - which stock models
they replace, their species and communities, their bends - and what both wear: the leaf and bark layers, the light, the
wind, the seasons, the flowers and the fruits.

The Vulkan renderer draws these models. Until 1.7.0 the DirectX renderers grew their bushes at level load from
architecture keys of the same data file (this document as of 1.6.9 in the repository's history).

Data: `configs/dead_air_x64_shrubs.ltx` (written by `tools/shrubs/make_shrubs.py`, the generated tables in
`SHRUB_DATA.md`); the season day `D`: `SEASONS.md`. The models are made by `tools/trees/speedtree/shrub_habits.py`
(`tools/trees/speedtree/README.md`, "Shrubs"). Sources, all under `src/Layers/Vulkan/Render`: `da_shrubs.{h,cpp}` (the data
and the stock bushes: every bush's place, height, breadth and species), `da_trees.{h,cpp}` (the population), `da_veg.{h,cpp}`
(the core), `da_st9.{h,cpp}` (the reader). Shaders: `r3/da_tree_mesh_*` with `r3/da_tree_mesh_bend.{h,cs}` (the bends), the pixel
shaders `r3/da_shrub_*.ps`. Tools: `tools/shrubs/` (the data script, the research tables in `data/`, the leaf and bark
layers in `textures/`: `make_leaf_textures.py`, `make_bark_textures.py`, `build_arrays.py`, their manifests and READMEs; the
arrays `textures/da/shrub_leaf_d|n`, `shrub_bark_d|n`).

## Which models are replaced

A stock bush is a multiple-use model compiled into the level: tree-format parts (`MT_TREE_PM` cards with
`flora\leaf_wave`, usually an `MT_TREE_ST` stem part) under one `FLOD` (`MT_LOD`) node, which is the placed
instance and its far billboard. The 22 outdoor levels place 17,173 of them in the four classes (BUSH 11,472,
BUSH_GROUP 3,693, THICKET 1,085, CONIFER_BUSH 1,375 - pairs, quads and 21 m thickets of a handful of 2-4 m
meshes re-dressed with the bush card families).

- **Content key.** xrLC writes the same model with permuted vertices and triangles, other UV-seam duplicates and
  up to 15 um of float noise from level to level, so the key is order-independent: every vertex as its position
  in millimetres and its uv wrapped into one tile, every triangle by its three vertex hashes sorted, a part by its
  shader string, triangle count and the wrapping sum of its triangle hashes (FNV-1a 64), the bush by its parts'
  keys sorted. The parts are read back from `level.geom` (the GPU buffers keep no CPU copy; `FTreeVisual` keeps
  its buffer ids, `dxRender_Visual::level_shader` its shader string). `[shrub_kinds]` lists the 96 keys of the
  shipped levels with their class, look (`dry` cards, the Red Forest's `red` ones) and, for groups and thickets,
  their clumps; another compile of a known model is found by its signature in `[shrub_families]` (its parts'
  shaders and triangle counts, the local box within 2.5 mm, the area within 0.2 %). A model not listed - a mod's
  bush, a tree, a log - stays stock.
- **Size policy** (`[shrub_policy]`): a bush scaled into a tree crown stays stock - its top above 8.5 m, a
  thicket's above 10.5 m, a conifer bush's above 4.7 m (past that the stock conifer bush is a young pine, a tree) -
  and so does one under 5 % of its model.
- **Gameplay is untouched.** The level's collision keeps each bush's passable `materials\bush` hull (about 0.7
  of the visual's height and width; bullets pass, sight is cut to 0.3 per crossing) and the AI graph and cover
  points were compiled around it: the bush keeps the stock bush's footprint and height (a single bush stands on the
  stock root, 0.96 of the stock top and 0.86 of its box), and a group's or a thicket's clumps are filled with bushes
  about `spacing` (2.6 m) apart, each on the ground under it.
- **Out of every pass at no cost per frame.** While the bushes stand (`r__shrubs 1`), a replaced bush's FLOD is
  taken out of its parent hierarchy at level load (`da_veg_level_load`): every
  consumer - the views, the sun cascades, the local lights' faces, the rain map, the LOD billboards, the
  ray tracing scene - walks the sector hierarchies, so it is gone from all of them.
  `r__trees 0` puts them back live with the stock trees (the ray tracing scene rebuilt, the temporal
  history reset); `r__shrubs 0` only leaves the new ones undrawn.

## Species and communities

**Species** (`[shrub_species_N]`, up to 48): the shrubs of the ChEZ forests, edges, wetlands, villages and old
fields after the zone's floras and Didukh's vegetation surveys, with their phenology from the Chornobyl reserve's
nature calendars and the Ukrainian and Belarusian shrub calendars:

- willows: *Salix cinerea*, *S. aurita*, *S. pentandra*, *S. caprea*, *S. acutifolia*, *S. triandra*,
  *S. viminalis*, *S. rosmarinifolia*;
- forest and edge shrubs: *Frangula alnus*, *Corylus avellana*, *Euonymus europaeus*, *E. verrucosus*,
  *Viburnum opulus*, *Lonicera xylosteum*, *Padus avium*, *Amelanchier spicata*, *Rubus idaeus*, *R. caesius*,
  *Rosa canina*, *R. majalis*, *Crataegus monogyna*, *Sambucus nigra*, *S. racemosa*, *Ribes nigrum*,
  *R. uva-crispa*;
- village and road shrubs: *Syringa vulgaris*, *Philadelphus coronarius*, *Amorpha fruticosa*, *Prunus
  cerasifera*, *Cytisus scoparius*, *Chamaecytisus ruthenicus*, *Hippophae rhamnoides*;
- the pine forest's: *Juniperus communis*;
- where the stock has a conifer bush, the young *Pinus sylvestris* and *Picea abies* (`y_pin_syl`, `y_pic_abi`: their look
  and year are the grown tree's, `TREES.md`).

The large shrubs that grow into small trees (goat and bay willow, bird cherry, hawthorn, cherry plum) are multi-stemmed
bushes within their shrub heights; no broadleaf tree stands in for a bush.

Their colours are measured: 4,334 dated iNaturalist photos of Ukraine and Belarus north of 48 N, nine a month
bucket per species, measured per colour role (summer leaf, the spring flush, autumn kinds, the dead leaf, bark,
twigs, flowers, fruit, catkins); a flower's luminance is raised to its colour class's floor (the photo median is
shaded), the autumn colours are the photos' two dominant kinds with their share.

A photo is exposed by its camera, not measured: a green bush that fills the frame is pushed to mid grey. The
leaves therefore keep half of their darkness relative to the species' median at the game's level - the blade
grass's July meadow is a linear luminance of 0.080, the shrubs' summer leaves a fifth under it at 0.060 (the
dicots' darker sun leaves; at the meadow's level a bush read pale against it), the leaves of May 1.3 times that and
of June 1.12 (the fresh leaves, thinner and with less chlorophyll, darken over the first summer weeks), the spring
flush 0.09; silvery leaves reflect more (sea buckthorn's scales 1.7 times, the rosemary willow's silky hairs 1.3:
`SILVERY`); the brighter subjects (autumn and dead leaves, fruit, twigs) keep their measured colour scaled by the
exposure their kind was given. The photos' chromaticity is not taken as it is: their warm light, white balance and
the cameras' saturation leave a leaf's blue at a sixth to a tenth of its green, where the leaf spectra over the sRGB
primaries give a third or more (the ColorChecker's foliage patch, linear 0.64 : 1 : 0.37) - a bush of those leaves
read acid yellow-green against the meadow. `leaf_tint` raises the blue by a soft floor (0.27 of the green plus half
the photo's excess over 0.12, at most 0.42; May's 0.25-0.40, the young flush's 0.23-0.38, yellower) and keeps the red
within 0.48-0.80 of the green (May 0.50-0.84, the flush 0.52-0.86), at the colour's own luminance, the photos' order
between species kept (at the ColorChecker's level itself a crown's sunlit top read cool and frosted); the yellowing
leaves of autumn and an evergreen's winter bronze keep the photos' chroma. Glaucous foliage mixes a share of a
blue-grey green at the leaf's own luminance (sea buckthorn, juniper, the rosemary willow: `GLAUCOUS`); the grey and
the eared willows' downy leaves a little of a neutral grey-green (`GREY`; a fifth of the blue-grey made them frosted
blue domes on the wet meadows they fill). The species' lightness follows the flora's descriptions on top of the
photos (`LIGHTER`: hazel's soft matte leaves 1.35, mock orange 1.3, guelder rose 1.25, cherry plum 1.15; the dark
glossy elder and alder buckthorn 0.9, hawthorn and bird cherry 0.92): half of the photos' own darkness alone left
every broadleaf species on one dark green, and a fifth either way was lost in the crown's shade. The underside
is the summer leaf a little greyer by the photos' glaucous index, at about the upper side's level: its tissue
reflects more, but it faces down into the leaf's own shade, which the two-sided shading does not give it - lighter,
the turned-away half of a crown seen from the side read frosted.

**Checked against a pack of real photos.** 27 summer photos (June to August, 36 bushes) next to their meadows -
Volhynian Polesie, the Chornobyl zone in 2019, the Polesie and Narew national parks, hedgerows and willow carr -
measured alike to the game's frames (the bush's pixels against a sunlit stretch of its meadow, sky and cloud
pixels out; in the game the shrubs' pixels by a frame without them, their shadows kept off the meadow sample): the
bush's median luminance 0.40 of the meadow's (quartiles 0.25-0.60), its lit tenth 1.6 of it, its median a quarter of
its lit tenth and its darkest tenth a twentieth, its hue 8 degrees greener than the meadow's, its saturation 0.91 of
the meadow's, its linear blue 0.38 of its green. The game's frames of July noon (five views, 8 to 95 m; two runs,
the views' light changing with the clouds) give 0.26-0.47, 1.1-1.3, 0.28-0.30, a ninth, +10 to +13 degrees,
0.91-0.98 and 0.36-0.38; before this round 0.61, 1.5, 0.45, a fifth, +14, 1.28 and 0.24 - the bushes stood out
light, saturated and flat. The deepest shade stays lighter than the photos' (the engine's flat
ambient lifts every shadow, the meadow's too), and the game's hue is some 15 degrees yellower than the photos'
everywhere, the grass's too: the colour grade (`da_grade`). In the game the lit side of everything, the meadow and
the stock trees too, is bluer and greyer than its shade.

**Communities.** What stands in a bush's place is told by two lists, each of species with their shares:

- the level's (`[shrub_levels]`, a community of its own for each outdoor level): the shrubs of the real place the level
  stands for - the villages' lilac, elder, cherry plum and gooseberry gone wild, the dog rose and hawthorn of the
  abandoned fields, the willows of the Prypiat's floodplain and the cooling pond, the buckthorn, hazel and spindle of the
  oak woods, the raspberry and broom of the burnt and felled pine forest -, and beside them the level's conifers: the
  Scots pines that seed themselves over the fields and the sand, spruce where it was planted, juniper in the dry pine forest
  (`make_shrubs.py` `LEVELS`, `CONIFERS`; the tables in `SHRUB_DATA.md`);
- the spot's (`[shrub_grass_community]`: the community the blade grass's map has at the bush; the Red Forest's red stock
  the burn's): the wet willows in the hollow, the village's shrubs by the houses, the oak wood's under the trees.

A bush is one of the species that both lists name, by the product of their shares; where they share none, the level's
alone; on a level without a list the spot's, and without that its stock class's (`[shrub_class_community]`). A conifer bush goes by the level's
conifers alone. Among them it is one that reaches the stock bush's height (a quarter beyond the species' range) first,
then any. A few stand dead (`dead`, and `dry_dead` of the dry stock): no leaves, grey wood.

## Models

Two or three models a species, 76 in all, a bush of every size the species grows to: the height, breadth, foot, number
and thickness of its stems are a real bush's (the photograph packs, the floras' measures; `SIZES` in
`shrub_habits.py`). A bush wears the model of its species nearest in height and in breadth over height (of two as near
its own pick by its place), scaled by 0.6 to 1.4, its breadth following the stock bush's within 0.8 to 1.25 of the model's, at
any heading, one in two mirrored. Every model was laid beside the photographs of its species in leaf and bare
(`view_st9.py --photos`) before it went into the game.

- **The wood** is 6 000 to 22 000 triangles at the finest level by the bush's height, five levels down to a few hundred, each
  morphing into the next.
- **The leaves** are single, two triangles each, on their own twigs: 4 000 to 42 000 a model, as many as hide the share of
  the bush's body the species' leaves do (`full`), none grown past 1.1 to 1.3 of the real leaf's length. The engine thins them
  with the distance by the length of a leaf on the render (`TREES.md`, "Drawing").
- **The bones** are its stems, limbs and twigs, one a spine: the axes it bends by.

## Bends

A bush has no trunk that sways: each of its axes - a stem, a limb on it, a twig on that - turns rigidly about its own base
and carries what hangs from it (`da_tree_mesh_bend.h`). The axes are the model's bones, read once a model
(`da_trees.cpp` `build_axes`): the base, the direction, the length, the axis it hangs from and where, its flex (a
longer and a thinner axis bends further) and its own frequency. A compute pass at the head of the frame
(`da_tree_mesh_bend.cs`, a lane an axis) composes every near bush's axes into records; the wood's vertices, the leaves, the
flowers and the fruits read the record of the axis they sit on, so nothing can part from its twig, and the shadows
bend with the bush.

- **What bends them**: the wind at the bush, its gusts and eddies ("Wind" below), the local sources of the wind service
  (blasts, anomalies, rotors: MODDING.md) and its motors (`env::Wind::Press`, `Shot`): a body walking through (the player and
  the creatures near the camera), a shot along its line. A shot and a source push an axis from its base with its length as
  the lever.
  A body pushes each axis where it touches it: an upright body 0.5 m about and 1.75 m tall
  (`da_wind_motors_body_push`), so the limbs it stands among part round it and the rest of the bush stays. Six bodies at
  most press at a time; of more, the nearest to the camera (`env::Wind::Press`), the player always among them. The push
  fades to none through the body's middle, so a limb that one walks through passes from side to side.
- **How far**: the turns of an axis and of all it hangs from are 0.6 rad together at most, spent from the stem out: a limb takes
  what its stem left. Every record down the chain counts the same turns, so a twig stays on its limb in any blast.
- **As finely as it is seen**: a bush 60 pixels tall on the render bends its stems, one of 120 its limbs, one of 240 its
  twigs; under 30 it stands still. An axis fades in as the bush comes near: none starts with a step.
- The nearest bushes' records of a frame back give the motion vectors.

## Drawing

As the trees (`TREES.md`, "Drawing"), with the bushes' own measures: a bush goes over to its billboard at half the height
on the render a tree does, never nearer than 25 m, and is gone under five pixels; the sun's cascades take a finer level of
it than of a tree (it is small on the map), a local light its finest; it has no collision of its own (the stock
hull is passable and stays); while ray tracing is on, the rays' scene holds it as it is drawn, in the leaves of the
species' day (`TREES.md`).

**Textures** (`tools/shrubs/textures`: our own procedural sets, no photographs). **Leaves**: 89 layers of 512 px
(BC7, two arrays), one per leaf of a species - an `a` and often a `b` leaf, a juniper's sprig, a spray's card and a compound leaf's leaflet - drawn from the species' botany: outline and margin (teeth, double serration, lobes, cordate
bases), venation by its architecture (craspedodromous hazel, the parallel arches of alder buckthorn, the willows'
many fine loops, palmate lobed leaves, the acrodromous mock orange), the petiole, mottling, a few blemishes, bites
and browned margins. `shrub_leaf_d`: the upper side's luminance factor (the impressed veins of the rugose species
slightly darker, the smooth glossy ones' midrib a little lighter), the vein mask, the light through (the lamina's,
not the veins'), the coverage; `shrub_leaf_n`: the upper side's relief (the veins' grooves, a hazel's quilted
fields, rolled margins), the gloss, the underside's luminance (its raised paler veins, hairs, scales). The square
holds the petiole and a margin: the model's leaf is the square itself (`leaf_flat.obj`). The mips keep the coverage at the test's half (texconv
`--keep-coverage`), so a far leaf neither thins nor swells, and the tests are hard (no dithered edge for the
temporal resolve to haze). A leaf picks one of its species' layers a..b (a shrub's a and b, a photographed tree's several) by
its hash and is mirrored by it; a few in ten have one or two
scalloped notches eaten from the margin by the pixel shader, each its own (the textures carry no holes: one baked
hole on every leaf of a species read as polka dots). **Bark**: 19 types of a 6 cm
tile (lenticels of hazel, alder buckthorn and the cherries, the willows' fissures, elder's corky furrows, the warty
spindle, hawthorn's scales, the shreddy honeysuckle and juniper, the canes' prickles and bloom): the albedo with a
cavity term, the relief, the gloss and where lichen may settle. An axis's tile is the species' tile size on every
axis a tile round and more - `bark_scale`, a hawthorn's plates two and a half times the textures' 6 cm, which at 6
cm read as stucco; one scale over a tree's trunk and its limbs: each axis's own, a whole number round its base, met a
limb's bark with its trunk's at a fifth to half again the size -, a thinner one's base girth (its single tile shrinks
both ways), its real size along the axis, and a whole number of them round every ring of the tapering stem: the pixel
shader takes the turn round
the stem times the count of a segment's first ring and of its last and blends the two along it where the count steps
(the count held from the base squeezed a tapering stem's bark into slivers, a hawthorn's plates into smooth elephant
skin; one count interpolated between the rings seamed and twisted it; the trees' stock patches and junctions take the
very counts of their tube's rings); each axis's pattern turned and shifted its own
way, the tile without its repeat (hex tiling: the plane of tiles cut into equilateral triangles a tile on a side, one
side along the turn, each corner reading the tile at its own offset, the three blended by their weights lifted a
little by the bark's height; half of them mirrored round the stem, the relief's turn with them - a pine's
plates and a black poplar's forks read twice a metre), a slow swell of its value over the stem (a noise of the rest
position, a fifth of a metre
to a metre: one over every joint and seam). The species wears its bark texture in its
own tint (`bark_tint`, linear: a hawthorn's old stems a neutral grey - Commons photos of Crataegus trunks, mean r/g
1.05, b/g 0.84, the texture a warm taupe -, a dog rose's canes green going olive, a cinnamon rose's red-brown) and
contrast (`bark_contrast`: a power of the luminance ratio about the tile's mean - its last mip - the hue kept; the
textures' plates and fissures differ more in hue than in value, and from a metre and a half a hawthorn's trunk read
smooth, a hazel's showed no lenticels: fissured and scaly barks 1.5-2, the smooth ones with lenticels 1.3-1.6, the
canes 1.3-1.4, the ones already strong in value as they are). The current year's growth - the last ten to forty-five
centimetres of an axis, a filling shoot all of it - fades to the young twig's colour and a smoother skin (by level,
a twig was young end to end: a metre of red wire), keeping the species' share of the bark's relief and detail
(`young_relief`, a quarter; a warty spindle's corky warts stand on its green twigs), flushed on its upper, sunlit side
where the species reddens there (`twig_blush`: a dog rose's canes; uniform green read as a garden hose). Dead wood
wears its bark as the layer paints it (nothing bleaches it). Crustose
lichen in soft grey-green blotches of one to four centimetres over a tenth of an old stem three centimetres thick
and more, most near the foot (by a noise of the rest position), half covering the bark and a fifth lighter than it at
most, and a green film of algae
on the foot's side away from the sun (the species' `lichen`; the bark's own lenticels painted pale as lichen had
stitched the stems white).
The far levels' and the billboards' bark colour (`c_bark`) is the bark texture's mean in the species' tint.
The trees' leaf, needle and bark layers follow the shrubs' in the same arrays (the shrubs' indices never move):
`TREES_TEXTURES.md`.

**Occlusion.** The foliage bakes its own occlusion into the G-buffer's hemi term (the light inside the
crown below) and the ray traced occlusion has no copy of it. A leaf's face turned
down sees the ground under the crown, in the crown's own shade, not the sky: its hemi falls to three tenths of an
upward face's (`shrub_face_hemi`; the combine's sky term does not look at the normal) - lit by the whole sky, a
white poplar's felted undersides, all a tall crown shows from below, read white over every tree of it, and the
players took them for birches' white leaves; screen-space occlusion (GTAO)
takes three tenths of its share on the foliage material codes in the combine (`combine_1.ps`) - with
all of it a crown's inside read up to a third darker without the ray traced occlusion than with it, twice occluded. The blade
grass shares the codes and the rule.

**Shading.** A bush is lit as one volume: a leaf's shading normal is partly the crown's (the gradient of the ellipsoid of
the bush's bounds) - a third near, where each leaf's own facing and relief read, half from 15 m - with the leaf texture's
relief on top in the leaf's own frame, kept well toward the eye; a leaf shows its upper or its under side by the way it
faces the eye, turning over smoothly as it passes edge-on. **The light inside the crown** (`shrub_crown_light`): the
G-buffer's occlusion is the sky the leaf sees past the others (worked out once a model from its own leaves), to the power
of the share of the leaf area on now - the leaves out, grown and not fallen (a thinning autumn crown and a spring one
open, a bare bush's wood sees the whole sky) - and 1.2 more (calibrated against the photo pack), over a floor for the light
the leaves scatter onto each other: 0.13 for a mid-green leaf, going with the leaves' albedo (a pale, silvery or yellow
crown is lighter inside, up to twice). That light went through and off leaves and is their colour: its share of an
element's light takes half of the leaf colour's chroma once more at the same luminance, so a crown's inside is a deep
green and not the sky's grey-blue dimmed; the wood and the fruit inside take the crown's mean leaf colour of the day.
**Past the near cascade** (14-22 m) every leaf darkens by its own shade inside the crown (`shrub_far_shade`): the far
shadow maps lose most of a crown's self-shadow. The live greens take 1.08 times their chroma where the blade grass takes
1.3. The leaves write the translucent foliage material codes 27-30 (`da_material_codes.h`).

**Gloss.** The deferred combine scales the sun's specular five times over (`combine_1.ps`), so the G-buffer gloss
of the foliage is a few hundredths: the species' cuticle gloss (0 matte .. 0.4 a cherry's) maps to 0.01-0.04,
halved toward 40 m. A berry's skin 0.025, a hip's 0.03 (satin: at 0.07 its highlight went near white, a plastic
olive), a plum under its waxy bloom 0.015, a raspberry's drupelets 0.02 and matte between them, capsules, nuts, husks
and pods about a hundredth, the stalks and sepals 0.006 (at 0.07-0.09 on every berry, each berry of a bunch had a hot
white highlight and a sunlit bunch read as a white puffball).

**Fruit in the crown's light.** A fruit sits in the crown's light as the leaves round it do: the same crown light
(`shrub_crown_light` with its site's sky visibility) in the G-buffer's hemi, with only a crease where the berries of
a bunch overlap, its colour as the data has it, and the translucent foliage codes - a juicy berry, drupe, pome or
raspberry 0.52, a hip and the dry capsules, nuts, pods and cones 0.30 -, so the combine takes under half of its
screen-space occlusion over the crown's own, the sky light through it and the sun through it from behind (a back-lit
berry glows) as through a blade, and the sun's shadow is looked up as the leaves' is. On the stock material, with its
occlusion taken twice and cut again by its colour and an underside term, a fruit beside lit leaves went black: an
elder's green bunch at a tenth of its leaves, a raspberry at a quarter of its colour.

**A far fruit group** (1.6.3): under four pixels across a group is drawn as its mean (`da_shrub_bloom.ps`) - the
cover of its fruits over the quad's disc (each fruit's area, a sub-pixel one at its own cover), in the bunch's mean
colour of its ripening, cut against the pixel's noise; the band round four pixels is dithered by that noise, so the
temporal resolve blends the two and no group switches whole. Each fruit and stalk tested at every pixel of a group
was most of a fruiting stand's cost far off (a few thousand pixels for a third of a millisecond).

**Wind.** Per bush, on the CPU, the wind at its root - the gust tongue's strength and its local turn, the pressure
and the lean (`da_wind_core.h`, the shaders' own maths) - now and a frame back, into the bush's instance record
(every vertex evaluated the gust field's noise twice before). Every axis ("Bends" above) turns about its base by its own angle - its flex times the wind's
pressure at the bush, a downwind lean, the **gust passing its base now** (`da_wind_turb`, `da_wind_core.h`: eddies of
8 and 4 m ridden downwind on the gust field's scroll, so a stem and its shoots bow together and a gust runs through
the crown) and a small ring at the axis's own frequency while the gust shakes it (0.1 / sqrt(freq) of the push: a
stem's a tenth, a twig's a few hundredths), the motors (bodies, shots, blasts) pushing it from its base with its
length as the lever - a cantilever's deflection at a share of its
length is its tip angle times the square root of the share. (Swung by `da_sway` at their own frequencies as the
whole motion, the twigs went back and forth three to fourteen times a second in any breeze - 40 % of a birch crown's
motion over 4-8 Hz at 7 m - and the crowns read as twitching.)
Leaves flutter about their petioles on top (the
species' flutter, the sheltered inner leaves less) in **eddies carried downwind** (frozen
turbulence, at 1.5-5.5 m/s by the wind's strength): two analytic waves give each place its eddy's strength and a
phase field coherent over a hand's span, so neighbouring leaves move together, a gust's front runs through the
bush, and the shadows the leaves cast move with them - the shadow passes run the same flutter (a random phase per
leaf made every bush's shadow shimmer on the ground). The clock is a double wrapped every 64 s, every oscillator's
frequency a whole number of cycles in it (a float count of seconds lost its milliseconds over a long session and
the leaves jittered). The previous frame's wind gives the motion vectors.

**Seasons** (on the GPU, per element): each leaf has its own rank (when it unfolds) and fall order (lit outer
leaves first); the species' keys at the day (`leaf_out`, `leaf_grow`, `autumn`, `fallen`) decide every leaf -
unfolded once the leaf-out passes its rank and grown over its first weeks, coloured by its own place in the
autumn wave (colour A or B by its hash and light, the margin first for hazel, browning before the fall), gone once
the fall passes its order (shrinking over a sliver of the order, never popping). The evergreens keep their leaves,
lilac falls green. Flowers go bud, open and over; fruits set, ripen and shrivel or stay into the winter
(`fruit_winter`); catkins form in late summer, wait closed through the winter, open and are shed
(`catkin_winter`). Fresh snow settles on the branches and on the upward faces of the leaves still on; on the
branches a line stays all winter, thinner as the snow ages (`L.snow` = cover x (fresh + 0.75 settled + 0.45 old):
at a fifth for old snow the crowns stood bare through most of January). The wood's pixel shader draws it as a crisp
line on each stem's own top - the shading normal within some 55 degrees of the highest a normal round the stem
points (by its axis), on stems up to some 65 degrees steep; against the world's up alone only the near-level twigs
took any, and a stock patch's interpolated normal faces in (its light comes from its projections'), so the line is
the shading normal's. The pixel shaders reach the world through `da_shrub_up` (the world's up in view space, set
per draw): `m_V` reads zero in these passes, and the snow line and the leaves' downward hemi below drew nothing.

**Snow on the plants** (`da_shrub_snow.h`). It is as white as the ground's beside it under any sun. The ground's snow is
lit and white-balanced by its material code (`SNOW.md`, `da_snow_light.h`, `combine_1.ps`); a plant keeps its own code -
the snow's is the snow layer's grid - and under a warm sun and a warm sky its snow, a white of its own, read beige. So
its albedo is the ground snow's (`da_snow_albedo_open` x `DA_SNOW_TINT`) times what the snow's code does to the frame's
light: the light of the sky's zenith and of the sun (on half of a crown's snow) on a level place of the ground's snow
over the same light on a plant, by the ground's own functions, held under the encoding's one with its hue kept. One
colour a frame, worked out by the vertex shaders, for every distance step: the leaves, the wood, the flowers and the
billboards. It is mixed over the plant in the G-buffer's encoding, which the light multiplies, under the crown's far
shade but not its green light; a snowed leaf lets through the least the foliage's codes hold and is as dull as snow.
On the leaves it lies in clumps: the chance is the snow x the facing up (a needle sprig's mostly by the crown's normal,
before the wind), and a leaf takes it whole or not at all by the draw of its cell of 0.3 m at rest in its model
(`shrub_snow_draw`, `shrub_snow_cap`: the mean over the cells is the chance), so a conifer's branch is white caps over
dark needles; an even wash of the same mean turned the crowns to beige cotton. The billboards' bake takes the same
leaves and lays the snow in a neutral grey, its share of a texel beside the foliage's (`TREES.md`).

**Where they sit.** A bush's flowers, fruits and catkins sit at its leaves' places, as a tree's do (`TREES.md`, "Flowers,
fruit and catkins"): `bloom_m2` and `catkin_m2` say how many a square metre of the crown's surface bears, counted on the
photographs, so a small bush and a large one of a species bear alike; `bloom_place` says whether they are a twig's end or its
axils, `bloom_from` the share of the bush's height they start at. Flowers at the twigs' ends stand on the crown's outside: a leaf's
place bears one by the cube of its share of the sky, the sum over the crown kept. (Without them `bloom_share` and `catkin_share` say the share of the
leaves' places that bear one.)

**Flowers.** A rose's, a honeysuckle's or a pea flower is drawn as itself. An inflorescence is drawn floret by floret
at the real size of its flowers (`da_shrub_bloom.ps`, "Inflorescences"): `bloom_size` is its length or breadth,
`bloom_floret` a flower's diameter in metres, `bloom_width` the breadth of a long one over its length. A raceme, a
panicle and a male catkin set them in rows round the axis (a bird cherry's loose, a lilac's close over its side axes),
open ones below and buds at the tip; a corymb on a spiral; an elder's umbel in five sprays; a guelder rose's lacecap a ring of
sterile flowers round the small fertile ones. Every floret has its petals, its centre and its own shade; as it nears a
pixel the florets merge into the head's even colour. The trees' flowers are drawn by the same shader (`TREES.md`).

**Fruits.** Ripeness runs 0 .. 0.7 while a fruit grows (full size by 0.6) and 0.7 .. 1 while it colours: a fruit
stays green until its last weeks (a third of its time, two weeks at least - the `ripe` key's 0.7 point), and the
berries of a bunch colour one by one. A site flowers or fruits only while its species' share is above zero (an
early bush's lowest-ranked sites stand below a zero share and flowered out of season). A bloom element is the larger
of the species' flower and fruit (`bloom_size`, `fruit_size`); each draws at its own size, `fruit_size` being the
fruit group's own outline without its stalks: a single fruit's length, a pair's or a corymb's breadth, a raceme's
or a panicle's length (drawn at the flower's, a dog rose's hip was three times a leaflet).

**How many fruits.** `fruits` is a group's layout - the most it holds -, not what it carries: the season key
`fruit_keep` is the share of a group's fruits there today (the fruits its flowers set, then what the birds leave
through the winter), `crop_spread` how far one bush's crop falls short of the best one's (a hash of the bush picks
1 .. 1 - spread), and `shrub_fruit_keep` multiplies the two. A group's pixel shader drops each fruit of its layout
whose hash is past that share - its place in the group left empty, the others' sizes kept -; a site of one fruit (a
hip, a drupe, a pod) loses it whole, its share of the sites dropping instead. Snow lies on a flower's or a catkin's upper side, never on a fruit group or a pod (their quad
turns to the eye: from above every one of them read as snowed over, a hawthorn's haws pink-white). Without the key a
species keeps all it sets; only the common hawthorn has its own (Commons pack of 16.10.2026, 36 winter, 46 autumn and
40 summer photos of *Crataegus monogyna*): a corymb ripens half of its eight haws, a quarter of the corymbs none
(`fruit` 0.75), one bush laden and the next with a few clusters (`crop_spread` 0.7), and the thrushes leave 70 % by
mid-December, 45 % by late January, a fifth by March, the frosts darkening them maroon by January (`ripe` 1.85; with
every one of its corymbs full, every twig of a January hawthorn was red).

A **fruit group** is laid out in three dimensions by the inflorescence it came from (`bloom_shape`) and drawn whole
by the pixel shader, a layout of `fruits` of them (up to 64) and the share it carries (below), facing the camera
with its depth toward the eye: a
corymb's flat-topped disc on Vogel's spiral (guelder rose, hawthorn, alder buckthorn); an elder's cyme, five rays
each ending in a small dome of berries, turning over as they ripen (`umbel`); a raceme's or a berry panicle's
fruits round their axis by the golden angle, the biggest at the base (bird cherry, serviceberry, currants, red
elder) and a false indigo's dense spike of small pods (8 mm, a twelfth of the spike's length) standing; a lilac's
pyramid of beaked capsules standing out and up; a spindle's one to a few capsules (`fruits` at most, five at most;
most cymes one to three) on short stalks forking apart from the end of a long thin stalk hanging from the twig, 1.3
times the group's breadth; one hip, plum, raspberry or gooseberry on its stalk; a fly honeysuckle's pair joined at the base; a
hazel's one to four nuts (`fruits` at most) on a short common stalk, pointing out and pressed together; a sea
buckthorn's spur crowded with stalkless berries. Groups hang lower as they fill and ripen; a single fruit or pair
(and a broom's pod) ripens on its own day round its bush's, so a raspberry cane in July has green, turning and ripe
berries. Every fruit is a lit ellipsoid of its own size (a fifth either way) on its own thin stalk from the group's
peduncle, rachis or rays; the one nearest the eye covers the ones behind, which take a soft shade near the outlines
of those in front (in their creases only: the crown's light is the leaves'). A fruit's diameter follows
its group: a corymb's about 0.6 x `fruit_size` / sqrt(`fruits`), an elder's 0.5 x, a raceme's 0.8 x `fruit_size`
/ `fruits`, a berry panicle's 0.7 x `fruit_size` / sqrt(`fruits`), a spindle's capsule 0.4 x `fruit_size`, a
pair's berries half of it, a hazelnut 0.45 x `fruit_size` long. The shapes: a hip a satin ovoid, the dark scar of
its disc at its tip inside its five broad lanceolate sepals, bent back over its shoulders (out over the rim of the
tip, then back along its sides) and green while it grows, withering to short brown stubs as it ripens; a raspberry's
or a dewberry's drupelets (`aggregate`), the colour's mean kept; a spindle's four-lobed capsule, split once ripe to
show its seeds' orange arils; a lilac's oblong beaked capsule splitting in two, a mock orange's in four; a hazelnut
in its husk, a loose leafy cup wider than the nut and as long, its rim cut into eight deep ragged teeth that stand out
past the nut's sides, the nut showing above it and between them (the husk the crown's green, browning after the nut
ripens; the nut a glossy brown then); a berry with its calyx's dark speck. A fruit under a pixel grows to one, its cover cut by the area it gained, so a group
keeps its own outline at any distance (a group's mean cover over a disc in its place read as a dotted slab). Every
part's rim - a fruit's, a pod's, a flower's, a catkin's - is cut at half its cover once the part is about a pixel and
a half across, a hard edge the jittered frames antialias, and against interleaved gradient noise only under that; a
stalk or a sepal is cut at its true width, kept where it crosses the pixel's centre (the jittered frames make a thin
one a faint line). Its ramp is the pixel's footprint across the rim (the length of the gradient of the distance to
it). fwidth's sum made the ramps about two pixels wide, and the dithered fringe on parts of several pixels was spread
into hair by the upscalers: the spindles' capsules read as moss balls, the drupes as pompoms, an elder's bunch of
two-to-three-pixel berries had a dithered rim. A fruit's surface detail
(a capsule's lobes and arils, the drupelets, a pod's seeds) fades to its mean under about eight pixels across. The
pixel shader tests every fruit and stalk of a group at each pixel inside the group's hull, so a group's cost goes
with its count: on a GeForce RTX 3070 Laptop an elder's cyme of 40 costs about ten times the old lattice's, a
guelder rose's corymb of 18 about four times, a false indigo's spike of 40 pods about as much as the elder, a hip
with its sepals about twice the old single fruit. A broom's **pod** stands out from its site, one to a site, on a
short stalk, as long as `fruit_size`: flat, six times as long as wide, a little curved, matte green while it grows, a
dull shine once ripe and brown-black (wider pods in pairs with pale hairy margins read as moths); a **cone** an egg of scales in crossing spirals, matte; a willow's **cotton** a soft ragged tuft that lets
the light through as petals do. A guelder rose's flowers are a **lacecap** (`bloom_shape = lacecap`): a flat disc
of small cream fertile florets ringed by large flat white sterile flowers.

## Console

- `r__shrubs 0|1` (default 1): the bushes drawn, or none.
- `r__trees_stats`, `r__trees_probe [ray|lowered|templates] [bushes|trees]`: the population's figures and the plants nearest
  the camera or on the view's ray (`TREES.md`, "Console").
- `r__shrubs_species_pin <name|all|off>` (QA): every bush grows that species; `all` - the bushes take the species in turn, and
  one load of a level shows every one of them.
- `r__dbg_wood 0..6` (QA): the wood's bark in false colour (`da_shrub_wood.ps`).

`r__gpu_log` adds `shrubs_bend` (the bends' pass); the bushes' draws are in the trees' rows.

## Cost

The QA rig on the player's settings (2560x1440, Vulkan, preset Extreme, ray tracing at Ultra, FXAA; an RTX 3070 Laptop), a
July noon, medians of `r__gpu_log` with the bushes drawn and not (`r__shrubs 1` and `0` in turn):

| View | Frame with and without them, ms | of it, ms |
| --- | --- | --- |
| Cordon, the village street, 2 078 bushes on the level | 17.7 / 16.7 | G-buffer 0.28, sun cascades 0.47, lamps' shadows 0.20 |
| the Marsh, a bush 8 m away, 6 653 on the level | 16.6 / 15.9 | G-buffer 0.43, sun cascades 0.64 |
| the Marsh, inside a willow thicket, 11 bushes at arm's length | 19.1 / 15.4 | G-buffer 1.70, sun cascades 1.63 |

The generated bushes before them cost 1.6 .. 4.5 ms of a frame on Cordon. The bends are 0.01 .. 0.04 ms (`shrubs_bend`), the CPU's
choice 0.2 .. 0.8 ms more (`trees_cpu`). Cordon wears 35 of the 76 models beside its 52 trees': together 615 MB of vertices, 70 MB of
leaf records and 101 MB of indices; the process takes 4.6 GB of video memory there with everything on.

## The data file

`[shrub_species_N]`: `name`, `height` and `width` (share of the height) ranges, `classes`, `dead`, `spread_days`;
`st_models` (its models in `meshes/da/shrubs`; a species without one that reads is no species); the leaves, flowers,
catkins and fruit (`leaf_kind`, `leaf_per_node`, `leaf_phyllo`, `leaf_droop`, `leaflets`, `leaflet_angle`, `bloom_place`,
`bloom_share`, `bloom_size`, `bloom_m2`, `bloom_floret`, `bloom_droop`, `bloom_width`, `catkin_share`, `catkin_m2`,
`catkin_len`, `catkin_droop`, `fruit_size`: what `da_veg.cpp` reads; the architecture keys of the DirectX renderers'
generator left the data with them in 1.7.0); the drawing keys (`leaf_outline`, `leaflet_ratio`, `translucency`,
`gloss`, `flutter`, `fold`, `underside`, `jitter`, `bloom_shape` (none, single, corymb, umbel, raceme, panicle,
pea, cone, lacecap), `petals`, `fruit_shape` (none, berry, hip, drupe, pome, nut, capsule, cone, pod, cotton,
aggregate), `fruits`,
`catkin_shape`, `bark`, `needle_density`, `evergreen`, `lobes`, `autumn_mix`); the texture keys (`leaf_tex`: the
leaf layers a, b, card and leaflet; `leaf_hull`: the near leaf's hull; `bark_tex`; `lichen`; `leaf_fit` and
`card_fit`: the squares over the elements and the clusters' leaf coverage - all written from the texture
manifests, `tools/shrubs/textures`; `young_relief`, `bark_tint`, `bark_contrast`, `bark_scale`: the bark as the
species wears it; `prickle_colour`: linear rgb; `twig_blush`: linear rgb and its share; `far_value`, `far_chroma`: the far
parts' value and chroma on their open, light top against the near leaves, 1 unless measured off - a dog rose's 0.8
and 0.7; `crop_spread`: how far one bush's crop of fruit falls short of the best one's); the season keys as
`day:value` lists (`leaf_out`, `leaf_grow`, `autumn`, `fallen`, `bloom`, `bloom_stage`, `fruit`, `ripe`,
`catkin`, `catkin_grow`, `autumn_spread`, `fruit_keep`) and the colours as `day:#rrggbb` lists (`c_young`,
`c_summer`, `c_autumn_a`, `c_autumn_b`, `c_dead`, `c_under`, `c_bark`, `c_twig`, `c_petal`, `c_centre`,
`c_fruit_unripe`, `c_fruit_ripe`, `c_catkin`). `[shrub_community_N]` (`name`, `species = id:share, ...`; the ones of the levels from 25 on),
`[shrub_levels]` (`level = community`), `[shrub_grass_community]`, `[shrub_class_community]`, `[shrub_policy]` (`max_top = CLASS:m, ...`, `min_scale`,
`spacing`, `dry_dead`, `red_community`), `[shrub_kinds]` (`key = CLASS[, dry][, red][, x:z:r:top ...]`),
`[shrub_families]` (`signature = key:x0:y0:z0:x1:y1:z1:area, ...`, the box in mm). A mod adds a species, binds its
own bush models to a class or moves a community by data alone; the mechanism names no model. Edit
`tools/shrubs/make_shrubs.py`, not the ltx.
