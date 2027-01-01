// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

#define DAR_VERSION_MAJOR 1
#define DAR_VERSION_MINOR 7
#define DAR_VERSION_PATCH 1
#define DAR_VERSION_BUILD 0
#define DAR_VERSION_RESOURCE DAR_VERSION_MAJOR, DAR_VERSION_MINOR, DAR_VERSION_PATCH, DAR_VERSION_BUILD
#define DAR_VERSION_STRING "1.7.1"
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
// - actions: a module declares actions with keys of their own, shown beside the game's keys, and functions that
//   answer them (MODDING.md, "Actions: keys of a module").
// - quick-slots: a module asks for five to ten quick slots (MODDING.md, "Quick slots: up to ten").
// - handling: fire with one hand, the reach of the hand, the sprint under a load, the weight of worn things and the
//   beam of the lamp are keys of their sections (MODDING.md, "How the player handles: numbers of sections").
// - before-hit: npc_on_before_hit and monster_on_before_hit change or refuse a hit, and `hit.tag` names a hit of a
//   script (MODDING.md, "A hit before it is taken").
// - creature-events: scripts hear of enemies changed, seen and lost, and of the skill a mutant begins (MODDING.md,
//   "What people and mutants are after").
// - creature-flags: `flag:<name>` is a condition of a mutant's skills, set by xms.creatures.set_flag (MODDING.md,
//   "The flags of a mutant").
// - blow-feel: [ai_blow] of dead_air_x64_ai.ltx says how people feel a blow (MODDING.md, "How people feel a blow").
// - interface-events: before_inventory, before_trade, before_search, before_wear and before_item_use are asked and
//   may be refused (MODDING.md, "Before a window opens, before a thing is used").
// - item-menu: [item_menu] of mod.ltx and xms.item_menu add rows to the menu of any thing (MODDING.md, "Rows in the
//   menu of a thing").
// - named-boosters: [boosters] of mod.ltx and xms.boosters give the player boosters with a name, a sign and a time
//   (MODDING.md, "Boosters with a name").
// - inventory-places: [inventory_places] of mod.ltx opens further places of the inventory window (MODDING.md, "Places
//   of the inventory").
// - weapon-events: shots, reloads, fire modes, the launcher, thrown grenades and bolts, and explosions are told to
//   scripts (MODDING.md, "What weapons and thrown things do").
// - item-asks: before_take and before_item_lent are asked, item_used is told (MODDING.md, "Before a thing is taken").
// - weapon-modifiers: xms.weapons changes the numbers of a weapon for a while, by an owner, and reads them
//   (MODDING.md, "Changing a weapon for a while").
// - script-bullets: xms.bullets.fire and the event bullet_hit (MODDING.md, "A bullet of a script").
// - anomaly-force: the section of an anomaly names its force with the key `force` (MODDING.md, "The force of an
//   anomaly").
// - anomaly-events: the event anomaly_blowout (MODDING.md, "Events of the anomalies").
// - weather-air: xms.weather.air and the event weather_changed (MODDING.md, "The air, and its changes").
// - weather-layers: xms.weather.layer lays numbers of a module over whatever weather plays (MODDING.md, "A layer over
//   the weather").
// - shader-numbers: xms.shaders.set gives numbers that shaders read as xms_user_<name> (MODDING.md, "Numbers for
//   shaders").
// - attached-visuals: xms.visuals.attach hangs a model on a bone of an object (MODDING.md, "Models on the bones of an
//   object").
// - object-scripts: the part `script` of an object, its key `part_scripts` and xms.objects.script (MODDING.md,
//   "Scripts of an object").
// - module-classes: [classes] of mod.ltx and the key `server_class` of a section (MODDING.md, "Classes of the
//   scripts").
// - life-numbers: the numbers of the systems of the life are sections of dead_air_x64_life.ltx, which a module
//   changes too (MODDING.md, "The numbers of the life").
// - life-wishes: xms.life.prefer is a wish, with an owner and an end, that weighs in what people choose (MODDING.md,
//   "What people would rather do").
#define DAR_ENGINE_ABILITIES \
    "fsltx-in-place long-paths level-pieces level-cuts ai-edits asset-descriptions item-assets config-file-patches table-assets module-links network-mark level-things mode-lists voxel-terrain level-models screen-rules menu-worlds pause-frame font-faces level-links sound-events object-parts seats chassis turrets module-cursor life sound-states gore " \
    "actions quick-slots handling before-hit creature-events creature-flags blow-feel interface-events item-menu named-boosters inventory-places weapon-events item-asks weapon-modifiers script-bullets anomaly-force anomaly-events weather-air weather-layers shader-numbers attached-visuals object-scripts module-classes life-numbers life-wishes"

#ifndef RC_INVOKED
namespace DeadAirRefined
{
inline constexpr char Version[] = DAR_VERSION_STRING;
inline constexpr wchar_t VersionWide[] = DAR_VERSION_WSTRING;
inline constexpr char ProductName[] = "Dead Air: Refined";
}
#endif
