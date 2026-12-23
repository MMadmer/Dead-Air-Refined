# IX-Ray audit, December 2026

The donor is `ixray-1.6-stcop` at `81d15db947` (2026-12-23), compared with this engine at `d68588a40`. The range is
`9b69670053..81d15db947`, 3592 commits, which is all the donor gained since the audits of August 2026
(`ixray-fixes-audit.md`, `ixray-graphics-audit.md`). The whole range was read by subject and the promising changes by
their diffs, with the donor's 1.4 release list and modder documentation beside them.

This is reading only: nothing was built, started or measured. An effect on the player is what the code implies unless a line
says otherwise, and each defect is to be confirmed before its fix.

## What became of it

All of this went into 1.7.0, with code of our own: the defects of the areas Render, Core and Game and of the scripts; weapons
that give way at a wall, the torch's beam and motion, Reflex and Anti-Lag without frame generation, cells that read their layout
once, helicopters moved between simulation steps, ricochet sounds, quest items safe from telekinesis, covers for the AI measured
by the editor; night vision by a shader, wet clothing and weapons, 3D pictures of items, and the gamepad in full (`MODDING.md`,
"The gamepad": the wheel, aim assist, DualSense, the windows, the keyboard on the screen). The entries below describe the state
before that.

## Checked twice

These were read a second time in our source, apart from the area reports, and the faulty lines are there:

- **Render:** C1, C2, C6, and the lines behind C4 (area Render).
- **Core:** A1 (sound device), C2, C4, C5, C8, C9, C11 (area Core).
- **Game:** C1, C4, C6, A1, A3, A4 (area Game), and the talk partner of C2, which nothing clears when it is released.

The same defect appears under two areas in two cases: the sector seen through two openings (Render C3, Core C12) and the
physics state loaded for a changed model (Core C4, Game C5).

## Scripts and data

Dead Air's scripts share their origin with the donor's Call of Chernobyl set, so its script fixes were compared one by one.

| Finding | Donor | Ours | Weight |
|---|---|---|---|
| The logic of a door, a switch or a restrictor is lost when a save precedes its first update after a load. `load_obj` puts the section into `loaded_*`, `save_obj` writes only the live fields, which are still empty, and the next load activates the section `nil` | `c873d838a8` | `xr_logic.script` `save_obj`, `load_obj`; the logic starts in `update` of `bind_physic_object.script:48` and `bind_restrictor.script:80`. Stalkers and monsters set theirs up as they spawn and are not affected | A quest trigger or a door can stay dead for good; the window is short. Hours |
| A code pad ignores the section its `on_code` condition names | `9c565c3c77` | `ph_code.script`, `OnNumberReceive` | Matters to modules only: the one such config of the game, `safe_door_metal.ltx`, is used by nothing. Minutes |
| Dead crow release across saves, stale corpse entries | `638f92486b`, `e413256b98` | Already right here: `bind_crow.script`, `release_body_manager.script` | - |
| Wounded timer across saves | `ee77289e96` | The branch that reads it is commented out in Dead Air | - |
| Trade after a wound | `0f733a8fc7` | `xr_meet.script:468-478` corrects it at the next update | - |

## Area Render

Donor: `D:\Games\ixray-1.6-stcop`, HEAD 81d15db947 (2026-12-23), range `9b69670053..HEAD`, 656 commits of the area. All subjects were read. The diffs that looked promising were opened and compared with our source by reading. No build, no game start and no measurement was made: every cost below is "not measured".

Our paths are under `D:\Games\Dead Air\DeadAir-x64\src`. `R` stands for `Layers\Vulkan\Render`, `D` for `Layers\Vulkan\Deferred`.

"Verified" means that the code of both engines was read and says what is written here. "Inference" and "guess" are marked.

General finding: most of the donor's renderer work of this period is a render-graph thread, a snapshot of the scene for it, shadow atlases on workers, and the repairs of these. Our renderer has its own answers to all of it. The value for us lies in a few old X-Ray defects that the donor repaired and that are still in our code, and in two features.

### A. Take (high value)

#### A1. The flashlight as a real beam
- **Done in 1.7.0** with code of our own: `LIGHT_VOLUMES.md`, section 7 (the beam, the light through foliage), `MODDING.md`, "The torch" (the motion). The rest of this entry describes the state before.
- Donor: 6a54060fc8. `src/xrGame/FlashlightBeam.cpp/.h`, `gamedata/shaders/d3d11/light_beam.hlsli`, `accum_base.ps.hlsl`, `r4_rendertarget_accum_spot.cpp`.
- What it does, three independent parts:
  1. A procedural profile computed in the light's shader: hot core, beam, spill, faint ring, warm edge, with per-item keys (`beam_core_size`, `beam_size`, `beam_edge_softness`, `beam_spill`, `beam_core_gain`, `beam_ring`, `beam_intensity`, `beam_edge_warmth`, `beam_reference_distance`, `beam_near_boost_max`; read in `FlashlightBeam.cpp:30-40`).
  2. A critically damped lag of the beam's direction, a sway with the step while walking and running, and coupling to the weapon's hand motion, reduced while aiming (`sway_*`).
  3. Thin foliage passes part of the beam and is biased along the ray.
- Ours: a projector texture and a plain angular inertia, `xrGame\Torch.cpp:579-615`. The falloff is already modern (`r3\da_light_falloff.h`) and the haze of the torch is already in the froxels (`docs\dead-air\VOLUMETRIC_LIGHT.md`, section 3), so the donor's `FlashlightFog` is not needed.
- Benefit: the light the player looks at in every night and every underground level; no blurred or stretched cookie at 1440p; the beam moves like an object in a hand.
- Effort: about a day (parts 1 and 2); part 3 some hours more. GPU cost not measured: arithmetic replaces one texture sample.
- Risk: the look of the torch changes. Keys with today's look as the default keep old mods as they are. No effect on saves.
- Confidence: verified in both codebases; the gain in the picture is a judgement.

