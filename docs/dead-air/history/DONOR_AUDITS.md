# Audits of other engines: what was not taken, and why

Two engines of the same origin were read for fixes and features. What was taken is in the code and in the documents of its
subsystem; this file keeps the refusals, so that nobody reads the same commits again. A path or a line named here is of the
day of the audit.

| Audit | Donor | Range |
| --- | --- | --- |
| August 2026, fixes and graphics | `ixray-1.6-stcop` | up to `9b69670053` |
| August 2026, graphics | `DeadAir-Engine-x64-OpenSource` | `239a785..7a8af8d` |
| December 2026, everything | `ixray-1.6-stcop` | `9b69670053..81d15db947`, 3592 commits |

## IX-Ray, August 2026: fixes

| Commit | Why not |
| --- | --- |
| `54fdfaa8f` a shared lock for the string pool | Looks up under one lock and inserts under another: another thread's cleaning removes the string in between. This is the fault that once showed names as garbage; ours holds one lock through both |
| `a72376c3d` (`policy.hpp`) `nil` accepted as 0 and false | Changes which overload every exported function resolves to, in silence, and the result goes into saves |
| `a11378b75` (`lua_game_object()`) `nil` in place of an assertion | Moves one clear failure into a hundred script callbacks that expect an object |
| `3e54386bb` a packet per object in a save | Another stream of `M_SAVE_PACKET`; ours checks the room before it writes |
| `935b6448b` a virtual `IReaderBase` | A virtual call per value read, on the hottest path of loading |
| `4c8636354` no pool for the spatial database's nodes | Nodes come and go with every cell crossed |
| `d34966c3e` (`item_manager.cpp`), `65081999f` | Faults: a condition that can never hold in place of a check; the wrong rectangle written |
| `2c2c16170` `r2_ls_squality` 1 to 6 | A budget of shadow maps changed under the name of a fix; it belongs to the presets |
| `d4c74b6a8` 32 constant buffers | The interface allows 14 per stage |
| `3dc635f09` 127 bones | Needs the donor's skinning shaders |
| `30832c945` strict order of particles | Would halve the brightness of additive effects as they were authored |
| `cd5474cd7`, `1e9b8c57d` hidden bones | Moves where shots land on models with hidden bones; the second has no visible effect |
| `c4beb4b94` with `cd78094dc` | The first alone lets the actor fall through the world; both change how a bloodsucker feels |
| `6696d4fce` items into a corpse's slots | A rule of the game, and Dead Air's scripts use it |
| `4f8e4e407` no assertion in a door | Leaves its vectors unset and moves the door by them |
| `3b6619b0b` | Falls back to vertex 1 of the graph |
| `e6bcba6c0` | A file we do not have, and a change of how squads move offline |
| `a5c9ca7b0`, `3439103a16` | Gameplay under the name of a stutter fix |
| `fb964a764`, `f9db9d66c`, `d61c6120b` | Balance |
| `b808ecb87`, `97c8f2f63`, `acab756fb`, `193c8b184`, `e429c1302` and the reverb series | Another curve of attenuation, another reverb: heard by every player. To be judged anew by whoever rebuilds the sound, not taken as fixes |
| `cade2b97b` data segments in a minidump | Would put the player's data into a report that is anonymous |
| `43faad816`, `29210a98e`, `ddf35a28f` locks in windows and joints | The interface and the physics ran on one thread, and the locks do not cover the race they name |
| `8f8dda20c` (`BuildState`) | Shifts the hit spheres of every bone |
| `3262784e9`, `54a2b92a2`, `61c6fce30`, `087328540`, `d2a7fdc30`, `26491cc3e`, `1e9c0884c` | No effect in either tree |
| `076015d3d` a changed audio device | Reopens the old default device from another thread and leaks it |

## IX-Ray, August 2026: graphics

