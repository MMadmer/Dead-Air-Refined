# Vulkan-native renderer: where the frame's time on the graphics card can be cut

A record: the study of the reference frame (`ARCHITECTURE.md` section 11) for the speed tasks P1...P6 of `PLAN.md`,
written on 2026-12-08 before the wave; section 10 is what the wave returned. Its sources, comparisons with DirectX 11
and proposals are as they stood then (the DirectX renderers and the shared tree were removed in 1.7.0). It read
the sources of the time (`src\Layers\xrRender`, `xrRender_R2`, `xrRenderPC_R4`, `xrRenderDX11`, `xrRenderVK`) and the
shaders of `packaging\dead-air-x64\compatibility\gamedata\shaders\r3\`; every change proposed lands in the Vulkan
renderer only (a shader change behind `GVK`). What the code does is stated as fact with the function that does it;
every number of a saving is an estimate with its reasoning and the measurement that must confirm it first.

The frame: Vulkan 28.9 ms, DirectX 11 26.3 ms; without the ray traced occlusion about 27.4 ms against the goal of
21.9 ms (G2). The order below is the card's: vegetation, the sun, the fire's simulation, the geometry buffer, the
rest above 0.3 ms (sections 2-6); section 7 holds the cases where Vulkan is slower with the same code, section 8 the
overlap on a second queue, section 9 the ranking.

## 1. The timers, and two readings of the numbers

`dx11GpuTimers` (`dx11GpuTimers.cpp`, `g_slots`) puts timestamps on the immediate context. The vegetation slots
are children of `scene` in `g_slots`, but the reported `scene` (1.72) is its own remainder: the sum of the
anatomy (section 11 of the architecture) reaches 28.9 ms only with `trees`, `shrubs`, `grass` and `grass_gen`
counted beside it. Every figure below is read that way.

`grass_gen` is two scopes under one slot: `da_grass_frame_prepare` (before the scene, `CRender::Render` in
`r2_R_render.cpp`) and `da_grass_generate` (inside `render_details`). The sun's `mapN` exists only on frames
that log their anatomy (`render_sun::flush`: the cascade's list is executed apart from its accumulation).

**The fire's simulation is not a per-frame cost.** `CDaFireEffect::fluid_render` (`da_fire.cpp`) steps the grid at
a fixed 60 Hz (`g_fluid_step`), at most two steps a frame. At 28.9 ms Vulkan runs 1.73 steps a frame, DirectX 11 at
26.3 ms 1.58: per step 0.90 ms against 0.80 ms. Half of the measured +0.30 ms is the longer Vulkan frame, not the
API; and a Vulkan frame of 21.9 ms runs 1.31 steps, which takes `fire_sim` to about 1.18 ms with no change at all.
That 0.38 ms falls out of the other savings and must not be counted as a saving of its own. (The step has followed
what can be seen since: section 4.4.)

## 2. Vegetation (`trees` 4.95, `shrubs` 1.47, `grass` 0.70, `grass_gen` 1.67, bends 0.61)

### 2.1 How it is drawn today

**Bends** (`trees_bend`, `shrubs_bend`): `da_veg_bend` dispatches `da_shrub_bend.cs` per bend block
(`bend_dispatch`) and `da_shrub_axis_bend.cs` per population (`axis_dispatch`), each under its own timer, on the
immediate context before any list draws vegetation. They depend on the wind and must stay per frame.

**`trees`** brackets, in `da_veg_render_gbuffer` (`da_veg.cpp`), the trees' and the shrubs' SpeedTree models
(one population, `TREES.md` "Drawing"), with sub-slots in the `[gpu.veg]` line:
1. `veg_cut`: the view's cut (`mesh_cut`, `r3/da_tree_mesh_cut.cs`: every run of the view in one dispatch, the
   survivors' counts written into the draws' arguments), when the clusters' second pass has not already run it
   (`da_veg_cut_view`); it reads the stage's one depth pyramid (`da_hzb_build_stage`, `da_hzb.cpp`:
   `CRenderTarget::copy_depth`, then one `da_hzb.cs` dispatch per level);
2. `veg_wood`, `veg_wood_far`, `veg_leaf`, `veg_leaf_far`, `veg_bloom`: the view's draws merged by pipeline, one
   indirect multi-draw a group with a record a draw (`draw_plan`), lists by their nearest item and items near to far,
   into the G-buffer (`f_deffer`: position/normal, colour/gloss, velocity).

It does not hold the trees' shadow maps (they are drawn by `da_veg_render_cascade` inside `render_sun::render`, in
`map0..2`), their local lights' maps (`da_veg_render_light`, in `light_smap`), the rain map, the billboards
(`P->render_extra`, slot `trees_bb`, outside the scope) or a depth pre-pass (there is none). After each compute
part, `phase_scene_begin_parallel` sets the G-buffer again: on Vulkan every such break ends the dynamic rendering
(`Context::EndRendering`, `vk_context_ops.cpp`) and begins it again with `VK_ATTACHMENT_LOAD_OP_LOAD`.

**`grass_gen`**: `da_grass_frame_prepare` (`da_grass_blades.cpp`: tables, `update_tufts`, the groups' upload,
`update_ground` - incremental, the window moves in 32-texel steps -, `update_push` - the creatures' push, per frame
until the field is at rest)
and `da_grass_generate`: the stage's pyramid when nothing built it yet, a UAV clear, `da_grass_select.cs` (one lane
per lattice point, 64 a group, as far as the early out and the keep: the lanes that may keep a record listed),
`da_grass_split_args.cs`, `da_grass_eval.cs` (the listed lanes, 64 a group: community, species, season, ground, the
pixel rule, the wind's bend and the push, written into distance bins; both kernels are `da_grass_gen.cs` by
`GRASS_PART`) and `da_grass_args.cs`.

**`grass`**: the stock detail cards (`CDetailManager::Render`), then `da_grass_render_gbuffer` near to far
(`da_grass_blade` with no discard but its short bin `da_grass_blade_cut`, then `da_grass_head`).

**Alpha test.** Every vegetation G-buffer pixel shader can discard: the leaves (`da_shrub_leaf_ps.h`: a square clip,
then the cut-out `clip` from `SampleLevel` of the diffuse array, hashed below eight pixels), the clusters and blobs
(`shrub_mass_clip`), the blooms, the grass heads and short leaves, and even the wood (`da_shrub_wood.ps`,
`da_shrub_wood_far.ps`: a dithered fade `clip` under `[branch] if (misc.w < 0.999)`). A shader that can discard writes
its depth after it runs, so fragments of the same draw that a nearer fragment of it would hide are shaded too; the
near-to-far order of the draws limits, but does not remove, that overdraw.

**Computed every frame from slowly changing input:** in `da_grass_gen.cs` everything a lattice point is
before the wind (community, species, season, ground height, water) - functions of the tile, the season and the snow,
not of the frame; the wood's fade test for the many instances whose fade is 1.

### 2.2 Where the time plausibly goes, and how to see it

- **The pixel shaders of the crowns.** `TREES.md` ("Cost") measured, at the fork view, the clusters' and blobs' pixels
  at about 1.1 ms, the near patches 0.6, the thinned crowns' wood 0.6, the leaves 0.2. Proof on the reference scene:
  `r__dbg_trees 65536` already discards every pixel at the top of the shaders (the draws' vertices and rasterising
  alone); `trees` with and without it is the pixel share. Add pipeline statistics (`PSInvocations`) for the `Trees`
  and `Shrubs` slots in `dx11GpuTimers::Begin`/`End` (the stat slots exist for `scene`, `sun`, `lights`:
  `stat_index`): invocations against the covered pixels give the overdraw.
- **The pyramid.** `GRASS.md` ("Occlusion") measured it at 0.05-0.1 ms on DirectX 11 in the open; four builds a frame
  with a full depth copy each are 0.2-0.4 ms there, more on Vulkan if the depth copy decompresses. Proof: a slot
  `hzb_build` (summed) around the body of `da_hzb_build`.
- **The breaks of the G-buffer pass**: four compute interludes inside the G-buffer stage (two tree cuts, a shrub cut,
  the grass generation), each with a pyramid build. Proof: `-vkstats` (the layer's counters) for rendering begins and barriers
  per frame, and the same run with `r__trees_occlusion 0` and `r__grass_occlusion 3` (no pyramid for them).
- **`grass_gen`**: split the slot into `grass_prep` and `grass_gen` first; then time `da_grass_gen.cs` alone.

### 2.3 Proposals

**V1. One cheap pyramid: no depth copy, one dispatch.** Replace `da_hzb_build` on Vulkan by a single-dispatch
downsampler (the single-pass mip chain technique: each group reduces a 64x64 tile, the last group alive reduces the
tile results; global atomic counter) that samples the depth attachment directly in
`VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL` (depth aspect view) instead of `copy_depth`. Changes:
`da_hzb.cpp` (`da_hzb_build`, `make_texture` keeps its layout of levels, `bind_constants` unchanged), a new
`da_hzb_spd.cs` under `GVK`; the readers (`da_tree_cut.cs`, `da_grass_gen.cs`, `da_hzb.h`) are untouched because
the texture and its level table stay the same. Picture: identical (the pyramid holds the same maxima; only the
culling reads it). Saving: four copies of a 2560x1440 depth-stencil image and about forty dependent dispatches with
barriers; estimated 0.3-0.5 ms on Vulkan (0.08-0.12 per build). Risk: low (the reduction is exact, the readers
fixed); the read-only layout transition must not decompress the depth on this driver - measured with the new slot.
A further step, measured separately: the shrubs' cut reuses the second build (the opaque world and the near trees),
dropping the third; the culling is then conservative (fewer shrubs hidden behind far crowns), never wrong.

**V2. Opaque wood without a discard.** Split `da_shrub_wood.ps` and `da_shrub_wood_far.ps` into the present variant
and one without the fade `clip`, `[earlydepthstencil]`; the cut (`da_tree_cut.cs`) and the CPU's chunking
(`build_frame`, `emit`) put an instance whose fade is 1 into the opaque draw class and a fading one into the
dithered class (two more draw classes in `kDrawClass`; the QA discard on `da_shrub_chunk0.w` moves into the dithered
variant only). Picture: identical (the fade test passes for every opaque instance). Saving: the wood's overdraw within
a draw and the early rejection of the leaves drawn after it; estimated 0.1-0.3 ms over trees and shrubs. Risk: low;
the draw classes double for wood. Measure first: `PSInvocations` of the wood draws against their covered pixels.

**V3. A depth pass that settles alpha once, then the G-buffer with depth equal.** For the leaves, blooms, clusters,
blobs, the dithered wood, the grass's short bin and heads: a depth-only pass with the same vertex shader and a pixel
shader reduced to the coverage (the leaf's square clip and the cut-out of `da_shrub_leaf_ps.h` with the same mip and
the same hashed threshold, `shrub_mass_clip` for the masses), drawn before the G-buffer draws of the population; the
G-buffer draws then run with `D3DCMP_EQUAL`, depth write off, and a pixel shader without its `clip` under
`[earlydepthstencil]`. Changes: `da_veg_render_gbuffer` (a depth pass per population, draws through `draw_range`
with `g.s_depth[d]`), `create_shaders` (the new elements), `da_grass_render_gbuffer` for the two discarding bins; new
`GVK` variants of `da_shrub_leaf_ps.h`, `da_shrub_cluster.ps`, `da_shrub_bloom.ps`, `da_grass_head.ps`,
`da_grass_blade.ps` (short bin). Why the picture stays: the hashed thresholds depend on the pixel and the frame
(`da_shrub_fwd.w`), both identical in the two passes, so each pixel's coverage decision is the same; equal depth
requires bit-identical positions, which holds when both pipelines use the same vertex module with `precise` on the
position (no contraction). Saving: the shading of every hidden fragment of the heavy shaders (the leaf normal and
gloss, the mass shader's cells, the bloom's ellipsoids); estimated 0.6-1.5 ms over trees and shrubs if the
overdraw of these draws is 1.8 or more, against the cost of the second vertex pass (the clusters' geometry measured
0.1 ms, the leaves' a few tenths). Risk: medium (vertex invariance on SPIR-V, the indirect cut lists drawn twice,
the tessellated patches excluded as they do not discard). Measure first: `r__dbg_trees 65536` and the
`PSInvocations` overdraw; the proposal is dropped below an overdraw of about 1.5.

**V4. Grass generation from a cached seed.** Split `da_grass_gen.cs` into a seed kernel, run when a tile enters the
window or its season, snow or ground changed (`expand_tiles` and `update_ground` know both), writing per lattice
point what is a function of the place (community, species and its variant, ground height, water depth, colour,
clump), and the per-frame kernel (frustum, pyramid, pixel rule, wind, push, bins) reading the seed. The pixel rule
selects lattice levels by distance, so the seed holds each tile at the finest level its ring can ask for.
Changes: `da_grass_blades.cpp` (`da_grass_generate`, the tile bookkeeping, a seed buffer and its budget),
`da_grass_gen.cs`, `da_grass_common.h`. Picture: identical if the per-frame kernel reads exactly what the old one
computed. Saving: estimated 0.3-0.6 ms (the share of the lane's work before the wind; to be measured by timing the
kernel with the wind and push skipped). Risk: high (memory of the seed near the camera, the deterministic hash order,
season and snow transitions); last of the vegetation proposals.

**V5. Occlusion of vegetation shadow casters.** The sun's cascades draw the vegetation from the CPU's lists
(`da_veg_render_cascade` -> `draw` with pass 1..3); the view's GPU cut is not applied to them. A cut per cascade
against a pyramid of that cascade's own map, built after `render_graph(0)` has drawn the static casters (2048 texels
a side: cheap), would drop chunks hidden from the sun by terrain and buildings; crowns hiding crowns need the
two-phase scheme of the view. Picture: identical (a hidden caster changes no depth). Saving: unknown; in a forest the
sun sees most crowns. Risk: medium-high. Measure first: the vegetation's share of `map0..2` (V6's sub-slot) and the
share of its chunks a light-space pyramid would hide (a CPU estimate from the cascade's map read back once).

## 3. The sun (`map0..2` 3.13, `accum0..2` 2.71)

### 3.1 How it is drawn today

`render_sun::calculate` fits three cascades (with a snap hysteresis that keeps last frame's matrix while the refit
stays within a node); `render_sun::decide_maps` (from `render_sun::init`) decides `m_smap_render`: with
`r__sun_cache_ms` (default 0, off) the maps of cascades 1 and 2 are kept and each is drawn again when it expired
(`cascade_cache_expired`: age in `Device.dwTimeContinual`, the camera turned by three quarters of `da_sun_cache_turn`
(`r2.h`, 0.21 rad), a camera move of 1/32 of the cascade's distance, a sun turn of 0.05 degrees, other render
targets); two maps due in one frame are staggered by half an interval, so they take turns. A kept map's casters are
culled by the view turned `da_sun_cache_turn` every way (`widen` of `r2_R_sun_support.h`, `da_sun_maps_kept`; the
plants and the grass blades the same way), so later views can sample it; `da_sun_cascade_renders` tells the
vegetation whether a cascade's map is drawn this frame. `render_sun::render` records each cascade on its own context,
in parallel
(`xr_parallel_for`): `da_clusters_cull` for the cascade, `phase_smap_direct`, `render_graph(0)` (static and dynamic
casters), the stock detail cards (cascades 0 and 1 only), `da_grass_render_cascade` (blades: 0 and 1),
`da_veg_render_cascade` (trees and shrubs: up to three cascades by preset - Extreme: three each), `da_snow_render_cascade`.
A plant or a grass tile enters a cascade only when its shadow can fall into the view (`casts_into_view` in
`da_veg.cpp` and `da_grass_blades.cpp`: the bound swept along the light over the shadow's length, tested against the
view's planes).
`render_sun::flush` executes each cascade's map and then `accumulate_cascade`: `accum_direct_cascade`
(`r4_rendertarget_accum_direct.cpp`) - the stencil mask on the near phase, then the cascade's volume drawn with
`s_accum_direct` (`accum_sun_near.ps`, `accum_sun.ps`, `accum_sun_far.ps`): per pixel the soft shadow filter of
`shadow.h` (`shadow_hw_hq`: the contact-hardening blocker search and filter, `shadow_extreme_quality_fused` or the
7x7 kernel by `SUN_QUALITY`), the cloud mask, the seam's dither to the next cascade (`da_sun_cascade_seam`), the
lighting. Every cascade takes the exact early-out (`gvk_sun_minmax`, `gvk_sun_minmax.ps`,
`gvk_sun_minmax_dilate.ps`, `shadow.h` `gvk_sun_uniform`): after a map is drawn, the depth range of every 8x8 block
over the 3x3 blocks round it, and a pixel whose depth lies outside that range is answered 1 or 0 without the filter
(`gvk_sun_ranges_due`: with the sun quality whose filter reads it, and for a kept map only once). The Vulkan renderer
has no stock min-max shadow map (`create_minmax_SM`, `cheap_reject`'s path, `r3_minmax_sm`). Maps and accumulations
alternate: three times the shadow atlas goes from depth attachment to sampled image.

Computed every frame from slowly changing input: the static casters of cascades 1 and 2 (terrain, buildings, the
level's clusters), which change only when the cascade's matrix changes.

### 3.2 Where the time goes

`accum1` (1.27) is the largest accumulation: the middle cascade shades most of the screen in this view, with the
full filter and no early-out, while the near one (0.49) has it. The maps: `map0` 1.72 holds the near grass blades,
the stock cards, every vegetation class and the static world. Proof: sub-slots `sun_veg` and `sun_grass` around
`da_veg_render_cascade` and `da_grass_render_cascade` inside the cascade's list (timestamps on the deferred list are
not possible; on anatomy frames record those calls into a list of their own, as `flush` already does for the map),
and a debug output of the share of pixels whose filter footprint is uniformly lit or uniformly shadowed per cascade.

### 3.3 Proposals

**S1. An exact early-out for every cascade.** After each map, a compute pass builds a min/max texture of the map at
the filter's footprint (one texel per 8x8, dilated by the blocker search radius of `shadow_hw_hq`); the
accumulation of every cascade first tests the pixel's depth against it: below the minimum every tap of the filter
passes, so the filter returns exactly 1; above the maximum (with the bias the filter applies) every tap fails and it
returns exactly 0; otherwise the full filter runs. Unlike the stock `cheap_reject` (plane equations and a fixed
0.0005 offset) this test is exact by construction. Changes: `render_sun::accumulate_cascade`,
`CRenderTarget::gvk_sun_minmax` (a variant per cascade), `accum_direct_cascade` (the element), `shadow.h`
(`shadow_hw_hq` under `GVK`), `accum_sun.ps`, `accum_sun_far.ps`. Picture: identical. Saving: the filter's cost on
uniform pixels; in grass under crowns a large share is partly shadowed, so estimated 0.4-0.8 ms of `accum1` and
`accum2` (2.22). Risk: low-medium (the bias must be the filter's own). Measure first: the uniform share per cascade.

**S2. Static casters of the far cascades cached, the swaying ones drawn every frame.** Cascades 1 and 2 keep a
second slice holding only the casters that cannot move - the level's static geometry and clusters - rendered
under the cached matrix when `cascade_cache_expired` says so (camera move, sun turn, age: the existing rules,
refreshed in turn, one cascade a frame). Every frame each cascade's slice is first a copy of its static slice
(`CopySubresourceRegion`, 2048x2048 D32: 16 MB) and then receives the vegetation (`da_veg_render_cascade`,
`da_grass_render_cascade`), the snow and the dynamic objects (`render_graph(0)` restricted to the dynamic lists).
So the vegetation's shadows keep moving with it in every cascade and every frame; only geometry that cannot move is
reused. The held matrix is the cached one (the same texel grid as the hysteresis already holds), and the near
cascade is never cached. Changes: `render_sun::calculate`, `render_sun::render`, `smap_cache` (`r2.h`),
`phase_smap_direct`, the cascade's graph split into static and dynamic (`R_dsgraph_structure`'s `render_graph` by
the visual's kind), the atlas's two extra slices (`r2_rendertarget.cpp`). Picture: identical while the matrix is
held; on a refresh the map is the one a full render would make. Saving: the static share of `map1` + `map2` (1.41)
less two copies (about 0.1); estimated 0.3-0.6 ms. Risk: medium (the static/dynamic split of the graph, the clusters'
cull per cascade). Measure first: `sun_veg` and `sun_grass` above; S2 is worth doing only if the static share of
cascades 1 and 2 exceeds about 0.4 ms. Refreshing a whole cascade in turn, vegetation included, is rejected: the
shadows of swaying crowns would stand still every other frame.

**S3. The three accumulations as one pass, after the three maps.** `render_sun::flush` executes the three maps first,
then one full-screen pass (stencil-masked as today) selects the cascade per pixel from its view-space position (the
three `m_shadow` matrices in one constant buffer; the shadow atlas as an array), with the seam's dither between
cascades as `da_sun_cascade_seam` does. Changes: `render_sun::flush`, `accumulate_cascade`, `accum_direct_cascade`,
a `GVK` `accum_sun_all.ps`. Picture: identical (the same choice and dither per pixel). Saving: two of three stencil and
volume setups, two of three layout transitions of the atlas, the pixels of the seam band shaded twice (once
discarded); estimated 0.15-0.3 ms. Risk: low. Order: after S1, inside the same shader.

## 4. The fire's fluid simulation (`fire_sim` 1.56, `fire` 0.92)

### 4.1 How it is drawn today

`CDaFireEffect::fluid_render` runs `CFluidManager::Update` (`Backend/3DFluid/FluidManager.cpp`) per 60 Hz step over
a 64x96x64 grid (`FluidManager.Initialize` in `r2.cpp`). With every compute kernel created (`ComputeReady`) the step is
`SimulateDaFireCompute`: each stage a dispatch of its `fluid_step_*.cs` kernel (`fluid_kernel_names`); the pressure
(Jacobi, `fluid_iterations = 12` in `configs\dead_air_x64_fire.ltx`, warm-started from the last step) runs two
iterations a dispatch (`fluid_step_jacobi_pair.cs`: an 8x8x8 brick with a two-cell halo in group memory, the first
iteration's cells rounded to the volume's half float), ping-ponging between `RENDER_TARGET_TEMPPRESSURE` and
`RENDER_TARGET_PRESSURE` so the last pair ends in the pressure's own volume, an odd last pair by
`fluid_step_jacobi_fast.cs`. The scratch volumes' clears run only while their outer layer may hold something else than
zeros (`m_bScratchZeroEdges`), the obstacle velocity's only once after a stock volume's obstacles wrote it
(`m_bObstVelocityZero`). Without the kernels each stage (`AdvectDaFire`, `AdvectVelocityDaFire`,
`ApplyVorticityConfinement`, `ComputeVelocityDivergenceDaFire`, `ComputePressure`, `ProjectVelocity`) is a rasterised
draw of 64 slice quads (`dx113DFluidGrid::DrawSlices`, pass `fluid_grid` / `fluid_array`: a geometry shader selects the
3D target's slice), each with a render-target switch. The draw (`dx113DFluidRenderer::Draw`) clears the
full-screen RGBA32F `rayDataTex`, draws the box's back and front (`ComputeRayData`), runs two quads over the whole
screen or the half-size render texture (`ComputeEdgeTexture`: downsample and edge detection), clears and ray casts
the half-size `rayCastTex` (full quad) and composites with a full-screen quad.

### 4.2 Where the time goes

At 0.9 ms a step on Vulkan for 393 k cells and eighteen passes, the cost is not the arithmetic: it is the slice draws
through a geometry shader, the target switches (on Vulkan, a rendering begin and end per pass) and the 3D-texture
barriers. Proof: time `ComputePressure` alone (a sub-slot) and count rendering begins per step with `-vkstats`.
In the draw, every pass but the box's covers the screen although the fire covers a small part of it.

### 4.3 Proposals

**F1. The fire's draw limited to its box on the screen.** Project the grid box (`m_fMaxDim`, the volume's transform)
to a pixel rectangle and set it as the scissor of every quad and clear in `dx113DFluidRenderer::Draw`,
`ComputeRayData`, `ComputeEdgeTexture` (clears become `ClearView`-style rectangle clears). Picture: identical (outside
the box the ray data is empty and the composite adds nothing). Saving: the full-screen clear of 59 MB of RGBA32F, the
full-screen downsample, edge and composite quads; estimated 0.3-0.5 ms of 0.92 for a barrel fire at a few metres.
Risk: low. Measure first: the rectangle's share of the screen on the reference view.

**F2. The simulation step as compute, the same arithmetic.** A `GVK` compute path of `Update`: each stage a dispatch
over the 3D textures as storage images (the advection samples with the same trilinear sampler), no geometry shader,
no target switches; the Jacobi pairs as twelve dispatches of the same kernel, or six dispatches doing two iterations
on 8x8x8 bricks with a two-cell halo in group memory (the same Jacobi values: a halo of two cells makes two sweeps
exact inside the brick). Changes: `dx113DFluidManager::Update` and the per-stage functions, new `fluid_*.cs` under
`GVK`, `dx113DFluidGrid` unused on that path. Picture: identical to the rounding of the same operations. Saving:
estimated 40-50 % of a step, 0.5-0.7 ms at today's frame, about 0.45 ms at the target frame. Risk: medium (nine
kernels, the boundary and obstacle handling of the slice shaders ported exactly). Measure first: `ComputePressure`'s
share, and the step with the geometry shader replaced by a vertex-stage layer index (`SV_RenderTargetArrayIndex`
from the vertex shader, `shaderOutputLayer` of Vulkan 1.2) as a cheaper intermediate.

**F3 (a preset choice only).** Fewer pressure iterations or a 30 Hz step with the volume interpolated change the
flame's shape and motion: offered only as a lower fire preset, not counted toward G2. Done as `r__fire_fluid_rate`
(section 4.4), with no interpolation: every rate of a preset and the advection's speed limit are converted with the
step, and the fold of the flame's surface runs on the frame's clock.

### 4.4 One flame for every fire

The flame marched on a quad and the copies of the nearest fire's grid are gone: every fire is a volume of its own, up
to six at once (`g_fluid_max`, `r__fire_fluid_grids`), the nearest holding the grids, and a fire without one is not
drawn. What that costs is held by the step, which follows what can be seen (`CDaFireEffect::fluid_step`): the fire
the player sits at (within 6 m) takes `r__fire_fluid_rate` steps a second (60 on the two top presets, 30 below), one
within 30 m thirty, one further off twenty; of several holders the nearest keeps its rate, the second takes half and
the rest a third, never under fifteen; where a frame is longer than 1.6 steps, one step of twice the length takes the
place of two. A grid is built one a frame; a fire lit before the player's eyes burns up from its first step, any
other is stepped hidden for 3.5 simulated seconds, six steps a frame. A fire that has gone out gives its grid up.

The march (`da_fire_march.h`, Vulkan's own text) probes each cell before it samples it and walks empty air at twice
the stride; the composite marches a pixel the half-resolution pass has nothing to offer with one sample a cell.

Measured on the player's settings, a barrel fire in Cordon, daylight frame 16.7 ms:

| view | `fire` | `fire_sim` |
|---|---|---|
| 3 m, before | 0.52-0.56 | 0.45 |
| 3 m, 60 steps a second | 0.45 | 0.42 |
| 3 m, 30 steps a second | 0.45 | 0.20 |
| 8 m | 0.17 | 0.19 |
| 20 m, night frame 11.2 ms | 0.20 | 0.14 |

## 5. The geometry buffer (`static` 1.39, `dynamic` 0.27)

`dsgraph.render_graph(0)` after `da_clusters_cull` (the clusters' two-pass GPU cull against the last frame's and
this frame's pyramid, `da_clusters.cpp`), `render_hud`, `render_lods`, then `render_details`. The level's shaders read
albedo, normals and detail textures through the anisotropic samplers; the steep parallax reads take one explicit
level since 1.7.0 (`sload.h`). The time above DirectX 11 (+0.45) is section 7's. Proposal G1 is the measurement
`r__tf_aniso 1` against 16 on both APIs on the reference view: if the Vulkan `static` falls to the DirectX 11 value,
the remaining reads (albedo, detail, bump of `sload.h`) take the same explicit-level treatment the parallax took,
under `GVK`: the level the anisotropic filter would choose, a plain bilinear-trilinear read where the footprint's
anisotropy is under two (which is what the DirectX driver's filtering optimisation does). Saving: up to the gap,
0.3-0.45 ms; risk low; the picture is held by the stand's image comparison as in 1.7.0.

## 6. The rest above 0.3 ms

- **`clouds_march` 1.59.** `CRenderTarget::phase_clouds_march` (`r4_rendertarget_phase_clouds.cpp`) marches every
  half-size texel on Vulkan: `da_cloud_set_early` turns the early-out on only when `DaAsyncTargets::cloud_depth`
  exists, and `da_async_targets_create` (`da_async.cpp`) makes it under `XR_D3D12` alone; `XR_VULKAN` builds have
  none. The DirectX 12 path skips every texel whose 2x2 footprint and a one-texel border lie in front of the far
  plane (the async compute study of the DirectX 12 renderer, C14), with the picture verified there; on Vulkan today
  `../render-features/async.md` section 3.4. **C1**: create the alias under `XR_VULKAN`
  too (the scene depth as a sampled depth view after the G-buffer). Saving: the march of every texel the crowns, the
  grass and the terrain cover - in this view most of the lower screen and part of the sky; estimated 0.5-0.9 ms.
  Risk: low (the path exists and was compared on DirectX 12).
- **`ao` 2.48**: the ray traced occlusion of the sample; off in the comparison (the architecture's 1.5 ms).
- **`light_vol` 0.87**: the volumetric light of the shadowed lamps (`LightFog`); not studied here beyond its timer.
- **`post` 0.87, `combine1` 0.69**: equal to or faster than DirectX 11 already (`post_shafts` 0.52 against 0.96).

## 7. Where Vulkan is slower than DirectX 11 with the same code

| Slot | Gap | Likely causes to test, in order |
|---|---|---|
| `static` | +0.45 | strict anisotropic filtering of the reads parallax left (`r__tf_aniso` A/B); the clusters' indirect draws and their cull's barriers (`-vkstats`) |
| `trees` | +0.55 | two pyramid builds inside the slot (V1's slot on both APIs); the breaks of the G-buffer rendering (load/store of three targets and depth per break); anisotropic `Sample` of the leaf and bark arrays; the tessellated patches (hull and domain stages from DXC) |
| `shrubs` | +0.29 | the third pyramid and its break; the same samplers; `da_shrub_bloom.ps` (1,300 lines) as DXC SPIR-V |
| `grass_gen` | +0.21 | the fourth pyramid; `da_grass_gen.cs` as SPIR-V (group barriers, `ByteAddressBuffer` stores via `da_raw_buffer.h`'s SPIR-V path) |
| `fire_sim` | +0.30 | half is the step count (section 1); the rest the geometry shader slices and per-pass target switches |

How to test each cause without guessing:
- **Anisotropic filtering**: one run pair with `r__tf_aniso 1`; a gap that closes is the sampler's.
- **Explicit level**: the 1.7.0 experience (parallax: 2.8 ms against 0.8) shows the NVIDIA Vulkan driver applies none
  of its DirectX filtering shortcuts; the fix is per read, under `GVK`.
- **DXC's code**: compile the slot's heaviest shader for both back ends and compare the driver's own statistics
  (NVIDIA Nsight's shader profiler: registers, occupancy, instruction count); the arguments of `kSpirvArgs`
  (`vk_spirv.cpp`) leave DXC at its default `-O3`; `-fvk-use-dx-position-w` adds a reciprocal per pixel shader that
  reads `SV_Position.w`, which the leaf and mass shaders do not need.
- **Attachment load and store**: every compute interlude in the G-buffer stage costs an end and a `LOAD` begin of the
  G-buffer (`Context::BeginRendering`); V1 and moving the cuts' dispatches before `phase_scene_begin` where their
  input allows (the near trees' cut needs only the opaque world's depth) halve the breaks.
- **Barriers**: the earlier measurement ruled out the barrier batch at the start of a deferred list. Nothing asks for a
  barrier over every stage: the layer orders bound resources itself, the ray tracing lane its own stages (`AccelBarrier`).

## 8. Compute on a second queue

The DirectX 12 renderer's async compute work (`../render-features/async.md`) measured the overlap on this laptop: the
jobs did overlap, but the extra work in flight lowered the clock of the power-limited GPU (1291 to 1228 MHz) more than
the overlap saved; every variant was slower. The cases proposed here do not differ in the deciding
factor: the card, its 100 W limit and its clock behaviour are the same, and shadow rasterisation draws power as
well. They also differ in dependency for the worse: the grass generation, the cuts and the pyramid read this frame's
G-buffer depth and cannot run beside the sun's maps, which come after it. Only the bends (wind only) and the fire's
step (no scene input) could overlap the G-buffer; they are 2.2 ms together today, about 1.2 ms after F2. The overlap
is therefore the last experiment, after F2, measured as a pair with the clocks logged; no saving is counted for it.

## 9. Ranking and the closing table

Ranked by saving per risk. The savings are estimates at today's frame; they overlap (V1 lowers what V3 can find in
the breaks, F2 shrinks with the frame), so the sum is an upper bound. Sections 2-6 give the reasoning and the first
measurement of each.

| # | Proposal | Expected saving (ms) | Risk | Files touched | Measure first |
|---|---|---|---|---|---|
| 1 | C1: cloud march early-out on Vulkan (section 6) | 0.5-0.9 | low | `da_async.cpp` (`da_async_targets_create`), `r4_rendertarget_phase_clouds.cpp`, `da_clouds_march.h` | share of half-size texels under geometry |
| 2 | V1: pyramid in one dispatch, no depth copy | 0.3-0.5 | low | `da_hzb.cpp`, new `da_hzb_spd.cs` | slot `hzb_build` on both APIs |
| 3 | F1: fire draw scissored to its box | 0.3-0.5 | low | `dx113DFluidRenderer.cpp` | the box's screen share |
| 4 | S1: exact shadow early-out, every cascade | 0.4-0.8 | low-medium | `render_phase_sun.cpp`, `r4_rendertarget_accum_direct.cpp`, `shadow.h`, `accum_sun*.ps` | uniform-pixel share per cascade |
| 5 | G1: explicit level for the remaining anisotropic reads | 0.3-0.45 | low | `sload.h` and the level's G-buffer shaders under `GVK` | `r__tf_aniso 1` pair |
| 6 | V2: wood without discard | 0.1-0.3 | low | `da_veg.cpp`, `da_tree_cut.cs`, `da_shrub_wood*.ps` | wood `PSInvocations` |
| 7 | S3: one accumulation after three maps | 0.15-0.3 | low | `render_phase_sun.cpp`, `r4_rendertarget_accum_direct.cpp`, new `accum_sun_all.ps` | atlas transitions in `-vkstats` |
| 8 | F2: simulation step as compute | 0.45-0.7 | medium | `dx113DFluidManager.cpp`, new `fluid_*.cs` | `ComputePressure` sub-slot |
| 9 | V3: depth pass for alpha-tested vegetation, G-buffer depth-equal | 0.6-1.5 | medium | `da_veg.cpp`, `da_grass_blades.cpp`, leaf, mass, bloom, head shaders | `r__dbg_trees 65536`; overdraw >= 1.5 |
| 10 | S2: static casters of cascades 1-2 cached | 0.3-0.6 | medium | `render_phase_sun.cpp`, `r2.h`, `r2_rendertarget.cpp`, the graph's split | `sun_veg`, `sun_grass` sub-slots |
| 11 | V4: grass generation from a cached seed | 0.3-0.6 | high | `da_grass_blades.cpp`, `da_grass_gen.cs`, `da_grass_common.h` | `grass_prep` / `grass_gen` split; kernel without wind |
| 12 | V5: occlusion of vegetation shadow casters | unknown | medium-high | `da_veg.cpp`, `da_tree_cut.cs`, `render_phase_sun.cpp` | V5's light-space estimate |
| - | the shorter frame's fewer fire steps (section 1) | 0.38 at 21.9 ms | none | none | not counted separately |
| - | second queue (section 8) | 0 counted | high | - | only after F2 |

Proposals 1-8 together: 2.5-4.5 ms at low or medium risk; with 9 and 10, 3.4-6.6 ms; the 0.38 ms of fewer fire steps
comes on top. The target of about 5.5 ms therefore needs V3 or S2 to deliver near their estimates; their first
measurements decide early whether the plan holds.

## 10. What the wave returned

The wave is closed (`PLAN.md`, section 3). The reference scene in the player's mode - the quick save of the first
measurement at 2560x1440, FXAA, no upscaler, no frame generation, the GPU log off - runs at 43.7 FPS on Vulkan
against DirectX 11's 35.9 (1.22; the goal was 1.20). Before the wave Vulkan ran 34.7 against 36.0.

**How it is measured.** The player's mode is the reference: `r__gpu_log 0`. With the log on a frame's work is read
per slot, and a frame of that mode once skipped a pass the player's frame draws, so its total flattered the frame;
the pass is back, and the two modes now agree inside the run-to-run spread (43.4-44.0 with the timers, 43.7-43.8
without). A run is one launch of about a minute (`tools/qa/vulkan/Measure-PlayerView.ps1`, one run a
configuration); the DirectX 11 figure is the baseline of the wave and is not taken again.

**Kept** (each runs always now; what is left of the old path is the fallback of a device or a missing resource):
C1 the clouds' march leaving texels under geometry early; F1 the fire's draw bound to its box; F2 the fluid's
steps as compute, the pressure's iterations through a one-channel volume with the boundary mask beside the
divergence; S1 the exact early-out of the sun's accumulation, ahead of the stock reject, with the minimum/maximum
map read where the pass has it (the accumulation stays one pass a cascade: `accum_sun_all*.ps` are those passes'
elements with the read); V1 the depth pyramid in
one dispatch; V2 wood drawn without discard; and, beyond the first list, the near leaves through mesh shaders (the
GPU cut writes the mesh draws' arguments; a device without mesh shaders, or one that refuses the pipeline, keeps
the vertex shader's path).

**Not kept.** S2 (the far cascades' static casters kept between frames), S3 (one accumulation after the three
maps) and V3 (a depth pass for alpha-tested vegetation) did not return time on this scene; G1 (an explicit level
for the geometry buffer's anisotropic reads) returned little and changed the picture - another filtering of the
textures, 99.45 % of the frame's pixels inside the tolerance against 99.92 % -, so the geometry buffer reads its
textures as it did. None of the four is in the tree; V4 and V5 were not needed. The second queue (section 8) stays
unused.

**Two facts the wave found.** The minimum/maximum pass of the sun's maps ran with a viewport left by the pass
before it; it sets its own now, and the direct accumulation no longer restores one behind itself. And the frame
is the graphics card's: 22.7 of its 22.8 ms are the card working, three submissions a frame, no idle gap between
them - what is left to win on this scene is shading, not the command stream.

## 11. What the vegetation wave returned

The second wave took the frame of the player's own settings - 2560x1440, DLSS Quality (the render is 1707x960), the
preset Extreme, ray tracing Ultra with traced shadows, occlusion, reflections and global illumination - on the
laptop RTX 3070 (8 GB) every number of this document is taken on. Its subject was the plants and the traffic between
the processor and the card; the goal was a quarter more frames.

**How it is measured.** `tools/qa/water/tree_look.lua` through `tools/qa/Run-WaterQa.ps1` (the save `trees`, three
views a level, four seconds a view, `r__gpu_log 15`): `frame` is the card's time for a frame, `wall` the frame as
the player gets it. The game thread has about 2.9 ms to spare in these views, so the card's time is the frame's.

| Level | View | Before, ms | After, ms | Frames gained |
|---|---|---|---|---|
| Cordon, the village | 0 | 18.74 | 15.58 | 20 % |
| | 25 | 17.87 | 15.44 | 16 % |
| | 50 | 14.46 | 12.65 | 14 % |
| Red Forest | 0 | 20.36 | 17.44 | 17 % |
| | 20 | 18.28 | 16.20 | 13 % |
| | 40 | 17.51 | 15.52 | 13 % |
| Marsh | 0 | 19.36 | 17.06 | 13 % |
| | 20 | 17.58 | 15.75 | 12 % |
| | 40 | 17.17 | 15.30 | 12 % |

A level's first view carries the billboards' progressive bake on both sides (about 0.3 ms). Two runs of one build
differ by up to 0.5 ms in a view: the level's people and their lamps are live, and a lamp in reach adds its shadow
rays to the global illumination.

The picture is the same: every change was compared against its old path in one run, step beside step, and stood
inside the difference of two captures of one configuration; `tools/qa/motion_flicker.py` finds no frame that
flashes on the walk. The one change that is not exact is the traced occlusion's: one pixel of four is traced a
frame and the rest is rebuilt over frames (`rt_ao_temporal.hlsl`); its stills stand at the captures' noise level.

**Kept** (the slots are Cordon's first view, before and after):
- the grass generation as select, split and evaluate kernels with counted dispatches (`grass_gen` 1.95 to 0.81;
  2.76 to 1.34 on the Marsh);
- the traced occlusion interleaved with a temporal pass and a compute filter (`rt_ao` 1.01 to 0.47), the glossy
  rays' alpha test by footprint (`rt_gloss` 0.62 to 0.22), the global illumination's hits and its temporal pass
  through group memory (`rt_gi` 2.20 to 1.7), the top level updated in place and the characters skinned in one
  dispatch (`rt_scene` 0.32 to under 0.1), one packed guide for every filter;
- the fire's pressure solved two iterations a dispatch (`fire_sim` 0.61 to 0.40);
- a lamp's map taking the plants at the level its texel shows (`light_smap` 0.63 to 0.45), foliage without its
  pixel shader where a leaf is under 2.5 texels of a map, the plants in one indirect call a pipeline, nearest
  first, the static clusters nearest band first;
- the ripple field not stepped while it is flat (`ripple` 0.13 to 0), the cloud map half its rows a frame, the
  froxels' history swapped, the sun's and the lamps' passes returning before the shadow filter where the light is
  zero, the environment cube read only where it is used;
- in the layer: the state tracker's records a command list, the device registry read without a lock, DLSS
  evaluated where the commands are recorded (`RunNative`). They return processor time, which these views do not
  lack.

The stock minimum/maximum shadow map is out of the Vulkan renderer: the exact early-out (section 3.1) does its
work on every cascade.

**Not kept.**
- Group memory in the other denoisers (the sun's and the gloss's temporal passes, the a-trous and the global
  illumination's filters): slower than the texture reads they replace (a filter pass of the global illumination
  0.19-0.22 ms against 0.16, the sun's 0.115 against 0.06, the gloss's temporal 0.091 against 0.071).
- Every leaf as a quad in place of the small leaves' triangle: the forest's sun maps 0.07-0.13 ms cheaper, Cordon's
  and the lamps' maps as much dearer.
- A rewrite of the leaves' vertex work. With the pixels off the foliage of the view costs 0.51 ms at Cordon and
  0.90 in the forest; without the flutter 0.44 and 0.80; with every leaf degenerate 0.32 and 0.42. The pass is
  held by the number of its vertices and by the raster, not by the shader's arithmetic, and the levels of detail
  that set the number are the picture's.
- Dropping the plants' cut of the view. Its slot (`veg_cut`) reads 0.13-0.19 ms, but with it off the grass
  generation takes 0.1 ms more - the first compute dispatch of the break pays for the switch -, and the frame is
  the same; the cut stays for the views where walls hide the plants.
- `r__sun_cache_ms` above 0. A kept map is safe against the view turning now, but it holds the plants' sway still
  for the frames it is kept, and the default stays every cascade every frame.
- The rate image stays: it costs 0.135 ms and returns 0.21 of the shafts' pass.

**What the frame is now** (Cordon's first view, 15.4 ms once the billboards are baked): the upscaler 2.0, the sun 2.4
(its maps 1.2, the accumulation 1.1), the global illumination 1.7, the plants 1.6, the static geometry 1.36, the traced
sun 0.97, the grass 0.81 generated and 0.61 drawn, the sorted forward pass 0.58, the lamps 0.5, the fire 0.55, the
traced occlusion 0.47, the clouds 0.43. It is the card shading at its power limit (100-117 W), with no idle gap; the
goal of a quarter more frames was not reached. What is left is a trade of picture for time and was not taken: the
upscaler's preset (about 1 ms), the ray tracing tiers' ray counts and filter passes, the cascades' size, the leaves'
levels of detail, the far cascade kept between frames.

## 12. The frame of an open field (20.12.2026)

The player's latest save: Cordon, a field of tall October grass, 11:35, light cloud. His settings as in section 11.
`tools/qa/water/frame_cost.lua` takes the passes, the threads and the video memory, `frame_switch.lua` the price of a
feature switched off whole. The frame is 15.0 ms, 66 a second (14.2-14.5 to the other three sides), all of it the
card's: 100 % busy, 117-121 W, 1620-1635 MHz of 2100, held by the power limit and not by the heat.

| Part | ms | Share |
|---|---|---|
| Grass: drawn 2.15, generated 1.34 | 3.49 | 23 % |
| Ray tracing: GI 1.20, sun 0.91, occlusion 0.41, gloss 0.18, lamps 0.08 | 2.78 | 19 % |
| The sun: maps 0.89, accumulation 0.99, minimum/maximum 0.12 | 2.00 | 13 % |
| DLSS | 1.95 | 13 % |
| Trees and bushes in the view | 1.24 | 8 % |
| Statics 0.89, characters and the rest of the scene | 1.09 | 7 % |
| Clouds | 0.79 | 5 % |
| Lamps without their rays | 0.27 | 2 % |
| Bloom, shafts, combine, forward, the final passes | 1.31 | 9 % |

What a feature costs whole, against the base of its own part of the run (two bases differ by up to 0.1 ms):

| Switched off | ms |
|---|---|
| All ray tracing | 2.2 |
| Trees and bushes with their shadows | 1.5 (0.65-0.7 of it their shadows) |
| GI alone | 1.3 |
| Traced sun alone | 0.8 (the stock filter takes 0.1 back) |
| Ray tracing High in place of Ultra | 0.4 |
| Clouds at quality 1 | 0.5 |
| Grass distance Minimum in place of Maximum | 0.7 |

**The grass is held by its geometry.** A render of 1280x720 in place of 1706x960 has 56 % of the pixels and draws the
grass in 1.91 ms against 2.09, and the generation in the same time; the trees go from 1.21 to 0.73 and the traced
passes to 60 %. The distance hardly matters either: the price is the stand up to d2 (45 m), where 1.32 million lanes
of 20628 groups are evaluated a frame for some 515 thousand blades and heads. What can return time is fewer vertices
a blade at the middle levels and a generation that does not start from nothing every frame (V4 of section 2.3).

**DLSS Performance buys nothing with NVIDIA's default model**: the upscaler itself takes 3.88 ms there against 1.96 in
Quality, and the frame is 14.6 ms against 14.9. The library runs model K in Quality and M in Performance; NVIDIA states
2.39 ms for K, 5.05 for M and 6.53 for L on an RTX 3070 at 2560x1440. So on GeForce RTX 20 and 30 `r__dlss_model` auto
takes K in Performance and M, not L, in Ultra Performance (the frame with them is not measured yet).

**The processor.** The game thread waits for the card 47 % of the frame (7.3 ms of 15.7 under the profiler); its own
work is 8.4 ms: the render's 3.5, the frame's move 2.6 (Lua 1.1 of it and of the scheduler), the visibility 1.2. All
threads together keep 2.6 cores of 16 logical ones busy: the recording thread 33 % of a core, the driver's own 43 %.
Nothing on this side shortens the frame until the card's part is under 8.5 ms.

**The video memory**: the process holds 4.3 GB of a budget of 7.25: textures 1076 MB, targets 1075, buffers 1287, of
which the trees' foliage vertices are 496.

The `[tris]` line of `r__gpu_log` counts what the lists of the worker threads draw too, and leaves out mesh draws (Vulkan
allows no statistics of the vertex stages around one).

## 13. The blade grass taken apart (20.12.2026)

The save and the settings of section 12. Shader overlays switched one stage of the grass off at a time
(`frame_switch.lua`, `qa_switch_settle` and `qa_switch_measure` shorten a mode to the 1.5 + 2.6 s a pair of readings
needs); a reading repeats within 0.02 ms inside a run and within 0.05 ms between runs.

**The draw, 2.15 ms.** 2.74 million vertices of 504 thousand records: LOD0 27 thousand of 13 vertices, LOD1 147
thousand of 7, LOD2 238 thousand of 3, the short bin 92 thousand of 7; 12 thousand heads.

| Part | ms |
|---|---|
| Rasterisation and pixels (the pixel shader 0.04) | 0.44 |
| Heads | 0.15 |
| The blades' vertices: invoked, with their outputs and no maths | 0.27 |
| - the record read | 0.10 |
| - the position: the frame, the curve, the warp and the fold (0.28) | 0.70 |
| - the previous frame's position | 0.15 |
| - the colour | 0.28 |
| - the other outputs | 0.13 |

By class: LOD1 0.66, the short bin 0.38, LOD2 0.37, LOD0 0.25.

**The generation, 1.35 ms.** 1.32 million lanes of 20628 groups, 0.57 million of them listed (43 %).

| Part | ms |
|---|---|
| The arguments, the clears, the split | 0.09 |
| A lane's lattice point, seed, hashes and place | 0.28 |
| The slot, the species, the early out | 0.04 |
| The tables, the second hashes, the clump | 0.12 |
| The ground and the water | 0.03 |
| The keep's bound, the frustum, the depth, the list | 0.29 |
| The evaluate kernel | 0.50 |

**What was tried and returned nothing.** None of it is in the tree.

- **Mesh shaders for the leaves and culms** (`VK_EXT_mesh_shader`, as the detail objects are drawn). What a record
  and each of its leaves work out was split from the rest of a vertex and worked out once a record, where the
  vertex shader repeats it for each of 3 to 13 vertices. One thread a record, 8, 16 or 32 records a group by vertex
  class (256 vertices, 256 triangles and 32 KiB of 160-byte vertices are the most a group gives): the blades take
  5.2 ms against 2.2 and the frame 17.4 against 15.0. By class against the vertex path: LOD0 +0.86, LOD1 +1.10, the
  short bin +0.66, LOD2 and the two cascades' casters (32 records a group) the same within 0.03. With the vertices'
  maths taken out the mesh path draws in 1.26 ms, with the records' and leaves' part back 1.63, with the positions
  3.38: the same per-vertex maths costs a mesh shader two and a half times a vertex shader's. On 32 threads, the
  records and leaves in the group's shared memory and the vertices spread over every thread, it is worse: LOD0
  +0.80, LOD1 +2.11, the short bin +1.25, the frame 19.0: the waves a small group leaves half empty were not the
  loss. On this card (RTX 3070 Laptop) the instanced vertex path of 32 blades stays.
- **The lanes of a select group packed past the early out** (through the group's shared memory, so that the second
  wave would skip the clump, the ground, the keep and the view's tests): 1.40 ms against 1.37. More than half of a
  group's lanes pass, so both waves stay busy; the two kernels with the list between them already are the packing
  that pays.
- **Integer divisions** (a lane's lattice point by shifts, a vertex's blade by a float division): 0.007 ms of the
  draw, nothing of the generation.

**The grass's time is its amount**: the lanes evaluated and the vertices drawn, each at about the price the same
maths has anywhere else in the frame. What is left to take is the picture's own: 5 vertices in place of 7 on the far
two thirds of LOD1 (0.08 ms), a far field generated every other frame (0.3 ms, with the edge of the screen and the
occluders' silhouettes a frame late), a shorter d2 or a thinner stand. None of them is taken; section 14 is what was.

## 14. One blade worked out, four drawn (20.12.2026)

Where the amount cannot shrink on the screen it can shrink behind it: past `d2` one record is drawn as four blades, and
the middle cascade's casters from 20 m on alike (`GRASS.md`, "Copies"). The same save and settings, the old path in the
same build (`r__dbg_grass 12288`), three readings of each in turn, ms:

| | Frame | Grass draw | Generation | Sun |
|---|---|---|---|---|
| Before | 14.76 | 2.08 | 1.31 | 2.00 |
| After | 14.29 | 2.05 | 0.85 | 2.01 |
| | **-0.47** | -0.03 | **-0.46** | 0 |

By part: the copies take 0.46 ms off the generation (a third of it) and give 0.06 back to the draw, whose far bins put
up four triangles a record; a stem's leaves as triangles between `d1` and `d2` take 0.09 off the draw (202 of 3038
thousand vertices).

**The picture.** Bands of the frame at the eye and at the far view against the old path, 1440p, no wind: green less
red moves by 0.13 of 255 at the most and the value by 0.5; two runs of one path differ by 0.05 and, with the sky, by
up to 1. The camera standing while the generation's distance walks on: 0.1 to 0.2 pops a step on either path, two at
the most (`grass_pops.py`). A walk of 9 m over two meadows: the change from frame to frame is the same within 1 % in
every band and nothing flashes (`motion_flicker.py`).

**What was tried and is not in the tree: strips by the size of the leaf.** 9 vertices in place of 13 from half of `d1`
on, 5 in place of 7 past the first bin of LOD1, 5 for the short leaves past 0.65 `d1`: 250 thousand vertices, 0.10 ms.
Each lost cover where it is seen, 4 to 12 % for the 9 vertices and 6 to 14 % for the 5, and the field went browner by
the ground that showed. At the pixel floor a strip is as wide as the floor up to its last row and narrows to its point
from there, so fewer rows are a longer needle at the top of the leaf, the part a field shows; the second leaf of a
folded pair is left a single triangle; and rows set across a bent leaf's tangent pinch it. Wider floors (by the ratio of
the covers) put the area back at the root, where the next leaf hides it; a tip dried by the strip's share, worked out
per vertex, cost 0.07 ms. What repairs them costs what they save.

**Candidates not taken**: copies between `d1` and `d2` (the eye tells single leaves there, and the estimate is 0.05 ms),
eight blades a record past 100 m (the copies would stand further from their record than its neighbours do), copies in
the near cascade (their shadows lie at the player's feet).