#### A2. Low latency mode without frame generation (Reflex), and the same for AMD
- **Done in 1.7.0**: `VULKAN_RENDERER.md`, section 9. The rest of this entry describes the state before.
- Donor: 6089306fec, `src/xrRHI/Drivers/AMDAntiLag.cpp`, `src/xrRHI/RHI.cpp:100-117`: Anti-Lag 2 is updated every frame, independent of frame generation.
- Ours: Reflex is loaded and wired completely. `slReflexSleep` is already called every frame (`D\da_streamline.cpp:900-901`) and the markers are sent, but the mode is `eOff` (`D\da_streamline.cpp:515`) unless DLSS frame generation runs: the only call that turns it on is `D\da_framegen_dlss_vk.cpp:226`. There is no console command and no option. For AMD there is nothing (grep for `anti_lag` is empty).
- Benefit: with the GPU as the limit, which is the normal state at 1440p with ray tracing, the queue of frames before the GPU is removed and the mouse answers sooner. The size of the gain is not measured.
- Effort: hours for NVIDIA (an option and one condition). For AMD, `VK_AMD_anti_lag` with its two calls per frame: hours to a day, testing needs an AMD card.
- Risk: none to saves, mods or picture. A small loss of the top frame rate is possible (known property of such modes, not measured here).
- Confidence: verified for the state of our code. It was not checked whether Streamline's interposer is loaded in a session where no DLSS feature is chosen; `g_sl.reflex` must be true there.

### B. Worth it later

| # | Title | Donor | Ours now | Benefit | Effort | Risk | Confidence |
|---|---|---|---|---|---|---|---|
| B1 | Full-screen effects of the actor's state, described by a module | 66644b3817, fc3f98db52; `src/xrGame/ActorStateEffects/*`, `src/xrEngine/ScreenEffectParams.h` | A module can use `.ppe` post-processing only; no pass of its own (grep empty) | Modules get profiles with sources (health, radiation, exposure), smoothing, sounds and ordered shader passes | Days | None to saves; needs a stable contract for modules. The donor ships no shaders or profiles, only the engine half | Verified |
| B2 | Night vision by a shader | 495e417b5, 4e94425fb; `nvg_render.ps.hlsl`, `night_vision.hlsli` | A `.ppe` effector, `xrGame\Torch.cpp:715-729` | Real amplification of the dark picture (gain, tube tint, noise, vignette, disturbance by emissions) instead of a colour tint | About a day | Optional keys keep the `.ppe` of old mods. Must run before the tone curve | Verified |
| B3 | Wallmarks placed and switched by a script | 50bf12bfe, `DynamicWallmarkZone`, `switch_wallmark` | None (no script file names wallmarks) | Signs, blood trails, traces for quests and modules, without a time limit | A day | A new server class would touch saves; a module API with a handle is safer | Verified |
| B4 | Reload of textures from disk without a restart | 48ca321b61, 13cd6fd5b8 | Only the season change reloads textures (`R\ResourceManager.cpp:772-809`); no command | Authors of modules see a changed texture at once | Hours (the season path is the base) | None | Verified for the commit, our season path read only in part |
| B5 | Tactical laser | 53bb2aa2c, `HudTorchLight.cpp` | None (no `xrGame` source names a laser) | A weapon feature known from other mods | Days with assets | Needs weapon meshes with bones for it | Commit read, assets not studied |
| B6 | Shell direction from the bone motion of the weapon | 9d1d9fa122 | Ejection by configured data, `xrGame\WeaponMagazined.cpp:902-914` | Small realism of our 3D shells | Hours | None | Verified |
| B7 | Dark edges of DXT1 cut-out textures | 5db85b8501, `USE_DXT1_HACK` in `deffer_base.ps.hlsl:70` (`color.rgb /= color.a`) | No such correction in the cut-out shaders (grep empty) | Fences, wires and nets without a dark outline | An hour | Must not touch textures with BC3/BC7 alpha | Shader verified; whether our remaining textures are DXT1 with alpha was not checked |
| B8 | Static sun depth kept, dynamic casters drawn over it | 5438fb7868 | Middle and far maps are kept whole by time, turn, movement and sun angle, `D\Base\render_phase_sun.cpp:55-125` | Moving objects in far cascades update every frame, static geometry does not | Days | Seams between the two sets; the donor repaired its own version (9cf2245e2c) | Idea only; gain not measured |
| B9 | Coloured shadows of glass for lamps | 3959e3db9 | The sun has them (`D\Base\render_phase_sun.cpp:479-483`), local lights never (`Light_Render_Direct_ComputeXFS.cpp:40`) | Lamps behind dirty or tinted glass | Days | Shadow cost of lamps grows | Not studied in depth |
| B10 | Curves for colour, size and speed of particles, random alpha, animation by lifetime | 7fbfcefbe, 308167667, 8a906f144, 71fc41dae, c6d80be7b1; `ParticleAnimCurve.h` | Linear sources only | Better own effects | Days with an editor for them | New format keys; content must be made | Commits read |
| B11 | Occluder mesh drawn into the sun shadow map for the sun shafts (optional in the donor) | cfbc660d7d | None | Fewer sun shafts through walls that have no closed outer geometry | Hours | Occluders of old levels may cast wrong shadows | Not studied in depth |
| B12 | Hidden bones collapse into their parent | 0a8c89f309 | Scaled to zero, `R\SkeletonCustom.cpp:579, 610` | Fewer stretched triangles at hidden parts | Hours | An older form was rejected by the previous audit (cd5474cd7) | Verified that the code differs; no visible fault of ours is known |

### C. Defects present in our code

Ordered by value. All were found by reading; none was reproduced in the game.

#### C1. Expired blood marks on characters are never removed
- Donor: 31cb305b5d. Final code `src/Layers/xrRender/SkeletonCustom.cpp:852`.
- Ours: `R\SkeletonCustom.cpp:833-847`. The branch of an expired mark is
  `// remove wallmark` / `need_remove = true;` (836), and the removal takes only `return x == nullptr;` (843). Nothing sets the pointer to null.
