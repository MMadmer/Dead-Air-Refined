# GPU-driven vegetation (Vulkan)

The level's tree-format vegetation that stays in the sector hierarchies - the multiple-use models
drawn with `flora\leaf_wave` / `flora\trunk_wave` that the level's own plants (TREES.md, SHRUBS.md) do
not replace: trees, bushes, stumps, logs - is culled and submitted on the GPU: a registry of every
instance in GPU buffers, the wind oscillators integrated in a compute pass, and per view a compute
cull that writes indexed indirect draw records, drawn by one multi-draw indirect call per group.
`r__gpu_driven` defaults to -1 (auto): the GPU path runs while the CPU is the frame's bottleneck (3.13);
local light faces always cull their trees on the CPU. Engine side:
`src/Layers/Vulkan/Deferred/da_gpu_trees.*`, the auto choice `da_offload.*`.

## 1. Goal

Move per-instance culling and draw submission of the instanced tree-format vegetation from the CPU to
the GPU:

- persistent GPU copies of every eligible instance, culling node and wind root, uploaded once per level;
- the per-root wind oscillator integrated on the GPU once per frame (a port of
  `FTreeVisual::UpdateWindState`), so nothing per tree is uploaded per frame;
- per view (main camera, each sun cascade) a compute cull and compaction that
  writes `DrawIndexedInstanced` argument records and a compacted instance-reference stream;
- one indirect multi-draw per (pass, geometry) group instead of a draw per tree batch.

The output is the image of the CPU path: the same instances per view, LOD windows, shader elements,
passes and wind bend in every pass (G-buffer, motion vectors, sun cascades, lights, rain map) - plant
shadows keep swaying in every shadow technique. Nothing changes the look, so there is no preset and no
menu row, only the switch.

Out of scope: grass (mesh.md), the far impostors (`FLOD`, drawn by the CPU), `tree_s` props
(`def_shaders\def_objects_lod`).

## 2. Current code

### 2.1 Data

- `FTreeVisual` (`src/Layers/Vulkan/Render/FTreeVisual.h`): one visual = one placed instance: `xform`,
  `c_scale`/`c_bias` (rgb, hemi, sun), `rm_geom` over the level vertex and index buffers.
  `FTreeVisual_ST` draws one index range, `FTreeVisual_PM` a sliding window chosen by `SelectLOD` from
  `calcLOD(ssa)`.
- `TreeWindShared`: one damped oscillator per root (the visuals of a model share it, keyed by 5 cm
  cells), a `foliage` gate from the `_aref` pixel shader, integrated on the CPU by the first visual drawn
  in a frame (`UpdateWindState`) with the gust field of `da_wind_core.h`.
