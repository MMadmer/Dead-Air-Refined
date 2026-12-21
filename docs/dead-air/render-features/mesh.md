# Mesh-shader grass (Vulkan)

The detail grass cards (the stock detail objects that are not grown as blades) are drawn with task
(amplification) and mesh shaders through `VK_EXT_mesh_shader` where the device has them: the rows the
detail manager builds stay resident on the GPU, a task group culls 32 of them, and the mesh shader
emits their tufts with the vertex path's maths, in the G-buffer, the sun cascades 0/1 and the local-light
shadow maps. `r__grass_mesh` defaults to -1 (auto): mesh grass saves CPU time at a GPU price, so it runs
while the CPU is the frame's bottleneck (gpudriven.md 3.13). Engine side:
`src/Layers/Vulkan/Render/DetailManager_MS.cpp`; shaders: `deffer_detail_mesh.ms`,
`deffer_detail_cull.as`, `deffer_detail_mesh_depth.ps`.

## 1. Goal

1. Draw the detail grass with task + mesh shaders: the task shader culls per tuft (the pass's raster
   volume, the season), the mesh shader emits the tufts from the same instance rows the engine
   already builds, in the G-buffer pass, the sun cascades 0/1 and the local-light shadow maps.
2. **Identical look**: same rows, same wind maths (one shared header for the vertex and the mesh
   shader), same fade, same pixel shader source, same textures, samplers, stencil and velocity. Proven
   per frame by an in-frame A/B tool (3.8), not by eye.
3. Spend the CPU saving where the CPU is the limit; give the GPU back where it is (auto, 3.7).
4. Fall back to the vertex path wherever mesh shaders or the pipeline are unavailable.

## 2. Current code

### 2.1 Per-frame data flow
- `CDetailManager::UpdateRenderState` (wind clocks and their previous values, the season of the
  stock classes) and the detail calc task: `cache_Update` (at most `dm_max_decompress` = 7 slot
  decompressions per frame) and `UpdateVisibleM`.
- `UpdateVisibleM`: main-view frustum per 8x8 m block and per 2x2 m slot, occlusion per slot, and
  every 15-30 frames per slot (the refresh) the fade, the ssa discard and the **packed rows**:
  `InstanceRows` = 4 x float4 (three rows of a 3x4 transform with the height scaled apart, then
  `c_sun, c_sun, c_sun, c_hemi`), stored per `SlotPart::r_rows[group]`. Visible parts are pushed per
  wave group (0 still, 1 and 2 wave) and object into `m_visibles` as `VisiblePart{items, rows, slot}`.
- Rows change only at a refresh; between refreshes the vertex path sends the same bytes every pass.
- The blade classes (`da_grass_blades`, `dead_air_x64_seasons.ltx [detail_types]`) are grown by their
  own compute path and never reach the card path; mesh grass draws the remaining cards.

### 2.2 The vertex path
`CDetailManager::Render` -> `hw_Render` (`DetailManager_VS.cpp`): three dumps (wave 1, wave 2, still)
with `wave`/`dir2D` and their previous values. Per object and pass `set_Element(E[lod])` and the
per-pass constants (`consts, wave, dir2D, grass_sfade, grass_sfade_eye, grass_tint, wave_prev,
dir2D_prev, da_wm_info_prev`, the stock season), then per part: the shadow distance test on the slot
centre, `IsPartVisible` (slot box against the pass frustum), the rows copied into the instance constant
buffer and one instanced draw per 61 instances. Shadow passes are the same dump with a frustum, the
`grass_sfade` band and the distance cut `ps_r__grass_shadow_dist`.

### 2.3 Callers (`src/Layers/Vulkan/Deferred/Base`)
- G-buffer: `r2_R_render.cpp` `render_details`. With `mt_render` the vertex path records its three
  dumps on worker contexts (`parallel_details`); a mesh frame skips that and draws inline.
- Sun: `render_phase_sun.cpp`, cascades 0 and 1 only.
- Local lights: `r2_R_lights.cpp` (`ps_r__light_details`).

### 2.4 Shaders and material
- `deffer_detail_w_flat.vs` (wave) and `deffer_detail_s_flat.vs` (still) call the pure functions of
  `da_detail_common.h`; the mesh shader calls the same ones (6).