- Effect: marks stay in memory until the visual spawns or departs (`ClearWallmarks`, 936-947). From the first expiry (50 s, `R\xrRender_console.cpp:357`) on, every frame the character is drawn repeats the whole pass over the list, with a copy of the smart pointer per element.
- Fix: `wm = nullptr;` before `need_remove = true;`, the lambda by const reference. Minutes. Risk low. Verified.

#### C2. All other marks of the same material blink when one wallmark expires
- Donor: no commit; its loop goes by index and has no `break`. Found by comparison.
- Ours: `R\WallmarksEngine.cpp:493-499`: `if (W->ttl <= EPS) { static_wm_destroy(W); w_it = slot->static_items.back(); slot->static_items.pop_back(); break; }`.
- Effect: after the `break` the later marks of the slot are neither drawn nor aged in this frame. With many bullet holes of one material a part of them disappears for one frame each time an old one expires.
- Fix: loop by index, do not advance after a removal. At the same time do not flush and reopen the stream for an empty slot (502-504). Under an hour. Risk low. Verified; the blink on the screen is an inference.

#### C3. A sector seen through two openings is drawn through the first one only
- Donor: 9fe81b6e1a (`Visits`, `OnPath`, `IsNearPortal`, no portal plane as a near plane).
- Ours: `R\r__sector_traversal.cpp:173`: `if (sector->m_portals[I]->marker[i_context] == i_marker) continue;`. Each portal is crossed once per traversal, with the frustum of the path that came first. In addition `bDualRender` is set in `R\r__dsgraph_build.cpp:889` and cleared only at `r__sector_traversal.cpp:319`, and the plane of the portal is added to the frustum in `xrCDB\Frustum.cpp:92-93`.
- Effect: geometry or lights missing at the edge of a doorway where two paths lead to one room. This is the behaviour of the stock engine.
- Effort: hours to a day, with a check of several indoor levels. Risk: more geometry passes in complex indoors (not measured). Verified by reading; no place in our levels was looked for.

#### C4. A narrow doorway far away is culled by the occlusion test
- Donor: f93ec51e0c, `HOM.h`: the rectangle of a portal is widened by `0.5f / occ_dim_0` on every side.
- Ours: `R\r__sector_traversal.cpp:300` calls `HOM.visible(scissor, depth)`, which is `R\HOM.cpp:378-383` without widening, and `R\occRasterizer.cpp:202-209` rounds to the nearest cell of a 64 x 64 buffer: `int x0 = iFloor(_x0 * occ_dim_0 + .5f);`. An opening narrower than a cell becomes one sample, which may belong to the wall beside it.
- Effect: a room behind a narrow opening flickers or disappears at a distance.
- Fix: the same widening, for the portal test alone. Under an hour. Risk low (a few more sectors pass). Verified; not reproduced.

#### C5. Animation start races with the update of the tracks
- Donor: c6b439a6f2: the recursive mutex of the bones is taken in every function that changes the list of blends.
- Ours: `CalculateBones` takes `UCalc_mtlock` (`R\SkeletonRigid.cpp:51`) and erases from `blend_cycles` in `LL_UpdateTracks` (`R\SkeletonAnimated.cpp:581-639`), while these functions take no lock: `LL_FadeCycle` (227), `LL_CloseCycle` (242, erases at 262), `LL_PlayCycle` (`blend_cycles[part].push_back(B)`, 452), `IBlend_Create` (746), which itself calls `UpdateTracks()` (647) without a lock. Our own comment in `Bone_GetAnimPos` (`R\SkeletonRigid.cpp:250`) names the same pair of threads.
- Possible way to it: `CAI_Stalker::UpdateCL` queues `update_object_handler` to a worker (`xrGame\ai\stalker\ai_stalker.cpp:770-781`; `mtObjectHandler` is on by default, `xrGame\console_commands.cpp:167`).
- Effect: a rare crash or a damaged list of blends.
- Fix: the same lock in these functions; it is recursive. An hour, and a look at the cost under the profiler. Risk low.
- State: a skeleton has a lock of its own (`CKinematics::m_pose_lock`), and every function that starts, stops, advances or poses a motion takes it; there is no lock of all skeletons.
- Confidence: the missing locks are verified. That the worker really starts a cycle on a visual being drawn is an inference; no crash report was matched with it.

#### C6. A ray against a character takes the first triangle of the bone, not the nearest
- Donor: 25784bb513.
- Ours: `R\SkeletonX.h:120-140`, `pick_bone`: `if (CDB::TestRayTri(...) && (r.dist < dist)) { r.normal.mknormal(...); return TRUE; };`. `R\SkeletonCustom.cpp:685-704` returns the first child mesh in the same way.
- Effect: a blood mark lands on a farther fold of the clothes; the foot placement (`xrGame\ik_foot_collider.cpp:142`) may take a wrong face.
- Fix: walk all faces, keep the nearest. Under an hour. Risk low. Verified.

#### C7. The ray of a blood mark starts too late
- Donor: 25784bb513: the ray starts where the bullet's step starts.
- Ours: `xrGame\Level_bullet_manager_firetrace.cpp:203`: `p.mad(bullet->bullet_pos, bullet->dir, R.range - 0.01f);`, 1 cm before the hit of the collision shape. Where the shape lies under the drawn skin, the ray begins inside the model, and the faces turned to the shooter are culled.
- Effect: a hit leaves no mark or a mark on the far side.
- Fix: start from the bullet's position. Minutes to an hour; best together with C6, because a longer ray crosses more folds. Verified by reading; the frequency is unknown.

#### C8. Blood marks vanish after a character was out of view (in both engines)
- Donor: not repaired there (`SkeletonCustom.cpp:845`). Found by comparison.
- Ours: `R\SkeletonCustom.cpp:830` tests the world sphere `wm->m_Bounds`, which is updated only by `RenderWallmark` (933), that is only while the mark is being drawn. `R\WallmarksEngine.cpp:524` measures the distance to the same old centre.
- Effect: a character is hit, leaves the view, walks away and comes back: the marks are tested at the old place and are not drawn, although they have not expired.
- Fix: transform `m_LocalBounds.P` by `XFORM()` before the test. Minutes. Risk none. Verified by reading.

