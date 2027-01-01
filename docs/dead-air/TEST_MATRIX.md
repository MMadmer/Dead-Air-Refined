# Test matrix

Written by `python tools/check.py --matrix` from `tools/check/checks.ini`, the first comments of `src/tests/*_tests.cpp`, the
heads of the instruments and `tools/check/passed.json`: a change of this file is a change of those. How the checks are run, what a
golden is and what makes a run of the game a pass: [`TESTING.md`](TESTING.md).

## Checks

`python tools/check.py <name>` runs one of them. Level: `quick` runs by default, `full` takes minutes or a build of the
game, `game` starts the real game on the hidden desktop.

### Repository

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `layers` | No file includes a module that stands on its own, writes an include in another case or with a backslash, or names what has one place: threads, Windows' types and headers, DirectX, the compiler's own words, a folder of one machine. The life of the world includes the base alone, draws by its own dice, keeps whole numbers and says a text to the log only. What tools/check/layers_debt.txt still owes is there, and nothing that is paid. | `python tools/check/layers.py` | - | quick | with every change |
| `life_names` | The code of the life of the world and its scripts name nothing of the content, no community, species, creature, thing, level, terrain or squad, and no job by a piece of its name; every word of dead_air_x64_life*.ltx is a number, a word the code knows, a row, a text or a name of the base content (tools/check/life_names.txt). | `python tools/check/life_names.py` | - | quick | with every change |
| `foreign_mods` | The engine, the scripts of the overlay, the shaders and the generators of the layouts name no mod of somebody else (tools/check/foreign_mods.txt): what the game knows of one stands in its data. | `python tools/check/foreign_mods.py` | - | quick | with every change |
| `interface` | A layout and its pair for the wide screen hold the same nodes, every look and named colour a layout or a source asks for is in the theme, and a shader of the interface is given every texture it reads. | `python tools/check/interface.py` | - | quick | with every change |
| `texts` | A text of the overlay or of an addon is there in every language with the same marks (values, colours, keys), no name of it stands twice, every language has its description, and no code and no script names a language. | `python tools/check/texts.py` | - | quick | with every change |
| `asserts` | What stands inside VERIFY and its relatives only asks: it assigns nothing, calls nothing that changes and hands no variable out to be changed, because a release leaves it out. The rule is held to its own cases, those it has to tell and those it has to pass. | `python tools/check/asserts.py` | - | quick | with every change |
| `documents` | Every path and document named in a document, the source or the game's data exists, README.md leads to every document, the commands and abilities the contracts name are in the source, so are the source files, classes and functions a document that tells of the present names, DEPENDENCIES.md names the pinned revisions. | `python tools/check/docs.py` | - | quick | with every change |
| `registry` | Every check of the tools has its place in this list, what the list names exists, every suite says what it holds, and TEST_MATRIX.md is what they make. | `python tools/check/registry.py` | - | quick | with every change |
| `contracts` | What programs that make modules rely on holds (tools/check/contracts.ini): the abilities and the C interface of the voxel ground only grow, every version once written is read, the files, options and lines of the log they go by are there, a rule they implement too has one list of cases, and a copy they carry is a file this repository has had. | `python tools/check/contracts.py` | - | quick | with every change |
| `compile` | Every changed file compiles by itself without a warning, and clang-tidy (src/.clang-tidy) finds nothing on the lines that differ from the branch point. | `pwsh tools/build/Check-Compile.ps1 -Changed -Analyze` | PowerShell 7, Visual Studio with C++, the history of the repository | full | - |
| `submodules` | Whoever clones the repository gets every pinned revision: the server of each submodule has it. | `python tools/check/submodules.py` | the network | full | - |

### Engine

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `suites` | The engine's objects without a window, a renderer or a game: the table of the suites below. What must not change is equal to its golden. | `ctest --preset {preset}` | GrizzlyTests | full | - |
| `sound_scenes` | Every scene of src/tests/data/sound, played twice by the engine's own emitters, voices and mixer into a recording, gives the same samples and the loudness, levels, balance, starts and steps the scene names. | `{bin}/GrizzlySound check src/tests/data/sound` | GrizzlySound | quick | with every change |
| `sound_places` | Nine places of the game with its own sounds and its own tables - a fight at 5, 50 and 300 metres, a base by day, a swamp in the rain outside and under a roof, a laboratory underground, a lorry passing, somebody talking beside a radio - are as loud as a scene is meant to be, under the ceiling, and what matters in each is heard over the rest. | `{bin}/GrizzlySound check tools/qa/sound/scenes --game {game}/fsgame.ltx --tables packaging/dead-air-x64/compatibility/gamedata/configs` | GrizzlySound, game | quick | with every change |
| `sound_audit` | Every sound of the game can be played, is as loud beside the listener as the rule of its kind has it, no louder at its distance, and quieter far away. | `python tools/qa/sound/audit_sounds.py {bin} {game}/fsgame.ltx packaging/dead-air-x64/compatibility/gamedata/configs` | GrizzlySound, game | full | - |
| `suites_asan` | The same suites under AddressSanitizer: none of them leaves its memory. | `ctest --preset windows-x64-asan` | the tests under AddressSanitizer | full | - |
| `fuzz` | No reader of foreign files leaves its memory, asks for gigabytes or never ends in a minute of search under AddressSanitizer. | `python tools/qa/fuzz.py` | the tests under AddressSanitizer | full | - |
| `fuzz_game` | The same for the readers that need the whole engine. | `python tools/qa/fuzz.py --program GrizzlyFuzzGame` | the tests under AddressSanitizer | full | - |
| `benches` | The measured loops run to their end and say their times; the numbers are read, not judged. | `ctest --preset windows-x64-bench` | GrizzlyTests of Release | full | - |
| `low_memory` | The game starts and loads a level when Windows hands out addresses from the bottom, where LuaJIT's own arena has to hold its place. | `pwsh tools/qa/luajit-lowmem/Run-LowMemEngineBoot.ps1 -Rig {rig}` | PowerShell 7, the game of Release, Visual Studio with C++, rig | game | - |

### Scripts

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `lua_syntax` | The engine's LuaJIT reads every script the game and the runs of its checks are given. | `python tools/check/lua_syntax.py` | the engine's LuaJIT as a library | quick | with every change |
| `quests` | The quest runtime on a mock engine: the reference quests and behaviour graphs, their waits, orders, spawns, saves in the middle of a step and every refusal. | `lua tools/nq/test_examples.lua` | the engine's LuaJIT as a library | quick | with every change |
| `quest_catalog` | Every kind the quest catalog declares has an implementation and the other way round, and the format it says is the loader's. | `pwsh tools/qa/Test-NqCatalogParity.ps1` | PowerShell 7 | quick | with every change |
| `pda_layout` | The reader of PDA layouts: the fixture reads without a problem, and a broken copy a code gives exactly that code. | `lua tools/nq/test_pda_layout.lua` | the engine's LuaJIT as a library | quick | with every change |
| `item_scripts` | What the scripts make of a module's items, traders, loot and recipes. | `lua tools/items/test_item_scripts.lua` | the engine's LuaJIT as a library | quick | with every change |
| `radio_scripts` | What the radio plays: the lists, their order, the streamer mode and a radio bound to a playlist. | `lua tools/radio/test_radio_scripts.lua` | the engine's LuaJIT as a library | quick | with every change |
| `item_catalog` | item_catalog.ltx is what tools/items makes of its lists: the keys the code reads of an item, each of them named by the file said to read it, the classes, the words written by hand. | `python tools/items/make_item_catalog.py --check` | - | quick | with every change |
| `option_hints` | Every setting of every page has a hint in both languages. Without the unpacked archives only the rows of the overlay are read. | `python tools/qa/Check-OptionHints.py` | - | quick | with every change |
| `ai_data` | The data of the people's behaviour is whole: every profile, block and key is known and inside its limits. | `python tools/qa/ai/Check-AiLtx.py` | - | quick | with every change |

### Modules

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `mod_catalog` | The mod catalog's own tool: formats, signatures, rules of content and the index. | `python tools/catalog/catalog.py selftest` | - | quick | with every change |
| `mod_catalog_workflow` | The catalog judges, lists and withdraws by itself, against a mock of GitHub and VirusTotal with a real git remote. | `python tools/catalog/test_accept.py` | - | quick | with every change |
| `old_modules` | Every module that a released editor built mounts, is refused nothing, has its items and plays its first-person motions in today's game. | `pwsh tools/qa/module/Run-OldModulesQa.ps1 -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `module_items` | Items, traders, loot, recipes and patches of any config that a module brings are in the game as written, and a game without modules reads the configs it always read. | `pwsh tools/qa/items/Run-ItemsQa.ps1 -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `module_quests` | Quests, behaviour graphs, orders, world rules, console commands and PDA layouts of modules in the real game, scenario by scenario. | `pwsh tools/qa/nq/Run-NqQa.ps1 -Scenario All -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `module_screens` | Screens, music and what a module only describes: its characters, its mode, its PDA spots. | `pwsh tools/qa/screens/Run-ScreensQa.ps1 -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `module_pieces` | A piece cut out of Cordon and put back by a module gives the picture of the level itself, is let go of and read again, survives a save on either side, and a damaged one is refused. | `pwsh tools/qa/pieces/Run-PiecesQa.ps1 -Box -460,-40,-355,410,80,675 -Away -25,300,5200 -AllowTrees -GameRoot {game}` | PowerShell 7, the game of Release, Python's numpy, Python's Pillow, game | game | - |
| `module_updates` | Modules update inside the game from a mock of GitHub that throttles and drops every connection: only what differs is fetched, a locked folder waits, a cut swap is completed. | `pwsh tools/qa/mods/Run-ModsQa.ps1 -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `mod_browser` | The mod catalog inside the game: what it installs and refuses, protected mode, the network's mark, reviews, a forged and an older index, withdrawals. | `pwsh tools/qa/mods/Run-ModsQa.ps1 -Scenario Catalog -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |

