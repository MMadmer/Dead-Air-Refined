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
curve, and the only shaders that run it are this transform, those that go the way back, and `da_scene_display.ps`, which makes
the picture that section 3 gives a shader of the original's kind.

## 3. Shaders that write a display's colour

The original game's pixel shaders and those of mods return the colour a display shows: the scene had its curves in every
shader, and its target held them to 1. They go on working as they are.

- A pixel shader of the game's own states `#pragma hlsl 2021` in its first line and writes the scene's light (section 1).
- A pixel shader **without that line** whose `main` returns one `float4` is converted as it is compiled
  (`TakeIntoScene`, `Shader/gvk_shader_display.cpp`): its entry becomes a function, and a new entry hands the result to `da_scene_output`
  (`da_scene_output.h`). While the scene is being drawn (`scene_output::Stage`: from the sky to the volumetric light) and
  the pass's first target is the scene's, the result is held to 1 and taken into the scene by `da_scene_from_display`.
  Everywhere else it passes unchanged: the interface, the shadows, the post process, and what a pass of the scene draws
  into a target of its own, such as the ray data of a volume of smoke. The answer follows the target
  (`CBackend::set_RT`), not the order in which a pass sets its shader and its target.
- The line is read in **the file that holds `main`**. A file that only sets another up (`#define USE_SOFT_PARTICLES`,
  `#include "particle.ps"`) is what that shader is, whichever of the two a mod brings: a mod's `particle.ps`, `water.ps` or
  `combine_1.ps` is converted behind the game's own setups too. What a header states, or a helper beside `main`, does
  not decide what the shader writes.
- One that calls the engine's `tonemap()` in its own text and defines no function of that name has light in its hands
  already: its result is held to the scene's range and nothing more (`da_scene_output_light`). The call is looked for in
  the shader's file, not in what it includes.
