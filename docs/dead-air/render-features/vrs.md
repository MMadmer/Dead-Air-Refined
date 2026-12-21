# Variable rate shading (Vulkan)

Image-based variable rate shading through `VK_KHR_fragment_shading_rate`: one rate image per frame,
built by a compute pass from depth, motion and the previous frame's luminance contrast, read by eight
lighting and forward passes under a per-pass cap. The quality presets own it:
`vrs_by_preset = {0, 0, 0, 1, 1}` - off on Minimum, Low and Default, conservative on High and Extreme
(section 7). Engine side: `src/Layers/Vulkan/Deferred/da_vrs.*` and `r4_rendertarget_phase_vrs.cpp`;
the layer side: `gvk` (`src/Layers/Vulkan/Core`, section 3.4).

## 1. Goal

Shade fewer pixels where nobody can see the difference. Every frame a compute pass builds a
screen-space shading-rate image from what the previous frame looked like (luminance contrast,
reprojected), where the geometry has silhouettes (current depth), where the sky and the out-of-focus
depth-of-field regions are, and where the first-person HUD is. The passes that pay per pixel for smooth
content - the sun and local light accumulation, the light volumetrics, forward water and particles,
puddle reflections and the sun-shaft blurs - shade at the rate of that image, limited by a per-pass cap.
The G-buffer, shadow maps, anti-aliasing, the upscalers, display-size post and the UI never see it.

It changes the picture, so it rides the quality presets. It is not a ray tracing feature and is not
part of the Video tab's RTX category.

## 2. Current code

### 2.1 The frame (`src/Layers/Vulkan/Deferred/Base/r2_R_render.cpp`, `CRender::Render`)

| Step | Size | VRS |
|---|---|---|
| G-buffer, wallmarks, occlusion, rain, snow layer | render | never (3.1) |
| water field, ripple, visor drops, cloud map, cloud march | own | never |
| traced sun shadow (`da_rt_sun_pass`), then **`da_vrs_rate_pass`**: the rate image | render | builds it |
| sun: `accum_direct`, `accum_direct_cascade`, `accum_direct_f` (`r4_rendertarget_accum_direct.cpp`) | render | `SunLight`, `SunVolumetric` |
| emissive, local lights as instanced volumes (`da_lv_draw`, `da_light_volumes.cpp`), spot volumetrics (`accum_volumetric`, `r3_rendertarget_accum_spot.cpp`) | render | `Lights`, `LightsVolumetric` |
| `phase_combine` (`r4_rendertarget_phase_combine.cpp`): AO, sky and cloud composite, combine_1 | render | never |
| puddle reflections, forward (`render_forward`), volumetric combine | render | `PuddleRefl`, `Forward`, `VolumetricCombine` |
| AA, sun shafts (`phase_sunshafts`, E[0..3]) | render | `SunshaftsBlur` |
| **`da_vrs_luma_pass`**, `da_vrs_reset`, then the upscale, **`da_vrs_luma_upscaled_pass`** | render / display | measures the contrast |
| combine_2, post, `da_vrs_debug_pass` (`r__vrs_debug`), UI | display | never |

