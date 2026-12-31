# Assets

How the game's data - textures, models, motions - comes into memory and leaves it, and where what is derived from it is
kept. The kernel is `src/xrAssets`: it knows no format of the game's data; the owners of the data bring their work to it.

## The lane

`Assets::lane()` (`Lane.h`) is the one queue of everything that is loaded beside the game. A piece of work is an
`Assets::Work`:

- `load()` runs in a loader, a job of the background: the file is read, unpacked and parsed, the objects of the device are made. It touches
  neither the game's objects nor its scripts.
- `finish()` runs on the game thread and is a step of what is left - a shader of the model, the exchange of a texture's
  view -, called until it answers true.

`Lane::add` answers a `Ticket`, a place with a generation: it can be raised, dropped, waited for, and it never means
another piece of work. The order of the work:

| Priority | Meaning |
|---|---|
| Blocking | the game stands until it comes |
| Missing | its place in the picture is empty: a piece of the level, a model without its textures |
| Visible | it is in the picture, something stands in for it |
| Announced | it will be needed in a moment: a spawn, a weapon in the inventory; or it gives memory back |
| Prefetch | it may be needed |
| Derived | it is made of what is there already, and that may take long |

A level that loads announces the models of what stands round the player (ENGINE_ARCHITECTURE.md, "Loading a level").

Within a priority the greater `need` goes first, then the older request, whatever happened to either meanwhile. Whoever
shares a priority shares the scale of its need: of what is missing the pixels it takes on the screen, of what is announced
the metres to it, less than nothing; of what is derived its triangles, less than nothing. A need only moves forward:
whoever asks for the same thing sooner raises the ticket. Work that nobody needs is dropped by its ticket, by its owner
(`drop_of`) or with the level (`drop_level`); what a loader holds at that moment is let go of when it comes.

At most half as many pieces as the machine has threads are loaded at once, from two to six; in play two. What is only
prefetched never has the last of these places. A loader gives way to nobody, whatever it loads: the game thread may come to
wait for any of it. What is derived takes none of the loaders' places and holds nothing of theirs back: it is made beside
them, by jobs of low priority, half as many as the machine has threads and in play a quarter of those. So nothing that takes
long belongs among the rest, and what has been made once is looked up in the store of cooked data by a loader.
The frame finishes what came in the system `assets` (`src/xrEngine/Frame/FrameSystems.cpp`): a millisecond of a frame in play,
a tenth of a second behind the loading screen.

What the loaders read beside their files - the folder of the level, `$level$` - changes under a `Lane::Pause`: it waits for
what is being loaded and lets nothing begin.

**Who cannot wait does not stand in the queue.** `finish_now` loads here and now what no loader has begun, waits for the one
that has, and finishes it; a store's `take` does the same for the asset itself. In play it is a hitch, and the account of slow frames names it (`Hitches::Scope` around the work,
"loads" for the wait): the cure is to announce the thing earlier.

## What goes over it

| Work | Where | Until it is there |
|---|---|---|
| a texture's first file, its levels, the next season's file; a level less, which goes first when the video memory is short | `Render/da_texture_stream.cpp`, VULKAN_RENDERER.md section 13 | a model is not drawn; a level or a season: the ones it has |
| a model: its file, its motions, its buffers, then its shaders and geometries one by one | `Render/ModelPool.cpp` | whoever creates it before it has come waits (below) |
| the automatic levels of detail of a model (CLUSTERS.md) | `Render/da_autolod.cpp` | the full mesh is drawn |
| the clusters of a level, in shares (CLUSTERS.md) | `Render/da_clusters.cpp` | the level is drawn whole |
| a piece of a level: its files, their checks, its buffers | `Deferred/Base/r2_loader.cpp`, XMS_ARCHITECTURE.md 8.3 | it is loaded before it can be seen |
| a column of the level's air, out of its collision | `xrGame/level/level_air.cpp`, ENGINE_ARCHITECTURE.md "The air" | who flies there flies straight |
| a tile of the level's surfaces, out of its collision | `xrGame/level/level_surfaces.cpp`, ENGINE_ARCHITECTURE.md "The surfaces" | who looks for a way over them waits for it |

## Reading ahead

Every file is read in one way: `r_open` gives a view of the archive's mapping, of the file's own, or an unpacked copy, and the
bytes come from the disk as somebody touches them, one page after another. `ReadAhead` (`xrCore/ReadAhead.h`) has them there
before: who knows what will be read in a moment leaves a wish, and a job of the background asks the system for the parts of all
the files at once (`Platform::fetch_mapped_pages`), which keeps every channel of a drive busy instead of one. They lie in
the system's file cache then, where the loader finds them.

- **A wish is a function the job calls**: it looks up the names, so it costs the one who leaves it nothing, on the game
  thread too. It names whole files or their first bytes; once those are there it may read them and name more - the levels of a
  texture its header places, the motions a model names. A file that lies packed in an archive comes whole and is not looked into.