- A pass whose blend multiplies its target (`destcolor`, `invdestcolor`, `srccolor` as the destination's factor, ...) writes a
  share, not light: its result is held to 1 and nothing more.
- A shader with several targets is converted by its first: the member of `SV_Target` or `SV_Target0` in the structure its
  `main` returns, when the shader's own file defines the structure. What it writes into the others stays as written.
- A shader whose structure lies in a file it includes (the original's G-buffer), or whose parameter list has a preprocessor
  directive in it, is not converted. One that calls `tonemap()` gets the exposed light from it and writes that.

### What such a shader reads of the scene

It is made for the picture as much as it writes it: toned, graded, held to 1. So it is given that picture, under the names it
always read (`SPS::states_light` says whether a shader states light, `StatesLight` whether its text does):

- The passes that read the scene after the forward ones - FXAA (`s_base0`), SMAA (`s_image`), the TAA's resolve, the sun
  shafts' mask and mix (`sScene`), the last pass (`combine_2_*.ps`, `s_image`): `CRenderTarget::scene_for` brings
  `$user$generic0` into the form the next of them is made for, by `da_scene_display.ps`, and back into light by
  `da_scene_light.ps` before one that states light. With an upscaler a last pass of the kind reads
  `$user$upscaled_display`, a copy made for it.
- The copy of the scene that the water and the puddles read (`$user$ssr`) and the traced reflections (`$user$rt_refl`): a
  shader of the kind has `$user$ssr_display` and `$user$rt_refl_display` bound in their place
  (`CBlender_Compile::r_Texture`), which `pass_grab` and `pass_reflections` make while such a shader is loaded.
- The headers of the game follow (`DA_SCENE_DISPLAYED`, defined in the text `TakeIntoScene` makes): `da_scene_shown` and
  `da_display_toned` leave the picture as it is, `da_scene_fold` does not fold it, the visor's drops take the curve the
  shader names in `DA_VISOR_TONE`, and `da_uw_medium` has its form for a picture. A last pass made from the one of 1.6.8 or
  from the original's therefore looks as it did there.

A mod may bring a header alone - `ogse_reflections.h`, `visor.h`, `sweetfx.h` - and the game's `water.ps` or `combine_2_naa.ps`
includes it. A header **without the line** that reads `s_image`, `sScene` or `s_rt_refl` (a declaration reads nothing) has the
whole shader given display colours (`StatesLight`), since they are one texture for all of its files; `main` still writes the
light it states. For that the game's own shaders convert what they read of the scene by these functions of `da_tone.h` alone:
`da_scene_shown`, `da_scene_unshown`, `da_scene_lit`, `da_scene_toned`, `da_scene_untoned`, `da_scene_fold`, `da_scene_unfold`.
A texture handed to a header's function as a parameter is that of the file that hands it over.

What is brighter than the display's white ends at white in the first such pass, as it did in the original's eight-bit
target: with an HDR output the picture then has no highlights. Where no such shader is loaded nothing of this runs.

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

- **The levels** (the bounds and what a silent display is taken for: `configs\engine\hdr_display.ltx`), in nits, change at once: `r__hdr_paper_white` (0: the brightness Windows shows the white of standard content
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

**A player who does not tell some colours apart** (`acc_sight`, `acc_sight_strength`) sees the picture through a matrix over
its light, `I + strength * M * (I - S)`: `S` is what an eye without one kind of cones sees (Machado, Oliveira, Fernandes
2009), and `M` moves what it loses into the colours it does tell apart. White stays white. It is the last thing done, over the
interface as over the scene: in `da_output.ps` with an HDR output, else in `da_output_sight.ps` over a copy of the back
buffer, which is made only then. Frame generation gets its frame without the interface through the same matrix; what is kept
is not changed.

**What is kept is sRGB**: screenshots, the saves' pictures, `r__capture`, `r__screenshot_every` and the taskbar's preview take
`CRenderTarget::sdr_picture()`, with an HDR output an 8-bit copy in which whatever is brighter than the paper white is white.

A shader that draws into the finished picture may read more than 1 from `$user$base_0`, `$user$post_display` and
`$user$game_frame`, and writes codes, not light. `da_output` (x = 1 with an HDR output, y the paper white and z the peak in
nits, w = 1 for scRGB) is there for one that has to know.

## 5. Cost

Measured on 25.12.2026 on a GeForce RTX 3070 Laptop at 2560x1440 (Release, Extreme, DLSS Quality, ray tracing at Ultra),
with `r__gpu_log` (VULKAN_RENDERER.md 6.3):

- **The way back in the forward passes.** Every pixel a converted shader draws pays for `da_scene_from_display` - the grade
  solved in two steps, the tone curve inverted -, and smoke and fire draw one pixel many times over. The slots are `forward`
  and within it `fwd_level`, `fwd_sorted`, `fwd_rain` and `fire`. The pair is one build with a `da_scene_output.h` that
  returns the colour as it is (`fire_look`, a smoking campfire 3 m, 10 m and 13 m before the camera): `fwd_sorted`
  0.97 / 0.97 / 0.56 / 0.83 ms with the way back, 0.99 / 0.95 / 0.62 / 0.80 ms without it. The difference, 0.04 ms at
  most, is less than what two runs of one build differ by. Without a fire or smoke in view the whole of `forward` is
  0.07-0.10 ms.
- **The transform itself**, `post_final`, is 0.24-0.28 ms, the same at a clear noon, in a storm and at night.

**There is no table of the transform.** A 48-cubed one in log space was considered. Steps 2 and 5 are arithmetic without a
fetch, steps 3 and 4 between them differ from pixel to pixel, and a table would have to be made again at every change of a
setting, once more for an HDR output, and would band where the curves bend. The way back is the one place it could pay:
its colours lie within 1 and it depends on nothing but the settings. The pair above leaves a table nothing to win.

The conversion of section 3, the targets it holds for, the table of blends, the choice of the output and its levels, and
the slope the highlights begin with are `GrizzlyTests output`.
