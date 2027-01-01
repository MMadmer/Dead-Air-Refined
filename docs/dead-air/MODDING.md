# Modding capabilities specific to Dead Air: Refined

## XMS modules (eXtensible Module System)

Additive mod packages that compose instead of overwriting each other. Full
design: `XMS_ARCHITECTURE.md`. Quick authoring reference:

A module is a self-contained folder the game reads IN PLACE: nothing is ever
copied, unpacked or merged into `gamedata` or any other game folder, and the
engine refuses writes into module folders by code. The only thing the game
writes because of modules is its own bookkeeping under `_appdata_`
(`xms_registry.ltx`, `xms_report.json`, caches).

Spawn ids: every module holds a range of ids for the objects its spawn layers add, `[budget] spawns` long (256 by default). The range is taken once and kept in `xms_registry.ltx`, so the ids of objects already in saves never move. A module that raises its budget later grows in place when no other module's range follows it; otherwise the log says it cannot grow, and only the ids it really holds are used (the rest of its objects are not created).

```
<game root>/modules/<mod.id>/
  mod.ltx            ; manifest: [module] id/name/version, [requires], [order]
                     ; after/before, [conflicts], [budget] spawns=N,
                     ; [vfs], [redirects] (see below); author/description/
                     ; website and [update] github for the Mods menu
                     ; (MOD_UPDATES.md)
  gamedata/          ; classic overlay, mirrors game layout 1:1 (assets,
                     ; full-file overrides); later modules win per file
  gamedata/configs/xms/*.ltx   ; NEW config sections, merged into system.ltx
  patch/*.ltxp       ; config directives: key = v, +list_key = a, -list_key = b,
                     ; !key (delete), [!section] (delete), [new] : parent;
                     ; #file <path under configs> patches that config wherever
                     ; it is read (#file alone: system.ltx again); a change
                     ; reaches the sections that inherit the key (below,
                     ; "Patches of any config")
  **/*.itemasset     ; items, new ones and changes of the game's ("A module's items")
  **/*.storyasset    ; stories people write to each other over their PDAs, new ones
                     ; and changes of the game's (STORIES.md)
  patch/*.xmlp       ; XML DOM patches: <xms-patch target="ui\file.xml">
                     ; <append into="a:b"/>, <set-attr/>, <replace/>, <remove/>;
                     ; <xms-patch unless="a:b"> is made only for a file without
                     ; that node: a layout of another mod, or one that has it
  spawn/*.xspawn     ; additive spawn ops:
                     ;   [obj:my_guard]  op=add section=... level=... position=x,y,z
                     ;   [obj:base:<level>/<name>]  op=modify|remove ...
                     ;   an add op carries what the section cannot: visual,
                     ;   fixed_bones, shapes, smart_cover (an animpoint's
                     ;   description), a hanging lamp's light (lamp_flags,
                     ;   lamp_color, lamp_light = brightness,range,cone,size,
                     ;   lamp_bones = main,ambient, lamp_ambient, lamp_glow
                     ;   (kept with the lamp, drawn by nothing),
                     ;   lamp_volumetric, lamp_animator, lamp_texture,
                     ;   lamp_health), custom_data, story_id
                     ; add-ops reach EXISTING playthroughs too: a loaded save
                     ; composes the registry the same way, and objects this
                     ; playthrough never saw are instantiated once, recorded
                     ; in a per-module ledger inside the .scov - a prop the
                     ; player destroyed stays destroyed. modify/remove of
                     ; base objects act on NEW games only: a save already
                     ; carries its own copy of every existing object.
  scripts/*.script   ; namespaced, loaded via xms.require("mod.id","file")
  levels/<level>/    ; level overlays:
    overlay.xcform   ;   collision triangles appended to the static CDB
    overlay.aimap    ;   AI nodes appended to level.ai
    visuals/*.ogf    ;   world-space geometry
    overlay_visuals.ltx ; registry for the .ogf above
    level.voxels     ;   a level of the module's own: its voxel terrain (below)
    overlay.voxels   ;   text: what the module changes of the voxel terrain
                     ;   of somebody else's level (below)
    pieces/<name>/   ;   a level piece: compiled, lightmapped picture,
                     ;   streamed by distance (below)
```

The `gamedata/` mirror is a CONVENTION, not a requirement. A module may keep
any folder layout it likes and publish it through its manifest:

```ini
[vfs]
; <virtual game path> = <path inside the module>  (file or folder)
configs\xms\balance.ltx = tuning\balance.ltx     ; single file
textures\wpn            = art\weapon_textures    ; whole folder, recursive

[redirects]
; <retired virtual path> = <current virtual path> - the UE redirector idea:
; renaming an asset inside the module never breaks references from saves,
; other modules or base configs that still use the old name
meshes\dynamics\old_crate.ogf = meshes\dynamics\props\crate_a.ogf
```

`[vfs]` entries mount after the module's own `gamedata/` mirror (an explicit
mapping wins over the mirror); between modules the usual load order applies.
`[redirects]` are resolved after EVERY module has mounted, so a redirect may
point at any module's content or at a loose base file; archive-backed targets
cannot be redirected to — and that covers nearly everything the game ships, see
*Content bundles* below. Both sections refuse `..` and report bad or missing
entries in the log instead of silently dropping them.

A module folder may be an author's git working copy, or a junction into one. XMS
therefore never mounts or lists what version control and tools keep there: hidden
and system entries, `Thumbs.db`, `desktop.ini` and every name that starts with a
dot (`.git`, `.gitignore`, `.github`, `.vscode`, ...). That is more than the
engine's own file system leaves out of loose `gamedata` (hidden entries,
`Thumbs.db`, `.svn`, `.vs`): a module is a folder its author works in.
`xms.list_files` does not see them either, so a quest file under `.git` is no
quest.

Visual overlay registry — one section per entry, section name is free-form. A
section either **adds** a visual (`file`) or **hides** base ones (`hide`):

```ini
[v_0]
file    = visuals/my_shed.ogf   ; add: world-space .ogf, relative to levels/<level>/
mode    = hardcore              ; optional, extra game-mode gate
sector  = 12                    ; optional, skips sector auto-detection

[cut_0]
hide    = 12.5,3,-40, 6,4,6     ; hide: centre x,y,z + HALF-extents x,y,z
overlap = true                  ; optional: also take visuals that merely touch
                                ; the box - needed to drop one big terrain sheet
```

All hides run before all adds, so a module can never delete geometry another
module just added: hides only ever hit the base level.

**Subtractive edits** ("dig a pit", "delete this fence") are the pair
`hide` + a cut box in `overlay.xcform` — the render side detaches base visuals,
the collision side drops base triangles that lie wholly inside the box. Both are
written in one action by the authoring tool's *Export Level Cut*. Two caveats worth
knowing: AI nodes are coordinate-based and do **not** disappear with the
geometry (patch them with `overlay.aimap` if NPCs must not walk there), and
render sectors are detected by raycast against collision, so cutting away the
floor of a sector breaks sector detection for whatever stands on it.

**Exact cuts** take away precisely the part of a level a module replaces - the
ground under a new yard, not whole visuals and whole triangles. A module ships
`levels/<level>/overlay.cut` (`XCU1`, `XMS_ARCHITECTURE.md` 8.4): regions, each
a rectangle on the ground (a centre, half extents, a heading) that removes either
everything inside its box (kind 0) or only what lies within a tolerance of the
old ground's heights it carries (kind 1 - a wall standing on the ground stays,
the ground under it goes). Every triangle of the level's static collision and of
the level's own visuals is clipped by the rectangle: the part inside goes when it
passes the test, the parts outside stay as new triangles with every vertex
attribute interpolated, so nothing beyond the rectangle changes. The module
brings the replacement itself - its collision in `overlay.xcform`, its picture as
a piece or an overlay visual; those are never cut, nor is anything of another
module. Changed ground usually needs the AI map changed under it too:
`levels/<level>/overlay.aiedit` (`XAE1`) moves a node to a new height and plane
or closes it (unlinks it from its neighbours), found by its cell and its old
height within 2 m. Nodes are never added or removed, so saves keep their vertex
ids; a node the edit does not find is skipped and counted.

What to expect: the regions of every module apply in module order; the log says
`* [cuts] <level>: <n> region(s), <c> collision triangle(s) cut, <v> visual(s)
cut` and `* [ai edits] <level>: <n> node(s) moved, <c> closed, <s> skipped`, and
a file the game refuses (bad header, newer version, too large, a value that is
not a number) gets one `! [cuts]` / `! [ai edits]` line and is ignored whole.
Only normal and progressive visuals of the level are cut; trees, bushes and LOD
billboards standing on the cut ground stay, as do other modules' additions. A cut
visual loses its position-only shadow geometry (its shadows draw the full one)
and a progressive one its lower levels of detail. Grass (the level's details)
keeps its kinds and density but finds its height on whatever collision is there:
on the module's new ground it follows it, and where the new ground leaves the
detail slot's height range or there is nothing under it, no grass grows. Render
sectors are still detected by rays into the collision. A game that does this
states `level-cuts` and `ai-edits` in its version resources' `EngineAbilities`;
an older game ignores both files and loads the level uncut.

`levels/<level>/overlay.things` (text) puts sounds, particle effects, lights,
environment modifiers, glows, fog volumes, sound environments, trodden snow, ways over a gap,
models and cameras of the module on a level beside the level's own - blocks of `[sound:<name>]`, `[particles:<name>]`,
`[light:<name>]`, `[env:<name>]`, `[glow:<name>]`, `[fog:<name>]`,
`[sound_env:<name>]`, `[trodden:<name>]`, `[link:<name>]`, `[model:<name>]` and
`[camera:<name>]` with `key = value` lines (`XMS_ARCHITECTURE.md`, 8.5). Nothing
of the level is replaced, and no save holds them: they are made as the level loads.
A level of the module's own uses the same file for its glows, its sound
environments and its spot lights. A game that does this states `level-things`; an
older game ignores the file.

**Ways over a gap.** The AI map joins a node to its neighbours alone. `[link:<name>]` in
`overlay.things` joins two places it does not - `position` and `to`, both within a metre of the
floor (but those of a `takeoff`, below); `kind`, one of `jump`, `drop`, `ladder`, `climb`, `door`, `takeoff`; `cost`, the metres of
walking it is worth (left out: its length); `both = true` for the way back:

```
[link:attic]
position = 12.4, 0.1, -30.2
to       = 12.9, 3.3, -31.0
kind     = ladder
both     = true
```

A creature goes by the kinds its own section names and by no other: `nav_links = jump, ladder`
in the section of a monster or a stalker. Without the line it finds the paths it always
found, so nothing of the game changes until a section says so - the module's own creature, or one
of the game's through a patch. The creature walks to the near end, is led over - a jump and
a drop are thrown, a ladder and a `climb` go up the wall and over its edge, a door and a
`takeoff` go straight - and walks on from the far end; its animation stays the one of its
walk or run. A game that does this states `level-links`.

A `takeoff` may lead into the air: its ends need no floor under them, and who walks passes it by.
With `both = true` it is a **perch**: `position` is where a bird sits - a roof's ridge, a wire, a
branch -, `to` the free place in the air it comes down from and leaves to, two or three metres
off and somewhat higher:

```
[link:crow_on_the_pole]
position = 31.2, 9.45, -12.0
to       = 33.0, 11.5, -10.5
kind     = takeoff
both     = true
```

A crow sits there when its model has the motion `sit_idle` (or `norm_sit_idle`, or several,
`sit_idle_0`...); the crows of the game have none and fly as they did. It looks for a free perch
within `perch_range` metres of the player (60), stays for half a minute and more, and flies off
when he comes nearer than `perch_startle_distance` (12). A perch holds one at a time.

The `.ogf` must be baked in **world space** (the authoring tool's OGF export does that)
and static — skeletons and dynamics are rejected with a log line. Every module
contributes its own registry; these files live outside `gamedata/` on purpose,
so overlays add up instead of overwriting each other.

**Level pieces** are the lit way to add to a level's picture: a compiled part of
it, with its own shader table and lightmap pages, that the game loads beside the
level and hangs on the level's sectors (`XMS_ARCHITECTURE.md` 8.3). A module
ships one folder a piece:

```
levels/<level>/pieces/<name>/
  piece.ltx     ; [piece] version = 1
                ;         box     = minx, miny, minz, maxx, maxy, maxz
                ;         sector  = auto | <sector id>  ; every root to that sector
                ;         stream  = true | false        ; false: loaded with the level
                ;         mode    = <id>                ; optional extra mode gate
  piece         ; chunks 1 header, 2 shader table, 3 visuals as the level file has
                ; them, and 32 roots: u32 count, then u32 visual, u16 sector
                ; (0xFFFF: the sector at the visual's centre), u16 reserved
  piece.geom    ; chunks 9 vertex buffers, 10 index buffers, 11 sliding windows
  piece.geomx   ; the fast (position only) buffers, optional
  lmap#1_1.dds  ; a texture the shader table names that lies here is the
  lmap#1_2.dds  ; piece's own: loaded from this folder and from nowhere else
```

Every id a piece's visual names - its shader, its buffers and ranges, its sliding
window, its children - is an index into the piece's own tables, checked before the
piece is made: a piece that names anything it does not have is refused with a
`! [pieces]` line and the level loads without it. Only static visuals load
(normal, progressive, hierarchy, LOD, trees). A piece brings no sectors, portals,
lights, collision or AI map: its collision and AI nodes still go through
`overlay.xcform` and `overlay.aimap`, and a cut box in `overlay_visuals.ltx`
hides the base visuals it replaces. The procedural vegetation does not stand in
for a piece's bushes and trees (they draw as models), and a piece casts no
occluders.

A streamed piece loads when the camera comes nearer than the weather's far plane
plus the piece's radius plus 50 m, and leaves at a quarter more than that after
five seconds at least; the files are read and the buffers made on a worker, the
piece is attached at the frame's start, one piece a frame. What the camera sees
when the level starts is there in its first frame. `r__pieces_stream 0` (a
session switch) loads every piece with the level and keeps it. The log says
`* [pieces] <level>: N piece(s) found`, `* [pieces] <module>/<name>: attached, ...`
with the counts and the milliseconds, and `... released`. A game that loads pieces
states `level-pieces` in its version resources' `EngineAbilities`.


Runtime facts:

- Where modules live, and why not next to the JSGME ones. A module is read
  from `<game>/modules/<id>/`. `<game>/mods/` is the folder JSGME manages (same
  directory as `MODS/` — Windows ignores the case), and JSGME lists every
  subfolder there as one of its own: "activating" a module in it copies the
  module over the game, which is the exact merge a module exists to avoid, and
  the content then applies twice — once as an overlay, once as loose gamedata.
  `mods/` is still read so nothing installed before this stops working; every
  module found there gets a log line saying so, and a `mod.ltx` in the game
  root (the fingerprint of a module JSGME has already installed) is reported
  loudly at startup.
- Switching a module off is XMS's own job, not a mod manager's:
  `xms_disable <id>` / `xms_enable <id>` write the id to
  `modules/disabled.ltx` (one per line, editable by hand) and copy nothing
  anywhere. Modules mount while the file system comes up, so it takes effect
  on the next start. JSGME keeps working normally for JSGME mods, including a
  module exported as a flat `gamedata_<id>` overlay — that IS a JSGME mod.
- The main menu's Mods entry lists every module with its name, author and
  version, shows the description, opens the module's AP-PRO or ModDB page and
  updates a module from the GitHub releases its manifest names
  (`[update] github = owner/repo`). A release is always the complete module plus
  an index of its files; the game compares that index with the files it has and
  downloads, by HTTP range, only what differs - however many versions were
  skipped. The result is verified file by file while the game runs and swapped
  in by the next start, before modules mount. The manifest keys, the release
  layout and the client rules are one frozen contract: `MOD_UPDATES.md`. Console: `xms_update <id>|all`,
  `xms_update_status`, `xms_mods`.
- Load order is deterministic: `[requires]`/`[order]` topology, then
  `modules/order.ltx` (one id per line), then id. `xms_list` shows it.
- Conflicts never block loading: the later layer wins and the resolution is
  recorded — `xms_conflicts` in console, full ledger in
  `appdata/xms_report.json`.
- `xms_why <fragment>` answers "who gave me this?" for a file path, config
  section, key or xml node — matching overlay files plus the ledger rows.
- Same-path files in two modules collide at the VFS level (last layer wins,
  ledger row); prefer `patch/` directives over shipping whole config files.
- Some names are one for the whole game, whoever brings them: config sections,
  string ids, dialog ids, info portions, character and specific character ids,
  story names, smart terrains, level names, mode ids, console commands and new
  files under `gamedata`. Give yours a name that carries the module id as a whole
  word - bounded by the start or the end of the name or by `_`, `.` or `-`:
  `<module>_rifle`, `wpn_<module>_ak74` and `st_<module>_items.xml` all count,
  `<module>x` does not. `<module>_<name>` is the simple way; a prefix the game's
  scripts tell things apart by (`wpn_` and the like) stays in front of it. When two
  modules take one name anyway, the game neither stops nor refuses to start: one
  keeps it - the first one read for an id of an xml list, an item's section, a
  story name, a smart terrain, a mode and a console command; the later one for a
  string id and a file, as the fold and the file system always had it (a config
  section two modules write is merged key by key); for a level, the one whose
  files the game loads - and the other is left out or loses the name. The log says
  so in a `! XMS:` line naming the name and both modules, and `xms_conflicts`,
  `xms_why <name>` and `appdata/xms_report.json` list it (`XMS_ARCHITECTURE.md`
  13.1).
- Lua API: `xms.modules()`, `xms.require`, `xms.hook(path, fn, {mode, priority})`
  (pre/post/around), `game_object:add_callback(type, id, fn[, priority])` /
  `remove_callback(type, id)`, `xms.registry.get(name)`,
  `xms.save_data(id, str)` / `xms.load_data(id)` (persisted in `.scov`),
  `xms.story_id(id, n)` for collision-free story ids,
  `xms.list_files(id, subdir, mask, recursive)` / `xms.read_file(id, relpath)`
  to read a module's own data files, `xms.module_applies(id)` for the engine's
  `mode=` gate, and `xms.dialog_register/unregister/invalidate(id, …)` for
  dialogs built by script instead of XML (`xms.nq_api` feature-tests the group).
  `xms.patrol_point(name, x, y, z)` registers a one-point runtime patrol path
  (`xms_rt_*`) at the navmesh cell nearest to a position, so the stock schemes
  walk to a place nobody drew a path for; it is level data, never saved.
  What a module brings to a save (`xms.saves_api`): `xms.object_owner(id)`,
  `xms.own_object(id, module)`, `xms.module_present(id)`,
  `xms.section_owner(section [, file])`, `xms.kept_modules()`,
  `xms.on_forget(fn)` / `xms.forgotten()` - `SAVE_COMPATIBILITY.md`, "What a
  module brings".
- Saves: what a module brings never enters the base game's save format. Its
  ALife objects - of a section it made or whose `class` it changed, of its spawn
  layer, on a level it added, declared with `xms.own_object(id, module)`, and
  whatever is inside them, a squad with its members - are written into the save's
  `.scov`, and `.scop` holds an inert placeholder under each id (a space
  restrictor with no shape, never online). What the game's own objects carry of
  a module's data - a loaded ammo type past the list the base game gives the
  weapon, an upgrade the module made - is kept the same way; `.scop` gets what
  the base game understands. So a save goes to the base Dead Air and back: the
  placeholders carry the lineage that finds the `.scov` again, under any save
  name. Contract: `SAVE_COMPATIBILITY.md`, "What a module brings".
- A module switched off or removed is kept, not erased: the save loads without
  it, its objects out of the world and its placeholders holding their ids, and
  every save made without it keeps its chunks byte for byte. When it is back its
  objects are where they were - except one whose section it no longer has, whose
  section's class changed since, or whose owner is gone, each dropped with a line
  saying why. `xms_forget <module>` drops what a game keeps of an absent module;
  `xms_list` names what is kept. Changing the `class` of a section of the game
  makes every object of that section the module's in a save.
- Spawn ids for module objects come from persistent per-module ranges
  (`appdata/xms_registry.ltx`); base `all.spawn` ids never change.
- Kill switch: `-no_xms` command line. JSGME layers and `xtra_*.xdb0` keep
  working unchanged, with one exception: an archive whose name matches the
  reserved content bundle shape is mounted only when the installed content
  manifest declares it at that exact size — see *Content bundles* below for the
  grammar to stay out of. A folder without `mod.ltx` is not a module and is
  ignored in either root.
- What `mode=` gates, exactly. Everything that edits a LEVEL is gated - the
  spawn composer, `overlay.xcform` (including its cut boxes), `overlay.aimap`,
  `overlay_visuals.ltx` (both the added `.ogf` and the `hide` boxes) and the
  composite `game.graph` all ask `XMS::ModuleApplies` before contributing, so a
  map edit made for one campaign cannot appear in another.
- The gate. `mode = <id>` applies when that mode is active, and `mode = <id>,
  <id>, ...` when one of the modes it names is - a module for several
  campaigns at once; the word `plain` in the list is the ORDINARY game (a game
  started with no mode), so `mode = plain, metro` is the ordinary game and
  Metro. **No `mode=` at all means the ORDINARY game only**: a stock new game
  runs with no active modes, and a campaign like Revolution II must not inherit
  props that were never made for it. A module that declares `[provides_mode]`
  is gated to its own mode, and to the ones its `mode=` names beside it.
  `mode = *` opts out of gating - the module's level work lands everywhere.
  A game that reads lists states `mode-lists` among its abilities; an older
  one reads a list as one id that is never active, so a module that names
  several modes is for Dead Air: Refined 1.6.5 or newer. One old shape reads
  wider since 1.6.5: a module with `[provides_mode] Y` and `mode = X` applied
  in X alone before; it applies in X and in its own Y now, as the line says.
- The life of the world asks the same: the stories of a module (`.storyasset`)
  and its row `[life_module_<id>]` count in the games it is made for only.
- What it does NOT gate: the VFS mount, the config stage (`.ltxp`, new LTX
  sections), XML patches and module scripts. Those run at engine start, before
  the player has chosen anything, so they apply in every game. Keep
  mode-specific CONTENT in spawn/levels, and gate mode-specific BEHAVIOUR in
  Lua with `xms.mode_active(id)` rather than in plain file overrides.
- LEGACY saves heal themselves. A save written before the engine recorded the
  mode set carries no manifest, so it loads with an empty set and every
  mode-gated module composes nothing. The modes never left the save, though:
  the base game keeps `enable_<x>_mode = true` in alife_storage_manager's
  state, and `dead_air_x64_mode_restore.script` derives the set from it on the
  first actor update (generically - any true `enable_<x>_mode` key that is no
  modifier of the new-game screen), publishes
  it and re-composes (`xms_native_recompose_spawns`: the composer skips
  existing vertices, the late pass instantiates the missing objects once).
  The next save writes a proper manifest and the script never fires again.
- The active mode set comes from the new-game screen: `[character_creation]`
  keys named exactly `new_game_<x>_mode` and set to `true` are published as XMS
  modes when a new game starts (`new_game_metro_mode` -> `metro`), and a loaded
  save restores the set recorded in its `.scov`. Both halves of the name are
  required and the value has to read `true`, so the other `new_game_*` booleans
  the same screen writes (`good_wpn`, `good_loot`, `unlocked_guide`, ...) stay
  what they are - options, not modes - and a mode is never active in the engine
  while the game's own `is_*_mode()` helpers say it is off. A modifier of
  the screen is no mode whatever its key ends with (1.6.6; before, such a
  game was no plain game to a module): the checkboxes `[modifiers]` of
  `dead_air_x64_mode_exclusive.ltx` names - hardcore (one life), easy, rerum,
  good weapons, good loot. A mod that replaces the screen replaces that file;
  a key it does not list stays a mode. The engine owns the set:
  `xms.set_modes` and the console command `xms_modes` leave a modifier out of
  it and bring the `enable_<x>_mode` flags of the game's state into line, so
  `IsSurvivalMode()` and its like answer the same as `xms.mode_active`. A save
  that carries no XMS manifest starts from an EMPTY set, so an old save can never inherit
  the modes of the session before it. A module adding its OWN mode only
  declares it in the manifest - see below.
- `scripts/register.script` runs on its own, in load order, right after the `xms` API
  exists (`xms.load_registrars`). Every other module script waits for an `xms.require`.
- A registrar runs once per SCRIPT ENGINE, not once per process. The engine
  rebuilds the Lua state for a new game, a save load and every level change,
  and each of those states needs its own wrappers - so a registrar must be
  idempotent, must keep its side effects inside Lua, and must NOT read the
  active mode set: on the load path the state is rebuilt before the save's
  modes are restored. Ask `xms.mode_active(id)` when the thing actually
  happens, not while registering it.

### The Mod Browser and protected mode

The Mods window's **Mod Browser** searches the modules the mod catalog lists;
from the window the player installs, updates and removes them, and rates and
reviews the ones installed ([MOD_CATALOG 14](MOD_CATALOG.md#14-the-games-mod-browser),
[12](MOD_CATALOG.md#12-ratings-and-reviews)). Listing is optional: a module
that is not listed keeps updating from its own GitHub releases exactly as before
([`MOD_UPDATES.md`](MOD_UPDATES.md)). A module is listed by a submission to the catalog:

- **Author key.** A key file, never inside a
  project. Keep a copy elsewhere: every release of a listed module must be
  signed with it, and a lost key stops its updates for good - the module can
  only be listed again under a new id
  ([MOD_CATALOG 4.1](MOD_CATALOG.md#41-key-files)).
- **Signed release.** Package Release writes the `[card]` the browser shows into
  the release descriptor and signs the release with the key
  ([MOD_CATALOG 4](MOD_CATALOG.md#4-the-authors-release)).
- **Requirements** ([MOD_CATALOG 7](MOD_CATALOG.md#7-listing-requirements)):
  `[update] github` is a public repository whose Latest release carries the
  module; the version is at least `1.0.0`; `website` is the module's own page
  on AP-PRO or ModDB, not the site or an index of it; the release passes the
  content policy and the script report; the submission comes from the owner of
  the repository, whose GitHub account is at least 14 days old.
- **VirusTotal, with your own key.** Scanning is the author's job: a free
  VirusTotal account's API key, saved in the authoring tool, scans the packages on
  Submit and every release of a listed module on Publish Release (uploading a
  package VirusTotal does not know and waiting for the report). The catalog
  only reads that report: a package VirusTotal does not know is refused, a
  `block` verdict is refused, and a listed module's release nobody scanned is
  withdrawn until its author scans it
  ([MOD_CATALOG 11](MOD_CATALOG.md#11-virustotal)).
- **Submission.** the authoring tool opens an issue in the catalog repository from the
  account that owns the module's repository, carrying the one file the catalog
  will hold, `mods/<id>.ltx`
  ([MOD_CATALOG 10.1](MOD_CATALOG.md#101-the-author)). The
  catalog judges it by itself, usually within minutes, and answers in the
  issue: accepted (listed), refused (with the reasons) or waiting
  ([MOD_CATALOG 10.2](MOD_CATALOG.md#102-the-catalog-repository)). Nobody
  reviews by hand; later releases need no submission.

`mod.ltx` gains two optional keys: `[module] thumbnail`, a 256 x 256 DXT1/DXT5
DDS the authoring tool makes from any picture, and `[module] tags`, words from a fixed
list ([MOD_CATALOG 6](MOD_CATALOG.md#6-manifest-additions)).

**Links.** `[links]` names where the module's card leads - `ap_pro`, `moddb`,
`telegram`, `discord`, `boosty`, `patreon`, each a page of its own service - and the
card shows a small round picture for each, with GitHub's taken from `[update] github`
([MOD_UPDATES 1.5](MOD_UPDATES.md#15-links)). A link that is no page of its service is
ignored with a line in the log.

A catalog module is game data only ([MOD_CATALOG 8](MOD_CATALOG.md#8-content-policy)):
no program, library, archive (`.db`/`.xdb` included) or compiled Lua under any
name, and only files of the listed kinds; the game refuses to install or update
a release that breaks this. Its scripts run in **protected mode**
([MOD_CATALOG 9](MOD_CATALOG.md#9-protected-mode)), and from the first start
with a catalog module enabled so does EVERY other Lua script, whoever ships it
(the game, loose `gamedata`, a JSGME mod, any module; shader `.s` files too):

- `ffi`, `string.buffer`, `os.execute`, `io.popen`, `package.loadlib`,
  `package.searchpath`, `string.dump` and most of `debug` are gone; `load`,
  `loadstring`, `require` and the rest take source text only, never bytecode,
  `marshal` carries no functions, and `io.open` takes the modes of the language only
  (`r`, `w`, `a` with `+` and `b`)
  ([MOD_CATALOG 9.2](MOD_CATALOG.md#92-the-lua-state));
- the network is reached through the game's own requests and no other way (below,
  "The network");
- files are read only inside the game folder and the player's data folder, and
  written there only as data (`txt`, `ltx`, `xml`, `json`, saves and a few more
  kinds), never under `modules\`, `mods\` or `gamedata\scripts\` and never into
  `fsgame.ltx`, `user.ltx` or `user.ltx.bak` ([MOD_CATALOG 9.3](MOD_CATALOG.md#93-paths));
- a console command from a script stays the script's however it runs (deferred,
  bound to a key, from a file of commands): it may not manage modules or the
  catalog (`xms_install`, `xms_disable`, `xms_catalog`, ...), carry a line break
  or give `save`, `load` or `cfg_save` a path, and its `start` connects to
  `localhost` only ([MOD_CATALOG 9.2](MOD_CATALOG.md#the-console)).

A refused call fails as the library fails (`nil, message` for io and os, a Lua
error elsewhere) and logs `! [protect] <what> refused: <why>` with the script
and line; `xms_protect` prints the state and why. Protection stays on after the
last catalog module is removed, until the player turns it off in the Mods window
([MOD_CATALOG 9.1](MOD_CATALOG.md#91-when)). Unless the player turns it on, a
game that never had a catalog module runs every script exactly as before.

### The network

A module's script asks a server through the game, in protected mode and outside it alike
([MOD_CATALOG 9.4](MOD_CATALOG.md#94-the-network)); feature-test with `xms.http_api`.

```lua
local id, why = xms.http.request({
    url     = "https://api.example.org/v1/scores?mode=night",
    method  = "POST",                                  -- GET when left out
    headers = { ["Content-Type"] = "application/json" },
    body    = '{"score": 1200}',
    timeout = 20,                                      -- seconds, 60 at most
}, function(answer)
    -- answer.ok (a 2xx status), answer.status, answer.body, answer.headers (names in
    -- lower case), answer.error (when no answer came)
end)
-- id is the request, to give to xms.http.cancel(id); nil and a sentence when it is refused
```

`xms.http.request("https://...", done)` is a GET. `xms.http.allowed()` answers whether
the game takes requests now, and why not.

- Only `https://` to a public server by its name; no address by number, nothing of this
  computer or the home network. A redirect is not followed: the answer carries the status
  and the `location` header, and the script asks again.
- A request carries what the script gives it and nothing of the player: no cookie, no
  sign-in. A body is 256 KB at most, an answer 4 MB.
- The answer comes on the game's thread, a frame or more later; the game never waits for
  the network.

**The mark.** A module whose code names `xms.http` - or one of the libraries and programs
that reach the network by themselves - **works with the network**, and the game says so
where players pick and manage modules: on the card in the Mod Browser, on the card of the
installed module ("Network access"), and in the question before an install or an update
([MOD_CATALOG 10.4](MOD_CATALOG.md#104-the-network-mark)). Nothing is stated for it and
nothing can take it off: the game reads the module's own files. The game answers requests
only while an enabled module carries the mark, so a module that hides its use of the
network gets no answer by itself.

### NQ quest graphs

A module can ship whole quests without a line of Lua. One quest is one
`*.nqasset` file — declarative Lua (`return { … }`, loaded in an empty
environment) describing nodes, dialog phrases, objectives, conditions and PDA
tasks. The game interprets it; nothing is compiled, generated or merged into
`gamedata`, so a runtime fix in a game update fixes every module's quests at
once.

- Put the files **anywhere inside the module** — the runtime scans the module
  root recursively for `*.nqasset`. Quests are gated by `mode=` like the rest of
  a module's content, and a quest reaches an EXISTING save as soon as the module
  is installed.
- **Global variables**: `mod.ltx` `[vars]` (`name = default`: `true`/`false`, a number, or a
  string, quoted when it has to be) declares values every quest and behaviour graph of the
  module shares - `global.set`, `global.add`, the `global` condition, `{global:name}` in a text,
  `nq.global()` in Lua. The runtime reads the section when it scans the module
  (`xms_nq_load.parse_globals`), keeps the values in its blob and gives a name its default once,
  so a save keeps what the quests made of them and a variable a module update adds starts from
  its default. `nq globals [module]` prints them; an undeclared name is `E030`.
- New node kinds come from `gamedata/configs/nq/kinds/<mod>.ltx` plus
  implementations registered in `scripts/register.script` through
  `xms.registry.get("nq.kinds")`.
- Quest state is one blob in the save's `.scov` sidecar
  (`xms.save_data("xms.nq", …)`, chunk `0x584DFF01`); `.scop`/`.scoc` are not
  touched and removing the module does not brick the save.
- Console: `nq list`, `nq state <uid>`, `nq jump`/`nq fire`, `nq reload`,
  `nq validate`, `nq dump`, `nq debug 1`. Log lines are prefixed `[nq]`.
- Full contract — format, catalog, execution model, dialogs, persistence,
  validation codes: `NQ_RUNTIME.md`.

### Adding a new game mode

The engine publishes modes, it does not invent them: a mode exists for the
player only when a checkbox for it exists on the new-game screen, because that
screen is built in Lua by the game. A module that declares one in its manifest

```ini
[provides_mode]
id    = my_campaign
title = Моя кампания      ; what the player reads, not a string id
```

(`plain` and `*` are no ids of a mode: they are words of the `mode` line, and
such an entry is ignored with a line in the log, 1.6.6)

shows up on that screen through Refined's **module-mode dropdown**: one shared
combo in the band of the modules (`dead_air_x64_mode_select.script`). The game's own
layout has a node for the band (`main_dialog:module_band` of `ui_mm_faction_select.xml`); a
layout without it, a mod's own among them, gets the band between the loadout section and the
modes/options block, with the geometry of `[engine_mode_bar]` in
`engine\new_game_bars.ltx` (a line of `[module_mode_bar]` in
`dead_air_x64_mode_exclusive.ltx` goes before it). The band is drawn only when at least one module registered
something, so a module-less screen stays stock. The manifest is all of it: the engine's bootstrap calls
`dead_air_x64_mode_select.add_mode(<id>, <title>)` for every declared mode
(`xms.offer_modes`), and that script also writes `new_game_<id>_mode` on start;
picking a module campaign clears the checkbox campaigns and ticking a checkbox
campaign resets the dropdown, through the exclusivity script's
`on_campaign_picked` hook.

The naming is not decoration: the engine turns `new_game_<id>_mode` back into
the mode id `<id>`, which is what `mode=` in the manifest and `xms.mode_active`
compare against.

Such a module is a NEW GAME, not an addon: the campaign it adds only exists in
an install that has it. Old saves and stock campaigns keep working because
nothing base is overwritten - the dropdown gains a row, and every map edit it
carries is gated behind its own mode.

**A module's campaign is exclusive with the others for free.** The stock screen
enforces nothing - it registers no handler for any mode checkbox, so all of
them could be ticked at once - and Refined's
`gamedata/scripts/dead_air_x64_mode_exclusive.script` adds the rule. The script
is mechanism only and knows no checkbox by name; the group is assembled when
the screen opens, from three sources:

- `gamedata/configs/dead_air_x64_mode_exclusive.ltx`, section
  `[exclusive_campaigns]` - one registered control name per line. This is DATA
  about the installed screen (the screen itself ships in a third-party mod, so
  knowledge about it lives in a config other mods can patch, never in code).
  Controls the installed screen does not have are skipped silently.
- XMS module modes, DISCOVERED rather than declared: the generated registrar
  keeps its controls in `self.xms_checks[<mode id>]` and registers each under
  `main_dialog:check_<id>_mode` - those two names are the whole contract, keep
  them and a hand-written registrar joins the group as well.
- the public calls, for anything else:

```lua
dead_air_x64_mode_exclusive.register("check_my_mode")
dead_air_x64_mode_exclusive.unregister("check_rev_mode")   -- let it stack instead
```

The log line `* dead_air_x64: N campaign checkbox(es) made exclusive` on
opening the screen is how you check what joined. The options column (easy,
hardcore, rerum, good weapons, good loot) is deliberately not listed - those
are modifiers and stay multi-select; note their keys carry `_mode` too, the
suffix proves nothing.

### World rules - what a mode keeps of the original game

A story mode usually wants its world to itself. `[world]` in the manifest says
what of the ORIGINAL game the module's mode keeps, where the player may go and
which ways start closed.

```ini
[world]
original_npcs   = false   ; traders, story characters, squads the game placed by story id
random_stalkers = false   ; the simulation's stalker squads: placed at the start, respawned
mutants         = false   ; the simulation's monster squads
npc_quests      = false   ; squad leaders' jobs ("got any work?")
story_quests    = false   ; tasks of named characters and the storylines
player_choice   = random_stalkers, mutants     ; checkboxes on the new-game screen, three at most
levels          = l03_agroprom                 ; where the rules apply; absent = everywhere
area            = l03_agroprom, l03u_agr_underground   ; the only levels the player may reach
locked_levels   = l03u_agr_underground         ; every transition on these starts closed
locked          = agr_level_changer_to_garbage ; these level changers start closed
```

- **A rule changes only on an explicit no** (`false`, `0`, `no`, `off`); a
  rule left out, or garbled, keeps the game as it is. The section being there
  is what declares a world.
- **Resolved once per NEW game** from every module that applies (its mode is
  on), with the player's choices where the author offered them (the new-game
  screen writes `[character_creation] new_game_xmsw_<rule> = 1|0`; the keys are
  cleared after the load, like the game's own). The screen shows the offered
  rules of the module mode picked in its dropdown - with none picked, those of the
  modules built for the plain game - as checkboxes in the options column, ticked
  as the author set them; `xms.world.choices(<mode id>)` is what it asks. The result is kept in the
  save's `.scov` (engine blob `0x584DFF02`): a save plays in the world it was
  started with, whatever the modules say later, and a save without the blob -
  every save made before, or on a mode without a world - plays the stock game.
- **Several modules:** a rule is off on a level when any applying module turns
  it off there (its `levels`, or everywhere); areas, locked levels and locked
  changers are united. A quest's `world.rule` overrides a rule for the whole
  world until `default`.
- **Nothing of the game is rewritten.** The spawn composer takes the original
  population the mode does not keep out of the new game's spawn in memory,
  BEFORE any module op runs - a module's own objects are never "the original
  game". Classification: a squad section with a `story_id` is an original
  character, a `monster*` faction a mutant, the rest random stalkers. (The life
  of the world asks more: such a squad is of a story for it only when something
  asks for that id, [`LIFE.md`](LIFE.md), 5.) What the
  game's SCRIPTS create - the first population of a new game, story effects - is
  filtered by `xms_world.script` with the same rules (a story effect creating a
  random squad is a story beat and passes). The life of the world asks the same
  of every line a terrain has before anybody is born by it.
  Jobs and story tasks are hidden by dialog preconditions Refined appends to
  the base dialogs (`patch\dead_air_x64_world.xmlp`: `xms_world.allow_npc_quests`
  and `allow_story_quests`); a talk already running is never cut.
- **Transitions:** a closed level changer is disabled with its own message
  (`st_xms_transition_closed`). What decides, in this order: a way a quest
  opened (`world.transition`) is open; a way `locked` is closed; a way on a
  `locked_levels` level is closed; a way leading out of the `area` is closed.
  Every level change reaches the server through
  `CALifeUpdateManager::change_level`, where a destination outside the area is
  refused too - a scripted jump cannot leave it either, except to a level a
  quest-opened changer leads to. The developer's `jump_to_level` ignores the
  area (QA must reach anything).

**The Player Start** is a spawn op of its own:

```ini
[obj:player_start]
op        = start
level     = l03_agroprom
position  = -144.2,-5.8,73.9
direction = 0,1.57,0      ; the actor's heading, like any op's direction
```

On a new game the actor spawns there - one level load, no teleport - and the
faction start the new-game screen asks for never happens. The game's faction
script (`ui_mm_faction_select`) asks for that jump on every update until the
level changes; `xms_world.script` holds it while a module's start stands (the
engine drops one that still gets through, until the start settles), and without
a start it lets the first request go and holds the repeats of a refused one. On
`fake_start` nothing is held - there the jump is the way into the game. The first
module that places a start wins; a second one is logged as a conflict and ignored.

**The start kit** replaces what the new-game screen hands out - the faction's
loadout, the extra kits and, when the author says so, the perks:

```ini
[start_kit]
money        = 1          ; absent: the money the screen gives stays
perks        = false      ; absent or true: the perks picked on the screen stay
device_torch              ; a bare section is one of it
wpn_knife
bandage      = 2          ; section = N is N (ammo: boxes)
```

- **The section being there declares the kit**; an empty one starts the player
  with nothing. The format is the game's own `plugins\faction_loadouts.ltx`.
- **A NEW game only.** `new_game_faction` of `[character_creation]` is how the
  game itself knows one (`ui_mm_faction_select` reads it and clears it), so no
  loaded save is ever touched.
- **The inventory becomes exactly the kit** on the first update, after the
  screen's own `on_game_load` has given its loadout and before the first quest
  runs - an item a quest gives at its start stays (`xms_world.script`). What the
  player already holds of the kit stays where it is (the knife keeps its slot),
  the rest is released and only the shortfall is created; nothing is announced.
- **Never part of it:** the PDA (any `D_PDA`), the bolt, and Dead Air's scripted
  props - the ones its Azazel mode never moves either. A section the game does
  not have is left out with a log line instead of stopping the game.
- **Several modules:** the first one in the load order that declares a kit wins;
  a second one is logged and ignored. A kit needs no `[world]`.

**Module patrol paths** - what an order, a behaviour step or a quest walks -
ship in the spawn layer and are registered as the level's patrol paths when the
level loads:

```ini
[path:agr_gate_walk]
level  = l03_agroprom
points = 3
p0 = -140.0,-5.5,70.0
p0_name = wp00|a=patrol   ; optional, the stock point annotations
p0_flags = 1              ; optional
p1 = -130.0,-5.5,70.0
p2 = -130.0,-5.5,60.0
links  = 0-1:1, 1-2:1, 2-0:1   ; from-to:probability
mode   = my_campaign      ; optional, as on any op
```

A module's path is registered as `<module>.<name>`, so two modules that both
draw `patrol_1` walk their own; the plain name points at it too while nobody
holds it - the level, or a module registered before. A graph of the module
names its path plainly and reaches its own first; another module's is named in
full. A point more than 15 m from the navmesh refuses the path - a module path
never replaces the game's.

**A placed stalker's standing order** rides in its custom data, and the orders
runtime adopts it once, the first time the NPC comes online:

```ini
[xms_order]
order    = patrol          ; guard | patrol | wander | follow
route    = agr_gate_walk   ; patrol: a patrol path
look     = agr_gate_look   ; guard: a path the post watches
radius   = 20              ; guard: the post; wander: the area around the spawn
move     = run             ; patrol / wander
target   = actor           ; follow: actor or a story id
distance = 3               ; follow
hostile  = true            ; an enemy of the player from the start
```

**A placed stash** is an `inventory_box` (the visible box is level geometry,
the stash its invisible case at the same place). Every inventory box of the
world is one the game may fill with a random stash's loot, and one the
stalkers who search stashes walk to; a box says otherwise in its custom data:

```ini
[xms_stash]
random = false   ; no random stash's loot is ever put in it
loot   = false   ; no NPC searches it or takes what is in it
```

A key left out, or a box without the section, is `true`: it is a box like
any other, as before the section existed. A quest finds a placed stash by the
name its object has in the module's scene (`{ name = "<object>" }`): the spawn
composer names it `<module>.<object>`, and the module's own is found first.
A stash needs no story id.

While the game runs, quests change all of this: `world.transition`,
`world.area`, `world.rule`, the condition `transition_open`, and the `order.*`
kinds (NQ_RUNTIME.md section 16). Lua: `xms.world` (`keep`, `set_rule`,
`in_area`, `area_level`, `transition_lock`, `level_lock`, `transition_open`,
`declared`, `describe`, `choices`, `rules` - the keys of the rules, since 1.7.1;
`xms.world_api = 1` when present). Console:
`xms_world` shows the state; `xms_world lock|unlock <changer>`,
`close|open <level>`, `area_add|area_remove <level>`,
`rule <key> keep|remove|clear` change it.

### A module's characters

A module's own NPCs are `.npcasset` files, one per character, anywhere in the module. They are
all it ships: the game reads them when the configs come up and makes the rest itself.

```lua
return {
  npc = 1,
  id = "guide",                                 -- a-z 0-9 _; the file name when left out
  base = "guard",                               -- another character of the module to start from
  abstract = false,                             -- true: a template, never a character in the game
  name = { rus = "Проводник", eng = "Guide" },  -- or one string; a language that is missing: LOCALIZATION.md
  bio = "...",
  community = "stalker",                        -- stalker when unset
  visual = [[actors\stalker_neutral\stalker_neutral_1]],
  icon = "ui_inGame2_neutral_2",
  start_dialog = "my_dialog",
  spec_rank = "novice", rank = 300, reputation = 0,
  money = { min = 100, max = 500, infinite = false },
  supplies = { { section = "medkit", count = 2 }, "bread" },
  squad = false,                                -- no one-man squad section
  life_class = "household",                     -- the life_* keys, see "The life of the world"
  trade = { ... },                              -- see below
}
```

- **It is data.** The file is read before any Lua state exists and nothing in it runs: strings,
  numbers, booleans and tables only. A concatenation, a sum or a call leaves the character out,
  with a line in the log.
- **`<module>_<id>` is the character's name in the game**: the spawn section (`[<module>_<id>]:stalker`,
  so `spawn.object` and `alife():create` take it), the `character_profile` and the specific
  character; `<module>_<id>_squad` is its one-man squad for `spawn.squad`.
- **`base`** inherits every field the character does not set, through a chain if need be. Kits are
  merged: a repeated section takes the new count and keeps its place, `count = 0` takes an inherited
  row away. A trader's `trade` is inherited or replaced as a whole; `trade = false` takes it away.
- The profile names the character outright, so the engine cannot pick another one of its class;
  `community`, `rank` and `reputation` are always there, because the engine asserts on them.
- What the module's overlays and patches say about those sections still counts: they are applied
  after the characters.
- `npc` is the format's version; a file without it is version 1. A character made for a newer game
  (`npc` above the one this game reads) is left out with one line,
  `! <module>\<file>: made for a newer game (version N, this game reads up to M)`; an older version is
  read through the reader's steps (the version rule of
  [a module's models, textures and sounds](#a-modules-models-textures-and-sounds)).
- A character the game cannot use - no name, no visual, a broken base aside - is left out and the log
  says why, instead of stopping the game. `$app_data_root$\xms_generated\` holds what the game made
  for its own loaders: a cache, rewritten when it changes, never part of a module.

### Traders of a module's characters

A module's character may keep a shop: what it sells and buys, its stock and its
prices, written in the character's `.npcasset` as `trade = { ... }`. The game turns it into its
own trade format and names it in the character's spawn section:

```ini
[my_mod_barkeep]:stalker
character_profile = my_mod_barkeep
xms_trade         = misc\trade\my_mod\barkeep.ltx
```

- The config is the stock one `trade_manager.script` reads - `[trader]` with the buy and sell
  conditions, `buy_supplies` and `discounts` - under `configs\misc\trade\<module>\<id>.ltx`, a
  folder of the module's own. What the trader does not sell or buy is switched off item by item
  (a bare key), category by category of `trade_presets.ltx`; its stock is always for sale; the
  prices go through `discounts`, the scale the game's own traders use over the single-item
  factors of the presets.
- **Any logic, one shop.** The stock logic takes a trader's config from the logic the NPC runs
  (`[logic] trade = ...`) and falls back to `trade_generic.ltx`, and the logic a module hands an
  NPC - a standing order, a behaviour step, a smart terrain's job - never carries that line.
  `xms_characters.script` therefore wraps `trade_manager.trade_init`: an NPC whose section, or
  whose profile (a stalker placed in a level with the character's profile), has `xms_trade`
  trades from that config whatever logic started the trade. Everybody else is untouched, so a
  game without such characters behaves exactly as before.
- The talk window's Trade button stays the stock one (`xr_meet`'s `trade_enable`).
- **Restock on an event.** The stock restocks by time only: the trade manager keeps a resupply
  clock per NPC id in the actor's storage (`<id>_resupply_time`) and rolls the stock anew at the
  first trade after `resupply_timeout`. The NQ action `trade.restock` (`xms_characters.restock`)
  clears that clock, so the next trade restocks at once - a quest ties a shop's refresh to a
  night that begins or a caravan that came, and the restock hours stay a fallback.

### Patches of any config

A `.ltxp` patches the system config (`system.ltx` as composed) until it says otherwise:

```ini
[wpn_ak74]
+ammo_class = ammo_9x18_pmm        ; reaches wpn_ak74_kobra, wpn_ak74_ps01 and what inherits from them

#file misc\death_generic.ltx       ; what follows patches that config
[item_count]
my_mod_sil = 0, 1

#file misc\trade\trade_presets.ltx ; every trader's file includes it
[merchant]
my_mod_sil = 1

#file                              ; back to the system config
[my_mod_tuning]
k = 1
```

- **A change reaches what inherits.** A section remembers the parents it names (`[child] : a, b`)
  and which keys are its own lines. When a module changes a key of a section - a line of its
  overlay merged into it, a `.ltxp` directive, an item, a table - every section that inherits that key from
  it takes the change: a section that does not say the key itself and that no later parent gives
  it to (`[x] : a, b` takes from `b` what both have), through a chain as well. A key taken away
  (`!key`) falls back to an earlier parent's value, or goes. A key a module's directive set or took
  away on a section is that section's own from then on. `[section] : parents` on a section that
  exists still leaves its parents as they are, and the ledger gets one row, for the section the
  module changed. Before this a section copied its parents' keys when it was read, so a patch of a
  parent never reached its children: `+ammo_class` on `wpn_ak74` left every scope variant as it was.
- **An inventory icon is one thing**: `icons_texture` and the rectangle on it (`inv_grid_x`, `inv_grid_y`). A
  section that states its own rectangle keeps its texture when a parent's texture changes - an item given a
  picture of its own (its icon on the module's atlas) leaves its variants with their own icons as they were.
- **`#file <path>`** sends the directives after it to the config of that path under `configs`
  (case and slashes do not matter); `#file` alone goes back to the system config. The operators are
  the same. A key after a `#file` and before a header changes nothing, as one before any header.
- **Every ini that reads the file by its name gets the patch** - opened by itself (a script's
  `ini_file("misc\\death_generic.ltx")`, an engine reader) or pulled in by another file's
  `#include` (masks too) - once it has been read whole, with the inheritance above: a line added to
  `[base]` of `death_items_by_communities.ltx` reaches every community that inherits `[base]`, one
  added to `trade_presets.ltx [merchant]` every trader's `[..]:merchant`. Modules apply in their
  load order, each module's directives in the order they are written.
- A `#file` naming a file the system config itself is read from (`weapons\w_ak74.ltx`) is a patch
  of the system config, applied with the module's other directives; another ini reading that file
  gets it too.
- **A config the game writes is read as written**: an ini opened for writing, or a script's
  `ini_file` made writable (`set_readonly(false)`, what `ini_file_ex` does to save), never carries
  a module's patch into the player's file; `save_as` of one opened for reading writes the file's
  own lines too, and the ini goes on without the patches. An ini made from a string
  (`create_ini_file`, custom data) or from bytes already in memory is never patched.
- **A config opened before the modules' configs come up** is patched when they do only when it is
  one the game holds for the whole session - the system config, `game.ltx`, the engine's own
  settings. Nothing else is opened that early; a reader added there later reads the file as written.
- The log says what is kept, `* XMS: <n> patch op(s) of <f> other config file(s) kept for when
  they are read`, and what each ini took, `* XMS: <file>: <n> patch op(s) of modules applied, <s>
  skipped` (a script reads a file once a session). The ledger and `xms_why` name the file: `xms_why
  death_generic` answers `misc\death_generic.ltx: item_count.my_mod_sil` with the module and what it
  does.
- The game's own overlays (`dead_air_x64_ai.ltx`, `dead_air_x64_pda3d_items.ltx`,
  `dead_air_x64_animations.ltx`, `dead_air_x64_life.ltx`) are in before the module stage: a module patches and inherits
  their sections like any other of the game's. So are the keys the game sets on its own sections
  (`dead_air_x64_aim_zoom.ltx`, `dead_air_x64_lamps.ltx`): a `#file` naming either is a patch of
  those sections.

A game that does this states `config-file-patches` in its version resources' `EngineAbilities`;
an older one reads every `#file` line as a line it ignores and applies what follows to the system
config, and leaves the sections that inherit a changed one as they were read.

### The data of the engine

What the engine decides by itself - how long a flash of lightning lives, how well a wall of concrete muffles, how deep
a boot sinks in mud - stands in `gamedata\configs\engine\<subject>.ltx`, in sections that begin with `engine_`. They are read into the
system config before the modules, so a module changes a key of theirs as it changes any other: by a section in
`gamedata\configs\xms\*.ltx` or by a `.ltxp`, with the lines it wants to differ and no others.

```ini
; gamedata\configs\xms\my_storms.ltx
[engine_lightning]
hidden_share = 0.1            ; of the discharges stays in the cloud, 0.4 in the game
```

- [`DATA.md`](DATA.md) lists the files and what each decides. The comment beside a key says its unit and what it does.
- A property of one thing stands in the section of that thing - a weapon, a creature, an anomaly - and goes before the
  engine's: a change meant for one weapon belongs to its section.
- A module never carries a file of `configs\engine` itself. The next version of the game adds keys to it, and a key that is
  missing stops the start with its name; so does a value out of the bounds the engine can work with.
- The sections are read once, at the start of the game. A script reads them as any other:
  `system_ini():r_float("engine_lightning", "hidden_share")`.
- `xms_why engine_lightning` names the module a value comes from.

### A module's items

A module's inventory items are `.itemasset` files, one per item, anywhere in the module. One is a
NEW item or a CHANGE of an item that exists - the game's, or another module's. The game reads them
when the configs come up and makes the sections, the strings and the use scene itself. An item says
what the item is: who sells it, who carries it and what makes it are
[files of their own](#a-modules-traders-loot-and-recipes).

```lua
-- a new item
return {
  item = 1,
  id = "sil_diy",                       -- a-z 0-9 _; the file name when left out
  section = "wpn_sil_diy",              -- "<module>_<id>" when left out
  base = "wpn_sil_pbs1",                -- or a list: `[section] : a, b`
  name = { rus = "...", eng = "..." },  -- or one string for every language
  description = { rus = "..." },
  icon = { texture = [[ui\my_icons]], x = 3, y = 0, w = 2, h = 1 },
  set = { cost = 1200, inv_weight = 0.4, visual = [[dynamics\weapons\wpn_sil\wpn_sil_diy]] },
  hud = { base = "wpn_addon_silencer_hud", set = { item_visual = [[...]] } },
  sections = { { name = "wpn_sil_diy_sounds", base = "base_sounds", set = { snd_shoot = [[weapons\sil\diy_shot]] } } },
  scene = { like = "vodka", time = 7200, fit = "cut" },
}

-- a change
return {
  item = 1,
  edit = "wpn_ak74",
  set   = { snd_shoot = [[weapons\ak74\ak74_shoot]] },
  unset = { "snd_shoot1" },
  add   = { ammo_class = { "ammo_5.45x39_ap" } },
  drop  = { ammo_class = "ammo_5.45x39_fmj" },
  hud   = { set = { hands_position = { 0.02, -0.01, 0.1 } }, unset = { "anm_bore" } },
}
```

| Key | Takes | What the game makes of it |
|---|---|---|
| `item` | integer | The format's version, 1. A file without it is version 1. |
| `id` | string | A new item's id: `a-z 0-9 _`, not starting with a digit, up to 48. The file name (lower case, anything else `_`) when left out. |
| `section` | string | A new item's section: `a-z 0-9 _ . -`, under 64 characters (a save reads a section into 64). `<module>_<id>` when left out. |
| `base` | string or list | A new item's parents, `[section] : a, b` - a later one wins over an earlier one. A section of the game, of a module loaded before, or of another item of this module (it waits for that one). |
| `abstract` | boolean | A template: its section with `set`, `unset`, `add`, `drop` and nothing else - no strings, icon, hud, sections or scene. |
| `edit` | string | Instead of `id`, `section`, `base`, `abstract`: the section the file changes. |
| `name`, `short_name`, `description` | string or `{ lang = text }` | The strings `<section>_name`, `<section>_short`, `<section>_descr` in `configs\text\<lang>\<module>_items.xml` (published like the characters' tables: in the languages the text names, one string in every language of the game), and `inv_name`, `inv_name_short`, `description` naming them. `short_name` left out: `inv_name_short` is the name. Left out altogether: the base's (a new item) or unchanged (a change). A string id that exists is named with `set = { inv_name = "st_x" }`. |
| `icon` | `{ texture, x, y, w, h }` | `icons_texture` (left out: taken away, the game's atlas), `inv_grid_x`, `inv_grid_y`, `inv_grid_width`, `inv_grid_height` (`w`, `h` left out: what the section has), in cells of 50 px. A picture (`"icons/x.png"`, `{ file = ... }`) is what a module build turns into this form: the game passes it by with one line, `! XMS: [<module>] <file>: the icon names a picture, which only a built module turns into a texture - the item keeps the icon it has`. |
| `set` | `{ key = value }` | The section's keys: a string as written, a number without needless decimals, `true` / `false`, a list (`{ a, b }`) as `a, b`. |
| `unset` | list of keys | Taken away. |
| `add`, `drop` | `{ key = member or { members } }` | Members added to (when not there) or taken out of a comma list, as `+key` and `-key` do. |
| `hud` | `{ base, set, unset, add, drop }` | A new item: `<section>_hud` over `base` (left out: over the hud section its bases name), and `hud = <section>_hud` unless `set.hud` says otherwise. A change: the changes go to the section the item's `hud` names once its `set` is applied; `base` is refused there. |
| `sections` | list | `{ name, base, set, unset, add, drop }` makes a section (`a-z 0-9 _ . -`, it must not exist; its `base` is a section that is there or one the item makes before it - its own, its HUD's, an earlier row's); `{ edit, set, unset, add, drop }` changes one that exists. |
| `scene` | string or table | `items\items\animations_settings.ltx [<section>] : <like>` (the string is `like`); `sound`, `camera`, `time`, `helmet`, `anm`, `hud_anm` are its `snd`, `cam`, `tm`, `helm`, `anm`, `hud_anm`. With `hud = { base, set, ... }` the scene's own HUD section `item_ea_<section>_hud` in the system config, and `anm = item_ea_<section>` unless `anm` is written. `camera = ""` is a scene that moves no camera, whatever the scene it is like moves. A hands cycle longer than `time` is hurried to fit it; `fit = "cut"` keeps the cycle's own pace and ends it with the scene. `set = { key = value }` writes further keys of the scene's section as they are: what a module's own scripts read of a scene. |
| `editor` | table | Passed by, like every key the game does not read. |

- **The two forms of a placement key**: a HUD section's `hands_position`, `hands_orientation`,
  `aim_hud_offset_pos`, `aim_hud_offset_rot`, `gl_hud_offset_pos` and `gl_hud_offset_rot` are read plain on a
  4:3 screen and with `_16x9` on a wide one. A section that has one form alone - tuned on one kind of
  screen - is read by that form on both; the game stops only when neither is there. A use scene's
  HUD section reads its `hands_position` and `hands_orientation` the same way, and may leave them
  out: the hands then stay where the motion puts them. `gl_hud_offset_pos` and `gl_hud_offset_rot`
  left out are those of the aim.
- **The sights of each scope**: `scope1_hud_offset_pos` and `scope1_hud_offset_rot` to
  `scope6_hud_offset_pos` and `scope6_hud_offset_rot`, plain or `_16x9`, stand in for
  `aim_hud_offset_pos` and `aim_hud_offset_rot` while that scope is on: the number is its place in
  the weapon's `scopes_sect`, and a weapon made with a scope has number 1. Sights of different
  heights then come to the eye on one HUD section. A key left out is that of the aim, and aiming the
  grenade launcher is by `gl_hud_offset_*` whatever scope is on.
- **Leaning out**: `lean_hud_offset_pos` (metres) and `lean_hud_offset_rot` (radians, like
  `aim_hud_offset_rot`), plain or `_16x9`, are where the item goes in front of the eye at a full lean
  to the right, on top of everything else; a left lean mirrors them (x of the position, the turn
  about the vertical and the roll). They follow the head as it leans and fade out while the item
  is raised to aim, so the sights stay put. Left out or `0,0,0` - what every config the game ships
  says - the item stays as it was.
- **In front of a wall**: a firearm that is too long for the room in front of the eye is drawn back and
  its barrel turns up (the Game tab's Weapon reacts to walls, `hud_wall_reaction`). It works for every
  weapon class except knives and binoculars, with values taken from the weapon: a HUD section needs no
  key. Four optional keys of the HUD section override them:
  - `wall_reaction = false` - the weapon does not react;
  - `wall_reach` (metres) - the distance from the eye to the muzzle; left out, the fire point as the
    weapon is held at the moment, or the bounds of the model when `fire_point` says nothing;
  - `wall_push` (metres) - how far the grip goes back at most; left out, half of what the grip is
    farther than 0.2 m from the eye, between 0.04 and 0.18;
  - `wall_turn` (degrees, 65) - the turn the barrel comes near to but does not pass, up to 90; a
    negative value turns the barrel down, 0 leaves the push alone.

  `nearwall_dist_min`, `nearwall_dist_max`, `nearwall_target_hud_fov` and `nearwall_speed_mod` of the
  item's own section are read as before and narrow the HUD field of view near a wall for the items the
  motion does not serve: knives, binoculars, a weapon with `wall_reaction = false`, and every weapon
  when the player turns the option off. A weapon that reacts to walls keeps its field of view.
- **Sprint transitions**: a HUD section may carry `anm_idle_sprint_start` and `anm_idle_sprint_end`,
  followed by the suffix of the sprint cycle they belong to (`anm_idle_sprint_w_gl` takes
  `anm_idle_sprint_start_w_gl`, `anm_idle_sprint_empty` takes `anm_idle_sprint_start_empty`). The
  start clip plays when the item's sprint cycle would begin, the end clip when another idle cycle
  takes over from the sprint; when it is over, the idle cycle the movement calls for at that moment
  plays. Only a clip that stops at its end counts as a transition; without one the cycles change as
  before. Shooting, reloading or anything else that leaves idle ends the sprint as far as the
  transitions go.
- **Cycle changes**: when the movement picks the cycle already playing (another direction, the walk
  key) it runs on instead of starting over; crouching or walking while on the move picks the
  cycle again. A looping cycle that takes over from another one starts at the moment whose pose and
  motion are nearest the hands as they are, and the pose the hands were in passes into it within
  0.2 s, for every section, nothing to add. A shot, a reload and a draw start as their files say.
- **The sway of the hands**: the inertia keys of a HUD section hold as they did.
  `inertion_origin_aim_offset` and `inertion_tendto_aim_speed` hold in the sights; the pitch offsets
  fade out there. In the sights the hands sway about the eye, so the sights stay in line with it.
- **The moments of a motion**: when, within a motion of an item in the hands, the thing it is for
  happens, and from when on the player may cut the rest of it short. `marks_<motion>` of the HUD
  section speaks of the motion `anm_<motion>`; the numbers are parts of its length, 0 to 1:

  ```ini
  [ak74_hud]
  marks_reload        = act 0.62, sprint 0.65, fire 0.8
  marks_add_cartridge = act 0.5, fire 0.55
  ```

  - `act` - the rounds are in the magazine, a shell is in, the blade strikes, the grenade leaves the
    hand. A reload interrupted after it keeps the rounds. Named more than once, a blade strikes and a
    shell goes in as many times; a magazine is filled and a grenade is thrown by the first.
  - `fire`, `aim`, `reload`, `sprint` - from here on that action of the player ends the motion at once
    and goes ahead. An act that has not come yet comes first.
  - `length <seconds>` - how long the state lasts when the hands have no such motion; left out, 0.1 s.

  A motion that names no act has it at its end, and one that names no window runs to its end, so a
  section without these keys plays as it always did; the length of a motion never changes. The same
  words may name marks of the motion itself in its `.omf`, for a motion the section says nothing of.
  A mark in the `.omf` lies in the time of the file: a motion played faster, by its own speed or by
  the section, acts sooner. Fire pressed while a shell is on its way in ends the loading once that
  shell is in.
  In the swing of a knife and the throw of a grenade a mark by any other name is an act too.
- **A key pressed a moment early**: fire, aim or reload pressed within 150 ms before the item is free
  is acted on as soon as it is. Nothing to add.
- **Left-handed**: the Game tab's Left-handed option (`hud_left_handed`) mirrors the whole hud: the
  hands, the weapon in the left hand, the detector and other items in the right, shells, throws,
  lean and the actor's shadow with them. The 3D PDA's screen and every hud UI canvas (an item's
  `hud_ui_*`, the Elite detector's) read as they are. A mod's PDA screen shader can read the
  mirror from `hud_mirror.x` (-1 mirrored, 1 not), as `model_pda_screen.ps` does.
- **The order**: per module, in the load order, its characters, then its items - the new ones
  first (one whose base is another new item of the module waits for it), then the changes in the
  order of their paths - then its traders, loot tables and recipes, then its
  `gamedata\configs\xms\*.ltx`, then its `.ltxp`. What a module's
  own overlays and patches say of an item still counts. A section an item made that the module's
  own overlay defines again is merged, the file's keys winning, with one line, `! XMS: [<module>]
  section [<name>] is defined by an item and by <file>: the file's keys win`, instead of the stop a
  section defined twice in one layer is. The same holds, with nothing said, for a scene's HUD
  section and for `[xms_craft]`, which the module's recipes fill: the module's overlay adds its own
  rows to it.
- **The order of paths** is one everywhere a module's files are taken in turn (items, overlays,
  patches, characters): the paths compared byte by byte as the game reads them, their ASCII letters
  lower-cased and `/` between folders. So `items\weapons\ak` comes before `items\weapons2\ak`, and
  `B.itemasset` after `a.itemasset`; of two changes of one key the later path wins.
- **A name is cut, never trusted**: a parent a patch or an overlay names is read up to 511
  characters (a longer one names no section, and the block is skipped like any unknown parent); a
  list a module grows has no limit of its own.
- **Through the config's own calls, never through text**: a value never meets the text reader's
  comment and quote rules. Everything an item writes carries the module's layer and reaches the
  sections that inherit it (`add` on `wpn_ak74` reaches the scope variants); `scene` is a patch of
  the scenes' config, as `#file` makes one.
- **Nothing is defaulted that the base gives**: an author starts from a base of the same kind that
  works and writes the difference. An item the game would stop on (a key a class requires that the
  base does not give) stops it the way a hand-written section does; the authoring side checks that.
- **A refused item stops nothing**: one line, `! XMS: [<module>] <file>: left out - <why>`, for a
  new item without a base, an unknown base, a change that also names `id`, `section`, `base` or
  `abstract`, a change of a section that is not there, a new section (or `<section>_hud`, or a
  section of `sections`) that exists already, a section that is not `a-z 0-9 _ . -` or is 64
  characters or longer, a key that is no name, a value that holds a line break or is no value;
  a file that is not data says its line, and one made for a newer
  game `! <module>\<file>: made for a newer game (version N, this game reads up to M)`, as every
  asset reader of the game does. The log sums it up: `* XMS: [<module>] <n> item(s) read from the
  module (<new> new, <changes> change(s))`.

A game that does this states `item-assets` in its version resources' `EngineAbilities`; an older
one never looks for the files.

### Parts of an object

What a thing does by itself on the ground is no privilege of the four artefacts that used to do it.
A section of any object names what it does, beside what its class does:

```ini
[my_restless_stone]:af_base
object_parts = levitation, discharge
jump_height = 0.6
impulse_threshold = 5
particle = anomaly\discharge
```

| Part | What it does | Its keys |
|---|---|---|
| `rolling` | Rolls about: every so often, four times out of ten, a push along the ground. | `time_to_update` (ms, 1000), `impulse_min` (45), `impulse_max` (90) |
| `levitation` | Is pushed up while something is closer under it than `jump_height`. | `jump_height` (metres, 0: does nothing) |
| `discharge` | A hit with an impulse over the threshold does not push it: it answers with an effect. Glows where it appeared until somebody takes it. | `impulse_threshold` (10), `particle`, `spawn_particle` (`anomaly\galantine`) |
| `leaping` | Such a hit, with somebody alive around, charges it: it leaps at one after another until the energy is spent, and nobody picks it up meanwhile. | `impulse_threshold` (10), `radius` (metres, 10), `strike_impulse` (15: the push of a leap and what it costs), `energy_max` (1500), `energy_decrease_speed` (a second, 1.1), `particle` |
| `fragile` | Breaks to pieces of a hit of more than 0.1 and is gone. | `break_particles`, `break_sound` |
| `seats` | Can be sat on, by the player and by an NPC. | below, "Seats" |
| `chassis` | Goes on wheels or on tracks, by an engine of its own when it has one. | below, "Vehicles" |
| `turrets` | Carries weapons on turrets of its model, which a gunner in a seat or a script aims and fires. | below, "Weapons on an object" |

- The keys stand in the object's own section, under the names they have always had there, and each may be
  left out. Two parts that read one key read the same line.
- The artefact classes have theirs without the key: `AF_MBALL` rolls, `AF_GRAVI` and `ARTEFACT` levitate,
  `AF_BGRAV` and `AF_NEEDL` levitate and discharge, `AF_BAST` leaps. A name such a class has already is
  not taken twice.
- The body is what they push: a part does nothing for an object that is carried, or that has none.
- A name that is no part is said in the log and left out: `! [<section>] object_parts: there is no part
  '<name>', the object is made without it`.

A game that does this states `object-parts` in its version resources' `EngineAbilities`; an older one
passes the key by.

### Seats

A seat is no privilege of a car. `object_parts = seats` lets the player and any NPC sit on any object of the
level - a cart, an aircraft, a creature -; a car, a turret (`WP_STMGN`) and a holder object (`O_HLDR_S`) have the part
without the key. An object has as many seats as it lists, each with a section of its own; without the list it has one,
described by the object's own section:

```ini
[my_truck]:vehicle_kamaz
seats = my_truck_driver, my_truck_mate, my_truck_gunner

[my_truck_driver]                       ; what is not said is what the class and the model say

[my_truck_mate]
seat_bone = bone_cabin
seat_offset = 0.7, 0.4, 0.1
seat_pose = sit_idle_0, idle_0
camera_first = car_firsteye_cam

[my_truck_gunner]
seat_role = gunner
seat_offset = 0, 1.6, -1.2
exit_points = 0, 0, -4
```

| Key | What it says |
|---|---|
| `seat_role` | `driver` moves the object, `gunner` aims and fires a weapon of it, `passenger` (the default) does neither. A driver moves what has a chassis with an engine ("Vehicles"): a car, or any object with the part. The driver's seat of anything else - a turret, an aircraft, a creature, a cart that is pushed - is a passenger's, with a line in the log. So is a gunner's seat that no weapon is left for ("Weapons on an object"). |
| `seat_turret` | The weapon a gunner is at, by its section in the `turrets` of the object. Left out: the first one that no seat names and no seat before his has. |
| `seat_bone`, `seat_offset`, `seat_angle` | Where he sits: a bone of the model (left out: its origin), metres from it, and the heading, the pitch and the bank in degrees. Without any of the three he stays where he stands, as a turret's gunner does. |
| `seat_shown` | `on`: the one who sits is seen from the outside. |
| `seat_pose`, `seat_pose_left`, `seat_pose_right` | Motions of his body, a list each: the first one his model has is played, the other two while the controls are turned to that side. |
| `seat_hand_left`, `seat_hand_right`, `seat_foot_left`, `seat_foot_right` | Where his hand or his foot is whatever the motion says: a bone of the object and the place in its frame, `bone_steer, -0.18, 0.02, 0` - metres, and three more numbers for the heading, the pitch and the bank in degrees; without them it is turned as the motion has it. The place is that of the bone `bip01_l_hand` (`bip01_r_hand`, `bip01_l_foot`, `bip01_r_foot`) of his model. What is held goes with its bone: a hand on the bone of a steering wheel turns with it. A hand that carries something keeps to that. |
| `seat_wheel_pace`, `seat_pedal_pace` | How fast the steering wheel turns and a pedal goes down, in shares of the whole way a second: a key is up or down, and the wheel needs time for it. A foot is off a pedal at once. Left out, or 0: both are at once where they are wanted. |
| `seat_damage_share` | How much of a hit on him comes through to him, 0 to 1; 1 when left out. |
| `allow_weapon` | `on`: his hands stay free for what they carry; otherwise, in a car as well, it is put away until he gets out. The PDA comes to his hands in the first view of a car all the same; in another seat without a weapon it is a window of the interface. |
| `lock_enter`, `lock_exit` | `on`: he does not get in, or out, until a script says so. |
| `use_action_hint` | A string id: what the player is told when he looks at the object. |
| `camera_first`, `camera_chase`, `camera_free` | The sections of the views: through his eyes, from behind the object, around it. A view that is not named is not offered; the first one is `actor_firsteye_cam` when nobody names it. |
| `camera_bone`, `camera_pos`, `camera_angle` | The point the views are made around, in the frame of a bone or of the object, and a turn of the first view in radians. |
| `exit_points` | Where he gets out: points in the frame of the object, three numbers each, the best first. `exit_pos` is one point, tried before them. |

- **Getting in.** The player uses the object and takes the empty seat he looks at. In a seat, `vehicle_next_seat` (X, LB
  of a gamepad) moves him to the next empty one and `vehicle_camera` to the next view.
- **Getting out.** The points the seat names are tried first, then the places beside the object, his own side before the
  others, then the top of it. A point counts when his body has room there, there is ground within three metres under it
  and no wall between him and it. With no such point he stays in the seat, and the player is told so. An object that is
  destroyed, or a creature that dies, lets everybody out wherever that is.
- **The pedals of a vehicle** are what their axis says: a trigger or a stick half way down gives half of the torque of the
  engine or of the brakes, a key gives all of it, and `throttle` and `brake` of an order do the same.
- **An NPC in a seat** does not think of a walk: he sits, his own weapon put away whatever `allow_weapon` says, looks at
  an enemy before him and does what the script orders. In a gunner's seat he turns the weapon to his enemy, or to where
  he saw him last, and fires in bursts while he sees him and nobody he would not shoot at stands in the line. He leads one
  who runs, holds his aim while the object drives and turns, and takes the nearest enemy he sees when the weapon cannot be
  turned to the one he has chosen. His model
  needs a motion of `seat_pose`; without one a person stands idle in the seat and a creature keeps the motion it had. Who
  is wounded, stands in a smart cover or is moved by an animation does not sit down. The seat of an NPC who has left the
  level is his again when he comes back within four metres of it.
- Who sits where is kept in the extension save (SAVE_COMPATIBILITY.md, component 3).

Scripts:

| Function of `game_object` | What it does |
|---|---|
| `attach_vehicle(object, force)`, `detach_vehicle(force)` | Into the first empty seat, the driver's before the others; out of the seat. Of anybody alive, not of the player alone. |
| `take_seat(object, index, force)` | Into this seat; the first is 0. True when he sits in it. |
| `leave_seat(force)` | Out of the seat. True when he is out. |
| `seat_index()` | The number of the seat he is in, -1 when in none. |
| `get_attached_vehicle()`, `get_current_holder()` | The object he sits on, and its `holder`. |
| `seat_count()`, `seat_occupant(index)`, `seat_role(index)` | Of the object: how many seats it has, who is in one (nil: nobody), and what the seat is for: `driver`, `gunner` or `passenger` (nil: there is no such seat). |
| `order_seat(order)` | What an NPC does in his seat until he is told otherwise. |
| `open_seat(index)` | Of the object: the door beside the seat opens, for an NPC who gets in or out; true when the way is open, at once where there is no door. An NPC who sets off shuts the doors. |
| `seat_place(object, index, place)` | Of who is to get in: true and `place`, a `vector` it writes to, is where he stands to do it, on the seat's `exit_points` first, then at the door beside it; false when there is no room beside the object. |

`force` passes the locks; a script never asks for room. The callbacks are `callback.attach_vehicle` and
`callback.detach_vehicle` of the one who sits. An order is a `seat_order`:

```lua
local order = seat_order()
order.throttle = 1                      -- 0 to 1; also brake, and steer (-1 left, 1 right): of a vehicle
order:press(seat_order.engine)          -- once: engine, lights, gear_up, gear_down, next_seat
order:hold(seat_order.fire)             -- until order:let_go(seat_order.fire): fire, handbrake
npc:order_seat(order)
```

**An NPC who drives** is told where to, and does the rest: he starts the engine, keeps to where the vehicle has room by its
size and by what it climbs, slows down for bends and for what he cannot see round, in the fog and in the dark, burns his
lights at night, brakes for whoever is on his way, goes round what stands there and turns in a lane too narrow for one arc.
He keeps to his restrictors like on foot. The functions work in a driver's seat and answer false anywhere else; the last word
holds, an order of `order_seat` among them, and out of the seat it is forgotten. Speeds are in metres a second, and 0 is as
fast as the vehicle goes.

| Function of `game_object` | Where he drives |
|---|---|
| `drive_to(place, speed)`, `drive_to(place, speed, ahead)` | To a place in the world, or as near to it as there is room; `ahead` is a wish for the way he looks there. |
| `drive_to_point(path, speed)` | To the first point of a patrol path, as `drive_to` does; the second one is what he looks at there. A path of a script that moves leads him along with it. False: the level has no such path. |
| `drive_along(path, speed)` | By the points of a patrol path from the nearest one on, without a stop, as an NPC walks one: by the weights of its links, back only where there is nowhere else. He stops at a point that leads nowhere, and passes over one he cannot get to. False: the level has no such path. |
| `drive_after(object, gap, speed)` | In the tracks of another vehicle, a creature or the player, on foot or in a seat, so many metres behind; he stands when that one does. |
| `drive_stop()` | He stops where he is and holds the hand brake. |
| `drive_state()` | `seat_driver.rests` (he was told nothing), `drives`, `is_there` (he is where he was told to and holds the brake), `no_way` (there is none now; he goes on once there is), `cannot_drive` (the vehicle does not go). |
| `drive_point()` | The number of the point of his path he was at last, -1 for none. |

```lua
local place = vector()
if npc:seat_place(car, 0, place) then   -- where he walks to first
    if car:open_seat(0) and npc:take_seat(car, 0, false) then
        npc:drive_along("esc_patrol_road", 12)
    end
end
```

#### The scheme of a driver

`vehicle` is a scheme of an NPC's logic like `walker`: he walks to a vehicle, takes a seat in it and, at the wheel, drives.
Danger, enemies, wounds and meetings come first while he is on his feet, as in every scheme.

```ini
[logic]
active = vehicle@road

[vehicle@road]                 ; the driver
vehicle = esc_patrol_uaz
seat = driver
crew = 3
path_drive = esc_patrol_road
speed = 40
on_signal = no_vehicle | walker@post

[vehicle@crew]                 ; his passengers and the gunner
vehicle = esc_patrol_uaz
on_signal = arrived | walker@post
```

| Key | Value |
|---|---|
| `vehicle` | The story id of the object with the seats, or `nearest`: the nearest one within `radius` metres (50) that has a seat for him - one that somebody drives, for a gunner any with a weapon to aim. Left out: what he sits in already. `vehicle_id` names it by its object id, for a section a script writes. |
| `seat` | `driver`, `gunner`, `passenger`, the number of the seat, or `any` (the default): the first one free. A seat somebody is on his way to is not free for the others. |
| `path_drive` | The driver drives along this patrol path, as `drive_along` does. |
| `path_goal` | He drives to the first point of this path, as `drive_to_point` does; a second point says which way he looks there. |
| `follow`, `gap` | He drives after the object of this story id, or after the player (`actor`), so many metres behind (12). `follow_id` names it by its object id. |
| `speed` | Kilometres an hour at most; 0, the default, is as fast as the vehicle goes. |
| `crew` | He sets off when so many sit in the vehicle, himself among them. Once he has, he drives on with whoever is left, after a load too. |
| `leave` | `true`: he gets out where the way ends, and stands beside the vehicle. |
| `def_state_moving`, `def_state_standing` | How he walks to the vehicle (`patrol`; `rush` to run) and how he waits (`guard`). |

A driver without `path_drive`, `path_goal` and `follow` sits at the wheel and holds the brake. The signals of the scheme, for
`on_signal`, are `seated` (he is in the vehicle the section names, in such a seat as it says), `arrived` (the way has ended;
who sits in the vehicle by this scheme then hears it with the driver), `no_vehicle` (for five seconds there has been no
vehicle, no free seat of that kind or no way to one, from a wrong seat of the same vehicle too) and `no_way` (for five
seconds the vehicle could not go on). After either of the last two he goes on trying until his logic turns to something else.

When the logic turns to another scheme, a driver stops the vehicle first and everybody gets out once it stands; who is
thrown out of his seat meanwhile goes back to it. A save in the middle of the way is no matter: he sits where he sat, and goes
on from the nearest point of his path. The locks of a seat (`lock_enter`, `lock_exit`) hold for the scheme.

A game that does this states `seats` in its version resources' `EngineAbilities`; an older one has the seats of
cars, turrets and holder objects alone, one each, for the player.

### Vehicles

A car (`SCRPTCAR`) is described in the user data of its model: `[car_definition]`, `[transmission_gear_ratio]` and
`[car_sound]`. Any other object with a body is a vehicle by `object_parts = chassis`, and a car or such an object may be
described in the configs instead, by the same keys: `chassis` names the section. The model needs no user data then.

```ini
[my_tractor]:physic_object
visual = dynamics\vehicles\my_tractor
object_parts = seats, chassis
seat_role = driver
seat_offset = 0, 1.2, -0.3
chassis = my_tractor_chassis            ; left out: [car_definition] of the model

[my_tractor_chassis]
driving_wheels = wheel_rear_left, wheel_rear_right
steering_wheels = wheel_front_left, wheel_front_right
breaking_wheels = wheel_rear_left, wheel_rear_right
engine_power = 60
idling_engine_rpm = 700
max_torque_rpm = 1400
max_power_rpm = 2100
max_engine_rpm = 2600
main_gear_ratio = 4.5
gears = my_tractor_gears
fuel_tank = 80
fuel_consumption = 1
break_torque = 0.02
engine_sound = my_tractor_sound

[my_tractor_gears]
R = 6, 0, 0
N1 = 7, 0, 2200
N2 = 3.5, 1100, 2600
```

A wheel is a bone with a joint of the type Wheel and a cylinder for its shape; the joint says where it hangs, how it is
sprung (`spring_factor`, `damping_factor`), how far it goes up and down and, for the ones that steer, how far they turn.

| Key | What it says |
|---|---|
| `driving_wheels`, `steering_wheels`, `breaking_wheels` | The bones the engine turns, the steering wheel turns and the brakes hold. A wheel steers as far as the limits of its joint let it: one named among the steering ones whose joint does not turn, as the last pair of a BTR, only rolls. A wheel may stand in all three; one that stands in none is in `wheels`. |
| `track_left`, `track_right` | The wheels of a track, from the first one to the last: they turn together. The track goes slower on the side the vehicle is steered to, and one that stands turns on the spot. `track_torque` is what it is turned with, in newton metres; left out, the most the engine gives a wheel. |
| `steer` | The bone of the steering wheel, which turns with the wheels. `steering_speed` is how fast they turn, in radians a second. |
| `engine_power` | In kilowatts. Without it there is no engine: the object rolls, is pushed and towed, and nobody drives it. The keys below are needed with it. |
| `idling_engine_rpm`, `max_torque_rpm`, `max_power_rpm`, `max_engine_rpm` | Turns a minute: those it keeps by itself, those of its greatest torque and of its greatest power, and the most it makes. |
| `power_increment_factor`, `power_decrement_factor`, `rpm_increment_factor`, `rpm_decrement_factor` | How fast the power and the turns follow: the part of the way they go in a hundredth of a second; 0.5 when left out, and the fall like the rise. |
| `power_neutral_factor` | The share of its torque an engine slows the wheels with while no pedal is down; 0.25 when left out. |
| `main_gear_ratio`, `gears` | The ratio all gears share and the section of the gears, `transmission_gear_ratio` when left out: `R` drives back, `N1`, `N2` and so on ahead. Each is the ratio and the turns a minute below and above which a gearbox that shifts by itself (`auto_transmission`, on when left out) takes the next one. |
| `fuel_tank`, `fuel_consumption` | Litres, and the litres the engine burns in 16000 of its turns. A new vehicle has a full tank, and a save keeps what is left (SAVE_COMPATIBILITY.md, component 1). |
| `break_torque`, `hand_break_torque`, `break_time` | The brakes, 1 being 100000 N m on each wheel; the hand brake is like them when it is left out. The pedal holds with all its force after so many seconds, 1 when left out. |
| `axle_friction`, `friction_factor` | What slows a wheel nothing drives, in newton metres, and how much of the grip of its material and of the ground's it has, 1 when left out. |
| `reference_radius` | The size of a wheel the torques and the ratios are said for, in metres; the first wheel's when left out. A larger one turns slower and is held harder. |
| `exhausts`, `doors`, `exhaust_particles`, `driver_place`, `camera_pos`, `time_to_explosion`, `damage` | Of a car alone, below. |
| `engine_sound` | The section of its sounds, with the keys of `[car_sound]`: `snd_volume`, `snd_name`, `engine_start`, `engine_stop`, `transmission_switch`, `engine_sound_start_dellay`, `relative_pos`. What it plays is an event ("A sound event") with the numbers of a car. |

- `break_torque`, `hand_break_torque` and `friction_factor` may differ from wheel to wheel, in a section named like its bone;
  `friction_factor` of all of them may stand in `[wheels_params]`.
- **What a car has besides** is said in the same section, and what that leaves out is read from `[car_definition]` of the
  model; each may be missing in both. `exhausts` and `doors` list bones, and one the model has not is left out and named in
  the log; `exhaust_particles` is the effect of the exhausts, `driver_place` the bone the driver is seen at (left out: he is
  not seen), `camera_pos` the point of the views in the frame of the car (the middle of its cabin when left out),
  `time_to_explosion` the seconds from the damage it does not survive to its end (120), `damage` the section of the damage
  its bones take, beside the section that names it.
- **What the model alone says of a car**, each a section of its user data it may do without: `[explosion]` with
  `[explode_effector]` (without it a car that is destroyed does not blow up), `[destroyed]`, `[lights]`, `[damage_items]`,
  `[damage_particles]`, `[immunities]`, `[doors]`, `[air_resistance]`, `[animations]` and `[visual_memory_definition]`.
- **The pedals.** The first one drives ahead. The second one brakes until the vehicle stands and then drives it back. A
  vehicle that rolls away against the pedal it is driven by is braked by that one first. With no engine running they brake
  alone. The hand brake of an empty vehicle is on, and a pedal lets go of it.
- **A wheel is cast at the ground** as it is, a cylinder, and is no body: it hangs, rolls, slips and stands on the edge of a
  kerb by its form. A wheel that is torn off is a body from then on and the vehicle goes on by those it has left.
- **An NPC** drives whatever has a chassis: he sits in the driver's seat and is given an order, or a way ("An NPC who
  drives"). By himself he drives what has an engine and steers by its front wheels or its tracks, while it has fuel and
  stands on its wheels. The engine and the headlights are off when he has left it.

A game that does this states `chassis` in its version resources' `EngineAbilities`; an older one has the cars alone,
described in their models.

### Weapons on an object

`object_parts = turrets` puts weapons on any object of the level: a cart, a creature, a vehicle made of parts. A car has the
part without the key. `turrets` lists them, each with a section of its own:

```ini
[my_technical]:physic_object
visual = dynamics\vehicles\my_technical
object_parts = seats, chassis, turrets
chassis = my_technical_chassis
seats = my_technical_driver, my_technical_gunner
turrets = my_technical_roof

[my_technical_driver]
seat_role = driver
seat_offset = -0.4, 1.1, 0.3

[my_technical_gunner]
seat_role = gunner
seat_turret = my_technical_roof         ; left out: the first one free
seat_offset = 0, 1.8, -1.1

[my_technical_roof]
wpn_section = wpn_my_technical_gun
rotate_y_bone = bone_turret
rotate_x_bone = bone_barrel
fire_bone = bone_muzzle
min_gun_speed = 0.5
max_gun_speed = 3.5
```

| Key | What it says |
|---|---|
| `wpn_section` | The section of the gun, with the keys of the gun of a stationary weapon: `ammo_class`, `rpm`, the hit, the dispersion, the flash and the sounds. Its rounds do not end. |
| `rotate_y_bone`, `rotate_x_bone` | The bone the turret turns about and the one its barrel goes up and down on. How far they go is what the limits of their joints say. |
| `fire_bone` | The bone the shots leave at, along its Z axis. |
| `min_gun_speed`, `max_gun_speed` | How fast it turns, in radians a second: near to where it is to point, and far from it; 0.5 and 3.5 when left out. |

- An object without `turrets` has the weapon its model tells of: `[mounted_weapon_definition]` of the user data, with the
  same keys. That is how a car is armed that is described in its model.
- **One weapon is for one gunner.** Who names one with `seat_turret` has it, the others take the first ones left. The
  stationary weapon (`WP_STMGN`) is itself the weapon of its first gunner and may carry more for others. A gunner's seat
  without a weapon is a passenger's: `! [<seat>] seat_role: [<section>] has no weapon for this gunner; he is a passenger`.
- The weapon turns and fires while somebody is at it, and he answers for its shots; without a gunner it does so while a
  script has it work.
- A section that names a bone the model has not, or no gun, is left out and named in the log:
  `! [<section>] turrets: [<weapon>] is left out`.

A script commands the first weapon of an object through its `holder` (`get_car()` of a car, `get_current_holder()` of who
sits on it):

| Call | What it does |
|---|---|
| `Action(3, 1)`, `Action(3, 0)` | The weapon works, or rests: only a working one turns and fires. |
| `Action(4, 1)`, `Action(4, 0)` | It fires, or ceases to. |
| `Action(5, 1)`, `Action(5, 0)` | It fires by itself while it points within five degrees of where it was told to, or no longer does. |
| `Action(6, 0)` | It is to point straight ahead. |
| `SetParam(2, point)` | It is to point at this place of the world, a `vector`. |

A car knows the numbers by name: `CCar.eWpnActivate`, `eWpnFire`, `eWpnAutoFire`, `eWpnToDefaultDir`, `eWpnDesiredPos`.

A game that does this states `turrets` in its version resources' `EngineAbilities`; in an older one a car alone has a
weapon, the one its model tells of.

### A module's traders, loot and recipes

**A file says what its thing is and nothing of another thing.** Who sells an item is the trader's
to say, who carries it the loot table's, what makes it a recipe's - never the item's: an item that
says `sold`, `loot`, `craft` or `lists` is told so in the log (`! XMS: [<module>] <file>: 'sold' is
not an item's to say and is not read - ...`) and the key is never read. Each of the three is a kind
of file of its own, anywhere in the module, plain data like every asset:

```lua
-- trade\military.tradeasset: a trader of the game, and what the module puts on its shelf
return {
  trade = 1,
  trader = "trade_military",                -- misc\trade\<trader>.ltx, or a path under configs ending in .ltx
  stock = {
    { item = "wpn_sil_diy", count = 1, chance = 0.5 },                          -- [supplies_1] wpn_sil_diy = 1, 0.5
    { item = "ammo_9x39_ap", supplies = { "supplies_2", "supplies_3" }, count = 40 },
    { item = "vodka", count = 0 },                                              -- taken off the shelf
  },
}

-- loot\dead.lootasset: what the dead carry
return {
  loot = 1,
  drops = {
    { item = "wpn_sil_diy", count = { 0, 1 }, chance = 0.01, by = { bandit = 0.03 } },
  },
}

-- craft\workbench.recipeasset: recipes
return {
  recipe = 1,
  recipes = {
    { makes = "wpn_sil_diy", at = "itm_repairkit_tier_1", parts = { "jar", "textile_patch_m", "rope", "flashlight_broken" } },
    { makes = "ammo_9x18_fmj", count = 40, at = "verstak_ammo", parts = { "ammo_bad", "ammo_bad" } },
  },
}
```

| File | Row | What the game makes of it |
|---|---|---|
| `.tradeasset` (`trade = 1`) | `trader` | The trader's config: `misc\trade\<trader>.ltx`, or the path itself when it ends in `.ltx` (under `configs`). One file is one trader; several files may speak of one trader, in the order of their paths. |
| | `stock`: `{ item, supplies = "supplies_1", count = 1, chance = 1 }` | `[<supplies>] <item> = <count>, <chance>` in that config, for each supplies section named (one or a list). A count of 0 takes the item off the shelf (`!<item>`). |
| `.lootasset` (`loot = 1`) | `drops`: `{ item, count, chance, by }` | `misc\death_generic.ltx [item_count] <item> = <count>` (`{ min, max }` as `min, max`); `misc\death_items_by_communities.ltx [base] <item> = <chance>`, which every community that inherits `[base]` takes, and `[<name>] <item> = <chance>` for each `by` entry (a community or `<community>_<rank>`). |
| `.recipeasset` (`recipe = 1`) | `recipes`: `{ makes, count = 1, at, parts }` | One line a recipe in the system config's `[xms_craft]`: `<n> = <at>, <makes>, <count>, <part>, ...` with one to four parts, `n` going on after the highest number the section holds ([craft recipes from data](ITEM_DATA.md)). |

- **A module's own character keeps its shop in its `.npcasset`** (`trade.stock`, above): a
  `.tradeasset` is for a trader the game has.
- **The order**: per module, after its items - so a row may name an item the module makes - its
  traders, then its loot tables, then its recipes, each kind in the order of its paths; then its
  `configs\xms\*.ltx` and its `.ltxp`, which may still say more of the same lines.
- A trader's and the loot's lines are patches of the configs they name, as `#file` makes them
  ([patches of any config](#patches-of-any-config)): every ini that reads the file gets them, a line of
  `[supplies_1]` reaches the supplies sections that inherit it, and a config the game writes is read
  as written.
- **A file is taken whole or not at all**: one line, `! XMS: [<module>] <file>: left out - <why>`, for
  a trader file without its `trader`, a row without its `item`, a count that is no number (below 0 in
  a stock row), a recipe without `makes` or `at` or with more than four parts; a file that is not data
  says its line, one made for a newer game `! <module>\<file>: made for a newer game (version N, this
  game reads up to M)`. The log sums it up: `* XMS: [<module>] <t> trader(s), <l> loot table(s) and <r>
  recipe file(s) read from the module (<n> row(s))`.
- What the game's price lists say of an item - which goods category of `misc\trade\trade_presets.ltx`
  it is in, a trader's own buying and selling factors - no file of these kinds says: that is a patch
  of those configs.

A game that does this states `table-assets` in its version resources' `EngineAbilities`; an older
one never looks for the files.

### A module's models, textures and sounds

A module ships its textures, sounds and models in the game's own containers - `.dds`, `.ogg`,
`.ogf` / `.omf` - and beside each, optionally, a text description of it: plain Lua data the game
reads and acts on, the way it reads a character. The description says what a `.thm`, an
`.ogg`'s comment or the `.ogf` itself would, under names instead of numbers.

| Kind | The file | Header | Beside |
|---|---|---|---|
| Texture | `gamedata\textures\**\<name>.texasset` | `tex = 1` | `<name>.dds` |
| Sound | `gamedata\sounds\**\<name>.sndasset` | `snd = 1` | `<name>.ogg` |
| Sound event | `gamedata\sounds\**\<name>.sndevent` | `sndevent = 1` | nothing: it names the sounds it is made of |
| Sound mix | `gamedata\sounds\**\<name>.sndmix` | `sndmix = 1` | nothing: it goes over the game's own mix ("The mix of a module") |
| Model | `gamedata\meshes\**\<name>.meshasset` | `mesh = 1` | `<name>.ogf` |

```lua
return {
  tex = 1,
  name = [[bunker\wall_brick]],     -- the game's name; the path under textures without the extension when left out
  bump = { parallax = true },       -- the pair <name>_bump / <name>_bump#; texture = names another one
  detail = { texture = [[detail\detail_brick]], scale = 4, on = "diffuse" },
  material = "blinn", weight = 0.3,
}
```

- **It is data.** Strings, numbers, booleans and tables only; nothing in it runs. A description
  that does not read - code in it, an unclosed string - or that has no header is left out with one
  line naming the file and the line of the problem. Keys the game does not read (`source`, `format`,
  `mips`, `scale`, `rotate`, `parts`, `compile`, ...) belong to the authoring side and are passed
  by in silence.
- **The game's name** of the thing is `name` when the description has one, else its path under
  `textures`, `sounds` or `meshes` without the extension; case and slashes do not matter. Every
  enabled module's descriptions are read once, as the modules are mounted, whatever its mode; a later
  module wins over an earlier one for the same name. The log says, when there is any:
  `* [assets] <t> texture(s), <s> sound(s), <e> sound event(s), <m> model(s) described by <k> module(s)`.
- **A key left out keeps what the game's file says**: a `.thm`, the `.ogg`'s comment, the `.ogf`. A
  texture, a sound or a model without a description - and every old mod's `.thm`, plain `.ogg` and
  plain `.ogf` - behaves exactly as before.
- **The version rule** holds for every reader of a module's assets - these four, the characters
  (`npc`), the items (`item`) and the PDA layouts (`pda`); the quests and behaviour graphs have theirs
  (`ASSET_MIGRATE` in `xms_nq_load.script`). A header above the version the game reads is left out
  with one line, `! <module>\<file>: made for a newer game (version N, this game reads up to M)`; an
  older one is read through the reader's chain of small steps, one per version. Every kind is at
  version 1, so the chains are empty.

**A texture** (`tex`) wins over a `.thm` of the same name in the texture descriptions; a level
piece's own texture (`<name>@piece<n>`) is described as its texture is.

| Key | Takes | Means |
|---|---|---|
| `use` | `surface`, `normal`, `terrain`, `ui`, `cube`, `bump` | `ui`, `cube` and `bump` are described nowhere, like such a `.thm`: what the game's own description of that name says stays |
| `bump` | `false`, `true`, a table | the bump pair `<name>_bump` / `<name>_bump#`; `false` none |
| `bump.texture` | a texture name | another pair than `<name>_bump`; said empty (`""`), a bump map of no name - none is drawn, as a `.thm` that uses a bump map and names none |
| `bump.parallax` | boolean, `false` | the steep parallax of the pair's height |
| `detail` | `false`, a table | the detail texture laid over it; `false` none - also over a detail texture `textures.ltx` gives the name |
| `detail.texture` | a texture name | required for a detail: a `detail` table without it is no detail, as such a `.thm` says |
| `detail.scale` | number, `1` | how many times it repeats over the texture |
| `detail.on` | `diffuse` (default), `bump`, `both`, `none` | what it is laid on; `none` names it and lays it on nothing - no detail for the game |
| `material` | `oren_nayar`, `blinn`, `phong`, `metal`, or the `.thm`'s number | the lighting model |
| `weight` | 0..1, `0` | how far the lighting goes towards the next model (`oren_nayar` -> `blinn` -> `phong` -> `metal` -> `oren_nayar`); without `material` it moves from `blinn`, the model of a texture nobody describes |

**A sound** (`snd`) wins over what its `.ogg` states:

| Key | Takes | Means |
|---|---|---|
| `min_distance`, `max_distance` | metres | where it starts to fade and where it is gone |
| `volume` | number, `1` | how loud it is, on top of what its rule makes of the recording |
| `ai_distance` | metres | how far the AI hears it |
| `type` | a word or a list of words, ORed | the game's sound type: `weapon_shooting`, `item_picking_up`, `monster_step`, `world_ambient`, `anomaly_idle`, ... - the names of `src/xrSound/SoundTypes.h` without `SOUND_TYPE_`, in lower case; the parts (`weapon`, `shooting`, ...) as well; `no_sound` is none |
| `copyrighted` | boolean, `false` | it is not played while the [streamer mode](#streamer-mode) is on |
| `streamer` | a sound name | what plays in its place then: a sound that exists and is not copyrighted itself; left out, nothing does |
| `rule` | a rule of `configs\dead_air_x64_sound_rules.ltx`: `voice`, `shot`, `reload`, `creature`, `step`, `machine`, `ambience`, `interface`, ... | what kind of a sound it is: how loud, from how far, how wide, on which bus (SOUND.md, *The rules*); left out, its use, name and type tell |
| `bus` | a bus of the mix: `voices`, `radio`, `interface`, `weapons`, `body`, `inner`, `creatures`, `surfaces`, `ambience`, `score`, `vehicles`, `world` | which volume of the player it follows and what it steps back for (SOUND.md, *The mix*); left out, its rule tells |

**Every sound follows the rule of its kind**, described or not: a shot is as loud as a shot and heard as far, a voice as a
voice. A plain `.ogg` of a mod needs nothing for it - what it is used for, its name (`weapons\...`, `monsters\...`,
`characters_voice\...`) and its type tell the kind. A sound that is meant to be another kind says `rule`; one that is meant
to be louder or quieter than its kind says `volume`, and the distances it says are taken as they are. A `volume` or a
distance that only repeats what the `.ogg` says of itself - an imported file described in full - is no such word: the rule
holds it like that of a plain `.ogg`. Where whoever built the module wrote the description's values into the file, the
Vorbis comment `RECORDED=<min_distance> <max_distance> <volume>` says what stood there before, and an empty `RECORDED=`
that nothing did.

`copyrighted`, `streamer`, `rule` and `bus` are keys added within version 1: a description that has them is still
`snd = 1`, and an older game passes them by.

#### A sound event

**A sound event** (`sndevent`) is the sound of a thing that changes while it sounds: loops laid over one another by
the thing's numbers - an engine's turns, its load, its speed - and sounds of its moments, a start or a change of gear.

```lua
return {
  sndevent = 1,
  bus = "vehicles",
  layers = {
    { sound = [[my_mod\uaz\idle]],
      fade = { by = "rpm", to = { 1100, 1700 } },
      pitch = { by = "rpm", { 800, 1 }, { 1700, 1.6 } } },
    { sound = [[my_mod\uaz\pull]],
      fade = { { by = "rpm", from = { 1100, 1700 } }, { by = "load", from = { 0.1, 0.6 } } },
      pitch = { by = "rpm", { 1100, 0.7 }, { 4500, 1.8 } } },
    { sound = [[my_mod\uaz\coast]],
      fade = { { by = "rpm", from = { 1100, 1700 } }, { by = "load", to = { 0.1, 0.6 } } },
      pitch = { by = "rpm", { 1100, 0.7 }, { 4500, 1.8 } } },
    { sound = [[my_mod\uaz\tyres]], start = "random",
      gain = { by = "speed", { 0, 0 }, { 5, 0.3 }, { 20, 1 } } },
  },
  moments = {
    { when = "gear", sounds = { [[my_mod\uaz\gear_1]], [[my_mod\uaz\gear_2]], [[my_mod\uaz\gear_3]] },
      vary = { pitch = 0.04, level = 2 } },
  },
}
```

| Key | Takes | Means |
|---|---|---|
| `bus` | a bus of the mix | of all its sounds; left out, each finds its own as any sound does |
| `min_distance`, `max_distance` | metres | of all its sounds, in place of their own |
| `ai_distance` | metres | how far the creatures hear its loops, however loud each is; left out, the farthest of them. Its moments are heard as their sounds say |
| `settles` | seconds, `0.05`; or a table of them by number, `{ rpm = 0.1, load = 0.25 }` | a number goes most of the way (63 %) to a new value in this time; `0` follows at once |
| `layers` | a list, 8 at most | loops that all play from the start to the stop |
| `layers[].sound` | a sound's name | it goes round and round |
| `layers[].start` | `"random"` | begins somewhere inside the loop: two of the same thing side by side do not sound as one |
| `moments` | a list | sounds played once |
| `moments[].when` | the moment's name | several entries of one moment sound together |
| `moments[].sound`, `.sounds` | a name, a list of names | one of them, never the one of the last time |
| `moments[].vary` | `{ pitch = 0.04, level = 2 }` | each playing differs by up to this share of its speed either way (0.5 at most) and is up to so many decibels quieter (24 at most) |

A layer and a moment both take:

| Key | Takes | Means |
|---|---|---|
| `fade` | `{ by = "rpm", from = { a, b }, to = { c, d } }`, or a list of them | comes in while the number goes from `a` to `b`, goes out while it goes from `c` to `d`; `from` or `to` may be left out. Two layers that share a stretch - one's `to`, the other's `from` - are together as loud all the way across |
| `gain` | a number, a curve, or a list of curves | how loud, `1` as recorded |
| `pitch` | the same | how fast, `1` as recorded |

A curve is `{ by = "rpm", { 800, 0.9 }, { 4500, 1.8 } }`: straight between its points, beyond them the outermost value.
Everything a layer says is multiplied together.

**Who plays it.** An event has its name among the sounds. A thing of the game that names a loop plays the event of that
name when there is one, else the `.ogg`, as before. So a module gives an engine a new sound without changing the thing's
config, model or script: it ships an event under the name the thing has.

| The thing | Where its loop is named | Numbers | Moments |
|---|---|---|---|
| A car, a vehicle | `snd_name` of `[car_sound]` in the model's user data, or of the section `engine_sound` names | `rpm` in turns a minute; `load` 0..1, what the engine gives of what it could at these turns; `speed` in m/s; `slip` in m/s, how much faster or slower the driving wheels roll than the car goes; `gear`, 0 is the reverse | `start`, `stop`, `gear`; one the event lacks is the recording the user data names (`engine_start`, `engine_stop`, `transmission_switch`) |
| A helicopter | `engine_sound` of the spawned object | `speed` and `climb` in m/s, `load` 0..1, the share of its greatest acceleration over the last moments | - |
| A rocket, a grenade in flight | `snd_fly_sound` of its section | `speed` in m/s, `load` 1 while its engine burns, else 0 | - |
| Anything else | a script: `xms.sound_event` (below) | those the event names | those the event names |

**From a script.** `xms.sound_event(name, object [, offset [, bone]])` gives an object of the level an event, or a plain
sound as a loop; nil when there is neither. It goes with the object, `offset` metres from its place or from the bone,
and lasts as long as the script holds it: a binder keeps it in itself and stops it in `net_destroy`.

```lua
function generator:net_spawn(server_object)
    if not object_binder.net_spawn(self, server_object) then return false end
    self.sound = xms.sound_event([[my_mod\generator]], self.object)
    if self.sound then
        self.sound:set("load", 0)
        self.sound:moment("start")
        self.sound:start()
    end
    return true
end
```

| Method | Does |
|---|---|
| `start()` | begins the loops at the numbers told so far; false when the object is not on the level or nothing plays |
| `stop()` | they go out |
| `playing()` | whether they play |
| `set(number, value)` | tells a number; one the event does not follow is passed by |
| `moment(name)` | plays the moment's sound; how many seconds it lasts, 0 without one |
| `set_volume(volume)` | of all of it, `1` as described |
| `set_size(metres)` | the radius of what sounds, from the next start on |
| `hang(offset, bone)` | moves it on the object, from the next start on; `""` is no bone |

A game that plays events states `sound-events` in its version resources' `EngineAbilities`; in a script,
`xms.sound_api` is 2 or more. An older game never looks for the files: what the module names there as a thing's loop
should be an `.ogg` too, or the thing is silent.

**A model** (`mesh`) is applied when the model is loaded the first time; every instance of it
shares the result.

| Key | Takes | Means |
|---|---|---|
| `surfaces` | a list, by the model's order | the n-th child of the model (the model itself when it has none) |
| `surfaces[n].texture`, `.shader` | names | left out, the child keeps its own; a child beyond the list keeps both |
| `bones` | a list of `{ name = ... }` | the named bones' physics |
| `bones[].shape` | `none`, `box`, `sphere`, `cylinder` | the kind of the bone's shape; its size is the model's, so a kind the bone has no size for is refused with a line |
| `bones[].mass` | kilograms, above zero | a value that is no such number is left out |
| `bones[].material` | a dynamic game material | another one is refused with a line |
| `userdata` | a string | replaces the model's user data (the ltx text of `OGF_S_USERDATA`) |
| `animations` | a list of `{ name = ... }` | the named motions |
| `animations[].speed` | number | the motion's speed |
| `animations[].loop` | boolean | `false` stops it at its end |
| `animations[].no_mix`, `sync_part`, `foot_steps`, `root_mover`, `idle`, `weapon_bone` | boolean | the motion's flags |

Motions are shared by the file they come from, so a description changes the model's own only: the
ones inside its `.ogf` and those of its own `<name>.omf`. A motion of another `.omf`, which other
models load too, keeps its speed and flags, and the log says so.

A game that reads descriptions states `asset-descriptions` in its version resources'
`EngineAbilities`; an older game never looks for the files and loads the containers as they are.

**A dense model needs nothing for the distance.** The game makes a model's coarser levels itself, down to an eighth of its
triangles, and one that is still dense there - 512 triangles, so about four thousand of its own - becomes far away a card with
pictures the game takes of it (CLUSTERS.md, "Impostors"). It holds for a model that moves as one piece, a plain `.ogf` of an
old mod as well: every part of it bound to one and the same bone, without glass or glow. No file, texture or key is asked for, and
a crate or a panel keeps its exact outline. Skinned models and models with a far model of their own are drawn as they
always were. A model that must stay its mesh at any distance says so in its user data, in the `.ogf` or in the `userdata` of
its description:

```ini
[lod]
impostor = off
```

User data of any kind make a light part an object instead of debris (*A part is debris*, below).

**A material set** (`TEXTURE_MAPS.md`) is three textures by one name: the base colour `<name>`, the
normal `<name>_n` and the surface `<name>_rma` (roughness, metalness, ambient occlusion, height), as
DDS or KTX2. A surface of a model the game loads (an `.ogf`, not level geometry) wears one when its
shader is `models\pbr` (`models\pbr_aref` cuts it out by the base colour's coverage) and its texture is
`<name>`; the renderer shades it by its roughness and metalness.
These shaders are scripts of the renderer: a level's compiler takes the shaders of `shaders.xr` and
compiles no level geometry with them.

### PDA layouts - a module's own PDA interface

A module can give the PDA its own screens: pages, buttons, lists, menus, and a slot for
the live map. The device stays (2D and 3D alike), the map is the stock map with every
spot and task marker, the tasks, contacts and every other stock section stay reachable;
only the interface inside the device changes.

```ini
[pda]
layout = pda\app.pdaasset     ; a .pdaasset inside the module
```

- The layout is declarative Lua (`return { pda = 1, ... }`), read in the NQ loader's
  sandbox and turned by `scripts\xms_pda_layout.script` into a flat item list (canvas
  units, colours resolved, texts as the game writes them by `xms_pda.script`). The engine
  (`CUIPdaLayout`, a window per item under the device's screen) draws it. The authoring tool runs
  the same `xms_pda_layout.script` for its checks and preview, so the two agree.
- **Nothing of the game is written.** No `pda.xml`, no script of the game: without a
  module layout the PDA is the stock one. The layout applies while its module does
  (`[module] mode`), so a mod's own mode gets its PDA and the plain game keeps the stock
  one. Two applying modules with a layout: the later one in the load order wins, the
  other is a conflict in `xms_report.json` and the log.
- `tab = <text>` of the layout makes it one page of the PDA, behind a tab of its own beside the game's; without it the
  layout takes the whole glass. `look` of an item and `row_look` of a list name a look of the interface's theme
  (`ui_theme.xml`) in place of plain colours, so a page follows the theme the player chose.
- Optional nodes of `pda.xml` itself: `under_glass` (its `auto_static` are drawn before `background_static`: the rim of the
  device and its shadow), `clock_date_wnd` (the date in numbers beside the clock), `module_page` (where a page
  behind a tab lies), `hint_strip`, `map_wnd:level_name`; `margin` of `map_hint_item`.
- A layout with an error (`E3xx`) is not shown: the log names the problems and the stock
  PDA stays. Warnings (`W3xx`) are logged.
- `pda` is the format's version. A layout made for a newer game is not shown, with one line
  `! <module>\<file>: made for a newer game (version N, this game reads up to M)`; an older
  version is read through the reader's steps (`MIGRATE` in `xms_pda_layout.script`, the
  version rule of [a module's models, textures and sounds](#a-modules-models-textures-and-sounds)).
- The screen is the rect of `noice_static` of the loaded `pda.xml` / `pda_16.xml`; the
  canvas (960x680 unless the layout says otherwise) is laid over it per axis. The stock
  tabs, caption, clock and the screen's decorations of `pda.xml` step aside; the device
  picture, its close button and the screen noise stay unless `device` says otherwise.
- The keys: Dead Air's map key asks for `eptTasks`, the kMAP binding and tutorials call
  `Show_MapWnd` - both open the layout's `keys.map` (its map page by default);
  `eptContacts` and `Show_ContactsWnd` open `keys.contacts` (the stock contacts by
  default); any other section a script asks for (`SetActiveSubdialog`) is shown as it is,
  over the layout, under its overlay.
- Actions: `page:`, `back`, `close`, `show:`/`hide:`/`toggle:`, `stock:<section>`,
  `map:actor|zoom_in|zoom_out|global`, `var:name=value`, `signal:<name>` (every quest's
  `event.signal` hears it as `<name>` or `<module>.<name>`), `lua:<script>.<function>`
  (called with the item id and the row).
- Lua, `xms.pda` (`xms.pda_api = 1`): `active()`, `set(name, value)` / `get(name)` (the
  `{placeholders}`; values ride the save as the engine blob `0x584DFF03` of the `.scov`),
  `page(id)` / `current()`, `show(id, on)` / `hide(id)` / `toggle(id)`, `text(id, text)`,
  `rows(id, rows)` (a list's rows at run time), `click(id, row)`, `open(page)` / `close()`,
  `describe()` (the live layout as text; while the map slot is up it adds one
  `spot <object id> shown|pointer <x>,<y> <hint>` line per map spot the slot draws, so a
  script can tell the player and its marker are on the app's map). Texts may be UTF-8 or
  what the game writes.
- Refined ships the sheet `ui_xms_pda` (textures_descr `ui_xms_pda.xml`): the white block
  every rounded rectangle is drawn with, four fades, and ~48 white icons
  (`ui_xms_icon_star`, `_box`, `_map`, `_pin`, ...) a layout tints; made by
  `tools\graphics\make_xms_pda_sheet.py`. A module brings pictures of its own the usual way
  (its own textures_descr, or a file under `textures\`).
- Dead Air's fonts: `letterica25` is the texture of 16, the big ones are `graffiti19/22/
  32/50`; `—` and `–` draw blank, `→`, `★`, `×` are not in cp1251.

`map_spots` of a layout restyle the game's own map spots while that layout is on: the game makes
them a patch of `ui\map_spots.xml` (`xms_pda.script`) and draws the spots again.

### A voxel terrain

A level of a module's own may have a voxel terrain for its ground, `levels\<level>\level.voxels`: hills, caves and overhangs the
running game can dig and build on. The file is made by the level's tool with the game's own `xrVoxel.dll`; its format, the
picture, the collision, the AI map and the saves are in [VOXEL_TERRAIN.md](VOXEL_TERRAIN.md). The Vulkan renderer draws it. The
game reads the file only from whoever brings the level itself: a level of the game, or of another module, takes none.

**Another module changes such a ground with text**, `levels\<level>\overlay.voxels`: the edits it lays over it, in the order
they are written in, and the materials they need. Modules on one level work together, and the level's next version keeps
under them. The words are in VOXEL_TERRAIN.md, "Edits as text" and "A module's changes":

```lua
return {
    voxels = 1,
    edits = {
        { op = "flatten", at = { 30, 60 }, radius = 12, falloff = 6, height = 4 },            -- a yard
        { op = "ramp", path = { { 30, 4, 60 }, { 90, 2, 75 } }, radius = 2.5, falloff = 3 },   -- the way to it
        { op = "dig", path = { { 30, 4, 60 }, { 30, 0, 72 } }, radius = 1.5 },                 -- a tunnel
    },
}
```

Scripts change the ground with `xms.terrain` (feature-test with `xms.terrain_api`):

```lua
if xms.terrain_api and xms.terrain.exists() then
    local at = db.actor:position()
    local dug = xms.terrain.dig(at, 1.5)            -- a pit: { removed, added, of = { material = m3 } }
    xms.terrain.fill(at, 1.2, "rock")               -- a mound of a material of the terrain
    local ground = xms.terrain.height(at.x, at.z)   -- as it is now
end
```

The ground changes at once, the grass, the snow, the AI map and what lay on it follow, and the save keeps it.

### A module's own font

A section of `fonts.ltx` takes a TrueType font of the module (`gamedata\fonts\<name>.ttf`) in place of its bitmap,
sharp at every size and with every character the font has:

```ini
[ui_font_graffiti22_russian]
face = my_mod_stencil      ; gamedata\fonts\my_mod_stencil.ttf
face_size = 12             ; an em in units of the 768-line interface; without it a line is as high as the bitmap's
```

as lines of the module's `.ltxp`. `FONTS.md`, "A module's own font", says what the game reads of a font and how texts
are encoded. A game that takes one states `font-faces`. Bitmap fonts (`ui\<name>.dds` with `.ini`) stay what they were.

### Events

`xms.events` tells a module what happens in the game, lets modules speak to each other, and hears the callbacks the scripts of
the game have always had (feature-test with `xms.events_api`):

```lua
-- scripts\register.script of the module: it runs in every state of Lua, before anything else asks for it
xms.events.on("weapon_fired", function(weapon, owner)
    if owner and owner:id() == db.actor:id() then shots = (shots or 0) + 1 end
end)

xms.events.send("my_mod.shelter_built", place)            -- to whoever listens
if xms.events.ask("my_mod.may_sleep", place) then ... end -- false: somebody refused
```

| Function | What it does |
|---|---|
| `on(name, fn [, { priority = 0 }])` | calls `fn(...)` whenever it happens; a lower priority is called earlier, equal ones in the order they came. Returns a handle with `remove()` |
| `off(name, fn)` | no longer |
| `send(name, ...)` | a module's own event, `<module>.<event>` |
| `ask(name, ...)` | the same, and `false` when a handler returned `false` |
| `declare(name)` | a name for `RegisterScriptCallback` and `SendScriptCallback`; `AddScriptCallback` of Anomaly's addons does the same |
| `names()` | the events of the engine |

- `name` is an event of the engine, a callback of the game's scripts (`actor_on_update`, `npc_on_death_callback`, ...) or a
  module's own. The events of the engine stand in the
  chapters of their areas, each with what it gives.
- A classic mod hears the engine's events by `RegisterScriptCallback` under the same names.
- An event that asks is refused by the first handler that returns `false`: the ones after it are not called, and the log names the
  one who refused. `nil` is no refusal.
- A handler that fails is named in the log once and is called again the next time; the others are called as if it had not been there.
- Only the engine tells its own events: `send` and `ask` refuse every name that is not `<module>.<event>`. An event that is sent from
  within itself is stopped eight levels deep.
- Handlers belong to the state of Lua, which is made anew by a new game, a load and a change of level: register them in
  `scripts\register.script`, not once.
- An event nobody listens to costs nothing. Those that come from the step of the physics or from another thread are told at the end of
  the same frame, 256 at most.

### Scripts of an object

`script_binding` of a section names one binder, and two modules cannot both have it. The part `script` stands beside it: an object
has as many scripts as its section lists, each a table of methods in a script of a module.

```ini
[my_lamp]:lights_hanging_lamp
object_parts = script
part_scripts = my_mod.lamp, other_mod.counter
```

```lua
-- scripts\my_mod.script
lamp = { period = 1000 }

function lamp:spawned() self.hits = 0 end
function lamp:think(dt) if self.hits > 3 then self.object:get_hanging_lamp():turn_off() end end
function lamp:hit(hit, bone)
	self.hits = self.hits + 1
	hit.power = hit.power / 2
end
```

Each object has an instance of its own of every table: `self.object`, `self.id`, `self.section`, and whatever the methods put there.
The table itself holds what all the objects share. Every method may be left out, and nothing is called where nobody has one.

| Method | When | Answer |
|---|---|---|
| `spawned()` | the object is on the level, whole, with its binder | |
| `leaving()` | it leaves the level; afterwards `self.object` is nil | |
| `think(dt)` | its turn in the scheduler, `dt` milliseconds after the last one; no more often than every `period` of them | |
| `hit(hit, bone)` | a hit on its way to it; what is written into `power`, `impulse`, `direction` and `type` is what it gets | |
| `can_be_taken()` | somebody looks at it, up to five times a second | `false`: nobody picks it up now |

| Key or call | Range | What it is |
|---|---|---|
| `part_scripts` | 1 to 16 names `<script>.<table>` | the tables, in the order they are called in; each once |
| `period`, in the table or set in `spawned` | 0..60000 ms, 0 | the shortest time between two calls of `think`, read after `spawned` |
| `xms.objects.script(object, name)` | an object or its id | the instance of a table at an object on the level, nil when it has none |

- A module joins an object another one has given scripts to by its `.ltxp`: `+object_parts = script` and
  `+part_scripts = my_mod.lamp` under `[my_lamp]`.
- A hit passes through the tables in their order, each seeing what the one before has left. A power is 0 to 10000, an impulse 0 to
  100000, a direction is made one metre long; what is no number leaves the hit as it was, and the log says so once.
- The methods run on the game's thread: never within the step of the physics, and not for an object that is off the level.
- A method that fails is named in the log once. After three failures at one object its table is switched off there, and the other
  tables and the other objects go on.
- A method that is given to the table after `spawned` is not heard of by the objects that are there already.
- An instance ends with its object's stay on the level. What has to last goes into `xms.save_data` of the module under the id of the
  object; the save itself does not know of the part, and opens without the module.
- A name that leads to no table is one line in the log, and the object is made without it.

Feature-test: `xms.objects_api`. A game that does this states `object-scripts` in its version resources' `EngineAbilities`; an older
one knows no part `script`, says so in the log and makes the object without it.

### Classes of the scripts

A server object is what the world knows of a thing while it is off the level, and the game's scripts have a class for each kind of it
(`se_stalker.se_stalker`, `se_monster.se_monster`, `se_item.se_weapon_magazined`, `sim_squad_scripted.sim_squad_scripted`, ...). A module
puts a class of its own over one of them without touching `class_registrator.script`:

```ini
; mod.ltx
[classes]
my_boar = SM_BOARW, my_mod.se_my_boar

; a section of the module
[my_boar_strong]:m_boar_e
server_class = my_boar
```

```lua
-- scripts\my_mod.script
class "se_my_boar" (se_monster.se_monster)
function se_my_boar:__init(section) super(section) end
function se_my_boar:on_death(killer)
	se_monster.se_monster.on_death(self, killer)
	xms.events.send("my_mod.boar_died", self.id)
end
```

| Key | Range | What it is |
|---|---|---|
| `[classes] <name>` | `a-z`, `0-9`, `_`, up to 63 characters, no digit first; 64 in a module | `<class of the engine>, <script>.<class>`: the word of the key `class`, and the class of the script |
| `server_class` of a section | such a name | which of them the section's server objects are of |

- The key `class` of the section stays what it is and has to be the class of the line. The object on the level, its class id and the
  numbers of `clsid` are those of the engine, so every list of the game's scripts still knows a boar for a boar; one's own are told by the
  section or by the key.
- The class is derived from the one the game has there, over as many classes of scripts as one likes. One that comes from another class
  of the engine is refused: the object on the level could not read it.
- The script is loaded for the first object of the class. When there is no such class, or its constructor fails, the log says so once
  and the objects are made of the game's class.
- A name is taken once. One that is a class of the game, by its id or in `clsid`, or that a module earlier in the load order has, is
  refused with a line in the log and a row among the conflicts. So is a class that none of the game's scripts stands over.
- `STATE_Write` and `UPDATE_Write` write into the save what the game's class writes and nothing more: a save has to open without the
  module. What the class has to remember goes into `xms.save_data`.
- Classes of the objects on the level are not for modules; what such an object does is for its scripts, above.

Feature-test: `xms.classes_api`. A game that does this states `module-classes` in its `EngineAbilities`; an older one passes both keys by
and makes the game's objects.

### The numbers of the life

The numbers the systems of the life count with stand in `configs\engine\life_measures.ltx`, each with its meaning and its range behind
it. A module sets them under these names, and the key it writes goes before the engine's:

| Section | Holds |
|---|---|
| `[life_choice]` | the bounds of a weight, how far is far, where a camp is made |
| `[life_companies]`, `[life_roads]` | stays, pauses, nights and watches; the worth of a man and of a beast in a fight; the choice of a way |
| `[life_meetings]`, `[life_fights]` | who sees whom, who spares and who attacks; a fight nobody sees |
| `[life_places]`, `[life_shifts]` | how long a place remembers, the roles in it; the hours of a base |
| `[life_factions]` | councils, raids, campaigns, the drift of relations, the rings of influence |
| `[life_beasts]`, `[life_hazards]` | packs; emissions and storms, and whom a roof and a suit help |
| `[life_people]`, `[life_stores]`, `[life_journal]`, `[life_air]` | friendship, dreams; the stores of bases; offers; calls and talk |

```ini
; a .ltxp of a module: fights are shorter and nobody surrenders
[life_fights]
most_rounds = 12
gives_up_to = 100
```

- A section with the id of a module behind its name, `[life_fights_my_mod]`, holds its keys for the games the module is made for (its
  `mode`) only and goes before `[life_fights]`; of several modules the later in the load order is right.
- Times are `30m`, `6h`, `2d`, hours of the night `22-5`, parts decimals. A value that is none, or out of its range, is one line in the
  log with the section and the key, and the number of the engine stands. So is a key that does not exist.
- The numbers are read once for a world, before it is made or resumed, and are no part of the save: a game goes on with those of the
  modules it is loaded with.
- The same numbers and the same events give the same world.

Feature-test: `xms.life_numbers_api`. A game that does this states `life-numbers` in its `EngineAbilities`; an older one names the sections
in its log and lives by its own numbers.

### What people would rather do

`xms.life.order` sends one squad, and `xms.life.prefer` only makes something likelier, for a faction or a squad and for a time: this night
the bandits would rather hold that bridge. They choose as ever, and the wish is one more weight of the choice.

```lua
local life = xms and xms.life
if life and life.prefer then
	life.prefer({
		owner = "my_mod.bridge", who = "bandit", place = "example_smart_terrain_road",
		weight = 4, ends = life.now() + 12 * 3600,
	})
end
```

| Key | Range | What it is |
|---|---|---|
| `owner` | begins with the id of the module | the name it is withdrawn by; needed |
| `who` | a community, or a squad as `group` takes it | whose wish it is; left out: everybody's |
| `outing` | the name of a row `[life_outing_<name>]` | which errand |
| `place` | a terrain | where to; an errand, a place or both are needed |
| `weight` | 0.05..5 | how many times likelier; below 1 less likely |
| `ends` | a moment to come by `xms.life.now()`, 30 days ahead at most | when it is over; needed |

`prefer(wish)` answers true, false with a line in the log when the wish is none, and nil for a name nobody knows.
`prefer(owner, false)` takes back whatever the owner has wished, and answers whether there was anything.

- A wish opens nothing that is closed: where somebody never goes, what he never does, a place without room and the marks of a terrain
  stand before every weight. Orders, danger, the rota and needs go before the errands that are weighed.
- A wish of the same owner for the same `who`, `outing` and `place` takes the place of the one before. An owner has 16 at once, all
  together 64. Of several for one thing the greatest weight above 1 and the least below 1 count, multiplied.
- Nothing is called in the choice, which runs beside the game: a wish counts from the next step of the life on.
- Wishes are kept in the save with their owner. One that is over, whose squad is no more or whose module is gone is dropped.
- Packs of beasts do not listen; `[life_family_<name>]` is for them.

Feature-test: `xms.life.prefer`. A game that does this states `life-wishes` in its `EngineAbilities`.

### Actions: keys of a module

A module may add actions to those of the game. They stand in the key settings with the others, the player binds them as he likes,
`user.ltx` keeps his choice, and a text shows the key as `$$ACTION_my_mod.lamp$$`.

```ini
[actions]
lamp = my_mod_keys.on_lamp          ; <name> = <script>.<function>

[action.lamp]                       ; optional
caption = st_my_mod_lamp            ; of its row: a text or the id of one; the name without it
hint = st_my_mod_lamp_hint
group = My mod                      ; the group of rows it stands in; the name of the module without it
key = kF6                           ; by default
key_alt = mouse4                    ; the second key
gamepad =                           ; the button of the gamepad: gpX, gpDPAD_UP, ... All of them are taken by default
release = false                     ; true: the function hears of the release as well
```

```lua
-- my_mod_keys.script
function on_lamp(pressed, module, action)   -- pressed: false only with release = true
    if pressed then toggle_my_lamp() end
end
```

- The name of an action is `a-z`, `0-9` and `_`; the game knows it as `<module>.<name>`, 63 bytes at the most. A module has up to
  64 actions, all of them together 256. Of what is wrong the log names the module and the key, and the action is left out.
- **A key that another action holds is never taken from it.** The action then waits without a key until the player gives it one,
  and the log says whose the key is. Choose a free one and do not rely on it: ask for the key (`xms.actions.get`).
- The function is called in the game alone: never while a window, a text field, the console or the pause has the keys, and only in
  a game the module is for (`mode`). Its error is a line of the log.
- An action whose module is switched off keeps its keys in `user.ltx`; they are back with the module.
- The raw callbacks `on_key_press` and `on_key_release` hear of these keys as before.

| `xms.actions` | |
|---|---|
| `list()` | every action the modules have added, as `get` gives it |
| `get(name)` | `{ name, id, key, key_alt, gamepad, text }` of any action, the game's included, `nil` when there is none. `key`, `key_alt`, `gamepad`: how the bindings call the key, absent when there is none; `text`: how the player reads it on the device he holds. Of a module's action also `module`, `caption`, `hint`, `group` |
| `down(name)` | whether a module's action is held now |

Feature-test: `xms.actions_api`, or the word `actions` in the abilities of the engine. A build without it leaves the sections alone.

### Quick slots: up to ten

```ini
[quick_slots]
count = 6               ; 5 to 10, those of the game included
key_5 = kF6             ; by default; key_5 to key_10
key_6 = kF7
                        ; gamepad_5 to gamepad_10: the buttons of the gamepad
```

- The first four stay what they are: their actions, their keys, the commands `slot_0` to `slot_3` and their place in the save.
  With several modules the greatest `count` holds, and of the keys those of the last module that names them. A key that is taken
  is left to its action, as with any other ("Actions").
- The others are the actions `quick_use_5` to `quick_use_10` of the key settings. They begin with what `quick_item_5` to
  `quick_item_10` of the section `[actor]` name, as `quick_item_1` to `quick_item_4` do for the first.
- The row of the inventory and that of the HUD make room by themselves: the slots stand closer, and get smaller once they would
  touch. A layout that has cells for them (`cols_num` of `dragdrop_quick_slots` and `quick_slot5_text` in `actor_menu.xml`,
  `quick_slot4` and `quick_slot4_text` in `maingame.xml`) is taken as it is.
- What lies in them is kept beside the save (`SAVE_COMPATIBILITY.md`, "Components"), with the module away as well; the save itself
  stays one of the base game. A game the module is not for has four.

| `xms.quick_slots` | Slots are counted from 1 |
|---|---|
| `count()` | how many the player has in this game |
| `get(slot)` | the section of what lies in it and how many of them he has, or `nil` |
| `set(slot, section)` | puts a kind of thing into it, `nil` empties it. `false`, with a line of the log: there is no such slot, no such section or no player |
| `use(slot)` | as its key does. `false`: there is nothing to use |

```lua
if xms.quick_slots_api and xms.quick_slots.count() >= 5 then xms.quick_slots.set(5, "my_mod_syringe") end
```

Feature-test: `xms.quick_slots_api`, or the word `quick-slots` in the abilities of the engine.

### How the player handles: numbers of sections

What were constants of the engine are keys now. Without a key everything is as it was; a value out of its range is taken at the
nearest end of it, and the log names the section and the key once.

| Section | Key | Without it | Range | |
|---|---|---:|---|---|
| `[actor]` | `one_hand_dispersion` | 1.6 | 1 to 10 | times the spread of a weapon while the other hand holds a lamp or a detector |
| | `one_hand_recoil` | 1.5 | 1 to 10 | times its recoil then |
| | `one_hand_relax` | 0.75 | 0.1 to 1 | times the speed the recoil settles at then |
| | `pickup_reach` | 2 | 0.5 to 4 | metres from the feet to a thing that can be taken |
| | `pickup_miss` | 1 | 0.1 to 2 | metres beside the look a thing may lie |
| the `condition_sect` of `[actor]` | `overweight_sprint_rate` | 0.0015 | 0 to 1 | how fast a load over the limit makes a sprint harder |
| | `overweight_sprint_power` | 4 | 0 to 100 | how much power that takes |
| `[inventory]` | `worn_weight` | 0.3 | 0 to 1 | the share of its weight a thing worn or in a slot has |
| the lamp | `beam_lag` | 5 | 0.1 to 30 | degrees the beam may stay behind a turn |
| | `beam_lag_rate` | 4 | 0.5 to 60 | how fast it catches up at least, 1/s |
| | `beam_spring`, `beam_damping` | 16, 0.6 | 1 to 60, 0.05 to 0.95 | the spring it settles by: its rate, 1/s, and its damping |
| | `beam_sway_walk`, `beam_sway_run` | 1.2, 2.4 | 0 to 10 | its sway sideways, times that of the camera |
| | `beam_sway_up` | 0.6 | 0 to 5 | its sway up and down, times the one sideways |
| | `beam_breath_speed` | 1.5 | 0 to 10 | how fast it breathes |
| | `beam_breath_pitch`, `beam_breath_heading` | 0.14, 0.1 | 0 to 5 | how far, degrees |
| | `beam_landing`, `beam_landing_hard` | 1.2, 2.5 | 0 to 15 | how deep it dips after a landing, degrees |

```ini
; patch\my_mod.ltxp
[actor]
pickup_reach = 2.6

[device_torch]
beam_lag = 9
```

They are read as the player spawns, those of a lamp with the lamp. A build that does not know a key leaves it alone; the word
`handling` in the abilities of the engine tells that it does.

### The jump, and functions the scripts may lack

`actor_on_jump(speed)` (`xms.events`, and `RegisterScriptCallback` of a classic mod) is told at the end of the frame the player
leaves the ground in, with the speed upwards in metres a second. A climb and a vault are no jumps.

```lua
xms.events.on("actor_on_jump", function(speed) jumps = jumps + 1 end)
```

Four functions of scripts are no longer a crash when a mod leaves them out: `_G.on_actor_*` of a critical condition, the one a camera
effect ends with and `play_function` of a PDA are a line of the log, once each. Without `start_game_callback` of `[alife]` no game
begins: the log names it, and the main menu is back.

### Before a window opens, before a thing is used

The windows of things ask before they open, and a handler that returns `false` keeps them closed (ability `interface-events`; `xms.events`
is above):

| Event | Arguments | When |
|---|---|---|
| `before_inventory` | | the player opens his bag |
| `before_trade` | `partner` | a trade begins, from a talk or from a script |
| `before_search` | `object` | a body, a box or somebody who shares his things is opened |
| `before_wear` | `thing, slot` | the player puts on armour, a helmet or a backpack, or puts a thing at a place of a module |
| `before_item_use` | `owner, thing` | anybody eats, drinks or uses a thing |

```lua
xms.events.on("before_search", function(object)
    if object:section() == "inventory_box_locked" and not has_key() then return false end
end)
```

- They come before `_G.da_before_inventory`, `_G.da_before_trade`, `_G.da_before_wear` and `_G.da_before_item_use` of the game's scripts,
  which are called as they always were, and only when nobody refused.
- One deed of the player may be asked about more than once: a thing that takes the place of another, a use that a scene of the hands
  plays first. A handler answers the same each time and does its own work elsewhere.
- A refusal says nothing to the player. Say why, when he cannot see it himself.
- `before_wear` is not asked when a load or a script of the game dresses him.

### Rows in the menu of a thing

`use1_functor` of a section gives a row to a thing of one's own. `[item_menu]` gives one to the things of others, by what they are
(feature-test with `xms.item_menu_api`, ability `item-menu`):

```ini
[item_menu]
take_apart = my_workshop.take_apart        ; <script>.<function>(thing, count)

[item_menu.take_apart]
caption = "my_workshop_take_apart"         ; the id of a string, or a text
when = my_workshop.can_take_apart          ; optional: <script>.<function>(thing)
kinds = weapons, armour
sections = *                               ; masks of * and ? through commas
```

```lua
local row = xms.item_menu.add{
    caption = "my_workshop_clean",
    kinds = { "weapons" },
    when = function(thing) return thing:condition() < 0.9 end,
    action = function(thing, count) clean(thing) end,
}
row.remove()
```

- `kinds` are the filters over the bag: `weapons` (with ammunition and addons), `armour`, `food`, `medicine`, `artefacts`, `misc`. A
  thing has to pass both lists; the one that is left out asks nothing.
- `when` decides each time the menu opens: `nil` and `false` are no row, a text is its caption, anything else shows `caption`. One of
  the two has to be there.
- `count` is how many things lie in the stack the menu was opened on. The row does not use the thing up: what it does with it is the
  action's own.
- The rows stand under those of the thing itself, in the inventory and at a search, not in a trade and not before a technician. A
  thing shows 16 of them at most, and there are 256 in all.
- A name is `a-z`, `0-9` and `_`, one in a module. A function that fails or is not there is one line of the log for its row; the other
  rows are as if it had not been there.

### Boosters with a name

A medicine gives one thing of each kind, and the next one of the kind takes its place. A booster of a module has a name, gives several
things at once and works beside the medicines and beside other boosters (feature-test with `xms.boosters_api`, ability `named-boosters`):

```ini
[boosters]
calm_herb = 120                 ; real seconds, 1..86400; 60 when it is no number

[booster.calm_herb]
icon = heart                    ; a pictogram of the interface or a texture; flask when it is left out
caption = "my_calm_herb"
boost_telepat_protection = 0.3
boost_max_weight = 5
```

| Function | What it does |
|---|---|
| `xms.boosters.start(name [, seconds])` | begins it, for the time of `mod.ltx` or for `seconds`. One that works begins its time anew. `true`, or `nil` and why not |
| `xms.boosters.stop(name)` | ends it; whether it worked |
| `xms.boosters.left(name)` | the real seconds left and those it was given, `nil` when it does not work |
| `xms.boosters.list()` | the names of those that work |

- The keys are those of a medicine: `boost_health_restore`, `boost_power_restore`, `boost_radiation_restore`, `boost_bleeding_restore`,
  `boost_max_weight` (kilograms, 0..1000), `boost_radiation_protection`, `boost_telepat_protection`, `boost_chemburn_protection`,
  `boost_burn_immunity`, `boost_shock_immunity`, `boost_radiation_immunity`, `boost_telepat_immunity`, `boost_chemburn_immunity`,
  `boost_explosion_immunity`, `boost_strike_immunity`, `boost_fire_wound_immunity`, `boost_wound_immunity`. All but the weight are 0..1.
  A booster may give nothing at all and be only a sign with a time.
- Two events tell of it: `booster_begin(name, seconds)` and `booster_end(name)`. One that begins its time anew does not begin twice; one
  that a save brings back does not begin either. The end is told when the time is over, when a script stops it and when
  `ClearAllBoosters` does.
- The time goes on in a sleep and in a skip of time as that of a medicine does.
- The sign stands in the row of the medicines on the HUD and in the inventory. A module may give it a node of its own in `maingame.xml`,
  `indicator_booster_<name>`, made like `indicator_booster_health`. The list of what works in the inventory shows it when the layout has a
  row of its name, `actor_state_info:effects:rows:<name>` in `actor_menu.xml`.
- The name is the whole game's: of two modules the first in the load order has it, and the log names the other.
- The save keeps the name and the time, what it gives is read from `mod.ltx` anew. Without the module the booster is over.

### Places of the inventory

The engine has more slots than the window shows. A module may open one and draw a place for it (feature-test with
`xms.inventory_places_api`, ability `inventory-places`):

```ini
[inventory_places]
glasses = 28                    ; the number of a slot: 8, 10, 11 or 16..28

[inventory_place.glasses]       ; optional, for 16..28: what fits beside the things made for the slot
sections = glasses_*
```

- Slots 16 to 28 are free: nothing of the game lies there. 16 is meant for a battery, 17..26 for pouches, 27 for a map and 28 for night
  vision. 8 is the PDA, 10 the torch and 11 the artefact in the hands; these take only what is made for them.
- A thing is made for a slot by the key `slot` of its section, which is the number less one: `slot = 27` is the slot 28. Without a slot of
  its own it goes by a double click to the first place whose filter takes it. `sections` and `kinds` are those of `[item_menu]`.
- The place is drawn by the layout: a patch of `ui\actor_menu.xml` and of `ui\actor_menu_16.xml` adds `dragdrop_<name>`, made like
  `dragdrop_helmet`, and when they are wanted `progess_bar_<name>` (the wear; the layout spells it so for every place) and
  `<name>_highlight` (the light while a fitting thing is carried). `workshop:dragdrop_<name>` is where it stands before a technician;
  without it the place is not seen there. Without `dragdrop_<name>` the thing lies in the bag.
- A thing in such a slot is worn, not held: it never comes into the hands. What it does there is the module's own:
  `db.actor:item_in_slot(28)`.
- When the module is gone, the slot is gone with it, and the thing is in the bag after the load. Of two modules the first in the load
  order has the slot, and the log names the other.

### What weapons and thrown things do

Events without an answer (`xms.events`, "Events"):

| Event | Told when |
|---|---|
| `weapon_fired(weapon, owner, ammo, shots)` | a firearm has shot, a grenade launcher too. Once a weapon and frame: `shots` is how many rounds left in it, `ammo` the section of the first. A knife and a gun on a mount are not told of |
| `weapon_reload_started(weapon, owner, jam)` | a reload begins; `jam`: it is there to clear a jammed round |
| `weapon_reload_ended(weapon, owner)` | it is over, done or broken off. A weapon that is dropped or taken away in the middle of it may tell nothing |
| `weapon_fire_mode_changed(weapon, owner, mode)` | the player turns the selector; `mode` is the number of rounds of a queue, `-1` for as long as the trigger is held |
| `weapon_launcher_switched(weapon, owner, on)` | the hands go over to the grenade launcher under the barrel, or back |
| `grenade_thrown(grenade, thrower)` | a grenade has left the hand; `grenade` is the one that flies |
| `bolt_thrown(bolt, thrower)` | the same of a bolt |
| `explosion(object, who, place, radius)` | a grenade, a rocket, a barrel or any other explosive goes off; `who` answers for it, `place` is a vector, `radius` that of its blast in metres |

```lua
xms.events.on("explosion", function(object, who, place, radius)
    if place:distance_to(db.actor:position()) < radius * 3 then xms.events.send("my_mod.deafened", radius) end
end)
```

- `owner`, `thrower`, `who` and the exploding `object` are `nil` when they are gone or were never there.
- The first five come at the moment itself. Those about what flies and what goes off come at the end of the frame, 256 events of all
  kinds together at most.
- People and the player are told of alike. Ask `owner:id() == db.actor:id()` first: in a fight `weapon_fired` comes many times a second.

Feature-test: `xms.weapons_api`, or the word `weapon-events` in the abilities of the engine.

### Before a thing is taken

Two events that ask, and one that tells:

| Event | |
|---|---|
| `before_take(who, item)` | the player takes an item from the ground. `false`: it stays there, and the key has to be pressed again |
| `before_item_lent(who, item)` | the player looks into the pack of a companion, once for every item of it each time the list is made. `false`: the item is not shown |
| `item_used(who, item)` | somebody has eaten, drunk or used an item; it may have uses left |

```lua
xms.events.on("before_take", function(who, item)
    if item:section() == "my_idol" and not blessed() then
        news_manager.send_tip(who, "st_my_idol_burns")
        return false
    end
end)
```

- `_G.CInventory__eat` and `actor_menu_inventory.CInventory_ItemAvailableToTrade` are called as they always were: `item_used` comes
  before the first, `before_item_lent` after the second and for what it has let through.
- What a person of the Zone takes is not asked about: he chooses what to go for apart from the scripts.
- What a script gives, what comes with a load and what is taken from a box, a body or a trader is not `before_take`.

Feature-test: `xms.weapons_api`, or the word `item-asks` in the abilities of the engine.

### Changing a weapon for a while

An upgrade changes a weapon for good. A module may change its numbers for as long as it needs to, over the upgrades:

```lua
-- cold hands, while they are cold
xms.weapons.set_modifier(weapon, "my_mod.cold", { fire_dispersion_base = "*1.5", cam_relax_speed = "*0.8", hit_impulse = -10 })
xms.weapons.clear_modifier(weapon, "my_mod.cold")
print(xms.weapons.stat(weapon, "rpm"))
```

| Function | What it does |
|---|---|
| `xms.weapons.set_modifier(weapon, owner, changes)` | puts the changes in the place of those this `owner` asked for before. `changes` is a table, or the name of a section with the same keys. `true`: they are in force |
| `xms.weapons.clear_modifier(weapon, owner)` | takes them off; `false` when there were none |
| `xms.weapons.stat(weapon, name)` | one number as it is now, with the upgrades and every change; `nil` for no weapon and no such number |
| `xms.weapons.stats(weapon)` | all of them, by their names |

- `owner` is a name of your own; begin it with the id of the module. A weapon has 32 owners at most, and their changes take effect in
  the order the owners came; an owner that asks again keeps its place.
- A number does what it does in the section of an upgrade: it is added. `"*0.8"` leaves eight tenths of what the weapon has; the factor
  is from 0 to 100. What is marked "given" takes the place of the weapon's own number.
- A change ends at the limits below; a weapon whose section is past a limit already stays where it is. What is no number or not in the
  table is left out, and the log names the owner and the key once.
- What does not shoot gets no rate of fire, and what holds no rounds no magazine.
- **No save holds the changes**, and they go with the object when it leaves the level. Put them on again when the weapon comes:
  keep in `xms.save_data` why it is changed, not the change. Without the module a weapon is what it was.
- Rounds that are in a magazine stay in it when it gets smaller, until they are shot. Of a weapon with a grenade launcher a save keeps
  no more rounds than the weapon's own magazine holds.
- The player's own rate, `rpm_actor`, goes along with `rpm` in the same proportion.

| Key | Limits | |
|---|---|---|
| `ammo_mag_size` | 1..1000 | rounds |
| `rpm`, `rpm_mode_2`, `rpm_actor` | 10..6000 | rounds a minute; of a queue's first rounds; of the player |
| `hit_power` | 0..100 | given, a number or a list by the difficulty; `stat` is the first of the list |
| `hit_impulse` | 0..10000 | |
| `bullet_speed` | 1..5000 | m/s |
| `fire_distance` | 1..5000 | metres |
| `fire_dispersion_base` | 0..90 | degrees |
| `fire_dispersion_condition_factor` | 0..1000 | |
| `use_aim_bullet`, `zoom_enabled` | `true`, `false` | given |
| `time_to_aim` | 0..60 | seconds |
| `base_dispersioned_bullets_count` | 0..1000 | given |
| `PDM_disp_base`, `PDM_disp_vel_factor`, `PDM_disp_accel_factor`, `PDM_disp_crouch`, `PDM_disp_crouch_no_acc` | 0..100 | |
| `cam_dispersion` | 0..90 | degrees |
| `cam_dispersion_inc`, `cam_step_angle_horz` | -90..90 | degrees |
| `cam_dispersion_frac` | 0..1 | |
| `cam_relax_speed`, `cam_relax_speed_ai` | 0.1..3600 | degrees a second |
| `cam_max_angle`, `cam_max_angle_horz` | 0.1..90, 0.1..180 | degrees |
| `zoom_cam_...` | the same | the recoil of an aimed weapon |
| `cam_return`, `cam_return_stop` | `true`, `false` | given |
| `misfire_probability`, `misfire_start_prob`, `misfire_end_prob`, `misfire_start_condition`, `misfire_end_condition` | 0..1 | |
| `misfire_condition_k` | 0..10 | |
| `condition_shot_dec`, `condition_queue_shot_dec` | 0..1 | |
| `ironsight_zoom_factor`, `scope_zoom_factor` | -200..200 | what is added to the zoom: a number only, and `stat` is that change alone |
| `launch_speed` | -1000..1000 | the same of the speed of a grenade |

Feature-test: `xms.weapons_api`, or the word `weapon-modifiers` in the abilities of the engine.

### A bullet of a script

A trap, a turret of a module or a shot from nowhere is a real bullet: it flies, falls, drifts with the wind, bounces, goes through thin
things and wounds like the bullet of a weapon.

```lua
local shot, why = xms.bullets.fire({
    from = muzzle:position(), dir = vector():set(0, 0, 1),
    ammo = "ammo_9x18_fmj", owner = trap,
    gun = "wpn_pm", spread = 1.5,
})

xms.events.on("bullet_hit", function(number, object, place, direction, power, bone, material, outcome)
    if number == shot and object then xms.events.send("my_mod.trap_hit", object:id()) end
end)
```

| Key | Default | Limits | |
|---|---|---|---|
| `from`, `dir` | | no longer than 10000 | vectors, needed: where it leaves and which way |
| `ammo` | | | needed: a section of ammunition; its `k_hit`, `k_disp` and the others count as in a weapon |
| `owner` | | | needed: an object that is online and answers for the shot. It is his hit, and for the first three metres the bullet does not strike him |
| `gun` | | | a section whose `hit_power`, `hit_impulse`, `fire_distance`, `bullet_speed`, `air_resistance_factor` and `fire_dispersion_base` are the defaults of the keys below |
| `weapon` | | | the same of a weapon that is there, as it is now; the hit is that weapon's |
| `speed` | 800 | 10..2000 | m/s |
| `power` | 0.5 | 0..100 | of a hit at the muzzle |
| `impulse` | 50 | 0..10000 | |
| `distance` | 300 | 1..1000 | metres |
| `air_resistance` | 1 | 0..10 | |
| `spread` | 0 | 0..45 | degrees |
| `count` | the pellets of the round | 1..32 | bullets that leave together |
| `tracer` | the round's | `true`, `false` | |

- It returns the number of the shot, or `nil` and why there is none. The bullets leave at the beginning of the next frame.
- One module may fire 100 bullets a second, and all of them together 300. Past that `fire` answers `nil`.
  A script loaded by `xms.require` counts for its module; the files of `scripts\` of all modules count together as one.
- There is no flash, no smoke and no sound: play what fits.
- `bullet_hit` is told of the bullets of scripts alone, at the end of the frame, 64 a frame at most. `object` is `nil` for the level
  itself, and `bone` is then -1. `power` is what was left of it there, `material` the name of the surface, `outcome` one of
  `"stopped"`, `"bounced"` and `"passed"`. A bullet that goes on may hit again under the same number.

Feature-test: `xms.bullets_api`, or the word `script-bullets` in the abilities of the engine.

### A hit before it is taken

`actor_on_before_hit` of the game's scripts shows a hit on the player before he takes it. People and mutants have the same:

```lua
-- scripts\register.script of the module
xms.events.on("npc_on_before_hit", function(npc, h, bone)
    if h.tag == "my_mod.acid" then h.type = hit.chemical_burn end
    if h.type == hit.fire_wound then h.power = h.power * 0.5 end
end)

xms.events.on("monster_on_before_hit", function(monster, h, bone)
    if monster:section() == "my_ghost" and h.type ~= hit.fire_wound then return false end -- it takes no harm
end)

local h = hit()                     -- a hit of the module's own, by which its handlers know it
h.draftsman, h.type, h.power, h.impulse = db.actor, hit.strike, 0.3, 50
h.direction, h.tag = vector():set(0, 0, 1), "my_mod.acid"
npc:hit(h)
```

| Event | Asked | The power it shows |
|---|---|---|
| `npc_on_before_hit(npc, hit, bone)` | for every hit on a living person, before he feels anything of it | what the vest and his rank have let through, a share of the full health |
| `monster_on_before_hit(monster, hit, bone)` | for every hit on a living mutant, a rat among them, before its parts and its hide have their say | the whole of it |

- `false` refuses the hit: no wound, no push, no memory of who it was. `nil` takes it.
- What a handler may change, and the limits of a changed value: `power` (0..10000), `impulse` in N s (0..100000), `direction` (any
  length but none; it is made one of 1), `type` (one of `hit.burn` ... `hit.light_burn`, no `hit.dummy`) and `tag`. What is no number
  leaves the hit as it was, and the log says so once. `draftsman` is who dealt it or `nil`, and is only read; `bone` is a number,
  65535 for none.
- **`hit.tag`** is a word of up to 64 letters that a script gives its hit, `""` for every hit of the game itself.
  `actor_on_before_hit` sees it too. It is a name and no more: the types of hits and what protects against them stay as they are, and
  no save and no packet carries it.
- A hit dealt within a handler lands later and is asked about as well. Give it a tag and let it pass, or the two will hit each other
  for ever.
- A handler is called for every bullet that meets a body, and for nothing else of a shot: be short.
- The global `CAI_Stalker__BeforeHitCallback(npc, hit, bone)` works as before and is asked first. While a mod defines it, the
  functions given to `RegisterScriptCallback("npc_on_before_hit", ...)` are that mod's to call, and the engine calls the handlers of
  `xms.events` alone.

Feature-test: `xms.creatures_api`, or the word `before-hit` in the abilities of the engine.

### What people and mutants are after

Events without an answer, told at the end of the frame it happened in:

| Event | Told when |
|---|---|
| `npc_enemy_changed(npc, enemy, before)` | a person turns to another enemy; `nil` for none, or for one who is gone by then |
| `npc_enemy_seen(npc, enemy)` | he catches sight of the enemy he has turned to and makes him out; not again when the enemy was out of sight for a moment only (`react_reacquire_s` in `[ai_tactics]`) |
| `npc_enemy_lost(npc, enemy)` | he has known nothing new of his enemy for the time of his profile (`search_delay_s`) and begins to search |
| `monster_enemy_changed(monster, enemy, before)` | the same of a mutant that is led by its own brain |
| `monster_skill_started(monster, skill)` | a mutant goes over to another row of its skills ("The brain of a mutant"): `"panic"`, `"attack"`, `"eat"`, or a row of your own |

```lua
xms.events.on("monster_skill_started", function(monster, skill)
    if skill == "panic" then xms.events.send("my_mod.beast_flees", monster:id()) end
end)
```

`xms.creatures.skill(monster)` is the row it goes by now, or `nil`. What a person hears is told by `npc_on_hear_callback` of the game's
scripts, as always.

Feature-test: `xms.creatures_api`, or the word `creature-events` in the abilities of the engine.

### The flags of a mutant

A condition of a skill is a word the engine knows ("The brain of a mutant"). One of them is the module's own: `flag:<name>` holds
while a script has raised the flag of that name over this mutant.

```ini
[brain_dog]
my_mod_tamed = 950, Rest, flag:my_mod.tamed          ; above its fight
panic        = 960, Panic, enemy, flag:my_mod.scared, !flag:my_mod.tamed
```

```lua
xms.creatures.set_flag(dog, "my_mod.scared", true)   -- false takes it down
xms.creatures.flag(dog, "my_mod.scared")             -- whether it is raised
```

- `set_flag(mutant, name, raised)` answers whether it was done; what was wrong is in the log. A name is of letters, digits, `_`, `-`
  and `.`, up to 64 of them, and is compared letter for letter; begin it with the id of the module. A mutant carries 32 flags at
  most. Rats and crows have no skills and take no flags.
- No script runs while a mutant chooses: it looks at the flag at its next update.
- Flags are not saved and go when the mutant leaves the level. Raise them again in `monster_on_net_spawn`, by what the module keeps
  in `xms.save_data`.
- An engine without the word leaves out a row that has it and names it in the log: put such rows in a module that asks for the
  ability `creature-flags`.

Feature-test: `xms.creatures_api`.

### How people feel a blow

Besides the wound, a blow throws the barrel of a person aside and makes who goes stumble. The numbers are in `[ai_blow]` of
`dead_air_x64_ai.ltx`, and a module patches single keys of it with its `.ltxp` or `configs\xms\*.ltx`:

| Key | Default | Range | What it is |
|---|---|---|---|
| `hard_push` | 100 | 1..10000 | the impulse, in N s, that is felt in full |
| `hard_wound` | 0.6 | 0.01..100 | the wound that is felt in full, a share of the health |
| `aim_body`, `aim_head`, `aim_arm`, `aim_leg` | 0.8, 1, 1, 0.6 | 0..1 | the share of the hold on the weapon that the hardest blow takes, by where it lands |
| `step_body`, `step_head`, `step_arm`, `step_leg` | 0.35, 0.35, 0.35, 0.7 | 0..1 | the share of the speed it takes |

```ini
[ai_blow]
aim_body = 0.4      ; steadier hands
step_leg = 1        ; a round in the leg stops him
```

A blow weaker than `hard_push` and `hard_wound` is felt by its share of the greater of the two. A value that is no number keeps the
default, one out of its range takes the nearest end of it, and the log names the key. The ability of the engine is `blow-feel`.

### The force of an anomaly

What an anomaly does to those inside comes from its class. The section may name another force (ability `anomaly-force`):

```ini
[zone_my_cold]:zone_mine_gravitational_average
force = burst                  ; looks and sounds as its section says, strikes as a burst
```

| `force` | What it does |
|---|---|
| `none` | nothing: the anomaly is seen and heard, and goes through its phases |
| `burst` | strikes all about it at once, as the electric and the fiery ones do |
| `hairs` | the same, and only movement wakes it |
| `mire` | strikes and slows for as long as the blowout lasts |
| `whirl` | draws in and lifts, then throws out and tears apart |
| `dose` | the longer inside, the more, and to the player alone, as a field of radiation does |
| `weightless` | what is inside has no weight |

- A force reads the keys the anomalies of that kind have always had (`hit_impulse_scale`, `throw_in_impulse`, `time_to_tele`, ...):
  the section has to have them, or inherit one that does.
- A word that is none of these is one line in the log, and the anomaly keeps the force of its class. So does a section without the key.
- An anomaly has one force. Two at once are two anomalies in one place.

### Events of the anomalies

| Event | Given | When |
|---|---|---|
| `anomaly_blowout(zone)` | the anomaly | it strikes: once for each blowout, at the moment of its force (`blowout_explosion_time`), after the artefact it may have borne |

```lua
xms.events.on("anomaly_blowout", function(zone)
    if zone:position():distance_to(db.actor:position()) < 30 then count = (count or 0) + 1 end
end)
```

Only anomalies on the level tell it (ability `anomaly-events`). One that strikes all the while somebody is inside (`dose`) tells it
each time anew, so a handler that plays a sound keeps the time of its last one.

### The air, and its changes

`xms.weather.air()` says what the weather is this frame (feature-test with `xms.weather_api`, ability `weather-air`). It is `nil` while
there is none.

| Field | What it holds |
|---|---|
| `name`, `cycle`, `effect` | what plays now, the cycle under it, and whether the first is an effect of the weather (a blowout, an fx) |
| `clock` | the clock the weather runs by, seconds of the day |
| `rain`, `snow` | what falls at the eye, 0..1 |
| `rain_asked` | the rain of the whole country, 0..1: a shower stands under its cloud and may pass by |
| `wetness` | how wet is what stands in it, 0..1 |
| `temperature` | the air, degrees Celsius |
| `clouds` | how opaque the clouds are, 0..1 |
| `fog_density`, `fog_distance`, `far_plane` | 0..1; metres; metres |
| `sun_height`, `sun_dir`, `sun_shafts` | degrees over the horizon, below zero at night; `{ x, y, z }`, the way the light goes; 0..1 |
| `sun_color`, `sky_color`, `fog_color`, `ambient`, `hemi_color`, `clouds_color` | `{ r, g, b }` |

| Event | Given | When |
|---|---|---|
| `weather_changed(from, to)` | two names | another cycle or an effect of the weather plays. The weather a level starts with is no change; an effect gives two events, as it begins and as it ends |

The numbers are those the picture is drawn with, the layers below in them. Ask a few times a second rather than each frame: each call
makes a table anew.

### A layer over the weather

A module may lay some numbers over the weather without a cycle of its own, over whatever cycle plays (ability `weather-layers`,
feature-test with `xms.weather_api`):

```lua
-- a thick dark fog that comes within ten seconds, half of the way to these numbers
xms.weather.layer("my_mod", {
    fog_density  = 0.9,
    fog_distance = 60,
    fog_tint     = { 0.5, 0.5, 0.6 },
    sun_tint     = vector():set(0.4, 0.4, 0.5),
}, 0.5, 10)

xms.weather.clear("my_mod", 20)   -- and goes within twenty
```

| Function | What it does |
|---|---|
| `layer(owner, values [, weight = 1 [, fade = 3]])` | the layer of the owner becomes this within `fade` seconds (0..600) from what it is now. `weight` is 0..1. `false`: it is not taken, and the log says why |
| `clear(owner [, fade = 3])` | the layer fades and is gone |

| Key | Range | |
|---|---|---|
| `fog_color`, `sky_color`, `ambient`, `hemi_color`, `sun_color`, `clouds_color` | 0..4 each | in place of the weather's own |
| `fog_tint`, `sky_tint`, `ambient_tint`, `hemi_tint`, `sun_tint`, `clouds_tint` | 0..4 each | a factor of the weather's own: a night stays a night |
| `fog_density`, `fog_distance`, `far_plane` | 0..1; 1..9000 m; 50..9000 m | |
| `clouds`, `sun_shafts` | 0..1 | |
| `rain` | 0..1 | how much falls, and how wet it is; with the climate on, in the cold it is snow. Of the rain a storm brings by its timeline a layer only takes |

- A colour is three numbers in a table or a `vector()`. What the layer does not name stays the weather's.
- An owner, by the id of its module, has one layer: a second call changes it. There are 16 layers at once; they lie one over another in
  the order their owners came.
- The rain, the surge of the fog, the picture and the creatures' sight have one weather, and the layer is in it. The weather's name,
  its cycle and its clock are not touched, and nothing of this is in a save.
- The layers go with the level and with the state of Lua: lay yours once the player is there (`actor_on_first_update`), each time.
- A key the weather has not, or a number out of its range, is one line in the log; the rest of the layer is taken.

### Numbers for shaders

A shader of a module, of the interface or of the world, reads the constant `xms_user_<name>`, and a script of the module gives it its
number (ability `shader-numbers`, feature-test with `xms.shaders_api`):

```hlsl
// shaders\r3\my_mod_visor.ps
uniform float4 xms_user_my_mod_visor;   // x: how dirty, yz: where the drop is

float4 main(v2p_TL I) : SV_Target
{
	...
}
```

```lua
xms.shaders.set("my_mod", "my_mod_visor", dirt, drop.x, drop.y)
```

| Function | What it does |
|---|---|
| `set(owner, name, x [, y [, z [, w]]])` | the constant is this from the next frame drawn; what is left out is zero. `false`: it is not taken, and the log says why |
| `clear(owner)` | the numbers of the owner are zero, and their names are free |

- A name is up to 48 of `a-z`, `0-9` and `_`. The first owner of a name keeps it: begin yours with the id of the module. A module has 32
  names, all modules together 256.
- The constant is a `float4`, a `float3` or a `float2`. Any other type is left as it is, and the log says so.
- A number is finite and within a million either way. One nobody has given is zero, and all are zero again in a new state of Lua.
- The constants of the engine are not reached from here.

### Models on the bones of an object

A module may hang a model on a bone of anybody and anything on the level: a cap, a sack, a lamp on a wheel (ability `attached-visuals`,
feature-test with `xms.visuals_api`). It is a picture alone: it has no body, weighs nothing, stops no bullet and is not an item.

```lua
local cap = xms.visuals.attach(npc, "my_mod", "my_mod\\cap", "bip01_head",
    { pos = { 0, 0.12, 0 }, rot = { 0, 90, 0 }, scale = 1.05 })
if cap then cap:remove() end
xms.visuals.clear(npc, "my_mod")   -- all of the module's on him
```

| Function | What it does |
|---|---|
| `attach(object, owner, model [, bone [, place]])` | hangs the model (a path in `meshes`, without `.ogf`) and returns it, or `nil`, and the log says why. Without a bone it hangs on the object itself |
| `remove()` of what it returned | takes it off; `false` when it is not there any more |
| `clear(object, owner)` | takes off all that owner has hung on the object |

| `place` | Range | |
|---|---|---|
| `pos` | -5..5 each | metres from the bone, along its axes |
| `rot` | -360..360 each | degrees: heading, pitch, bank |
| `scale` | 0.01..10 | 1 |
| `shadow` | `false` | it casts no shadow |

- An object holds eight at once. One whose bone is hidden is not shown.
- An animated model stands in its bind pose: it plays no motion of its own.
- A model is drawn while its object is: a large one that reaches far out of a small object goes with the object's edge of the screen.
- The player in the first person casts the shadow of what hangs on him, and sees it where he sees his body; what hangs on his head is then
  before his eyes. The weapon in his hands is another model, and what hangs on the weapon is seen when it lies or another holds it.
- Nothing of it is in a save. It goes with the object when that leaves the level or goes offline: hang it again in the `net_spawn` of the
  object or the event that tells of it.

### Console commands

A module can add console commands of its own: a status line for the player, a switch for its
author, a cheat for its testers. Each one is a line of `[commands]`; the function it calls lives
in the module's own scripts (`gamedata\scripts\<script>.script`), details go into an optional
`[command.<name>]` section:

```ini
[commands]
od_status   = od_cmd.status         ; <name> = <script>.<function>
od_league   = od_cmd.league

[command.od_league]
help  = "Achievements of the league; open ones only with open"  ; the console's help line
args  = [open]                       ; what it takes: shown by help and as the hint while typing
cheat = false                        ; true: runs only in debug mode (-dbg)
```

- The engine registers them as real console commands while the game starts, after every stock
  command, in module load order: `help` lists them, Tab completes them, a key can be bound to
  one. A name is `a-z`, `0-9` and `_`. A name the game already has, or that a module earlier in
  the load order took, is refused with one log line (`! XMS: module [<id>] console command
  [<name>] refused - ...`) and the game's or the first module's command stays; so is a function
  that is not `<script>.<function>` and a `[command.<name>]` without a `[commands]` line. A
  disabled module adds none. Nothing of them is written to `user.ltx`.
- `od_league open` calls `od_cmd.league("open", "<module id>", "od_league")`: the text after the
  name as typed (`""` when there is none), the module id and the command name. The script loads
  on first use; only a function of the script itself counts, not a global it falls back to. A
  string or number the function returns is printed into the console line by line; text may be
  UTF-8 or what the game writes. `xms.command_args(text)` splits the text into words, `"..."` keeping a phrase
  together (feature-test `xms.commands_api`).
- A Lua error never reaches the game: the console prints it with the Lua stack under it and the
  game runs on. The function runs as the module's script, not as the player: a console command
  it runs itself is checked like any script's in protected mode (MOD_CATALOG 9.2). A command
  that runs itself through the console again is stopped eight levels deep.
- `cheat = true` runs only in Dead Air's debug mode - `DEV_DEBUG`, set by `-dbg` on the command
  line and switched by the debug menu; otherwise the console says so and nothing runs.
- `help` may be a string table id as well as text.
- The commands belong to the session, not to a save: they exist while the module is installed
  and enabled - in every game and in the main menu - so a function checks itself whether its
  world is there (`db.actor`, `xms.mode_active`) and says so when it is not.

## Content bundles

Refined's own assets ship as versioned archives in `database\` instead of riding
inside the update payload: the installer fetches them, the game verifies them on
every launch and refuses to start a level while any of them is missing or wrong.
The full contract — manifest format, resolver, repair, the play gate — is in
`CONTENT_BUNDLES.md`. What a mod has to know is here.

### The reserved name shape

A file in `database\` is treated as a content bundle when its name matches this
grammar exactly:

```
xtra_dead_air_x64_content_<group>_<NN>_<hash16>.xdb0
```

| Part | Grammar |
| --- | --- |
| `<group>` | one or more of `a`–`z`, `0`–`9`, `_`; never empty |
| `<NN>` | exactly two decimal digits |
| `<hash16>` | exactly 16 lowercase hex digits (`0`–`9`, `a`–`f`), the first 16 of the packed file's SHA-256 |

A name that fails any of those rules is not a bundle and mounts as an ordinary
archive: `xtra_dead_air_x64_content_pack.xdb0` and
`xtra_dead_air_x64_content_textures_1_deadbeef.xdb0` both load normally. It is
the shape that is reserved, not the prefix.

The match is strict because this grammar is a delete authority. The uninstaller
sweeps `database\` by it, and a content commit moves every file matching it that
the installed manifest does not name out of `database\` into the content cache.
An archive that lands in the shape by accident is therefore not merely refused —
it is moved out from under the game and removed with Refined.

**So do not use the `xtra_dead_air_x64_content_` prefix for a mod archive at
all.** Every other `xtra_*.xdb0` name is yours and behaves exactly as it always
has.

A refused archive is named in the log as `! [content] skipped <name> (<reason>)`
and listed by the `dar_content_state` console command. A refused archive the
manifest does not declare is reported as a notice, not a problem: it does not
mark the installation incomplete and does not stop the game from starting.

### Where bundles sit in load order

Archives mount in byte order of file name (`xr_strcmp`, ascending) and the later
archive wins per virtual path. So bundles mount after `xtra_dead_air_x64.xdb0`
— `.` (0x2E) sorts before `_` (0x5F) — and after `configs`, `meshes`,
`sounds`, `textures`, `levels` and `xtra.xdb0`, which is what makes content
override the base game.

Against a third-party `xtra_*.xdb0` the answer is whatever the byte order says,
and it cuts both ways. `xtra_zzz.xdb0` mounts after the bundles and overrides
them; `xtra_dar2.xdb0` mounts BEFORE them, because at the seventh character `e`
(0x65) sorts before `r` (0x72), so a bundle overrides it. Neither is a special
case worth designing around — work out where your archive lands and name it for
the outcome you want. A mod overriding content is a mod doing its job; a mod
that expected to override content and did not is a mod that got outsorted.

Loose files beat all of it. `$arch_dir$` (`database\`) is listed before
`$game_data$` (`gamedata\`) in `fsgame.ltx` and a second registration of the same
virtual path replaces the entry, so loose `gamedata\`, JSGME layers and XMS
overlays (a module's `gamedata/` mirror and its `[vfs]` mappings) override
content bundles exactly the way they override any other archive. Content changes
nothing about that order.

### Verification never looks at your mod

The startup check, `dar_content_verify` and the repair path look at bundle FILES
in `database\` by name — stat, then SHA-256 — straight through the filesystem,
never at a resolved virtual path. No override can make an installation report
incomplete, and verification can never break an override. The two systems do not
meet.

### Redirects and archive-backed content

`[redirects]` cannot point at anything an archive supplies, and that limit now
covers nearly everything the game ships: the base game's `database\*.xdb*`, the
Refined compatibility archive and the content bundles are all archives. A
redirect target has to be a loose file or a file some module supplies itself.

### Never write into `database\` or the content cache

Dropping a plain `xtra_*.xdb0` into `database\` is still the classic pipeline and
still works. Everything else in there belongs to the content system:

- Never add, edit, rename, move or delete a content bundle. Verification hashes
  every one of them, and a mismatch marks the installation incomplete and blocks
  play until it is repaired — which re-downloads the bundle and discards whatever
  was done to it.
- Never write a file with the reserved shape. It is sidelined on the next commit
  and removed on uninstall, as above.
- Never write into `<game>\.dead-air-x64\content-cache\`. It is download and
  retirement staging: its garbage collector deletes entries by hash name, and the
  uninstaller deletes the whole directory.

Nothing in the engine enforces this — `database\` has no write guard. The
consequence of breaking it is a player whose installation reports itself broken
for a reason that points at the game rather than at the mod.

## Loose particle overrides

Individual particle effects and groups can be replaced or added through loose
files without rebuilding `particles.xr`:

- Location: `gamedata/particles/**` (also works from XDB archives, JSGME
  layers and modules — the engine enumerates the virtual namespace with normal
  VFS precedence, loose files win over archives exactly like other gamedata). A
  module's files are listed in folders the game itself does not have too: the
  folders above a module's file are entered into the namespace with it.
  Content bundles are archives in that same namespace and lose to loose files
  like every other archive.
- Format: the engine's ini-style single-particle formats — `.pe` for an effect,
  `.pg` for a group (the same files the SDK particle editor reads and writes).
  An effect's `.pe` carries its compiled action list - what emits and moves the
  particles, the bytes of the effect's action-list chunk in `particles.xr` - in
  a section of its own:

  ```ini
  [actions]
  size      = 496                      ; the bytes of the list
  data_0000 = 0500000015000000...      ; hex, the bytes in order
  data_0001 = ...                      ; data_0002, ... continue it
  ```

  The bytes become the effect's action list exactly as the archive's chunk
  would. `size` must be the number of bytes the lines decode to, every line an
  even run of hex digits, with no line past the last one the size needs; the
  list must be one the game can run: a count, then that many actions of types
  the game knows, none cut short (a list that ends inside an action, or names an
  unknown type, is malformed). An ini line holds at most 4094 characters - a
  longer one stops the game while the file is read - so a line of 1024 bytes
  (2048 digits) is well inside it. A `.pe` without `[actions]` is read as before
  and the effect it makes has no actions: it emits nothing.
- Naming: the effect name is the file path without extension relative to the
  particles directory. `gamedata/particles/anomaly2/effects/x.pe` defines
  effect `anomaly2\effects\x`; the on-disk layout must mirror archive names to
  replace them.
- Semantics: an existing name is replaced, a new name is added; removing the
  file fully restores archive behavior.
- Playing: whatever is defined here is played by the engine's effects
  (`EFFECTS.md`, "Old particles"): the definition is written anew in the
  language of effects when its name is first played and keeps its looks. A new
  effect is better written in that language from the start: a file
  `gamedata/effects/<name>.effect` comes before a definition of the same name.
- Failure handling: a malformed file is reported in the log with its path and
  the reason and skipped (`! [effects] the file <path> is left out: <why>`, for
  a malformed `[actions]` with what is wrong with it); the archive definition
  stays intact. A list that is cut short or names an unknown type is reported
  when the effect is first played (`! [effects] There is no effect '<name>': the
  action list of ...`). The summary line of the start is
  `* [effects] <n> effects and <m> groups of particles.xr, <k> of them in loose
  files, <b> broken`.
- Names between files: a group finds its effects, and the effects it starts with
  one, with a particle's birth and with its death, once everything is read. A name
  no effect has is left out of the group with a line in the log that names both,
  and so is an effect without an end as the child of a birth or a death: the rest
  of the group plays.
- Limitations: the game reads the effect data of the runtime parser and the
  compiled `[actions]`; the editor's per-action sections (`action_0000`, ... and
  `_effect`'s `action_count`), which only the SDK particle editor compiles into a
  list, are ignored. The base game ships no loose overrides — the capability
  exists for addons.

## Effects of a mod's own

New effects - sparks, smoke, liquids, fires, beams, trails, models that fly about - and crowds of small creatures are
written in the language of [`EFFECTS.md`](EFFECTS.md): a text file `gamedata/effects/<name>.effect`, which plays
under its name wherever the game takes the name of a particle effect. Scripts have the tables `effects` and `crowds` and the class
`effect_object` for them (`EFFECTS.md`, "Scripts"):

```lua
local fountain = effects.play("my_mod\\fountain", db.actor:position())   -- gamedata\effects\my_mod\fountain.effect
fountain:set("rate", 100)                       -- its user.rate
local smoke = effects.play_on(db.actor, "my_mod\\smoke", "bip01_head")  -- goes with the bone
effects.listen("noise", function(record, by) end)   -- what effects tell on a channel
local seat = crowds.add_place("seat", vector():set(10, 0, 5), vector():set(0, 0, 1))
```

## Addon script audit

`tools/compat/lua_call_audit.py` statically checks a script tree against the
engine's exported Lua bindings before an addon silently loses behavior:

```bash
python tools/compat/lua_call_audit.py --bindings lua_help.script --scripts <addon-scripts-dir>
```

- `--bindings` takes a `lua_help.script` dump produced by the engine's bindings
  exporter (or a JSON inventory from `lua_help_inventory.py`).
- Conservative by design: it audits `db.actor:method(...)` calls and
  `namespace.func(...)` calls for namespaces the engine really exports;
  dynamic constructs are ignored, not guessed.
- `--json`, `--baseline`, and `--allowlist` support CI usage; the exit code is
  non-zero only for new, unreviewed findings. `--selftest` runs the built-in
  parser fixtures.

## Scope-driven HUD bones

Weapons can hide or show first-person model bones depending on whether a scope is
mounted. Three optional keys, all inert when absent:

| Key | Section | Effect |
| --- | --- | --- |
| `scopes_hide_bone` | weapon | single bone, hidden while a scope is attached |
| `scope_hide_bones` | scope | list, hidden while that scope is the mounted one |
| `scope_show_bones` | scope | list, visible only while that scope is the mounted one |

```ini
[wpn_ak74]
scopes_sect = wpn_addon_scope, wpn_addon_scope_susat
scopes_hide_bone = iron_sight_rear

[wpn_addon_scope_susat]
scope_hide_bones = gas_tube_cover, carry_handle
scope_show_bones = riser_block
```

Rules and limits:

- Lists are comma separated. Spaces are accepted and normalised to commas, so the
  canonical on-disk form stays comma separated and XMS `+key` / `-key` list
  composition keeps working.
- Bone names are matched case-insensitively; they are lowercased on both sides.
- A name absent from the current visual is skipped silently. Nothing is logged, so
  a typo looks exactly like the key doing nothing.
- Any bone of a visual can be named; a visual has up to 256 of them.
- The keys apply only while `scope_status` is attachable. A weapon with a permanent
  scope, or one whose scope was promoted to permanent by an upgrade, ignores them.
- Visibility affects the first-person model only. The world model is untouched, which
  matches the reference implementation.
- Bones are returned to the model default when the weapon leaves the player's hands,
  so a weapon that shares its HUD section with another one never inherits its state.

## The weapon's own HUD bones

The first-person model may also hide bones of its own, show one magazine of several and keep the mark of a collimator
for an aiming eye. Optional keys, all inert when absent:

| Key | Section | Effect |
| --- | --- | --- |
| `hidden_bones` | weapon | list, never shown |
| `magazine_bones` | weapon with `magazined = true` | one bone for each kind of `ammo_class`, in its order; only that of the kind loaded is shown, and none while the magazine is out |
| `collimator_bone` | weapon | single bone, shown only while the weapon is at the eye |
| `hidden_bones` | upgrade | list the upgrade takes away |
| `visible_bones` | upgrade | list the upgrade brings back |

```ini
[wpn_custom]
magazined = true
ammo_class = ammo_5.45x39_fmj, ammo_5.45x39_ap
magazine_bones = mag_steel, mag_black
hidden_bones = stock_folding

[up_custom_stock]                ; the section an upgrade names in `section`
visible_bones = stock_folding
hidden_bones = stock_wood
```

The bones of the weapon are set first, then those of its upgrades in the order they were installed - of two words on one
bone the later stands - and the rules of the mounted scope last. These keys do not ask for an attachable scope; names,
absent bones and the world model are treated as above.

## The magazine on the icon

`magazined_icon = true` in the section of a weapon with `magazined = true` draws its magazine on the inventory icon: the
addon picture (`inv_grid_addon_*`, else `inv_grid_*`) of the ammunition loaded, at `magazine_x`, `magazine_y` pixels, and
over it the addon picture of the weapon itself. Both are gone while the magazine is out, and weapons that look different
lie in different cells.

## Fire modes

`fire_modes` lists the rounds of a queue in every mode, `-1` for as long as the trigger is held; the last one is chosen at
first. The shotguns of the classes `WP_BM16` and `WP_SHOTG` obey it too: `fire_modes = 1, 2` lets the player choose one
barrel or both. A weapon whose section has no `fire_modes` fires single shots in the player's hands.

## Optional sounds of a weapon

Each may stand in the section of a weapon and, in its place, in that of an upgrade; a weapon without one is silent there.

| Key | Heard |
| --- | --- |
| `snd_unload` | as the player unloads the magazine in the inventory, once for a stack; not when the engine or a script unloads |
| `snd_aim_in` | as the weapon is raised to the eye |
| `snd_aim_out` | as it is lowered, by a reload or a script too |

## Weapon misfire ceiling

`misfire_condition_ceiling` is the condition above which a weapon never begins to
misfire, whatever curve its own `misfire_start_condition` describes. It is read from the
weapon section first and falls back to a global default in `[inventory]`, so an addon can
retune the whole game in one line and still special-case individual weapons.

```ini
[inventory]
misfire_condition_ceiling = 0.75   ; applies to every weapon that does not override it

[wpn_custom_prototype]
misfire_condition_ceiling = 0.95   ; this one is meant to be unreliable even in good shape
```

- The engine default is `0.75`. Set `1.0`, globally or per weapon, to disable the cap and
  get the stock curve back.
- The cap only ever removes malfunctions relative to the section's own curve. A weapon whose
  curve already starts below its ceiling keeps its own, lower threshold untouched.
- The HUD condition warning uses the capped threshold too, so the indicator and the actual
  behaviour agree.
- The legacy `misfire_probability` formula keeps its own built-in 0.95 floor even when the
  ceiling is disabled.

## Weapon faults: fouling, deformation, breakage

The faults of the player's weapon (the `condition_avail` / `st_condition_type_N` list of the
original) come from use and neglect, not from a per-shot lottery. The original rolled three
independent chances on every shot, with no memory: the expected time to the first dirty fault
of an AK-74 was ~195 rounds, but 14 % of magazines produced one within the first 30 rounds and
a fault could land on a brand-new weapon. The rework keeps the original's expected values and
replaces the distribution with three accumulators per weapon:

- **Fouling** - rounds since the last cleaning. The first dirty fault (mainspring, return
  spring, barrel, sear, firing pin or bolt - ids 3, 5, 11, 16, 19, 22) lands at a threshold
  drawn once per cleaning cycle with +-15 % play; later ones at `fault_fouling_repeat` of the
  interval. The tooltip announces the fouling from half of the interval on. A kit or the
  mechanic clearing any dirty bit starts a fresh cycle.
- **Deformation** - durability only. Above `misfire_condition_ceiling` (0.75) nothing bends.
  Below it the progress advances at the original's `d2` rate, scaled by how far below the
  ceiling the weapon is and by its fouling (a filthy gun wears up to twice as fast). The pool:
  worn receiver and mainspring, the deformed parts, split grip, broken stock, and the
  selector/sight-rail/muzzle-thread/handguard faults on a weapon that has more than one fire
  mode / an attachable scope / silencer / launcher - the same gates the loot roll in
  `items_condition.get_break` uses. The separate selector roll on every fire-mode switch
  (44 % per switch at half condition) is gone.
- **Breakage** - a deformed part that keeps being fired. Every shot with n breakable
  deformations present advances the count by n (the original's per-part rate); the break
  lands on the counterpart of one of them (9->10, 12->13, 14->15, 17->18, 20->21, 1->2), never
  on a healthy part, at the original's expected `5 x d3` rounds.

Keys, read as engine default -> `[inventory]` -> the weapon section (invalid or non-positive
values fall back):

```
[inventory]
fault_fouling_rounds = 50     ; x condition_coeff / ((condition_shot_dec + 0.0001) * 1000) rounds to the first dirty fault
fault_fouling_repeat = 0.5    ; later dirty faults at this fraction of the interval
fault_deform_rounds  = 100    ; the original d2 numerator (bias 20 is built in)
fault_break_rounds   = 250    ; the original 5 x d3 numerator (bias 5 is built in)
```

`condition_coeff` keeps its original meaning - higher is more reliable - and the stock
`[default_weapon_params]` sets it to 3 for every weapon; the reliability upgrades that lower
`condition_shot_dec` stretch every interval as before. With the defaults: AK-74 195 rounds to
the first dirty fault (then every ~97), PM 188, SPAS-12 100, SVD 136; a deformation at 50 %
condition after ~640 / 620 / 360 / 470 rounds and never above 75 %; a breakage ~490 / 470 /
255 / 345 rounds after a deformation at 50 %. NPC weapons are untouched: the loot roll of
`items_condition.script` stays the only source of their faults.

Repair data is not part of this: the kits, their masks and condition floors, and the
mechanic's price are the stock ones. Two stock data gaps remain as they are and are only
noted here - `wpn_ak74u` and `wpn_wincheaster1300` carry no `condition_avail` and therefore
never fault, in the engine or in loot (an addon closes it with the AK-74 or shotgun mask), and
the cracked gas tube (id 24) is repaired by the mechanic only, so the rework never produces it
in play (loot still can).

The accumulators live in the `WFL1` chunk of the `.scov` sidecar (`SAVE_COMPATIBILITY.md`);
the original 0.98b ignores them and keeps the fault mask, an original save starts them at
zero, with a weapon that already carries dirty faults treated as one cleaning cycle in.
Read-only from Lua: `obj:get_weapon_fouling()` (rounds), `obj:get_weapon_fouling_ratio()`
(0..1 of the interval), `obj:get_weapon_stress()`, `obj:get_weapon_wear_progress()`. No
setters: a script cannot desync the accumulators from the mask; clearing bits through
`set_weapon_condition_type` resets the matching accumulators. `wpn_fault_dbg 1` (session
only, never saved) logs every shot's accumulators as `[wfault]`.

The misfire weights of the fault bits in `CWeapon::CheckForMisfire` are the Dead Air 1.0
values imported with the 1.0 mechanics (0.01 / 0.02 / 0.03 / 0.07 / 0.10 and 0.99 for the
broken firing parts); the x86 0.98b build used 0.03 / 0.05 / 0.15 for the lesser faults. That
difference is a 1.0 decision, not a porting defect, and durability never fed the misfire
chance in either build: misfires come from the fault bits and the ammo's `misfire_chance`.

The rate of fire follows 1.0 as well: a fouled or worn mainspring lengthens the pause between two
shots by 0.10 or 0.30 of it, a fouled or worn return spring by 0.20 or 0.40 in every mode but the
single one, each times a random 0.5 to 2.5. A weapon whose pause is 0.3 s or longer is not slowed,
and no pause grows past 0.3 s.

## The engine is called Grizzly

The engine reports itself under that name, which changes a handful of names an addon or a tool
may have hard-coded. It was called OpenXRay before. Nothing
was removed: every old name still works, so a mod written against an earlier one keeps running.

| What | Was (OpenXRay) | Is | If you used an old one |
| --- | --- | --- | --- |
| Log banner and file | `OpenXRay ...`; `appdata\logs\openxray_<user>.log` | `Grizzly ...`, `appdata\logs\grizzly_<user>.log` | A tool that opens the log by name has to follow. The profiler files carry the same prefix; there is no separate `_lua.log`, scripts write to the one log. |
| Engine settings file | `configs\openxray.ltx` | `configs\grizzly.ltx` | Still read: the new name wins, then `openxray.ltx`. |
| Engine string file | `configs\text\<lang>\openxray.xml` | `configs\text\<lang>\grizzly.xml` | Still recognised; either counts as "the engine's own file" when the folder holds nothing else. |
| Lua accessor for it | `openxray_ini()` | `grizzly_ini()` | Still exported and returns the same thing. A public Lua name is never withdrawn. |
| Shader cache | `appdata\shaders_cache_oxr` | `appdata\shaders_cache_grizzly` | The old folders are not read any more: the first start after the update compiles shaders once, and the engine deletes the old folders in the background. |
| RenderDoc captures | `appdata\captures\openxray` | `appdata\captures\grizzly` | A diagnostic path only. |

Unchanged on purpose: the `xray` C++ namespace and the `xr*` module names, because those are
X-Ray rather than the fork; the upstream links in source comments; and the copyright headers of
the files that carry them. `docs/dead-air/UPSTREAM.md` says what the engine descends from.

## The quality preset owns the quality settings

There is one control for how the game looks at a given cost: the preset list at the top of the
video tab. Everything else on the tab is the display (resolution, window, frame cap, vsync), the
picture (gamma, contrast, brightness, the two fields of view, colour correction) or taste -
grass height, sun shaft strength, sharpen, bloom, chromatic aberration, depth of field,
technicolor, grain (`r2_vignette`, which draws the grain and no vignette) - and nothing that a
preset also writes. A row for a value the preset owns is a second control for one value, and the
player who moves it finds it moved back.

The tab is one list, `video_page` in `ui_mm_opt.xml` and `ui_mm_opt_16.xml`, built by
`ui_mm_opt_video.script`: the taste rows used to sit on an advanced page behind a button, and the
two buttons between the pages are gone with it. Since 1.5.0 the list is grouped into subsections
and scrolls on both layouts, like the game tab; Sound and Controls are built the same way now (see
"Options -> Video, Sound, Controls" below). The hint of a row - `st_da_x64_video_hint_<name>` in
`text\<lang>\dead_air_x64_video.xml` - sits on the row window and shows wherever the cursor is on the
row; captions and controls carry none, or two hints would pop up at once. The eight taste rows keep their
`mm_opt_video_adv` options group, so Cancel, preset changes and saving treat them exactly as
before.

What follows from that, for anyone shipping a preset file or a menu page of their own:

- `rspec_minimum|low|default|high|extreme.ltx` is replayed in full every time the renderer comes
  up (`xrRender_apply_preset()`), not only when a preset is chosen. `user.ltx` executes before
  that and still carries preset-owned values from its own last save - below the `_preset` line
  that would have set them - so the file has to lose to the preset. The values it saves are
  corrected on the way out, so a `user.ltx` written by an older build heals itself after one run.
  The game's own files name only what the presets differ in; what all have alike (the sun is on, the
  depth of field) is set before the file, so a file of yours may still name it, and a
  command that does nothing any more is still accepted ([the ladder](VULKAN_RENDERER.md#22-quality-presets)).
  A session override still works: the console command applies until the next start, as always.
- `xrRender_sync_preset_derived()` runs right after the file and has the last word on everything
  `configs\engine\quality_presets.ltx` names, so a preset file that carries a value from both worlds does not fight it: a
  module changes such a value by its key there. Five of
  those switches (shadow map size, AO technique, grass density and radius, visor droplets) used
  to be held back on renderer start because the menu also showed them; the menu does not any
  more, and they follow the preset like the rest.
- Anti-aliasing is the player's own saved choice (1.5.0): `r__aa` (`st_aa_off`, `st_aa_fxaa`,
  `st_aa_smaa`, `st_aa_taa`) drives the runtime-only `r2_fxaa`, `r__smaa` and `r__taa`, which a
  preset file must not set. Choosing another preset brings that preset's `r__aa` and grass distance
  (1.7.0), and the player may change both after; a replay of the same preset leaves them alone. A
  saved profile without an `r__aa` line takes its preset's. AMD FSR (`r__fsr`) and NVIDIA DLSS
  (`r__dlss`) replace anti-aliasing while either runs and switch each other off; frame generation
  is `r__framegen`, the low latency mode `r__low_latency` (1.7.0), the HDR output `r__hdr_output` with its two
  levels (1.7.0, `OUTPUT_TRANSFORM.md` section 4): the player's own choices too, which no preset touches. See `VULKAN_RENDERER.md` section 6 for the whole console contract.
- `appdata\qa_autoexec.ltx`, the measurement hook, still executes last of all.
- Every node of the old basic and advanced pages is still in `ui_mm_opt.xml` and
  `ui_mm_opt_16.xml` (`tab_video`, `video_adv`), next to the new `video_page`. An addon that ships
  its own `ui_mm_opt_video.script` or `ui_mm_opt_video_adv.script` gets exactly the page that
  script asks for.
- `ui_mm_opt_main.script` belongs to the game, not to Refined, and it still builds the advanced
  page and reaches into it by name: the scroll list it clears and refills from `m_preconditions`
  on every refresh, and three controls (`texture_lod_track`, `tab_ao_opt`, `combo_ssao`).
  `ui_mm_opt_video_adv.script` is that and nothing else now - an empty list and the three
  controls as hidden children of a page nothing opens - so the stock script and every addon copy
  of it keep working. The controls read and write their console values as before, which costs
  nothing: the options manager writes back only what the player changed. The video tab keeps
  its list under its own name (`self.list`), never `handler.scroll_v`, which the stock refresh
  would empty.
- The rows of the picture come from `configs\dead_air_x64_video_options.ltx` (see
  [The options window](#the-options-window-ten-pages-from-data)). A row whose command the running renderer lacks is left
  out, and a `[caps]` row only shows where `r__caps` reports its key (the DLSS row on NVIDIA RTX, for example).
- The renderer is no choice since 1.7.0: Vulkan (`renderer_r6`) is the only one. The `renderer`
  command is fixed to `renderer_r6` and never saved, a `renderer` line of an older `user.ltx`
  changes nothing, and `-r1` to `-r6` on the command line are ignored. Scripts that compare the
  renderer's id take the paths of the old R3 and up. The video tab builds the renderer combo
  hidden, because `ui_mm_opt_main.script` reads it on every refresh; in the old `tab_video` layout the rows below
  it moved up into its place and its nodes sit in the freed slot at the bottom, so a page script
  that still shows them covers nothing.
- Two more rows left the advanced page: the screen-space sun shafts (`r2_sss_enable`) ride the
  preset from High up - five full-screen passes, +0.63 ms at 1080p, which a weak card pays
  several times over - and the visor dirt (`r2_lensdirt`) is on everywhere but lights only behind
  a mask HUD (see The visor). Both are runtime commands now: a session override, never saved.

## Mod shaders on the Vulkan renderer

The renderer runs the `shaders\r3` files with one extra define, `SMAP_ARRAY`: the
sun's shadow map is a `Texture2DArray`, so a shader that samples `s_smap` goes through `SMAP_TC(uv)`
from `shadow.h` instead of a bare `float2`.

- **Always defined**, for shaders that ask: `SM_5`, `FP16_FILTER`, `FP16_BLEND`, `USE_HWSMAP`, `USE_HWSMAP_PCF`,
  `USE_BRANCHING`, `USE_VTF`, `SAD4_SUPPORTED`, `GBUFFER_OPTIMIZATION`, `USE_GTAO`, `SSAO_QUALITY` 3. **Never defined**, as what
  they stood for is gone: `USE_MSAA` with its kin, `USE_HBAO`, `HDAO`, `USE_SSAO_BLUR`, `SM_4_1`, `USE_TSHADOWS`, `DOUBLE_PRECISION`,
  `EXTENDED_DOUBLES`. A shader takes its branch without them.
- **Ambient occlusion.** The engine makes it before the combine, ray traced or GTAO by the player's settings, and
  `combine_1.ps` reads the finished one: `Texture2D<float> s_occ`, `s_occ.Load(int3(pixel, 0))`, 1 where nothing is
  occluded. A `combine_1.ps` made from the original's (`#include "ssao.ps"`, `calc_ssao`) still computes that shader's own,
  whatever the settings say, and gets its `ssao_kernel_size` and `ssao_noise_tile_factor`; with `s_occ` in its place it
  takes the player's choice and costs one read.
- **The scene has one target.** The second output of `tonemap()`, `high`, was the original's bright pass. A shader may go on
  writing it to `SV_Target1`; nothing is bound there. The bloom and the exposure read the scene itself.

- **The post process** (`postprocess.ps`, `postprocess_cm.ps`) made for the original game runs on every frame, as it did
  there: a look that is always on - a sepia, a vignette, black bars - may live in it. One that says `#pragma hlsl 2021` in its
  first line runs like the game's own, only while an effector (an injury, a psi field, a blowout, a dream) has something to
  change; a look for every frame leaves that line out.
- **The last pass, the sun shafts and the edge filters** (`combine_2_naa.ps`, `combine_2_aa.ps` and their `_d` forms,
  `sunshaftsmask.ps`, `sunshaftsdisplay.ps`, `fxaa_main.ps`, `smaa_*.ps`) made for the original game or for Refined up to
  1.6.8 read the scene in `s_image`, `sScene` or `s_base0` as they did there: the picture after the tone curve and before
  `ACESFilm`, 0 to 1. The same holds for the copy of the scene a water's or a puddle's shader reads (`$user$ssr`), for the
  traced reflections (`$user$rt_refl`), and for a header brought alone, such as `ogse_reflections.h` or `visor.h`. One
  that says `#pragma hlsl 2021` in its first line reads linear light at the frame's exposure, up to 64, in all of them, and
  a last pass makes the picture of it itself: `da_display` in `da_display.h` (`OUTPUT_TRANSFORM.md`, sections 2 and 3).
- **What falls** is drawn by three scripts, and a mod's copy of one takes its place: `effects_rain.s` the rain's streaks
  (`t_base` is `fx\fx_rain`), `effects_rain_flake.s` the snowflakes and the snow the wind lifts, `effects_rain_splash.s` the
  crowns where the rain lands (`t_base` is `fx\fx_rainsplash1`, the mesh `meshes\dm\rain.dm`). A vertex shader of theirs
  reads what the original's `stub_default.vs` does, in world space: `POSITION`, `COLOR` (`unpack_D3DCOLOR`) with the
  weather's colour and the drop's own alpha, `TEXCOORD0`. Scripts and shaders made for the original game or for an earlier
  Refined work as they are. Where the drops are and how many is the engine's (`WEATHER.md`, "What falls").

### The compiler: DXC to SPIR-V

Every engine shader, a loose override of a mod included, is compiled by Microsoft's DXC into SPIR-V
for Vulkan 1.3 at Shader Model 6.6 (lower when the GPU tops out lower); `dxcompiler.dll` ships next
to `xrEngine.exe`, and there is no other compiler. What that means for a mod shader
(`vulkan-native/SHADERS.md` has the whole binding model):

- DXC's preprocessor reads the source with the engine's include rules and macros and compiles it as
  HLSL 2018 with row-major matrices, or as HLSL 2021 when the shader and every file it includes say
  `#pragma hlsl 2021` in their first line, as the game's own do (mesh and amplification shaders are always 2021). The
  same line says that a pixel shader drawn into the scene writes linear light; one without it writes a display's colour,
  as the original's did, and is converted (`OUTPUT_TRANSFORM.md`, section 3). Constant buffers keep
  Direct3D's packing and an explicit `register()` keeps its slot. The warnings FXC never printed
  (implicit conversions, `for`-scope redefinitions, `register(ps, ...)` effect syntax) stay silent.
- Extra macros: `GRIZZLY_DXC=1`, `GRIZZLY_VULKAN=1`, `GRIZZLY_SPIRV=1`, `GRIZZLY_SM=66`,
  `GRIZZLY_WAVE_LANES=<n>` only where the GPU has wave operations. Put Shader Model 6 code behind
  them. `min16float` needs no macro: it is `RelaxedPrecision`, which every GPU takes; a branch of a
  shader kept for `GRIZZLY_MIN16` is not taken, its full-precision one is.
- DXC refuses what FXC let through:
  - a second `SV_Position` input (a `float4 pos2d : SV_Position` parameter next to an input struct
    that already has one): read the struct's;
  - a texel offset that is not an immediate constant after DXC unrolls the loop
    (`SampleCmpLevelZero(..., int2(col, row))` inside a loop): fold the offset into the coordinate,
    `tc + float2(col, row) / size`;
  - DX9 effect types such as `uniform texture2D`: write `Texture2D`;
  - code that needed `D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY`.
  16-bit types (`min16float`, `float16`) in a constant buffer fail as well.
- A shader DXC cannot build is not made: the log gets `! [dxc] <shader>: <first error>` with the
  defines it was compiled with, and what draws with it draws nothing. There is no second compiler to
  fall back on, so fix the shader.
- Cache: `appdata\shaders_cache_grizzly\r6_v3\<file>\`, keyed by the text of the shader and of every file it
  includes and by the settings' macros they name, so an edited file recompiles and a setting recompiles only
  the shaders that read it. A macro is seen when its name is written whole: do not put one together with `##`.
  The release's own shaders come precompiled with the game.
- Check without the game: `python tools\qa\Check-DxcShaders.py --filter <name>` compiles a shader
  the way the renderer does, in every permutation; `python tools\qa\Check-ShaderLinkage.py --filter
  <name>` links it against every pass that uses it.
- `-dxc_plain` on the command line compiles the engine shaders without the wave and quad paths (a
  driver that mishandles them).

### Stage linkage

- **A pixel shader input its vertex shader does not write reads garbage**, as it did on Direct3D
  11: the renderer matches the stages by semantic and index and gives an unwritten input a
  location nothing writes (`vk_spirv.cpp`). A pipeline the driver refuses is skipped, with the
  file names in the log once (`! a graphics pipeline was refused (<result>): vs <name>, ps <name>`).
  `python tools\qa\Check-ShaderLinkage.py --filter <name>` checks a shader against every pass
  that uses it before the game ever loads it.

### Model vertex shaders

The shipped vertex shaders of the models in the G-buffer and in the shadow maps (`deffer_model_flat.vs`,
`deffer_model_bump.vs`, `shadow_direct_model.vs`, `shadow_direct_model_aref.vs`) take the draw's matrices and light from
a record by the draw's index: `da_draw_record.h` gives them the names `m_WVP`, `m_WV`, `m_W`, `L_material`,
`hemi_cube_pos_faces` and `hemi_cube_neg_faces` over it, and draws that differ in nothing else go out as one call. A
shader of a mod that does not include it gets the constants of those names, set for every draw, and looks as it did; it
is drawn an object at a time. To take part, include `da_draw_record.h` after `common.h` and `skin.h`, add
`DA_DRAW_INPUT` to the parameters of `main` and call `da_draw_begin( DA_DRAW )` first in it.

### Tree and grass vertex shaders

Trees that are not SpeedTree plants are drawn instanced: a vertex shader reads an instance's values (`xform`,
`xform_v`, `c_scale`, `c_bias`, `c_sun`, `c_tree`, `c_tree_prev`) through `tree_instance.h` when
`tree_instance_control.x` is above 0.5 and from the constants of the draw otherwise, as the shipped
`deffer_tree_flat.vs`, `deffer_tree_bump.vs` and `shadow_direct_tree.vs` do. A tree shader of a mod that
does not include `tree_instance.h` is drawn a tree at a time and looks as it did. A block under
`#ifdef DA_TREE_GD` in a shader made for an earlier version is never compiled.

The maths of the grass cards is in `da_detail_common.h`; every constant there is a parameter, so the
includer's constant layout stays put.

### Ray tracing sees materials through their shader flags

The RTX category builds its scene from the level's static geometry and sorts materials by shader
flags, never by names: a visual enters when element 0 is an opaque-priority pass
(`iPriority / 2 == 0`), not strictly back-to-front (glass, water, decals) and not distortion-only;
a pass whose pixel shader is an `*_aref` one is alpha-tested, resolved against the alpha of the
texture bound to `s_base` in pass 0 (the first texture when there is none). Of the multiple-use models, `rigid` ones (stumps, logs)
cast traced shadows; tree crowns and trunks appear only in reflections, and trunks near the root in
the ambient occlusion. Vegetation never casts a traced shadow: its shadow maps keep the sway. New
static geometry of a mod is traced without any change.

### Video rows and `r__caps`

The RTX group of Options -> Video (ray-traced reflections, sun shadows, ambient occlusion, ray
tracing quality) is shown on every GPU and active where hardware ray tracing is; no quality preset
touches it. Variable rate shading rides the quality presets (High and Extreme). A script reads what the session can run from
`get_console():get_string("r__caps")` (`rt`, `rt_tier`, `vrs`, `sm`, `dlss`, `fsr`,
`xess`, ...; the keys are listed in `VULKAN_RENDERER.md` section 6).

### The sky

A weather's keys name their pictures as they always did, and a picture is drawn as it was painted at the hour it is of. Over
that hour's sun the engine turns it to where the sun stands and tints it for the sun's height (WEATHER.md, "The sky"). A
picture without a sun in it, and a weather effect's, stay as they are; with `dynamic_sun_dir = false` in the `[environment]`
section, where the sun stands as the keys say, every picture does.

- `$user$sky0`, `$user$sky1`, `$user$env_s0` and `$user$env_s1` are the sky of the moment: both names of a pair are one cube,
  already mixed, and a shader that mixes the two by the weather's weight gets the same. They have mips: `SampleLevel` with a
  higher level reads a blurred sky.
- A dome of a mod's own (`sky2.ps`) that samples `s_sky0` and `s_sky1` gets the pictures as they were painted. The game's
  `sky2.vs` hands it what the original's did: `COLOR0`, the sky's colour with the exposure in it and the second picture's share
  in `w`; `TEXCOORD0` and `TEXCOORD1`, the looks into the two pictures; and beyond the original's, `TEXCOORD2`, the direction in
  the world, and `TEXCOORD3`, the exposure the colour carries. Its two targets of the original (`SV_Target0`, `SV_Target1`) may
  stay: the first is taken into the scene as light, the second goes nowhere.
- Either of the two may be replaced alone: of a vertex shader the game's `sky2.ps` reads `COLOR0` only, and finds the look and the
  exposure (`s_tonemap`, bound at every stage that reads it) by the pixel.
- To show the sky the reflections and the haze have, include `da_sky_relight.h`: `da_sky_picture(i, dir, light)` gives the look
  into picture `i` for a direction of the world and what its colour is multiplied by.
- The flash of a discharge is in the colour the vertices of the dome bring: with a mod's own `sky2.vs` the dome lights up whole,
  as the original's did. The game's `sky2.vs` takes it out, and its `sky2.ps` puts a glow about the discharge
  (`da_flash_glow`, `da_flash.h`).

## How far things are drawn

Every distance the preset sets follows one rule: Minimum sits exactly where the distance was
before it had a ladder - the value every preset used to share - and each preset above goes
further, up to what current games ship (Unreal's default cascades reach 200 m, Unity HDRP's
500 m, virtual shadow maps the horizon; open worlds draw grass 100-200 m out). A distance where
current games stop short of ours is not cut. The ladders are lines of `configs\engine\quality_presets.ltx`:

| Preset | Sun shadows (box / fade end) | Grass shadows | Grass | Puddles | Wet ground / rain map | Water reflections |
| --- | --- | --- | --- | --- | --- | --- |
| Minimum | 160 / 140 m | 40 m | 60 m | 20 m | 20 m / 512 | cubemap |
| Low | 200 / 175 m | 50 m | 90 m | 40 m | 30 m / 512 | 150 m |
| Default | 240 / 210 m | 60 m | 105 m | 60 m | 45 m / 1024 | 250 m |
| High | 300 / 262 m | 75 m | 133 m | 90 m | 65 m / 1024 | 350 m |
| Extreme | 360 / 315 m | 95 m | 200 m | 120 m | 90 m / 2048 | 500 m |

The sun is drawn through the cascaded path - the only one since 1.7.0 - where the reach is the far
cascade's box and the fade inside it (`accum_sun_far.ps`), and those were a fixed 160 m and 140 m.
`r2_sun_far` sized only the old single-map path, so the 1.4.2 ladder on it (60-180 m) never reached a
shadow; it and `r2_shadow_cascede_old` are still accepted and do nothing. The middle
box is exactly as far as grass casts (40/50/60/75/95 m), and grass is drawn into the near and
middle maps only: in the far map a texel is a third of a metre and a blade a few centimetres, the
wind moves it by less than a texel, and its shadow there was a block switching on and off - a
patch of ground at middle distance flickered in sun and wind from 1.4.2, when grass shadows first
reached past a 40 m middle box. The fade ends at 7/8 of the far box, where the tuned 140/160 pair had it. The
volumetric shafts are drawn over the far box, so they reach as far as the shadows now. The seam between
two boxes is a band, not a line (1.6.0): over the outer fifth of the near and the middle map's square
(`r__sun_cascade_blend`, a share of its half-width, 0.2) the light crosses over from this map to the
next, where the next one's square holds the pixel. Since 1.7.0 it is a crossfade: both passes
light the band and add up, each with its own share (`da_sun_seam.h`), so the band holds no pattern
whatever the anti-aliasing (the DirectX renderers left a share of its pixels to the next map by
interleaved gradient noise, a still pattern of dots without TAA). Each map has its own casters - the vegetation draws its leaves
into the near one, its clusters into the middle and its blobs into the far one - so at a hard seam
the shadows round the player sharpened into detail at once as it swept over them. Session
overrides, never saved: `r__sun_cascade_mid`, `r__sun_cascade_far`, `r__sun_shadow_fade`,
`r__sun_cascade_blend` (0: the hard seam). Water
reflection ranges are the `REFL_RANGE` tiers of `ogse_reflections.h` (100/140/180/220 m before,
the sample count along the ray raised with them).

What it costs, at 1080p on Extreme on the QA rig, standing on the marsh at noon: 11.99 to
13.66 ms a frame, and all of it is the grass radius - with grass back at 100 m the frame is
11.67 ms. The longer cascades cost 0.1 ms in the sun pass; grass shadows at 95 m, puddles, wet
ground and the reflections measured inside the noise. The middle box at 95 m instead of 64 m is
another 0.07 ms in the sun pass (2.42 to 2.49 ms, noon on the marsh), and grass no longer goes
into the far map at all. The shadow map keeps its old ladder
(1024/1536/2048/2048/2048): 4096 on Extreme sharpens the mid-range edges for 2.9 ms more in the
sun pass.

Small static objects had a distance cut of their own (`r__optimize_static_geom`, IX-Ray's): at the
old default `st_optimize_med` a crate, a barrel or a fence span - a bounding sphere under 25 m3 -
was dropped past 50 m, anything under 200 m3 past 150 m, up to 400 m. DOOM Eternal culls by screen
size alone, and over the rookie village the cut saved nothing the frame timer could tell from its
noise, so from Default on there is none (Minimum keeps `med`, Low `low`); what stays is the
screen-size discard every object always had.

Whatever still crosses a draw distance in the main view - that cut, the screen-size discard of
statics and of characters - appears and vanishes over `r__fade_time` (0.35 s; 0 is the old pop) as
a dithered share of its pixels: interleaved gradient noise turning with the frame, which TAA and
the upscalers resolve into a partial coverage (DOOM's stochastic alpha test of its hair; its LODs
switch outright). The verdict has the cut's dead band (15 % of the distance). A static crosses its
distance by where the camera stands, looked at or not, and one met half way through is drawn half way
through; a moving object that enters the view - turning round, out from behind a hill - is drawn at
once. The static G-buffer shaders take the share from `da_fade` (`da_fade.h`); shadows
keep the plain verdict, the same one in every view. QA: `r__fade_qa 0.5` forces half on every object, `r__fade_stats <frames>`
logs how many are drawn whole and how many fading.

## Lamp shadow cache

A shadowed lamp face used to walk the level and draw every static caster in its frustum each frame
(`r2_R_lights.cpp`). Now a face whose transform and size have held for two frames keeps its static
casters' depth in an atlas (`da_smap_cache.cpp`, after DOOM Eternal's cached shadow slices): pages of
2048x2048 in the live map's format, 16 MB each, slots handed out smallest face first. A page is there
while it is needed: a still face without room asks for the next one, a background job makes it and the
face is drawn the stock way until it is ready; there are eight at most (128 MB), and with all of them
full the slots go to the least recently used. A page none of whose faces has been drawn for twenty
seconds is given back, all of them with the level (`SquarePages.h` places the slots, the first page
with room first, so the last ones empty). The frame copies the slot into the face's rect of the live map texel for
texel (`da_smap_cache.ps`, depth from the shader) and draws only what moves on top: characters,
physics objects, the swaying trees (the fill notes them, so a cached face skips the static walk),
grass and shrubs; translucent casters stay live. The face sizes of the lamps step along 32, 48, 64
... 1536 with a 30 % dead band, so a still lamp keeps its slot while the camera walks; a swinging
lamp or the torch never settles and keeps the stock face. The fill takes every static caster in
the frustum, none dropped for its distance to the camera. The picture is the same with and without
it (the user's `light_test` hall at night: 0.2 % of the pixels apart, the lamps' flicker); the game
thread there went 31.7-32.9 to 34.2 FPS on Vulkan, with 90 of
its 101 faces cached. `r__light_shadow_cache` (1; 0 the stock faces, QA: 2 logs the faces' modes and the
pages).

## Lamp lighting: instanced volumes, faces recorded in parallel

The lamps no longer go through the stock accumulation (two stencil
draws and a lighting draw per lamp, each with its own pipeline). An atlas batch's lamps are records
in one buffer and at most six instanced draws of the stock volume meshes, front faces with the
scene's depth test or, where the near plane cuts a volume, back faces with it inverted; one shader
(`da_light_volume.ps`) shades every lamp as `accum_base.ps` did. The shadow faces are culled and
recorded on the worker threads into command lists, run in batch order. Details:
docs/dead-air/LIGHT_VOLUMES.md. For mods: the `accum_spot_*`, `accum_omni_*` and `accum_base`
shaders light nothing there; a lamp's `spot_texture` still projects. `light_test` at night: 39.4
to 45-50 FPS on Vulkan, the same picture.

## The torch: a computed beam, a worn lamp's motion (1.7.0)

A torch that names one of the two stock cookies (`internal\internal_light_torch_r2`,
`internal\torch1`) takes a beam computed in the shaders with the cookie's brightness and spread:
no texels at any resolution (`LIGHT_VOLUMES.md`, section 7). A mod keeps its own look by naming a
texture of its own in `spot_texture` (`torch_set_texture` in scripts) or by shipping a file under a
stock name: both are projected as before.

The beam of the actor's torch follows his look as something worn (`CTorch::UpdateBeam`): it lags
behind a turn by at most 5 degrees and swings back on a spring, sways with the steps by the phase
and the amplitude of the camera bobbing (`[bobbing_effector]`; 0.4 degrees at a walk, 0.9 at a run,
nothing with the amplitudes at zero), drifts by 0.14 degrees with the breath and dips when he
lands, by 1.2 degrees, 2.5 after a fall that hurt. The motion is the same at any frame rate. The
keys of the torch's section keep their meaning: `torch_inertion_speed_min` and
`torch_inertion_speed_max` (rad/s; without the second one the script's `torch_set_inertion` adds to
the first) say how fast the beam catches up, and higher values hold it closer to the look;
`torch_offset` and `omni_offset` place the lights. The torches of other characters shine along
their heads as before.

The torch of the player has two lamps, each with a switch the torch itself keeps: the first (`enable_torch`), which scripts
dress as what is held in the hand, and the headlamp (`enable_torch2`). `torch2_enabled()` tells whether the headlamp is
switched on, and `itms_manager.Torch2` is another name for that, to read and to write. `torch2_set_dark(true)` darkens it for
a moment, a failing battery for one, and leaves the switch alone; the next `enable_torch2` ends it. `torch_enabled()` answers
for the lamp that was switched last. People notice a lamp that can be seen, and a first lamp without a range or a colour
cannot.

## Lamps with `use_extra_light`

A hanging lamp whose section says `use_extra_light = true` (and that has no ambient light of its own) shines with a cone
half as wide and, from the third step of the lighting quality on, with a second, round light of three times its range and
0.35 of its brightness, which stands for the light the walls throw back; `use_extra_shadow = true` gives that one a shadow.
The beam itself has a fifth of the lamp's brightness at every quality when the lamp is of one colour, and all of it when
the lamp has a `color_animator`: that is how such lamps have always been lit, and levels are lit by it.

A zone's idle light with `use_extra_light = true` has the same round light, and its own keeps 0.7 of the colour while that
one burns.

## Lamp falloff

The local lights fell off by the stock window `saturate(1 - d^2/R^2)`: no hot spot, a pool of
light read as a flat disc. They now take DOOM Eternal's and Unreal's shape - the inverse square
with a soft core, `1 / (1 + k d^2/R^2)`, held to zero at the range by `(1 - (d/R)^4)^2`
(`da_light_falloff.h`) - scaled so a surface at half the range is lit as before: about 1.7 times
brighter right under the lamp, darker toward its edge. Surfaces, the volumetric light and the lit
particles alike. Look constants, re-applied by the preset sync: `r__light_falloff` (1; 0 the stock
window, between them a blend), `r__light_falloff_core` (k, 4), `r__light_falloff_gain` (1.7).

## Eyes and signs in the light of a lamp

The eyes of red dogs, pseudodogs, cats, boars, fleshes, chimeras, tushkanos and rats, and the stock road signs return the light of a lamp
to the one who bears it (`SPECULAR.md`, section 6). `configs\dead_air_x64_retroreflection.ltx` says which models and
which textures do; a module adds its own by a patch of that config:

```ini
#file dead_air_x64_retroreflection.ltx
[eyes_of_models]
monsters\my_wolf\*      = eyes_my_wolf            ; every model of the folder
monsters\my_wolf\*_big  = eyes_my_wolf, 1.3       ; the same creature, 1.3 times larger
monsters\my_wolf\*_dead = none

[sheets_of_textures]
my_mod\my_number_plate  = signs                   ; a section of the game's
my_mod\my_barrier       = my_barrier_sheet

[eyes_my_wolf]
eye_left   = bip01_head, -0.06, 0.95, 0.51, -0.37, 0, 0.93
eye_right  = bip01_head,  0.06, 0.95, 0.51,  0.37, 0, 0.93
radius     = 0.008
color      = 0.6, 1.0, 0.4
strength   = 300
spread     = 2.5

[my_barrier_sheet]
color      = 1, 1, 1
strength   = 18
spread     = 1.5
part_white = 0, 0.5, 1, 0.75
```

- **The lists.** A model is named as in `visual`, a texture as the model or the level names it, both without the
  extension. The names take `*` and `?`; of the masks a name fits, the one with the most letters holds. `none` takes a
  name out: a mod whose creature under a stock name has no such eyes says so.
- **An eye** is a line `eye_...`: the bone that moves it, its place and the way it looks, in metres of the pose the model
  rests in (of the model, not of the bone). The place is a point of the eyeball's surface. A bone alone is an eye at the
  bone that looks along z, for skeletons with a bone in every eye. A model may have any number of them. An eye whose bone
  is hidden is not drawn.
- **`radius`** is that of the pupil in metres, `color` and `strength` how many times brighter than a white sheet of paper
  beside it the returned light is, `spread` the angle in degrees between the lamp and the viewer at which half of it is
  left.
- **A sheet** is the first texture of a shader that writes the G-buffer, of the level or of a model. A mark over another
  surface (`effects\wallmark` and its like) and a blended picture are not taken. `part_...` lines, eight at most, are the
  edges of what returns light in the picture: left, upper, right, lower, from 0 to 1. The colour of the picture itself
  goes over the light.
- Lines that cannot be read are told in the log, `! [retroreflection]`.
- The eyes of a creature shut when it sleeps and 5 seconds after its death.

## Decals with normal and gloss

The wallmarks - bullet holes, blood, scorch - are boxes that project their pictures onto the level
and onto things and creatures (VULKAN_RENDERER.md 20). A mark is made as ever: a `wallmarks` list of
a config or a material pair names textures, `effects\wallmark` draws them. Of a mark's shader the
renderer takes the first texture and the blend: a mod that gives `effects_wallmark.s` another blend
has it, a pixel shader of its own in it is not run. The marks lie on what is drawn, so a mark needs
no bias; a model shader of a mod's own (`.s`) takes a body's marks when it states the stencil
reference 3, as the game's do. A blended surface - a shader sorted into the forward pass, as glass is -
takes its marks as flat pictures over what is seen through it, without the normal and the gloss below.

After the albedo each picture is drawn again into the G-buffer's normal and gloss
(`da_decal_surface.ps`), after DOOM Eternal's decals with normal and gloss. No mark has a normal map,
so the mark's coverage - its alpha times how far it moves the surface off the colour that changes
nothing, the 0.5 of a multiply mark - is a height whose slope bends the face normal (taken from the
depth buffer, the tangent frame from the box's axes): the rim of a hole catches the lamp.
Blood (a red mark) is wet, everything else matte. A packed normal cannot blend and the gloss is its
target's alpha, so the coverage is a dither turning with the frame that TAA resolves - without a
temporal filter a cut at half the coverage, which leaves no dots (Vulkan, `da_dither.h`); the write
masks keep every other channel (the per-target mask needs independent blending, which
`CStateManager::SetColorWriteEnable(rt, mask)` turns on). Look constants: `r__wmark_gbuf` (1; 0
the albedo alone, QA: 2 paints every mark whole), `r__wmark_bump` (3), `r__wmark_gloss_blood`
(0.03, wet and no mirror; none while the ground is wet, where the film of the rain is on it), `r__wmark_gloss` (0).

## Ambient occlusion over the frames

GTAO (`gtao.h`, IX-Ray's port) took one static blue-noise pattern, so the same three slices
showed their pattern on every flat wall, and the two lowest presets had no AO at all. Its noise now
turns every frame (an R2 step) and a temporal pass gathers the turns (`gtao_temporal.ps`): last
frame's AO reprojected through the previous view-projection, clamped to this frame's 3x3 range so
a moving occluder leaves no trail, dropped where the stored depth is not the depth landing there
(3 %), blended in at 0.12; a cut or a missed frame starts it over. The filter writes
`$user$gtao_cur`, the temporal pass `$user$ssao_temp` (what `combine_1` samples) and the history pair. The slices follow the preset - 1 on Low (the temporal
pass makes it whole), 2 on Default and High, 3 on Extreme -, and every preset has it: Minimum takes its 2 slices
for every other pixel of every other line (`r__gtao_half`), and the filter gives each pixel its value back by its own
depth (`gtao_filter_half`). `r__gtao_slices`, `r__gtao_half`, `r__gtao_temporal` (1), `r__gtao_blend` (0.12),
re-applied by the preset sync.

## The mix of a module

`gamedata\sounds\**\*.sndmix` says what a module changes in the mix of all sounds and adds to it: how loud the buses are, a
bus of its own, what steps back for what, how many sounds of a kind there are at once, and the states the mix goes into -
a dream, a drug, a drowned head. The names are those of the game's table, `configs\dead_air_x64_sound_mix.ltx`, which
explains every word (SOUND.md, "The mix"); a row of a name the table has changes only the words it says, any other is
new. A module may have several, and a later module goes over an earlier one.

```lua
return {
  sndmix = 1,
  buses = {
    cave  = { parent = "world", volume = -3 },   -- decibels
    radio = { volume = -2 },
  },
  ducking = {
    thunder = { by = { "weapons" }, of = { "ambience" }, from = -40, full = -25, amount = 6 },
  },
  limits = {
    debris = { at_once = 8 },
  },
  states = {
    my_dream = {
      enter = 1.5, leave = 3,                     -- seconds
      others = { volume = 0.4, highs = 0.2 },     -- shares; the tones above 5 kHz
      buses = { inner = { volume = 1, highs = 1 } },
    },
  },
}
```

```lua
level.set_sound_state("my_dream", 1, "my_mod")   -- from 0 to 1; the owner is optional
level.set_sound_state("my_dream", 0, "my_mod")
```

The names `stunned`, `psi`, `pause`, `talk` and `breath` are the engine's: a module that describes one of them has it turned on by
the game itself. `level.set_snd_volume` and `level.get_snd_volume` are the volume of the effects as the scripts have it, as before;
the next level begins with the whole of it. `snd:set_bus("voices")` and
`snd:set_rule("<section>")` put a `sound_object` on a bus or under a rule of the tables. An engine with the word
`sound-states` among its abilities has all of it, `.sndmix` included.

## Sound: the room from the geometry, muffling through walls

The sound engine itself - what mixes and places a sound, the device, the memory, the console's options, what a sound's
file says - is `SOUND.md`.

The level's authored sound zones (`level.snd_env`, the names of `sEnvironment.xr`) cover few places.
Outside them, and in a zone with the room off (`identity`, `open_space`: the rookie village lies in
one), the room is measured: rays go from the listener from wall to wall of the level's collision, and
the materials say what each surface swallows. A cellar rings, a carpeted room does not, a yard answers
from its walls, the open field is dry. A zone with a room of its own
still wins. A sound in another room is heard with that room's reverb as well.

A sound behind a wall loses what the wall is made of and how thick it is; the same sound is heard
round a corner or through an open door if there is a way, and from there. Doors, cars and large
physical objects stand in the way like walls. `[sound] occlusion_scale` bounds what walls take (the
gain a sound keeps behind a thin one; the thickest take two and a half times its decibels),
`snd_occlusion_hf` (2000 mB at 5 kHz) the highs beside. A material is known by its name: one the
engine's table does not list lets through what its sound occlusion factor states. Passable materials -
crowns, bushes, invisible walls - never count.

**What is heard all round** - a sound whose file states the type `world_ambient`, and every flat
(2D) one - goes through walls as before. The sounds of the weather (`[ambient]` channels and effects,
rain, thunder) are heard by how open each side of the listener is: from the window in a house, all
round in a field, and as before on a level without a sky. The rain on a roof (`ambient\rainonroof`) is
heard under it by the roof's material and height.

**Shots and explosions** have layers beside their own recording: a distant shot far away, the echo of
the open country near by, both from `configs\dead_air_x64_sounds.ltx` (`[shot]`, `[explosion]`; the file
says its keys). Every weapon without a silencer and every explosive has them without a line of its own. A
weapon takes others with `snd_shoot_layers = <section of that file>` in its section, an explosive with
`snd_explode_layers`; `off` takes none. A sound that is layers itself (`snd_shoot` naming a section with
`snd_1_layer`, `snd_2_layer`, ...) has only its own.

A sound past 10 m arrives by the speed of sound, so a script that delays a far explosion or thunder by
hand no longer needs to. How far the NPCs hear it, and when, does not change.

**The wind** (the wind service, "Wind service and cloud deck") carries what comes with it: past 50 m under the open sky a
sound from upwind is up to 3 to 5 dB louder and heard farther, one from downwind loses 6 to 12 dB, the highs most. Still air
changes nothing, a rule needs no word for it, and the NPCs hear as before (`SOUND.md`, "The wind").

`snd_geom_reverb` (1; 0 off, 2 logs the rooms that are measured) is for the session. The rooms need
`snd_efx`. The room is heard on what sounds in the world and on the player's own weapon and body,
never on music, the interface or any other flat sound.

**A sound of the level** (`level.snd_static`, the sounds a module adds) is muffled while a wall
stands between it and the listener, whatever type its file states. **The volume of a sound line**
(`snd_shoot = weapons\ak74\ak74_shot, 0.7`: the name, the volume, the delay) holds for shots and
every other sound that plays over its predecessor too; how far the NPCs hear them does not depend on
it. `snd_explode` of a car or a helicopter is read from the model's own `[explosion]`.

**Ricochets.** A bullet that leaves a surface at an angle is heard from the place it struck. The sounds are the key
`ricochet_sounds` of `[bullet_manager]`, a list of names; without the key the game plays its own six
(`dead_air_x64\ricochet`), an empty one turns them off.

## What a broken thing falls into

A prop, a car or a helicopter whose model has a `[destroyed]` section falls into the models listed there, thrown by
`[impulse_transition_to_parts]` of the same model.

- **A part is debris** when its model has one bone with a shape and a mass of 80 kg at most, and no user data. Debris
  is seen and heard, tumbles, lies on the level and on objects, is pushed aside by whoever walks into it and by blasts -
  and is no object: no id, no script callback, nothing in a save; bullets, hands and bodies pass through it. It lies for
  `[autoremove_parts] time` seconds, or without the section for as long as there is room: `r__debris` (set by the
  quality preset) is how many pieces the game keeps, and past it the farthest resting one fades away.
- **Any other part is an object** of the section `physic_destroyable_object`, as it has always been: a heavy one,
  one of several bones, one whose model carries user data. So a light part that a script, a quest or the player's hands
  need gets user data in its model - any section will do.
- What a whirlwind tears apart and what is left of a creature are objects whatever their models say.
- A pane (`breakable_object`) leaves the level in the moment it breaks; its shards are debris for `remove_time` seconds.

## Anomalies: what one is seen and heard by

The keys of an anomaly's section mean what they always did. Beside them the section may name any number of emitters, each
a section of its own; several anomalies may name one.

```ini
[zone_mosquito_bald_loud]:zone_mosquito_bald
emitters = emitter_dust, emitter_second_flash

[emitter_dust]
kind     = particles
particles = anomaly2\gravity_idle00
phases   = accumulate
from     = 200                 ; ms from the beginning of the phase
till     = 1200
offset   = 0, 0.5, 0           ; m from the anomaly's middle, along the axes of the world

[emitter_second_flash]
kind     = flash
phases   = blowout
from     = 450
light_color = 0.6, 0.8, 1
light_range = 12
light_time  = 0.3
```

| Key | Value | What it means |
|---|---|---|
| `kind` | `particles`, `sound`, `light`, `flash`, `wind`, `blast` | |
| `phases` | words of `idle`, `awaking`, `blowout`, `accumulate`, `disabled` | when it lives; without the key in every phase but `disabled` |
| `from` | ms, 0 | the moment of the phase it is set off at |
| `till` | ms, `-1` for no end | of `particles`, `sound` and `light`: it lasts from `from` to this moment of the phase. Particles and a sound without the key are played once |
| `offset` | three numbers, m | |
| `particles`, `sound` | a name | of an effect or a group; of a sound without the extension |
| `light_anim` or `light_color`, `light_range`, `light_range_delta`, `light_shadow`, `light_volumetric`, `light_flicker`, `light_fire_size` | as the `idle_light_*` keys of an anomaly | of `light` |
| `light_color`, `light_range`, `light_time` (s), `light_shadow`, `light_volumetric` | as the keys of a blowout's light | of `flash` |
| `wind_power`, `wind_rise`, `wind_fall` | a share; ms, 300 each | of `wind`: the wind of the place rises and falls round the anomaly |
| `wind_power` | a share | of `blast`: a ring of air pushed out of it |

An emitter with a mistake is left out, and the log names it. A phase shorter than `from` ends before the emitter begins.

- **A phase is as long as its section says at any frame rate**, and what is timed inside it happens in every cycle.
- **Particles that last are there while they can be seen**: past `r__particle_dist` (a fifth further, as for a fire) they
  are let go of and begun again when the player comes back.
- **A disabled anomaly holds nobody**: whoever is inside is let go of, and enters it anew once it is enabled. What it was
  told last holds: no phase that ends meanwhile brings it back.
- **`disabled_particles` and `disabled_sound` are its going out**: played once at that moment, not over what is out already
  and not after a load.

## Artefacts and detectors: what their sections say

Every key below may be left out; without it the thing lacks what the key gives. (The inventory's pictures of an artefact's properties still read `*_restore_speed` and
`hit_absorbation_sect`.)

| Key of an artefact | What it is |
|---|---|
| `af_rank` | the detectors of this rank and above find it: 1 the simple one, 2 the advanced, 3 the elite and the scientific |
| `particles` | shown all the time it lies on the ground |
| `lights_enabled`, `trail_light_color`, `trail_light_range`, `idle_light_shadow` | its glow: `r,g,b` from 0 to 1, metres, whether things cast shadows in it |
| `radiation_restore_speed` | what scripts and the interface tell of its radiation. The dose of every artefact the player carries is given by the scripts of Dead Air; the engine adds none for one on the belt |
| `use_energy` | `true`: on the belt it acts on the player only while something lies in the slot of the battery. That slot is the 16th: the battery says `slot = 15`, and `[inventory]` needs the lines `slot_persistent_16` and `slot_active_16`. The weight it lets him carry asks for no battery |
| `can_be_controlled` | `true`: it can keep out of sight and be led along a path by scripts. With an `af_rank` it hides by itself, 5 s after a detector showed it |
| `det_show_particles`, `particles_bone`, `det_show_snd` | what is seen and heard when such one comes out; now and then the particles alone give it away to a player further than 40 m |
| `artefact_activation_seq` | the section with its way to an anomaly: `starting`, `flying`, `idle_before_spawning`, `spawning`, each `seconds, "sound", r, g, b, light range, "particles", motion` |

What it becomes is a line of `[artefact_spawn_zones]`: `<artefact> = <anomaly>, radius, power`; an artefact without a line
is not activated.

| Key of a detector | What it is |
|---|---|
| `af_radius` | how far it finds artefacts, metres |
| `af_vis_radius` | an artefact that hides comes out nearer than this, metres |
| `af_class_1`, `af_freq_1`, `af_sound_1_` and so on | a section of artefacts it answers for, the seconds between two signals at the artefact and at the end of the reach, the sound |
| `zone_class_1`, `zone_freq_1`, `zone_sound_1_` and so on | the same for anomalies: the scientific detector, and the section `all_zone_detector` for the clicks of the interface |
| `light_enabled` | it is a lamp too; the `light_*` keys that describe it are needed then |
| `light_enable_from_idle`, `light_disable_from_idle` | the lamp is lit once the item is up and goes out as it begins to go down (`true`, as for every lamp without the keys), or burns through both motions (`false`) |
| `light_hud_only` | the lamp does not burn while the item lies on the ground |
| `light_by_torch` | while the first lamp of the torch its owner wears is switched on, the lamp stays dark and the torch shines in its place, as scripts dress it. The game's flashlight and glowsticks have the key from `configs\dead_air_x64_lamps.ltx`, and so has every section that inherits one of them |
| `particles`, `particles_bone`, `particles_enabled`, `hud_particles_enabled` | particles at a bone of its model on the ground and at the first fire point of its model in the hands |

A detector answers for artefacts that lie about, not for those somebody carries.

## Doors, gates, lifts and platforms

The game knows a physics object (`O_PHYS_S` and what derives from it) as a thing that moves by the object's own model; no
key declares it.

- **A leaf on a joint**: the model has a bone `door` with a joint of the type Joint (a hinge) or Slider and limits. The
  end the lower limit gives is the open one, as for the stock `ph_door`. The size is the bone's box, whatever it measures;
  only a bone without one counts as a leaf of 1.1 m.
- **A shell led by an animation**: the user data has `[animated_object]`. Every bone the animation moves is a part of its own.

What follows from it:

- **People open and shut a door on their way** once its script has told of it: `register_door_for_npc()`, or the first
  `on_door_is_open()` / `on_door_is_closed()` - so a sliding door of the stock `ph_door` counts as well. They ask for it
  1.4 seconds before they reach it, for a door that takes longer as much sooner as it takes, up to 4 seconds. Who goes
  through the doorway asks for the door to be opened, who only passes where the open leaf would stand for it to be shut.
  The door itself is moved by its script in `use_callback`, as before.
- **Other creatures do so with `can_open_doors = true`** in their section; without it (the default) a shut door is a wall
  to them, as before. The script of the door gets the creature in `use_callback` as the one who uses it: a script that
  takes its user for a person has to ask who it is before a creature that opens doors meets it.
- **People and creatures wait** for a leaf, a gate or a platform on its way that would meet them within a second and a half,
  for six seconds at most.
- **Whoever stands on a platform goes along with it**, turns with it, walks and jumps relative to it and keeps its speed
  when jumping off: the player, people, creatures. So does whoever stands on a thing at least four times as heavy, the
  roof of a car included.
- An object whose door has been torn off its hinge is a door no longer.
- `is_door_locked_for_npc()` and `is_door_blocked_by_npc()` of an object nobody has registered answer `false`.

## Weapons and bullets: what the numbers mean

- `rpm`, `rpm_mode_2`, `rpm_actor` of a weapon are the rounds a minute it fires, at any frame rate. Several rounds of one
  long frame leave each at its own moment, along the barrel's line of that moment; more than a tenth of a second is not made
  up for. The two heat numbers of a mounted gun (`overheat_time_quant`, `overheat_decr_quant`) are per frame of a game that
  runs at 60 frames a second, and come to the same at any other rate.
- `scope_dynamic_zoom = true` lets the player turn a scope while aiming: from `scope_zoom_factor`, the greatest
  magnification, down to three tenths of it, by steps of `(scope_zoom_factor - 1) * 0.7 / 3`. A scope with a picture magnifies
  the view once the weapon has come up to the eye.
- A shot throws the aim up by `cam_dispersion` and, for each one before it in the burst, by `cam_dispersion_inc`. The recoil
  faults of a worn weapon and `set_actor_recoil_coeff` of a script act on the first of the two; the coefficient holds the
  throw to the sides as well.
- `snd_draw` and `snd_holster` of a bolt's section sound as it is taken to hand and put away, like those of a grenade. Without
  them it makes no sound.
- `actor_menu_inventory.CWeaponAmmo_GetCost()`, where a script has it, answers with the share of their price that cartridges
  cost; the box (`box_cost`) keeps its own. It is asked once a second at most, and without it they cost what their section says.
- `k_ap` of a cartridge against `k_shoot` (fShootFactor) of a material: a bullet gets through a face when `k_ap` is not
  below it and keeps `(k_ap - k_shoot) / k_ap` of its speed; the hit and its impulse go with the speed.
- **A wall is a solid.** From the face a bullet enters by, the engine finds the face it leaves by: a front and a back pair up
  like brackets, a pipe inside a wall is a part of the wall. The bullet loses `density` (fDensityFactor) metres a second for
  every metre in between and pays the second face as well. A face without a back - a fence, a sheet of iron - is a sheet: it
  costs its first face and two centimetres of its density, and nothing in the air behind it. A room with somebody in it is
  no solid. A liquid holds the bullet up to its bed.
- What a bullet strikes on a body is the shape of the bone: a ricochet leaves a box from its side and a cylinder from its
  round, not from the line to the bone's middle. A bullet that has passed bends by the more the more speed it has lost, four
  degrees at most.
- `air_resistance_k` and `gravity_const` of `[bullet_manager]` shape every flight. `k_air_resistance` of a cartridge and
  `air_resistance_factor` of a weapon do not: they say how fast a magnetic beam (`magnetic_beam_shot`) loses its piercing.
- A line of an armour's or a stalker's bone section that names a bone the model lacks says nothing about the other bones.
- The bullets of one shot (the pellets of a load, the fragments of a grenade) that strike the same thing within half a metre
  in one frame are shown together: one sound, louder by the root of their number and at most twice as loud, and three
  effects of dust. Every one of them deals its own hit and leaves its own mark.
- `blast_hit` and `blast_impulse` of an explosive are dealt at once to everybody within `blast_r`, a frame after it goes off.
  At the distance `d` from it a thing in the open takes `r*r / (2*d*d + r*r)` of them - all in the middle, a third at
  `blast_r` - by the side it shows to the blast. What stands between lets `1 - k_shoot` (fShootFactor) of its material
  through. A creature is looked at in its largest bones, any other thing in points of its box, and the mean is what it takes.
  `[explosion_marks]` is one section for all that explodes: within `dist` of it a blast scorches up to `max_count` places
  of the level and every thing it sees - a door, a crate, a car - once, creatures aside.
- Blood (`[bloody_marks]`) lies on the level, on the grass over it and on things whose material takes it (flBloodmark);
  on creatures only around the wounds of a body that comes apart.

## Dismemberment

The dead lose limbs to blasts, close shots and heavy weapons. It is the engine's, for people and mutants alike, for every
model with a skeleton and bodies of the physics on it; a mod has nothing to do for its creatures. The player turns it off
in Options, Gameplay (`g_gore`), and then bodies stay whole.

**How it comes about.** A blow strains the joint next to the place it lands on by its raw power, before armour and
immunities, times the share of its type. A limb that has borne more than its strength comes off when the creature is dead,
at once if it dies of that blow; the living lose nothing and forget the strain in a moment, the dead keep all of it, so any
weapon takes a limb off in the end: a rifle a head in four or five bullets, a plain knife in nine blows, and what has come
off is taken further apart the same way. The strength follows from the model: from how
thick the bodies of the physics are at the joint. A blast strains all limbs, by their distance from the place it struck and by chance; it replaces
the skeleton of bones the game put in the place of a body torn by a strong blast, and what the dead carried stays on him.
The hand that holds the weapon opens before it comes off.

**How it flies.** The impulses of the game's hits are made for a whole body: every pellet of a charge of buckshot has that of
five rifle bullets. What comes off leaves with the body and with 4 N s for every unit of the force that tore it, by its own
mass, which is that of its bones in the model, and never faster than 5 m/s; a hit on it later has as much. The hits of one
instant give the limbs of a dead body no more than that speed either, but for a blast. What a hard blow has driven into the ground
comes off above it.

**Which parts.** Of a man the head, the upper arms, the forearms, the hands, every finger, the thighs, the calves and the
feet, and the trunk comes in two at the waist. Of any creature:

- whatever hangs on a joint of the physics. A branch heavier than `heaviest` of the whole body is a half of it: it has the
  strength of a limb as thick times `halves`, and a piece of a body has no halves any more;
- what has no joint of its own but a word of `ends` in the name of its bone, the first such bone of a chain: a hand, a
  foot, a finger. Its body is made of the box of its bones;
- of a bone with a word of `fingers` in its name every finger apart, when the mesh has them apart beyond the knuckle: the
  skeleton of the game moves the last three by one bone.

**What comes off** is an object of the class `ph_skeleton_object` with the model of the body, whose other bones are gone. It
falls, bleeds, soaks the clothes around the wound, is shot, comes apart further, and is saved: where the cuts are is component 4 of the save
(SAVE_COMPATIBILITY.md, "Components"), which an engine that does not know it leaves alone. A level keeps `pieces` of them,
the farthest goes first.

**The table** is `configs\dead_air_x64_gore.ltx`, section `[gore]`, which a module changes by a patch of the configuration
like any section of the game; every key is explained there. In the section of a creature:

| Key | |
|---|---|
| `gore_strength` | the strength of all its limbs is multiplied by it; 1 without a word, 0: nothing comes off it |

The flesh of a cut is one of the nine slices of the texture `gore\gore_cut`, three in a row, each a round that reaches the
edges of its square; the cut takes the shape of the limb. `[gore_slices]` of the same file says which slice a bone has, by
a part of its name (the first line that fits; `any` is for the rest):

```
hand = 1, palm, -0.45:-0.2:0.25, 0.3:-0.1:0.38   ; the slice from 0, what is at its top, the bones
```

`front` or `palm` is what the top of the picture shows: the front of the body (the belly of a beast) or the side of the
palm. The right of the picture is the outer side of the limb; for the other limb it is mirrored. Every bone is its place
from the middle of the slice, to the right and up, and its radius (or two, across and up), in the radii of the slice: there
the broken bone stands out of the meat.

A script sees the cut bones as hidden ones (`bone_visible`), and the pieces as any other object that spawns.

## Colour grade and foliage saturation

The output transform (`OUTPUT_TRANSFORM.md`) applies a restrained, camera-like grade to the tonemapped value
(`da_grade()` in `shaders/r3/da_tone.h`, constants from `da_grade_params`):

```
r__grade_sat       0.9    ; saturation of everything
r__grade_green     0.8    ; extra factor for green-dominant colour (greens end at 0.72)
r__grade_olive     0.3    ; share of the green channel handed to red: foliage toward olive
r__grade_contrast  1.05   ; contrast around linear middle grey
r__foliage_vibrance 1.1   ; foliage albedo saturation (a plain lerp from luminance)
r__lod_sat         1.4    ; impostor saturation, kept in step with the crowns
```

The grade is part of the look, not a quality tier: `xrRender_sync_preset_derived` re-applies
these values on every start whatever the preset, and the console commands change them for the
session only (they are never written to `user.ltx`). A zero `da_grade_params` constant leaves the
frame untouched.

Why these numbers. The foliage multiplier 1.6 came from the sibling engine, tuned for the old
dull textures; the HD set carries its own saturation and 1.6 on top read as plastic greens.
The grade values follow the current photoreal practice rather than taste: a grade applied at
20-60 % strength keeps highlight and texture detail, greens are what oversaturates first under
outdoor contrast, hue-preserving tonemappers (AgX, ACES) desaturate brights and are then
given a little contrast back to stay punchy.

## Screen-space contact shadows (r__sss)

A short depth-buffer ray march toward the sun in the near sun pass, giving contact shadows
to detail smaller than a sun-map texel (grass roots, small props). The strength follows the
quality preset - 0.6 on High, 0.7 on Maximum, off below - like the other preset-driven
switches; `r__sss 0..1` overrides it for the session, and the preset re-applies on the next
start. Tuning knobs: `r__sss_len` (ray length in metres, default 0.35), `r__sss_thick`
(assumed occluder thickness, 0.5), `r__sss_steps` (8). Limitations inherent to the
technique: only visible geometry casts, and the shadow fades at the screen edge. Ported
from the sibling open-source engine.

Every local light takes the same march toward itself (DOOM Eternal's per-light contact
shadows, `da_light_volume.ps`): at most half way to the light, within 25 m of the eye (fading out
over the last 5), never on the first-person hands. Same knobs.

Until 17.10.2026 the march projected its points to render pixels and tested them as uv, so it stopped at its
first step on almost every pixel and no contact shadow was ever cast; it now runs, with one step per two
pixels of the ray on screen (at most `r__sss_steps`) and the same start on every pixel: a start shifted by a
pixel's noise lay over every shadow as a grid of dots wherever no temporal filter sums the frames: +0.75 ms in the sun's slot at Extreme on the RTX 3070
Laptop, 1440p DLSS Balanced, a 15:30 sun over the bus by the road.

## Wind service and cloud deck

One wind for the whole world. The engine's environment keeps a single wind state - heading,
speed, a minute-scale trend, discrete gust events and a travelling gust field - ticked at a
fixed 60 Hz on its own clock, and every consumer reads that one state at its own position:
grass and tree crowns (each tree is a damped oscillator that follows the gust field with
its own inertia - it lags a tongue and overshoots a little after it), impostors, the wind sound, rain slant, particle systems, the
bullet drift, the actor and NPC movement, light physics bodies (a can or a box a gale can
out-pull from the ground), open water (wind waves stretched along the heading, calm air
leaves a mirror) and the cloud deck, which drifts with the wind aloft - the same log profile
that says a treetop feels more wind than the grass, evaluated at the deck's altitude.

The shader-side maths and the C++ maths are one header (`shaders/r3/da_wind_core.h`), so a
blade of grass, a particle and a cloud shadow agree on what the wind is doing at a spot.

Plants take the wind's strength from this service alone: a weather cycle decides how hard it
blows (its profile below, its rain, the climate's wind), never how far a plant bends. The stock
tree keys of a cycle (`trees_amplitude`, `tree_amplitude_intensity`, `trees_speed`,
`trees_rotation`, `trees_wave`) are not read - Dead Air's own cycles left them out or at zero for
hours, and a gale on such a sky left every crown still. A crown bends with the wind's strength to
the power of 1.4 (drag, less what a crown streamlining in the wind takes off) and swings at its own
natural frequency.

Configuration lives in `configs/dead_air_x64_wind.ltx` (the compatibility archive; a mod
overrides it like any other config):

```ini
[wind_service]
z0 = 0.12          ; surface roughness in metres: 0.03 open steppe, 0.3-0.5 forest/village

[clouds]
altitude  = 1300   ; deck base above the level's ground, metres
thickness = 1200   ; deck thickness, metres (tiers 2-3 march through it)

[wind_profiles]    ; weather cycle name (exact, or the longest substring match) -> base 0..1
storm = 0.95
clear = 0.14

[particle_wind]    ; particle effect name (exact, or the longest substring match) -> wind share 0..1
smoke = 1.0
spark = 0.35
flame = 0.0
```

Particle effects take the wind only when a `[particle_wind]` rule names them: the drift
replaces a particle's horizontal velocity, so a long-lived sprite that was never meant to
travel - a campfire flame, a muzzle flash, a ring on water - would leave its source and sail
off with the weather. An effect no key matches takes no wind at all; the longest matching key
decides (`anomaly` at 0 beats `smoke` at 1 inside an anomaly's smoke), and an exact effect
name wins over every substring. The share scales the wind the particles relax toward, that of the local
sources among it ("Wind").

### Shader fire

A campfire's flame is not a sprite flipbook: the effect names listed in `[shader_fire]` of
`dead_air_x64_fire.ltx` burn as gas on the cells of a grid, and so does the smoke that goes on over the
flame's box. The engine writes an effect out of the preset (`EFFECTS.md`, "Fires"), and it burns in the
place of the particle effect of that name: the campfire object, the group it plays and every script around
it are untouched, and the sparks, the heat haze and the air drawn into the fire stay the sprites they were.
There is no other flame, at any distance and on every preset of the graphics.

```ini
[shader_fire]        ; particle effect name -> preset, or "off" to draw nothing
explosions\effects\campfire_flame = campfire
explosions\effects\campfire_glow  = off        ; the glow sprite the flame replaces

[shader_volume]      ; the same table: the sprites a fire is lit and put out with
explosions\effects\campfire_flame_blowout = off

[hot_air]            ; how strongly an effect bends the picture behind it, 0 to 1
explosions\effects\campfire_distort = 0.2

[shader_fire_campfire]
fluid_base      = 0.12   ; the middle of the fuel bed over the effect's origin, m
fluid_radius    = 0.42   ; its radius, m
fluid_bed       = 0.35   ; how far above and below it a surface still burns, m
fluid_cell      = 0.035  ; the box is 64 x 96 x 64 of these, m
fluid_buoyancy  = 24     ; how hard the heat lifts the gas

[shader_volume_campfire]:shader_fire_campfire    ; read in its place where the file has it
fluid_cooling   = 2.5    ; 1/s: the knob that sets how tall the flame stands
fluid_fuel      = 1.3    ; how much fuel the bed gives off
fluid_flame     = 45     ; how hard a flame's soot radiates
fluid_ceiling   = 1.3    ; the level its strongest colour channel runs up to
fluid_detail    = 2.5    ; how far the fine noise folds its surface
fluid_smoke_per_burn = 0.12 ; soot per unit burned: a dry wood fire smokes little
fluid_ember     = 0.5    ; the glow the hot gas leaves on the wood under it
fluid_douse     = 0.7    ; seconds the flame takes to die when the fire is put out
fluid_smoulder  = 14     ; and seconds the bed smokes on
fluid_smoulder_soot = 3.5 ; how thickly
```

`EFFECTS.md` lists every key that is read, what it changes in the effect and the keys of older versions that nothing
reads any more (`heat_kw`, `intensity`, the `smoke_*` of the plume, `fluid_steam` and others). A mod may also bring the
whole fire: `gamedata\effects\da_fire\campfire.effect` takes the place of what the engine writes for the preset
`campfire`.

The light of a camp fire pulses as an open fire's does (`FIRE_LIGHT.md`): its zone section takes
`idle_light_flicker` (on for a camp fire, off for any other zone) and `idle_light_fire_size` (the width of
the bed in metres, 0.6; a larger fire puffs slower).

The game lights a camp fire and puts one out with groups of their own (`explosions\campfire_enabled`,
`explosions\campfire_disabled`), played over the fire's effect: a sprite flame, a sprite smoke and
sparks. The gas grows from its bed and goes out in its own steam, so `[shader_volume]` turns the
sprite flames and the sprite smoke of those groups off; the sparks stay. A module that brings a fire of its own with
such groups lists their sprites there the same way.

What bounds the cost: thirty steps a second, small cells only within 45 m of the camera (less at the lower qualities of
effects, `r__effects_quality`) and cells twice as large beyond, no steps for a fire that has been out of sight for nine
seconds, and nothing beyond 150 m. `r__gpu_log` shows the drawing of all volumes as `effect_vol`.

#### The fluid blast

Explosions burn the same way. `[shader_blast]` maps a particle effect to a `[shader_blast_<name>]` preset; an explosion
of the game is hooked as a group, for the sprites inside of it are played on their own elsewhere in the world (an anomaly
in Escape plays two of the barrel's). The group gets a blast in addition, and the sprites that it makes redundant are
silent inside that group alone.

```ini
[shader_blast_group]
explosions\explosion_barrel = barrel
explosions\expl_mushroom_01 = barrel   ; the helicopter
explosions\expl_vehichels   = barrel   ; and the cars

[shader_blast_mute]                    ; silent inside those groups only
explosions\effects\expl_benzin_05              = 1
explosions\effects\expl_mushroom_glow00_barrel = 1

[shader_blast_barrel]
blast_radius     = 1.45   ; the ball of fuel the charge is, m
blast_lift       = 0.85   ; its middle over the effect's origin, m
blast_duration   = 2.6    ; how long it lives, s
blast_inject     = 0.20   ; how long the charge is thrown apart, s
blast_speed      = 10     ; how hard
blast_divergence = 8.5    ; how fast what is hot swells at the moment it goes off, 1/s
blast_ring       = 2.2    ; how hard it runs outward along the ground
blast_dust       = 1.6    ; and how much dust that tears up
```

The flash, the shock distortion and the flying debris are not in the mute list, so they still play.

The cloud deck is a world object: one coverage field, rendered once per frame into a 16 km
map around the camera (the Vulkan renderer draws half its rows a frame and the other half the
next, and the whole map when its centre moves a texel, after a frame without the pass and into
a new target: `r4_rendertarget_phase_cloud_map.cpp`), is what the sky shows, what the sun passes shade the ground
with and
what the sun shafts read. Coverage comes from the weather's `clouds_color` alpha - mapped,
because that alpha was the opacity of the old cloud texture and not a sky fraction: a "clear"
cycle gets scattered fair-weather cumulus; the weather's `rain_density` closes it (a storm's
to 0.93). The deck is drawn as a full-screen pass over the sky pixels; the stock cloud dome
(whose cap never reached the zenith) is no longer used. Where the deck is lost in the
weather's fog, an overcast still darkens the sky down to the horizon, as that dome did at
the cycle's opacity: up to 70 % in a storm, nothing in fair weather. The haze takes the same
share off the sky colour its fogged silhouettes converge to (`da_sky_tint`, its `w` the share the
deck's pass reads): converging to the undarkened sky, a storm's far trees stood white against it.

A shader that stands in the haze includes `da_fog_common.h` and takes it with one fetch: `da_haze_at(uv, distance)` by the place on
the screen and the metres from the eye, or `da_haze_at_pixel(position)` by its own `SV_Position`. `rgb` is the light of the haze,
linear and at the frame's exposure, `a` how much it hides; `da_haze_over(light, haze)` puts it over a colour of the scene. The
texture and its sampler are bound for any shader that reads them, whatever `.s` names it. The functions of the older
copies - `da_fog_height`, `da_fog_ceiling`, `da_fog_mix_sky` and the rest - stay and mean what they meant.

Quality follows the preset like the other preset-driven switches:

| Preset | Tier | The deck |
| --- | --- | --- |
| Minimum | 0 | flat: the map's column at the base plane, one fetch |
| Low | 1 | flat, plus a per-pixel rim and a one-tap sun probe |
| Medium | 1 | the same |
| High | 2 | volumetric: 14 steps through the slab at half resolution, temporal blend |
| Maximum | 3 | volumetric: 24 steps (more toward the horizon) |

The weather map's alpha carries the transmittance of the vertical column through the
volume, so the shadow the deck casts on the ground (and the break in the sun shafts) is the
shadow of the cloud that shows, and the lens flare and the sun sprite fade by the column
between the camera and the sun (read back from the map one frame late).

A storm that goes over the level - its phases, a front that closes the deck from one side, its wind, rain and lightning
- is a timeline in the file of a weather effect (WEATHER.md, "Timelines"). A shader that reads the coverage takes
`da_cloud_cover(xz)` of `da_clouds.h`, which has the front in it.

Lightning is a discharge of its own beside the weather. As one begins it is rolled whole from the dice of its
storm, which the weather's clock seeds, so the same storm comes again: where it is, the strokes of its light, its
channel and its thunder (`src/xrEngine/env/Lightning.h`). The configs keep their meaning: `thunderbolt_period`,
`thunderbolt_duration` and the collection of a weather's key, and in `thunderbolts.ltx` a bolt's colour animation,
sound and gradients. Strikes stand about the heading of a storm cell that wanders from bolt to bolt; two in five
discharges stay in the cloud, anywhere in the sky, and live 0.6-1.8 s with two to five pulses of flicker.

- **The channel** is drawn from the record: a jagged trunk from the cloud to the ground with up to five branches,
  which comes down until the first stroke and then lights whole. The bolt's gradients glow at its top and its
  middle. `lightning_model` is not read.
- **The light of a channel** jumps at two to four strokes that stand where the colour animation is bright and dies
  away after each; over the whole life it is the animation's own.
- **On the world** a discharge is a light beside the sun: a channel lights from its own side, with the shadows of
  what stands within 80 m of the camera, and the clouds it lights add a share from their half of the sky. The sun
  keeps its direction, its shadows and its shafts. The strength is `sun_color` of `[environment]` in
  `environment.ltx`, the air's share its `fog_color`, the sky's its `sky_color`. Its shadow map is drawn once, in
  the frame a discharge begins; the map exists from the beginning of a storm until a
  minute after it. That frame is 0.34-0.36 ms of the card dearer (`flash_map` of `r__gpu_log 1`; an RTX 3070
  Laptop on the Extreme preset), every other frame of a storm nothing.
- **In the sky** it is local: the deck shines along a bent line a few kilometres long, falling off over some
  1.5 km of cloud, the dome in a glow sixteen degrees wide about the discharge and by a sixth of its share
  elsewhere. Whatever shows the sky shows the glow with it: the haze, the water, glossy surfaces and glass.
- **The thunder** follows at 343 m/s, the crack of the near end first and then the deeper rumble of what is higher
  up; a discharge in the cloud is one muffled roll. A strike within 150 m blows the grass about it down.

For shaders `fog_color`, `L_sun_color`, `L_sun_dir_w` and `L_sun_dir_e` are the frame's one light, with the flash in
it while it lasts - what a shader without a light pass of its own needs. `da_flash.h` has both apart: `da_fog_color`,
`da_sun_color` and `da_sun_dir` without a flash, `da_flash_dir` (its `w` is 1 while one lasts), `da_flash_color` and
`da_flash_sky` for the flash, and `da_flash_glow(dir)` for its glow in the sky.

The deck's sun light follows the weather's authored sun strength: under a thunder cycle's near-black sun the clouds
are lit by the sky alone.

The volumetric tiers march real volumes: a Perlin-Worley base shape carved by Worley
octaves, a height profile from stratus to cumulus chosen per cell, a Worley detail volume
eroding the edges (wispy at the base, billowy at the top), a light march toward the sun with
Beer-Lambert and three multiple-scattering octaves, a dual-lobe phase (silver lining, back
glow) and a powder term. The noise volumes are `textures\da\da_cloud_shape.dds` (128^3) and
`da_cloud_detail.dds` (32^3), generated by `tools\graphics\gen_cloud_noise.py` (numpy;
pass the output directory) and shipped in the compatibility archive. The march is jittered per frame and blended with the previous frame's
result reprojected by direction, so the cost stays at a few milliseconds on Maximum.

`r__clouds_quality -1..3` overrides the tier for the session (`-1` follows the preset),
`r__clouds_cover -1..1` pins the coverage, `r__cloud_map_dump` writes the weather map and the
march buffer (colour and transmittance) as PNGs next to the screenshots, `r__clouds_debug 1`
shows the deck's transmittance in place of the sky, `2` its raw colour, `3` the temporal
reprojection's offset; `r__clouds_temporal 0..0.95` is the share of the previous frame the
march keeps (it fades out on its own while the view turns). Tree and grass shadows follow the sway in every
shadow pass, the sun cascades and the local lights alike; the sway costs nothing measurable there.

Trees bend as one body. The sway is the crown's: height times the waveform (a static
downwind lean with harmonic oscillation around it, one phase per tree) times the tree's
response to the gust field, the gust lean on top. Who moves how far is the larger, softly,
of two weights: the trunk's cantilever profile ((h/H)^1.5 from the root, three quarters of
the crown's travel at the top - the tree's height rides in `c_tree` / instance row 9) and
the authored per-vertex flexibility (`tc.z`), so a branch card's stiff base rides the trunk
it grows from while its tip keeps the travel the model was made for; the total is softly
capped at half the height (~30 degrees). The leaf flutter rides the flexibility. Shot
wakes, blasts and presses are measured at the vertex, so a bullet through a bush shakes the
branches at the trace.

One wind state per tree. A tree in a level is several visuals on one root (the trunk, the
crown, sometimes more); the oscillator and the height are kept in one record per root that
every visual of the model shares (refcounted, integrated once per frame by the first visual
drawn). A state per visual gave the crown its own natural frequency and its own height
(its box starts at the lowest branch), and the crown visibly swung against its trunk. The
state stands IN for the gust field's instantaneous value in the shader - it never multiplies
it (that squared the lull-to-tongue contrast) - with a damping ratio of 0.3 (foliage damps
a crown hard; 0.06 rang for cycles and read as rocking), the natural frequency is
1.0/sqrt(H) Hz from the tree's real height, and the state starts at the field's value on
the first frame after a load rather than swinging down to it.

Water impact rings on all water. `env::Water::Ring` keeps eight impact spots (rings
and, for puddles, drains) that the puddle shader and the open-water shader read through one
header (`da_water_rings.h`): a bullet, a blast, a foot or a body makes the same ring on a
lake as on a rain puddle. Emitters: bullets (`Level_bullet_manager_firetrace.cpp`),
explosions (`Explosive.cpp` - the surface below or above the epicentre, since a grenade
sinks before it goes off; open water takes the splash and the ring and never dries),
footsteps of the actor, stalkers and monsters (`step_manager.cpp`) and physics bodies
(`physics_game.cpp` - the ring grows with the impact; characters are left to their
footsteps). Whether a spot is water, and where the ring goes, is one function
(`da_water_surface`): a liquid material, the rain puddle mask, or a liquid surface straight
above the spot - the water mesh is passable, so a foot on the lake floor and a body that sank
report the bottom's material, and the ring is placed on the surface above them. One ring per spot per quarter second, so a body sliding in makes one. A ring the field saw
born is the field's from its first step (see The ripple field); the analytic packet that covers
the rest runs at the field's own speed - or at ~0.9 m/s, a blast's bore at 4.5, with no field -
with the longest crest (~30 cm) leading, shorter ones trailing and dying out behind it, nothing
running ahead of the front, and it thins as about 1/r until it is too faint to see: it has no
rim and no lifetime. The knobs are the `ring_*` lines
of `[water_impact]` in `dead_air_x64_water.ltx`. The cost is the
same loop the puddles already ran: a quiet world walks nothing, a busy one at most eight
rows per water pixel - no preset gate is warranted. Scripts can drive the actor's input
for a probe: `level.press_action(id)`, `level.hold_action(id)` (every frame, like a held
key), `level.release_action(id)`, `level.action_id("fwd")` (the binding names of the `bind` command);
`qa_water_goto` (console) puts the actor on the nearest shore of the level facing the water,
looking down at it, and `wind_dbg 1` logs every ring (`[water] ring`) and every body impact
near the camera (`[water] body contact`, with whether the spot counted as water).

The stock hit set lays flat sprites on the water too - `hit_water_hit` / `_big`, a white ring
texture growing to metres, and the `hit_water_hit_distort` discs - and each of those is an
expanding ring with a lifetime, which is exactly what the ripple field replaced. They are listed
in `suppress_effects` of `[water_impact]` and skipped wherever they would play: as a child of a
material pair's group, as a group child's own child, or played by name from the game. The
mechanism is the engine's (`da_particle_suppress.h`, read when the groups of `particles.xr` are written as effects and
by the game's own splash calls); the names are data, and the sprays around them are not in the list.

Scripts read and drive the service through the environment object:

```lua
local env = level.environment() -- CEnvironment
env:wind_speed()                      -- m/s at 10 m, gusts included
env:wind_direction()                  -- heading, radians
env:wind_gust()                       -- 0..1 gustiness envelope
env:wind_at(pos)                      -- vector, m/s, 1.5 m above the ground at pos
env:wind_at_height(pos, h)            -- the same at a height of your choice; both whatever stands about the place
env:wind_exposure(pos)                -- 0 under a roof, 0.35 in the lee of a wall, 1 in the open
env:wind_blast(pos, radius, strength) -- a burst (an explosion): grass, particles and bodies feel it
env:wind_press(pos, radius, strength) -- a body in the grass; over a radius of 1.5 m a push of the air; called while it lasts
-- a local source of wind for so many seconds, and one said again every frame for as long as it blows
env:wind_source(shape, pos, axis, radius, height, strength, seconds)
env:wind_hold(owner, shape, pos, axis, radius, height, strength)
env:wind_freeze(true)                 -- pause the service clock (cutscenes)
```

A local source is one of six shapes (`env/WindSources.h`, `da_wind_source.h`): `blast` (a front that runs
out to the radius at 22 m/s, its air drawn back behind it), `push` and `pull` (out from the point and into
it), `vortex` (round `axis`, clockwise seen from its tip, drawn in, up in the core; `height` is
half of it), `downwash` (under a rotor of `radius` that stands `height` over the ground: down, and out
over the ground to three radii in running waves) and `jet` (along `axis` for `radius` metres, `height`
metres wide at the end). A `strength` of 1 lays the grass down and blows at 6 m/s. `owner` is any number of
the script's own that tells its sources apart: a source that is not said for 0.15 s dies down. The game's
own: every explosion; an anomaly of a section with `blowout_wind`, which draws the air in while it winds up
(the mincer turns it) and throws it out as it bursts; every flying helicopter within 200 m of the camera
(`rotor_radius` of its section, 8.6 m by itself, 0 for none). The same radius is the room a helicopter keeps to walls and
to others in the air when it goes round what stands between it and the place it was sent to; with 0 it is half the width
of its model.

The effects of the ambient weather start, and go on, where the player's place is open at least a little:
`level.get_rain_volume()` is 0.05 or more, so under a canopy, by a wall and in a doorway too.
An ambient effect with `wind_blast_strength` (`effects.ltx`) moves the air of the whole level towards
`wind_blast_longitude` while it lasts: it rises over `wind_blast_in_time`, falls over `wind_blast_out_time`, and
a strength of 1, the most there is, adds 6 m/s and the full gustiness. More than 1 counts as 1.

There may be hundreds of sources: a frame carries the 512 nearest to the camera. On the processor whoever asks for the
air of a place (`EnvironmentFrame::AirAt`: things, grenades, bullets, flames and their smoke) gets the weather's wind as
far as it reaches there and the local sources from an index of the ground by cells of 16 m. The player and the
creatures ask for the same without what walkers and shots stir (`WindAt`), or their own steps would blow on them. A source moves the
air on its own side of a roof: a grenade in a house blows about what is in the house. The sprites of an effect
with a wind share (`[particle_wind]`) drift in one wind, asked a few times a second; near a source each of
them asks for the air at its own place, and is lifted and pressed down besides. On the graphics card a compute
pass keeps three volumes round the camera (`da_wind_local.cpp`), one lookup however many sources there are:
two for the plants (`da_wind_local.h`: cells of half a metre to 28 m, of two metres to 118 m, a spring of nine
radians a second in each) and one with the air itself (`da_wind_air.h`: cells of a metre, two in height, to
59 m) for the haze (`VOLUMETRIC_LIGHT.md`), the rain and the snow (`WEATHER.md`). These know no roofs. Only the
bricks a source reaches are worked, and with no source about nothing is.
`tools/qa/render/wind_volume.py` shows the volumes shape by shape and times the pass, without the game.

How open a place is to the sky and to the wind is a lookup (`env/Openness.h`), as cheap for a hundred
askers a frame as for one: maps made of the level's static collision as it loads - the topmost solid
surface at every half metre (a metre and more on a level wider than a kilometre), and per block of
two by two what stands there and holds the wind, with the ground kept apart from what hangs clear of it - with
the voxel terrain as it stands now beside them.
`env::frame().UnderSky(pos)` says whether the rain falls on a place, `env::frame().WindExposure(pos)`
how much of the wind reaches it: nothing under a roof, a part at an eave, 0.35 close behind a wall or a
bank and more of it with the distance (from five heights of the obstacle to fifteen), 0.45 under a tree. A crown of
leaves - any passable material that is no water - is no roof: the rain falls through it. The deck of a
bridge upwind shelters nobody at the ground. `src/tests/openness_tests.cpp` holds the maps to rays cast into the
levels of a game (`GrizzlyTests --game <folder> openness`). The bodies, the grenades, the bullets, the particles, the
flames, the campfires under the rain, the puddles and the ice (water under a roof never freezes) all ask it; moving
objects shelter nobody. The maps are made at every loading, beside its main line; `* [openness]` in the log says how long
that took. The snow's bake draws the same triangles by the same rules (`env/TopRaster.h`) over a grid of its own, a metre
to the texel: it asks for the material of the topmost face, for water and for whatever stands in the snow, which nobody
in the wind needs, and it comes out of the store of cooked data on every loading but the first.

Diagnostics: `weather_list` logs every weather cycle and effect the environment loaded (the
names `set_weather` accepts live in packed configs), `wind_dbg 1` logs the state once a second (with one watched tree's oscillator),
`wind_seed N` pins the random stream so a scene replays identically, `wind_force 0..1` pins
the base strength (`-1` releases it), `wind_freeze 1` stops the clock. `r__gpu_stats` dumps
the GPU timers (frame, scene, shadows, sun, lights, clouds, combine) once, `r__gpu_log N`
logs them every N frames (with the combine split into ambient occlusion, forward geometry, bloom,
anti-aliasing and post), `r__screenshot_every N` photographs every N-th frame - the
headless QA rig uses the last two to grade a run without a window.

### Wind motors and tall vegetation

What moves a plant besides the weather's wind is the volumes of the local sources and the eight motors of
a hand's width (`da_wind_motors.h`: a press under a walking actor or creature, the wake of a shot). Two
rules turn them into a bend.

Grass (the detail shaders, `da_wind_motors_bend`) keeps the original one: displacement = strength
times the vertex height above the tuft root, measured at the root, so a tuft moves as a whole; the
press footprint is boot-sized (sigma 0.3 m), the shot wake a hand's width (45 cm cut, 16 cm sigma)
measured to the vertex height.

Wood is not a plant. Every multiple-use model compiles to the tree vertex format, and
`flora\trunk_wave` dresses stumps, logs and snags as readily as the trunk under a crown; the
`tc.z` "flexibility" the shaders read is the compiler's height fraction (0 at the bottom, ~1 at
the top of any model), not an authored property. So the wind, the flutter and the motors are gated
per root: a root that carries at least one alpha-tested `leaf_wave` visual is a plant and bends
(trunk included); a `trunk_wave` visual with no foliage sibling is wood and stands still
(`FTreeVisual::rigid`, `c_tree.w`; `-wvdbg` lists every level kind with its foliage count).
`def_shaders\def_objects_lod` (vehicles, most props) never waved: it compiles to the static
`tree_s` vertex program.

Tree-shader geometry (`flora\leaf_wave`, `flora\trunk_wave` - crowns, trunks and Dead Air's
bushes, which are tree models) takes `da_tree_motors_bend`. The grass rule did not carry over: a
boot flattens a blade of grass but a shoulder does not fold a branch, and a crown card is metres
wide where a tuft is a hand - a footprint narrower than the card tore it into spikes, and a lever of
the card's height threw it out by metres (the "lens" a trunk showed when the actor stood against
it). Two regimes, blended on the model height (`c_tree.x`, the tallest part sharing the root: one
under 3 m, the other over 4.5 m):

- A *bush* is one plant. A press is measured at the root with the canopy radius
  (0.4 x height) taken off the distance: a body inside the bush leans the whole bush away from
  itself (0.7 x height x flexibility, the usual 0.5 H cap) and every card moves together. A shot
  through the canopy at card height shivers the whole bush (up to 0.8 x min(height, 1.2 m) x the
  wake strength), softly in the vertical - the vertical width is 0.35 x the plant's height - so a
  card a metre tall does not tear.
- A *tree* has a stiff trunk, and a body reaches no higher than it stands. A press moves only the
  flexible foliage - authored flexibility (`tc.z`) above 0.3, so trunks and thick branches stay
  put - within 2.2 m above the presser's feet, fading out by 3.2 m, with a body-wide footprint
  (full within 0.35 m of the body axis, sigma 0.45 m beyond) and a bounded travel of
  0.22 x min(height, 2.2 m) x strength. A shot gives the low foliage a gentle wide shiver (sigma
  0.45 m, 0.25 x min(height, 2.2 m), nothing above six metres).

The local sources bend both from the root through the authored flexibility, one lean for every card, the
way the wind does.

Bullets and bushes are a separate matter and unchanged: Dead Air's `materials\bush` has a shoot
factor of zero and no density, so a bullet passes through untouched (no speed or damage loss) while
the material pair still plays its hit sound and particles.

## First-person self-shadow

`r__hud_shadow` (on for the Maximum preset) gives the hands and the held item a shadow of
their own. From the sun it is a dedicated 1024-texel map around the eye (`hud_shadow.ps`).
Under local lights the first-person pixels are at least lit from the right side now: the
depth buffer is copied once after the g-buffer, a first-person pixel is told apart by its
depth slice and its position is rebuilt with the HUD field of view (the deferred
decompression put it about twice as far off-axis). The self-shadow of the hands is the sun's
alone; a screen-space march toward each local light was tried and removed - along a
silhouette it read as a dotted contact band.

## Actor movement tuning

The speed penalty a held weapon applies, and the overweight slowdown curve, are optional keys
of the actor section (`configs/creatures/actor.ltx`). What stands in for a key the section
leaves out is the key of the same name in `[engine_player_gait]` of
`configs\engine\player_gait.ltx`, with the value of the original game, so a config that does
not mention them behaves exactly as before.

```ini
[actor]
; sprint penalty, legacy branch: penalty = clamp(active item weight / divisor, 0, max)
sprint_weight_divisor    = 10.0   ; smaller value = heavier penalty per kilogram
sprint_weight_penalty_max = 0.5   ; the cap that makes everything above ~5 kg equal today
; sprint penalty, gear branch (active when sprint_weapon_koef/sprint_outfit_koef are set)
sprint_gear_penalty_max  = 1.5
; floor both branches clamp the sprint factor to
sprint_koef_min          = 0.3
; overweight = clamp((TotalWeight - max_walk_weight) * max_walk_weight * rate, 0, max)
overweight_slowdown_rate = 0.0015
overweight_slowdown_max  = 1.0
; walking, running and sprinting are all lerped towards this factor by the overweight value
overweight_speed_min     = 0.3
```

- The legacy branch is what a stock Dead Air config uses: `sprint_koef` is a multiplier
  over running speed, and the penalty comes from the weight of whatever is *in hands* -
  including a knife or a detector, and including the ammo loaded in the magazine.
  `sprint_weight_penalty_max` is why an RPD, a PKM and an SVD all slow the actor down by
  the same amount today; raise the divisor or the cap to make heavy weapons separate.
- The gear branch replaces that with an absolute sprint factor and only counts
  `CWeaponMagazined` weight plus outfit weight. It turns on when both `sprint_weapon_koef`
  and `sprint_outfit_koef` exist in the section (they must be defined together).
- Overweight is a separate effect and applies to walking, running and sprinting, so a
  heavy weapon slows the actor down twice: once through the inventory weight and once
  through the sprint penalty.
- Values are validated: a non-finite, negative, or (for the divisor) zero value falls back
  to the engine default instead of breaking the game. The section is re-read whenever the
  outfit changes, so scripted section swaps pick the new tuning up.

### The jump

A man off the street gets 30-35 cm off the ground: 32-35 cm at the age of 21-35 and 27-30 cm at 36-50 over some thirty
thousand people (Koivunen et al. 2026), 32 cm with a swing of the arms among students who do no sport (PMC9987144).
Equipment of 10.6 kg took 20 % of it from soldiers (Sensors 2026, 10.3390/s26072217), a bar of a quarter, a half and all of
the own weight 26, 41 and 71 % (Lake et al. 2018, 10.1519/JSC.0000000000002554). A jump of that height feels like none in the
game, whose gravity is twice the real one: it goes half way up a village fence of 1.95 m instead, and only the weight counts
by the studies.

```ini
[actor]
jump_height_stand     = 1.0    ; metres the boots leave the ground from a stand,
jump_height_run       = 1.1    ; and from 4 m/s on; between them by the speed
jump_height_load_loss = 0.25   ; the share of it every 40 kg takes, a little over a half of what is measured
```

- 20 kg take 13 %, 40 kg 25 %, 60 kg 35 %, 80 kg 44 %.
- The heights are those of `jump_speed = 6.85`, Dead Air's own. A mod that has another one, in its config or by
  `set_actor_jump_speed`, makes the jump higher or lower by the square of the share: 8 gives 1.36 and 1.5 m. `jump_speed` of
  a backpack is a factor of the speed as before.
- A mod may write the heights themselves too. With both at 0 the jump is `jump_speed` alone, whatever is carried: 1.2 m with
  6.85, as in the original.
- What is higher than a jump is the parkour's.

## Animation blend tuning

Animation transition timing can be added to `system.ltx` by an XMS config layer. Every key
is optional. Existing XMS layers and mod configs need no migration: an absent section or
key uses the engine default shown below.

```ini
[animation_blend]
min_time                    = 0.2
curve                       = smooth
fall_at_end_time            = 0.5
default_motion_accrue_time  = 0.5
default_motion_falloff_time = 0.5
movement_blend_fraction     = 0.2
```

| Key | Default | Meaning | Zero |
|---|---:|---|---|
| `min_time` | `0.2` | Minimum wall-clock accrue and falloff duration for normal cycles. Slower authored rates stay slower. | Disables the floor and restores authored timing. |
| `curve` | `smooth` | `linear` keeps the stored weight; `smooth` reads it through `3a^2 - 2a^3` before the existing normalization. | Not applicable. Use `linear` for legacy shape. |
| `fall_at_end_time` | `0.5` | Automatic falloff duration for stop-at-end hit channels, kept separate from the normal-cycle floor. | Invalid because the engine stores its reciprocal. |
| `default_motion_accrue_time` | `0.5` | Constructor accrue duration for a motion without an authored value. | Invalid because the engine stores its reciprocal. |
| `default_motion_falloff_time` | `0.5` | Constructor falloff duration for a motion without an authored value. | Invalid because the engine stores its reciprocal. |
| `movement_blend_fraction` | `0.2` | A body that does not stand where a root-motion clip begins goes by the clip from where it stands and closes the difference by the steps of the clip, so that it ends on the mark. When the clip ends over 0.75 m or 60 degrees from the mark, or the body hardly moves in it, the body is drawn onto the way over this fraction (`0..1`) of the clip instead. | Disables both: the body stands on the way of the clip at once. |

The curve changes only the pose weight at read time. The stored linear amount remains the
source for blend state, callbacks, eviction, and hit-channel logic.

For a stop-at-end cycle shorter than `min_time`, the engine relaxes both the incoming and
outgoing floor to the playable part of that clip (length minus its final sample), using the
speed known when the cycle starts. Authored rates that are already slower are still kept.
This prevents a missing/fast blend from outliving a short animation without changing a
deliberately slow authored transition. Later dynamic speed changes do not retime a blend
that is already running.

On every other rig the outgoing cycle does not play on while the next one comes in: the joints
go on from the pose shown at that moment with the speed they had and come to rest, and that
pose gives way in the falloff time. The times and the curve are those of this section.

First-person rigs - the hands, the attached weapon and the scene items of the animation
module - are exempt from this and from `min_time`: their cycles go on together, authored with
their own timing (a shot cycle snaps in at once, as in the original), and the floor turned
every shot into a crossfade shorter than itself, with the bolt barely moving. The curve still
applies to them. Only a looping cycle of an item in the hands, and what cuts another one short,
goes on from the pose that is shown, within 0.2 s.

`animation_blend_min_time` and `animation_blend_curve` are persistent console commands.
The minimum applies when the next cycle starts or begins fading; the curve changes current
pose reads immediately. Both are saved in `user.ltx`, so a saved user value overrides the
XMS startup value. The remaining keys are startup config.

For a timing-and-shape parity check, use `animation_blend_min_time 0` together with
`animation_blend_curve linear`. The zero-rate underflow fix and deliberately corrected
same-skeleton transitions remain active.

Invalid, non-finite, negative, out-of-range, or zero reciprocal-time values fall back to
the defaults above and produce one startup log line per invalid key.

## Opting the installation out of online services

A mod that changes the build owns the installation: our automatic update would overwrite
its files with the payload of a version it never targeted, and a bug report from it would
describe someone else's game. A mod can therefore declare itself, by name, and the engine
will:

- never start the update check;
- drop the `Отправить bug report` entry from the main menu;
- print a red line at the bottom centre of the menu:
  `Автообновление отключено модами: <names>`.

The names come from the mods themselves and are shown in declaration order, deduplicated,
so a player (and we, in a screenshot) can always tell who took over the installation.

**From a config**, for a plain addon — `configs/dead_air_x64_mod_opt_out.ltx`:

```ini
[auto_update_opt_out]
weapon_pack     = "Оружейный Пак 2.0"   ; quotes required when the name has spaces
hardcore_tweaks = Хардкор-Твики
```

The key only keeps declarations apart; the value is the displayed name. A key with no
value declares itself by key. The same `[auto_update_opt_out]` section is also read from
`system.ltx`, which is what an XMS module should patch through `.ltxp` - that way two
modules can each add their own line without fighting over one file.

**From the manifest**, for an XMS module, in `[module]`: `disable_game_updates = true`. The name shown is the
module's `name`. A last resort, for a module an update of the game would break.

**From Lua**, available in the menu context as well:

```lua
main_menu.disable_auto_update("Оружейный Пак 2.0")
if main_menu.auto_update_disabled() then
    -- ...
end
```

Notes:

- Declarations are additive and deduplicated; declaring twice is a no-op.
- An empty or whitespace-only name is refused and logged - the list must stay meaningful.
- Config declarations are read before the menu appears, so the notice and the missing
  button are correct from the first frame. A Lua declaration takes effect from the moment
  it runs.
- Nothing else changes: the crash report prompt, saves, and every other menu entry keep
  working exactly as before.

## First-person animation scenes

The animation module (FDDA item scenes, skinning, pickup, backpack, wear, parkour) is
described in [`ANIMATIONS.md`](ANIMATIONS.md). What a mod can plug into:

- **A new item scene**: an `item_ea_<name>_hud` section (`hands_position`, `item_visual`,
  `anm_ea_show = hands_cycle, item_cycle[, speed]`) plus an entry in `anims_list.ltx`
  (`anm`, `snd`, `cam`, `tm`) or an `ea_addon_*.ltx` file - the settings file includes them by
  mask. Hud sections go through the `dead_air_x64_animations.ltx` overlay path or any config
  merged into `system.ltx`.
- **A bag for a new backpack**: `[da_backpack_<section>_hud]:da_backpack_hud` with its own
  `item_visual`; tune the seat in game with `hud_scene_item_pos/rot/scale` and paste what
  `hud_scene_item_dump` prints.
- **A helmet or outfit equip scene**: `[da_wear_<section>_hud]` with `anm_ea_show`, `cam`,
  `snd`; `da_wear_anims.covers()` decides by the presence of that section.
- **Hand cycles for a new hands model**: add the model stem to `[da_hud_animations]`, or the
  scenes will stand still in that suit.
- **Scripted scenes of your own**: `game.play_hud_motion(hand, section, "anm_xxx", mix, speed,
  target_ms[, start_ms])` returns the length in ms (0 = nothing to play); `game.stop_hud_motion()`
  ends it; `game.only_allow_movekeys(true/false)` gates the input;
  `level.set_cam_custom_position_direction` owns the camera until
  `level.remove_cam_custom_position_direction()`. `start_ms` begins the cycle part way in, which
  is how a reversed scene picks up at the pose the other one reached instead of snapping back.
  `game.hold_hud_motion()` clears the scene clock so the scene stands until you stop it - for a
  scene that lasts as long as a window, not a fixed length - and `game.scene_active()` says
  whether one is standing, which is the only way a fresh session can tell that a held scene
  outlived the script state that put it there.
- **Where the player looks**: `db.actor:set_actor_direction(yaw[, pitch])` turns the active camera, in radians; without
  `pitch` the view is level.
- **Where the player is**: `set_actor_position(pos, true)` in a loop carries him, without a collision with anything; the body
  falls and lands between two calls. It ends a motion of the parkour or a slide he is in.
- **Intent hooks**: `_G.da_register_before_item_use(function(npc, item, flags) ... end)` sees
  every use before it happens (`flags.ret_value = false` cancels it); `_G.da_before_inventory`
  and `_G.da_before_wear` are single functions - wrap the existing one if you replace it. The
  body search and the containers have no hook: they open the stock windows at once.
- **A scene the player can leave**: while `level.disable_input()` or `game.only_allow_movekeys(true)` keeps the input, every
  press that would be thrown away is told to `_G.da_before_refused_press(action)` first (`action` as in `key_bindings`; not
  while the game is paused). A scene that gives the input back in it and answers `true` lets the press do what it does: one
  key ends the scene and draws the weapon. `false` spends the press. It is one function as well: wrap it.

Do not add spawnable sections for the sake of a scene: a section the original game does not
know ends up in saves. Every scene here is a hud section and an existing item.

### A scene has an owner

The hands carry one scene at a time, and several modules put scenes on them: the backpack held for
as long as the inventory is open, an item used from that inventory, a suit put on, the
pickup. With nothing but `stop_hud_motion()` any of them ended whatever stood on the hands, so a
bread eaten from the open inventory played the backpack being put away instead, a suit put on cut
the bag off mid-motion, and a held scene left behind kept every item in the hands from animating -
the 3D PDA could not even come up. So a scene has a ticket:

- `game.hud_scene_id()` - the ticket of the scene on the hands, 0 when there is none. Read it right
  after your `play_hud_motion`; if it did not change, the hands refused the cycle (their rig does
  not carry it) and there is no scene of yours.
- `game.stop_hud_scene(id)` / `game.hold_hud_scene(id)` - stop or hold that scene and no other; a
  ticket that no longer matches does nothing.
- A ticket that no longer matches on your next frame means someone else took the hands. Give back
  what you took (`restore_weapon` for your `hide_weapon`) and leave the scene alone.
- Before starting, wait out someone else's scene - `game.scene_active()` with a ticket that is not
  yours - for a bounded time: that is how an item used from the open inventory waits for the bag to
  be put away, and a suit's scene for the same.

The hands model itself can change under a scene: an outfit put on swaps it. The engine lays the scene's cycle on the new hands
where it left off when they carry it, and ends the scene when they do not - left standing, the new
hands stood in their bind pose with the scene item on their grip bone right in front of the camera.
The PDA, for its part, comes up only once a scene on the hands is over, so the
backpack is put away before the device takes the hands; and the backpack, asked for with the PDA
up, sends the PDA away first and waits for the hands. The PDA is no item: `active_slot()` answers 0
while it is up, as it does for a scene. `qa_hands_state` prints the ticket;
`tools\qa\water\scene_owners.lua`, `pda_backpack.lua` and `wear_backpack.lua` are the acceptance
probes.


## Open water

Water is solved, not authored. The engine measures the level's water bodies once at load, works
out what sea the current wind has raised over the one the player is standing at, and hands the
shader physical quantities; nothing about the look is a number somebody eyeballed against a
screenshot, and there is no per-weather water colour to get wrong.

### What the engine solves

A liquid face of the collision counts as water only where the game draws a water surface over it (`SNOW.md`, "Water is what
the game draws as water"): a level's or a level piece's water needs both, the drawn surface with a water shader and the
liquid collision under it.

At level load `measure_water_body()` (`Level_load.cpp`) sweeps the static collision for the liquid
game material, bins the triangles into a 32x32 grid, flood-fills that into connected sheets, and
keeps the eight largest with their own footprint and their own measured depth (one downward ray
per occupied cell, from a real liquid centroid rather than a cell centre, so dry bank does not
drag the mean to nothing). One box around every puddle on the map would hand a two-metre pool the
fetch and the depth of a lake, and fetch is most of what decides how big the waves are.

Every frame, next to the wind service, `env::Water::Update` picks the body nearest the
camera and solves the fetch-limited relations:

```
U    = 3 s low-pass of the 10 m wind      // a sea has inertia; a gust does not resize it
C_D  = 0.001 * (1.1 + 0.035 * U)
u*   = U * sqrt(C_D)
X    = the body's footprint projected on the wind heading, clamped to [5, 500] m
Hs   = 0.0413 * u* * sqrt(X / 9.81)       // significant wave height
lam  = 0.0898 * (X * u*)^(2/3) / 9.81^(1/3)
mss  = 0.003 + 5.12e-3 * U                // Cox & Munk 1954, mean square slope
```

`qa_water_state` prints all of it - the bodies, the sea, every wave row and the optical profile.

### Waves

Eight rows of `(heading, wavenumber, amplitude, phase)`, wavelengths geometric down from the peak
with ratio 0.75, re-seeded only when the wind has genuinely moved (20 % in speed or 15 degrees in
heading) with the phase carried across so the surface does not jump.

The amplitudes come from the **slope** budget, not from the wave height: the surface is drawn as a
normal and never as geometry, and `mss` is the slope variance of the whole real surface. The
explicit waves take half of it, the detail normal map takes `WATER_DETAIL_SHARE`, and what is left
is the width of the specular lobe. Bands shorter than 10 cm are not generated at all - no pixel
of this surface can resolve them at any distance, so all they can add is aliasing, and dropping
them hands their share of the budget to the bands that survive.

Nothing displaces geometry. At Zone fetch and Zone wind every wave is 0.5-6 cm high and 7-60 cm
long, which is smaller than a vertex and smaller than a texel. For the same reason there are no
whitecaps: fetch-limited steepness never folds the Jacobian, and Monahan's coverage is 0.09 % at
5 m/s over the open ocean.

### Optics

`dead_air_x64_water.ltx` carries the profiles: `sigma_t` is the per-channel extinction in 1/m and
`body_r` is what the water column glows, both linear sRGB; `scum` is the floating film; `fetch_max`
caps the fetch the wind gets over that water - the solver measures it off the body's footprint,
and a marsh's footprint is a lattice of reed islands, half a kilometre by the box and tens of
metres by the water, while the fetch is most of what sets the wave length - and `wave_damp` scales
the slope variance of everything the wind raises, waves, detail ripple and glitter alike. Six ship -
`clear`, `pond`, `swamp`, `bog`, `muddy`, `algae` - and `[water_levels]` maps each level to a pair
of them, because a level may carry two water materials at once. Which of the two a surface reads
is fixed in its own `.s` script (`water_soft` = the first, `water_green` = the second): the lua
shader API has no way to hand a material its own constant.

A level not listed there takes the `default` line, and a missing file or a missing key each falls
back one step without failing the load.

The file is read as a level opens, with its weather. `[water_impact] suppress_effects` in it names the particle effects
that are not played: the flat rings the stock hits lay on the water, where the ripples are now drawn in the water itself.

To retune a water body, edit its profile. Numbers to start from: red is half gone at 2 m and dead
at 8 in anything, blue survives tens of metres in clear water and dies in 20 cm in a peat bog, and
past about `a_CDOM(440) = 0.5` the blue coefficient exceeds the red and the water goes brown
rather than blue.

Below half a metre a second of wind the surface is a mirror. Cox-Munk's 0.003 intercept is the
ocean's residual swell, which a pond does not have, so both the CPU budget (`mean_square_slope`) and the
shader (`da_w_mss`) take the threshold off the wind and fade the law in over the next metre a
second - with the gust field applied before the threshold, which is what draws cat's paws in a
light air: the lulls go glassy, the tongues ripple.

### The water field

Every water feature past the surface itself needs the same answer - is there water at this world
XZ, at what height, over what bed, and how far is the nearest bank - and water surfaces are static
level geometry, so the answer is baked once at load rather than solved per frame.

`measure_water_body()` in `Level_load.cpp` rasterises the liquid collision triangles into a
1024x1024 grid over the level's bounds, takes the bed from `CDetailManager`'s 2 m slot grid, and
runs a chamfer distance transform for the shore distance. It is uploaded as `$user$water_field`,
an immutable RGBA16F texture: **R** water surface world Y, **G** coverage, **B** bed world Y,
**A** metres to the nearest bank, clamped at 32.

Shaders read it through `da_water_field.h` (`da_wf_depth`, `da_wf_shore`, `da_wf_here`), mapped by
the `da_water_map` constant. Gameplay reads the same numbers off the CPU copy through
`env::WaterMap` (`env::frame().water.map`: `At`, `SurfaceAt`, `ShoreDistance`) - O(1) table lookups, safe every
frame per actor. `qa_water_state` prints what got baked.

The same sweep bakes the **puddle fill map** (`$user$puddle_fill`, R16F): a Planchon-Darboux fill
over the same terrain heights - how deep water would stand in each dip. It ADDS to the noise
(`DA_PUDDLE_FILL_GAIN` 0.8 per full 25 cm, `puddle_fill_gain` on the CPU): the noise is the
ground's small relief, the ruts and hollows a 1.4 m lattice cannot see, and the map raises the
level in the dips on top of it, so they fill first and deepest. It used to REPLACE the noise, and
flat ground - a village yard, a road, the ground round a campfire - held no water in any storm,
because the bake sees a dip only where its lattice does. `r__puddle_fill` is its ladder column,
and with it off the placement is the noise alone.

### The ripple field

A 32 m window centred on the camera, on every preset - the preset buys texels into the window,
not the window itself: 256 on Minimum and Low (12.5 cm texels), 512 on Default and High (6 cm),
1024 on Ultra (3 cm) - stepped by `phase_water_ripple` at a fixed 1/30 s with an accumulator.
The state is one RG32F texture, `$user$water_ripple0`: R the height in metres, G its vertical
velocity. The Vulkan renderer takes no step while the field is flat (`g_ripple_flat`: nothing was
fed into it since its clear) and nothing feeds it (`da_ripple_fed`: an impact, a wader, rain into
it); a field no source fed for `settled_after` (180 s, `configs\engine\water_rings.ltx`) has run out through the window's rim and is
cleared.

The solver is spectral - Tessendorf's eWave. `da_water_ripple.ps` does what has to happen in
real space (the window shift, the losses at the rim and on dry ground, the sources) and packs
height and velocity as one complex texture; two FFT passes (`da_ripple_fft.h`, a radix-2
Stockham in compute, one thread group per line) take it to Fourier space; `da_ripple_propagate.cs`
advances every wavenumber by the exact solution of its own harmonic oscillator,
`omega^2 = (g k + sigma k^3 / rho) tanh(k D)` - gravity, surface tension and the body's mean
depth, the full dispersion relation of water - with a loss `exp(-(gamma0 + nu k^2) dt)` that
takes the short waves first; two more passes bring it back, and the result is copied into the
state under the one name every reader binds. There is no Courant number and no wavelength the
grid runs at the wrong speed: every wave the grid can hold moves at exactly its own speed, so a
bullet's ring is what it is on a pond - a train whose long waves run out ahead of its short
ones, spreading as it goes, three crisp crests a hand apart behind a faint swell.

That is the fourth solver this field has had, and the first three are why it is spectral. A
leapfrog stencil has one speed for everything it carries: pinned at a pretty Courant number it
ran rings at 3.75 m/s and they crossed the window in four seconds; tied to the texel it made
Ultra's rings the slowest; split into three octave bands it drew three crests moving as blocks,
and the energy shared between them by amplitude instead of by octave went nine tenths into the
gentle long waves. The references that settled it were a pistol and a rifle fired into a pond.

An impact is a cavity: four and a half centimetres of radius per metre of the slot's reach (6 to
7 cm for a bullet or a boot, growing faster past the two metres only a blast reaches), dug one and
a half times as deep as it is wide between 5 and 35 cm, as a ring whose radius runs out at 1.5 m/s
while it is fed - the collapsing cavity throwing its rim out, which is why a real splash's ring
starts fast and only then settles to the speed of its waves. The cavity's size is all that decides
which wavelengths the ring is made of; the solver does the rest. The front of a ring past the
window's edge is continued by the analytic layer at `ripple_speed` of `env::WaterFrame`, the group speed of the
waves that lead a pistol's train.

A wading foot is a travelling pressure footprint, not a source of height. The pass over the
bodies of the world (`src/xrGame/object/presence.h`: the player, the people and the beasts alike) feeds
each foot's own velocity through the water (finite-differenced on its bone, smoothed over a tenth
of a second: the planted foot pushes nothing, the swinging one does) into one wake slot per foot,
keyed by the source's id so a walker's two feet never fight over a slot, with a strength that is
the leg's immersion measured from the SOLE - a decimetre under the foot bone on these skeletons.
That last detail is not a nicety: in shin-deep water the foot bone rides above the surface for
most of a stride, and a feed gated on the bone touched the water only in the instants a bone
dipped under, at stance speed, which the rig showed as a 3 mm dent behind a walker doing 2.7 m/s.
`qa_water_state` prints the slots and the feet as the engine sees them. The sim relaxes the
surface inside the leg's radius (`wake_radius` in `[water_actor]`, 10 cm) onto the trough Bernoulli
sets for that speed - the mean pressure coefficient round a cylinder is -1, so the water over the
leg stands `v^2 / 2g` below the pond, 5 cm at a metre a second, capped there - and its vertical
velocity onto the trough's own rate of change as it travels, a kinematic condition on both state
fields the way an obstruction is in eWave (relaxing the height alone does not hold a trough on an
oscillator: the solver answers every pull with velocity, and the rig showed a 3 mm dent carrying a
fifth of a metre a second). Everything else comes out of the solver: the bow wave, the V of the wake
behind, and the ring a foot leaves when it stops and the trough springs back. On a grid coarser
than the leg the trough is spread over the texel and made shallower by the same ratio, so it moves
the same water on every preset. The version before pushed a half-metre bump up and down at a
made-up 1.7 Hz; a bump that wide holds nothing at the wavelength that frequency radiates, so it
breathed and made no wave, which is what "no rings under my feet" was.

The wave rows the surface sums are bands times headings, not one sinusoid per band. The bands
that fit between the peak and the 10 cm floor are few at a short fetch - one or two over a marsh -
and one sinusoid per band is corduroy: parallel crests marching in step. The surplus rows re-draw
the same band at other headings across the wind, which is what a young sea's wide directional
spread is, so the eight rows are eight crossing trains whatever the fetch.

Four things about it are not preferences, and each is a way this feature is usually built wrong:

* the step is **fixed**, or the ripple speed tracks the frame rate;
* the window snaps to **whole texels** as the camera moves, or every frame resamples the field
  into mush;
* dry ground is in the field too, with a puddle's losses: a wave that runs up a bank dies there
  in a second instead of reflecting, which is what a beach does;
* the damping ramps over the outer 4 m of the window (`env::WaterFrame::ripple_edge`, the same metres on
  every grid), or every wave echoes off the invisible rim - and the spectral domain is periodic,
  so without it a ring leaving one side would come back in from the other.

Sources are injected inside the same pass from constants: the eight impact slots
(`env::Water::Ring` - bullets, blasts, footsteps, bodies), the wake slots
(`env::Water::Wake`, one per moving foot, refreshed every frame), and rain at a rate
derived from mm/h on the top tier. An impact is a **depth in metres spread over a number of
steps**, not a per-step amount: feeding a one-shot impulse once per step drives the whole field
into its clamp inside a tenth of a second. A wake is a **target the surface is relaxed onto**,
over a fixed settling time, which is what a pressure source is. The slot's radius says how far a
ring is meant to run, not how big the splash was: the cavity is derived from it.

The field runs over the whole window, dry ground included: a rain puddle is water too, and its
rings live in the same field as the lake's (`da_puddles.h` reads it through `da_wf_ripple_slope`,
bound in `uber_deffer.cpp` and `da_puddle_refl.s`). Rain is seeded only onto the water body; a
puddle's drops are already rings of their own, at a scale the grid cannot carry.

The eight analytic rings in `da_water_rings.h` cover only what the field cannot, and decide that
per ring. A slot records whether the field saw the ring born (its crater, the par row's
`w`): a ring the field carries is drawn analytically only past the window's edge, over the same
4 m the sim absorbs it in and at the same speed, so the front stays one front; a ring born outside
the window has no wave in the field at all and is drawn everywhere, window included - without that
a ring watched from the bank vanished the moment the window walked over it. The analytic envelope
has no lifetime either: it thins as about 1/r and the slot is freed when it is too faint to see,
tens of metres out.

### Underwater

`da_water_under.h` carries the medium; `combine_2_naa.ps` **and** `combine_2_aa.ps` apply it, in
both files deliberately - only the non-AA one carries the post stack, and that asymmetry has
already cost this project one silently dead feature. The tier ladder is `r__water_underwater`:
1 tint, 2 adds the distance fog, 3 adds the warp, 4 adds the vignette and the edge separation.
It ramps over the first 20 cm of submersion, and `water.ps` crosses over on the same ramp, so the
surface and the medium change sides together.

Seen from below the surface uses the **exact** Fresnel with total internal reflection past
48.607 degrees, which is what makes Snell's window: outside it the surface mirrors the bed, inside
it the sky refracts through. That needs the water pass two-sided, which is `dx10CullMode` in the
three `.s` scripts.

Caustics are not a pattern of their own. The bed is lit through the thin-lens relation
`1 / |1 + (1 - 1/n) d lap(h)|` with the Laplacian of the very surface `water.ps` draws - the wave
rows, the detail normal map at the surface's own amplitude law, and the ripple field
(`da_water_caustic.h`) - so the net moves at the speed of the waves the eye sees, its cells are
the detail layer's ten to thirty centimetres, a calm has no net, and a ring casts an arc.
Turbidity is not a blur by wavelength but a contrast, `exp(-b d)` with the scattering share of the
profile's extinction.

Where it is applied is the part that was learned the hard way. The obvious home is the sun
accumulator - modulate the sun's term and the net vanishes in shadow for free - and two versions
lived there without ever lighting a bed: the level compiler bakes the terrain's sun occlusion
with the water surface as an occluder, so a bed under water has no dynamic sun in the deferred
lighting to modulate, only the plants standing in it have. `water.ps` therefore applies the lens
to its own refracted background, weighted by the direct sun's share of the light on that patch
(hemi plus sun by the surface's baked access - a pond under a canopy throws no net), and the
medium pass in `combine_2_*.ps` does the same to the frame while the eye is under the surface.
`r__water_caustics`, from Default.

**There is deliberately no swimming and no drowning.** Deep water in this game is level-design
geometry - a barrier - and making it swimmable lets the player cross what a map means as a wall.
Wading is implemented in full.

### Rain

Everything is parameterised on one number, the rain rate `R` in mm/h, solved from the weather's
`rain_density` (`da_precip_rate`). Drop count, streak length, splash rate, puddle fill
and the extinction folded into the fog all come off it, so they cannot disagree with each other.
`rain_density` itself is untouched as the authored input, the mean of the country; what falls at the eye
(WEATHER.md, "Where it falls") is what `level.rain_factor()` means to the scripts that read it.
`level.rain_at(place)` and `level.wetness_at(place)` ask for any other place. `level.get_rain_volume()` tells nothing of the
rain: it is how open the player's place is, from 0 to 1, in any weather (WEATHER.md, "How open a place is").

`r__rain_quality` is the ladder: how many drops there are at every rung, streak lighting from 3, rain into the
ripple field at 4.

The sheet the player sees is placed by the graphics card (`Layers/Vulkan/Render/da_rain_sheet.cpp`, `shaders/r3/da_rain_sheet.cs`;
WEATHER.md, "What falls") and drawn by the scripts of "Mod shaders on the Vulkan renderer". The sky is asked once for all of it: the rain's map (`r3_R_rain.cpp`) is the world round
the camera seen from straight above, what stands still in it drawn when the camera walks out of its guard and kept,
what moves drawn over a copy some fifteen times a second. A drop is seen where nothing of that map stands over it on the way
it came down, so it is never under a roof, and a crown stands where the map says the ground is. Plants are no
roof: they are in the picture the wet look reads and not in the drops' one.

`qa_rain_column [height] [half]` prints the column over the eye by the collision mesh - where a ray of the rain stops,
then every static face below the cloud end, near to far, with its material and the side the falling water meets - and
with `half` a map of the columns round the eye, 0.25 m apart, `#` where the rain stops over the eye. A roof it shows
and the drops fall through is one the level's picture lacks.

### The visor

The water standing on the actor's mask is a field with a memory, exactly as the ripple field is:
one RGBA16F target at the screen's own aspect (`$user$visor_drops0`, 256 to 1024 across on the
preset ladder, `r__visor_drops`), stepped by `phase_visor_drops` at a step of its own that follows
from the width and not from the frame rate (below), and read by the combine. R is the water's thickness in millimetres, G the film a trail or a wipe left behind, BA
its velocity in millimetres a second. The effect rides `r2_lenswater` - the options checkbox and
the ladder that already existed - and costs nothing when it is off, target included.

What the solver does is what a drop on a pane does, and each of the four is a thing the lattice
this replaces could not express:

* **it stays where it lands.** Contact angle hysteresis holds it: the advancing edge wants a
  steeper angle than the receding one and the difference is a force along the contact line, so
  the criterion for sliding is a SIZE, not a wait. The Bond number crosses one at a radius of the
  capillary length times the root of the critical Bond number - `sqrt(gamma / rho g)` is 2.728 mm
  and Bo_c is 0.15 to 0.35 on glass, giving 1.1 to 1.6 mm, which is exactly where pipetted drops
  begin to run on a tilted slide. A cap that wide is about that tall, so the threshold is read
  here as a thickness (`DA_VD_PIN`), divided by the share of gravity the plate feels;
* **it grows and swallows its neighbours.** Rain keeps arriving and two drops that touch are one
  drop. In a field that is addition, which is the whole reason this is a field;
* **it beads.** Water on a plate does not spread, it DEWETS: thin water drains into thick, which
  is why a window in the rain is a field of round beads and a few narrow channels rather than an
  even sheet, and why every bead has a rim. Without it the field only transports and diffuses, so
  drops land as beads and immediately relax into wide flat smears - which is exactly what "they
  look like they have already been wiped" was. It is two terms, and it took both. The DEWETTING
  is a target velocity up the thickness gradient, the speed the water on a flank relaxes to the
  way it relaxes to its running speed under gravity, carried by the same conservative flux, read
  over a baseline of half a millimetre each way so that it is blind to anything grid-sized, and
  braked as the water it climbs into reaches the height a bead stands at - above which the
  surplus spreads back to its neighbours. The CAPILLARITY is the flow the surface's own Laplace
  pressure drives, from where it is convex to where it is concave: a fourth-order term whose
  equilibrium is the spherical cap, and the only thing in the field that knows what ROUND is.
  Its mobility is the water's and goes to zero on dry glass, so it rounds and smooths a bead but
  cannot spread it. Three wrong versions preceded these. Mass moved directly between neighbours
  is anti-diffusion, and the mode it grows fastest is the checkerboard - every drop filled with
  crawling speckle inside a second. A pull ADDED to the velocity every step is an acceleration
  balanced only by drag, at slope times 1500 mm/s, saturating the Courant limit for any slope and
  overshooting the brake by its own momentum: every bead a crater, its flank standing taller than
  its middle. And a dewetting pull without capillarity grows beads as staircases along the grid's
  axes, because a scalar climb knows nothing of shape. The capillary step has a hard ceiling too:
  the five-point Laplacian's eigenvalues reach -8, the biharmonic's their square, and an explicit
  step is stable only under a THIRTY-SECOND per step - at a twenty-fifth the checkerboard grew,
  went negative, was clamped, and the clamp minted water until half the glass was a millimetre
  deep;
* **once it runs it leaves a track, and the next drop follows it.** A sliding drop cannot take all
  its water: it leaves microns behind, that film is already wet, and wet glass pins worse - so the
  next drop veers into it. Rain on a window runs in a few channels for this reason and it is two
  lines here, a threshold lowered by the film and a direction biased toward the wetter side;
* **it moves in jerks.** Nothing implements stick-slip. A drop that runs thins, falls back under
  the threshold, stops, is fed until it is over it again, and goes.

**How the water moves is the whole feature, and it took three attempts.** The natural thing to
write in a pixel shader is a backward trace - what is standing here now is what was one step
upstream - which is what the ripple field does and is stable and cheap. It is also not
conservative, and on a field of discrete drops that fails in two stages. First, dry glass ahead of
a drop holds no velocity, so it traces back to itself, finds nothing and stays dry: no drop can
move onto glass that is not already wet, and every drop sits where it landed however heavy it
gets. Then, when the velocity is made to reach past the water so the glass ahead knows what is
coming, the leading edge gains without the trailing edge losing - a semi-Lagrangian trace
preserves the value it samples, not the mass - and where the velocity has divergence, which here
is everywhere, water is quietly created. The rig showed it as the glass filling to half covered
while the pattern never shifted by a single texel.

So the transport is a **flux**: each cell gives a share of what it holds to the neighbour its own
velocity points at and takes the shares its neighbours send it, momentum riding along with the
mass so that a fast drop swallowing a slow one comes out at the weighted speed of the two. What
one gives is exactly what another gets. The price is the Courant condition - water may not cross
more than one cell per step - and that is why the step follows from the grid (the time the fastest
water, 95 mm/s, takes to cross 0.95 of a cell, 1/120 s at most): a finer grid needs a proportionally
shorter step to carry the same drop at the same speed, so twice the width is eight times the work.
The Vulkan renderer does not solve cells with no water on them or round them (under 0.004 mm, thinner
than the picture shows), and most of a visor is that.
The Courant number itself is 0.95 rather than something comfortable, because an upwind flux's
numerical diffusion goes as `CFL (1 - CFL)` and vanishes at both ends; at 0.8 a drop spread to
twice its width in a second of running and arrived at the bottom of the glass as a streak with no
head at all.

Two things pull the water and only using one of them is why the tracks used to run dead vertically
whatever the weather. **Gravity**, the world's, resolved into the plane of the glass: the visor
turns with the head so the drops are still in screen space, but which way is down on it is not -
look up at the sky, the plate goes horizontal, the in-plane component goes to zero and the drops
stop running and just sit. And **the air**, because a drop standing on the glass is in the
airflow and the drag on it is not small: a two-millimetre drop in five metres a second of relative
wind feels about as much push as it does weight. Only the component ALONG the glass counts - air
arriving square on presses the drop against the plate and moves it nowhere - so walking straight
ahead with the head level changes nothing, a crosswind lays the tracks over, and looking down while
running drives them up the visor. The relative wind is the weather's minus the eye's own travel,
differenced from the camera in the phase rather than asked of the game, so a sprint through still
air slants them too. Drag goes as the square of it, and the two are capped together: a gale may lay
the tracks flat but it must not drive them at twice the speed gravity does, because past that the
water is asked to cross more cells than the flux can send.

Arrivals are a lottery per 4 mm cell per step at a rate from `r2_lenswater_val`, read as a RATE
and not as a level. That one word is most of the old effect's problem: the driver walks that value
by 0.03 once a second, and a level that steps is a picture that steps, while a rate that steps is
a field that does not. A drop hits the visor at terminal velocity with a Weber number over a
thousand, an order past the splashing threshold, so it does not settle into a neat cap - it throws
three satellites.

`da_visor.h` is the optics. A drop two centimetres from the eye is a lens, and that decides
everything: it **inverts** (a cap reaches 45 degrees of tilt at its rim and a ray bent that far
crosses the axis - every photograph of rain on a window has the world upside down inside the
drops, and no amount of pinching the UV toward the drop centre can produce it, because a magnifier
does not cross the axis); its **rim goes dark**, because past the critical angle of 48.61 degrees
nothing leaves the water at all - the transmission near it is `saturate(7.68 * (|N.z| - 0.6612))`,
two constants for the ring every real drop carries; it is **brighter than what it covers**, since
it gathers about 165 degrees of the world - the sky included - into the solid angle it hides; and
it is **badly out of focus**, because the blur circle of something at the visor subtends
`D_pupil / distance` while the drop subtends `d_drop / distance`, the distance cancels, and a drop
is resolvable only when it is wider than the pupil. Ordinary drops are not, which is why a rainy
visor photographs as soft bright blobs with structure only in the big merged runners. The physical
blur is about a seventh of the screen height; a third of that is taken, because the honest figure
erases the effect.

A **wipe is a sweep, not a switch**. `visor_wipe delay duration` starts it, and both numbers come
from `dead_air_x64_visor.script` because both belong to an animation and an animation is data. The
trigger is the moment the cleaning item becomes the ACTIVE item and not the moment it is created:
the game has to put away whatever was in the hands first, and firing on creation wiped the glass
while the player was still watching a rifle being holstered. The delay is what is left of the draw
animation before the hand actually reaches the glass. The sweep runs one way and only one way -
it follows an animation, and that animation goes the same way every time; alternating it, which is
the obvious thing to do so that two wipes do not smear alike, had the glass being wiped against
the arm the player could see half the time. Over the better part of a second a gloved palm, 28 mm
of it in contact and its edge drawn in a slight arc, crosses the glass. Where it slides it takes
the water - all but 4 % where it pressed firmly, twice that where a slow noise says it pressed
lightly - and leaves most of what it took as film, fibred along the stroke by the glove, and it
drags the film it laid a moment ago along with it, thinning by e every 10 mm, so a drop leaves a
streak ahead of where it stood. It never clears to zero - a wiped visor is not clean glass. The
palm is placed per sim STEP: the frame's steps share the way from where it was at the last step to
where it is now (`g_visor_wipe_last`), and what a texel loses is the share of the palm that slid
over it during the step, so the result is the same at any frame rate. Two earlier versions left
a grid of rectangles: one position for all of a frame's steps held the edge still and jumped it a
hundred pixels a frame, and the edge was asked to push the water ahead as a bead while it crossed
the glass three to four times faster than the flux can carry water. The film itself had two bugs
of its own: the trail step capped the WHOLE film at a trail's worth (0.06 mm), pressing a smear
down to nothing on the next step, and the optics returned a raw sample of the frame from before
the tone curve wherever there was film, which painted every smear as a grey blot.

**The look is set by four numbers and they trade against each other**, all in
`da_visor_drops.ps`. `DA_VD_FLUX` is how much rain arrives - 12500 drops a square metre a second
at full rate: down from 15000 after players found a storm covered the glass too fast, and back up
from 10000, which read as too sparse. `DA_VD_PIN` is how readily a bead lets
go - and it, not the rain, is what decides how WET the glass gets, because water leaves a visor by
running off far faster than it leaves by drying, so the equilibrium is set by how easily it runs;
it has to sit UNDER `DA_VD_BEAD_H`, or nothing short of a wide merged pancake ever runs and the
glass has no tracks. `DA_VD_BEAD_H` is the height the water pulls to, and for a given amount of
water it decides how much of the glass is covered: the same water in beads half as tall wets
twice the area. `DA_VD_RAD_MAX` is the biggest arriving drop, and drops that arrive near the
critical radius run almost at once and take their water off the bottom with them. Measured on
the rig in a downpour at the end of this: a quarter of the glass wet and holding, round beads
across all of it, and about one per cent of the water running in narrow channels at 90 mm/s.

**The flux carries the corners.** A cell sends fx (1 - fy) along x, fy (1 - fx) along y and
fx fy to the corner between them - corner transport upwind - and not fx along x and fy along y.
Sent along the axes only, a drop running diagonally leaks a share sideways at every cell it
crosses and the leak compounds: a hundred cells on, the drop is a triangle ten cells wide with its
own water spread over it microns deep. A storm lays every track over, so in a storm every track
ran diagonally, every one became a cone that widened as it fell and thinned past seeing, and the
glass held nothing visible however hard it rained. With the corner share a diagonal run is carried
exactly at the Courant limit. And everything that moves water AFTER the flux - the surplus spread,
the capillary flow - is scaled by what its sender still holds, the sender's own keep, which both
sides of a face can work out from the sender's velocity: without that a cell that had just sent
nine tenths of itself down the glass shed a surplus it no longer had, went under, was clamped, and
the clamp minted the difference. On the rig in a storm that flooded the visor to half a
millimetre everywhere, more water than had fallen on it, with a quarter of the glass running; the
same storm now holds thirty per cent wet at a twentieth of a millimetre, tracks laid over by
thirty degrees.

**A wipe leaves a smear, and the smear is the film.** The water the hand leaves as water - a
tenth of every bead - is regrouped by surface tension into beads too small to draw within a
second, so what the player sees after the hand is the film alone, and it has to show: the haze
ramps from three hundredths to fifteen, which keeps a running drop's trail at a whisper and puts
a hand's smear at a quarter. Under that, the residue vanished a second after the hand and the
wipe read as a delete again.

**Nothing on the glass dries while it rains.** The air over a plate in the rain is saturated;
water leaves a visor by running off, by being wiped, or not at all, which is why a window in
steady rain is COVERED. Dried at one rate whatever the weather, a small bead lasted twenty seconds
and the glass lost its water everywhere, all the time, and the hand had no point. The film keeps
a slow fade in the rain, standing in for the fresh drops that bury a smear.

**The wetting rate is `level.get_rain_exposure()`, not `level.get_rain_volume()`.** The volume
is how open the player's place is and is there in a dry weather too; a script that wants the
strength of the rain from it multiplies it by `level.rain_factor()`. It goes by the light on the
player, so a lamp in a cellar raises it as the sky does. The exposure is the rain density times
the real sky cover at the head and nothing else, kept every frame the rain runs rather than only
while the ambient bed has feedback: 0.82 in an overcast rain on open marsh.

**The sky cover in that exposure is a question about what is overhead.** The shelter test casts
five static rays from the eye, the axis leaned with the wind and four round it. It used to lean
the axis as far as the drops themselves lean, forty-five degrees, spread the ring thirty-five
degrees round that and reach thirty metres: the lowest ray left the eye ten degrees above the
horizon, and on open marsh in a storm every one of the five found a fence, a tree or a rise in
the ground within range. The cover went to zero in ten seconds - and with it the rain's own
sound, the radiation the shipped scripts take from the rain, and the water on the visor, which
dried while it poured and came back for a moment whenever the smoothing let a ray through. The
axis now leans no more than thirty degrees, the ring sits twenty-five round it, and the rays
reach twenty metres: a roof, a porch or an awning is within that above the head - a hangar roof
too - and a fence across the yard is not shelter. `qa_visor_state` prints the exposure as density times
cover, so the next time the glass is dry in the rain the answer is one line. On the rig in the
same storm the exposure holds at 1.0 where it had gone to nothing, with the visor driven the way the
game drives it and nothing pinned for two minutes.

**A tree crown is not a roof.** A player standing next to a poplar in a storm watched the visor
dry for twenty seconds at a time and fill again for three, in step with the wind. The sky probe
leans up to thirty degrees toward where the rain comes from and the ring twenty-five more, and
whenever the wind's heading put the crown inside that cone all five rays met it sixteen to twenty
metres up - `materials\bush`, the game material every stock crown carries - and the cover went
to zero. The rain's ray
(`CEffect_Rain::RayPickThrough`) now carries on through every PASSABLE material but water -
foliage, occluders, kill volumes, invisible walls: what a bullet does not stop, a drop does not
stop at - to the first surface the water lands on, and the cover probe asks it that way. (A campfire's own roof
test, `CZoneCampfire::under_sky`, is the openness lookup, `env::frame().UnderSky`.) No material is named:
the flag is the game's, so a mod's foliage answers the same as the stock poplar. `visor_scene.lua`
is the probe: a player's own save copied to the rig, nothing pinned, reported every second with
every ray's hit (`qa_visor_state` prints the lean, the heading and what each ray met), and
`-PreCommands "wind_seed N"` replays the exact wind of a report - the seed is in the log as
`[wind] seed`, and a random one may never show the failure, since it depends on the heading.
Seed 1833.7 on that save: before, cover 0 for 27 of 45 seconds and five rays into a bush at 16-20
m; after, 1.0 throughout and 17-20 % of the glass wet.

**The wetting rate has its own channel.** `visor_rate` is what `dead_air_x64_visor.script`
pushes; `r2_lenswater_val`, the console float every older mask driver writes, is read only until
the mod's own driver has spoken. Not both and not the max of both: the base driver re-asserts its
own ramp once a second, and in anything but heavy rain that ramp is zero, so sharing the float put
the rain on and off at one hertz - which the player saw as the drops stopping for a while and
starting again.

**No mask HUD, no glass.** The water is a mask's: `dead_air_x64_visor.script` tells the engine
whether a mask HUD is up (`visor_worn 1|0` - the mask HUD option on and a helmet or suit with a
visor on), and without one the renderer neither steps nor draws the field, whatever the rain or a
dunk would put there, and clears it once, so a mask taken off in the rain takes its drops with it
and the next one goes on dry. The base driver rains on the screen when the mask HUD option is off,
as though the eye were a camera lens; here that switch means no visor. The visor's dirt glowing
round bright light (`USE_LENS_DIRT`, `textures\shaders\s_dirt`) is the same glass: always compiled,
lit only while a mask is up, `r2_lensdirt 0` turning it off for the session. `qa_visor_wet` and
`qa_visor_blob` count as glass, so the maskless stand keeps working; `visor_mask.lua` puts a
respirator on and takes it off in a storm and reads back both halves.

**What the screen spans is 12 cm of visor**, not the visor's width: the eye is a few centimetres
behind the glass and the field of view cuts a window out of it, and the window is what the screen
shows edge to edge. That is one number, `width` in `configs\engine\visor.ltx`, and it sets the
cell size, from it the step, and the scale of every optical term: at 12 cm a millimetre of glass
is sixteen pixels of a 1080p screen, where a two-millimetre bead stops being a dot and starts
having an inside. At 22 cm it was nine, and every drop was a dot with a dark ring.

**The optics were wrong in the sign that matters.** The normal `refract` wants is the one on the
water side, facing back at the eye, and for a surface that bulges away from the eye that is
(dh/dx, dh/dy, -1). With its xy flipped, the bottom of every drop looked at the ground: a
magnifier, not a lens, and nothing in a screenshot of a uniform sky could show it. `qa_visor_blob
<mm>` holds a spherical cap of that radius at the centre of the glass, still, so the inversion can
be read off one screenshot at the horizon. The surface the eye is given is not the field's own
cells - a bead a few cells wide has edges a cell wide, and read raw every bead was rim, past the
critical angle everywhere but its middle pixel - but the field over thirteen taps on two rings
about a bead across, its slope capped at the contact angle. The rim is the edge of the wet mask,
a line and not a band, and not a Fresnel term at all; from inside, what the surface reflects is the
inside of the mask, so the reflected share is dark, and there is no highlight to mirror - the
bright arc a photograph from inside shows is the refracted sky, so the sun is looked for along the
refracted line and not in a specular lobe.

`r__visor_drops_stats` prints what the field holds - how much of the glass is wet, the mean and
deepest thickness, the film, the fastest water and **what share of it is actually running** - and
dumps three pictures under `appdata`: the thickness, the film and the speed. That last one is not
a nicety. Everything this feature is about is motion, a screenshot of a rainy visor looks much the
same whether the water is running or nailed down, and the rig cannot film the screen either: a
JPEG per frame costs half a megabyte and drops it to about one frame a second, which is slower
than the drops. Dumping the field costs a few hundred microseconds, so `visor_motion.lua` takes
five a second across a wipe and the strip can be stepped through and measured. Every wrong version
of the transport above was found that way and none of them was visible in a still.

**The one trap.** `combine_2_naa.ps` and `combine_2_aa.ps` each draw the last image, one without
and one with the edge smoothing. The call is in both, and the blender binds the field into all their
elements. Whoever adds the next post effect puts it in BOTH.

### Quality

`r__water_waves` is the wave-row budget, on the preset ladder at 2 / 4 / 6 / 8 / 8, session-only
from the console. Everything else about the model is unconditional: the depth fix, the optics, the
Fresnel and the sea state cost nothing and there is no tier where being wrong is cheaper.

`settings_da_water.h` holds what is genuinely a look and has no physical value to derive it from -
the detail layer's share, the rain and impact ripple amplitudes, the foam colour, the debris
window, the refraction strength, and the SSR hand-over distances. It is compile-time on purpose:
wiping `appdata/shaders_cache_grizzly` applies a change without an engine rebuild.

## Rain puddles, wet ground and the far fades

Puddles are part of every quality tier now; what changes with the tier is how far they are drawn
and what they reflect. The ladders are lines of `configs\engine\quality_presets.ltx`:

| Preset | Puddles | Reflection (`r__puddles_refl`) | Puddle distance | Wet ground radius / rain map |
| --- | --- | --- | --- | --- |
| Minimum | mask in the G-buffer | none (0) | 20 m | 20 m / 512 |
| Low | mask | none (0) | 40 m | 30 m / 512 |
| Default | mask | sky only, no depth march (1) | 60 m | 45 m / 1024 |
| High | mask | world ray-march, sky on a miss (2) | 90 m | 65 m / 1024 |
| Extreme | mask | world ray-march, sky on a miss (2) | 120 m | 90 m / 2048 |

Minimum is the 20 m / 20 m every preset shared before the ladders, and the rest follow the rule in
[How far things are drawn](#how-far-things-are-drawn).

The look constants are the same on every tier and are re-applied on every start, so a `user.ltx`
from an earlier build cannot pin them: `r__puddles_size 0.6` (share of the ground under water
at full wetness), `r__puddles_dark 0.65` (soil under water is darker than dry soil),
`r__puddles_refl_power 1.0`, `r__puddles_facing 0.03` (Schlick F0; water is 0.02) and
`r__puddles_sky 1.0` (a ray that finds no geometry reflects the sky in full) and `r__puddles_gbuf 0`
(the water keeps the ground's normal in the G-buffer; the flat normal of the old default lit a
whole puddle as one sun highlight at noon, the sun is a tight glint in the reflection pass now).
The fresnel exponent is the physical 5 (`da_puddle_refl.ps`). Every `r__puddles_*` command is a session override and
is never written to `user.ltx`. The rain occlusion map covers exactly the wet radius
(`r3_dynamic_wet_surfaces_far`), so ground under a roof stays dry out to the fade edge.

Soaked ground takes prints of feet, wheels, bodies and blasts, closes over them slowly, and holds water in the deep ones
(SNOW.md, "Prints in soft ground"). How the ground gives follows from the game's material of its triangles. The section
`[ground_prints]` of `dead_air_x64_seasons.ltx` changes a material or adds one:

```ini
[ground_prints]           ; <material> = <dry>, <soaked> [, <slump>] | none
earth = 0.0015, 0.035     ; metres under a man's boot in dry ground and in soaked
sand  = 0.018, 0.014, 0.8 ; the share of a print's width that its dry walls slide down over, 0.35 when it is not said
```

The name is the material's without its folder (`materials\earth`). The game's own lines are `[engine_ground_prints_soils]` of
`configs\engine\ground_prints.ltx`: `default`, `earth`, `earth_slide`,
`earth_death` as above, `dirt` 0.0015 / 0.04, `grass` 0 / 0.02, `sand` as above, and for the materials of modules `clay`
0.004 / 0.045, `silt` 0.01 / 0.05, `mud` 0.02 / 0.06, `swamp` 0.035 / 0.06. Any other is hard. The maps show 2 mm and more and
12 cm at most. Prints show on terrain alone, that of a level (`deffer_impl_flat.ps`) and that of a module
(VOXEL_TERRAIN.md); a shader of a module's own that calls `da_puddles` with three arguments draws its puddles without the
water of the prints.

The wet gloss belongs to continuous surfaces. The rain passes (`rain_patch_normal.ps`,
`rain_apply_normal_gloss.ps`) darken every wet pixel and add gloss to it; the gloss feeds the
hemisphere specular (`hmodel`: sky reflection x material Fresnel x gloss), whose Fresnel peaks
where the surface turns edge-on to the eye. On a road that is the sheen reaching to the horizon.
On foliage - leaf cards with spherised normals, grass blades, crown silhouettes against the sky -
every card edge is such a place, and a dark rain drew a white outline around every bush and salted
the grass with the splash-pop glints. The patch pass now measures the surface continuity from the
depth Laplacian of the G-buffer two pixels out (a plane has a zero second difference at any grazing
angle; a card edge or a silhouette does not), scales the ripple, run-off and pop normals by it and
carries it to the apply pass in the length of the patched normal; the gloss boost is multiplied by
it there. The darkening is untouched, so wet foliage still reads wet; a wet road, a wall, a trunk
or a block of concrete keep their full sheen and their rings.

The puddle reflection lands on the ground only. The reflection pass (`da_puddle_refl.ps`) used
to recompute the puddle mask for every pixel from the reconstructed position alone, and from a
few metres away a grass field or the underside of a crown reads as level as a floor - a blade or a
leaf card whose XZ fell on a puddle got the sky reflection painted over it (white grass at a
distance, a screen-door sky on a birch seen from below, a bush "covered by the puddle's water").
The ground shader (`deffer_impl_flat.ps`) now raises a flag in the G-buffer for the pixels its
puddle mask covers, and the reflection pass exits on every pixel without it. The flag rides in the
packed hemi/material word (`gbuf_pack_hemi_mtl`): hemi keeps seven bits (steps of 1/127, an
occlusion term never showed the eighth) and bit 13, the low FP16 mantissa bit, is the flag.
`gbuffer_data.ground` exposes it to any pass; `common_iostructs.h` is now shipped by the mod for
that one field.

A puddle is water at any distance. Two things let it exist only past a ring round the player, and
the ring travelled with him. The wet-surface pass (`rain_patch_normal.ps`, strongest at the camera
and fading out to `r3_dynamic_wet_surfaces_far`) salted the terrain's puddles with the ground's
pops, run-off and rivulets like the mud round them, so near water read as more wet ground. And a
reflected ray that met no geometry - every near puddle's, since it leaves steeply upward - reflected
`L_hemi_color`, the ambient light, several times darker than a storm sky, while a far puddle's ray
met the lit fog on screen. The wet pass now computes the terrain's own mask (`da_puddles`, the same
call as the G-buffer and reflection passes; the fill map and ripple field are bound for it in
`RainBlender.cpp`) and inside it keeps only the rain rings on a levelled normal. A missed ray
reflects the sky pixel its direction lands on if there is one on screen and the fog colour
otherwise (the bare dome under the cloud deck is as dark as the ambient). While it rains the
Fresnel is capped at 0.45: rings roughen the water everywhere, and the far puddles were perfect
mirrors of the fog, the brightest things on the ground.

The ground is wet where it has rained, and the save keeps it (WEATHER.md, "The ground"). A shader asks for the wetness of its
place by `da_wetness.h`, which every pass has the texture for; nothing is to be bound:

| Name | Is |
| --- | --- |
| `float4 da_wet_at(float2 xz)` | film, soak, standing water and the rain now, 0..1 each, at a place of the world; one fetch, none while the level is alike everywhere |
| `float4 da_wet_at_view(float3 pos_v)` | the same for a place in view space |
| `da_wetness` | the same four at the eye |
| `da_wet_most` | the most of each in the level: a pass that needs water skips itself by it |
| `rain_params` | x the rain and y the standing water at the eye, z `r__puddles_size`, w `r__puddles_debug` |

`da_puddles` takes the four numbers as its fifth argument and returns them in `wet`; with three arguments it asks for them itself.
`da_wet_level(porosity)` and `da_wet_litter(cover, grain)` go by the eye, `da_wet_level(porosity, here)` and
`da_wet_litter(cover, grain, film)` by the place. A cycle that writes `wetness` and no rain wets nothing: what shines is ground that
rain has fallen on.

Two fades that used to be cuts: a tree impostor thins out through its alpha test over the last
4x span of its size measure before `r__veg_discard` and over the last 12 % of the weather's
`far_plane` (the sets keep the fog saturating only for what stands below the horizon, so a crown
against the sky used to vanish in one frame), and detail objects keep a fade band of at least
twelve metres whatever `r__grass_fade_start` says (`DetailManager.cpp`), so a bush or a sapling at
the edge of the detail radius shrinks away instead of going in three visible steps.

## Fall damage and sliding

The character's collision damage (`fMinCrashSpeed` / `fMaxCrashSpeed`, `ph_collision_damage_factor`,
the material's `fBounceDamageFactor`) is computed from the velocity INTO the surface. The stock
engine also counted the speed along the surface times the material friction, so a fall that
brushed a wall was charged as a hit at the fall speed on every step of the slide, more than the
landing itself; that term is gone (`CPHCharacterDamage::TakeStanding`). A body contact with static
geometry while airborne keeps half the material friction (`CPHCharacter::Judge`),
so the surface brakes a slide by its normal load - barely on a wall, more on a slope. Passable
materials (bushes) hurt nobody who falls through them. Both are deliberate departures from the CoC
and DA sources, requested for the mod.

A landing in water ends on the ground under it, and the water only slows the body on the way.
The first build of the water rework zeroed the damage outright once the feet stood
`fall_safe_depth` (0.55 m) deep, so a jump from a tower into a knee-deep swamp was free. Now
`CPHMovementControl::UpdateCollisionDamage` turns the column over the feet at the landing point -
the whole depth from the baked water field through `env::WaterMap::ColumnAt`, deep water
included, not the wade state's value that stops at `2 x wade_full` - into a lower contact speed,
and the stock formula takes it from there:

    v' = min(v, max(v * exp(-max(depth - fall_water_shallow, 0) / fall_water_stop_length),
                    entry * fall_water_surface_impact))

`v` is the contact speed with the bottom, `entry` the downward speed the surface was broken at
(held while the feet stay under it). The first `fall_water_shallow` (0.9 m, hip height) do not
cushion at all: the legs reach the bottom through them, so a puddle and knee-deep swamp are hard
floors. Past that, drag takes the speed down by one e-fold per `fall_water_stop_length` (3.5 m,
`2m / (rho Cd A)` for 90 kg feet first with `Cd A` about 0.05 m2). The surface hits back with
`fall_water_surface_impact` (0.7) of the entry speed, so a very high fall into deep water still
hurts. For Dead Air's 13/30 m/s (heights to the bottom in the physics world's doubled gravity,
19.62 m/s2): landing at 20 m/s (a 10 m drop, 41 % of the crash range on dry ground) costs 41 % in
0.8 m of water, 38 % in 1 m, 28 % in 1.3 m, 9 % in 2 m and nothing in 3 m; 25 m/s (16 m, 71 %)
costs 31 % in 2 m, 16 % in 3 m, 9 % in 5 m; 30 m/s (23 m, lethal on land) 52 %, 39 % and 33 %;
35 m/s (31 m) still 56 % in 5 m. The reduced speed is
what everything downstream reads - the stock loss, the landing roll, the camera shake and the hit
callback - so a roll into water pays the roll's price on the water-reduced speed. Keys in
`[water_actor]` of `dead_air_x64_water.ltx`: `fall_water_shallow`, `fall_water_stop_length`,
`fall_water_surface_impact`. Only the actor runs the per-frame water state; NPC and mutant
movement (the path `Calculate`) is unchanged.


## Landing roll

Landing with the jump key held turns a survivable fall into a forward roll that takes part of the
impact - the Mirror's Edge landing. The engine decides at touchdown
(`CActor::g_Physics`): the stock fall damage must be non-zero, and the ROLL's damage
(`LandingRoll::HealthLost`), through the outfit and the immunities, must be less than the current
health (`CActorCondition::PredictHealthLoss`). The first build tested the stock damage instead, so
at low health a fall the roll would have survived killed the player anyway. The roll's loss then
replaces the stock one before the landing's single hit is sent, so there is no stock hit and no
death frame ahead of the tumble. When even the roll would kill, there is no roll and the stock hit
stands (death either way; the stiff landing is what the player did not survive).

A roll helps with a low fall and hardly with a high one. It cut the peak vertical landing force by 43 %
against a stiff two-foot landing from 0.75 m (Puddle and Maulder, J Sports Sci Med 2013; 90 % CI
34-51 %); trained landings cut it by 40-49 % at 0.44-0.88 m (Standing and Maulder, J Sports Sci Med
2015); from 0.9-2.7 m its advantage in early deceleration narrows with height, about 29 % at 1.8 m
and none at 2.7 m, while the landing still lasts 320-364 ms and becomes 2.6 m/s of forward speed.
Among 287 people who fell in a city the median height was two floors of the survivors and five of the
dead, with a cutoff at three (Lapostolle et al., Crit Care Med 2005). Two keys follow from that.
`fall_roll_threshold_raise` (0.1) is the share by which the no-damage landing speed grows:
`ph_crash_speed_min x (1 + raise)`. `fall_roll_damage_reduction` (0.43) is what the roll takes off a
landing just above that speed; it goes down to nothing half way from there to the lethal speed
(`ph_crash_speed_max`), which the roll does not move. The contact speed is the water-reduced one when
the landing is in water (see Fall damage).

What the player carries comes down with him. A landing counts as faster by `fall_load_harm` (0.1) for
every 40 kg, half the weight of a man: both crash speeds are divided by `1 + harm x kg / 40`, for a
stiff landing and for a roll, and the callbacks and the hints of the game are told those speeds. By the
energy alone it would be 0.22, and paratroopers are hurt 2.6 times as often with their equipment as
without; a game where everybody carries that much takes a half of it. `fall_load_harm = 0` turns it off.

A suit and a helmet take off a fall only `fall_worn_share` (0.25) of their `strike_protection`: it is made for a blow, and it
does not carry the weight of a man. Blows from aside and from above meet all of it. Dead Air's own suits have 0 there; a mod
with 0.4 on a suit and 0.2 on a helmet made ten metres free. `fall_worn_share = 1` counts the protection in full.

The gravity of the game is 19.62 m/s2, twice the real one, so a fall of `h` metres of the level ends at
`sqrt(39.24 h)` metres a second. The share of the health lost with Dead Air's 13 and 30 m/s, before
armour and immunities:

| Fall, m | Stiff, no load | Roll, no load | Stiff, 40 kg | Roll, 40 kg |
|---|---|---|---|---|
| 5 | 6 % | 0 % | 14 % | 4 % |
| 8 | 28 % | 16 % | 38 % | 28 % |
| 10 | 40 % | 31 % | 52 % | 47 % |
| 12 | 51 % | 46 % | 64 % | 61 % |
| 15 | 66 % | 63 % | 81 % | 79 % |
| 18 | 80 % | 78 % | 95 % | 95 % |

The roll (`fall_roll_time`, 1.2 s) is one motion written down once, in the section `[landing_roll]` of
`items\items\items_anm_landing_roll.ltx`: at each of its `moments` (seconds) it says where the eye, the hips, the boots
and the palms are and how they are turned. Places are metres along the roll from the point of touchdown (`*_way`), up from
the ground (`*_height`; `eye_height` is a share of the height of the eye of who stands) and to the right (`*_aside`); turns
are degrees forward, 360 for the whole of it. Smooth curves go through the keys and never past them. Everything takes the
roll from there, so nothing slides against the rest:

- **The view.** The eye goes down between the arms, over the shoulder and up again, turns a little past the full circle and
  eases back (`eye_turn`), and banks a little to the right (`eye_bank`). It starts from whatever the player looked at and
  ends level. It meets walls and ceilings as it always does.
- **The hands.** The clip `landing_roll` of the hands (`meshes\anomaly_weapons\hud_hands_animation\landing_roll.omf`):
  both palms are put on the ground, the right forearm goes across, one hand and then the other helps up. The clip is made
  from the same section by `tools/animation/body_motion_hands.py`; after a change of the eye or of the hands run it again
  (`--sheet <folder>` draws what comes out). While he rolls, the hands are drawn in the perspective of the world: a palm
  on the ground stays on its spot. Another clip is set with `anm_roll` of `[item_anm_landing_roll]`; of any
  length, it is played from its first key to its last over the time of the roll.
- **The body.** The hips are put where the section has them, the back bends by `curl`, the boots and the hands are held to
  their places by the limbs' controller. The first-person body, the body of the third person and the full body that casts
  the shadow are all posed by it.
- **The way.** `travel` is the way of the body; the speed of every moment follows from it, with the mean speed set by
  `fall_roll_speed_start` (2.6 m/s, the forward speed a measured roll leaves the ground with) and `fall_roll_speed_end`
  (1.0 m/s) - about two metres, the length of a real roll - in the direction of the view. The speed is the roll's own: it is
  applied past the hit slow-down, the stamina checks and the crouch factor, so neither the speed the player arrived with nor
  low health changes it.

The box of the character is the one of a crouch all along, so a roll goes into any opening a crouch goes into. Where there
is no room to stand up at the end, or crouch is held, the view, the body and the hands end it as high as a crouch is, and
the player goes on in it.

Pitch input is ignored and yaw runs at `fall_roll_yaw_sensitivity` (0.25); every command except crouch, quit, console,
screenshot, quick save/load and pause waits. A sprint that is switched on goes on when the roll is over. The item in the hands and the detector are put away at once and come back
when the roll ends. The roll plays its own sound once as it begins (`fall_roll_snd`, default `actor\fall_roll`, shipped in the content
bundles as `sounds/actor/fall_roll.ogg`, mono, X-Ray ogg comment v3 with 1/10 m and full volume;
2D like the heavy breath; the sound object is created on the first roll, not at actor load).
Keys in `[actor]`: `fall_roll_damage_reduction`, `fall_roll_threshold_raise`, `fall_roll_time`, `fall_roll_speed_start`,
`fall_roll_speed_end`, `fall_roll_yaw_sensitivity`, `fall_roll_snd`, `fall_load_harm`,
`fall_worn_share`. What stands in for those of the roll in a section that leaves them out is
`[engine_landing_roll]` of `configs\engine\body_motions.ltx`. The console command
`fall_roll_test` starts the roll on the spot without a landing and logs one line about the sound
(handle, bytes, length, whether an emitter plays) - the way to check the tumble on a rig that
cannot jump, with `time_factor 0.2` and `r__screenshot_every 1` to catch its phases. Nothing about
the roll is saved.


## Parkour

The jump key at an obstacle takes the player over it or onto it, a crouch in a sprint sends him down in a slide, and what is
higher than a stair he steps onto by himself. Every one of these is a motion of the whole body written down once, like the
landing roll: the view, the hands, the first-person body, the body of the third person and the one that casts the shadow all
follow it. The sections lie in `items\items\items_anm_parkour.ltx`.

**What is an obstacle** (`player/ObstacleSearch`). Boxes of the width of a man are led through the level and the things
before him: where the lowest edge with room over it is, how high and how thick the thing is, how far down the ground behind it
lies, and as what (upright, crouched, low) he fits on it and behind it. A slope, a flight of stairs, a pole, a creature, what
moves or weighs less than 60 kg, a window too small for a man and a wall are none. A pale or a ridge is held on to and gone
over; to stay on it a top has to be no steeper than a man stands on. Leaves and water are none either, by their
material. He goes no farther on the top than there is room for him, and comes down only where he gets on his feet all the way
to the end of the motion: a wall, a second fence, a creature or an abyss there leaves him the motions that end before it.
From a lift that moves he begins nothing. What comes into the way later, a door or a creature where he goes, lets him go where
there was room for him last.

**Which motion** (`player/Parkour`). `[parkour]` lists the motions in `motions`; the first that fits is taken, and when none
fits the key is an ordinary jump. A motion fits by:

| Key | Meaning |
|---|---|
| `approach` | `stand`, `walk`, `run`, several of them; the bounds are `walk_from` and `run_from` of `[parkour]`, metres a second. Who runs falls back on the motions of a walk and of a stand |
| `heights` | of the top above his feet, from and to, metres |
| `deepest` | it goes over what is no thicker and comes down behind it, no more than 2 m from it, where the ground is no deeper than `down_most`; without the key he stays on the top |
| `stamina` | what it takes, and what it takes more of who carries all he can. The outfit raises or lowers it as it does for a jump. Who has not so much of it does not begin |
| `look` | how far he may turn his view, degrees: to each side of the way of the motion, and up and down from the level. The turn gets heavier towards the edge; who looked farther as it began is brought back. Without the key 30, 60 |
| `speed` | of who comes to it that fast the motion lasts as long as its rows say; the pace follows the real speed, 0.8 to 1.25 of it |

`top` and `depth` are the obstacle the rows were written for, at a distance of the first `travel`. The engine fits the motion
to the one there is: palms and boots that lie on the obstacle stay on it, the rest of the body goes as much higher, farther and
lower. A load slows him by up to `heavy_slower`, exhaustion by up to `tired_slower`.

| Obstacle | From a stand and at a walk | On the run |
|---|---|---|
| Very low, up to 0.65 m | a step up | a step in the stride, a stride over it |
| Low, up to 1.1 m | a high step onto it, over it on the hands | a vault over it on one hand, a vault onto it |
| Medium, up to 1.45-1.6 m | a climb onto it on the hands, over it on the hands | the same two vaults |
| High, up to 1.95 m | a pull-up | off the wall with a foot, over it or onto it |
| Very high, up to 2.55 m, 3 m on the run | a hang and a pull-up, onto it or over it | the same, or a run up the wall |

A jump asked for on the way waits up to `waits` seconds for the obstacle. In the air, with the key down, he takes hold of an
edge `holds_on_from` metres above his feet or more, unless he falls faster than 6 m/s. On a ladder the key climbs onto what is
before him. A key that is still down after a motion begins no other. Without the key he steps by himself onto an edge between the
two values of `steps_by_itself`, and on the run over it, when what is behind it lies no deeper than he steps up: off a parapet
nobody is led. It costs `steps_stamina` of the motion's stamina. Who drags a body does not step so.

**The rows.** `moments` are seconds; every other row has a value for each of them. `travel` and `rise` are the way of the body,
`stage` says what its places are told from (0 the ground before the obstacle, 1 its top, 2 the ground behind it). `eye_*`,
`hips_*`, `left_foot_*`, `right_foot_*`, `left_hand_*`, `right_hand_*` take `height`, `way` and `aside` in metres, `turn`
(forward) and, of the eye and the hips, `bank` (to the right) in degrees; `curl` bends the back. `way` goes from the near edge
of the obstacle. `events` is a list of moment, sign, loudness: `left_foot`, `right_foot` (heard by what is under the boot),
`left_palm`, `right_palm`, `cloth`, `effort_soft`, `effort_medium`, `effort_hard`, `breath`
(`sounds\dead_air_x64\parkour`).

**The hands.** A motion with `hands` puts the weapon and the detector away at once, plays the clip of that name of
`[item_anm_parkour]` and gives everything back when it is over; meanwhile only the keys of the movement and what a roll leaves
free work, and the view comes to the level. A motion without `hands` is a step: the weapon stays in the hands and ready, and
the body he sees when he looks down keeps behind his eye, as on a walk. Who came in a sprint and still wants to go ahead leaves
the obstacle in one, with three quarters of his speed at least. The clips (`meshes\anomaly_weapons\hud_hands_animation\parkour.omf`) are made from the same
sections by `tools/animation/body_motion_hands.py`; run it after a change of the rows. The eye has to stay where the head of
the body is, within 0.13 m, or the player looks out of his own chest: `GrizzlyTests parkour` says where it does not. It says where a leg or an arm is too
short for its place and a boot is inside the obstacle, and draws each motion with `--sheet <folder>`.

**The slide.** A crouch in a sprint, from `slide_from` metres a second on: he goes on at `slide_push` of his speed and loses
`slide_friction` metres a second each second, less down a slope and more up one, until `slide_ends`, `slide_longest` seconds, a
wall, water or the edge of the ground. He is as low as he gets, 1.2 m. The jump key ends it early: he stands up at once, or as
soon as there is room, though the crouch be held or switched on, and neither jumps nor climbs before the key is let go of. With
the crouch let go of he stands up where there is room, and a sprint that is switched on goes on, however long the key was
held. `look` of its section is the limit of the view. He lies back in it, so his chest and his legs are in view: nothing moves the body from under the eye.

`enabled = false` in `[parkour]` turns all of it off, `slide =` with nothing after it only the slide; a module changes a key
like any other. The console command `parkour_dbg 1` writes at every press of the key what was found, or why nothing was, and which
motion was taken. The game saved in the middle of a motion begins where the motion began. A script asks
`db.actor:is_climbing()`; `set_actor_position` ends the motion.

## Knife kills

The quick strike, whatever is in the hands, and the strong strike of a knife that is in them kill a man who stands within
reach: the player takes hold of him and both go through one motion. Creatures are struck as before, and so is a man no motion
fits. The knife is what lies in the slot of the knife and is of the class of knives; axes, hammers and machetes take no part.
The sections lie in `items\items\items_anm_knife_kills.ltx`.

**Whom.** Any living man, but for the wounded and those in a vehicle, who stands, sits or squats no farther than `reach` and no more than `aside` off the look, with nothing
between the two, on ground no more than `steps` higher or lower, where the player has room to stand before him. While there is such
a man, the HUD shows the key of the quick strike beside the pictogram `kill`, as it shows the key of a talk.

**Which motion** (`player/KnifeKills`). `[knife_kills]` lists the motions in `kills`. One of those that fit is taken by chance,
and the last one played only when no other fits. A motion fits by `side`, where the player is to the man (`behind`, `front`,
`left`, `right`), and by `man`, how that one stands: `calm`, `alert` (in danger or with an enemy) or `low` (his neck is lower than
`low_neck`). For the left-handed the motions are turned over.

| Key of a motion | Meaning |
|---|---|
| `distance` | between the two, metres; `comes_in` of `[knife_kills]` is the time until both stand so |
| `enters`, `leaves` | the moments the blade goes in, one or several, and those it has left again |
| `wound`, `wound_at`, `wound_out` | each time the bone it goes into, the place on the skin and the way out of it there, `x:y:z` in the space of the bone |
| `wound_flow` | each time how it bleeds, from 0 to 1, which is an artery |
| `lets_go` | the moment the man dies and is let go of. From then on a key of the movement ends the motion |
| `look` | how far the player may turn his view, degrees: to each side, and up and down |

**The rows** are those of the parkour, and of the player.

**The man** goes by the same clock through a clip of his whole body. The clips lie in the file `men` of `[knife_kills]`, an ordinary
file of motions under the folder of the meshes, each under the name of the section of its kill. Its first bone, `bip01`, stands in the space
of the man, who is at zero and looks along z; every other bone stands on the one it hangs on. A bone the clip has not does what his own motions do. Of a
man who sits or squats only what is over the hips goes by the clip. The left hand of a man who is held lets go of his weapon.

**The death.** At the first of `enters` the man is done for: he does not get away even if the player is killed or the motion is broken off
after it. At `lets_go` he takes one blow of `power` lives by the ordinary way of a hit, so the callbacks of scripts, the
relations, the statistics and the immunities work as for any other blow, and who is proof against it is let go of alive. Nothing protects the player
meanwhile, and who is killed before the blade has gone in lets the man go.

**The blood of a stab.** While the blade is in, it holds the blood back, and only the clothes round it are soaked. When it
leaves, the effect `stab` of `[gore]` (`dead_air_x64_gore.ltx`) plays out of the wound, in the place of the particles which the
knife raises from a body as it goes in (an empty `stab` gives those back): a splash, what the blade takes along, and
a stream in the beats of the heart that dies down within `stab_bleeds` seconds. The effect goes with the body, on the ground as
well; the clothes under the wound get soaked, and under a body that has come to rest there is a pool. `wound_flow` of the kill
says how strong it is, from 0 to 1, which is an artery. The effect is given `user.flow`, `user.lasts` and `user.pull`, the way of
the blade in the world. Whatever an effect tells on the channel `blood_lands` (`effects\blood.effect`) with a `position`, a
`normal` and a `size` in metres leaves a mark of blood there, so the drops of an effect of a mod mark the level as well when it
says `use "blood.effect"`.

**The noise.** A man taken from behind, or one who suspects nothing, makes no sound. One who stands ready to fight cries out unless he is taken
from behind. Others learn of the kill as of any death by a knife: by seeing it.

**The clips** of the hands and of the men (`knife_kills.omf` in
`meshes\anomaly_weapons\hud_hands_animation`, `meshes\actors\knife_kills\men.omf`) and the sections are written by `tools/animation/knife_kills.py`. The poses of both people
are measured ones (`tools/animation/data/knife_kills_poses.json`); `knife_kills_moves.py` says of each motion which of them it takes, when and
where the blade goes in and what the left hand holds. The tool then leads each hand along one smooth way on which the blade is in the wound, the
palm lies on the skin and nothing goes through the man, and says where it could not. `--meshes <folder>` is where the models of a man and of
the hands lie, `--only <name> --sheet <folder>` draws one motion with them. The knife that is drawn is the one that lies in the slot.

`enabled = false` in `[knife_kills]` turns the kills off and leaves the ordinary strikes. `parkour_dbg 1` writes which motion was taken, or why
none was. The game saved in the middle of a motion begins where the motion began.

## Hands among the things

The hands and what they hold are drawn before everything, so that a barrel does not go into a wall. While both hands are on
something of the world - in a landing roll, in a motion of the parkour that has `hands`, in a knife kill - they are drawn in the
perspective of the world and hidden by what stands before them: a fist behind a neck is behind it. They may sink about a
twenty-fifth of the distance into what they lie on, so fingers on an edge are not cut. What of them is transparent or glows is
drawn over everything as always.

## A sleep that would kill

The night passes in one jump of game time (`change_game_time` in the sleep dialog's
`dream_callback`), and the actor's condition used to take the whole jump as one integration step:
every rate acted for all of it at its bedtime value, the night's radiation landed inside one frame,
and a booster - its clock runs in real seconds - expired before its effect was applied, so the
medicine and the vodka did nothing. Three hours with 7 % radiation on the bar is death either way
in DA (`radiation_health_v 0.0018`, no natural decay); what the player was missing is being told. `CActorCondition::UpdateCondition`
takes any stretch longer than two 5-second game steps in steps (`vitals::pass_long`): the
radiation keeps burning and the boosters work for as long as they last, the wounds bleed and close
as they do, hunger comes, and the belt, the helmet and the suit act inside every step
(`vitals::wear`) instead of landing the night's worth a frame later.

The same steps run ahead of time for a forecast:

- `db.actor:sleep_forecast(game_seconds, satiety_add, psy_add, radiation_add)` takes them on a
  copy of his condition and returns the lowest health on the way - 0 or below is death.
  The three adds are what the script layer itself hands the sleeper at bedtime, which the first
  step of the real jump takes as well: DA's `dream_callback` feeds so much satiety and psy health
  an hour (`[engine_sleep]` of `configs\engine\condition.ltx`) before it moves the clock, and
  `inventory_radiation.script` lands the whole night's dose of the carried artefacts in its first
  update after the jump.
- `db.actor:sleep_forecast_cause()` names the largest drain of the last forecast: 0 none,
  1 radiation, 2 bleeding, 3 hunger, 4 fields. It can read radiation on a night that is survived.
- The fields around count without being asked: radiation and psy hits, and anything an anomaly
  deals, are kept as a rate over the last two real seconds (fading after that), and the forecast
  has that rate go on all night. Twelve seconds out of a field, it no longer counts.

`dead_air_x64_sleep.script` wraps `ui_sleep_dialog.sleep_dialog.OnButtonSleep`: a sleep the player
asks for whose forecast ends in death is not slept - the dialog closes and the HUD says why
(`st_da_x64_sleep_lethal_*` in `dead_air_x64_sleep.xml`: radiation burning from inside, bleeding
that won't stop, hunger, a place crushing the mind, or a plain "If I fall asleep now, I might not
wake up"). `sleep_forced()` - fainting, a story knockout - is not a choice and goes ahead. An addon
that replaces the sleep dialog loses only the guard, with a log line saying so;
`dead_air_x64_sleep.forecast(hours)` returns the health and the cause for its own use.

Checked on the rig with 7 % radiation and radioactive artefacts carried: 1 h forecast 1.0, woke at
1.0; 2 h forecast 0.619, woke at 0.605; 3 h forecast lethal, and a forced 3 h sleep killed.

## Containers

An item that says what it holds is a container, and what lies in it is still itself: the same object, with its condition, its
upgrades and its number, whose parent is the container. No pair of an item and a container needs a section, a script or a picture of
its own. The keys, the words, the order of the search, the calls for scripts and what becomes of the pairs of before 1.7.0
(`af_medusa_lead_box`) are in [`CONTAINERS.md`](CONTAINERS.md); here is what a module writes.

**A container** is an item of the module (["A module's items"](#a-modules-items)), or any other section, with `holds`:

```lua
-- medicine_box.itemasset
return {
  item = 1,
  id = "medicine_box",
  section = "medicine_box",
  base = "lead_box",                       -- the menu of the game's containers with it
  name = { rus = "Ящик для медикаментов", eng = "Medicine Box" },
  description = { rus = "Вмещает восемь упаковок медикаментов или проб.", eng = "Holds eight packs of medicine or samples." },
  icon = { texture = [[ui\my_icons]], x = 0, y = 0, w = 2, h = 2 },
  set = {
    holds = { "medicine", "sample" },      -- a kind of items, and the word below
    holds_not = "vodka",                   -- stronger than holds
    holds_count = 8,
    holds_weight = 4,                      -- kg
    holds_size = "1, 2",                   -- cells of the grid
    antirad = 0,                           -- it shields from nothing
    inv_weight = 1.2,
    cost = 900,
    ["1icon_layer_x"] = 40,                -- where the picture of the first item inside lies over the icon
    ["1icon_layer_y"] = 40,
    ["1icon_layer_scale"] = 0.5,
  },
}
```

It takes every medicine there is and every one another module adds later. `holds_look` names a section whose icon and model it has
while something lies inside; `holds_worn = true` puts it on the belt, where the artefacts inside work through its `antirad`.

**An item** says nothing of containers. Its kind comes from its class; one that no kind describes gives itself a word, and every
container that names the word takes it:

```lua
-- water_sample.itemasset
return {
  item = 1,
  id = "water_sample",
  section = "water_sample",
  base = "jar",
  name = { rus = "Проба воды", eng = "Water Sample" },
  set = { stored_as = "sample" },
}
```

**A container of the game or of another mod** is changed where its section is: a module's patch of `system.ltx`, or a section of its
name in `dead_air_x64_af_container.ltx`, which the item's own section goes before key by key:

```ini
; patch\lead_box.ltxp - two artefacts go in
[lead_box]
holds_count = 2
```

**Containers made for the game before 1.7.0** go on working as they are. One listed in `plugins\itms_manager.ltx [art_containers]`, in
`[artefact_containers_extra]` of `dead_air_x64_af_container.ltx`, or named by a script with
`dead_air_x64_af_container.register("my_box")` holds one artefact, of any mod, with or without a section for the pair.
`itms_manager.container_add(item, container)`, `container_remove(container)`, `container_fill(container)`, `container_fill_menu` and
`container_remove_menu` have their names and arguments and move the item itself; a `ui_itm_container.script` that is not the game's
opens as it did, and the engine's window stands for the game's own.

**A script that looks for an item** by `db.actor:object(section)` finds one that lies in a container, after those that lie loose in the
rucksack, and gives, transfers or releases it as any other: the container stays with its owner. A script that walks
`iterate_inventory` sees what is carried directly; to see the rest in the order of the search:

```lua
dead_air_x64_af_container.each_item(db.actor, function(item, step)  -- true ends it
	-- step 1: loose in the rucksack, 2: in a container there, 3: on the belt and in the slots, 4: in a container of these
end)
local items, loose = dead_air_x64_af_container.items_of(db.actor, "af_medusa")
local number = dead_air_x64_af_container.count("af_medusa")
```

A counter of a mod that compares sections itself is named in `[counters]` of `dead_air_x64_af_container.ltx`
(`script.function` on a line of its own, called with the section and the number needed), and counts what lies in containers as well.
`quest_visible = false` of `[artefact_containers]` there takes the containers out of every search.

## Hands that never come back

Sometimes, after using an item, the player could no longer draw anything at all - no weapon, no
bolt, and sometimes not even the PDA - for the rest of the session. Sometimes the item's use
animation played twice, the new one and then the old one right after it. The two are the same
bug, and it took a player's exact account to find it: *"took epinephrine, no animation played,
pressed 2 for the rifle, and instead of the rifle the epinephrine animation played - and then
nothing could be drawn."*

**There are two independent gates, and the two symptoms are one each.** A slot stays shut for as
long as anybody asks for it (`hands::Director`, below), and a script asks through `hide_weapon()`
and lets go through `restore_weapon()`, as often as it asked; the 3D PDA is no item of a slot to
that rule, so when only this one is stuck the PDA still opens and nothing else does. The other is
`g_da_block_all_except_movement`, the scene input gate: it swallows every key at or above `kCAM_1`,
which includes the PDA's, so when that one is stuck even the PDA is gone. An extra
`restore_weapon()` changes nothing; an extra `hide_weapon()` is permanent, and goes only with the
actor.

**Whose the hands are.** Whoever needs the player's hands asks for them and gets them by rank:
what lies in the slots has them while nobody asks, then a script's `hide_weapon`, a load that is
dragged, a ladder, a seat, a scene that stands (`game.hold_hud_motion`), the PDA, a scene with an
end, a creature that holds the player, a landing roll, a death. The strongest has the hands, the
others wait with what is theirs and have it back when the stronger one has gone, in whatever order
they came and went: nothing is moved out of a slot, so `active_slot()` and the callbacks of the
inventory speak of what the player did and of what `hide_weapon` lowers, as they always have. A
scene that has to wait keeps its ticket and its clock.

**The root cause is that this feature is installed twice.** DAR2 ships its own item-use
animations (`dar2_animations_enhanced`), and this project ported a second, better set. In the
addon's copy the two halves are the wrong way round - its scene ENDS with

```lua
db.actor:hide_weapon() --Возможность менять оружие
```

(the comment reads "the ability to change weapon", so the author had hide and restore swapped),
while the `restore_weapon` it owns sits at the START, where the count is already zero and the call
is thrown away. One frame later that scene asks for its slot back, the engine refuses because the
slot it just blocked is blocked, and the player is standing there with empty hands.

It reached the player through OUR scene rather than instead of it. The module consumes the item
mid-scene through the ordinary use, so that `actor_on_item_use` fires - which is exactly what the
addon listens on. A second scene started inside the first, span while our block was up, and ran to
its own end, and its end blocks. That is also the double animation the player saw. **One feature,
one owner:** while the module has a scene for the case, the addon's copy stays out of it; when the
module has no scene for that item, the addon works as it always did. Which functions are such
copies is knowledge about another mod, so it lives in data, not in the glue script:
`configs\dead_air_x64_scene_copies.ltx`, `[duplicate_scenes]`, one `<script>.<function> = item|harvest`
per line; a script or function that is not installed is skipped.

The same addon starts its own mutant harvest too - from the loot window, once the items are taken,
after ours has already played before the window opened. So with its "Animations: new" switch on
skinning played twice and ended on the same unmatched `hide_weapon()`, and after that nothing could
be drawn, the PDA included. That entry point is listed in the same file. With both copies silent the
switch does nothing at all, so the Game tab no longer offers it; the handful of items only the addon
animated (iodine, LSD, the metal flask, the tourniquet, a rat carcass) got substitutions of their own
in `ea_addon_dar2_items.ltx` and `ea_addon_da_items.ltx`.

Three more holes on the same path, each able to strand the hands on its own:

* **A hard Lua error in the waiter.** Between `anim_prepare()` and the scene actually starting,
  the module holds the hands and the input while nothing is yet scheduled to give them back -
  every release lives in a time event that only exists once the scene has STARTED. The waiter
  built its animation name by concatenating a section that can be nil (an entry with a sound and
  no `anm`; or a scene whose section was cleared under it, since a level change does not restart
  the Lua machine but does clear the scene). A hard error in one handler ends the whole callback
  list for that frame, so every other module's update stops too. Guarded, and the waiter is now
  unregistered on the first frame of a new level.
* **A watchdog.** The release no longer depends on the scene reaching its end: once a frame, if
  the module is holding anything and no scene of its own is running, it gives it back. It can only
  release what it took, so a ladder's block and a bloodsucker's are none of its business.
* **`unblock_all_slots()` is the wrong instrument.** It takes back the words of every script. What
  a ladder, a seat or a creature holds shut is none of its business, but another module's scene is
  cut short by it. A scene uses `restore_weapon()`, which takes back exactly the one it raised.

And an engine bug found along the way, independent of the module:

* **The scene input gate had no reset anywhere.** It is a plain global with the lifetime of the
  PROCESS: nothing in the engine cleared it on load, on a level change or on actor spawn, so a
  scene cut short before its own release left the player able to walk and look and nothing else,
  and reloading the save did not help because the save never held it. It is cleared on actor
  spawn now.

**`qa_hands_state`** prints every gate between a key press and an item in the hands, in the order
the game consults them: the active/next/previous slot, who has each hand and who asks for them, the hud state
and pending flag of the items in them, the input globals, and the 3D PDA's own two flags. When the
hands stay empty the one thing nobody could see was WHICH gate was holding; now it is one line.
`tools\qa\water\hands.lua` is the acceptance probe - it claims the hands the way a scene does,
never starts one, and asserts that everything comes back.


## Legs on the ground

A creature puts its feet on what is under them, along whatever it calls up. A stalker, the actor and every creature with
the same names of the leg bones need nothing for it; the legs of a beast are found up from the bones its `[foot_bones]`
names. A model whose legs are others describes them, any number of limbs, in the section `[ik]` of its user data
(`userdata` of its description, above):

```ini
[ik]
num_limbs = 4
step_height = 0.05

[ik_limb0]
bones = bip01_l_thigh, bip01_l_calf, bip01_l_foot, bip01_l_toe0
foot_normal = 1, 0, 0
foot_direction = 0, 0, 1
align_toe = off
```

- `bones` - the hip, the knee, the ankle and the toe. A model without the toe's bone leaves the last name out, and the
  ankle's bone stands for it. How far the knee bends is told by the limits of its joint.
- `foot_normal` leads out of the sole, `foot_direction` to the toe, in the axes of the ankle's bone, or of the toe's
  with `align_toe = on`. The values above are the defaults.
- A limb whose bones the model has not is left out, and the log says so.

When a foot stands is the motion's to say: a motion with step marks has one list of intervals per limb, in the order of
the sections. While an interval runs, the foot stays where it came down and lies on the ground's slope (30 degrees at
most); between them it goes to where the next one begins, and the body sinks or rises by up to half a metre for the
feet to reach. In a motion without marks a foot stands while its sole is no higher than `step_height` (metres) over the
floor of the model. Without the key the engine measures by the keys of the motion when each foot rests; a motion whose
feet cannot be told that way is played as it is.

The steps fit the way the body really goes: the clip is played 0.85 to 1.2 times as fast, the steps are stretched and
turned. A motion keeps its keys, its length and its marks.

## Parts that swing

The tail and the ears of a beast, a hose, a cloak and a pouch on the belt swing on springs over the motions, by the
movement of the body and by their weight. They are found by the structure of the skeleton, and a model needs nothing for
it. The user data of the model may say otherwise in an optional section:

```ini
[dangling]
find = false
bip01_tail = false
bag_l =
bag_r = 2.5, 0.3, 20
```

- `find = false` - nothing is looked for, only the bones below swing.
- `<bone> = false` - the bone does not swing, nor does what hangs on it.
- `<bone> =` - the bone swings as one that was found.
- `<bone> = 2.5, 0.3, 20` - the bone swings by these numbers: swings a second, the damping from 0.05 to 1, the greatest angle
  in degrees, up to 90.

A bone the model has not and a value that cannot be read are told in the log and change nothing else.

## What a motion of the hands does to the camera

A motion of an item in the hands - the cycle its `anm_*` names, not the name of the key - takes the camera along by the files of
`anims\camera_effects\weapon`. Each is optional, and two of different kinds work together:

| File | What moves |
|---|---|
| `<motion>.anm` | the view, and the hands stay where they are |
| `<motion>_hud.anm` | the view and the hands with it |
| `<motion>_cyclic.anm`, `<motion>_hud_cyclic.anm` | the same two, over and over until the next motion |

The next motion of the hands ends what the one before it did to the camera, whether it has a file of its own or not.

## A motion id belongs to a rig

A player's crash report from 1.4.0 (access violation in `xrGame.dll`, `l01_escape`) ends on one
line of log and then the stack:

```
* [pda3d] hands swap in: [actor_hud_cs1] -> [pda3d_actor_hud]
! MODEL: LL_GetMotionDef rejected motion id [slot 64, idx 2]: visual has 44 slot(s)
```

**A MotionID is an index into ONE model.** It is a motion-slot number and an index inside that
slot, resolved by name once and kept; the model it was resolved against is not part of it. So the
moment the hands model is replaced - an outfit with its own `player_hud_section`, and up to 1.6.7
the 3D PDA with its own rig - every id anything is still holding means something else, or nothing
at all. The ordinary rig here carries 80 motion slots (its own plus the OMFs the game adds,
`hands_motions`), the PDA's carried 44, and slot 64 is past the end of it.
Since 1.6.8 the PDA plays on the outfit's own hands; an outfit swap is the case left.

The guard on `LL_GetMotionDef` names the caller and refuses the read, which is the log line above.
What it returns is null, and **`player_hud::motion_length` read `md->flags` under a `VERIFY`** -
nothing at all in a release build. That read of address 0xC is the faulting instruction the report
carries (`xrGame.dll +0x36bb45`, confirmed against the shipped binary: `mov ... [rax+0Ch]` at
+0x45 of the function). It returns zero now, which is what every caller already reads as "no
animation".

**Two caches hold ids across a rig change, and each needs the same treatment.** The scene motion
cache (`m_scene_motions`, what `level.get_motion_length` and the hud scenes read) is cleared on a
hands reload - that fix went in with the 1.4.1 report batch and is what this player's crash needed.
The other is the **item pool**: `player_hud::create_hud_item` keeps one `attachable_hud_item` per
hud section for the life of the hud, and a non-monolithic item's cycles live in the HANDS model, so
its `m_hand_motions` are ids into whatever rig was loaded when the pool first met it. Nothing
cleared those. They are rebound now, against the model that is actually loaded, every time the rig
changes; cycles the new rig does not carry simply go, and come back with the old rig. An item asked
to play one it no longer has says so and plays nothing, where it used to assert.

**Diagnostics.** `qa_hands_state` now ends with the rig: its section, how many motion slots it has,
and for each attached item how many cycles it currently has bound - zero there is an item bound to
a rig that is gone. `qa_hands_rig <section>` loads another rig under whatever is in the hands, which
is the whole mechanism without a PDA, an outfit or a save; `qa_hud_motion <section> <alias>` asks
the pooled item for a cycle length on the rig loaded now. `tools\qa\water\hud_rig.lua` is the
acceptance probe: a weapon drawn, the rig swapped to the PDA's and back three times over, with
draws and holsters on the far side of each swap.


## The options window: pages from data

The options are one window of nine pages - Graphics, Sound, Game, Weather, Interface, Controls, Gamepad, Accessibility, Other -
and the last of them also holds the rows nobody gave a place. The pages are lines of the menu, the rows float at the right of
them over the blurred scene. Each is one scrolling list: a header per section, a row per setting
with its name on the left and its control in one column on the right. What a row does is said beside the list, on
nothing, and under it a thing is drawn where words are not enough: the crosshair, the stick, the gamepad, the scale of the
interface.

**The window only reads.** Opening the game or the options writes nothing: a control shows the value the player has, and a
default holds only as long as he has none. Bounds, steps and lists of values are how a value is shown and never change it; a
value is written when the player has changed it.

**A page shows every row it has**, under the headers of its sections; nothing waits behind a button.

**What is seldom needed waits under "More"** at the end of its page: the rows of `[advanced] rows` and whole sections of
`[advanced] groups`, to which a module adds its own. A page of no more than eighteen rows, or with no more than five such
rows, shows them among the others and has no button. "Defaults", "Apply" and the search for a change count them all the same.

**No option is known to the code by name.** Three kinds of files say everything:

| File | What it says |
| --- | --- |
| `configs\dead_air_x64_option_pages.ltx` | the pages, the sections of each, the rows of each section, what stands under "More", what is drawn beside a row |
| `configs\dead_air_x64_video_options.ltx`, `..._sound_options.ltx`, `..._controls_options.ltx` | rows that change a console command, and rows of the engine's own |
| `configs\dead_air_x64_gameplay_options.ltx` | what is hidden and renamed of the rows that scripts put into `gameplay_options` |

All of them are comma lists rather than a key per line (the engine hands the lines of a section back sorted), so a module's
`.ltxp` appends: `+order = my_page`, `+groups = my_group`, `+rows = my_row`. A name nothing answers to is skipped, and a page
or a section without a row is not shown.

**A row of a console command** is a line of `[rows]`: `<row> = <kind>, <command>[, <format>][, <field>=<value>, ...]`.

| Kind | What it is |
| --- | --- |
| `list`, `check`, `track` | the values of the command itself. The control is the node `<kind>_<row>` of the file's page in `ui_mm_opt.xml` when there is one, else it is made from the template of the node `option_list` |
| `choice` | a list of the values the row names: `<value>:<string id>, ...` |
| `button` | `run=<console command>`, or a callback of the dialog under the second word |
| `script` | a control another script builds on the page: the dialog's member of the second word; the third names the member with its old caption, which is hidden |
| `own` | a row `dead_air_x64_option_rows.script` makes itself |

| Field | What it does |
| --- | --- |
| `depend` | what a change needs: `vid`, `snd`, `ui`, `restart`, `runtime` |
| `step`, `min`, `max`, `int`, `zero` | of a slider; `zero` is the string written in place of its 0 |
| `needs`, `off` | the row that has to be on, and the string that says why this one is closed |
| `part` | `gyro`, `triggers` or `light`: closed while the gamepad has none |
| `behind`, `tokens`, `stays`, `alone` | hides a row another one sets; leaves out a list with fewer values; keeps the row out of the defaults of its page; shows it only where the file is a page of its own |

The name of a row is the string `ui_mm_<row>` or the one `[captions]` gives, the words beside it are
`st_da_x64_<page>_hint_<row>` or what `[hints]` gives, the header of a section is `ui_mm_grp_<id>`.
`[color_presets]` of the video file lists the presets of the colours: a name and the values of the rows of the section.
Changing any of them by hand makes the preset "Custom".

**A row on two pages.** `@<row>` in the list of a section is a guest: the row keeps its place on its own page and stands here
too while this one is open. The page Accessibility is made of its own rows and of guests, and its sets, `[access_set_<need>]`
`<row> = <value>`, put several of them on at once; a module adds its rows to both by a `.ltxp`.

**A row of a script** is put into the table the game always had, in the callback `opt_menu_on_init`:

```lua
menu.gameplay_options["my_switch"] = { typ = "check", default = true, group = "world" }
```

It finds its section by its own `group`, by the `rows` of a section, by the prefix of its caption ("Prefix: Name" makes a
section "Prefix"), and lands on the page Other when none of them answers. Its hint is `ui_mm_<option>_hint` or its field
`hint`. The callbacks `opt_menu_on_set_values` and `opt_menu_on_accept` are called as before. `[hidden]` of the gameplay file
takes rows out of the table altogether, because the handlers walk it and would index a control that was never built, and leaves
their values as they are;
`[language_lists]` names lists that pick the language of the texts: they offer the translations of the game, by their names (`LOCALIZATION.md`).

- "Defaults" sets the page that is open, "Apply" writes what was changed: a question names what needs the sound or the
  screen anew, and a new screen mode goes back by itself when nobody confirms it.
- The page Controls ends with the keys: a section per group of `ui_keybinding.xml`, a row per action with the key and the
  alternative. A mod that adds an action there adds its hint as `<caption id>_hint`. Keys a layout of the keyboard does not
  name are shown by the string `st_key_<key>`.
- The weather is a page of its own with a row for every level. `ui_mm_atmosfear_options.xml` and the window it lays out stay for
  add-ons that bring their own `atmosfear_options.script`, and that window opens from there.
- An add-on with its own `ui_mm_opt_main.script` still works: it gets the old pages, one list each, without the rows of the
  kinds `own` and `choice`. The nodes its scripts ask for (`tab_video`, `video_adv`, `tab_sound`, `tab_controls`,
  `tab_gameplay`) stay in the layout.

For scripts: `COptionsManager:Bind`, `Range`, `SetDefault` and `IsChanged` tie a control to a command without a node;
`get_console():get_default(command)` and `:execute_deferred(command)`; `interface_settings` has `palettes`, `palette`, `map_marks`,
`set_map_marks`, `pad_button`, `pad_has`, `key_waits` and `restart_game`; `CScriptXmlInit` has `InitOptionsView` and
`InitOptionRow` (`Caption`, `SetClosed`); `dialog.pages:row(id)` is a row of the open window.

The layouts are written by `tools\ui\options_layout.py`. `tools\qa\Check-OptionHints.py` walks every source of a row and
fails on a name, a value or a hint without Russian or English text; `tools\qa\water\options_tab.lua` asserts the same in the
running game.


## An item icon from a texture of its own (`icons_texture`)

An item section may name the texture its icon comes from: `icons_texture = ui\my_icons`. Its
`inv_grid_x/y/width/height` are then read against that texture, in the same 50-pixel grid. Without
the key nothing changes - the equipment atlas, as always. The key is honoured everywhere an item
icon is drawn: inventory, trade and loot cells, weapon addons and icon layers, the item tooltip,
the HUD weapon icon, the pickup icon, the quick slots, the artefact belt and encyclopedia articles.
It is the key Anomaly-era mods use, so their data carries over, and it lets a module ship icons for
its own items without touching the shared atlas.

The first user is the bolt. Every STALKER game gives it cell 0,0 - a placeholder nobody ever drew,
because the bolt was never an inventory item. Here it is two: DA 1.0's HUD icon code, imported into
the engine, draws the bolt's icon when it is in the hands, and finite bolts (`g_infinite_bolts 0`)
put bolts into the backpack, the trade window and the pickup list. Under DAR2's atlas cell 0,0 is a
backpack frame. The bolt now has `ui\ui_da_x64_bolt` (built from the bolt model's own texture: the
hex head, its end face and the thread) and a description, `st_bolt_descr`; the section is carried in
the overlay as `configs\weapons\w_bolt.ltx`.

## What the player carries (`ph_capture_visuals`)

The player drags the bodies and carries the things whose models the section `[ph_capture_visuals]` of `system.ltx` lists,
as in the game. A line may also name a folder: `actors` stands for every model in it. The game lists a part of its people
and beasts alone; `configs\dead_air_x64_carried.ltx` adds the rest, all but the pseudogiant. A module adds its own models by
a change of the section `[ph_capture_visuals]`.

What is dragged hangs from the hands of the player, before him and as high as he looks, whatever model of a body he wears.
How hard he holds it says `[capture]` of the user data of that model (`pull_force`, `capture_force`, `distance`,
`time_limit`); without the section he is as strong as a man of the game.

## How many things lie in one cell (`max_stack`)

Equal things of the rucksack, of a stash and of a trader lie in one cell with their number on it. `max_stack = 50` in the
section of an item lets no more than fifty into a cell: what is over takes the next one. Without the key, or with 0, there
is no limit; `dont_stack = true` gives every piece a cell of its own, and so it is for whatever inherits
`identity_immunities` until its section says `dont_stack = false`. The bolt has 50. It is a matter of the window alone: the
weight, the saves and the scripts know nothing of it.

A slot with a grenade in it, whichever its number, holds the whole supply of a kind: the grenade that hangs there and those
of its section that follow it are one cell with one number, taken to the slot and back to the rucksack together. For the
scripts nothing has changed: one grenade is in the slot, the others are in the rucksack. After a throw the next one is of the
same kind while there is any.

## Legacy script calls and luabind overloads

The engine runs luabind in compatibility mode, and the rules there decide whether an old script's
call happens at all:

* a function bound ONCE is called whatever the arguments - extra ones are ignored, missing ones are
  converted from nil;
* a function bound SEVERAL times is called only on an exact match: the same number of arguments,
  each convertible (a Lua number does NOT pass for a C++ `bool`);
* no match, or a tie between two overloads, and **nothing happens and nothing is logged**.

So splitting a single binding into overloads silently kills every call written against the old
single one. `set_actor_position` was split into `(pos)`, `(pos, bool)` and
`(pos, bool, bool)`, and 117 calls of the form `set_actor_position(pos, lvid, gvid)` in DAR2 - its
teleport device, the trader doors, the quest scenes (the ATP bandits' "steal the case" knocks the
player out and moves him into a locked room) - stopped moving anybody. The form is bound again,
`(pos, u32, u32)`, ignoring the vertex ids as the original engine did. When a binding has to grow a
second signature, bind the old form explicitly as well; `tools\qa\water\quest_teleport.lua` is the
acceptance probe for the one above.


## When a task is asked whether it is over

What ends a task or a step of it - the infos and the functions of `game_tasks.xml` or of `add_complete_info`,
`add_fail_info`, `add_complete_func`, `add_fail_func`, and the time given for it - is looked at when it can have changed,
not in every frame whatever it costs:

- the infos when the player got or lost one, the time when it has run out;
- the functions of a task as long as it is in progress, in rounds: a frame asks as many steps as fit 0.1 ms and at least
  one, and no step waits longer than about 100 ms for its turn. As long as all of them fit, which is the ordinary case,
  every step is asked in every frame;
- a task or a step in the frame after it was given, loaded or begun, whatever the round.

The steps of a frame go in the order of the task list (priority, then the order they were given), the steps of a task in
their own order. A step that is looked at is looked at whole: fail infos, fail functions, complete infos, complete
functions, and the first of them that answers ends it. So several steps that end in one frame say so in the order of the
list. A function is asked again and again until it answers `true`: keep it a question, and put what must happen once
into `add_on_complete_func` / `add_on_fail_func`. Nothing is asked while the game is paused.

A function added to a task that is in the PDA already works from that moment on.

A save keeps a task with the names of its functions, its steps and its infos are not in it.

`get_task(id, true)` is the task in progress; `get_task(id, false)` answers it as well and, when none is, the one that
was given last under that id.

The pointers of the maps show the targets of the active tasks. A script that switches the pointer of a location itself
does it until the tasks are next looked at.

## Objects near a place, for scripts

`level.iterate_objects_in_sphere(center, radius, function(object) ... end)` and
`level.iterate_objects_in_box(center, half_size, function(object) ... end)` call the function for every online object of the
space, the box along the axes of the world. `true` from the function ends the walk; it may remove or spawn objects meanwhile.
Both ask the engine's own tree of objects and cost far less than a walk over every id.

## Loading screen tip, and the engine's own strings

The loading screen draws a tip - header, "tip N:" caption, text - only when all three strings exist.
A missing one used to be drawn as its raw id: DAR2 replaces the tips and leaves the number caption
out, so every load read "ls_tip_number2:". The original never drew these lines at all.

The engine's own strings (`configs\text\<lang>\grizzly.xml`: loading stages, engine menu rows)
ship in the compatibility archive and fold into the string table **first**, as defaults: every file
of the game comes after and overrides whatever both define, however the names sort. A language
folder holding nothing but this file is still not offered as a language.

## A language

A language is a folder of `configs\text` with a small `language.ltx`; a module may bring a whole one or a part. The files are in
any encoding their first line names, UTF-8 included; what is not translated yet is shown in the base language, and
`text_missing` lists it. [`LOCALIZATION.md`](LOCALIZATION.md) has the keys and the functions for scripts.

## The actor menu's sort and filter row

Every item grid of the inventory, the loot, the trade and the upgrade window starts lower by the height
of a row of small buttons that sits flush left right under the window's header - it rises into the
free space above the grid, never onto a window there, and the grid keeps whole rows of cells: sort,
then the filters All, Weapons and ammo, Armour, Food and drink, Medicine, Artefacts and containers,
Misc; at the right end of the player's row, the comparison and the panel of hotkeys (see below). The row is cut out of whichever `actor_menu` layout is
installed (DA, DAR2, a UI mod), 4:3 and widescreen alike, so a layout needs nothing to get it and
the row covers nothing. Its look is `configs\ui\actor_menu_tools.xml` (button and glyph looks of the
theme, colours, sizes, the hint ids); the glyphs are pictograms the shader draws (`glyph="pistol"`),
and a glyph that names no pictogram is taken for a white mask texture, the way mods made them before.
A script window laid over the bottom of the bag covers the grid's last row.

**The order** is a drop-down beside the sort button: default (the bigger items first, as the game
always laid them out), by type (the filter categories in their order), by name, by weight (heaviest
first), by price (dearest first), by condition (best kept first); ties keep the default order. One
order serves every grid, applies at once to the grids on screen and to every window that fills its
grids, and is kept in `user.ltx` as `ui_inv_sort`. Without the `sort_mode` node the row has the sort
button alone.

**Sorting** merges what is split, in the pane the button belongs to: partial ammo boxes into full
ones (each box's own size), numbered-section stacks (`vodka` + `vodka` = `vodka_2`; the bases are
the game's `[stackable]` list, named in `configs\dead_air_x64_inventory_tools.ltx`, the siblings
found from the sections that exist), and multi-use items (`use_condition`, `remove_after_use`, no
`next_use_item`) into the fewest items, then lays the grid out again from the top. Quest items are
never touched; a box or a body the player may not take from is not sorted, and the upgrade window
has the filters but no sort. A trader's goods get only the merges that keep every item its section:
his trade lists decide what of his stock he shows at all. The ammo of a living NPC (a trader, a
companion opened as loot) is never merged: with infinite ammo every emptied box that leaves him is
replaced by a full one, so a merge would print rounds. Emptied items are released, new stacks
spawned into the same inventory.

**Filters** are visual. A filtered-out cell stays in its list - counted by `ItemsCount`, priced,
weighed, taken by Take All, found and removed like any other - it only leaves the grid, and the rest
is packed from the top; "All", or the active filter pressed again, puts back the layout the grid had
before. Take All and Store All of the loot window (the button, the key, and the script call
below) move only what the grid shows while a filter is on, everything under "All". Slots, the belt and the quick slots are never filtered. The filter resets when the window
closes. Categories come from data, never from item names: artefacts; a container where what it is made for has its own
([`CONTAINERS.md`](CONTAINERS.md)); weapons except binoculars, ammo, grenades and
addons (addon classes, anything a weapon section names in `scopes`, `scope_name`, `silencer_name`,
`grenade_launcher_name`, or a section with `scope_texture`); outfits, helmets and backpacks; eatables
by their effects - healing, bleeding, protections, a real dose of radiation removal or suppressed
hunger make medicine, nutrition or a plain drink makes food, any other effect a drug (medicine), none
at all a tool (misc); everything else misc.

Scripts: `ActorMenu.get_actor_menu()` has `sort_items(pane)` (0 player, 1 loot, 2 trader; false when
that pane is not open), `set_item_filter(category)` and `get_item_filter()` (0 all, 1 weapons,
2 armour, 3 food, 4 medicine, 5 artefacts, 6 misc) and `take_all()` (the loot window's Take All,
false outside it) - the same code the buttons run.

A multi-use item's condition is its share of uses left again: it used to be computed in integers,
so a partly used one read as worn out (an empty bar, refused by traders).


## The interface drawn by the shader: themes, skins, pictograms

Every window is drawn by the `xms_ui_shape` shader: the glass and the steel of a window, buttons with a look per state,
scales, item grids and pictograms, all computed per pixel at the screen's own resolution, so nothing blurs at 1440p or 4K.
Item icons, portraits, the map with its marks and screenshots are pictures. How the windows work inside, and what they
cost, is in [`INTERFACE.md`](INTERFACE.md).

A layout is read once, with the `.xmlp` patches of the modules, and shared by all the windows made of it. A file edited
while the game runs is read after `ui_restart` in the console.

**An old window needs nothing.** A layout or a script that names a picture of the game's own sheets - a frame, a button,
a line, a scroll bar - gets the look `ui_looks.xml` has for it. A module that ships its own sheet of that name, or
gives the name another place, keeps its picture: a sheet is known by its checksum.

**A changed layout of the game needs nothing either.** What a mod adds to a file of `configs\ui` joins the port's version of
the window; where a mod mounted later than the port, or a loose file, has moved or changed what the port changed too, the
mod's window stands whole. So it does where the mod brings the script of the window along with its layout. In
`ui_custom_msgs.xml` and `message_box.xml` this is decided for each message and each question by itself. The log names every file a mod's layout was laid over. The rules are in [`INTERFACE.md`](INTERFACE.md), section 8.

**A node takes a skin** with a `shape` attribute naming a look of the theme, a `<shape>` child, or
both (the child's attributes go over the named look):

```xml
<exit_button x="389.75" y="714" width="244.5" height="34">
    <shape style="button"/>
    <text font="graffiti22" align="c">ui_inv_exit</text>
</exit_button>
<auto_static x="10" y="10" width="200" height="40" shape="panel"/>
<auto_static x="20" y="20" width="14" height="14"><shape kind="heart" fill="$health"/></auto_static>
```

Statics, frames, frame lines and buttons of every kind read it (`CUIXmlInitBase::InitWindow`), and so
does whatever is built from them: a progress bar's `<progress>` and `<background>`, a scroll bar
profile's parts, a hint's `<background>`, the context menu (`<properties_box shape="...">`). A skin
replaces the texture; the texture's colour still tints it, so a light animation, a condition colour or
`SetTextureColor` from a script colour the shape the way they coloured the texture. A list box gives
its rows a skin with `<item shape="..."/>` under the list node: normal, highlight under the cursor,
checked when selected, and the row's text takes each state's `text` colour. A check box with a skin
draws no texture; its tick is a look of its own, `<mark shape="..."/>` under the node, drawn in a
square at its left end while it is on. A text field's skin is highlighted under the cursor and
`checked` while it takes the keys.

Attributes of a look: `kind` (`box`, the default, a material or a pictogram), `fill`, `line` (the border; a
pictogram's glow), `border`, `radius`, `soft` (a soft edge, a shadow), `segment` and `gap` (a box cut
into segments, measured from its left edge), `text` (the caption's colour), `frame` and `frame_out` (the frame
sprayed round what the cursor or the gamepad stands on, and how far outside it lies). A material has `grain` (how worn
it is), `depth` (how far the shade of its edges reaches inside) and `soot` (how dark it is).
Lengths are in the 768-line units of every layout; colours are `#rrggbb`, `#rrggbbaa` or `$name`. A
button's states are children: `<highlight/>`, `<pushed/>`, `<checked/>` (a switch that is on: a
filter, a tab, a selected row), `<disabled/>`; a state sets only what changes, everything else follows
the normal look - exactly like a CSS rule over its parent's.

**A text names its font and its size**: `<text font="letterica18" font_size="14.22"/>`, the em in the same units of 768
lines. It takes the same share of every screen, and so does a font without a size: that of its own letters on a screen
of 1080 lines. A script takes such a font by `GetFontOfSize("letterica18", 14.22)`; `FONTS.md` tells the rest.

**The theme** is `configs\ui\ui_theme.xml`: named colours (`<color name value/>`) and named looks
(`<style name base="..." .../>` with state children). Any colour attribute of a shape - and any
`color="..."` of a text node - may name a colour of the theme as `$name`. A mod restyles the whole
interface without touching the file: it ships `configs\ui\ui_theme_<anything>.xml`; those files are
read after `ui_theme.xml`, in name order, and a colour or a look they define replaces the one of the
same name.

Nearly every colour follows one of two seeds, `main` (the ground) and `accent` (the letters and signs), so a theme is two
colours. `configs\ui\ui_themes.xml` holds those the player chooses from (Options -> Interface, `ui_theme <name>`), and a
module adds one by a patch of the file or by its own `ui_themes_<anything>.xml`:

```xml
<w>
    <theme name="night" title="st_my_theme_night">
        <seed name="main" value="#0B0D14"/>
        <seed name="accent" value="#8FA0D8"/>
        <color name="text" value="#D8DCE8"/> <!-- a colour that must not follow -->
    </theme>
</w>
```

The two colours the player sets himself (`ui_color_main`, `ui_color_accent`) stand over the theme's. `ui_theme_<anything>.xml`
of a module is read last, whatever theme is chosen.

**Materials** (`kind=`): `glass` (the scratched pane a window is), `well` (a sunken pane: a field, a list), `plate` (a quiet
button, an empty slot), `slab` and `pressed` (the metal of a button), `rail` (the steel between panes, along its longer side,
with collars `ends` long), `net` (the punched sheet behind a name), `raster` (the glass of a device), `scan` (lines over a
portrait), `stencil` (the sprayed frame), `torn` (a strip torn at its `sides`: `l`, `t`, `r`, `b`), `ticks` (the scale of every
quantity: ticks `segment` apart, those up to `fraction` of the length in the fill, each `every`-th
taller, from the first; a negative `every` makes the last of each group the tall one), `dial` (a ring of ticks `segment` apart and
`border` long, those up to `fraction` of the turn in the fill and the rest in the `line`; it goes out clockwise from the top).

**Pictograms** (`kind=`): `trefoil`, `grid`, `pistol`, `helmet`, `cutlery`, `medkit`, `gem`, `gear`,
`sort`, `biohazard`, `bolt`, `flame`, `psi`, `claw`, `bullet`, `impact`, `burst`, `heart`, `drop`,
`runner`, `weight`, `clock`, `wrench`, `crosshair`, `hand`, `gauge`, `shield`, `cartridge`, `moon`,
`upgrade`, `pin`, `keyboard`, `scales`, `gasmask`, `globe`, `again`, `warning`, `bin`, `stand`, `crouch`, `paw`, `exit`,
`stash`, `swords`, `grenade`, `lamp`, `goggles`, `pack`, `sound`, `radio`, `rifle`, `knife`, `binocular`, `lock`, `door`, `steer`, `bed`, `talk`,
`drag`, `disk`, `flask`, `void`, the signs of medicines `head`, `arm`, `plus`, `healed_drop`, `dose_out`, a kill `kill`, the parts of a gamepad's signs `dpad`, `pad_circle`, `pad_square`, `pad_triangle`, `pad_cross`,
`pad_stick`, `pad_menu`, `pad_view`, `pad_touch`, and the stroke glyphs `search`, `check`, `cross`, `chevron`, `star`.
They are solid shapes in the fill colour, square on screen whatever the node's aspect; a `line` with a
`border` gives them a glow.

**Item grids** draw their cells as shapes when the list node has a `<cells>` child:

```xml
<dragdrop_bag ... scroll_profile="thin">
    <cells style="cell">
        <item style="cell_item"/> <selected style="cell_selected"/> <marked style="cell_marked"/>
        <related style="cell_related"/> <blocked style="cell_blocked"/> <drop style="cell_drop"/>
    </cells>
</dragdrop_bag>
```

An empty cell takes `<cells>`'s own look; an item gets one plate across all of its cells (`item`;
`selected` under the cursor; `marked` for the equipped and the quick slot's own; `related` for the
ammunition and addons of the selected weapon; `blocked` for what a trade or a script colours red, the
stock select mode 3); `drop` is the area a dragged item would land on. A grid without `<cells>` keeps
the `ui_grid` texture. Two more looks lie over the icons of every grid, textured or not: `picked`, an
item picked for a comparison, and `dim`, an item that cannot join it (`<picked/>` and `<dim/>` under
`<cells>`; a grid without them takes the theme's `cell_picked` and `cell_dim`). The tick in the corner of a picked
item is the theme's `cell_tick` with `cell_tick_sign` on it.

What a cell shows over the picture - the number of a stack (`cell_item_text`), the sign of an upgrade
(`cell_item_upgrade`), the comb of wear (`condition_progress_bar`; a child `<percent>` with the attributes of a static
says the same in a number beside any bar of wear) - is `actor_menu_cell.xml`, written by
`tools\ui\cells_layout.py`. A node of the same name in a mod's own `actor_menu_item.xml`, where Dead Air kept them
(there the comb is `condition_progess_bar`), is taken first.

**Scroll bars**: `scroll_profile="name"` on a list, a scroll view or a grid looks the profile up in
`scroll_bar.xml` and, failing that, in `scroll_bar_<name>.xml` - a mod adds a bar without replacing
the game's whole set. Without the attribute a list takes the profile `default`, the thin bar of the interface; arrows
of zero size leave the thumb the whole length.

**The load bar** of the actor menu (`<actor_weight_bar>`, optional) is the player's weight against the
limits of Dead Air's movement: the bar ends at the walk limit (`MaxWalkWeight`: `max_walk_weight` and
the bonuses of the suit, the belt and the rucksack); a mark stands where the overload starts
(`MaxCarryWeight`: the inventory's limit and the same bonuses), and the stretch after it is tinted. The
load takes the colour of its zone - `<normal>`, `<overload>` (stamina goes faster), and `<slow>` for a
full bar, the full overload under which movement slows (`overweight_slowdown_*` of `actor.ltx`).
`<track>`, `<fill>` and `<mark>` are its looks (the theme's `load_track`, `load_fill`, `load_mark`
without them), `zone_tint` the strength of the tint, `hint_delay` the delay of its hint, which gives
the weight and both limits in kilograms (`st_da_weight_hint`).

Every layout of the game is written by a script of `tools\ui` from one description for 4:3 and 16:9
([`INTERFACE.md`](INTERFACE.md)). The XML is what a mod edits; XMS module XML patches apply to it as to any other layout,
and a layout a mod brings whole works too: a part whose node it lacks is not shown.

Nodes of `actor_menu.xml` that were not there before 1.7.0, each of them optional:

| Node | What it is |
| --- | --- |
| `other_frame` | the plate of the partner's side |
| `box_name`, `box_picture` | the name and the picture of the box being searched |
| `actor_state_info:effects` | the medicines that work now, beside the window while nothing else stands there: `rows` with a node for each effect, and in it `caption`, `value` (as on the card of a thing) and `time` (as in a sign of the HUD); a node `name` is filled where there is one |
| `takeall_button:partner_weight` | the weight of everything the button takes |
| `partner_ch_info:attitude_sign`, attribute `alone_y` of `partner_ch_info:name_static` | a sign of the attitude; where the name stands without a faction under it |
| `workshop:frame`, `workshop:dragdrop_bag`, `workshop:inventory_tools` | the bench of a technician: its plate, the bag beside it, the row of tools |
| `hint_strip_wide` | the strip of keys while the window takes the whole width |
| `info_places:inventory`, `:search`, `:trade`, `:upgrade`, `info_back` | with a gamepad, the room of the card of the chosen thing in each mode, its `top`s, and what lies under the card; without them the card stands beside the thing |
| `<cells><empty kind=.../></cells>` of a list | the pictogram of an empty slot |

The bench itself lies in `inventory_bench.xml`: the picture of the thing, the tree with any number of columns and cells, the
card of an upgrade, the question before it. The points on the picture come from `inventory_upgrade.xml` as before. Two
functions of `inventory_upgrades.script` may say more: `missing_tools(section)` - the section of the kit an upgrade lacks, or
"" - and `install_note(section)` - a string id shown in the question, or "".

The windows of crafting, repair, cooking, the artefact container and the stash of a rucksack have layouts of their own,
`ui_workshop_{craft,repair,cooking,container,stash}.xml`. The scripts of these windows are the game's: only what they show is
replaced, and only in the versions known by their checksum. A window a mod rewrote, or whose `ui_itm_main.xml` it replaced,
stays the mod's.

The dialog window (`talk.xml`, the partner's card `talk_character.xml`) is see-through like Dead Air's own:
its looks are the theme's `talk_panel`, `talk_card`, `talk_inset` and `talk_answer`, so a `ui_theme_<anything>.xml`
changes how much of the world shows behind it. What it understands besides the nodes of the game's own `talk.xml`:

| Node or attribute | What it does |
| --- | --- |
| `pane`, `rail_head`, `rail_replies` | the plate and its steel; it is as high as the replies need, between `min_height` and `max_height`, and stays `edge` away from the edges of the screen |
| `scroll_room` | the room kept for the scroll bar |
| `key_sign`, `text_keys`, `text_right`, `text_air` | the sign of the key before a reply, the shift of its text for it, and the margins |
| `voice_low`, `voice_air` | the smallest height of a turn and the space between two |
| `icon_none`, `attitude_sign`, `faction_name`, `name_rise` | the figure without a portrait, the sign of the attitude, the faction, how much higher the name stands with it |

The window of sleep (`ui_sleep_dialog.xml`) takes `sleep_hour`, `sleep_minutes`, `hours_static` and
`static_cover:night_static`; the window of a choice (`ui_dyn_msg_box.xml`) takes `multi_choice:shade`. Without them both work
as the game's own. The player chooses where it stands in Options -> Game ->
Interface -> "Dialog window": at the left edge, in the middle (the default) or at the right edge
(`dar_dialog_position 0|1|2`, saved). The engine moves the whole window, so a mod's own `talk.xml` -
laid out wherever its author put it - moves the same way: "in the middle" means "where the layout has it".

Console commands for working on these windows (they open them on the nearest fitting object of the
level, wherever it stands):

| Command | What it does |
| --- | --- |
| `dar_ui_open inventory\|trade\|talk\|upgrade\|loot\|stash\|mutant` | opens the window; a trade or an upgrade does not close over distance until the menu does; `talk` first walks the player up to the trader |
| `dar_ui_cursor <x> <y>` | moves the cursor to a point of the 1024 x 768 layout space (a hint shows) |
| `dar_ui_click left\|right\|middle [<x> <y>]` | clicks the top window there |
| `dar_ui_cursor_item <section>` | moves the cursor onto the first cell of the actor menu holding such an item |
| `dar_ui_hold [alt] [ctrl] [shift] [<key>]` / `dar_ui_hold none` | the keys the inventory hotkeys read as held, until the next call |
| `dar_ui_key <key>` | a key pressed and let go in the top window (`V`, `kBACK`, `kESCAPE`...) |
| `ui_inv_sort default\|type\|name\|weight\|price\|condition` | the order of the item grids (saved) |
| `ui_inv_hotkeys 0\|1` | the panel of hotkeys is up whenever the menu opens (saved) |
| `dar_ui_audit [<part of a name>]` | opens every window of the engine in turn and says which text is cut or has no string, what lies outside the screen; then asks the window on top |
| `dar_ui_stats` | what the interface cost a frame since the last call: surfaces drawn, commands, calls, bytes |
| `dar_ui_compare 0\|1` | draws the windows anew now and then and names one that changed without telling |
| `ui_theme <name>` | the theme (saved) |

## The HUD

The layouts keep the names of all their nodes; a layout of the original looks and works as before, and a node it has no
place for is simply not there. What is new is asked for by attributes and by nodes of their own.

`maingame.xml`:

| Node | Attributes |
|---|---|
| `main` | the signs of medicines that work (`indicator_booster_*`) stand together. `boosters_right`: their right edge; `boosters_step`: the step of the row to the left |
| `indicator_booster_*` | the node `time` inside a sign: the number of what is left, in seconds, minutes or hours; a look of the kind `dial` on it shows how much of the whole that is. Without it the sign stands alone |
| `script_signs` | what a script shows by `AddCustomStatic` with a round sign of the game: a node for each `<name>` of the pictures `ui_inGame2_circle_<name>_<green, yellow, orange or red>`, in small letters, built as `indicator_booster_*`. The sign leaves its own place for the row of the medicines, the ring in `time` is as full as the colour is bad, `empty` shows nothing. A name without a node stays where and as the script drew it: add the node for a sign of your own, or name the picture otherwise to keep it |
| `indicator_bleeding` | `clean`: the picture lies over the whole window, its middle is free of it up to this part of the way to an edge |
| `static_health`, `static_stamina` of `hud_states` | `fade`: seen for so many seconds after a change and while less than a half is left; `faded`: what stays of it afterwards; `opacity`. The scale and the child `sign` belong to the group, the coordinates of the scale are counted from it |
| `static_weapon` | `whole="1"`: everything about the weapon lies in this group and is counted from it |
| `static_wpn_icon` | `cell`: how large a cell of the picture is; `gap`: to what stands beside it. The right edge stays, what stands beside moves |
| `static_fire_mode` | `signs="1"`: cartridges in place of a number |
| `artefact_panel` | `by_option="1"`: shown by the option `hud_belt` |
| `quick_action` | The key and the pictogram of what the key of use does, and of a knife kill beside the key of the quick strike; `key`, `gap`, `apart`: sizes. A layout without it shows the words of `quick_info` for everything |
| `tasks_main`, `tasks_side` | The tasks while their key is held. Children `sign`, `about` (the words of a task without steps) and `step` with a `sign` of its own: a row is as high as `step`. Without them `main_task` and `secondary_task` of `ui_custom_msgs.xml` are used |

`maingame_pda_msg.xml`: `one_line="1"` of `msg_static` makes a piece of news one line: a picture, the words, `sign_static` for
what has become of a task, `mark_static` for the mark of the map. Words that are no number stand whole in `full_static`, those of a
message under `time_static` and `caption_static`: when it came and the caption it was sent with, the name of its writer. `zone_map.xml`: `rim` and `opacity` of `level_frame` melt the
edge of a round map and make it lighter, `radius` of `compass` sends its letter round the map. `ui_hud_aim.xml`: the name and
the distance under the crosshair.

A script tells of a thing by its section, and the news shows its own picture and counts things of one kind together:

```lua
db.actor:give_game_news(caption, text, texture, delay, show_time, "medkit", 2) -- less than 0: given away
```

News with the captions the game has for tasks, money and stashes (`general_new_task`, `general_in_money`,
`st_found_new_treasure` and the like) get their signs whichever script tells them.

| Console | What it does |
|---|---|
| `hud_vitals` | Health and strength: `st_opt_hud_always`, `st_opt_hud_need`, `st_opt_hud_key`, `st_opt_hud_never` |
| `hud_belt` | The artefacts on the belt |
| `hud_safe_area` | How much of the screen stays free along its edges, in per cent |

## The gamepad

A gamepad works in the whole game without a word from a module. What a module may want of it:

**Actions.** Every action has a key, an alternative and a button of the gamepad (`bind`, `bind_sec`, `bind_gpad <action>
<button>`; Options -> Controls lists all three). A button may have another action in another context: `key_bindings_context`
holds `ui`, `pda`, `talk`, `aim` (while the player aims; its actions are `kAIM_*`) and `vehicle` (while he sits in a seat;
`kVEHICLE_THROTTLE`, `_BRAKE`, `_GEAR_UP`, `_GEAR_DOWN`, `_ENGINE` of the driver, `_CAMERA`, `_NEXT_SEAT` of everybody). Scripts get the plain action's keyboard key
in `on_key_press` when a button does the same thing, so what listens to keys hears a gamepad as well. A button is down for
the action it was pressed for until it is released, whatever the player does meanwhile. In a vehicle the left stick
steers, and the triggers are the pedals.
`bind_to_dik(action, 2)` is the button bound to an action, `dik_to_bind(key, context)` the action of a button.

**Windows.** The directional pad and the left stick step to the nearest thing that can be chosen, the right stick scrolls,
the touchpad moves the cursor, A clicks, X is the right button of the mouse, B is Escape, LB and RB turn a tab control. With
`pad_ui_stick st_opt_pad_stick_cursor` (Options -> Gamepad) the left stick moves the cursor instead.
A script window needs nothing for it. `window:SetPadHint(key_bindings.kUI_ACTION_2, "my_string")` adds a hint to the bar at
the bottom of the screen (an empty string takes it away); a button of the window with an accelerator that a gamepad has
shows its sign by itself. An edit box brings up a keyboard on the screen.

**Signs.** The buttons are drawn per pixel by `xms_ui_shape` for the gamepad in use - Xbox, PlayStation or Nintendo, or
what Options -> Controls says -, in the theme's colours `pad_fill`, `pad_line`, `pad_sign`, `pad_green`, `pad_red`,
`pad_blue`, `pad_yellow`, `pad_pink` (`ui_theme.xml`). In a text a button goes by its name: `st_key_<button>`, and
`st_key_ps_<button>`, `st_key_nx_<button>` where the makers differ.

**The weapon wheel** (`weapon_wheel`; held, it opens, tapped, it takes the previous weapon) is laid out by
`ui_weapon_wheel.xml`. It has eleven places: five for weapons, grenades and the knife, and the bolt, the detector, the PDA, the
night vision, the lamp and the binoculars. A grenade that lies in the slot of the binoculars, as Dead Air's do, is shown in the
place of the grenades. An item in it is the inventory's own cell (the lamp is its sign: Dead Air's item has no picture), so an icon, its layers and its attachments are the ones
the inventory shows. A place always holds the same thing; an empty one shows a pale sign.

**A dose of radiation** is a faint tick of the light motor however strong it is, and only for who carries the item `geiger`: without a
dosimeter neither the vibration nor the light of the gamepad tells of radiation.

**Functions.**

| Function | What it does |
|---|---|
| `gamepad_in_use()` | the last thing the player touched is a gamepad |
| `gamepad_rumble(low, high, seconds)` | the two motors, 0 to 1; the player's vibration setting applies |
| `level.gamepad_light(color, seconds)` | the light bar, `GetARGB(255, r, g, b)`; the game's own colour returns after that |

**Console.** `gamepad_look_x`, `gamepad_look_y` (degrees a second), `gamepad_aim_look`, `gamepad_look_curve`,
`gamepad_stick_inner_deadzone`, `gamepad_stick_outer_deadzone`, `gamepad_invert_x`, `gamepad_invert_y`, `gamepad_aim_assist
assist_off|assist_light|assist_full`, `gamepad_gyro off|gyro_aiming|gyro_always`, `gamepad_gyro_sens`, `gamepad_vibration`,
`gamepad_trigger_effects`, `gamepad_light`, `gamepad_glyphs glyphs_auto|glyphs_xbox|glyphs_playstation|glyphs_nintendo`.
`dar_pad` plays a gamepad that is not there, for a check without one: `dar_pad connect xbox`, `dar_pad a 1`, `dar_pad a 0`,
`dar_pad leftx 0.5`, `dar_pad disconnect`. `dar_key f11 1` and `dar_key f11 0` hold a key of the keyboard and let it go.

## Lessons and notices

**A lesson** is a card with a button and a few words that comes at the moment it is of use, once in a playthrough. It
stays for five seconds at the least and goes when the player has done it or its time is over; one that a window has
covered before that comes again. The lessons lie in `ui_lessons.xml`, whose head tells every attribute; a module adds its own in
`ui_lessons_<name>.xml`, where a row of the same id replaces the game's. What calls for a lesson and what ends it is a fact
of the engine or a function of a script. What was shown is kept in the save: a new game shows all of them again.

| | What it does |
|---|---|
| `ui_lessons.show(id)` | shows the lesson at the next calm moment, also one that was shown; false: there is none, or the player has done it |
| `ui_lessons.learn(id)`, `ui_lessons.is_learnt(id)` | ends it for this playthrough; whether it is over |
| console `ui_lessons 0\|1` | whether lessons come at all |

**A notice** is a node of `ui_custom_msgs.xml` that `AddCustomStatic` puts over the world. With `notice="1"` its pieces lie
about its words: `shade` and `back` behind them, `sign` before them, `large` is the font of large captions. With
`caption="1"` it is what somebody says: the last line stands in its place, the one before it above.

| | What it does |
|---|---|
| `ui_notices.answer(name)` | shows the node `answer_<name>`, a sign for a second and a half in place of the answer before it; false: there is no such node |
| `ui_notices.color(name)` | a colour of `ui_theme.xml` |
| `dead_air_x64_notices.set_sign(string_id, name)` | from now on `SetHudMsg` with these words shows the answer in place of them |
| console `ui_captions_large 0\|1\|2`, `ui_captions_back 0\|1` | larger captions, by the nodes `<large>` and `<huge>`; a dark strip under them |

## A vehicle's trunk

A vehicle (class `SCRPTCAR`) holds items as a person does: `npc:transfer_item(item, car)` puts one in,
`car:transfer_item(item, npc)` takes it out. The trunk takes what fits under the `inv_max_weight` of the vehicle's
section (kilograms; without the key, `max_weight` of `[inventory]`) and gives the rest back.

## Inventory hotkeys

The inventory, the trade, the search of a body or a box and the upgrade window each have their own
hotkeys, and the panel that lists them (the keyboard button at the right end of the player's
toolbar, or H) shows those of the window it is in. What moving an item means follows the window, the
way a double click does: in a trade the table and back, in a search the player's rucksack and back,
in the inventory on and off. The defaults:

| Keys | Inventory | Trade | Search |
| --- | --- | --- | --- |
| Alt + hover | | the whole stack across | the whole stack across |
| Alt + LMB | equip / back to the rucksack | | |
| Ctrl + LMB | | one item across | one item across |
| Ctrl + RMB | split an ammo box or a numbered stack | half a stack across; an ammo box in two | half a stack, or half a box's rounds, across |
| Alt + RMB | drop the whole stack | | |
| MMB, C + LMB | pick for a comparison | the same | the same |
| V / Backspace | compare / clear the picks | the same | the same |
| T, the right stick pressed | sort the side the player is on | the same | the same |
| Ctrl (held) | the hint of the item as new | the same | the same |
| H | the panel | the same | the same |

Shift is left alone: it is most players' sprint key, which already takes everything in a search and
makes the deal in a trade. A hover hotkey acts again only once the cursor has moved, so a grid
closing up under a still cursor does not carry off the next stack. Nor does it take what is worn: the way from
one grid to the other crosses the slots, the belt and the quick slots, which only a click moves. The panel also lists what the game
does without a hotkey (the double click, the drag, the context menu, the drop key, the sprint key) by
the keys the player has bound.

The hotkeys are data: `configs\ui\inventory_hotkeys.xml`, then every `inventory_hotkeys_<name>.xml`
a mod ships, in name order. A `<hotkey>` with the id of one read before changes what it sets;
`remove="1"` takes it out:

```xml
<w>
	<!-- Ctrl + the wheel moves one item across in a trade and a search -->
	<hotkey id="wheel_one" keys="ctrl" trigger="wheel_down" action="move_one" windows="trade,loot"
		caption="st_my_wheel_one"/>
	<!-- a script of the mod's own on Alt + MMB, everywhere -->
	<hotkey id="my_mark" keys="alt" trigger="mmb" action="script:my_mod.on_mark" windows="all" caption="st_my_mark"/>
	<!-- no splitting with Ctrl + RMB -->
	<hotkey id="split" remove="1"/>
</w>
```

`keys` is `alt`, `ctrl`, `shift` and at most one other key held with them (`C`, `kC`, `F1`, `kBACK`),
joined with `+`; `trigger` is `hover`, `lmb`, `rmb`, `mmb`, `wheel_up`, `wheel_down`, `key:<key>`,
`hold` (while held: a view) or `none` (a row that only tells, with `label` - string ids and
`action:<game action>`, joined with `|`). The actions of an item are `move`, `move_one`, `split`,
`use`, `drop`, `drop_stack` and `pick`; of the window `toggle_panel`, `compare`, `clear_picks`; of a
hold `pristine`; `script:<module>.<function>` is called with the item's game object (nil for a key
with nothing under the cursor) and the window's name (`inventory`, `trade`, `loot`, `upgrade`).
`windows` is a comma list of those four or `all`; `caption` is a string id, `caption_<window>` says it
for one window; `order` places the row (the defaults are 10, 20, 30...). One that asks for a held key
wins over one with the same modifiers that does not.

The panel's place, size and looks are the `hotkeys_panel` node of the actor menu layout (row height,
the width of the keys column, the key caps' look and fonts); a layout without it gets
`actor_menu_hotkeys.xml`. The buttons at the right end of the toolbar are `<action>` nodes of
`actor_menu_tools.xml` (`action`, `glyph`, `hint`, `panes`): a mod adds one with an XMS patch of that
file, and its action is any of the above.

## Comparing items

Items are picked with the middle button or C + click (a frame over the icon; everything of another
kind dims) and compared with the scales button of the toolbar or V; Backspace clears the picks, and a
window change too. Only items of one kind are compared: firearms, knives, suits, helmets, rucksacks,
artefacts, ammunition, grenades, weapon addons, devices, food, medicine, everything else. The window
has a column per item (up to `max_items`, 8), the best one lit, with its score as a ruler, and a row per
parameter with a scale in each column, the best of the row green; the row under the cursor or the focus of a
gamepad tells its numbers. A parameter that weighs nothing for the purpose or is the same for every item is left
out; the rows stand in the order of their weight, and what does not fit scrolls. Two profiles weigh the
same rows differently: the item to keep and the item to sell (two tabs, Q/E or LB/RB).

The score is not a count of won rows. Every row puts each item against the best of the row on the
scale of the row's biggest value (a ratio for positive values, sound for signed ones such as an
artefact's radiation), 0..1; the score is the weighted mean, 0..100. The weights (0..5) follow what
players of shooters and survival games say they choose by: for a gun the damage, then accuracy,
reliability and recoil, then the rate of fire; for armour the bullet protection, then the carry bonus
and the artefact slots; for an artefact its radiation; for selling the price and the price per
kilogram. A weapon's faults weigh by part and state: `penalty = part * state`, the parts' importance
in `[item_compare_parts]`, the states (fouled, worn, broken) in `[item_compare_fault_states]`, every
fault id of `st_condition_type_<id>` mapped in `[item_compare_faults]`.

All of it is `configs\dead_air_x64_item_compare.ltx`; a mod ships `configs\item_compare_<name>.ltx`
with the same sections, read after it in name order (a line replaces the line of that name,
`= remove` takes the row out):

```ini
[item_compare_firearm]
damage    = 6, 1                 ; more weight to the damage to keep, as before to sell
mag_size  = remove
heat      = 3, 0 | key:my_heat_capacity | high | st_my_heat | num
quirk     = 2, 0 | script:my_mod.quirk_score | high | st_my_quirk | pct
```

A row is `<weight to keep>, <weight to sell> [| <source> | <better: high or low> | <caption> |
<format> | <scale>]`; `rows=` orders a kind's rows. The sources the engine reads from the item itself
(its upgrades and condition in) are listed at the top of the file; `key:<line>` reads a number of the
item's section, `script:<module>.<function>` gets the item's game object and returns a number. The
window's place and looks are the `compare_window` node of the actor menu layout (one with a `board` in
it), or `actor_menu_compare.xml`.

**The card of an item** (`actor_menu_item.xml`): its name, weight and price, a scale for each value with the
difference from what is worn, the rounds it fires and its magazine, what it does in numbers, its upgrades and its
description. A part whose node a layout does not have is not shown, so a layout of Dead Air's nodes
works as it did. The parts are `wpn_params`, `outfit_info`, `condition_params`, `af_params`,
`booster_params`, `upgrade_info:properties` and `story`; a child of the first five is one row, named
after the value. The row `filters` of `booster_params` tells how long the filters of a helmet with `use_filters = true`
last yet, as its script set it (`set_filters_elapsed`). The condition is a scale and a number: the node `cap_condition2`
of `wpn_params`, `outfit_info` and `condition_params`, which takes the right end of the row. With `columns` in a block of scales and `flow="1"` in a block of numbers the rows flow and stretch with
the card; without them each stands where its node puts it. The headings of a description that has lists (`SOME
CAPITALS:` and lines after it) become signs: the strings `st_item_heads_*` say which heading has which.

**The item as new**: while Ctrl is held over an item that wears, its card shows it at full condition,
without faults or fouling, against what it is now. The weapon, the suit or the artefact is not changed: its condition and faults are
set aside for the one read of the hint (`CInventoryItem::BeginPristineView`/`EndPristineView`, a
weapon's override takes the fault mask and the fouling too).

Scripts: `ActorMenu.get_actor_menu()` has `run_hotkey_action(name)` (an action above, on the item
under the cursor), `pick_item(obj)` (in or out of the comparison; false for another kind or a full
one), `picked_count()`, `clear_picks()`, `open_comparison()` and `show_hotkeys(bool)`.

## The carcass of a mutant

`ui_mutant_loot.script` is one script for both script layers: the loot table and everything the game keeps about a carcass
are as before (`itms_manager.loot_mutant` rolls the parts once, `loot` and `se_loot` keep them, `looted` marks an emptied
carcass, every cut wears the knife and closes the window). A carcass that an older save left without either store comes up
empty instead of rolling again (`loot_generated`). A scene that wraps `ui_mutant_loot.loot_ui` still does;
`ui_mutant_loot.open_by_id(id)` opens the window straight away (`dar_ui_open mutant`).

The player opens a carcass once: the skinning scene (`enhanced_animations.skin(obj, done)`) plays before its first window, and
the next ones come up at once (`ui_mutant_loot.is_opened(obj)`: its parts have been rolled). Every cut is the same scene, and the
parts are his at its end. Whatever he does meanwhile - a step, a shot, another weapon, a medkit, Escape - ends the scene: a
carcass half opened stays closed, parts half cut stay on it, and the knife is not worn. The camera, the blood and the actions
that end it are `[engine_skinning]` of `configs\engine\skinning.ltx`.

The parts lie as pictures in cells, in one row, in two or in a list that scrolls, whichever number there is
(`loot:cell` of `ui_mutant_loot.xml`), beside the picture of the beast. A click marks a part or takes the mark off; Take cuts
every marked part whole, or the one under the cursor when none is marked, as a double click does. The sprint key takes every
part at once, as it does in a search. A layout of a mod without `loot:cell` gets the rows of words it was made for.

## What scripts have for the windows

Beside the classes the game always had. Everything is drawn again only when what it shows changes, so setting the same value
every frame costs a comparison.

| Name | What it does |
|---|---|
| `CScriptXmlInit:InitThingCell(path, parent)` | a `CUIThingCell`: a thing with its picture, wear, number and gain by the nodes `picture`, `wear`, `count`, `gain`; `ShowObject(id)`, `ShowSection(section)` (false: there is no such thing), `Clear()`, `SetCount(n)`, `SetGain(percent)`, `SetDim(bool)` |
| `CScriptXmlInit:InitItemIcon(path, parent)`, `:ShowItem(icon, section)` | the picture of a thing as the inventory shows it, with its layers and at the largest size that fits; false when the thing has none |
| `CScriptXmlInit:InitHintStrip(path, window[, form])` | the strip of buttons at the bottom of a script's window, by the node of its own layout; `form` is the window the node stands in when that is not the dialog itself |
| `CScriptXmlInit:InitSaveRow(path, parent)` | a `CUISaveRow`, a save in a list by the nodes `shot`, `name`, `level`, `date`, `mark`: `SetSave(name)`, `Damaged()`, `SetMarked(bool)`; it reads the file when it is seen |
| `CScriptXmlInit:InitSaveShot(path, parent)` | a `CUISaveShot`, the picture of a save: `SetSave(name)`; `SetFrame()` shows the frame the game stands at |
| `CUIScriptWnd:SetPadHint(action, words)` | the words of a button the window takes by itself; `""` takes them away. With `key_bindings.kUI_BACK` they are those of the way back: a window whose own button carries the sign says `""` |
| `CUIScriptWnd:AddInput(action, with, key, words, function, object)` | a row of the gamepad and of the keyboard: `action` is a button (`key_bindings.kUI_...`, or -1), `with` the other one of a pair or -1, `key` a `DIK_keys` or 0, `words` the string id shown in the strip. The function is called as `function(object, way)`, `way` -1 or 1 of a pair and 0 of one alone. `RemoveInput(action)` takes it back |
| `CUIScriptWnd:SetPadEntry(control)`, `:SetPadPages(list)` | what the gamepad begins with; the list its triggers turn page by page |
| `CUIScriptWnd:SetPadParts(chooser, shown)` | a window of two parts: a choice in the first goes into the second, B or Esc comes back |
| `CUIMMShniaga:EnableLine(name, bool)` | a line of the menu with nothing to do now is dim and is passed by |
| `CUIComboBox:IsOpen()` | whether its list is open over the window |
| `CConsole:get_default(command)` | the value a command has in a new `user.ltx` |
| `CConsole:execute("snd_volume_eff 0.2")`, `"snd_volume_music ..."` in a running game | the volume is turned down for a time: `user.ltx` and the options keep the player's own, which is heard again once the script gives back the number `get_float` told it, and at the latest with the end of the level. In the menu the command sets the player's own |
| `CConsole:execute_in_scene(command)`, `:get_float_in_scene(command)` | the same of a blackout: it lasts beside what other scripts do with the volume meanwhile, and the number told is always the player's |
| `console_tokens(command)` | the values of a command that is a choice, in its order: a list of `{ id, name }` |
| `level.set_scene_hud_fov(number)` | the field of view of the hands while a scene lasts; 0 gives back the player's `hud_fov`, which stays as it is |
| `FS:file_checksum(path, name, from)` | the checksum of a text file from the first place of `from` on, without its spaces and lines; 0 when there is no such file or place |

`OnKeyboard` of a `CUIScriptWnd` gets the buttons of the gamepad as well, `DIK_keys.GAMEPAD_...`, and says `true` only of what
it took: the interface does nothing more with that button. A script that answers `true` to everything, as those of the game
do, is known by it, and the gamepad walks its window all the same.

An answer of `[mm_options]` of `axr_options.ltx` always stands in the file: the `default` of its row is put there as soon as
the scripts run, and so are the lines of `[engine_option_defaults]` (`configs\engine\option_defaults.ltx`) for an answer without
such a row. A script that reads one needs no default of its own. The `new_game_*` keys of `[character_creation]` are the order of a
new game and nothing else: what a loaded game was started with is in its save, and a load empties those that a start which
never came up has left.

The scripts of the menus have places for a mod: `ui_mm_faction_select.modes` and `.options` are the two columns of the new
game's switches (`{ field, node }`), and `ui_load_dialog.ask_beside(form, box, template)` puts a question beside the list it is
about instead of over it.

## The radiation sign of the actor menu

Dead Air tells the player his dose only when he measures it, so the radiation sign of the inventory's
state panel is the dose measured last, never the live one: hidden before any measurement, green,
yellow or red by the measured dose after it, its hint the dose in mSv, in the sign's colour, and the
game time it was taken (`st_da_measured_dose_hint` takes the colour's opening tag, the dose, the
closing tag and the time: `%s%d mSv%s (%s)`).
`dead_air_x64_dosimeter.script` takes the measurement where the dosimeter shows it (`st_rad_level`)
and hands it to the engine, which keeps it; a save takes it from there, whoever reported it. A mod with a way of its own to measure reports it with
`ActorMenu.set_measured_radiation(radiation, when)` (the actor's radiation then, 0..1, and the time
as text; below zero clears it); `ActorMenu.get_measured_radiation()` and
`ActorMenu.get_measured_radiation_time()` read it. The hints of the panel
are short game descriptions (`st_da_state_*`, `st_da_measured_dose_hint`). The health and satiety
bars change by whole sticks and only once the value has moved most of a stick, so the last stick no
longer blinks at full health under a little radiation.

## The pages of the PDA

The pages of the tasks, the ranks, the relations, the contacts, the encyclopaedia and the journal are drawn by the engine.
Their layouts (`pda_tasks`, `pda_ranking`, `pda_relations`, `pda_contacts`, `pda_encyclopedia`, `pda_logs`) are written by
`tools\ui\pda_layout.py` and `tools\ui\pda_pages_layout.py`; the XML is what a mod edits.

- Every list takes any number of rows, factions, companions and articles: only the rows in sight are windows. A list has
  `columns`, `gap`, `row_height`, `margin`, `bar_width` and the looks `<track shape=""/>` and `<thumb shape=""/>`; a row is a
  node of its own (`logs_item`, `contact_item`, `tab:row`), and a node it leaves out is a part that is not shown.
- Under a task of the list stand its steps with a title that are not hidden (`second_task_wnd:step_item`): done, failed,
  in progress, ahead.
- The relations, the contacts and the encyclopaedia lie in the windows of the scripts `ui_pda_relations_tab`,
  `ui_pda_contacts_tab` and `ui_pda_encyclopedia_tab`, which make them by `CScriptXmlInit():InitPdaPage(name, parent)`. What
  only scripts know - who follows the player, who is heard, which articles are open - the engine asks of the functions of
  these files; a script that replaces one keeps its functions.
- `configs\plugins\encyclopedia_pictures.ltx` gives an article its pictures (`[pictures]`, up to as many as
  `pda_encyclopedia.xml` has places) and the item it was read from (`[finds]`).

## The game's own windows over the menus

The update (`ui_update.xml`), the new major version (`ui_update_major.xml`), the bug report
(`ui_bug_report.xml`), the content repair (`ui_content.xml`) and the question about a crash are drawn
in the same steel as the others, by names of their own in the theme: the `$sys_*` colours
(`sys_text`, `sys_muted`, `sys_dim`, `sys_dark`, `sys_accent`, `sys_good`, `sys_warn`, `sys_bad`) and
`sys_*` looks (`sys_shade`, `sys_shadow`, `sys_panel`, `sys_rule`, `sys_inset`, `sys_button`,
`sys_button_primary`, `sys_field`, `sys_check`, `sys_check_mark`, `sys_bar_track`, `sys_bar_fill`, `sys_bar_tall`), the
lists with the scroll profile `sys` (`scroll_bar_sys.xml`). The layouts, 4:3 and `_16` for 16:9, are
written by `tools\ui\system_windows_layout.py`; the plates, shades and separators of a window are
`auto_static` nodes under its `main` node, drawn under everything else.

**A message box from a file of its own**: `CUIMessageBox` looks a template up in `message_box.xml`
and, where that file lacks it, in `<template>.xml`. The crash question uses `message_box_sys_yes_no`,
the report's result `message_box_sys_ok` and the options `message_box_options_*` this way, so a mod may
replace `message_box.xml` whole; where neither is there, the window falls back to
`message_box_yes_no` and `message_box_ok`. A mod adds a box template the same way.
`message_box.xml` itself holds every template of the original file. Two attributes of a template are new:
`refuse_first="1"` - the gamepad and the keyboard begin at the answer that changes nothing - and
`grows="1"` - a text longer than its place makes the box higher.

Before the first game the main menu asks for the few settings that cannot wait (`ui_first_choices.xml`, `CUIFirstChoicesWnd`):
`choice_0`, `choice_1` and so on are checks with an `options_item` of the group `first_choices`, and one works as soon as it is
clicked. `colors` is the list of the sets of `[color_presets]`, those of modules included. `ui_first_choices` of the console keeps the edition the player has seen, so the window comes again only when there is
something new to choose.

The windows' strings are in `text\rus` and `text\eng` (`dead_air_x64.xml`). For working on them,
`dar_ui_dialog` opens each; the update and the content repair come over a made-up state instead of
the services', and their buttons only close them:

| Command | What it opens |
| --- | --- |
| `dar_ui_dialog update available\|downloading\|ready\|failed` | the update in that state |
| `dar_ui_dialog update_major` | the new major version |
| `dar_ui_dialog first_choices` | what is asked before the first game |
| `dar_ui_dialog mods` | the window of the mods |
| `dar_ui_dialog bug_report` | the bug report |
| `dar_ui_dialog content [repairing]` | the content repair: the problems, or a repair under way |
| `dar_ui_dialog crash_prompt` | the question about the last crash |
| `dar_ui_dialog loading [<per cent>]` | the loading screen: its bar walking 0..100 % every 8 s, or standing at the given per cent |

## Backgrounds: video, GIF, shaders and render targets; the loading screen

The menus, the pause menu and the loading screen look as in Dead Air; what follows is what a mod can put
into them.

**A texture that moves.** Any texture name the game draws - a menu's background, the loading screen, a
static in any window, even a surface of the world - may stand for one of these files of `textures\`:

| File | What it is |
| --- | --- |
| `<name>.ogm` | a Theora video, as before (the main menu's own `ui\ui_static_mm_back_00.ogm`) |
| `<name>.gif` | an animated GIF: its own delays, its transparency, endless loop |
| `<name>.mp4`, `.webm`, `.wmv` | a video through Windows' Media Foundation: H.264 MP4 plays everywhere, WebM (VP9) where Windows has its web media extensions; endless loop; silent in the menus and the world, with its sound on the loading screen |
| `<name>.seq` | a sequence of textures at a fixed rate, as before |
| `<name>.dds` | a picture |

The first of them that exists is taken, in this order, except that a loose file - a mod's, in `gamedata` or
in an XMS module - wins over one in an archive: a mod that ships `textures\ui\ui_static_mm_back_00.mp4`
plays its video in place of the game's `.ogm`, and a loose `.dds` of the same name stops it.
`dar_ui_media <texture>` says in the console which file a name stands for. A video decodes on a thread of
its own a few frames ahead and waits while nobody draws it; a GIF keeps up to 96 MB of composed frames and
composes a larger one as it plays. An `.ogm` comes to the screen through the `hud\movie` shader that turns
its YUV into colour, so it takes no shader of a mod's; a GIF or a video does. A video that Windows cannot
play (no codec, an N edition without the Media Feature Pack) is said in the log, and the name falls back to
its `.dds`; so is a film or a GIF that is damaged or larger than 16384 texels along a side. A picture of a
`.seq` lasts a millisecond at least and a second at most.

**A shader of a mod's.** `<texture shader="my_effect">` on any static draws it with `shaders\r3\my_effect.s`
(and its `.ps`), as everywhere in the game; the `.s` may bind more textures, render targets among them
(`shader:dx10texture("s_frame", "$user$game_frame")`). The engine gives the interface's shaders these
constants, each to any shader that declares it:

| Constant | What it holds |
| --- | --- |
| `xms_ui_time` | seconds of a clock that never pauses (wrapped each hour), seconds since the menu or the loading screen opened, seconds of the frame |
| `xms_ui_rect` | the static being drawn, screen pixels: left, top, right, bottom |
| `xms_ui_uv` | the part of its texture it shows: u0, v0, u1, v1; of a shader that samples no texture, 0, 0, 1, 1 (and so is `I.Tex0`) |
| `xms_ui_cursor` | the cursor in pixels, then over the screen 0..1 |
| `xms_ui_progress` | the loading's progress 0..1, eased, then as it is |
| `xms_ui_letters` | the size of the letters in pixels, for the shader of `loading_level` |
| `screen_res` | the screen: width, height, 1 / width, 1 / height |

On the loading screen a shader keeps moving while the level loads (see below). The loading screen's bar
in the form of a ring that fills with the loading, in place of the line:

```hlsl
// shaders\r3\my_ring.ps
#include "common.h"
uniform float4 xms_ui_rect;
uniform float4 xms_ui_progress;

float4 main(v2p_TL I) : SV_Target
{
	float2 size = xms_ui_rect.zw - xms_ui_rect.xy;
	float2 p = (I.HPos.xy - xms_ui_rect.xy - size * 0.5) / (min(size.x, size.y) * 0.5);
	float ring = smoothstep(0.08, 0.0, abs(length(p) - 0.8) - 0.06);
	float done = frac(atan2(p.x, -p.y) / 6.2831853) < xms_ui_progress.x ? 1.0 : 0.2;
	return float4(I.Color.rgb, I.Color.a * ring * done);
}
```

```lua
-- shaders\r3\my_ring.s
function normal(shader, t_base, t_second, t_detail)
	shader:begin("stub_notransform_t", "my_ring")
		: fog(false)
		: zb(false, false)
		: blend(true, blend.srcalpha, blend.invsrcalpha)
end
```

```xml
<loading_progress x="944" y="688" width="48" height="48" stretch="1" horz="1" min="0" max="100" pos="0" under_background="0">
	<progress whole="1"><texture shader="my_ring">ui\ui_common</texture></progress>
</loading_progress>
```

`whole="1"` draws the bar's fill whole, stretched over the bar and uncut: its shader shows the progress itself. Without it
the fill is cut along the bar as always.

**The game under the pause menu.** As the menu opens over a level, the game draws one more frame without
it and keeps it whole as the render target `$user$game_frame`: a mod's background shader can blur it, tint it
or frame it. Nothing of the game draws it. `in_game="1"` on a static of any layout shows its texture (or its
skin) only over a loaded level - the pause menu -, `in_game="0"` only without one; the static and its children
stay either way. A pause menu over the blurred game, in a mod's `ui_mm_main_16.xml`:

```xml
<auto_static x="0" y="0" width="1024" height="768" stretch="1" in_game="1">
	<texture shader="my_blur">$user$game_frame</texture>
</auto_static>
```

with `my_blur.ps` sampling `s_base` at `I.HPos.xy * screen_res.zw` with a blur of its choice. The target has six mips,
each half of the one above it, for a wide blur of few samples. An XMS module needs no layout and no shader for this:
`game_frame = true` on its screen (*Screens and music* below), whose frame is taken without the game's interface.

**The loading screen** is `ui_mm_loading_screen.xml` and `ui_mm_loading_screen_16.xml`, the bar a thin line
low on the screen without the black frame. Every node but `background` is optional: `loading_progress`,
`loading_progress_percent`, `loading_stage`, `loading_header`, `loading_tip_number`, `loading_tip`, `loading_logo`,
`loading_level`. The background can be a video (with its sound) or a GIF.

`loading_level` shows the name of the level that loads: the string whose id is the level's, nothing where the
language has none. The layouts of the game do not have it; a mod adds it with a layout of its own or an XML patch:

```xml
<loading_level x="51" y="640" width="512" height="64">
	<text align="l" vert_align="b" r="204" g="201" b="194" font="letterica25" face="my_face" size="50" shader="my_letters"/>
</loading_level>
```

`face` is a font file of `gamedata\fonts` and `size` its em in units of the 768 lines of the interface; a name wider
than the node is drawn smaller to fit. `shader` draws the text instead of the plain letters: its `.s` reads the text
as a picture from `s_base` (colour multiplied by coverage), and `xms_ui_letters.x` is the size of the letters in
pixels. Where the game draws the loading screen itself (exclusive full screen, `loading_screen_async 0`) the letters
are plain. A screen's `hide = stage` hides the name together with the stage.

**The bar is the screen's one progress, and a mod replaces it.** `loading_progress` gives it all: its place and
size, its direction (`horz`, `mode`), its form - a texture, a shape, or a shader of the mod's own over the whole
bar (`<progress whole="1">`, the ring above) - and whether it lies under the background (`under_background="1"`,
and where the layout does not say) or over it. A mod's own `ui_mm_loading_screen*.xml` replaces the whole screen with it, a
layout made for the original game included; an XMS module's XML patch of `loading_progress` replaces only the bar
and leaves the rest of the screen as it is.

**The loading screen never stops.** It is shown the way the movie player of a modern engine shows one: a
thread of its own, with a device and a window of its own laid over the game's window, draws it at the display's
pace whatever the game does meanwhile - the level's long steps, the scripts, the device reset at the end. The game
lays the screen out as always and draws what does not move into pictures, once and again whenever a text changes;
the thread draws those pictures and everything that moves itself:

| On the screen | Drawn by the thread as |
| --- | --- |
| a static's texture, a skin, a text | the game's picture of it, pixel for pixel |
| a video (`.mp4`, `.webm`, `.wmv`) | the same file, decoded by a thread of its own; its sound goes through the engine's mixer like the music - on the player's device, at his volume of the music - and fades out as the screen goes, and the picture goes by it |
| a GIF, a Theora video (`.ogm`) | the same file, decoded by the thread |
| a static with `shader="..."` | the mod's own shader: the `.s` file names the pixel shader, its blend and further textures (`.dds`), and the `.ps` is compiled with the game's include files; it gets `s_base` (the static's texture, its video or GIF too) and the constants above (`xms_ui_time`, `xms_ui_rect`, `xms_ui_uv`, `xms_ui_progress`, `screen_res`, `timers`) |
| the bar's fill, the per cent | the fill cut and tinted by the progress the way the bar does it (a whole fill: as a static of its own above), the per cent as the game draws each value |

What a `.s` does beyond that - a render target, a script of its own - is not available to the thread; such a
static is drawn as the game's picture of it. As the precache ends, the thread hands the screen back to the game's
own frames (and to the key the game may wait for). In exclusive fullscreen, where no window can lie over the
game's, and with `loading_screen_async 0`, the game draws the screen itself between the steps of the loading and
while it waits for the ones that run beside them (ENGINE_ARCHITECTURE.md, "Loading a level"). The log tells how it went: `[loading] its own thread drew N frame(s), the first F ms after it was
asked for; the longest wait between two M ms`. When the options apply as the menu closes, the screen comes up
first and the renderer is reset under it. `loading_screen_capture <frames>` makes the thread save its own frames, four a second, into
`screenshots\loading_<time>\` - the game's `r__capture` sees only the game's window.

## Screens and music

A module can bring loading and menu screens and the music that goes with them, without touching a file of the game or
of another module. All of it is in `mod.ltx`.

A menu screen is the one picture of the whole menu: every window of it - the options, a new game, loading and saving,
the debug menu - stands on the module's screen instead of the game's own pictures (`ui\ui_static_mm_back_<n>`,
`ui\ui_background_new`). Every window over the main menu, the Mods window among them, darkens the screen with the theme's
`sys_shade` (`ui_theme.xml`) where its own picture was and blurs the level under it lightly (Vulkan).

```ini
[screens]
loading_screens   = only   ; mix (the default): among the other modules'; only: this module's alone
loading_music     = mix
menu_screens      = mix    ; the main menu, before a game
menu_music        = only
pause_screens     = mix    ; the menu over a loaded level; a module that writes no pause_* key gives the
pause_music       = mix    ; pause menu what its menu_* keys say
loading_music_end = next   ; loop (the default): a track starts again; next: another one of the list
menu_music_end    = loop
pause_music_end   = loop

[screen.night_camp]
show    = loading          ; loading, menu (the main menu), pause (the menu over a loaded level); all three when
                           ; left out
levels  = l01_escape       ; only while this level loads or runs; empty = everywhere
modes   = my_mode          ; only in these game modes; empty = every game. The main menu belongs to no game
weight  = 2                ; how often, against the others of its pool
important = true           ; the module cares that it is seen; false (the default): it is drawn at random among
                           ; the screens that do not
dates   = 12-20..01-14     ; only on these days, by the player's clock: MM-DD..MM-DD ranges and MM-DD days, a
                           ; comma between them; a range may cross the new year. Empty = every day
music   = rain, wind       ; any (the default): the surface's music; none: silence; video: the video's own sound
                           ; (the loading screen only); otherwise the tracks that play with this screen
playlists = road_songs     ; playlists of this module that play with this screen, beside its tracks, each in its
                           ; own order
hide    = tip, stage       ; what of the loading screen's interface it leaves out: bar, percent, stage, tip

layer   = art\night.mp4    ; a new layer, drawn over the ones before; any number of them
fit     = cover            ; cover (the default): fills its place, cut to it; contain: whole; stretch
opacity = 1

layer   = art\my_fog.s     ; a shader
opacity = 0.6
rect    = 0 0 100 100      ; its place, per cent of the screen: x y width height
texture = art\noise.dds    ; what the shader gets as s_base

layer   = art\title.html

[screen.winter_camp]
show    = menu             ; a screen with a world is the main menu's alone
world   = my_winter_camp   ; a level the main menu stands on: drawn under the layers, alive (fire, motions,
                           ; sounds, weather), with no game in it. Vulkan only; elsewhere the screen is not drawn
camera  = by_the_fire      ; a [camera:<name>] of the level's overlay.things; empty: its first one
time    = 23:40            ; where the level's clock starts; empty: the computer's clock
clock   = run              ; run (the default): the time of day goes on from `time`; stop: it stands there
clock_speed = 1            ; seconds of the level's clock per real second while it runs (0.01 to 1000)
date    = 01-10            ; the level's date - its season, snow, ice and moon: player (the default: the season the
                           ; game's options choose), computer (the computer's calendar, whatever they choose) or a
                           ; day of the year, MM-DD
days    = stop             ; with a day MM-DD and a running clock: run lets the date go on at midnight; stop holds it
weather = my_winter_night, my_snowfall  ; one weather of the game, or several the level goes through; empty: the
                           ; one the game runs
weather_hours = 3          ; hours of the level's clock each weather of a list lasts, blended into the next
weather_order = list       ; list (the default): in the order written; shuffle: in a new order each pass
weather_engine = atmosfear  ; who drives the weather: player (the default: the game's options), atmosfear (its
                           ; own graphs and drifts of the season) or climate

[screen.stopped]
show    = pause            ; a screen on the game's frame is the pause menu's alone
game_frame = true          ; the screen stands on the game as the player left it: one still frame, without the
                           ; game's interface, under the layers. No layer is needed
game_frame_blur = 0.6      ; how strongly it is blurred, 0 (as it is) to 1 (the default)

[track.rain]
file   = music\rain.ogg
play   = loading, menu     ; the surfaces whose shuffle it joins: loading, menu, radio; leave out to play only
                           ; where a screen or a playlist names it
weight = 1
volume = 0.8

[track.night_road]
sound  = music\my_mod\night_road  ; a sound name instead of a file: see below
play   = menu, radio

[playlist.road_songs]
title  = st_my_mod_road_songs     ; text or a string table id, as [module] name
tracks = night_road, rain         ; tracks of this module
order  = list                     ; shuffle (the default): every track once before any plays again, in a new
                                  ; order each pass; list: in this order, round and round
play   = menu, radio              ; where it plays: loading, menu, pause, radio (a station the player picks);
                                  ; none: only where a screen names it. Left out: a station of the radio alone

[radio]
music  = mix                      ; only: this module's radio tracks are the radios' whole common music
```

A track's music is a file of the module (`file`) or a sound (`sound`): a name under `sounds` without the
extension, exactly what a script would play - a sound the module ships (`gamedata\sounds\<name>.ogg`, with its
`.sndasset` description beside it) or any sound of the game. With both keys `sound` wins, and the log says so. A
`file` is mounted under a name of its own (`xms_screens\<module>\<track>` for the menus and the loading screen,
`xms_radio\<module>\<track>` for the radio, a dot of the module id written as `_`); a `sound` is played under its
own name everywhere, and nothing is mounted for it. Whether a track is copyrighted is its sound's to say, in the
sound's description (see *Streamer mode* below): a track has no such key, and `copyrighted` or `streamer` written on
one does nothing but a line in the log. A `file` track has no description and is never copyrighted.

**The radio.** A track with `radio` in its `play` joins the common music the radios of the world shuffle among the
game's own; a playlist whose `play` names the radio (or says nothing) is a station of its own, a named list of the
module's tracks (a track it names that the
module does not have is left out with a line), and every track a playlist names is the radio's whatever its `play`
says. `[radio] music = only` makes this module's radio tracks the whole common music, as the screens' keys do (the
last module of the load order that says so); `mix`, the default, adds them. What the world's radios do with it is
the game's scripts' (`scripts\xms_radio.script`, `docs\dead-air\RADIO.md`); they read it through one call:

```lua
xms.radio() --> {
  only = "<module id>",          -- nil unless a module holds the radio's music with [radio] music = only
  tracks = {                     -- the tracks whose play says radio, in load order
    { module = "my_mod", id = "night_road", sound = "music\\my_mod\\night_road",
      copyrighted = true, streamer = "music\\my_mod\\night_road_free", volume = 1, weight = 1 },
    ...
  },
  playlists = {
    { module = "my_mod", id = "road_songs", title = "st_my_mod_road_songs", order = "list",
      tracks = { "music\\my_mod\\night_road", "xms_radio\\my_mod\\rain" } },
  },
}
```

`sound` is the name to play (a `sound` track's own name, a `file` track's mount); `copyrighted` and `streamer`
are what the streamer mode's one lookup answers for that name (`streamer` nil for none). Feature-test with
`xms.sound_api`.

Paths are inside the module, in any folder. A layer is told by its file:

| File | What it draws |
| --- | --- |
| `.dds`, `.seq`, `.gif`, `.ogm`, `.mp4`, `.webm`, `.wmv` | a picture, a sequence, a GIF or a video (see *A texture that moves* above) |
| `.s` (and the `.ps` of the same name beside it) | a shader, with the constants of *A shader of a mod's* above; give it a name of its own, the shaders of all modules share one list |
| `.html`, `.htm` | a page drawn once into a picture, its transparency kept: HTML and CSS without scripts, nothing from the network; pictures and style sheets next to the page or below it, 64 style sheets at most with the imported ones. `title.<language>.html` beside `title.html` (`title.eng.html`) is the page of the players of that language. A CSS pixel is a pixel of a 1080-line screen |

**Who gives way.** Screens and music are decided apart, per surface: the loading screen, the main menu and the pause
menu each have their own. A screen is taken from the first of these pools that holds one:

1. `only`: the last module of the load order that says so and has something to show here - its screens alone. A
   screen limited to one level leaves the others to the rest. A claim is a module's word that its screens matter.
2. The screens that say `important = true`, of every module.
3. Every other screen of a module, drawn at random by their weights: a screen that is not important takes its turn
   with the others, the game's own seasonal screens among them.
4. The game's own screen. A classic mod that replaced the game's menu or loading screen in `gamedata` (its layouts,
   its textures) is this screen: any module's screen comes before it, important or not.

A screen with `dates` is seasonal: on other days it is not in any pool, and the player's option Seasonal Screens
(Options, Game, Interface; `xms_seasonal_screens 0`) leaves every seasonal screen out. `dates` none of whose days
reads is no day: such a screen is never shown, and the log names what it could not read.

- A `music` list, `playlists`, `none` or `video` of the chosen screen is honoured unless a module holds the music
  with `only`.
- `only` with no tracks for the surface is silence.
- A loading screen nobody has music for leaves the menu's music playing until the level is there; `none`, `video` and
  `only` with no tracks are silence.
- The music of a menu, and every sound of the level under it, begins once the menu is in the picture: nothing of them is
  heard while a loading screen stands before it.
- A surface's music is the tracks whose `play` names it and the playlists whose `play` names it. It plays in order
  only while every playlist in it says `order = list` and no track joins it on its own; otherwise it is shuffled.

One list of music plays at a time. A surface that asks for the list that plays already lets it go on; another list takes
over by a short crossfade. A track of a list begins at the moment the one before it ends, and a track that repeats has no
seam, so a pause between them is silence in the file.

**Order across runs.** Every list of music - a surface's, a screen's own, a playlist on the radio - plays its tracks
as the player hears them across runs of the game: shuffled, no track plays again before every other track of the
list has played, each pass in a new order whose first track is never the last one's, the heavier tracks drawn
earlier; in order, the track after the one that played last. Where each list stands is kept in the player's data
(`$app_data_root$\xms_music_order.txt`), so a game started again goes on where it stopped; a list whose tracks
changed keeps what of it has played. The radio's playlists reach the same order through
`xms.music_next(key, rows, in_order)`; the radio's common music keeps its weights as the share each track plays.

A screen limited to levels or modes is chosen once they are known - a few seconds into a new game or a save. Until then
the screen stands empty under the bar instead of showing a picture that changes. A video keeps quiet unless its screen
says `music = video`; on `sound = false` a layer keeps quiet even then. In the menus a video has no sound at all.

`xms_screens` lists what the modules declare - screens, tracks, playlists - and what would be chosen now, the
radio's tracks and playlists among it; `xms_screens_force <loading|menu|pause> <game|<module id>.<screen id>|off>`
fixes what the next showings get.

A screen with `game_frame` that names other surfaces is narrowed to the pause menu, and the log says so; on a screen
with `world` it is left out.

### A level under the main menu

A screen with `world` stands on a level: the game loads it under the main menu (behind the loading screen, once)
and draws the screen's layers over it - a picture with a hole, a title, nothing at all. The level is what the
module's own `levels\<level>` holds, or a level of the game: its picture, its collision for the sounds, its weather,
its own effects (`level.ps_static`), its snow, and what the module's `levels\<level>\overlay.things` stands on it -
effects, lights, sounds, glows and models with their motions (XMS_ARCHITECTURE.md 8.5). No game runs in it: no objects of the spawn, no player, no physics,
no saves. Every part of its time and weather is the screen's to choose, and each left out follows the player:

- **The clock** starts at `time` (or at the computer's clock) and runs at `clock_speed`, or stands with `clock = stop`.
- **The date** - the season (the snow, the grass, the trees, the textures of the month), the ice and the moon - is
  the season the game's options choose (`date = player`, the default), the computer's calendar whatever they choose
  (`computer`: a December night of the player is the level's), or a day of the screen's own (`MM-DD`), held while
  the clock runs unless `days = run`. The player's season comes back when the world leaves.
- **The weather** is the one the game runs, one of the game's, or a list the level goes through, each weather for
  `weather_hours` of its clock and blended into the next, in order or shuffled; a stopped clock holds the first.
  `weather_engine` says who drives it - the game's options, AtmosFear's own graphs and the season's snow, or the
  climate (WEATHER.md) - whatever the player chose.

- The camera is a `[camera:<name>]` of the level's things: where it stands, where it looks, its field of view.
  A level that names none is looked at from above its middle.
- What the level is dressed with is the screen's module's alone: another module's things of the same level do
  not come with it.
- Only the main menu, and only under Vulkan: the pause menu stands over the level being played, and the loading
  screen is drawn while the next level loads - neither can hold a second world. A screen with `world` that names
  other surfaces is narrowed to the main menu and the log says so; under another renderer, or with a level that is
  not there, it is not drawn and the next pool chooses.
- The world leaves when the main menu closes, before a game's level loads; `xms_level_dress` says what stands
  where and where the camera is.
- **As the game starts, it shows its start screen**, `configs\ui\ui_mm_start_screen.xml`: the first loading of a
  run, when it is the main menu's world, has it in place of the loading screen - the title, a fog rising from the
  bottom, the engine's lockup and a throbber, with no bar, stage or tip. Every later loading of the world (back from
  a game) has the loading screen. A module's loading screen is shown instead only when its `levels` name the
  world's level; one for every loading leaves the start to the start screen. The layout is read like the loading screen's, its
  `background` node alone; a mod replaces the file to give the start a screen of its own - a static with a shader
  keeps moving there as on the loading screen. The game's own is one static drawn whole by
  `shaders\r3\da_start_screen` (`textures\ui\ui_start_title`, `ui_start_smoke`). The log says
  `* [screens] loading: game.start, level [<level>]`.

## The cursor

A module draws the cursor of the game's interface - the menus, the inventory, the PDA - with a picture or with a shader of
its own:

```ini
[cursor]
file    = screens\my_cursor.s    ; a shader (.s with its .ps beside it), or a picture: .dds .seq .gif and the videos of a screen
texture = screens\my_cursor.dds  ; the shader alone: what it draws over, as s_base; may be left out
size    = 5                      ; its height, per cent of the screen's (1..100, 5 when left out)
point   = 0 0                    ; the point that clicks, per cent of the picture from its left top corner
```

A picture keeps its proportions; a shader is given a square. The files are mounted under names of the module's own, as
those of a screen, and a shader is written as a screen's is. The cursor is drawn on the screen and on the display of the
device in hands alike, so its shader reads its place from `I.Tex0` (0..1 over the picture) and the size of a pixel from
`fwidth`, not from `I.HPos`:

```hlsl
float4 main(v2p_TL I) : SV_Target
{
	float2 p = I.Tex0.xy - 0.5;
	float ring = abs(length(p) - 0.4) - 0.04, pixel = fwidth(p.y);
	float k = smoothstep(pixel, -pixel, ring);
	return float4(float3(0.80, 0.79, 0.76) * k, k); // with blend.one, blend.invsrcalpha in the .s
}
```

One cursor is shown: that of the last module of the load order which declares one and runs in the current game (its
`mode`). It comes before a classic mod's `ui\ui_ani_cursor`, which is the game's own cursor.

## Streamer mode

For a player who streams or records: while the mode is on, nothing copyrighted plays - on the radio, in the menus,
on the loading screen, anywhere.

- **What is copyrighted** is decided by one lookup by the sound's name (its path under `sounds` without the
  extension, case and slashes not mattering): the sound's description says so (`copyrighted = true` in a module's
  `.sndasset`, see *A module's models, textures and sounds*), else the game's own list names it. A sound may name
  what plays in its place: `streamer = "<sound name>"` in the description; in the game's list, a line
  `<name or mask> = <replacement>`. A replacement that is copyrighted itself, or that is no sound of the game,
  counts as none, with one line in the log; there are no chains.
- **The game's list** is `configs\dead_air_x64_sound_rights.ltx`, `[copyrighted]`: one line per sound name or
  mask (`*` is any run of characters), a bare line for none, `= <sound name>` for a replacement. It is read once,
  when the sound engine starts, through the config reader: a module's `#file dead_air_x64_sound_rights.ltx` patch
  adds to it. No file is an empty list. It holds the original game's
  music whose owners gave no permission for it, by author and title; the levels' tracks in it have replacements out of
  the music of the S.T.A.L.K.E.R. games. The log says what there is:
  `* [streamer] copyrighted: <n> line(s) of the game's list, <m> sound(s) of modules by their descriptions`.
- **The switch** is the console variable `snd_streamer_mode` (0 or 1, 0 by default), saved with the player's sound
  options; Options > Sound shows it as a check (the row `streamer_mode` of `dead_air_x64_sound_options.ltx`).
- **What does not play.** The sound engine decides before it starts a source, for every way a sound starts - 2D,
  3D, looped, without feedback, from a script and from the engine. A copyrighted sound does not start: the caller
  holds a sound that is not playing, exactly as one that ended at once (`sound_object:playing()` is false, a sound
  theme or the NPCs' speech moves on, a scheme waits out its pause and asks again). One with a replacement starts
  the replacement in its place with the caller's position, volume, loop and 2D or 3D, and the caller holds a sound
  that plays; the replacement's own description (distances, volume) is the replacement's. A copyrighted sound that
  is playing when the mode is switched on stops. The log says it once per sound:
  `~ [streamer] <name>: copyrighted - not played` or `... - <replacement> plays in its place`.
- **The music of the loading screen and the menus** passes a copyrighted track over, or plays its replacement, and
  takes the next; with none left it is silent. The radios' scripts do the same with their tracks and playlists
  (`docs\dead-air\RADIO.md`). A level's own music (`music_tracks` of its section) is chosen among the tracks that
  may play or have a replacement: a refused one costs no pause.
- **Scripts:** `xms.streamer_mode()` -> boolean; `xms.sound_copyrighted(name)` -> boolean;
  `xms.sound_replacement(name)` -> the replacement's sound name, or nil (also when the replacement is copyrighted
  itself). They exist where the `xms` table does - with at least one module enabled; feature-test with
  `xms.sound_api`. `xms.sound_event` (*A sound event*) is there from `xms.sound_api` 2 on.
- With the mode off a sound costs one flag test more than before; with it on, a sound's name is matched once and
  the answer is kept.

## The life of the world

Squads, people, beasts, terrains and the Zone itself go on by one simulation, near the player and a level away alike:
people have a calling, a home, a day and something they live for; factions hold places, send caravans and fight; beasts
eat, breed and move; the Zone ages. What happened stands in a journal, and what somebody does has a reason that can be
asked for. How it works is in [`LIFE.md`](LIFE.md); an engine that has it states the ability `life`.

**A module made before it needs no change.** Its squads, characters and terrains live in this world by what their sections
already say. A squad its scripts lead (`scripted_target` and the like) is left to them, whoever stands in a story or in a
task may not be lost, and a function of the base scripts a module has replaced goes on deciding (`life_decisions` in the
console names each decision and who holds it).

### Its rows

All its numbers stand in `configs\dead_air_x64_life.ltx`, with a comment over each table that says what its keys mean and
how values are written. The file is laid over `system.ltx` before the modules, so a module's `.ltxp` changes any key of
it, and a section of `configs\xms\*.ltx` with one of these prefixes is one more row.

| Section | Holds |
|---|---|
| `[life]` | needs, arrivals and births, tension, the choice of what to do, fights far away, news |
| `[life_faction_<community>]` | what a community does and how far it goes, its council, squads, callings, sources |
| `[life_pair_<one>_<other>]` | how two communities deal with each other: neutral, prey, war, blood; the bounds of their relation, and the `enmity` that stays between them |
| `[life_squad_<kind>]`, `[life_rank]` | kinds of squads by their sections, and what each step of rank may do |
| `[life_calling_<name>]`, `[life_day_<name>]` | what somebody does for a living, and the hours of his day |
| `[life_activity_<name>]`, `[life_outing_<name>]` | what is done at a place, and what one leaves it for |
| `[life_dream_<name>]`, `[life_origin_<name>]` | what somebody lives for, and why he came |
| `[life_family_<name>]` | families of beasts by class, species or section |
| `[life_hazard_<name>]`, `[life_zone]`, `[life_curve_<name>]`, `[life_region_<name>]` | emissions and storms, the age of the Zone and what it changes, the regions |
| `[life_goods_<name>]`, `[life_news]` | what bases use up and trade, and what is told of it |
| `[life_module_<id>]` | any keys of `[life]`, for the games the module `<id>` is made for (its `mode`); when several modules give one key, the later in the load order is right |

`[life_faction_default]`, `[life_pair_default]` and `[life_family_default]` fill what a row does not say. A value that is
no good is one line in the log with its section and key, and the default stands. A row is taken out with `[!section]`.

An outing and a community of a module:

```ini
[life_outing_mushrooms]
kind    = go
goal    = field, shelter
weight  = 0.6
people  = 1-2
hours   = 6-11
stay    = 90m-3h
meets   = food:0.5, pay:0.2
say     = st_example_mushrooms       ; "I am off for mushrooms $place."

[life_faction_example]
acts    = default:always, raid:never, toll:never, mushrooms:always
reach   = near
council = base
people  = 1-3
sources = example_smart_terrain_road

[life_pair_example_default]
kind    = neutral
```

What a row of the module names in turn (`acts`, `callings`, `day`) is the name of a section without its prefix.

A game mode states its rules as data too: `configs\dead_air_x64_life_modes.ltx` names, by the function that tells whether
a mode goes, a section with what the mode asks of squads and packs. A module that brings a mode adds a line to
`[life_modes]` and that section by a `.ltxp` with `#file dead_air_x64_life_modes.ltx`.

A script of a module that reads the age of the Zone by a function of its own names it in `age_functions` of `[life_zone]`;
while it runs, the date it asks for is the one that belongs to the age. A listed function that hands its work on with
`return other(n)` has ended by then, so `other` is listed as well. Within a birth the age is that of the region.

What people write to each other over their PDAs are `.storyasset` files: [`STORIES.md`](STORIES.md). They too are told in
the games their module is made for.

**What they say face to face** are rows of the string tables: `st_dead_air_x64_life_word_*` (greetings, what somebody has
seen, where he goes, what he asks for), `_life_air_*` (whoever wrote and is met), `_life_outing_*`, `_activity_*`, `_dream_*`,
`_origin_*`, and the tolls `st_da_x64_life_toll_*`. A row may have more wordings, `<id>_2`, `<id>_3` and so on; `$words` in them are filled in, and of
the wordings whose words are all known the one that says the most is taken. With `manners = yes` of `[life]` they speak in
the words of their kind where a module has any, looked for in this order:

| Row | Said by |
|---|---|
| `<id>_<faction>_<manner>` | such a man of the faction; of several manners that fit him one is his for good |
| `<id>_<faction>` | anybody of the faction: `<id>_bandit`, `<id>_bandit_2` |
| `<id>` | everybody |

The manners: `friend` and `cold` (what he thinks of the player), `novice` and `veteran` (his rank), `timid`, `greedy`, `sullen` and
`talker` (his character).

### Keys on what a module already has

All of them are optional, inherited like any key, and patchable. The game derives each from the rest of the data when it
is not there; a key states it outright.

| Where | Key | Says |
|---|---|---|
| the section of a character or of its squad, or `[life]`, `[logic]` of its custom data | `life_class` | `free`; `household`: belongs to a place and stays; `tethered`: moves, but may not be lost; `fixed`: the life never touches him |
| | `life_may_die` | `yes`, `no`: whether the life far from the player may kill him |
| | `life_calling` | a row `[life_calling_*]` |
| | `life_traits` | `courage:40, greed:-20`; also `loyalty`, `company`, `diligence`, -100 to 100 |
| | `life_home` | the terrain he lives at; read of a squad as well |
| | `life_succession` | the section of whoever takes his place when he is dead |
| `[smart_terrain]` of a terrain | `life_kind` | a list of `base`, `camp`, `outpost`, `shelter`, `field`, `lair`, `source`, `neutral`, `underground` |
| | `life_neutral`, `life_can_fall` | nobody attacks anybody there; it may be a stake of a war |
| | `life_source` | communities whose people enter the Zone there |
| | `life_region` | the region it belongs to, when it is not that of its level |
| the `[logic@...]` section of an exclusive job | `life_seats` | the seat it is: `bed`, `fire`, `post`, `walk`, `lookout`, `counter`, `bench`, `shelter`, `field`, `ground` |
| | `life_activity`, `life_hours` | what is done at it, a row `[life_activity_*]`; when: `8-20` |
| the section of an item | `life_fixed` | `true`: nobody picks it up, takes it from a body, sells it or loses it on the road |

A module's character has the same keys in its `.npcasset`; `life_traits` is a table there:

```lua
return {
  npc = 1, id = "innkeeper", name = "...", visual = [[actors\example\innkeeper]], community = "example",
  life_class = "household", life_calling = "barman", life_home = "example_smart_terrain_inn",
  life_traits = { company = 60, courage = -30 }, life_succession = "example_innkeeper_son",
}
```

### `xms.life`

The namespace is there from the start of every game, with modules or without, before the scripts of the modules run;
`xms.life_api` is its version. Every answer is a copy of what the simulation has published last: it costs no waiting, and
writing into it changes nothing. Whoever or whatever is not known answers nil, and so does everything while no game is
loaded. Times are seconds of the game since it was begun, `xms.life.now()` now; parts of a whole are fractions. A person
is named by the id of his object, by `{ serial = n }`, a number that is his for all time, or by a row that names him; the
player is id 0.

| Call | Answers |
|---|---|
| `person(who)` | `serial`, `id`, `name`, `community`, `calling`, `class`, `rank`, `step`, `health`, `money`, `activity`, `since`, `ends`, `seat`, `home`, `squad`, `outing`, `goal`, `place`, `level`, `x`, `y`, `z`, `origin`, `dream`, his character, ties, memories and counts; of the dead `serial`, `name`, `gone` and `incident`, the entry he left with |
| `people{ community, calling, class, step, place, level, limit }` | a list of the same rows, 64 unless `limit` says more, 1024 at most |
| `group(squad)` | a squad or a pack: `key`, `id`, `community` or `family`, `kind`, `count`, `members`, `leader`, `home`, `state` (`stays`, `walks`, `fights`), `ends`, `outing`, `goal`, `urgency`, `reasons`, `carries`, the flags `online`, `held`, `protected`, `household`, `newcomers`, `hides` and `captive`, and `order` with its `owner`, `purpose` and `to` |
| `place(terrain)` | `owner`, `first_owner`, `garrison`, `room`, `stay`, `coming`, `beasts`, `fear`, `kinds`, `seats` by kind with `all` and `taken`, `groups`, `store` with the days, the index of supply and what is ordered of each good, `artefacts`, `attacks`, `changed`, `cleared`, `told`, `claimed_by` |
| `faction(community)` | `people`, `squads`, `places`, `bases`, its war, its relations |
| `nest(terrain)` | the packs there, the families its lines admit, and what the region feeds |
| `incidents{ since, after, place, kind, about, limit }` | the journal, newest first, 32 entries unless `limit` says more, 1024 at most: `number`, `time`, `kind`, `cause`, `weight`, `who`, `whom` with `_id` and `_serial`, `community`, `family`, `squad`, `place`, `level`, `x`, `y`, `z`, `seen`. `kind` is one or a list, `about` a person or a name, `after` a number of an entry |
| `why(who or squad)` | `outing`, `activity`, `to`, `urgency`, `text` in his own words, `reasons`: up to three rows `{ name, text }` |
| `air{ since, after, channel, limit }` | what was written over the air, newest first, 20 lines unless `limit` says more, 512 at most: `number`, `time`, `talk`, `who`, `to`, `channel`, `text` |
| `now()`, `age([region])`, `clock()`, `speed_owner()` | the time; the age of the Zone or of a region in days; `{ age, speed, ceiling, owner }`; who holds the speed |

The kinds of the journal are the keys of `[life_news]`.

| Call | Does |
|---|---|
| `order(squad, { to, owner, purpose, ends, hold })` | sends a squad to a terrain. `ends` is a time it is over at, in the future, `hold` keeps it there once it has come. `led = true` only states whose the squad is: the script leads it itself |
| `release(squad, owner)` | takes the order back |
| `keep(who, class, reason)`, `free(who, reason)` | keeps somebody `household`, `tethered`, `fixed` or `on_duty` (with the player); each holder gives back his own reason alone |
| `claim(terrain, reason[, false])` | no order of the life leads there, nobody else takes the place |
| `tell{ kind, place, about, weight, text }` | an entry of the module's own kind in the journal: a name none of `[life_news]` has, a text of 256 characters at most |
| `bring{ section, source, home }` | a squad of that section enters the Zone by a source and settles; one of the two is named at least |
| `set_speed(speed[, owner])`, `add_days(days)`, `set_ceiling(days)` | how fast the Zone ages, 1 being day for day and 16 the most. With an owner the speed is held until `set_speed(nil, owner)`; without one it is the player's own choice and false while somebody holds it. `set_ceiling()` gives back the ceiling of the data, 0 is none |

A call that asks for a change answers true when it was accepted; the change shows in the answers a moment later. Orders,
reasons, claims and held speeds are kept in the save with their owner, and **what a module holds is given back when the
module is gone**: begin the name of an owner or a reason with the id of the module.

```lua
local life = xms and xms.life
if (life) then
	local smith = life.person(npc:id())
	if (smith and smith.home == "example_smart_terrain_inn") then
		life.keep(npc:id(), "household", "example.mod.smith")
	end
	life.order(squad_id, {
		to = "example_smart_terrain_road", owner = "example.mod.patrol", purpose = "patrol",
		ends = life.now() + 6 * 3600, hold = true,
	})
	life.tell({ kind = "example_wedding", place = "example_smart_terrain_inn", weight = 60, text = "st_example_wedding" })
end
```

### Its callbacks

For `RegisterScriptCallback`; the names are there before any module starts. They are told within half a millisecond of a
frame, so of many things at once the last may come some frames later, in their order.

| Callback | Arguments |
|---|---|
| `life_on_incident` | a row of `incidents` |
| `life_on_leave` | the same of somebody who died or left the Zone |
| `life_on_said` | a row of `air` |
| `life_on_owner` | the row of a terrain, its owner now, its owner before; nil for nobody |
| `life_on_outing` | the row of a squad that has set out |
| `life_on_seat` | the id of a person, `{ serial, activity, ends, kind, place, x, y, z }`: he was given something to do |
| `life_on_age` | the age of the Zone in days and its speed: with each day, and whenever its clock is changed |
| `life_on_leap` | the seconds that passed at once, ten minutes and more: a sleep, a way between levels |

Quests and behaviour graphs have the condition kinds `event.incident`, `incident_happened`, `person_is`, `place_held_by`
and `zone_age`, and the actions `squad.order` and `squad.release` (`NQ_RUNTIME.md`).

### In the console

`life_who`, `life_why`, `life_place` and `life_faction` say who somebody is, why he goes where he goes and what his frame
closed to him, what a place holds and how a community stands; without an argument they are about whomever the player
looks at, the place he is at, or all communities. `life_decisions` names who holds each decision and what a frame costs,
`life_map` draws the life over the map of the PDA, `life_check` holds it against its invariants, `life_facts <file>`
records what the game tells it, `life_stories` reads the stories again and says what is wrong with them. `life_days <n>`
lets up to 365 days pass, in the debug mode of the game (`-dbg`) alone.

## NPC AI: what scripts and configs see now

Human NPCs perceive, remember and talk on their own (`NPC_AI.md`); mutants hunt as before, by rows that a config may
change ("The brain of a mutant" below). Every public name and call
form stays, but several existing calls now answer from the NPC's own knowledge instead of the truth. A script that
relied on the old answers keeps running and gets honest ones.

**Memory is per NPC.** For a stalker, `memory_time`, `memory_position`, `best_enemy`, the enemy selection and the
list getters (`memory_visible_objects`, `memory_sound_objects`, `memory_hit_objects`, `not_yet_visible_objects`) return
what that NPC knows: its own sightings, its own heard and hit estimates, and reports that reached it. `memory_position`
of a creature out of sight is the NPC's belief, off by its error; a live creature it neither sees nor believes in has
no memory time. `see` is the NPC's own sight only - a squad mate's sighting no longer counts - and for the enemy a
fighting NPC has selected it turns false one update earlier after the target ducks out of sight. Nothing in the
stock pool is read for a stalker's decision any more.

**`make_object_visible_somewhen(obj)` on a stalker is a rumour**: the object's position at that moment plus a 25 m
error (`[ai_errors] script`), source `script`, never a sighting. The NPC can search and look there; it cannot shoot or
throw at it. To hand an NPC an honest report with an error you choose, use `npc:ai_inform(obj, pos, err, source)`
(a `seen` source becomes `script`). For a mutant it is what the mutant will take for the last word of him, if its own is
older; `make_object_visible_somewhen` on a mutant is as it was.

**What a mutant knows.** `ai_belief_source/error/age/position(obj)` answer for a mutant too. A creature's section may say
how it hunts: `knowledge = omniscient` (the default: an enemy it knows of is chased where he is, seen or not) or
`knowledge = belief` (it goes where it last saw him, heard him or was told of him, so he can break away behind a corner).

**Sight and hearing are Dead Air's.** `visual_memory_manager.get_visible_value`, the vision keys and sections of a creature,
`sound_threshold` and `sound_perceive_section` decide what a stalker sees and hears, as in the original game; the game ships
no copy of that script. A muzzle flash and a lit lamp give their owner away beside that (`[ai_light] flash_*`, `muzzle_*`, `torch_*` and `spot_*`). (1.5.0 to 1.6.8 had an awareness meter over it, with `[ai_awareness]`, `[ai_noise_surface]` and the
profile keys `detect_rate` and `hear_gain`: a module that still sets them changes nothing.)

**Hearing a new human action.** A mod that wants NPCs to hear something that has no sound calls
`level.ai_noise(pos, loudness, kind, who)` (`kind` = `step`, `landing`, `reload`, `grenade_draw`, `item`, `torch_click`,
`impact`, `voice`, `shot`, `explosion`; loudness 1.0 is heard within 36 m for steps and landings and 40 m otherwise).

**Base DA scripts are wrapped, not forked.** `dead_air_x64_ai.script` wraps `xr_danger`, `xr_npc_extra`, the
camper, fight-from-cover, friendly-fire, corpse, wounded-help, medkit and kill-wounded schemes and
`ai_stalker.update_best_weapon` at run time and keeps each original; a mod that replaces one of those functions after
us wins. Behaviour that changed:

- The first-contact broadcast of `xr_npc_extra` (goodwill -1000 for the whole faction within 100 m of the actor) and
  the hit broadcast are gone: hostility reaches the victim, members of its community that saw the attack, and those
  told about it by a member of their own community.
- `xr_danger` no longer turns a corpse into the live actor position and faces the perceived spot of a danger.
- `xr_combat_ignore.script` ships as an overlay copy of base DA's: the `is_enemy` range caps (150/100/75/60 m) measure
  the NPC's memory position of the enemy instead of the true one, and an attack by the actor drops `combat_ignore`
  only for squad mates that perceive him or are told. A loose `xr_combat_ignore.script` of a mod replaces the copy
  and brings DA's true-distance caps back for that installation.
- The weapon choice prefers the weapon whose range band holds the known enemy distance; the sidearm up close.
- NPCs are issued grenades at spawn by profile (`grenade_issue`); `configs\ai_tweaks\xrs_kill_wounded.ltx` names Duty
  `dolg`, as the game does.

**People answer to the player's weapon and to his company.** Who is at peace with the player looks up when a weapon rests
on him, asks for it to be put away, warns twice and only then answers; who is followed for long minds that too. The
engine climbs the ladder, `dead_air_x64_ai_social.script` moves and speaks (`NPC_AI.md`). A meeting whose own section
names `actor_has_weapon` goes before the common answer, so a camp that forbids weapons keeps its rules.

- To leave a person alone, name his scheme in `alone_schemes` or his community in `never` of `[ai_social_script]`. From
  a script, `dead_air_x64_ai_social.leave_alone(npc)` does it while he is online, and `leave_alone(npc, false)` ends it.
- `npc:ai_social_role()`, `ai_social_step()` and `ai_social_temper()` give numbers, whose names are the tables `ROLE`,
  `STEP`, `FOLLOW` and `TEMPER` of `dead_air_x64_ai_social`; `npc:ai_social_fights()` is true while he fights the player
  by the ladder alone, without a change of goodwill. On an object that is no stalker they answer 0 and false.
- `npc:ai_glance(object, seconds)` turns his head and shoulders to an object over whatever his body does, for any
  purpose of a mod: 0 seconds last until `npc:ai_glance(nil, 0)`, and a later glance replaces the earlier one.
- `npc:has_trader_anim(name)` tells whether a trader's model has a motion, false on anybody else. A trader aimed at shows
  his anger when his model has `talk_angry_0`, `wonder` and `talk_1`; any other only closes the talk.
- `dead_air_x64_ai_social.on_player_posture(kind, tool, target_id, previous_kind)` and
  `dead_air_x64_ai_social.on_social_step(npc, role, step, previous, temper, cause, about)` are called by the engine for
  every change, once a frame at most. A mod that wants to hear of them wraps them and calls the original.
- A logic with `guard` in the name of its section or its file belongs to a guard, who comes when a frightened person
  calls; other words go into `guard_words`. Persons whose `class` in `xms.life.person` is `fixed` or `tethered`, givers of
  a task and persons whose `combat_ignore_cond` holds for the player warn but never open fire.
- The words are paths in `[ai_social_voice]`, below the voice of the person and without the number at the end. A new
  voice speaks as soon as it has one of the recordings; a voice without the warnings never opens fire.
- `ai_feature social 0` switches all of it off and gives the base scripts back.

**Reports to scripts.** `dead_air_x64_ai.subscribe_report(fn)` / `unsubscribe_report(fn)` register
`fn(receiver, target, kind, channel, sender)`, called for a delivered message (at most once per receiver and target
per 2 s, from a once-per-frame dispatch at most a frame later; kind and channel indices in `NPC_AI.md`). It is not a `RegisterScriptCallback` name: DA's callback table is a
closed local, and an unknown name there is dropped without a word.

**New Lua API** (one binding per name, so loose arguments are safe): `npc:ai_awareness(obj)`,
`ai_belief_source/error/age/position(obj)`, `ai_known_distance(obj)`, `ai_enemy_sees_me(enemy)`,
`ai_inform(obj, pos, err, source)`, `ai_has_radio()`, `ai_is_leader()`, `ai_morale()` (0..4 panicked..heroic,
5 surrendered), `ai_fear()`, `ai_role()`, `ai_suppression()`, `ai_searching()`, `ai_profile(key)`,
`ai_weapon_class(item)`, `ai_danger_near(pos, radius, since)` (the type of the nearest danger the NPC holds there,
-1 = none); globals `level.ai_noise`, `ai_stat(key)`, `ai_squad_leader(squad_id)`, `ai_feature_enabled(name)`; planner ids
`stalker_ids.da_property_*` and `stalker_ids.da_action_*` in the range `0x00DA0000`-`0x00DA01FF`, which no script
uses. A mod that replaces the Panic or a danger evaluator from Lua still wins (the last replacement wins).

**Tuning by data.** Every number of the AI is in `configs\dead_air_x64_ai.ltx`, merged into `system.ltx` before the
XMS config stage, so a module's `.ltxp` or `configs\xms\*.ltx` patches single keys; do not ship a loose copy, which
replaces the whole file. The usual cases:

```ini
[ai_community_alias]
renegade      = bandit                    ; a mod's community fights like bandits

[ai_profile_by_character]
my_mod_sniper = ai_profile_army_sniper    ; a special character, by specific character id prefix

[ai_weapon_class_overrides]
wpn_my_gun    = dmr                       ; a weapon the generic class rules would misclass

[ai_profile_bandit_r1]
react_ms      = 1400, 2000                ; one key of one faction and rank band
```

Profiles resolve key by key through a chain (character, community and band, default), not through `[a]:b` parents,
so patching one key of `ai_profile_army` reaches every soldier whose band section does not set it. A community
without a profile gets `ai_profile_default`, scaled by rank band, and one log line.

**Testing.** `ai_feature <name> 0/1` switches one part of the AI at run time (`all` for everything; stock behaviour
when off), `ai_stats` prints the counters, `ai_log_period <ms>` prints them periodically. None of them is saved.

## The brain of a mutant

What a mutant does is chosen by rows of data: its **skills**. At every update the rows are asked from the highest
priority down, and the first one whose conditions hold is what the mutant does. The engine has the rows of every
species (`configs\engine\minds.ltx`); a config changes, adds or takes out single rows by name, for a species or for one
monster section.

```ini
[brain_boar]                              ; every boar; [brain_<species>]
panic   = 800, Panic, enemy, health_below:0.3      ; a boar fears nobody until it is hurt
eat     = off                             ; and never stops to eat

[boar_strong]:boar_weak
brain   = brain_of_my_boar                ; this section alone, over the rows of its species

[brain_of_my_boar]
attack.flee = off                         ; a row of a choice below: "<choice>.<row>"
```

A row is `<name> = <priority>, <state>[, <condition>]...[, until_done[, <condition to begin>]...]`:

- the **priority** is a whole number, the greater one is asked first; of two equal ones the row that came first;
- the **state** is what the mutant does, by the names below; `none` lets whatever plays go on. A species that lacks one
  of the common states gets it with the row that names it;
- a **condition** is a word, with `!` before it when it must not hold and with `:` before its value if it takes one.
  All conditions of a row must hold;
- **`until_done`** makes the row last: it begins once its state is able to begin (there is a corpse to go to, a place
  to steal to) and goes on until the state is complete. The conditions after it are asked at the beginning only, and
  `rested:<ms>` among them is a pause since the row was last done. The conditions before it are asked all the time.

A row that cannot be read, a state that is not to be chosen from there and a choice the species does not make are named
in the log (`! [section] row = ...`) and left out; the rest of the rows works.

| Condition | Holds when |
|---|---|
| `enemy`, `enemy_is_actor` | it knows an enemy; the enemy is the player |
| `enemy_unseen:<ms>`, `enemy_nearer:<m>` | the enemy was last seen longer ago; is nearer |
| `engaged` | the enemy is worth a fight to the species: a dog minds its home and its pack, a mutant with the part `detection` whom it has detected; for the others the same as `enemy` |
| `afraid` | the enemy is too strong for it |
| `hit`, `hit_within:<ms>` | it remembers a hit; one that recent |
| `hears_dangerous`, `hears_interesting` | a sound of that kind |
| `sound_nearer:<m>` | the place of the sound it minds most is nearer |
| `hour:<from>-<until>` | the hour of the game is among these, over midnight too: `hour:21-5` |
| `social` | the feature `social` is switched on (`ai_feature`, `NPC_AI.md`) |
| `corpse` | it knows a corpse to eat |
| `despondent`, `health_below:<0..1>` | its morale is gone; its health is under that share |
| `at_home` | it stands within its home |
| `controlled` | a controller leads it |
| `attacks_on_move`, `runs_attack` | it is able to bite as it runs; to leap with its blow |
| `rest_ordered`, `follow_ordered` | the leader of its squad says so |
| `role:<name>` | the leader gave it that role in the attack (below) |
| `busy` | an animation of a scene or of its own plays (a bloodsucker, a dog, a zombie) |
| `drags`, `hides`, `strolls` | a bloodsucker leaps to drag its prey away; a psy dog is out of its copies; a resting mutant has lain long enough (in the choice `rest` alone) |
| `chance:<0..1>` | so often, drawn at every update |
| `opening`, `after:<state>` | nothing of this choice has run yet; that state ran last |

The states a mutant may choose between, by the choice. The first one is of the mutant itself and has no name:

| Choice | States | Rows of the engine, the most important first |
|---|---|---|
| (the mutant) | `Rest`, `Panic`, `Attack`, `Eat`, `HearInterestingSound`, `HearDangerousSound`, `RaiseHead` (it stops and looks towards the sound for some seconds), `Hitted` for all; `Controlled` where a controller may lead it; `Custom`, `Vampire_Execute` (bloodsucker), `Attack_Psy` (psy dog), `Attack_AttackHidden` (poltergeist) | `drag`, `busy`, `controlled`, `vampire`, `hide`, `panic`, `attack`, `hit`, `interest`, `alarm`, `eat`, `rest`, as far as the species has them; `startled`, `listen`, `near_shot`, `far_shot` (flesh, tushkano) |
| `attack` | `Attack_MoveToHomePoint`, `Attack_Steal`, `AttackCamp`, `Attack_FindEnemy`, `Attack_RunAway`, `Attack_RunAttack`, `Attack_OnTheRun`, `Attack_Melee`, `Attack_Run` | `home`, `steal`, `camp`, `search`, `flee`, `lunge`, `on_the_run`, `melee`, `run` |
| `rest` | `SmartTerrainTask`, `CustomMoveToRestrictor`, `Rest_MoveToHomePoint`, `Squad_Rest`, `Squad_RestFollow`, `Rest_Round`, `Rest_WalkGraphPoint`, `Rest_Idle`, `Rest_Fun`, `Rest_Sleep` | `task`, `restrictor`, `home`, `squad_rest`, `squad_follow`, `round`, `stroll`, `idle` |
| `round` | `Rest_Den`, `Rest_Water`, `Rest_Shelter`, `Rest_Carrion` | `den`, `water`, `shelter`, `carrion`, as far as the species has them |

The species are `bloodsucker`, `boar`, `burer`, `cat`, `chimera`, `controller`, `dog`, `flesh`, `fracture`,
`poltergeist`, `pseudodog`, `pseudogigant`, `psy_dog`, `snork`, `tushkano` and `zombie`; a species is the class of a
section, not its name. The rows of the engine with their priorities are `configs\engine\minds.ltx`. The
attack of a dog, a burer, a controller, a chimera and a poltergeist is one state with rules of its own: they make no
choice `attack`. A dog rests by rules of its own too, but for its round.

**The round of a day.** A mutant that rests at a home goes where its hour leads it, over the choice `round`: to
the most closed-in place near the middle of its home, to a bank of water, to cover, or to a body. It walks there, stays for
a while, and is back at its rest between two trips. The home has to be a point of the level, as the scheme `mob_home` gives
it with `gulag_point` and `set_home` with a vertex. The hours are ours:

| | Den | Water | Shelter | Carrion |
|---|---|---|---|---|
| by day: `boar`, `dog`, `flesh`, `pseudodog`, `pseudogigant`, `snork` | 21-5 | 5-8 | 12-15 | 5-21 |
| by night: `bloodsucker`, `burer`, `cat`, `chimera`, `tushkano` | 6-19 | 19-22 | | 19-6 |

A place is one the home has: without water about nobody goes to drink, nor from ice. No place lies beyond the middle
radius of the home, where the row `home` would fetch the mutant back, and one nobody could come to in the time of a slow walk is not tried again.
In a pack the leader goes and the others follow as they do when he strolls. A mutant with a story of its own, one of a
squad with a story and one whose home is a path have no round, and neither have `controller`, `fracture`, `poltergeist`, `psy_dog` and `zombie`. `rest.round = off` in the section of a brain takes it from a species
(a `dog` rests by rules of its own: it is taken from it by `off` for each of the four, `round.den = off` and so on),
`round.water = 300, Rest_Water, hour:5-22, until_done` changes one hour of it. Nothing of it is saved: after a load the hour
says anew where to go.

**Who is shy.** A `flesh` and a `tushkano` run from a noise within five metres and from a shot within sixty, and lift
their heads towards what is farther. How far they hear at all is `max_hear_dist` of their sections, as before.

Mutants of one team, squad and group are a **pack**. Its leader is the one that spoke up to lead (a dog that wakes the
pack) while it lives, else the living one with the lowest object id, and the pack is ordered by the brain of its leader.
Those that attack one enemy share the ways to it out by roles, rows of the choice `squad`:

```ini
[brain_pseudodog]
squad.rear   = off                        ; nobody runs round to the back
squad.biter  = 850, front, nearest, 2     ; two more go straight on
attack.search = 600, Attack_FindEnemy, enemy_unseen:12000, !role:lead
```

A role is `<name> = <priority>, <way>, <nearest|farthest>[, <how many>]`: from the highest priority down each takes so
many of those that have none yet, the nearest to the enemy or the farthest from it; without a number it takes all that
are left, and who is left without a role comes as it likes. The ways are `front` (as the nearest one comes), `behind`
(from the far side), `side` (across, from the side it stands on) and `ring` (the next free step round the enemy on its
side). The engine has `lead = 900, front, nearest, 1`, `rear = 800, behind, farthest, 1` and `flank = 0, ring, nearest`.

What scripts do to a mutant stands above its brain: a scripted action, a captured body and a global action (rest, eat,
attack, panic) work as they did, and the skills are asked again when the script lets go.

## Small animals

Crows over a carcass and rats at night are crowds of the effects (`EFFECTS.md`, "Crowds"), no creatures: they have no
object, no section in the spawn and no body to loot, no creature senses them, and nothing of them is saved. A flock
follows from the night, the place and the bodies that lie about, so after a load the same places have theirs again.
Which kinds there are, `configs\dead_air_x64_animals.ltx` says; it is merged into `system.ltx` before the XMS config
stage, so a module's `.ltxp` or `configs\xms\*.ltx` adds a kind, patches a key or takes a kind out.

```ini
[animals]                                 ; <a name of the kind> = <its section>
my_mod_frogs = my_mod_frogs

[my_mod_frogs]
behaviour    = my_mod/frogs.effect/pond   ; gamedata\effects\my_mod\frogs.effect, its emitter `pond`
models       = my_mod\frog
motions      = sit_0, leap_0
where        = water_edge
hours        = 20-4
count        = 2, 5
wary_radius  = 4
user.spread  = 3
```

| Key | When it is not given | What it says |
|---|---|---|
| `behaviour` | has to be given | `<file under gamedata\effects>/<emitter>`: whose life the kind leads |
| `models`, `motions` | have to be given | as in the renderer `mesh`; the behaviour says in which order it expects the motions |
| `lengths` | 1 each | how many seconds each motion lasts; the behaviours of the engine repeat by them what the model plays once |
| `count` | 1, 1 | the fewest and the most of a flock, up to 64 |
| `where` | has to be given | `carrion` (a body), `nook` (closed in by walls), `water_edge` (within two metres of it, not frozen), `wood`, `ground` (anywhere) |
| `levels` | all | the names of the levels it lives on |
| `sky` | `any` | `open`, `closed` (under a roof) or `any`; under the open sky nobody comes during a blowout |
| `hours` | always | `<from>-<until>`, over midnight as well |
| `carrion_age` | 0 | for how many minutes of the game the body has to have lain |
| `most_rain` | any | in millimetres an hour |
| `distance` | 20, 60 | how far from the camera a flock may appear, in metres up to 150; it is let go at 1.3 times the greater number |
| `most` | 1 | how many flocks of the kind there are at once, up to 32 |
| `chance` | 1 | the share of the places that are taken in a night, or of the bodies |
| `again` | 60 | for how many minutes of the game a place stays empty after its flock was hurt or driven off |
| `wary_radius` | 0 | somebody slower than `rush_speed` so near, in metres: they make off quietly; within a quarter of it they run |
| `rush_radius`, `rush_speed` | 0, 3 | somebody so near and at least so fast (metres a second): they run |
| `shot_radius` | 0 | a shot or an explosion that is heard so near drives them off |
| `blast_radius`, `hit_radius` | 0, 0.2 | an explosion kills them within the one, a bullet that passes within the other |
| `voice`, `voice_every` | none; 8, 20 | the series of sounds each of them makes, and the least and the most seconds between two |
| `voice_frightened`, `voice_shot` | none | the series for when they are driven off, and when one is shot |
| `user.<name>` | what the behaviour has | a number of the behaviour. All that its emitter reads have to be here; `user.count` and `user.length_<n>` come from `count` and `lengths` |

An unknown key, a value that cannot be read and a missing key are named in the log
(`! [animals] '<kind>' is left out: [<section>] ...`), and the other kinds are there all the same.

A **behaviour** is an emitter of a crowd. The game sends it the signals `wary` (somebody comes slowly), `frightened` and
`shot`, each with the place of the danger; a kind with a `wary_radius` asks `avoid_bodies` in its emitter, for who is
about is gathered only while an effect asks. When its time is over, when the camera is too far away or when the body is
gone, the flock is told to stop: `engine.stopping` is true, and its animals leave and end themselves with `kill()`.
The attributes `silent`, `cries`, `falls` and `dead` are what the voices go by. The engine has two behaviours, both in
`gamedata\effects\animals.effect`:

- `in_air`: birds circle over a place, scatter from shots, and fall when they are hit. The motions: gliding, flapping,
  falling, lying. The numbers: `size`, `speed`, `ring`, `height`, `scatter`, `calm`;
- `on_ground`: animals sit, eat and wander about a place, walk away or run. The motions: sitting, eating, walking,
  running, dying, looking about. The numbers: `size`, `spread`, `walk_speed`, `run_speed`, `walk_pace`, `run_pace`,
  `gone`, `calm`.

**What the game's own models give.** The crow has motions for the air alone, so the crows of the game circle over the
bodies and never land. The rats are the model `monsters\rat\rat_weak1` at half its size. There is no frog, no small bird,
no hare and no insect among the models of the game: `water_edge`, `wood` and `ground` are there for modules and no kind of
the engine lives there. The distances, chances and speeds in the file are numbers of our own.

The crows that scripts and `sr_crow_spawner` create (`CAI_Crow`) and the rats that are monsters stay what they are.
`ai_feature social 0` sends all small animals away and lets none come.

## What a mutant is made of

What a mutant plays, how it leaps, what it senses, which mind it has and what else it can do are rows of data as well.
The rows of every species stand in `configs\engine\species.ltx`, `[engine_species_<species>]`; a config changes, adds
or takes out single rows by name, for a species or for one monster section:

```ini
[creature_boar]                           ; every boar; [creature_<species>]
turn_jump.back = off                      ; does not turn round with a leap

[my_howler]:pseudodog_weak
creature       = my_howler_kind           ; this section alone, over the rows of its species
FakeDeathCount = 2                        ; a part takes its numbers from the section of the mutant
StartFakeDeathHealthThreshold = 0.4

[my_howler_kind]
like           = snork                    ; begins with the rows of another species, or of another such section
mind           = pseudodog
motion.run     = gallop_, run
jump.fly       = howler_fly_1
part.fake_death = on
```

A poltergeist whose section says `type = flamer` is of the species `poltergeist_flamer`: a poltergeist with the part
`flames` instead of `flying_things`.

The rows of the section go over those of the species its `class` names, unless it is `like` another; `creature` may name
a species as well (`creature = snork`). So a creature of your own needs no class of its own: the `class` of its section
is what the scripts and the simulation take it for (whether it is a monster at all, its loot, its squads), and any
species will do; what it is, how it moves and what it thinks is all in its rows.

`off` takes a row out. A row that cannot be read is named in the log (`! [section] row = ...`) with what is wrong and
left out; the rest works. A motion the model lacks is passed over where it would be played, and a move that needs it is
not made.

**Motions.** A place is what the mutant does (`stand_idle`, `walk_fwd`, `run`, `attack`, `eat`, `sleep`, `die`,
`threaten`...; the rows of the engine use every one of them).

| Row | Says |
|---|---|
| `motion.<place>` = `<name>[, <gait>][, <pose>][, <number>][, fx][, optional]` | the motions of the model that begin with the name, or the one of that number; how fast it goes meanwhile: `still`, `turn`, `walk`, `run`, `steal`, `drag`, `walk_damaged`, `run_damaged`, `walk_smelling`, `walk_growl`, `run_attack` or a key `Velocity_...` of the section; in what pose: `standing` (when not said), `sitting`, `lying`, `upright`; whether a hit shakes it. Several are parted by `\|` |
| `effects` = `<front>, <back>, <left>, <right>` | what a hit from that side plays on such a motion |
| `action.<action>` = `<place>` | what is played for an action of the mind |
| `replace.<when>.<place>` = `<place>` | what is played instead when it is hurt (`damaged`) or turns as it goes (`turn_left`, `turn_right`). One that flies: `flies` in the air, `glides` there with its wings at rest, `sits` where it has settled, `swoops` in an attack out of the air. One that climbs: `climbs` on a wall or a ceiling, `falls` in the air. These go before the others |
| `pass.<from>.<to>` = `<place>[, chain]` | what is played in between; from and to are places or poses |
| `speed_up.<place>` = `<place>` | the motion it speeds up from |

**Moves.**

| Row | Says |
|---|---|
| `jump.fly` = `<motion>` | leaps at its enemy; there is no jump without it. Its reach and its times are the keys `jump_...` of the section |
| `jump.prepare`, `jump.prepare_running`, `jump.land` = `<motion>[, <gait>]` | gathers itself where it stands or on the run; comes down |
| `jump.on_order`, `jump.runs_on`, `jump.led` = `on` | a script may send it where to jump; the speeds of its jump are played as a run; of a pack only the leader jumps |
| `jump.up_at` = `<metres>` | an enemy that stands higher by so much is jumped at by any of the pack |
| `turn_jump.<name>` = `<left>[ > <then>], <right>[ > <then>], <degrees>[, stops_at_once][, once]` | turns round with a leap as it runs |
| `run_attack` = `<motion>[, <motion>...]` | charges and strikes as it runs, with any of the motions, by `Run_Attack_Dist` and `Run_Attack_Delay` of the section |
| `threaten` = `<motion>, <seconds until it tells>[, <percent>]` | threatens its enemy; with a chance, once in an attack |
| `on.<event>` = `once <place>` or `hold <place>[, last]` | its answer to `drag_corpse`, `check_corpse`, `back_attack`, `psi_attack`, `threaten`, `scared`, `smelling` |

**Senses, habits, mind and parts.** All of them are `on` or `off` but `mind`, `drive`, `made_of` and the last four.

| Row | Says |
|---|---|
| `mind` = `<species>` | the states it has and the skills it chooses between (above). A mind that needs what the mutant lacks - `dog` the part `pack_scenes`, `bloodsucker` the part `vampirism`, `psy_dog` the part `phantoms`, `chimera` a jump - gives way to `cat`, the plainest, and the log says so |
| `drive` = `<drive>[, <drive>]` | how its body moves; it begins with the first one: `walk` (when not said) goes on foot; `hover` hangs over the ground it goes by, now higher, now lower, and neither doors nor movers stop it: `Height_Min`, `Height_Max` (metres), `Height_Change_Velocity`, `Height_Change_Min_Time`, `Height_Change_Max_Time` (ms) of the section. A poltergeist hovers. `climb` goes over walls and ceilings ("One that climbs" below), `fly` through the air ("One that flies" below) |
| `sense.sight`, `sense.hearing`, `sense.scent` | the last one tells it an enemy near by; all are `on` |
| `drags_corpses` | takes a corpse to a quiet place before it eats |
| `lies_in_wait` | may wait for an enemy in cover |
| `stands_ground` | does not go home from an enemy it cannot reach |
| `guards_home` | an enemy at hand rouses its pack to defend the home |
| `charges` | may choose the skill `lunge` (`RunAttack_PathDistance`, `RunAttack_StartDistance` of the section) |
| `walks_only`, `keeps_level`, `aimed_at_centre` | walks where others run; does not lean with the slope; others aim at its middle, not at its head |
| `controllable` | a controller may take it |
| `made_of` = `<part>[, <part>]...` | does what these parts do and no others, in this order; the rows of single parts, `part.<part>` = `on` or `off`, go over it |
| `part.fake_death` | falls as if dead when shot, and gets up again: `FakeDeathCount`, `StartFakeDeathHealthThreshold`, the motions `fake_death_<0..3>_<0..2>` |
| `part.heavy_step` | the ground shakes as it walks: `step_effector_time`, `step_effector_amplitude`, `step_effector_period_number` |
| `part.stomp` | its threat is a blow at the ground: `HugeKick_...`, `sound_threaten_hit`, `sound_threaten_start`, `threaten_effector` |
| `part.wings` | swerves in the air as it is shot at. With `drive = walk, fly` it lives on the ground and takes wing for a place `wings_from` metres away (25) or farther, and for one no way of the ground leads to; near its end it comes down |
| `part.swoop` | falls out of the air on an enemy it sees ("One that flies" below) |
| `part.veil` | hides from its enemy: farther than `partial_visibility_radius` it is not to be seen at all, nearer it wears the model `Predator_Visual`, within `full_visibility_radius` it is itself (metres; each look holds for `visibility_state_change_min_delay` ms at least): `Velocity_Invisible_Linear`, `Velocity_Invisible_Angular`, `Particle_Invisible`, `Sound_Invisibility_Change_State`. A script leads it by `force_visibility_state`, `get_visibility_state`, `set_vis_state` and `set_invisible` |
| `part.vampirism` | having struck the player often enough on the run, seizes him and drinks (the state `Vampire_Execute` of the mind `bloodsucker`): `Vampire_Want_Speed`, `Vampire_GainHealth`, `Vampire_Distance`, `Vampire_Sufficient_Hits`, `vampire_effector`, `Sound_Vampire_Grasp`, `Sound_Vampire_Sucking`, `Sound_Vampire_Hit`, the motions `vampire_<0..2>` |
| `part.critical_blows` | with the chance `critical_hit_chance` (0.25) a blow of it throws ten times as hard |
| `part.carry_off` | sent by the script's `bloodsucker_drag_jump`, takes a body in its jaws and leaps away with it (the mind `bloodsucker`), by the motions `boloto_attack_link_bone` and `boloto_jump_...` unless it has a leap of its own; `off_collision` lets it pass through bodies |
| `part.alien_view` | the script's `set_alien_control` shows the player the world by its eyes: `vampire_effector`, `Sound_Alien` |
| `part.phantoms` | while it has an enemy, sends copies of itself at him, and they go when it loses him: `phantom_section` (`psy_dog_phantom`), `Phantoms_Count`, `Time_Phantom_Respawn` (ms), `Min_Phantoms_Count` - with fewer the mind `psy_dog` hides -, `aura_effector` - the picture before the player's eyes near it, while he and the copies know of each other |
| `part.phantom` | is such a copy: not there until it faces the enemy, appears with a leap, and is gone with his first hit or 30 m from its master; without a master it does not stay at all: `appear_effector`, `particles_appear`, `particles_disappear`. The `class` of its section is the one of `psy_dog_phantom`, which the simulation keeps nothing of |
| `part.mind_control` | takes over the monsters it meets as enemies, no more than `Max_Controlled_Count` at once: they join its team, follow it and tell it whom they fight. It takes those that are `controllable` |
| `part.friends` | never fights the people of the communities `Friend_Community_Overrides` and what is of the sections `friend_sections` (`stalker_zombied` where the line is missing) |
| `part.psy_grip` | seizes the player from afar, draws his sight to its face and strikes: `tube_damage`, `tube_condition_see_duration`, `tube_condition_min_delay` (ms), `tube_condition_min_distance` (m), `Control_Hit`, `sound_control_hit`, `sound_tube_prepare`, `sound_tube_start`, `sound_tube_pull`, `sound_tube_hit_left`, `sound_tube_hit_right`. The model has the motions `psy_attack_0` to `psy_attack_3` |
| `part.exhausting_blows` | its blow takes `stamina_hit` of the player's stamina, and with less than that left he drops what he holds |
| `part.shield` | raises a shield that no hit goes through (the mind `burer`): `shield_time`, `shield_cooldown` (ms), `Particle_Shield`, `shield_keep_particle`, `shield_keep_particle_period` |
| `part.gravi_wave` | sends a wave that throws things about and strikes the enemy (the mind `burer`, or the script's `burer_set_force_gravi_attack`): `Gravi_...`, `Particle_Gravi_Wave`, `Particle_Gravi_Prepare`, `sound_gravi_wave`, `sound_gravi_attack` |
| `part.telekinesis` | holds things in the air and throws them (the mind `burer`): `Tele_...`, `Particle_Tele_Object`, `sound_tele_hold`, `sound_tele_throw`, `sound_tele_attack` |
| `part.disarm` | where the section has `anti_aim_effectors`, a player caught aiming at it pays for the weight of his weapon with his stamina, and drops it when he has little: `weight_to_stamina_hit`, `weapon_drop_stamina_k`, `weapon_drop_velocity` |
| `part.unseen` | nobody sees it alive, and it hurries after its enemy at a speed of its own: `Velocity_Invisible_Linear`, `Velocity_Invisible_Angular`. Particles and a sound tell where it is: `Particles_Hidden`, `Particles_Idle`, `Sound_Idle`, and `Particles_Damage` at a wound, `Particles_Death` at its death. Its corpse is seen and falls to the ground, unless the row `unseen_corpse` is `on` |
| `part.detection` | feels the player by how fast he moves, the nearer the better, and forgets him while he is still: `detection_far_range` (m), `detection_near_range_factor`, `detection_far_range_factor`, `detection_speed_factor`, `detection_loose_speed` (a second), `detection_max_level`; over `detection_fly_around_level` it comes at him, over `detection_success_level` it has found him. `detection_pp_effector_name` is the picture before his eyes. The script calls `poltergeist_set_actor_ignore` and `poltergeist_get_actor_ignore` answer for any mutant with the part |
| `part.flying_things` | once it has found the player (without the part `detection`: while he is its enemy), things near by rise into the air and fly at his head, whatever its mind does: `Tele_Distance`, `Tele_Find_Radius`, `Tele_Object_Min_Mass`, `Tele_Object_Max_Mass`, `Tele_Object_Count`, `Tele_Object_Height`, `Tele_Wait_Time`, `Tele_Hold_Time`, `Tele_Fly_Velocity`, `Tele_Collision_Damage`, `sound_tele_hold`, `sound_tele_throw`... |
| `part.flames` | once it has found him in the same way, flames strike at him out of the air: `flame_...`, `flames_count`, `flames_delay`, `flame_sound` |
| `part.glow` | sheds light, from the bone `light_bone` (`bip01_head`): the keys `light_...` of a lamp |
| `part.pack_scenes` | sits, sniffs, digs and howls as a dog does; the section may name the motions: `scene_howl = <motion>` |
| `strength` = `<number>` | how strong people take it to be when they weigh a fight (a man in light armour with a rifle is 1), instead of the strength `[ai_morale_monsters]` gives its class |
| `snow` = `<foot radius>, <body radius>, <belly height>[, <reach>[, <pack>]]` or `none` | what it leaves in the snow, instead of what `[snow_deformers]` gives its class: metres and kg/m3 |
| `remembers` = `<ms>` | so long it knows of an enemy it hears nothing more of (20000) |
| `repath` = `<ms>` | for each metre to its enemy it goes by a found way so much longer |

**One that climbs.** With `drive = climb` a mutant goes over walls and ceilings as others do over the ground. Its mind
sends it where it would send any other, and when no way of the ground leads there it finds one up a wall, over a roof or
along a ceiling, round the edges between them. What bears it is level ground to it: it turns, strikes, leaps and stands on
its feet by the surface it is on, sees and is hurt as ever. Off a ceiling it lets go and falls on its feet, and so it does
when what it held on to is gone; killed there, it falls. Whom it meets on a wall it pushes and is pushed by as on the
ground, and a thing that moves carries it along; its ways, though, lead over the level alone. A restrictor closes to it
what is above the ground it closes. Water and what a body goes through bear nobody.

```ini
[my_crawler]:m_tushkano_e
creature = tushkano
drive = climb
motion.jump_glide = fall_, still
replace.falls.stand_idle = jump_glide
climb_radius = 0.4
climb_by_choice = true
climb_leap = 6
```

| Key of the section | Says |
|---|---|
| `climb_radius` | metres: the ball it goes over the level as (half of the height of its box `ph_box0_size`), from 0.15 to 1.5. Those of about one size share their ways, so few sizes on a level cost less than many |
| `climb_wall`, `climb_ceiling` | what a metre of a wall (1.2) and of a ceiling (1.5) is worth to it against one on the ground: the more, the farther round it goes to keep off them |
| `climb_edge` | metres a turn round a right angle is worth (0.5) |
| `climb_drop` | the deepest it lets itself fall on its way, metres (4; 6 at most; 0: never) |
| `climb_by_choice` | `true`: it leaves the ground also where the ground leads to where it goes |
| `climb_leap` | metres: it leaps so far from one surface to another to cut its way short (0: never). The leaps of its attacks do not depend on the key |

**One that flies.** With `drive = fly` a mutant goes where its mind sends it straight through the air: round what
stands there and past the others in it, high on its way and low at the end of it, where it fights as it would on foot.
Its states, its senses and its speeds stay what they are - a run is flown at the speed of its run -, a restrictor binds
the places it goes to and not what it flies over, and its leaps need the ground.

```ini
[my_harpy]:m_dog_e
creature = dog
drive = walk, fly
part.wings = on
part.swoop = on
motion.misc_action_00 = fly_, run
motion.misc_action_01 = fly_, still
motion.upper_walk_fwd = glide_, run
replace.flies.run = misc_action_00
replace.flies.stand_idle = misc_action_01
replace.glides.run = upper_walk_fwd
fly_speed = 14
swoop_distance = 12, 45
swoop_delay = 6000, 12000
swoop_damage = 0.4
```

| Key of the section | Says |
|---|---|
| `fly_speed` | its fastest on the level, m/s (10); it falls on an enemy half as fast again |
| `fly_slowest_speed` | m/s (0: it can hang in one place); with it, it circles where another would hang |
| `fly_thrust` | how hard it speeds up and slows down, m/s2 (8) |
| `fly_turn` | how fast it turns, radians a second (2.5); at speed no faster than its lean and its wings bear |
| `fly_height`, `fly_low_height` | metres over the ground on its way (6) and at the end of it (1.2) |
| `fly_sound` | a sound event that plays while it is in the air; its numbers are `speed` and `climb` (m/s) and `load`, the effort, from 0 to 1 |
| `perch_range` | metres (0: never): with nothing to do for a while it sits down on a free perch of the level so near ("Ways over a gap") and flies up as soon as it is to go somewhere |
| `swoop_distance`, `swoop_delay` | how far the enemy is for an attack (`<least>, <most>`, metres) and the time from one to the next (`<least>, <most>`, ms) |
| `swoop_damage`, `swoop_impulse` | the power of the blow, as in the rows of its attack motions; how hard it throws (100) |
| `swoop_height`, `swoop_angle`, `swoop_reach` | over the enemy as it begins, metres (12); of the dive, degrees (40); how near it strikes, metres (2) |
| `sound_swoop` | its cry as it begins |

## Night vision

The night vision devices are drawn by the renderer as image intensifiers (1.7.0): the light of the scene is amplified
before the first tone curve, so the dark carries detail instead of a brighter 8-bit black, the automatic exposure is
the tube's own limit, and the finished picture takes the phosphor's colour, its ceiling, a grain that grows with the
dark, a vignette and a tamed glow round the lamps (`da_night_vision.h`, both `combine_2`). A device switched off costs
nothing.

- **Nothing changes for scripts.** A device is the post-process effect it starts, whoever starts it: the torch of the
  engine, `level.add_pp_effector`, `level.add_complex_effector`. `configs\dead_air_x64_night_vision.ltx` has a section
  per effect name (`nightvision_1.ppe` is `[nightvision_1]`); an effect named there is drawn as a tube, with the
  effect's own factor, and its `.ppe` colours are left out. **An effect without a section is what its `.ppe` says**, a
  mod's own night vision included.
- **A mod adds devices or tunes these** with a file `configs\night_vision_<name>.ltx`: a section per effect name, only
  the keys that differ.
- **`nightvision_sect` of an item's section names the vision it brings** (the section of its effect): of a helmet, of a
  suit, and of a device of the class of the torch (`TORCH_S`) in the slot of night vision devices, which is asked last.
  That slot is the 28th: the device says `slot = 27`, and `[inventory]` needs the lines `slot_persistent_<N>` and
  `slot_active_<N>` up to it. `disabled_maps` of the device that is switched names the levels it does not work on; without
  the line it works on all of them. A
  helmet, a suit or a device taken off switches the vision off.

| Key | Meaning |
|---|---|
| `gain` | times the light of the scene, 1..16 |
| `tint` | the phosphor's colour `r, g, b`: the hue counts, the brightness is the gain's |
| `colour` | the share of the scene's own colour that comes through, 0..1 |
| `limit` | the brightest the phosphor gets before the display curve |
| `noise`, `vignette`, `halo` | the grain, the dark corners, the share of the glow round lamps, 0..1 |
| `disturbance` | how much an emission or a psi field tears the picture, 0..1 |

- `[interference]` of the same files names the effects that disturb a tube, `<effect> = <strength 0..1>`: while one runs
  over a worn device, rows of the picture slip and its light flutters.
- The amplification is part of the exposure, which the engine meters in compute (`da_exposure_adapt.cs`): from 1.7.0 the
  stock `bloom_build.ps`, `bloom_filter*.ps` and `bloom_luminance_*.ps` take no part in it, a mod's copy of them
  included. The exposure answers to `r2_tonemap_middlegray`, `_adaptation`, `_lowlum` and `_amount`.

## Wet clothing, streaks on walls and the glint of wet ground

What the rain does to things beside the ground (`r__wet_detail`, by the preset: 0 on Minimum, 1 on Low, 2 from Default
on; all of it off with `r3_dynamic_wet_surfaces`):

- **1: characters, corpses, weapons and items** are wet by their own exposure and not by the full-screen layer. The
  engine keeps a wetness per object (`CROS_impl::update_wetness`): it rises within half a minute in the rain, as far as
  the rays to the sky over the object are open, and dries over five minutes. Cloth darkens by its porosity (the
  material of the texture), takes a sheen, and drops stand on it in the bind pose of the model, so they move with the
  sleeve. The code is `da_wet_model.h`, taken in by `deffer_base_*.ps` under `DA_MODEL_WET` and by `deffer_pbr.ps`; the
  models mark themselves with a stencil of 3 and `rain_patch_normal.ps` leaves them out. A mod's copy of a
  `deffer_base_*.ps` still draws its models, dry, and so does a model's vertex shader that writes no `bind` (the bind
  pose, `w` how wet the object is); a model shader of a mod's own (`.s`) with the stencil reference 1 stays
  with the full-screen layer.
- **2: walls** (`da_wet_walls.h`, in `rain_patch_normal.ps`) take the rain in streaks, are damp at the foot where open
  ground meets them - under a roof's edge too - and the ground under a roof's edge is wetter and carries more rings.
- **2: the glint** (`da_wet_glint.h`): a film of water adds a second, narrow highlight of the sun, the moon and the
  lamps to what lies under the open sky. It is part of `da_spec_ggx` (`lmodel.h`), so every light that uses the light
  model has it. The film is gone about a minute after the rain. The ground under a stand of grass holds no
  film of its place (`da_wet_litter`, `da_wetness.h`): its passes write no gloss there while it is wet, and a surface without gloss
  takes neither the layer's shine nor the glint.
- `r__puddles_force 1` shows all three at once, without a rain.

## Local exposure

A dark room and the bright doorway of one frame each get a gentler exposure of their own (`r__local_exposure`, by the
preset: 0 on Minimum and Low, 1 from Default on). A 90-line picture of the frame's logarithmic luminance and its
variance is blurred and read by both `combine_2` (`da_local_exposure.h`): surroundings more than about a stop darker
than the frame's mean are lifted, at most by 0.75 of a stop, brighter ones held back by 0.45 at most; across a strong
edge a pixel answers for itself, so there is no halo. The automatic exposure is untouched, a dark frame - night, a
cellar - is not lifted, and a worn night vision device takes the effect away.