- Instance rows: 11 float4 (`FillInstanceData`): world 3x4, world-view 3x4, c_scale, c_bias, row 8
  (sun scale/bias, oscillator state, frequency factor), row 9 (height, root gust, deviation, validity
  and foliage gate), row 10 (the previous frame's state for motion vectors).
- The level's plants (`da_veg.cpp`) detach the stock `FLOD`s they replace; the registry is built over
  what stays and is rebuilt whenever the plants or the reeds detach or return their models
  (`r__trees`, `r__reeds`).

### 2.2 Culling per view

| View | Where |
|---|---|
| main | `render_main::calculate` (`Deferred/Base/r2_R_calculate.cpp`), HOM |
| sun cascades | `render_sun` (`Deferred/Base/render_phase_sun.cpp`), recorded on workers in parallel |
| rain map | `r3_R_rain.cpp`: when its square is laid; the frames between draw the trees the walk noted |
| shadowed light faces | `calc_lights` / `flush_lights` (`Deferred/Base/r2_R_lights.cpp`) |

Every view walks the sector/portal graph (`build_subspace_static`, `Render/r__dsgraph_build.cpp`): for
each visited sector and each portal-clipped frustum `add_static` recurses with `CFrustum::testSAABB`,
HOM for the main view and the value filter `is_static_geometry_valuable` (sticky per context). Trees
hang under `FLOD` nodes: below `r_ssaLOD_A` the impostor goes into `mapLOD`, above `r_ssaLOD_B` (or in
a shadow phase) every child is added. `insert_static`: SSA = R/d^2 from the device camera in every view,
discard below `r_ssaDISCARD`, the element by `rimp_select_sh_static` (HQ/LQ by `r_dtex_range`, shadow in
SMAP), one item per pass.

### 2.3 Draw submission (CPU path)

`render_graph(0)` (`Render/r__dsgraph_render.cpp`) sorts passes and items, prepares the wind of the
roots drawn this frame, then per pass `render_tree_batches`: tree items sorted by geometry and LOD,
segments of up to 64 equal draws packed into pages of the `tree_instance_data` constant buffer, one
instanced draw per segment.

### 2.4 Shaders

`deffer_tree_flat.vs`, `deffer_tree_bump.vs` (G-buffer) and `shadow_direct_tree.vs`
(`packaging/dead-air-x64/compatibility/gamedata/shaders/r3`). The bend is `da_tree_bend.h` in all three
(sway, flutter, motors, stiffness); the G-buffer shaders bend a second time with the previous wind for
motion vectors (`da_wind_prev_on`).

## 3. Design

### 3.1 Frame flow (`r__gpu_driven` 1)

```
level load   da_gpu_trees_level_load: the old cascades -> off; otherwise the switch applies
Calculate()  da_gpu_trees_apply_switch (top): builds the registry the first time, moves the nodes;
             per view, build_subspace_static: portal walk as before, then the view's setup (3.5)
Render()     da_gpu_trees_frame_begin, after GpuTimers.FrameBegin(): da_gd_tree_wind.cs over all roots (3.4)
per view     render_graph(0) after its CPU passes: cull.cs -> args.cs -> scatter.cs (3.6), then per group
             set_Pass + RenderIndirect (3.7)
```

### 3.2 Eligibility and registry

`da_gpu_trees.cpp` builds the registry at the first `CRender::Calculate` with the switch on (or auto)
after a level load, after the overlay visuals and the plants' detaching, walking every sector root.

- **Visual**: `MT_TREE_ST`/`MT_TREE_PM` with a wind root and drawable windows; elements HQ, LQ and
  SHADOW of priority 0, none StrictB2F, emissive or wallmark, no distortion element; every pass has a GD
  variant: its vertex shader created again as `name + "(DA_TREE_GD,)"` whose input signature carries
  `GDREF`, without hull, domain or geometry stages. A mod shipping its own tree vertex shader without
  the GD block compiles a shader without `GDREF` and stays on the CPU path - a mechanism, no mod names.
- **Root** (`TreeWindShared`): eligible only if all its visuals are, so a crown and its trunk never
  split between CPU and GPU wind; a rejected node takes its roots out, iterated to a fixed point.
- **Node**: a child of a hierarchy, at any depth below the sector root, made of eligible trees only (an
  `FLOD` family or a single tree). The hierarchies between it and the sector root are its ancestors
  (their value filter gates it).
- **Prototype**: (vertex buffer, index buffer, declaration, base vertex, base index, windows).
  **Kind**: (prototype, the GD passes of HQ/LQ/shadow x pass 0/1). **Bin**: (prototype, pass, LOD
  window). **Group**: (GD pass, vertex buffer, index buffer, declaration) = one indirect multi-draw;
  its bins are contiguous. **Cell**: per (sector, 32 m square), sorted by sector, so a visited sector's
  cells are one range and a cell's nodes share its sector's frustums; each cell knows its node and
  instance ranges and a mask of the groups present.
- **GD pass**: a copy of the original `SPass` with the GD vertex shader and a constant table merged from
  it and the pixel shader, the original handlers copied by name, created through `_CreatePass`;
  **instanced declaration**: the tree declaration plus `GDREF` (`R32_UINT`, slot 1, per instance).
- **Hierarchy surgery**: eligible nodes leave their hierarchy for a per-sector list
  (`da_gpu_trees_sector`) while the registry draws them; every context's walk of a sector visits them
  after its hierarchy under the root's tests. `r__gpu_driven 0` and the level's unload put them back (a
  hierarchy changed meanwhile keeps the change and gets the nodes appended, with a log line).
- Log: `* [gd] trees: N instances, M roots, K nodes, P prototypes, k kinds, B bins, G groups, C cells,
  p passes; X visuals kept on the CPU (shader Y, mixed root Z; F mixed families); built in T ms`.

### 3.3 GPU data model

Raw buffers (`ByteAddressBuffer`); the static ones IMMUTABLE, the rewritten ones DEFAULT:

| Buffer | Content | Written |
|---|---|---|
| `gd_inst_draw` 96 B | world 3x4, c_scale, c_bias, sun scale/bias, root, flags (wind sample root, `rt_static`) | level load; flags when the ray tracing scene reclassifies |
| `gd_inst_cull` 32 B | sphere, kind, `rt_static` | level load |
| `gd_node` 64 B | box, instances, sphere, `lod_factor`, ancestor chain | level load |
| `gd_root_static` 32 B | x, z, omega, height, foliage | level load |
| `gd_root_state` 48 B | state, velocity, gust, deviation, previous values, frequency factor, frame of the last integration (0xFFFFFFFF unsettled) | wind pass, each frame |
| `gd_kind`, `gd_bin` 32 B | window 0 record, refs region, window, first bin | level load |
| `gd_filter`, `gd_ancestors`, `gd_valuable` | value-filter slots and stamps [slot][12 contexts] | cull |
| statistics | 4 frames x 8 counters, staging rings | cull |
| per context x12 | counts, entries (instance, bin, slot), records (one per bin, UAV + indirect arguments), refs (UAV + vertex buffer), the view list (>= 256 KB) | per view |

Per-context buffers follow the renderer's rule that every per-frame cache is `[R__NUM_CONTEXTS]`
(cascades record in parallel). The per-view parameters are float4 uniforms (the engine's constant
tables take float and int types; counts and offsets are exact as floats, frames go in 24 bits).

### 3.4 Wind on the GPU

`da_gd_tree_wind.cs` (64 threads, one per root), dispatched once per frame by
`da_gpu_trees_frame_begin` on the immediate context; every view's lists execute after it:

- port of `UpdateWindState`: gust and deviation from `da_wind_core.h` at the root, target
  `(0.60 + 0.65 gust)(1 + 0.6 gust_event)`, settle on the first frame, semi-implicit Euler with
  `steps = dt * omega * 4 + 1`, zeta 0.30, clamp 0.35..1.6, the previous values, continuity broken by
  `da_history_reset()`; `freq_k = clamp(omega, 0.4, 6)`.
- Every root integrates every frame (the CPU integrates only roots drawn this frame): a crown entering
  the view does not resume from a stale state. Frozen wind snaps every root to its field.
- `wind_dbg 1`: the watched root's state goes to a staging ring and is printed two frames late:
  `* [wind-tree] ... (gd root 0)`.
- The vertex shader builds rows 8-10 from `gd_root_state` plus the per-instance sun scale/bias x
  `da_gd_params.x` (`ps_r__Tree_SBC * 1.3333`, changeable at run time) and the wind sample flag.

### 3.5 View setup (CPU, `build_subspace_static`)

`da_gpu_trees_view_begin` after the portal traversal answers how the view treats the registry's nodes
(`DaGpuTreeWalk`):

1. **Shadow views** (sun cascades) - `skip`: the visible cells of the visited
   sectors go into the view list with their sectors' frustums; the GPU tests the nodes. Shadow passes
   never draw impostors.
2. **Main view** - `main`: the CPU walks the nodes with `gd_node_main` (HOM, value filter, the `FLOD`
   switch with the impostor into `mapLOD`; a node listed through another frustum is skipped as
   `insert_static`'s marker does) and lists the nodes whose children draw. It visits nodes but never
   children: no insert, sort, batching, wind preparation or draw per tree.
3. **Local light faces** (`o.local_light`, set by `calc_lights`) and `r__gpu_driven 2` - `cpu`: every
   node goes through `add_static` as the hierarchy had it, and `render_graph` draws the registered trees
   through `da_gpu_trees_draw_pass` (3.13).

`da_gpu_trees_view_end` assembles the upload (planes, frustums, entries). A view list that does not fit
sends that view to the CPU cull (`! [gd] view list full ...`, once). A view whose static lists are empty
gets an empty item list of one GD pass, so the callers still draw it.

### 3.6 Cull passes

Recorded on the view's own context at the end of the CPU passes of its first `render_graph(0)`, once
per build (`da_gpu_trees_view_render`): the view list uploaded, the counts cleared
(`ClearUnorderedAccessViewUint`), then three compute passes of 64 threads; the `GdCull` GPU timer
brackets them in the main view.

1. `da_gd_tree_cull.cs` (flags: shadow, ray tracing skip of static roots, node list, value filter):
   - Node (shadow views): `testSAABB` against the node's sector frustums (`da_gd_frustum.h`); the value
     filter along its ancestor chain with the per-context stickiness of the CPU (`stamp + 1 >= frame`,
     written when kept); the `FLOD` gate.
   - Instance (every view): `R/d^2 > r_ssaDISCARD` from the device camera; the element NORMAL -> HQ
     when `d - R < r_dtex_range`, else LQ, SMAP -> shadow; the PM window `floor((1 - calcLOD(ssa)) *
     (W - 1) + 0.5)`; per pass of the element: its bin, `slot = InterlockedAdd(count[bin], 1)`, an entry
     `{instance, bin, slot}`.
2. `da_gd_tree_args.cs`, one thread per bin of the view's groups: the record `{IndexCount, count,
   StartIndex, BaseVertex, StartInstance = refs region base + the counts of the lower windows of the
   same (prototype, pass)}`.
3. `da_gd_tree_scatter.cs`, one thread per entry: `refs[StartInstance + slot] = instance`.

The layer (`gvk`) tracks the buffers' writes: the barriers between the passes, and from the compute
writes to the indirect-argument read of the records and the vertex-input read of the refs, come from its
hazard tracking. A same-frame Hi-Z of the main view and a GPU walk of the main view's nodes were tried
and removed: they cost more GPU time than they saved.

### 3.7 Draw

Same context, right after the cull, pass index 0 first (then 1 for the alpha-to-coverage elements of
MSAA), groups of the view's cells or nodes in the view's phase:

```
cmd_list.set_Pass(group's GD pass); cmd_list.apply_lmaterial();
FTreeVisual::SetupInstancedGlobals(cmd_list);                  // consts, wave, wind, *_prev
cmd_list.set_c("da_gd_params", ps_r__Tree_SBC * 1.3333f, 0, 0, 0);
cmd_list.SRVSManager.SetVSResource(2, gd_inst_draw); SetVSResource(3, gd_root_state);
cmd_list.set_Geometry(group.geometry);                          // instanced declaration
cmd_list.set_SecondStream(ctx.refs, 4);                       // slot 1, per instance
cmd_list.RenderIndirect(ctx.args, group.first_bin * 20, group.bin_count);
```

- `CBackend::RenderIndirect` -> `gvk::DrawIndexedIndirectCount` without a count buffer ->
  `vkCmdDrawIndexedIndirect` with `drawCount` = the group's bins (stride 20,
  `Core/vk_context_state.cpp`). A record with 0 instances costs only the command processor.
- `firstInstance` offsets the per-instance `GDREF` fetch, so the vertex shader needs no instance base.
- Trees draw after every CPU-drawn priority-0 object of the view: the G-buffer depth already holds
  terrain and buildings when the alpha-tested crowns rasterize.
- The instance stream and the two buffers are unbound after the last group.

### 3.10 Parity rules

1. Same instance set per view: main-view node decisions are the CPU's own; shadow views port the CPU
   tests (device-camera SSA, value-filter stickiness per context, the `FLOD` gate).
2. Same LOD window, element, passes and pass order.
3. Same bend: the three vertex shaders keep calling `da_tree_bend` / `da_tree_bend_ex` with rows equal
   to `FillInstanceData`'s.
4. Motion vectors: previous rows from `gd_root_state`; `wave_prev`/`wind_prev` unchanged.
5. `r__gpu_driven 0` returns every node to the CPU path the next frame. The per-child HOM test of the
   CPU path is dropped: every child of a visible node draws (conservative).

### 3.11 The CPU-cull path (`r__gpu_driven 2`, local light faces)

Every culling decision stays on the CPU, the draw is the GPU path's, so a parity failure can be put on
the cull or the draw. `render_graph` hands each pass's registered trees to `da_gpu_trees_draw_pass`
right after `set_Pass`: they are laid out by bin in the dsgraph's front-to-back order (window by
`calcLOD(ssa)`), the refs and one 20-byte record per bin go into per-context dynamic streams (64 KB,
`NO_OVERWRITE` within a frame, `DISCARD` per frame or when full), and each group is one `set_Pass(GD
pass)` + `RenderIndirect`. A stream that cannot take a pass leaves that pass to the CPU path (one log
line). In mode 2 the wind comes from the CPU oscillators of every registered root, uploaded into
`gd_root_state`; for the local light faces the GPU wind state of the frame is used.

### 3.12 Switches, statistics, fallbacks

- `r__gpu_driven` (runtime, not saved, -1..2): -1 auto (3.13), 0 the CPU path, 1 GPU-driven (wind,
  cull, draw on the GPU), 2 the CPU-cull path of 3.11 (QA). `* [gd] on|off: N instances in K nodes` at
  every switch.
- With `r__gpu_log N`: `* [gd] instances main=.. shadow=.. draws=.. records=.. views=.. nodes=..
  entries=../..` (GPU counters of the frame three back; draws and records from the CPU), `(CPU cull)`
  lines in mode 2. The `gd` field of the `[gpu]` line is the main view's cull (`GdCull`). The CPU counters' slot of a
  frame is zeroed at the top of `Calculate`, because the cascades and the rain record on workers from
  `Calculate` on.
- A missing or failed compute shader, or a failed buffer: `! [gd] GPU cull off (<reason>): r__gpu_driven
  1 culls the registered trees on the CPU`; no registered tree: `* [gd] trees: none registered ...`.
- `r__caps` `gd=1` while the registry is live.

### 3.13 Local light faces and the auto choice

**Local light faces.** A point light's six shadowed faces as GD views each cost a cull over the cells
of their sectors, the records of every bin and the barriers between the passes, for the few trees a
face sees. `o.local_light` makes `da_gpu_trees_view_begin` answer `cpu`: the face walks the nodes the
registry moved into its sectors' lists through `add_static`, so no tree is missing or drawn twice,
`smapvis` retires occluded tree casters as on the CPU path, and `render_graph` draws the registered
trees through `da_gpu_trees_draw_pass` with the frame's GPU wind state, so their shadows sway exactly
as in the cascades. The rain map (`o.rain_map`) answers `cpu` as well: it is walked once for a square and keeps a
list of its trees. The main view and the sun cascades keep the GPU cull.
`[gd] instances` adds the CPU-culled instances to the GPU's.

**Auto (`r__gpu_driven -1`, `r__grass_mesh -1`, the defaults).** Both offloads trade CPU time for GPU
time (the trees: the render thread's tree batches against the cull passes; mesh grass: its render-thread
time against GPU time, mesh.md), so they pay only while the CPU limits the frame. `da_offload.cpp`
decides for both, once per frame:
- CPU time: the main thread from the engine's `FrameStart` marker to `OwnFrameLimit` (the parallel
  sequence joined, before the engine's limiter), minus its waits on the GPU: the low latency mode's
  sleep, the CPU/GPU sync point (`q_sync_point`, waited at the frame's start or before
  `GpuTimers.FrameBegin()`) and `Present` (the swap chain and the layer's frame fence). The times come
  from `da_frame_pace.cpp`.
- GPU time: the GPU timers' `Frame` slot, capped by that frame's main-thread span.
- Both smoothed over `r__offload_smooth` s (1). CPU > GPU x (1 + `r__offload_margin` (0.1)): CPU-bound ->
  the GPU paths; GPU > CPU x (1 + margin): GPU-bound -> the CPU paths; else hold. The verdict must hold
  `r__offload_agree` s (3) and the last switch be `r__offload_dwell` s (10) old (a new level may switch
  after the agreement alone).
- A switch is a trial: `r__offload_dwell` s later the smoothed frame must be shorter than just before it,
  or the path left comes back (`no gain`). Mesh grass draws the G-buffer grass on the render thread,
  where the vertex path draws it on a worker, so it can lengthen the very thread it is meant to relieve.
- A path left less than `r__offload_recall` s (120) ago is taken back by the rule only if its frame was
  shorter by the margin, and once, `r__offload_recall` s after a kept switch, the path left is tried
  again (`recheck`).
- Nothing is measured for `r__offload_warmup` s (30) after a level load or a return to -1: the post-load
  frames are CPU-bound for a while, and a decision there would stick to the wrong path.
- Starts on the CPU paths; without GPU timers the CPU paths. The decision is made at the frame's end and
  read by the next frame through the runtime switches (the grass latch in `UpdateRenderState`, the
  trees at the top of `Calculate`). With auto the registry is built with the level even while the CPU
  path runs, so a later switch has no build hitch. 0/1 (and 2) force a path.
- All `r__offload_*` are runtime console values. Log: `* [offload] auto: start -> trees cpu, grass cpu`;
  per switch `* [offload] auto: gpu-bound -> ... (cpu .. ms, gpu .. ms, frame .. ms)`, `cpu-bound ->
  ...`, `no gain -> ... (... against .. ms before)`, `recheck -> ...`; `resumed -> ...` when a forced
  switch returns to -1; `no GPU timers -> ...` once. With `r__gpu_log N`: `* [offload] path= cpu= gpu=
  frame= ms warmup= s`.

## 4. Integration points (`src/Layers/Vulkan`)

| File | Part |
|---|---|
| `Deferred/da_gpu_trees.h/.cpp` | registry, cells, GD passes and declarations, GPU buffers, view setup, cull and draw per view, wind dispatch, statistics |
| `Deferred/da_offload.h/.cpp` | the auto choice of `r__gpu_driven` / `r__grass_mesh` |
| `Render/r__dsgraph_structure.h` | `gd_view`, `gd_node_main`, `o.local_light` |
| `Render/r__dsgraph_build.cpp` | `build_subspace_static`: view setup, the main view's node walk, the per-sector node lists |
| `Render/r__dsgraph_render.cpp` | `render_graph(0)`: `da_gpu_trees_view_render` after the CPU passes; `da_gpu_trees_draw_pass`; the wind preparation skips registered trees |
| `Render/FTreeVisual.h/.cpp` | read accessors (colours, windows, wind root); `SetupInstancedGlobals` |
| `Render/da_veg.cpp`, `Render/da_reeds.cpp` | registry rebuilt when the plants or reeds detach or return models |
| `Deferred/Base/r2_R_calculate.cpp`, `r2_R_render.cpp`, `r2_R_lights.cpp`, `r2_loader.cpp` | the switch, the wind dispatch, `o.local_light`, the sync point's wait, the level load |
| `Render/RenderBase.cpp`, `Deferred/da_frame_pace.h/.cpp` | the frame's times for the auto choice |
| `Render/R_Backend.h`, `R_Backend_Runtime.cpp` | `RenderIndirect`, `set_SecondStream` |
| `Core/vk_native.cpp`, `Core/vk_context_state.cpp` | indexed indirect draws, argument-buffer barriers |
| `Deferred/da_rt_scene.cpp` | reads the moved nodes (`da_gpu_trees_for_each_node`) and refreshes the `rt_static` flags |
| `Backend/GpuTimers.cpp` | `GdCull` (`gd`) |
| `Render/xrRender_console.cpp`, `Deferred/da_native_caps.cpp` | `r__gpu_driven`, `r__offload_*`; `r__caps` `gd` |

## 5. Data and resources

- Sizes: section 3.3, a few MB, rebuilt per level; nothing survives `level_Unload`.
- Lifetime: created when the registry is built, released at the level's unload (the layer destroys a
  buffer once the GPU finished the frames that used it).
- CPU memory: the registry arrays, kept for the restore list and the statistics.

## 6. Shaders (`packaging/dead-air-x64/compatibility/gamedata/shaders/r3`)

Created through `CResourceManager` and compiled by the engine's DXC path to SPIR-V like every engine
shader.

| File | Content |
|---|---|
| `da_gd_tree.h` | `ByteAddressBuffer da_gd_inst : register(t2)`, `da_gd_root : register(t3)`; the rows from a reference (xform, xform_v, c_scale, c_bias, sun, wind rows current and previous) |
| `deffer_tree_flat.vs`, `deffer_tree_bump.vs`, `shadow_direct_tree.vs` | `#ifdef DA_TREE_GD`: the extra input `uint gd_ref : GDREF`, the rows from `da_gd_tree.h`; the bend code untouched |
| `da_gd_frustum.h` | `testSAABB` port (sphere classify, box p/n vertex per plane) |
| `da_gd_tree_cull.cs` | 3.6 step 1 |
| `da_gd_tree_args.cs`, `da_gd_tree_scatter.cs` | 3.6 steps 2-3 |
| `da_gd_tree_wind.cs` | 3.4; includes `da_wind_core.h` |

## 7. UI and presets

None. The feature does not change the look, so it is not a preset rung and not part of the Video tab's
RTX category. `r__gpu_driven` (runtime, not saved) is auto by default (3.13); 0/1/2 force a path.

## 8. Fallback

- `r__gpu_driven 0`, a failed buffer creation or a failed shader compile: the CPU path, one log line.
- `r__gpu_driven -1` (auto): the CPU path while the GPU is the bottleneck or no GPU timers exist, the
  GPU path while the CPU is (3.13).
- Local light faces: the CPU cull, drawn through the GD passes with the GPU wind (3.13).
- Per root: shaders without the GD block (mods), mixed families: that root and node stay on the CPU.
- A view list or a stream that does not fit: that view or pass on the CPU cull or path, one log line.
- Views without GD cells: no GD work at all.
- The old sun cascades: the registry stays off.

## 9. Test plan

### 9.3 Stand

Scenario `tools/qa/water/gd_check.lua`: after the load `wind_seed` + `wind_freeze 1`, the header's
commands; lossless shots (`r__screenshot_every 1` with `-ss_tga`) `off1`, `off2` (`r__gpu_driven 0`),
`on1` (`qa_gd_mode`, default 1), `off3`, compared with `tools\qa\Compare-Frames.py off1 off2 on1 --ref
off3` (the `off` shots are the noise floor). Optional phases: `qa_gd_variants` (shots `cpucull` = mode 2,
`off5`), `qa_gd_toggle` (the switch flips every 30 frames, then `on2`/`off4`), `qa_gd_motion`
(`wind_freeze 0`, `r__capture 3 10` off, then on), `qa_gd_winddbg` (`wind_dbg 1` for 2 s in mode 1),
`qa_gd_next` (the steps again on another level), `qa_gd_cmds`.

| Run | Command | Pass |
|---|---|---|
| Parity | `-Scenario gd_check -Save qa_pedro` / `trees` / `foliage` / `fogqa` | `on1` and `cpucull` within the `off` floor: >= 99.5 % of pixels within 2 levels per channel, no cluster over 16 px beyond it; `[gd] instances main=` equal to the `(CPU cull)` count of mode 2 on the same view, shadow +-0.5 %; no `FATAL` |
| Shadow sway | `-Scenario gd_check -Save foliage -Globals "qa_gd_motion = true"` | crowns and their shadows sway in both captures, difference energy in crown-shadow regions within 5 % |
| Motion vectors | `-Scenario motion_check` with `r__aa st_aa_taa`, `r__motion_vectors 1`, GD on vs off | velocity frames equal within 2 levels over tree pixels |
| Upscalers | `-Scenario upscale_check`, GD on vs off | every step present, frames equal |
| Toggle | `-Scenario gd_check -Save qa_pedro -Globals 'qa_gd_toggle = true'` | no crash; counts return to the same values each flip; `on2`/`off4` equal the floor |
| Second level | `gd_check` on `qa_pedro` with `qa_gd_next = "fogqa"` | registry rebuilt (`[gd] trees:` twice), nothing of the first level left |
| Validation | `-ExtraArgs '-always_active -vkdebug'` on `gd_check -Save foliage` | no validation error |

## 11. Risks

- **Culling parity drift** (thresholds copied into HLSL): the main view keeps the CPU's node decisions;
  the shadow tests are small ports; counts are checked against the CPU-cull path.
- **Value-filter stickiness** per context (light contexts are reused within a frame): the same semantics
  as the CPU, stamps per context.
- **Wind divergence** between GPU and CPU float maths: frozen-wind parity and the motion capture.
- **`render_graph(0)` called again** (the HUD shadow, `smapvis`): the view's GPU work is consumed once
  per build.
- **Mods** replacing tree shaders: per-root eligibility from the compiled signature, no names.
- **XMS overlays and the plants' detaching**: the registry is built after them and rebuilt when they
  change.