`scene_stage_guard` brackets the render-size stage; its destructor calls `da_vrs_reset`, so no shading
rate leaves the scene stage on any exit. Work inside the frame that is no part of it (the fluid
simulation's volumes, `Backend/3DFluid/FluidVolume.cpp`) runs under `da_vrs_pause`: full rate while in
scope, the previous rate after it.

### 2.3 Presets and console (`src/Layers/Vulkan/Render/xrRender_console.cpp`)

- `xrRender_sync_preset_derived()` writes `ps_r__vrs` from `vrs_by_preset[ps_Preset]` at every renderer
  start and logs it as `vrs=` in the `[preset]` line.
- `r__vrs` is a session override (`ps_r__vrs_override`, -1 = the preset) that survives the preset replay.
- `r__caps` carries `vrs_tier`, `vrs_tile` and `vrs` (section 7).

## 3. Design

### 3.1 Scope decisions

- **An attachment rate image only.** It needs `pipelineFragmentShadingRate` and
  `attachmentFragmentShadingRate`; per-primitive rates are not used (`primitiveFragmentShadingRate` is
  switched off at device creation).
- **G-buffer: no.** A coarse G-buffer replicates one albedo, normal and gloss per block (a texture blur
  TAA cannot undo), alpha-tested foliage `clip()` would kill whole blocks, and the MRT writes stay full
  rate, so the saving is small. Lighting is where the per-pixel ALU is; albedo stays full rate and
  multiplies the coarse light in combine_1, so texture detail survives.
- **Shadow maps, rain map, HUD shadow: no** (depth-only, alpha-tested casters, other sizes).
- **Stencil maskers: never**: coarse maskers would make the light masks blocky.
- **MSAA: VRS off** (`o.msaa`): per-sample shaders ignore coarse rates and the inputs assume one sample.
- **Display-size passes: never** (combine_2, post, flares, UI, velocity and reactive mask, AA, upscale).
- **combine_1, the GTAO integral, the sky and the cloud deck: never** (13.3, 13.7).
- **HUD (first-person) pixels: always 1x1** (depth < `r2_hud_depth_limit`).

### 3.2 Building the rate image

Two compute passes (`da_vrs_luma.cs`, `da_vrs_rate.cs`), HLSL compiled to SPIR-V by DXC like every
engine shader, both at render size.

**A. The contrast - end of frame N.** `da_vrs_luma_pass` runs after the sun shafts and before the
upscale and reads `rt_Generic_0` (the finished render-size frame after AA). While an upscaler runs it
does nothing there; `da_vrs_luma_upscaled_pass` runs after the upscale instead and reads `rt_Upscaled`
at the render pixels' centres (the upscaler's input is jittered and aliased). Output: `rt_vrs_contrast`,
one RGBA16F texel per 8x8 render pixels:

- `L = dot(rgb, (0.299, 0.587, 0.114))` (gamma-encoded: roughly perceptual);
- `x = Ex = sqrt(mean over the block of (L(x+1,y) - L(x,y))^2)`, `y = Ey` likewise vertically,
  `z = mean L`, `w = 1` (valid).

A group of 8x8 threads covers 32x32 pixels, a thread 4x4, and sums its 8x8 blocks from a per-thread
groupshared array (no atomics).

**B. The rates - frame N+1, before the sun.** `da_vrs_rate_pass` (after the traced sun shadow, before
the `DEFER_SUN` block). A group of 8x8 threads covers two by two tiles of 8 or 16 pixels (16x16 or 32x32
pixels) or one tile of 32, a thread 2x2 or 4x4 pixels. Inputs: the render-size scene depth
(`$user$vrs_depth`, the hardware depth of `rt_Render_Depth`, read with `GatherRed` into a groupshared
tile with a one-pixel apron), `rt_vrs_contrast`, the velocity target when the G-buffer wrote it, and the
previous frame's rates (`$user$vrs_prev`). The motion vector and the previous rate are loaded before
the first barrier, so a group waits on memory twice (depth, contrast). Per pixel:

- `sky = d >= 1` (depth is cleared to 1; the sky is drawn later), `hud = d < r2_hud_depth_limit`.
- **Silhouette**: with `w = P33 - d` (the view depth is `P43 / w`), an edge when
  `max(w) > (1 + k_jump) * min(w)` over the pixel and its four neighbours (`k_jump` 0.08 conservative,
  0.20 aggressive, scaled by `r__vrs_edge`), or when the neighbourhood mixes sky and non-sky or HUD and
  world. Grass over the ground right behind it is no edge; a trunk against a hill far away is.
- **Far depth of field**: beyond the depth-of-field far plane while the depth of field is on.

Per thread block, at its centre pixel: the previous uv by the motion vector (`uv - velocity * (0.5,
-0.5)`) where the G-buffer wrote one, else by the camera's motion (`da_vrs_reproj` = previous view-
projection times the inverse view; exact for the sky, whose velocity texels are still zero when the
pass runs); the contrast texel at that uv; `invalid` when the uv leaves the screen or the texel is not
valid.

