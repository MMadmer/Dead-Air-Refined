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

Within a priority the greater `need` goes first, then the older request. A need only moves forward: whoever asks for the same
thing sooner raises the ticket. Work that nobody needs is dropped by its ticket, by its owner (`drop_of`) or with the
level (`drop_level`); what a loader holds at that moment is let go of when it comes.

There are half as many loaders as the machine has threads, from two to six. All of them work while a level loads, two in play.
The frame finishes what came in the system `assets` (`src/xrEngine/Frame/FrameSystems.cpp`): a millisecond of a frame in play,
a tenth of a second behind the loading screen.

**Who cannot wait does not stand in the queue.** `finish_now` loads here and now what no loader has begun, waits for the one
that has, and finishes it. In play it is a hitch, and the account of slow frames names it (`Hitches::Scope` around the work,
"loads" for the wait): the cure is to announce the thing earlier.

## What goes over it

| Work | Where | Until it is there |
|---|---|---|
| a texture's first file, its levels, the next season's file | `Render/da_texture_stream.cpp`, VULKAN_RENDERER.md section 13 | a model is not drawn; a level or a season: the ones it has |
| a piece of a level: its files, their checks, its buffers | `Deferred/Base/r2_loader.cpp`, XMS_ARCHITECTURE.md 8.3 | it is loaded before it can be seen |

## The stores

`Assets::Store` (`Store.h`) keeps the assets of one kind by name.

- One that several threads ask for at once is made by one of them; the others wait for it.
- Its users are counted by the asset itself. One without a user stays: it is likely to be asked for again. `sweep` lets go
  of those that had none for long, the longest first, when all of them weigh more than their room; `drop_unused` lets go
  of those a rule names, when a level ends.

`src/tests/assets_tests.cpp` holds the rules of both.

## Motions

A set of motions (`motions_value`) is what one file has: an `.omf`, or the motions inside an `.ogf`. The models that name the
file share it (`Render/MotionSets.h`).

- **It depends on no model.** Its tracks and its parts are kept by the names of the bones the file names, all of them,
  whichever skeleton reads it first. A module's description of the model it is the own file of sets the speed and the flags of
  its motions as they are read; a motion of a file that other models share keeps its own.
- **What belongs to a model is the model's** (`CKinematicsAnimated::Rig`): the parts its cycles play on, from its first set or
  from its own `<model>.ltx`, and the tracks of the bones a set does not know, which stand in their bind pose. So every bone
  of a model has a track of every motion.

`src/tests/animation_tests.cpp` holds both rules.
