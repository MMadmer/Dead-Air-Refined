#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The scene's targets hold linear light at the frame's exposure, and the curves that make a picture of it run once, in
// the output transform (da_display.h). This header holds the first of them, the tone curve and the grade, with the way
// back: a colour that is a display's already (the sky's cube, a texture shown as it is) enters the scene as the light
// that transform makes the same colour of. docs/dead-air/OUTPUT_TRANSFORM.md.
#ifndef DA_TONE_H
#define DA_TONE_H

#include "da_light_units.h"
#include "shared\frame_constants.h"

// The tone curve (bound in r2.cpp): x = the toned luminance that has turned white, y = the white point, z = the share of
// the curve that runs on the luminance and keeps the hue, w = the power at which the brightest colours turn white.
static const float4 da_tonemap_params = da_frame.da_tonemap_params;

// The grade of the toned colour (bound in r2.cpp): x = saturation, y = an extra saturation factor for green-dominant
// colour, z = the pull of green toward olive (a share of the green channel handed to red), w = contrast around linear
// middle grey. A zero constant leaves the colour as it is.
static const float4 da_grade_params = da_frame.da_grade_params;

// The brightest light the scene's targets keep (CRenderTarget::kSceneFormat holds more): past it the display's shoulder
// is flat whatever the display, and a stray highlight would outweigh every filter that crosses it.
#define DA_SCENE_PEAK	64.0f

float da_tone_white2()
{
	const float w = da_tonemap_params.y > 0.01f ? da_tonemap_params.y : 1.7f;
	return w * w;
}

// Reinhard's curve with a white point: x (1 + x / W^2) / (1 + x). It reaches 1 at W and goes on above it.
float3 da_tone_channels(float3 x) { return x * (1.0f + x / da_tone_white2()) / (x + 1.0f); }

// The same curve solved for x.
float3 da_untone_channels(float3 t)
{
	const float w2 = da_tone_white2();
	const float3 b = 1.0f - t;
	return 0.5f * w2 * (sqrt(b * b + 4.0f * t / w2) - b);
}

// How much of a colour of toned luminance lt has turned white: overexposure ends in white, or the sun's disc and the
// highlights come out coloured and acid. An sRGB picture ends at 1, an HDR one goes on.
float da_tone_bleach(float lt) { return pow(saturate(lt / max(da_tonemap_params.x, 1.0f)), max(da_tonemap_params.w, 1.0f)); }

float3 da_tone(float3 c)
{
	float3 t = da_tone_channels(c);
	// The per-channel curve pulls the channels toward each other and bleaches everything bright. On the luminance alone
	// the channels keep their proportions at any brightness.
	[branch] if (da_tonemap_params.z > 0.001f)
	{
		const float l = dot(c, DA_LUMINANCE);
		const float lt = da_tone_channels(l.xxx).x;
		const float3 hue = lerp(c * (lt / max(l, 1e-4f)), lt.xxx, da_tone_bleach(lt));
		t = lerp(t, hue, saturate(da_tonemap_params.z));
	}
	return t;
}

// da_tone the other way. Of a bright saturated colour the curve makes no colour of its own, so the nearest one of the
// same luminance is taken: what turned white is taken back only as far as every channel stays light.
float3 da_untone(float3 t)
{
	float3 c = da_untone_channels(t);
	[branch] if (da_tonemap_params.z > 0.001f)
	{
		const float lt = max(dot(t, DA_LUMINANCE), 1e-4f);
		const float white = min(min(da_tone_bleach(lt), min(t.r, min(t.g, t.b)) / lt), 0.98f);
		const float3 hue = max(t - lt * white, 0.0f) / (1.0f - white);
		c = lerp(c, hue * (da_untone_channels(lt.xxx).x / lt), saturate(da_tonemap_params.z));
	}
	return c;
}

// How green a colour is: green above both other channels, as a share of green.
float da_greenness(float3 c) { return saturate((c.g - max(c.r, c.b)) / max(c.g, 1e-4f)); }

float3 da_grade(float3 c)
{
	[branch] if (da_grade_params.x < 0.001f)
		return c;
	const float g = da_greenness(c);
	// Foliage under a real camera sits toward yellow, not at the texture's pure green.
	c.r = lerp(c.r, c.g, da_grade_params.z * g);
	const float l = dot(c, DA_LUMINANCE);
	c = lerp(l.xxx, c, da_grade_params.x * lerp(1.0f, da_grade_params.y, g));
	// The contrast turns on 0.18, never below black.
	return max((c - 0.18f) * da_grade_params.w + 0.18f, 0.0f);
}

