# The output transform

The frame is linear light from the G-buffer to its last filter, and one transform at the end makes a picture of it. This
document is the contract of that space: what a pass or a shader has to write, where the curves are, and how content made
for a display's colours goes on working.

## 1. The scene's space

`$user$generic0`, its pair `$user$generic` and the grab `$user$ssr` (`CRenderTarget::kSceneFormat`, RGBA16F) hold
**linear light times the frame's exposure**, Rec. 709 primaries. A value of 1 is a white surface at the
exposure's middle; `DA_SCENE_PEAK` (64) is the most anything writes.

- `da_scene_light(c, exposure)` (`common_functions.h`) is the exposure alone. `tonemap()`, which the shaders of the archive
  and of mods call, gives the same as `low`; its `high` was the original's second target, and the scene has none: what a
  shader writes there goes nowhere.
- The alpha is the **share of the sky** in the pixel until the forward passes: 1 where the frame is cleared, multiplied by
  what the fog of `combine_1` lets through. The grab keeps it. The exposure meter and the bloom weigh the sky by the
  colour a display shows of it (`da_scene_measured`, `da_tone.h`), everything else by its light: the sky's cube is a
  picture, and taken as a radiance it would darken the ground under it and glow four times as much.
- What has a radiance of its own multiplies it by the exposure (`s_tonemap`) and writes it.
- A colour that is a display's already - the sky's cube, a screen, a picture shown as it is - goes in through
  `da_scene_from_display(c)`, the exact way back through the grade and the tone curve: the transform makes the same
  colour of it again.
- A shader never writes a negative or an infinite value, and a pass that blends saturates its alpha: a float target
  holds what a normalised one would have clamped.
