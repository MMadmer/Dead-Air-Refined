# Vulkan-native renderer: a study of the DOOM Eternal frame

A comparison study for the speed work of `PERF_DESIGN.md`. It reads how the Vulkan renderer of DOOM Eternal
(id Tech 7) builds one frame and names what the deferred Vulkan renderer of this repository could take from it.
Nothing of the game is reproduced: no shader code, no asset, only counts, formats, timings and names.

Sources and their marks:
- **[C]** RenderDoc text dumps in `D:\Tools\RenderDoc\caps`, made by `rdc_dump.py` (phase 1: structured data
  without replay - images, buffers, memory, render passes, pipelines; phase 2: replay - per-frame call counts,
  every barrier and render pass begin, GPU time per action) and `gpu_times.py`. `doom_play.txt` holds phase 1 of
  `doom_play.rdc` (its phase 2 failed at replay open), `doom_play.p2.txt` phase 2 of the same capture,
  `doom_mars.p1.txt` phase 1 of `doom_mars.rdc` (269 draws a frame: a light scene, used only to confirm device
  and formats). `doom_hall.rdc` has no dump. Event ids (`eid`) below are those of `doom_play.p2.txt`.
- **[E]** Names of console variables in the game's executable (`DOOMEternalx64vk.exe`, 1154 names of the
  `r_`/`vt_`/`image_`/`com_` families extracted; 1019 begin with `r_`). A name shows that a mechanism exists, not
  that it was active in the capture.
- **[P]** Published material: "Rendering the Hellscape of DOOM Eternal" (Geffroy, Gneiting, Wang; Advances in
  Real-Time Rendering, SIGGRAPH 2020) and public frame analyses of id Tech 6/7.

GPU times are replay times of `doom_play.rdc` on the card of the machine that made the capture: 6.43 ms summed
over 8888 actions [C, `doom_play.p2.txt` line 4967]. Work on the second queue overlaps the first in the game, so
the sum is an upper bound of the frame. The swapchain is 2560x1440, `B8G8R8A8_UNORM`, FIFO, two images [C].
Every pass of the frame runs at 2560x1440 or a fixed fraction of it; no dynamic resolution step is visible.

## 1. The frame's structure

12 queue submissions, 44 command buffers, 31 render passes, 82 `vkCmdPipelineBarrier` calls carrying 137 image
transitions [C]. No `vkCmdExecuteCommands`: parallel recording uses primary command buffers submitted in one
batch (16 in the submission at eid 473, 21 at eids 22456, 22479 and 38690).

| eid range | Work | GPU ms | Share | Inferred purpose |
|---|---|---|---|---|
| 304-475 | 146 `CopyBuffer`, transfer queue | 0.274 | 4.3 % | per-frame uploads (constants, skinning, instances) |
| 476-575 | 36 dispatches + 1 copy | 0.160 | 2.5 % | GPU triangle culling of the shadow and view batches [E] |
| 576-899 | 77 draws, 8192x8192 depth | 0.104 | 1.6 % | shadow atlas, first part |
| 900-910 | 5 `CopyImage` | 0.076 | 1.2 % | cached static shadow tiles copied into the atlas [E] |
| 911-5225 | 1266 draws, 4 `ClearAttachments` | 0.343 | 5.4 % | shadow atlas, remaining tiles and dynamic casters |
| 5226-5283 | 3 passes, 8 draws | 0.029 | 0.5 % | clears of the view targets, a few special draws |
| 5284-19557 | 2850 draws, depth only, 4 command buffers | 0.456 | 7.2 % | depth pre-pass |
| 19558-21289 | 537 draws, colour + depth load | 0.124 | 1.9 % | second view pass over the pre-pass depth (see 9) |
| 21290-22269 | 176 draws, 3 passes | 0.032 | 0.5 % | small passes (masks, decal projections) |
| 22270-22415 | 16 dispatches + 39 indirect dispatches | 0.572 | 9.0 % | light, decal and probe binning; depth pyramid |
| 22416-22456 | 9 dispatches, async compute queue | 0.143 | 2.2 % | screen-space work overlapping the graphics queue |
| 22457-22479 | 3 dispatches | 0.287 | 4.5 % | ambient and specular occlusion (`r_SSDO*`) [E] |
| 22485-38544 | 3395 draws, depth equal, 4 command buffers | 2.151 | 33.8 % | the forward shading pass |
| 38545-38680 | 22 draws (one at 2048x2048), 4 dispatches | 0.451 | 7.1 % | particle light atlas; reflections, light scattering |
| 38693-39894 | 134 draws + 70 indirect draws, 4 buffers | 0.141 | 2.2 % | translucents and GPU particles |
| 39895-40255 | 56 draws, 640x360 and 2560x1440 | 0.329 | 5.2 % | low-resolution and final overlay passes, GUI |
| 40259-40363 | 28 dispatches, async compute queue | 0.692 | 10.9 % | the post chain: TAA, bloom pyramid, tone map |

