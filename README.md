# Dead Air: Refined

Dead Air: Refined is a comprehensive technical update for Dead Air 0.98b. The
project provides a native 64-bit runtime for Windows and Linux, improves stability and
performance, modernizes the engine dependency stack, and adds integrated
installation, diagnostics, bug reporting, and automatic updates.

Current release: **1.7.1**

Game: **Dead Air 0.98b or Dead Air Revolution II**; without one the installer
downloads Dead Air 0.98b itself

Supported platforms: **Windows 10 or later, x64**, and **Linux, x86-64** (see [`LINUX.md`](docs/dead-air/LINUX.md))

Graphics: **a GPU with Vulkan 1.3 and a current driver** (see
[System requirements](#system-requirements))

The installer lays Refined over an existing game, or makes a whole installation
in an empty folder: the files of Dead Air 0.98b, byte for byte, and Refined over
them. Neither they nor Refined's own assets are inside the installer: they are
published separately and fetched during installation, so an installation always
holds exactly the content its version declares.

## Project lineage

Dead Air: Refined is an independent derivative project maintained by MMadmer.
Its engine is called **Grizzly**, and that is the name it reports in logs,
diagnostics and packaging. The foundation it descends from is the
[OpenXRay `xray-16`](https://github.com/OpenXRay/xray-16) project, with the
initial Dead Air port derived from upstream commit
[`29030f81b137f6ea5365b3d71f2b588490832f5b`](https://github.com/OpenXRay/xray-16/commit/29030f81b137f6ea5365b3d71f2b588490832f5b).

The Refined repository maintains its own release history because it targets a
specific game, runtime, installer, update service, diagnostics stack, and
compatibility contract. Upstream authorship is preserved through the linked
source history, copyright notices, and third-party licenses rather than being
represented as Refined-specific contributions.

See [`docs/dead-air/UPSTREAM.md`](docs/dead-air/UPSTREAM.md) for the complete
provenance statement, and
[`ENGINE_SURFACE.md`](docs/dead-air/ENGINE_SURFACE.md) for the measurement
behind it: what this project has rewritten, what is still byte-for-byte
upstream, and where the untouched code that actually runs is.

## Highlights

- Native AMD64 executable and runtime libraries without the 32-bit address-space
  limit.
- Compatibility with existing Dead Air XDB archives, loose `gamedata` overrides,
  save files, Lua addons, JSGME workflows, and the standard directory layout.
- Optimized loading, archive access, texture processing, geometry upload, save
  decompression, and runtime lookup structures.
- Expanded multicore execution for independent AI, pathfinding, physics,
  particle, sound, and renderer work.
- Updated third-party libraries and a warning-clean x64 `Release` build.
- Improved windowed, borderless, and exclusive-fullscreen display modes.
- One renderer, Vulkan 1.3, with pipeline libraries, a persistent pipeline
  cache and a thread of its own that records the GPU's commands.
- Vertical sync off, on or adaptive, without the frame-rate loss it used to
  cost below the monitor's refresh rate.
- Bloom rebuilt as a pyramid, a tight core and a wide halo round bright light,
  fire and muzzle flashes, and motion blur as an option of its own that follows
  moving objects and leaves the weapon sharp.
- Volumetric sunlight in a froxel volume: shafts through crowns and windows that
  follow every shadow cascade and the clouds, haze that deepens with distance
  and drifts with the wind, at a third of the old shafts' cost.
- Physically based specular on every surface (GGX, Fresnel, an environment
  BRDF): highlights in the light's own colour, wet ground that mirrors the sky.
- Variable rate shading on the High and Extreme presets, on GPUs that support
  it.
- Hardware ray tracing in its own "RTX" section of the video options:
  reflections on water, puddles and glossy or wet surfaces, sun shadows and
  ambient occlusion, with three quality levels. No quality preset turns it
  on; it needs a GPU with hardware ray tracing (GeForce RTX, Radeon RX 6000
  and newer, Intel Arc).
- AMD FSR, NVIDIA DLSS / DLAA and Intel XeSS upscaling (on supported GPUs),
  anti-aliasing as its own setting (off, FXAA, SMAA, TAA), and frame
  generation through AMD FSR or NVIDIA DLSS (2x to 6x).
- Human NPCs that perceive and communicate like people, without cheating:
  each stalker knows only what it saw, heard or was told, needs time to spot
  you, and passes news by voice, radio and hand signals with a delay and a
  rough position. Factions and ranks fight by their lore and their weapons,
  fall back, scatter or surrender when losing, and search for you when they
  lose contact.
- A Zone that lives without the player: people have work, a home, a day and an
  aim, factions hold places and fight for them, beasts hunt by their own hours,
  and the shelves of traders, the news and the calls for help follow what really
  happened.
- One interface in every window and the HUD, drawn by a shader, sharp at any
  resolution and scale and usable from a gamepad throughout.
- Trees and shrubs of the Zone's real species as SpeedTree models, with their
  year from bud to bare branch.
- Items that hold items, for the game's containers and for those of any mod, and
  a language added by one folder of texts.
- Engine-native anonymous diagnostic reports and a bug-report form available in
  both the main menu and the in-game menu.
- Automatic update checks against GitHub releases, verified update archives,
  download progress, restart-based installation, and automatic cleanup.
- Versioned content bundles pinned to the game version and verified by hash at
  every start: an installation is either complete or reported as broken, with a
  repair that re-fetches exactly what is missing.
- One installer for an existing game and for an empty folder. It fetches and
  verifies everything before it changes anything, and restores the original
  32-bit runtime during removal.

Development and validation rules are defined in
[`PROJECT_RULES.md`](PROJECT_RULES.md). Technical specifications are available
in [`docs/dead-air`](docs/dead-air).

## System requirements

- Windows 10 or later, x64. What the package for Linux needs is in
  [`LINUX.md`](docs/dead-air/LINUX.md).
- A graphics card with Vulkan 1.3 and a current driver: NVIDIA GeForce GTX 750
  and newer, AMD Radeon RX 400 and newer, or Intel HD Graphics 500
  (6th-generation Core) and newer. The renderer needs dynamic rendering,
  synchronization2, timeline semaphores, host query reset, scalar block layout,
  BC texture compression and format-less storage images; NVIDIA Kepler, AMD
  GCN 1-3, Intel graphics before Skylake and very old drivers lack them.
- Remote desktop sessions and virtual machines usually provide no Vulkan.

On a computer without them the game shows a window at the start that names the
graphics card and asks for a driver update from the card maker's website.

## Installation

Download only one release asset. Most users need
`Dead-Air-Refined-<version>-Setup.exe`; it supports both first-time installation
and manual upgrades from an earlier Refined version, and it is the only asset
that installs content on a machine that has none. Use
`Dead-Air-Refined-<version>-Update.zip` when you prefer to upgrade an
existing Refined installation by hand: extract it into the game root and
replace the existing files. It carries the runtime and the content manifest but
not the content itself, so it can upgrade an installation that already has its
bundles; extracted into a folder Refined was never installed into, it produces a
game that knows what content it is missing and offers to fetch it, not one that
is ready to play.
The built-in updater downloads on its own what the new version changed. You do
not need more than one file. The package for Linux is
`Dead-Air-Refined-<version>-Linux.tar.gz`
([`LINUX.md`](docs/dead-air/LINUX.md), "Installation").

1. Close the game and any tools that may keep its files open.
2. Download `Dead-Air-Refined-<version>-Setup.exe` from the latest release.
3. Select the root directory of Dead Air 0.98b or Dead Air Revolution II, the
   one containing `xrEngine.exe`, `fsgame.ltx`, and the `database` directory.
   Without either of them select an empty folder: the installer downloads the
   game itself as well.
4. Let the content download finish. It runs before anything on disk is
   changed, so cancelling it leaves the installation exactly as it was, and
   what was already downloaded is kept and reused on the next attempt.
5. Complete the wizard and start the game normally.

The installer updates both an original 32-bit installation and an earlier
Dead Air: Refined installation. An installation consists of three parts:

- the x64 runtime in the game root;
- `database`, holding the game's own archives, the Refined compatibility
  archive, and the content bundles for the installed version;
- `.dead-air-x64`, holding the content manifest that pins this version to its
  bundles, the download cache, the file lists the installer and the updater
  maintain, and a backup of the original 32-bit runtime.

Those are the only places inside the game folder the installer writes; outside
it, it creates Start-menu shortcuts, an optional desktop shortcut, and the
standard Windows uninstall entry, all of which the uninstaller removes. The
archives of a game that was there are never replaced, and `gamedata`, `appdata`, saves,
`MODS`, and JSGME state are left alone.

If content ever goes missing or is damaged, the game reports the installation
as incomplete, refuses to load a level, and offers to repair it from the main
menu. A repair downloads only what is missing and ends with a restart.

## Automatic updates

The game checks this repository once after the main menu appears. When a newer
stable version is available, the update dialog displays the installed version,
the available version, and the download size. Nothing is offered while the
installation's content is incomplete — the repair comes first.

Downloaded archives are validated by version, file manifest, size, and SHA-256.
After confirmation, the updater closes the game, snapshots the files it is about
to replace, replaces the runtime files, updates the maintenance utility, removes
its cache, and starts the updated game. The snapshot exists only to undo a
failed update and is deleted as soon as one succeeds.

Update archives never carry content bundles: content is versioned and verified
on its own. The integrated updater fetches the content the new version adds
beside the archive's files, and only what differs of either.

The installer remains the recommended option. The `Update.zip` asset can
also be extracted manually.

## Removal

`Uninstall Dead Air Refined.exe` removes Dead Air: Refined and restores the
original 32-bit runtime when its backup is present. It also removes the content
the installation downloaded: the bundles its manifest names, any bundle-shaped
file left over from an earlier revision, and the download cache. Anything it
cannot delete is reported by name instead of being quietly left behind.

An installation that downloaded the game itself removes the game's files too; a
game that was there before Refined stays.

Rolling back to an earlier Refined version is not offered. User saves,
configuration files, `gamedata`, `MODS`, and JSGME state are not removed.

## Bug reports and diagnostics

The main menu and in-game menu include an integrated bug-report form. A report
contains a title, a description, the exact Refined version, and, when selected,
an anonymous diagnostic archive.

Diagnostic archives exclude player identity, command-line data, environment
contents, save payloads, installation paths, and raw stack memory. They retain
the build identifier, module offsets, hardware and runtime information, sanitized
logs, and content metadata required to investigate a problem: the installed
content identifier, whether the installation is currently marked incomplete, the
mounted archives, and every bundle the engine refused to mount with the reason
it was refused.

A diagnostic archive can also be created without submitting a report by running
`session_report` in the game console. Reports are stored under
`$app_data_root$/session_reports`. After an unhandled crash, the next startup
opens the report form before any update notification and attaches that exact
anonymous crash report. Sending or declining it marks the crash as handled.

See [`docs/dead-air/DIAGNOSTIC_REPORTS.md`](docs/dead-air/DIAGNOSTIC_REPORTS.md)
for the report schema and privacy contract.

## Compatibility

Dead Air: Refined preserves the established content loading order and supports
packed and loose addons that use the standard `database`, `gamedata`, and `MODS`
paths. Existing 32-bit saves remain compatible.

Content bundles are ordinary archives in `database` and get no special
priority: loose `gamedata`, JSGME, and XMS modules override them, and so does
an archive that sorts after them. Verification looks at the bundle files
themselves and never at the paths a mod resolves, so overriding content does
not make an installation look broken. See
[`docs/dead-air/CONTENT_BUNDLES.md`](docs/dead-air/CONTENT_BUNDLES.md) for the
bundle and manifest contract.

Refined-specific persistent state is stored in one optional, forward-compatible
`.scov` companion. The original `.scop` and `.scoc` formats remain unchanged,
and unknown chunks are preserved across saves. See
[`docs/dead-air/SAVE_COMPATIBILITY.md`](docs/dead-air/SAVE_COMPATIBILITY.md).

Native 32-bit plugins and addons that replace engine executables or DLL files
cannot run inside the 64-bit process and require an x64 build.

## Building from source

Requirements:

- Windows x64;
- CMake 3.23 or newer;
- Ninja;
- Visual Studio Build Tools with the Desktop development with C++ workload;
- PowerShell 7 or Windows PowerShell;
- Git.

Build the runtime from the repository root:

```powershell
tools\build\build_x64.ps1
```

That is the whole procedure for a fresh clone. The wrapper initializes any
missing Git submodule, enters the environment of the MSVC toolset that
`tools\build\toolset.txt` names, and runs the canonical `windows-x64` CMake preset
with Ninja Multi-Config. Binaries land in `bin\x64\<configuration>`.

`-Configuration` selects `Debug`, `Dev` or `Release` (the default).
`-Clean` discards the build and output directories first; it
is only needed after changing CMake files, the toolchain, or dependencies, since
an ordinary rebuild is incremental and a repeated run does no work.

A Release build uses the profile of the game at work when the tree has one (`build\profile\xrEngine.pgd`, made by
`tools\build\train_profile.ps1` on a machine with the game installed). Without it the program is the same, only laid
out as the compiler guesses; a release is packaged only with the profile whose hash `tools\build\profile.txt` names.

`python tools/check.py` proves a change: every check of the repository, of which it runs those whose files changed.

A release is built in two steps, content first, because the installer refuses to
be built without a content manifest:

```powershell
tools\package\dead_air_x64_content_bundles.ps1 -SourceRoot <authored gamedata> `
    -BundleCache <bundle cache> -OutputManifest <manifest> `
    -PortVersion <version> -ReleaseTag <content tag> `
    -PreviousManifest <manifest of the last release>
tools\package\build_dead_air_x64_installer.ps1 `
    -ContentManifest <manifest> -PreviousReleases <folder of published Update.zip files>
```

The first script packs the authored content into bundles, reuses every bundle
whose files did not change, and writes the manifest that pins this version to
exactly those bundles; a bundle the last release published keeps its tag. The
second builds the compatibility archive, the installer, the manual archive and
the update pack against that manifest; the pack holds patches from the releases
of the folder it is given. The package for Linux is made of the same files after
it ([`LINUX.md`](docs/dead-air/LINUX.md)). Generated release files
are written to `artifacts` and are not tracked by Git.

The content release is published before the game release, and a published
bundle is never replaced or deleted: a bundle name carries the hash of its own
bytes, so overwriting one under that name makes every installed manifest wrong.
The publication rules are in [`PROJECT_RULES.md`](PROJECT_RULES.md); dependency
versions and compatibility pins are recorded in
[`docs/dead-air/DEPENDENCIES.md`](docs/dead-air/DEPENDENCIES.md).

## Project documentation

[`PROJECT_RULES.md`](PROJECT_RULES.md) holds the rules of development, testing, commits and releases;
[`TESTING.md`](docs/dead-air/TESTING.md) how a change is proved, and [`TEST_MATRIX.md`](docs/dead-air/TEST_MATRIX.md) by which
checks, [`TEST_RECORD.md`](docs/dead-air/TEST_RECORD.md) by which runs a person judges. What was planned, tried and refused is in
[`history`](docs/dead-air/history/README.md). `tools/check/docs.py` holds every document to the repository.

**Contracts**

- [`MODDING.md`](docs/dead-air/MODDING.md) — the compatibility contract for addons: XMS modules, content bundles and
  load order, loose files.
- [`XMS_ARCHITECTURE.md`](docs/dead-air/XMS_ARCHITECTURE.md) — the module system: layers, overlays, formats.
- [`CONTAINERS.md`](docs/dead-air/CONTAINERS.md) — items that hold items: what a container says of itself, who finds what
  lies inside, the calls for scripts.
- [`LOCALIZATION.md`](docs/dead-air/LOCALIZATION.md) — the languages of the game and of modules, their texts and rules.
- [`NQ_RUNTIME.md`](docs/dead-air/NQ_RUNTIME.md) — the quest graph runtime and its formats.
- [`RADIO.md`](docs/dead-air/RADIO.md) — the radios' music and the streamer mode.
- [`STORIES.md`](docs/dead-air/STORIES.md) — the stories people of the Zone write to each other, one file each.
- [`FONTS.md`](docs/dead-air/FONTS.md) — the fonts of the interface, their encodings and a module's own font.
- [`TEXTURE_MAPS.md`](docs/dead-air/TEXTURE_MAPS.md) — the texture maps of a material.
- [`SAVE_COMPATIBILITY.md`](docs/dead-air/SAVE_COMPATIBILITY.md) — original-save compatibility, extension chunks, the
  atomic transaction format.
- [`SAVE_SCRIPTS.md`](docs/dead-air/SAVE_SCRIPTS.md) — what the scripts save about a module.
- [`MOD_UPDATES.md`](docs/dead-air/MOD_UPDATES.md) — module metadata and the frozen module release contract.
- [`MOD_CATALOG.md`](docs/dead-air/MOD_CATALOG.md) — the catalog of the Mod Browser.
- [`AUTO_UPDATE.md`](docs/dead-air/AUTO_UPDATE.md) — the update archive and the client protocol.
- [`CONTENT_BUNDLES.md`](docs/dead-air/CONTENT_BUNDLES.md) — the content bundle, its manifest, delta and repair.
- [`DIAGNOSTIC_REPORTS.md`](docs/dead-air/DIAGNOSTIC_REPORTS.md) — the diagnostic archive and its privacy.
- [`DEPENDENCIES.md`](docs/dead-air/DEPENDENCIES.md) — dependency versions and build policy.
- [`UPSTREAM.md`](docs/dead-air/UPSTREAM.md) — source lineage and attribution.
- [`ASSET_CREDITS.md`](docs/dead-air/ASSET_CREDITS.md) — whose the assets are and under what terms.

**The engine**

- [`ENGINE_ARCHITECTURE.md`](docs/dead-air/ENGINE_ARCHITECTURE.md) — the architecture every change follows.
- [`ASSETS.md`](docs/dead-air/ASSETS.md) — how the game's data is read beside the picture: the lane of loaders, the stores of models and
  motions.
- [`DEVICES.md`](docs/dead-air/DEVICES.md) — the keyboard, the mouse, the gamepads and the outputs of sound: their threads,
  events and lags.
- [`ENGINE_SURFACE.md`](docs/dead-air/ENGINE_SURFACE.md) — what of the engine is this project's own and what is stock.
- [`DATA.md`](docs/dead-air/DATA.md) — what stands in the data of the engine and what in its code, and who owns a state.
- [`LUA_RUNTIME.md`](docs/dead-air/LUA_RUNTIME.md) — the collector, the JIT and the bindings.
- [`OPTIMIZATION_PLAN.md`](docs/dead-air/OPTIMIZATION_PLAN.md) — what was made faster, how it was measured and what
  was refused.
- [`SOUND.md`](docs/dead-air/SOUND.md) — the sound engine: mixing and placing, the rules of every kind of sounds, the device,
  the samples, the catalog and the check without a device.
- [`DEBUG_MENU.md`](docs/dead-air/DEBUG_MENU.md) — the debug menu.

**The game**

- [`NPC_AI.md`](docs/dead-air/NPC_AI.md) — the human NPC AI: senses, knowledge, tactics, morale, its data and Lua API.
- [`ITEM_DATA.md`](docs/dead-air/ITEM_DATA.md) — the keys of an item, by the code that reads them.
- [`ANIMATIONS.md`](docs/dead-air/ANIMATIONS.md) — the hands' animations.
- [`ANIMATION_STUDY.md`](docs/dead-air/ANIMATION_STUDY.md) — how far the present clips carry: motion matching and what goes round it.
- [`INTERFACE.md`](docs/dead-air/INTERFACE.md) — the windows, the HUD and the PDA: view models, what is kept between frames,
  the look and its themes, the gamepad, layouts, how a window is added.
- [`LIFE.md`](docs/dead-air/LIFE.md) — the life of the world: people, squads, factions, mutants, the day, goods, the age of the Zone
  and its speed; how it is decided, carried out, saved and tested.
- [`PDA_3D.md`](docs/dead-air/PDA_3D.md) — the PDA in the hands.
- [`PHOTO_MODE.md`](docs/dead-air/PHOTO_MODE.md) — the photo mode: its controls, its module and how a row, a weather or a pose is added.

**Rendering**

- [`VULKAN_RENDERER.md`](docs/dead-air/VULKAN_RENDERER.md) — the renderer: settings, upscalers, frame generation,
  streaming.
- [`ARCHITECTURE.md`](docs/dead-air/vulkan-native/ARCHITECTURE.md) — its tree, layers and rules.
- [`SHADERS.md`](docs/dead-air/vulkan-native/SHADERS.md) — its shaders.
- [`IMAGES.md`](docs/dead-air/vulkan-native/IMAGES.md) — its image library.
- [`MATH.md`](docs/dead-air/vulkan-native/MATH.md) — its four-wide mathematics.
- [`PERF_DESIGN.md`](docs/dead-air/vulkan-native/PERF_DESIGN.md) — where the frame's time goes, what was gained and
  what was refused.
- [`DOOM_STUDY.md`](docs/dead-air/vulkan-native/DOOM_STUDY.md) — a frame of DOOM Eternal, read.
- [`raytracing.md`](docs/dead-air/render-features/raytracing.md) — ray tracing.
- [`vrs.md`](docs/dead-air/render-features/vrs.md) — variable rate shading.
- [`CLUSTERS.md`](docs/dead-air/CLUSTERS.md) — clusters and automatic levels of detail.
- [`LIGHT_VOLUMES.md`](docs/dead-air/LIGHT_VOLUMES.md) — local lamps and their shadows.
- [`EFFECTS.md`](docs/dead-air/EFFECTS.md) — effects and crowds: the language, the library, scripts, fires, what they cost.
- [`FIRE_LIGHT.md`](docs/dead-air/FIRE_LIGHT.md) — the light of an open fire.
- [`VOLUMETRIC_LIGHT.md`](docs/dead-air/VOLUMETRIC_LIGHT.md) — the froxel volume of the light in the air: the sun's, the torch's
  and the lamps'.
- [`SPECULAR.md`](docs/dead-air/SPECULAR.md) — the specular model of the stock materials.
- [`SSR.md`](docs/dead-air/SSR.md) — screen-space reflections.
- [`OUTPUT_TRANSFORM.md`](docs/dead-air/OUTPUT_TRANSFORM.md) — the scene's linear light and the picture made of it.
- [`LIT_PARTICLES.md`](docs/dead-air/LIT_PARTICLES.md) — lit smoke, dust and steam.
- [`BLOOM_MOTION_BLUR.md`](docs/dead-air/BLOOM_MOTION_BLUR.md) — bloom and motion blur.

**Nature**

- [`VOXEL_TERRAIN.md`](docs/dead-air/VOXEL_TERRAIN.md) — terrain that can be dug.
- [`SEASONS.md`](docs/dead-air/SEASONS.md) — the seasons.
- [`SEASON_DATA.md`](docs/dead-air/SEASON_DATA.md) — their data.
- [`WEATHER.md`](docs/dead-air/WEATHER.md) — the climate.
- [`SNOW.md`](docs/dead-air/SNOW.md) — snow, the renderer's side.
- [`WINTER.md`](docs/dead-air/WINTER.md) — snow, the world's side.
- [`GRASS.md`](docs/dead-air/GRASS.md) — blade grass.
- [`TREES.md`](docs/dead-air/TREES.md) — trees.
- [`TREE_DATA.md`](docs/dead-air/TREE_DATA.md) — their data.
- [`TREES_TEXTURES.md`](docs/dead-air/TREES_TEXTURES.md) — their textures.
- [`SHRUBS.md`](docs/dead-air/SHRUBS.md) — shrubs.
- [`SHRUB_DATA.md`](docs/dead-air/SHRUB_DATA.md) — their data.
- [`VEGETATION_GOT.md`](docs/dead-air/VEGETATION_GOT.md) — the vegetation of Ghost of Tsushima, read.

## Credits

Dead Air: Refined is built on other people's work. Everyone below has code,
assets, or solutions in what ships here.

To the **Dead Air** developers, for the game and the systems this project
extends. To **Lanforse**, for preserving and sharing the surviving Dead Air 1.0
source reference. To the **Dead Air community**, for years of testing, addons,
research, and technical documentation.

To **[GSC Game World](https://www.gsc-game.com/)**, for the X-Ray Engine that
every fork here descends from.

To the **[OpenXRay](https://github.com/OpenXRay/xray-16)** team, for the engine
foundation this port is built on.

To the **[IX-Ray](https://github.com/ixray-team/ixray-1.6-stcop)** team, for
much of the current graphics stack and a long list of engine fixes — their
shader code and lookup data ship inside this build. Particular thanks to
**LVutner**, named in those shaders themselves.

To the **[Gunslinger](https://github.com/gunslingermod)** team, for the 3D PDA:
the models, animations, textures, sounds, and shaders it is built from come from
their mod.

To **[ambientCG](https://ambientcg.com)** and **[Poly Haven](https://polyhaven.com)**,
whose CC0 leaf, needle and bark scans the mod's own tree textures and seasons are
built from, and to GSC Game World for the CoP SDK's original texture sources.

To **Feel_Fried** (FDDA), **Mirrowel** (FDDA Enhanced Animations), **lizzardman** (Headgear Animations, FDDA Redone)
and **ZeburG** with the **MFS team** (bread and sausage animations), for the
first-person animations of the animation module; and to **DanesCrail**'s
DeadAir-x64 project for collecting them. Who made what, on what terms, is in
[`ASSET_CREDITS.md`](docs/dead-air/ASSET_CREDITS.md).

To **DanesCrail**, author of
**[DeadAir-Engine-x64-OpenSource](https://github.com/DeadAir-x64/DeadAir-Engine-x64-OpenSource)**
— an independent x64 port of the same mod — for solutions adopted here.

To **Jorge Jimenez** and the authors of
**[SMAA](https://github.com/iryoku/smaa)**, for the anti-aliasing library.

To **AMD** and the **[FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK)**,
for FSR upscaling and frame generation; to **NVIDIA** and
**[Streamline](https://github.com/NVIDIA-RTX/Streamline)**, for DLSS, DLAA,
DLSS Frame Generation and Reflex.

To **Microsoft**, for the
**[DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler)**,
which compiles the renderer's shaders to SPIR-V; and to the **Khronos Group**
and **LunarG**, for Vulkan and its SDK.

To **Manuel (ascii1457)** and **Screen Space Shaders for Anomaly**, for a
rendering technique reimplemented here.

To **Cromm Cruac**, **Peacemaker**, **Alundaio**, **DoctorX**,
**LostAlphaRus**, and **Andrey Fidrya (Zmey)**, whose gamedata scripts ship in
the compatibility overlay.

Dead Air: Refined also builds on a number of open-source libraries, listed with
their versions in [`DEPENDENCIES.md`](docs/dead-air/DEPENDENCIES.md). Individual
third-party components retain their respective copyright notices and licenses.

## License

Source-code licensing terms are provided in [`License.txt`](License.txt).
Third-party components remain subject to their own licenses.