- A filter that mixes texels of very different brightness (the temporal history, the edges' blend, the sharpening) works
  on `da_scene_fold(c)` = `c / (1 + max(c))` and gives back `da_scene_unfold`. Thresholds meant for the eye (the edge
  detection, the shading rates, the reactive mask, the local exposure) look at the toned colour, `da_tone_channels`.

An upscaler reads the same target with its high dynamic range mode on and an exposure of 1.

## 2. The transform

`da_display.h`, called once a pixel by the last pass of the scene (`combine_2_naa.ps`, `combine_2_aa.ps`), after the motion
blur, the depth of field, the sharpening and the water's medium, which all mix light:

1. the tone curve, `da_tone`: Reinhard's with a white point (`r__tonemap_white`), partly on the luminance so that the hue
   holds (`r__tonemap_hue`), its brightest colours turning white (`r__tonemap_desat`);
2. the grade, `da_grade` (`r__grade_*`);
3. the local exposure (`r__local_exposure`) or the night vision's tube;
4. the light the lens scatters (`da_bloom_glow`), added before the film curve so that it rolls off with what it surrounds;
5. the film curve, `ACESFilm`, and the vibrance; with an HDR output the highlights above them (section 4);
6. the visor's drops, the dirt, the grain, the player's gamma, the dither.

The rays' hits (`rt/rt_material.hlsli`) and every forward pass stop before step 1: `da_tone.h` is the one copy of the
curve, and the only shaders that run it are this transform and those that go the way back.

## 3. Shaders made for a display's colours

The original game's pixel shaders and those of mods return the colour a display shows, and expect such colours where they
read the scene: the scene had its curves in every shader, and its target held them to 1. They go on working as they are.

What they write:

- A pixel shader of the game's own states `#pragma hlsl 2021` in its first line and writes the scene's light (section 1).
- **The file that defines `main` decides**, whichever file includes it. The original's `water_soft.ps` is a macro and
  `water.ps`: over a mod's `water.ps` it writes a display's colour, over the game's it writes light. The game's own
  `particle_hard.ps` states the line and still writes a display's colour when a mod replaces the `particle.ps` behind it.
- A pixel shader whose `main` stands in a file **without that line** is converted as it is compiled
  (`TakeIntoScene`, `Shader/gvk_shader_display.cpp`): its entry becomes a function, and a new entry hands the result to `da_scene_output`
  (`da_scene_output.h`). While the scene is being drawn (`scene_output::Stage`: from the sky to the volumetric light, and in
  the antialiasing and the sun shafts, which give the scene back) and the pass's first target is the scene's, the result is
  held to 1 and taken into the scene by `da_scene_from_display`. Everywhere else it passes unchanged: the interface, the shadows, the post process, and what a pass of the scene draws
  into a target of its own, such as the ray data of a volume of smoke. The answer follows the target
  (`CBackend::set_RT`), not the order in which a pass sets its shader and its target.
- One that calls the engine's `tonemap()` in its own text and defines no function of that name has light in its hands
  already: its result is held to the scene's range and nothing more (`da_scene_output_light`). The call is looked for in
  the file of the entry, not in what it includes.
- `main` returns one `float4`, or a structure that the same file defines. Of a structure the member of the first target
  (`SV_Target`, `SV_Target0`) is converted and the others pass unchanged: the original's `sky2.ps` hands its second target a
  copy of the colour that nothing keeps.
- A pass whose blend multiplies its target (`destcolor`, `invdestcolor`, `srccolor` as the destination's factor, ...) writes a
  share, not light: its result is held to 1 and nothing more.
- An entry that returns anything else - the structure of an include, such as the G-buffer's, a depth, a number -, or whose
  parameter list has a preprocessor directive in it, is not converted.

What they read:

- **The same line decides.** Where the file of `main` does not state it, the shader gets in the place of the scene the
  picture it expects, toned, graded and held to 1 but without the film curve, as the original's scene was. The renderer
  draws it (`CRenderTarget::show_scene`, `da_scene_shown.ps`) right before the pass that reads it, and only while a shader
  that wants it is there; a target of that kind bears the picture's name with `_shown` behind it.

  | Read as | The picture | By |
  |---|---|---|
  | `s_image` | `$user$generic0`, after an upscaler `$user$upscaled` | the final pass: `combine_2_naa.ps`, `combine_2_aa.ps` and what includes them |
  | `s_image`, `s_base0` | `$user$generic0` | `smaa_edge_detect.ps`, `smaa_neighbour_blend.ps`, `da_taa.ps`, `fxaa_main.ps` |
  | `sScene` | `$user$generic0` | `sunshaftsmask.ps`, `sunshaftsdisplay.ps` |
  | `s_image`, `s_rt_refl` | `$user$ssr`, `$user$rt_refl` | a material that names them in its script: the water, the puddles |

- What the antialiasing and the sun shafts of the list give back goes into the scene as any other display's colour. The
  final pass writes the finished picture: a mod's own curves, grain and gamma in it stay the last word.
- **A file without the line that reads one of these pictures by its name decides for the whole shader**, whatever the file
  of `main` states: a mod's `ogse_reflections.h` behind the game's `water.ps`, its `blur.h` behind the game's final pass. A
  declaration alone (`Texture2D s_image;`) decides nothing, and a picture handed to a function as its parameter is that of
  the file that hands it over.
- In a shader that works in a display's colours `da_scene_to_display`, `da_scene_from_display`, `da_tone_channels`,
  `da_scene_fold` and `da_scene_unfold` give back their argument, so the game's headers do the right thing in it as they
  are.
- What it costs: a full-screen pass for each such picture, and the light past white, which the picture does not hold. After
  a filter that reads it, a sun in the frame is as bright as white paper; without such a shader nothing changes.
- The renderer's own passes read the light whatever their file states: the bloom (`da_bloom_*`), the reactive mask and the
  upscalers' passes (`da_reactive.ps`, `da_upscale_*`), the exposure and the shading rates. A mod that replaces one of them
  writes it for the scene of section 1.

A mod that brings a shader for the scene in today's language writes light:

```hlsl
#pragma hlsl 2021
#include "common.h"

float4 main(v2p I) : SV_Target
{
	float4 c = s_base.Sample(smp_base, I.tc0);
	return float4(da_scene_from_display(c.rgb), saturate(c.a));
}
```

What a transparent surface looks like over a bright background differs a little from a frame blended in display colours:
light is mixed as light.

## 4. The display's output

`r__hdr_output` (Video > Screen, "HDR output"; read when the swap chain is made and at every reset) says what the display is
given: sRGB (`st_hdr_off`, the default), HDR10 (`st_hdr_hdr10`: Rec. 2020 primaries, the ST 2084 curve, 10 bits) or scRGB
(`st_hdr_scrgb`: linear light in half floats, 1.0 = 80 nits). `Backend/DisplayOutput.h` holds the choice, `CHW` keeps it:

- HDR is given only to a display in its HDR mode; to any other, and to a surface without the colours, goes sRGB, with a
  line in the log. When the display enters or leaves the mode, or the window moves to another one, the renderer is reset for
  the new output by itself (`IRender::OnDisplayChanged`).
- DLSS frame generation takes HDR10 and no scRGB: with it the choice of scRGB gives HDR10.
- The colours of the swap chain follow the format of its back buffer (`gvk::CarriesOutput`).

**The picture's codes stay what they are.** With an HDR output `$user$base_0` is an RGBA16F target of its own, and so is
`$user$post_display`; both go on holding a display's codes, a gamma of 2.2 whose 1 is the **paper white**, and the
highlights lie above 1. The interface, the console, the item pictures and every shader of a mod draw into it and mix with
it as they do in sRGB, and what they draw as white is the paper white. The last pass of the frame
(`CRenderTarget::phase_output`, `da_output.ps`) makes the display's codes of it in the swap chain's buffer, dithered for
its 10 bits.

- **The levels**, in nits, change at once: `r__hdr_paper_white` (0: the brightness Windows shows the white of standard content
  at; held to 80..500) and `r__hdr_peak` (0: what the display reports, 1000 where it reports nothing; never under the paper
  white). Nothing is brighter than the peak.
- **The highlights** (`da_display_highlights`, `da_output.h`). Up to a toned 1 the curves are those of an sRGB picture. What
  the tone curve has above 1 is added after the film curve, in light, at the slope that curve ends with, and bends
  exponentially to the peak: no step, no second curve for the picture's body. The local exposure and the night vision
  apply to it as to the rest.
- **The bleaching** of the brightest colours (`r__tonemap_desat`) ends half way to the peak instead of at 1, so the sun, fire
  and lamps keep their colour as long as the display can show it (`da_tonemap_params.x`).
- **What is laid over the picture** - lens flares, additive interface elements - may add up to more than the paper white, never
  to more than the peak. The game's post process (`postprocess.ps`, `postprocess_cm.ps`) makes nothing brighter than white, or
  than the picture was.
- **No HDR metadata** is sent: the picture already ends at the display's own peak, and there is nothing left for the display
  to map.
- **Frame generation** gets the frame without the interface in the same codes as the swap chain's buffer
  (`CRenderTarget::copy_output`) and is told the curve and the peak.

**What is kept is sRGB**: screenshots, the saves' pictures, `r__capture`, `r__screenshot_every` and the taskbar's preview take
`CRenderTarget::sdr_picture()`, with an HDR output an 8-bit copy in which whatever is brighter than the paper white is white.

A shader that draws into the finished picture may read more than 1 from `$user$base_0`, `$user$post_display` and
`$user$game_frame`, and writes codes, not light. `da_output` (x = 1 with an HDR output, y the paper white and z the peak in
nits, w = 1 for scRGB) is there for one that has to know.

## 5. Cost

Not measured yet. What to measure, with `r__gpu_log` (VULKAN_RENDERER.md 6.3) at 2560x1440:

- **The way back in the forward passes.** Every pixel a converted shader draws pays for `da_scene_from_display` - the grade
  solved in two steps, the tone curve inverted -, and smoke and fire draw one pixel many times over. The slots are `forward`
  and within it `fwd_level`, `fwd_sorted`, `fwd_rain` and `fire`. The pair is one build with a loose `da_scene_output.h`
  whose functions return their argument, a smoking campfire filling the view.
- **The transform itself** is `post_final`.

**There is no table of the transform.** A 48-cubed one in log space was considered. Steps 2 and 5 are arithmetic without a
fetch, steps 3 and 4 between them differ from pixel to pixel, and a table would have to be made again at every change of a
setting, once more for an HDR output, and would band where the curves bend. The way back is the one place it could pay:
its colours lie within 1 and it depends on nothing but the settings. If the pair above shows more than 0.3 ms in `forward`,
`da_scene_from_display` reads a table; otherwise this stays as it is.

The conversion of section 3, which shaders are given a display's picture of the scene, the targets the conversion holds
for, the table of blends, the choice of the output and its levels, and the slope the highlights begin with are
`GrizzlyTests output`.