Per tile (a reduction by wave operations where the shader is compiled with `GRIZZLY_WAVE_LANES`,
groupshared atomics otherwise): `Ex = max`, `Ey = max`, `L = mean`, `edge/hud/invalid = any`,
`sky/farDof = all`. Then per axis:

```
tau      = s_mode * (L + 0.08) * r__vrs_threshold * (renderW / displayW)
           s_mode: 0.06 conservative, 0.15 aggressive
Ex_eff   = Ex / (prev_rate_x == 2 ? sqrt(2) : prev_rate_x == 4 ? 2 : 1)
           (a block shaded at 2x shows zero inside, 2x the step at its borders: RMS grows by sqrt 2)
half_ok  = Ex_eff        < tau * (prev_rate_x >= 2 ? 1.0 : 0.8)     (hysteresis 20 %)
quart_ok = 2.13 * Ex_eff < tau * (prev_rate_x >= 4 ? 1.0 : 0.8)     (quarter-rate error ratio)
rx       = quart_ok && (aggressive || sky) ? 4 : half_ok ? 2 : 1;   ry likewise
```

Overrides, in order: `edge | hud | invalid` -> 1x1; `farDof` -> one step coarser on both axes; a tile
that may not go to a quarter (conservative and not sky) or a device without the large rates -> at most
2x2; 1x4 -> 1x2, 4x1 -> 2x1. The sky goes to 4x4 only as far as its contrast allows, in either mode.
There is no motion relief (13.3). The rate is written as `log2(rx) << 2 | log2(ry)` - the encoding of
a Vulkan rate attachment texel - into `vrs_image[frame & 1]`; with `r__vrs_log` a 7-bin histogram is
counted into an 8x1 R32_UINT texture.

The frame's mode (`da_vrs_effective_mode`): `r__vrs_force` runs as aggressive; an aggressive mode runs
as conservative while the render size is below the display size (the upscaler magnifies block errors).
The frame has no image - every image pass shades 1x1 - when the luma pass did not run in the previous
frame, after `da_history_reset()` (level load, teleport, size or upscaler change, menu -> game), in the
pause menu's post-process, and while the render size differs from the size the targets were made for
(`~ [vrs] render size ...: off until they are recreated`, once). `r__vrs_force 1|2` writes 2x2 | 4x4
everywhere without a history (4x4 only with the large rates).

The pass publishes the frame's mode and image with a release store of the frame number; the scopes
read them with an acquire load, because the sun cascades may record on other threads.

### 3.3 Applying it: one image, per-pass caps

Combiner ops `{KEEP, MIN}` with the pass cap as the pipeline rate: `final = min(cap, image)` per axis.
No per-primitive rates.

| Pass (`VrsPass`) | Scope placed around | Conservative | Aggressive |
|---|---|---|---|
| `SunLight` | the lighting draws of `accum_direct`, `accum_direct_cascade` and `accum_direct_f` | image, cap 2x2 | image, cap 4x4 |
| `SunVolumetric` | `phase_froxels` (the sun's light in the air, read back at every pixel's depth), at the far cascade of `accum_direct_cascade` | image, cap 2x2 | image, cap 4x4 |
| `Lights` | the instanced lamp volumes of `da_lv_draw` | image, cap 2x2 | image, cap 4x4 |
| `LightsVolumetric` | the draw of `accum_volumetric` | image, cap 2x2 | image, cap 4x4 |
| `PuddleRefl` | `phase_da_puddle_refl` | image, cap 2x2 | image, cap 2x2 |
| `Forward` | `render_forward()` in `phase_combine` | image, cap 2x2 | image, cap 4x4 |
| `VolumetricCombine` | `phase_combine_volumetric` | image, cap 2x2 | image, cap 2x2 |
| `SunshaftsBlur` | `phase_sunshafts` E[0..3] (not E[4], which mixes the scene) | flat 2x2, no image | flat 2x2 |

`da_vrs_scope scope(cmd_list, VrsPass::X);` (`da_vrs.cpp`) sets the state on entry and resets 1x1
without an image on exit, so no rate crosses a shadow-map render, a target switch or the end of the
scene stage. `r__vrs_passes` masks passes for QA (bit n = `VrsPass` n).