### Saves

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `module_saves` | What a module brings stays out of the base game's save format: with the module everything comes back, without it the world loads, and the base game's reader finds nothing it does not know. | `pwsh tools/qa/saves/Run-ModuleSavesQa.ps1 -GameRoot {game}` | PowerShell 7, the game of Release, game | game | - |
| `old_saves` | Saves of the original game and of earlier releases load, are written again and load; a damaged extension is refused before the world is touched. | `pwsh tools/qa/Run-SerializerCompatibilityQa.ps1 -FixtureRoot {old_saves} -ResultRoot {runs}/serializer` | PowerShell 7, the game of Release, old_saves, game | game | - |

### Shaders

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `shaders` | Every shader the renderer can ask for, in every permutation of the presets, compiles. | `python tools/qa/Check-DxcShaders.py --unpack {unpacked}` | Windows, unpacked | full | - |
| `shader_linkage` | Every combination of stages the renderer builds links: no stage reads what the one before it does not write. | `python tools/qa/Check-ShaderLinkage.py --unpack {unpacked}` | Windows, unpacked | full | - |
| `shader_commands` | The shader checks compile what the renderer compiles: the same command for every permutation a release brings. | `python tools/qa/Check-ShaderCommands.py` | GrizzlyShaders of Release | quick | with every change |
| `lamp_air` | The volume of the lamps' light in the air adds what its slices add, and a beam that carries a picture keeps its light. | `python tools/qa/render/lamp_air.py` | Python's numpy | quick | with every change |
| `radiance_cache` | The world cache of the traced light settles at its mean, follows a change and holds its integers. | `python tools/qa/render/radiance_cache.py` | Python's numpy | quick | with every change |
| `ray_sequence` | The sample points of the averaging passes do not repeat and spread better than white noise. | `python tools/qa/render/ray_sequence.py` | Python's numpy | quick | with every change |
| `stirred_air` | The haze and the drops moved by a local source of wind, on the graphics card: they stay under a roof's edge and across the eye. | `python tools/qa/render/stirred_air.py` | a graphics card with Vulkan, Python's numpy, unpacked | full | - |
| `wind_volume` | The volumes of the local wind have their shapes, on the graphics card. | `python tools/qa/render/wind_volume.py` | a graphics card with Vulkan, Python's numpy, unpacked | full | - |
| `sky_model` | A painted sky under the sun of its moment: one mean light for every sun, the colours of one, the painted sun found where it was painted. | `python tools/qa/render/sky_model.py` | a graphics card with Vulkan, Python's numpy, unpacked | full | - |
| `air_haze` | The volume of the haze hides at every distance what the weather's fog hides, its full colour is the sky's behind it, and only its thin part goes by the sun. | `python tools/qa/render/air_haze.py` | a graphics card with Vulkan, Python's numpy, unpacked | full | - |

### Renderer

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `no_directx` | No file of the renderer reaches a DirectX header, and the engine's program and libraries import and name no DirectX module. | `python tools/vulkan_native/gates.py all` | the game of Release | full | - |
| `no_directx_running` | With a level loaded the game holds no DirectX module of its own. | `pwsh tools/qa/vulkan/Check-Modules.ps1` | PowerShell 7, the game of Release, rig | game | - |

### Updates and content

| Check | Holds | Command | Needs | Level | On record |
| --- | --- | --- | --- | --- | --- |
| `update_packs` | An update of the game or of a module fetches only what differs, is killed at any moment and goes on, and ends with the files of the release to the byte. | `python tools/qa/test_update_pack.py --tool {bin}/GrizzlyDelta.exe` | Windows, GrizzlyDelta, DeadAirUpdater of Release, Go, Python's zstandard | full | - |
| `update_patch` | A patch leaves the installation the full archive would leave, and is refused over a file somebody changed. | `pwsh tools/qa/Test-UpdatePatchFlow.ps1` | PowerShell 7, Windows, Visual Studio with C++, DeadAirUpdater of Release, 7-Zip | full | - |
| `update_in_game` | The game finds an update, fetches the differing bytes, hands over to the updater and starts again as the new version. | `pwsh tools/qa/Test-UpdateDelta.ps1 -Updater bin/x64/Release/DeadAirUpdater.exe` | PowerShell 7, the game of Release, DeadAirUpdater of Release, GrizzlyDelta of Release, Go, Visual Studio with C++, 7-Zip, Python's zstandard, game | game | - |
| `update_linux` | The setup of Linux puts an update in place and starts the game again; one that was cut off, that would not start or that is not the release's leaves the old version. With --game and --mock the real game finds, fetches and hands over the update itself. | `python tools/qa/test_linux_update.py --programs {bin}` | Linux, the setup of Linux | full | - |
| `content_fetch` | Content is fetched through a server that ignores ranges, drops the connection or answers late, goes on where it stopped, and only whole files are committed. | `pwsh tools/qa/Test-ContentFlow.ps1` | PowerShell 7, Windows, DeadAirUpdater of Release, GrizzlyDelta of Release, GrizzlyPack of Release, Go, Python's zstandard, converter | full | - |
| `content_size` | The bundles of five gigabytes of content are cut the way the design says. | `pwsh tools/qa/Test-ContentScale.ps1 -ConverterPath {converter}` | PowerShell 7, converter | full | - |
| `content_setup` | The Setup wizard fetches content through its own window's loop: a slow fetch lives, one left by an earlier attempt is stopped, and two never run side by side. An empty folder gets the whole game, and its removal leaves the saves. | `pwsh tools/qa/Test-InstallerContentFetch.ps1` | PowerShell 7, Windows, the game of Release, DeadAirUpdater of Release, the uninstaller of Release, GrizzlyDelta of Release, GrizzlyPack of Release, Python's zstandard, the network, converter, editor | full | - |
| `content_gate` | The game loads no level over content that is missing, damaged or of another version, says so and repairs it. | `pwsh tools/qa/Test-ContentGate.ps1 -Rig {rig}` | PowerShell 7, the game of Release, rig, game | game | - |

## Suites of GrizzlyTests

`ctest --preset windows-x64-dev -R "^<suite>$"` runs one. `golden`: compared with `src/tests/golden`; `gamedata`: a part of
it reads a game and is skipped without one; `bench`: measures, in a preset of its own.

