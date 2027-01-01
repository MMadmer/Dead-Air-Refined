# Ray tracing - the "RTX" category (Vulkan)

Hardware ray traced effects of the Vulkan renderer: sun shadows, ambient occlusion, reflections on
water and puddles and of glossy surfaces, global illumination and lamp shadows, traced by inline ray queries in
compute passes (`VK_KHR_ray_query`, `VK_KHR_acceleration_structure`). They stay outside the presets, in their own
"RTX" category of Options -> Video. Engine side: `src/Layers/Vulkan/Deferred/da_rt*.cpp`,
`Deferred/r4_rendertarget_phase_rt.cpp` and the layer's `Core/vk_raytracing.cpp`; the binding model and the
synchronization are in `VULKAN_RENDERER.md`, section 8.

## 1. Goal

Ray traced effects, each switchable on its own in the **RTX** subsection of Options - Video, never touched by the
quality presets:

| Effect | Replaces / augments | Traced against |
|---|---|---|
| RT reflections | water and rain puddle SSR (`ogse_reflections.h`); the sky's cube on glossy surfaces (3.9) | whole level |
| RT sun shadows | the static and moving casters of the near and middle sun cascades; the shadows of the nearest lamps (3.12) | the static world, moving objects, characters, the player's shadow model - never vegetation |
| RTAO | GTAO in the combine's AO slot | static world, rigid props and characters, tree trunks near the ground |
| RT global illumination | adds the bounced light over the stock ambient (3.15) | the world without the crowns' cards |

Plus a quality row (Low / Medium / High / Ultra, 3.14). Requirements: a Vulkan device with ray queries over
acceleration structures, buffer device address, 64-bit integers and the bindless set (3.1), and the shader model 6.5
passes compiled by DXC. Everything else shows the rows greyed with the reason.

