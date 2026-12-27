# Voxel terrain

A level of a module may have a voxel terrain for its ground: hills, caves and overhangs in one body of matter that the
running game can dig and build on. The terrain is a file of the level, `levels\<level>\level.voxels`. A level without it -
every level of the game - takes none of the paths below, and no file laid into a level of somebody else is read: the ground
of a level is whoever's the level is (`CVoxelTerrain::Load` compares the owners of `level.voxels` and of `level`). What another
module changes of it is text laid over the ground ("A module's changes"). The engine states the ability as `voxel-terrain`.

## The parts

| Part | Place |
| --- | --- |
| The core: field, edits, meshes, levels of detail, collision, file | `src/xrVoxel` (`xrVoxel.dll`, the C interface `xrVoxel.h`) |
| The terrain of the played level: file, collision beside the static model, the edits and who has seen them | `src/xrEngine/VoxelTerrain.*` (`IGame_Level::Terrain`) |
| Edits as text; what modules lay over the ground | `src/xrEngine/VoxelTerrainEdits.*` |
| Queries of rays and boxes | `src/xrCDB` (`MODEL::attach_terrain`) |
| Picture | `src/Layers/Vulkan/Render/da_voxel.*`, shaders `r3\da_voxel*` |
| Ray tracing | `src/Layers/Vulkan/Deferred/da_rt_scene.cpp`, `r3\rt\rt_geometry.hlsli` |
| Ground window, snow, grass | `da_ground.cpp`, `da_grass_blades.cpp`, `DetailManager*`, `r3\da_voxel_ground.h` |
| AI map, physics, saves, scripts | `src/xrGame/level/voxel_terrain_game.*`, `voxel_terrain_ai.cpp`, `src/xrAICore/Navigation/level_graph_terrain.cpp` |
| Proofs and measurements | `src/tests/voxel/voxel_test.cpp` (`xrVoxelTest`, `xrVoxelTest bench`), `tools/qa/water/voxel.lua` |

**One core for the game and for every tool.** `xrVoxel.dll` depends on nothing of the engine and speaks plain C: a tool
loads the library of the game it works for and gets the game's own field, edits, meshes and file, to the bit (the library is
compiled with `/fp:precise`, its results do not depend on the number of threads). `vox_abi()` answers `VOX_ABI`, which every
addition raises, and **a caller built for a number works with every library that answers it or more**: a function, a
structure and what an operation makes of a field never change. Another result is another kind of operation - a level's text
built by a later game is the same ground - and the tests hold the result of every kind to a hash.

**The renderer is the Vulkan one**, the game's only renderer since 1.7.0; the ground's collision, the AI map, saves
and scripts do not depend on it.

## The field

- A grid of columns `voxel` metres apart (0.25, 0.5 or 1), a multiple of 32 along each side, up to 512 voxels high. Column
  `(x, z)` stands at `origin + (x, z) * voxel`.
- Matter is where the density is below zero. Most of a landscape is one surface seen from above, so that is what a column
  keeps: the height of its topmost surface, sixteen bits in 1/128 of a voxel, and its material. Only where a body leaves that
  form - a cave, an overhang - does a block of 16 x 16 x 16 voxels with densities and materials of their own exist, and an edit
  that fills the cave folds it back.
- Columns lie in tiles of 16 x 16, tiles in pages of 8 x 8. Tiles, pages and blocks are counted references that never change
  once made: an edit answers a new field that shares everything it did not touch. A worker reads its field without a lock,
  and an undo step is the previous handle.
