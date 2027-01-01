// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The photo mode's lens, light and film (src/xrPhoto/Look.h, docs/dead-air/PHOTO_MODE.md), for both final passes
// (combine_2_aa.ps, combine_2_naa.ps). The lens works on the scene's linear light ahead of da_display, the film on the
// finished picture after da_display_gamma.
#ifndef DA_PHOTO_H
#define DA_PHOTO_H

// x: 1 while the photo mode draws, y: the scale of the circle out of focus (0: everything is sharp), z: the distance of the
// focus (0: what lies at da_photo1.xy), w: the focal length, metres.
uniform float4 da_photo0;
// xy: where the focus is, z: the widest circle, a radius in heights of the picture, w: the blades of the diaphragm.
uniform float4 da_photo1;
// x: how far the colours part, y: the light's multiplier, z: the bloom's, w: the samples of the lens.
uniform float4 da_photo2;
// Contrast, highlights, shadows, saturation.
uniform float4 da_photo3;
// Warmth, tint, vignette, grain.
uniform float4 da_photo4;
// x: the film, y: its share, z: what the grain is drawn by.
uniform float4 da_photo5;

#define DA_PHOTO_GOLDEN 2.39996323f
// The sky has no depth of its own.
#define DA_PHOTO_SKY 5000.0f

bool da_photo_on() { return da_photo0.x > 0.0f; }

float da_photo_depth(float2 uv)
{
	const float z = gbuffer_view_z(uv, s_position.SampleLevel(smp_nofilter, uv, 0).z);
	return z > 0.01f ? z : DA_PHOTO_SKY;
}

// The circle a point at that distance makes on the film: below zero before the focus, above it behind.
float da_photo_circle(float depth, float focus)
{
	const float reach = max(focus - da_photo0.w, 0.05f);
	return clamp(da_photo0.y * (depth - focus) / (max(depth, 0.05f) * reach), -da_photo1.z, da_photo1.z);
}

// The least depth of a small cross, so that the focus holds on a branch and not on what shows beside it.
float da_photo_focus()
{
	[branch] if (da_photo0.z > 0.0f)
		return da_photo0.z;
	const float2 arm = screen_res.zw * 3.0f;
	float nearest = da_photo_depth(da_photo1.xy);
	nearest = min(nearest, da_photo_depth(da_photo1.xy + float2(arm.x, 0.0f)));
	nearest = min(nearest, da_photo_depth(da_photo1.xy - float2(arm.x, 0.0f)));
	nearest = min(nearest, da_photo_depth(da_photo1.xy + float2(0.0f, arm.y)));
	nearest = min(nearest, da_photo_depth(da_photo1.xy - float2(0.0f, arm.y)));
	return nearest;
}

float3 da_photo_light(float2 uv)
{
	float3 c = s_image.SampleLevel(smp_rtlinear, uv, 0).rgb;
	// A cheap lens bends the red less than the blue, the more the farther from its middle.
	[branch] if (da_photo2.x > 0.0f)
	{
		const float2 away = uv - 0.5f;
		const float2 shift = away * dot(away, away) * 0.03f * da_photo2.x;
		c.r = s_image.SampleLevel(smp_rtlinear, uv - shift, 0).r;
		c.b = s_image.SampleLevel(smp_rtlinear, uv + shift, 0).b;
	}
	return da_display_scene(c);
}

// How far the diaphragm opens that way, of its widest: a polygon with the corners rounded a little.
float da_photo_opening(float angle)
{
	const float blades = da_photo1.w;
	if (blades < 3.0f)
		return 1.0f;
	const float sector = 6.2831853f / blades;
	const float off = angle - sector * floor(angle / sector + 0.5f);
	return lerp(1.0f, cos(sector * 0.5f) / cos(off), 0.92f);
}

// Thin lens: every pixel gathers the light of the points whose circles cover it. What lies behind it may not spill over it
// wider than its own circle, what stands before it may.
float3 da_photo_lens(float2 uv, float3 scene, float2 pixel)
{
	const float3 sharp = da_photo2.x > 0.0f ? da_photo_light(uv) : scene;
	[branch] if (da_photo0.y <= 0.0f)
		return sharp;

	const float focus = da_photo_focus();
	const float here = da_photo_depth(uv);
	const float own = abs(da_photo_circle(here, focus));
	const float texel = screen_res.w; // of the picture's height
	const float2 round_to_uv = float2(screen_res.y * screen_res.z, 1.0f);
	const float turn = frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f)))) * 6.2831853f;

	// What stands before the focus and is wide enough to reach here.
	float widest = own;
	[loop] for (int k = 0; k < 24; ++k)
	{
		const float away = sqrt((k + 0.5f) / 24.0f) * da_photo1.z;
		float2 way;
		sincos(k * DA_PHOTO_GOLDEN + turn, way.y, way.x);
		const float there = da_photo_circle(da_photo_depth(uv + way * away * round_to_uv), focus);
		if (there < 0.0f && -there > away * 0.8f)
			widest = max(widest, -there);
	}
	[branch] if (widest < texel * 0.6f)
		return sharp;

	const int count = int(da_photo2.w);
	const float own_area = max(own, texel) * max(own, texel);
	float3 light = sharp / own_area * (widest * widest / count);
	float weight = widest * widest / (own_area * count);
	[loop] for (int i = 0; i < count; ++i)
	{
		const float share = sqrt((i + 0.5f) / count);
		const float angle = i * DA_PHOTO_GOLDEN + turn;
		const float away = share * widest;
		float2 way;
		sincos(angle, way.y, way.x);
		const float2 at = uv + way * away * round_to_uv;
		const float depth = da_photo_depth(at);
		float circle = abs(da_photo_circle(depth, focus));
		if (depth > here)
			circle = min(circle, own);
		circle = max(circle, texel);
		// It counts once its circle covers this pixel, by as much light as falls on a unit of the circle.
		const float covers = saturate((circle * da_photo_opening(angle) - away) / texel + 0.5f);
		const float part = covers / (circle * circle) * (widest * widest / count);
		light += da_photo_light(at) * part;
		weight += part;
	}
	return lerp(sharp, light / max(weight, 1e-5f), saturate(widest / texel - 0.6f));
}