| Suite | Holds | Labels | Tests | Goldens |
| --- | --- | --- | --- | --- |
| `alife` | The pace of the offline world: the same at any frame rate, owed when a pass is cut short, never more than a round; the time a pass of it takes; and which objects the player's distance brings online and sends away. | unit | 4 | - |
| `animals` | Small animals (src/xrGame/level/small_animals_rules.h): what a config says of a kind, which places are theirs in a night, the effect made out of it, and how the flocks of the game's own config live. | unit | 10 | - |
| `animation` | Skeletons under test: the game's own models without their meshes, posed by their own motions. | golden, gamedata | 28 | `animation_poses.txt`, `animation_timing.txt`, `creature/gaits.txt` |
| `anomaly` | The phases of an anomaly, its moments, forces and doses: the same by the time at any frame rate; and how a section makes one. | unit | 11 | - |
| `artefact` | Artefacts and detectors: what a section says of an artefact, the overrides scripts leave for one, a detector's signal and lamp. | unit | 6 | - |
| `assets` | The loader every kind of asset goes through (xrAssets): what is needed sooner comes first, a ticket names one work, a frame finishes what it has time for, and a store keeps what is used and lets go of the rest. | unit | 15 | - |
| `backpack_script` | The backpacks (bind_container.script) over a small world of Lua: each keeps its box while it is off the level, through a save and on another level, and one that is gone for good leaves nothing to the next of its name. | unit | 1 | - |
| `barrel` | The barrel of a person's weapon: how it is brought to the point he aims at and when what he holds may leave his hands. | unit | 9 | - |
| `beast_gait` | How a beast goes: the gait a speed is for, what a turn costs, how the body leans. | unit | 6 | - |
| `belief` | What a creature takes to be so (src/xrGame/creature/ai/perception/beliefs.h): which of two estimates is kept and how one ages. | unit | 7 | - |
| `bindings` | Everything the engine gives to scripts, by the names and the kinds of values Lua sees: a script written for any earlier version calls these. What a C++ type is called and how a value reaches the engine is no part of it. | golden | 2 | `bindings/class_ids.txt`, `bindings/scripts.txt` |
| `brains` | How a mutant chooses what to do (src/xrGame/creature/ai/monsters/skills.h): the rows of every species against its rules written out as code, over all the facts they ask for. | unit | 9 | - |
| `camera` | The view of an actor (xrEngine/camera): a pose and the matrix of it, dampers that do not see the frame rate, effects over it, another camera come to without a jump, and the box that keeps it out of walls. | unit | 17 | - |
| `card` | What is kept for the account of a card that hangs or is lost, with this program as the card. | unit | 6 | - |
| `climb` | Bodies on walls and ceilings: their headings there (BodyLevel.h), their leaps from one surface to another (Leap.h), and ways over a level that is drawn here, gone from end to end. | unit | 7 | - |
| `clips` | The store of the keys of motions and the mix of them, over made up clips: no game is needed. | unit | 7 | - |
| `clips_bench` | the times of `clips` | bench | 1 | - |
| `clock` | The clock shaders and animations read (xrCore/FrameClock.h): waves and milliseconds stay exact after a day of play. | unit | 3 | - |
| `clusters` | The cluster hierarchy of a mesh (docs/dead-air/CLUSTERS.md): every cluster holds its bounds, the error and the sphere of a parent cover its children's, and a cut chosen by the error on the screen has no crack from wherever it is looked at. | unit | 7 | - |
| `codepage` | The code pages of the game's texts (xrCore/Text/CodePage.h). | unit | 7 | - |
| `collider` | The shapes of a skeleton's bones under rays: what the collider answers against every shape asked by itself. | unit | 4 | - |
| `combat` | The goldens are of release 1.6.8: its dispersion, its flight, what its bullets lost at faces and in walls, and the shots its weapons fired at different frame rates. | golden | 11 | `combat/dispersion.txt`, `combat/flight.txt`, `combat/impact.txt`, `combat/rate_of_fire.txt`, `combat/rates.txt`, `combat/strike.txt`, `combat/wall.txt` |
| `combat_behind` | What a bullet finds behind a face of a level, and what the bullets and the blasts of a fight cost over one. | unit | 3 | - |
| `combat_bench` | the times of `combat` | bench | 3 | - |
| `combat_blast` | The blast against the release 1.6.8, which looked at a thing along five random rays, three things a frame. | unit | 7 | - |
| `combat_damage` | The damage of release 1.6.8, branch by branch as its Hit functions had it, against combat::through_* and combat::harm. A number that content or a script reads may not change in its last bit. Whether a hit wounds is apart: a vest and a hide stop a bullet, but not the wound. | unit | 9 | - |
| `combat_mount` | What the stationary gun, the car and the helicopter of release 1.6.8 worked out is written here as they had it, and the one turret is held to it. | unit | 9 | - |
| `combat_state` | The timeline of a state of an item in the hands, what a hud section says of it, and the presses kept for it. | unit | 11 | - |
| `combat_volley` | What a load of shot sounds like (xrGame/base/combat/Volley.h): one sound where the pellets land together on one stuff, with the power of all of them. | unit | 4 | - |
| `configs` | The configs Dead Air itself shipped, read by our reader: every section with what it inherits. They never change, so what the reader makes of them never does either; the golden holds a hash for each family of sections (wpn_, ammo_, ...). | golden, gamedata | 1 | `configs/original.txt` |
| `console` | What a player's user.ltx, a mod's configs and scripts say to the engine by name: console commands with their defaults and limits, game actions with their ids, keys. | golden | 7 | `console/actions.txt`, `console/commands.txt`, `console/keys.txt` |
| `containers` | Items that hold items (docs/dead-air/CONTAINERS.md): what the sections say, who has what in the simulation, a pair written as one item, and the order in which somebody who looks for an item goes over what a person carries. | unit | 11 | - |
| `cooked` | The store of cooked data (xrAssets/Cooked.h): a piece is the one that was given or none at all, whatever happened to its file, and the folder stays within its room. | unit | 7 | - |
| `core` | The tasks and the containers of xrCore: loops within loops, waiting threads, and vectors and maps of a fixed size against their edges; and the libraries it loads by name. | unit | 8 | - |
| `corpus` | Every reader of foreign files (fuzz/fuzz.h) reads its seeds, small whole files, and what once broke it (corpus/<target>). | unit | 1 | - |
| `crash` | This program starts itself to die in every way a game does, and reads what its reporter made of it. | unit | 10 | - |
| `creature` | The heading and the pitch a creature is drawn with between its updates. | golden | 1 | `creature/drawn_turn.txt`, `creature/gaits.txt`, `creature/legs.txt` |
| `creature_kind` | What a creature is, as rows (src/xrGame/creature/ai/monsters/creature_kind.h): the ones of the engine are read whole, and what they lead to is there to be played. | unit | 19 | - |
| `crowd_world` | What crowds know of the level: the ground, the ways over it, places, lanes and bodies. | unit | 8 | - |
| `crowds` | Crowds: particles that stay and go on at levels of their own. | unit | 7 | - |
| `dangling` | What hangs on a body, without a game: the springs of a tail and a pouch, which bones of a skeleton are found to be such, and the way of a clip that is bent to its mark. | unit | 12 | - |
| `decal` | Marks on surfaces and bodies (Render/da_decal_marks.h): the box one is thrown through, the pane its picture rests on, the bones that carry it, whose place a new one takes and how an old one fades. | unit | 7 | - |
| `definitions` | What configs\gameplay says of infos, articles, dialogs, persons and tasks. The original game's files are told whole: their golden is the word of the released engine, against which this file compiles as well. | golden, gamedata | 5 | `definitions/original.txt` |
| `detector` | Artefacts and detectors: what a section says of an artefact, the overrides scripts leave for one, a detector's signal and lamp. | unit | 4 | - |
| `devices` | The module of devices (docs/dead-air/DEVICES.md) without a device: the queue between its threads and the game, what is wanted of a gamepad, what the stick and the gyroscope come to over their time, when a key went down, which output of sound is played on, and what is made of the library's events. | unit | 18 | - |
| `dialog_script` | The talk about work, anomalies, news and tips every NPC is ready for (dialog_manager.script), built and asked the way the engine does it, over a small world of Lua. | unit | 3 | - |
| `drawn_water` | Which liquid faces are water (env/DrawnWater.h): those a drawn surface lies over. | unit | 3 | - |
| `effects` | The effects of particles.xr in the language of effects. The system of effects: its language, its compiler, and that machine code and the interpreter give the same numbers. | unit, gamedata | 32 | - |
| `effects_card` | Particles that live on the video card are the same as those the processor keeps: each effect here is played on both, and what is drawn of it is compared. | unit | 15 | - |
| `effects_fires` | What of the library is seen as a volume: a camp fire that burns, goes out and steams, a blast, a level's fog. | unit | 5 | - |
| `effects_fluids` | The fluids of the library: gas goes up where it is hot and is neither pressed nor torn, water keeps its volume and comes to rest, a liquid of particles fills its box from below, ripples go round and calm down. | unit | 5 | - |
| `effects_language` | What the language of effects promises at its edges, and who answers whom while an effect plays. | unit | 10 | - |
| `effects_library` | The standard library: every module of it stands wherever it may and plays, on the processor and as a program for the video card, and those with an answer that is known give it. | unit | 6 | - |
| `entities` | The packets of every class of server entity: what a save, all.spawn and a module's spawn layer hold of an object. Each class is made from settings of its own, its fields get values no two of which are alike, and the bytes are the golden. | golden | 7 | `entities/packets.txt` |
| `env` | The weather: the mix of two cycles, sources of wind, the air under a roof and the water are held to their goldens; the sky waits for its pictures. | golden | 17 | `env/weather_mix.txt`, `env/wind_and_water.txt` |
| `env_bench` | the times of `env` | bench | 1 | - |
| `events` | The events of the level's objects: what a script writes into an M_EVENT packet is the event the engine posts itself, and what is said is heard in the order it was said. | unit | 7 | - |
| `far_life` | The life beyond the online radius: where the figures of far squads are, who of them is asked about, and what is read. | unit | 11 | - |
| `files` | The file system: archives and loose files are found as the released engine found them, a file that is written is whole or the one of before, and what is read ahead of the loaders is followed from file to file and forgotten when names change. | golden | 16 | `files/list.txt` |
| `files_bench` | the times of `files` | bench | 1 | - |
| `film` | The videos the system decodes (xrCore/Platform/VideoFile.h, xrEngine/da_media.h): the picture and the sound of data/video/film.mp4, a second long - red over blue for its first half, green for the other, a tone on the left. The Theora films the engine decodes itself (xrEngine/xrTheora_Surface.h): a sound one of any key frames, a damaged one. data/video/film.avi, the same pictures for a texture; data/video/frames.gif, three frames whose colours follow a rule. | unit | 8 | - |
| `focus_score` | Which of the items lying about the player means (xrGame/player/FocusScore.h): the one nearest to the line of his look within reach, the same one for as long as nothing is clearly nearer, and the next one when something hides it. | unit | 4 | - |
| `footwork` | What the legs of a person decide by the numbers of their clips: the way he goes by, the foot he starts with, the foot he stops on, a turn on the spot. | unit | 7 | - |
| `frame` | The frame's schedule (xrEngine/Frame): the systems run by phase in the order of their table, the queues and the call lists hold when what they run changes them. | unit | 11 | - |
| `fx` | Lights the objects carry: colour tracks keep the author's colours on every frame and are smooth between them, and a fixture shows what it was last told, whatever it was before. Contacts with surfaces: who gets a sound, dust, a mark. Debris: a body comes to rest on its side, stays out of what stands, and gives way to a man by its weight. | unit, gamedata | 19 | - |
| `gait` | What the feet of a clip tell of it, on made-up legs whose speed, turn and steps are known: walks in place and walks that travel, a limp, feet that slide, clips that hold nothing. | unit | 17 | - |
| `ground_prints` | Prints in soft ground: how each material gives, the list of what pressed it, how wet ground closes, and what the two languages have to agree on. | unit | 13 | - |
| `ground_water` | The water on the ground (env/GroundWater.h): the clocks it comes and goes by, the showers that wet a part of a level, what is told of it at a place, and the chunk of a save. | unit | 10 | - |
| `hands` | The hands of the first-person view, without a player: how they come after the view and the body. | unit | 8 | - |
| `hands_director` | Whose the player's hands are (xrGame/item/HandsDirector): every two owners in both orders of coming and going, what is shut meanwhile, and what those who show something in the hands are told. | unit | 7 | - |
| `hazard` | The detectors' clicks and what an indicator shows, against release 1.6.8. | unit | 3 | - |
| `haze` | The haze of the frame (da_haze.h): how far its thin part goes by the lit air, and the volume's size in the two languages. | unit | 5 | - |
| `headlamp_script` | The switch of the headlamp (dead_air_x64_torch_battery.script), over a small world of Lua: itms_manager.Torch2 is what the torch itself answers, whoever put it out, and a flicker of a failing battery leaves the switch alone. | unit | 1 | - |
| `hitches` | The story of a slow frame (xrCore/Hitches.h): what it did, what it waited for, and only for a frame unlike the others. | unit | 4 | - |
| `hitches_bench` | the times of `hitches` | bench | 1 | - |
| `image` | The grid of lights over the picture (Deferred/da_light_grid_math.h): no cell misses a lamp that lights a point of it. The mips of a texture the preset leaves out (Image/gvk_image.h). | unit | 4 | - |
| `impostor` | The impostors of the far models (docs/dead-air/CLUSTERS.md "Impostors"): a box gets a shell and nothing else does, the parts of a model make one shape, no two models share a place of the atlas, and a direction finds the picture that was taken along it. | unit | 5 | - |
| `ini` | The reader of configs (xrCore, CInifile): sections, their parents and their keys are what the released engine read of the same files. | golden | 2 | `ini/resolved.txt` |
| `input` | The keys, the mouse and the gamepad on their way to the game: nothing pressed or moved is lost, everything is told in its order, a stick by its time and not by frames, whoever loses the focus lets go of everything, and the last look at the devices takes motion alone. | unit | 20 | - |
| `interface` | What the windows of the interface are made of: the layouts they share, the pictures the XML describes, the frames of the animated ones, the colours. No screen is asked. | unit | 6 | - |
| `interface_model` | What windows know of the game: a view is told of a change once and of nothing else, a hidden one of all that changed meanwhile, and the game's side is asked once a frame at the most. | unit | 8 | - |
| `interface_pad` | The windows by the gamepad: the focus steps to the nearest of what can be chosen, does not leave the window on top, passes over what is off; a button runs what the window said of it, and a step takes the focus along. | unit | 13 | - |
| `interface_screens` | Every screen of the table (xrInterface/Stage/Screens.h) without a game behind it, in both formats: it is made of the layout the engine ships, nothing of it lies outside the screen, and once drawn it costs nothing until something of it changes. The texts, whose table and letters are the game's, are looked at in the game (dar_ui_audit). | unit | 4 | - |
| `interface_theme` | The theme the game ships: every palette is read, turns the colours that follow its seeds and leaves what has a meaning, and text can be read on each; the player's own seeds lie over a palette. | unit | 3 | - |
| `items` | The definitions of items (xrGame/base/item_def.h) and the lists that hold them (item_list.h): each is what its section says, and every list answers as a walk over it would. | unit | 6 | - |
| `items_bench` | the times of `items` | bench | 1 | - |
| `jobs` | The scheduler: tasks of the frame, jobs of the background, what follows what, and who runs it. | unit | 17 | - |
| `jobs_bench` | the times of `jobs` | bench | 2 | - |
| `kernel` | The small types of xrCore: strings and shared memory kept once, readers against damaged bytes, packets. | unit | 12 | - |
| `knife_kills` | The kills with a knife: the table the game is given, and which of them is chosen. | unit | 4 | - |
| `layers` | What stands over the motions of a skeleton, without a skeleton: the order of the layers, their weights, their end. | unit | 5 | - |
| `life_bench` | What the life costs (docs/dead-air/LIFE.md, 3 and 17): an ordinary step, a choice, a published picture, a night and two months at once, in a world and in worlds 5 and 20 times as large. By name only: GrizzlyTests life_bench | bench | 3 | - |
| `life_clock` | The clock of the Zone (docs/dead-air/LIFE.md, 12): at the usual speed its age is the calendar the old conditions have always read, a stopped one holds, and whatever its speed becomes the age never jumps. | unit | 8 | - |
| `life_core` | The step of the life (docs/dead-air/LIFE.md, 17): however the time is cut, however many threads work and whether it was saved on the way, one life comes of the same facts. What is out of date changes nothing, and what is seldom met - a leap over an emission, a mode without births, a world held by scripts - leaves it in order. | unit | 25 | - |
| `life_facade` | The scripts of the life (docs/dead-air/LIFE.md, 4) as they are shipped, in the game's own script machine over an invented game: base scripts of the interface the facades stand in, which write down what is asked of them, and a small world. What the engine and the scripts call of each other is compared as text. With a game, or a folder that holds its scripts, the same names are looked for in the scripts of that edition. | unit, gamedata | 21 | - |
| `life_facade_installed` | The scripts of the life (docs/dead-air/LIFE.md, 4) as they are shipped, in the game's own script machine over an invented game: base scripts of the interface the facades stand in, which write down what is asked of them, and a small world. What the engine and the scripts call of each other is compared as text. With a game, or a folder that holds its scripts, the same names are looked for in the scripts of that edition. | unit, gamedata | 1 | - |
| `life_facade_original` | The scripts of the life (docs/dead-air/LIFE.md, 4) as they are shipped, in the game's own script machine over an invented game: base scripts of the interface the facades stand in, which write down what is asked of them, and a small world. What the engine and the scripts call of each other is compared as text. With a game, or a folder that holds its scripts, the same names are looked for in the scripts of that edition. | unit, gamedata | 1 | - |
| `life_frame` | The frame of the life (docs/dead-air/LIFE.md, 7): what a faction, a kind of squad and a rank never do is not offered to them. The table of what each does lies in golden/life/frame.txt and is reviewed by hand. | golden | 10 | `life/frame.txt` |
| `life_people` | Who is free and who is not (docs/dead-air/LIFE.md, 5): the class of freedom follows from what a person has, and never from a list of names. A module that never heard of the life gets the same answers as the game. | golden, gamedata | 6 | - |
| `life_people_installed` | Who is free and who is not (docs/dead-air/LIFE.md, 5): the class of freedom follows from what a person has, and never from a list of names. A module that never heard of the life gets the same answers as the game. | golden, gamedata | 1 | - |
| `life_rules` | The rows of the life (docs/dead-air/MODDING.md): every row that ships is read without a fault, a value that is no good is said once and changes nothing, and whoever no row knows lives by the row of all the others. | unit | 14 | - |
| `life_saves` | The life in a save (docs/dead-air/SAVE_COMPATIBILITY.md; LIFE.md, 15): what is written is read to the last field, what is no good is refused as a whole, a life goes on among other people and with other data than it was saved with, and a save without one gets one. With --game the saves of that installation take part; they are only read. | unit, gamedata | 15 | - |
| `life_saves_installed` | The life in a save (docs/dead-air/SAVE_COMPATIBILITY.md; LIFE.md, 15): what is written is read to the last field, what is no good is refused as a whole, a life goes on among other people and with other data than it was saved with, and a save without one gets one. With --game the saves of that installation take part; they are only read. | unit, gamedata | 1 | - |
| `life_shapes` | Who decides (docs/dead-air/LIFE.md, 4): the text of the scripts' functions compared by what it says, and every shape in which somebody changes one, over invented scripts and the game's own script machine. With a game: in an unmodified installation the life decides everything. | unit, gamedata | 12 | - |
| `life_shapes_installed` | Who decides (docs/dead-air/LIFE.md, 4): the text of the scripts' functions compared by what it says, and every shape in which somebody changes one, over invented scripts and the game's own script machine. With a game: in an unmodified installation the life decides everything. | unit, gamedata | 1 | - |
| `life_shapes_original` | Who decides (docs/dead-air/LIFE.md, 4): the text of the scripts' functions compared by what it says, and every shape in which somebody changes one, over invented scripts and the game's own script machine. With a game: in an unmodified installation the life decides everything. | unit, gamedata | 1 | - |
| `life_stories` | The stories people write to each other (docs/dead-air/STORIES.md): every file that ships is read without a fault, says what it says in both languages of the game, and what a module adds, changes or takes away is there or gone. | unit | 12 | - |
| `life_world` | The balance of the life in numbers (docs/dead-air/LIFE.md, 17): a world lives 120 days at each speed of the degradation and with each number of people, and what it was like is held against the limits below. The whole table, over a world that the game has written to a file or over the invented one: GrizzlyTests --as life_table <days> <seeds> [<file>] | unit | 12 | - |
| `limbs` | The legs of anything, without a game: two bones that reach a place, a foot on a slope, a step, a wall and a ceiling, and the way of a foot between the motion and the ground, a stride that fits the way of its body. | unit | 26 | - |
| `load` | The graph of a level's loading (xrEngine/Load/LoadGraph.h) without a game: the order of the main line, needs and marks, a loading given up or dropped, a table that cannot be run, the report. | unit | 8 | - |
| `localization` | A language is a folder of texts with an optional language.ltx (docs/dead-air/LOCALIZATION.md): what the game makes of the folders of a small game with two modules, of the descriptions, right and wrong, and of the encodings. | unit | 14 | - |
| `log` | The log: a line said by any thread is once and whole in the file, in the console's part and where the reporter reads it. | unit | 4 | - |
| `log_bench` | the times of `log` | bench | 1 | - |
| `lua` | What saves and scripts take for granted of the Lua runtime: the order in which pairs() walks a table (a script writes a save with one walk and reads it with another) and the bytes of marshal, which the .scoc of a save is made of. | golden, gamedata | 10 | `lua/marshal.txt`, `lua/table_order.txt` |
| `luadata` | The reader of what a module describes (xrXms/xms_luadata.h): characters, items and the descriptions of textures, sounds and models are read by it. | unit | 4 | - |
| `map` | The spots of the map (xrGame/alife/map_location_list.h): the list against a plain one, names given once, the layout a save has. | unit | 5 | - |
| `mod_creatures` | What mods may say to people and mutants: a hit as its handlers see it and leave it, the flags over a mutant's skills, how people feel a blow, and xms.creatures without a game. | unit | 10 | - |
| `mod_events` | The events of mods: who hears what, in which order, and what a handler that fails or refuses does to the rest. | unit | 7 | - |
| `mod_interface` | What modules add to the interface: the rows of their mod.ltx, the menu of a thing in Lua, the boosters with names. | unit | 9 | - |
| `mod_player` | What modules add to the player and his keys: the actions and the quick slots of a mod.ltx, whose keys they get, what the settings file keeps of them, and the numbers of the handling. | unit | 10 | - |
| `mod_scripts` | What the scripts of modules have at objects, over the classes of the game and in the life of the world: the tables of an object and their failures, the classes of a manifest, the numbers of the systems of the life and what modules wish of it. | unit | 9 | - |
| `mod_weapons` | What modules may ask of weapons and bullets: how a change of a weapon's numbers is read and how far it goes, whose change takes effect first, and how much a script may shoot. | unit | 10 | - |
| `mod_world` | What modules give to the places, the weather and the picture, as far as it needs no level: the force of an anomaly by its word, the layers over the weather, the numbers for shaders and the place of a model on a bone. | unit | 13 | - |
| `modules` | What a module says of the game's configs, read without a game: the directives of a .ltxp with its #file lines (xrXms/xms_ltxp.h), the rule a change follows into the sections that inherit it (xms_inherit.h), what an .itemasset and the traders, loot tables and recipes ask of the configs (xms_items.h, xms_tables.h) and who keeps a name of the whole game two owners take (xms_names.h). | unit | 22 | - |
| `mover` | Doors, lifts and whatever moves by a curve (Common/world/Mover.h): where a leaf is and will be, its speed at the corners, and patience with who stands in the way. | unit | 7 | - |
| `nav` | How a body follows a path (xrNav/Path.h). Where a creature may be by the restrictors it minds: the answers of a snapshot against the rules read node by node. The questions of the way (xrNav/Service.h): what becomes of one that is asked anew, given up, failed or left behind. Navigation over levels of the game (--game): lookups of nodes, searches, detail paths and covers against answers recorded from the engine of the release 1.6.8. A golden holds for the very level.ai it was recorded from. And over levels made here: what the game's own have none of. What a level is kept in (xrNav/TileStore.h): which tiles are made, who hears that one is another and which go. When the way to a place is looked for again (xrNav/Pursuit.h), and what is known of the places a driver goes to (xrNav/DriveGoals.h). | unit, golden, gamedata | 41 | 24 of `nav/` |
| `nav_air` | The air of a level (xrNav/Air*.h): what is solid in it, what a line meets, the ways through it and how a flyer keeps to them. The levels are boxes. | unit | 13 | - |
| `nav_air_bench` | the times of `nav_air` | bench | 1 | - |
| `nav_avoidance` | How those who fly, crawl and drive pass each other (xrNav/Avoidance.h): nobody touches anybody, and everybody comes to where it goes. | unit | 6 | - |
| `nav_bench` | the times of `nav` | bench | 3 | - |
| `nav_flight` | The body in the air (xrNav/FlightBody.h) and the figures it flies (xrNav/FlightFigures.h). What the helicopter of release 1.6.8 did in a step is written here as it had it, and the body is held to it. | unit | 10 | - |
| `nav_road` | The ways of vehicles (xrNav/Turns.h, RoadSpace.h, RoadSearch.h, RoadPilot.h): the arcs between two places, the room a level has for a body, the ways through it and the driver that keeps to them. The levels are made of blocks, or the game's. | unit, gamedata | 14 | - |
| `nav_surface` | The surfaces of a level (xrNav/Surface*.h): where a body can cling, how it gets from one surface to another and the ways over them. Some of the levels are made of boxes, the others are the game's. | unit, gamedata | 16 | - |
| `net` | The network module without a network: addresses, encodings, texts, hashes, signatures, JSON, and what the client makes of a server that breaks off, forgets or refuses. | unit | 21 | - |
| `object_callbacks` | What the scripts listen to on one object: who is told, in what order, and what a handler may change while it runs. | unit | 3 | - |
| `object_parts` | The parts an object is put together of: which moments reach a part and in what order, what a section can name, and the kinds that class ids and scripts know by names of their own. | unit | 7 | - |
| `objects` | Names of an object that outlive it (xrEngine/ObjectRef.h): handles, references, marks and watches, while objects come and go and other threads read. | unit | 9 | - |
| `obstacle` | The box a creature walks round a body by (src/xrGame/base/min_obb.cpp, asked by ai_obstacle.cpp). | unit | 2 | - |
| `occlusion` | The picture of the occluders (docs/dead-air/VULKAN_RENDERER.md, "Occluders") against rays through every triangle: nothing that can be seen is called hidden, and a wall hides what stands behind it. The bench draws a town and asks about boxes in it. | unit | 7 | - |
| `occlusion_bench` | the times of `occlusion` | bench | 1 | - |
| `openness` | The maps of openness (env/Openness.h) over levels of the game, held to rays cast into the same collision from the places people walk. | unit, gamedata | 1 | - |
| `output` | The way of a pixel to the display: which shaders are taken into the linear scene and how, the kind and the levels of the output, the curve of the highlights. | unit | 12 | - |
| `pace` | The late start of a frame (Deferred/LateStart.h): input read after the wait is younger, and no frame is lost by it. And how fast presents come beside the display (Core/present_pacing.h), which says how many of them may be queued. | unit | 6 | - |
| `pack` | How a pack orders itself (src/xrGame/creature/ai/monsters/pack.h): the same leader, numbers and ways whatever order its members joined in, and the built-in roles against their rule written out as code. | unit | 5 | - |
| `packet` | NET_Packet: the bytes of every value, which saves and the scripts of old mods hold, what a copy carries and what the end of a packet means. | unit | 6 | - |
| `parkour` | The parkour: what of the things before a man is an obstacle he gets over, and the motions that ship, fitted to every obstacle they are for. | unit | 15 | - |
| `pause` | Who holds the clock and the sounds of the game (pauseMngr, xrCore/FTimer.h): each lets go of his own hold alone, and the sounds stand and go on by the same list as the clock. | unit | 3 | - |
| `pda_motions` | Which cycle the hands hold the PDA by (xrGame/player/PdaMotions.h): the one that says most of what the player does among those a set of motions has, down to the plain idle. | unit | 3 | - |
| `perception` | What an eye finds (src/xrGame/creature/ai/perception): how much of the light gets through a level, and where on a body it looks. | unit | 6 | - |
| `perception_bench` | the times of `perception` | bench | 1 | - |
| `photo` | The photo mode without a game: how its camera flies, what the rows of its panel do, who holds the time and when the picture is taken. | unit | 8 | - |
| `physics` | The scenes the physics is held to (physics_stage.h): what a body, a ragdoll, a door, a car and a character do, in numbers. A speed is held to 2 %, the height of a jump to 2 cm, a place where something comes to rest to what the eye tells apart. | unit | 67 | 104 of `physics/` |
| `pieces` | How near the camera comes while something loads: the pieces of a level (docs/dead-air/XMS_ARCHITECTURE.md 8.3, "Streaming") and the levels of the textures (docs/dead-air/VULKAN_RENDERER.md, "Texture streaming"). What a visual of a piece, or one a module hangs into a level, may name of the tables it is loaded against, and what the grass of a level (level.details) has to have. | unit | 9 | - |
| `planner` | The action planner over evaluators of both kinds: which evaluators an update asks and in what order, what it makes of no answer, of an answer that is no boolean and of an error, and what it decides. | golden | 1 | `planner/decisions.txt` |
| `planner_bench` | the times of `planner` | bench | 1 | - |
| `planner_errors` | The action planner over evaluators of both kinds: which evaluators an update asks and in what order, what it makes of no answer, of an answer that is no boolean and of an error, and what it decides. | golden | 1 | `planner/decisions.txt` |
| `player` | The command of a player (xrGame/player/PlayerCommand.h): what held and tapped keys, a stick and the settings make of it, the same for every device. | unit | 42 | - |
| `pose_search` | The search for the moment of a clip to go on from, without a game and without models: bodies that walk by a formula. | unit | 8 | - |
| `presence` | Bodies in the world (xrGame/object/presence.h): how fast one goes from two places of it, and what the wind does to it. And what the hands on the gamepad feel of the hits it takes (xrGame/player/HitRumble.h). | unit | 4 | - |
| `prof` | The profiler's ring, its bars, sums and traces (xrEngine/Profile/Timeline.h): whole events alone, whatever is cut off. | unit | 8 | - |
| `protect` | Protected mode (docs/dead-air/MOD_CATALOG.md, 9.3): where a script may write while a module of the mod catalog is enabled. | unit | 3 | - |
| `rain_field` | The rain of a place (env/RainField.h): the mean of a country is what its weather asks for, a shower stands under the cloud the sky shows, moves with it, and comes to the eye over seconds. | unit | 9 | - |
| `random` | Random numbers and the tables of noise: sequences by a seed are those of the released engine, ranges are even, and every thread has a stream of its own. | golden | 6 | `random/noise.txt`, `random/sequences.txt` |
| `readers` | The readers of packed data, of lines and of chunks: the same bytes in, the same out as of the released engine, for a file that was cut off as well. | golden | 3 | `readers/chunks.txt`, `readers/lines.txt`, `readers/lzh.txt` |
| `relations` | Who is whose friend: the lists of the original game's configs, what they make of two people, what is remembered of deeds and how a save holds it. | golden, gamedata | 7 | `relations/original.txt`, `relations/save.txt` |
| `release_script` | Those that are taken out of the world for good (safe_release_manager.script), over a small world of Lua: when the server object of one may go, and what the scripts keep of him until then. | unit | 1 | - |
| `render` | The arithmetic of the renderer without a device: skinning, the rooms a thing is in, leaves by distance, the record of a draw, the places in a buffer and on the pages of the lamps' shadows, the order of a mesh's triangles, the sight of a lamp and the places of a frame's targets in memory. | unit | 33 | - |
| `retro` | What returns the light of a lamp to the one who bears it (RetroLight.h, RetroConfig.h): the lobe, what is left out without a look at the pixels, the disc of an eye, and the config, the game's own among them. | unit | 12 | - |
| `rules` | The rules of a module's formats that more than one program implements, each held to the cases of src/tests/data/rules: the pages a module may name, the order of its files, what of its code works with the network, the names of overlay.things, fog profiles, patches and the inheritance they follow, the exact cut of a triangle, the buttons of a PDA interface. | unit | 8 | - |
| `rumble` | Bodies in the world (xrGame/object/presence.h): how fast one goes from two places of it, and what the wind does to it. And what the hands on the gamepad feel of the hits it takes (xrGame/player/HitRumble.h). | unit | 3 | - |
| `sampler` | The look from outside at what the threads are doing (Platform/Sampler.h), which the profiler of the console counts. | unit | 4 | - |
| `save_files` | The files of a save (docs/dead-air/SAVE_COMPATIBILITY.md, "Capture and commit"): a new set takes the place of the last one whole or not at all, wherever the program is cut off and whatever the disk refuses, and what a released game has left half done is ended as well. | unit | 12 | - |
| `save_parts` | The parts of a save (docs/dead-air/SAVE_COMPATIBILITY.md is the contract; the original game reads what .scop holds): each is made of a known state, its bytes are the golden, and a part that is read is written the same. | golden | 9 | `save_parts/extension.txt`, `save_parts/world.txt` |
| `saved_objects` | What becomes of an object between a save and a load: its state beside the base game's record, its body on another place, and those an object that is gone has left behind. | golden | 10 | `saved_objects/records.txt` |
| `saves` | Whole saves (docs/dead-air/SAVE_COMPATIBILITY.md): what a load says of one that is damaged or whose files are of different saves, and what a save and a load cost by their stages. With --game the saves of that installation take part. They are only read: what is damaged is a copy in the scratch folder. | unit, gamedata | 4 | - |
| `saves_bench` | the times of `saves` | bench | 1 | - |
| `saves_memory_bench` | Whole saves (docs/dead-air/SAVE_COMPATIBILITY.md): what a load says of one that is damaged or whose files are of different saves, and what a save and a load cost by their stages. With --game the saves of that installation take part. They are only read: what is damaged is a copy in the scratch folder. | bench | 1 | - |
| `scheduler` | The turns of the objects (xrEngine/xrSheduler.h): the periods the configs ask for, who goes first, what happens when there is more to do than a frame has. | unit | 11 | - |
| `scheduler_bench` | the times of `scheduler` | bench | 1 | - |
| `scratch` | Scratch memory: lists that grow, scopes within scopes, blocks that come and go, and a thread lent out inside a scope. | unit | 8 | - |
| `script_method` | Which calls of a script class's virtual functions end in the C++ class's own: what ScriptMethod says of a class, and that what it says is what a call through the scripts does; and which function such a call finds. | unit | 8 | - |
| `script_method_bench` | the times of `script_method` | bench | 1 | - |
| `seats` | Seats: how a section says one, where a person gets out, how a wheel and a pedal follow a key, and how a gunner turns a mounted weapon and fires it. | unit | 18 | - |
| `services` | What the services make of the files a release publishes, which of several addresses they take a file from, and what they tell the player of a failure. The files come from outside: whatever they hold, nothing of them reaches a path or a package that the author did not name. | unit | 10 | - |
| `settings` | What the player has set has one owner: a volume scripts turn down comes back to his number, a setting of two names is saved once, and the order of a new game ends with the load of another. | unit | 3 | - |
| `shader_twins` | The laws the engine and the shaders both compute by: the engine's are held to the numbers the texts of the shaders state - the sea's slope, the puddles, the ice, the grid of lights, the highlights of an HDR picture. | unit | 5 | - |
| `shaders` | The permutations of the renderer's shaders (gvk_shader_permutation.h, gvk_shader_options.h): what a shader is known by in the caches, the pack a release brings and the list of what goes into it. | unit | 12 | - |
| `simd` | The kernels (src/xrCore/Simd/Kernels.h): what every level of instructions answers is what the plain code answers. | unit | 1 | - |
| `simd_bench` | the times of `simd` | bench | 1 | - |
| `simd_load` | The loops of loading that go over whole registers: each is held to the plain way of doing the same. | unit | 7 | - |
| `simd_render` | What the renderer counts several numbers at once is what the plain code beside it here answers, at every level of instructions the processor has: leaves and spheres against a view, portals, a picture's transparency, the frames of a skinned vertex, triangles seen from above, half floats and the constants of a draw. | unit | 10 | - |
| `simd_world` | The kernels of the world: the voxels of the air navigation and the way down the collision tree, at every level of instructions against the plain rule; and the loops over keys and matrices that were made faster beside them. | unit | 7 | - |
| `skin_cut` | The skin of a body cut where a limb has come off (Render/SkinCut.h): what is left of the mesh, what it hangs on, and the flesh that closes the hole. | unit | 5 | - |
| `smart_cover` | The description of a smart cover is a table of a script, a mod's among them: what is wrong in it is named in the log and left out, and the rest of the cover stands. | unit | 2 | - |
| `smoke_shade` | The shadow of the volumes of effects (SmokeShade.h): where its map lies, which volumes come onto it, how the smoke of a line is kept and what part of the view's air a volume is in. | unit | 10 | - |
| `snow_ground` | The ground of a level for its snow (xrGame/level/SnowGround.h) and the entrances the snow is trodden down before (SnowOpenings.h), over small drawn places. | unit | 12 | - |
| `social` | People and the player's weapon: what his hands say (src/xrGame/player/WeaponPosture.h), the tempers, the ladders and the clock of company (src/xrGame/creature/da_ai_social_rules.h), what is remembered of him (chunk AIS1) and the settings. | unit | 20 | - |
| `social_script` | The Lua side of people and the player's weapon (dead_air_x64_ai_social.script), run with the shipped numbers over a small world of Lua: people who keep what the script does with them, the parts of the base scripts it wraps, a clock of its own. | unit | 20 | - |
| `solver` | The solver of rigid bodies (src/xrPhysics/Solver, docs/dead-air/ENGINE_ARCHITECTURE.md, section 5), without the game's objects: bodies over a ground of triangles. | unit | 37 | - |
| `sound` | The sound engine without a device: the meter against known signals, and the scenes of data/sound played twice into a recording. | unit | 28 | - |
| `sound_bench` | the times of `sound` | bench | 1 | - |
| `sound_feed` | The sound of a film on its way through the mixer (xrSound/SoundFeed.h, SoundFilms.h), without a device: what is fed is what is heard, in two channels, on the bus of the music; how far the listener has come is told; what goes fades out. | unit | 6 | - |
| `sound_wind` | The wind on the way of a sound (xrSound/SoundAcoustics.h, SoundPath.h): what it brings and what it takes by the distance, the heading and the strength, and how much of a way lies in it. What is heard of it are the scenes wind*.ltx. | unit | 10 | - |
| `spare_time` | What a frame has to spare: told by what the frames before it waited, never more than they did. | unit | 2 | - |
| `spatial` | The octree of the level's objects (xrCDB/ISpatial.h): its answers are those of the released engine, in one order, while other threads ask and things move. | golden | 7 | `spatial_answers.txt` |
| `spatial_bench` | the times of `spatial` | bench | 1 | - |
| `spawn_queue` | Whose turn it is to become an object of the level: the nearest first, whole, and not without its assets for a while. | unit | 6 | - |
| `springs` | Springs in closed form against the same springs gone through in very small steps, and any split of the time against the whole of it. | unit | 5 | - |
| `squad_scripts` | What the scripts know of a squad has one owner each, over small worlds of Lua: the lists of the terrains follow its smart_id (dead_air_x64_squad_lists.script), what it is to the player is asked of its people and what a game began with of its save (dead_air_x64_relations.script), and who is a companion of the player goes by its table (axr_companions.script). | unit | 3 | - |
| `staging` | Which name a module may go by (docs/dead-air/XMS_ARCHITECTURE.md) and what the next start does with the staged ones: a removal or an update touches the folders of its own module alone. | unit | 4 | - |
| `stamp` | The plants' shadow pictures (docs/dead-air/TREES.md "Shadows as cards"): a template's mesh stays inside its tile of the atlas from every side and at every height of the sun; a point read back from its picture by the rule of r3\da_tree_stamp.vs stands on the ray of light through the point it was, at its depth. | unit | 2 | - |
| `start` | The start of the engine's services (xrEngine/Start/EngineServices.h): each after what it needs, ended before it, and the engine's own table can be started. | unit | 4 | - |
| `step_clock` | The feet heard by the time of their clips: once a step, at any rate and any frame, over the seam of a loop and from one clip to the next. | unit | 4 | - |
| `storm_script` | The sky and the pace of a surge and of a psi storm (dead_air_x64_storms.script), run over a small world of Lua: managers that do of their work what the script passes through, a clock with its held factors and one effect of the sky at a time. | unit | 3 | - |
| `story` | What the simulation remembers of a story: the infos somebody knows, the news the player got, whose an id is, and how often a task is asked whether it is over. | unit | 9 | - |
| `story_bench` | the times of `story` | bench | 2 | - |
| `strike` | A blow of a beast: the way it goes through a frame, whom it meets, and that one blow hits or misses once. | unit | 7 | - |
| `strings` | How a line is cut into items and a path into its parts, as the released engine cut them: configs and scripts depend on every corner of it. | golden | 1 | `strings/items.txt` |
| `text` | The outlines of TrueType fonts, the pictures letters are drawn from and the pages these lie on (xrEngine/Text). | unit | 6 | - |
| `text_bench` | the times of `text` | bench | 1 | - |
| `time_dilator` | The pace of the game (interface/UITimeDilator.h): it is made of what everybody asks for, so whoever lets go leaves the wishes of the others as they are. | unit | 3 | - |
| `trade` | What things cost with those who trade: the lists of the original game's configs, and how a price is counted from them. | golden, gamedata | 3 | `trade/original.txt`, `trade/price.txt` |
| `transitions` | How one motion gives way to another: a person of ten bones and its motions are made here, no game is needed. | unit | 11 | - |
| `transitions_bench` | the times of `transitions` | bench | 1 | - |
| `trigger` | Who is inside of the volumes that listen (xrGame/object/triggers/TriggerWorld.h): the order they hear of it in, what a frame is too long for, things and volumes that go, and a crowd against asking everybody about everything. | unit | 10 | - |
| `trigger_bench` | the times of `trigger` | bench | 1 | - |
| `tuning` | The data of the engine (xrCore/Tuning.h): the tables and what stands in configs\engine agree, and a module changes a key. | unit | 4 | - |
| `ui` | The texts of the interface (xrUICore/Lines) with the engine's fonts: where they break and where their letters stand on screens of different sizes. Up to 1440 lines a font is the picture of its letters, above that their outlines. The drawing list of the interface (Render/ui_draw_list.h) and the texts it shows: runs join only where the picture stays the same, a text is read in its encoding, a key has its sign. | unit | 13 | - |
| `ui_bench` | the times of `ui` | bench | 1 | - |
| `updates` | What an update is made of: the bytes of a release kept between two starts of the game, the pack that says the cheapest way to a file, the patch between two builds of a program, and the journal that makes an update one step. | unit | 31 | - |
| `upgrades` | The upgrades of items as the configs describe them: what an item can have, in which order, and what is said of a config that is wrong. The golden is what the upgrade manager of version 1.7.0 made of the configs Dead Air itself shipped. | golden, gamedata | 3 | `upgrades/original.txt` |
| `upscale` | The upscalers under test on a device of this machine without a window: a still picture known to the last pixel is rendered small and jittered, and what comes out is compared with the picture at the size of the display. | unit | 1 | - |
| `vehicles` | Vehicles: what a section makes of one, what the pedals mean, and how the engine and the gearbox answer them. How a vehicle goes over the ground by them is a matter of the physics suite. | unit | 9 | - |
| `video` | The texels of a video's frame (xrEngine/VideoTexels.h): each is made of the samples over it, and nothing past the picture is written or read. | unit | 3 | - |
| `vitals` | What time does to a body (xrGame/object/condition/Vitals.h) against the update of release 1.6.8, line by line as its condition had it: a night of sleep and a day of hits give the same numbers to the last bit. Then what a forecast, a medicine and a closed wound promise. | unit | 10 | - |
| `volume` | The volume of a trigger, an anomaly or a restrictor against slow answers: its surface sampled, a ray walked, and the six planes of a box as release 1.6.8 built them. | unit | 4 | - |
| `way_ahead` | The way a body has before it: how its speed rises, falls in time for a slow corner and ends on the point, alike at any number of frames a second. | unit | 8 | - |
| `weapon_def` | The definitions of weapons and rounds (xrGame/base/weapon_def.h, ammo_def.h): each number is what its section says, upgrades change them in turn, and those of the original game are read. | unit, gamedata | 17 | - |
| `world` | The small types the world and the program speak through: a body's frame, a file's place in an archive, the settings of the picture. | unit | 3 | - |
| `world_records` | The bytes of the world's records: what a save of the game holds is read into server objects and written again. The installation given by --game is only read; its saves are taken from there, or skipped. The file compiles against the engine as released too, whose bytes the goldens are. | golden, gamedata | 5 | `world_records/bugreport_font_0919.txt`, `world_records/fresh_objects.txt`, `world_records/pripyat.txt`, `world_records/qa_inv.txt` |
| `world_records_bench` | the times of `world_records` | bench | 2 | - |
| `xml_layers` | Two versions of one layout, ours and a mod's, both made of the game's (XmlLayers.h). | unit | 7 | - |
| `xms` | What the game takes from modules (docs/dead-air/MODDING.md is the contract, and what a module ships is read for ever): the small game of src/tests/small_game holds a module that uses every reader, one that changes the same things after it and two that must stay out. All the readers made of them is a golden. | golden | 4 | `xms/configs.txt`, `xms/level.txt`, `xms/media.txt`, `xms/modules.txt` |
| `xms_net` | Whom a script of a module may ask over the network (xrGame/level/xms_net.h): public servers, judged by the address as it is parsed. | unit | 2 | - |

