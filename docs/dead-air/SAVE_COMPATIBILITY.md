# Dead Air: Refined save compatibility

## Compatibility contract

Dead Air: Refined keeps the original Dead Air 0.98b save formats intact. New
state is stored only in one optional companion container:

| File | Contract |
| --- | --- |
| `.scop` | Original ALife payload. Its serialized fields and ordering remain unchanged. |
| `.scoc` | Existing optional Lua/custom payload. Its format remains controlled by the original Lua API. |
| `.scov` | Refined's only persistent extension container for all current and future native mechanics. |
| `.scop.txn` | Temporary durable transaction marker. It contains no gameplay state and is removed after commit or recovery. |

An original 0.98b save without `.scov` loads with empty Refined extension
state. Original 0.98b ignores `.scov`, so a Refined save remains loadable there.
Loading and saving that `.scop`/`.scoc` pair in the original game does not
invalidate either original file; Refined treats a now-mismatched sidecar as
stale instead of changing the original payloads.

The registries of `.scop` keep their layout and hold no more than the world does.
An object that leaves the simulation takes its infos and its relations with it,
others' feelings about its id included, because the id is given out again. A load
drops what an older save still keeps about ids that no object has, the marks on
the maps over them included. The actor's log keeps its newest 1,000 entries, at a
load and while the game runs. A task given again under its id leaves a finished
one behind every time; a load keeps the last of them. The console command
`dar_story_state` writes to the log how much every registry holds and what it
takes in a save.

Small animals and the round of a mutant's day (MODDING.md) keep nothing: the flocks follow from the night, the place and
the bodies, whose time of death `.scop` has always held, and the round from the hour and the home.

## Frozen container format

All scalar values are explicitly encoded in little-endian order. Container
version 3 is the permanent directory format. Future project versions must not
change the container header version, header layout, entry size, flag meanings,
alignment, or checksum rules. Extensibility is provided exclusively by chunks.

The first 48 bytes remain compatible with the earlier Refined v1 and v2
containers:

| Offset | Type | Field |
| ---: | --- | --- |
| 0 | `u32` | magic `SOV1` |
| 4 | `u32` | container version |
| 8 | `u64` | transaction save ID |
| 16 | `u32` | uncompressed `.scop` source size |
| 20 | `u32` | compressed `.scop` payload size |
| 24 | `u64` | complete `.scop` file size |
| 32 | `u32` | complete `.scop` CRC-32 |
| 36 | `u64` | complete `.scoc` file size, or zero |
| 44 | `u32` | complete `.scoc` CRC-32, or zero |

Version 3 extends the header to 88 bytes:

| Offset | Type | Field |
| ---: | --- | --- |
| 48 | `u32` | header size, currently 88 |
| 52 | `u32` | bit 0: `.scoc` is present; all other bits are reserved |
| 56 | `u32` | chunk count |
| 60 | `u32` | directory entry size, permanently 32 |
| 64 | `u64` | directory offset, currently 88 |
| 72 | `u64` | complete container size |
| 80 | `u32` | directory CRC-32 |
| 84 | `u32` | header CRC-32 with this field cleared |

Each 32-byte directory entry contains:

| Offset | Type | Field |
| ---: | --- | --- |
| 0 | `u32` | globally unique chunk type |
| 4 | `u16` | chunk schema version |
| 6 | `u16` | chunk flags |
| 8 | `u64` | payload offset |
| 16 | `u64` | payload size |
| 24 | `u32` | payload CRC-32 |
| 28 | `u32` | reserved, must be zero |

Payloads are aligned to eight bytes. The hard limits are 64 MiB per container,
16 MiB per chunk, 1,024 chunks, and 65,535 object records in each current
gameplay chunk. Directory entries must have unique types and non-overlapping
ranges.

Version 1 is accepted as the original 48-byte header-only container. Version 2
is accepted and migrated as the earlier fixed helmet-filter payload. Both are
written back as version 3 on the next successful Refined save.

## Chunk evolution rules

Chunk IDs are registered centrally in `save_extension_chunk_ids.h` and must
never be reused. A new mechanic gets a new chunk in `.scov`, never another save
file. A changed record contract gets a higher chunk version. It must not mutate
an older version in place.

An older Refined build:

- applies only the chunk versions and flags it understands;
- keeps unknown chunk types byte-for-byte;
- keeps known chunks with a newer version or nonzero flags byte-for-byte;
- never replaces a loaded chunk with a lower version;
- rejects duplicate mutations for the same chunk type before changing the
  background snapshot.

The container header flags and reserved fields therefore stay frozen. Future
metadata belongs in a new chunk, including metadata that affects several other
chunks.

## Registered gameplay chunks

Every record stream begins with a little-endian `u32` count. Object-bound
records use both the ALife object ID and a section-name CRC-32 so that an ID
reused for another section cannot receive stale state. Permanent ALife
unregistration clears every object-bound staged and runtime record before the
ID can be reused; ordinary online/offline transitions keep the record alive.