Hard rules: plant shadows sway in every shadow technique (no vegetation in any shadow ray's instance mask); RT is
not in `_preset`/`rspec_*.ltx`; no names of other mods anywhere (material classes come from shader flags).

## 3. Design

### 3.1 Principles
- **Inline ray queries in compute shaders**, no ray tracing pipelines or shader binding tables: every effect is a
  compute pass in a section on the immediate context (`DaRtSection`, `da_rt_device.cpp`). The HLSL passes are
  compiled by DXC at `cs_6_5` (HLSL 2021) to SPIR-V; `RayQuery<>` becomes the `SPV_KHR_ray_query` instructions.
- **Bindless** through the device's bindless set (descriptor indexing with updates after bind): 2D textures and raw
  buffers in one index space, `[[vk::binding(0, 7)]] Texture2D rt_textures[]` and `[[vk::binding(1, 7)]]
  ByteAddressBuffer rt_buffers[]` in `rt/rt_common.hlsli`; the geometry and instance tables and the raw output by
  device address from a push-constant block (`rt_addresses`).
- **Split by motion, not by effect**: the acceleration structure holds what never moves (level mesh, multiple-use
  props, stumps), plus - with masks - static-pose trees for reflections, AO and GI, plus the moving objects and
  characters near the camera rebuilt per frame (3.8, 3.10). Shadow rays never see vegetation; a visual casts through
  RT or through the near/middle cascades, never both.
- **Settings latched once per frame** in `da_rt_frame_begin()` (`CRender::OnCameraUpdated`, before
  `da_temporal_frame_begin`, which asks `da_rt_wants_motion`); cascade culling, dispatches, shader constants and the
  motion vectors read the latch, so a toggle or a failed build never leaves a frame with shadows from both or
  neither. A change of the sun-shadow latch invalidates the cached cascades.
- Own denoisers (temporal accumulation + edge-aware a-trous), no third-party code; water and puddle reflections are
  mirror-like and deterministic and need no denoiser.
- No opacity micromaps: foliage never enters shadow rays, alpha testing is paid by the candidate loop of the rays
  that see crowns and fences.

### 3.2 Modules (`src/Layers/Vulkan/Deferred`)
- `da_rt.h/.cpp` - availability (`da_rt_available`: the device is ready), the frame latch (`da_rt_frame_begin`,
  `da_rt_live(RtEffect)`), the `da_rt` / GI constant values.
- `da_rt_device.h/.cpp` - availability checks, the samplers, the constant buffer and the empty scene, the pass
  pipelines (`da_rt_pipeline`), `DaRtSection` (a compute section on the immediate context: the frame's render targets
  taken off while it runs, inputs t0-t15, the scene at t16, outputs u0-u7, constants b0, samplers s0-s3, push
  constants), the start probe, `DaRtTier`.
- `da_rt_native.cpp` - the lane's GPU objects over `gvk`: buffers by device address, acceleration structures, builds,
  compacting copies, compacted-size queries, bindless slots, upload memory; barriers (`gvk::AccelBarrier`)
  order what the layer cannot track.
- `da_rt_scene.cpp` - level walk, BLAS/TLAS build and compaction, geometry/material/instance tables, moving objects,
  characters, the memory budget.
- `da_rt_passes.cpp` - every pass (sun, AO, reflections, glossy, GI, lamps, debug) and the tier table.
- `r4_rendertarget_phase_rt.cpp` - the targets (`CRenderTarget::m_da_rt`), the water and puddle requests, the debug
  view.
- `Core/vk_raytracing.cpp` - the layer side: the bindless set, device-address buffers, `vkCmdBuildAccelerationStructuresKHR`,
  `vkCmdCopyAccelerationStructureKHR` (compact), `vkCmdWriteAccelerationStructuresPropertiesKHR` into a query pool.

### 3.3 Acceleration structures
**Static world BLAS** (built once per level). Walk every sector root recursively (`FHierrarhyVisual` children,
`FLOD` children, skip LOD billboards and particles; a visited set by pointer). A leaf
`Fvisual`/`FProgressive` qualifies when its shader element 0 has `iPriority/2 == 0`, is not `bStrictB2F` (no glass,
water, decals) and not distortion-only. Geometry per visual: the level's own vertex and index buffers (they carry
the build-input and storage usages), 16-bit indices, positions `R32G32B32_FLOAT`; progressive visuals use slide
window 0. Grouped into BLASes by 256 m world grid cell x {opaque, alpha-tested}: opaque geometry gets
`VK_GEOMETRY_OPAQUE_BIT_KHR`, alpha-tested (pass PS `*_aref`) is non-opaque and resolved in the candidate loop.
Static builds prefer fast trace and allow compaction. Each visual gets `rt_static = true`.
**MU/tree BLAS**: one per unique mesh of `FTreeVisual` (PM: window 0), instanced with `FTreeVisual::xform`. Per root:
`rigid()` -> mask `STATIC` and `rt_static = true`; foliage tree: crown visuals (`_aref`) -> `FOLIAGE`, trunk visuals ->
`TRUNK` (forced non-opaque), `rt_static` stays false (cascades keep them). The drawn trees and bushes that stand for stock
ones are such instances too, their wood and their crowns out of the vegetation's own buffers with 32-bit indices
(`TREES.md`); a crown's triangle is a leaf, tested by the oval inside it, with no texture.
**Instance masks** (`rt/rt_common.hlsli`): `0x01 STATIC`, `0x02 STATIC_ALPHA`, `0x04 FOLIAGE`, `0x08 TRUNK`,
`0x10 DYNAMIC`, `0x20 SKINNED`, `0x40 NOSHADOW` (static geometry without a shadow pass), `0x80 ACTOR` (the player's
shadow model). Ray masks: shadow `RT_RAYS_SHADOW` = static | static alpha | dynamic | skinned | actor (the eye ray and
a lamp the player carries leave out `ACTOR`); AO `RT_RAYS_AO` = static | static alpha | trunk | dynamic | skinned |
noshadow, trunk candidates accepted only below 1.2 m above the tree root (`trunk_height`) and on their front faces;
reflections `0xFF`. The voxel terrain's chunks (up to 2048) join the top level with the moving objects.
**TLAS**: static instances + MU instances; while moving objects are traced it is rebuilt per frame, a frame that only
moves or refits what it holds updates it in place, a frame that changes nothing builds nothing.
**Build scheduling**: `da_rt_level_load()` (end of the level's load) walks the visuals on the CPU when an effect is on,
else the first frame that wants one does. The first frame that needs the scene builds it on the render thread
(`da_rt_frame_scene`, after `r_main.sync`, before any job of the frame opens): batches of at most 64 MB scratch,
compacted sizes queried, one wait, compacting copies into exact-size structures, uncompacted storage released. The
material table is built in the same step. Log: `* [rt] scene: <n> BLAS, <tris> tris, <MB> MB compacted (<MB> before),
TLAS <k> instances, <t> textures, <ms> ms GPU wait, <ms> ms total; video memory <used> of <budget> MB in use`.
**Memory budget**: estimated before building; if budget - usage - estimate < 256 MB (`memory_reserve`), the
FOLIAGE+TRUNK instances are dropped first (`~ [rt] scene: trees left out of the reflections ...`), else the scene is
refused (`! [rt] scene refused: ...`) and tried again (3.15).

### 3.4 Geometry and material tables (hit shading, alpha test)
A geometry table indexed by `InstanceID() + GeometryIndex()` (`InstanceID` = base of the BLAS's geometry records,
shared by every instance of one MU BLAS): the bindless slots and offsets of the vertex and index buffers, stride and
layout (lmap / vert / mu / fast), the albedo slot, the alpha reference, flags (alpha-tested, emissive). Texcoord
decode follows the vertex shaders (`unpack_tc_base`: SHORT2 x 32/32768 plus the tangent/binormal alpha bits for
lmap, SHORT4 x 16/32768 for mu), in `rt_geometry.hlsli`. An instance table by `InstanceIndex()`: tree root height,
baked `c_scale/c_bias` hemi/sun of MU visuals, flags.
Albedo texture = the texture bound to `s_base` in pass 0 of element 0 (fallback: the first texture), placed in the
bindless set; its mip chain never streams below 512 texels (`stream_floor`), so a reflection of what no pass draws stays sharp. Material textures go to their read layout when the
layer's texture-write generation changed (`gvk::TextureWriteGeneration`).

### 3.5 RT sun shadows (hybrid)
- **Cascade side**: `render_sun` sets `o.rt_skip_static` (and `o.rt_skip_moving`) for cascades 0 and 1 when
  `da_rt_skip_static_casters()`; `insert_static` returns early for `rt_static` visuals. Near and middle maps then hold
  only trees with foliage, grass, the casters the rays do not trace and translucent casters. The **far cascade stays
  complete**: the volumetric sun marches it, it is cached, and it covers the fade band.
- **Trace** (`rt/rt_sun_shadow.hlsl`, render size, `da_rt_sun_pass` before `r_sun.sync`): origin from hardware
  depth + inverse (jittered) projection + view inverse, offset `N*(0.01 + 0.0015 z) + L*(0.0005 z)`, TMin 0.02,
  TMax 1000; rays spread over the sun's disc (3.10); `RayQuery<ACCEPT_FIRST_HIT_AND_END_SEARCH>`, mask
  `RT_RAYS_SHADOW`, alpha-test loop for non-opaque candidates. Sky pixels skip, and so does a surface turned from the
  sun that is neither foliage nor snow: it is written as unseen (-1), which the temporal pass and the filter leave out
  and the mask reads as shadow. Of Ultra's two rays the second goes only where the frame before left the point or a
  neighbour in a penumbra (`RT_SUN_SETTLED`, the history gathered at the point's previous place). The first-person
  hands follow the world's rule; no sun ray is traced in a frame without a sun pass (`render_sun`'s own test). Output
  `$user$rt_sun_raw` R16G16F (visibility, hit distance).
- **Denoise**: temporal (`rt/rt_temporal.hlsl`, shared with AO): reproject with the velocity, bilateral history fetch
  with previous depth, 3x3 min/max clip, alpha = max(1/(n+1), 0.1), history length in the second channel, reset on
  `da_history_reset()`; spatial: two a-trous passes of a 3x3 tent (steps 1, 3), weights on the depth plane and the
  normal from the filters' guide (3.16), radius from the penumbra estimate, early out where the kernel is uniform.
  Output `$user$rt_sun` R8_UNORM. Quality Low: no jitter, no denoise (raw hard shadows).
- **Combine**: `accum_sun_near.ps` (the near and middle elements): `s = sunmask * shadow(PS) * rt` where `rt =
  da_rt.y > 0.5 ? s_rt_sun.Load(pixel) : 1`, before the SSS contact shadows. `accum_sun_far.ps`: after the distance
  fade `s = min(s, rt)`, so past the fade RT keeps static shadows at every distance. `s_rt_sun` = `$user$rt_sun`, bound
  in the light, seam and far elements of the sun's blender (`Deferred/Base/r2_rendertarget.cpp`).
- HUD self-shadow, actor shadow map, rain map: unchanged; the moving casters and the nearest lamps: 3.10, 3.12.

### 3.6 RTAO
- AO slot of `phase_combine`: when `da_rt_live(AO)`, `da_rt_ao_pass()` replaces GTAO.
- Trace (`rt/rt_ao.hlsl`): Low and Medium at half render size (per 2x2 the closest-depth pixel), then the shared
  temporal pass and a depth-aware upsample (`rt/rt_ao_upsample.hlsl`) into `rt_gtao` (x = view z, y = AO) and the
  existing guided filter `s_gtao->E[1]` -> `rt_ssao_temp`. One cosine-weighted ray around the G-buffer normal, TMax
  1 / 1.5 / 2 / 2.5 m by tier, mask `RT_RAYS_AO` (trunk rule in 3.3), visibility `1 - saturate(1 - t/TMax)^2`.
- High and Ultra (`RT_AO_INTERLEAVED`): one pixel of each 2x2 block is traced a frame, the four in turn, and
  `rt/rt_ao_temporal.hlsl` rebuilds full resolution straight into `rt_gtao`: every render pixel takes this frame's
  samples of the 3x3 traced blocks around it weighted by distance, depth and normal, only of its own surface class
  (foliage or not, from the guide, 3.16), and a history that follows the surface (the motion vectors, else the
  camera's motion through the depth), clipped to its compatible samples' range where two or more give one; a pixel
  without a compatible sample keeps its history unclipped, or takes the median of the samples around it. The 6x6
  trace texels a group reads are loaded once into group memory. The guided filter then runs as one compute pass
  (`rt/rt_ao_filter.hlsl`): the same 8x8 window and sums as `gtao_filter_pixel`, every 2x2 quad's moments formed once
  for the group in the pixel shader's order.
- `combine_1.ps` reads `s_occ` whichever pass wrote it: the traced AO, GTAO's, or a lit texel when `r2_ssao_mode` is
  `disabled` and nothing is traced. Foliage takes three tenths of the screen-space AO and its own share of the traced one.
- Grass is an AO receiver, not an occluder (not in the TLAS); crowns neither (they sway).

### 3.7 RT reflections (water and puddles)
Order inside `phase_combine`: combine_1 -> scene grab ->
**`da_rt_reflections_pass()`** -> `phase_da_puddle_refl` -> forward.
1. **Requests** into `$user$rt_refl_req` RGBA16F (cleared to 0): xy = octahedral world reflection direction, z = view
   depth of the reflecting surface, w = kind (1 puddle, 2 water).
   - Puddles: `da_puddle_refl.s` element 1, `da_puddle_refl_req.ps` = the existing mask, ripple normal and
     `vreflect` of `da_puddle_refl.ps` without the march; only where `gbd.ground` and mask > 0.004; skipped when dry.
   - Water: the forward water surfaces of the frame (`phase_water_velocity_collect`, idempotent per frame) drawn with
     `da_water_rtreq.s` (vs `water`, ps `water_rtreq` = `#define DA_WATER_RT_REQUEST` + `#include "water.ps"`,
     returning once `vreflect` is known, so the stage linkage is identical). Depth-tested less-equal, no depth write;
     underwater writes nothing.
2. **Trace** (`rt/rt_reflections.hlsl`, render size, pixels without a request exit at once): origin = pixel ray at
   request depth, offset along the reflection; TMax = min(fog end, the tier's reach: 250 / 400 / 1000 / 1500 m);
   mask `RT_RAYS_REFLECTION`; the candidate loop alpha-tests `FOLIAGE` (from Medium) and `STATIC_ALPHA` against the
   albedo alpha (mip from a ray cone). Hit resolve, shared with the glossy rays (`rt/rt_reflect.hlsli`):
   - **On-screen reuse**: a screen-space march short of the traced hit (`da_march.h`, SSR.md 3; the looks of a ray by
     tier, 3.14); a hit the frame shows (8-pixel edge margin, depth within max(0.05, 0.01 z)) takes its colour from `rt_SSR` (the lit, fogged frame, linear light).
   - **Off-screen shading**: albedo, vertex normal, sun = `L_sun_color * DA_LIGHT_DIFFUSE * N.L *` its own shadow ray (from Medium) and
     the clouds' shadow (3.13), the lamps of 3.15, ambient = hemi x `L_hemi_color` + `L_ambient`, emissive materials
     added; then the haze (camera to hit: the frame's amount, the colour of its full depth, WEATHER.md) and the current exposure, so both paths are the scene's linear light
     (`OUTPUT_TRANSFORM.md`).
   - Miss: alpha 0.
   Output `$user$rt_refl` RGBA16F (rgb, confidence: 1 hit, edge-faded for reuse, 0 miss).
3. **Consumers** (runtime branch on `da_rt.x`, no permutation, not under `USE_REFLECTIONS`, so RT reflections work on
   every preset):
   - `water.ps`: when the request depth at `pos2d` matches this fragment's depth (of two water bodies behind each
     other the far one keeps SSR), `reflection = lerp(env, rt.rgb, rt.a)` with the RT reach instead of
     `WATER_SSR_END`; the SSR branch is not executed then.
   - `da_puddle_refl.ps`: `refl = rt.a > 0 ? float4(rt.rgb, 1) : da_puddle_sky(...)` instead of `da_puddle_march`.
No denoiser; the anti-aliasing or the upscaler resolves aliasing; water is already high in the reactive mask.

### 3.8 Dynamic and skinned objects
- Rigid dynamic renderables (`MT_NORMAL`/`MT_HIERRARHY`/`MT_SKELETON_RIGID` children) within the tier's rigid radius
  (3.14): BLAS per model mesh, built on first use (at most `new_objects` new ones a frame) and cached, instanced per
  frame with the renderable's world (bone world for rigid bone parts), mask `DYNAMIC`.
- Skinned: the parts of the nearest `characters_most` characters within `characters_radius` that hang on more than one bone,
  over the very vertices the views draw (`VULKAN_RENDERER.md`, section 17); BLAS fast build with update, refitted every
  frame, rebuilt every 30 frames; mask `SKINNED`.
- Since 3.10 both cast the traced sun shadow too.

### 3.9 RT reflections of glossy surfaces (after DOOM Eternal)
DOOM Eternal traces a mirror ray for every glossy pixel its screen-space reflections cannot answer, at half resolution
with a per-frame offset in each 2x2 block, and rebuilds the full resolution with a temporal upscale; its composite puts
the result in place of the probes in the specular term. Here the opaque surfaces reflected only the sky's cube
(`hmodel.h`, `env_s`); from Medium on they reflect the traced world:
- **Order:** after the AO slot and the GI, before `combine_1` (`da_rt_gloss_pass`).
- **Trace** (`rt/rt_gloss.hlsl`, half resolution): one pixel of each 2x2 block per frame, the four in turn; pixels with
  a G-buffer gloss of 0.03 and more (full weight from 0.12; the rain's wetness raises the gloss of wet surfaces), not
  foliage, not snow. The mirror direction spread by the roughness (cone tangent 0.35 * (1 - gloss)^2), 250 m at most,
  the crowns only on Ultra (below it the rays pass them and a card test dims what lies beyond one, `gl_canopy`). Then as
  the water's rays (`rt/rt_reflect.hlsli`): a screen-space march short of the traced hit, the hit from the screen where
  the frame shows it, else shaded off screen - but linear: the frame's colour is the previous frame's linear
  `combine_1` output (its third target, `$user$rt_gloss_scene`, bound only while the pass runs), reprojected, and the
  off-screen shading skips the exposure but takes the camera's haze. Output premultiplied by the confidence, with the
  hit distance. The alpha test goes by the ray's footprint (`gl_trace`, `GL_FOOTPRINT`): up to where the footprint -
  the pixel's share and the roughness's cone - is a leaf (0.08 m) wide, every candidate's texel is tested; past it the
  closest card is found as if opaque and its texel tested at the footprint's level, an open texel giving way to the
  next card behind it up to four times.
- **Temporal upscale** (`rt/rt_gloss_temporal.hlsl`, full resolution): the 3x3 blocks around a pixel weighted by
  distance (Gaussian), depth and normal, in a tonemapped space (x / (1 + max x)); their mean and spread clip the
  history (1.5 sigmas), which follows the hit's parallax on a coplanar surface and the surface elsewhere; a pixel next
  to a fresh sample takes it (0.85 of the peak weight), others keep at least 10 % fresh. History pair
  `$user$rt_gloss_hist0/1`, result `$user$rt_gloss`.
- **Consumer:** `combine_1` (`hmodel_parts`): `env_s = env_s * (1 - a) + rgb` while `da_rt.x` is 2, so the material's
  specular weight, the specular occlusion and the fog apply to the traced image as they did to the cube. A miss keeps
  the cube. They do not dim by the sky seen (that hid every reflection indoors).
- **Cost** (RTX 3070 Laptop, DLSS Balanced, rain): 0.7 ms on a wet road outdoors. `r__rt_debug 5` shows the result
  (dark blue: the cube stays).

### 3.10 Moving casters everywhere: the traced sun shadow of everything but the vegetation
The characters, the player and every moving object are in every effect, the sun's rays included:
- **Selection** (`da_rt_select_moving`, `da_rt_scene.cpp`, on the main thread before the frame's jobs): the renderables
  around the camera (`q_sphere`, the tier's rigid radius), supported visual types only; characters within the skinned
  radius, the nearest `characters_most`, chosen before any of them is asked what he carries or is posed; the player's
  first-person shadow model (`CCustomHUD::Actor_Shadow_Parts` -> `CActor::shadow_parts`, mirrored when the left-handed
  mode mirrors the HUD) as instances of their own with mask `ACTOR`. A root whose casting part could not be taken (a BLAS
  not built yet) is left to the cascades whole for that frame.
- **Handover**: `o.rt_skip_moving` (set with `rt_skip_static` for the near and middle cascades) skips a renderable only
  when the previous frame's TLAS traced it; the actor's shadow model likewise (`da_rt_traces_actor`). No frame without
  a shadow while a BLAS builds.
- **Masks**: 3.3. Parts that cast no shadow (the stock `NOSHADOW` flags) carry mask 0x40 and are seen only by
  reflections, AO and GI.
- **Sun rays** (`rt/rt_sun_shadow.hlsl`): spread over the sun's real disc (tan 0.0046542), `sun_rays` of them per pixel
  (2 on Ultra); a pixel shadowed by a moving caster writes its hit distance negative, and the temporal pass then takes
  at least half the new frame there (no ghost trailing a walking character).
- Vegetation stays in the cascades: the crowns, shrubs and grass sway with the wind service. The scene holds the drawn
  trees and bushes standing still, for reflections, AO and GI (`TREES.md`), and the reeds as clumps of the blades that grow there (`GRASS.md`, reed beds).

### 3.11 Diffuse global illumination (`r__rt_gi`; its consumer is 3.15)
- **Trace** (`rt/rt_gi.hlsl`, half resolution): cosine rays around the G-buffer normal (`gi_rays`), `gi_reach` metres,
  mask 0x7B (the world without the crowns' cards and the player's shadow model). One pixel of each 2x2 block is traced a
  frame (the glossy pass's pattern), on Ultra by two rays.
  - Miss: counts toward the share of rays that reached the sky. From Medium a canopy test (one opaque any-hit query
    against the crowns, mask `FOLIAGE`, 40 m) lets 30 % through a crown in full leaf, more by the leaves it has lost
    (`rt_canopy`). A crown without a leaf today is out of the scene (`da_rt_shed_crowns`: its instance's mask, set anew
    when the day's leaves change): under bare bushes the snow lay in round dark spots of the summer's shade. A miss below
    the horizon is the far ground under a drop: no sky share.
  - Hit: its albedo times the direct light on it (3.15), plus the world cache's light there.
  - A hit the screen does not show sends, in every eighth visit of a pixel, one more ray of its own: its light goes into
    the world cache at the hit (3.15).
  Output: radiance and the sky share.
- **Temporal** (`rt/rt_gi_temporal.hlsl`): rebuilds full resolution from the 2x2 pattern, reprojects the history with
  the velocity, clips it against the 3x3 neighbourhood (2.5 sigmas), `gi_frames` frames of history, a pixel next to its
  own fresh sample takes 0.35 of it. The trace texels an 8x8 group's neighbourhoods read (6x6 at half resolution, 10x10
  at full, `GT_TILE`) are loaded once into group memory with their surfaces and tonemapped colours; the surfaces come
  from the guide (3.16). It also writes the world cache (3.15).
- **Filter** (`rt/rt_gi_filter.hlsl`): `gi_filter` a-trous passes of a 3x3 tent (steps 1, 3, 6), weighted by the depth
  plane, the normal and the luminance. Whether the sequence of 3.17 leaves one of them nothing to do is not measured, so
  the tiers keep their counts. The measurement: a fixed camera and a pinned weather, the variance of the filtered light
  after 12, 24 and 48 frames with the tier's passes and with one fewer, and the slots `rt_gi_filter1` to `3` for what a
  pass costs; a pass goes from a tier whose variance grows by less than a tenth. The occlusion has no such pass: one
  guided filter follows its accumulation (3.6).
- The fog and the haze come after, in the combine, as for every surface.

### 3.12 Ray traced lamp shadows
The nearest lamps take their shadow from rays instead of the atlas (`da_rt_lamps_select`, `r2_R_lights.cpp`, before the
atlas packing; the mask target exists while `r__rt_shadows` is on and the tier traces lamps):
- **Choice**: the owners (a point lamp's six faces go together) sorted by the distance from the camera to their sphere,
  `lamps_max` of them (Medium 8, High 16, Ultra 32), shadowed or not. A lamp keeps its map when the procedural shrubs
  cast into it (`da_veg_light_casts`) or its sphere reaches past the characters the scene traces round the camera
  (`characters_radius`). A lamp's light in the air is traced on its own (3.18) and holds no map.
- **Trace** (`rt/rt_light_shadow.hlsl`, render resolution, after the G-buffer, every lamp in one dispatch
  `da_rt_lamps_pass`): two bits a lamp in one `R32G32_UINT` texel (`$user$rt_lamps`) - the count of its rays that
  reached the pixel, the volume dividing by the rays (`da_lv_axes[0].w`) -, 30 MB at 2560x1440. A ray from every pixel
  inside a lamp's reach toward a point of its bulb (radius 5 cm, jittered frame by frame; `lamp_rays` rays, 2 on Ultra)
  that stops 15 cm short of the fixture (a formerly unshadowed lamp's: 6 % of its range, 15-60 cm, as such lamps are
  often sunk into their ceiling). Mask `RT_RAYS_SHADOW`; a lamp the player carries (`bNeverDemote`) is not shadowed by
  his own body. A surface facing away from a lamp traces nothing (but leaves and blades lit through and snow, whose light
  wraps).
- **Consumer**: the light volumes (`da_light_volume.ps`): flag `DA_LV_SHADOW_RT`, the record's third word is the slot;
  the masks at t29 (the projectors t18..t28). A traced spot projects its texture through its own frame as an
  unshadowed spot does. The traced faces light after the atlas batches. A frame whose dispatch failed lights them
  unshadowed.
- Timer `rt_lamps`.

### 3.13 Clouds and fog in the traced light
- `rt_cloud_transmittance` (`rt_material.hlsli`): the cloud deck's map (`$user$cloud_map`, its alpha) sampled where the
  sun's ray crosses the deck base; every traced sun term off screen (reflections, glossy surfaces, GI hits) multiplies
  it in (`RF_CLOUDS`), as the sun accumulation does for the screen.
- Fog: the frame copy is fogged from the camera, as the screen-space reflections expect it; the glossy pass fogs its
  off-screen hits the same way (`rt_fog_apply`, camera to hit) so both blend without a seam. The water's reflections
  stay in the exposed, fogged space of `rt_SSR` (3.7).

### 3.14 Quality tiers (`configs\engine\ray_tracing.ltx`, where every number of the tracing stands; latched per frame)
| | Low | Medium | High | Ultra |
|---|---|---|---|---|
| Sun: jitter, denoise, rays a pixel | no, no, 1 hard | yes, yes, 1 | yes, yes, 1 | yes, yes, 2 in a penumbra |
| AO: resolution, reach, history | half, 1 m, 16 | half, 1.5 m, 32 | interleaved full, 2 m, 32 | interleaved full, 2.5 m, 48 |
| Reflections: reach, crowns, sun rays | 250 m, no, no | 400 m, yes, yes | 1000 m, yes, yes | 1500 m, yes, yes |
| Screen-space march of a mirror ray, looks at most: water, glossy | 48, off | 56, 48 | 64, 48 | 96, 48 |
| Glossy surfaces | off | half resolution | half resolution | half resolution, the crowns too |
| Moving objects: rigid / characters | 40 m / 20 m, 6 | 60 m / 30 m, 12 | 80 m / 40 m, 16 | 120 m / 60 m, 24 |
| GI: resolution, rays, reach, history, filter, canopy | half, 1, 25 m, 24, 2, no | half, 1, 35 m, 32, 2, yes | half, 1, 50 m, 32, 3, yes | half, 2, 60 m, 48, 3, yes |
| Lamps traced, rays | 0 | 8, 1 | 16, 1 | 32, 2 |
| World cache of the traced light (3.15) | no | yes | yes | yes |

The trace resolutions and the targets follow the quality the renderer started with (targets are made at the renderer's
start and at a `vid_restart` after a change).

### 3.15 The light really bounces
The global illumination keeps the stock ambient and adds what a bake cannot know: the light of the lamps, the fires and
the player's torch bouncing, and what blocks the sky that the bake never resolved. (Replacing the stock ambient with the
traced sky light only halved a room's brightness: the level's bake is generous, and the sun is weak under the cloud deck
most of the time.)
- **The stock ambient stays and the traced light goes over it** (`combine_1.ps`, constants `da_rt_gi`): where the rays
  saw less of the sky than the baked hemisphere says (`seen = (sky share + 0.1) / (hemi + 0.1)`), `occlusion` (0.7)
  of the shortfall comes off, to `floor` (0.4) of the stock at least (the procedural foliage keeps its own baked
  occlusion); then the bounced light is added at `gain` (1). The contact occlusion keeps half its share where the
  GI ran. The HUD keeps the stock ambient.
- **The bounced light is the direct light's** (`rt/rt_gi.hlsl`): a ray's hit sends back its albedo times the direct
  light on it - where the screen shows it, this frame's accumulator (every lamp with its shadow and projector, the sun
  with its cascades) and the G-buffer's albedo; off screen, the sun by its own shadow ray (cosine, LIGHT_MUL1, the
  clouds' shadow, the crowns' card test) and the lamps round it - plus the bounced light the world cache holds at the hit;
  the two blend over the band at the screen's border, and the albedo is kept below 0.9 (through the cache every bounce
  feeds the next).
- **Every lamp is a light the rays' hits take**, on the screen or behind the camera: an off-screen hit walks the lamps
  that reach its cell of the world light grid (`LIGHT_VOLUMES.md`, section 8; its buffers are t14 and t15 of the GI, the
  glossy and the water reflections, its levels in `RtLights`). `rf_hit_lamps` takes them in one pass: a lamp drawn by its
  share of their unshadowed light (a single-sample reservoir), its light over its share, one shadow ray; the GI saves that
  ray where the lamps bring less than 3 % of the sun's and the bounced light already at the hit. The water's reflections,
  which have no temporal pass, trace the four strongest lamps each and take the rest unshadowed (`rf_hit_lamps_each`). In
  the GI the hit's triangle is fetched once, a wall seen through its back is rejected by the interpolated normal before
  anything else is read, and the hit's albedo is read only where the screen does not show the hit.
- **The world cache of the traced light** (`rt/rt_cache.hlsli`, `rt/rt_gi_cache.hlsl`, 16 MB, every tier but Low): cells
  of 25 cm within 16 m of the camera, doubling with each doubling of the distance, by the axis the normal faces, two
  cells a key. A cell holds the bounced light that arrives there; a hit of the GI and of the reflections adds it to what
  lights the hit, and so the light bounces again.
  - **What the screen shows** writes its settled light: the GI temporal pass adds the world pixels' bounced light (about 64
    pixels a cell and a frame: near the camera a share of the pixels that see it), each as eight samples.
  - **What it does not show** is written by the rays: of the traced pixels one in eight a frame, in turn, sends one ray more
    from its last hit, cosine-weighted about the hit's normal and shaded like any other, and adds what it brings to the
    hit's cell as one sample (a ray to the sky adds none: the stock ambient has the sky). The light behind the camera
    and round the corner is what is there, not what was last looked at, and a turn of the head finds it settled. A hit the
    screen shows costs no such ray.
  - **The adding** is in integers. A cell is one key's in a frame, taken by a compare-exchange, so two keys never mix and every
    sample of a key counts; a key keeps its cell while it is written, another takes only a free cell or one unwritten for
    60 frames, and a cell unwritten for 300 is let go.
  - **The resolve** takes the frame's mean in by its share of the samples: a running mean of 63 of them, of which a frame
    replaces 15 % at most; a reader takes a cell of fewer than eight samples by their share of eight. A cell met by a ray now and then averages them over seconds; one the screen fills takes 90 % of
    a change of light in 15 frames.
  - Cleared when made, for every new scene (`da_rt_scene_epoch`), after a pause of the GI and on a cut
    (`da_history_reset`).
  - `python tools\qa\render\radiance_cache.py` plays the adding in random orders in a table too small for its keys (no key's
    light in another's cell) and the resolve over single rays (their mean kept, ten times calmer).
- **Every lamp casts a traced shadow** within `lamps_max` (3.12), the ones the stock lit unshadowed too.
- **The first-person hands and what they hold** are in the traced light (`rt_hud_world`: the G-buffer's z through the
  HUD projection, `RtView.hud`): their GI, their glossy reflections (traced only, no screen march), their sun shadow and
  the traced lamps' shadows leave where they are in the world, past the player's own shadow model. A first-person pixel
  is one drawn below the HUD's depth slice (`rt_is_hud`, `RtView.frame.w` = `r2_hud_depth_limit`); its histories stay on
  its pixel, its temporal and filter passes take hand samples only.
- **NPCs whole**: what a character carries (the parts of its `SceneProxy`: the active item of a
  `CInventoryOwner` unless hidden, the attached items of a `CAttachmentOwner` after the carrier's bones) enters the scene
  with it as roots of its own; the cascades leave every visual of an object traced whole (`da_rt_traced_visual`) to the
  rays.
- Debug views (`r__rt_debug`): 6 the bounced light, 7 the sky share, 8 the first lamps' visibility, 9 the sky the rays
  saw (red) against the baked hemisphere (green).
- **A scene refused for the video memory** is tried again after 120 and 900 frames (`g_rt_retry`): a restart's old
  targets and a load's textures settle over seconds. After that, every 300 frames the budget alone is asked, and the
  level is walked again only when the memory the refused build needed is free. The reserve is 256 MB: the budget is what
  the system grants the process past what the desktop and the other programs hold, and the build's scratch and
  uncompacted structures go back after it. An 8 GB card at 2560x1440 on Ultra (Cordon) holds 6.7 to 6.9 GB of its
  7.25 GB granted before the scene's 170 MB, which a 512 MB reserve refused.
- The rays' cost cut (18.12.2026; a save at a campfire in the Cordon village, 2560x1440, Extreme, Ultra, FXAA; GPU ms
  before / after): the frame 37.9 / 28.7; GI 9.8 / 4.6 (its trace 4.7 / 2.3 by half resolution and two rays, its filter
  3.6 / 1.6 by the 3x3 kernels), the sun 4.7 / 2.5 (the rays skipped and the lone ray of a settled point, 3.3 / 1.8; the
  filter), glossy 2.8 / 1.3 (half resolution), AO 2.3 unchanged. The two pictures side by side show no difference.

### 3.16 The filters' guide

`rt/rt_guide.hlsl` writes one texel a render pixel, once a frame after the G-buffer is final, by the first pass that
asks for it (`da_rt_guide`): x the linear view z (exactly as `rt_linear_z` gives it, negated on the first-person
hands, 0 on the sky), y the view normal, octahedral in 16 and 15 bits, and bit 31 a foliage pixel (`rt_common.hlsli`
`RtGuide`). The sun's a-trous passes (`rt_atrous.hlsl`), the occlusion's temporal pass (`rt_ao_temporal.hlsl`) and
the global illumination's temporal and filter passes read it in place of the depth, position and normal targets; the
traced shadows, the occlusion and the global illumination are not ready without it.

### 3.17 Sampling

Every random number of the averaging passes comes from `da_sampling.h` (the screen-space reflections' too). A pixel walks
one low-discrepancy sequence: R2 (the plastic number) for a direction or a point of a light, the golden ratio for a third
number - a lamp picked, a depth inside a slice of the air. It advances by one a ray, `visit * rays + ray`, where a visit is a frame that
traces the pixel: `frame` where every pixel is traced, `frame >> 2` where the four pixels of a 2x2 block take turns
(the interleaved occlusion, the global illumination and the glossy reflections at half resolution). A sequence stepped by
the frame number in such a pass, or by the ray in a pass of two rays, repeats itself: four R2 steps move the first number
by 0.0195 alone, and ray 1 of a frame is ray 0 of the next.

Neighbouring pixels start at offsets that fill the square together: interleaved gradient noise for the first number, the
R2 lattice over the pixels for the second. `tools/qa/render/ray_sequence.py` ports both and measures them. The error of a
cosine hemisphere's visibility after 8 visits of one ray: 0.086 for a pixel by itself, 0.014 after one a-trous pass, against
0.134 and 0.016 for a sequence stepped by the frame and 0.147 and 0.040 for white noise. Offsets from a blue noise tile
gave 0.087 and 0.020: the filters' small kernels average the lattice better, so there is no such texture. Every pass has a
stream of its own (`RT_STREAM_*`), so two passes never trace one pattern.

### 3.18 The lamps in the air

While the traced shadows are live and the volumetric lights on, the lamps light the air by rays
(`rt/rt_air_lamps.hlsl`, `da_rt_air_lamps_pass`, from `phase_froxel_apply` after the last lamp; `VOLUMETRIC_LIGHT.md`,
section 4). For every froxel of the lamps' volume that takes a sample this frame - half of them in turn -: the cells of the
world light grid (`LIGHT_VOLUMES.md`, section 8) its stretch of the view ray crosses, of their lamps the ones the camera sees
light by, a sample inside the stretch each one lights, one lamp drawn by its share of the light, and one ray from its sample
to it that stops short of the fixture as the surfaces' does (`da_rt_lamp_fixture`). The atlas batches leave the air alone then (`da_lv_draw` returns no lamps for it).

## 4. Integration points (`src/Layers/Vulkan`)

| File | Part |
|---|---|
| `Core/vk_device.cpp` | ray queries enabled when the device has `VK_KHR_acceleration_structure` + `VK_KHR_ray_query` (with `VK_KHR_deferred_host_operations`), buffer device address, `shaderInt64`, the bindless indexing features and a scratch alignment of at most 256; the bindless set (up to 65536 of each kind); `caps.rayQuery` |
| `Core/vk_raytracing.cpp` | 3.2 |
| `Deferred/da_native_caps.cpp` | `raytracingTier` 11 with ray queries, else 0 |
| `Render/FBasicVisual.h` | `bool rt_static{}` |
| `Render/r__dsgraph_structure.h`, `r__dsgraph_build.cpp` | `o.rt_skip_static`, `o.rt_skip_moving`, early return in `insert_static`; reset in `alloc_context` |
| `Deferred/Base/render_phase_sun.cpp` | `rt_skip_static = cascade_ind < 2 && da_rt_skip_static_casters()` |
| `Deferred/Base/r2_R_render.cpp` | `da_rt_frame_scene` after `r_main.sync`; `da_rt_sun_pass` before the sun's accumulation |
| `Deferred/Base/r2_R_lights.cpp` | `da_rt_lamps_select`, `da_rt_lamps_pass` |
| `Deferred/Base/r2.cpp` | `da_rt_device_create/destroy`; `da_rt_frame_begin()` in `OnCameraUpdated`; `da_rt_traced_visual` |
| `Deferred/Base/r2_loader.cpp` | `da_rt_level_load()` / `da_rt_level_unload()` |
| `Deferred/Base/r2_rendertarget.cpp` | `da_rt_targets_create` with the targets; `s_rt_sun` in the sun's blender |
| `Deferred/r4_rendertarget_phase_combine.cpp` | `da_rt_ao_pass`, `da_rt_gi_pass`, `da_rt_gloss_pass` before combine_1; the grab condition; `da_rt_reflections_pass` |
| `Render/da_veg.cpp`, `Render/da_reeds.cpp` | the scene let go and gathered again when the plants or reeds detach or return models |
| `Render/Blender_Recorder_StandartBinding.cpp` | binder `da_rt` = (reflections, shadows, AO, quality) live this frame; the GI constants |
| `Deferred/xrRender_console.cpp` | commands (4.1), `r__caps` `rt`, `rt_tier` |
| `Backend/GpuTimers.cpp` | `RtScene`, `RtSun`, `RtAO`, `RtRefl`, `RtGloss`, `RtGI`, `RtLamps`; `[gpu]` fields `rt_scene=` ... `rt_lamps=`, the `[gpu.rt]` line per dispatch (`VULKAN_RENDERER.md` 8) |
| shaders `accum_sun_near.ps`, `accum_sun_far.ps`, `combine_1.ps`, `water.ps`, `da_puddle_refl.ps`, `da_puddle_refl.s`, `da_light_volume.ps` | 3.5-3.7, 3.12, 3.15 |
| `configs/dead_air_x64_video_options.ltx`, `ui/ui_mm_opt.xml`, `ui/ui_mm_opt_16.xml`, `scripts/ui_mm_opt_video.script`, `text/{rus,eng}/dead_air_x64_video.xml` | section 7 |

### 4.1 Console contract (saved, never written by `_preset`)
| Command | Type | Values | Notes |
|---|---|---|---|
| `r__rt_reflections` | integer 0/1 | default 0 | applied at `vid_restart` |
| `r__rt_shadows` | integer 0/1 | default 0 | applied at `vid_restart`; the lamp shadows of 3.12 and the lamps in the air (3.18) come with it |
| `r__rtao` | integer 0/1 | default 0 | applied at `vid_restart` |
| `r__rt_gi` | integer 0/1 | default 0 | applied at `vid_restart`, global illumination (3.11) |
| `r__rt_quality` | token | `st_rt_low` 0, `st_rt_medium` 1, `st_rt_high` 2, `st_rt_ultra` 3; default medium | applied at `vid_restart` |
| `r__rt_debug` | runtime integer 0..9 | 0 off, 1 sun mask, 2 AO, 3 reflections, 4 primary-ray albedo vs G-buffer, 5 glossy reflections, 6-9 (3.15) | QA diagnostic, not saved; every view but 3 is taken before the scene is combined, all are drawn over it before the forward passes |
| `r__caps` | + `rt=` (RT usable this session), `rt_tier=` (11 with ray queries, else 0) | | |

`-vk_no_rt` on the command line makes the device without ray queries (troubleshooting). Effects switch on and off through
`vid_restart`: the targets are made with the renderer (the first effect on also creates the pass pipelines); the scene
is built on the next frame when missing and freed when every effect is off (`* [rt] scene freed: ...`). Where RT is
unavailable, saved values are switched off at start with one log line.

## 5. Data and resources

| Resource | Format | Lifetime |
|---|---|---|
| static + MU BLASes | compacted, each in a buffer of its own (256-byte aligned) | level |
| TLAS | rebuilt or updated per frame while moving objects are traced | level |
| build scratch / uncompacted | at most 64 MB scratch per batch | first frame of the level |
| moving-object scratch | 32 MB | level |
| geometry / instance / material tables | raw buffers by device address | level |
| frame data (instances, per-frame tables, bone palettes) | the context's frame memory by address | frame |
| `$user$rt_sun_raw`, `$user$rt_sun_hist0` and `1`, `$user$rt_sun` | RG16F, RGBA16F x2, R8; render size | renderer |
| `$user$rt_ao_half`, `$user$rt_ao_hist0` and `1`, `rt_gtao`, `rt_ssao_temp` | RG16F, RGBA16F x2 at the AO resolution; existing | renderer |
| `$user$rt_refl_req`, `$user$rt_refl` | RGBA16F x2, render size | renderer |
| glossy: raw, distance, history x2, result, scene copy | RGBA16F, R16F (half), RGBA16F (full) | renderer |
| GI: raw, z, history x2, aux x2, temp, result; world cache | RGBA16F / R32F (half), RGBA16F / RG16F (full); 16 MB buffer | renderer |
| `$user$rt_lamps` | R32G32_UINT, render size | renderer |
| filters' guide | one texel a render pixel (3.16) | renderer |

What a frame makes for itself - all of the render targets above but the histories, the GI's aux pair and the glossy
reflections' scene copy - lies in the memory such targets share (`VULKAN_RENDERER.md` 13): a pass that comes to read one is
a line in the table of `Render/FrameTargets.cpp`.

Bindings: inputs t0-t15, the scene at t16 (an SRV over the top level's storage), outputs u0-u7, constants b0 (one
256-byte-aligned buffer written per dispatch), samplers s0 linear wrap (anisotropic 4), s1 point clamp, s2 linear
clamp, s3 comparison; the bindless set and the push constants of 3.1. The layer orders the bound inputs and outputs
like any dispatch; what the passes read by address or through the bindless set is ordered by `gvk::AccelBarrier`
(`VULKAN_RENDERER.md` 8).

## 6. Shaders

DXC (`cs_6_5`, HLSL 2021) to SPIR-V, in `gamedata/shaders/r3/rt/`: `rt_common.hlsli` (constants, bindings,
reconstruction, octahedral, streams, guide), `da_sampling.h` (3.17), `rt_geometry.hlsli` (vertex/texcoord decode, alpha test),
`rt_material.hlsli` (albedo, hemi, off-screen lighting, lamps, clouds, fog copies of combine_1),
`rt_reflect.hlsli`, `rt_cache.hlsli`, `rt_guide.hlsl`, `rt_sun_shadow.hlsl`, `rt_temporal.hlsl`, `rt_atrous.hlsl`,
`rt_ao.hlsl`, `rt_ao_temporal.hlsl`, `rt_ao_upsample.hlsl`, `rt_ao_filter.hlsl`, `rt_reflections.hlsl`,
`rt_gloss.hlsl`, `rt_gloss_temporal.hlsl`, `rt_gi.hlsl`, `rt_gi_temporal.hlsl`, `rt_gi_cache.hlsl`,
`rt_gi_filter.hlsl`, `rt_light_shadow.hlsl`, `rt_probe.hlsl` (the start probe), `rt_debug.hlsl`. The
request passes `water_rtreq.ps`, `da_water_rtreq.s`, `da_puddle_refl_req.ps` and the consumers of section 4 are
ordinary engine shaders. Pipelines are created with the device or its targets, never on a frame; a pass that does not
compile is logged once (`! [rt] <file> does not compile`) and its effect stays off.

## 7. UI (not in presets)

`dead_air_x64_video_options.ltx`: rows `rt_reflections`, `rt_shadows`, `rt_gi`, `rtao` (checks) and `rt_quality` (a
list of four), group `[group_rtx]` in `[groups] order = screen, quality, aa, rtx, image, effects, color`; captions
`ui_mm_da_rt_*`, hints `st_da_x64_video_hint_<row>`. The rows apply at the renderer's restart.
`ui_mm_opt_video.script`: while `caps.rt ~= 1` every RTX row is greyed with `st_da_x64_video_hint_rt_unsupported`;
`rt_quality` is greyed with `st_da_x64_video_hint_rt_quality_off` while none of the effects is ticked.
Presets: `rspec_*.ltx` and `xrRender_sync_preset_derived` never name `r__rt_*`.

## 8. Fallback

| Situation | Behaviour |
|---|---|
| No ray queries (`raytracingTier < 11`), no DXC or shader model below 6.5, the bindless set missing, a failed probe, `-vk_no_rt` | `rt=0`, `* [rt] unavailable: <reason>` (`!` when a chain that should have worked failed), saved values switched off, rows greyed |
| Scene over the video memory budget | foliage dropped first, else no effect until the memory allows (3.15); cascades, SSR and the preset AO take over the same frame through the latch |
| Build failure | `! [rt] no ray traced effects on this level` |
| A pass that does not compile | that effect off |
| Menu, loading, PDA/UI-only frames | no dispatch |
| A frame without motion vectors | histories reset, raw signals used |

## 9. Test plan

Scenarios (`tools\qa\Run-WaterQa.ps1 -Scenario <name>`, `-ExtraArgs '-always_active'`):
- `tools/qa/water/rtx_check.lua`: steps `rt_off`, `rtao`, `shadows`, `refl`, `all`, `all_low`, `all_high`,
  `all_dlss_q` (needs DLSS), `back`, and with `qa_debug = true` the views `debug_sun`, `debug_ao`, `debug_refl`,
  `debug_albedo`; each step sets its commands, restarts the renderer when the effects change, settles, shoots,
  measures the frame rate and logs `[qa] step <name> rt=... fps <x> caps <r__caps>`; RT steps are skipped where
  `rt=0`. Globals `qa_only`, `qa_tga` (parity mode), `qa_sway` (a second shot 1.2 s later for the sway check).
- `tools/qa/water/rtx_ab.lua`: one spot and heading, nothing traced, then each effect alone, then all, the debug views
  6-8, every quality (`-Save rainhouse`).
- `tools/qa/water/rtx_tour.lua`: every effect off, then on, at four headings with a rifle, a detector and empty hands,
  with a frame-rate window per config (`-Save qa_meadow`).

| Run | Save | Pass criteria |
|---|---|---|
| `rtx-pedro` | `qa_pedro` | `[rt] scene` line; no FATAL, no device loss, no `! [rt]`; per-step captures without black or NaN pixels |
| `rtx-foliage` | `foliage`, `qa_sway = true` | crown shadow region differs between the two shots with `shadows` as with `rt_off` (mean abs diff > 2/255), a static wall shadow region stays within 1/255 |
| `rtx-trees` | `trees` | tree shadows present with RT shadows; no shadow doubling on MU props (prop shadow luminance within 10 % of `rt_off`) |
| `rtx-water` | `fogqa` | with `refl` the reflection region past 45 m differs from the env-only frame (far shore present); no seam across the SSR/RT boundary |
| `rtx-debug` | `qa_pedro`, `qa_debug = true` | `r__rt_debug 4` albedo view matches the G-buffer albedo |
| `rtx-validation` | `qa_pedro`, `-ExtraArgs '-always_active -vkdebug'` | no validation error |
| `rtx-restart` | `qa_pedro` | each row toggled through `vid_restart`: no crash, video memory back to the start |
| `rtx-levelchange` | `qa_quest` | the scene rebuilt on the new level, the old one freed (log sizes) |
| `options` | `options_tab.lua` | the RTX header and its rows visible; greyed with the unsupported hint where `rt=0` |

## 10. Performance (RTX 3070 Laptop)

- 17.10.2026, 2560x1440 Extreme, DLSS Balanced, every RTX effect of that day (sun shadows, occlusion, reflections) on at
  High, the laptop in a slower power state: 44.7 FPS with ray tracing, 46.4 without; on the marsh (`bolota`,
  reflections on the water) 33.5. GPU passes: scene 0.28 ms, sun 0.6, occlusion 0.75, reflections 1.6-2.1
  (`VULKAN_RENDERER.md` 10).
- Glossy reflections: 0.7 ms on a wet road at DLSS Balanced (3.9).
- 18.12.2026, Ultra at 2560x1440 Extreme with every effect: 3.15, last item.

## 11. Risks

1. **Shadow handover correctness** - one flag (`rt_static`) decides RT vs cascade for every static visual, the moving
   ones follow the previous frame's TLAS; the far cascade keeps everything and combines with `min`. A misclassified
   visual shows as a missing or doubled shadow; `rtx-trees`/`rtx-foliage` catch it. Swaying geometry is never in a
   shadow ray's mask.
2. **Texcoord/format decode** in hit shading (quantized SHORT2/SHORT4, lmap secondary bits) - `r__rt_debug 4` compares
   against the G-buffer.
3. **The seam** between on-screen reuse and off-screen shading - same fog and exposure, edge fade.
4. **fp16 G-buffer depth** - origins come from the hardware depth; bias scales with distance.
5. **Synchronization the layer cannot see** - builds and compacting copies are read by
   address or through the bindless set; `gvk::AccelBarrier` orders them, validation covers it.
6. **Texture state** - material textures read bindless rely on the write generation; a texture reloaded in place would
   otherwise be read in the wrong layout.
7. **Video memory on 6-8 GB cards with frame generation at 1440p** - the budget check degrades before failing and
   retries (3.15).
8. **Level load hitch** on the first frame (scene build on the render thread) - bounded by the batch size, logged.
9. **Temporal ghosting** of shadow/AO/GI under fast motion - variance clip, history reset on disocclusion and
   `da_history_reset`.
