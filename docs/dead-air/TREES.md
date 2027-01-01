# Level trees: SpeedTree models (1.7.0)

Every placed stock tree of a kind the data names a standing tree (class `TREE`) or an oversize bush grown as a young
tree (class `YOUNG`) is drawn as a SpeedTree model of a real ChEZ species: the tree modelled in the SpeedTree Modeler,
its own game export (`meshes/da/trees/<model>.st9`) read by the engine as it is, with no converter between the
Modeler and the game. The tree stands on its stock tree's root and lean, lowered until the whole rim of its foot is
8 cm under the ground (1.5 m at most: on a slope the stock root's height left the downhill side of a wider trunk in the
air), turned and sized by its place: the species is the level's, the model the one nearest the stock tree in height and
crown form, the heading any, one tree in two mirrored, its height and breadth its own. Its wood is
the file's levels of detail, morphing from one to the next; its foliage is the file's finest level, thinned by the
engine tree by tree and continuously, by the length of a leaf on the render, so that at every distance a drawn leaf
is a real leaf of the tree on its own place. Its bark and leaves are the species' photographed layers and follow the
species' year day by day, with its flowers, fruit and catkins in their days; it sways on its stock root's oscillator and its limbs on the model's bones; it collides by
its own wood. Far out a tree is its own billboard, its eight views drawn by the engine from its mesh for the day (no
billboard atlas ships).

A species exists in the game only when it has SpeedTree models: thirty species of the Zone's forests, floodplains,
orchards and streets, 105 models (87 grown in the open, 18 in a closed stand), each species with its dead look (`<species>_dead`) and the burnt ones of the stock's
burnt trees (`_brn`, `_char`). A kind whose species has no model that reads stays stock.

The amounts this document names in lower case stand in `configs\engine\trees.ltx`, in the section of their subject,
those all plants share in `plants.ltx` beside it, and the bushes' of `SHRUBS.md` in `bushes.ltx`.

The Vulkan renderer draws these trees.

Data: `configs/dead_air_x64_trees.ltx` (written by `tools/trees/make_trees.py`, the generated tables in
`TREE_DATA.md`); the models `meshes/da/trees/<model>.st9` (made by `tools/trees/speedtree`, the format in
`tools/trees/FORMAT.md`); the leaf and bark layers in the shrubs' texture arrays (`tools/shrubs/textures`,
`TREES_TEXTURES.md`); the season day `D`: `SEASONS.md`. Sources, all under `src/Layers/Vulkan/Render`: `da_veg.{h,cpp}`
and `da_veg_internal.h` (the vegetation core: the frame's records, the latch, the culling grid, the passes, the mesh
draws' shaders and the view's cut), `da_trees.{h,cpp}` (the plants: the trees and the bushes, their placements, the
model picks, the meshes, the thinning, the draws, the trees' collision), `da_shrubs.{h,cpp}` (the bushes' data and
their species pick, `SHRUBS.md`), `da_st9.{h,cpp}` (the
`.st9` reader, no engine types), `da_trees_bake.{h,cpp}` (the billboards' bake from the mesh and the stock path's
`level_lods`). Shaders `r3/da_tree_mesh_*.vs` (`da_tree_mesh_vs.h`, `da_tree_mesh_wood_vs.h`,
`da_tree_mesh_leaf_vs.h`) under the shrubs' pixel shaders (`da_shrub_wood_solid.ps`, `da_shrub_wood_far.ps`,
`da_shrub_leaf.ps`, `da_shrub_leaf_shadow.ps`), `r3/da_tree_mesh_cut.cs` (the view's cut), `r3/da_tree_bake*` (the
bake), the stock `lod.vs` with `r3/da_tree_lod.ps` (the billboards). Hooks: `r2_loader.cpp`, `r2_R_calculate.cpp`,
`r2_R_render.cpp`, `render_phase_sun.cpp`, `r2_R_lights.cpp`, `r3_R_rain.cpp`
(`src/Layers/Vulkan/Deferred/Base`), `da_rt_scene.cpp` (the plants in the ray tracing scene). Tools: `tools/trees/`.

## The vegetation core

The trees and the bushes (`SHRUBS.md`) are one population of one module: plants drawn from `.st9` models by the same
code. They share the frame's instance records (112 bytes: the 3x4 transform, the species row, the flags - dead, tree,
the Red Forest's red needles -, the phenology offset, a young tree's spring lead, hemi and sun, the scale, the wind at
the root now and a frame back, then a tree's trunk push now and a frame back, its height and climbable top, and its
youth), one table of 128 species rows (the bushes' 0..47, the trees' 48..127: 20 profile and 16 season rows each), one
latch, one grid walk with the frustum and the occlusion test, and the same passes: the view, the sun cascades, the rain
map and the shadowed local lights within 40 m of the camera (`lamp_reach` of `configs\engine\plants.ltx`). The records are capped at 16384 a frame; a
plant past its billboard distance needs none. What sets a bush apart is its data and four rules: its limbs bend by the
axes of its model's bones (`SHRUBS.md`, "Bends"), it has no collision of its own, its billboard comes at half a
tree's height on the render, and it is gone under five pixels.

## Which models are replaced

A stock tree is a multiple-use model under an `FLOD` node of a sector hierarchy, its parts `MT_TREE_ST`/`MT_TREE_PM`
visuals - the trunk (`flora\trunk_wave`), the crown cards (`flora\leaf_wave`). The core's census keys every such FLOD
once a level (the content key of `SHRUBS.md`); the bushes take theirs first (their size policy leaves the
oversize ones), the trees the rest that `[tree_kinds]` names `TREE` or `YOUNG`:

