#pragma hlsl 2021
// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The march through a volume. Of what glows and scatters: the light, with what the ray loses on the way. Of a liquid: where its
// surface is, which way it looks and how much of it is behind.
#include "common.h"
#include "da_sampling.h"
#include "da_effect_volume_ray.h"

Texture3D<float4> s_mix : register(t0);
Texture3D<float> s_filled : register(t1);
Texture3D<float> s_dense : register(t2);
Texture3D<float3> s_glows : register(t3);
Texture3D<float> s_walls : register(t4);
Texture3D s_cloud_detail;	// three octaves of cells

RWTexture2D<float4> u_ray : register(u0);
RWTexture2D<float2> u_depth : register(u1);	// the scene's, then the middle of what the ray has met

uniform float4 da_volume_rect;	// the first pixel of the march and how many
uniform float4 da_volume_frame;	// x: a number of the frame

float4 mix_at(float3 cell) { return s_mix.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 1.0f), 0); }

float wall_at(float3 cell) { return s_walls.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 1.0f), 0); }

float4 folded(float3 cell)
{
	const float shown = da_volume_face(cell);
	// A cell is some centimetres and the edge of a flame is finer: a noise that rises with it moves the place it is read at.
	[branch] if (da_volume_detail.x > 0.0f)
	{
		float3 q = cell * (da_volume_texel.w * da_volume_detail.y);
		q.y = (q.y - da_volume_detail.z) * 0.5f;
		const float3 n = s_cloud_detail.SampleLevel(smp_linear, q, 0).rgb - 0.6f;
		const float3 aside = float3(n.r + 0.6f * n.b, 0.35f * n.b, n.g - 0.6f * n.b) * da_volume_detail.x;
		// Not through a wall: what burns in a barrel does not show on the outside of it.
		cell += aside * saturate(1.0f - 2.5f * max(wall_at(cell + aside * 0.5f), wall_at(cell + aside)));
	}
	float4 it = mix_at(cell);
	[branch] if (da_volume_glows.w > 1.0f)
	{
		const float3 glow = s_glows.SampleLevel(smp_rtlinear, clamp(cell, 0.5f, da_volume_cells - 0.5f) * da_volume_glows.xyz, 0);
		it.rgb += glow * pow(max(max(glow.r, max(glow.g, glow.b)), 1e-6f), da_volume_glows.w - 1.0f);
	}
	return it * shown;
}

// How far on along the ray nothing can be: the middles of the bricks round a place are the corners of a cube that is empty.
float leap(float3 cell, float3 along)
{
	const float3 corner = floor(cell / 4.0f - 0.5f) * 4.0f + 2.0f;
	const float3 safe = select(abs(along) < 1e-6f, 1e-6f, along);
	const float3 ends = (corner + step(0.0f, safe) * 4.0f - cell) / safe;
	return max(min(ends.x, min(ends.y, ends.z)), 0.0f) + 1.0f / max(length(along), 1e-6f);
}

void smoke(uint2 at, VolumeRay ray, float scene)
{
	const float stride = da_volume_step.x / length(ray.along);
	float3 light = 0.0f;
	float left = 1.0f, far = 0.0f, weight = 1e-6f;
	float t = ray.begin + stride * frac(da_ign(float2(at)) + da_volume_frame.x);
	for (uint i = 0u; i < 320u && t < ray.end && left > 0.01f; ++i)
	{
		const float3 cell = ray.from + ray.along * t;
		[branch] if (s_filled.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 4.0f), 0) <= 0.0f)
		{
			t += leap(cell, ray.along);
			continue;
		}
		const float4 it = folded(cell);
		const float length = min(stride, ray.end - t + stride * 0.5f) * ray.metres;
		const float kept = exp(-it.a * length);
		const float3 sent = it.rgb * (it.a * length > 1e-3f ? (1.0f - kept) / it.a : length) * left;
		const float share = left * (1.0f - kept) + dot(sent, 0.333f);
		light += sent;
		left *= kept;
		far += t * share;
		weight += share;
		t += stride;
	}
	// What stands in it is warmed by it: wood under a flame.
	[branch] if (da_volume_detail.w > 0.0f && left > 0.02f && scene < DA_VOLUME_SKY && ray.end == scene && ray.end > ray.begin)
		light += folded(ray.from + ray.along * (ray.end - stride * 1.5f)).rgb * (da_volume_detail.w * left);
	// It comes up to the brightest and never gets there, by its strongest colour: the thick of a flame keeps its hue.
	if (da_volume_media.w > 0.0f)
		light /= 1.0f + max(light.r, max(light.g, light.b)) / da_volume_media.w;
	u_ray[at] = float4(light, 1.0f - left) * da_volume_corner.w;
	u_depth[at] = float2(scene, far / weight);
}