float3 da_photo_film(float3 c, uint film)
{
	const float grey = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
	if (film == 1) // Mono
	{
		const float light = dot(c, float3(0.38f, 0.5f, 0.12f));
		return lerp(light, smoothstep(0.02f, 0.98f, light), 0.5f);
	}
	if (film == 2) // Sepia
		return lerp(0.03f, 0.97f, dot(c, float3(0.34f, 0.52f, 0.14f))) * float3(1.07f, 0.94f, 0.74f);
	if (film == 3) // Faded
		return lerp(float3(0.10f, 0.095f, 0.115f), float3(0.95f, 0.93f, 0.86f), lerp(grey, c, 0.68f));
	if (film == 4) // Silver
	{
		const float3 dry = lerp(grey, c, 0.38f);
		return lerp(dry, smoothstep(0.03f, 0.95f, dry), 0.75f);
	}
	if (film == 5) // Cold
		return lerp(c, grey, 0.15f) * lerp(float3(0.84f, 1.0f, 1.14f), float3(1.05f, 1.0f, 0.93f), smoothstep(0.15f, 0.75f, grey));
	if (film == 6) // Slide
	{
		const float3 rich = lerp(grey, c, 1.32f);
		return lerp(rich, smoothstep(0.0f, 1.0f, rich), 0.45f);
	}
	return c;
}

// Of a grain as large as a pixel and a half of a 1080-line picture, -1 to 1, most often near nothing.
float da_photo_noise(float2 cell)
{
	const float2 at = floor(cell);
	const float2 share = cell - at;
	float corner[4];
	[unroll] for (int i = 0; i < 4; ++i)
	{
		const float3 p = frac(float3(at + float2(i & 1, i >> 1), da_photo5.z).xyx * float3(0.1031f, 0.1030f, 0.0973f) + da_photo5.z);
		const float3 q = p + dot(p, p.yzx + 33.33f);
		corner[i] = frac((q.x + q.y) * q.z) + frac((q.x + q.z) * q.y) - 1.0f;
	}
	return lerp(lerp(corner[0], corner[1], share.x), lerp(corner[2], corner[3], share.x), share.y);
}

// The finished picture, in the display's codes.
float3 da_photo_develop(float3 c, float2 uv)
{
	c = max(c, 0.0f);
	const float3 weights = float3(0.2126f, 0.7152f, 0.0722f);

	float3 gain = 1.0f + da_photo4.x * float3(0.16f, 0.01f, -0.22f) + da_photo4.y * float3(0.07f, -0.09f, 0.07f);
	c *= gain / dot(gain, weights);

	float grey = saturate(dot(c, weights));
	const float dark = (1.0f - grey) * (1.0f - grey) * (1.0f - grey);
	c *= exp2(da_photo3.z * 1.6f * dark + da_photo3.y * 0.9f * smoothstep(0.35f, 1.0f, grey));
	c = max((c - 0.42f) * (1.0f + da_photo3.x * (da_photo3.x > 0.0f ? 0.8f : 0.6f)) + 0.42f, 0.0f);
	grey = dot(c, weights);
	c = max(lerp(grey, c, 1.0f + da_photo3.w), 0.0f);

	[branch] if (da_photo5.x > 0.5f)
		c = lerp(c, da_photo_film(c, uint(da_photo5.x + 0.5f)), da_photo5.y);

	const float2 away = (uv - 0.5f) * 2.0f;
	c *= 1.0f - da_photo4.z * smoothstep(0.25f, 1.9f, dot(away, away)) * 0.95f;

	[branch] if (da_photo4.w > 0.0f)
	{
		const float rough = da_photo_noise(uv * screen_res.xy * (720.0f / screen_res.y));
		c = max(c + rough * da_photo4.w * 0.16f * (1.0f - 0.65f * saturate(dot(c, weights))), 0.0f);
	}
	return c;
}

#endif // DA_PHOTO_H