- Materials, 32 at most: name, texture, the game's material (steps, hits, physics), the metres a repeat covers, the material
  under the surface layer, the material of a slope, the flags `grass` and `fixed` (matter the running game's edits leave).

Memory: 1024 x 1024 m at 0.5 m is 13 MB, 512 x 512 m 4 MB; an edit of a ball of 1.5 m adds some 100 KB.

## Edits

`vox_edit` takes a list of operations. Over a surface, inside a circle, a turned rectangle or along a path with a fall-off at
its edge: `raise`, `level`, `smooth`, `noise`, `ramp`, `paint` (with a picture: by its shares), `imprint` (heights of a
picture). A picture lies within the fall-off, where the operation has its whole weight, and the values of its border go on
over the fall-off. In space, a ball, a ball swept along a path or a turned box: `dig`, `fill`, `coat` (material), `soften`. A path is one
operation: where its legs meet nothing is done twice. The answer tells the box that changed and the cubic metres of each
material removed. `VOX_OP_RUNTIME` marks the running game's: matter of a `fixed` material stays.

## Edits as text

One vocabulary says what is done to a ground, in a module's `overlay.voxels` and in a script's `xms.terrain.edit` alike; a
level's tool keeps its terrain in the same words. An edit is a table: `op`, a place, and what the `op` takes.

```lua
{ op = "raise", at = { 120, -40 }, radius = 25, falloff = 15, amount = 8 }
{ op = "ramp", path = { { 0, 2, 0 }, { 40, 5, 10 }, { 80, 4, 12 } }, radius = 3, falloff = 4, material = "asphalt" }
{ op = "dig", path = { { 10, 1, 5 }, { 10, -3, 25 } }, radius = 2 }
```

| `op` | What it does | Takes |
| --- | --- | --- |
| `raise` | The ground by `amount` metres, below 0 down | `amount`, `material` |
| `flatten` | The ground to the height `height` | `height`, `strength`, `material` |
| `smooth` | Evens the ground out | `strength` |
| `noise` | Hills of some `scale` metres, up to `amount` high | `amount`, `scale` (8), `seed` (0), `material` |
| `ramp` | The ground to the heights of the path: a road | `strength`, `material`; a `path` only |
| `paint` | The material of the ground | `material`, `strength`, `seed` (0) |
| `dig` | Takes matter away | |
| `fill` | Adds matter | `material` |
| `coat` | The material of the matter that is there | `material` |
| `soften` | Rounds what is there | `strength` |

- Every place is of the world, in metres. `raise` to `paint` work on the ground seen from above; their points are `{ x, z }`, and
  of `{ x, y, z }` the height is not read. `dig` to `soften` work in space, and a `ramp` follows heights: their points are
  `{ x, y, z }`.
- The place is one of: `at` with `radius`, a circle or a ball; `at` with `size`, the whole size of a rectangle `{ x, z }` or of a
  box `{ x, y, z }`, turned by `heading` degrees clockwise seen from above; `path` with `radius`, a line of up to 4096 points
  with so much to each side. An edit of the ground without a place takes all of the terrain.
- `falloff` metres (0) outside of the place an edit of the ground fades out; a body meets the ground that round.
- `strength` is 0 to 1 (1). `material` is the name of one of the terrain's; left out, what was there stays.
- Edits work in the order they are written in.

An edit with a key or a value it does not take is left out, with a line in the log that says why; the others work.

## A module's changes

`levels\<level>\overlay.voxels` of any module that applies is laid over the ground of a level with a voxel terrain:

```lua
return {
    voxels = 1,
    materials = { { name = "ash", texture = "terrain\\terrain_ash", material = "materials\\earth", tile = 4 } },
    edits = { { op = "flatten", at = { 30, 60 }, radius = 12, falloff = 6, height = 4, material = "ash" } },
}
```

- The modules' files are taken in the order modules are, each over what the ones before made. A file says only what it
  changes, so two modules on one level work together, and the level's own later version keeps under them.
- `materials` adds to the terrain's, 32 in all: `name`, `texture`, `material` (the game's), `tile` (4), `under`, `steep`, `grass`,
  `fixed`. A name the terrain has is the terrain's, and what the file says of it is passed over.
- What comes out is the ground this game starts with: it is in the picture, the collision and, worked out at the load, the AI
  map. Nothing of it is saved; a module taken away takes its changes along. What the player dug stays over it.
