# Grown tree file `.dtgr`, version 3

A `.dtgr` file is a whole tree grown in a tree modeller: every piece of its wood as a polyline with radii, every leaf
as it was grown. The converter (`tools/trees/grove/convert`, Go) writes it from The Grove's raw export
(`tools/trees/grove/grow.py`), `tools/trees/grove/build_grown.py` converts every species' variants into the
asset source's `gamedata/meshes/da/trees/<variant>.dtgr`. The engine reads it (`da_shrub::read_grown`), fits it to a
stock tree it stands in for (`fit_grown`) and grows nothing of its own wood on it (`generate_grown`: the crown field
from its leaves, its flowers, fruits, catkins and cones on its leafy shoots by the species' keys).

Little-endian, model space: metres, y up, the trunk's foot at the ground at the origin (the trunk goes on a little
below it). In this order:

| Part | Size | Content |
|---|---|---|
| Header | 32 B | `<4s7I`: magic `DTGR`, version 3, axes, points, leaves, flags (0), reserved (0), reserved (0) |
| Axes | 24 B each | `<iIfIII`: parent, level, attach, first point, points, flags |
| Points | 16 B each | `<4f`: position, radius |
| Leaves | 52 B each | `<3f3f3fffIf`: base, direction, side, length, width, axis, s |

- A file is exactly the sum of its parts: `32 + 24 axes + 16 points + 52 leaves` bytes.
- **Axes**: axis 0 is the trunk, a root: parent -1, level 0. Every other axis has a parent with a lower number than
  its own and a level of 1..3 (1 the limbs, 2 the branches, 3 the twigs and the current shoots); another root (a
  second stem) is allowed. `attach` is the arclength on the parent where the axis starts; it has two points or more.
  Flag 1 is dead wood: drawn, no leaves. Flag 2 is a root: drawn bare in the trunk's bark, still in the wind, no
  collision.
- **Points** run from the axis' base to its tip; a radius is in (0, 2) m and does not grow along the axis (the
  reader takes the smaller of two neighbours for a segment's end). A living tip of 3.5 mm or more ends in a rounded
  cap of three points (no open cut).
- **Leaves**: `base` is where the petiole starts, `direction` the unit midrib towards the tip, `side` a unit vector
  across the blade with `cross(direction, side)` its upper side; `length` and `width` in (0, 1) m are the blade's
  extent along those; `axis` the wood it grows on, `s` its arclength there. The layer the leaf wears is its species'.
- The reader refuses a file whose part is out of its range: a position 100 m or more off the origin, an axis or a
  leaf on no axis, more than a million axes or four million points or leaves.
- Version 3 made flag 2 a root. A file of another version is
  refused and the stock trees stand: the DirectX renderers read version 2 alone, the Vulkan renderer version 3 alone.

## The converter

`build/trees/grove_convert.exe` (`go build -trimpath` in `tools/trees/grove/convert`; `build_accel.ps1` and
`build_grown.py` build it) makes a game-ready tree of a raw export:
`grove_convert [-wood-tris 25000] [-dead-r 0.006]
[-tufts 0.1] [-leaf-len 0.08] [-leaf-aspect 2] [-leaf-scale 1] [-leaf-keep 1] [-leaves-per-m 0] [-leaf-grow-cap 1.6] [-leaf-reach 0.05]
[-root-flare 0.6] [-roots 6] [-root-reach 4.5] [-dbh-ratio 0] [-limb-ratio 0] [-stats <file>] <raw.json> <out.dtgr>`, or every tree of a list at
once on every core: `grove_convert -jobs <jobs.json> [-threads N]`, the list a JSON array of jobs with the same keys
(`raw`, `out`, `stats`, `wood_tris`, ... with underscores), one line of JSON a job printed as it ends (`raw`,
`seconds`, `error`); a tree's file and stats do not depend on what runs beside it:

