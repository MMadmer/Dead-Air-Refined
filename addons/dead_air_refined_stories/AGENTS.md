# Living Zone

A Grizzly Editor project: a module for Dead Air Refined. The files are the source of truth -
edit them directly. An editor that has the project open follows every change.

- Project file: `dead_air_refined_stories.grizzly` (id `e5d16539-9199-4335-b10a-de9d733c8c0d`).
- Module manifest: `mod.ltx` - module `dead_air_refined_stories` (LTX, read by the game).
- Stories: 359 `.storyasset` files, one story each (`Grizzly-Cmd.exe reference story`; the format is told in full by
  `docs/dead-air/STORIES.md` of the game).

## The stories

- `situations/` - one file for each situation the game itself has (`edit = "<its name>"`): the words of the original
  and what others answer to them. Without the file the situation goes on with the words of the original alone.
- `stories/zone/` - what has happened to a place, a faction or a person of the Zone, told by who knows of it.
- `stories/calls/` - somebody asks for something; whoever comes, the player included, is answered.
- `stories/talk/`, `stories/quarrels/` - short talks that nothing has caused.
- `stories/deals/` - trade between people: debts, cheats, a price that was wrong.
- `stories/roads/` - what happens on the way: a lost road, a companion, a night far from home.
- `stories/long/` - stories that go on for days and weeks between the same people.
- `stories/player/` - what is written to the player himself.

A line with `voices` is said differently by different people: by faction, rank, character and by what the speaker is to the
other. The first voice whose conditions fit speaks, the plain `rus`/`eng` of the line is for everybody else. A line without
voices belongs to one certain person of the cast.

What people say to the player face to face is `gamedata/configs/text/<rus|eng>/dead_air_refined_stories_voices.xml`: the
id of a line of the game with the faction (`..._bandit`) or with the faction and the manner of the man
(`..._bandit_friend`: friend, cold, novice, veteran, timid, greedy, sullen, talker), `_2`, `_3` for more wordings. A line that is not there
is said in the words of the game.

How often they are told is `patch/dead_air_refined_stories.ltxp`: the time between two stories that nothing has caused,
the number of long ones and of talks that go on at once. The base game keeps to one or two stories a day.

A story that nothing has caused, and every long one, is told once in a playthrough; what answers something that has
happened may come again (`rest` in the file says otherwise). Anybody of a cast may die between two lines: a story of
more than a day has `dead` and `silence` for whoever is left. Whatever is written has to change something: `does`,
`stirs`, `tells` or a call.

The module has no `mode` in `mod.ltx`, so its stories and its pace are for the ordinary game alone. It may be switched
on and off in the middle of a playthrough; the change takes effect at the next start of the game.

The editor opens a story as a graph: a card for the beginning and one for every line, the ways of a choice under each
other, a form for the chosen card. It is a second view of the text, not a file of its own: Split and Edit show the same
story as text.

A save knows a story by the name of its file, whatever the folder: a renamed file is a new story, and one that goes on
under the old name ends (`id = "<the old name>"` in the file keeps it). Both languages stand in the file, Russian and English; English has no letters beyond ASCII.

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
`.texasset` and `.sndasset` beside their sources (`source = "game:<model>.ogf"` dresses a model of the game);
a sound event (`.sndevent`: loops and moments, `reference 'sound event'`) names sounds and has no source. Never
write a coordinate from memory: `shot.map` (a map from above), `scene.query` (the ground, heights, rays,
fit), `scene.align` (onto the ground), `scene.audit` (what floats, overlaps or will not ship),
`level.build`. `Grizzly-Cmd.exe help level-design` is the guide in short.

The editor wrote this page once. Edit or delete it freely: it is not written again.