### 3.4 Layer (`gvk`)

- **Device** (`Core/vk_device.cpp`): `VK_KHR_fragment_shading_rate` is enabled when the device offers
  pipeline and attachment rates and `-vk_no_vrs` is absent. The caps: `shadingRate`, the tile
  `shadingRateTexel = max(minFragmentShadingRateAttachmentTexelSize.width, 8)`, and the large rates
  (`shadingRateLarge`: `maxFragmentSize` at least 4x4). `da_native_caps.cpp` reports them to the engine
  as tier 2, the tile and the additional rates; `-vk_no_vrs` makes the device without them (tier 0). The engine
  takes tiles of 8, 16 and 32 only.
- **The image** (`Core/vk_objects.cpp`): an R8_UINT 2D texture with an unordered-access binding gets
  `VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR` beside its storage usage; the layer makes
  an R8_UINT view of it for the attachment (`Context::RateView`).
- **State** (`Context::SetPassRate`, reached through `CBackend::set_ShadingRate`): the pipeline rate,
  the combiner and the image, kept as context state. The image is an attachment of the rendering: a
  new image ends the rendering, and the next one begins with a
  `VkRenderingFragmentShadingRateAttachmentInfoKHR` (texel size = the tile) - **only when the image's
  extent is `ceil(target / tile)` of the rendering's size**. Over a target of another size (a shadow
  map, a simulation's volume, a display-size target) the image is absent from the rendering, and a pass
  that asked for it with MIN or REPLACE shades 1x1.
- **Draw** (`Core/vk_context_state.cpp`): the image is moved to
  `VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR` for the fragment shading rate stage;
  the rate is dynamic state (`VK_DYNAMIC_STATE_FRAGMENT_SHADING_RATE_KHR` in every graphics pipeline),
  set by `vkCmdSetFragmentShadingRateKHR` only when it changes; the ops are `{KEEP, image op}`, and a
  device without `fragmentShadingRateNonTrivialCombinerOps` gets REPLACE for MIN (the image's rate,
  not capped). A pipeline drawn inside a rendering with the attachment is created with
  `VK_PIPELINE_CREATE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR` (part of its key).

### 3.5 Interactions

- **TAA / DLSS / FSR / XeSS, render vs display size**: the image, its inputs and every consumer are
  render-size passes of the scene stage; `da_vrs_reset` runs before the upscale and in
  `scene_stage_guard`'s destructor. The threshold scales with `renderW / displayW`; aggressive runs as
  conservative under any upscale.
- **Jitter**: the image is jitter-agnostic at tile scale; the G-buffer, depth, velocity and reactive
  mask stay full rate, so nothing the upscalers read changes.
- **Frame generation**: reads depth, velocity and the hudless copy after `phase_pp` - unaffected.
- **MSAA**: off (3.1). **UI, menu, PDA canvas**: after the stage's reset. **Pause menu post-process**:
  no rate pass.
- **Screenshots and save thumbnails**: read the finished frame - unaffected.
- **Plant shadows**: shadow maps never get VRS.

### 3.6 Engine-side module

`src/Layers/Vulkan/Deferred/da_vrs.h/.cpp`:

```cpp
enum class VrsPass : u8 { SunLight, SunVolumetric, Lights, LightsVolumetric, PuddleRefl,
    Forward, VolumetricCombine, SunshaftsBlur, Count };
bool da_vrs_supported();            // tier 2, a tile of 8/16/32, no MSAA, shaders present, targets made
int  da_vrs_preset_mode();          // the preset's mode (ps_r__vrs)
void da_vrs_rate_pass(CBackend&);   // before the sun: the frame's mode and image
void da_vrs_luma_pass(CBackend&);   // before the upscale (no upscaler)
void da_vrs_luma_upscaled_pass(CBackend&); // after the upscale (an upscaler runs)
void da_vrs_debug_pass(CBackend&);  // after phase_pp: r__vrs_debug
void da_vrs_reset(CBackend&);       // 1x1, no image
struct da_vrs_scope;                // the pass's rate while in scope (3.3)
struct da_vrs_pause;                // full rate while in scope, the previous state after it
```

