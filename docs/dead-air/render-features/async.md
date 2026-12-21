# Async compute: GTAO and the ripple solver (Vulkan)

Status: the frame always takes the pixel path. GTAO, the water ripple solver, the cloud map and the
cloud march run on the graphics queue at their places in the frame. The pieces of an async path are in
the tree - the hooks of the frame, the compute versions of GTAO and of the ripple step, the path
enumeration and the verifier's state machine (`src/Layers/Vulkan/Deferred/da_async.*`) - but nothing
records a job for a second queue: `da_async_decide()` returns `Pixel`, and `DaAsyncBatch::fork()` has
nothing to submit. `r__async_verify` logs one line and does nothing. The DirectX 12 renderer, removed in 1.7.0, ran the two
passes as jobs on its compute queue; on the RTX 3070 Laptop that lost frame rate.

## 1. Goal

1. Take GPU-bound passes that touch nothing the raster work around them touches off the graphics
   queue, and run them on a compute queue while the graphics queue draws geometry: the ripple solver's
   steps at the start of the frame (fork A, overlapping the G-buffer), GTAO render and filter after the
   last G-buffer writer (fork B, overlapping the sun), one join at the head of `phase_combine`.
2. Identical output: each compute shader runs the same per-pixel function as its pixel shader
   (section 3.6).
3. Not reached on Vulkan: the passes run as pixel passes on the graphics queue (section 3.2).

## 2. Current code

### 2.1 Frame (`src/Layers/Vulkan/Deferred/Base/r2_R_render.cpp`, `CRender::Render`)

| Where | What |
|---|---|
| after `r_main.sync()` | `da_async_frame_begin()`, the RT scene build (`da_rt_frame_scene`), `da_async_fork_early()` (fork A); on the pixel path it returns false |
| after `r_rain.sync()` and the snow layer | `da_async_fork_gtao()` (fork B); on the pixel path it returns at once |
| next | `da_water_field_update()`, `phase_water_ripple()` under the `Ripple` timer |
| next | `phase_visor_drops()` |
| next | `phase_cloud_map()` (`CloudMap` timer), `phase_clouds_march()` (`CloudsMarch` timer) |
| next | the traced sun shadow, the VRS rate image, the sun, emissive, local lights |
| `phase_combine` head (`r4_rendertarget_phase_combine.cpp`) | `da_async_join()`; the AO slot: RTAO, else GTAO done as a job (`da_async_ao_done()`, never on Vulkan), else `phase_gtao()` + `phase_gtao_temporal()` |

### 2.2 The three passes

- **GTAO** (`r4_rendertarget_phase_gtao.cpp`, blender `blender_gtao.cpp`): `gtao_render.ps` ->
  `rt_gtao`, `gtao_filter.ps` -> `rt_gtao_cur`, then `gtao_temporal.ps` into `rt_ssao_temp`, which
  `combine_1` samples as `s_occ` (`USE_GTAO`). Active on every preset but Minimum
  (`ssao_mode_by_preset`, `xrRender_console.cpp`), never under MSAA. Under RTAO the AO slot takes the
  traced occlusion instead (raytracing.md 3.6).
- **Ripple solver** (`r4_rendertarget_phase_water_ripple.cpp`): 0-3 fixed 30 Hz steps a frame; per step
  the real-space pixel pass `da_water_ripple.ps`, the FFT passes and the propagate pass as compute
  dispatches (`da_ripple_compute`), then a copy of FFT b into `rt_WaterRipple`. The G-buffer and the
  rain pass read the previous step; `water.ps`, `da_puddle_refl.ps` and `combine_2` read the new one.
- **Cloud march** (`r4_rendertarget_phase_clouds.cpp`): `da_clouds_march.ps` into `rt_clouds[0]` at
  half resolution, then the history copy into `rt_clouds[1]`. It runs after the G-buffer with the
  depth early-out (section 3.4); it has no compute version.

## 3. Design