- **TREE**: a standing tree, alive, dead, broken, burnt or anomaly-sculpted. **YOUNG**: an oversize stock bush, drawn
  as a young tree of its species. **STOCK** (logs, windfalls, stumps, debris) and any model the data does not name - a
  mod's tree - stay stock. Another compile of a known model is found by its signature in `[tree_families]`. A tree
  lying on the ground stays stock, and so does a placement whose scale (the cube root of its transform's determinant)
  is under `min_scale`. The level log counts them (`* [trees] N FLODs of tree parts, K stock trees of the data: P
  placements, S kept stock by class, L lying, T too small`).
- **The model**: a template is a species' model. A tree wears of its species' models the one nearest its stock tree:
  its height (by the logarithm of the ratio), the share of its height the crown starts at (`cb=`, weighed 0.6) and the
  crown's span over its height (`w=`, by the logarithm of the ratio, weighed 0.3); of the models within 0.22 of the
  nearest its own pick by its place's hash (`pick_model`), so trees of one stock model are trees of several. A model's
  measures are its own: its height, its lowest leaf's height and its foliage's wider horizontal span.
- **In the open or in a grove** (`find_stands`). A tree of a closed stand is another tree than one that had its light:
  a tall clean bole, a narrow crown high up, a trunk a sixtieth to an eightieth of the height, where the solitary tree
  is broad and low and its trunk a twentieth to a thirtieth. A species has models of both (`st_models`, `st_stand`),
  and a tree takes a model of its own growth: the other growth's counts 0.6 farther in height's logarithm
  (`other_growth`), so a species without one wears what it has. A tree stands in a grove when trees of 0.55 of its
  height or more stand within 0.75 of its height (4 .. 17 m) in three of the six sides round it or more; a grove's edge
  is in the open. Of the stock trees of 11 m and more that is two thirds in the Red Forest, a quarter to a third at the
  Radar, the Agroprom and the Garbage, one in twenty at the Cordon. The level's log says how many:
  `* [trees] <n> of <m> trees stand in groves`.
- **Placement**: no two trees of a model look alike. Each stands on its stock tree's root and along its trunk's axis,
  turned about it any way, one in two mirrored, 0.84 .. 1.1 of the stock tree's height (`own_height`) but no taller
  than its species grows (its tallest model and a sixth more), and its crown 0.92 .. 1.1 as wide as that height asks
  (`own_width`), all by its place's hash - the same tree in every game. The height is held within 0.6 .. 1.4 of the
  model's (`fit`).
- **Out of every pass at no cost per frame.** While the trees stand (`r__trees 1`) a replaced tree's FLOD leaves its
  parent hierarchy whole at level load: the views, the cascades, the lights, the rain map and the LOD billboards never
  meet it. Its parts stay loaded: they are the placements, the trees' wind roots (each tree sways on its stock root's
  oscillator, `FTreeVisual::wind_state`); no pass draws them. `r__trees 0` puts them back live.
- **The rays see the plants that are drawn** (`da_veg_rays`, `da_rt_scene.cpp` `da_rt_collect_plants`). A model gives two
  bottom-level structures, built from the very buffers the frame draws it from: its wood at the level the billboards are
  baked from, and its crown as one triangle a leaf - the oval inside the triangle is the leaf, and as many of the model's
  first leaves are taken as cover what the leaves' textures do. Every tree and bush is an instance of them on its own
  transform. The instance carries its species' row (`kInstPlant`, the row + 1 in its flags' bits 8..15), its own days
  early or late, its spring lead and its youth; the frame's view the vegetation tables and the snow
  (`da_veg_rt_tables`). So a traced leaf comes out, grows, colours and falls on the drawn leaf's day (`rt_leaf_day`,
  `rt_leaf_colour`, `rt_crown_light` in `rt/rt_geometry.hlsli`, kept in sync with `da_shrub_leaf_vs.h` and
  `da_shrub_common.h`); the wood wears its species' mean bark; a dead plant has no crown. They do not sway in the rays:
  the crowns and the bushes' wood are foliage, which the shadow and occlusion rays skip. A tree's trunk occludes the
  ray traced ambient occlusion from outside only (its front faces, `rt_ao.hlsl`): the drawn wood of a finer level may lie
  inside it.

## Species, communities, youth

Every level has a community of its own (`[tree_levels]`, `[tree_community_N]`: up to 16 species with their shares), by
the real place behind it: the Cordon's birch and aspen fields with the villages' apples, pears and plums, the Great
Swamps' alder carr with willows and downy birch, the Dark Valley's hornbeam and oak, the Radar's pines with spruce and
rowan, Pripyat's maples, chestnuts and poplars, Zaton's willows and black poplars. `TREE_DATA.md` has the table.
A module gives a level it brings a community of its own by a `.ltxp` patch of `dead_air_x64_trees.ltx`: a section
`[tree_community_<module>_<name>]` - any name after the prefix that is not a number - takes a free slot after the
numbered ones (64 in all), its name the section's unless `name` says another, and `[tree_levels]` names it for the level.

A placement's species (`Plants::pick_species`, by its place's hash):

- A `habitat` kind - a generic broadleaf card, most of the stock's trees - draws from the level's community by share,
  every tree for itself.
- A kind that is plainly a species (`species=`) keeps it two times out of three where the level grows that species;
  else it too draws from the level's community.
- Without a community of the level a tree is its kind's species, or draws from its kind's community (`community=`), a
  red kind from the Red Forest's (`red_community`).
- Of the community count the species that may stand for the stock tree's height (from 0.9 of 0.6 of their shortest
  model to twice their tallest: an apple stands for a taller stock tree and stays an apple's height), any where none
  does. A `conifer` stock tree draws conifers four times as often. On wet ground - the grass community under the root is
  one of `wet_ground` - the species of `wet_species` count `wet_pull` times.
- Trees stand in groups of their kind: two in five take the draw of their spot, 31 m across, instead of their own.
- A dead stock tree wears the dead look of the species it drew; a living one stays alive.

`r__trees_species_pin` overrides all of this for QA.

- **Dead** (`dead`): bare - no foliage draw -, the wood in the species' dead look. **The Red Forest** (`dead, red`):
  the pines killed in 1986 keep their dead needles all year in the species' `c_dead`.