`r4_rendertarget_phase_vrs.cpp` holds the targets (`DaVrsTargets` behind `CRenderTarget::m_da_vrs`,
made by `da_vrs_targets_create` after the velocity target), the two compute passes, the overlay and the
histogram. `CBackend::set_ShadingRate(base, combiner, image)` caches the last state per context.

## 4. Integration points

| File (`src/Layers/Vulkan`) | Part |
|---|---|
| `Core/vk_device.cpp`, `Core/vk_objects.cpp`, `Core/vk_context_ops.cpp`, `Core/vk_context_state.cpp`, `Core/vk_pipeline.cpp` | the extension, caps, attachment usage and view, rendering attachment, layout, dynamic rate, pipeline flag |
| `Backend/HW.cpp`, `Deferred/da_native_caps.cpp` | `-vk_no_vrs`; caps as tier, tile, additional rates |
| `Deferred/da_vrs.h/.cpp`, `Deferred/r4_rendertarget_phase_vrs.cpp` | module, passes, targets |
| `Deferred/Base/r2_R_render.cpp` | `da_vrs_rate_pass` before the sun; reset in `scene_stage_guard` |
| `Deferred/r4_rendertarget_accum_direct.cpp`, `Deferred/da_light_volumes.cpp`, `Deferred/Base/r3_rendertarget_accum_spot.cpp` | the light scopes |
| `Deferred/r4_rendertarget_phase_combine.cpp` | the combine scopes, the luma passes, the overlay |
| `Backend/3DFluid/FluidVolume.cpp` | `da_vrs_pause` |
| `Backend/GpuTimers.h/.cpp` | `VrsRate`, `VrsLuma` (the `vrs=` field) |
| `Render/xrRender_console.cpp` | ladder, `[preset]` field, `r__vrs*`, `r__caps` keys |

## 5. Data and resources

| Resource | Format | Size (1440p, tile 16) | Notes |
|---|---|---|---|
| `vrs_image[2]` | R8_UINT, SRV + UAV + rate attachment | 160x90 (`ceil(W/T) x ceil(H/T)`) | ping-pong: written in frame N, read in N+1 as `$user$vrs_prev` |
| `rt_vrs_contrast` | RGBA16F, UAV | 320x180 (`ceil/8`) | `$user$vrs_contrast` |
| `vrs_stats` + 3 staging copies | R32_UINT 8x1, UAV | 32 B | read only with `r__vrs_log`, three frames late |

Below 0.5 MB in all. Recreated with the render targets (`vid_restart`, an upscaler or size change),
which discards the history. Constants: `da_vrs_params` (tile, mode, threshold scale, `k_jump`),
`da_vrs_params2` (P33, P43, HUD limit), `da_vrs_params3` (render size, previous rates valid, velocity
valid), `da_vrs_params4` (large rates, stats, depth-of-field far plane), `da_vrs_reproj`.

## 6. Shaders (`packaging/dead-air-x64/compatibility/gamedata/shaders/r3`)

| File | Kind | Content |
|---|---|---|
| `da_vrs.h` | include | rate encoding, luma, constants |
| `da_vrs_luma.cs` | compute, 8x8 threads | contrast per 8x8 block into `u_vrs_contrast` |
| `da_vrs_rate.cs` | compute, 8x8 threads | silhouettes, reprojection, reduction, rates into `u_vrs_rate` (`[[vk::image_format("r8ui")]]`), the histogram into `u_vrs_stats` |
| `da_vrs_debug.ps` + `.s` | full-screen (`da_fullscreen.vs`) | `r__vrs_debug 1`: tint by rate over the finished frame (1x1 none, 2x1/1x2 blue, 2x2 green, 2x4/4x2 yellow, 4x4 red, 35 %) |

The blenders live file-local in `r4_rendertarget_phase_vrs.cpp`; a missing `da_vrs_luma.cs` or
`da_vrs_rate.cs` leaves VRS off (`* [vrs] off: shaders missing`), a missing overlay only the overlay.

