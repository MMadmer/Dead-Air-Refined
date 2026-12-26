# Source lineage and attribution

Dead Air: Refined is an independent derivative project maintained by MMadmer.
It is not presented as an engine implementation created from an empty codebase.

## Engine foundation

The engine of Dead Air: Refined is named **Grizzly**. The name is the
project's own and covers what the engine reports about itself - the log banner
and file name, the crash dialog, the settings file, the shader cache, the
packaging metadata. It does not restate authorship: the foundation, and the
history below, remain what they are.

That foundation originates from the
[OpenXRay `xray-16`](https://github.com/OpenXRay/xray-16) project. Development
of the Dead Air port began from upstream commit:

```text
29030f81b137f6ea5365b3d71f2b588490832f5b
```

The corresponding upstream source and its complete authorship history remain
available at:

```text
https://github.com/OpenXRay/xray-16
```

The local Git remote named `upstream` points to this repository.

`ENGINE_SURFACE.md` measures the distance from that commit: what this project
has rewritten, what is still byte-for-byte upstream, and which of the untouched
code actually runs. It is the factual backing for any statement about how much
of this engine is its own, and the map for where performance work has room.

## Dead Air source reference

Lanforse provided the surviving unfinished Dead Air 1.0 source tree together
with its matching early CoC x64 engine baseline. Refined used the pair as a
comparative reference to isolate Dead Air-authored changes, with the released
0.98b binary/decompilation retained as the compatibility authority. The CoC
x64 tree was not imported as Refined's engine foundation.

## Refined history

The public Dead Air: Refined history records project-specific release states.
It does not duplicate thousands of upstream commits as if they were changes
made directly to Refined. This keeps the Refined contributor list scoped to
people who contribute to this project while retaining explicit and verifiable
source provenance.

## Reference integrations from DeadAir-x64/DeadAir-Engine-x64-OpenSource

The independent x64 port at
`https://github.com/DeadAir-x64/DeadAir-Engine-x64-OpenSource` (MIT-licensed
OpenXRay derivative) was audited at commit
`50316f59ad62f595e7d5c6bd2f6ea025027d8285`, and selected solutions were
re-implemented in Refined in target-native form (designs adapted, code
rewritten, comments and diagnostics replaced; nothing was merged wholesale):

- fixed-map node destruction on storage growth — from `f2a431a3`
  (`src/xrCore/Containers/FixedMap.h`);
- patrol-path alias ownership and duplicate-name release — from `f2a431a3`
  (`src/xrAICore/Navigation/PatrolPath/patrol_path_storage.*`);
- invalid physics pose containment in bone callbacks — from `b0b6119b`
  (`src/xrPhysics/PHElement.*`), diagnostics reworked to per-element state;
- local shadow-light budget with actor-torch privilege and admission
  hysteresis — from reference HEAD `r2_R_render.cpp`/`Torch.cpp`, with an
  unshadowed-export demotion layout; admission is per shadow-map face, so a
  shadowed point light spends six slots; parity default
  (`r__light_shadow_budget 0`);
- middle/far sun cascade cache — from `06654c8a`
  (`render_phase_sun.cpp`), parity default (`r__sun_cache_ms 0`);
- loose per-particle overrides through the VFS — from `48f732bb`
  (`src/xrEffects/Classic/Definitions.*`, `src/xrEngine/EffectStage.*`), no default content shipped;
- Lua call audit tooling concept — from `00e210a8`, re-implemented as
  `tools/compat/lua_call_audit.py` on top of Refined's lua_help inventory;
- shader-script exception containment — from `c6ac5075`
  (`ResourceManager_Scripting.cpp` family, new `ResourceManager_ScriptGuard.h`);
- 3D fluid volume level ownership — from `c6ac5075` (`r2_loader.cpp`, `Renderer.h`);
- lazy thread-safe space-restriction borders — from `e5f89e48`
  (`space_restriction_*`), composition-initialize and inside() fixes added;
- exact indexed nearest level-graph vertex — from `e5f89e48`
  (`level_graph.*`), CSR index with load-time validation and a stricter bound;
- character description cache prewarm — from `825af97c` (`xrgame_dll_detach.cpp`);
- sustained path-failure backoff — from reference HEAD `level_path_builder.h`,
  with two reference defects fixed (overlong suppression, wait-flag stall); now the patience of `Nav::Agent`;
- NPC post-combat hot paths — from `633aed54`: distant foot-IK gate
  (`ph_ik_dist`, parity default 0), dead-object visibility throttle
  (`ai_dead_vision_ms`, authorized default 1000 ms), exact visual-memory
  config cap (restores 0.98b parity); squad distribution dedupe rejected as
  not behavior-preserving;
- deferred ALife release by ID — from `c025a7db`
  (`alife_switch_manager.*`, `alife_update_manager.cpp`,
  `alife_simulator_script.cpp`);
- ALife/client hardening safe subset — from `80311074`: level-changer
  cross-table guard, squad roster packet bounds, net_Unregister ID-reuse
  check, camera-effector removal reentrancy, attachment-owner bone/visual
  guards; the reference's `m_da_alive` liveness marker and periodic registry
  sanitizer are rejected by design;
- script bone and monster community guards — from `49c3dde0`
  (`script_game_object.cpp`, `monster_community.cpp`), community fallback
  kept at the documented no-community state instead of the reference's
  first-known-community substitution;
- hardware grass instancing — from `a262ee42` (`DetailManager_VS.cpp`,
  `dx11DetailManager_VS.cpp`, detail vertex shaders): one stored mesh copy
  replicated by DrawIndexedInstanced instead of 61 baked copies; shaders
  rebuilt on the vanilla Dead Air base extracted from `configs.xdb0`;
- OpenGL renderer removal — layout from `71011c8d` (build/link/module
  plumbing; the sources stayed in the tree until 1.7.0 deleted them);
- local-light visibility stabilization — from `a2373dfe`: screen-edge-clipped
  volumes are treated as visible, OMNIPART faces measure the parent
  point-light sphere, and a light goes out only after three misses in a
  row. The rules hold in the test over the depth pyramid that stands in
  for the occlusion queries since 1.7.0 (`LIGHT_VOLUMES.md`, section 9);
  the reference's water stencil rework and
  its shadow-visibility begin(graph_id) removal are not applicable here;
- temporal upscaler renderer — read and refused, no code adapted
  (`docs/dead-air/history/VULKAN_PROGRAM.md`).

Additional adaptations recorded in the reference-integration final report are
attributed the same way: design from the named reference commit,
implementation rewritten for Refined.

## Content asset provenance

Since 1.4.0 the binary assets Refined authors or borrows no longer live in this
repository. They are published as content bundles from
`https://github.com/MMadmer/Dead-Air-Refined_Assets` and are authored from
`source/gamedata/` in that repository's working copy. Moving them out did not
move their provenance, which is recorded here, because this is the file that
owns provenance for everything Refined ships.

The 1.4.0 content set is 40 files:

- **The 3D PDA** — `meshes/dynamics/devices/dev_pda/`,
  `meshes/dynamics/weapons/` (the PDA hands rig and its `.omf`; since 1.6.8
  the rig and its texture `textures/act/act_arm_3.*` are gone and the `.omf`
  is on the DA hands rig, see ASSET_CREDITS.md),
  `anims/camera_effects/weapon/pda_*.anm`, `sounds/items/pda/`,
  `sounds/detectorshud/detector_draw.ogg`, `textures/item/item_kpk*`,
  and the `textures/ui/ui_deadpda*` and
  `textures/ui/ui_pda_loadscreen*` sequences. All from the Gunslinger mod,
  taken as assets and re-authored into this engine's shader dialect; the port
  itself is described in the 3D PDA work and its shaders are ours. Attribution
  to the Gunslinger team stands in the project README's credits.
- **The vegetation rustle voices** — `sounds/dead_air_x64/grass_rustle.ogg`
  and `leaves_rustle.ogg`, added in `59fa0baed`. Unattributed recordings with
  no author to credit; nothing to list here beyond the fact that they are ours
  to ship. Grass is downmixed to mono so it positions in 3D.

Everything else that ships is either the base game's own data, the
compatibility archive's configs and shaders (which are ours and stay in this
repository because they are version-coupled to the engine), or content the
player already had.

## Attribution

Original copyright notices, dependency licenses, submodule histories, and
third-party acknowledgements remain part of the source distribution. The
project README also identifies OpenXRay as the engine foundation and credits
the Dead Air developers and community, including Lanforse for preserving and
sharing the surviving source reference.