- **Youth** `y` (0 a grown tree .. 1 a sapling): 1 for a `YOUNG` kind or a `sapling` kind, else
  `saturate((young_h1 - H) / (young_h1 - young_h0))` of the tree's height H above its root (`[tree_policy]`
  `young_h0 = 4`, `young_h1 = 10` m). It does two things:
  - **Phenological escape**: a young tree's buds break and its leaves grow ahead of the old trees' - up to
    `young_lead` days (`[tree_policy]`, 8), each tree its own 0.6 .. 1 of `young_lead * y` by its hash (no stand
    steps at once). The season table carries the leaf out, the growth and the fallen share `young_lead` days on while
    that day has more leaves on than today (season rows 3 w, 4 w, 5 w), and a young tree blends its season state
    toward them by its lead (`shrub_seas_lead`) - for its spring only: its autumn keeps the old trees' dates.
  - **Marcescence** (`marcescent`, the species' share: the oak 0.6): a tree keeps `marcescent * lerp(0.08, 1, y)` of
    its leaves withered through the winter - its last to fall by its autumn order -, from their fall to its next bud
    break, in the dead colour.
- **Flowers, fruit and catkins** (`da_tree_mesh_bloom.vs` under the shrubs' `da_shrub_bloom.ps`) grow where the species
  bears them - beside its leaves, on sites chosen among the model's leaf anchors (`Plants::pack`, at most
  6000 of each a model): `bloom_share` of them bear flowers and then fruit, `catkin_share` catkins, the flowers from
  `bloom_from` of the crown's height up. Their shapes, sizes, colours and days are the species' keys, and an inflorescence
  is drawn floret by floret at the real size of its flowers (`bloom_floret`, `bloom_width`; `SHRUBS.md`, "Flowers"); the
  trees' own are the crop - the share of the flowers that set fruit is in `fruit`, and `crop_spread` is how far one tree's
  crop lies from another's. A flower head is drawn while it is 2.5 px and more; past that the crown's billboard carries
  it. They hang on their leaf's limb and move with it.

## SpeedTree models

A species names its models in `st_models = <name>.st9, ...`, the trees that grew in the open, and `st_stand`, the
trees of a closed stand (files of `meshes\da\trees`, the format in `tools/trees/FORMAT.md`, read by `da_st9::read`). A name that is no `.st9` there is logged and skipped; a species none
of whose models is there is no species (`! [trees] data: species <id> has no SpeedTree model (st_models) in
meshes\da\trees: it is no species`), and the kinds that would take it stay stock. The models of every species a
level's trees may draw are read side by side on the task pool before the draw (`Plants::read_models_of`). A model's mesh
for a look, with its measures and its collision, comes out of the store of cooked data (`ASSETS.md`, "Cooked data"), and
its file is not opened then. What the store lacks is made by the task that read the file (`pack`, `shape`), kept, and
the model is let go at once: as the file has it it is several times its mesh, and all of them together took five
gigabytes. A change of the reader, of `make_hull`, `shape` or `pack` raises `kPlantVersion`; what of
`trees.ltx` and `bushes.ltx` they make a mesh by is a part of its recipe (`add_rules`). A file that cannot be read,
or a model under twenty centimetres tall, is refused with its reason (`! [trees] st9 <name> refused: <reason>`) and is
no model of its species. Up to eight levels of a file are kept (`kStLevels`).

**One mesh a model.** Every template of one model and one look (`same_look`: the species' `autumn_order` and what its
flowers, fruits and catkins say; a species and its variants share it) wears one mesh on the GPU, made when the model is
read (`Plants::pack`) and streamed into the shared buffers piece by piece (`build_meshes`, `gvk::FillNewBuffer`): the
vertices of every level, wood and foliage apart, in the model's metres; the
tree's size is its transform's. A vertex (36 bytes, `pack_vertex`): the position,
the wood's offset to its place at the next level (half floats), the occlusion, the flags (1 the file's binormal
mirrored; the wood's bone order off the trunk in 2 bits and its radius in 5, 0.5 cm x 2^(k/3); the foliage's 2 the
first vertex of a triangle), the normal and the texture's side (octahedral), the texture's coordinates (the wood's: the
turn round its part in 10 bits, the part's girth in 6, 1 cm x 2^(k/6), and the turns along it, a half float), and the
wood's limb (weight,
phase, sway axis's heading, length in decimetres) or the leaf's record. The indices are 32-bit, from a run's first
vertex. The triangles are let go once on the GPU: a model keeps its measures and its collision.

**The bark's size.** A part of the wood - the trunk, a limb, a twig - is a tube of its own in the file, its texture in
whole turns round it and as long as it is wide, at a scale of its own. `bark_parts` finds the parts (the triangles'
connected vertices) and each one's girth (its metres a unit of the texture times its turns, three quarters of its skin
slimmer: the bole's, not the tapering top's); a coarser level's part takes the finest level's girth by their bone. The
vertex shader lays the nearest whole number of the species' tiles round the girth, at least one, and as many along, so a
bark has its photographed size on every part and no seam. (One scale for a whole model is its twigs', most of its skin:
it drew the bark four times its size on a trunk, up to ten, and a trunk at arm's length was a blur.)

**The wood** is the file's levels (five; a small tree may have four), each running to the next one's places.

**The foliage** is the file's finest level alone, one run of vertices for every level, its leaves in the order of
their rank: `rank = (h / 2^32) * (1.5 - exposure)` with `h` the FNV-1a hash of the leaf's anchor and `exposure` the
mean of its vertices' ambient occlusion, ascending, `h` breaking ties - the exposed, outer leaves first, the shaded
inner ones last, so a tree that wears fewer leaves wears a prefix of the run. After the leaves as the file has them
the run holds every leaf again as one triangle over its texture's square (the base from u -0.5 to 1.5, the apex a
leaf's length past the tip, its plane the least-squares fit of the leaf's vertices by their texture coordinates; a
leaf whose vertices fit no plane its first three as they are). A leaf's record (32 bytes): its anchor, its limb, its
orders in the year (when it comes out and when it falls, from its height in the crown and its occlusion with the
species' `autumn_order`, and its own share), its light, its length - its farthest vertex from the anchor - and its
width over its length, its middle off its anchor (halfway from the base, the texture's v = 1 side, to the tip), and
its identity (a hash of its anchor apart from its rank: its season's share, its layer, its mirror, its flutter and its
fade into the billboard are its own on every level and in every pass). A leaf's triangles take their look from one
vertex each (the flags' 2), where the vertex shader makes it for that vertex alone.

The log says per model `* [trees] st9 <name>: L levels (wood triangles / the leaves a tree wears where the level
begins, their scale: ...), V vertices, H of N leaves of <length> m, B bones, K KB; read in r ms, its mesh built in b ms`
(`its mesh out of the store in s ms` when it was cooked before)
and then the meshes' sum (`* [trees] st9: M meshes, ... KB of vertices, ... KB of leaf records, ... KB of indices`).

## Drawing

**Levels.** A tree's level is chosen on the CPU every frame by its height on the render (render pixels at the render
height, the upscaler's input; `mesh_level`): the finest from the preset's `finest_px` on (Minimum 1200, Low 900, Default
700, High 600, Extreme 520, over `r__trees_lod_scale`), each next from `next_level` (0.45) of the one before, the last on
to the trees' far distance. Over the last quarter of a level's distances its wood morphs into the next level's (the
Modeler's own smooth change of detail: the wood's vertices run to their next level's places, a branch's ring closes).

**The foliage, tree by tree.** A tree carries `z` in its item's word (12 bits, `item_word`): the logarithm of its
height on the render, 0 where it stands two steps of `next_level` taller than the preset's `finest_px` (`kStZTop`) and rising
by a tenth at every further step. From it the vertex shader (`da_tree_mesh_leaf_vs.h`) works out how long the model's
mean leaf is on the render and thins the tree's leaves by that length (`Mesh::leaf_levels`, `leaf_px` 11 px):

- while a leaf is 11 px long or longer the tree wears every leaf as the file has it;
- past that the first leaves by rank stay, each grown about its own middle by `s` (11 px over the leaf's length),
  and `1 / s^2` of them, so the crown's covered area holds;
- the last fifth past the leaves a tree wears whole (`kStThinEdge`, `TREE_MESH_THIN_EDGE` 0.2) shrink into their
  middles instead of popping; a leaf past them is no triangle, told before anything else of it is read.

So at every distance a drawn leaf is a real leaf of the tree on its own place: no cards, no sprays, nothing hanging in
the air. The preset's column `leaves` (Minimum 0.4, Low 0.55, Default 0.7, High 0.85, Extreme 1) is the share of the
leaves a preset draws at most, each grown by its inverse square root, and the only ones the card holds
(`keep_leaves`: a mesh lists its leaves by their rank, so the share is its beginning). A change of the preset reads the
models again and makes their buffers anew between two frames (`refit`); a change of `r__trees_lod_scale` counts the
levels' leaves again (`mesh_thinning`) and builds nothing.

**The card of a leaf** (1.7.1). Most leaves are the whole square of their texture, and a leaf fills half of it: the rest was
launched and thrown away. `configs\engine\leaf_cards.ltx` holds for each layer of the leaves' textures the four-cornered
outline its leaf fits into (0.72 of the square on the mean) and a three-cornered one for a leaf drawn as one triangle,
written from the textures themselves (`tools/shrubs/textures/leaf_cards.py`, run by `build_arrays.py`). The vertex shader
puts a flat leaf's corners there (`da_tree_mesh_leaf_vs.h` `tree_mesh_leaf_card`, the flags' 4); a layer without a line, and
a leaf that the Modeler has bent, keep their own corners.

**The leaves that are seen** (1.7.1; `r3\da_tree_mesh_pick.cs`, `da_veg.cpp` `mesh_pick`, `da_trees.cpp` `plan_picks`, with
`r__trees_cut`). Beside a tree most of its crown is behind the eye or outside the picture, and a culled leaf costs its four
vertices all the same. Once a frame, before the view's cut, one dispatch asks each leaf and each flower of the view's runs
once: worn by its plant at all, inside the view's planes, not behind the vegetation stage's depth pyramid. A group is a
job of up to 2 048 pieces of one plant. What is seen goes into the run's place in one list as a word - the plant's number
in the run, 12 bits, and the piece, 20 -, and the run's indirect draws, 16 384 squares each, take their count; the vertex
shaders read the word instead of the instance (`tree_mesh_picked`). A leaf is tested where the wind and the bodies have
moved it, as its vertices will be (`tree_mesh_move`); a whole tree, here and in the view's cut, by its bounding sphere and
how far its top sways (`shrub_tree_reach`). Runs drawn as single triangles are far and small, and keep the
plain draw.

**Parts.** A level is drawn in `kStParts` (4) parts by `z`; a part's index count is what its nearest tree wears, so the
far trees of a level do not run the vertex shader for leaves they drop. A part whose nearest tree's leaf is under
`triangle_px` (16 px) long draws each leaf as its one triangle (three vertices instead of four: a far foliage's cost is its
vertices), the pixel shader cutting what reaches past the texture's square. The look of a leaf (season, layer, tint)
is worked out once a triangle, at its lead vertex, because the pixel shader's inputs are `nointerpolation`.

**Why so.** A stepped ladder of leaf scales per level pops between the levels, and a far level of branch cards on the
kept leaves reads as flakes hanging in the air a few dozen metres from the player; one continuous count and scale per
tree holds the crown's cover with no step at any distance. For comparison, trees grown from recipes with their twigs,
clusters and blobs as tiers cost 17.7 ms a frame at the street view below (trees 3.84 ms and 0.57 ms of bending, their
shadows 2.03, their CPU 1.24).

**Lists.** A tree goes into one list a frame per pass, mesh, level, mirror, whether it stands bare (dead, or its
species has no leaf on today: no foliage draw) and, in the view, whether it fades into its billboard and its part; a
list's items are a record and a word (`item_word`: the wood's morph, 8 bits; the foliage's `z`, 12 bits; the fade into
the billboard, 12 bits). A pass's lists are merged by pipeline (`draw_plan`): a group is a pipeline's run of indexed
draws - a list's wood, foliage or flowers -, each with a draw record of its own (`kRecWords` words: the mesh's first
vertex, the list's first item, the crown, the thinning; `r3\da_tree_mesh_vs.h` `tree_mesh_draw`), and the whole group is
one indirect multi-draw (`RenderIndirect` over its arguments). Inside a group the lists go by their nearest item, and
the items of a list near to far in the view (in a sun cascade from the sun's side): the depth test turns away what a
nearer crown hides before its pixel shader runs.

**Foliage depth-only in a shadow map.** The foliage of a shadow map is drawn without a pixel shader (`kListDepth`;
`da_tree_mesh_leaf_depth.vs`, `da_tree_mesh_leaf_far_depth.vs`): each leaf's card shrunk about its middle to the leaf
texture's coverage of it, so its area and the light the crown lets through are kept. In the sun's cascades always (1.7.1):
the sun's own breadth blurs what the edge of a leaf would add, and with the texture a crown over the player launched 46
million pixels into the near cascade where it launches 9 now. In a lamp's map, whose shadows are sharp, where a leaf spans
fewer than `leaf_texels` (2.5) of its texels at the plant (`leaf_depth`); the choice is held per plant and lamp, its hold dropped
once the lamp has cast no plant for `lamp_hold` (600) frames, the threshold a tenth either side of the last one, so a
plant at the edge does not switch every frame.

**Passes.** The view draws its level, morphing. Every other pass is unmorphed and draws the first part of the next
level's foliage after its own (`Mesh::pass_level`: a shadow needs no leaf of its own size). A shadow map draws every
tree from one level, the map's own and never the distance's (`mesh_caster_level`): sun cascade c level 1 + c, the
farthest cascade the last, a shadowed local light level 1 at the finest - a caster that changed its level as the eye
walked flashed its whole shadow. A shadowed local light coarsens that level by the map's texel at the plant: the level
the view would pick for the plant as tall in the map's texels, its leaves held to `lamp_leaf_texels` (1.5) texels where
the view holds them to `leaf_px` pixels, and no finer than the view would pick from the light's place; the map size
it reads is held until it changes by `lamp_size_hold` (1.25) either way (`da_veg.cpp`). The rain map draws the last
level's foliage alone, for a leafy tree.

### Where a plant's shadow ends

The shadows of the plants end at one distance in every sun cascade, by the farthest cascade the plants cast into: the way
of the shadow over the ground passes within three quarters of that cascade's size of the camera, and the plant's own
radius (270 m and the radius on Extreme). Over the last `fade_band` (15 %) of it the shadow fades: whole at the near side of
the band, none at the distance itself, so nothing appears farther out than it did and nothing appears at once. The share
is the plant's (`Population::Caster`), the same in every map: a card keeps that share of its texels, a mesh that share
of its leaves while its wood grows thin (`da_tree_stamp.ps`, `da_tree_mesh_leaf_vs.h`, `da_tree_mesh_wood_vs.h`). A
shadowed local light's plants fade the same way before `lamp_reach`.

Which map takes a plant is asked of the map (`render_sun::reaches`): a shadow falls along the light, so it lies on the
map's square exactly when the plant does, seen from the sun. The maps are therefore placed first (`render_sun::place`),
right after `r_sun.init()`. They lie ahead of the camera, and at a low sun a map covers several times its size of ground
along the light: a distance round the camera, which chose the plants before, left the far side of the near and the middle
map without them, and a tree's whole shadow came at once at some eighty metres.

### Shadows as cards

A plant's shadow in a sun cascade is a card where the cascade's texels cannot tell it from the mesh's
(`da_trees.cpp`, "Shadows as cards"; `da_tree_stamps.h`, `da_tree_stamp.vs`, `da_tree_stamp.ps`). In practice that is
the farthest cascade of the presets from Low up: the texel is 0.16 m on Default and 0.18 m on Extreme.

*The picture.* A template has `DA_STAMP_VIEWS` (16) pictures, 22.5 degrees apart round its trunk, 64 by 128 texels
each in one 16-bit depth atlas 2048 texels wide (two templates in 128 lines: 96 templates are 25 MB). A picture is
the mesh the farthest cascade would draw - its last level's wood and foliage, in the look its billboard has -, carried along the sun onto the upright plane
through the trunk that faces the sun's side. It holds how far before or behind that plane the plant stands, so the card
gives the map the plant's own depth: a crown shades itself, and nothing behind it is lit through it.

*The bake.* All the pictures stand for one height of the sun. They are baked again as a whole once the sun has climbed
or sunk by one degree (`card_turn`: a shadow's edge moves under a texel), once the season's day has moved by half a day,
when the preset's share of the leaves moves, and on `r__trees_bb_rebake`. The bake is two draws a template, sixteen
instances each, about what the farthest cascade spent on the plants every frame before; it runs on the immediate context
before the cascades' lists do (`da_trees_bake_frame`), so a card never waits for its picture and no mesh stands in for
one. It counts under `trees_bake`.

*The card.* The vertex shader takes the light's way from the map's own matrix, turns it into the model's space and
stands the plane there: a leaning, stretched or mirrored plant casts its own shadow. The two pictures nearest the sun's
side are mixed texel by texel, a share of the texels each, so a shadow turns with the sun without a step. The trunk's sway
bends the card as it bends the mesh; a limb's own sway and a bush's bend are under a texel here and are left out. The
card keeps up to 0.6 m clear of the crown it shades (`STAMP_BIAS`: the picture may be from a side eleven degrees off), and
nothing at the ground, where the shadow meets the trunk.

*What it gives* (the rig of "Cost" below, the forest village on Cordon at nine in the morning, medians of the GPU):
the far cascade 0.267 ms with every mesh and 0.215 with the cards at the eye's height, 0.262 and 0.220 from forty-five
metres above; all of the sun 2.76 and 2.65 ms. By eye the shadows are the same.

*Who takes it* (`stamp_fits`). A plant whose picture's texel is at most `card_texels` (1.5) of the cascade's, which
leaves out the near and the middle cascades everywhere and the tallest trees on Default; one that wears its template's
look (a dead bush among live ones keeps its mesh). With the sun over 70 degrees every plant keeps its mesh. The rain map and
the shadowed local lights draw meshes.

`r__trees_stats` prints the cards of each cascade beside the triangles
of the meshes left.

### The lists

The lists are made and uploaded in `da_veg_frame_prepare`, before `r_sun.run()` starts the cascades' task on a worker:
the task draws the same lists, and while they were made after it had started it could draw the frame before's lists, or
half of them, with this frame's records - the shadow of every tree gone, or a wrong mass in its place, for a frame.

### Occlusion

**The cut** (`r3\da_tree_mesh_cut.cs`, `da_veg.cpp` `mesh_cut`, with `r__trees_cut`): a group a row of the pass's
table - one run of its items, the plants of one model at one level -, a lane a plant; out of the pass's planes by its
model's bounding sphere (with a margin for the sway) it leaves the run, the survivors are packed at the run's first
item, and the cut writes their count as the instance count of the run's draws (wood, foliage, flowers) among the
pass's indirect arguments. One dispatch covers every run of a pass. The view's cut (`da_veg_cut_view`) runs inside the
clusters' second pass (`da_clusters.cpp`, `r__clusters_hzb`), after its depth pyramid is built and in the pass break
that pass makes anyway; without that pass the plants' G-buffer draws cut the view in a break of their own. Each sun
cascade's cut (`da_veg_cut_cascade`, from `render_phase_sun.cpp` on the cascade's own context) tests
against the four side planes of the cascade's projection, so a caster between the map's box and the sun still casts.
With `r__trees_occlusion` the view's cut tests each plant against the vegetation stage's depth pyramid
(`da_hzb_build_stage`: one build a frame, the clusters' second pass's or the stage's first, which the grass generation
reads as well); behind a wall, a hill or a house a plant joins no draw. Without the cut every item is drawn.

### Shading, wind and seasons

**Shading.** The vertex shaders `r3\da_tree_mesh_*.vs` fill the shrubs' pixel shaders' inputs. The wood
(`da_tree_mesh_wood.vs` under `da_shrub_wood_solid.ps` at the finest level, `da_tree_mesh_wood_far.vs` under
`da_shrub_wood_far.ps` past it and over the billboard's band) wears the species' bark by its part's turns and girth
(*The bark's size*) over the species' tile (`bark_scale`), its upper bark (`bark_tex_upper`, `bark_scale_upper`) over its zone (`bark_zone`,
`bark_zone_mode`, `bark_zone_order`; the zone's heights count from the ground round the trunk - the median of the
level's static ground at four points a hand past the trunk's ring -), its young twig's skin under the species'
`twig_r` by its bone's radius; its front faces are the outside (a mirrored placement turns the cull). The foliage
(`da_tree_mesh_leaf.vs` under `da_shrub_leaf.ps`, two-sided) is the species' leaf: its texture layer and mirror by its
identity, read at `(u, 1 - v)`, its season by its orders (`shrub_leaf_fate_of`, `shrub_leaf_grow`,
`shrub_leaf_look`), growing about its anchor, a leaf not out or fallen collapsed into it, a withered leaf's colour, a
dead tree bare. The shading normal is the blade's with the crown's share - from the crown's middle out, a little up:
a third near, a half from 15 m (`da_shrub_leaf_ps.h`). From level `r__trees_st_far` on (default 2) the foliage takes
`da_tree_mesh_leaf_far.vs` (and `da_tree_mesh_leaf_far_shadow.vs` in the shadows, so the shadow moves with the view):
no flutter, the leaf moves with its limb and the trunk alone, its motion vector by that sway.

**Wind.** The trunk sways on its stock root's oscillator (the root's state, frequency factor, gust and deviation, the
frame's wave and wind: `trunk_push` on the CPU, the downwind push per metre of height now and a frame back in the
record; `shrub_tree_sway` in the shader): `d = push h saturate(h / H)`, capped by a tanh at `da_trunk_bend_share` of
the height (0.27 up to 6 m tall, 0.18 from 20 m), the length kept by the drop, the tree motors on top. While the player
may be in the tree (the camera within 4-8 m of the trunk and 2.2-3 m up over its root) the wood up to the collision's
top moves a few centimetres at most (3 cm times 1 + 4 wind^2) and the rest sways on from there. Each limb sways from
the model's bones (`tree_mesh_limb`): across its horizontal axis with the trunk's push and on its own phase, and a
smaller nod, by its weight and length - longer limbs swing further and slower. A leaf moves with its anchor's limb and
flutters about its anchor by the species' `flutter`, more toward its tip. The same in the view, the cascades and the
lights - the shadows follow the sway -, the rain map without the limbs' sway; the previous frame's position for the motion vectors within 15 m of view depth
(`SHRUB_MV_NEAR`).

**Seasons.** The species' rows of the shared tables (`SHRUBS.md`), the young trees' spring lead, marcescence, the Red
Forest's needles, the dead trees, the snow on the wood and the leaves still on; a leaf's place in the year is its own
(its orders), the same on every level, so a level's change in autumn changes no leaf's state.

**The order.** The trees and the bushes draw into the G-buffer together (`da_veg_render_gbuffer`), a draw list a
material and level of detail, then their billboards near to far.

## The billboards

No billboard atlas ships: the engine draws every far picture of the vegetation itself, for the season's day
(`da_trees_bake.cpp`). Two atlases:

- **The trees' atlas pair**, made per level by the population: `$user$da_tree_bb` (albedo and alpha) and
  `$user$da_tree_bb_nm` (the normal in rgb, the hemisphere light in alpha: what the stock `lod.ps` reads from
  `level_lods` and `level_lods_nm`), A8R8G8B8, 4096 wide, a cell set's eight views in one row of 128-pixel cells, each
  view's uv inset by a gutter that holds the tree beyond its edges, a chain of levels down to a cell's texel. 64-pixel cells for every row when
  they do not fit 4096 lines. Beside the pair the
  bake's foliage atlas `$user$da_tree_bb_mtl` (R8G8B8A8, half their size): the share of a texel's covered samples that are
  leaves, their translucency, and the snow's share of the texel's albedo.
- **The stock path's `level_lods`**: a copy of the level's atlas whose vegetation cells are drawn again (below).

**The distance.** `R`, where the billboards begin, is where a 20 m tree stands the preset's `bb_px` render pixels tall
(Minimum 130, Low 105, Default 90, High 80, Extreme 72; over `r__trees_lod_scale`). Over its last 15 % (`fade_band`) the
billboard's alpha rises while the mesh leaves: each leaf by its own hash against the tree's fade, shrinking into its
anchor (its motion vector exact), the wood under the far bark's dither. Past `R` a tree is the two of its eight views
nearest the camera's, blended as the stock billboards are, through its own transform - its heading, its size, its
mirror (the picture's normal turned with it) - and in its stock FLOD's mean vertex light, drawn with the stock `lod`
states on the module's atlas pair by `da_tree_lod.vs` and `da_tree_lod.ps`, which writes the foliage material from the
foliage atlas, after the trees' G-buffer draws, near to far. The processor writes one 48-byte record a card
(`cards_upload`: its corner, its two sides, its two cells, its alpha and the blend); the vertices are the shader's. The
crown leans with the wind field at the plant's root, less and less down to it, and the root stands still. A cell set without its
picture yet - not baked, no room for it in the atlas, or a bake without its shaders - leaves its trees on their mesh's
last level out to the far distance until the cell is baked.

**Views from above** are not baked. The billboards begin where a tree is 72 pixels tall at the most (Extreme), about
390 m away at 1440 lines and 195 m at 720, a two-metre bush at about 78 m. A camera forty metres up looks down on such a
tree by 6 to 12 degrees and on the nearest such bush by 27, where a side view is off by the cosine of that angle: 2 and
11 percent of its height.

**A template's views.** Eight orthographic views round the trunk, 45 degrees apart, each framing the model's own outline
from that side (its wood's and its foliage's widest at the finest level, the gutter round it), the template's mesh drawn under its own vertex shaders and the bake's pixel shaders
(`da_tree_bake_wood.ps`, `da_tree_bake_leaf.ps`), unmorphed and without wind: its billboard level of wood - the
coarsest that still has every limb, the last but one of three levels and more, else the last (`Mesh::bb_level`) - and
every leaf the preset draws (the items at `z` 0), at the set's look (its trees' mean youth, the hemisphere light, dead,
the red needles, the day's species tables, the snow). The bake writes the albedo, the normal in the bake camera's view
space, the hemisphere light, whether the sample is a leaf with its translucency, and the snow's share of its albedo. Four by four samples a texel,
resolved into a staging chain - the coverage the samples' share, the rest their mean over the covered ones -, its
empty texels filled from the levels above (push-pull: the filtering meets the leaves' colours, not black). Each
level's alpha is scaled so the billboards' alpha test at the preset's reference (`r__aref_quality`) keeps the cell's
coverage (`da_tree_bake_cover.cs`). What the billboards' shaders do to a texel is taken back so the G-buffer gets what
the mesh gave it: the albedo's saturation and brightness (`r__lod_sat`, `r__lod_bright`), and the hemisphere light
over the facets' vertex light (x 3.1 as `lod.vs`, then `r__lod_hemi`). The sun is no part of the bake: `da_tree_lod.ps`
takes the leaves' sunlit side and their translucency under the frame's sun. Nor is the snow's colour: the bake lays the
snow in a neutral grey (`SHRUB_SNOW_BAKED`; `da_shrub_up.w` 1 tells the shaders of the bake), and `da_tree_lod.ps` puts the
frame's snow (`SHRUBS.md`, "Snow on the plants") in its place by its share, so no change of the light bakes anything again.

**When.** Every cell set at the level's first frame (the level log's `[trees] billboards baked` line), after a device
reset, and on `r__trees_bb_rebake`. A jump of the season past two days (a save of another day, a time skip,
`r__season`, the QA pins) takes every stale set once the day stands, within about 6 ms of the GPU a frame
(`hurry_gpu_time` of `configs\engine\tree_billboards.ltx`), the last bake drawn meanwhile. Otherwise a few views a
frame within about 0.3 ms of the GPU (`gpu_time` there, against the cost of a view measured by `r__gpu_log`'s `trees_bake`), whenever its species' season rows
changed and the season's day moved two days since its bake, or the look of all of them moved: the snow, the alpha
reference, the lod tuning, the billboards' pixels a metre at `R`, the cell's size - each a step once it moved three
quarters of one past where it stands. Camera cuts, the menu and the other temporal resets keep the bake.

**The stock path's `level_lods`.** The stock path draws thousands of vegetation FLODs (reeds, sedge, duckweed, the
stock fallen trees and debris, a mod's vegetation: the census's candidates neither population took whose parts wear a
`trees\` texture; the stock trees and bushes too while they stand - `r__trees 0`, a population that failed to load). At the level's first frame the level's atlas is copied level for level into a
texture of the engine's, and each of those models' eight cells (one set a model, its first placement standing for the
rest) is drawn again along its FLOD's own facets: the stock parts with their own geometry and transform, cut out at the
alpha reference where their shader cuts, in the albedo of their base texture - the latched season card -, unlit, four
by four samples a texel. Calibrated to Dead Air's bake as the offline bake was (`pipeline\seasons_lods.py`), once a
level: the same cells drawn with the base cards against Dead Air's own pixels give the alpha's quantile map from the
coverage and the colour's linear gains; every look is drawn through them. The copy is bound as the `level_lods`
texture's surface (`CTexture::surface_set`): `details\lod` and `render_lods` draw it unchanged; `level_lods_nm` stays
the base. Cars, ruins, rocks and every other cell keep Dead Air's pictures. It is drawn again whenever the texture
latch moves or the texture reloads, and when a population's stock models come back; a copy made again asks the
texture stream for its cards and waits for them, two seconds at most, the last copy drawn meanwhile.

The bake's entry points in `da_trees.h`: `da_trees_bb_atlas` (the atlas's names, size, cell, gutter, levels, the
templates and the cell sets, this frame's `R`), `da_trees_bb_template` (a cell set: its template, kind, species row,
the placement it was taken from, its eight views, its flags and its look), `da_trees_bb_mesh_draw` (a set's wood or
foliage drawn from its mesh) and `da_trees_bb_mark` (cleared: its cells hold its picture).

## Collision and climbing

**The collision is the drawn tree's** (`Plants::collide`, once a level load through `CObjectSpace::Edit`). Every
triangle of a tree material in the level's collision goes to the stock tree it belongs to - among the trees whose
boxes hold it, the one on whose stock trunk line (`[tree_trunks]`) it lies, else the nearest -; a replaced tree's
triangles leave, and its model's wood comes in as prisms along its hull (eight sides a chain from 15 cm, else six),
of the material and in the sector its stock trunk had. The hull (`make_hull`) is the file's
collision objects when it has any (each a chain of two rings, the lowest first), else its bones: the trunk's chain
from the root bone through the thickest child at every fork, down to 3 cm thick, and its 16 thickest limbs by volume
from 5 cm. A stock tree that stood without collision takes one only for a trunk eight centimetres thick and more, so
a sapling grove stays open. The climbable top and the trunk's radius (the push a walker gets) come from the hull. The
stock models shown again (`r__trees 0`) keep the new collision. The AI graph and the cover points keep the stock
tree's. `r__trees_probe` casts four level rays at breast height toward each probed trunk and logs where they hit.

## Console

- `r__trees 0|1` (default 1): the upgraded trees or the stock trees, live.
- `r__trees_stats`: the preset (`R`, its pixels, the leaves' share, the cascades), the trees, placements and
  templates, this frame's billboards and records, the trees per species and kind, the dead, red, sapling and growing
  trees; the SpeedTree models' meshes, this frame's view per level (trees, triangles), how many stood as their
  billboards and how many in the band, the instances of each pass, the triangles of each sun cascade and of the
  lights' lists, the view's cut (its runs), the indirect calls of each pass (view, cascades, rain, lights) and the
  items drawn depth-only, the lights' maps and whether the cascades are cut by their side planes; then the bake's
  figures.
- `r__trees_species_pin <name|off>` (QA): every tree that species, from the next level load (a load of the level that
  is up keeps its trees: give it in `user.ltx`, read before the level, or load another level).
- `r__trees_kind_pin <kind key|off>` (QA): only that stock kind is upgraded, from the next level load.
- `r__trees_probe` (QA): the ten trees nearest the camera - kind, species, distance, position, height, how deep it was
  lowered, youth, template and its model, its level and morph or its billboard, dead, red -, its trunk's wind (the stock root's oscillator, the
  push per metre of height) and its trunk's collision at breast height; `r__trees_probe ray` the ten the view's ray
  passes through, nearest first; `r__trees_probe lowered` the ten that went the deepest into the ground;
  `r__trees_probe templates` every template's species, model, height and width
  and how many trees wear it.
- `r__trees_lod_scale <0.05..20>` (QA, default 1): scales the levels' and the billboards' distances.
- `r__trees_st_lod -1..7` (QA): every tree on one level, as the level begins (its last where it has fewer); -1 by its
  height on the render.
- `r__trees_st_far 0..8` (default 2): the leaves from this level on without their flutter (`da_tree_mesh_leaf_far.vs`).
- `r__trees_cut 0|1` (QA, default 1): 0 draws every item of the view, without the view's cut - an A/B.
- `r__trees_occlusion 0|1` (QA, default 1): 0 culls the view's trees by the frustum alone.
- `r__dbg_trees <mask>` (QA): hides draws - 1 the wood, 8 the foliage, 256 the billboards, 512 every shadow map
  and the rain map; 65536 every pixel of the trees out at once (the draws' vertices, rasterizing and shader launches
  alone: their pixels' cost).
- `r__dbg_wood 0..6` (QA): the wood's bark in false colour (`da_shrub_wood.ps`, `shrub_dbg_*`; `SHRUBS.md`).
- `r__trees_bb_dump` (QA): the next frame writes the trees' atlas pair, their foliage atlas and the level's
  `level_lods` copy, every level, to `$screenshots$` (`trees_bb_<level>`, `trees_bb_nm_<level>`, `trees_bb_mtl_<level>`
  - red the leaves' share, green their translucency -, `level_lods_<level>`: DDS, and level 0 as PNG).
- `r__trees_bb_rebake` (QA): every billboard drawn again next frame, the stock path's calibration too.

The level log prints `* [trees] data: ...`, the census line, the models' lines (above), `* [trees] collision: ...`
and `* [trees] N trees of P placements, T templates, M meshes, billboard atlas WxH (C px cells), ms`; `* [trees]
billboards baked (reason): ...`, `* [lods] level_lods: ...`, `* [lods] level_lods calibrated against Dead Air's bake:
...` and `* [lods] level_lods composed: ...`. `r__gpu_log` adds `trees` (the G-buffer draws and the view's cut),
`trees_bb` (the billboards), `trees_bake` (the bakes, both atlases) and `trees_cpu` (the frame's choice and uploads);
its `[gpu.veg]` line splits `trees` into `veg_cut` (the cut with its pass break), `veg_wood`, `veg_wood_far`,
`veg_leaf`, `veg_leaf_far` and `veg_bloom`.

## Cost

The QA rig on the player's settings (2560x1440, Vulkan, preset Extreme, ray tracing at Ultra, FXAA; an RTX 3070
Laptop), a village on Cordon in July with 1104 trees of the level's species; the GPU buckets of `r__gpu_log`:

| view | frame, ms | trees G-buffer, ms | trees CPU, ms |
| --- | --- | --- | --- |
| street, trees 17-60 m ahead | 24.5 | 2.02 | 0.32 |
| the same view with the stock trees drawn (`r__trees 0`) | 24.0 | - | - |
| the street from its end | 24.3 | 2.06 | 0.34 |
| 60 m on | 22.4 | 2.45 | 0.25 |
| 150 m on, among the trees of the field | 22.1 | 2.38 | 0.23 |

At the street view 130 trees stand in the view with about 1.03 million triangles: level 0 7 trees and 539 187
triangles, level 1 14 and 208 000, level 2 52 and 231 032, level 3 37 and 51 068, level 4 20 and 5 538. The trees'
G-buffer cost is vertex bound: a culled leaf vertex costs about a quarter of a kept one, which is why a level is drawn
in parts and a far part's leaves are triangles. Cordon's species are 46 meshes, a species' variants wearing its own:
about 480 MB of GPU buffers (vertices 378 MB, leaf records 43 MB, indices 62 MB), read and built in under 8 s of the
level's load. The 105 models are 2.2 GB on disk and 0.74 GB in the
content bundles, which compress them (`CONTENT_BUNDLES.md`, *Compressed kinds*).

Beside a plant (1.7.1; Jupiter, a July noon, the eye in a bush at 1.2 m and between trees at 3 m, the same settings): the
foliage's share of the frame went from 6.0 to about 4.3 ms, the frame in the bush from 24.2 to 21.8 ms. Of it, in
milliseconds: the leaves' G-buffer 1.5 to 1.0 and the flowers' 0.4 to 0.3 by the pick, which costs 0.1 itself, and the
sun's near cascade 1.5 to 0.9 by the depth-only leaves; the trimmed cards took a tenth of both before that.

A thicker trunk costs nothing to draw: the same wood and leaf budgets stand behind it. Against the set before it (thin
trunks, 89 models) the same four views of the Cordon take 18.4, 18.1, 17.7 and 16.4 ms where they took 18.5, 18.2, 17.4
and 16.1, the trees 1.2 .. 1.7 ms of it where they took 1.2 .. 1.5; the level wears 52 meshes instead of 46 and reads them
in 5 - 6.5 s. The densest grove of the Red Forest (1 445 trees, 743 of them in groves, 37 meshes) is 18.2 - 18.5 ms, the
trees 2.2 - 2.5.

## Checking a model

A model is accepted when, by `tools/trees/speedtree/st9_info.py` (it thins the foliage the way the engine does), its
crown's foliage hides as much of the crown's body as its species does (`full` in `habits.py`, within 5 %; 60 % of a
robinia, two thirds of a birch or a pine, 80 % of a lime, 90 % of a horse chestnut), from the side and from
the ground, at every level a view draws - a tall, wide crown that wears its most leaves (`MOST_LEAVES`) hides less, half
of its body at the least; its wood is 25 000 triangles at most at the finest level
(`tools/trees/speedtree/levels.json`, `build_st.py` ending with 1 over it); and a leaf of it is 1/233 of the tree's
height or longer, so that the nearest tree wears every leaf (`st9_info.py` ends with 1 on a shorter one: the thinning
has no nearer tree to ease on). How a model is made:
`tools/trees/speedtree/README.md`.

On the QA rig a species is checked in one command and one run of the game of about two minutes,
`tools\qa\Run-TreeModelQa.ps1 -Species <id> [-Baseline <overlay>]`, on the player's settings: the species pinned
(`r__trees_species_pin`), the scenario `tools/qa/water/tree_look.lua` on the save `trees` through `Run-WaterQa.ps1` -
shots 25 m forward with and without the trees' shadows (`r__dbg_trees 512`) and with the stock trees (`r__trees 0`),
then 60 and 150 m, and the last with the season pinned to day 285 -, and a second run at a baseline overlay when one
is given. `tools/qa/trees/tree_model_report.py` tables each shot's `r__gpu_log` buckets and
the trees and triangles per level, and with `--budget` ends with 1 when a working-tree shot without `r__dbg_trees`
passes its limits (`BUDGET`: frame 29.0 ms, `trees` 2.9 ms, the trees' shadows 0.6 ms, `trees_cpu` 0.5 ms - the
oak's own numbers with a margin; a run's first shot, taken while the level warms up, is not judged); `--sheet`
lays the runs' shots side by side.

## The data file

`[tree_species_N]` (N up to 80): every key of a shrub species (`SHRUBS.md`) and the trees' own - `st_models` and
`st_stand` (the species' SpeedTree models of the open and of a closed stand, `.st9` names in `meshes\da\trees`), `autumn_order` (the height's and the shade's weights)
or `autumn_inside` (0/1), `bark_tex_upper`, `bark_zone`, `bark_zone_mode` (`share`, `height` or `age`),
`bark_zone_order` (`fissures` by default; `ridges`), `bark_scale_upper` (the upper layer's tile scale, the lower's by
default), `marcescent`, `twig_r` (the radius in metres under which the wood wears the young twig's skin, default 0).
`[tree_community_N]` and `[tree_community_<name>]` (`name`, `species = id:share, ...`), `[tree_levels]` (level = the community its trees take), `[tree_policy]` (`min_scale`, `young_lead`, `young_h0`, `young_h1`, `red_community`, `wet_ground` - grass
communities -, `wet_species`, `wet_pull`), `[tree_kinds]` (`key = TREE|YOUNG|STOCK[, dead][, red][, conifer][,
sapling][, habitat][, species=<id>|community=<name>][, h=<m>][, cb=<m>][, w=<m>]`: `habitat` a tree of its level's own
community; `h` the stock model's height, `cb` its crown's base and `w` its span, which pick its
model), `[tree_trunks]` (`key = x y z r, ...`: the stock trunk's centre line and radius from the root up
in model space, metres - the line the collision finds the stock trunk's triangles along), `[tree_families]`
(`signature = key:x0:y0:z0:x1:y1:z1:area, ...`, the box in mm). Edit `tools/trees/make_trees.py`, not the ltx. `min_scale`,
`young_h0`, `young_h1` and `young_lead` stand in `[engine_trees]` of `configs\engine\trees.ltx`; a module's line in
`[tree_policy]` goes before them.

<!-- tree data: tools/trees/make_trees.py -->
## Data

`configs/dead_air_x64_trees.ltx` is written by `tools/trees/make_trees.py` (never edit the ltx) from the census `tools/trees/data/tree_kinds.json` (`tools/trees/census_trees.py`: the engine's keys on the raw levels, parity with every `[shrub_kinds]` key and `[shrub_families]` row) and the species research (`tools/trees/data/tree_photo_colours.json`) and the texture layers (`tools/shrubs/textures/out/tree_layers.json`). 72 species (`[tree_species_N]`: 30 of the research, 12 burnt variants `_brn`/`_char`, 30 dead variants `_dead`), 37 communities, kinds: STOCK 24 (515 placements), TREE 313 (19189 placements), YOUNG 48 (773 placements). Tables, rules and the keys beyond the shrubs': [TREE_DATA.md](TREE_DATA.md).
<!-- end of tree data -->
