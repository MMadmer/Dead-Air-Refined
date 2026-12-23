#pragma hlsl 2021
#ifndef DA_AIR_LAMP_H
#define DA_AIR_LAMP_H

// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The stretch of a froxel's view ray that a lamp lights (docs/dead-air/VOLUMETRIC_LIGHT.md, section 4). A lamp is sampled
// inside that stretch alone and its light weighed by the stretch's share of the slice: a beam thinner than the slice is met
// every frame with the energy of its own thickness, where a sample anywhere in the slice would meet it now and then.
//
// Everything is relative to the eye; the ray is `v`, scaled to a view depth of 1, and `t` a stretch of it in view depth,
// narrowed in place. False where nothing of it is left. tools/qa/render/lamp_air.py holds the same maths to a sum over fine
// steps.

// The sphere of the lamp's reach.
bool da_air_reach(float3 v, float3 lamp, float inv_reach2, inout float2 t)
{
	const float vv = dot(v, v);
	const float m = dot(v, lamp) / vv;
	const float3 aside = lamp - v * m;
	const float left = 1.0f / inv_reach2 - dot(aside, aside);
	[branch] if (left <= 0.0f)
		return false;
	const float half_chord = sqrt(left / vv);
	t = float2(max(t.x, m - half_chord), min(t.y, m + half_chord));
	return t.x < t.y;
}

// The cone about `axis`, at most 90 degrees to a side: where axis . p >= cos_half |p| for p = v t - lamp.
bool da_air_cone(float3 v, float3 lamp, float3 axis, float cos_half, inout float2 t)
{
	const float c2 = cos_half * cos_half;
	const float dv = dot(v, axis), dl = -dot(lamp, axis);
	// a t^2 + 2 b t + c >= 0 is the double cone; the half that opens along the axis has dv t + dl > 0.
	float a = dv * dv - c2 * dot(v, v);
	a = abs(a) < 1e-6f ? -1e-6f : a;
	const float b = dv * dl + c2 * dot(v, lamp);
	const float c = dl * dl - c2 * dot(lamp, lamp);
	const float disc = b * b - a * c;
	[branch] if (disc <= 0.0f && a < 0.0f)
		return false;
	const float s = sqrt(max(disc, 0.0f));
	const float q = b < 0.0f ? s - b : -b - s;
	const float r0 = q / a;
	const float r1 = abs(q) > 1e-12f ? c / q : r0;
	const float lo = min(r0, r1), hi = max(r0, r1);
	[branch] if (a > 0.0f)
	{
		// The ray runs more along the axis than the cone's side: past the far root, or before the near one against it.
		[flatten] if (dv > 0.0f)
			t.x = max(t.x, hi);
		else
			t.y = min(t.y, lo);
	}
	else
	{
		[branch] if (dv * 0.5f * (lo + hi) + dl <= 0.0f)
			return false;
		t = float2(max(t.x, lo), min(t.y, hi));
	}
	return t.x < t.y;
}

// The picture of the stock spot's projector (lights\lights_spot01) for a pass that has no projectors: round, its mean by the
// angle to the axis whose cosine is given. The projector's frame is 5 degrees wider than the cone.
float da_air_spot_picture(float cosine, float cos_half)
{
	[branch] if (cosine <= cos_half)
		return 0.0f;
	const float half_tan = sqrt(saturate(1.0f - cos_half * cos_half)) / max(cos_half, 1e-3f);
	const float frame_tan = (half_tan + 0.04366f) / max(1.0f - 0.04366f * half_tan, 1e-3f);
	const float r = sqrt(saturate(1.0f - cosine * cosine)) / (cosine * frame_tan);
	return 0.845f * (1.0f - smoothstep(0.3f, 0.9f, r));
}

#endif // DA_AIR_LAMP_H
