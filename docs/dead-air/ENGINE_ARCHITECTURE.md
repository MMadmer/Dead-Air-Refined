# Grizzly: the architecture of the engine

The target the engine is built to and the rules that keep it there. A change of the architecture is a change of this
document first. What a subsystem is inside is its own document (`ENGINE_SURFACE.md` lists them); what is measured is in
`OPTIMIZATION_PLAN.md`; what may never change for old mods and saves is in `PROJECT_RULES.md` and
`SAVE_COMPATIBILITY.md`.

## 1. Principles

1. **One program of modules.** Every module is an object library linked into `xrEngine.exe`: a boundary costs nothing at
   run time, because link-time code generation sees through it. A module has a small set of public headers and one owner
   for every piece of state.
2. **Data goes down, events come up.** A lower module never names a higher one. It gives interfaces, handles and event
   lists; the higher module reads and reacts.
3. **The frame is declared.** What runs when, on which thread and over which data is a table that is checked at start, not
   the order of registrations.
4. **Nothing waits on the game thread** for a disk, a decoder, a compiler or a device.
5. **References are handles.** What one object keeps of another is a handle with a generation that answers null when the
   other is gone. A raw pointer lives within one function or one phase.
6. **"Up" belongs to a body, not to the world.** Movement, animation, navigation, cameras and sensors take the frame of
   the body (`src/Common/world/BodyFrame.h`).
7. **A new kind of thing is data and a part**, not a class with casts in thirty files: a creature, a vehicle, a weapon
   mount, an anomaly are put together from parts and described by a section.
8. **Old content is untouched.** Class ids, sections, Lua names, callback order, save formats and file formats hold. New
   state goes into the extension save; a new way of doing an old thing answers the same questions.
9. **One way of doing a thing.** What is replaced is removed in the same change: no second path, no switch, no fallback.
10. **Every gain is taken**, small ones too, when it costs nothing elsewhere. A claim of a gain comes with how it was
    measured.

11. **Windows is a platform, not the engine.** Windows 10 and later is what the game ships for; the engine is written so
   that Linux is a second implementation of one layer (section 8), never a rewrite.

## 2. Layers

Each layer includes only what stands above it in this list. `tools/check/layers.py` holds the rule over the `#include`
lines, module by module in the order it names (`ORDER`), and with it the names and headers that have one place (section 8).
What draws the scene (`Render`, `Deferred`) speaks to the device by `gvk.h` and the headers beside it, a subject each: the
commands of a list, the memory, the bindless arrays, ray tracing, the presents, what the device can do. The device is made by
`vk_api.h`, which is the backend's; its own handles (`gvk_interop.h`) are for the vendors' SDKs in `Layers/Vulkan/Platform`.
What broke a rule when the check was made is written in `tools/check/layers_debt.txt`, which only shrinks: a new violation
fails, and so does a row whose debt is paid, until `--settle` takes it out. `--graph` shows who includes whom.

