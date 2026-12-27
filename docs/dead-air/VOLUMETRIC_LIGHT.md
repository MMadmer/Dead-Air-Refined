# Light in the air

The light in the air - the sun's, the player's torch's, every other lamp's - is a froxel volume, after DOOM Eternal's light scattering (from the static breakdown of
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
  is RGBA16F. The lamps' light has a volume of its own (section 4). The lit particles read the sun term of the current one (`LIT_PARTICLES.md`), which keeps the injection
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
  - where a local source of wind - a blast, an anomaly, a rotor - moves the air (`da_wind_air.h`, `MODDING.md` "Wind"),
    the wisps go with it: the noise is read where the air was up to 2.5 s ago, followed back in four steps, by two
    walks half a turn apart, each unseen as it starts over. A flow is seen only where a walk is longer than a wisp, so
    air of 3 m/s and more breaks them up into ones a fifth as large. The mean density and its spread stay. Where
    nothing moves the air the picture is the same to the bit. `tools/qa/render/stirred_air.py` holds all of it;
  - the sun it sees: the finest cascade that holds the point (one hardware PCF tap; the temporal filter averages the
    jitter), times the cloud deck's shadow (`da_cloud_transmittance`, the field the ground's cloud shadow reads);
  - the previous frame's value of the cell's centre, reprojected and blended in at 0.9 while it was on screen and in
    the grid (DOOM keeps 0.95; a swaying crown's shadow must not trail). A missed frame or a history reset starts over.
  Air injected without the cascades (section 4) is no history of the sun's shadows.
- **Integration** (after the lamps' passes) front to back along every column, each slice's in-scatter integrated against its own extinction
  (Hillaire 2015): what has reached the eye up to the far edge of each slice, and the transmittance. The light is the
  sun's hue, isotropic on purpose (the shafts must not crowd the sun - see the history of the stock shader), at four
  times the weather's shaft strength (`sun_shafts_intensity` + `r2_sun_shafts_value`, times the cloud cover's sun
  visibility).
- **Smoke** (the volumes of effects, `EFFECTS.md`) takes part in the integration alone. The sun's light in a slice is
  dimmed by the smoke before it (`da_smoke_shadow.h`), so a column of smoke throws its shadow through the shafts; the
  injected sun term stays without it, because the volumes light themselves by that term and through their own cells. What
  the slices behind the smoke send to the eye - the sun's, the torch's, the lamps' - is dimmed by the smoke's density in the
  view (`$user$da_smoke_air`, R16F). The smoke adds no light here: its own march has it. The march lies over the scene
  and the glow is added after it, so neither dims the other twice. The transmittance the integral keeps is the air's. The
  grid is made while the air has shown light in the frame before.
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

## 4. The lamps

Every local lamp but the player's torch lights the same air: the lamps authored volumetric, whatever the weather, and in a
fog or a rain every lamp whose light walls stop - the hand lamps of the characters, a lamp over a door. On with the option of the
volumetric lights (`r2_volumetric_lights`) from the lighting quality where they always were; the injection then runs for
them with `r2_sun_shafts` off and without a sun too, on the Low tier's grid.

- **How much** (`da_air_lamp`): a lamp has a gain, the share of its light a metre of view depth scatters toward the eye.
  - A volumetric lamp's is `99/80 x 0.754 x volumetric_intensity / R`, R the radius of the sphere about its cone: what the
    stock renderer's hundred slices across that sphere added a metre, a fortieth of the light each times the mean of their
    noise. The intensities of the levels and the configs were made against those slices. `volumetric_distance` shortens its
    reach in the air; `volumetric_quality`, their number, has nothing left to set.
  - A lamp with a shadow map, or any lamp where the shadows are rays, adds the weather's haze, the torch's own (section 3),
    times the air's extinction. Another one lights no haze: it would stand in the rooms behind its walls.
  - Both are for the mean air. The wisps, the height and the fog of the distance act on them in the integration.
- **Their volume** (`$user$da_froxel_lamps`, RGBA16F): the lamps' light alone, 16 render pixels a froxel on Low and 12 on
  Medium and High, the slices of the tier. The frame's lamps are added to the last frame's volume, reprojected and kept at
  0.9; in the reach of a lamp that moved more than a centimetre, turned more than half a degree or changed its brightness
  by more than 15 % at 0.5 (`DA_LIGHT_CHANGED` of the world light grid), so a carried lamp drags no ghost of its beam.
- **The sample** (`da_air_lamp.h`): a lamp lights a stretch of a froxel's ray - its reach, its cone -, and is sampled at a
  random place of that stretch, weighed by the stretch's share of the slice. A thin beam is met every frame with its true
  energy. At the sample: the falloff of the lit surfaces, the lamp's projector or torch beam, its shadow map (one hardware
  tap).
