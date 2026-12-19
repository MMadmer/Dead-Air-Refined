# SpeedTree model `.st9`

A species wears trees modelled in the SpeedTree Modeler: `st_models = <model>.st9, ...` (the extension written out;
`st_stand` names the trees of a closed stand), files of `gamedata/meshes/da/trees`. A species none of whose models is there is no species: the log says so, and the
kinds that would take it stay stock. The engine reads the Modeler's own game export - no converter stands between the
Modeler and the game (`da_st9::read`, `src/Layers/Vulkan/Render/da_st9.{h,cpp}`) -, and draws it as a mesh with its
own levels of detail; what the tree looks like stays the species': its bark and leaf layers, its year, its snow.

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
- The foliage is the engine's, made from the file's finest level alone; the foliage of the other levels is not read,
  and a model has as many levels as the file has. Each leaf (below: the foliage vertices that share an anchor) has a
  rank: with `h` the FNV-1a hash (32 bit, offset basis 2166136261, prime 16777619) of the twelve bytes of its anchor's
  three floats as the file stores them and `exposure` the mean of its vertices' ambient occlusion,
  `rank = (h / 2^32) * (1.5 - exposure)`; the leaves are ordered by rank, ascending, `h` breaking ties - the exposed
  leaves first, the shaded inner ones last. Every level of the wood draws the same leaves, thinned tree by tree and
  continuously by the length of the model's mean leaf on the render (`docs/dead-air/TREES.md`, "Drawing"): while a
  leaf is 11 px long or longer the tree wears every leaf; past that it wears the first `1 / s^2` of them by rank, each
  scaled by `s` (11 px over the leaf's length) about the leaf's middle - halfway between its base and its tip -, so
  the foliage's area stays, and the last fifth past those shrinks into its middle instead of popping. A preset draws
  its share of the leaves at most (0.5 Minimum .. 1 Extreme), each grown by the inverse square root of the share. Far
  enough (a leaf under 16 px) a leaf is drawn as one triangle over its texture's square.
- A triangle's front is the side `cross(p1 - p0, p2 - p0)` points to, the file's numbers taken as they are: the wood's
  outside. The binormal is the file's and not the cross product of the other two: a leaf's is mirrored with its
  texture, so a vertex keeps the sign.
- A draw call of a two-sided material is foliage, any other is wood. Foliage vertices that share an anchor are one
  leaf: the anchor is where it hangs. Camera-facing geometry and a billboard level are not drawn: the far tree is the
  engine's own billboard, baked from the model's mesh at its coarsest level that still has every limb (the last but
  one of three levels and more), so the last of five levels may thin its limbs for the far shadow cascade.
- The wood wears the species' bark (`bark_tex`, `bark_tex_upper` over the species' zone) by the file's texture
  coordinates, u round the stem and v along it. A leaf wears the species' leaf layers: its texture coordinates are
  the layer's square as the Modeler shows a texture, v up, so the engine reads the layer at `(u, 1 - v)` - the blade's
  base at v = 1, its tip at v = 0, the midrib at u = 0.5. The maps the file's materials name are not loaded.
- A leaf's place in the species' year (which leaves are out, which are down, which turn first) comes from its
  anchor's height in the crown and its ambient occlusion (the weights of the height and of the shade, the species'
  `autumn_order`). Its own share of that, its texture layer, its mirror and its flutter come from its identity, a second hash of
  its anchor apart from its rank: a leaf is the same leaf on every level and in every pass.
- The wind is the game's, and the sway is worked out from the bones, never from the vertex's wind fields (their
  packing is the Modeler's own business and changes with it). The trunk is the chain of bones from the root that keeps
  its thickest child at every fork; any other chain is a limb. A vertex sways with its bone's limb: by how far along
  the limb it is (the path over the bones from the limb's foot, as a share of the limb's longest path, squared), with
  the limb's own phase and the trunk's push, across the limb's direction and a little up and down, a longer limb
  further and slower. A leaf takes its anchor's values and
  flutters from its base to its tip by the species' `flutter`. A file without bones sways as one tree.
- The collision is the file's collision objects when it has any (a capsule between the two positions, a sphere where
  they are one), else its bones: the trunk's chain and its thickest limbs.
- A file is refused, with its reason in the log (a kind whose species has no other model that reads stays stock), when its token or major
  version (9 or 10) is another, a table, an array or a string runs past the file, it holds no level of detail or more
  than eight, a level more than four million vertices or twelve million indices, draws of more indices than their
  level holds, or no wood, an index or a material out of range, more than 16 384 bones, a number that is not finite,
  a unit outside 0.001 .. 100 m, or a position or a radius 100 m or more. The engine also refuses a model under half
  a metre tall.

**How a tree is modelled for the game** (`tools/trees/speedtree/README.md`): the leaf materials two-sided, never
atlased (the material's `Atlas` 2) and without colour variations (each variation is a draw call of its own), their
cutout mesh `leaf_flat.obj` (one blade over the texture square, two triangles); the bark one-sided and wrapping; the
leaves single, each on its twig.