| ID | Version | Payload |
| --- | ---: | --- |
| `ADR1` | 1 | Actor adrenaline: `u16 objectId`, `u16 reserved`, `u32 sectionCRC`, `f32 remainingSeconds`. |
| `HFT1` | 1 | Helmet filter: `u16 objectId`, `u16 elapsed`, `u32 sectionCRC`. |
| `AFO1` | 1 | Artefact overrides: `u16 objectId`, `u16 reserved`, `u32 sectionCRC`, `u32 changedMask`, then 16 `f32` values. |
| `WEX1` | 1 | Weapon extensions: `u16 objectId`, `u16 reserved`, `u32 sectionCRC`, `u32 extendedConditionMask`. |
| `WFL1` | 1 | Weapon fault accumulators: `u16 objectId`, `u16 reserved`, `u32 sectionCRC`, `u16 fouling`, `u16 stress`, `u16 wear`, `u16 foulingStage`. |
| `SEA1` | 1 | One finite `f32` environment season value; no record count. |
| `0x584DFF01` | 1 | NQ quest-graph runtime state: opaque marshal blob owned by `xms_nq` (`xms.save_data("xms.nq", ...)`); no record count. Core pseudo-namespace `0xFF01` on the XMS per-module data channel `0x584D0000\|ns`; the range `0xFF00`–`0xFFFF` is reserved for engine-owned blobs and is never allocated to a module. |
| `0x584DFF02` | 1 | The world a new game was composed with (`XmsWorld`, MODDING.md "World rules"): `u8 version`, the rule sets of the modules, the run-time overrides, the area, the locks, the Player Start. Absent when no module declared a world. |
| `0x584DFF03` | 1 | Run-time vars of a module PDA layout (`XmsPda`, MODDING.md "PDA layouts"): `u8 version`, `u32 count`, `count` pairs of zero-terminated name and value (cp1251). Absent when no script set a var. |
| `AIK1` | 1 | NPC beliefs (`NPC_AI.md` "Knowledge"), 32-byte records: `u16 npcId`, `u16 targetId`, `u32 npcSectionCRC`, `f32 x, y, z`, `f32 err`, `u32 ageMs`, `u8 source`, `u8 confidence` (0..255), `u16 flags` (bit 0 enemy, bit 1 own sighting). Absent when no online stalker holds a belief. |
| `AIT1` | 1 | NPC radio traits (`NPC_AI.md` "Communication"): `u16 npcId`, `u32 npcSectionCRC`, `u8 flags` (bit 0 rolled, bit 1 carries a radio), sorted by id. |
| `AIS1` | 1 | What people remember of the player's manner (`NPC_AI.md` "People and the player's weapon"), 12-byte records: `u16 npcId`, `u32 npcSectionCRC`, `u8 level` (1 warned, 2 worse), `u8 flags` (bit 0 warned, bit 1 fought), `u32 secondsLeft` of game time, sorted by id. Absent when nobody remembers anything. |
| `IDS1` | 1 | The object ids that were given back last and are free, no more than 4,096, `u16` each, in the order they were given back. After a load every other free id is handed out before them, so an id does not become somebody else's while something may still name its old owner. Absent when none was given back. |
| `REL1` | 1 | The communities by name, in the order the base records count them: a `u32` count, then for each a `u8` length and the letters. Then what the game has changed of their relations with each other: a `u32` count, then two `u16` places in that list and an `s32`. A load puts the goodwill of a community where it stands now; one that is absent keeps its place behind the list until it is back. |
| `LFZ1` | 2 | The life of the world (`xrLife`), the Zone: the clock and its speed, the start of the game, the seed, the options a save keeps, the regions, the relations of the communities and what of each the game is still to be given (version 2). Little-endian, a `u32` version, a `u32` count before every table; every community, region, terrain, level and row of the data by its name, once, in a table of strings, so a save lives through other data. The three chunks of the life are read as a whole or not at all: when one of them is absent, damaged or lost, the life is derived from the objects, their squads and terrains, with a seed taken from the save. |
| `LFW1` | 2 | The life of the world, everybody in it: persons, companies, places, packs of beasts, goods, bookings and hazards, the facts not yet entered and the intents not yet carried out. Since version 2 an intent about a purse, a rank or a relation holds what it changes by; in version 1 it held the figure itself and is carried out so. An object is meant by its id and its section, so a record whose id is another object's now is dropped. What belongs to rows nobody brings any more (a module that is gone) sleeps by its names, 512 records at most, and wakes with them. |
| `LFJ1` | 2 | The life of the world, its journal: the entries and the names they speak of. The three chunks share one version, and version 1 is read. |
| `XMK1` | 1 | The absent modules this save keeps content of (below, "What a module brings"): `u32 count`, then per module `stringZ id`, `stringZ version`, `u16 ns`, `u32 spawnBase`, `u32 spawnSize`. Absent when no module is kept. |
| `0x584F0000\|ns` | 1 | A module's ALife objects: `u32 count`, `stringZ module id`, `stringZ module version`, then `count` records `u16 objectId`, `u16 parentId` (`0xFFFF` none), `u8 flags` (bit 0: owned by declaration), `stringZ section`, `u64 classId` (the section's `class` the record was written by), `stringZ parentSection` (empty without a parent), `u32 size`, then `size` bytes: `u16 spawnSize`, the spawn packet, `u16 updateSize`, the update packet - exactly what the object registry writes into `.scop` for an object. Parents come before their children. Absent when the module has no object. |
| `0x58450000\|ns` | 1 | What the game's own objects carry of a module's data: `u32 count`, `stringZ module id`, `stringZ module version`, then records `u16 objectId`, `u32 sectionCRC`, `u8 kind` and the kind's fields: 1 loaded ammo type and 2 grenade type (`u8 value`, `u8 written`), 3 a shotgun's cartridges (`u32 writtenCRC`, `u8 n`, `n` × (`u8 place`, `u8 value`)), 4 an installed upgrade (`u32 writtenCRC`, `u8 place`, `stringZ upgrade`), 5 the actor's model (`stringZ worn`, `stringZ written`), 6 a quest task of the module in the actor's task registry (`u16 registryKey`, `u16 place`, `u32 size`, then the task as the registry writes it: id and `CGameTask`). `written` is the value `.scop` was given, `writtenCRC` the CRC-32 of the list as `.scop` holds it - the game's own entries, the module entries left out or set to the first type. A kind this build does not know ends the reading of the chunk. Absent when nothing names the module's data. |
| `0x56580000\|n` | 1 | What the running game dug and built of one level's voxel terrain (`VOXEL_TERRAIN.md`, "Saves"), a chunk a level: `stringZ level name`, then the bytes of `vox_save_edits`; `n` counts the levels in the order they were first changed in. A level's chunk is replaced while that level is played and kept as it is meanwhile. Over 16 MiB the save keeps the level's last chunk that fitted, with a line in the log. Absent for a level nobody changed. |
| `0x57470000\|n` | 1 | The wetness of one level's ground (`WEATHER.md`, "The ground"), a chunk a level: `stringZ level name`, `u64 gameTimeMs`, `f32 x, z` of the grid's corner and `f32 cell` in metres, `u16 width, depth`, `f32 x, z` of the clouds' drift, `u8 look`, `u32 size`, then `size` bytes of LZO1X: the film of every cell, the soak, the pool, each byte less the one before it in its row. `size` 0 is a dry level. A level's chunk is replaced while that level is played and kept with its time meanwhile. A damaged chunk is passed over with a line in the log; without one the ground begins as the weather implies. |
| `0x584DFF04` | 1 | The radios' state (`xms_radio.script`, `xms.save_data("xms.radio", ...)`): an opaque blob on the per-module data channel under the core pseudo-namespace `0xFF04`, kept like the quest runtime's. |
| `0x4F430000\|c` | 1 | The state of component `c` of the game's objects (below, "Components"): `u32 count`, then `count` records `u16 objectId`, `u32 sectionCRC`, `u16 version`, `u32 size` and `size` bytes, sorted by id. Absent when no object has one. |