## 7. UI, presets, console

- Ladder in `xrRender_sync_preset_derived`: `vrs_by_preset = {0, 0, 0, 1, 1}` -> `ps_r__vrs`. The rate
  image and the contrast cost a fixed time a frame (about 0.14 ms on the RTX 3070 Laptop at 2560x1440 with
  DLSS Balanced, `VULKAN_RENDERER.md` section 10); they pay back only where the frame is bound by per-pixel shading, which the
  lower presets are not (aggressive on Low and conservative on Default lost frame rate). Aggressive is
  reachable through `r__vrs 2`.
- Console (all `CCC_Runtime*`, never saved):

| Command | Range | Meaning |
|---|---|---|
| `r__vrs` | -1..2, default -1 | session override: -1 preset, 0 off, 1 conservative, 2 aggressive |
| `r__vrs_threshold` | 0.25..4, default 1 | scales `s_mode` (calibration) |
| `r__vrs_edge` | 0.25..4, default 1 | QA: scales `k_jump`, the depth ratio of a silhouette |
| `r__vrs_force` | 0..2 | 1 every tile 2x2, 2 every tile 4x4 (plumbing, upper bound) |
| `r__vrs_debug` | 0..1 | rate overlay |
| `r__vrs_log` | 0..100000 | every N frames: `[vrs] mode=1 tiles=14400 1x1=58% ... coarse=42.0%` |
| `r__vrs_passes` | 0..255 | QA: bit n lets `VrsPass` n shade coarse |

- `r__caps`: `vrs_tier` (2 or 0), `vrs_tile` (the tile at tier 2, else 0), `vrs` (`da_vrs_supported()`).
- Video tab: no row - the preset owns it.
- Log at renderer start: `* [vrs] tier 2, tile 16, additional rates 1: mode 1 (preset 1, override -1)`
  or `* [vrs] off: tier 0 | tile size | MSAA | no scene depth | shaders missing | target creation
  failed`; `* [vrs] mode M (preset P, override O, force F)` on every change.
- `r__gpu_log`: `vrs=` is the rate pass plus the luma pass.

## 8. Fallback

| Condition | Behaviour |
|---|---|
| no `VK_KHR_fragment_shading_rate`, no attachment rates, `-vk_no_vrs` | off (`tier 0`), one log line, no targets |
| a tile other than 8, 16, 32 | off (`tile size`) |
| no large rates | the rate pass clamps to 2x2 |
| MSAA | off for the session |
| shader files missing, target creation failure | off, one log line |
| no history (first frame, reset, the mode switched on, recreated targets) | no image this frame: 1x1 |
| the render size differs from the targets' | the frame shades 1x1 until the targets are recreated |
| the image over a target of another size | absent from that rendering: 1x1 |
| no non-trivial combiner ops | the image replaces the cap |
| pause menu post-process, main menu, no level | no rate pass, nothing applied |

## 9. Test plan

### 9.3 Quality (stand, lossless shots)

Scenario `tools/qa/water/vrs_check.lua`: per step it sets its console values, lets the frame settle,
takes one lossless shot (`r__screenshot_every 1` with `-ss_tga`) and measures with `r__gpu_log` and
`r__vrs_log`, printing `[qa] vrs step <name> mode= force= ... FPS <f>`. Step sets (`qa_vrs_set`):
`quality` (ref0, ref1, cons, aggr, force2, four turn steps at 30 deg/s, dbg, back), `upscale`, `robust`,
`preset`. `qa_tga = true` is the parity mode (game time and the weather clock pinned, wind frozen);
`qa_hide_hud = true` hides the weapon except in the overlay step. Runs:
`tools/qa/stand/Invoke-Stand.ps1 -Tga -ExtraArgs '-always_active -ss_tga'`, Extreme, TAA.

| Save | Why |
|---|---|
| `qa_pedro` | walls and ground |
| `foliage` | worst case: grass, silhouettes everywhere |
| `trees` | canopy against the sky (edge rule, sky tiles) |
| `fogqa` | forward water, fog |
| `rainhouse` (`-Weather af3_dark_rain`) | rain, puddle reflections, interior lamps |