#### C9. Bolts and magazines may tremble against the body of the weapon (minor)
- Donor: c7ac4e20ce: single-bone parts are skinned on the GPU like the rest; HUD matrices by `mul_43`.
- Ours: `R\SkeletonX.cpp:63-70` multiplies world by bone on the CPU in 32 bits for parts of one bone, so they round differently from the body at large coordinates; `xrGame\player_hud.cpp:1264-1265, 1441-1448, 1470-1471`.
- Effort: hours; one more bone matrix upload for such parts. The difference in code is verified; that it is visible is a guess (estimated at 0.1-0.2 pixel).

### D. Looked at and rejected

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

### Not looked at in depth

Only subjects and file lists were seen: water and puddle shaders (811a10d0f, f6f82b48e, 349018fc0, 4d447473f, 7f45a3d5e, 347c962f3), reflections of dynamic objects off the screen (c2d7fd6f4, 3ce986f32, 32f4cd057, caaa68579, d2d3db6eb), the rework of particle rendering and lifecycle (6c2b020cf), asynchronous screenshots (03a56be20), icons from SVG (351e508d6, 2493d8eef), texture tools (697de2ce9, e3c241ba8, 8a4b07b71, 47c8ce1af).

OptiX: the name occurs only under `src/utils/xrLevelBuilder` (seven files, the level compiler), so there is no ray tracing in the donor's game renderer to take.

## Area Core

The whole area list was read by subject, promising changes by their diffs, and compared with our code.

Nothing was built, started or measured.
Confidence words: **read in both** = the defect or absence is visible in our source; **reasoned** = the consequence follows from the code but was not reproduced; **not measured** = no number exists.

### A. Take (high value)

#### A1. The sound device that disappears, and the system default that changes
- Donor: `ef909ed9e`; `src/xrSound/SoundRender_CoreA.cpp` (`check_device_connection`), `OpenALDeviceList.cpp`.
- Does: a "Default Device" entry opens `nullptr`; once a second `ALC_EXT_disconnect` and the system default are polled and `ALC_SOFT_reopen_device` moves the running device; a chosen device that cannot be opened gives way to the default one.
- Ours: `src/xrSound/SoundRender_CoreA.cpp:47-53` opens the named device once, and `if (!pDevice) { "Failed to create device"; bPresent = false; return; }`. No `ALC_CONNECTED`, `alcReopen*` or default-device event anywhere in `src`.
- Benefit: headphones unplugged, a Bluetooth headset lost or a changed default output no longer leave the game silent until a restart; a device that fails to open no longer means no sound at all.
- Effort: hours to a day. Risk: none for saves, mods, picture. Confidence: absence read in both; the silence is reasoned. OpenAL Soft 1.25.2, which we ship, has both extensions (general knowledge, not queried in the shipped library).
- Note: the earlier audit (`docs/dead-air/ixray-fixes-audit.md:314`) left this open and rejected only the older donor version `076015d3d` (device recreation). This is the newer one.

### B. Worth it later

| Item | Donor | Ours now | Effort and risk |
|---|---|---|---|
| Level path search on a thread of its own with an access-mask snapshot | `91d54c0dd`, final `src/xrGame/level_path_builder.cpp`, `LevelPathSearch.*` | `src/xrGame/level_path_builder.h`: `Device.add_to_seq_parallel`, joined within the frame | Days; answers arrive frames later, NPC behaviour risk; not measured |
| Crash dump written by a helper process, stack guarantee | `5c9043933`, `src/xrCrashDumpHelper` | In-process on the crashed thread (`src/xrCore/Debug/CrashReport.cpp:650-690`); no `SetThreadStackGuarantee` in `src` | A day (our own program with a switch may be the helper); the guarantee alone is minutes. That stack overflows leave no report is reasoned |
| AMD Anti-Lag (done in 1.7.0, A2) | `6089306fe` (DX11 SDK) | Reflex only (`src/xrEngine/device.cpp:301`, `Layers/Vulkan/Deferred/da_streamline.cpp:483-487`) | A day through `VK_AMD_anti_lag`; the donor code itself is not usable; not measured |
| DualSense adaptive triggers and light bar | `b6a7074ec`, `63d708e78`, `b2ac34e79`, `7a53647cc`, `1926953f9`, `6ac2a1bef`, `c59be5376`; `src/xrEngine/GamepadService.cpp` | Gyro, touchpad, rumble, trigger rumble (`src/xrEngine/xr_input.cpp:123, 393, 809, 819`); no `SDL_SendGamepadEffect`, no LED | A day; optional row in the options |
| UI cursor with the Windows pointer speed and curve | `495d1ac77` (`SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE` while the cursor shows) | `src/xrUICore/Cursor/UICursor.cpp:134-141`: one pixel per raw count; equals the desktop pointer only at the default Windows speed without acceleration | Hours; the motion becomes fractional, so the remainder must be carried (`xr_input.cpp:238` truncates) |
| Script binder errors with section, id and logic scheme | `2cac4d225` | `src/xrGame/script_binder.cpp:32-57` logs name and reason | Hours; better reports |
| Soft ankle extension | `89442e0e3` | `src/xrGame/ik/IKLimb.cpp:813` has no softening, a knee may snap at full reach | Hours; changes the look of steps |
| Weather effects: shortest arc of the sky rotation, the weaker sky fades first | `9f210c97a`, `8d5f7b4a4` | `src/xrEngine/Environment_misc.cpp:625` interpolates `sky_rotation` linearly | Hours; low value |

### C. Defects present in our code that the donor fixed