### 3.1 The frame

```
graphics: [RT scene] [G-buffer, occlusion, wallmarks, rain, snow] [ripple] [visor] [cloud map] [march] [sun][emissive][lights] [combine: GTAO ...][present]
```

Everything runs on the graphics queue in this order. The device does create a compute queue
(`gvk::Queue::Compute`, `src/Layers/Vulkan/Core/vk_device.cpp`: a queue of an async compute family where
the device has one, else a queue of the graphics family), but only FSR frame generation submits to it
(`da_framegen_fsr_vk.cpp`).

### 3.2 Paths

`da_async_frame_begin()` (`da_async.cpp`) sets the frame's path once, at the top of `CRender::Render`:

| Path | Where the passes run | On Vulkan |
|---|---|---|
| `Pixel` | the pixel shaders at the places of section 2.1 | every frame: `da_async_decide()` returns it |
| `ComputeInline` | the compute shaders at the fork points on the graphics queue | only inside a `r__async_verify` port stage, which never starts |
| `ComputeAsync` | the compute shaders as jobs on the compute queue | only inside a `r__async_verify` schedule stage, which never starts |

- No console command chooses the path: `r__async_compute` and `r__async_path`, which chose nothing, were removed
  in 1.7.0 (an old user.ltx line is reported as an unknown command and dropped at the next save).
- `da_async_path_code()` (0 pixel, 1 inline, 2 async) exists; the `[gpu]` line has no field for it.

### 3.4 Engine

`da_async.h/.cpp` (`src/Layers/Vulkan/Deferred`):
- `da_async_frame_begin`, `da_async_fork_early`, `da_async_fork_gtao`, `da_async_join`,
  `da_async_ao_done`: the hooks of section 2.1. On the `Pixel` path each returns at once, and the frame
  runs the ripple, the cloud map and the march itself.
- `DaAsyncBatch`: one job's recording. On Vulkan it records on the immediate context (`RCache`) and
  `fork()` submits nothing: what it recorded is already on the graphics queue in order.
- The compute versions: `CRenderTarget::phase_gtao_cs` (elements of `s_gtao_cs`: `gtao_render.cs`,
  `gtao_filter.cs`) and `phase_water_ripple_cs` (`s_water_ripple_cs`: `da_water_ripple.cs`, then the
  same FFT and propagate dispatches); the ripple step is published by `phase_water_ripple_publish()` at
  the join. `s_gtao_cs` is created with `s_gtao` when both compute shaders exist
  (`r2_rendertarget.cpp`). Only the fork functions call them, so on Vulkan they do not run.
- `da_async_targets_create` (end of the `CRenderTarget` constructor) points the alias
  `$user$cloud_depth` at the render-size scene depth, unless MSAA is on. With it, and with an even
  render size, `phase_clouds_march` sets `da_cloud_early.x = 1`: a texel whose whole 2x2 footprint
  (with a 1-texel border) lies in front of the far plane is not marched and holds the sentinel `a = -1`,
  which the history and the composite (`da_clouds_fetch`, `da_clouds_hist.h`) leave out. The march
  stays a pixel pass because it needs this frame's depth.
- `da_async_shader_exists(name)` (also used by the HZB, the clusters, the grass and the trees): a
  compute shader missing from the installed content keeps the pixel pass, never a fatal compile.

### 3.6 Identical results

- One body per pass in a header, called by both stages with the integer pixel:
  `gtao_render_pixel(uint2)`, `gtao_filter_pixel(uint2)` (`gtao.h`), `da_water_ripple_pixel(uint2)`
  (`da_water_ripple.h`), `da_clouds_march_pixel(uint2)` (`da_clouds_march.h`). The pixel shaders pass
  `uint2(SV_Position.xy)`, the compute shaders `SV_DispatchThreadID.xy` (bounds-checked). Inside,
  `tc = (float2(pix) + 0.5) * inv_size`, so both stages do the same float operations, and no fetch
  depends on derivatives.