`tools/qa/Compare-Frames.py` masks pixels that moved between `ref0` and `ref1` (the noise floor), then
reports PSNR, the 99.9th percentile error, the worst 16x16 tile mean error and a 2x2 blockiness index
(gradient energy on even pixel borders over odd ones, relative to `ref1`), and writes a heat map. Pass
criteria against `ref1` (static steps) or `turn0b` (turn steps), on the static mask:

| Metric | conservative | aggressive |
|---|---|---|
| PSNR | >= 40 dB | >= 34 dB |
| p99.9 abs error | <= 12/255 | <= 24/255 |
| worst 16x16 tile mean error | <= 4/255 | <= 8/255 |
| blockiness increase | <= 5 % | <= 15 % |
| HUD pixels | untinted in the overlay | untinted |
| coarse tiles (`[vrs]` log) | qa_pedro >= 25 %, foliage >= 8 % | qa_pedro >= 45 %, foliage >= 15 % |

The worst tiles on foliage sit on the sun's glare and flare, which change between two shots with VRS
off as well; judge them against `back`. Calibration: sweep `r__vrs_threshold` (and `r__vrs_edge` for
the coarse rows) and keep the largest value that meets every quality row; a pass that cannot meet them
leaves the pass set rather than the rows being loosened. Visual checks on the `dbg` shot: no coarse
tile on the weapon, on skylines or on shorelines.

## 11. Risks

- **Representative pixel**: a coarse invocation shades the block with the G-buffer of one of its
  pixels; across a silhouette that is another surface (a halo). Mitigated by the current-frame depth
  rule; checked on `trees` and `foliage`.
- **Rate oscillation** (coarse shading changes the contrast it is measured from): the rate-aware
  correction and the 20 % hysteresis.
- **Stale contrast after disocclusion**: invalid reprojection -> 1x1; one frame of lag elsewhere.
- **Upscalers magnify blocks**: the threshold scales with render / display, aggressive is demoted.
- **State leaking** into shadow maps or the UI: the scopes reset on exit, the stage guard resets, and
  the layer leaves the image out of any rendering of another size.
- **Other vendors** (tile 8 or 32, no large rates, no non-trivial combiners): driven by the caps; the
  start line names what the device reported.
- **Derivatives**: `ddx`/`ddy` span coarse quads, so mip selection in coarse passes is one level
  blurrier (particles, water normals, light cookies) - part of the quality budget.

## 13. Decisions behind the rules

### 13.3 Calibration

The rules of 3.2 and the pass set of 3.3 come from the threshold sweep of 9.3 on `qa_pedro` and
`foliage` (measured with these shaders on the DirectX 12 renderer, before 1.7.0):
- `s_mode` 0.06 (conservative) and 0.15 (aggressive) are the largest tested values that meet every row.
- **combine_1 and the GTAO integral are no VRS passes**: at 2x2 albedo and the GTAO integral are blocky
  at every threshold (aggressive blockiness +92 % with every pass, +29 % without combine_1, against the
  15 % row).
- **The sky follows its contrast**: a sky always at 4x4 failed `foliage` (the failure lay entirely in
  the top of the frame, cloud detail as steps).
- **No motion relief in either mode**: relaxing the threshold with motion coarsened the sky and the
  canopy edges while the view turned; coarse blocks stay fixed to the screen and TAA does not hide them.
- **Aggressive under any upscale runs as conservative**: aggressive at DLSS quality missed the
  worst-tile row.
- **The contrast under an upscaler comes from the upscaled frame**: measured on the upscaler's jittered
  input, almost no tile went coarse.

### 13.7 The sky and the cloud deck

The sky and cloud composite (`RenderSky()` + `phase_clouds_composite()`) was a VRS pass and is removed
in both modes: in the turn steps on `foliage` its blocks above the horizon raised the blockiness by
+24.5 % (conservative) and +32.9 % (aggressive) against the 5 % and 15 % rows, while it saved about
0.03 ms. With it removed every row is met. `SunshaftsBlur` stays.