1. **A spawned body may pass through a slope at its first contact.** Donor `778a0b257`. `src/xrPhysics/tri-colliderknoopc/dSortTriPrimitive.h:222-223`: `float last_pos_dist = dDOT(last_pos, tri.norm) - tri.pos; if ((!(last_pos_dist < 0.f)) || b_pushing)`. `last_pos` starts at minus infinity in all three components (`ExtendedGeom.h:159-161, 231-233`; `no_last_pos` `:81`), so a triangle whose normal has three positive components gives minus infinity and is skipped. Fix: treat `no_last_pos` as a contact. Hours. Read in both, not reproduced.
2. **Physics bodies stop interpolating in frames without a physics step.** Donor `c5e662631`. `src/xrPhysics/PHElement.cpp:721-734`, `:732 m_flags.set(flUpdate, FALSE);`: after one interpolated frame the body jumps to its raw state until the next 0.01 s step (`PHWorld.cpp:386-437`). Affects frame rates above 100. Better than the donor's change: interpolate while the body is enabled. Hours. Reasoned, not measured.
3. **Contact callbacks: the list is walked after a callback may have deleted its node.** Donor `c36b53984` (its text names poltergeist crashes). `src/xrPhysics/ExtendedGeom.h:97`: `for (CObjectContactCallback* i = this; i; i = i->next)`. Fix: take `next` before the call. Minutes. The loop is the same; a search of four of our callbacks found none that removes itself, so this is hardening, not a known crash.
4. **A saved item whose model has another number of physics elements.** Donor `c519a6ad0`. `src/xrGame/PhysicsShellHolder.cpp:421-427`: `PHGetSyncItem(i)->set_State(state);` for the count from the save; `PHShell.cpp:282` indexes `elements[element]` without a check. Reached from `inventory_item.cpp:419` on load. A mod that changes an item's model then reads past the array. Fix: read all, apply only when the counts match. Minutes. Read in both.
5. **`[physics_common]` without `fixed_bones` ends the game.** Same commit. `src/xrPhysics/PhysicsShell.cpp:193-198`: `line_exist` is asked, then `ini->r_string("physics_common", "fixed_bones")` runs anyway; a missing key is `DoExit` (`xr_ini.cpp:972`). Minutes. Read in both.
6. **A bone that was collapsed once loses its hit shape for good.** Donor `65db98a61`. `src/xrEngine/xr_collide_form.cpp:139ff`, `I->elem_id = u16(-1); //. hack - disable invalid bone`; the element comes back only when the visible bones change (`:153`). It also breaks the ascending order that `std::lower_bound` in `_ElementCenter` needs. Hours. Read in both.
7. **Ambient sounds of the last level stay on a level without its own.** Donor `508ac4283`. `src/xrEngine/Environment_misc.cpp:924-928`: `if (level_ambients->section_count() == 0) { xr_delete(level_ambients); return; }` while `Ambients` live as long as the process (`IGame_Persistent.cpp:73`). Fix: reload from the common config instead of returning. Hours. Read in both; whether Dead Air ships such files was not checked.
8. **Quiet sounds fade in steps.** Donor `4c7f25761`. `src/xrSound/SoundRender_TargetA.cpp:163`: `if (!fsimilar(_gain, cache_gain, 0.01f))`, an absolute tolerance. Fix: relative to the larger gain. Minutes. Read in both.
9. **At a low effects volume quiet sounds are not played at all.** Donor `7dc7c39cf`. `src/xrSound/SoundRender_Emitter_FSM.cpp:311-316, 328-333` compares the volume after the slider with `psSoundCull` (0.01). Fix: cull by the sound's own loudness, mute at 0. Hours; more voices at low volume. Read in both.
10. **Foot prediction ignores the playback speed.** Donor `89442e0e3`. `src/xrGame/ik_anim_state.cpp:91-102` returns animation seconds, `src/xrGame/ik/IKLimb.cpp:684-690` uses them as real time and applies the speed again. Wrong predicted foot pose for a speed other than 1. Hours to a day. Reasoned, not looked at in game.
11. **Shotgun death animations never play for automatic shotguns.** Donor `c47479612`. `src/xrGame/death_anims_predicates.cpp:173`: `smart_cast<CWeaponShotgun*>`, while `WeaponAutomaticShotgun.h:5` derives from `CWeaponMagazined`. Hours, minor. Read in both.
12. **A sector seen through two openings gets the frustum of the first path only.** Donor `9fe81b6e1`. `src/Layers/Vulkan/Render/r__sector_traversal.cpp:173`: `if (sector->m_portals[I]->marker[i_context] == i_marker) continue;` and `:318`. Objects visible only through the second path are culled. About a day; some more draws (not measured). Stock X-Ray behaviour, not reproduced; overlaps the renderer area.
13. **An empty script file.** Donor `4b35f0a49`. `src/xrScriptEngine/script_engine.cpp:355`: `xr_strcpy(scriptBuffer, total_size, insert)`; for a file of 0 bytes `total_size` lacks room for the terminator and `strcpy_s` calls the invalid parameter handler (`xrDebug.cpp:519`). Minutes. Read in both; whether the file system hands over an empty file at all was not traced.
14. **Every section of a weather file is taken as a time of day.** Donor `4b057a925`. `src/xrEngine/Environment_misc.cpp:1086-1096`: `for (const auto& section : sections) env.emplace_back(create_descriptor(section->Name, config));`. Matters only to a mod with helper sections. Hours, low.
15. **`-overlaypath`.** Donor `ec7532e94`. `src/xrCore/LocatorAPI.cpp:891`: unbounded `%[^ ]` into `string1024`, and `strstr(...) + 13` when the space is missing. Developer flag. Minutes.

### D. Looked at and rejected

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

**Level compilers**

### Not looked at
- Commits whose subject showed only merges, build scripts, other platforms, multiplayer, Shadow of Chernobyl or Clear Sky.
- `c4e0a362a`-like repairs inside `src/xrGame` beyond the files named above (GAME area).
- `b3de7a18c` (cache of XML texts): opened by subject only. Whether our menus read the same XML often enough to matter was not measured.
- No game start, no build, no log evidence for any entry of section C.

## Area Game

Scope: 1777 commits, all read by subject; diffs opened for the crash, leak, race, stuck-state and
save commits and for the main feature topics. Donor paths are relative to `D:\Games\ixray-1.6-stcop\src`, ours to
`D:\Games\Dead Air\DeadAir-x64\src`.

Terms: **verified** = the code of both sides was read. **Code only** = the defect is visible in our code, the
in-game effect was not reproduced. No game was started and nothing was built. Speed was not measured anywhere.
"Mechanism" = off until a mod sets a key; "player" = a change every player notices.