The XMS module set manifest (`XMS1`) and the per-module data (`0x584D0000|ns`)
and spawn-ledger (`0x584C0000|ns`) chunk families are described in
`XMS_ARCHITECTURE.md`; a core blob such as `0x584DFF01` follows the module blob
rules (opaque payload, version 1, erased when the owner stores an empty blob).
The seven families `0x584D`, `0x584C`, `0x584F`, `0x5845`, `0x5658`, `0x5747` and `0x4F43` are ranges by the
high word: no fixed chunk id is registered inside them (`save_extension_chunk_ids.h`
proves it at compile time).

## Components

State of an object the base game's record has no place for is a component (`save_components.h`): an id and a version
in the list there, and a `State` of the object that writes and reads it. A new kind of state is a new component, never
another chunk of its own. The object attaches the state when it spawns and detaches it when it leaves the level;
meanwhile a save asks the state itself, afterwards the record waits for the object. Rules:

- a component's id is never reused; a change of what its record holds is a new version of the component, and `load_state`
  reads every version up to its own;
- a record of a later version, and the chunk of a component this build does not know, are kept and written back as they
  are;
- a record belongs to an object id and the CRC-32 of its section, and goes with the object when it is unregistered;
- a state that writes nothing leaves no record;
- `.scop` holds a whole record of the same object for the base game, which knows nothing of the component.



| `c` | Component | Version | Bytes |
| ---: | --- | ---: | --- |
| 1 | Vehicle | 1 | `f32` fuel, litres in the tank, of a car or of any object with a chassis that has an engine. Without a record the tank is full. |
| 2 | Shown bones | 1 | 3 x `u64`: which of the bones 64-255 the model shows; the first 64 are in the base game's record. Only an object whose skeleton is longer than 64 bones has one; without it such a bone is shown as its nearest parent among the first 64 is. |
| 3 | Seats | 1 | `u16` count, then as many pairs of `u16` seat and `u16` id of who sits in it, or sat in it as he left the level and has not been back since. Every object with seats has one; nobody sits: a count of 0. The base game's record of the player names the car he is in; which seat of it is his, this record says, and without it he is in the first one, the driver's before the others. |
| 4 | Torn | 1 | `f32` how strong the creature is that it was (`gore_strength` of its section), read for a piece alone, then `u16` count and as many `u16`: the first bones of what has come off, in the high byte the number of the finger from 1 when several are on that bone and one has gone; a piece names its own first bone before them, for the body it came off is gone from it. Only a body that has lost something has one. Without it the body falls apart as the base game's record of its bones says, uncut. |
| 5 | Lessons | 1 | `u16` count, then as many lessons (`ui_lessons.xml`) this playthrough has shown: `s16` how often, -1 when it is over for good, `u16` length and the letters of its id. Only the player has one, and only after the first of them. Without it every lesson is new. |
| 6 | Named boosters | 1 | `u16` count, then for each `f32` seconds left, `f32` seconds given, `u16` length and the letters of its name. Only the player has one, and only while a booster works. What a booster gives is read from `mod.ltx` anew; without the module it is over. |
| 7 | Quick slots | 1 | `u8` count, then for as many quick slots from the fifth on `u8` length and the letters of the section that lies in it, no letters when it is empty. Only the player has one, and only when they hold something else than they begin a playthrough with; it stays while the module that asks for the slots (`[quick_slots]`) is away. Without it they hold what `quick_item_5` to `quick_item_10` of his section name. The first four are in the base game's record. |
| 8 | Scope | 1 | `u8`: which scope of `scopes_sect` is on the weapon, counted from 0; the base game's record says only that one is. Only a weapon with another than the first has one. Without it, and where the list has become shorter than that, it is the first. |
| 9 | Uses | 1 | `u8`: how many uses an eatable has left. Only one that has been used has one; the base game's record of the object holds the same number, and its entity has no field for it. Without it, and where `max_uses` has become less than that, the base game's record says it, and without that the eatable is unused. |
| 10 | Fire mode | 1 | `u8`: which of `fire_modes` the weapon is set to, counted from 0. Only a weapon set to another than the last has one. Without it, and where the list has become shorter than that, the base game's record says it, and without that it is the last. |
| 11 | Second magazine | 1 | `u8`: of which kind, by its place in the list of the launcher's or of the weapon's own ammunition, `u16`: how many rounds are in the magazine a weapon with a launcher does not fire from as it is now. Only one that is not empty, or waits for another kind than the first, has one. Without it the base game's record says how many there are, and they are of the kind `a_elapsed_grenades` of its entity names, or of the first when the launcher is in the hands. |

