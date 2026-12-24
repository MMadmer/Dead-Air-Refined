# Assets

How the game's data - textures, models, motions - comes into memory and leaves it. The kernel is `src/xrAssets`: it knows
neither files nor formats; the owners of the data bring their work to it.

## The lane

`Assets::lane()` (`Lane.h`) is the one queue of everything that is loaded beside the game. A piece of work is an
`Assets::Work`:

- `load()` runs on a loader's thread: the file is read, unpacked and parsed, the objects of the device are made. It touches
  neither the game's objects nor its scripts.
- `finish()` runs on the game thread and is a step of what is left - a shader of the model, the exchange of a texture's
  view -, called until it answers true.

`Lane::add` answers a `Ticket`, a place with a generation: it can be raised, dropped, waited for, and it never means
another piece of work. The order of the work:

| Priority | Meaning |
|---|---|
| Blocking | the game stands until it comes |
| Visible | it is in the picture, something stands in for it |
| Announced | it will be needed in a moment: a spawn, a weapon in the inventory |
| Prefetch | it may be needed |

A level that loads announces the models of what stands round the player (ENGINE_ARCHITECTURE.md, "Loading a level").

Within a priority the greater `need` goes first, then the older request. A need only moves forward: whoever asks for the same
thing sooner raises the ticket. Work that nobody needs is dropped by its ticket, by its owner (`drop_of`) or with the
level (`drop_level`); what a loader holds at that moment is let go of when it comes.

There are half as many loaders as the machine has threads, from two to six. All of them work while a level loads, two in play.
What is only prefetched never has the last of them, and it is loaded below the priority of the game's own threads.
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
| a texture's first file, its levels, the next season's file | `Render/da_texture_stream.cpp`, VULKAN_RENDERER.md section 13 | a model is not drawn; a level or a season: the ones it has |
| a model: its file, its motions, its buffers, then its shaders and geometries one by one | `Render/ModelPool.cpp` | whoever creates it before it has come waits (below) |
| the automatic levels of detail of a model (CLUSTERS.md) | `Render/da_autolod.cpp` | the full mesh is drawn |
| a piece of a level: its files, their checks, its buffers | `Deferred/Base/r2_loader.cpp`, XMS_ARCHITECTURE.md 8.3 | it is loaded before it can be seen |
| a column of the level's air, out of its collision | `xrGame/level_air.cpp`, ENGINE_ARCHITECTURE.md "The air" | who flies there flies straight |

## The stores

`Assets::Store` (`Store.h`) keeps the assets of one kind by name.

- One that several threads ask for at once is made by one of them; the others wait for it.
- Its users are counted by the asset itself. One without a user stays: it is likely to be asked for again. `sweep` lets go
  of those that had none for long, the longest first, when all of them weigh more than their room; `drop_unused` lets go
  of those a rule names, when a level ends.

`src/tests/assets_tests.cpp` holds the rules of both.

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
- **The hands of the player are a model of their own** (`ModelUse::Hands`): the same file with the motions the game adds
  to it, under a key of its own.
- **References** are the instances in the game, the work on its way and the models the game's settings keep
  (`prefetch_visuals_<game type>` with `-prefetch`). An instance that is let go of is kept for the next who asks, four of a model
  at most.
- **What goes, and when.** A model without references stays, from level to level too. Every two seconds the pool looks
  whether all models weigh more than their room, 1 GB in memory and on the card together, and lets go of those unused for a
  minute, the longest first; a level's end does the same without the minute. The sets of motions have a room of 512 MB. A model that
  lies in a level's own folder goes with the level. When a setting of the picture has changed, the next level reads its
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
- **A damaged file is told in the log, by its name and the motion's**, and what can be read of it plays: a motion without
  keys leaves the model as it is bound, tracks of bones the model has not move nothing. A model has 256 bones at most; one
  whose bones do not make a tree, or an animated one without a motion, is refused like any other model that does not load.

`src/tests/animation_tests.cpp` and `src/tests/clips_tests.cpp` hold these rules.
