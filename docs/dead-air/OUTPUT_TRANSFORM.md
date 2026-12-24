# The output transform

The frame is linear light from the G-buffer to its last filter, and one transform at the end makes a picture of it. This
document is the contract of that space: what a pass or a shader has to write, where the curves are, and how content made
for a display's colours goes on working.

## 1. The scene's space

`$user$generic0`, its pair `$user$generic` and the grab `$user$ssr` (`CRenderTarget::kSceneFormat`, RGBA16F) hold
**linear light times the frame's exposure**, Rec. 709 primaries, alpha as before. A value of 1 is a white surface at the
exposure's middle; `DA_SCENE_PEAK` (64) is the most anything writes.

- `tonemap()` (`common_functions.h`) is the exposure alone: `low` is the light, `high` the same over `def_hdr`, held to 1,
  for the exposure meter and the bloom.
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
5. the film curve, `ACESFilm`, and the vibrance;
6. the visor's drops, the dirt, the grain, the player's gamma, the dither.

The rays' hits (`rt/rt_material.hlsli`) and every forward pass stop before step 1: `da_tone.h` is the one copy of the
curve, and the only shaders that run it are this transform and those that go the way back.

## 3. Shaders that write a display's colour

The original game's pixel shaders and those of mods return the colour a display shows: the scene had its curves in every
shader, and its target held them to 1. They go on working as they are.

- A pixel shader of the game's own states `#pragma hlsl 2021` in its first line and writes the scene's light (section 1).
- A pixel shader **without that line** whose `main` returns one `float4` is converted as it is compiled
  (`Render/SceneOutput.cpp`): its entry becomes a function, and a new entry hands the result to `da_scene_output`
  (`da_scene_output.h`). While the scene is being drawn (`scene_output::Stage`: from the sky to the volumetric light) the
  result is held to 1 and taken into the scene by `da_scene_from_display`; everywhere else - the interface, the
  shadows, the post process - it passes unchanged.
- A pass whose blend multiplies its target (`destcolor`, `invdestcolor`, `srccolor` as the destination's factor, ...) writes a
  share, not light: its result is held to 1 and nothing more.
- A shader with several targets, or one whose parameter list has a preprocessor directive in it, is not converted. One
  that calls `tonemap()` gets the exposed light from it and writes that.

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

The conversion's text work and the table of blends are `GrizzlyTests output`.