- `r__async_verify` (call) logs `! r__async_verify: not available` and starts nothing. The comparison
  it drives (`da_async_compare.cs`: differing texels and the largest difference of `gtao_0`,
  `ssao_temp` and `ripple`) is in `da_async.cpp` and unreachable.

### 3.7 Timers and diagnostics

- `CGpuTimers::Ripple` times the ripple steps (`ripple=` in the `[gpu]` line of `r__gpu_log`).
- `CGpuTimers::JoinWait` (`join=`) is scoped inside `da_async_join`, which returns before it on the
  `Pixel` path: the field reads 0.
- GTAO is timed inside the combine's AO slot (`ao=`), the march by `CloudsMarch` (`march=`).

## 4. Integration points

| File (`src/Layers/Vulkan`) | Part |
|---|---|
| `Deferred/da_async.h/.cpp` | paths, hooks, `DaAsyncBatch`, verify state machine |
| `Deferred/Base/r2_R_render.cpp` | the hook calls, the pixel ripple, cloud map and march |
| `Deferred/r4_rendertarget_phase_combine.cpp` | join, the AO slot |
| `Deferred/r4_rendertarget_phase_gtao.cpp`, `Render/blenders/blender_gtao.cpp` | `phase_gtao`, `phase_gtao_cs` |
| `Deferred/r4_rendertarget_phase_water_ripple.cpp` | `phase_water_ripple`, `phase_water_ripple_cs`, `phase_water_ripple_publish` |
| `Deferred/r4_rendertarget_phase_clouds.cpp` | the march with the early-out |
| `Deferred/Base/r2_rendertarget.cpp` | `s_gtao_cs`, `da_async_targets_create/destroy` |
| `Backend/GpuTimers.h/.cpp` | `Ripple`, `JoinWait` |
| `Render/xrRender_console.cpp` | `r__async_verify` |

## 6. Shaders (`packaging/dead-air-x64/compatibility/gamedata/shaders/r3`)

| File | Content |
|---|---|
| `gtao.h` | the GTAO bodies `gtao_render_pixel`, `gtao_filter_pixel` |
| `gtao_render.ps`, `gtao_filter.ps` | wrappers of the bodies (the pixel path) |
| `gtao_render.cs`, `gtao_filter.cs` | `[numthreads(8, 8, 1)]` wrappers (not run on Vulkan) |
| `da_water_ripple.h`, `.ps`, `.cs` | the ripple step's body, its pixel wrapper, its `[numthreads(16, 16, 1)]` wrapper |
| `da_clouds_march.h`, `.ps`, `.s` | the march body with the early-out; `.s` binds `$user$cloud_depth` as `s_cloud_depth` and `smp_nofilter` |
| `da_clouds_hist.h` | `da_cloud_early`, `da_clouds_fetch` (the composite's read that leaves sentinels out) |
| `da_async_compare.cs` | the verifier's comparison (not run on Vulkan) |

## 7. UI and presets

There is no menu row and no preset key.

## 9. Test plan

### 9.3 Stand (`D:\Games\Dead Air\_qa\lightdiag`, hidden desktop, save `qa_pedro`)

`tools\qa\water\async_check.lua`: after 150 frames it sets a storm weather (`qa_water_weather`, default
`af3_bright_storm`: the march has clouds and the ripple rain drops), waits 6 s, prints the renderer, the
caps, runs `r__async_verify` unless `qa_async_verify = false`, then per phase (by default one, the
pixel path) waits 2 s, takes
`r__capture 1 2` and logs `[qa] async <name> ... FPS <f> over <n> frames`; `DA_WATER_PROBE_DONE` at the
end.

On Vulkan it proves that the setting is inert: the log has `! r__async_verify: not available` and no
`[async] verify` line; the two phases' captures are identical and their frame rates equal within the
run's noise; the `[gpu]` lines show `join=0.000` and a `ripple` time in frames with a step.