| Layer | Modules | Holds |
|---|---|---|
| base | `xrCommon`, `Common`, `xrCore` (types, maths, containers, strings, memory, threading, log), `src/Include` (the faces the renderer shows to those below it), `src/Common/world` (the contracts of section 5) | jobs, arenas, handles, clocks, random streams |
| platform | `xrCore` (files, archives, ini, content, crash handling), `xrContentSync`, `xrNet` (addresses, HTTP, hashes, signatures, JSON; the standard library and the system alone, so both stand before the base) | the virtual file system, asynchronous reads, atomic writes, the network |
| services | `xrXms` (the modules of mods: their registry, their order, what they lay over the files of the game), `xrAssets`, `xrLocalization` (the languages and the texts, [`LOCALIZATION.md`](LOCALIZATION.md)), `xrMaterialSystem`, `xrDevices` (what a person holds, wears or presses, [`DEVICES.md`](DEVICES.md)), `xrSound`, `xrScriptEngine`, `xrVoxel`, `xrServices` (the updates, the Mod Browser's catalog, the content, the remote documents, the bug reports) | each knows its data, none knows the game: a window polls a service through its snapshot and acts for it on the engine |
| scene | `xrCDB` (static collision, the spatial index, sectors) | where things are |
| simulation | `xrPhysics`, `xrCore/Animation`, `xrNav` / `xrAICore`, `xrEffects`, `xrCrowd`, `xrLife`, `xrPhoto` | how things move and what the world is about |
| kernel | `xrEngine` (the frame schedule, the scheduler, the object list, input, the console, the device) | when things happen |
| world | `xrEngine/env`, seasons, snow, ice, voxel terrain, media | weather and surfaces; published as one snapshot a frame |
| presentation | `Layers/Vulkan`, `xrUICore`, `xrInterface` | pictures; reads snapshots, writes nothing back into the simulation |
| game | the folders of `src/xrGame`, listed below | rules, content, Lua |
| program | `xr_3da`, `src/tests` | the entry points |

`xrCore/xrCore.h` brings the base and nothing of the engine. Who asks the engine for its renderer, its sound or its scripts
includes `Include/xrAPI/xrAPI.h`, where `GEnv` names them; `xrEngine/device.h` and `xrSound/Sound.h` do it for theirs.
`xrCommon`, `Common` and `xrCore` are three folders of one module, and no two of its headers include each other.

`xrXms` is the modules of mods ([`XMS_ARCHITECTURE.md`](XMS_ARCHITECTURE.md)): who is there and in what order, what each lays
over files, configs, layouts and models, the characters, items and tables they describe. It links `xrCore` and `xrNet` alone,
which `ALONE` in `tools/check/layers.py` holds. The kernel reads files without knowing of it: it asks `FileLayers`
(`xrCore/FileLayers.h`), which `xrXms/Layers.cpp` answers once a program has called `XMS::Install` before the files start; a
program that does not has the game alone. What a module does to objects, levels and windows is the game's own part, in the
folder of `src/xrGame` it belongs to.

`xrEffects` is the language, the compiler and the player of all effects, `xrCrowd` the ground, the ways, the places and
the lanes of crowds ([`EFFECTS.md`](EFFECTS.md)). Both link `xrCore` alone and know neither the renderer nor the game:
what an effect asks of the world it asks of `effects::World` (`xrEffects/Program/World.h`), which
`xrEngine/env/EffectsWorld.cpp` answers for the level and `xrCrowd/Service.h` for the crowds, over the floor of `xrNav`.
`xrEngine/EffectStage.cpp` owns the player, the texts and the crowds and runs their stage of the frame; the renderer
draws what `effects::Show` has written.

`xrLife` is the life of the world: people, squads, beasts, places, factions, goods and the age of the Zone
([`LIFE.md`](LIFE.md)). It links and includes `xrCore` alone, which `ALONE` in `tools/check/layers.py` holds, and knows
neither an object nor a script: the game tells it facts (`xrLife/Facts.h`) and carries out its intents
(`xrLife/Intents.h`). It has whole numbers, dice and a clock of its own, so the same facts give the same world on any
machine and any number of threads. `xrGame/alife` turns what the registries see into facts and holds the state it has
published last (`alife/life_view.h`), `xrGame/run` steps it and carries its intents out (`run/life_game.h`),
`xrGame/script/life_script.cpp` is what modules see of it.

`xrPhoto` is the photo mode ([`PHOTO_MODE.md`](PHOTO_MODE.md)): the free camera, the lens, the light and the film, the
lamps, the time and everything its panel turns. It includes `xrCore` alone. What it asks of the game - walls, the weather,
the player's body, the picture itself - it asks of `photo::World` (`xrPhoto/World.h`), which `xrGame/interface/PhotoWorld.cpp`
answers; the renderer draws the frame by `photo::g_look` (`xrPhoto/Look.h`), and the window shows `ui::photo()`.

`xrEngine/FarStage.cpp` shows those the simulation has beyond the online radius ([`EFFECTS.md`](EFFECTS.md), "Life
beyond the online radius"). It knows them through `crowd::far_life::Source` (`xrCrowd/FarReport.h`), an interface of
`const` methods that give copies. `xrGame/alife/far_reader.cpp` answers it out of the published life and the simulator,
and `xrGame/run/life_far.cpp` gives it to the stage; `tools/check/layers.py` holds the names neither may use.

`xrInterface` is the windows, the HUD and the PDA ([`INTERFACE.md`](INTERFACE.md)). It stands on `xrUICore` and includes
nothing of the game: a window shows view models (`xrInterface/Model`), which `xrGame/interface/sources` fills and whose
commands it carries out. So every window opens without a level, and the tests open them all.

The renderer's own layers, bottom to top: device and memory (`Core`), the backend that makes the device and keeps its
geometry, states, compiled shaders and timers (`Backend`), the scene (the list of commands and its bindings, proxies,
instances, palettes, visibility: `Render`), features (trees, grass, snow, clusters, ray tracing), the frame (`Deferred`: its
passes in their order, declared with the targets each makes and needs in `Render/FrameTargets.cpp`). `Backend`, `Render` and
`Deferred` are a target each (`xrRenderBackend`, `xrRenderScene`, `xrRender`) with a precompiled header of its own, which
brings what stands beneath and nothing above. The scene knows the targets it draws into (`Render/SceneTargets.h`), of which
the frame's (`Deferred/r4_rendertarget.h`) are the whole, and asks the frame by `Render/FrameAPI.h`.

The game's own layers, bottom to top. Each is a folder of `src/xrGame` and a target (`xrGameBase` to `xrGameRun`):

| Module | Holds |
|---|---|
| `base` | what is read from sections, the ids and the messages, the rules of factions, ranks and trade, the blobs of a save |
| `alife` | the world that lives beside the level: the server's objects, their registries, the spawn, the graph of the game |
| `object` | what every thing of a level is: the object, its body, its damage and its parts, the living entity |
| `level` | what a level holds as a whole: its bullets, air, floor and marks, the tasks and the news |
| `item` | what is carried: the inventory, weapons, outfits, artefacts, detectors, the hands that hold them |
| `player` | the player: movement, condition, camera, input |
| `creature` | people and monsters: perception, movement, decisions, the doors they open |
| `place` | what stands in a level and acts: anomalies, vehicles, seats, level changers |
| `interface` | windows, the HUD, the PDA, the map |
| `script` | what Lua is given |
| `run` | what puts the game together: the level's start and frame, the object factory, the modules (XMS), the console |

The common header (`src/xrGame/StdAfx.h`) brings the engine and nothing of the game: a file names every header it uses, so
a change of one compiles again those who use it and nobody else. What the compiler would not miss has to be impossible to
miss: a specialisation of a template is brought by the header of the template or of the type it is for
(`creature/property_evaluator.h`), since a file that sees one without the other compiles, with another layout.

**A question asked upwards is a header of those who ask.** Where a module needs an answer from one that stands on it, it
declares the question in its own folder, or lower, and the answer is given in the module that has what it takes:
`object/IPlayer.h` is answered by the player, `object/Screen.h` by the interface, `alife/IPlayedLevel.h` by the level that
runs, `player/KnifePrey.h`, whom a knife takes, by the stalker. A class may be declared low and its work done high in the same way, when those below only hold it. The rule is kept over
the `#include` lines, which is what decides how much a change compiles again and how much has to be known to read a file; the
program itself is linked whole, and a call through such a header does go upwards at run time.

### Start and end

What the program is made of for the whole of its run is a table of services (`src/xrEngine/Start/EngineServices.cpp`):
the name, the services it needs, how it starts and how it stops. Nothing else holds the order. A service starts when all
it needs are up - on the primary thread in the order of the table, or beside it as a job (`Lane::Beside`: the sound,
the input devices, files that wait for the disk) - and the services stop on the primary thread in the reverse of the order
they came up in, so what a service needs is there until it has stopped. A need that is no service and needs that go round
in a circle end the start with the names (`src/xrEngine/Start/Services.h`); `src/tests/start_tests.cpp` holds the engine's
own table to it.

- A new part of that lifetime is a line of the table; one that waits for a disk, a device or the network starts beside.
- A need says what is really used, not what happened to come first: a need too many makes the start longer.
- The log says for every service how long it took and when it was up, and the same for the parts of the long ones
  (`src/xrEngine/Start/StartupProfile.h`).
- Whatever closes the game - the window's cross, the taskbar, Alt+F4, `quit` - asks for `KERNEL:disconnect` and
  `KERNEL:quit`: the level goes, then the loop ends. A loading serves them between two of its steps. A signal or the loss of
  the display ends the loop at once, so the game's own service leaves a level that is still there as it stops. Both go by
  `IGame_Persistent::LeaveLevel`.

### Loading a level

A level is loaded by a table of steps (`src/xrEngine/Load/LoadGraph.h`), filled anew for every level: a step names what it
needs, and that is the only order there is besides the main line's own. `CLevel::net_Start` writes the game's table,
`IGame_Level::PlanWorld` the part every world has (the collision, the level's files, the renderer's steps through
`IRender::level_Load`, the weather), and the world under the main menu (`CMenuWorld`) uses that part without a game.

| Lane | What it holds |
|---|---|
| Main | what belongs to the thread of the frame: the scripts, the server, the game's objects, shaders, visuals. One step after another in the order of the table |
| Beside | a job, as soon as what it needs is done: the collision, the geometry's buffers, the occluders, the plants' kinds and models, the trees' collision, the water, the openness and the snow of the level |
| Mark | something a step brings about on its way. There is one: the level is known (`IGame_Persistent::LEVEL_KNOWN`) as soon as the player's server object is there, in the middle of reading a save, and the level's files are read beside the rest of it |

- A step beside the main line reads files and does arithmetic. It makes no shader, runs no script and never waits for the main
  line; what it writes is read by nobody before a step that names it among its needs.
- A new part of the loading goes beside the main line unless it needs the thread of the frame, and needs what it really uses. A
  need that is no step and needs that go round in a circle end the loading with the names; `src/tests/load_tests.cpp` holds the
  graph to all of this.
- The loading screen belongs to the main line. A step has the stage the player reads (`title`), shown when the line comes to
  it, so the stages and the bar go the same way whatever runs beside them. While the line waits, the screen is drawn and
  the window's messages are taken. After a step with a `rest` the program goes once round its loop.
- A step that fails says so with `give_up`: what has not begun is passed over, and the last step, which comes after everything
  that runs beside the line too, takes the level down. Whoever leaves a loading half way (a disconnect, the end of the program)
  does it by `LeaveLevel`, which calls `drop` first: it waits for what is under way. `IRender::level_Unload` takes down
  whatever part of a level there is.
- The level's own files are read ahead of the steps that take them, from the moment the level is known (ASSETS.md, "Reading
  ahead").
- A saved game of the level that runs is loaded over it: its objects go (`CLevel::remove_objects`), the level stays. What a
  game leaves beside its objects - what the creatures knew, the fights, the trade, the bodies in the world, debris, cartridge
  cases, carried sounds, broken ice, trails in the snow - goes at the same moment (`forget_game` in
  `src/xrGame/run/Level_network.cpp`), and so at the end of a level too. State kept outside an object by its number belongs there:
  the next game gives the numbers again.
- Models of the objects that will stand round the player are announced to the loaders (ASSETS.md) once the level's shaders are
  there, and wait for the first updates of the level.
- `-load_serial` does the same table on the main line's thread alone, in one order. A level that is wrong only without it has a
  step that does not name all it needs. The level is the same both ways: the pieces of the store of cooked data are named by
  what they were made of - the collision, the nodes of the AI, the trees, the ranges of the visuals - so after a load of each
  kind `dar_cooked` says that the second one made nothing.

The log says what a loading took: `[loading] done in S s` with the sums of both lanes, a line for every step of ten milliseconds and
more (from when to when, how long, how long the main line waited for its needs), `[loading] what it waited for` - the chain
of steps that made the loading as long as it was: only a shorter one of those makes it shorter -, and `[loading] the level is in the
picture S s after it was asked for`.

## 3. The frame

The phases of a frame, in order. A system is a line of a table: its name, its phase, the data it reads and writes and,
where the place in the table is not enough, the system it follows (`src/xrEngine/Frame/FrameSchedule.h`). The engine's
table is `src/xrEngine/Frame/FrameSystems.cpp`, the game's is `src/xrGame/run/frame_systems.cpp`; within a phase the game's
systems come first. The thread follows from the phase: Beside is one line of work beside Render, everything else runs on
the primary thread, one system after another. A system of Beside and one of Render that touch the same data stop the
start with both names, unless the table says why that overlap is whole. `dar_frame_schedule` prints the frame with the
time of each system.

An object registers nowhere for a frame: it is updated by its owner, or hands its work to a queue (`WorkQueue`,
`src/xrGame/object/frame_systems.h`). A queue is run by the system that owns it, in the phase of that system: most in Beside,
`carried` in Pose, where the primary thread settles the weapons once the skeletons are posed.

| Phase | What happens |
|---|---|
| Input | the clock; devices are pumped to the last event; the player's command of the frame is made; what the keys asked for - a thing a script makes, an event - is heard at once, so the scripts find it on the update that follows. A frame waits for the card ahead of all this, not in the middle, wherever that costs no frames (VULKAN_RENDERER.md, section 9) |
| Time | the console, the streams' finished work, the weather snapshot |
| Schedule | thinking: the scheduler runs what is due within its budget; plans, targets, intents; what the life of the world came to is carried out ("life") and told to the scripts ("life callbacks"); then the zones hear who came and who left |
| PrePhysics | movers turn intents into motion: characters, vehicles, flyers, doors, lifts |
| Physics | fixed steps of 0.01 s; contact events are recorded and replayed to the game in a stable order |
| PostPhysics | interpolated poses are published, the player's place first of all; where the movers are is read off their bodies; debris takes its steps |
| Objects | the frame update of all objects but the player and what he carries, on the places the steps of this frame left: weapons, timers, animation state; then the destroyed ones go, and no later phase meets them |
| Camera | a last look at the devices; the update of the player and what he carries: the camera stack, the view the first-person hands hang on, the weapon; what follows all of them: contacts with surfaces, the bodies in the world, the listener |
| Interface | the HUD and what of the level follows the eye or the shots: its scripts, the tracers, the shells; the menu, the windows of the game and the loading screen; the view is fixed; the effects and the crowds take their steps (`EFFECTS.md`, "How it works") |
| Pose | who came or went among the restrictors is put into the lists of the creatures; the first-person hands and all they hold are placed and posed, once; the legs of people who walk get the clip and the moment of it that fit their way and their feet ("matches": jobs search, the clips are started on the thread of the game); the motions advance and tell the ends they come to; the skeletons the last frame read are posed by jobs: layers, limbs, bounds, palettes; the weapons settle in the hands of others and the light fixtures at the bones that hold them; from here to End a pose stands still |
| Render | the picture is recorded from what was published |
| Beside | jobs that run beside Render over data it does not read: perception, paths, bullets, what the entities hear of their objects |
| End | queues are swapped; what is due but in no hurry takes the time the frame has to spare |

So a key reaches the picture of the frame that hears it: the player's turn asks his body for the motion, the steps give
it, and the camera stands where the body came to. What the frame update of an object asks of the physics - a push, a
blast, the walk of a creature - is stepped in the next frame, before the update that shows it.

The view is made last of what moves. Whoever the player looks through, and all he carries, wait in
`CObjectList::Update` for the Camera phase. There `CInput::LastLook` tells what the mouse, the sticks, the gyroscope and the
touchpad moved while the turns, the steps and the other objects took their time, by the same calls as in the Input
phase, so sensitivity, limits, windows and scripts hold and nothing is told twice. It stops at the first press: a press
is heard in the Input phase, with the view it was made at. The camera, the hands and the shots of a frame see one view,
and nothing turns it afterwards.

**Time to spare** (`Device.spare_time`) is a part of what the primary thread waited in the last frames for the card and for
the frame limit. A system of the End phase that has work which may wait - the collector of the scripts - takes it from
there and says how much it used, and the wait that follows is shorter by as much. A machine whose processor holds the
frames back has none.

The time of a frame is read once, into `Device.clock` (`src/xrCore/FrameClock.h`): microseconds of the world and of the
computer, in 64 bits. `dwTimeGlobal`, `fTimeGlobal` and what scripts are told follow from it, and new code takes the
clock. The `timers` of a shader are its `waves`: they begin again every 14,200 seconds, where sines and scrolls pass
unseen, so the tenth hour of a session moves like the first.

### Thinking in turns

What need not happen every frame takes turns of the scheduler (`src/xrEngine/xrSheduler.h`): creatures, items, zones,
particles, the offline life. An object says the shortest time between two of its turns (`t_min`, no less than 30 ms), the
longest one (the middle between `t_max` and a second) and, after each turn, how little it matters now (`shedule_Scale`,
0 to 1): that is the place of its next period between the two. The player's character takes its turn every frame, before
all others.

- **Importance.** The distance to the camera over 200 m. An object in the picture is as near as the lens shows it, a
  creature that fights is taken as half as far, a body nobody sees as three times as far; a script that asks a sniper for
  prompt updates gets the shortest period.
- **Order.** Slots with a number of registration. What is due goes the most late for its period first, and in the order
  of registration where that is the same: the same calls make the same order.
- **Budget.** The cost of every object's turn is measured. A frame gives the turns what they need on the average and a
  quarter more, from 1.5 to 10 ms, and but for the first one no turn begins that is not expected to fit; what is late by
  a whole period may use the 10 ms. So what falls due together is spread over the next frames, and too much work makes
  the periods longer, all of them alike, and not the frames. Behind the loading screen there is no limit.
- **Phases.** The first turn comes in the frame after the registration, the second one after a part of the period that
  the number of registration gives: what a load or a squad brings at once does not think at once for ever after.
- **Threads.** Objects are registered and leave from any thread, in the middle of a turn too. Turns run on the primary
  thread, the offline life's as well: its update runs the scripts of the game, which reach the news, the map, the
  sounds and the windows, so there is no line it could work beside.

**The life of the world takes no turns.** Its step (`src/xrLife`) is a job of the lane for work beside the frame, at
most one at a time and none when nothing is due. It reads what the frame has told it and publishes a whole state that
nobody changes any more; the system "life" then carries out what follows, in 0.25 ms of a frame: a squad that sets out,
a seat, a birth, a death. What the scripts decided of it is asked there, on the primary thread ([`LIFE.md`](LIFE.md),
"The step").

`dar_scheduler` prints every class of objects with its turns, their cost and how late they came, and how long the updates
took, since the last call.

### What happens to an object

An object of the level has two sides: the entity of the server, which the offline life and the save know, and the object
itself. What happens to it is a `GameEvent` (`src/xrGame/base/game_event.h`): a type, whom it happens to and a payload of its
own for each type. `Level().Post` changes the entity at once (`xrServer::Apply`: who holds what, who is dead, money) and
leaves what the object has to hear for the next round of messages, where `CGameObject::OnEvent` gets it, in the order it
was said. What the server refuses, no object hears.

- **From the parallel run of the creatures** (`WorkQueue`, a key a creature) an event waits until all of them are done
  and is applied at the next round of messages, or ahead of a save that is taken before it, in the order of the
  creatures and not of the threads: one thread changes the server's side.
- **Packets stay where bytes are the contract**: the `STATE` and `UPDATE` of the server's entities with their Lua
  overrides, the spawn an object of the level or a script asks for, the client data of a save, the change of a level
  that scripts read, and whatever a script sends. An `M_EVENT` of a script is read into the same event at the door
  (`GameEvent::Read`).

An object is made from the entity itself: `net_Spawn` gets the server's entity and no copy of it, so what a script does
to the entity after `alife():create` is in the object, and what the spawn repairs of it is what the save keeps.

- **An announcement, not a packet.** `xrServer::Announce` gives the entity a ticket (`CSE_Abstract::spawn_ticket`) and
  the level a `SpawnNotice` with the id and the ticket. The level makes the object of it after the object of whoever
  holds the entity. An entity that went offline or was destroyed meanwhile, or that was announced again, has another
  ticket, and the notice is passed over.
- **Whose turn it is** (`Spawner`, `SpawnQueue`). What a script or an object of the level asks for, the player and
  everything a level begins with are made in the round of messages that brings the notice, in the order of the notices.
  A frame has two rounds: one after the devices are read, one after the scheduler. What comes online by itself waits: an
  object with everything it holds is one unit and is made whole; the nearest unit goes first, a squad is as near as its
  nearest member and goes one after another, and ten milliseconds of waiting count for a metre. A frame has 2 ms for
  them and makes one unit at least.
- **The assets are asked for with the notice** of one that waits, and of everything a level begins with, which is made
  one after another: the entity's model and every sound its section names, in the voice of its owner. A unit is passed
  over until they are there, 250 ms at most. What is made at once in the middle of a level reads its own; two who want
  one sound at the same time read it once (`CSoundRender_Core::i_create_source`).
- **Between the two** the entity is online and `level.object_by_id` answers nil. On the server's side it can be taken,
  given and let go of, and its object is made with the owner it has by then. An event for one that waits makes its whole
  unit first, so whoever is spoken to hears it. One that is released goes at once, and the level hears nothing of it.
- **While `net_Spawn` runs** the entity stays: one that its own spawn releases is deleted when the spawn is over
  (`xrServer::Held`). A `net_Spawn` reads the entity and writes into it only what is true of it from then on.

An entity leaves one way (`xrServer::Destroy`), whether for good or only the level when the simulator takes it offline:
what it holds goes before it, and of each the level hears that its holder let go of it and that it is to go.

An object that is told to go (`setDestroy`) goes in its turn too: a frame takes as many as fit into 2 ms by what the last
ones took, one at least (`FrameShare`). The scripts' binders hear of all of them in one round, then whoever watches one
of them, and all are whole still. Until then the object is there for those who point at it and for nobody else: it is
not updated, it left the spatial index in the moment it was told - so no picture, no ray and no query has it -, and the
look-ups of the scripts (`level`, `iterate_*`) answer nothing for it. `level.object_remains(id)` alone still says yes:
whoever clears up after an object (`safe_release_manager`) waits for its no, because the farewell of the binder needs the
object's `db.storage` and its entity. All of them go at once when the id of one comes back to the level and when the level
ends.

**An entity hears of its object once a second**: `net_Export` writes the object's state into a packet that is no more
than memory, and the entity's `UPDATE_Read` reads it there and has to read all of it. The objects take turns by their ids
(`CLevel::StatesOfFrameToServer`): a frame has as many of them as its share of the second is. A save and the way to
another level take the states of all of them first (`StatesToServer`), because they have to be of one moment.

### Parts of an object

What an object can do beside what its class is, is a part: an `ObjectPart` (`src/xrGame/object/parts/object_parts.h`), a small
class that knows the object as a `CGameObject`, has keys of its own in the object's section and is asked for by its type,
`object.part<Parts::Leaping>()`. A new ability is a part and never a class between two others; two abilities of one thing
are two parts. What only a creature can do, by its mind and its motions, is a `CreaturePart` (below): it knows its body as
a `CBaseMonster`, takes its numbers from the kind of it and is played by its control. What any object may have - seats, a
chassis, a hiding place - is an `ObjectPart`, in a creature too. `part<>()` of a creature answers for both.

- **Where parts come from.** The class gives them (`WithParts<CArtefact, Parts::Rolling>`), or the section names them
  (`object_parts`, the table is `parts/part_kinds.cpp`), any object of the level alike. An object has one part of a kind,
  in the order they were given, and has them before it is loaded.
- **The moments** a part may have a word at: `load`, `spawned` and `leaving`, `frame`, `think` (the object's turn in the
  scheduler), `hit` (on its way to the object, which gets what the parts leave of it), `event`, `body_made`,
  `can_be_taken`. What a part does not override is known when it is compiled (`ObjectPartKind::moments`), and an object
  none of whose parts has a word at a moment spends one test on it; an object without parts has a null pointer.
- **A part owns what it makes** and lets go of it in `leaving`; others it remembers by `ObjectRef`. What it calls into a
  body's contacts creates and destroys nothing. What of it a save has to keep goes into the extension save as a component
  (`save_components.h`).
- **A kind is a name, not a class.** The class ids and the scripts know most things by names that differ in nothing or in
  their parts: `using CMercuryBall = ObjectKind<WithParts<CArtefact, Parts::Rolling>, "CMercuryBall">;`
  is a type of its own, as a class of Lua has to be, registered by `register_kinds` with its bases. The kinds are lines of
  `artefact_kinds.h`, `weapon_kinds.h` and `item_kinds.h`; a file for one that does nothing of its own is not written.
- **What can be carried is one class**, `ItemObject<Item>` (`inventory_item_object.h`): it tells the item and its body what
  happens to them, in one order for everything. What is taken in uses is `ItemObject<CEatableItem>`.

## 4. Jobs

`TaskScheduler` (`src/xrCore/Threading/TaskManager.hpp`) has two lanes.

| Lane | Added by | What for | Threads |
|---|---|---|---|
| Frame | `AddTask`, `ForEachIndex`, `xr_parallel_for` | short work somebody waits for within the frame | the primary one and a worker for every other processor thread |
| Background | `AddJob` with a `JobPriority` | loading, encoding, baking, compiling: work of any length that no frame waits for | as many as there are workers, below the threads of the frame |

- **A task has a name and a handle.** The name is its zone in the profiler (section 7), so the work itself needs none. The
  handle has a generation: it may be kept for as long as anybody likes and never comes to mean another task.
- **What comes after.** `After{first, second}` begins a task when others have finished, in either lane; nothing blocks for
  it. Jobs that each follow the last of their owner are a queue: no thread, no lock around the whole, one at a time and in
  order.
- **Parts.** A task adds parts to itself by its handle and is finished when they are. A loop within a task is of the task's
  group too.
- **A wait** runs what it waits for if nobody has begun it, then what belongs to it, and nothing else: it lasts no longer
  than its own work. A task of the frame waits for no job.
- **The background gives way.** `High` is what somebody waits for: it begins at once, whatever else is at work. `Normal`
  and `Low` never take the last thread, and while the player plays (`SetInPlay`) they share a quarter of the processor's
  threads, two at least, on its economical cores where it has them. `Low` never takes the last of these places either: it
  may go on for minutes, and `Normal` begins beside it. A `Low` job nobody has begun when the game ends is left undone. A
  loop in a job is done by the threads of the background.
- **Per thread.** What is kept once for a thread - a mask, a solver - has `GetThreadsCount()` places and is found by
  `GetCurrentWorkerID()`, for both lanes.
- **The end.** `Stop()` finishes the jobs before the file system and the memory go; what is added later is done on the spot,
  so nobody adds a job under a lock the job takes. A service that sends itself the next job under its own lock does it by
  `AddServiceJob`: after `Stop()` such a job is over without having run.

The keyboard, the mouse, the gamepads and the outputs of sound have the threads of `xrDevices` ([`DEVICES.md`](DEVICES.md)); no
other part of the engine reads a device or waits for one.

A subsystem makes a thread of its own only when it waits on a device, the network or the operating system: a
`Threading::OwnThread` (`src/xrCore/Threading/OwnThread.h`), or `Threading::RunThread` where it computes with the engine's
numbers. `xrContentSync`, which stands before the base, is given its threads by the program that uses it
(`src/xrContentSync/Workers.h`). Lua runs on the thread that owns it. `src/tests/jobs_tests.cpp` holds the rules; its suite
`jobs_bench` measures how long a job somebody waits for takes to begin and a loop of the frame to end, alone and beside a
background that is full.

**Scratch memory.** A list that is built, read and forgotten within one call is a `ScratchVector` in a `ScratchScope`
(`src/xrCore/Memory/Scratch.h`): room in an arena of the calling thread, given back when the scope ends, so what runs
per frame and on several threads at once asks the heap for nothing. The stack is not asked either: a length that
content, a save or the player decides would end it, and `alloca` stands nowhere in `src`. A list kept in a `static` or
`thread_local` variable is no substitute: a thread that waits may run the same function again before the first call
returns. Only a step the frame takes once, on one thread, may keep one - the package of the lamps, the light grid, the
plan of the plants -; what a view, an object or a turn of a loop calls has none. The scopes of a thread end in the
opposite order to that in which they opened, only the last one opened takes room, and no pointer into it is kept. What
is handed from one part of the frame to another belongs to the part that made it. `src/tests/scratch_tests.cpp` holds
the rules.

`Random` is a stream of numbers of its own on every thread (`src/xrCore/_random.h`), grown from one seed of the process,
which `-random_seed <number>` sets; the main thread's is stream zero, so its numbers can be repeated. What has to come
out the same every time is drawn from a `RandomStream` with a seed of its own, and what already grew from a seed in a
released game - grass, the sway of a shot, the order of weathers, tables of noise - stays on `LegacyRandom`. The C
library's `rand` is used by nothing.

## 5. The contracts of moving things

`src/Common/world`, headers only, no classes of the game:

- `BodyFrame` - position, up, forward, velocity and what the body stands on. The default is a walker on the ground, and
  its numbers are the old ones.
- `MotionTarget` - what a path hands to a body: a point, an up, a speed, a `Locomotion`.
- `ControlIntent` - what a player, an AI driver or a script wants of an object in this frame.
- `ObjectHandle` - an object's id with the generation of that id, which is raised whenever an object leaves it.

**The player's word** goes one way. `CInput` tells of the devices in the order they spoke, a turn of the mouse before the
shot that followed it. `CLevel` finds the action of a key in the context of the moment (`ActionMap`: the whole game,
aiming, a seat) once, at the press; its holds and its release are of that action, and whoever was given the press is
given the release. The actor keeps what is asked in a `PlayerCommand` until the next update of the body: on foot it is the
bits of the movement, in a seat a `ControlIntent`. A seat hears of no key and no device.

**The player moves in one mode at a time** (`src/xrGame/player/PlayerMovement.h`): on the ground, in the air, on a ladder,
in a landing roll, in a slide, over an obstacle, in a seat, through walls, dead. One table says what leads from which mode to which, and
the first line that holds is taken; no mode is without a way out, death too, for a script may take it back. What lies over a mode - a jump, a landing, a crouch, a lean, a sprint, water, the
slow-down of a hit - is a value of its own. `CActor` gathers what the body and the things around it say (`MoveSense`),
`Plan` answers which way to go, at what gait, and whether to jump, the physics step is taken, and `Settle` is told how it
went; what else has to happen (a camera, the hands, a callback) comes back as news and is done in one place,
`CActor::AnswerMovement`. A key does one thing for one press: a jump key that has ended a slide, or was held over a slide, a
landing roll or a landing, asks for no jump until it is pressed anew. The machine knows no object of the game, so the native tests go over the whole table. Scripts,
saves, animations and creatures read the movement as the old bits of `EMoveCommand`, which `Bits()` alone makes: nobody
sets a bit. How fast a gait is `Gait.h` works out, from his section and `configs\engine\player_gait.ltx`; the numbers of the roll stand in
`configs\engine\body_motions.ltx`. The body walks, rolls and
climbs in the frame `CActor::WalkFrame()` answers, the one place the actor's up is taken from.
Over an obstacle the body is placed by the parkour (`ActorParkour.cpp`): it neither walks nor falls nor is hurt, and is let go of
when he dies, takes a seat or is put somewhere else. `ObstacleSearch`
measures what is before the player with boxes, over an interface the tests answer with boxes of their own, `Parkour` chooses the
motion and its cost, `ObstacleMotion` fits a motion of the whole body (`BodyMotion`, rows of keys) to the size of the thing.
`PosedBody` shows a pose of a motion, of the landing roll too, on the skeleton by the layers of its pose, with a weight. While
he is on the way it is looked at whether a door, a creature or a car has come to where he goes: then he is let go of where there
was room for him last.

**One object remembers another** by `ObjectRef<T>` (`src/xrEngine/ObjectRef.h`): one read of the table of ids and one
comparison, from any thread; empty once the object is gone, whoever has its id since, in the next level too. T is the
object's class or a part of it. **What has to react to an end** keeps an `ObjectWatch` with whom to call: only the
watches of the objects that went are told, once, in the order the objects were queued and the latest watch first, with
the object still whole. A module that stands below the table keeps the handle and is told whom to ask about it: a sound
knows whose it is by `SoundOwners`. **A list of what is remembered of others** (`CMemoryManager`: what a creature saw,
heard, was hit by and fears; what a mutant holds of enemies and bodies; `CAgentManager`: the enemies, the fallen and the
grenades of a group) is a list of references: its owner takes the lost ones out at the start of a turn, before a save
and before a script reads it (`erase_lost`), and whoever reads it in between passes over an empty one. An object goes
only when the objects' phase ends, so nothing is lost in the middle of a turn. No class of the engine hears of the
end of an object it did not ask about. Scripts do: `net_Relcase` of a binder's Lua class is a promise to mods, called
for every object that goes, and only the binders whose class defines it are gone through
(`CScriptBinder::tell_of_farewells`, which the level hands to `CObjectList::o_farewell`). Handles are never saved.

**A creature** is a body (physics character, `BodyFrame`), a locomotion (`Walk`, `Surface`, `Fly`, `Wheels`...), a
navigation space, senses, a brain and abilities. The navigation spaces - the level's graph for the ground, a volume for
flight, a graph of surfaces for crawlers, clearances for vehicles - are asked by the same agents with the same tickets and
answer with the same paths. **A flyer, a crawler and a driver are combinations of these parts**, described by a section.

What a creature is made of is its `CreatureKind` (`src/xrGame/creature/ai/monsters/creature_kind.h`): rows of words with its
motions (`motion_set.h`), its leaps and its answers to events (`creature_moves.h`), its senses, habits, mind and parts
(`creature_traits.h`). A species is a preset, the engine's rows of it (`configs\engine\species.ltx`), and a config lays its own
over them; the class of a species is what the factory and the scripts name, with no behaviour of its own. A new thing a
creature can do is a `CreaturePart` (`creature_part.h`): a class of its own that takes its numbers from the section,
listed in `creature_part.cpp` and given to any creature by a row `part.<name>`. A mind that lives by a part - the
bloodsucker's by `Vampirism` - asks for it and not for a class, and the script calls that lead one
(`script_game_object_use2.cpp`) find it in any creature. Whoever asks a creature about itself reads its kind or
`part<Part>()`, never its class.

**What carries the body** is its `CreatureDrive` (`src/xrGame/object/creature_drive.h`, the drives themselves in `drives/`):
one class for each way of moving, listed in `creature_drive.cpp` and named by the row `drive` of the kind. It moves the
body for a frame, puts and turns it, turns its eyes, and says its `BodyFrame` and how fast it goes; `CCustomMonster`
asks the drive it has now and goes over to another with `move_by()`. `WalkDrive` is a character of the physics on the
ways of the ground, `HoverDrive` a body over them; both are `GroundDrive`s, which means that the movement manager finds
the way and keeps it, while the drive alone knows what following it takes. `FlyDrive` is one whose `CFlight` finds the
way: of the ground it takes the end alone (`CreatureDrive::finds_own_way()`, asked by `CGroundRoute`), and a part may lead its
flyer for a while - `Swoop` an attack, `Wings` a landing, after which the creature goes over to its feet. `ClimbDrive`
takes the end alone too and goes there over walls and ceilings (below). A drive with
a space of its own finds its way by itself in `move()`; when nothing leads to a node (`leads_nowhere()`) the brain hears
of it as of a way over the ground that is not there. A `GroundDrive` that has looked in vain says so once
(`leads_nowhere_to()`): the node is taken for out of reach for some seconds and looked for again after them. A flyer looks
as it comes near: high over the end of its way there may be no room where a way leads to the end itself.

**A creature thinks in the angles of its own level.** All its yaws and pitches are those it would have if what bears it
were level ground. The drive translates: `to_level()` before a heading or a pitch is taken of a direction, `from_level()`
before a direction is made of them, and for who stands on the ground both change nothing. The axes of that level follow
from the body's "up" alone (`src/Common/world/BodyLevel.h`), so a yaw in a save means the same when it is read. Where they
turn under the body - round an edge, on a platform - `CreatureDrive::turned()` says how far, and who keeps a heading
over frames adds it. No code of a creature calls `getH()` of a direction of the world, or takes `y` for its height.

**A leap** is a `Nav::Leap` (`src/xrNav/Leap.h`): thrown from a surface to a surface, "up" turning evenly from the one to
the other. `CreatureDrive::leap_to()` answers the least one the body can do from where it is, or none; `leap()` throws it.

**A body on a wall** is a `Nav::ClimbBody` (`src/xrNav/ClimbBody.h`): a place, its "up" and how it got there in the frame,
held by a surface or in the air on a leap. It knows no game, so a crawler is proven on a level drawn in a test
(`src/tests/climb_tests.cpp`). `ClimbDrive` gives it the steps of its `CSurfaceRoute` and asks `Nav::Foothold` the rest of
the level's collision: what is the nearest surface with room for it, whether one bears it still - once for a place, until
it or the ground is another one -, what is under it, whether a leap is clear. It lets go where its way drops and as it dies. The surface it is on is found again wherever the body is
put - by a load, a script, the end of a scene -, so a save knows nothing of it. Its kind is `SupportKind::Surface`, and
what is of the ground alone - snow, grass, prints, a run straight ahead - asks for that.

Its character (below) holds on with it. Where nobody is near, the way leads the character and gives it its "up". Among
others and on what moves the character goes by the steps of the physics, and the drive takes the place and the "up" from
it. Where the level does not bear the body the drive wakes the character: it finds another body that does and is carried
by it, or falls on its feet.

**A way** is asked for and answered (`src/xrNav`, a module that knows no game):

- `Nav::Space` answers a `Nav::Query` - from a node to a node, the kinds of links it may go by - with the nodes of the way.
  The ground of a level is `CGroundSpace` (`ai().ground()`), over the level's graph; another space with nodes is another
  class, and what asks does not change. The air and the surfaces are made as somebody goes there and are asked otherwise
  (below).
- **No frame waits for a long way.** A creature's way is a `Nav::Search`: it sees so many nodes in a frame (`slice` in
  `configs\engine\ground_ways.ltx`), about two milliseconds of a worker, and goes on in the next one. Meanwhile the
  creature walks on by what it has, and the way it gets begins where it has come to. Only who needs a short answer at once
  asks the space itself and says how many nodes that may take.
- **There is a way over the ground exactly when nodes lead there**, however far. The first slice looks node by node, and most
  ways end there. A farther goal is planned for over the level's pieces (`LevelGraph::CPieces`): the nodes of a cluster of
  32 x 32 cells that reach each other inside of it, with the crossings between them. The plan is cut into legs of clusters a
  slice does see whole, and each is searched node by node, from the last one to the first (`CGroundSearch`). What is closed
  to the one who asks, the links it goes by and steps that lead one way count in the plan as they do in a search. A goal on
  another island than the start is refused without a search. The pieces are made as the level loads; where links change, the
  game thread makes the clusters there anew with the change itself (`CLevelGraph::refresh_pieces`), so no search waits for it.
- What closed nodes make of a cluster is found once for those that are closed to one search after another - the border of
  what a creature minds (`LevelGraph::CBorder`) - and anew for each plan only where nodes are closed to that search alone, such
  as an obstacle's.
- `Nav::Profile` is what a creature is to the ways: its space and the kinds of links it goes by (`nav_links` of its
  section; none unless it says so).
- `Nav::Service` holds the questions (`GameFrame::paths`). A creature has one `Nav::Agent` for each thing it asks for: it
  asks on the game thread and gets a ticket, `solve` runs on a worker beside the picture - in slices over several frames
  when it is long -, and `answer` comes on the game thread in the phase End, in the order of asking. So nothing a
  creature goes by changes while somebody reads it, nobody waits, and a question asked anew or given up is answered to
  nobody. An agent's `Patience` says how long who found no way is not heard. What must have its way in this very call does
  the first part of the work itself: a short way is there, a long one is gone on with by the workers (`Agent::carry_on`).
- Each creature has a search of its own, however many go off at once: their goals and what is closed to them differ
  (OPTIMIZATION_PLAN.md, "Ways under an alarm"). A field from a goal that many share is what crowds have (`crowd::Ways`).
- A path is `Nav::PathPoint`s: a place, its node, the speed's index, the up of a body there and how it is come to: on foot,
  over a surface, by letting go. `Nav::advance` goes along it by a distance, `Nav::ahead` looks where a distance leads,
  `Nav::target_of` makes the `MotionTarget` of a step, `Nav::up_at` says how a body leans between two points.
- `Nav::Mover` takes the body there and answers where it came: `CGroundMover` is the character of the physics. Following
  a path and moving a body know nothing of each other.
- `Nav::Crossing` is a body's place on a link by the time since it began. The line of a way ends where a link begins; the
  body is led over it and asks for the line past it (`CMovementManager::begin_crossing`).
- What the restrictors a creature minds come to is a `CRestrictionSnapshot`: the places and the nodes it may be at, the nodes
  its ways may not go over, the nearest place it may be at. It is made once and does not change, so once it is made
  workers ask it without a lock; whoever asks before that makes it, and whoever asks while it is made waits for it. The same
  goes for the two things a snapshot finds out for the first who needs them: which nodes of the border lie beside open ones,
  and what the border makes of a cluster of the ground. Creatures that mind the same restrictors share one. The game thread
  puts another in its place, while no worker asks: a creature's own list as it changes, and what everybody minds once a
  frame, in Pose - however many restrictors came or went, the lists are put together once and the background is given what
  they come to (`CSpaceRestrictionManager::settle`). As a level is left nothing is put together any more. While one of a
  list is not on the level, the list holds nobody. In a profile it is `restrictors: made` and `restrictors: waited for`.
- The nodes of a restrictor - those it touches, those it holds whole, those its edge goes through - are sets of bits
  (`LevelGraph::CNodeSet`), read off its `Volume` once for all who mind it. Whether a node is open is a bit or two, and the
  border of a way is closed and opened in the mask of a worker (`LevelGraph::CNodeMask`) by words of 64 nodes.

`CGroundRoute` puts these together for what walks: the nodes from the ground's space, the line over them from
`CDetailPathBuilder`, both on the worker, both taken at once. The goal is read when the way is asked for, the wish when
the work begins; what a script changes in them after that leaves the answer not actual, and the creature asks again.

**The air** of a level (`Nav::AirSpace`) is a sparse tree of voxels, for a body of one size: a voxel is solid when the body
in its middle touches something. It is made of columns of 64 voxels a side, from the ground to over the level's top, each
with its tree of cubes of 64 children (`Nav::AirColumn`).

- A voxel is 1 m, half of that on a level under 300 m, and larger for a large body, never more than its radius or half its
  height. What lies below the lowest solid voxel is solid; round the level and over it the air is free.
- `LevelAir` (`src/xrGame/level/level_air.*`) has the columns made out of the level's collision. What a body flies through is what
  lets one through, water and the walls of the player alone excepted.
- `Nav::AirSearch` finds a way from cube to cube by the straightest line the air allows (Lazy Theta*), draws it tight and
  rounds it for the body's turn. It works in slices and waits for the air it does not know. An end without room for the
  body - a place on the ground - is reached from the nearest place that has it.
- `Nav::aim_along` says where to steer to keep to a line, `Nav::evade` how to pass the others in the air
  (below).
- `Nav::FlightBody` is the body: it takes an order for a step - where to steer, how fast, what to look at - and flies it by
  its `Nav::FlightModel`: the thrust, the brake and the weight that a climb takes of it, the turns it can make by its speed,
  its lift and its lean, how it comes into a turn and out. It hangs under a rotor or flies on wings that cannot stop. It
  goes by steps of 0.02 s, so it flies the same way at any frame rate, and `seen()` is where a frame shows it. `effort()`
  is the share of its thrust it flies by: what its motions and its sounds go by.
- The figures are in `FlightFigures.h` and only give orders: round a place, aside from a threat, down to where it sits and
  up from there (`Nav::Touch`, over a link of the kind takeoff), an attack out of a dive (`Nav::Stoop`).

`CFlightRoute` is the way of one who flies. While nothing stands between a flyer and its goal, while its way is not found
yet and where there is none, it flies straight at the goal; `leads_nowhere()` tells the one from the other. `CFlight`
(`src/xrGame/creature/flight.h`) puts the body, the way and the figures together and is what the helicopter and the crows fly by:
it is told to go somewhere, to stay about a place, to go round it, to land, to attack, and does so until it is told
something else. The perches of a level, the links of the kind takeoff that go both ways, are kept by `LevelAir`, each for
one at a time. What scripts are told and what a save holds stays the flyer's own; nothing of a route is saved. A sound of
flight goes by `FlightNumbers`.

**The surfaces** of a level (`Nav::SurfaceSpace`) are a graph of surfels for a body of one size, a ball that rides on what
it is on. A surfel is a place on the collision with the way it looks there: floors, walls and ceilings are of one kind.

- The level is counted in cells of 0.7 m, larger for a large body, and a cell holds at most one surfel for each of the six
  ways a surface looks along the axes. One is where the body has room and is not inside of something. It is linked to those
  in the 26 cells around it to which the ball gets without losing the surface: straight - over even ground, a gap narrower
  than half the body, through the corner of a room - or over a bend: round the edge of a wall or a roof, round a sheet
  without thickness, onto a step. It also knows what is under it, no deeper than 6 m, for who lets go.
- They are kept in tiles of 32 cells a side (`Nav::SurfaceTile`). Two tiles come to the same on both sides of their border.
- The ground stays the level's graph. `Nav::SurfaceFloor` is that graph to a crawler: a surfel that stands on a node of it is
  where one leaves the ground or comes back to it, and over the ground itself nobody goes from surfel to surfel.
- `Nav::SurfaceSearch` finds a way over both by what a creature likes (`Nav::SurfaceTaste`: what a metre of wall or of
  ceiling is worth, how deep it lets itself fall). It goes over the ground alone while the ground leads there; when it does
  not, or the creature climbs by choice, the surfaces along the ground are looked at too. A place above the ground belongs to
  the node under it, and one the creature may not be at closes what is over it. The line is straight wherever an even
  surface is whole around it, and the body leans over an edge.
- `LevelSurfaces` (`src/xrGame/level/level_surfaces.*`) keeps a space for each size of body. What a body goes through is no
  surface, water among it.

`CSurfaceRoute` puts these together for what climbs: it is told where the creature is and where it goes, asks as the others
do, under the creature's restrictions, and answers with the `MotionTarget` of a step. What holds a body on a wall is the
drive's matter (`ClimbDrive`, above); nothing of a route is saved.

**The roads** of a level are where its ground has room for a vehicle (`Nav::RoadSpace`): for every node of the level's graph
the distance to the nearest thing that stops a body of one height, a byte a node, no farther than 4 m. What stops it is a
wall, what hangs lower than its top, a step higher than its wheels take, ground too steep for it and the graph's own edge.
A narrow vehicle and a wide one ask the same space for the room they need.

- It is kept in tiles of 32 nodes a side, made out of the nodes and the collision. `LevelRoads`
  (`src/xrGame/level/level_roads.*`) keeps a space for each height of body. Storeys are apart: room is measured from node to node
  as they are linked.
- `Nav::Vehicle` is what the search and the driver know of a vehicle: its size, its axles, its tightest arc, how fast its
  wheels turn, how it gains and loses speed. Its place is the middle of its rear axle, which never goes sideways.
- `Nav::RoadSearch` looks for a way in two parts. The first goes over the nodes with room for the width, to the goal however
  far it is. Along that the second plans 50 m at a time how the vehicle is steered (Hybrid A*): from pose to pose by arcs it
  can turn, backwards where it has to, and right to the end by `Nav::turns_between` (Reeds and Shepp) as soon as nothing is
  in between. The last 20 m of a section are planned again with the next one. The arcs are a quarter wider than the
  tightest one, which leaves the driver something to correct with; only where that leads nowhere they are not.
- `Nav::Floor` is the level's graph to those who go over it without walking, `CLevelFloor` is it in the game.
- `Nav::drive_along` says how the wheels have to stand and how fast the vehicle goes at its place on the line, and
  `Nav::pedals` makes a `ControlIntent` of it. A vehicle that stands goes backwards by its brake, as under the player.

`CDriveRoute` puts these together for who drives: it is told where the vehicle is and where it goes, asks as the others do,
under the driver's restrictions, has the next section found before the last one ends, and answers with the `ControlIntent` of
a frame. Nothing of it is saved, and it knows no class of vehicle.
- Of two places in a row it goes by the first without a stop: the way to the second is found from the end of the way to the
  first and put after it. When there is none, the vehicle stops at the first and looks for it from there. What is known of
  the places is `Nav::DriveGoals`: a driver who is told something new, or passes a place over for having no way there, keeps
  of it only what is true of the place he goes to next.
- It is no faster than it can stop on the ground its driver has seen (`Nav::speed_within`): he looks along the line from his
  eyes, through what is transparent and as far as the fog and the light let him, some looks a frame, and what he has seen he
  knows. So a corner, a crest and the dark slow it down by themselves.
- A vehicle that pushes and does not get on is stopped by something nobody told it of. It takes that for an obstacle right
  before it and looks for another way; stuck so about one place several times, it leads nowhere. After the rest of who found
  no way it looks again, as if nothing had stood there.

**The air, the surfaces and the roads are kept one way.** A level nobody asks about costs nothing, and nothing of them is
kept on the disk.

- `Nav::TileStore` holds what is known of a level in tiles. One is made when somebody first looks there, and made anew where
  the level changes; until then it is what it was. Every tile knows when it became another: a search and a line remember what
  they were found with and ask the tiles they go by, so a change stops only those whose way lies there. The tiles nobody
  has looked at for the longest go when they outgrow their room, 24 MB for the air or the surfaces of one body; those a
  question looked at in the last round stay whatever they take. The roads are a byte a node and all stay.
- `CLevelTiles` (`src/xrGame/level/level_tiles.h`) is their owner in the game. At the end of the frame it hands what was asked for,
  the longest waiting first and no more than some tiles in a frame, to the loaders' lane, where the level's collision is
  read, and it adopts them on the game thread. The nodes of a road's tile are read on the game thread, where digging changes
  them.
- `Nav::Pursuit` says when a way is looked for again: at once for another place, now and then for one that moves a little or
  a way that is good no longer, and not while the last question is being worked at.

**Those who meet pass each other** by `Nav::Avoidance` (ORCA): the velocity nearest to the wanted one that keeps clear of the
others for some seconds, each side giving way by half. Flyers look for it in space, who is on a surface along the surface.
It is the same for everybody, needs no word between them, and where they stand in each other's way alike they go round by the
right. What stands still is no part of it: whoever asks looks along the velocity it was given and holds it back that way.
Crawlers know of each other and of the vehicles by `CRoadUser`, flyers by `LevelAir::flights`. A vehicle cannot step aside:
who crawls goes round it, and its driver brakes for every body that is on its line or comes onto it - people, beasts, other
vehicles, what stands or lies about and is higher than a step (`bodies_in`) - and plans a way round what stays there. People
and beasts on foot mind each other by rules of their own (`moving_objects.h`), which are not these.

**A vehicle** is a chassis with movers (wheels, tracks, rotors) that reads a `ControlIntent`, and seats. **A seat**
belongs to any object: a place with a role, views, a pose of the occupant, controls, a weapon and exits (`seats` in the
game's modules `object`, `creature` and `place`). The actor, an NPC and a turret's gunner sit in it the same way, and no
code of the actor names a class of vehicle.
- `Parts::Chassis` (`src/xrGame/object/vehicles`) is the part that makes a vehicle of an object. `ChassisDef` is what its section
  says; `DriveTrain` is the engine, the gearbox and the tank and knows no body; a `ChassisMover` turns the intent and what
  the engine gives into forces of its kind. `WheelMover` is the one of wheels and of tracks, over the wheels of the physics
  (section 5, "A vehicle"); a rotor will be another one beside it, and the part gives each of them the same intent. They
  move in the steps of the physics, in seconds of its own, so a slow frame and a fast one drive alike.
- The part does not ask who drives. Whoever sits in the driver's seat of an object with an engine under it moves it
  (`SeatHost::drives`, `SeatHost::operate`), and a class adds only what is its own: `CCar` its doors, its lights, its
  weapon and what breaks. For a driver who goes by the roads `on_road()` says what the vehicle is (`Nav::Vehicle`) and
  `wheels()` where it stands and how it goes.
- A helicopter flies and a creature walks by the ways the AI plans; neither has a chassis, so a driver's seat on them is a
  passenger's. `lift`, `pitch` and `roll` of the intent wait for the first mover that flies by them, and scripts do not see
  them until there is one.
- `Parts::Seats` is the part that holds the places of an object; `SeatDef` is what the section says of one. What a class
  has to say - a car with its doors and its engine, a turret with its gun - it says as the `SeatHost` of its own part;
  every other object has a plain one.
- `SeatOccupant` (`CEntityAlive::sitting()`) is the one way into a seat and out of it, for everybody. It asks the locks and
  the room (`ExitSearch` over an `ExitRoom`, which the native tests make up), puts the body where the seat is in every
  frame, and tells the body (`sat_down`, `got_up`) and the scripts. Whoever sits hands the seat a `ControlIntent` a turn:
  the player's comes from his keys, an NPC's from the order of a script and from `SeatGunner`, which aims a seat's weapon.
- `SeatDriver` is whoever drives without a hand on the keys: to a place, to where a script moves a point, along a patrol
  path, after another one. It puts the places it goes by into a `DriveCourse`, which knows the way to look at each of them,
  hands them two at a time to its `CDriveRoute`, keeps the engine and the lights, and tells what came of it. What it drives
  it knows by `SeatDrive` alone, which the host fills from the chassis (`SeatHost::drive_of`), a car with its headlights.
  The errand ends with the seat, and nothing of it is saved: whoever gave it gives it again.
- `SeatGunner` lays the weapon on the place its bullet meets the target at (`combat::meeting`): the target runs on, and what
  the seat is of carries the muzzle. His pace is that of his look in the world, so a platform that turns under him takes no
  aim away. Whom he fires at is the enemy his memory has chosen, or the nearest he sees when the hinges of the mount
  (`SeatHost::gun_reaches`) do not let the weapon be turned to that one.
- What the seat says the hands and the feet hold (`SeatDef::Anchor`) is a place in the frame of a bone of the object, and
  `CIKLimbsController`, which has the legs on the ground otherwise, bends the limb there over whatever motion the body
  plays: hands on a wheel turn with its bone and need no motion for it. Getting in and out has no motion, the body is in the
  seat or beside the object from one frame to the next.
- A body in a seat has no character of the physics, walks nowhere and is carried: whoever turns or moves a body by itself
  asks `body_carried()` first.

**A weapon** is a core on a mount (hands, a turret, a vehicle, a creature) that says where the muzzle is, how it moves and
who answers for the shot. The core is `combat::WeaponCore`: the trigger, the clock of fire, the spread and the line of fire;
the shots due in a frame leave each along the line of its own moment. What the weapon is fed with and what is being done to
it are not the core's: the magazine is `CWeapon`'s and the timeline of states `CHudItem`'s, and a gun that is part of a model
has one round that never ends and no states. The mount is `combat::IWeaponMount`: `CHandsMount` of who
carries the weapon (`CEntity::weapon_mount`), `CBoneMount` of a bone of a model, `CTurretMount` of a bone on two hinges. A gun
that is part of a model is a `CMountedGun` on either of the last two: a creature's needs the bone alone, the stationary gun,
the helicopter's and those of any object with the part `Parts::Turrets` (`seats/Turrets.h`), a car's among them, have a
turret with one solver (`combat::Turret`), which works in the space of what the gun stands on. A platform may lean, and the
speed of its muzzle goes with the bullet. A seat of a gunner is given its weapon when the seats are made
(`Seats::arm_gunners`): one for each, and a seat without one is a passenger's.

What an item in the hands is doing is a state with a timeline (`combat::StateTimeline`). It lasts as long as its motion, and
what the state is for - the rounds are in, the blade strikes, the grenade leaves the hand - is an act at a moment of it
(`CHudItem::OnStateAct`), never the end of the motion as such: `OnAnimationEnd` only says what state comes next. The moments
and the windows in which the player may end the state early are data (`hud_marks_def.h`). A press the item cannot act on yet
waits in `combat::InputBuffer`; whether it can is `CHudItem::Listens`.

What a weapon is comes from definitions, each section read once (`weapon_def.h`, `ammo_def.h`, a table per kind in
`section_defs.h`): the weapon, its ammunition, the scopes, silencers and launchers it takes, the upgrades. Settings that
changed since (`CInifile::revision`: a script wrote to them) are read by the next who asks, in place. An object keeps two
values of its own, the numbers it shoots by (`combat::WeaponStats`) and what it is put together of (`WeaponFit`): those of its
section with every upgrade put on it applied in turn (`CWeapon::Refit`). A key an upgrade may change is a row of the table in
`combat/WeaponStats.cpp`. Every other value of a section that an update asks for has a definition in the same way: the bones
a stalker aims with are `stalker_bones.h`.

**A bone is moved by what is declared on it**, never by a function of its own. The motions give its place; over them
stand the layers of the model (`poses::Layer`, `src/xrCore/Animation/PoseLayers.h`): a place in the model or in the
parent, then a turn about the axes of the model, then one about the bone's own, each with a weight that is constant or
follows a motion. Who declares a layer (`IKinematics::AddLayer`) renews its value when that changes, on the primary
thread; the pose reads values alone, so it is made by a job and any number of times alike. The body of the physics comes
last: `CBoneInstance::link_body` says whether the bone carries the body or the body moves the bone. A question about a
pose that is not shown (`Bone_GetAnimPos`) brings its own list of layers, or asks for a moment to come, and touches
nothing.

**An object does with the last pose where it can.** The game gets the exact pose whenever it asks outside the reading of the
frame, and that one is made on the primary thread, limbs and all, so an object asks for it in its turn only when it cannot
do with the last one. Else it reads the last one and asks for the next (`IKinematics::AskPose`), which the jobs of the phase
Pose make with the others. What has to be exact follows them in the same phase: a firearm goes along with the hands of the
last pose in its turn and settles in the new ones, with its sounds, from the queue `GameFrame::carried`, ahead of the
picture; a torch or a lamp takes its place after it. Only a shot wants its muzzle at once, and a weapon asked for it in the
turn keeps that place for the rest of the frame: it has the pose of the moment of the shot, and it does not settle once more.

**A pose nothing has changed in is not made again** (`poses::PoseStamp`, `src/xrCore/Animation/PoseStamp.h`). Everything a
pose is made of - the shown bones, the layers, the motions with their weights and the frames they stand between - is told
into one number, and a skeleton whose number is that of the pose it has keeps it: a weapon carried in the world, a lamp, a
model whose motion has come to its end. Whoever changes a skeleton need not say so; `CalculateBones_Invalidate` asks for a
pose of the same moment, or after the bones were written to directly. A skeleton that follows another one, has a body
moving a bone of it or an update callback is posed as before: what it is made of is not its own. A cycle that nothing on
its part hides is in the pose of the frame it begins in, with no word from whoever played it.

**The motions of a skeleton are mixed four bones at a time** (`poses::mix`, `src/xrCore/Animation/MotionMix.h`). The bones
that take part in the same motions are an area; an area is split when a motion starts on a part of it and joined when the
motion is over, so a motion is read once for all the bones it moves. The skeleton then goes over its bones once, parents
first (`BoneTree`), and lays the places of the motions, the layers and the bodies over one another. A question about a few
bones reads the motions of those alone. Sets of bones are `BoneSet`, 256 bones wide.

**A motion is read at any moment of its own time**, whether or not it plays (`LL_MotionPlace`, `LL_MotionPose`), and a
skeleton is asked where its motions will have it (`Bone_GetAnimPos`, `PlaceBones` with a time ahead). Nobody turns the
clock of what plays forward and back to see something. An object led by the root of a motion stands at the start of the
way times the root at the time of the motion. A death motion holds the clock of its skeleton (`LL_HoldTracks`), looks
along the way of the body for what it runs into and then tells the motions how far they went (`LL_AdvanceTracks`).

**A motion that plays is held by a `BlendRef`** (`src/xrCore/Animation/Blends.h`). A skeleton plays as many motions as it
is asked to and ends each of them when it has faded away, was cut or closed, or when the model goes; from then on every
reference to it is null. A `CBlend*` lives within one function, or for the time of a callback. The motions of a skeleton
first all come to the moment of the frame, then the game hears of what ended, in the order the motions began, on its own
thread and never while poses are read. Whoever hears of it may start and stop motions at once.

**A cycle of a creature comes in over what is shown, not over the cycles before it** (`src/xrCore/Animation/CarriedPose.h`).
As it begins, the pose of its part and the speed of every joint are taken down, and nothing reads the old cycles any more.
The joints go on the way they went and come to rest within a few tenths of a second, while the pose gives way to the cycle
in the time the files and `[animation_blend]` give. When that is interrupted, the pose shown then is taken down again: a
part is one pose and one cycle, however often it changes its mind. The old cycles are kept with their clocks until they
would have faded away, for those who wait for it. The hands of the player are the exception (`LL_KeepAuthoredBlends`):
their cycles are made to go on together, and only a cycle that is asked for with a time to come in within
(`CycleStart::within`) takes the shown pose with it.

**The player's hands have one owner at a time** (`hands::Director`, `src/xrGame/item/HandsDirector.h`; the hands hold
it). Whoever needs them - a script, a load, a ladder, a seat, a scene, the PDA, a creature, a roll, a death - asks with a
request: who he is, which hands, which slots stay shut, whether the left hand's item goes away and whether there is time to
lower anything. He gets a ticket, and a `HandsHold` as a member gives it back with him. The strongest owner has the hands;
the others stay in the list and have them back when he has gone, in whatever order they came and went. What lies in the
slots has the hands whenever nobody else asks, and nothing is ever moved out of a slot for it: the inventory follows the
revision of the list (`CInventory::FollowHands`), the item of the left hand looks at it, and whoever shows something of his
own is a `Guest`, told once a frame when the hands become his or are taken. Nobody hides the weapon in a way of his own,
and nobody waits for somebody else by a clock. What the hands show need not be an item: they know it as an `InHands`, and
a device of the player's own (`PdaInHands`) is put there without an object, a slot or a script.

**What the player means by his look is found once a frame** (`InteractionFocus`, `src/xrGame/player/`), right after his
camera: one ray of the crosshair, which the depth of field, the weapon in front of a wall and the scripts read as well; the
object it lies on, if that is near enough for what it offers; and the item his hands would take - the one pointed at, else
the nearest to the look within reach that nothing hides, and it stays the one until another is clearly nearer
(`FocusScore.h`). An object says itself what it offers and in which words (`CGameObject::interaction`): the text of a script
goes before its own. The tip and the icon on the screen, the Use key and the carrying of things ask the focus alone, so what
is shown is what is done; one press takes one item.

**What time does to a living body is a function of numbers** (`src/xrGame/object/condition/Vitals.h`). `vitals::State` is the body
of a creature - its health, power, dose and wounds, what was done to it since the last step and the rates it changes by -
and `vitals::Needs` what the player's body asks for besides: hunger, drink and medicines. Both are copyable values. `pass`
steps them over a short stretch and touches nothing else; what comes of it - an effect on the screen, a sound, the weight
he can carry, death - is done by the condition of the object, which gathers what is around the body (`vitals::Around`)
before and looks at the state after. A sleep takes the same steps one after another, and its forecast takes them on a copy.

**The first-person hands are one model, posed once a frame** (`player_hud::pose`, `src/xrGame/item/da_hud_hands.h`). Whatever
moves them - the view, a motion, an item taken or put away, a scene, the place of a seat - says that they have changed;
the system "hands" at the start of the phase Pose places and poses them, then what hangs on them: the item of a scene, the
items in the hands. Who needs a place earlier in the frame (the muzzle at a shot, the screen of the PDA) asks the same
function, and the work is done then instead; it is done again only if something changed after that. Each hand has
motions and a space of its own: the trunk, the right arm and the grip of a weapon are the right hand's, the left arm plays
the left hand's motions, and its shoulder is held by a layer where the motions of the left hand have it. A second instance
of the model plays those and is posed with the first one, for where they have a bone; it is never drawn. The shadow of the
player and his body in the world are the model of the actor and follow its pose: the hands have no part in them.

**A limb reaches for a place, whoever it belongs to** (`limbs`, `src/xrCore/Animation/Limbs.h`): two bones and a foot,
solved in closed form, along whatever the body calls up. A creature stands by as many of them as its model names, on a
floor, a slope or a wall. What lies under the feet is asked with the first pose of a frame, by whoever makes it - in a
frame that is drawn a job of the phase Pose -, and becomes a contact, a point and a normal; the solver knows contacts
alone. So a creature nobody poses asks for no ground, and a foot meets the ground of this very frame. Its rays leave
every creature out before the collision is asked for: a pose never waits for the pose of another creature. A new
creature brings bones and contacts, not a solver. The steps are turned and stretched to the way the body really goes
(`limbs::Stride`), and a foot stands where it came down until its motion lifts it; one that is dragged too far takes a step
of its own (`limbs::Foot`), through the air and never along the ground. Of a body that turns on the spot one foot steps at a
time while the other one waits; a foot that is faster than any body drags it swings, however low its motion has it.

**What a motion does with the feet is measured, not written down** (`gait::Book`, `src/xrCore/Animation/Gait.h`). The bones
of the legs are told to the skeleton once (`LL_TellLegs`); a job then reads the keys of a motion the first time somebody asks
for its gait: when each foot stands, how fast and where the feet take the body, whether it is a loop, a start, a stop or a
turn. All that are drawn by one model share the answers. Until there is one, and for a motion whose feet cannot be
believed, everybody does without it: the clip plays as its file says.

**A ray among the things of a level** (`CObjectSpace`, `src/xrCDB/xr_area.h`) finds the bounds it passes in the spatial index
and asks the form of each. When it wants the nearest hit it goes to them in the order it comes to them, no farther than
what it has met already: a thing behind that is told by its bounds, and nobody poses it. The shapes of a skeleton's bones
are a `SkeletonCollider` (`src/xrEngine/SkeletonCollider.h`): they lie in the world, so the ray is the same for all of them; it
is tested against the box around the body, then against the balls around the shapes, four at a time, then against the
shapes it may touch. Those last tests alone decide the bone and the distance. The poses that are only read have one set
of shapes: the first who asks makes it and publishes it, and everybody else reads it without a lock. They are not made
ahead for everybody a ray may meet: which bodies those are is known only as the ray goes, and most are told by their
bounds. The many rays of a frame go together where they are asked for, the eyes' in `Perception::Sight` and the bullets' in
the lanes of `CBulletManager`; there is no queue of rays in between that would answer a frame later.

**The solver of the physics is `xrPhysics`' own.** The build gives the headers of the library to no other module, so none of its types,
macros or functions can be named outside. The rest of the engine knows shells, elements and joints (`PhysicsShell.h`), the
shapes they carry (`IPhysicsGeometry.h`), characters (`PHCharacter.h`), the world (`IPHWorld.h`) and contacts
(`PhysicsContact.h`), all in the engine's vectors and numbers.

**The solver of rigid bodies is Jolt Physics** (`Externals/jolt`), behind `Solver::World` (`src/xrPhysics/Solver`): bodies of
boxes, balls and cylinders in the engine's own types, over the level. Its public headers are `SolverWorld.h`, `SolverBody.h`,
`SolverWalker.h`, `SolverVehicle.h`, `SolverJoint.h` and `SolverTouch.h`; what is said below stays in that folder.
Everything of the physics lives in it (`CPHWorld::Bodies`): shells and their joints, the boxes of what stands until it
breaks, characters.

- **The level is one body** that holds no triangle: every question goes to the static collision of `xrCDB`, a voxel terrain
  in it included, so nothing is built or kept twice. A triangle is solid on the side it is seen from. What bodies pass
  through (water, bushes) is met by a body that touches it, to be slowed down, and by no ray and no body in full flight.
  Whoever changes the ground tells the world (`level_changed`): what lay there wakes.
- **What meets what** is the rule of the classes and groups of `CollideClasses.h` - a body's layer is its classes and its
  group - and the body's own `SPHContactRules` (`ContactRules.h`): whose bodies it passes through, whether it holds anything
  at all and pushes what it meets, how it grips. They are data; no code of the game runs inside a step.
- **What met is told when the step is over** (`World::touches`), for the bodies whose rules ask for it: a row for a point,
  with the shapes, the materials and the motion the two had before they acted on each other. The rows stand in an order of
  their own, whatever thread found them, and two shapes that met twice in a step are told of once.
- **How two materials meet** (`SolverContacts.cpp`): the friction is the product of the two; they bounce when both may and one
  of the points closes in faster than the greater of the two starts, by the lesser of the two bounces; the ice of the season
  stands in for the water it covers. The solver's contacts are hard: `fPHSpring` and `fPHDamping` of a material, which let a
  body stand less than a millimetre deep, have no say in it.
- **Joints** (`SolverJoint.h`): a ball, a hinge, a slider or a wheel holds two bodies, or one to the world. An axis it
  leaves has limits, which are hard, and a drive: a speed and the most torque or force it is kept with. Angles and ways
  are counted from the pose the joint was made in, the second body against the first. The library's own constraint serves
  all of them but the wheel, which the first body steers and springs while it spins (`SolverWheel.h`).
- **A vehicle** (`SolverVehicle.h`) is a body on wheels, or on tracks: wheels that turn together. A wheel is no body on a
  joint: its cylinder is cast down from the highest place it may take onto what the rules of the body let it stand on - ice
  among it, a wall never -, holds the body up by its spring and pushes it along and across its way by no more than the
  friction of the two materials under its load. What the engine, the brakes and the ground do to the turn of the rims is
  solved as one inside every iteration, so a locked wheel slides, a braked car stands on a slope and nothing depends on
  how light a wheel is. A wall is met by the body's own forms. The bodies of the wheels are led after every step to where
  the wheels are and hold nothing; the ground that slows one of them down slows the vehicle.
- **Questions that need no step**: how deep a body is in what it meets (`World::sunk`), how far bodies that keep together
  get along a way when they slide along what holds them (`World::free_way`), and where the nearest place is that has room
  for forms which are no body yet (`World::find_place`): they are pushed out of what they are in and never through the
  level. Whoever puts a thing somewhere asks them; the world does not go on for it.
- **What a body bears** (`World::load`): the force and the torque its contacts and joints together gave it in a step, found
  from its change of motion, and the number of points it was held at. What breaks is judged by it.
- **The air and the ground** hold a body back by forces found after a step, which act in the next one: the scale, the
  resistance and the limits of `Air`, the flotation of a ground that slows down.
- **Rest** (`SolverRest.h`): a body rests by its own `disable` limits; a group of bodies that touch sleeps once all of them
  rest, costs nothing then, and wakes by a touch, a push, a change of the ground or of what it lies on. After a step the
  world names those that woke and those that fell asleep.
- **The steps** run as jobs of the engine, all of them done when `step` returns. The same calls give the same bits on any
  number of threads (`src/tests/solver_tests.cpp`), and Jolt is built to round alike under every compiler.

**A shell** (`CPHShell`) is a model's bodies. An element (`CPHElement`) is one body of the solver; the bones that are carried by
it without a joint give it their shapes (`CPHElementShape`), each of which knows its bone and its material. The owner of a
body is always an `SPHContactOwner`: the rules, the listeners and the object of the game a contact is told by.

- An element is free, stands (`Fix`), or is led by an animation (`SetLed`, `CPhysicsShellAnimator`); the elements of one shell
  pass through each other.
- A joint of the game (`CPHJoint`) keeps the bones' own axes and signs and makes one joint of the solver of them; its limits
  and its friction are that joint's. What scripts and cars ask of it - angles, speeds, motors - is answered in the
  game's axes.
- A joint may be a muscle (`CPhysicsShell::hold_pose`, `let_go`): it pulls its element into a pose of the model by a spring,
  given as a frequency for all that hangs on the joint and a greatest torque. What is set as its friction meanwhile is felt
  after it is let go.
- A shell goes on wheels when it is told which bones they are (`CPhysicsShell::go_on_wheels`, `CPHVehicle`): the joint of a
  wheel says where it hangs, what it spins about, how it is sprung and how far it is steered, its form how large it is. The
  first element carries them: it has their mass, takes what pushes them, and keeps off walls by a guard over each wheel,
  a form nobody is told of. The joints are at rest and go on telling the angles; whoever changes the spring or the axle of
  one changes the wheel. A wheel that breaks off is a body of its own again and its joint is gone, the others roll on.
- What breaks is asked after every step: a joint by the load of its two bodies (`CPHJointDestroyInfo`), a bone by the load
  its part of an element bears (`CPHFracture`). A part that broke off becomes an element of a shell of its own where it is
  (`CPHShellSplitterHolder`), with the velocity it had there; the joints it had go on holding it.
- A thing in the grip of a creature (`CPHCapture`) hangs on a ball whose other end the hand leads, and is let go of when
  the ball has to hold by more than the grip can, for longer than a knock lasts.
- The game reads a place between the last two steps (`CPHWorld::FramePart`). A shell is updated while one of its bodies is
  awake. The record of an element in a save (`SPHNetState`) is what it has always been.

A shell meets others by the rules of its elements (`change_contact_rules`), and whoever asked for it (`add_ContactEvent`)
is told of what it has met when the step is over, on the thread of the game and in the order it happened: `own` is the
shape of the shell, `other` what it met, the normal points into `own`; the level's triangles are an `other` with a material
and nothing else. A listener may do with the world what it wants, take bodies out of it included. What a body does to the
level - marks, sounds, splashes - is told with the same list, by `SPHLevelContact`.

**Everybody who walks has one body**, the actor and every creature alike (`CPHCharacter`): a ball for the foot, a cylinder
and a ball for the head. It goes in a `BodyFrame` of its own. Every height, slope, step, jump and fall is reckoned along
the up of that frame, and no component y is read.

- **Its way is swept** (`Solver::Walker`): against the level, what stands and what is led it slides, and it steps onto an
  edge of up to 0.8 m where there is room for its body above (1.5 m less twice its radius), and of 0.4 m, or the radius of
  its foot where that is more, when what it steps onto may be moved. A slope of up to 56 degrees is a way.
  For all that moves freely it is a body among the bodies of the solver
  (`World::carry`), which does not turn: it pushes and is pushed by its mass, and what it is moved by in the solver's part
  of a step it does not go through the level by.
- **A step** goes in three parts. In `Tune` it reads what it stands at, what bears it, what its owner wants of it, and makes
  a force of that; in `Go` the force, its weight and its contacts make its velocity; the bodies move; in `Arrive` it goes
  its way, and finds what it stands at now. A character that no longer goes anywhere rests, and wakes by a will, a push,
  a blow or a change of what it stands on. One that stands at free bodies rests as one of them: the solver lets them all
  sleep in the same step, or none.
- **Free bodies it meets** are told to it by the solver in its part of the step (`Meet`), whether it goes, rests or is
  led; they are ground, wall and blow to it like anything else. The solver holds the two apart, and the friction between
  them is the character's. One of four times its mass or more bears it: it goes along with that.
- **Whether it holds on** to walls and ceilings is the word of its locomotion: a `MotionTarget` with `Locomotion::Surface`
  says so (`CPHMovementControl::SetLocomotion`). Then its up is that of the surface: it turns onto a wall that stands in
  its way, round an edge and along a ceiling, about the middle of its foot, and its weight presses it to where it goes. What
  has had nothing to hold on to for 0.2 s falls, and falls on its feet.
- **Led from place to place** by its path it does not go by steps at all (`TryPosition`): the bodies in the way are asked,
  the level is the path's care, and its up is the path's. The place is refused, and it goes by the steps, while a blow
  waits for its owner to ask about it, while a free body touches it, and where the actor holds it off.
- **The actor keeps his distance** to the others by their types (`KeepApart`), at the beginning of every step and at rest
  too: whoever comes nearer moves him, and is moved himself by the share of his mass when he gives way to the actor.
- **A change of its box** - crouching, standing up - is a question (`TryBox`): the new box is taken where it stands or a
  little aside, or not at all. Things that take a shape of their own for the first time ask in the same way
  (`IActivationShape.h`).
- **A ladder** (`CPHLadder`) is no body: characters look for the ladders they are near to, climb them by their
  `CElevatorState`, and are held by the front of one that lets nobody through.
- **What it carries** passes through it (`PassThrough`), and after that until the two no longer share a place.

**What the player sees** is made by one `CameraRig` (`src/xrEngine/camera`), which `CLevel` owns. A camera keeps its yaw
and pitch in the frame it is linked to - the world's, or that of the thing that carries it - and makes a `CameraPose` of
them: a position, a rotation whose up is free, the vertical of that frame, a lens. It gives the pose once a frame,
whoever the player looks through, and the rig lays the effects over it in a fixed order: those that move the view, the
latest first; a scene that owns the view outright; a demo. An effect is added and found at once, may leave from its own
update or from a callback, and changes the pose by a step in the camera's own frame, never by the world's axes. When a
step is lost with its effect, what is left of it dies out by an exact spring, so a chain of `.anm` files has no seam and
an effect cut short does not jump; another camera near by is come to the same way, a far one is a cut. The hands hang on
a pose of their own, which only the effects with `SetHudAffect` move. Whatever follows a target over time does so by
`src/Common/math/Damp.h`, which gives one path at any frame rate.

**Where a camera may stand** is asked of `CameraClearance` (`src/xrGame/player`), never of the physics' world. Once a frame
it gathers what is around - the level's triangles, the shapes of things' bones, a pillar for each creature on its feet - and
sweeps a box the size of the near plane through it by separating axes (`src/Common/math/BoxSweep.h`), so nothing is too
thin to be met. The eye goes from the middle of the body up and aside to its place and slides along what it meets; a lean
goes along its arc as far as there is room, and no roll is asked beyond that; a camera outside goes back from the point it
looks past, closer at once and away again smoothly; of its long way it gathers the level piece by piece as far as it is
open, and every thing on it once. What a body walks through does not stop a camera, and no camera
comes so near to a person that it sees into him.

**The region a thing takes** - a trigger, an anomaly, a restrictor, a passage to another level, a smart cover - is a
`Volume` (`src/Common/math/Volume.h`): balls and boxes in the space of its object, made once from what the level says
and never changed, so any thread asks it without a lock and an object that moves has nothing to rebuild. It answers how
far its surface is from a point and which part is the nearest, whether a sphere touches it, where a ray meets it and
what holds the whole; the object's collision form (`CCF_Shape`) takes places of the world into its space. Nobody builds
planes, corners or distances of a shape of his own.

**Who is inside** of an anomaly, a script zone or a passage to another level is known to one place
(`src/xrGame/object/triggers`). Such an object is a `TriggerVolume` (`CGameObject::cast_trigger_volume`): it says whom it takes
and is told who came and who left; it searches for nobody. Every move the spatial index hears of goes to the
`TriggerWorld` as well, which tries the thing against the boxes of all the volumes and then against the volumes
themselves; a volume at rest costs its turn a look at the few it knows. Only one that is new asks the index for what is
around it, and one that moves does so every two metres of its way: it is told of what is that far ahead of it.

- **When.** Once a frame, after the turns of the scheduler (`LevelTriggers::update`), so a thing is met in the frame it
  comes in and not with the next turn of the zone. The zone's own turn decides what it does to those inside, and asks
  again whether it still takes them: who has died or cannot be met any more is out of it then.
- **Order.** By the ids of the volumes; each hears first of all who came, then of all who left, by the ids of the things.
  What it answers with - a move, a spawn, another place for itself - is told of in the next frame.
- **Between two frames.** Who went through a volume within one frame came and left. A step longer than 4 m is no way: the
  thing was put there, and nothing between hears of it.
- **Beginning and end.** A volume listens from the first turn of its object on, when its scripts are there, and is told
  of all it stands among; after a load too, for nobody inside is saved. A thing that is destroyed leaves first, whole
  still. A zone that is switched off or destroyed stops listening and is told of nobody.

A restrictor listens to nobody: it is asked, by those who look for a way.

**An anomaly** is its section, a clock, a kernel and a show (`src/xrGame/place/anomaly`). The section is read once for all of
its kind (`anomaly::Archetype`). The clock (`Cycle.h`) leads it through its phases - idle, awaking, blowout, accumulate,
disabled - and hands every update the slice of a phase it covers: what a phase ran over is the next one's, and a moment
inside a phase comes in exactly one slice, however long the frame was. The kernel (`Kernels.h`) is what it does to the
bodies inside; a class of the object factory names one and has no update of its own. Its numbers are for a sixtieth of a
second: a hit is given in every whole step, a pull by the share of one, so a frame rate changes neither. A dose goes by
portions of a tenth of a second. The show (`Show.h`) is a list of emitters - particles, a sound, a light, a flash, wind,
a blast, a motion of the model -, each with its phases and moments; a new way to see or hear an anomaly is an emitter
and not a branch in its update. An anomaly lives in every frame while the camera is within 50 m of it (a fire's light:
150 m) and with its schedule further off, by the same clock.

**An artefact** is its section (`ArtefactDef`), the numbers scripts gave it in place of the section's
(`artefact_overrides.h`: a mask and values, the record the extension save keeps by the artefact's id while it is not on
the level) and its parts: what it does on the ground (`parts/artefact_parts.h`), how it keeps out of sight and is led
along a path (`Parts::Hiding`). On its way to an anomaly it has an `ArtefactActivation`: stages with a light, a sound,
particles and a motion each, by the clock of the game. One that lies further than 50 m from the camera takes a turn or
two a second and its restless parts rest.

**A detector** is its section too (`DetectorDef`), a list of what is in its reach and a screen. The list
(`detect_list.h`) is a sphere asked of the space of objects with the detector's turn: the kinds of things the section
names, each with its sound and periods; the hazards of the interface listen by the same list. Every frame there is one
pass over what was found, which also brings out the artefacts that hide; when a signal comes and how high it is is said
by `detector_signal.h`. A new detector is a class that shows what the pass gives it, and has no search of its own.

**A light an object carries** is a `LightFixture` (`src/xrGame/object/light_fixture.h`): its owner describes it once - the
light, where it stands (a bone, the object itself, or a place the owner works out when it is asked), a colour or a track,
a light round it - and switches it on and off. What burns is placed and coloured in one pass of Pose, at the bones the
jobs have just posed; only a light that is being switched on wants its owner's pose at once. An object neither reads a
track nor moves a light in its own update. What flickers, a fire above all, says how its colour, its range and its place
differ from the described ones at this moment. The bones of an owner are not computed for a light that falls on nothing
in the picture. The torch, the lamps, the zones' glow, the trails of artefacts and rockets, the flare and the devices in
the hands are fixtures. Outside stay the flashes, which last a moment at a point
and fade by a curve of their own - a shot (`CShootingObject`), an explosion (`CExplosive`), an anomaly's discharge
(`anomaly::FlashEmitter`) -, the lights a module adds to a level (`xms_level_dress`), which belong to no object, and the
light of the loading screen's first frames.

**A contact with a surface** - a foot that comes down, a body, a thing or a piece of debris that knocks against the
level - is a `SurfaceContact` (`src/xrGame/object/surface_fx.h`). Whoever finds it hands it over, from any thread; one pass of
Camera lets the creatures hear the steps and gives sounds, dust, marks and rings on water by the pair of the two
materials, the nearest first and each kind within its budget. A contact that will get no answer is refused where it is
handed over; the steps have a list of their own, and of more contacts than there is room for the farthest are left out
and counted in the log. What a ray finds under a thing - the point, the normal,
the material of a triangle or of a bone - is `trace_surface` (`src/xrGame/object/surface_trace.h`).

**A body in the world** - the player on his feet, a creature, a vehicle that moves - is a `Presence`
(`src/xrGame/object/presence.h`). Its object tells of it once a frame, in its update - of a vehicle its chassis does, whatever
object that is on and with or without an engine running -: where it stands, its mass, its breadth. One pass of Camera finds
what everybody would otherwise work out for himself - how it moved since the last frame, where its feet are and how fast
each goes, how deep it stands in water and how hard it broke the surface - and shows it to a table of services: the grass
it lays, the wind that pushes it, the water it stirs, the ice that bears it, the snow it treads.
They ask the presence and never whose it is; a service that remembers something of a body keeps it by the object's number
and is told when the body is gone. The player, the creatures and the vehicles know none of them. A new thing that answers
to bodies is a row of that table.

**What a broken thing falls into** is debris (`src/xrGame/object/debris.h`), not objects of the level: boxes that fall, slide
and rest, in one pass of PostPhysics. A body that moves looks about once a frame with two or three short rays, 192 bodies
a frame at the most - past that the pieces take turns and make up for the time; a piece that lies is tested against the
creatures that walk near, one sphere for all of it, and against the object it lies on. Whatever only looks and sounds -
a board, a shard - goes there; what is carried, searched, stood on or named by a script is an object, and so is a part
whose model had not come yet when the thing broke. What debris and cartridge cases have in common - what one lies on,
which of too many goes - is `src/xrGame/object/loose_things.h`.
How many pieces may lie about is the quality preset's (`r__debris`): past it the farthest resting one fades away.

**What goes a way of its own and carries or blocks others** - a door, a gate, a lift, a platform - is a `Mover`
(`src/Common/world/Mover.h`): its leaves, each a box on a hinge, a slide or the keys of an animation, over one phase from
0 to 1. It answers where a leaf is and will be, and where somebody who walks a segment in a given time meets it. Whoever
moves it - a script, a motor, an animation - goes on doing so; one pass of PostPhysics (`src/xrGame/creature/movers.h`) reads the
phase and its rate off the bodies, and only what moves costs anything. A mover whose object is not updated stands, whatever
the speed of its animation.
A door is a mover that creatures open and shut on their way (`src/xrGame/creature/doors_*.h`): the doors keep who holds them, the
shapes and the times are the mover's, measured when it is made. A creature is asked about the doors within the distance a
usual door is noticed at; the few wider and slower ones are a list of their own, each with its own distance.
Whoever walks along a path (`CMovementManager`, people and other creatures alike) stands before a mover that would meet him
and before a door he has asked for, for six seconds in a row at most, and is patient again once his way has been free for a
second. Who may ask is a word of his section (`can_open_doors`; people always may).

**A character's movement is reckoned against what bears it.** The body under its feet - led by an animation, or four
times its weight - is its support (`CPHCharacter::SupportVelocity`, `SupportTurn`): it goes along with it, its walk, its
jump, its fall and its blows are measured against it, and in the air it keeps the velocity of what it has left. An
animation leads its bodies step by step of the physics, so that they have the velocity they are seen to have.

## 6. Data

- **Definitions are built once** from configs into immutable typed tables; a frame reads no config.
- **Assets are asked for by a handle** and arrive; a thing that is not there yet has a stand-in, never a wait
  (`src/xrAssets`, `docs/dead-air/ASSETS.md`).
- **A layout of the interface is read once.** `CUIXml::Load` gives every window of a file the same tree, with the modules'
  patches already in it, until the interface is reset or the configs are mounted anew (`FS.configs_mounted()`). Whoever
  changes a document does it through `EditTree()` and gets a copy of its own; a file read once at a reset is loaded with
  `LoadOnce` and not kept. Layouts are loaded on the primary thread alone.
- **What is derived is cooked** into one store beside the user's data, keyed by the content of its sources, and is made
  again when it is missing.
- **The hot data of a system lies together**: structures of arrays, indices instead of pointers, no lookups by name.
- A file the engine writes for itself is written whole or not at all: `Platform::replace_file`, or `FS.replace_file`
  where the module guard and the file index have to know. Whoever reads finds the file of before or the new one, a file
  with the same bytes is not touched, and a failure is in the log. Bytes that must outlive a power cut are written
  `durable` on a thread that may wait; the game thread uses `Platform::flush_behind`. The player's settings go through
  `SettingsFile`, which keeps the file of before as `<name>.bak`; a player who deletes his settings gets those of a new
  game. `FS.w_open` is for what grows as it is written: logs, demo records, dumps.

## 7. Proof

`GrizzlyTests` (`src/tests`) links the engine's own objects and runs without a window: a suite a file, goldens recorded
from the engine as released under `src/tests/golden`. What must not change - bytes of saves, the names Lua sees, console
commands, resolved configs - is a golden; what must stay within a tolerance - speeds, jump heights, reload times - is a
corpus with tolerances. A run of the game proves a picture, a feel or a whole; everything else is proven here.

`python tools/check.py --level full` runs the suites with every other check of the repository, on this machine and on the runners alike:
what there is stands in `TEST_MATRIX.md`, how to add to it in `TESTING.md`.

The physics has such a corpus (`physics`, `src/tests/physics_tests.cpp` over `physics_stage.h`): a scene builds its ground,
materials, bodies and characters in code, runs the world by frames and names what it measured, each number with the
tolerance it is held to. The last line of a record, `trace`, is a hash of every state of the scene: it stays the same as
long as the solver and its input do, so a change that only moves code keeps it. A change of the solver records the scenes
again and answers for every number that left its tolerance.

`VERIFY` and its relatives are empty in a release, their arguments with them: what stands inside one asks and does nothing else.
`tools/check/asserts.py` holds every assertion of `src` to it. What has to be done is done outside, and what a release has to
know too is `R_ASSERT` or an answer to the caller.

A file may come from anywhere: an old mod, a module, a download that was cut. Its reader takes every count for what the
file claims, not for what it holds: `IReader::fits(count, record)` and `IReader::whole` (`src/xrCore/FS.h`) say how many
records are there. What is asked for past the end of an `IReader` or a `NET_Packet` comes as zeros, leaves it at its end and is
told once; whoever has to know whether a record was whole asks `NET_Packet::r_good`. A reader clamps, leaves out what cannot be
and says so in the log; it does not begin to refuse what was
read before. A new reader comes with a target of the fuzzer (`src/tests/fuzz/fuzz.h`), and an input that broke one stays in
`src/tests/corpus`, which every build of the tests reads (`TESTING.md`, "Files from anywhere").

Where the time of a frame goes is read, not guessed: a scope names itself by a zone (`src/xrCore/Prof.h`), and the
editor's Profiler window and `dar_trace` (`src/xrEngine/Profile`) show the zones of every thread and the passes of the card
for a single frame. A new system, task or long function has its zone from the start (`DIAGNOSTIC_REPORTS.md`, "What a frame
is made of").

## 8. Portability

What the operating system does is asked of `src/xrCore/Platform` (threads and their priorities, the processor's
topology, signals and waits on addresses, pages of memory, files and mapped files, atomic renames, processes, the programs
it starts and the names it shares with them, what tells one computer from another, faults and the stacks of threads, the
sampling of what they do and the names of that code, the local time, libraries loaded by name, the videos the system
decodes) and of SDL (windows, input, display modes, the clipboard). The headers of the layer are one for both systems; `Platform/Windows` and `Platform/Linux` each implement
all of them, and CMake takes the folder of the system it builds for. A Windows header, type or macro stays inside a
`.cpp` of such a layer. A module that asks the system for something only it needs has a layer of its own, of the same
form: `xrEngine/Platform` (the window beyond what SDL knows of it, the frames of an AVI), `xrDevices/Platform` (when a key was
pressed), `xrInterface/Platform` (what paints the
pages of modules), `xrServices/Platform` (the secrets kept for the user and the key a review is signed with),
`Layers/Vulkan/Platform` (the surface of a window, the display's own modes, the loading screen's window, the taskbar's preview, and
the vendors' SDKs - DLSS, Reflex, XeSS and the way FSR is reached -; [`LINUX.md`](LINUX.md) says what each system offers),
`xrContentSync/Platform` (files changed under other programs), `xrNet/Platform` (the transport, the cryptography and a file
read while nobody writes to it) and `xr_3da/Platform` (how the program begins and says it runs).
`Common.hpp` and `xrCore.h` bring none, and no file outside these folders includes one.

The preset `linux-x64` builds with Clang the whole game, its shader compiler and `GrizzlyTests`, whose suites pass there against
the same goldens as on Windows. What only an exact arithmetic of one compiler repeats - hashes of floating point bits - is
compared where it was recorded (TESTING.md). A change is not finished while that build or a suite of it fails:

    cmake --preset linux-x64 && cmake --build --preset linux-x64-dev

What a compiler is told is in the file of that compiler (`cmake/XRay.Compiler.MSVC.cmake`, `XRay.Compiler.Clang.cmake`),
where a library comes from on a system in the file of that system (`XRay.Dependencies.Windows.cmake`,
`XRay.Dependencies.Linux.cmake`). The rules for everything else:

- **Paths** are written with one case and compared without case, because old content mixes both; the virtual file system
  resolves a name to the real one through its index. New code joins with `/` or the `Path` helpers and never compares a
  path by bytes. An `#include`, of C++ or HLSL, is written with `/` and in the case of the file on the disk.
- **Text** the game reads: scripts and configs are Windows-1251, a string table is what its first line says, and all of it is
  shown in the code page of the language (`LOCALIZATION.md`). It is converted by the engine's own tables
  (`Text/CodePage.h`), never by the system's locale. File names and everything the engine writes for itself are
  UTF-8 inside and become the system's form in the platform layer.
- **Types and macros**: sizes are spelled (`u32`, `s64`), never `long`; no `DWORD`, `HANDLE`, `TCHAR`, `HRESULT`, `__try` or
  `__forceinline` outside the platform layer and `src/Common/Compiler.inl`, whose names stand for them. A thread sleeps by
  `std::this_thread::sleep_for` and gives its turn away by `Platform::yield`; a library is loaded by `Platform::Library`.
  Code is standard C++23 that Clang compiles too.
- **Libraries** are ones that exist on both systems: SDL3, Vulkan, OpenAL Soft, Jolt, LuaJIT, mimalloc, zstd, Ogg/Vorbis.
  A Windows-only one stands behind an interface with the reason written beside it. The network is asked through `xrNet`
  alone: WinHTTP and CNG on Windows, libcurl and OpenSSL elsewhere, behind `Transport.h` and `Crypto.h`.
- **Shaders** are HLSL compiled by DXC to SPIR-V, which is the same on both; nothing in them or in their build depends on
  a slash, a case or a drive.
- **Order**: two arguments of one call that both change something - two draws of one random sequence - are written as two
  statements. The compilers evaluate arguments in different orders.
- **What crosses to the disk** - saves, caches, archives - is little-endian with fixed sizes and no `wchar_t`.

### Instructions a processor may lack

The program is compiled for every x64 processor: no option of the compiler lets it use more than SSE2. A loop over an
array that gains from wider registers is a kernel (`src/xrCore/Simd/Kernels.h`): a file `*.kernels.cpp` compiled three
times, for SSE2, for AVX2 with F16C, FMA and BMI, and for AVX-512 of Ice Lake and Zen 4 onwards, whose functions stand in
a table. The table is chosen once at the start by what the processor and the system have (`src/xrCore/Cpu.h`); the log
names the level, and `GRIZZLY_SIMD=base`, `avx2` or `avx512` in the environment lowers it.

- Every level gives the same answer to the last bit, and a suite `simd*` of `GrizzlyTests` holds each level the processor
  has to a plain reading of the same task. A table that is only near says so and by how much.
- A kernel takes a batch. The call through the table costs about two nanoseconds, so nothing is asked of it one by one:
  the boxes of `CFrustum::see` come sixteen at a time.
- A kernel includes `xrCore/Simd/Lanes.h` and headers that define no function. An inline function compiled there with
  AVX could be the one copy the linker keeps for the whole program, and an older processor would stop at it;
  `tools/check/layers.py` refuses such an include.
- A wider version is written where it is measured to gain, and a kernel that AVX-512 does not make faster stops at AVX2
  (`TO_AVX2`). A better order of the data comes first: it serves every
  processor.