| Feature | Why not |
| --- | --- |
| Grass sway, trampled grass, a wind of its own for trees | The donor has none of it: the grass shader's mathematics are ours, and there is no code for the rest |
| Light through leaves | No room in the G-buffer of the day; the materials are data of textures |
| Physically based G-buffer | Every shader of the base pack at once, and no roughness in the game's textures. The game has a set of its own since (`TEXTURE_MAPS.md`) |
| XeSS of the donor | All of it is under `#if 0` |
| Puddles authored per level, caustics, snow masks, scope lenses | Assets made by hand for every level, texture or weapon |
| Exposure and bloom of the donor | A grade, not a feature: its numbers hold only together |
| Linear light, tone mapping selector | Without effect in the donor's own build |
| `r__optimize_static`, `r__optimize_dynamic`, `r__optimize_shadow_geom`, `r_developer_float_1`..`4`, `r_particles_real_dt` | Read by nothing |
| The loop of its grass instancing | Draws every kind of grass with the first kind's texture |

An occlusion taken from the donor reads stronger here: our combine multiplies it into the specular light too.

## The sibling engine, August 2026: graphics

Removed in the presets-or-nothing follow-up (were coded default-off, i.e.
console-only — violates the delivery rule; several also rejected or unproven
by the sibling's own in-game tuning):
- coarse four-layer far terrain detail (r__macro_detail — their tuning
  rejected the look outright)
- Toksvig specular AA (unproven visually even in their build)
- rotated PCF + per-cascade kernel floor + footprint-scaled far kernel
  (the rotation needs a temporal filter we do not have; the kernel widening
  ships off even in their build)
- hex-grid repeat breaking incl. the material allowlist and per-material
  constant plumbing (their own default off, look never validated)
- terrain detail mip bias + detail-normal distance fade (their tuned bias is
  a temporal-upscaler companion; both default 0 even there)
- sun shafts master/boost/floor, under-roof gate, horizon-sky shaft tint
  (all default-neutral; our UI has no checkbox these serve)
- shadow-pass wind freeze + wind scale (freeze ships off in their build too)
- specular floor r2_gloss_min (default 0 in both builds)
- runtime SSAO strength (neutral no-op knob)

Excluded by scope from the start:
- upscalers/TAA/velocity/reactive/hashed-aref/soft-edges dither, bicubic+RCAS
- DX12 (does not exist in their tree outside XeSS binaries)
- seasonal vegetation archive, duckweed/silt (asset rebinds)
- strict sRGB EOTF, ACES/Hable selector, linear-light workflow (their own
  non-defaults/experiments), grading-in-one-point (incompatible with our pack)
- SSR half-depth and standalone fullscreen SSR (rejected by their measures)
- stock PCSS disable markers (we keep our shadow.h behaviour)
- light probe instrument, frame-diff/graph profilers (their tooling)
- grass hardware instancing rework (ours already runs SV_InstanceID batching)
- translucency bend + foliage soft edges (deffer_base.ps — dead outside
  their TAA pipeline, gated on r__taa)
- shaft gain/norm knobs (their comments point at accum_volumetric_sun.ps,
  which carries no change in their tree — unverifiable, skipped)
- torch brightness multipliers (see batch 4)

## IX-Ray, December 2026: rendering

`D\` is `src/Layers/Vulkan/Deferred`, `R\` is `src/Layers/Vulkan/Render`.

- Render graph on a thread, scene snapshots, poses prepared beside the game update, spot atlases on a worker (f075047b0, 9096c2644, 3d720188f, 497474e62, 5438fb786, 8f07047ad, fdd4233ae, 88291ab9d): ours culls cascades and lamps on workers, records lamps and grass in parallel and measured that queueing the main visibility cost more than it saved (`D\Base\r2_R_calculate.cpp:33-38`).
- Fixes of that system (5b076c596, eb6f3059c, 4b5cab4e7, f5981092f, 27893f94b, 684b5d710): faults of the donor's own code.
- One upload for all sorted particles (e5f2d70a1): the draw calls stay one per effect; ours writes into a mapped ring (`R\ParticleEffect.cpp:662`), so little is left to save.
- Growing dynamic buffers (dbf382140): ours stops at 4 MB in one lock (`R\R_DStreams.cpp:43`), and no user of the buffer comes near it.
- Instancing of multi-use meshes (429826eeb): ours has it for trees (`R\r__dsgraph_render.cpp:52-277`).
- Occlusion queries without waiting (ff7e5915d, 1d19a143f): ours does not wait either (`R\r__occlusion.cpp:73-88`).
- Shadow borders, quality steps, normal offset, near plane of short lights (f601e008d, 08f6bf4c4, 2cd274927, e160ae41d, 8424c7960, 0b270cb7a, 159b1386c): made for the donor's atlas; ours has its own ladder and slope bias (`LIGHT_VOLUMES.md:45`).
- Lifetime of the six parts of a shadowed point light (1b73a8154): follows from the donor's deferred deletion list; `R\light.cpp:46-52` deletes them with the owner.
- Distance of full detail (8baffef36, 555bccd29, a76bd732e): ours has cluster LOD.
- Grass and trees (f6cb77327, eeaa7dd8b, 2abf45f53, b6fe2305c, d896888a0, b2346d4fd): ours has GPU grass and SpeedTree.
- Marks with three or four weights, faster creation of marks (f87cea563, c3f4bb380): ours has the weights and the radius (`R\SkeletonCustom.h:44-50`, `SkeletonCustom.cpp:794`); the second gives nearly nothing.
- Reflex sights, scope masks and lens colour (bb74c65e6, 4a11afb14, 8f237605b, b5efa6bb0, ae43c305e): the previous audit rejected the base (needs special atlases and meshes); the donor only added interference and chromatic aberration.
- Hair sway (6f90f8290, 8552f9748, ad895a5ab): needs a hand-painted mask per texture.
- Cracks of the visor (flat_gasmask, b05148e1e): ten painted textures of the donor; ours has simulated drops (`r3\da_visor.h`).
- Depth of field pass (391f18a43): a plain circle of confusion with a slow autofocus and one blurred copy; not better than `r3\dof.h`.
- Antialiasing ghosting, debanding, contact shadows, shadow filters, volumetric filter (d8f01a250, cdd250486, a2b0bf5ca, 39f35c693): ours has its own newer passes; compared by presence, not picture by picture.
- Order-independent blending (3e6da7313): wrong colours for lit particles are the known price; ours sorts.
- Rain (6dcc41fac, c34ce6f14, 867dcc552): ours is on the GPU.
- Fix of smart cover poses (132514d82): the faulty line (`pos.c.set(last_c)`) is the donor's own and not in our `Bone_GetAnimPos`.
- Font atlas and sky texture faults (5efd60f2b, 2fdda0a45): the donor's own surfaces on Direct3D 11.
- Hiding all meshes that use a bone (d7edc1aa0): support for the donor's addon meshes; ours hides by bone.
- SoC particle layouts (a5f930cfd): formats that are not ours.
- Light tracks, collision box of a skeleton, particle guards, model pool order (a442886753, ac5225016, c12db1a17, 4c0aaa9d9): ours is already equivalent or protected.
- `xrRenderPC_R4\OverlayAPI`: wrappers of DLSS, FSR 3 and XeSS; ours has newer ones.
- Micro changes without an effect for us: 366a57979, 2d412cbf7, 0effa65d5 (reverted by 598c575bb), bb4fc91cf, 14c6e86e7.

Only subjects and file lists were seen: water and puddle shaders (811a10d0f, f6f82b48e, 349018fc0, 4d447473f, 7f45a3d5e, 347c962f3), reflections of dynamic objects off the screen (c2d7fd6f4, 3ce986f32, 32f4cd057, caaa68579, d2d3db6eb), the rework of particle rendering and lifecycle (6c2b020cf), asynchronous screenshots (03a56be20), icons from SVG (351e508d6, 2493d8eef), texture tools (697de2ce9, e3c241ba8, 8a4b07b71, 47c8ce1af).

## IX-Ray, December 2026: core, physics, sound, files

**Script API**
- `995c8dce7` `r_close` from scripts: works in ours. `luabind/detail/instance_holder.hpp:51` hands out a reference to the held pointer itself.
- `c4e0a362a` sound events of destroyed objects: ours clears the owner in `SoundRender_Scene.cpp:288-300` and dispatch skips a sound without an emitter (`IGame_Level.cpp:290`).
- `c84b42105`, `cce59a330`, `f65ef1866`, `fcf4aba22` script ini cache: ours has one. `83c7248f6`: ours uses phmap. `a42c99a5e` lfs: ours is correct.
- `f901dd2a3`, `664ddc229`, `6aa656d6d`, `f11a1a0e5`, `e04525344`, `08b7868bc` diagnostics: ours prints text and stack and has its own crash report. `f863eaeaf`: the destructor touches no Lua state in ours.

**Physics and AI**
- `7e001f38f`, `839a83a3e`, `f773c74df`: repairs of the donor's own 150 Hz physics.
- `3cc3f898d`, `82ad88123` StepTouch: ours guards a destroyed owner (`physics_game.cpp:149-151`).
- `f825db3a3` denormals in workers: have (`ThreadUtil.h:43`). `80c391c79`: have. `bbed84021` vision without a collision form: have (`GameObject.cpp:1025-1028`).
- `130f41a20`, `5c39c9dbc`: the donor's own A*. `def67878b`, `6eed31886`, `84b33e989`: micro. `1e4c2cf5a`, `bf46cc878`: the donor's asynchronous collision forms.
- `59e6ec839` sounds of objects entering water and bushes: a content feature, changes what NPCs hear.
- `98251d743`, `f75b13574`, `9cf00880d`, `ec88a0868`, `21dd3b2d3`: gameplay or balance.

**Sound**
- `b4e8ea481`, `5b8174474` stereo in the world: OpenAL does not place stereo; ours keeps 2D on purpose. `aeabb1c25`, `123a64e41`: ours has its own rain sound. `9119e2545`: reverted by the donor. `63507513c`: Shadow of Chernobyl.
- `f3fda42b5` HUD volume and NPC hearing: in ours the factor is a config constant, not a player's slider (`HudSound.cpp:10`). `2811be973` ambients without occlusion: changes the mood indoors, no defect shown.
- `7ba0960b0`, `03f1579b3`, `3f2a212a8`, `72002e44e`: options and content. `e429c1302` and the attenuation curves: earlier audit.

**Files, configs, localisation**
- `04ee3d8b0`, `0ef1e459c`: the donor's `std::filesystem` scan. `811e658f9`: ours reports it (`xr_ini.cpp:743-800`). `459e72576` indented `#include`: have (`XMLDocument.cpp:54`).
- `7c34ad1cd`, `0dc7058d5`, `f16b1c851`, `a3480059a`, `f6898f0f9`, `602ed396f`, `94420e56d`, `7385e7834`, `43d1a2685`, `ef2c4e2ea`: add-ons, DLTX and XML overrides; ours has modules and `.ltxp`.

**Frame loop, input, window**
- `f4b8a9c5c`: moves the black screen only. `8f07047ad`, `5438fb786`, `497474e62`, `fdd4233ae`: threads of the donor's DX11 renderer; ours overlaps differently.
- `26131ac4b`, `92111c227`, `f2e491219`, `781ab0457`, `7a86dfd1b`, `cbd104547`, `1cf8333e0`, `92b8a7e4e`: the donor's own loop and counter. `2e32cb218` Tracy: own profiler.
- `39660d558`, `c3e7e16b8` camera and FOV inertia: ours is time based. `741cc0eda`, `0bb21d222`: DX11 window. `052f89bab` stale mouse flags: local variables in ours (`xr_input.cpp:173-174`).
- `90729beea` Theora readers: tied to the donor's quick load; nothing similar seen in ours.

**Weather and mathematics**
- `5642776d2`: ours is correct. `3b2ff56d2`, `1aebc1302`, `569c89cbc`: foreign configs. `42ccb93c4`, `73d9bff4e`: ours seeds and guards. `96a892823`, `fbf69cd89`, `df340f1d5`: micro. `48ca321b6`, `13cd6fd5b`, `03a56be20`, `c34ce6f14`, `555bccd29`: renderer area.

## IX-Ray, December 2026: game

- Condition lists in C++ (4bb3232b, `ScriptsSubsystems/Condlist`, about 9900 lines): re-implements the Lua conditions and effects of the stock games; Dead Air and its mods replace `xr_conditions` and `xr_effects`, so the C++ copies would bypass them. It also re-parses the string at every call.
- Scripted game graph cache, `SimDistTo` (41cd2a0a, 5c440d32): replacements for functions of the donor's own script set.
- Random wind for bullets (ec88a086, 458ec82b): ours has wind from the wind service (`Level_Bullet_Manager.cpp:25,183-197`).
- Fixed 100 Hz bullet steps (74063719): no defect found in ours at normal game speed.
- Volume limits, medicine intoxication, power bank, gas mask filters: balance and gameplay of the donor's games.
- Ctrl-hover stack transfer (368ece03), quick unload (3842ba98): ours has data-driven inventory hotkeys, Alt + hover included.
- Lua console commands (b823b1f2, b22e5ea9): modules already have console commands (`MODDING.md:1295`).
- Error context of `binder.update` (2cac4d22): ours guards every binder call (`script_binder.cpp:104-108`).
- Weapon transform once per frame (6a8cef76): present (`Weapon.cpp:342-344`).
- Null or invalid path vertices (0f3d3a94, 246b27a8): not needed or guarded in ours.
- Shared map spots of tasks (c1f09f68, 071e2450, 64d3f007, fe108130): ours creates a spot per task (`map_manager.cpp:99-108`).
- Physics commander re-entrancy (b2c775cd), `disable_info` (afe8528d), RPG iterator (666ebe4d), chimera animations (031a6de9), list box (04ab5914), destroyed-shell sound: already right in ours.
- Saved smart cover animation state (a5d4c05c): changes the save format.
- SVG textures, gradients, vertex layouts (4d3c2413, d6c7db74, df340f1d, 18c03df0): tied to the donor's UI renderer; belongs to the graphics area.
- Encyclopedia catalogue (1f07ae94), contextual HUD (bb5e2c5a), scroll bar profiles (a7984337): content and look of the donor's UI.
- Friendly fire check (a70bae65): ours has `can_kill_member` (`object_actions.cpp:240-318`).
- Burer rework, addon and torso flag fixes, shell manager, cached INI lifetime (d54f765a, fcf4aba2, c84b4210 and others): fixes of the donor's own new code.
- Everything the audits of August rejected (shared string lock, nil overloads, per-object save packets, UI window mutexes, sound attenuation and the rest): the donor code was not found changed in a way that reopens it.

Not examined:

- In the donor only, not compared with ours: 47e543d3, 01882297, 7fe5f0f7, b14991a0, 82826d84, cce620fa.
- By subject only: chamber, pump and revolver schemes (cd7af1ff, a929365c, fe4ff9cd), magazine inspection (0149f537), scope rework (c7ac4e20, 4a11afb1), active torch in NPC vision (3c1e579d), controller suicide attack (8ff6c6f7, e74cbabb), crows on corpses (a03cb475), 2D/3D PDA switch (8197e3e8).
- Multiplayer, Shadow of Chernobyl / Clear Sky only commits and the editors were skipped as instructed.