---

### A. Take (high value)

#### A1. One parsed `actor_menu_item.xml` for all inventory cells
- Donor: 5dcaab04, 643bd44c; `xrGame/ui/UICellItem.cpp:87-103` (one static `CUIXml`, loaded once).
- Ours: `xrGame/ui/UICellItem.cpp:73-77`, `CUICellItem::init()` has a local `CUIXml uiXml` and calls
  `uiXml.Load(..., "actor_menu_item.xml", false)` for every cell. `XMLDocument::Load` (`xrCore/XML/XMLDocument.cpp:144-165`)
  opens the file, resolves includes, parses it and applies the module patches each time. `create_cell_item` runs
  per item on opening the inventory, a trade or a body search.
- Benefit: player, a shorter hitch when a full rucksack, trader or stash opens. Not measured.
- Effort: hours. The cache must be dropped by the UI reload and when the language or the aspect ratio changes.
- Risk: none for saves; none for mods if the invalidation is right. Confidence: verified.

#### A2. Weapon collision with walls
- Donor: 7328a1fc, 59575c75, 14fe97bf; `xrGame/player_hud.cpp:458-515`. An oriented box per HUD item is tested
  against the static level; the nearest contact drives a position and rotation offset through a spring. Keys:
  `collision_box_pos/scale`, `collision_hud_offset_pos/rot`, `collision_stifness/damping`, `collision_dist_min/max`.
- Ours: near a wall only the HUD FOV shrinks, `xrGame/Weapon.cpp:554-557` (`nearwall_dist_min`, `nearwall_target_hud_fov`) and `:2714-2721`.
- Benefit: the barrel is raised or pulled back instead of the model being squashed. Mechanism by keys; a player
  improvement once the stock weapons have values.
- Effort: a day for the code, days for tuning the stock weapons. The query has to go through our own collision tree;
  left-handed mirroring and the hand scenes must be respected.
- Risk: picture only; without keys nothing changes. Confidence: verified.

#### A3. Helicopter motion independent of the 50 Hz step
- Donor: 0e39c0e9.
- Ours: `xrGame/Helicopter.cpp:21` `STEP = 0.02f`, loop `:439-443` `while (m_stepRemains > STEP) { MoveStep(); ... }`,
  also `HelicopterMovementManager.cpp:132,145`. The transform changes only on whole steps, so above 50 FPS some
  frames show no movement.
- Benefit: player, smooth helicopters at high frame rates.
- Effort: hours. Preferred form: keep the fixed step (flight stays as tuned) and interpolate the drawn transform
  between the last two steps, instead of the donor's variable step.
- Risk: none for saves. Confidence: verified in code, judder not observed.

#### A4. Script queries of online objects by sphere and box
- Donor: 05f7c96d, 26c2e4e0, 129a4b4c; `xrGame/level_script.cpp` (`search_online_objects_by_sphere`, `..._by_obb_box`, over the spatial tree with a type mask).
- Ours: only `iterate_online_objects`, `xrGame/level_script.cpp:781-789`, which walks all 65535 ids and calls Lua per object.
- Benefit: mechanism for mods; "who is near this point" becomes one tree query. Speed not measured.
- Effort: hours. Do not copy the donor's body: it leaves `#pragma optimize("",off)` in the file, returns a static vector and ignores non-number masks.
- Risk: none, a new function. Confidence: verified.

#### A5. Quest items safe from telekinesis
- Donor: 9b4eee98.
- Ours: `CInventoryItem::IsQuestItem()` exists (`xrGame/inventory_item.h:139`) but nothing under `xrGame/ai/monsters` asks it.
- Benefit: player, a quest item is not thrown out of reach by a burer or a poltergeist.
- Effort: hours. Risk: small behaviour change for items marked `quest_item`. Confidence: verified in code; no case of a lost item was looked up.

#### A6. Indoor shot and explosion sounds, ricochet sounds
- Donor: 3f2a212a, 958439c2.
- Ours: neither found by grep. Our sound already models the room from the geometry (`docs/dead-air/MODDING.md`, "Sound: the room from the geometry").
- Benefit: take the ricochet sound as a mechanism (a sound list per material pair or per ammunition); indoor variants are optional because the room model covers part of the effect.
- Effort: a day with sounds. Risk: none without keys. Confidence: absence by grep, donor diff read.
- Sounds: the donor has the key alone, no file and no list, in any of its repositories. Ours are cut from CC0 recordings (`tools/audio/ricochet_sounds.py`).

---

### B. Worth it later

