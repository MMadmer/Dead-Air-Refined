# dead_air_refined

A Grizzly Editor project: a module for Dead Air Refined. The files are the source of truth -
edit them directly. An editor that has the project open follows every change.

- Project file: `dead_air_refined.grizzly` (id `4b626ba7-7468-4cd4-b17c-a628eef0462c`).
- Module manifest: `mod.ltx` - module `dead_air_refined` (LTX, read by the game).
- No quests, characters, PDA interfaces, scenes or models yet: a file of the kind anywhere is one.

## The files

Every asset is Lua data: `return { ... }` of tables, strings, numbers and booleans, no code.
The first key names the kind and its version (`nq = 2`, `npc = 1`, `pda = 1`, `mesh = 1`); keys the editor
does not know are kept, comments survive every save, things are named by `id`, never by position.
An inventory item - a new one or a change of a game item - is an `.itemasset` (`item = 1`):
`Grizzly-Cmd.exe reference item` lists its keys and the linked game's catalog of item keys.
A file says its own thing: who sells an item, who carries it and what makes it are a `.tradeasset`,
a `.lootasset` and a `.recipeasset`, never keys of the item (`reference trader`, `loot`, `recipes`).
Game-format textures, sounds and models under `gamedata\` ship as they are, an asset beside each (`asset.import`).

`mod.ltx` is LTX, not Lua: `Grizzly-Cmd.exe reference manifest` lists every section and key. A module
states its games: `[module] target = default`, `mode = <id>, <id>` (`plain`: the ordinary game) or `mode = *`.
A name the whole game shares (a new section, string, dialog, file...) has the module's id as a word: `od_rifle`.

A level of the game is worked on as a scene over it (`base = "<level>"`: the files hold only what the
module adds): `Grizzly-Cmd.exe help level-design` is the guide, `run asset.find kind=level` lists levels.

## Commands

`Grizzly-Cmd.exe` is in the editor's folder (or on PATH); run it in this folder:

- `Grizzly-Cmd.exe check [path]` - every problem with file, line and column; exit code 1 on an error.
- `Grizzly-Cmd.exe reference <kind>` - the format of a kind (`manifest`, `quest`, `pda`, ...) and
  what the linked game adds.
- `Grizzly-Cmd.exe build` - the module into the game, as the editor's Build button does.

MCP (the editor's control endpoint) is for what files cannot do: the window and the 3D scene.

## Building a place in a level

A scene is `<name>.scene` and a folder of Lua files (`objects.lua`, `terrain.lua`, ...); with
`base = "<level>"` it lies over a level of the game and holds what the module adds. A spawn point takes any
section - the module's characters and items are `<module>_<id>`. Models, textures and sounds are `.meshasset`,
`.texasset` and `.sndasset` beside their sources (`source = "game:<model>.ogf"` dresses a model of the game). Never
write a coordinate from memory: `shot.map` (a map from above), `scene.query` (the ground, heights, rays,
fit), `scene.align` (onto the ground), `scene.audit` (what floats, overlaps or will not ship),
`level.build`. `Grizzly-Cmd.exe help level-design` is the guide in short.

The editor wrote this page once. Edit or delete it freely: it is not written again.