- `voxels` is the version of the file. The game reads every version up to its own and refuses a newer one by name.
- A level without a voxel terrain takes nothing of it. The other overlays work over such a level as over any.

## The file

```text
header      56 bytes: "GVOX", u32 version 1, u32 kind (0 a whole field, 1 edits), u32 regions, the grid (float origin[3],
            float voxel, u32 columns[2], u32 height), u32 materials, u32 size of the palette, u32 reserved
palette     per material: name, texture, game material (u16 length and bytes each), float repeat, u32 under, u32 slope,
            u32 flags
directory   24 bytes a region: u32 page, u32 size, u64 the tiles it holds, u32 check, u32 reserved
regions     a page of tiles each, coded on their own: predicted from the neighbours, an adaptive binary coder
```

A reader refuses a newer version by its number; a changed format is a new version and older ones stay readable. A file is
checked before it is used: sizes, the grid, every region's check, every index inside it, and no more than 262144 bricks of
cut and built matter (3 GB in memory; an edit that would save more is refused at the save). A broken file is a message and a
level without its ground, never a crash. 1024 x 1024 m is about 2 MB, read in 30 ms and written in 80 on the machine of the measurements below.

## Picture

- **Chunks of 32 x 32 cells in up to seven levels of detail**, each level twice as coarse. A chunk's level follows the
  distance `sqrt(dx^2 + dz^2 + H^2)`, `H` the eye's height over the ground: level `L` reaches `128 * voxel * detail * 2^L`.
  `detail` is `r__voxel_detail`, a value of the quality preset (1, 1, 1.25, 1.5, 2).
- A vertex slides onto the next level's surface before the level ends (`morph`), so levels meet without a seam and change
  without a pop, in the shadow maps as in the view.
- Meshes are made by threads of the core. A change - a level of detail's, an edit's - takes the old chunks' place in one frame, when all of its
  chunks are ready: no hole, no overlap. While the level's loading screen is up, the whole view is made ready.
- One vertex and one index buffer, taken in with 4 MB a frame at most; one indirect call a pass, the chunks culled on the
  processor. Positions are 16-bit, a vertex takes 24 bytes.
- A pixel's material comes from a map of the topmost surface with a texel a column, whatever its chunk's level, and its
  normal from the map of heights: a far chunk keeps the relief its triangles lost. Materials meet by their relief, a steep
  face is mapped from its side, a repeat grows with the distance, and a texture's own light and dark sides are taken out.
- The terrain is drawn in the view, the sun's cascades, the lamps' shadow maps and the rain's map, lies in the ray tracing
  scene (a structure a chunk, compacted) and keeps the open share of the sky at its vertices: a cave is dark without a
  baked light.

## Ground, snow and grass

`da_voxel_ground.h` answers the topmost surface to the passes that see the ground from above. The snow's window, puddles and
the grass take the terrain's height as it is now; what was dug or filled is bare of grass, and grass grows where the
material allows it. The level's `level.details` says what grows, as on any level; its slots hold the terrain's height at the
time of the build. A level on a terrain is out in the open with or without that file: where it has none, the snow's bake
(`da_snow_bake.cpp`) takes the terrain itself for the ground the slots would say.

Prints in soft ground (SNOW.md) lie on the topmost surface: the game's material of the terrain under a foot says how deep,
and the terrain's pixel reads its layers at the floor of the print. The floor of a cave shows none.

## Collision

The triangles of the finest level, made where a query first comes and kept within 48 MB. They stand beside the static model
in the same arrays: indices below 2^24 are the level's own, above it the terrain's, and everything that asks `CDB` gets both. A
triangle whose chunk changed or left stays readable for 2.5 s; what keeps triangles longer compares
`MODEL::terrain_serial()`, as the physics does. The chunks' borders share their vertices, and a ray through one always hits.

