# Volumetric sunlight

The sun's light in the air is a froxel volume, after DOOM Eternal's light scattering (from the static breakdown of
its `computelightscattering` and `computelightscatteringintegral` programs). Compute shaders on 3D textures;
the DirectX rows below were measured before 1.7.0 removed those renderers. Passes in
`src/Layers/Vulkan/Deferred/r4_rendertarget_phase_froxels.cpp`,
shaders `da_froxel*.cs/.ps/.h` in the compatibility overlay.

## 1. What it replaced

The stock shafts (`accum_volumetric_sun.ps`) marched every render pixel's ray with 20, 40 or 80 shadow taps of the far
cascade alone, at full resolution, with no temporal filter. Every ray read the same strength whatever its length, so a
wall at arm's length was as hazy as the horizon: at noon they lifted the whole frame by about 8 of 255. They cost
1.0 ms at High (RTX 3070 Laptop, 1440p, DLSS Balanced, DirectX 12). The pass, its shaders, its blenders and the far
cascade's forced chain reset (it made the far map start at the camera, so the shafts could read it near the eye)
are gone; the far cascade now covers only what lies past the middle one, at a better resolution.

## 2. The volume

- **Grid** over the view frustum, set by the `r2_sun_shafts` tier the presets already carry: Low (Default) 16 render
  pixels a froxel and 64 slices, Medium (High) 12 and 64, High (Extreme) 8 and 96. Slices are spread quadratically
  in view depth from 0.1 m to 200 m (DOOM's 100 m is an arena's scale). The injection writes an RG16F volume (the
  air's density and the sun it sees), kept as the next frame's history: the renderer swaps the two volumes, the next injection writes the
  other one and reads this one; the integral
  is RGBA16F. The lit particles read the sun term of the current one (`LIT_PARTICLES.md`), which keeps the injection
  running without the glow while they are about.
- **Injection**, once a frame after the sun has accumulated every cascade (in the far cascade's accumulation, while
  the three slices of the shadow map array are still the sun's):
  - the cell's point, jittered in depth only inside its slice (DOOM: a 16-phase bit-reversed sequence plus a
    blue-noise offset per column);
  - the air's density: an e-fold of light every 40 m at the eyes of a person on the ground (1.7 m), thinning by e every
    60 m above that and thickening below, whatever height the camera is at: a tower's top stands in thinner air. The
    ground is its mean height within 32 m of the camera (`da_snow_ground_mean`, from the level's 1 m field, so a crate
    or a house under the camera does not count); underground, where there is no such field, the density is the same at
    every height. Wisps 14 m across (two octaves of value noise on the integer lattice hash, `da_lattice.h`) move the
    density by up to 60 % and drift with the wind at 60 % of its speed;
  - the sun it sees: the finest cascade that holds the point (one hardware PCF tap; the temporal filter averages the
    jitter), times the cloud deck's shadow (`da_cloud_transmittance`, the field the ground's cloud shadow reads);
  - the previous frame's value of the cell's centre, reprojected and blended in at 0.9 while it was on screen and in
    the grid (DOOM keeps 0.95; a swaying crown's shadow must not trail). A missed frame or a history reset starts over.
- **Integration** front to back along every column, each slice's in-scatter integrated against its own extinction
  (Hillaire 2015): what has reached the eye up to the far edge of each slice, and the transmittance. The light is the
  sun's hue, isotropic on purpose (the shafts must not crowd the sun - see the history of the stock shader), at four
  times the weather's shaft strength (`sun_shafts_intensity` + `r2_sun_shafts_value`, times the cloud cover's sun
  visibility).
- **Apply**: every pixel reads the integral at its depth (the sky at the far plane) into the volumetric light target,
  which `combine_volumetric` adds to the scene through the tone map, as it did the shafts. The light levels off at
  four times the strength by some 80 m of lit air: near things stay clear, the distance gets the sunlit haze, and the
  shadow of a crown or a house lies in the air as a darker column. At noon it keeps the frame's brightness of the
  stock shafts (7.1 against 8.1 of 255), spread by depth instead of flat.

## 3. The torch

The player's torch lights the same air, after DOOM Eternal's injection of its lights into the froxels:

- **Which light:** the actor's own torch, the spot never demoted from its shadow (`CTorch::UpdateCL`), taken on the
  main thread before the sun's task records the cascades. From the eye its beam needs no shadow: what hides the beam
  lies behind the hider on screen too (in the third person its shadows in the air are missing).
- **The light:** the torch's colour with the lamps' quadratic fall-off over its range and the beam it lights surfaces
  with (`da_torch_beam.h`; `LIGHT_VOLUMES.md`, section 7). A torch with a mod's own cookie takes a plain cone, faded in
  from the edge most of the way to the axis and squared - a hot centre, no rim. It is evaluated at every slice's centre in
  the integration (nothing is stored for it).
- **How much:** the volume's air holds the day's haze, which would show a beam even in clear air. The beam's
  in-scatter is 15 m over the weather's fog distance plus 12 % of its rain, at most 30 %: 1.5 % in clear air (not
  drawn under 3 %), 15 % in a 100 m fog, 12 % more in a full rain - a soft glow round what the torch lights,
  never a wall.
- **Without a sun** (a moonless night: the sun's pass does not run) the volume is injected after the sun's slot
  without cascades, for the torch alone; the weather's glow needs the cascades.

## 4. Cost

Measured on the same stand: the `sun` slot of `r__gpu_log` with the volume on against off (it records inside the
sun's accumulation, on the cascades' lists):

| | Stock shafts (High) | Froxels (High, 186x105x96) |
|---|---|---|
| DirectX 12 | +1.0 ms | +0.35 ms |
| DirectX 11 | - | +0.15 ms |
| Vulkan | - | +0.4 ms |
| The torch alone, a night's rain, DirectX 12 | - | +0.35 ms |

## 5. Knobs

- `r2_sun_shafts` off / low / medium / high: the tier (the presets set it: off on Minimum and Low).
- `r__froxel_strength` (default 1): a look constant over the level above, re-applied by the preset sync.
- `r__froxel_torch` (default 1, 0 none): the same over the torch's beam.
- The weather's `sun_shafts_intensity` per hour stays the authored strength.

## 6. Not yet

The other local lights (the NPCs' torches, the lamps authored volumetric) keep the stock slice renderer or none
(`accum_volumetric`), additive into the same target; water, glass and particles take the glow at the depth of the
opaque surface behind them, as they took the shafts before.