Render targets [C, `doom_play.txt` image table, attachment and storage usages only]: six `B10G11R11_UFLOAT`
2560x1440 colour targets, four `R8_UNORM`, two `R16G16_SFLOAT`, one `R8G8B8A8_UNORM`, two `D32_SFLOAT_S8_UINT`
depth targets (current and previous frame), all single-sample; a `B10G11R11_UFLOAT` volume 160x90x64 (and
160x90x65 with an `R8G8` twin) for light scattering; a 33x33x33 `R16G16B16A16_SFLOAT` grading table; bloom levels
1280x720 down to 40x22 in `B10G11R11_UFLOAT`; `R32_SFLOAT` and `R16_SFLOAT` reduction chains (80x45, 128x128 to
4x4); a 2048x2048 `B10G11R11_UFLOAT` + `R8G8B8A8` pair (the particle light atlas, `r_particlesLightAtlas*` [E]);
one `X8_D24_UNORM_PACK32` 8192x8192 shadow atlas. HDR intermediates are 32 bits a pixel throughout; no
64-bit colour target is used at screen size.

## 2. Geometry submission

- 8521 `vkCmdDrawIndexed` and 70 `vkCmdDrawIndexedIndirect` a frame, 337 pipeline binds (25 draws a pipeline),
  6992 descriptor set binds, 8213 push constant updates, 8591 index buffer binds, 6557 vertex buffer binds [C].
  `multiDrawIndirect` and `drawIndirectFirstInstance` are disabled at device creation; the indirect draws are the
  GPU particles. Geometry is grouped by pipeline and drawn one draw per surface, not merged into indirect lists.
- The pre-pass (eids 5284-19557, 2850 draws) and the shading pass (22485-38544, 3395 draws) are each recorded as
  four command buffers of about 710 draws and cost 0.16 and 0.63 ms per thousand draws respectively.