Where the ground changed, bodies, debris and cartridge cases that lay on it and creatures that stood on it are woken and
find their place again, and the air above it is made anew for those who fly (ENGINE_ARCHITECTURE.md, "The air").

## The AI map

`level.ai` keeps its format and its nodes, and the ids of a level's nodes never change. For a terrain the builder of the level
writes **a node for every 0.7 m cell the terrain can have ground in**; a cell nobody can stand in has an unlinked node, a
spare. The header's box holds every height the terrain may reach, and the cross table gives a spare the game vertex of its
neighbours. The nodes under a module's changes are worked out as the level loads, like those under the player's.

On a level with a terrain `CLevelGraph` takes a copy it can write. When the ground changes, the game reads the changed cells again - within 0.75 ms a frame, in pieces
of 8 m - from the terrain and the static models: the plane under the cell (60 degrees at most), 1.8 m of room, the links to the four neighbours (a
step of 0.6 m at most), the cover on four sides. Cover points follow, and creatures within 40 m choose their way again. A
spare that got ground becomes a node, a node whose ground is gone becomes a spare. A node `level.ai` closed over ground one could
stand on is the author's word: it stays closed until the ground under it changes. Nothing of this is saved: the edits are,
and the map is worked out again as the level loads, and as a save of the level that is up already loads: the terrain stays
then, `level.ai` is read anew, the ground becomes the save's and what was dug after it is whole again.

A tunnel through ground that stays above it has no nodes: the map has one floor a cell. Creatures go round it.

## Saves

The level's file is never written by the game. What was dug and built is a chunk a level of the extension save
(`0x56580000|n`, `SAVE_COMPATIBILITY.md`): whole tiles, coded like the file, some 2 KB a pit. The field of that
moment is encoded where the save is written, beside the game. The original game and a build without the terrain load the
same `.scop`; the chunk stays with the save. A module's later version with a changed ground keeps the player's tiles where
they were and its own everywhere else. The materials of the chunk are found by their names, so a terrain that got or lost
some keeps the player's tiles right: what it has no more becomes one of the same game material, else the first. Another
grid leaves the edits out with a line in the log.

## Scripts

Feature-test with `xms.terrain_api`. A place is a vector or `{ x, y, z }`.

```lua
xms.terrain.exists()                      -- the level has a voxel terrain
xms.terrain.height(x, z)                  -- the ground seen from above, nil outside the terrain
xms.terrain.material(x, z)                -- the name of the material seen from above
xms.terrain.materials()                   -- { names }
xms.terrain.solid(place)                  -- the place is inside the ground
xms.terrain.dig(at, radius, to)           -- a ball, or with `to` a tunnel
xms.terrain.fill(at, radius, material, to)
xms.terrain.paint(at, radius, material, strength)
xms.terrain.edit({ { op = "raise", at = p, radius = 4, falloff = 2, amount = 0.5 }, ... })
```

`edit` takes the edits of "Edits as text", where a place may be a vector too. An edit answers `{ removed = m3, added = m3,
of = { material = m3 } }`, or nil with a line in the log. The ground a player stands on changes at once, the picture within a
few frames.

## Costs

Core i7-11800H and GeForce RTX 3070 Laptop, 2560 x 1440, Extreme with RTX Ultra, a terrain of 512 x 512 m at 0.5 m:

| What | Cost |
| --- | --- |
| Reading the file, at the level's load | 24 ms |
| Drawing: all passes, graphics card | 0.9 ms a frame |
| Drawing: processor | 0.14 ms a frame |
| Choosing levels while running | 0.08 ms a frame, 2.7 ms the worst |
| A pit of 1.5 m: the edit | 0.13 ms, drawn after 3.3 ms of the core's threads |
| A ray of 100 m | 1.4 us, 6.3 us through chunks asked for the first time |
| A box the size of a man | 3.2 us |
| Memory of the field; of the meshes; of the ray tracing structures | 4 MB; 18 MB; 30 MB |