// Beyond the walls there is none of it: there it has a surface as well.
float dense_at(float3 cell)
{
	const float3 left = min(cell, da_volume_cells - cell);
	return lerp(mix_at(cell).a, s_dense.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 2.0f), 0), 0.6f) * saturate(min(left.x, min(left.y, left.z)));
}

void liquid(uint2 at, VolumeRay ray, float scene)
{
	const float surface = da_volume_media.y, stride = da_volume_step.x / length(ray.along);
	float t = ray.begin + stride * 0.5f * frac(da_ign(float2(at)) + da_volume_frame.x), before = ray.begin, met = 0.0f, inside = 0.0f;
	for (uint i = 0u; i < 320u && t < ray.end; ++i)
	{
		const float3 cell = ray.from + ray.along * t;
		[branch] if (s_filled.SampleLevel(smp_rtlinear, da_volume_uvw(cell, 4.0f), 0) <= 0.0f)
		{
			before = t;
			t += leap(cell, ray.along);
			continue;
		}
		if (dense_at(cell) >= surface)
		{
			[branch] if (met <= 0.0f)
			{
				float a = before, b = t;
				[unroll] for (uint k = 0u; k < 5u; ++k)
				{
					const float middle = (a + b) * 0.5f;
					if (dense_at(ray.from + ray.along * middle) >= surface)
						b = middle;
					else
						a = middle;
				}
				met = b;
				inside = t - b;
			}
			else
				inside += stride;
		}
		before = t;
		t += stride;
	}
	float4 made = 0.0f;
	[branch] if (met > 0.0f)
	{
		const float3 cell = ray.from + ray.along * met;
		// It looks where it gets thinner; in the world, whatever the shape of a cell.
		const float3 thinner = float3(dense_at(cell - float3(1.0f, 0.0f, 0.0f)) - dense_at(cell + float3(1.0f, 0.0f, 0.0f)),
			dense_at(cell - float3(0.0f, 1.0f, 0.0f)) - dense_at(cell + float3(0.0f, 1.0f, 0.0f)),
			dense_at(cell - float3(0.0f, 0.0f, 1.0f)) - dense_at(cell + float3(0.0f, 0.0f, 1.0f)));
		const float3 N = normalize(da_volume_in_x.xyz * thinner.x + da_volume_in_y.xyz * thinner.y + da_volume_in_z.xyz * thinner.z + 1e-6f);
		const float2 folded = N.xz / (abs(N.x) + abs(N.y) + abs(N.z));
		made = float4(N.y >= 0.0f ? folded : (1.0f - abs(folded.yx)) * select(folded >= 0.0f, 1.0f, -1.0f), inside * ray.metres, 1.0f);
	}
	u_ray[at] = made;
	u_depth[at] = float2(scene, met);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= uint2(da_volume_rect.zw)))
		return;
	const uint2 at = uint2(da_volume_rect.xy) + id.xy;
	const int side = int(da_volume_step.y);
	int2 pixel = int2(at) * side;
	float scene;
	[branch] if (side == 1)
		scene = da_volume_scene(pixel);
	else
	{
		// The nearest of the four and the farthest in turns: whichever side of an edge a pixel is on, a ray beside it ends there.
		scene = -1.0f;
		const float sign = (at.x + at.y & 1u) ? 1.0f : -1.0f;
		const int2 last = int2(da_volume_step.zw) - 1;
		for (int i = 0; i < 4; ++i)
		{
			const int2 one = min(int2(at) * side + int2(i & 1, i >> 1), last);
			const float z = da_volume_scene(one);
			if (i == 0 || z * sign > scene * sign)
			{
				scene = z;
				pixel = one;
			}
		}
	}
	const VolumeRay ray = da_volume_ray(float2(pixel) + 0.5f, scene);
	if (ray.end <= ray.begin)
	{
		u_ray[at] = 0.0f;
		u_depth[at] = float2(scene, 0.0f);
	}
	else if (da_volume_media.y > 0.0f)
		liquid(at, ray, scene);
	else
		smoke(at, ray, scene);
}
