# Local lamps: instanced volumes and parallel shadow faces

The Vulkan renderer. The rows of section 4 marked DirectX were measured on the DirectX 11 and 12
renderers before 1.7.0 removed them.

## 1. What was there

- Every lamp was three draws, each with its own pipeline: two stencil passes over its volume mesh (back faces, then
  front faces, Carmack's reverse) and the lighting pass over the marked pixels. The `light_test` hall at night has
  101 shadowed point-lamp faces, a point and two spots: over 300 draws and as many pipeline changes, the cost a
  Vulkan driver charges most for.
- The shadow faces were culled on worker threads and drawn on the main thread one by one, into the immediate
  context: 5.5 ms of the DirectX 12 render thread there, a quarter of it.

## 2. Instanced volumes (`da_light_volumes.cpp`, shaders `r3\da_light_volume*`)

- A lamp is a 256-byte record in one buffer per frame (`r3\da_light_volumes.h`): the view-space position and falloff,
  the colour with the lamp's LOD, the cone or cube face, the shadow map and projector rows of its atlas rect, the
  volume's own transform (`light::xform_calc`). An atlas batch draws its records as at most six instanced draws: the
  sphere, the cone and the cube face's cap (the stock `du_*` meshes), each split by the near plane.
- A volume the eye sees from outside draws its front faces with the scene's depth test: what stands before it fails,
  and the coarse depth culling keeps working. One the near plane cuts (a sphere about the lamp holding its mesh,
  with a margin) draws its back faces with the test inverted: what lies behind it fails, the sky too. The other side
  is the shader's reach test, and the spot's cone and the point lamp's face are tested exactly there, which the
  tessellated meshes only approximate. No stencil masks.
- One pixel shader for every kind of lamp, as `accum_base.ps` shaded them: the light model with the GGX lobe and the
  falloff, the 9-tap shadow, the projector (11 textures a batch, t18..t28), the contact shadow, the first-person
  position. 14 registers against the stock's 10; the light pass costs the GPU what the stock one did.
- With the ray traced shadows on (quality Medium and up) the nearest lamps leave the atlas: their
  visibility comes from the traced masks at t29..t31 (`DA_LV_SHADOW_RT`, the record's third word the slot;
  `render-features/raytracing.md` 3.12), and their faces light after the batches.
- The shader reads the G-buffer in two parts (`common_functions.h`: `gbuffer_load_geometry` - the position
  target's position, normal and material - before the reach test, `gbuffer_load_surface` - the albedo and gloss -
  after it) and returns before the shadow filter where the light model lights nothing (a surface turned from the
  lamp), and before the contact shadow's march and the projector's read where the shadow is zero.
- The unshadowed lamps light with the last batch; a shadowed face whose map had no casters lights nothing, as before.
- After the volumes of a batch the road signs of the view are drawn over their own pixels with the lamps of the batch
  whose light they return to the viewer (`da_retro_draw_sheets`; SPECULAR.md, section 6), with the same records, maps and
  masks bound. A view without such a sign or such a lamp has no draw of them. The timer is `retro_sheets`.
- The hands and the weapon take a lamp's shadow as the world where they are does (1.7.0, Vulkan): the shadow map at
  their position rebuilt in the world, or the traced rays left from there. They were lit unshadowed by the map's lamps,
  and a lamp behind a wall made the weapon shine in a dark cellar.
  `lmodel.h`'s light model reads its one-mip LUT without gradients so the shader can call it after its early outs.

## 3. Shadow faces in parallel (`r2_R_lights.cpp`)

- The casters draw with the slope-scaled bias (`r__smap_slope_bias`) clamped at 0.0005 of depth (1.6.2,
  `bias_most` of `engine_lamp_shadows`): unclamped, a wall a lamp saw edge-on (a flashlight lying beside it) went
  back a metre and more in the map, and the ground behind took the light through the wall.
- A lamp the actor carries (never-demote) takes his shadow model's body but not its weapon and gear
  (`CActor::update_shadow_caster`): those sit centimetres off the lamp. 1.6.1 kept the whole model out of them and the
  player lost his shadow on the walls around.

- The frame's faces are culled and recorded up front on worker threads, every worker's share of each atlas batch
  closed into a command list of its own (`FinishCommandList`); the main thread runs the lists in batch order between
  the atlas clears and the batches' lighting - the sun cascades' way. A list takes four faces at least: each costs its
  execution (measured on DirectX 11). The translucent casters (`-tsh`) lock the shared
  vertex stream: with them the faces go one by one.
- **A face collects all its casters in one build** (`build_subspace()`), whichever thread does it. Statics gathered in a task
  and dynamics in the flush gave a face, once several lamps were queued, a wrong set of casters now and then: shadows blinked
  for seconds at rest and danced over the rooms while the player walked.
- A shadow caster has no occlusion test: a query cannot be issued in a deferred list, and the lamp shadow cache keeps the
  faces' statics instead. The cache's copy quad has vertices of its own: the shared dynamic stream cannot be locked from a
  worker.

## 4. Measured

`light_test` at night, RTX 3070 Laptop, 2560x1440, interleaved runs, `r__framegen st_fg_off`:

| Renderer | FPS before | after | GPU lights before | after |
|---|---|---|---|---|
| DirectX 11 | 47.6 | 55.8-60.0 | 2.25 ms | 2.38-2.47 ms |
| DirectX 12 | 40.7-42.0 | 47.4-52.0 | 2.13 ms | 2.30-2.44 ms |
| Vulkan | 39.4 | 44.8-51.7 | 1.98 ms | 2.29-2.44 ms |

The spread is the laptop's heat between runs. The frame is the stock one (0.4-0.9/255 apart, the NPCs moving; the
torch's pool 0.8/255). The game thread's light phase went 6.3 to about 3 ms (DirectX 12). The GPU's shadow maps take 0.1-0.2 ms more than before: the casters the occlusion tests used to
skip on the faces the cache does not hold, and the lists' boundaries.

## 5. Tried and dropped: tiled lighting

The lamps culled by a compute pass into 16-pixel tiles and every tile shaded with its lamps in one draw per atlas
batch. The frame matched and the driver calls went, but its pixel pass held 26 registers against the stock's 10 and
nine batches walked every tile: 0.6 ms more GPU than the stock lights.

## 6. Mods and what went

The stock accumulation shaders (`accum_spot_*`, `accum_omni_*`, `accum_base.ps`) light nothing on these renderers:
`da_light_volume.ps` shades every lamp. A lamp's projector texture (`spot_texture`) still applies, but for the two
stock torch cookies (section 7). A lamp has no blender and no shader of its own, the volumes read no translucency - the
translucent casters write their depth like the rest -, and the records light the air as well (`VOLUMETRIC_LIGHT.md`,
section 4). The torch's warmup takes its projector texture.

## 7. The beam of a torch (1.7.0, `r3\da_torch_beam.h`)

The stock torches shone through a cookie of 256 texels, which a cone of 50 to 90 degrees stretches over half the
screen: texels, bands and a ragged rim at 1440p. Their beam is computed in the shader now, from the angle to its axis.

- **Shape.** With `q` the squared tangent of the angle over that of the half cone (0 on the axis, 1 at the cone's edge):
  a hot spot `1 / (1 + k q^2)`, the spill of the reflector round it, rings of 0.017 (4 to 9 % of the spill: a trace on a
  flat wall), and a smooth edge over the outer part of the cone. The narrow shape (`internal\internal_light_torch_r2`,
  the torch's own) and the wide one (`internal\torch1`, the hand lamps of `xr_actor.script`) carry the light of the
  cookies they replace: the middle 0.94 and 0.97 of the light's colour, the mean over the projected frame 0.19 and 0.35
  against the cookies' 0.19 and 0.33 to 0.41. The colour, the range, the cone and the falloff stay the lamp's own.
- **Which lamps.** `light::set_texture` decides by the texture's name and by its file (size and checksum): only the two
  stock files are computed. A mod's own `spot_texture`, or its file in the place of a stock one, is projected as before.
  The torches of other characters use the same cookies and get the same beam.
- **Where.** The light volumes (`DA_LV_BEAM`, `DA_LV_BEAM_WIDE`: surfaces, wet ground, snow, the weapon in the hands),
  the lamps and the torch in the air (`VOLUMETRIC_LIGHT.md`, sections 3 and 4), the lit
  particles, the rain and the snowflakes (`LIT_PARTICLES.md`), the water, and the lamps at the hits of the traced rays
  (`da_grid_light_at`, section 8). The particles and the rays took a cone without the cookie's pattern: a bounce or a
  raindrop at the edge of the beam was as bright as one in its middle.
- **Cost.** 25 arithmetic instructions, 27 with the choice of the shape, no fetch and no shader variant, in place of
  the texture's transform, an 11-way switch and a filtered read with gradients.

A leaf or a blade lets a lamp's light through as it does the sun's (`plight_local`, `da_foliage_transmission`); one lit
from behind takes its shadow on the lamp's side, or it would shadow the light it lets through.

## 8. The world light grid (1.7.0, `da_light_grid.cpp`, `r3\da_light_grid.h`, `r3\da_light_grid.cs`)

The light volumes light the G-buffer. What lies in the world and is no pixel of it - a puff of smoke, a raindrop, the
glass, the water, the point a traced ray met - finds its lamps by its place in the world.

- **The lamps.** Once a frame, before the lamps are lit, every active lamp whose sphere comes within 128 m of the camera
  is taken from the spatial database, on the screen or not, a point lamp once for its faces. They are sorted by the light
  they give the camera's surroundings (brightness x range^2 / the distance to the sphere squared), and the 256 strongest
  go into the records (`DaGridLight`, 64 bytes, world space, the light volumes' 0.95 of the range and the lamp's LOD). A
  cap therefore drops the weakest. The lights of effects (`EFFECTS.md`, "What is drawn"; `Render/EffectLights.cpp`) are
  point lamps without a shadow among them, here and among the volumes of section 2.
- **The cells.** Two nested levels round the camera of 32 x 16 x 32 cells, of 2 m (32 m out) and of 8 m (128 m out),
  standing on their own lattice so that a lamp at rest keeps its cells while the camera walks. A cell is a mask of 256
  bits, 1 MB for both levels. One dispatch tests every lamp's sphere against every cell's box and a spot's cone against
  the sphere about the box; the test may take a cell the lamp does not light and never misses one it does
  (`src/tests/image_tests.cpp`: the same test on the processor, `da_light_grid_math.h`).
- **Reading it.** `da_grid_cell` gives the cell of a point, `da_light_walk` / `da_light_next` its lamps, the strongest
  first, `da_grid_light_at` the share of a lamp's light there: the one attenuation, beam and cone of all of them. A
  material's script binds `s_da_lights` to `$user$da_lights` and `s_da_light_grid` to `$user$da_light_grid`; a script
  without them takes no lamps.
- **Who reads it.** The lit particles, the rain, the splashes and the glass (`LIT_PARTICLES.md`), and the water (its
  body, its film and foam, and the lamps' glint by the sun's lobe): they have no shadow of a lamp, so they take only
  the lamps the camera sees light by (`DA_LIGHT_SEEN`) - a lamp of a closed room stays there. The hits of the global
  illumination, of the glossy and of the water's reflections (`render-features/raytracing.md` 3.15) take every lamp and
  trace its shadow. The eyes of animals (SPECULAR.md, section 6) take every lamp too, on the processor
  (`da_light_grid_records`), with a ray through the level to each whose light returns. The froxels of the
  air where the shadows are rays (`VOLUMETRIC_LIGHT.md`, section 4) take the lamps
  the camera sees light by, a shadow ray to one of them a froxel.
- **In the air.** A record holds the lamp's gain in the air, its reach there and the reach of its fixture
  (`DaGridLight.info`), and whether it is another lamp than the frame before (`DA_LIGHT_CHANGED`).

## 9. Lamps out of sight (1.7.0, `Render/LampVisibility.cpp`, `Render/LampSight.h`, `r3\da_lamp_seen.cs`)

A lamp behind a wall costs its shadow maps, its volume and its place in the shadow budget. The frames' own depth tells
which lamps show, and a lamp that does not is out of the frame before any of it is spent.

- **What is asked.** Every lamp of the main view, a point lamp's shadowed faces one by one, whose volume lies on the
  screen whole: the lamp's sphere and, for a spot or a face, the pyramid of its cone, both grown by a quarter of a metre
  (`lamp_outline`: the rectangle of the screen between their exact tangents, the depth the volume begins at). A volume
  that crosses an edge of the screen or the near plane is not asked about: the lamp shows.
- **The test** is one dispatch once the opaque depth is complete, a lamp a thread. The rectangle is walked down the depth
  pyramid (`da_hzb.h`): a texel whose farthest pixel lies before the place where the volume begins hides its part of the
  lamp, any other is looked into, down to the pixels. One pixel of the world behind that place and the lamp shows. The
  sky counts only for a lamp that lights the air (`da_air_lamp`): a lamp with nothing but the sky behind it lights
  nothing else.
- **The answers** come back in a small buffer when the card is done with the frame, one to three frames later; nothing
  waits for them. With four frames under way nothing is asked.
- **The verdict.** Three misses in a row hide a lamp: one is a sliver of its volume in a doorway. An answer holds for
  five frames, while the eye and the volume stay within a tenth of a metre of where they were; the direction of the view
  does not matter, because what hides a volume hides it from the same place wherever the player looks. One sight of the
  lamp and it is back.
- **The order of a frame.** The hidden lamps leave the package first, so the shadow budget (`r__light_shadow_budget`)
  goes to lamps that show; what is left is lit in one pass over one set of atlases.
- `r2_exp_donttest_shad` keeps the shadowed lamps out of the test. Without a pyramid (its texture failed) every lamp
  shows.
- The statistics overlay (`rs_stats`) counts the lamps tested and hidden; the test's time is the `occlusion` GPU timer.