- `CBlender_Detail_Still::Compile` (`Render/blenders/Blender_detail_still_deferred.cpp`): elements 0
  (wave) and 1 (still) are the vertex elements (`uber_deffer`, `deffer_base_aref_flat.ps`, stencil ref
  0x01, cull none); 2..5 are the mesh elements (3.6), empty where the session has no mesh grass.

### 2.6 Presets
`xrRender_sync_preset_derived`: the grass radius comes from the grass distance row
(`ps_r__grass_distance`), `detail_radius_by_tier = {60, 90, 105, 133, 200}` at a fixed density of 0.5;
mesh grass has a column of its own, `detail_radius_mesh_by_tier`, equal to it (3.9).

### 2.7 Slot re-targeting
`cache_Task` (`DetailManager_CACHE.cpp`) re-targets a slot that scrolled out of the cache: it clears
the parts' `r_items` and `r_rows`, bumps `SlotPart::gen`, releases the part's GPU rows
(`ms_Release`) and sets `frame = 0`, so neither path draws the old place's rows until the slot's next
refresh; `cache_Decompress` sets `frame = 0` as well, so a re-targeted visible slot is refreshed as soon
as its items exist.

## 3. Design

### 3.1 Overview
```
calc task (per frame)                     render thread, CRender::Render         every grass pass
UpdateVisibleM -> rows per part  ---->    da_grass_mesh_frame_prepare:      ->   per object and wave group:
ms_Calc: pool blocks, changed rows        copies from the staging ring           set_Element(E[2|3|4|5]), constants,
and the frame's row list into the         into the pool and the row list         RenderMesh(groups) -> task (cull,
staging ring                                                                     compact) -> mesh (tufts) -> PS
```
Rows stay GPU-resident; a pass costs one mesh draw per run of consecutive visible parts per object
instead of `instances / 61` draws with a copy each.

### 3.2 GPU-resident rows
- **Pool**: one structured buffer of `InstanceRows` (64 B), DEFAULT usage, split into units of 8 rows
  and handed out by a buddy allocator (blocks of up to 4096 units). Size from the device's memory
  budget (`gvk::QueryVideoMemory`): 24 MB up to 4 GB, 48 MB up to 8 GB, 96 MB above.
- **Ownership**: `SlotPart::gen` (bumped at every refresh of its rows and in `cache_Task`) and per
  wave group `GpuRows{gen, last_frame, first_unit, order}`.
- **Calc task** (`ms_Calc`): every visible part is marked seen first; then each part whose block is
  missing or of an older generation gets a block (`OrderFor(n)`) and its rows go into the frame's
  ring slot. When the allocator has no room, blocks of parts not seen this frame are evicted, the
  longest unseen first, until a quarter of the pool is free.
- **Row list**: the frame's draw order as pool row indices (`u32` per tuft), part after part; a part
  records where its entries start (`index_first`, `index_count`).
- **Hybrid**: a part whose model has no mesh element, that does not fit the row list, or whose rows fit
  neither the pool nor this frame's ring slot is drawn by the vertex path in the same pass and
  uploaded the next frame; `r__grass_stats` counts them.
- **Staging ring**: one staging buffer of 8 slots x 8 MB, persistently mapped (`gvk::PersistentData`);
  slot `frame % 8` takes the frame's changed rows and, in its upper half at most, the row list. Eight
  slots cover the frames in flight plus the layer's writer replaying behind the game. A batch the
  render thread never took (a frame drawn without grass) resets the pool, and every row is uploaded
  again.

### 3.3 Frame preparation
`da_grass_mesh_frame_prepare(RCache)` at the top of `CRender::Render` (under the `Prep` GPU timer,
after the calc task is waited for): one `CopySubresourceRegion` per contiguous run of changed rows and
one for the row list, from the ring into the DEFAULT buffers. The layer orders the copies against
every pass that reads the buffers; the sun's lists recorded earlier execute after it in queue order.
`UpdateRenderState` latches `m_mesh_frame` once per frame (`ms_Latch`); the calc task, the preparation
and every pass of the frame use that value.

