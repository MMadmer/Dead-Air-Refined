# Screen-space reflections

Glossy opaque surfaces (wet roads and ground, car bodies, polished floors) mirror what the screen shows of the
world, after DOOM Eternal's `computessrtrace` and its temporal upscale, wherever the ray traced glossy reflections
(`render-features/raytracing.md` 3.9) do not run: with ray traced reflections off or on a GPU without ray tracing.
Shaders `da_ssr.h`, `da_ssr_trace.ps`, `da_ssr_temporal.ps` and `combine_1.ps` in the compatibility overlay; engine
`src/Layers/Vulkan/Deferred/r4_rendertarget_phase_ssr.cpp`. The DirectX columns below were measured before 1.7.0
removed those renderers.

## 1. What was there

Without ray tracing a glossy surface reflected only the sky's cube: a wet road under a bus showed the overcast where
the bus should be, and the water and puddle passes were the only ones that marched the screen.

## 2. The passes

Before `combine_1`, after the ambient occlusion:

- **Trace**, half resolution: one pixel of each 2x2 block a frame, the four in turn (DOOM's per-frame sub-pixel
  offset). Glossy pixels (gloss from 0.03, the full weight at 0.12; not foliage, snow or the hands) march their
  mirror ray, spread by roughness and jittered every frame, against this frame's depth (section 3), up to 250 m: Low
  40 looks a ray at most, High 64.
- **The colour of a hit** is what the previous frame showed there: `combine_1` writes its linear colour (before the
  tone map, after the fog) into a third target, and the trace reprojects the hit into it. So the reflection of the
  opaque world lands in the specular term at the scene's own brightness, as DOOM reprojects its last frame.
- **Temporal**, full resolution: the 3x3 blocks of this frame's trace around a pixel, weighted by distance, depth
  and normal; their mean and spread clip the history, which follows the reflected point (the mirror image of a plane
  moves with the hit's parallax). The same filter as the traced reflections' `rt_gloss_temporal.hlsl`.
- **Combine**: the result, premultiplied by its confidence, takes the cube's place in the sky specular term, as the
  traced one does, at the environment BRDF's weight without the sky the point sees (`hmodel_parts`' spec_e): under a
  roof the cube dims, the ceiling a ray finds does not. Where a ray finds nothing on screen the cube stays.
- **Not on a frame after a cut**, which would reflect the view before it.

The thresholds and the roughness spread are the traced reflections', so the two look alike: in a rain on the bus by
the road the screen-space frame against the traced one differs by 0.5 to 0.6 of 255.

## 3. The march

`da_march.h` walks a ray over the frame's depth, for the screen-space reflections and for the traced ones alike (what the
frame shows in a mirror ray's way answers before the traced hit, `render-features/raytracing.md` 3.7 and 3.9), after
FidelityFX SSSR:

- **The pyramid** (`da_hzb_range`, `da_hzb.cpp`; `da_hzb_range.cs`): the nearest and the farthest depth of cells of 2 to
  128 pixels, seven levels side by side in one RG32F texture, made in one dispatch by the first of the frame's passes that
  asks. The first-person hands are neither: nothing they cover is known, and no ray stops at them. Levels are whole cells
  of the last one, so a reader works out where each stands from the frame's size.
- **The walk**: 1 / z, and with it the depth itself, is linear along a ray on the screen. A cell whose nearest depth the ray
  stays before, or whose farthest depth it is behind by more than a surface's thickness (0.05 m + 1 % of its distance), is
  left at its border and the walk goes a level up; any other is entered a level lower, down to the pixel, whose depth is
  compared where the ray passes nearest to its centre. No step is a guess, so a post, a wire or a blade in the way is met
  wherever it stands, and a hit does not shimmer with a stride's jitter.
- **A surface seen at a low angle** drops by more than a thickness from one pixel to the next: the ray that stood before
  one pixel and is behind its neighbour has met it where the plane of the neighbour passes through the first pixel's depth.
- **The budget** is looks into the pyramid and the depth: 40 and 64 here, the glossy rays' 48, the water's 48 to 96 by tier.
  A ray it does not suffice for has met nothing.

Checked outside the game on a made scene with known hits (a floor, 27 boxes, 50 poles, 3000 grass stalks; mirror rays of
a quarter of the pixels): the walk without a budget finds what a test of every pixel on the way finds (right hits, 1280x720:
85.5 % against 85.3 %; 2560x1440: 88.1 % against 87.9 %) with 36 and 46 looks a ray on average instead of 381 and 637. The
share of right hits by budget, beside uniform steps with a bisection at the crossing:

| 1280x720, 3000 stalks | 40 | 48 | 64 | 80 | 96 | steps: 12 | 20 | 32 | 48 |
|---|---|---|---|---|---|---|---|---|---|
| right hits | 0.686 | 0.739 | 0.796 | 0.821 | 0.834 | 0.567 | 0.667 | 0.733 | 0.767 |
| reads a ray | 26.6 | 28.6 | 31.2 | 32.8 | 33.8 | 12.6 | 19.6 | 29.6 | 42.1 |

## 4. Cost

The figures are of uniform steps, 20 a ray; the walk's GPU time has not been taken (`ssr`, and `hzb_build` inside it).

RTX 3070 Laptop, 1440p, DLSS Balanced (render 1484x834), a steady rain, High:

| | DirectX 12 | DirectX 11 | Vulkan |
|---|---|---|---|
| The `ssr` GPU slot | 0.34 ms | 0.33 ms | 0.40 ms |
| Frame, against off | -0.67 of 255: the wet ground stops mirroring the sky where the world stands | -0.60 | -0.74 |

Dry ground (gloss under 0.03) leaves both passes at their first test. Targets: the linear colour, the history pair
and the result at the render size (RGBA16F), the trace and its hit distance at half; made on first use, so a preset
without the reflections spends no memory.

## 5. Knobs

`r__ssr`, set by the presets: 0 off (Minimum, Low, Default), 1 Low (High), 2 High (Extreme). Ray traced reflections
take over while they run (`r__rt_reflections` with the Medium or High tier).