- The shading pass tests depth `EQUAL` with depth writes off (pipeline #0 of `doom_play.txt`, line 3314); the
  pre-pass pipelines write depth with `GREATER_OR_EQUAL`: reversed depth on a 32-bit float buffer [C].
  `r_debugOverdrawAlphaTest_ZPassOnly` and `r_skipAlphatestModelSurfaces` [E] show that alpha-tested surfaces
  settle their coverage in the depth pass and the shading pass runs without a discard. No pipeline in the dump
  enables alpha to coverage; the frame has no multisampled target.
- Vertex input of the world pipelines: four streams, `R16G16B16A16_UNORM` (8 bytes: quantised position),
  `R16G16_UNORM` (4 bytes: texture coordinates) and `R8G8B8A8_UNORM` streams (4 bytes: normal, tangent, colour)
  [C, pipelines #0 and #1]: 16-20 bytes a vertex, the position alone in its own stream.
- One 672 MB buffer with vertex, index, storage, texel and transfer usage holds the world's geometry; a 75 MB and
  a 48 MB buffer carry index, indirect and storage usage together: index lists written by compute [C, buffer
  table]. With `r_gpuTriangleCulling*` (`MaxJobs`, `UseDepthOcclusion`, `AsyncCompute`) [E] this is per-triangle
  culling in compute producing compacted index buffers; the 36 short dispatches at eids 476-575 (2-16 us each)
  fit that. Coarse visibility is a precomputed portal and occlusion database (`r_umbra*`, 40 names [E]) and GPU
  culling of models, nodes and lights (`r_skipModelGPUCulling`, `r_skipNodeGPUCulling`) [E].
- Level of detail is applied by projected size, separately for shadows (`r_shadowLodBias`,
  `r_staticShadowUseLods`, `r_shadowStaticMipTriThresholds`) [E].

## 3. Shadows

- One 8192x8192 `X8_D24` atlas (`r_shadowAtlasWidth/Height/TileSize` [E]) holds every shadowed light, the sun's
  slices included. Tiles are sized by importance, screen area and distance [P].
- Per frame: one pass of 77 draws (0.104 ms), five `vkCmdCopyImage` (0.076 ms, eids 903-909), then one pass of
  1266 draws with four `vkCmdClearAttachments` (0.343 ms). The atlas never leaves `GENERAL` layout; a global
  memory barrier separates the parts [C]. The variables name the scheme: `r_shadowUseCmdCopyImage`,
  `r_shadowUseClearAttachment`, `r_shadowUpdateDynamicOnly`, `r_shadowMaxStaleFrames`,
  `r_shadowParallelMaxStaleFrames`, `r_shadowParallelSkipDynamicModelsFromSlice`, `r_shadowNumAccurateSunSlices`,
  `r_shadowCacheHalfPrecision`, `r_shadowCacheWeldVertices`, `r_staticShadowUseTriangleStrips`,
  `r_shadowHardLimitTriangles` [E]. Static casters are rendered once into a cached tile and copied into the
  live tile; only dynamic casters are drawn over it; distant sun slices may be several frames old and may skip
  dynamic models; static shadow meshes are welded position-only meshes.
- The whole shadow work is 0.52 ms of the 6.43 ms frame (8.2 %), for 1343 caster draws [C].

## 4. Lighting

- Clustered forward shading: `r_clusteredLightingTilesX/Y/Z`, `r_clusteredLightingNearZ/FarZ`,
  `r_lightGridResolutionX/Y/Z`, `r_lightGridDecals` [E]; lights and decals are binned on the GPU in a hybrid of
  clusters and screen tiles, and each fragment walks the shorter of the two lists [P]. The binning block (eids
  22270-22415, 0.572 ms) holds 39 indirect dispatches whose group counts (1 to 514) follow the number of items
  per category [C].
- The forward pass reads the light and decal lists once per pixel: no light volume is rasterised and no
  G-buffer is re-read per light. Decals are part of the same grid (`r_lightGridDecals`) [E].
- Ambient and specular occlusion: screen-space directional occlusion (`r_SSDO`, `r_SSDOSpecularOcclusion`,
  `r_SSDOTemporalAA`, `r_SSDORaytrace`) [E], consistent with the dispatches at eids 22465 (0.129 ms) and 22473
  (0.106 ms) right after the pre-pass, before the forward pass reads them [C]. Reflections: screen space
  (`r_SSR`) and environment probes [E]; ray-traced reflections exist (`r_raytracedReflections*`) but were off.
- The pre-pass is followed by a 537-draw colour pass (eid 19558) whose targets the occlusion reads; its exact
  outputs need the replay of section 9.

## 5. Particles and fog

- GPU particles are simulated in compute (`r_gpuParticle*`, `r_gpuParticleUseAsyncCompute` [E]) and drawn with
  70 `vkCmdDrawIndexedIndirect` inside the translucent passes (0.141 ms in all) [C].
- Particles are lit once per particle into a 2048x2048 light atlas (21 draws, eids 38555-38663, 0.02 ms) and
  sample it when drawn, instead of evaluating the light grid per pixel (`r_particlesLightAtlas*` [E]).
- Fog and light scattering live in a 160x90x64 froxel volume (`r_lightScattering*`, `r_lightScatteringTAA`,
  `r_asyncLightScattering` [E]): one volume shared by every light, integrated in compute, read by every surface.
- Translucents are recorded as four command buffers of about 50 draws (eids 38708-39894); sorting is implied by
  `r_dofTransparencySort` and the particle stage names [E]; depth is tested against the pre-pass, not written.

## 6. The post chain

28 dispatches on the asynchronous compute queue (submission at eid 40269), 0.692 ms [C]: one wide pass at eid
40259 (0.316 ms: temporal anti-aliasing and composition, `r_TAA*` [E]), two at 0.075 ms (motion blur
`r_motionblur*`, depth of field `r_dof*`, `r_dofHalfRes`), a bloom pyramid of 20 small dispatches of 2-12 us,
then tone map and sharpening (0.229 and 0.173 ms; `r_sharpening`, `r_TAASharpening`, `r_colorGradingLutResolution`)
[E]. The last barrier makes the swapchain image presentable and the graphics queue presents (`r_presentFromAsync`,
`r_asyncPostProcess` [E]). DLSS is shipped (`nvngx_dlss.dll`, `r_enableDLSS`, `r_dlssQuality`) and dynamic
resolution exists (`r_enableResolutionScale`); neither was active in the capture.

## 7. The Vulkan model

- **Queues.** Three families: one graphics queue, two compute queues, one transfer queue; four queues used in
  the frame [C, device creation]. Uploads run on the transfer queue (146 copies, 0.27 ms), post and part of the
  screen-space work on compute (0.84 ms overlapped).
- **Descriptors.** Not bindless. `VK_EXT_descriptor_indexing` is enabled for non-uniform indexing of sampled
  image arrays only; partially bound, variable count and update-after-bind are off [C]. Material layouts carry
  39-44 bindings each (15 samplers, 9-14 sampled images, 7-10 storage buffers, 5-8 uniform buffers, all stages);
  2734 sets are allocated, 296 updated per frame; per draw one set bind and one push constant update. 2000+ tiny
  uniform buffers (96-480 bytes) hold per-material constants [C]. Pools are sized per class
  (`r_descriptorPoolSize_WorldInstance`, `_CharacterInstance`) [E].
- **Pipelines.** 73 graphics and 55 compute pipeline create calls appear in the capture, 127 shader modules;
  pipeline caches are not used at creation (`pipelineCache = null`) [C]. Dynamic state on every graphics
  pipeline: viewport, scissor, line width, stencil compare/write/reference; depth bias on 19 [C].
- **Barriers and layouts.** Of 137 image transitions, 50 are `UNDEFINED -> GENERAL` (transient targets whose
  contents are discarded), 43 `GENERAL -> SHADER_READ_ONLY`, 19 `GENERAL -> GENERAL`; every barrier call carries a
  global memory barrier [C]. Storage images and the shadow atlas stay in `GENERAL`; render passes load and store
  explicitly (`DS=Load`, `C=Load` on all big passes).
- **Memory.** 134 allocations, 4.46 GB; 15 259 images, of which 7943 are 32x32 (the resident tails of
  streamed textures), all block-compressed BC1/BC3/BC4/BC5/BC7 [C]. 2497 buffers.
- **Queries.** Four timestamps and two other queries a frame [C]; `r_forceOcclusionBoxQueries` [E].
- **Not present.** No variable-rate shading extension (`r_VRS*` names exist [E], the device lacks the
  extension), no multi-draw indirect, no mesh shaders, no ray tracing extensions: the capture's device enables
  none of `VK_KHR_acceleration_structure`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_deferred_host_operations`
  [C]. The ray-tracing path (`r_enableRayTracing`, `r_accelerationStructurePoolUseAsyncCompute`,
  `r_maxOpaqueTLASInstances`, `r_raytracedReflectionsTemporalUpscale*`) [E] could not be observed.

## 8. What applies

Our frame (2560x1440, about 26 ms, figures of the task): trees 5.1, shrubs 1.4, grass 0.65 + 1.65 generation,
level geometry 1.8, sun maps 3.35, sun accumulation 2.7, lamps 1.45, forward 2.2, fire 2.1, GTAO 1.4, clouds 0.5,
post 1.2. Goal: 2.5 ms more without a change of the picture. Ranked by expected return per risk.

1. **Coverage settled in the depth pass, shading with depth `EQUAL` and no discard.** DOOM: a 2850-draw pre-pass
   at 0.16 ms per thousand draws, then every shaded pixel exactly once (section 2). Ours: no depth pre-pass for
   vegetation; 12.3 M pixel shader invocations for 3.9 M surviving pixels (overdraw 3.15). Change: `PERF_DESIGN`
   V3. Return: if half of the 6.5 ms of trees and shrubs is pixel work, cutting the heavy shading to about 1.2
   invocations a pixel saves about 2.1 ms, against a cheap coverage pass (about 0.4 ms) and a second run of the
   heavy wind vertex shader (9.6 M invocations, estimated 0.5-0.8 ms unless the wind is computed once, item 5):
   **0.8-1.6 ms**. Risk to the picture: none if positions are bit-identical (`precise`, the same module);
   medium technical risk.
2. **Static shadow casters cached per tile, copied, dynamic casters drawn over.** DOOM: 5 `CopyImage` and 4
   `ClearAttachments` inside the atlas pass; the whole shadow work 0.52 ms for 1343 caster draws (section 3).
   Ours: three cascades redrawn whole each frame. Change: `PERF_DESIGN` S2 with the copy and clear exactly as
   DOOM orders them (copy, then draw vegetation, snow and dynamic objects every frame; the near cascade never
   cached). Return: the static share of cascades 1-2; at 3.35 ms for the maps and an estimated 25-35 % static
   share there, **0.4-0.7 ms**. Risk: none to the picture while the cached matrix holds; medium in the code.
3. **One culling block per frame, one depth pyramid, no breaks in the G-buffer pass.** DOOM: all binning and
   culling in one compute block between the pre-pass and the shading pass (eids 22270-22415), 31 render passes and
   82 barriers in the frame. Ours: four pyramid builds with a full depth copy each and four ends and `LOAD` begins
   of the G-buffer. Change: `PERF_DESIGN` V1, then the cuts moved ahead of the G-buffer where their input allows.
   Return: **0.3-0.6 ms** (V1's estimate plus two fewer attachment reloads of three colour targets and depth,
   about 0.05 ms each at 2560x1440). Risk: none to the picture.
4. **Triangle culling in compute for shadow casters.** DOOM: compacted index buffers written by compute
   (`r_gpuTriangleCulling*`, 36 dispatches, 0.16 ms) feed the shadow and view draws. Ours: the cascades draw
   vegetation from the CPU's chunk lists, no GPU cut (`PERF_DESIGN` V5). Change: a per-cascade compute pass
   removing triangles outside the cascade's frustum and those that cover no texel centre of the map (exact for
   rasterisation), writing an index list and indirect arguments. Return: grass blades and leaf cards in the far
   cascades are mostly sub-texel; at an estimated 1.5-2 ms of vegetation in the maps, **0.2-0.5 ms**. Risk:
   none if the sub-texel test is conservative with the depth bias's slope; medium in the code.
5. **The wind computed once a frame, positions in their own stream.** DOOM: position alone in an 8-byte stream,
   so depth and shadow passes fetch 8 bytes a vertex (section 2). Ours: the heavy wind vertex shader runs in the
   view (9.6 M invocations) and again per cascade. Change: a compute pass writes the bent positions of the
   visible chunks once (the bends already run in compute); every pass then reads positions only. Return: the
   repeated wind work of the cascades and of item 1's second pass, **0.3-0.6 ms**. Risk: none if the same
   arithmetic is used; memory for one frame's positions.
6. **Lamps accumulated from a light grid in one compute pass.** DOOM: clustered lights, one walk of a short list
   per pixel, no light volumes (section 4). Ours: deferred lamps 1.45 ms, each lamp a rasterised volume
   re-reading the G-buffer. Change: a tiled deferred pass for the unshadowed lamps (G-buffer read once, the same
   BRDF), shadowed lamps keep their volume pass. Return: **0.3-0.5 ms** if most lamps are unshadowed. Risk:
   none to the picture (same per-light arithmetic, summation order aside).
7. **32-bit HDR intermediates.** DOOM: every screen-size HDR target and the bloom pyramid in `B10G11R11_UFLOAT`.
   Change: where our post and accumulation targets are 64-bit floating point, the formats DOOM uses halve their
   bandwidth. Return: **0.1-0.2 ms** of post and accumulation. Risk: banding in dark gradients; to be compared on
   the stand; precision-sensitive targets (accumulation before exposure) excluded.
8. **The post chain on the compute queue, overlapping the next frame's depth work.** DOOM: 0.69 ms of post on the
   asynchronous queue. Ours: `PERF_DESIGN` section 8 measured no gain from overlap on the power-limited card.
   Return: **0-0.4 ms**, counted as 0 until measured with clocks logged. Risk: none to the picture.
9. **A froxel volume shared by all lights.** DOOM: one 160x90x64 volume for fog and scattering. Ours: lamp light
   volumes 0.87 ms per the architecture, plus the sun's shafts. Return: **0.3-0.5 ms**, but the look of the
   volumes changes with the resolution of the grid: a preset choice, not counted toward the goal.
10. **Shadow LOD by projected size.** DOOM: separate LOD bias and thresholds for shadow casters. Ours: the far
   wood exists; leaves and masses are drawn whole into far cascades. Return: **0.2-0.4 ms**; the shadow's shape
   changes slightly: only where the difference is below one texel of the cascade, otherwise a preset.

Items not taken: per-draw descriptor sets and push constants, pipeline sorting and parallel recording are CPU
measures; the reference frame is bound by the graphics card. Reversed depth on `D32_SFLOAT_S8_UINT` improves
precision, not speed.

Sum of items 1-6 at their low and high ends: 2.3-4.3 ms, overlapping with each other (1 and 5 share the
vertex work, 2 and 4 the far cascades); items 1-3 alone reach the goal only near their upper estimates.

## 9. Questions that need a replay

Opening the captures was not done in this study. Items marked (S) need only the structured data, without the
graphics card; the rest need a replay.

1. (S) `vkCmdDrawIndexed` parameters (index count, instance count, first index) for eids 5284-19557 against
   22485-38544: whether the pre-pass draws every surface or only occluders, and the instancing share.
2. (S) The pipeline bound for each draw of the pre-pass: how many pre-pass pipelines have a fragment stage (the
   alpha-tested set) and how their vertex input differs from the shading pass (position stream only?).
3. Pipeline statistics (vertex and fragment invocations) over eids 5284-19557 and 22485-38544: DOOM's overdraw
   in the shading pass, which should be 1.0 plus helper lanes.
4. (S) The regions and source of the five `vkCmdCopyImage` (eids 903-909) and the four `vkCmdClearAttachments`
   (911-5225): tile sizes, whether the cache is the atlas itself or another image, half precision or not.
5. The outputs of the 537-draw pass at eid 19558 and the targets of render pass `res340887`: formats and
   contents (normals, velocity, specular), and which later dispatches read them.
6. The bindings and dispatch sizes of eids 22407, 22410, 22465, 22473, 38671, 38679: which is the depth pyramid,
   the occlusion, the reflections, the scattering volume.
7. The queue timeline of `doom_play.rdc`: start and end of the compute submissions (eids 22415, 40269) against
   the graphics submissions, to measure the real overlap of the post chain.
8. Per-draw GPU time of the shadow atlas pass by tile (eids 576-5225): static against dynamic casters.
9. `doom_hall.rdc`: both phases of `rdc_dump.py` and `gpu_times.py` (not yet dumped).
10. A new capture with ray tracing on, and one under load with dynamic resolution active, for sections 6 and 7.

Sources [P]: Advances in Real-Time Rendering 2020, `advances.realtimerendering.com/s2020/RenderingDoomEternal.pdf`;
public frame analyses of id Tech 6 and 7 (shadow atlas by importance and screen area; cached shadows).