## Instruments

They run, show and measure; what they say is read by a person.

| Script | Does |
| --- | --- |
| `tools/qa/Capture-HiddenDesktopWindow.ps1` | Saves a picture of a program's window that lives on a hidden desktop |
| `tools/qa/Compare-Frames.py` | Frame parity for the stand's lossless shots (docs/dead-air/render-features/vrs.md, section 9.3) |
| `tools/qa/Focus-HiddenDesktopWindow.ps1` | Brings a program's window to the front of its hidden desktop, so that it takes the keys |
| `tools/qa/Get-HiddenDesktopWindowInfo.ps1` | Lists the windows of a program on a hidden desktop: title, class, place, whether it answers |
| `tools/qa/Grass-Quality.py` | The grass's look in two runs' shots, view by view (docs/dead-air/VEGETATION_GOT.md, "Measuring") |
| `tools/qa/New-SyntheticContent.ps1` | A small synthetic content set for the content-flow and installer tests: a real build by the shipping bundle builder (not layout mode), so the manifest, the names and the bundles are exactly what a release produces - only smaller (about 24 MB over four bundles) |
| `tools/qa/Parse-VegCost.py` | Average the vegetation's cost per heading and mode from tools/qa/water/veg_cost.lua runs (docs/dead-air/VEGETATION_GOT.md) |
| `tools/qa/Run-ContentProbe.ps1` | Boots the QA rig once with a console probe appended to user.ltx and prints what the content system said |
| `tools/qa/Run-ReportRepro.ps1` | Reproduce a bug report on the rig from the save the reporter attached |
| `tools/qa/Run-TreeModelQa.ps1` | The check of one tree species on the rig in one command and one run of the game: the cost and the pictures of its models at the working tree's overlay, the last shot with the season pinned to autumn; a second run at a baseline overlay when one is given |
| `tools/qa/Run-WaterQa.ps1` | One water QA pass on the rig: pin a weather, load a save, run a scenario script, collect the frames and the log under a named folder so two passes can be laid side by side |
| `tools/qa/Send-HiddenDesktopKey.ps1` | Presses a key in a program's window on a hidden desktop |
| `tools/qa/Send-HiddenDesktopMouseClick.ps1` | Clicks a point of a program's window on a hidden desktop |
| `tools/qa/Start-ContentAssetMock.ps1` | A stand-in for the assets repository's release downloads |
| `tools/qa/Start-DetachedHiddenDesktopProcess.ps1` | Starts a program on a hidden desktop and comes back at once: a launcher of its own waits for the end of it |
| `tools/qa/Start-HiddenDesktopProcess.ps1` | Starts a program on a hidden desktop, waits for its end and gives its exit code; past the time limit the program is ended |
| `tools/qa/Start-UpdateApiMock.ps1` | Serves a fake GitHub releases API on loopback so the in-game update flow can be exercised without publishing anything |
| `tools/qa/Watch-QaShots.ps1` | Grabs the QA rig's window each time a probe asks for a frame: a log line "[qa] SHOT <name>" becomes <Out>\<name>.png |
| `tools/qa/ai/Invoke-AiRun.ps1` | One stand run of the human NPC AI (docs/dead-air/TEST_RECORD.md, "NPC AI") |
| `tools/qa/ai/Parse-AiLog.py` | Summarise the stand runs of the human NPC AI into the verdict table of docs/dead-air/NPC_AI.md, "Measured results" |
| `tools/qa/ai/Read-AiTrace.py` | Reads the decision traces of the console command ai_trace_all (docs/dead-air/NPC_AI.md, "Console diagnostics") |
| `tools/qa/frame_flips.py` | Mean brightness of every frame of an r__capture folder, and the frames where it jumps |
| `tools/qa/grass_pops.py` | What of the grass steps in or out as one walks: the frames of a still camera while only the point the blades' density and levels of detail are worked out from goes forward (shadow_motion.lua, qa_motion_cmd = "r__dbg_grass_eye") |
| `tools/qa/mods/catalog_qa.py` | The mod catalog's in-game QA (docs/dead-air/MOD_CATALOG.md 15): fixture, mock and checks |
| `tools/qa/module/Run-ModuleInGameQa.ps1` | A built module in the real game: it mounts, its items exist, and every item with a first-person model can be held and every consumable used without the game stopping (MODDING.md, "A module's items") |
| `tools/qa/module/Run-ModuleShots.ps1` | Pictures of a module in the real game, from the QA root Run-ModuleInGameQa.ps1 kept (-Keep): a probe module of its own puts the player at each view and takes a screenshot |
| `tools/qa/motion_flicker.py` | What flashes for a frame while the player walks, from a run of tools/qa/water/shadow_motion.lua |
| `tools/qa/name_report_stack.py` | Names the stack of a crash report from the symbols of the build that crashed |
| `tools/qa/optimization/Run-OptBench.ps1` | One optimization benchmark pass on the rig (docs/dead-air/OPTIMIZATION_PLAN.md) |
| `tools/qa/optimization/Run-Profile.ps1` | Sample the game thread on the rig and write the attribution next to the benchmark results |
| `tools/qa/pieces/break_piece.py` | Damages a level piece on purpose, one way at a time: what the game has to refuse and go on without |
| `tools/qa/pieces/cut_piece.py` | Cuts the visuals inside a box out of a compiled level of the game into a level piece of a test module |
| `tools/qa/render/Run-RenderQa.ps1` | Runs the render QA sweep described in PROJECT_RULES.md section 8.1 |
| `tools/qa/render/dense_scene.py` | A module that stands a field of dense rigid models on a level, for the measurement of what is drawn of them far away (docs/dead-air/CLUSTERS.md "Impostors") |
| `tools/qa/render/gpu_compute.py` | Runs a compute shader of the game on the graphics card without the game |
| `tools/qa/saves/scop_records.py` | What a save group holds, read the way the base game's reader takes it: the ALife object records of a .scop (id, parent, section, name, and for a placeholder its custom data, flags and shapes) and the chunk types of a .scov |
| `tools/qa/shader_options.py` | What the renderer's shaders are compiled with, read from its own sources (src/Layers/Vulkan/Shader): the macros and the quality presets of gvk_shader_options.inl, the arguments of the compiler |
| `tools/qa/sound/Run-SoundQa.ps1` | Loose particle effects with their action lists, the streamer mode and the radio's music of modules, in the real game (MODDING.md "Loose particle overrides", "Streamer mode", "Screens and music") |
| `tools/qa/sound/make_test_sounds.py` | The test signals of the sound engine's offline check (docs/dead-air/SOUND.md), written to src/tests/data/sound |
| `tools/qa/sound/pe_actions.py` | The action lists loose .pe files carry in [actions], summed the way the game's load summary sums them |
| `tools/qa/stack_sample.py` | Sample the main thread's call stack of a running x64 process through dbghelp |
| `tools/qa/stand/Hold-Lock.ps1` | Holds a lock of the stand for a program that is no PowerShell: says "held" when it has it and lets go when its input ends |
| `tools/qa/stand/Invoke-Stand.ps1` | One stand run |
| `tools/qa/stand/Invoke-StandPerf.ps1` | A/B performance batch on the stand |
| `tools/qa/stand/Measure-ForeignGpu.ps1` | GPU load that other programs put on the stand's GPU: what the user runs meanwhile (an editor viewport, a game, a video) adds to a perf run |
| `tools/qa/stand/Measure-Presets.ps1` | The ladder of the quality presets in numbers: a run of the stand for each, the same save and views, and a table of the GPU's time, the frame rate and the video memory (tools\qa\water\preset_view.lua) |
| `tools/qa/stand/Measure-StandThreads.ps1` | Samples the CPU time of the rig's xrEngine.exe once a second until it exits (or -MaxSeconds pass): the whole process and every thread |
| `tools/qa/stand/Measure-StandVram.ps1` | Samples the dedicated and shared GPU memory of the rig's xrEngine.exe every 2 s until it exits (or -MaxSeconds pass) and writes the peaks, the last value and the samples |
| `tools/qa/stand/Show-StandRuns.ps1` | One line per stand run |
| `tools/qa/stand/StandLocks.ps1` | Shared locks of the machine: one ninja build and one stand run at a time |
| `tools/qa/stand/StandRunStats.ps1` | Reads a stand run folder (Invoke-Stand / Invoke-StandPerf) |
| `tools/qa/texture-audit/texture_colour_stats.py` | Per-texture colour statistics for a tree of DDS files (DXT1/3/5, uncompressed). usage: tex_stats.py <root> <out.csv> |
| `tools/qa/trees/tree_model_report.py` | Tables the cost and the pictures of tree_look runs (tools/qa/water/tree_look.lua) |
| `tools/qa/vulkan/Measure-PlayerView.ps1` | The speed gate of the Vulkan-native work (docs/dead-air/vulkan-native/ARCHITECTURE.md, gate 6): the reference save under the player's own settings, the median of the runs |