## What a module brings

A module's content never enters the base game's save format. `.scop` always
describes a world the base game can load; everything of a module lives in `.scov`
and is laid over that world when Refined loads the save. A save can therefore go
to the base Dead Air and back, or through a time with the module switched off or
removed, and the module's content is no problem for the game that lacks it and
not lost for the game that has it. Without modules nothing of this exists: a game
with no module enabled, and a save that holds nothing of a module, are written
byte for byte as before - no placeholder, no anchor, no new chunk.

**Which objects are a module's.** An ALife object belongs to a module, in this
order of rules: its section was made by a module (the system config notes the
layer that creates each section; a section of the game a module only changed or
merged into stays the game's) - or the module changed the `class` of a section of
the game, so the object is written by a class only the module explains; a module's
spawn layer added it (its spawn id lies in the module's range); it stands in the
world on a level a module added; a module declared it its own at run time
(`xms.own_object`). Whatever is inside such an object, at any depth, is that
module's too, whatever its own section (a stock medkit in a module character's
pockets), and a squad and its members are one: the squad's own rule, else its
first member's that has one, decides for all of them - the base game's
`register_member` takes any id of its roster for a monster. The actor is never a
module's. A section a module brings by replacing a whole stock config file through
its `gamedata` mirror is read as the game's (the reader sees the stock path); a
module brings sections through `configs\xms\*.ltx`, `.ltxp`, items and characters.

**Where they are written.** Each such object is written into its module's chunk
`0x584F0000|ns`, the record the registry would have written into `.scop`, and the
object scheduler writes in its place, under the same id, a placeholder: a
`space_restrictor` of the base game with no shape, the "none" restrictor kind, no
spawn id, no client data, `flSwitchOnline`, `flVisibleForMap` and `flInteractive`
cleared and `flCanSave` set, standing at the object's game vertex when that is a
vertex of the base graph (else at the actor's), on that vertex's own level vertex,
named `xms_ph_<lineage>_<id>` and with `[xms_placeholder] module = <id>` as its
custom data. A module's object is asked for on the game thread, within the frame of the
save, after the threads have written the game's own; its placeholder is one more packet
of it. A placeholder is no content: it gives the id a holder, nothing else.

What the base game's reader does with a placeholder was checked in the readers this
tree keeps of it: `CALifeObjectRegistry::get_object` creates it from a section the
game has; `CSE_ALifeSpaceRestrictor::STATE_Read` reads zero shapes; the object is
registered on a vertex of its own graph; `try_switch_online` keeps it offline
because `flSwitchOnline` is clear (a space restrictor never switches offline by
itself, so this flag is what keeps it out of the level); `se_zones.se_restrictor`
(all three script layers the game ships) looks for a story id in its custom data
and for a teleport by its name, and finds neither; no stock script walks space
restrictors by section. The base game keeps it, saves it back and never gives its
id to anything else.

**The lineage.** The placeholders carry the transaction id of the save whose
`.scov` holds the module content (`SOV1` offset 8). When that save holds module
state but no placeholder - a quest blob, a ledger, what the game's objects carry of
a module's data - one more placeholder carries it, the anchor (`anchor = true`, under
an id no record of the save has). The base game carries both forward untouched under
any save name. **The one exception to the stale rule:** when Refined loads a `.scop`
whose own `.scov` is missing, stale, or holds no module chunk at all, and a record of
the `.scop` is a placeholder, it takes the module chunks - `XMS1`, `XMK1` and the
families `0x584D`, `0x584C`, `0x584F`, `0x5845` - from the `.scov` whose transaction id
is that lineage: the stale sidecar of the same name first, then the other `.scov` files
of the save folder, newest first, by their first 16 bytes alone (hundreds of saves cost
hundreds of 16-byte reads, and only on this path). The gameplay chunks bound to the
game's own objects (`WEX1`, `AFO1`, ...) stay under the stale rule. The search says
where it found the content, or, when it finds none, that the module content of the
save could not be found and where it looked; the placeholders are then removed and
the game goes on.

**The load.** After the `.scop` objects are read and before they are registered, every
placeholder of a present module is replaced by the object its record holds; a record
comes back only when its placeholder is in the world (the id is intact by construction),
its section is there with a `class`, that class is the one the record was written by
(never another class's reader), its owner is there with the section recorded for it, and
the model it wears is in the game (an older build of the module may have named one the
module no longer ships: the object would stop the level when it came online); otherwise it
is dropped with one line saying why (`its section is gone from the module`,
`its section's class is not the one it was written for`, `its owner is gone`,
`its owner is no longer what it was`, `its placeholder is not in the save any more`,
`its model [<name>] is not in the game`).
A dropped object drops what was inside it. An older save holds a present module's objects in
the `.scop` itself; one of them that wears a model the game lacks goes the same way, with
what it holds. A placeholder of a present module without a record, and the anchor, are removed. What the game's objects carry of a module's data
comes back where the `.scop` field still holds what Refined wrote there (same id, same
section CRC, the `written` value or CRC unchanged); otherwise the record is dropped with
its line - so a weapon the base game reloaded keeps the ammo it was given there.

**A class a module changes, on a save made without the module.** A world save made while
no module changed the class of a section holds that section's objects written by the
class the game gives it, and `.scop` keeps them so: nothing of the module enters it. Loaded
with a module that gives the section another class (a bolt-action rifle made a
single-loading shotgun class, `WP_SVD` -> `WP_ASHTG`), the object is read by its section's
class now. Where that class reads the record's update as written (the layouts agree:
`WP_SVD` -> `WP_LR300`), nothing changes; where it would read past the record's end (a
shotgun's cartridge list after a rifle's record), the object is made again from its spawn
data alone - its place, owner, condition and upgrades, a weapon's ammo, addons and state,
the `STATE` the classes of a kind share - its live state (a physics pose, a weapon's zoom
and fire mode, a shotgun's cartridge list) at its class's defaults, with one line naming
the object, both classes and the module (`! Saved object [id] of [section]: its saved state
is not its class's (...); it is made from its spawn data`). An object whose spawn data its
class cannot read either is left out of the world with its line. What a reader asks for past
the end of a record comes as zeros, the record stands at its end from there on (a reader
that looks for an optional tail finds none) and says that it was not whole
(`NET_Packet::r_good`). A record that is damaged - no spawn packet at all, or an update that is
none - goes the same two ways. An object whose number is none or is another's of the same file,
and one of a class the world keeps no objects of, is left out with its line. Every rule holds for a section whose class a mod's own config changed too; the
line then names no module. From then on the object is the module's (above): the next save
writes it into the module's chunk of `.scov` and a placeholder into `.scop`, and it comes
back from there with the module's class. QA: `tools/qa/water/class_change_save.lua`.

**What the game's own objects carry of a module's data** follows `WEX1`: the `.scop`
record keeps what the base game understands, the module's `0x5845|ns` the rest. A loaded
ammo type or a grenade type that indexes past the list the base game gives the weapon's
section (a module made `ammo_class` longer) is written as the first type, and so are such
cartridges in a shotgun's tube; an upgrade whose section a module made is left out of the
item's list. The list lengths before the modules are taken from the system config before
the module stage, and the module that made the list longer is the one whose stage did. The
actor wearing a module's mesh (a module outfit) is written with the model its own section
names. The quest runtime's tasks of a present module (`nq.<module>.<quest>.<task>` in the
actor's task registry, `REGISTRY_CHUNK_DATA`) are left out of the registry `.scop` gets and come
back once the registries are read; the active task id stays as it is (the base game finds no
such task and shows none active).

**A module that is absent** - switched off (`xms_disable`, `modules\disabled.ltx`) or
removed from the disk, the same case - is kept. The save loads without an error; its
objects are not in the world (one line per module with the count), every other module's
are; its placeholders stay in the world as the base game's would and hold its ids. Its
chunks - objects, state records, spawn ledger, per-module data - stay in `.scov` byte for
byte through every save made without it, `XMK1` names it, and its placeholders are written
with each new save's lineage. When it is there again each record comes back under the
rules above, and the kept ledger keeps the composer from placing its spawn objects twice.
`xms_forget <module id>` drops what the game in progress keeps of an absent module (its
placeholders are released, its chunks leave the save's state, and `xms_saves.forget(<id>)`
and every `xms.on_forget` handler run for the scripts' part); `xms_list` lists what is kept for which absent module. An older
save that still holds an absent module's spawn-layer objects in `.scop` has them taken
into the module's kept chunk at the load, a placeholder under each id, instead of
releasing them.

**Scripts.** `xms.object_owner(id)` names the module an ALife object belongs to by the
rules above, nil for the game's own - during a save's capture, during a load (a placeholder
answers its module from the moment it is read, an absent module's for as long as it stands;
a module's objects are back in the registry before any object registers, and until the squads
register their members a member's squad is what the squads' rosters say);
`xms.section_owner(section [, file])` names the module that made a section of the system
config or, with `file` (a path under `configs`), of a config read by name through a `#file`
patch - nil for the game's own and for a section a module only changed;
`xms.own_object(id, module)` declares an object a module's, and the declaration is saved
with the object; `xms.module_present(id)` is true while the module is enabled and loaded;
`xms.kept_modules()` lists the absent modules this game keeps content of; `xms.on_forget(fn)`
and `xms.forgotten()` tell what `xms_forget` dropped. What the stock scripts serialize
about a module's objects and the quest runtime's handling of an absent module's quests are
`SAVE_SCRIPTS.md`.

**Limits, said once in the log when hit.** A player who saved standing on a level a module
added has a save that loads only where that module is (`the player stands on a level a
module added`, at each such save). A module that modifies or removes the game's own objects in
place (a spawn layer's `modify` and `remove`, said per module when the spawn layers are composed;
a script changing a stock NPC's profile) changes records of `.scop`: those changes are the
module's state the base game sees. A module's own mode or world rules make a game of their own,
which the base game never starts (said at the game's first save). A squad of the game a module's NPC joined
leaves `.scop` with it, its own members too (a squad and its members are one; the base game
reads a roster it cannot narrow). The engine does not take out of `.scop` a stock record that
names a module's object in the engine's own fields beyond those - a restriction by a module
restrictor, a car of a module the actor sits in - nor the scope index and grenade mode in a
weapon's client data; what the stock scripts write is `SAVE_SCRIPTS.md`'s. One module's
objects in one save fit one chunk: 65,535 records and 16 MiB; over that the save stops and
the previous group stays.

What stands in for the base game in the proof (`tools\qa\saves\Run-ModuleSavesQa.ps1`,
the check `module_saves`): the check needs no installation of the original game, so the reading of a
`.scop` is `scop_records.py` (the records as the base reader takes them) and Refined with
`-no_xms`, and the saving of a world is that world saved by Refined with `-no_xms` and the
`.scop` copied under another name without its `.scov`. The original itself answers what a
stand-in cannot: an unchanged installation of 0.98b, whose archives are those of
`packaging/dead-air-x64/content/game-files.txt`, with a folder of application data of its own.
It loads a save of Refined there and saves it again, and Refined loads that. This is done by
hand, beside the check and never on the saves somebody plays.

The AFO1 values are weight, health, radiation, satiety, power, bleeding,
additional carry weight, and the nine original hit-immunity classes. WEX1
stores the post-0.98b chamber-cycle and detached-magazine state bits. Its reader
also accepts fire-mode and addon-mount bits duplicated by earlier Refined WEX1
writers, then migrates them back to their original 0.98b field without erasing
an authoritative legacy value. The weapon field written to `.scop` always keeps
all original 0.98b bits and excludes only the two sidecar-owned bits. That exclusion covers
the update stream as well as the spawn record: `UPDATE_Write` masks the same two bits, and
the client keeps its own copy of them across an update packet, so neither reaches a `.scop`
where the original game would list them as the placeholder faults 26 and 27.

WFL1 stores the fault rework's accumulators: rounds since the last cleaning, shots fired with
a breakable deformation, the progress to the next deformation as a 16-bit fraction, and the
number of dirty faults produced in the current cleaning cycle. A record is written only when
one of them is non-zero. The original 0.98b ignores the chunk and plays on with the fault
mask alone; an older Refined build keeps it byte-for-byte and the counters simply freeze
until the save is next written by a build that knows them; a save without the chunk starts
every counter at zero, and a weapon that already carries dirty faults is treated as one
cleaning cycle in. Records are bound to the ALife id and the section CRC like WEX1, and a
weapon that goes offline keeps its counters in the same id-keyed store the chunk is loaded
into, so an id that is unregistered for good is forgotten with the object.

AIK1 holds what each online human stalker believes about other creatures: at most 16 records
per NPC, only beliefs younger than their forget time, the age measured at capture. On load the
records are staged before the ALife load and applied when the NPC spawns with the same id and
section CRC, as source `restored` (a remembered, reported-only kind that can steer movement and
search but never a shot) with the saved error grown by its age; records nobody claims within
`[ai_errors] restore_grace_s` (10 s) of play are dropped, and a target resolves by id at first
use. A record naming no source or one beyond `restored` (19), an unknown flag bit, a
non-finite or out-of-range position or error, or a duplicated NPC and target pair (every copy)
is ignored, with one log line for the chunk. A save without the chunk loads with empty beliefs: the stock memory
pool of `.scop` gives no stalker a belief.

AIT1 keeps each NPC's radio trait (rolled once per NPC lifetime) stable across loads and offline
periods, so a successor never inherits a dead leader's radio: the table holds every NPC rolled this session or restored, online or offline.
Capture drops a record whose ALife object is gone or whose section CRC changed; staging validates
size, flags and ids and drops every copy of a duplicated id; the table is cleared on a new game and
on load before the chunk is staged. A save without the chunk makes every NPC roll once at its next
online spawn and keep the result. The original 0.98b ignores both chunks, an older Refined build
keeps them byte-for-byte, and `.scop` / `.scoc` are unchanged: the memory managers keep their
layout and simply hold estimates for stalkers.

AIS1 keeps for how much longer an NPC remembers that the player held a weapon on him. The time is what is left, not a
moment of the clock, and runs on from the clock of the loaded game. Staging validates the size, the level, the flags and
the time, and drops every copy of a doubled id; a record whose NPC has another section by now is dropped when it is asked
for, one whose object is unregistered goes with the object, and the table is cleared on a new game and before the chunk is
staged. A save without the chunk is one in which nobody remembers anything. Ladders and fights by them are not kept, and
`.scop` / `.scoc` are unchanged.

A bad container header, directory, binding, or payload CRC is never interpreted
speculatively. A bad payload CRC drops only that chunk. Within a structurally
valid current chunk, a semantically invalid or duplicate object record is
ignored without discarding other valid records. Non-finite floating-point
values are never applied. Unknown AFO1 mask bits are ignored by version 1.

What a chunk of a module says is checked before it is used. An object record
is read back only when it is what the game writes for an object: two packets,
each inside the record and opened by its id, the first naming the record's own
section; anything else is dropped with its line, `its record is malformed`. A
spawn range a save names for an absent module tells that module's objects from
the game's only when it lies in the ids modules are given and crosses no other
module's range; another range is ignored with one line. A length inside a
module's own data that is no whole number from zero up ends the read of that
value. A kept task record is read the way `.scoc` reads the task registry: a
save made by a stranger is trusted no further than the original game trusts one.

## Capture and commit

A save is one moment of the world. It is taken at the start of a frame, whole, and no frame passes between two of its
parts. The online objects bring their server objects up to date: with what the creatures said in their last run and the
states of all objects (`CLevel::StatesToServer`: places, health, the rounds of a box), which go once a second otherwise,
and with what a save keeps of them (`CLevel::ClientSave`). An entity whose object is still to be made is written as it
is. Then the scripts answer for `.scoc`, the objects of the simulation and its registries are written, and the
extension's records are collected. What asks for a save out of the middle of a frame (the console, a script) gets it at
the start of the next one.

- **The objects** (`ALifeObjectSnapshot`) are written by all threads at once, each object by its own C++ class, while
  the Lua machine rests. An object whose `STATE_Write` or `can_save` a script really overrides, and one that is a
  module's or carries a module's data, follows on the game thread in the order of the save. A Lua override that only
  forwards to the C++ class is none (`ScriptMethod`, `LUA_RUNTIME.md`). `.scop` holds the bytes that one thread writing
  one object after another makes. The suites of `GrizzlyTests` hold all of it: `world_records` the bytes of the objects
  to the released engine's and the world read at once to the one read object by object, `saved_objects` the records and
  components of `.scov`, `lua` the storage of the scripts,
  `script_method` what is called an override.
- **What is copied by the writer**: the order of the objects' records, the loaded save's unknown chunks (an immutable
  shared list), the edits of a voxel terrain (an immutable field), the wetness of the ground (immutable cells) and the life of the world (an immutable state) are taken by
  reference and turned into bytes on the background writer, with the compression, the container's merge, the checksums, the files and the commit.
- A capture that fails anywhere leaves the previous group as it is.

**The frame of a save is to stand still for 16 ms at most**, on a machine the game recommends and in a world of tens of
thousands of objects. The log says it of every save, from the moment the save begins to hold the frame up:
`* Game <name> is taken in <ms>: the level, scripts, quests of modules, <n> objects (<n> by scripts and modules), the rest`.
The game check `old_saves` prints these lines, and `GrizzlyTests --game <a game's folder> world_records_bench` measures
the largest part alone, the objects, on recorded worlds; its file compiles against the released engine as well, which
needs 190 to 210 ms for 43,000 to 49,000 objects. What passes the bound is looked for in this order: the objects the
scripts are asked for (the smart covers first, 1,723 in the largest world looked at: their `STATE_Write` adds the states
of the loopholes), then the scripts' own part.

A save is committed as one group:

1. Write the new `.scop`, `.scoc` (when the scripts keep anything) and `.scov` beside the last ones, as drafts named
   `<file>.<transaction id>.tmp`. The disk takes each while the next is made. Then see all of them on the disk. Nothing is
   written under a name of another form first: what a program that is cut off leaves is known by its name.
2. Write and flush `.scop.txn`: the transaction ID, which companions the new group has and which files the last one had.
   A `.bak` whose file the last group lacks goes before that, so a backup is always of the last group.
3. Rename the last `.scop` to `.bak`. From here on there is no save of this name until step 5.
4. Rename the last `.scoc` and `.scov` to `.bak`, the new ones to their names.
5. Rename the new `.scop` to its name. The new group stands.
6. Remove the marker.

Nothing is copied and no file is written over: every step gives one file its name or takes a name away, and the next step
is worked out from what lies on the disk. So a program that is cut off between any two steps, and one that is cut off again
while it puts that right, both leave a group that can be ended or taken back (`save_files.h`):

- the new `.scop` has its name and unpacks: the new group stands, the marker goes;
- else the last group had a `.scop`: every file of it gets its name back, companions first, `.scop` last;
- else there was no save of this name: the new group is ended when every part of it is whole and signed for the others,
  and never was when not.

A disk that refuses a step for good leads the same way back at once. A file that a scanner holds is asked for again for a
quarter of a second first, and one that is marked read only loses the mark. When neither way is open, the marker and
every file stay as they are, the save is not loaded, and the next start, load or save of that name tries again.

A marker of a released game, whose last group was copied to `.bak` and not renamed, is ended by the same rules. The marker
of this protocol says that its backups are the files themselves (flag `1 << 5`); a released game does not take such a group
back: it refuses the save as long as its `.scop` is away, and drops the marker when it stands.

The game settles the whole folder once, as it starts, and a name before it loads or writes it. A missing main file is
never resurrected from an unmarked stale `.bak`; this preserves deletions made
by original 0.98b. A script that deletes the world of a save (`getFS():file_delete` of a `.scop` or a `.sav`) deletes the
save: the engine takes its other parts, their backups, the marker and the picture with it (`SaveFiles::remove`). If power is lost while the marker itself is being created,
an incomplete marker is discarded only when the still-present main save passes
the original validation; without a valid main save it remains a hard recovery
failure. Drafts without a marker belong to a save that was cut off before step 2, and go an hour after they were written.

The older destructive Lua `before_save` path is guarded by the same durable marker. The last `.scoc` is copied to
`.scoc.<transaction id>.preserved` before the marker is written and stays visible to the callback; the exact
post-callback result (including an empty file or deletion) becomes the draft, and the last file has its name again before
the capture goes on.

The suite `save_files` of `GrizzlyTests` runs this commit and stops it after every step, and stops the settling after every
step as well, for every kind of last group and new one, for files that are held or read only, and for what a released game
leaves.

`alife_storage_manager.CALifeStorageManager_capture_save(name)` is asked once for the
scripts' part: `nil` means that `.scoc` is intentionally absent, any string
including an empty string is present data, and `false` or any other type aborts
the save without changing the previous group. A storage script without it (the
original game's, a mod's) has its `CALifeStorageManager_before_save` called instead.

A physically missing `.scov` means an original-compatible save. A physically
present but unreadable `.scoc`, or an unreadable or structurally invalid
`.scov`, aborts loading before the server broadcasts the load event or unloads
the active ALife state. This prevents a failed quickload from destroying the
current world and prevents damaged or temporarily unavailable extension data
from being silently cleared on the next save. A structurally valid sidecar
whose original-file signatures no longer match is stale rather than damaged;
it is ignored so an original 0.98b load-and-save round trip remains compatible.

An ordinary `.scop` has no sum of its own, so that damaged bytes may unpack and be
no world. Before anything is unloaded the world is gone over
(`SavedWorld::spawn_of`): the chunks of the version, the time, the spawns, the
objects and the registries are there and not empty, the packets of the objects are
as many as their count says and end where their chunk does, and the spawn file the
save names is in the game. Otherwise the load is refused with a line in the log and
the game goes on. A changed value inside a record that still reads is told by the
signature alone: the extension belongs to another `.scop` then and is not used.

The suite `saves` of `GrizzlyTests` cuts and changes every file of a save, mixes the files
of several, and does the same to copies of a game's own with `--game`: a load refuses,
knows that the files do not belong together, or takes the parts that are as they were.

## Loading

The files of a save are read whole at one moment (`saved_group.h`): `.scop`, `.scoc` with its `.bak` and `.scov`, while no
file of a save changes its name (`SaveFiles::Still`; the renames of a commit and of a settling are what waits for the
reader, or the reader for them). A loader's thread does it as soon as a load is foreseen, unpacks the world and matches the
extension's signatures against the bytes it has read. The check behind the Load button, the check of the companions and the
load itself take these same bytes, so none of them can see another group than the others, and the scripts are given their
part from there. What was read stands while the size and the time of the four files do and the game has renamed none; what
no load came for goes ten seconds after it was last asked about.

`.sav` is looked at only when there is no `.scop` of that name. A file that is there and cannot be opened or read is asked
for again for an eighth of a second and then refuses the load: another file never takes its place.

The world is made again on the game thread, behind the loading screen, and the log tells what each stage took ("The world
is loaded in"). The scripts take their `.scoc`, then come the spawn file's points with the game graph, the objects, their
registration, the registries and `on_register`, each in the order of the records.

- **The entities of the objects and of the spawn points** (`ServerEntityLoading`) are made first, all of them, in the
  order of the records: a class of the scripts runs its `__init`, which sees no object of the save yet. What the game
  makes of a section is found out once. Then the records that nothing but a C++ class reads are read by all threads at
  once, while the Lua machine rests. An entity whose `STATE_Read` a script really overrides, and one who trades (his
  character may be drawn by chance), is read on the game thread in its turn: the registry holds the objects before it,
  whole, and none of those after it.
- **A record its class reads past the end of** was written by another class. An object whose update alone does not fit
  is made from its spawn data; one whose spawn data does not fit, and one of a section the game does not know, is left
  out with what it held. The log names each.
- **The spawn points are made again on every load**, a quickload among them: the entities of the scripts' classes end
  with the Lua machine, which starts anew, and the modules and the mode of the save change points and links in place.

A level transition
whose conventional autosave still cannot be committed retries once with a
unique destination name. If both commits fail, the transition remains latched
instead of submitting the same failing save every frame.

A validated protected `.scop` footer is the authority for the transaction save
ID used by the versioned `DAX64SC2` Lua companion. An unprotected original
`.scop` has no transaction ID, so a valid and signature-matched `.scov` binding
supplies it instead. Without either source, the original zero-ID and raw
`.scoc` behavior is retained.

Deleting a save from the Refined UI removes the complete group, backups,
recovery files, durable marker, unique transaction files, preserved legacy Lua
capture, and thumbnail.

## The list of saves

The list of the saves is the files of the folder and waits for nothing: neither for a save that is being written nor for a
settling. While a save is given its names the list is the one of a moment ago.

What it says of a save - the time of the game, the level, the health of the actor - is read by a loader's thread from the
first part of the file (`SaveCatalog`, `SavedWorld::read_start`): the chunks of the time, of the spawn file's name and of
the first object, who is the actor, lie before everything else, so half a megabyte of the world is unpacked and not all of
it. The newest files of a list are read ahead, and so is a save that was just written. A line stands while the size and
the time of its file do. It is no part of any file: every save, of whatever game, is shown by the same words.

The level's name is the one of the game graph in the spawn file the save names; the graph of the running game is taken when
it is of that file, and knows the levels of the modules too.

The picture beside a save is a DDS of 1280x720 in BC1, about 600 KB. The finished frame is reduced to it on the graphics
card (`CRenderTarget::phase_save_picture`), and a worker packs and writes what comes back. Pictures of older saves, 128x128,
are shown as they are.

The suite `save_files` holds the first part of a world to the whole of it, files that were cut or changed among them, and
what a load is given to the files of one save.