| Topic | Donor | What ours has | Kind | Effort | Note |
|---|---|---|---|---|---|
| Asynchronous level path search | 91d54c0d, 06f330e2, 177a9d45, a2867adb | `xrGame/level_path_builder.h:85-98` runs searches on workers, but the frame waits for them (`xrEngine/device.cpp:314-384`) | speed | days | Measure the longest single search first; the answer arrives late, so NPC behaviour changes slightly |
| Throttle of detour searches | 9ad40480 (1 s between retries while the current path is valid) | Only a back-off after a failure: `stalker_movement_manager_obstacles_path.cpp:38,160` | speed | hours | Measure first |
| 3D inventory icons | 7107d3e1, e4ff630b, bb1cf87e, 9ff7c142 | 2D atlas only | mechanism | days | 406 lines plus model cache and renderer support; each visible cell draws a model; needs a pose per item |
| Alternate aim | 6dc3638c (`alter_zoom_allowed`) | Absent | mechanism | a day | Second sight of a weapon (canted, over the scope); per-weapon offsets |
| HUD animation layers for scripts, movement blending | 21dd3b2d | Own hands animation system | mechanism | days | Compare with `ANIMATIONS.md` before any work |
| Scripted actor camera focus | 22a07fdc | `set_cam_custom_position_direction`, effectors | mechanism | hours | Smooth turn to an object with FOV; useful for quests |
| Offline monster squads routed around bases | d924df1a | Plain graph search | player | a day | Changes the ALife simulation: only behind a key |
| Smoother NPC head and weapon while scanning | c48f00c4 | Not compared line by line | player | a day | Must be reconciled with our NPC AI |
| Stalkers walking in a line keep distance | adb15b28, 9bac8946 | Not compared line by line | player | a day | Same |
| Gamepad auto-aim | 79382caf, `ControllerAutoaim.cpp` (136 lines) | Only the `cam_autoaim` action | player | a day | Off by default |
| Gamepad legend, weapon radial menu | 7d407683, c107315f, bd6950e1 | Absent; the focus system is present | player | days | Radial menu draws 3D icons in the donor |
| DualSense triggers, LED | b6a7074e, 6ac2a1be | Absent | player | a day | Small audience |
| Compass bar | a13a8132, 96f507fc (810 lines) | Minimap with compass | mechanism | days | Own design would be needed |
| Personal navigation marker with a pointer | 648148a7, 532550cd | No user marker found by grep in C++; scripts not checked | player | a day | |
| World-space UI on objects | 6d5523f9 | Absent | mechanism | days | |
| Interactive object class | 4809d4c0 | Usable physics objects through scripts | mechanism | a day | A new server class; old saves are not touched, the original game would not know it |
| HUD near plane per item | 3e698317 | One value | mechanism | hours | |
| Quick grenade key | d8b16673 (`anm_throw_quick`) | Absent | player | a day | Needs hand animations |
| Lowered weapon | kSAFEMODE | Absent | mechanism | a day | Needs animations or offsets |
| Mounted gun with a visible gunner | 73bc1e14 | Absent | player | a day | |
| Data-driven screen effects of the actor's state | `ActorStateEffects/` | Partly postprocess effectors | mechanism | days | |
| Story ids held by the engine | 8644ebe6, `StoryID/StoryIDManager.cpp` | Lua registry of the game | speed | a day | Only two hash maps; mods override the Lua registry, so the gain is doubtful |
| Quick save count, autosave interval | in-game options | One quicksave (`Level_input.cpp:294`), interval from config (`autosave_manager.cpp:26`) | player | hours | |
| Loot delay of 3 s on a fresh corpse | 5f495ba0 removed it | `ActorInput.cpp:735` | player | minutes | A design choice, not a bug |
| Script helpers: hashes, base64, bone direction, list box scrolling, `iterate_ruck` | e7555056, d04d44de, 1b87acd1, c98a9c53 | Part exists (`iterate_belt`, `iterate_inventory`, `bone_visible`) | mechanism | hours each | Add on request, there is no known demand |

---

### C. Defects present in our code that the donor fixed

Ordered by weight. All were read in both codebases unless said otherwise; in-game effect was not reproduced for any.

#### C1. Actor keeps pointers to released objects (use after free)
- Donor 765b0bea. Ours `xrGame/Actor_Network.cpp:325-337`: `net_Relcase` clears `m_pObjectWeLookingAt` and
  `m_pVehicleWeLookingAt` only. `m_pUsableObject`, `m_pPersonWeLookingAt`, `m_pInvBoxWeLookingAt` stay until the next
  `UpdateCL` and are used by `ActorInput.cpp:701-716`: `if (m_pInvBoxWeLookingAt && m_pInvBoxWeLookingAt->nonscript_usable())`.
- Effect: crash when Use is pressed in the frame the object is released. Fix: minutes, no risk.

#### C2. Dialog with a released partner (use after free)
- Donor 0fe2932a. Ours `xrGame/InventoryOwner.cpp:189` `if (!m_pTalkPartner->IsTalking())` and
  `xrGame/ui/UITalkWnd.cpp:200` `smart_cast<CGameObject*>(m_pOthersInvOwner)`, then `:220` `m_pOthersInvOwner->IsTradeEnabled()`.
  Neither class has a `net_Relcase`, and `CInventoryOwner::net_Destroy` (`:136-142`) does not call `StopTalk`.
- Effect: crash if a script releases the NPC during the talk. Fix: hours, no risk.

#### C3. Grenade duplicated when an NPC dies mid-throw
- Donor be62569b. Ours `xrGame/Grenade.cpp:79` `OnH_B_Independent` only calls the parent; `m_thrown` is set at `:196`, and the
  spent item is destroyed only in the `eThrowEnd` branch (`:104-116`). Dropped before that, it remains as a second grenade. Fix: hours.

#### C4. Server custom data over 4 KB stops the game
- Donor 2841df34. Ours `xrServerEntities/xrServer_Objects_ALife_Monsters.cpp:139-140`
  `string4096 S; xr_sprintf(S, "%s\r\n[game_info]\r\n", ...)`. `xr_sprintf` is `vsprintf_s` (`xrCore/_std_extensions.h:110-117`):
  a text that does not fit goes to the invalid parameter handler of the C runtime, not to a cut text. Matters for modules that ship long NPC custom data. Fix: minutes.

#### C5. Loading a physics state for a model that changed
- Donor c519a6ad. Ours `xrGame/PhysicsShellHolder.cpp:426` `PHGetSyncItem(i)->set_State(state);`, while
  `PHGetSyncItem` returns `nullptr` without a shell (`:288-293`), and the bone count comes from the save (`:421`).
- Effect: crash on loading a save after a mod changed a model. Fix: minutes; the packet must still be read to its end.

#### C6. Online squad without members
- Donor bcdce713. Ours `xrGame/alife_online_offline_group.cpp:30` `MEMBER* commander = (*m_members.begin()).second;`
  without an emptiness check; other places already use `live_member()` (`:170`, `:282`). Fix: minutes.

#### C7. Smart cover transition picks another animation at every question
- Donor 9efcd774. Ours `xrGame/smart_cover_transition.cpp:93` `return (*m_animations[Random.randI(m_animations.size())]);`.
  One entry asks many times: `smart_cover_evaluators.cpp:200,211`, `smart_cover_planner_actions.cpp:76,81,142,152,165,168-169`,
  `stalker_movement_manager_smart_cover.cpp:140,196,275,293`; position, animation and body state may come from different variants.
- Only transitions with several animations are affected; whether Dead Air's cover scripts have any was not established. Fix: hours.