- **Budget.** The wood is at most `-wood-tris` triangles (25000) as the engine draws it for a viewer at the trunk
  (2 m off, 1.7 m up; each segment by the sides its radius on the screen takes there - 32 from 26 px, 16 from 6.57,
  8 from 1.5, else five; a branch's 16 at the most from 2.62 px, a twig's eight - at 771 px a metre a metre away);
  the foliage is at most `-leaves-per-m` leaves a metre of the tree's height.
- The branches that may be kept are the living ones and the dead ones from `-dead-r` (m) at the base, each under a
  kept parent. The trunk and its roots are kept; then, while they fit, the branch that shows the most for its
  triangles among those on kept wood: the foliage of the twigs whose feet are nearest it, its own silhouette (length
  by diameter) and its descendants'.
- The thickness (a recipe's `dbh_ratio`, `-dbh-ratio`: the species' breast-height diameter a metre of height, 0 never
  thinned; `limb_ratio`, `-limb-ratio`: the first-order branches' median base diameter over the trunk's at breast
  height, 0 as grown): The Grove's trunk is as thick as the tips above it make it - a tree grown alone carries many
  more tips than one grown in a stand -, and its limbs come out thinner against the trunk than in laser scans of real
  trees (quantitative structure models of Wytham Woods, Belgian hedgerows and harvested Belgian trees: silver birch
  0.155, pedunculate oak 0.08, Scots pine 0.114, sycamore 0.082, black alder 0.164, ash 0.125; a recipe of the same
  genus takes its value). Every radius is scaled by a factor that runs, on a logarithmic scale of the radius, from one
  at the living tips' median radius (the tips keep their grown size) through the limbs' factor at the median base
  radius of the first-order branches a metre long or more (from half to three times, never so much that a thicker
  radius comes out thinner) to the trunk's at its breast height (thinned where its diameter passes `dbh_ratio` times
  the tree's height), held beyond either end - the stats' `limb` and `thin`, 1 where nothing changed.
- Each polyline is simplified (Ramer-Douglas-Peucker: a branch within its local radius, 1 cm and a fiftieth of its
  length at the least; the trunk within half its radius, 8 mm at the least); the radii are kept as grown (0.8 mm at
  the least).
- An axis' level: 1 for a base of 4 cm and more, 2 from 1.2 cm, 3 below; never below its parent's, the trunk 0.
- The foliage: each twig's leaves at the size of the layers the engine drew them with before (`-leaf-len` the
  median length, m; `-leaf-aspect` length over width; a conifer's needles gathered into tufts of `-tufts` m, which
  keep their area; `-leaf-scale` beyond that), `-leaf-keep` of them evenly along every twig, at most `-leaves-per-m` a
  metre of the tree's height (the area of the rest kept by up to `-leaf-grow-cap` squared; 0.99 m at the most).
- The leaves taken: the twigs that grow on the kept wood (their feet within 3 cm of it: their branch was kept) first,
  as many - evenly in a space-filling (Morton) order of their feet - as hold the budget, then, while it is not held,
  the nearest of the others. Each leaf stays where The Grove grew it, on the living wood kept nearest it; one farther
  than `-leaf-reach` (m) from that wood is drawn along the way to it to that distance, so that no leaf stands in the
  air.
