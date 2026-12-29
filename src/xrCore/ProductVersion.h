// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#define DAR_VERSION_MAJOR 1
#define DAR_VERSION_MINOR 7
#define DAR_VERSION_PATCH 0
#define DAR_VERSION_BUILD 0
#define DAR_VERSION_RESOURCE DAR_VERSION_MAJOR, DAR_VERSION_MINOR, DAR_VERSION_PATCH, DAR_VERSION_BUILD
#define DAR_VERSION_STRING "1.7.0"
#define DAR_WIDEN_IMPL(value) L##value
#define DAR_WIDEN(value) DAR_WIDEN_IMPL(value)
#define DAR_VERSION_WSTRING DAR_WIDEN(DAR_VERSION_STRING)
// What this engine can do, space-separated, in the version resource (`EngineAbilities`) of
// xrEngine.exe, for tools that start it. A word is added, never changed or removed:
// - fsltx-in-place: started with `-fsltx` naming a config outside its folder (quoted when it holds
//   a space), the engine writes nothing into the installation and takes the archives from that
//   config's `$arch_dir$`;
// - long-paths: the executable is long-path aware and the file system takes a path below the
//   config's roots as long as its buffers (`string_path`, 519 characters) wherever Windows long
//   paths are enabled;
// - level-pieces: a module's <module>\levels\<level>\pieces\<name>\ is loaded beside the level, hung on its
//   sectors and streamed by distance (docs/dead-air/XMS_ARCHITECTURE.md 8.3);
// - level-cuts: a module's levels\<level>\overlay.cut clips the level's static collision and its own visuals
//   exactly (XMS_ARCHITECTURE.md 8.4);
// - ai-edits: a module's levels\<level>\overlay.aiedit moves and closes the level's AI nodes in place (8.4);
// - asset-descriptions: a module's .texasset, .sndasset and .meshasset files describe its textures, sounds
//   and models over what their .thm, .ogg and .ogf say (MODDING.md, "A module's models, textures and sounds");
// - item-assets: a module's .itemasset files make new inventory items and change the game's, with their
//   strings, icons and use scenes (MODDING.md, "A module's items");
// - table-assets: a module's .tradeasset, .lootasset and .recipeasset files add to a trader's stock, to
//   the death loot and to the recipes (MODDING.md, "A module's traders, loot and recipes");
// - config-file-patches: a .ltxp `#file <path>` patches that config wherever it is read, and a change of a
//   section reaches the sections that inherit it (MODDING.md, "Patches of any config");
// - module-links: mod.ltx [links] names the pages a module's card leads to, a key per service, and a
//   release's card carries them (MOD_UPDATES.md 1.5);
// - network-mark: scripts ask a server through xms.http, and a module whose code works with the network
//   carries a mark where players pick and manage modules (MOD_CATALOG.md 9.4 and 10.4).
// - level-things: a module's levels\<level>\overlay.things adds sounds, particle effects, lights,
//   environment modifiers, glows, fog volumes and sound environments to a level, beside the level's
//   own (XMS_ARCHITECTURE.md 8.5).
// - mode-lists: mod.ltx [module] mode names several modes at once, `plain` among them for the ordinary
//   game, and a module that brings a mode may name others beside it (MODDING.md, "Game modes").
// - voxel-terrain: a level of a module may have a voxel terrain for its ground, levels\<level>\level.voxels, which
//   the running game can dig and build on; xrVoxel.dll is the library that makes the file (VOXEL_TERRAIN.md).
// - level-models: overlay.things also stands models in a level, looped in a motion of theirs and hung on another
//   model's bone, and names the cameras a menu on the level looks from (XMS_ARCHITECTURE.md 8.5).
// - screen-rules: the pause menu has screens and music of its own (`pause_*`), a screen may be `important` and
//   shown on `dates` only, a classic mod's menu gives way to every module's, a playlist plays where its `play` says
//   and where a screen's `playlists` name it, and every list of music goes on across runs of the game in its order -
//   shuffled with no track again before every other has played, or as written (MODDING.md, "Screens and music").
// - menu-worlds: a main menu screen may stand on a level, drawn by the renderer under its layers, looking from
//   one of the level's cameras (MODDING.md, "A level under the main menu").
// - pause-frame: a pause menu screen may stand on the game's own still frame, blurred as its `game_frame_blur` says
//   (MODDING.md, "Screens and music", `game_frame`).
// - font-faces: a font of the interface may be a TrueType font of a module (FONTS.md, "A module's own font").
// - level-links: overlay.things names jumps, ladders and doors over a level's AI map, and a creature goes by the
//   kinds its section names in `nav_links` (MODDING.md, "Ways over a gap").
// - sound-events: a module's .sndevent lays loops over one another by the numbers of the car, the aircraft or the
//   scripted machine that makes the sound, and a .sndasset names the `bus` of the mix it is on (MODDING.md,
//   "A sound event").
// - object-parts: a section's `object_parts` names what the object does by itself beside its class (MODDING.md,
//   "Parts of an object").
// - seats: any object may have seats, for the player and NPCs alike; scripts say who sits in them, give an NPC in one its
//   orders and tell one at the wheel where to drive (MODDING.md, "Seats").
// - chassis: any object may have an engine, wheels and tracks, described in the configs, and whoever sits in its driver's
//   seat drives it (MODDING.md, "Vehicles").
// - turrets: any object may carry weapons on turrets of its model, one for each gunner's seat or commanded by a script
//   (MODDING.md, "Weapons on an object").
// - module-cursor: a module draws the interface's cursor with a picture or a shader of its own (MODDING.md, "The cursor").
// - life: the life of the world - people, factions, beasts and the Zone go on by rows a module adds to and changes, and
//   scripts and quests ask and order it through xms.life (MODDING.md, "The life of the world"). What its people write
//   over the air is a file for each story, which a module adds, changes and removes (STORIES.md).
// - sound-states: the mix of the sounds has states that scripts and modules turn on and off, filters on its buses and
//   limits on the kinds of sounds; a module's .sndmix describes them, a script puts a sound on a bus or under a rule
//   (SOUND.md, "The mix").
// - gore: the dead come apart by [gore] of the configuration, and a creature's gore_strength says how easily
//   (MODDING.md, "Dismemberment").
#define DAR_ENGINE_ABILITIES \
    "fsltx-in-place long-paths level-pieces level-cuts ai-edits asset-descriptions item-assets config-file-patches table-assets module-links network-mark level-things mode-lists voxel-terrain level-models screen-rules menu-worlds pause-frame font-faces level-links sound-events object-parts seats chassis turrets module-cursor life sound-states gore"

#ifndef RC_INVOKED
namespace DeadAirRefined
{
inline constexpr char Version[] = DAR_VERSION_STRING;
inline constexpr wchar_t VersionWide[] = DAR_VERSION_WSTRING;
inline constexpr char ProductName[] = "Dead Air: Refined";
}
#endif