### 3.4 Per-pass draw (`CDetailManager::ms_Render`)
- Replaces `hw_Render` when `m_mesh_frame`: same three dumps and `dumps` mask, same per-pass constants,
  plus `grass_planes[12]` (the pass's raster volume, below), `grass_dispatch` (first list entry, count,
  unused, bend margin), `grass_obj` (first vertex, first index, `nv + nt * 65536`, tufts per mesh group)
  and `grass_bound` (the model's `bv_sphere`), all float4.
- Per object: `set_Element(E[2]` wave / `E[3]` still`)` - `E[4]` / `E[5]` in shadow passes where the
  depth-only elements compiled - the model vertices, indices and pool on the mesh stage (VS slots
  0..2), pool and row list on the task stage (GS slots 2..3), then `cmd_list.RenderMesh(groups)` per
  run of list entries the pass draws (the vertex path's own slot tests choose the parts; split at
  65535 groups). Then the object's hybrid parts through `hw_Render_dump`. The dump ends by binding the
  object's vertex element, so no task shader stays in the geometry slot for a later backend on the
  same context.
- **Culling (exactness)**: the task shader drops a tuft only when it provably draws nothing different:
  (a) shadow passes: the slot centre farther than the grass shadow distance (the vertex path's rule,
  applied per part on the CPU); (b) a conservative sphere outside the pass's raster volume - the six
  planes of the pass's current world-view-projection (`CFrustum::CreateFromMatrix(m_wvp)`: the
  jittered main view, the cascade's map, the light face), not the narrower culling frustum the vertex
  path tests per slot; centre = root + rows x model sphere centre, radius = model radius x max row
  scale + the bend margin x height scale (1.11 of the model top: the 0.92 bend cap plus the arc-length
  drop); (c) no footprint left (faded rows) or a season that keeps the item out
  (`stock_season_kept`). Flat rows (height zero) are kept: they still rasterize. Compaction through a
  group bit mask and `countbits` keeps the row order whatever the subgroup size.
- Mesh limits per object: `ipg = min(32, 64 / nv, 126 / nt)` tufts per mesh group (64 vertices, 126
  primitives, 64 threads); a model that does not fit once stays on the vertex path.

### 3.5 Layer (`gvk`)
- **Device** (`Core/vk_device.cpp`): `VK_EXT_mesh_shader` is enabled when the device offers `taskShader`
  and `meshShader` and `-vk_no_ms` is absent (multiview, per-primitive rates and queries switched off).
  `da_native_caps.cpp` reports it as mesh tier 10 (`r__caps` `ms`); `-vk_no_ms` makes the device without it.
- **Stages**: a mesh shader is bound in the vertex slot and a task shader in the geometry slot with the
  normal binding calls, so the engine's constant tables, binders and resource caches work unchanged;
  the pipeline takes them as `VK_SHADER_STAGE_MESH_BIT_EXT` and `VK_SHADER_STAGE_TASK_BIT_EXT`, with no
  vertex input or input assembly state, built whole (not from pipeline libraries) (`Core/vk_pipeline.cpp`).
- **Draw**: `gvk::DispatchMesh(context, x, y, z)` (`Core/vk_native.cpp`, reached through
  `CBackend::RenderMesh`) prepares the draw and records `vkCmdDrawMeshTasksEXT`. A refused pipeline
  sets `Device::meshRefused`, and `DispatchMesh` answers false from then on; recorded ahead on the
  layer's writer, the refusal reaches the caller with its next call, one frame late.

### 3.6 Engine side
- **Names**: `name#ms` in the vertex slot and `name#as` in the geometry slot (`ShaderResourceTraits.h`)
  open `name.ms` / `name.as` and compile them for `ms_6_5` / `as_6_5` through the engine's DXC path to
  SPIR-V (`da_dxc.cpp`, vulkan-native/SHADERS.md); a missing file has no stand-in (`! CreateShader: ...
  is missing`), the element stays empty.
- **Blender**: with mesh grass available (`da_grass_mesh_blender()`), elements 2 (wave) and 3 (still)
  pass `deffer_detail_mesh#ms(DETAIL_WAVE,)` / `deffer_detail_mesh#ms`, `deffer_detail_cull#as` and
  the pixel shader `uber_deffer` names; elements 4/5 the same mesh shader with `DETAIL_DEPTH` and
  `deffer_detail_mesh_depth.ps` (`uber_detail_mesh_depth`). Same texture, sampler, snow, stencil
  (ref 0x01) and cull setup as the vertex elements.
- **Depth-only shadow elements**: the same task shader and rows (the same tufts dropped), the same
  position maths (the wave elements sway, the still ones keep the motors), the same `clip(D.w -
  def_aref)` alpha test; only the outputs no shadow pass binds are left out. They are how mesh grass
  draws every shadow pass; elements 2/3 stay the fallback where they did not compile.

### 3.7 Availability and switches
- `Available` (`DetailManager_MS.cpp`): mesh shaders on the device (tier 10), shader model 6.5 or more
  (device and DXC), the engine shaders compiled by DXC this session, MSAA off (its alpha-to-coverage
  passes exist only in the vertex path), the level's `deffer_detail_w_flat.vs` and
  `deffer_detail_s_flat.vs` still including `da_detail_common.h` (a replacement with its own wind keeps
  its look on the vertex path - a mechanism, no mod names), and no stored refusal.
- A refused mesh pipeline: the vertex path for the session, `! [grass-mesh] a grass mesh pipeline was
  refused: the vertex path for this session (verdict stored)`, and the verdict in
  `$app_data_root$\render-grass-mesh-vulkan.cache` under a signature of the vendor, device, subsystem
  and revision ids, the adapter name, its dedicated memory, the driver version, the size and time of
  `vulkan-1.dll` and the game version: the next start picks the base preset column at once, a new
  driver or release tries again.
- Log at level load: `* [grass-mesh] on: N objects (K by the vertex path, S with shadow variants), ipg
  a..b, pool P MB (R rows), row list L, budget B MB` or `* [grass-mesh] off: <reason>`.
- Console (runtime, not saved): `r__grass_mesh -1|0|1` (-1 auto, the default: the offloads' decision of
  the previous frame's end through `da_offload_resolve`; 0/1 force a path), `r__grass_stats` (the
  counters of the last frame and the row check), `r__dbg_grass_ab` (3.8). `r__gpu_log` carries
  `grass_cpu` (the grass passes' CPU time per frame, every context) and `grass_mesh` (the path drawn).
- **Row check** (`r__grass_stats`): the next frame's pool and row list are copied to staging after the
  frame's copies, together with the rows the calc task meant to upload, and compared a few frames
  later: `* [grass-mesh] row check (frame N): P parts, R rows compared, L list entries wrong, W pool
  rows wrong -> PASS|FAIL`. It tells "the GPU holds the wrong rows" from "the shaders draw the right
  rows wrong".

### 3.8 Parity tool `r__dbg_grass_ab`
One frame, inline: before the G-buffer grass the tool copies the G-buffer targets and depth-stencil to
scratch, draws the grass through the vertex path (`ms_ForceVertex` on that context), copies the
result, restores the scratch, draws through the mesh path and copies again; the same for the cascade
0/1 slices. The copies are read back a few frames later and compared on the CPU: per target the
pixels over the tolerance, the largest and mean difference, the grass pixels by stencil 0x01; logged
as `[grass-ab] ...` lines. A target the tool cannot copy is named with the failing step and the job
goes on with the others. Same uniforms, same frame - the only variable is the path. Needs the mesh path
on (`! [grass-ab] needs the mesh path on (r__grass_mesh 1)`).

### 3.9 Presets
`xrRender_sync_preset_derived` takes the mesh column when mesh grass will run as the preset replays
(`da_grass_mesh_expected()`: `r__grass_mesh` resolved on - auto takes the offloads' decision of that
moment - and `Available()`) and appends `(mesh)` to the grass radius of the `[preset]` line. The column
equals the base one (`detail_radius_mesh_by_tier = {60, 90, 105, 133, 200}` by the grass distance
row), so the two paths draw the same grass at every rung. A runtime switch keeps the rung the replay
chose.

### 3.10 Variants
The 64-thread mesh group (64 vertices, 126 primitives) is the only one; the depth-only shadow elements
(3.6) are the shadow path without a switch. A G-buffer max-depth pyramid for the task shader was tried
and removed: it saved no grass time.

## 4. Integration points (`src/Layers/Vulkan`)

| File | Part |
|---|---|
| `Render/DetailManager.h/.cpp`, `Render/DetailManager_CACHE.cpp` | `SlotPart::gen`, `GpuRows`, the latch, the calc-task step, `Render` dispatching to `ms_Render`, `ms_Release` in `cache_Task` |
| `Render/DetailManager_MS.cpp` | pool, buddy allocator, eviction, staging ring, row list, frame preparation, `ms_Render`, hybrid, stats, row check, A/B tool, verdict file |
| `Render/DetailManager_VS.cpp` | `hw_Render_dump` over the hybrid parts |
| `Render/blenders/Blender_detail_still_deferred.cpp`, `uber_deffer.cpp/.h` | mesh elements 2..5 |
| `Render/ShaderResourceTraits.h`, `Deferred/r4_shaders.cpp`, `Deferred/da_dxc.cpp` | `#ms` / `#as` names, targets, DXC to SPIR-V |
| `Render/R_Backend.h`, `Render/R_Backend_Runtime.cpp` | `CBackend::RenderMesh` |
| `Core/vk_device.cpp`, `Core/vk_pipeline.cpp`, `Core/vk_native.cpp`, `Core/vk_layer.h` | extension, mesh pipelines, `DispatchMesh`, `meshRefused` |
| `Deferred/da_native_caps.cpp`, `Backend/HW.cpp` | mesh tier, `-vk_no_ms` |
| `Deferred/Base/r2_R_render.cpp`, `render_phase_sun.cpp`, `r2_R_lights.cpp` | frame preparation, `parallel_details` skip, A/B hooks, the callers |
| `Render/xrRender_console.cpp` | mesh column, `(mesh)`, `r__grass_mesh`, `r__grass_stats`, `r__dbg_grass_ab` |
| `Backend/GpuTimers.cpp` | `grass`, `grass_cpu`, `grass_mesh` |

## 5. Data and resources

| Resource | Format | Size | Lifetime / writer |
|---|---|---|---|
| Model vertices | `StructuredBuffer<detail_vtx>` {float3, two packed s16 pairs}, 20 B | a few KB per level | immutable; the vertex path's quantization (`QC`), bit for bit |
| Model indices | `ByteAddressBuffer`, u16 packed | a few KB per level | immutable |
| Row pool | `StructuredBuffer<InstanceRows>` 64 B, units of 8 rows | 24/48/96 MB | DEFAULT, per level; copies in the frame preparation |
| Row list | `StructuredBuffer<uint>` | up to the pool's rows, at most half a ring slot | DEFAULT, rewritten every frame |
| Staging ring | staging buffer, persistently mapped | 8 x 8 MB | the calc task writes, the frame preparation copies |
| CPU | `SlotPart::gen` + 3 x `GpuRows`; the frame's uploads and row list | ~40 B per part | calc task |

## 6. Shaders (`packaging/dead-air-x64/compatibility/gamedata/shaders/r3`)

- `da_detail_common.h`: the grass maths as pure functions (every constant a parameter): shadow band,
  world position, height scale, shelter, sway, the per-tuft wind terms, the per-vertex bend, motors,
  tint, the stock season (`stock_season_kept`, `stock_season_k`, `stock_season_rows`), the interpolants.
  The vertex shaders and the mesh shader call the same functions.
- `da_detail_mesh.h`: `detail_vtx`, the payload `{count, rows[32]}`, the grass constants,
  `GRASS_AS_THREADS` 32, `GRASS_MS_THREADS` 64, `GRASS_MS_MAX_VERTS` 64, `GRASS_MS_MAX_PRIMS` 126.
- `deffer_detail_cull.as`: 32 threads, one list entry each; culling 3.4; compaction by a group bit mask;
  `DispatchMesh(ceil(total / ipg))`.
- `deffer_detail_mesh.ms`: 64 threads; threads `< n` load their row and compute the per-tuft terms
  (current and, with motion vectors, previous) into groupshared memory, the season scale and burial
  included; then the vertices and triangles of `n = min(ipg, count - g * ipg)` tufts, output exactly
  as the vertex shader's `v2p_flat`. `DETAIL_WAVE` selects wave or still, `DETAIL_DEPTH` the shadow
  variant.
- `deffer_base_aref_flat.ps`: the vertex elements' pixel shader, unchanged.
- `deffer_detail_mesh_depth.ps`: the depth-only pixel shader of elements 4/5 (alpha test only).

## 7. UI and presets

- No menu row: mesh grass is how the renderer draws the cards where the device has mesh shaders and
  the CPU is the bottleneck. `r__caps` reports `ms`.
- Presets: the mesh column of 3.9, equal to the base one; the preset hint has no sentence about it.

## 8. Fallback

| Condition | Result |
|---|---|
| No `VK_EXT_mesh_shader` / no task shaders / SM below 6.5 / `-vk_no_ms` | vertex path, base column, `* [grass-mesh] off: ...` |
| MSAA on | vertex path (the alpha-to-coverage elements exist only there) |
| Detail vertex shaders replaced | vertex path for the session, log line |
| Mesh pipeline refused | vertex path from the next frame, verdict stored, base column next start |
| Model over the mesh limits | that model on the vertex path |
| Pool, row list or ring slot full | those parts on the vertex path this frame (hybrid) |
| `r__grass_mesh -1` (default) | mesh while the CPU is the bottleneck, the vertex path while the GPU is or no GPU timers exist (gpudriven.md 3.13) |
| `r__grass_mesh 0` | vertex path at the rung the last preset replay chose |

## 9. Test plan

### 9.2 Offline
`python tools\qa\Check-DxcShaders.py --filter deffer_detail` compiles the mesh, task and pixel shaders
as the renderer does; `python tools\qa\Check-ShaderLinkage.py --filter deffer_detail` links every mesh
pipeline. Pass: 0 failures.

### 9.3 Stand: parity and visuals
Scenario `tools/qa/water/grass_ab.lua` (header globals): `qa_grass_shots = true` takes lossless shots
`off1`, `off2` (`r__grass_mesh 0`), `on1` (1), `off3` (0), compared with
`tools\qa\Compare-Frames.py off1 off2 on1 --ref off3` (the `off` shots are the noise floor);
`qa_grass_ab = true` runs `r__dbg_grass_ab 1` at three headings (0, 120, 240 degrees);
`qa_grass_gpu = true` alternates `r__grass_mesh 0/1` every 3 s under `r__gpu_log 10` for the in-session
cost of each path. `tools/qa/water/grass_run.lua` is the sprint (the actor moved fast, `r__grass_stats`
every second).

| Run | Save | Pass |
|---|---|---|
| A/B, no AA (`r__aa st_aa_off`) | `foliage` | per frame: G-buffer pixels differing in any target <= 0.10 %, elsewhere max diff <= 2/255 (UNORM) / 1e-3 relative (FP16), depth and stencil identical outside those pixels, grass pixels equal within 0.1 %; cascade 0/1 texels with a depth difference over 1e-6 <= 0.05 % |
| A/B, TAA + motion vectors | `foliage` | as above; velocity max diff <= 0.05 px |
| A/B, open level | `fogqa` | as above |
| Shots | `foliage` | `on1` within the spread of `off1..off3` |
| Row check | any | `-> PASS` |
| Sprint | `foliage` | no backlog 2 s after the stop, no hybrid parts after the first 2 s, no holes |
| Validation | `foliage` with `-vkdebug` | no validation error, no refused pipeline |
| Fallback | `foliage` with `-vk_no_ms` | `* [grass-mesh] off: ...`, base column in the `[preset]` line |

## 11. Risks

- **Parity**: the mesh and the vertex stages may round differently and flip the alpha test on a few
  edge pixels; bounded by the 9.3 thresholds.
- **Recording before upload**: the sun's lists are recorded before `Render`; correctness relies on the
  queue order (the copies are recorded before any grass list executes). The cascade A/B covers it.
- **Pool or ring exhaustion**: the hybrid path keeps grass on screen; the stats and the sprint size it.
- **Decompression budget** (7 slots a frame) limits reach when moving fast, whatever the path.
- **Driver differences** (mesh output limits, payload): a refused pipeline falls back for the session
  and is remembered per driver.
- **Modded grass shaders**: detected (3.7); the vertex path keeps the mod's look.