- The roots (a recipe's `roots`: `flare`, `count`, `reach`): the trunk flares toward its foot - 1 + `-root-flare` times
  thicker at the ground than above the flare, which rises two and a half radii at breast height (25 cm at the least)
  - and goes on 30 cm into the ground; a trunk of 2.5 cm radius or more at breast height has `-roots` surface roots (one
  more or less), each `-root-reach` breast radii long (two fifths either way), a third to a half as thick as the
  trunk at breast height and tapering to a quarter of that, leaving the flare round the trunk at about even angles,
  running out along the ground with its top over it near the flare and going into it, flag 2.
- `-stats` writes the variant's height, wood axes by level, its wood triangles, the branches kept, the foliage area,
  the leaves, their growth, the share of all leaves on twigs that grow on the kept wood (`leaves_on`), and how far the
  leaves are from the wood kept (median, 90th percentile).

# SpeedTree model `.st9`

A species may wear trees modelled in the SpeedTree Modeler beside its grown trees: `st_models = <model>.st9, ...`
(the extension written out) beside `models`, which names grown trees (`.dtgr`) alone, and `st_replaces = <grown model>,
...`, the grown models the SpeedTree ones stand for. When every model of `st_models` reads, the Vulkan renderer leaves
the grown models of `st_replaces` out of the species; when one is missing or refused, the species keeps all its grown
models beside the SpeedTree models that read, and the log says so. A `.st9` name in `models` is no grown tree: it is
logged as an unknown model and skipped. The engine reads the Modeler's own game export - no
converter stands between the Modeler and the game (`da_st9::read`, `src/Layers/Vulkan/Render/da_st9.{h,cpp}`), and
draws it as a mesh with its own levels of detail; what the tree looks like stays the species': its bark and leaf
layers, its year, its snow.

**The export.** `SpeedTree_Modeler.exe <tree>.spm -export_game <model>.st9`, with no options file (the Modeler reads
none of a preset's keys for this format from the command line): the file is left-handed with y up, as the engine is,
in the scene's units, every dynamic level of detail of the tree in it and no billboard. The textures the export writes
beside the file are not shipped. `tools/trees/speedtree` holds the recipes the trees are made from and the leaf
meshes.

**The file** (little-endian; the Modeler 10 writes version 10.x):

- 16 bytes `SpeedTree9______`, then the root table. A *table* is a `u32` count and that many `u32` offsets from the
  table's own start, each to a field; an *array* is a `u32` count and its elements; a *table array* is a table whose
  fields are tables; a *string* is a `u32` length that counts its terminating zero, and its bytes.
- The root's fields the engine reads: 0 and 1 the version (`u32` major, minor), 2 the extents (`6f`: the lower and the
  upper corner), 3 a table whose field 1 is the scene unit in metres (`f32`, 0.3048 for the Modeler's feet), 5 the
  levels of detail (a table array, the finest first), 6 the billboard (a table: a flag - four bytes, 0 or 1 - the last level is a billboard,
  a flag it has a view from above, `u32` its side views), 7 the collision objects (a table array: `3f` a position, `3f`
  a second position, `f32` a radius, a string of user data), 10 the materials (a table array: a string name, the flags
  two-sided, normals flipped on the back and billboard, a table array of maps - a flag used, a string path, `4f` a
  colour), 20 the bones (an array of 36 bytes: `u32` id, `u32` parent, `3f` start, `3f` end, `f32` radius). The
  lightmap size (11), the texture packer's name (12) and the wind tables (15) are not read: the wind is the game's.
- A level of detail is a table of three arrays: the vertices (144 bytes each), the indices (`u32`, triangle lists) and
  the draw calls (16 bytes: `u32` material, `u32` holds camera-facing geometry, `u32` first index, `u32` index count).
- A vertex, 36 fields of four bytes: the anchor (`3f`), the offset (`3f`), the offset at the next level of detail
  (`3f`), the normal, the tangent and the binormal (`3f` each), the texture coordinates (`2f`), the lightmap's
  (`2f`), a colour (`3f`), the ambient occlusion (`f32`), the blend weight of a branch's seam (`f32`), the branch
  wind of the first and of the second level (`3f` each: the place along the branch, its direction packed, the
  weight), the ripple weight (`f32`), camera-facing (`u32`), the bone (`u32`).

**What the engine makes of it.**

- A position is `(anchor + offset) * unit`. The wood's levels are the file's: between two levels a wood vertex's
  offset runs to the next level's (the Modeler's smooth change of detail: a branch's ring closes).
- The foliage's levels are the engine's, made from the file's finest level alone; the foliage of the other levels is
  not read, and a model has as many levels as the file has. Each leaf has a rank: with `h` the FNV-1a hash (32 bit,
  offset basis 2166136261, prime 16777619) of the twelve bytes of its anchor's three floats as the file stores them
  and `exposure` the mean of its vertices' ambient occlusion, `rank = (h / 2^32) * (1.5 - exposure)`; the leaves are
  ordered by rank, ascending, `h` breaking ties, so the leaves a level keeps are the first of that order. Level `e`
  scales each of its leaves by `s[e]` (1, 2.4, 4, 6.5, 10.5, and 1.6 times the one before past it) about the
  leaf's middle - halfway between its base and its tip - and keeps the share `min(1, c / s[e]^2)` of them, `c` 1 for
  a leaf level and the species' leaf cover over its card's (`leaf_fit`'s fourth value over `card_cover`) for a card
  level - from level 1 on (`r__trees_st_card`), where a kept leaf wears the species' branch card (the third layer of `leaf_tex`) on a quad of
  the card's proportions (`card_fit`: its width over its length) and the leaf's area times `s[e]^2`; a species without
  a card keeps its leaves there and `c` 1. A preset draws its share of a level's leaves (0.5 Minimum .. 1 Extreme),
  their scale divided by its square root. Toward the next level (the morph `m`) a leaf the next level drops shrinks to
  `s[e] * (1 - m)`, a kept one grows to `s` with `s^2 = s[e+1]^2 - (s[e+1]^2 - s[e]^2) * (1 - m)^2`: the foliage's
  area stays. Toward the first card level a leaf turns into its card when `m` passes the leaf's own hash. The last
  level does not change toward another.
- A triangle's front is the side `cross(p1 - p0, p2 - p0)` points to, the file's numbers taken as they are: the wood's
  outside. The binormal is the file's and not the cross product of the other two: a leaf's is mirrored with its
  texture, so a vertex keeps the sign.
- A draw call of a two-sided material is foliage, any other is wood. Foliage vertices that share an anchor are one
  leaf: the anchor is where it hangs. Camera-facing geometry and a billboard level are not drawn: the far tree is the
  engine's own billboard, baked from the model's mesh at its coarsest level that still has every limb (the last but
  one of three levels and more), so the last of five levels may thin its limbs for the far shadow cascade and the
  rain map.
- The wood wears the species' bark (`bark_tex`, `bark_tex_upper` over the species' zone) by the file's texture
  coordinates, u round the stem and v along it. A leaf wears the species' leaf layers: its texture coordinates are
  the layer's square as the Modeler shows a texture, v up, so the engine reads the layer at `(u, 1 - v)` - the blade's
  base at v = 1, its tip at v = 0, the midrib at u = 0.5. The maps the file's materials name are not loaded.
- A leaf's place in the species' year (which leaves are out, which are down, which turn first) comes from its
  anchor's height in the crown and its ambient occlusion as a grown tree's leaf takes it from the height and the
  shade. Its own share of that, its texture layer, its mirror and its flutter come from its identity, a second hash of
  its anchor apart from its rank: a leaf is the same leaf on every level and in every pass.
- The wind is the game's, and the sway is worked out from the bones, never from the vertex's wind fields (their
  packing is the Modeler's own business and changes with it). The trunk is the chain of bones from the root that keeps
  its thickest child at every fork; any other chain is a limb. A vertex sways with its bone's limb: by how far along
  the limb it is (the path over the bones from the limb's foot, as a share of the limb's longest path, squared), with
  the limb's own phase, across the limb's direction and a little up and down. A leaf takes its anchor's values and
  flutters from its base to its tip by the species' `flutter`. A file without bones sways as one tree.
- The collision is the file's collision objects when it has any (a capsule between the two positions, a sphere where
  they are one), else its bones: the trunk's chain and its thickest limbs, as a grown tree's hull.
- A file is refused, with its reason in the log and the species' trees left as they were, when its token or major
  version (9 or 10) is another, a table, an array or a string runs past the file, it holds no level of detail or more
  than eight, a level more than four million vertices or twelve million indices, an index or a material out of
  range, a number that is not finite, a unit outside 0.001 .. 100 m, or a position 100 m or more off the root.

**How a tree is modelled for the game** (`tools/trees/speedtree/README.md`): the leaf materials two-sided, never
atlased (the material's `Atlas` 2) and without colour variations (each variation is a draw call of its own), their
cutout mesh `leaf_flat.obj` (one blade over the texture square, two triangles); the bark one-sided and wrapping; the
leaves single, each on its twig.