- **Where the shadows are maps** (`da_froxel_lamps.cs`): a dispatch after every batch of the lamps' shadow atlas, while its
  maps are in the atlas, over the light volumes' own records (`LIGHT_VOLUMES.md`), limited to the box of the volume the
  batch's lamps reach. A group of 4 x 4 x 4 froxels first takes the records that touch it: a spot by its cone, a shadowed
  point lamp, which is a record for each cube face with a map, by the quarter of space of that face. A record is a bit of
  the group's list, so none is left out where many lamps meet, and their light is summed in the same order every frame.
- **Where the shadows are rays** (`rt/rt_air_lamps.hlsl`, `render-features/raytracing.md` 3.18): one dispatch over the
  whole volume, the lamps of a froxel from the world light grid, one of them drawn by its share of the light there and one
  shadow ray to it; every other froxel in turn, its history kept at 0.81 for the two frames.
- **Check**: `python tools\qa\render\lamp_air.py` holds the stretch to a sum over fine steps (within 0.0004 of the slice)
  and the gain to the slices' light (0.997 of it over 3000 rays through spots of many shapes); it also holds a group's
  test of a cube face to the froxels that fall in that face.

The volume ends at 200 m, and what it adds stays the same past them. The haze that hides the distance and has the colour of the
sky is not in it: it is a volume of its own that begins at the eye and goes to the end of the weather's fog (`WEATHER.md`,
"The haze"), so nothing changes where this one ends.

Limits: the volume ends at 200 m, the traced lamps at the world light grid's 128 m; the traced pass gives every projector
the round picture of the stock spot (`lights\lights_spot01`); the plants, which are no part of the rays' scene, cast no
shadow into the traced air.

## 5. Cost

Measured on the same stand: the `sun` slot of `r__gpu_log` with the volume on against off (it records inside the
sun's accumulation, on the cascades' lists):

| | Stock shafts (High) | Froxels (High, 186x105x96) |
|---|---|---|
| DirectX 12 | +1.0 ms | +0.35 ms |
| DirectX 11 | - | +0.15 ms |
| Vulkan | - | +0.4 ms |
| The torch alone, a night's rain, DirectX 12 | - | +0.35 ms |

The lamps' passes, the integration and the apply are in the `light_vol` slot; with the lamps
of Jupiter's plant at 01:00 it is 0.81 ms (Vulkan, High, 2560x1440, an RTX 3070 Laptop), on Cordon by day 0.28 ms.

## 6. Knobs

- `r2_sun_shafts` off / low / medium / high: the tier (the presets set it: off on Minimum and Low).
- `r__froxel_strength` (default 1): a look constant over the level above, re-applied by the preset sync.
- `r__froxel_torch` (default 1, 0 none): the same over the haze in the light of the torch and of every other lamp.
- `r2_volumetric_lights`: the lamps in the air (section 4).
- The weather's `sun_shafts_intensity` per hour stays the authored strength.

## 7. Not yet

Water, glass and particles take the glow at the depth of the opaque surface behind them, as they took the shafts
before.