- **The most urgent wish is met first**: a wish has the place and the need of the work it is for, by the order of the lane,
  and up to 64 are met together, fewer if they name 16 MB. Who knows many files at once leaves a wish for each, so that a
  texture on the screen waits for some of them and not for all.
- **Work of the lane leaves its wish by `Lane::read_ahead`**, after it was added: the wish goes by its ticket. Once a loader
  has taken the work it reads the files itself, and nothing is looked up or opened for it a second time.
- **Nothing rests on it.** A wish that comes too late, a file that is not there, a machine with less than 512 MB of memory to
  spare: the file is read as it is opened. No answer, no handle and no error comes back.
- **What the names mean changes under a `ReadAhead::Pause`** beside the lane's: it forgets what was wished for, waits for
  the one wish or the step of 16 MB under way and lets nothing begin.
- **What it brings is measured** by the suite `files_bench` of the unit tests: two loaders over 400 files, in an archive and
  loose, with and without the wishes, once from the disk (`Platform::forget_cached_file`) and once from the memory. A wish for
  a loose file opens it a second time, which is what the last of these numbers shows; run it where a virus scanner looks at
  every open too.

| Who wishes | For what |
|---|---|
| a texture's request (`texture_read_ahead`) | the header, then the levels the load will copy |
| `IRender::model_Announce` | the model, then the files of motions it names that are not in the memory |
| who comes online (`Spawner`) | the recordings his section and his voice name, after everything that will be seen; their sources are prepared, not read |
| `IGame_Persistent::Level_Set` | `level` and every `level.*` of the level, which its loading takes one after another, before all else |

New work of the lane that reads files leaves its wish right after it is added.

There is no second way of reading beside the mappings. A direct read into the memory of an upload would need every level
of a texture to lie at a multiple of its blocks' size from a sector of the disk, and in an archive the files follow one
another without gaps; and a chain that was given back and is wanted again would come from the disk, where the cache still
holds it. What is left is the copy, and nobody waits for that: `InitUploader` (`src/Layers/Vulkan/Core/vk_infra.cpp`) takes
room under its lock, copies outside of it and records under it again, so neither another loader nor the frame that submits
stands behind a page that is still on the disk.

## The stores

`Assets::Store` (`Store.h`) keeps the assets of one kind by name.

- One that several threads ask for at once is made by one of them; the others wait for it.
- Its users are counted by the asset itself. One without a user stays: it is likely to be asked for again. `sweep` lets go
  of those that had none for long, the longest first, when all of them weigh more than their room; `drop_unused` lets go
  of those a rule names, when a level ends.

`src/tests/assets_tests.cpp` holds the rules of both.

## Cooked data

What the engine derives from the game's data and takes long to make lies in one store beside the user's data,
`Assets::cooked()` (`Cooked.h`), the folder `$app_data_root$\cache\cooked`. Nothing of it is the game's or the player's: the
folder may be deleted at any time, and what is missing is made again.

- **A piece is a file, named by its kind and its `Recipe`**: a hash of 64 bits over the version of the code that makes it,
  the settings it is made with and the bytes of its sources. So a piece that is found is the right one, whichever module,
  update or option changed what it comes from, and nothing ever has to be declared stale. Of a file in an archive the
  recipe takes the checksum and the sizes the archive keeps, and the file is not read for it.
- **A file** is a head (mark, key, size, the number of parts), a table of the parts and the parts, each at a multiple of
  64 bytes. The head with the table and every part carry a checksum, and `find` reads the whole file into memory and holds
  it to them: a file that is cut off, spoilt or of another layout is deleted and the piece is made again.
  A whole piece that its reader refuses, because the parts are not what it expects, gives way to the one that is kept in its place.
- **It is written whole or not at all** (`Platform::replace_file`), without waiting for the disk: after a power cut the
  checksums tell. When the disk refuses, the run goes on without the store.
- **It is bounded**: 3 GB, or a quarter of what the disk has free with the store on it when that is less. Past it the pieces
  that nobody asked for the longest go, an eighth of the room at once. The time of a file is the day of its last use. What
  the run itself has used stays, and once that fills the room nothing more is kept: a level larger than the store does not
  write itself anew at every load.
- `find` and `keep` go to the disk and hash all they are given: they are called from any thread, never by a frame. `find` is a
  loader's, a job's or a step's of a level's loading. `keep` is derived work (above): whoever made a piece on the way to
  something else gives it away when it has done with it - the plants' meshes once they are on the GPU, the snow's field once
  the level has it - and the first load of a level does not wait for what only the next one gains by.

| Piece | Where it is made | Made of |
|---|---|---|
| `autolod`: the automatic levels of detail of a mesh | `Render/da_autolod.cpp` | its vertices and triangles |
| `clusters`: the hierarchies of a share of a level's visuals | `Render/da_clusters.cpp` | `level.geom`, `level.geomx`, the ranges of the visuals |
| `plant`: a tree's or a bush's mesh, its measures, its collision | `Render/da_trees.cpp` | its `.st9`, the look of its species |
| `snow`: the snow field of a level | `xrGame/level/da_snow_bake.cpp` | the level's collision, `level.details`, AI nodes and trees, `[snow_bake]`, the season's keys |