// da_grade the other way: exact where green does not dominate, close to it where it does (the greenness is that of the
// colour sought). Black stays black, so what is added to the scene adds nothing where it draws nothing.
float3 da_ungrade(float3 c)
{
	[branch] if (da_grade_params.x < 0.001f)
		return c;
	const float3 toned = min((c - 0.18f) / max(da_grade_params.w, 0.1f) + 0.18f, c * 1.2f);
	const float l = dot(toned, DA_LUMINANCE);
	float3 plain = toned;
	[unroll]
	for (int i = 0; i < 2; ++i)
	{
		const float g = da_greenness(plain);
		const float3 vivid = l + (toned - l) / max(da_grade_params.x * lerp(1.0f, da_grade_params.y, g), 0.1f);
		const float olive = min(da_grade_params.z * g, 0.9f);
		plain = max(float3((vivid.r - vivid.g * olive) / (1.0f - olive), vivid.gb), 0.0f);
	}
	return plain;
}

// The scene's light as the toned, graded picture before the film curve, and such a colour as the scene's light.
float3 da_scene_to_display(float3 c) { return da_grade(da_tone(c)); }
float3 da_scene_from_display(float3 c) { return min(da_untone(da_ungrade(max(c, 0.0f))), DA_SCENE_PEAK); }

// The opaque scene ($user$ssr) as the exposure meter and the bloom weigh it. Its alpha is the share of the sky in a
// pixel. The sky's cube is a picture, not a radiance: as light it would outweigh the ground it lights, so it counts by
// the colour a display shows of it.
float3 da_scene_measured(float4 opaque)
{
	const float sky = saturate(opaque.a);
	[branch] if (sky > 0.001f)
		opaque.rgb = lerp(opaque.rgb, da_scene_to_display(opaque.rgb), sky);
	return opaque.rgb;
}

// What a shader reads of the scene. A pixel shader that states no light, or includes a header that reads the scene and
// states none, is given the scene as the toned, graded picture (DA_SCENE_DISPLAYED, docs/dead-air/OUTPUT_TRANSFORM.md,
// section 3).
//	da_scene_shown - what was read, as that picture; da_scene_unshown - a colour of that picture, as what was read
//	da_scene_lit - what was read, as light
//	da_scene_toned, da_scene_untoned - there and back for a mix made on the tone curve
#ifdef DA_SCENE_DISPLAYED
float3 da_scene_shown(float3 c) { return c; }
float3 da_scene_unshown(float3 c) { return c; }
float3 da_scene_lit(float3 c) { return da_scene_from_display(c); }
float3 da_scene_toned(float3 c) { return c; }
float3 da_scene_untoned(float3 c) { return c; }
#else
float3 da_scene_shown(float3 c) { return da_scene_to_display(c); }
float3 da_scene_unshown(float3 c) { return da_scene_from_display(c); }
float3 da_scene_lit(float3 c) { return c; }
float3 da_scene_toned(float3 c) { return da_tone(c); }
float3 da_scene_untoned(float3 c) { return da_untone(c); }
#endif

// The brightest a toned colour gets before the film curve, which makes 0.804 of it: the tone curve reaches 1 at its white
// point, and past that an sRGB picture is white and an HDR one has its highlights.
#define DA_TONED_CEILING	1.0f

float3 da_display_toned(float3 scene) { return min(da_scene_shown(scene), DA_TONED_CEILING); }

// The scene as the final pass reads it: an upscaler's reconstruction overshoots the range both ways.
float3 da_display_scene(float3 c) { return clamp(c, 0.0f, DA_SCENE_PEAK); }

// The space the filters of the linear scene work in (the temporal history, the edges' blend, the sharpening): a lone
// bright texel weighs no more there than a dim one, and every channel stays under 1. The toned picture is such a space.
#ifdef DA_SCENE_DISPLAYED
float3 da_scene_fold(float3 c) { return c; }
float3 da_scene_unfold(float3 c) { return c; }
#else
float3 da_scene_fold(float3 c) { return c / (1.0f + max(c.r, max(c.g, c.b))); }
float3 da_scene_unfold(float3 c) { return c / max(1.0f - max(c.r, max(c.g, c.b)), 1.0f / (1.0f + DA_SCENE_PEAK)); }
#endif

#endif // DA_TONE_H