#### C8. Stale smart cover ids: NPC animates in the air
- Donor 9efcd774. Ours `xrGame/stalker_movement_manager_smart_cover.cpp:111-118` enters `m_enter_cover_id`, which is set at
  `:287-288` and never cleared (all uses were listed by grep). Fix: hours.

#### C9. NPC works the doors of another floor
- Donor 4bef13a6. Ours `xrGame/stalker_movement_manager_obstacles.cpp:224`
  `case LevelGraph::eLineIntersectionIntersect: return intersection.distance_to(...)`: the test is in X and Z only. The donor
  rejects a door more than 1 m above or below the crossing. Fix: hours; check stairs and slopes.

#### C10. Delayed callbacks of NPC memory are looked up with swapped ids
- Donor fb38f6b5. Ours `xrGame/client_spawn_manager.cpp:153-160`: `m_registry.find(requested_id)`, then `find(requesting_id)`, while
  `add` (`:44-62`) stores the outer key as `requesting_id`. The lookup in `hit_memory_manager.cpp:322,346` and
  `sound_memory_manager.cpp:435,459` therefore normally misses, and the callbacks are not removed there.
- Also `remove(..., no_warning)` ignores `no_warning` and logs a false error. A dangling callback is prevented by `clear(ID())` at `CustomMonster.cpp:112`. Fix: minutes.

#### C11. "Hold position" forgets fresh enemies and keeps old ones
- Donor 85e33c67. Ours `xrGame/stalker_search_actions.cpp:301`
  `if (mem_object.m_last_level_time + 60000 < Device.dwTimeGlobal) return;`, then `enable(enemy, false)`: an enemy seen less than a
  minute ago is dropped, an older one is kept. The donor's condition is the opposite.
- Active only when `DaAi::Search::on_hold_complete` (`:298`) returns false. An original game defect; correcting it changes behaviour. Fix: minutes plus a play test.

#### C12. NPC grenade throw without a mark in the animation
- Donor 864fc362, 100f5b9c. Ours `xrGame/Missile.cpp:305` `if (!m_motion_marks_available && !m_throw)` throws only when the motion has no
  marks at all; a skipped mark gives no throw. `CStalkerCombatActionThrowGrenade::finalize()` (`stalker_combat_actions.cpp:1347`) only resets the property. Code shape is the same, not reproduced. Fix: hours.

#### C13. Uninitialised fields
- Donor 3e3cbb98, 4c821f20, 684f5498, 8fe6c75e, 4e54bf74, 182d13e0. Ours: `CSE_ALifeStationaryMgun`
  (`xrServer_Objects_ALife.cpp:1209`, written to the packet at `:1221-1222`); `CSE_ALifeObjectPhysic` (`:463`, read at `:564,:652,:660`);
  `CALifeMonsterDetailPathManager::m_speed` (`alife_monster_detail_path_manager.h:36`); `CActor::m_fJumpTime`, `m_fLandingTime`
  (`Actor.h:264-265`); `CStalkerAnimationManager::m_previous_speed_direction` (`.h:53`); `m_patrol_point` of a smart terrain task (`alife_smart_terrain_task.h:22`). Fix: minutes, no risk.

#### C14. Lower weight
| Defect | Donor | Ours |
|---|---|---|
| Phantom keeps a released enemy | 96d8cace | `ai/phantom/phantom.cpp` has no `net_Relcase`; `m_enemy` used at `:93,160,235-237,254-260` |
| Hard stop on a missing child of a server object | c03478d0 | `xrGame/xrServer_entities.cpp:91` `R_ASSERT2(child, "child registered but not found")` |
| Sound of an enemy already dead stays a danger | 69692eff | `danger_manager.cpp:147-160`, no check for a dead source |
| Bloodsucker turns invisible on every `reinit`, a dead one included | 3c7f0dc0 | `ai/monsters/bloodsucker/bloodsucker.cpp:270` |
| Knife's second attack ignores the immunity of props | 5ebe7170 | `hit_immunity.cpp:14-28`, no `eHitTypeWound_2`; correct for destroyable props only |
| Standing "special danger" animation on a crouched NPC | 222ad6ff | `stalker_animation_torso.cpp:27`; no script use found |
| Null restrictor type, null vertex in the surge manager | 701d4eb1, 55c1a369 | `space_restrictor.cpp:41,79,84`; `alife_surge_manager.cpp:34` |
| Aimers drop the overwrite flag of the root bone callback | 132514d8 | `aimers_base_inline.h`, end of `fill_bones`; costs extra bone work only |
| Deferred camera effectors not freed at exit | 4ec328db | `xrEngine/CameraManager.cpp:61-68` |

#### C15. Own observations, not donor fixes
- `xrGame/DestroyablePhysicsObject.cpp:80-83`: `who->lua_game_object()` and `who->Name()` without a null check, while the hit event may arrive without a hitter.
- `xrGame/ActorCondition.cpp:1153`: leftover `Msg("111")`.

#### C16. Suspected, not settled
- Item eaten twice after its removal (7411cb63): `eatable_item.cpp:107`, `Inventory.cpp` `Eat`, `ActorInput.cpp:175-198`.
- `CActor::ForceTransform` (`Actor.cpp:2157-2162`) does not reset the fall state (90f042e5, 5994fe64).
- Weapon state of an off-screen NPC (ab81eb90): no `MakeMeCrow` call in `ai/stalker`; another mechanism may cover it.
- Door position from the pivot instead of the floor (65deab2e): `doors_door.cpp:26,69,78`.

---

### D. Looked at and rejected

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

### Not examined
- In the donor only, not compared with ours: 47e543d3, 01882297, 7fe5f0f7, b14991a0, 82826d84, cce620fa.
- By subject only: chamber, pump and revolver schemes (cd7af1ff, a929365c, fe4ff9cd), magazine inspection (0149f537), scope rework (c7ac4e20, 4a11afb1), active torch in NPC vision (3c1e579d), controller suicide attack (8ff6c6f7, e74cbabb), crows on corpses (a03cb475), 2D/3D PDA switch (8197e3e8).
- Multiplayer, Shadow of Chernobyl / Clear Sky only commits and the editors were skipped as instructed.