What is not cooked: the tree of a level's collision, which all cores build in less time than its file would take to
read from a slow disk; compiled shaders and pipelines, the indices of the archives and of the sounds and the string tables,
which have files of their own beside this store, because the program needs them before it or in a form that is not its own.

**A new kind** is a recipe that names everything it depends on, a version that rises with every change of the code or of the
parts, and one way of use: `find`, else make and `keep`. A setting that is left out of the recipe is an error that shows as a
picture of yesterday.

`dar_cooked` prints how much the store holds and what this run found, made and let go of. `src/tests/cooked_tests.cpp` holds
the rules.

## Models

`CModelPool` (`Render/ModelPool.h`) keeps the models by name. A model (`ModelBase`) is read once; the visuals of the game are
its instances: copies that share its buffers, its bones and its motions and have a pose of their own.

- **It is read on any thread, and finished on the game thread.** The tables of shaders and geometries belong to the game
  thread, so whatever a model needs of them its loading leaves to `ModelRest` (`Render/ModelRest.h`), which makes one of them
  a step. Its visuals call `ModelRest::surface`, `geometry` and the others and never the tables themselves; a level's
  visuals, which are read without a `ModelRest::Open`, get theirs at once by the same calls.
- **`IRender::model_Announce` says that a model will be created soon**, from any thread. It answers a ticket; the model is
  there once `Assets::lane().pending(ticket)` is false. `model_Create` never needs an announcement: what has not come is read
  or finished there and then, and the account of slow frames names it.
- **Who announces**: an entity the level is to make an object of (`Spawner`), an item the player gets - the model his
  hands would hold, an outfit's models and its hands -, the casings of the weapons, the models of the item pictures, the
  objects of `-prefetch`.
- **The game may add files of motions to those a model names**, with the request for it. It is then a model of its own,
  under a key of its own. The hands of the player are asked for so, and which files they get only the game knows
  (`hands_motions`, `src/xrGame/item/da_hud_hands.h`). A model does without an added file that is not there; the log says so.
- **References** are the instances in the game, the work on its way and the models the game's settings keep
  (`prefetch_visuals_<game type>` with `-prefetch`). An instance that is let go of is kept for the next who asks, four of a model
  at most.
- **What goes, and when.** A model without references stays, from level to level too. Every two seconds the pool looks
  whether all models weigh more than their room, 1 GB in memory and on the card together, and lets go of those unused for a
  minute, the longest first; a level's end does the same without the minute. The sets of motions have a room of 512 MB. A model that
  lies in a level's own folder goes with the level. The textures of the models that stay go with it all the same: the first
  who announces or creates such a model on the next level asks for them again, as for those of a new one
  (`CResourceManager::AskForTextures`, which the particle effects use too: they are kept from level to level).
  Whatever else is drawn with a shader of an earlier level has its textures asked for when it is gathered, and is drawn from
  the frame they have come. When a setting of the picture has changed, the next level reads its
  models again, for a shader is made for the settings of its time.
- A model without its file, or without a motion file it names, is a message when it is announced and the end of the game
  when it is created. The model it names for far away is no more than a message.

`dar_models` prints how many there are, what they weigh, how many references they have and how many have none;
`stat_models` lists them, `stat_motions` lists the sets of motions.

## Motions

A set of motions (`motions_value`) is what one file has: an `.omf`, or the motions inside an `.ogf`. The models that name the
file share it (`Render/MotionSets.h`).

- **It depends on no model.** Its tracks and its parts are kept by the names of the bones the file names, all of them,
  whichever skeleton reads it first. A module's description of the model it is the own file of sets the speed and the flags of
  its motions as they are read; a motion of a file that other models share keeps its own.
- **Its keys are one block of memory** (`ClipSet`): of every motion the frames one after another, in a frame the turns of
  four tracks side by side, then their places. A track that stands still through a motion is one key. The keys are the file's
  own, bit for bit, thirty frames a second; a loop that did not close is closed before they are laid out.
- **What belongs to a model is the model's** (`CKinematicsAnimated::Rig`): of every set which track moves which bone, the
  parts its cycles play on, from its first set or from its own `<model>.ltx`, and the pose it is bound in. A bone that a set
  or a motion does not tell stands as it is bound.
- **A set that fits a model in part is told in the log** when the model is read: the set, the model, how many bones have no
  track and the first of them. A model of the world plays it. The hands and what they hold (`LL_KeepAuthoredBlends`) do not
  play a cycle that leaves out the root or a bone of its part: they keep the motion they have, for a limb that falls back to
  where it is bound is seen at once there.
- **A damaged file is told in the log, by its name and the motion's**, and what can be read of it plays: a motion without
  keys leaves the model as it is bound, tracks of bones the model has not move nothing. A model has 256 bones at most; one
  whose bones do not make a tree, or an animated one without a motion, is refused like any other model that does not load.

`src/tests/animation_tests.cpp` and `src/tests/clips_tests.cpp` hold these rules.
